// Tab5 Granular Synth — desktop mock (shared gran engine + miniaudio)
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include "gran/engine.hpp"
#include "gran/buffers.hpp"

#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>

namespace {

gran::Engine g_engine;
ma_device g_device;
CRITICAL_SECTION g_lock;

enum class UiMode : int { Home, Grain, Env, Buf, Fx, Bank };
UiMode g_mode = UiMode::Home;
bool g_key_down[256]{};
bool g_piano_down[gran::kPianoKeys]{};
int g_drag_knob = -1;
int g_drag_last_y = 0;
char g_status[128] = "Granular v1 — A-L piano, F1-F6 modes, Space=panic";

const int kDesignW = 1280, kDesignH = 720;

struct Rect {
  int x, y, w, h;
  bool hit(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

bool is_black(int semi) {
  int n = semi % 12;
  return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

int qwerty_to_semitone(WPARAM vk) {
  switch (vk) {
    case 'A': return 0; case 'W': return 1; case 'S': return 2; case 'E': return 3;
    case 'D': return 4; case 'F': return 5; case 'T': return 6; case 'G': return 7;
    case 'Y': return 8; case 'H': return 9; case 'U': return 10; case 'J': return 11;
    case 'K': return 12; case 'O': return 13; case 'L': return 14; case 'P': return 15;
    case VK_OEM_1: return 16; case VK_OEM_7: return 17;
    default: return -1;
  }
}

void audio_callback(ma_device*, void* output, const void*, ma_uint32 frame_count) {
  float* out = reinterpret_cast<float*>(output);
  EnterCriticalSection(&g_lock);
  ma_uint32 done = 0;
  while (done < frame_count) {
    int n = int(frame_count - done);
    if (n > gran::kBlockSize) n = gran::kBlockSize;
    g_engine.render(out + done * 2, n);
    done += n;
  }
  LeaveCriticalSection(&g_lock);
}

void note_from_key_index(int key_index, bool on) {
  if (key_index < 0 || key_index >= gran::kPianoKeys) return;
  int note = gran::kBaseMidiNote + g_engine.octave() * 12 + key_index;
  EnterCriticalSection(&g_lock);
  if (on) g_engine.note_on(note, 0.9f);
  else g_engine.note_off(note);
  LeaveCriticalSection(&g_lock);
}

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

const char* mode_name(UiMode m) {
  switch (m) {
    case UiMode::Home: return "HOME";
    case UiMode::Grain: return "GRAIN";
    case UiMode::Env: return "ENV";
    case UiMode::Buf: return "BUF";
    case UiMode::Fx: return "FX";
    case UiMode::Bank: return "BANK";
  }
  return "?";
}

void knob_labels(UiMode m, const char* out[7]) {
  switch (m) {
    case UiMode::Home:
      out[0] = "Level"; out[1] = "Density"; out[2] = "Size"; out[3] = "Pos";
      out[4] = "Pitch"; out[5] = "Cut"; out[6] = "RevMix";
      break;
    case UiMode::Grain:
      out[0] = "Pos"; out[1] = "Size"; out[2] = "Density"; out[3] = "Spray";
      out[4] = "Pitch"; out[5] = "PSpry"; out[6] = "Reverse";
      break;
    case UiMode::Env:
      out[0] = "Attack"; out[1] = "Decay"; out[2] = "Sustain"; out[3] = "Release";
      out[4] = "Level"; out[5] = "PanSpr"; out[6] = "-";
      break;
    case UiMode::Buf:
      out[0] = "Buffer"; out[1] = "Pos"; out[2] = "Size"; out[3] = "Density";
      out[4] = "-"; out[5] = "-"; out[6] = "-";
      break;
    case UiMode::Fx:
      out[0] = "Cutoff"; out[1] = "Reso"; out[2] = "Drive"; out[3] = "DlyT";
      out[4] = "DlyMix"; out[5] = "RevSize"; out[6] = "RevMix";
      break;
    case UiMode::Bank:
      out[0] = "Slot"; out[1] = "-"; out[2] = "-"; out[3] = "-";
      out[4] = "-"; out[5] = "-"; out[6] = "-";
      break;
  }
}

float get_knob(int k) {
  auto& p = g_engine.patch();
  switch (g_mode) {
    case UiMode::Home:
      switch (k) {
        case 0: return p.master_level;
        case 1: return p.grain.density / 80.f;
        case 2: return (p.grain.grain_size_ms - 5.f) / 195.f;
        case 3: return p.grain.position;
        case 4: return (std::log2(std::max(0.25f, p.grain.pitch)) + 2.f) / 4.f;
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
        case 4: return (std::log2(std::max(0.25f, p.grain.pitch)) + 2.f) / 4.f;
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
      if (k == 0) return float(g_engine.active_preset()) / float(gran::kNumPresets - 1);
      return 0.f;
  }
  return 0.f;
}

void set_knob(int k, float v) {
  v = clampf(v, 0.f, 1.f);
  auto& p = g_engine.patch();
  switch (g_mode) {
    case UiMode::Home:
      switch (k) {
        case 0: p.master_level = v; break;
        case 1: p.grain.density = 0.5f + v * 79.5f; break;
        case 2: p.grain.grain_size_ms = 5.f + v * 195.f; break;
        case 3: p.grain.position = v; break;
        case 4: p.grain.pitch = std::pow(2.f, v * 4.f - 2.f); break;
        case 5: p.fx.cutoff = v; break;
        case 6: p.fx.reverb_mix = v; p.fx.reverb_on = v > 0.01f; break;
      }
      break;
    case UiMode::Grain:
      switch (k) {
        case 0: p.grain.position = v; break;
        case 1: p.grain.grain_size_ms = 5.f + v * 195.f; break;
        case 2: p.grain.density = 0.5f + v * 79.5f; break;
        case 3: p.grain.spray = v; break;
        case 4: p.grain.pitch = std::pow(2.f, v * 4.f - 2.f); break;
        case 5: p.grain.pitch_spray = v; break;
        case 6: p.grain.reverse = v; break;
      }
      break;
    case UiMode::Env:
      switch (k) {
        case 0: p.env.attack = 0.001f + v * 1.5f; break;
        case 1: p.env.decay = 0.001f + v * 1.5f; break;
        case 2: p.env.sustain = v; break;
        case 3: p.env.release = 0.01f + v * 2.f; break;
        case 4: p.master_level = v; break;
        case 5: p.grain.pan_spread = v; break;
      }
      break;
    case UiMode::Buf:
      switch (k) {
        case 0: p.grain.buffer_id = uint8_t(v * (gran::kNumBuffers - 1) + 0.5f); break;
        case 1: p.grain.position = v; break;
        case 2: p.grain.grain_size_ms = 5.f + v * 195.f; break;
        case 3: p.grain.density = 0.5f + v * 79.5f; break;
      }
      break;
    case UiMode::Fx:
      switch (k) {
        case 0: p.fx.cutoff = v; p.fx.filter_on = true; break;
        case 1: p.fx.resonance = v; break;
        case 2: p.fx.drive = v; p.fx.drive_on = v > 0.02f; break;
        case 3: p.fx.delay_time = v * 0.4f; p.fx.delay_on = true; break;
        case 4: p.fx.delay_mix = v; p.fx.delay_on = v > 0.01f; break;
        case 5: p.fx.reverb_size = v; break;
        case 6: p.fx.reverb_mix = v; p.fx.reverb_on = v > 0.01f; break;
      }
      break;
    case UiMode::Bank:
      if (k == 0) {
        int slot = int(v * (gran::kNumPresets - 1) + 0.5f);
        g_engine.load_preset(slot);
      }
      break;
  }
}

void paint(HWND hwnd, HDC hdc) {
  RECT rc;
  GetClientRect(hwnd, &rc);
  int W = rc.right, H = rc.bottom;
  HDC mem = CreateCompatibleDC(hdc);
  HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
  HGDIOBJ old = SelectObject(mem, bmp);

  HBRUSH bg = CreateSolidBrush(RGB(18, 18, 24));
  FillRect(mem, &rc, bg);
  DeleteObject(bg);

  SetBkMode(mem, TRANSPARENT);
  SetTextColor(mem, RGB(230, 230, 240));

  // modes
  const int nmodes = 6;
  int mw = W / nmodes;
  for (int i = 0; i < nmodes; ++i) {
    UiMode m = UiMode(i);
    bool on = g_mode == m;
    HBRUSH b = CreateSolidBrush(on ? RGB(40, 120, 200) : RGB(40, 42, 55));
    RECT r{i * mw + 2, 4, (i + 1) * mw - 2, 36};
    FillRect(mem, &r, b);
    DeleteObject(b);
    DrawTextA(mem, mode_name(m), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  }

  // info
  char info[192];
  EnterCriticalSection(&g_lock);
  int oct = g_engine.octave();
  int pr = g_engine.active_preset();
  int vox = g_engine.active_voice_count();
  int grn = g_engine.active_grain_count();
  char name[16];
  std::memcpy(name, g_engine.patch().name, 15);
  name[15] = 0;
  int bufid = g_engine.patch().grain.buffer_id;
  float peak = g_engine.last_peak();
  LeaveCriticalSection(&g_lock);

  std::snprintf(info, sizeof(info), "OCT%+d  P%02d %s  buf:%s  vox%d grn%d  peak%.2f  |  %s",
                oct, pr, name, gran::buffer_name(bufid), vox, grn, peak, g_status);
  TextOutA(mem, 8, 44, info, (int)std::strlen(info));

  // center panel: scope + waveform
  int centerW = W * 3 / 5;
  int knobX = centerW + 10;
  RECT panel{8, 68, centerW - 8, H - 200};
  HBRUSH pb = CreateSolidBrush(RGB(28, 30, 42));
  FillRect(mem, &panel, pb);
  DeleteObject(pb);

  EnterCriticalSection(&g_lock);
  const float* scope = g_engine.scope();
  const float* wave = g_engine.bank().buffer(g_engine.patch().grain.buffer_id);
  int wlen = g_engine.bank().length;
  float pos = g_engine.patch().grain.position;
  LeaveCriticalSection(&g_lock);

  // waveform
  int wx0 = 20, wy0 = 90, ww = centerW - 50, wh = 80;
  HPEN pen = CreatePen(PS_SOLID, 1, RGB(100, 180, 255));
  HGDIOBJ oldpen = SelectObject(mem, pen);
  if (wave && wlen > 1) {
    MoveToEx(mem, wx0, wy0 + wh / 2, nullptr);
    for (int x = 0; x < ww; ++x) {
      int si = int(float(x) / float(ww) * float(wlen - 1));
      int y = wy0 + wh / 2 - int(wave[si] * (wh / 2 - 2));
      LineTo(mem, wx0 + x, y);
    }
    // position marker
    int px = wx0 + int(pos * ww);
    HPEN rp = CreatePen(PS_SOLID, 2, RGB(255, 120, 80));
    SelectObject(mem, rp);
    MoveToEx(mem, px, wy0, nullptr);
    LineTo(mem, px, wy0 + wh);
    SelectObject(mem, pen);
    DeleteObject(rp);
  }

  // scope bars
  int sx0 = 20, sy0 = 190, sh = 60;
  HBRUSH sb = CreateSolidBrush(RGB(80, 200, 140));
  for (int i = 0; i < gran::kScopeBins; ++i) {
    int bh = int(clampf(scope[i], 0.f, 1.f) * sh);
    RECT br{sx0 + i * 14, sy0 + sh - bh, sx0 + i * 14 + 10, sy0 + sh};
    FillRect(mem, &br, sb);
  }
  DeleteObject(sb);

  // patch summary text
  char sum[256];
  EnterCriticalSection(&g_lock);
  auto& p = g_engine.patch();
  std::snprintf(sum, sizeof(sum),
                "density %.0f  size %.0fms  pos %.2f  pitch %.2f  spray %.2f  rev %.0f%%",
                p.grain.density, p.grain.grain_size_ms, p.grain.position, p.grain.pitch,
                p.grain.spray, p.grain.reverse * 100.f);
  LeaveCriticalSection(&g_lock);
  TextOutA(mem, 20, 270, sum, (int)std::strlen(sum));

  SelectObject(mem, oldpen);
  DeleteObject(pen);

  // knobs
  const char* labels[7];
  knob_labels(g_mode, labels);
  for (int k = 0; k < 7; ++k) {
    float val = 0.f;
    EnterCriticalSection(&g_lock);
    val = get_knob(k);
    LeaveCriticalSection(&g_lock);
    int y = 64 + k * 48;
    int kw = W - knobX - 12;
    RECT kr{knobX, y, knobX + kw, y + 40};
    HBRUSH kb = CreateSolidBrush(RGB(36, 38, 50));
    FillRect(mem, &kr, kb);
    DeleteObject(kb);
    TextOutA(mem, knobX + 8, y + 4, labels[k], (int)std::strlen(labels[k]));
    int barw = int((kw - 16) * clampf(val, 0.f, 1.f));
    RECT bar{knobX + 8, y + 24, knobX + 8 + std::max(2, barw), y + 32};
    HBRUSH bb = CreateSolidBrush(RGB(90, 160, 255));
    FillRect(mem, &bar, bb);
    DeleteObject(bb);
  }

  // pads
  const char* pads[] = {"INIT", "SAVE", "POLY", "PREV", "NEXT", "BUF-",
                        "BUF+", "OCT-", "OCT+", "PANIC", "MONO", "LOAD"};
  int padY = H - 190;
  int pw = W / 6;
  for (int i = 0; i < 12; ++i) {
    int x = (i % 6) * pw + 4;
    int y = padY + (i / 6) * 40;
    RECT pr{x, y, x + pw - 8, y + 34};
    HBRUSH b = CreateSolidBrush(RGB(50, 52, 68));
    FillRect(mem, &pr, b);
    DeleteObject(b);
    DrawTextA(mem, pads[i], -1, &pr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  }

  // piano
  int pianoY = H - 110;
  int white_count = 0;
  for (int j = 0; j < gran::kPianoKeys; ++j)
    if (!is_black(j)) white_count++;
  int ww_key = (W - 16) / std::max(1, white_count);
  if (ww_key < 4) ww_key = 4;

  int wi = 0;
  for (int i = 0; i < gran::kPianoKeys; ++i) {
    if (is_black(i)) continue;
    int x = 8 + wi * ww_key;
    bool down = g_piano_down[i];
    HBRUSH b = CreateSolidBrush(down ? RGB(180, 200, 255) : RGB(240, 240, 245));
    RECT kr{x, pianoY, x + ww_key - 2, H - 8};
    FillRect(mem, &kr, b);
    DeleteObject(b);
    FrameRect(mem, &kr, (HBRUSH)GetStockObject(BLACK_BRUSH));
    ++wi;
  }
  wi = 0;
  for (int i = 0; i < gran::kPianoKeys; ++i) {
    if (!is_black(i)) {
      ++wi;
      continue;
    }
    int prev_white = wi - 1;
    if (prev_white < 0) continue;
    int x = 8 + prev_white * ww_key + ww_key * 2 / 3;
    int bw = ww_key * 2 / 3;
    bool down = g_piano_down[i];
    HBRUSH b = CreateSolidBrush(down ? RGB(80, 100, 160) : RGB(30, 30, 36));
    RECT kr{x, pianoY, x + bw, pianoY + 70};
    FillRect(mem, &kr, b);
    DeleteObject(b);
  }

  BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
  SelectObject(mem, old);
  DeleteObject(bmp);
  DeleteDC(mem);
}

int hit_mode(int x, int y, int W) {
  if (y > 40) return -1;
  int mw = W / 6;
  return x / mw;
}

int hit_knob(int x, int y, int W, int /*H*/) {
  int centerW = W * 3 / 5;
  int knobX = centerW + 10;
  if (x < knobX) return -1;
  for (int k = 0; k < 7; ++k) {
    int ky = 64 + k * 48;
    if (y >= ky && y < ky + 40) return k;
  }
  return -1;
}

int hit_pad(int x, int y, int W, int H) {
  int padY = H - 190;
  if (y < padY || y > padY + 80) return -1;
  int pw = W / 6;
  int col = x / pw;
  int row = (y - padY) / 40;
  if (col < 0 || col > 5 || row < 0 || row > 1) return -1;
  return row * 6 + col;
}

int hit_piano(int x, int y, int W, int H) {
  int pianoY = H - 110;
  if (y < pianoY) return -1;
  int white_count = 0;
  for (int j = 0; j < gran::kPianoKeys; ++j)
    if (!is_black(j)) white_count++;
  int ww = (W - 16) / std::max(1, white_count);

  // black first
  int wi = 0;
  for (int i = 0; i < gran::kPianoKeys; ++i) {
    if (!is_black(i)) {
      ++wi;
      continue;
    }
    int prev_white = wi - 1;
    if (prev_white < 0) continue;
    int bx = 8 + prev_white * ww + ww * 2 / 3;
    int bw = ww * 2 / 3;
    if (x >= bx && x < bx + bw && y < pianoY + 70) return i;
  }
  wi = 0;
  for (int i = 0; i < gran::kPianoKeys; ++i) {
    if (is_black(i)) continue;
    int kx = 8 + wi * ww;
    if (x >= kx && x < kx + ww - 2) return i;
    ++wi;
  }
  return -1;
}

void do_pad(int id) {
  EnterCriticalSection(&g_lock);
  switch (id) {
    case 0: // INIT
      g_engine.init_patch();
      std::snprintf(g_status, sizeof(g_status), "INIT patch");
      break;
    case 1: // SAVE
      g_engine.save_preset(g_engine.active_preset());
      std::snprintf(g_status, sizeof(g_status), "Saved P%02d", g_engine.active_preset());
      break;
    case 2: // POLY
      g_engine.set_play_mode(gran::PlayMode::Poly);
      std::snprintf(g_status, sizeof(g_status), "POLY");
      break;
    case 3: // PREV
      g_engine.load_preset((g_engine.active_preset() + gran::kNumPresets - 1) % gran::kNumPresets);
      break;
    case 4: // NEXT
      g_engine.load_preset((g_engine.active_preset() + 1) % gran::kNumPresets);
      break;
    case 5: // BUF-
      g_engine.patch().grain.buffer_id =
          uint8_t((g_engine.patch().grain.buffer_id + gran::kNumBuffers - 1) % gran::kNumBuffers);
      break;
    case 6: // BUF+
      g_engine.patch().grain.buffer_id =
          uint8_t((g_engine.patch().grain.buffer_id + 1) % gran::kNumBuffers);
      break;
    case 7: g_engine.octave_down(); break;
    case 8: g_engine.octave_up(); break;
    case 9: // PANIC
      g_engine.all_notes_off();
      std::snprintf(g_status, sizeof(g_status), "PANIC");
      break;
    case 10: // MONO
      g_engine.set_play_mode(gran::PlayMode::Mono);
      std::snprintf(g_status, sizeof(g_status), "MONO");
      break;
    case 11: // LOAD
      g_engine.load_preset(g_engine.active_preset());
      std::snprintf(g_status, sizeof(g_status), "Loaded P%02d", g_engine.active_preset());
      break;
  }
  LeaveCriticalSection(&g_lock);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC hdc = BeginPaint(hwnd, &ps);
      paint(hwnd, hdc);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_TIMER:
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_LBUTTONDOWN: {
      int x = LOWORD(lParam), y = HIWORD(lParam);
      RECT rc;
      GetClientRect(hwnd, &rc);
      int m = hit_mode(x, y, rc.right);
      if (m >= 0 && m < 6) {
        g_mode = UiMode(m);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      int k = hit_knob(x, y, rc.right, rc.bottom);
      if (k >= 0) {
        g_drag_knob = k;
        g_drag_last_y = y;
        SetCapture(hwnd);
        return 0;
      }
      int pad = hit_pad(x, y, rc.right, rc.bottom);
      if (pad >= 0) {
        do_pad(pad);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      int pk = hit_piano(x, y, rc.right, rc.bottom);
      if (pk >= 0) {
        g_piano_down[pk] = true;
        note_from_key_index(pk, true);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (g_drag_knob >= 0 && (wParam & MK_LBUTTON)) {
        int y = HIWORD(lParam);
        float dy = float(g_drag_last_y - y) * 0.008f;
        g_drag_last_y = y;
        EnterCriticalSection(&g_lock);
        float v = get_knob(g_drag_knob) + dy;
        set_knob(g_drag_knob, v);
        LeaveCriticalSection(&g_lock);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (g_drag_knob >= 0) {
        g_drag_knob = -1;
        ReleaseCapture();
      }
      for (int i = 0; i < gran::kPianoKeys; ++i) {
        if (g_piano_down[i]) {
          g_piano_down[i] = false;
          note_from_key_index(i, false);
        }
      }
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_KEYDOWN: {
      if (wParam < 256 && g_key_down[wParam]) return 0;
      if (wParam < 256) g_key_down[wParam] = true;
      if (wParam == VK_SPACE) {
        EnterCriticalSection(&g_lock);
        g_engine.all_notes_off();
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      if (wParam >= VK_F1 && wParam <= VK_F6) {
        g_mode = UiMode(wParam - VK_F1);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      if (wParam == VK_OEM_MINUS || wParam == VK_SUBTRACT) {
        EnterCriticalSection(&g_lock);
        g_engine.octave_down();
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      if (wParam == VK_OEM_PLUS || wParam == VK_ADD) {
        EnterCriticalSection(&g_lock);
        g_engine.octave_up();
        LeaveCriticalSection(&g_lock);
        return 0;
      }
      int semi = qwerty_to_semitone(wParam);
      if (semi >= 0 && semi < gran::kPianoKeys) {
        g_piano_down[semi] = true;
        note_from_key_index(semi, true);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }
    case WM_KEYUP: {
      if (wParam < 256) g_key_down[wParam] = false;
      int semi = qwerty_to_semitone(wParam);
      if (semi >= 0 && semi < gran::kPianoKeys) {
        g_piano_down[semi] = false;
        note_from_key_index(semi, false);
        InvalidateRect(hwnd, nullptr, FALSE);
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
  g_engine.set_max_voices(6);
  g_engine.load_preset(1);

  ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
  cfg.playback.format = ma_format_f32;
  cfg.playback.channels = 2;
  cfg.sampleRate = gran::kSampleRate;
  cfg.dataCallback = audio_callback;
  cfg.periodSizeInFrames = gran::kBlockSize;

  if (ma_device_init(nullptr, &cfg, &g_device) != MA_SUCCESS) {
    MessageBoxA(nullptr, "miniaudio init failed", "gran", MB_OK);
    return 1;
  }
  ma_device_start(&g_device);

  WNDCLASSA wc{};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = hInst;
  wc.lpszClassName = "GranDesktop";
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
  RegisterClassA(&wc);

  HWND hwnd = CreateWindowExA(0, "GranDesktop", "Tab5 Granular Synth",
                              WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                              kDesignW + 16, kDesignH + 40, nullptr, nullptr, hInst, nullptr);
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
