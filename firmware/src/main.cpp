/**
 * Tab5 Granular Synth v1
 *
 * Stability patterns from FM v2.3:
 *  - Engine after M5.begin + PSRAM
 *  - Triple-buffer audio; bounded speaker wait
 *  - Short timed mutexes; silence if lock busy
 *  - NVS saves current patch only
 *  - Partial UI redraw; WDT fed
 *  - 4 voices default on device
 */
#include <M5Unified.h>
#include <M5GFX.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <esp_task_wdt.h>

#include "gran/engine.hpp"
#include "gran/buffers.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

gran::Engine* g_eng = nullptr;
SemaphoreHandle_t g_mtx = nullptr;
Preferences g_prefs;

enum class UiMode : uint8_t { Home, Grain, Env, Buf, Fx, Bank };
UiMode g_mode = UiMode::Home;
UiMode g_drawn_mode = UiMode(255);

bool g_piano_down[gran::kPianoKeys]{};
bool g_piano_drawn[gran::kPianoKeys]{};
bool g_layout_ok = false;
bool g_need_full = true;
bool g_need_info = true;
bool g_need_center = true;
uint8_t g_knob_dirty = 0x7F;

char g_status[40] = "boot";
char g_info_cache[160]{};

static constexpr int kFrames = 64;
static constexpr int kChan = 0;
static constexpr int kMaxVoicesDevice = 4;
int16_t g_pcm[3][kFrames * 2];
float g_fbuf[kFrames * 2];
int g_pcm_idx = 0;
volatile bool g_audio_ok = false;
volatile uint32_t g_audio_blocks = 0;
volatile uint32_t g_audio_drop = 0;

int g_W = 1280, g_H = 720;
int g_padY = 0, g_pianoY = 0, g_pianoH = 120;
int g_knobX = 0, g_centerW = 0;

int g_drag_knob = -1;
int g_drag_y = 0;

bool is_black(int semi) {
  int n = semi % 12;
  return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

bool lock(TickType_t t = pdMS_TO_TICKS(8)) {
  if (!g_mtx || !g_eng) return false;
  return xSemaphoreTake(g_mtx, t) == pdTRUE;
}
void unlock() {
  if (g_mtx) xSemaphoreGive(g_mtx);
}

void layout_metrics() {
  g_W = M5.Display.width();
  g_H = M5.Display.height();
  g_padY = g_H / 2 + 40;
  g_pianoY = g_H - 130;
  g_pianoH = 120;
  g_knobX = g_W * 3 / 5 + 10;
  g_centerW = g_W * 3 / 5;
}

void note_key(int ki, bool on) {
  if (!g_eng || ki < 0 || ki >= gran::kPianoKeys) return;
  if (!lock(pdMS_TO_TICKS(15))) return;
  int note = gran::kBaseMidiNote + g_eng->octave() * 12 + ki;
  if (on) g_eng->note_on(note, 0.9f);
  else g_eng->note_off(note);
  unlock();
}

void audio_task(void*) {
  g_audio_ok = true;
  esp_task_wdt_add(nullptr);

  for (;;) {
    esp_task_wdt_reset();

    if (!g_eng) {
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }

    int wait = 0;
    while (M5.Speaker.isPlaying(kChan) >= 2 && wait < 40) {
      vTaskDelay(1);
      ++wait;
    }
    if (wait >= 40) {
      ++g_audio_drop;
      vTaskDelay(1);
      continue;
    }

    int bi = g_pcm_idx;
    g_pcm_idx = (g_pcm_idx + 1) % 3;
    int16_t* pcm = g_pcm[bi];

    if (lock(pdMS_TO_TICKS(4))) {
      g_eng->render(g_fbuf, kFrames);
      unlock();
      for (int i = 0; i < kFrames * 2; ++i) {
        float s = g_fbuf[i];
        if (!std::isfinite(s)) s = 0.f;
        if (s > 1.f) s = 1.f;
        if (s < -1.f) s = -1.f;
        pcm[i] = int16_t(s * 24000.f);
      }
    } else {
      std::memset(pcm, 0, sizeof(int16_t) * kFrames * 2);
      ++g_audio_drop;
    }

    if (!M5.Speaker.playRaw(pcm, kFrames * 2, gran::kSampleRate, true, 1, kChan, false)) {
      ++g_audio_drop;
      vTaskDelay(1);
    }
    ++g_audio_blocks;
  }
}

void paint_info() {
  auto& d = M5.Display;
  int oct = 0, pr = 0, vox = 0, grn = 0, buf = 0;
  char name[16] = "-";
  if (lock(pdMS_TO_TICKS(5))) {
    oct = g_eng->octave();
    pr = g_eng->active_preset();
    vox = g_eng->active_voice_count();
    grn = g_eng->active_grain_count();
    buf = g_eng->patch().grain.buffer_id;
    std::memcpy(name, g_eng->patch().name, 15);
    name[15] = 0;
    unlock();
  }
  char info[160];
  snprintf(info, sizeof(info), "OCT%+d P%02d %s %s v%d g%d drop%lu %s", oct, pr, name,
           gran::buffer_name(buf), vox, grn, (unsigned long)g_audio_drop, g_status);
  if (!g_need_info && std::strcmp(info, g_info_cache) == 0) return;
  std::strncpy(g_info_cache, info, sizeof(g_info_cache) - 1);
  d.fillRect(0, 40, g_W, 22, TFT_BLACK);
  d.setTextDatum(top_left);
  d.setTextColor(d.color565(200, 200, 210));
  d.drawString(info, 6, 42);
  g_need_info = false;
}

void paint_modes() {
  auto& d = M5.Display;
  const char* modes[] = {"HOME", "GRAIN", "ENV", "BUF", "FX", "BANK"};
  int mw = g_W / 6;
  for (int i = 0; i < 6; ++i) {
    bool on = int(g_mode) == i;
    d.fillRoundRect(i * mw + 2, 4, mw - 4, 32, 4, on ? d.color565(40, 120, 200) : d.color565(40, 42, 55));
    d.setTextDatum(middle_center);
    d.setTextColor(TFT_WHITE);
    d.drawString(modes[i], i * mw + mw / 2, 20);
  }
}

void paint_pads() {
  auto& d = M5.Display;
  const char* pads[] = {"INIT", "SAVE", "POLY", "PREV", "NEXT", "BUF-",
                        "BUF+", "OCT-", "OCT+", "PANIC", "MONO", "LOAD"};
  int pw = g_W / 6;
  for (int i = 0; i < 12; ++i) {
    int x = (i % 6) * pw + 4;
    int y = g_padY + (i / 6) * 40;
    d.fillRoundRect(x, y, pw - 8, 34, 4, d.color565(50, 52, 68));
    d.setTextDatum(middle_center);
    d.setTextColor(TFT_WHITE);
    d.drawString(pads[i], x + (pw - 8) / 2, y + 17);
  }
}

float get_knob_val(int k) {
  if (!g_eng) return 0.f;
  auto& p = g_eng->patch();
  auto log_pitch = [](float pitch) {
    return (std::log2(std::max(0.25f, pitch)) + 2.f) / 4.f;
  };
  switch (g_mode) {
    case UiMode::Home:
      switch (k) {
        case 0: return p.master_level;
        case 1: return p.grain.density / 80.f;
        case 2: return (p.grain.grain_size_ms - 5.f) / 195.f;
        case 3: return p.grain.position;
        case 4: return log_pitch(p.grain.pitch);
        case 5: return p.fx.cutoff;
        case 6: return p.fx.reverb_mix;
      }
      break;
    case UiMode::Grain:
      switch (k) {
        case 0: return p.grain.position;
        case 1: return (p.grain.grain_size_ms - 5.f) / 195.f;
        case 2: return p.grain.density / 80.f;
        case 3: return p.grain.spray;
        case 4: return log_pitch(p.grain.pitch);
        case 5: return p.grain.pitch_spray;
        case 6: return p.grain.reverse;
      }
      break;
    case UiMode::Env:
      switch (k) {
        case 0: return clampf(p.env.attack / 1.5f, 0.f, 1.f);
        case 1: return clampf(p.env.decay / 1.5f, 0.f, 1.f);
        case 2: return p.env.sustain;
        case 3: return clampf(p.env.release / 2.f, 0.f, 1.f);
        case 4: return p.master_level;
        case 5: return p.grain.pan_spread;
        case 6: return 0.f;
      }
      break;
    case UiMode::Buf:
      switch (k) {
        case 0: return float(p.grain.buffer_id) / float(gran::kNumBuffers - 1);
        case 1: return p.grain.position;
        case 2: return (p.grain.grain_size_ms - 5.f) / 195.f;
        case 3: return p.grain.density / 80.f;
        default: return 0.f;
      }
      break;
    case UiMode::Fx:
      switch (k) {
        case 0: return p.fx.cutoff;
        case 1: return p.fx.resonance;
        case 2: return p.fx.drive;
        case 3: return p.fx.delay_time / 0.4f;
        case 4: return p.fx.delay_mix;
        case 5: return p.fx.reverb_size;
        case 6: return p.fx.reverb_mix;
      }
      break;
    case UiMode::Bank:
      if (k == 0) return float(g_eng->active_preset()) / float(gran::kNumPresets - 1);
      return 0.f;
  }
  return 0.f;
}

void paint_knob(int k) {
  auto& d = M5.Display;
  const char* labels_home[] = {"Level", "Dens", "Size", "Pos", "Pitch", "Cut", "Rev"};
  const char* labels_grain[] = {"Pos", "Size", "Dens", "Spray", "Pitch", "PSpr", "Rev%"};
  const char* labels_env[] = {"Atk", "Dec", "Sus", "Rel", "Level", "Pan", "-"};
  const char* labels_buf[] = {"Buf", "Pos", "Size", "Dens", "-", "-", "-"};
  const char* labels_fx[] = {"Cut", "Res", "Drive", "DlyT", "DlyM", "RvSz", "RvMx"};
  const char* labels_bank[] = {"Slot", "-", "-", "-", "-", "-", "-"};
  const char** lab = labels_home;
  switch (g_mode) {
    case UiMode::Grain: lab = labels_grain; break;
    case UiMode::Env: lab = labels_env; break;
    case UiMode::Buf: lab = labels_buf; break;
    case UiMode::Fx: lab = labels_fx; break;
    case UiMode::Bank: lab = labels_bank; break;
    default: break;
  }

  float val = 0.f;
  if (lock(pdMS_TO_TICKS(5))) {
    val = get_knob_val(k);
    unlock();
  }
  int y = 64 + k * 38;
  int kw = g_W - g_knobX - 8;
  d.fillRoundRect(g_knobX, y, kw, 34, 4, d.color565(36, 38, 50));
  d.setTextDatum(middle_left);
  d.setTextColor(TFT_WHITE);
  d.drawString(lab[k], g_knobX + 6, y + 10);
  int barw = int((kw - 14) * clampf(val, 0.f, 1.f));
  d.fillRect(g_knobX + 6, y + 22, std::max(2, barw), 5, d.color565(90, 160, 255));
}

void paint_piano_all() {
  auto& d = M5.Display;
  d.fillRect(0, g_pianoY, g_W, g_H - g_pianoY, TFT_BLACK);

  int white_count = 0;
  for (int j = 0; j < gran::kPianoKeys; ++j)
    if (!is_black(j)) white_count++;
  int ww = (g_W - 16) / std::max(1, white_count);
  if (ww < 4) ww = 4;

  int wi = 0;
  for (int i = 0; i < gran::kPianoKeys; ++i) {
    if (is_black(i)) continue;
    int x = 8 + wi * ww;
    uint16_t col = g_piano_down[i] ? d.color565(160, 190, 255) : d.color565(240, 240, 245);
    d.fillRect(x, g_pianoY, ww - 2, g_pianoH, col);
    d.drawRect(x, g_pianoY, ww - 2, g_pianoH, d.color565(90, 90, 100));
    wi++;
  }
  for (int i = 0; i < gran::kPianoKeys; ++i) {
    if (!is_black(i)) continue;
    int left_whites = 0;
    for (int j = 0; j < i; ++j)
      if (!is_black(j)) left_whites++;
    int x = 8 + left_whites * ww - ww / 3;
    int bw = (ww * 2) / 3;
    int bh = (g_pianoH * 3) / 5;
    if (bw < 4) bw = 4;
    uint16_t col = g_piano_down[i] ? d.color565(90, 130, 210) : d.color565(20, 20, 28);
    d.fillRect(x, g_pianoY, bw, bh, col);
  }
  for (int i = 0; i < gran::kPianoKeys; ++i) g_piano_drawn[i] = g_piano_down[i];
}

void paint_center() {
  auto& d = M5.Display;
  d.fillRoundRect(8, 64, g_centerW - 4, g_H / 2 - 40, 6, d.color565(28, 30, 40));
  d.setTextDatum(top_left);
  d.setTextColor(TFT_WHITE);

  int pr = 0, buf = 0;
  char name[16] = "Init";
  float dens = 0, size = 0, pos = 0;
  if (lock(pdMS_TO_TICKS(8))) {
    pr = g_eng->active_preset();
    buf = g_eng->patch().grain.buffer_id;
    dens = g_eng->patch().grain.density;
    size = g_eng->patch().grain.grain_size_ms;
    pos = g_eng->patch().grain.position;
    std::memcpy(name, g_eng->patch().name, 15);
    name[15] = 0;
    unlock();
  }

  char line[96];
  switch (g_mode) {
    case UiMode::Grain:
      snprintf(line, sizeof(line), "GRAIN dens:%.0f size:%.0fms pos:%.2f", dens, size, pos);
      break;
    case UiMode::Env:
      snprintf(line, sizeof(line), "ENV cloud ADSR + level/pan");
      break;
    case UiMode::Buf:
      snprintf(line, sizeof(line), "BUF %d %s  (BUF+/- or knob)", buf, gran::buffer_name(buf));
      break;
    case UiMode::Fx:
      snprintf(line, sizeof(line), "FX filter / drive / delay / reverb");
      break;
    case UiMode::Bank:
      snprintf(line, sizeof(line), "BANK P%02d %s  SAVE=NVS  tap L/R preset", pr, name);
      break;
    default:
      snprintf(line, sizeof(line), "Granular — play piano  P%02d %s", pr, name);
      break;
  }
  d.drawString(line, 24, 100);
  d.setTextColor(d.color565(150, 150, 160));
  d.drawString("v1 gran · 4 voices · built-in buffers", 24, 140);

  // simple waveform strip
  const float* wave = nullptr;
  int wlen = 0;
  float pos_m = 0.f;
  if (lock(pdMS_TO_TICKS(5))) {
    wave = g_eng->bank().buffer(g_eng->patch().grain.buffer_id);
    wlen = g_eng->bank().length;
    pos_m = g_eng->patch().grain.position;
    unlock();
  }
  if (wave && wlen > 1) {
    int x0 = 24, y0 = 190, ww = g_centerW - 60, hh = 70;
    d.drawRect(x0, y0, ww, hh, d.color565(60, 60, 80));
    int mid = y0 + hh / 2;
    for (int x = 0; x < ww; x += 2) {
      int si = int(float(x) / float(ww) * float(wlen - 1));
      int y = mid - int(wave[si] * (hh / 2 - 2));
      d.drawPixel(x0 + x, y, d.color565(100, 180, 255));
    }
    int px = x0 + int(pos_m * ww);
    d.drawFastVLine(px, y0, hh, d.color565(255, 120, 80));
  }

  g_need_center = false;
  g_drawn_mode = g_mode;
}

void paint_full() {
  auto& d = M5.Display;
  layout_metrics();
  d.startWrite();
  d.fillScreen(TFT_BLACK);
  paint_modes();
  g_need_info = true;
  g_info_cache[0] = 0;
  paint_info();
  paint_center();
  g_knob_dirty = 0x7F;
  for (int k = 0; k < 7; ++k) paint_knob(k);
  g_knob_dirty = 0;
  paint_pads();
  paint_piano_all();
  d.endWrite();
  g_layout_ok = true;
  g_need_full = false;
}

bool piano_dirty() {
  for (int i = 0; i < gran::kPianoKeys; ++i)
    if (g_piano_down[i] != g_piano_drawn[i]) return true;
  return false;
}

bool any_key_held() {
  for (int i = 0; i < gran::kPianoKeys; ++i)
    if (g_piano_down[i]) return true;
  return false;
}

void ui_tick() {
  if (g_need_full || !g_layout_ok || g_mode != g_drawn_mode) {
    paint_full();
    return;
  }

  auto& d = M5.Display;
  if (piano_dirty()) {
    d.startWrite();
    paint_piano_all();
    d.endWrite();
    return;
  }
  if (any_key_held()) return;

  d.startWrite();
  if (g_need_info) paint_info();
  if (g_need_center) paint_center();
  if (g_knob_dirty) {
    for (int k = 0; k < 7; ++k)
      if (g_knob_dirty & (1u << k)) paint_knob(k);
    g_knob_dirty = 0;
  }
  d.endWrite();
}

int hit_mode(int x, int y) {
  if (y > 38) return -1;
  return x / (g_W / 6);
}
int hit_pad(int x, int y) {
  if (y < g_padY || y > g_padY + 80) return -1;
  int pw = g_W / 6;
  int col = x / pw, row = (y - g_padY) / 40;
  if (col < 0 || col > 5 || row < 0 || row > 1) return -1;
  return row * 6 + col;
}
int hit_piano(int x, int y) {
  if (y < g_pianoY || y > g_pianoY + g_pianoH) return -1;
  int wc = 0;
  for (int i = 0; i < gran::kPianoKeys; ++i)
    if (!is_black(i)) wc++;
  int ww = (g_W - 16) / std::max(1, wc);
  for (int i = 0; i < gran::kPianoKeys; ++i) {
    if (!is_black(i)) continue;
    int lw = 0;
    for (int j = 0; j < i; ++j)
      if (!is_black(j)) lw++;
    int bx = 8 + lw * ww - ww / 3;
    if (x >= bx && x < bx + ww * 2 / 3 && y < g_pianoY + g_pianoH * 3 / 5) return i;
  }
  int wi = 0;
  for (int i = 0; i < gran::kPianoKeys; ++i) {
    if (is_black(i)) continue;
    int wx = 8 + wi * ww;
    if (x >= wx && x < wx + ww - 2) return i;
    wi++;
  }
  return -1;
}
int hit_knob(int x, int y) {
  if (x < g_knobX) return -1;
  for (int k = 0; k < 7; ++k) {
    int ky = 64 + k * 38;
    if (y >= ky && y < ky + 34) return k;
  }
  return -1;
}

void nvs_save_patch() {
  if (!g_eng) return;
  gran::Patch p;
  int preset = 0;
  if (lock(pdMS_TO_TICKS(30))) {
    preset = g_eng->active_preset();
    g_eng->save_preset(preset);
    p = g_eng->patch();
    unlock();
  } else {
    snprintf(g_status, sizeof(g_status), "save fail");
    g_need_info = true;
    return;
  }
  g_prefs.begin("gran", false);
  g_prefs.putBytes("patch", &p, sizeof(p));
  g_prefs.putInt("preset", preset);
  g_prefs.end();
  snprintf(g_status, sizeof(g_status), "saved P%02d", preset);
  g_need_info = true;
}

void nvs_load_patch() {
  if (!g_eng) return;
  g_prefs.begin("gran", true);
  size_t len = g_prefs.getBytesLength("patch");
  int preset = g_prefs.getInt("preset", 1);
  if (len == sizeof(gran::Patch)) {
    gran::Patch p;
    g_prefs.getBytes("patch", &p, sizeof(p));
    if (lock(pdMS_TO_TICKS(30))) {
      g_eng->set_patch(p);
      if (preset >= 0 && preset < gran::kNumPresets) g_eng->save_preset(preset);
      unlock();
    }
    snprintf(g_status, sizeof(g_status), "loaded");
  }
  g_prefs.end();
  g_need_info = true;
  g_need_center = true;
  g_knob_dirty = 0x7F;
}

void handle_pad(int index) {
  if (!g_eng) return;
  switch (index) {
    case 0: // INIT
      if (lock()) {
        g_eng->all_notes_off();
        g_eng->init_patch();
        unlock();
      }
      snprintf(g_status, sizeof(g_status), "init");
      g_need_info = true;
      g_need_center = true;
      g_knob_dirty = 0x7F;
      break;
    case 1: nvs_save_patch(); break;
    case 2:
      if (lock()) {
        g_eng->set_play_mode(gran::PlayMode::Poly);
        unlock();
      }
      snprintf(g_status, sizeof(g_status), "POLY");
      g_need_info = true;
      break;
    case 3:
      if (lock()) {
        g_eng->load_preset((g_eng->active_preset() + gran::kNumPresets - 1) % gran::kNumPresets);
        unlock();
      }
      g_need_info = true;
      g_need_center = true;
      g_knob_dirty = 0x7F;
      break;
    case 4:
      if (lock()) {
        g_eng->load_preset((g_eng->active_preset() + 1) % gran::kNumPresets);
        unlock();
      }
      g_need_info = true;
      g_need_center = true;
      g_knob_dirty = 0x7F;
      break;
    case 5:
      if (lock()) {
        auto& id = g_eng->patch().grain.buffer_id;
        id = uint8_t((id + gran::kNumBuffers - 1) % gran::kNumBuffers);
        unlock();
      }
      g_need_center = true;
      g_need_info = true;
      break;
    case 6:
      if (lock()) {
        auto& id = g_eng->patch().grain.buffer_id;
        id = uint8_t((id + 1) % gran::kNumBuffers);
        unlock();
      }
      g_need_center = true;
      g_need_info = true;
      break;
    case 7:
      if (lock()) {
        g_eng->octave_down();
        unlock();
      }
      g_need_info = true;
      break;
    case 8:
      if (lock()) {
        g_eng->octave_up();
        unlock();
      }
      g_need_info = true;
      break;
    case 9:
      if (lock()) {
        g_eng->all_notes_off();
        unlock();
      }
      snprintf(g_status, sizeof(g_status), "PANIC");
      g_need_info = true;
      break;
    case 10:
      if (lock()) {
        g_eng->set_play_mode(gran::PlayMode::Mono);
        unlock();
      }
      snprintf(g_status, sizeof(g_status), "MONO");
      g_need_info = true;
      break;
    case 11:
      if (lock()) {
        g_eng->load_preset(g_eng->active_preset());
        unlock();
      }
      snprintf(g_status, sizeof(g_status), "reload");
      g_need_info = true;
      g_need_center = true;
      g_knob_dirty = 0x7F;
      break;
  }
}

void nudge_knob(int k, float dy) {
  if (!g_eng || k < 0 || k > 6) return;
  float d = -dy * 0.012f;
  if (!lock(pdMS_TO_TICKS(10))) return;
  auto& p = g_eng->patch();
  auto adj_pitch = [&](float dd) {
    float lp = (std::log2(std::max(0.25f, p.grain.pitch)) + 2.f) / 4.f;
    lp = clampf(lp + dd, 0.f, 1.f);
    p.grain.pitch = std::pow(2.f, lp * 4.f - 2.f);
  };

  switch (g_mode) {
    case UiMode::Home:
      switch (k) {
        case 0: p.master_level = clampf(p.master_level + d, 0.f, 1.f); break;
        case 1: p.grain.density = clampf(p.grain.density + d * 40.f, 0.5f, 80.f); break;
        case 2: p.grain.grain_size_ms = clampf(p.grain.grain_size_ms + d * 80.f, 5.f, 200.f); break;
        case 3: p.grain.position = clampf(p.grain.position + d, 0.f, 1.f); break;
        case 4: adj_pitch(d); break;
        case 5: p.fx.cutoff = clampf(p.fx.cutoff + d, 0.f, 1.f); break;
        case 6:
          p.fx.reverb_mix = clampf(p.fx.reverb_mix + d, 0.f, 1.f);
          p.fx.reverb_on = p.fx.reverb_mix > 0.01f;
          break;
      }
      break;
    case UiMode::Grain:
      switch (k) {
        case 0: p.grain.position = clampf(p.grain.position + d, 0.f, 1.f); break;
        case 1: p.grain.grain_size_ms = clampf(p.grain.grain_size_ms + d * 80.f, 5.f, 200.f); break;
        case 2: p.grain.density = clampf(p.grain.density + d * 40.f, 0.5f, 80.f); break;
        case 3: p.grain.spray = clampf(p.grain.spray + d, 0.f, 1.f); break;
        case 4: adj_pitch(d); break;
        case 5: p.grain.pitch_spray = clampf(p.grain.pitch_spray + d, 0.f, 1.f); break;
        case 6: p.grain.reverse = clampf(p.grain.reverse + d, 0.f, 1.f); break;
      }
      break;
    case UiMode::Env:
      switch (k) {
        case 0: p.env.attack = clampf(p.env.attack + d * 0.5f, 0.001f, 1.5f); break;
        case 1: p.env.decay = clampf(p.env.decay + d * 0.5f, 0.001f, 1.5f); break;
        case 2: p.env.sustain = clampf(p.env.sustain + d, 0.f, 1.f); break;
        case 3: p.env.release = clampf(p.env.release + d * 0.6f, 0.01f, 2.f); break;
        case 4: p.master_level = clampf(p.master_level + d, 0.f, 1.f); break;
        case 5: p.grain.pan_spread = clampf(p.grain.pan_spread + d, 0.f, 1.f); break;
      }
      break;
    case UiMode::Buf:
      switch (k) {
        case 0: {
          int id = int(p.grain.buffer_id + (d > 0 ? 1 : (d < 0 ? -1 : 0)));
          if (std::fabs(d) > 0.02f) {
            if (id < 0) id = gran::kNumBuffers - 1;
            if (id >= gran::kNumBuffers) id = 0;
            p.grain.buffer_id = uint8_t(id);
          }
          break;
        }
        case 1: p.grain.position = clampf(p.grain.position + d, 0.f, 1.f); break;
        case 2: p.grain.grain_size_ms = clampf(p.grain.grain_size_ms + d * 80.f, 5.f, 200.f); break;
        case 3: p.grain.density = clampf(p.grain.density + d * 40.f, 0.5f, 80.f); break;
      }
      break;
    case UiMode::Fx:
      switch (k) {
        case 0: p.fx.cutoff = clampf(p.fx.cutoff + d, 0.f, 1.f); p.fx.filter_on = true; break;
        case 1: p.fx.resonance = clampf(p.fx.resonance + d, 0.f, 1.f); break;
        case 2:
          p.fx.drive = clampf(p.fx.drive + d, 0.f, 1.f);
          p.fx.drive_on = p.fx.drive > 0.02f;
          break;
        case 3:
          p.fx.delay_time = clampf(p.fx.delay_time + d * 0.2f, 0.01f, 0.4f);
          p.fx.delay_on = true;
          break;
        case 4:
          p.fx.delay_mix = clampf(p.fx.delay_mix + d, 0.f, 1.f);
          p.fx.delay_on = p.fx.delay_mix > 0.01f;
          break;
        case 5: p.fx.reverb_size = clampf(p.fx.reverb_size + d, 0.f, 1.f); break;
        case 6:
          p.fx.reverb_mix = clampf(p.fx.reverb_mix + d, 0.f, 1.f);
          p.fx.reverb_on = p.fx.reverb_mix > 0.01f;
          break;
      }
      break;
    case UiMode::Bank:
      if (k == 0 && std::fabs(d) > 0.03f) {
        int pr = g_eng->active_preset() + (d > 0 ? 1 : -1);
        if (pr < 0) pr = gran::kNumPresets - 1;
        if (pr >= gran::kNumPresets) pr = 0;
        g_eng->load_preset(pr);
        g_need_center = true;
        g_need_info = true;
      }
      break;
  }
  unlock();
  g_knob_dirty |= (1u << k);
}

void handle_touch() {
  auto count = M5.Touch.getCount();
  if (count > 5) count = 5;
  bool seen[gran::kPianoKeys]{};

  for (int i = 0; i < count; ++i) {
    auto t = M5.Touch.getDetail(i);
    if (!t.isPressed() && !t.wasPressed() && !t.isHolding()) continue;

    if (t.wasPressed()) {
      int m = hit_mode(t.x, t.y);
      if (m >= 0 && m < 6) {
        if (UiMode(m) != g_mode) {
          g_mode = UiMode(m);
          g_need_full = true;
        }
        continue;
      }
      int pad = hit_pad(t.x, t.y);
      if (pad >= 0) {
        handle_pad(pad);
        continue;
      }
      int kn = hit_knob(t.x, t.y);
      if (kn >= 0) {
        g_drag_knob = kn;
        g_drag_y = t.y;
        continue;
      }
      if (g_mode == UiMode::Bank && t.y > 64 && t.y < g_H / 2) {
        if (lock()) {
          if (t.x < g_W / 2)
            g_eng->load_preset((g_eng->active_preset() + gran::kNumPresets - 1) % gran::kNumPresets);
          else
            g_eng->load_preset((g_eng->active_preset() + 1) % gran::kNumPresets);
          unlock();
        }
        g_need_info = true;
        g_need_center = true;
        g_knob_dirty = 0x7F;
        continue;
      }
    }

    if (g_drag_knob >= 0 && (t.isPressed() || t.isHolding())) {
      int dy = t.y - g_drag_y;
      if (dy != 0) {
        nudge_knob(g_drag_knob, float(dy));
        g_drag_y = t.y;
      }
      continue;
    }

    int pk = hit_piano(t.x, t.y);
    if (pk >= 0) {
      seen[pk] = true;
      if (!g_piano_down[pk]) {
        g_piano_down[pk] = true;
        note_key(pk, true);
      }
    }
  }

  if (count == 0) g_drag_knob = -1;

  for (int i = 0; i < gran::kPianoKeys; ++i) {
    if (g_piano_down[i] && !seen[i]) {
      g_piano_down[i] = false;
      note_key(i, false);
    }
  }
}

} // namespace

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.Display.setBrightness(180);
  M5.Display.setRotation(1);
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextSize(1);
  M5.Display.drawString("Granular boot...", 20, 20);

  M5.Speaker.begin();
  M5.Speaker.setVolume(128);

  g_mtx = xSemaphoreCreateMutex();
  g_eng = new gran::Engine();
  if (g_eng) {
    g_eng->set_max_voices(kMaxVoicesDevice);
    g_eng->set_sample_rate(gran::kSampleRate);
    g_eng->load_preset(1);
  }

  nvs_load_patch();

  xTaskCreatePinnedToCore(audio_task, "audio", 8192, nullptr, 5, nullptr, 1);

  layout_metrics();
  g_need_full = true;
  snprintf(g_status, sizeof(g_status), "ready");
}

void loop() {
  esp_task_wdt_reset();
  M5.update();
  handle_touch();
  ui_tick();
  vTaskDelay(pdMS_TO_TICKS(8));
}
