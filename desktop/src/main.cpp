// Tab5 FM-1 desktop mock — shared engine + miniaudio + Win32 UI
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include "fm1/engine.hpp"

#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

fm1::Engine g_engine;
ma_device g_device;
CRITICAL_SECTION g_lock;

enum class UiMode { Home, Patch, Op, Alg, Fx, Arp, Seq };
UiMode g_mode = UiMode::Home;

bool g_key_down[256]{};
bool g_piano_down[fm1::kPianoKeys]{};
int g_drag_knob = -1;
int g_drag_last_y = 0;

// Layout (logical 1280x720 scaled to window)
const int kDesignW = 1280;
const int kDesignH = 720;

struct Rect {
  int x, y, w, h;
  bool hit(int px, int py) const {
    return px >= x && py >= y && px < x + w && py < y + h;
  }
};

const char* mode_name(UiMode m) {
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

int qwerty_to_semitone(WPARAM vk) {
  // Two-octave-ish row mapping
  switch (vk) {
    case 'A': return 0;
    case 'W': return 1;
    case 'S': return 2;
    case 'E': return 3;
    case 'D': return 4;
    case 'F': return 5;
    case 'T': return 6;
    case 'G': return 7;
    case 'Y': return 8;
    case 'H': return 9;
    case 'U': return 10;
    case 'J': return 11;
    case 'K': return 12;
    case 'O': return 13;
    case 'L': return 14;
    case 'P': return 15;
    case VK_OEM_1: return 16; // ;
    case VK_OEM_7: return 17; // '
    default: return -1;
  }
}

bool is_black(int semi) {
  int n = semi % 12;
  return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

void audio_callback(ma_device* /*dev*/, void* output, const void* /*input*/, ma_uint32 frame_count) {
  float* out = reinterpret_cast<float*>(output);
  EnterCriticalSection(&g_lock);
  // render in chunks of kBlockSize
  ma_uint32 done = 0;
  while (done < frame_count) {
    int n = int(frame_count - done);
    if (n > fm1::kBlockSize) n = fm1::kBlockSize;
    g_engine.render(out + done * 2, n);
    done += n;
  }
  LeaveCriticalSection(&g_lock);
}

void note_from_key_index(int key_index, bool on) {
  if (key_index < 0 || key_index >= fm1::kPianoKeys) return;
  int note = fm1::kBaseMidiNote + g_engine.octave() * 12 + key_index;
  EnterCriticalSection(&g_lock);
  if (on) g_engine.note_on(note, 0.9f);
  else g_engine.note_off(note);
  LeaveCriticalSection(&g_lock);
}

float& knob_target(int k) {
  auto& p = g_engine.patch();
  int op = g_engine.selected_operator();
  switch (g_mode) {
    case UiMode::Op:
      switch (k) {
        case 0: return p.ops[op].ratio;
        case 1: return p.ops[op].level;
        case 2: return p.ops[op].attack;
        case 3: return p.ops[op].decay;
        case 4: return p.ops[op].sustain;
        case 5: return p.ops[op].release;
        default: return p.ops[op].feedback;
      }
    case UiMode::Fx:
      switch (k) {
        case 0: return p.fx.cutoff;
        case 1: return p.fx.resonance;
        case 2: return p.fx.drive;
        case 3: return p.fx.delay_time;
        case 4: return p.fx.delay_mix;
        case 5: return p.fx.reverb_size;
        default: return p.fx.reverb_mix;
      }
    case UiMode::Arp:
      switch (k) {
        case 0: return g_engine.arp().rate_hz;
        case 1: return g_engine.arp().gate;
        default: return p.master_level;
      }
    case UiMode::Home:
    case UiMode::Patch:
    case UiMode::Alg:
    case UiMode::Seq:
    default:
      switch (k) {
        case 0: return p.master_level;
        case 1: return p.feedback;
        case 2: return p.fx.cutoff;
        case 3: return p.fx.reverb_mix;
        case 4: return p.fx.delay_mix;
        case 5: return g_engine.transport().bpm;
        default: return p.ops[0].level;
      }
  }
}

const char* knob_label(int k) {
  switch (g_mode) {
    case UiMode::Op: {
      static const char* L[] = {"Ratio", "Level", "Atk", "Dec", "Sus", "Rel", "Fb"};
      return L[k];
    }
    case UiMode::Fx: {
      static const char* L[] = {"Cut", "Res", "Drive", "DlyT", "DlyM", "RevS", "RevM"};
      return L[k];
    }
    case UiMode::Arp: {
      static const char* L[] = {"Rate", "Gate", "Lvl", "Lvl", "Lvl", "Lvl", "Lvl"};
      return L[k];
    }
    default: {
      static const char* L[] = {"Level", "Fb", "Cut", "Rev", "Dly", "BPM", "OP1"};
      return L[k];
    }
  }
}

void adjust_knob(int k, float delta) {
  EnterCriticalSection(&g_lock);
  float& v = knob_target(k);
  if (g_mode == UiMode::Op && k == 0) {
    v = std::max(0.25f, std::min(32.0f, v + delta * 2.0f));
  } else if (g_mode == UiMode::Home && k == 5) {
    v = std::max(40.0f, std::min(240.0f, v + delta * 40.0f));
  } else if (g_mode == UiMode::Arp && k == 0) {
    v = std::max(0.5f, std::min(32.0f, v + delta * 8.0f));
  } else {
    v = std::max(0.0f, std::min(1.0f, v + delta));
  }
  LeaveCriticalSection(&g_lock);
}

// --- Drawing helpers ---
void fill_rect(HDC hdc, const Rect& r, COLORREF c) {
  HBRUSH br = CreateSolidBrush(c);
  RECT rc{r.x, r.y, r.x + r.w, r.y + r.h};
  FillRect(hdc, &rc, br);
  DeleteObject(br);
}

void draw_text(HDC hdc, int x, int y, const char* s, COLORREF c = RGB(230, 230, 235)) {
  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, c);
  TextOutA(hdc, x, y, s, (int)std::strlen(s));
}

void paint(HWND hwnd) {
  PAINTSTRUCT ps;
  HDC hdc = BeginPaint(hwnd, &ps);
  RECT cr;
  GetClientRect(hwnd, &cr);
  int W = cr.right, H = cr.bottom;

  HDC mem = CreateCompatibleDC(hdc);
  HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
  HGDIOBJ old = SelectObject(mem, bmp);

  // scale design → window
  auto sx = [&](int x) { return x * W / kDesignW; };
  auto sy = [&](int y) { return y * H / kDesignH; };
  auto sw = [&](int w) { return std::max(1, w * W / kDesignW); };
  auto sh = [&](int h) { return std::max(1, h * H / kDesignH); };
  auto R = [&](int x, int y, int w, int h) {
    return Rect{sx(x), sy(y), sw(w), sh(h)};
  };

  fill_rect(mem, {0, 0, W, H}, RGB(18, 18, 24));

  // Top bar modes
  const char* modes[] = {"HOME", "PATCH", "OP", "ALG", "FX", "ARP", "SEQ"};
  UiMode mode_ids[] = {UiMode::Home, UiMode::Patch, UiMode::Op, UiMode::Alg,
                       UiMode::Fx, UiMode::Arp, UiMode::Seq};
  for (int i = 0; i < 7; ++i) {
    auto r = R(10 + i * 110, 8, 100, 40);
    bool on = (g_mode == mode_ids[i]);
    fill_rect(mem, r, on ? RGB(60, 140, 220) : RGB(40, 42, 55));
    draw_text(mem, r.x + 18, r.y + 12, modes[i], on ? RGB(255, 255, 255) : RGB(200, 200, 210));
  }

  char info[128];
  EnterCriticalSection(&g_lock);
  std::snprintf(info, sizeof(info), "OCT %+d  |  BPM %.0f  |  ALG %d  |  P%03d %s  |  peak %.2f",
                g_engine.octave(), g_engine.transport().bpm, g_engine.patch().algorithm,
                g_engine.active_preset(), g_engine.patch().name, g_engine.last_peak());
  LeaveCriticalSection(&g_lock);
  draw_text(mem, sx(800), sy(18), info);

  // Center panel
  fill_rect(mem, R(10, 60, 780, 320), RGB(28, 30, 40));
  {
    char line[256];
    EnterCriticalSection(&g_lock);
    auto& p = g_engine.patch();
    switch (g_mode) {
      case UiMode::Home:
        std::snprintf(line, sizeof(line), "FM-1 style synth  |  voices %d  |  play keys / click piano",
                      g_engine.active_voice_count());
        break;
      case UiMode::Patch:
        std::snprintf(line, sizeof(line), "Preset %03d: %s   [ / ] change   Enter save slot",
                      g_engine.active_preset(), p.name);
        break;
      case UiMode::Op:
        std::snprintf(line, sizeof(line), "Operator OP%d   ratio %.2f  level %.2f",
                      g_engine.selected_operator() + 1, p.ops[g_engine.selected_operator()].ratio,
                      p.ops[g_engine.selected_operator()].level);
        break;
      case UiMode::Alg:
        std::snprintf(line, sizeof(line), "Algorithm %d / 32   ( - / = to change )  feedback %.2f",
                      p.algorithm, p.feedback);
        break;
      case UiMode::Fx:
        std::snprintf(line, sizeof(line), "FX  Filt:%d Dist:%d Cho:%d Ph:%d Dly:%d Rev:%d",
                      p.fx.filter_on, p.fx.dist_on, p.fx.chorus_on, p.fx.phaser_on, p.fx.delay_on,
                      p.fx.reverb_on);
        break;
      case UiMode::Arp:
        std::snprintf(line, sizeof(line), "Arp %s  mode %d  rate %.1f Hz  gate %.2f",
                      g_engine.arp().enabled ? "ON" : "OFF", int(g_engine.arp().mode),
                      g_engine.arp().rate_hz, g_engine.arp().gate);
        break;
      case UiMode::Seq:
        std::snprintf(line, sizeof(line), "Seq %s  pat %d  step %d  rec %s",
                      g_engine.transport().seq_playing ? "PLAY" : "STOP",
                      g_engine.transport().pattern, g_engine.transport().step,
                      g_engine.transport().seq_recording ? "ON" : "off");
        break;
    }
    LeaveCriticalSection(&g_lock);
    draw_text(mem, sx(30), sy(80), line);

    // Algorithm dots
    if (g_mode == UiMode::Alg || g_mode == UiMode::Home) {
      for (int a = 0; a < 32; ++a) {
        int col = a % 8, row = a / 8;
        auto r = R(40 + col * 90, 130 + row * 50, 70, 36);
        bool on = false;
        EnterCriticalSection(&g_lock);
        on = (g_engine.patch().algorithm == a + 1);
        LeaveCriticalSection(&g_lock);
        fill_rect(mem, r, on ? RGB(80, 180, 120) : RGB(45, 48, 62));
        char t[8];
        std::snprintf(t, sizeof(t), "%d", a + 1);
        draw_text(mem, r.x + 24, r.y + 10, t);
      }
    }

    // Seq grid
    if (g_mode == UiMode::Seq) {
      EnterCriticalSection(&g_lock);
      auto& pat = g_engine.pattern(g_engine.transport().pattern);
      int cur = g_engine.transport().step;
      for (int s = 0; s < 16; ++s) {
        auto r = R(40 + (s % 8) * 90, 140 + (s / 8) * 90, 70, 70);
        bool has = pat.steps[s].note >= 0;
        bool now = (s == cur) && g_engine.transport().seq_playing;
        fill_rect(mem, r, now ? RGB(220, 160, 40) : (has ? RGB(70, 120, 200) : RGB(45, 48, 62)));
        char t[16];
        if (has) std::snprintf(t, sizeof(t), "%d", pat.steps[s].note);
        else std::snprintf(t, sizeof(t), "-");
        draw_text(mem, r.x + 20, r.y + 25, t);
      }
      LeaveCriticalSection(&g_lock);
    }
  }

  // Knobs
  for (int k = 0; k < 7; ++k) {
    auto r = R(820, 60 + k * 46, 440, 40);
    fill_rect(mem, r, RGB(36, 38, 50));
    float val = 0;
    EnterCriticalSection(&g_lock);
    val = knob_target(k);
    LeaveCriticalSection(&g_lock);
    // normalize bar 0..1 roughly
    float norm = val;
    if (g_mode == UiMode::Op && k == 0) norm = val / 32.0f;
    if (g_mode == UiMode::Home && k == 5) norm = (val - 40.0f) / 200.0f;
    if (g_mode == UiMode::Arp && k == 0) norm = val / 32.0f;
    norm = std::max(0.0f, std::min(1.0f, norm));
    fill_rect(mem, Rect{r.x + 100, r.y + 8, int(r.w * 0.55f * norm), r.h - 16}, RGB(90, 160, 255));
    char lab[64];
    std::snprintf(lab, sizeof(lab), "K%d %s %.2f", k + 1, knob_label(k), val);
    draw_text(mem, r.x + 8, r.y + 12, lab);
  }

  // Function pads
  const char* pads[] = {"ARP", "SEQ", "REC", "PLAY", "HOLD", "POLY", "WRITE", "INIT",
                        "OP-", "OP+", "OCT-", "OCT+"};
  for (int i = 0; i < 12; ++i) {
    auto r = R(10 + (i % 6) * 210, 400 + (i / 6) * 55, 200, 48);
    fill_rect(mem, r, RGB(50, 52, 68));
    draw_text(mem, r.x + 70, r.y + 16, pads[i]);
  }

  // Piano 27 keys
  int pianoY = 520, pianoH = 180, pianoX = 20, pianoW = 1240;
  int white_count = 0;
  for (int i = 0; i < fm1::kPianoKeys; ++i)
    if (!is_black(i)) white_count++;
  int ww = pianoW / std::max(1, white_count);
  int wi = 0;
  // whites
  for (int i = 0; i < fm1::kPianoKeys; ++i) {
    if (is_black(i)) continue;
    auto r = R(pianoX + wi * ww, pianoY, ww - 2, pianoH);
    fill_rect(mem, r, g_piano_down[i] ? RGB(180, 200, 255) : RGB(235, 235, 240));
    draw_text(mem, r.x + 6, r.y + pianoH - 28, "", RGB(20, 20, 20));
    wi++;
  }
  // blacks
  wi = 0;
  for (int i = 0; i < fm1::kPianoKeys; ++i) {
    if (!is_black(i)) {
      wi++;
      continue;
    }
    // place above between whites
    int left_whites = 0;
    for (int j = 0; j < i; ++j)
      if (!is_black(j)) left_whites++;
    auto r = R(pianoX + left_whites * ww - ww / 3, pianoY, ww * 2 / 3, pianoH * 3 / 5);
    fill_rect(mem, r, g_piano_down[i] ? RGB(100, 140, 220) : RGB(25, 25, 30));
  }

  draw_text(mem, sx(20), sy(700),
            "Keys: A W S D... piano | Z/X octave | [ ] preset | Space panic | F1-F7 modes");

  BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
  SelectObject(mem, old);
  DeleteObject(bmp);
  DeleteDC(mem);
  EndPaint(hwnd, &ps);
}

int hit_piano(int px, int py, int W, int H) {
  auto sx = [&](int x) { return x * W / kDesignW; };
  auto sy = [&](int y) { return y * H / kDesignH; };
  auto sw = [&](int w) { return std::max(1, w * W / kDesignW); };
  auto sh = [&](int h) { return std::max(1, h * H / kDesignH); };
  int pianoY = sy(520), pianoH = sh(180), pianoX = sx(20), pianoW = sw(1240);
  if (py < pianoY || py > pianoY + pianoH) return -1;

  int white_count = 0;
  for (int i = 0; i < fm1::kPianoKeys; ++i)
    if (!is_black(i)) white_count++;
  int ww = pianoW / std::max(1, white_count);

  // blacks first
  for (int i = 0; i < fm1::kPianoKeys; ++i) {
    if (!is_black(i)) continue;
    int left_whites = 0;
    for (int j = 0; j < i; ++j)
      if (!is_black(j)) left_whites++;
    int x = pianoX + left_whites * ww - ww / 3;
    int w = ww * 2 / 3;
    int h = pianoH * 3 / 5;
    if (px >= x && px < x + w && py >= pianoY && py < pianoY + h) return i;
  }
  int wi = 0;
  for (int i = 0; i < fm1::kPianoKeys; ++i) {
    if (is_black(i)) continue;
    int x = pianoX + wi * ww;
    if (px >= x && px < x + ww - 2 && py >= pianoY && py < pianoY + pianoH) return i;
    wi++;
  }
  return -1;
}

void handle_pad(int index) {
  EnterCriticalSection(&g_lock);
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
  LeaveCriticalSection(&g_lock);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_PAINT:
      paint(hwnd);
      return 0;
    case WM_TIMER:
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_LBUTTONDOWN: {
      int x = LOWORD(lParam), y = HIWORD(lParam);
      RECT cr;
      GetClientRect(hwnd, &cr);
      int W = cr.right, H = cr.bottom;
      auto sx = [&](int v) { return v * W / kDesignW; };
      auto sy = [&](int v) { return v * H / kDesignH; };
      auto sw = [&](int v) { return std::max(1, v * W / kDesignW); };
      auto sh = [&](int v) { return std::max(1, v * H / kDesignH); };

      // modes
      for (int i = 0; i < 7; ++i) {
        Rect r{sx(10 + i * 110), sy(8), sw(100), sh(40)};
        if (r.hit(x, y)) {
          g_mode = UiMode(i);
          InvalidateRect(hwnd, nullptr, FALSE);
          return 0;
        }
      }
      // knobs
      for (int k = 0; k < 7; ++k) {
        Rect r{sx(820), sy(60 + k * 46), sw(440), sh(40)};
        if (r.hit(x, y)) {
          g_drag_knob = k;
          g_drag_last_y = y;
          SetCapture(hwnd);
          return 0;
        }
      }
      // pads
      for (int i = 0; i < 12; ++i) {
        Rect r{sx(10 + (i % 6) * 210), sy(400 + (i / 6) * 55), sw(200), sh(48)};
        if (r.hit(x, y)) {
          handle_pad(i);
          InvalidateRect(hwnd, nullptr, FALSE);
          return 0;
        }
      }
      // alg grid
      if (g_mode == UiMode::Alg || g_mode == UiMode::Home) {
        for (int a = 0; a < 32; ++a) {
          int col = a % 8, row = a / 8;
          Rect r{sx(40 + col * 90), sy(130 + row * 50), sw(70), sh(36)};
          if (r.hit(x, y)) {
            EnterCriticalSection(&g_lock);
            g_engine.set_algorithm(a + 1);
            LeaveCriticalSection(&g_lock);
            return 0;
          }
        }
      }
      // piano
      int pk = hit_piano(x, y, W, H);
      if (pk >= 0) {
        g_piano_down[pk] = true;
        note_from_key_index(pk, true);
      }
      return 0;
    }
    case WM_MOUSEMOVE:
      if (g_drag_knob >= 0 && (wParam & MK_LBUTTON)) {
        int y = HIWORD(lParam);
        float dy = float(g_drag_last_y - y) * 0.01f;
        g_drag_last_y = y;
        adjust_knob(g_drag_knob, dy);
      }
      return 0;
    case WM_LBUTTONUP: {
      if (g_drag_knob >= 0) {
        g_drag_knob = -1;
        ReleaseCapture();
      }
      for (int i = 0; i < fm1::kPianoKeys; ++i) {
        if (g_piano_down[i]) {
          g_piano_down[i] = false;
          note_from_key_index(i, false);
        }
      }
      return 0;
    }
    case WM_KEYDOWN:
      if (wParam == VK_SPACE) {
        EnterCriticalSection(&g_lock);
        g_engine.all_notes_off();
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      if (wParam >= VK_F1 && wParam <= VK_F7) {
        g_mode = UiMode(wParam - VK_F1);
        return 0;
      }
      if (wParam == 'Z') {
        EnterCriticalSection(&g_lock);
        g_engine.octave_down();
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      if (wParam == 'X') {
        EnterCriticalSection(&g_lock);
        g_engine.octave_up();
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      if (wParam == VK_OEM_4) { // [
        EnterCriticalSection(&g_lock);
        g_engine.load_preset((g_engine.active_preset() + fm1::kNumPresets - 1) % fm1::kNumPresets);
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      if (wParam == VK_OEM_6) { // ]
        EnterCriticalSection(&g_lock);
        g_engine.load_preset((g_engine.active_preset() + 1) % fm1::kNumPresets);
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      if (wParam == VK_OEM_MINUS) {
        EnterCriticalSection(&g_lock);
        g_engine.set_algorithm(g_engine.patch().algorithm - 1);
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      if (wParam == VK_OEM_PLUS) {
        EnterCriticalSection(&g_lock);
        g_engine.set_algorithm(g_engine.patch().algorithm + 1);
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      if (wParam == VK_RETURN) {
        EnterCriticalSection(&g_lock);
        g_engine.save_preset(g_engine.active_preset());
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      if (!g_key_down[wParam & 0xFF]) {
        int st = qwerty_to_semitone(wParam);
        if (st >= 0) {
          g_key_down[wParam & 0xFF] = true;
          int note = fm1::kBaseMidiNote + g_engine.octave() * 12 + st;
          EnterCriticalSection(&g_lock);
          g_engine.note_on(note, 0.9f);
          LeaveCriticalSection(&g_lock);
        }
      }
      return 0;
    case WM_KEYUP: {
      g_key_down[wParam & 0xFF] = false;
      int st = qwerty_to_semitone(wParam);
      if (st >= 0) {
        int note = fm1::kBaseMidiNote + g_engine.octave() * 12 + st;
        EnterCriticalSection(&g_lock);
        g_engine.note_off(note);
        LeaveCriticalSection(&g_lock);
      }
      return 0;
    }
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProc(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nShow) {
  InitializeCriticalSection(&g_lock);
  g_engine.set_sample_rate(fm1::kSampleRate);
  g_engine.set_max_voices(fm1::kDefaultVoices);

  ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
  cfg.playback.format = ma_format_f32;
  cfg.playback.channels = 2;
  cfg.sampleRate = fm1::kSampleRate;
  cfg.dataCallback = audio_callback;
  cfg.periodSizeInFrames = fm1::kBlockSize;

  if (ma_device_init(nullptr, &cfg, &g_device) != MA_SUCCESS) {
    MessageBoxA(nullptr, "Failed to open audio device", "FM1", MB_OK);
    return 1;
  }
  ma_device_start(&g_device);

  WNDCLASSA wc{};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = hInst;
  wc.lpszClassName = "Tab5FM1Desktop";
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
  RegisterClassA(&wc);

  HWND hwnd = CreateWindowA("Tab5FM1Desktop", "Tab5 FM-1 Emulator (Desktop Mock)",
                            WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 1280,
                            760, nullptr, nullptr, hInst, nullptr);
  SetTimer(hwnd, 1, 33, nullptr);
  ShowWindow(hwnd, nShow);

  MSG msg;
  while (GetMessage(&msg, nullptr, 0, 0)) {
    TranslateMessage(&msg);
    DispatchMessage(&msg);
  }

  ma_device_uninit(&g_device);
  DeleteCriticalSection(&g_lock);
  return 0;
}

// Also provide main for non-WIN32 subsystem builds
int main() {
  return WinMain(GetModuleHandle(nullptr), nullptr, GetCommandLineA(), SW_SHOW);
}
