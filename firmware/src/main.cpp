/**
 * Tab5 FM-1 Emulator — on-device firmware
 * ESP32-P4 + M5Unified/M5GFX + shared FM engine + ES8388 via M5.Speaker
 */
#include <M5Unified.h>
#include <M5GFX.h>

#include "fm1/engine.hpp"

#include <cmath>
#include <cstring>

namespace {

fm1::Engine g_engine;

enum class UiMode : uint8_t { Home, Patch, Op, Alg, Fx, Arp, Seq };
UiMode g_mode = UiMode::Home;

bool g_piano_down[fm1::kPianoKeys]{};
int g_touch_piano[10]; // tracking id -> key, -1 free
bool g_need_redraw = true;

// Audio stream callback style: feed speaker with rendered blocks
static constexpr int kStreamFrames = 256;
int16_t g_pcm[kStreamFrames * 2];
float g_fbuf[kStreamFrames * 2];

bool is_black(int semi) {
  int n = semi % 12;
  return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

const char* mode_label(UiMode m) {
  switch (m) {
    case UiMode::Home: return "HOME";
    case UiMode::Patch: return "PATCH";
    case UiMode::Op: return "OP";
    case UiMode::Alg: return "ALG";
    case UiMode::Fx: return "FX";
    case UiMode::Arp: return "ARP";
    case UiMode::Seq: return "SEQ";
  }
  return "?";
}

void feed_audio() {
  // Keep speaker buffer full
  while (M5.Speaker.isPlaying() && M5.Speaker.isEnabled()) {
    // non-blocking: only push if room — M5.Speaker.playRaw queues
    break;
  }
  g_engine.render(g_fbuf, kStreamFrames);
  for (int i = 0; i < kStreamFrames * 2; ++i) {
    float s = g_fbuf[i];
    if (s > 1.0f) s = 1.0f;
    if (s < -1.0f) s = -1.0f;
    g_pcm[i] = int16_t(s * 30000.0f);
  }
  // playRaw: data, length samples (not frames), rate, stereo, ...
  M5.Speaker.playRaw(g_pcm, kStreamFrames * 2, fm1::kSampleRate, true, 1, 0);
}

void note_key(int key_index, bool on) {
  if (key_index < 0 || key_index >= fm1::kPianoKeys) return;
  int note = fm1::kBaseMidiNote + g_engine.octave() * 12 + key_index;
  if (on) g_engine.note_on(note, 0.9f);
  else g_engine.note_off(note);
}

void draw_ui() {
  auto& d = M5.Display;
  const int W = d.width();
  const int H = d.height();

  d.startWrite();
  d.fillScreen(TFT_BLACK);

  // Mode bar
  const char* modes[] = {"HOME", "PATCH", "OP", "ALG", "FX", "ARP", "SEQ"};
  int mw = W / 7;
  for (int i = 0; i < 7; ++i) {
    bool on = (int(g_mode) == i);
    d.fillRoundRect(i * mw + 2, 4, mw - 4, 40, 6, on ? d.color565(40, 120, 200) : d.color565(40, 42, 55));
    d.setTextDatum(middle_center);
    d.setTextColor(TFT_WHITE);
    d.drawString(modes[i], i * mw + mw / 2, 24);
  }

  // Info strip
  d.setTextDatum(top_left);
  d.setTextColor(d.color565(200, 200, 210));
  char info[96];
  snprintf(info, sizeof(info), "OCT%+d  BPM%.0f  ALG%d  P%03d %s", g_engine.octave(),
           g_engine.transport().bpm, g_engine.patch().algorithm, g_engine.active_preset(),
           g_engine.patch().name);
  d.drawString(info, 12, 52);

  // Center panel
  d.fillRoundRect(8, 76, W * 3 / 5, H / 2 - 40, 8, d.color565(28, 30, 40));
  d.setTextColor(TFT_WHITE);
  char line[128];
  switch (g_mode) {
    case UiMode::Home:
      snprintf(line, sizeof(line), "Tab5 FM-1  voices:%d  peak:%.2f", g_engine.active_voice_count(),
               g_engine.last_peak());
      break;
    case UiMode::Patch:
      snprintf(line, sizeof(line), "Preset %03d  %s", g_engine.active_preset(), g_engine.patch().name);
      break;
    case UiMode::Op:
      snprintf(line, sizeof(line), "OP%d  ratio:%.2f lvl:%.2f", g_engine.selected_operator() + 1,
               g_engine.patch().ops[g_engine.selected_operator()].ratio,
               g_engine.patch().ops[g_engine.selected_operator()].level);
      break;
    case UiMode::Alg:
      snprintf(line, sizeof(line), "Algorithm %d/32  fb:%.2f", g_engine.patch().algorithm,
               g_engine.patch().feedback);
      break;
    case UiMode::Fx:
      snprintf(line, sizeof(line), "Filt Dist Cho Ph Dly Rev");
      break;
    case UiMode::Arp:
      snprintf(line, sizeof(line), "Arp %s mode:%d rate:%.1f", g_engine.arp().enabled ? "ON" : "OFF",
               int(g_engine.arp().mode), g_engine.arp().rate_hz);
      break;
    case UiMode::Seq:
      snprintf(line, sizeof(line), "Seq %s pat:%d step:%d",
               g_engine.transport().seq_playing ? "PLAY" : "STOP", g_engine.transport().pattern,
               g_engine.transport().step);
      break;
  }
  d.drawString(line, 24, 96);

  // Algorithm grid (small)
  if (g_mode == UiMode::Alg || g_mode == UiMode::Home) {
    for (int a = 0; a < 32; ++a) {
      int col = a % 8, row = a / 8;
      int x = 24 + col * 70;
      int y = 130 + row * 42;
      bool on = g_engine.patch().algorithm == a + 1;
      d.fillRoundRect(x, y, 60, 34, 4, on ? d.color565(60, 160, 100) : d.color565(45, 48, 62));
      char t[4];
      snprintf(t, sizeof(t), "%d", a + 1);
      d.setTextDatum(middle_center);
      d.drawString(t, x + 30, y + 17);
    }
  }

  // Knobs (right)
  int kx = W * 3 / 5 + 20;
  for (int k = 0; k < 7; ++k) {
    int y = 76 + k * 48;
    d.fillRoundRect(kx, y, W - kx - 12, 42, 6, d.color565(36, 38, 50));
    d.setTextDatum(middle_left);
    d.setTextColor(TFT_WHITE);
    char lab[32];
    float val = 0.0f;
    auto& p = g_engine.patch();
    int op = g_engine.selected_operator();
    switch (k) {
      case 0: val = p.master_level; snprintf(lab, sizeof(lab), "Level %.2f", val); break;
      case 1: val = p.feedback; snprintf(lab, sizeof(lab), "Fb %.2f", val); break;
      case 2: val = p.ops[op].ratio; snprintf(lab, sizeof(lab), "Ratio %.2f", val); break;
      case 3: val = p.ops[op].level; snprintf(lab, sizeof(lab), "OP lvl %.2f", val); break;
      case 4: val = p.fx.cutoff; snprintf(lab, sizeof(lab), "Cut %.2f", val); break;
      case 5: val = p.fx.reverb_mix; snprintf(lab, sizeof(lab), "Rev %.2f", val); break;
      default: val = g_engine.transport().bpm / 240.0f; snprintf(lab, sizeof(lab), "BPM %.0f", g_engine.transport().bpm); break;
    }
    d.drawString(lab, kx + 10, y + 21);
    int barw = int((W - kx - 40) * std::min(1.0f, val > 2.0f ? val / 32.0f : val));
    d.fillRect(kx + 10, y + 32, std::max(2, barw), 4, d.color565(90, 160, 255));
  }

  // Function pads
  const char* pads[] = {"ARP", "SEQ", "REC", "PLAY", "HOLD", "POLY",
                        "WRITE", "INIT", "OP-", "OP+", "OCT-", "OCT+"};
  int padY = H / 2 + 50;
  int pw = W / 6;
  for (int i = 0; i < 12; ++i) {
    int x = (i % 6) * pw + 4;
    int y = padY + (i / 6) * 48;
    d.fillRoundRect(x, y, pw - 8, 42, 6, d.color565(50, 52, 68));
    d.setTextDatum(middle_center);
    d.setTextColor(TFT_WHITE);
    d.drawString(pads[i], x + (pw - 8) / 2, y + 21);
  }

  // Piano
  int pianoY = H - 160;
  int pianoH = 150;
  int white_count = 0;
  for (int i = 0; i < fm1::kPianoKeys; ++i)
    if (!is_black(i)) white_count++;
  int ww = (W - 16) / std::max(1, white_count);
  int wi = 0;
  for (int i = 0; i < fm1::kPianoKeys; ++i) {
    if (is_black(i)) continue;
    int x = 8 + wi * ww;
    uint16_t col = g_piano_down[i] ? d.color565(180, 200, 255) : d.color565(235, 235, 240);
    d.fillRect(x, pianoY, ww - 2, pianoH, col);
    d.drawRect(x, pianoY, ww - 2, pianoH, TFT_DARKGREY);
    wi++;
  }
  for (int i = 0; i < fm1::kPianoKeys; ++i) {
    if (!is_black(i)) continue;
    int left_whites = 0;
    for (int j = 0; j < i; ++j)
      if (!is_black(j)) left_whites++;
    int x = 8 + left_whites * ww - ww / 3;
    int bw = ww * 2 / 3;
    int bh = pianoH * 3 / 5;
    uint16_t col = g_piano_down[i] ? d.color565(100, 140, 220) : d.color565(25, 25, 30);
    d.fillRect(x, pianoY, bw, bh, col);
  }

  d.endWrite();
  g_need_redraw = false;
}

int hit_mode(int x, int y) {
  if (y > 48) return -1;
  int mw = M5.Display.width() / 7;
  return x / mw;
}

int hit_pad(int x, int y) {
  int H = M5.Display.height();
  int W = M5.Display.width();
  int padY = H / 2 + 50;
  if (y < padY || y > padY + 96) return -1;
  int pw = W / 6;
  int col = x / pw;
  int row = (y - padY) / 48;
  if (col < 0 || col > 5 || row < 0 || row > 1) return -1;
  return row * 6 + col;
}

int hit_piano(int x, int y) {
  int W = M5.Display.width();
  int H = M5.Display.height();
  int pianoY = H - 160;
  int pianoH = 150;
  if (y < pianoY || y > pianoY + pianoH) return -1;
  int white_count = 0;
  for (int i = 0; i < fm1::kPianoKeys; ++i)
    if (!is_black(i)) white_count++;
  int ww = (W - 16) / std::max(1, white_count);

  for (int i = 0; i < fm1::kPianoKeys; ++i) {
    if (!is_black(i)) continue;
    int left_whites = 0;
    for (int j = 0; j < i; ++j)
      if (!is_black(j)) left_whites++;
    int bx = 8 + left_whites * ww - ww / 3;
    int bw = ww * 2 / 3;
    int bh = pianoH * 3 / 5;
    if (x >= bx && x < bx + bw && y >= pianoY && y < pianoY + bh) return i;
  }
  int wi = 0;
  for (int i = 0; i < fm1::kPianoKeys; ++i) {
    if (is_black(i)) continue;
    int wx = 8 + wi * ww;
    if (x >= wx && x < wx + ww - 2) return i;
    wi++;
  }
  return -1;
}

int hit_alg(int x, int y) {
  if (g_mode != UiMode::Alg && g_mode != UiMode::Home) return -1;
  for (int a = 0; a < 32; ++a) {
    int col = a % 8, row = a / 8;
    int ax = 24 + col * 70;
    int ay = 130 + row * 42;
    if (x >= ax && x < ax + 60 && y >= ay && y < ay + 34) return a + 1;
  }
  return -1;
}

int hit_knob(int x, int y) {
  int W = M5.Display.width();
  int kx = W * 3 / 5 + 20;
  if (x < kx) return -1;
  for (int k = 0; k < 7; ++k) {
    int ky = 76 + k * 48;
    if (y >= ky && y < ky + 42) return k;
  }
  return -1;
}

void handle_pad(int index) {
  switch (index) {
    case 0: g_engine.arp().enabled = !g_engine.arp().enabled; break;
    case 1: g_mode = UiMode::Seq; break;
    case 2: g_engine.transport().seq_recording = !g_engine.transport().seq_recording; break;
    case 3: g_engine.transport().seq_playing = !g_engine.transport().seq_playing; break;
    case 4: g_engine.arp().hold = !g_engine.arp().hold; break;
    case 5:
      g_engine.set_play_mode(g_engine.play_mode() == fm1::PlayMode::Poly ? fm1::PlayMode::Mono
                                                                          : fm1::PlayMode::Poly);
      break;
    case 6: g_engine.save_preset(g_engine.active_preset()); break;
    case 7: {
      fm1::Patch p;
      fm1::init_default_patch(p);
      g_engine.set_patch(p);
      break;
    }
    case 8: g_engine.select_operator(g_engine.selected_operator() - 1); break;
    case 9: g_engine.select_operator(g_engine.selected_operator() + 1); break;
    case 10: g_engine.octave_down(); break;
    case 11: g_engine.octave_up(); break;
  }
  g_need_redraw = true;
}

void nudge_knob(int k, float dy) {
  auto& p = g_engine.patch();
  int op = g_engine.selected_operator();
  float d = -dy * 0.01f;
  switch (k) {
    case 0: p.master_level = std::max(0.0f, std::min(1.0f, p.master_level + d)); break;
    case 1: p.feedback = std::max(0.0f, std::min(1.0f, p.feedback + d)); break;
    case 2: p.ops[op].ratio = std::max(0.25f, std::min(32.0f, p.ops[op].ratio + d * 4.0f)); break;
    case 3: p.ops[op].level = std::max(0.0f, std::min(1.0f, p.ops[op].level + d)); break;
    case 4: p.fx.cutoff = std::max(0.0f, std::min(1.0f, p.fx.cutoff + d)); break;
    case 5: p.fx.reverb_mix = std::max(0.0f, std::min(1.0f, p.fx.reverb_mix + d)); break;
    case 6: g_engine.transport().bpm = std::max(40.0f, std::min(240.0f, g_engine.transport().bpm + d * 40.0f)); break;
  }
  g_need_redraw = true;
}

int g_drag_knob = -1;
int g_drag_y = 0;

void handle_touch() {
  auto count = M5.Touch.getCount();
  bool seen_piano[fm1::kPianoKeys]{};

  for (int i = 0; i < count; ++i) {
    auto t = M5.Touch.getDetail(i);
    if (!t.isPressed() && !t.wasPressed() && !t.isHolding()) continue;

    if (t.wasPressed()) {
      int m = hit_mode(t.x, t.y);
      if (m >= 0 && m < 7) {
        g_mode = UiMode(m);
        g_need_redraw = true;
        continue;
      }
      int pad = hit_pad(t.x, t.y);
      if (pad >= 0) {
        handle_pad(pad);
        continue;
      }
      int alg = hit_alg(t.x, t.y);
      if (alg > 0) {
        g_engine.set_algorithm(alg);
        g_need_redraw = true;
        continue;
      }
      int kn = hit_knob(t.x, t.y);
      if (kn >= 0) {
        g_drag_knob = kn;
        g_drag_y = t.y;
        continue;
      }
      if (g_mode == UiMode::Patch) {
        // tap left/right half of panel to change preset
        if (t.y > 76 && t.y < M5.Display.height() / 2) {
          if (t.x < M5.Display.width() / 2)
            g_engine.load_preset((g_engine.active_preset() + fm1::kNumPresets - 1) % fm1::kNumPresets);
          else
            g_engine.load_preset((g_engine.active_preset() + 1) % fm1::kNumPresets);
          g_need_redraw = true;
        }
      }
    }

    if (g_drag_knob >= 0 && t.isPressed()) {
      nudge_knob(g_drag_knob, float(t.y - g_drag_y));
      g_drag_y = t.y;
    }

    int pk = hit_piano(t.x, t.y);
    if (pk >= 0) {
      seen_piano[pk] = true;
      if (!g_piano_down[pk]) {
        g_piano_down[pk] = true;
        note_key(pk, true);
        g_need_redraw = true;
      }
    }
  }

  if (count == 0) g_drag_knob = -1;

  for (int i = 0; i < fm1::kPianoKeys; ++i) {
    if (g_piano_down[i] && !seen_piano[i]) {
      g_piano_down[i] = false;
      note_key(i, false);
      g_need_redraw = true;
    }
  }
}

} // namespace

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);

  M5.Display.setRotation(1); // landscape if needed
  M5.Display.setBrightness(180);
  M5.Display.setFont(&fonts::Font2);

  g_engine.set_sample_rate(fm1::kSampleRate);
  g_engine.set_max_voices(fm1::kDefaultVoices);
  g_engine.load_preset(0);

  // Speaker / ES8388 via M5Unified
  M5.Speaker.begin();
  M5.Speaker.setVolume(128);
  M5.Speaker.setChannelVolume(0, 200);

  for (int i = 0; i < 10; ++i) g_touch_piano[i] = -1;

  draw_ui();
  Serial.println("Tab5 FM-1 ready");
}

void loop() {
  M5.update();
  handle_touch();
  feed_audio();

  static uint32_t last_draw = 0;
  uint32_t now = millis();
  if (g_need_redraw || (now - last_draw > 200)) {
    // full redraw is heavy; throttle
    if (g_need_redraw || (now - last_draw > 500)) {
      draw_ui();
      last_draw = now;
    }
  }

  // yield lightly
  delay(1);
}
