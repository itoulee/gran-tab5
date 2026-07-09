#include "gran/engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>

#if defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace gran {

namespace {

void* large_alloc(size_t n) {
#if defined(ESP_PLATFORM)
  void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = heap_caps_malloc(n, MALLOC_CAP_8BIT);
  return p;
#else
  return std::malloc(n);
#endif
}

void large_free(void* p) {
  if (!p) return;
#if defined(ESP_PLATFORM)
  heap_caps_free(p);
#else
  std::free(p);
#endif
}

inline float clampf(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

inline float midi_to_ratio(int note) {
  // Map MIDI relative to C4 (60) → playback rate for buffers tuned ~ near C
  return std::pow(2.f, float(note - 60) / 12.f);
}

inline float hann(float x) {
  // x in 0..1
  if (x <= 0.f || x >= 1.f) return 0.f;
  return 0.5f - 0.5f * std::cos(2.f * float(M_PI) * x);
}

} // namespace

Engine::Engine() {
  bank_.allocate();
  bank_.generate_all(sample_rate_);

  presets_ = static_cast<Patch*>(large_alloc(sizeof(Patch) * kNumPresets));
  delay_l_ = static_cast<float*>(large_alloc(sizeof(float) * kDelayMax));
  delay_r_ = static_cast<float*>(large_alloc(sizeof(float) * kDelayMax));

  if (presets_) {
    build_factory_bank(presets_, kNumPresets);
    patch_ = presets_[0];
  } else {
    init_default_patch(patch_);
  }
  if (delay_l_) std::memset(delay_l_, 0, sizeof(float) * kDelayMax);
  if (delay_r_) std::memset(delay_r_, 0, sizeof(float) * kDelayMax);
}

Engine::~Engine() {
  large_free(presets_);
  large_free(delay_l_);
  large_free(delay_r_);
  presets_ = nullptr;
  delay_l_ = delay_r_ = nullptr;
  bank_.free();
}

void Engine::set_sample_rate(int sr) {
  if (sr < 8000) sr = 8000;
  if (sr > 96000) sr = 96000;
  if (sr == sample_rate_) return;
  sample_rate_ = sr;
  bank_.generate_all(sample_rate_);
}

void Engine::set_max_voices(int n) {
  if (n < 1) n = 1;
  if (n > kMaxVoices) n = kMaxVoices;
  max_voices_ = n;
}

void Engine::set_patch(const Patch& p) { patch_ = p; }

void Engine::init_patch() { init_default_patch(patch_); }

void Engine::load_preset(int index) {
  if (!presets_ || index < 0 || index >= kNumPresets) return;
  active_preset_ = index;
  patch_ = presets_[index];
}

void Engine::save_preset(int index) {
  if (!presets_ || index < 0 || index >= kNumPresets) return;
  presets_[index] = patch_;
  active_preset_ = index;
}

const Patch& Engine::preset(int index) const {
  static Patch dummy;
  if (!presets_ || index < 0 || index >= kNumPresets) return dummy;
  return presets_[index];
}

int Engine::active_voice_count() const {
  int n = 0;
  for (int i = 0; i < max_voices_; ++i)
    if (voices_[i].active) ++n;
  return n;
}

int Engine::active_grain_count() const {
  int n = 0;
  for (int i = 0; i < kMaxGrains; ++i)
    if (grains_[i].active) ++n;
  return n;
}

float Engine::frand() {
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return float(rng_ & 0xFFFFFF) / float(0x1000000);
}

float Engine::read_buffer(int id, float pos) const {
  const float* buf = bank_.buffer(id);
  if (!buf) return 0.f;
  int n = bank_.length;
  if (n < 2) return 0.f;
  // wrap
  while (pos < 0.f) pos += float(n);
  while (pos >= float(n)) pos -= float(n);
  int i0 = int(pos);
  int i1 = i0 + 1;
  if (i1 >= n) i1 = 0;
  float frac = pos - float(i0);
  return buf[i0] + (buf[i1] - buf[i0]) * frac;
}

void Engine::start_voice(Voice& v, int note, float vel) {
  v.active = true;
  v.releasing = false;
  v.note = note;
  v.velocity = clampf(vel, 0.f, 1.f);
  v.age = age_counter_++;
  v.eg = 0.f;
  v.eg_stage = 0;
  // Fire first grain immediately so low density still responds
  v.spawn_accum = 1.f;
}

void Engine::release_voice(Voice& v) {
  if (!v.active) return;
  v.releasing = true;
  v.eg_stage = 3;
}

void Engine::steal_voice() {
  int oldest = -1;
  uint32_t age = 0xFFFFFFFFu;
  for (int i = 0; i < max_voices_; ++i) {
    if (!voices_[i].active) {
      oldest = i;
      break;
    }
    if (voices_[i].age < age) {
      age = voices_[i].age;
      oldest = i;
    }
  }
  if (oldest >= 0) {
    voices_[oldest].active = false;
    voices_[oldest].eg = 0.f;
  }
}

void Engine::note_on(int midi_note, float velocity) {
  if (play_mode_ == PlayMode::Mono) {
    for (int i = 0; i < max_voices_; ++i) {
      if (voices_[i].active) release_voice(voices_[i]);
    }
  } else {
    // retrigger same note
    for (int i = 0; i < max_voices_; ++i) {
      if (voices_[i].active && voices_[i].note == midi_note && !voices_[i].releasing) {
        start_voice(voices_[i], midi_note, velocity);
        return;
      }
    }
  }

  int free_i = -1;
  for (int i = 0; i < max_voices_; ++i) {
    if (!voices_[i].active) {
      free_i = i;
      break;
    }
  }
  if (free_i < 0) {
    steal_voice();
    for (int i = 0; i < max_voices_; ++i) {
      if (!voices_[i].active) {
        free_i = i;
        break;
      }
    }
  }
  if (free_i >= 0) start_voice(voices_[free_i], midi_note, velocity);
}

void Engine::note_off(int midi_note) {
  for (int i = 0; i < max_voices_; ++i) {
    if (voices_[i].active && voices_[i].note == midi_note && !voices_[i].releasing)
      release_voice(voices_[i]);
  }
}

void Engine::all_notes_off() {
  for (int i = 0; i < max_voices_; ++i) {
    voices_[i].active = false;
    voices_[i].eg = 0.f;
  }
  for (int i = 0; i < kMaxGrains; ++i) grains_[i].active = false;
}

void Engine::tick_voice_eg(Voice& v, float dt) {
  const EnvParams& e = patch_.env;
  switch (v.eg_stage) {
    case 0: { // attack
      float a = std::max(0.001f, e.attack);
      v.eg += dt / a;
      if (v.eg >= 1.f) {
        v.eg = 1.f;
        v.eg_stage = 1;
      }
      break;
    }
    case 1: { // decay
      float d = std::max(0.001f, e.decay);
      v.eg += (e.sustain - v.eg) * (dt / d) * 4.f;
      if (std::fabs(v.eg - e.sustain) < 0.01f) {
        v.eg = e.sustain;
        v.eg_stage = 2;
      }
      break;
    }
    case 2: // sustain
      v.eg = e.sustain;
      break;
    case 3: { // release
      float r = std::max(0.001f, e.release);
      v.eg -= dt / r;
      if (v.eg <= 0.f) {
        v.eg = 0.f;
        v.active = false;
        v.eg_stage = 4;
      }
      break;
    }
    default:
      v.active = false;
      break;
  }
}

void Engine::spawn_grain(Voice& v) {
  int slot = -1;
  for (int i = 0; i < kMaxGrains; ++i) {
    if (!grains_[i].active) {
      slot = i;
      break;
    }
  }
  if (slot < 0) return; // pool full

  const GrainParams& g = patch_.grain;
  Grain& gr = grains_[slot];
  gr.active = true;
  gr.buffer_id = int(g.buffer_id) % kNumBuffers;

  float pos01 = clampf(g.position + (frand() * 2.f - 1.f) * g.spray, 0.f, 0.999f);
  gr.pos = pos01 * float(bank_.length);

  float note_ratio = midi_to_ratio(v.note);
  float p_spray = (frand() * 2.f - 1.f) * g.pitch_spray;
  float pitch = g.pitch * note_ratio * std::pow(2.f, p_spray); // spray ~ octaves
  pitch = clampf(pitch, 0.05f, 8.f);
  gr.rate = pitch;

  gr.reverse = frand() < clampf(g.reverse, 0.f, 1.f);
  if (gr.reverse) gr.rate = -std::fabs(gr.rate);

  float size_ms = clampf(g.grain_size_ms, 5.f, 200.f);
  float dur = size_ms * 0.001f * float(sample_rate_);
  if (dur < 8.f) dur = 8.f;
  gr.env_phase = 0.f;
  gr.env_inc = 1.f / dur;
  gr.amp = v.velocity * v.eg * patch_.master_level;

  float pan = (frand() * 2.f - 1.f) * clampf(g.pan_spread, 0.f, 1.f);
  // constant power
  float ang = (pan + 1.f) * 0.25f * float(M_PI); // 0..pi/2
  gr.pan_l = std::cos(ang);
  gr.pan_r = std::sin(ang);
}

void Engine::apply_fx(float* L, float* R, int frames) {
  const FxParams& fx = patch_.fx;
  for (int i = 0; i < frames; ++i) {
    float xl = L[i];
    float xr = R[i];

    if (fx.filter_on) {
      float c = clampf(fx.cutoff, 0.01f, 0.99f);
      float q = clampf(fx.resonance, 0.f, 0.95f);
      lp_z_l_ += c * (xl - lp_z_l_);
      lp_z_r_ += c * (xr - lp_z_r_);
      bp_z_ = bp_z_ * q + (xl - lp_z_l_) * (1.f - q) * 0.5f;
      xl = lp_z_l_ + bp_z_ * q * 0.4f;
      xr = lp_z_r_ + bp_z_ * q * 0.4f;
    }

    if (fx.drive_on) {
      float d = 1.f + fx.drive * 8.f;
      xl = std::tanh(xl * d) / std::tanh(d);
      xr = std::tanh(xr * d) / std::tanh(d);
    }

    float dl = 0.f, dr = 0.f;
    if (delay_l_ && delay_r_) {
      dl = delay_l_[delay_pos_];
      dr = delay_r_[delay_pos_];
    }

    if (fx.delay_on && delay_l_ && delay_r_) {
      int dt = int(clampf(fx.delay_time, 0.01f, 0.24f) * float(sample_rate_));
      if (dt < 1) dt = 1;
      if (dt >= kDelayMax) dt = kDelayMax - 1;
      int ri = delay_pos_ - dt;
      if (ri < 0) ri += kDelayMax;
      float wet_l = delay_l_[ri];
      float wet_r = delay_r_[ri];
      xl = xl * (1.f - fx.delay_mix) + wet_l * fx.delay_mix;
      xr = xr * (1.f - fx.delay_mix) + wet_r * fx.delay_mix;
    }

    if (delay_l_ && delay_r_) {
      float fb = fx.delay_on ? fx.delay_fb : 0.f;
      delay_l_[delay_pos_] = xl + dl * fb;
      delay_r_[delay_pos_] = xr + dr * fb;
      delay_pos_++;
      if (delay_pos_ >= kDelayMax) delay_pos_ = 0;
    }

    if (fx.reverb_on) {
      float size = clampf(fx.reverb_size, 0.05f, 0.95f);
      float damp = clampf(fx.reverb_damp, 0.f, 0.95f);
      float mix = clampf(fx.reverb_mix, 0.f, 0.9f);
      float in = (xl + xr) * 0.5f;
      float y = in;
      for (int t = 0; t < 6; ++t) {
        float fb = 0.55f + size * 0.35f - float(t) * 0.03f;
        rev_a_[t] = rev_a_[t] * fb + y * (1.f - fb);
        rev_a_[t] = rev_a_[t] * (1.f - damp) + y * damp * 0.1f;
        y = rev_a_[t] - y * 0.5f;
      }
      for (int t = 0; t < 6; ++t) {
        rev_b_[t] = rev_b_[t] * 0.7f + y * 0.3f;
        y = rev_b_[t];
      }
      xl = xl * (1.f - mix) + y * mix;
      xr = xr * (1.f - mix) + (-y * 0.85f + rev_b_[2] * 0.3f) * mix;
    }

    L[i] = xl;
    R[i] = xr;
  }
}

void Engine::render(float* interleaved_stereo, int frames) {
  if (!interleaved_stereo || frames <= 0) return;

  // stack temps
  float L[256];
  float R[256];
  if (frames > 256) frames = 256;
  std::memset(L, 0, sizeof(float) * frames);
  std::memset(R, 0, sizeof(float) * frames);

  if (!bank_.ready) {
    for (int i = 0; i < frames; ++i) {
      interleaved_stereo[i * 2] = 0.f;
      interleaved_stereo[i * 2 + 1] = 0.f;
    }
    return;
  }

  const float dt = 1.f / float(sample_rate_);
  float dens = clampf(patch_.grain.density, 0.5f, 80.f);

  for (int i = 0; i < max_voices_; ++i) {
    Voice& v = voices_[i];
    if (!v.active) continue;

    // spawn grains for whole block at voice EG mid-point approximation
    tick_voice_eg(v, dt * float(frames));
    if (!v.active) continue;

    v.spawn_accum += dens * float(frames) * dt;
    while (v.spawn_accum >= 1.f) {
      v.spawn_accum -= 1.f;
      spawn_grain(v);
    }
  }

  for (int n = 0; n < frames; ++n) {
    float sl = 0.f, sr = 0.f;
    for (int g = 0; g < kMaxGrains; ++g) {
      Grain& gr = grains_[g];
      if (!gr.active) continue;

      float w = hann(gr.env_phase);
      float s = read_buffer(gr.buffer_id, gr.pos) * w * gr.amp;
      sl += s * gr.pan_l;
      sr += s * gr.pan_r;

      gr.pos += gr.rate;
      gr.env_phase += gr.env_inc;
      if (gr.env_phase >= 1.f) gr.active = false;
    }
    L[n] = sl;
    R[n] = sr;
  }

  apply_fx(L, R, frames);

  float peak_l = 0.f, peak_r = 0.f;
  for (int i = 0; i < frames; ++i) {
    float l = clampf(L[i], -1.5f, 1.5f);
    float r = clampf(R[i], -1.5f, 1.5f);
    interleaved_stereo[i * 2] = l;
    interleaved_stereo[i * 2 + 1] = r;
    float al = std::fabs(l), ar = std::fabs(r);
    if (al > peak_l) peak_l = al;
    if (ar > peak_r) peak_r = ar;

    if (scope_fill_ < kScopeBins) {
      scope_[scope_fill_++] = 0.5f * (al + ar);
    } else {
      // scroll
      for (int s = 1; s < kScopeBins; ++s) scope_[s - 1] = scope_[s];
      scope_[kScopeBins - 1] = 0.5f * (al + ar);
    }
  }
  last_peak_l_ = peak_l;
  last_peak_r_ = peak_r;
  last_peak_ = peak_l > peak_r ? peak_l : peak_r;
  cpu_hint_ = float(active_grain_count()) / float(kMaxGrains);
}

} // namespace gran
