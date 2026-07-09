#include "fm1/engine.hpp"
#include "fm1/algorithms.hpp"

#include <cmath>
#include <cstring>
#include <algorithm>
#include <cstdint>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace fm1 {

namespace {

constexpr int kLutSize = 4096;
float g_sin_lut[kLutSize];
bool g_lut_ready = false;

void ensure_lut() {
  if (g_lut_ready) return;
  for (int i = 0; i < kLutSize; ++i) {
    g_sin_lut[i] = std::sin(2.0f * float(M_PI) * float(i) / float(kLutSize));
  }
  g_lut_ready = true;
}

inline float lut_sin(float phase01) {
  phase01 -= std::floor(phase01);
  float x = phase01 * float(kLutSize);
  int i = int(x) & (kLutSize - 1);
  int j = (i + 1) & (kLutSize - 1);
  float f = x - std::floor(x);
  return g_sin_lut[i] + (g_sin_lut[j] - g_sin_lut[i]) * f;
}

inline float midi_to_hz(int note) {
  return 440.0f * std::pow(2.0f, (float(note) - 69.0f) / 12.0f);
}

inline float soft_clip(float x) {
  if (x > 1.5f) return 1.0f;
  if (x < -1.5f) return -1.0f;
  return x - (x * x * x) * 0.15f;
}

} // namespace

void init_default_patch(Patch& p) {
  p = Patch{};
  p.set_name("Init EP");
  p.algorithm = 5;
  p.feedback = 0.2f;
  p.master_level = 0.65f;
  // EP-ish: carriers with moderate modulators
  for (int i = 0; i < kNumOps; ++i) {
    p.ops[i] = OperatorParams{};
    p.ops[i].ratio = (i % 2 == 0) ? 1.0f : 2.0f;
    p.ops[i].level = (i == 0 || i == 2 || i == 4) ? 0.85f : 0.45f;
    p.ops[i].attack = 0.005f + i * 0.002f;
    p.ops[i].decay = 0.35f;
    p.ops[i].sustain = 0.55f;
    p.ops[i].release = 0.4f;
  }
  p.ops[1].ratio = 14.0f;
  p.ops[1].level = 0.55f;
  p.ops[1].attack = 0.001f;
  p.ops[1].decay = 0.15f;
  p.ops[1].sustain = 0.2f;
  p.fx.filter_on = true;
  p.fx.cutoff = 0.9f;
  p.fx.reverb_on = true;
  p.fx.reverb_mix = 0.18f;
}

void build_factory_bank(Patch* presets, int count) {
  static const char* names[] = {
      "Init EP", "Bell", "Brass", "Bass", "Pad", "Pluck", "Organ", "Lead",
      "Glass", "Marimba", "Choir", "NoiseHit", "WarmEP", "SawFM", "Clav", "Strings"};
  for (int i = 0; i < count; ++i) {
    init_default_patch(presets[i]);
    int v = i % 16;
    presets[i].set_name(names[v]);
    presets[i].algorithm = uint8_t(1 + (i % 32));
    presets[i].feedback = 0.05f + (i % 7) * 0.05f;
    for (int o = 0; o < kNumOps; ++o) {
      presets[i].ops[o].ratio = 0.5f + float((i + o * 3) % 12) * 0.5f;
      if (presets[i].ops[o].ratio > 8.0f) presets[i].ops[o].ratio = float(1 + (o % 4));
      presets[i].ops[o].level = 0.3f + 0.1f * float((i + o) % 6);
      presets[i].ops[o].attack = 0.002f + 0.01f * float((i + o) % 5);
      presets[i].ops[o].decay = 0.1f + 0.05f * float((i + o * 2) % 8);
      presets[i].ops[o].sustain = 0.2f + 0.1f * float((i + o) % 7);
      presets[i].ops[o].release = 0.15f + 0.05f * float((i + o) % 6);
    }
    // Bells: high ratios short decay
    if (v == 1) {
      presets[i].ops[1].ratio = 11.0f;
      presets[i].ops[1].decay = 0.8f;
      presets[i].ops[1].sustain = 0.0f;
      presets[i].ops[0].sustain = 0.0f;
      presets[i].ops[0].release = 1.2f;
    }
    // Bass
    if (v == 3) {
      presets[i].algorithm = 18;
      for (int o = 0; o < kNumOps; ++o) {
        presets[i].ops[o].ratio = (o == 0) ? 0.5f : 1.0f + o * 0.5f;
        presets[i].ops[o].attack = 0.001f;
        presets[i].ops[o].decay = 0.25f;
        presets[i].ops[o].sustain = 0.4f;
      }
    }
    presets[i].fx.delay_on = (i % 5 == 0);
    presets[i].fx.chorus_on = (i % 4 == 0);
    presets[i].fx.dist_on = (i % 9 == 0);
  }
}

Engine::Engine() {
  ensure_lut();
  build_factory_bank(presets_, kNumPresets);
  patch_ = presets_[0];
  for (int p = 0; p < kSeqPatterns; ++p) {
    patterns_[p] = SeqPattern{};
    for (int s = 0; s < kSeqSteps; ++s) {
      patterns_[p].steps[s].note = -1;
      patterns_[p].steps[s].velocity = 100;
    }
    // default pattern: C major arpeggio-ish
    if (p == 0) {
      int notes[] = {60, 64, 67, 72, 67, 64, 60, 55, 60, 64, 67, 71, 72, 67, 64, 60};
      for (int s = 0; s < 16; ++s) {
        patterns_[p].steps[s].note = int8_t(notes[s]);
        patterns_[p].steps[s].velocity = 100;
      }
    }
  }
  std::memset(delay_buf_, 0, sizeof(delay_buf_));
  std::memset(held_, 0, sizeof(held_));
}

void Engine::set_sample_rate(int sr) {
  if (sr > 0) sample_rate_ = sr;
}

void Engine::set_max_voices(int n) {
  max_voices_ = std::max(1, std::min(n, kMaxVoices));
}

void Engine::set_algorithm(int alg_1_based) {
  if (alg_1_based < 1) alg_1_based = 1;
  if (alg_1_based > 32) alg_1_based = 32;
  patch_.algorithm = uint8_t(alg_1_based);
}

void Engine::load_preset(int index) {
  if (index < 0) index = 0;
  if (index >= kNumPresets) index = kNumPresets - 1;
  active_preset_ = index;
  patch_ = presets_[index];
}

void Engine::save_preset(int index) {
  if (index < 0 || index >= kNumPresets) return;
  presets_[index] = patch_;
  active_preset_ = index;
}

const Patch& Engine::preset(int index) const {
  if (index < 0 || index >= kNumPresets) return presets_[0];
  return presets_[index];
}

void Engine::set_patch(const Patch& p) { patch_ = p; }

int Engine::active_voice_count() const {
  int n = 0;
  for (int i = 0; i < max_voices_; ++i)
    if (voices_[i].active) ++n;
  return n;
}

void Engine::update_op_inc(Voice& v, int op) {
  const OperatorParams& p = patch_.ops[op];
  float hz;
  if (p.fixed_hz > 0.5f) {
    hz = p.fixed_hz;
  } else {
    hz = midi_to_hz(v.note) * p.ratio;
  }
  hz *= std::pow(2.0f, p.detune * 0.02f);
  v.ops[op].phase_inc = hz / float(sample_rate_);
}

void Engine::tick_eg(OpVoice& op, const OperatorParams& p, float dt, bool gate) {
  auto go = [&](int stage, float target, float time) {
    op.eg_stage = stage;
    op.eg_level = target;
    float t = std::max(time, 0.001f);
    op.eg_rate = (target - op.eg) / t;
  };

  if (gate) {
    if (op.eg_stage == 0 || op.eg_stage == 4) {
      go(1, 1.0f, p.attack);
    }
  } else {
    if (op.eg_stage != 0 && op.eg_stage != 4) {
      go(4, 0.0f, p.release);
    }
  }

  if (op.eg_stage == 0) {
    op.eg = 0.0f;
    return;
  }

  op.eg += op.eg_rate * dt;
  if (op.eg_stage == 1 && op.eg >= 1.0f) {
    op.eg = 1.0f;
    go(2, p.sustain, p.decay);
  } else if (op.eg_stage == 2) {
    if ((op.eg_rate < 0 && op.eg <= p.sustain) || (op.eg_rate >= 0 && op.eg >= p.sustain)) {
      op.eg = p.sustain;
      op.eg_stage = 3;
      op.eg_rate = 0.0f;
    }
  } else if (op.eg_stage == 3) {
    op.eg = p.sustain;
  } else if (op.eg_stage == 4) {
    if (op.eg <= 0.0f) {
      op.eg = 0.0f;
      op.eg_stage = 0;
      op.eg_rate = 0.0f;
    }
  }
  op.eg = std::max(0.0f, std::min(1.0f, op.eg));
}

void Engine::start_voice(Voice& v, int note, float vel) {
  v.active = true;
  v.releasing = false;
  v.note = note;
  v.velocity = std::max(0.0f, std::min(1.0f, vel));
  v.age = age_counter_++;
  for (int o = 0; o < kNumOps; ++o) {
    v.ops[o] = OpVoice{};
    update_op_inc(v, o);
    // start attack
    v.ops[o].eg_stage = 1;
    v.ops[o].eg_level = 1.0f;
    float atk = std::max(patch_.ops[o].attack, 0.001f);
    v.ops[o].eg_rate = 1.0f / atk;
    v.ops[o].eg = 0.0f;
  }
}

void Engine::release_voice(Voice& v) {
  if (!v.active) return;
  v.releasing = true;
  for (int o = 0; o < kNumOps; ++o) {
    OpVoice& op = v.ops[o];
    const OperatorParams& p = patch_.ops[o];
    op.eg_stage = 4;
    op.eg_level = 0.0f;
    float rel = std::max(p.release, 0.001f);
    op.eg_rate = -op.eg / rel;
  }
}

void Engine::trigger_note(int midi_note, float velocity) {
  if (play_mode_ == PlayMode::Mono) {
    for (int i = 0; i < max_voices_; ++i) {
      if (voices_[i].active) release_voice(voices_[i]);
    }
  }

  for (int i = 0; i < max_voices_; ++i) {
    if (voices_[i].active && voices_[i].note == midi_note && !voices_[i].releasing) {
      start_voice(voices_[i], midi_note, velocity);
      return;
    }
  }

  int free = -1;
  for (int i = 0; i < max_voices_; ++i) {
    if (!voices_[i].active) {
      free = i;
      break;
    }
  }
  if (free < 0) {
    uint32_t oldest = UINT32_MAX;
    for (int i = 0; i < max_voices_; ++i) {
      if (voices_[i].age < oldest) {
        oldest = voices_[i].age;
        free = i;
      }
    }
  }
  if (free >= 0) start_voice(voices_[free], midi_note, velocity);
}

void Engine::note_on(int midi_note, float velocity) {
  hold_note(midi_note, true);
  if (arp_.enabled) return; // arp schedules notes
  trigger_note(midi_note, velocity);
}

void Engine::note_off(int midi_note) {
  hold_note(midi_note, false);
  if (arp_.enabled && arp_.hold) return;

  for (int i = 0; i < max_voices_; ++i) {
    if (voices_[i].active && voices_[i].note == midi_note) {
      release_voice(voices_[i]);
    }
  }
}

void Engine::all_notes_off() {
  held_count_ = 0;
  for (int i = 0; i < max_voices_; ++i) {
    if (voices_[i].active) release_voice(voices_[i]);
  }
  if (arp_note_playing_ >= 0) {
    // silence arp note via release
    for (int i = 0; i < max_voices_; ++i) {
      if (voices_[i].active && voices_[i].note == arp_note_playing_)
        release_voice(voices_[i]);
    }
    arp_note_playing_ = -1;
  }
  if (seq_note_playing_ >= 0) {
    for (int i = 0; i < max_voices_; ++i) {
      if (voices_[i].active && voices_[i].note == seq_note_playing_)
        release_voice(voices_[i]);
    }
    seq_note_playing_ = -1;
  }
}

void Engine::hold_note(int midi_note, bool on) {
  if (on) {
    for (int i = 0; i < held_count_; ++i)
      if (held_[i] == midi_note) return;
    if (held_count_ < kMaxHeld) held_[held_count_++] = midi_note;
  } else {
    for (int i = 0; i < held_count_; ++i) {
      if (held_[i] == midi_note) {
        held_[i] = held_[--held_count_];
        return;
      }
    }
  }
}

float Engine::render_voice(Voice& v) {
  const Algorithm& alg = algorithm(patch_.algorithm);
  float op_out[kNumOps]{};
  float dt = 1.0f / float(sample_rate_);
  bool gate = !v.releasing;

  // Update EGs
  for (int o = 0; o < kNumOps; ++o) {
    tick_eg(v.ops[o], patch_.ops[o], dt, gate);
    update_op_inc(v, o);
  }

  // Process modulators first (higher index often modulators) — both directions:
  // compute in order 0..5 using previous sample outputs for feedback
  for (int pass = 0; pass < 2; ++pass) {
    for (int o = 0; o < kNumOps; ++o) {
      float mod = 0.0f;
      uint8_t mask = alg.ops[o].mod_mask;
      for (int m = 0; m < kNumOps; ++m) {
        if (mask & (1u << m)) mod += op_out[m];
      }
      if (alg.feedback_op == o) {
        mod += v.ops[o].fb_mem * patch_.feedback * 2.0f;
      }
      // phase modulation depth scale
      float phase = v.ops[o].phase + mod * 0.5f;
      float s = lut_sin(phase);
      float amp = v.ops[o].eg * patch_.ops[o].level * v.velocity;
      op_out[o] = s * amp;
      if (pass == 1) {
        v.ops[o].phase += v.ops[o].phase_inc;
        if (v.ops[o].phase >= 1.0f) v.ops[o].phase -= std::floor(v.ops[o].phase);
        v.ops[o].fb_mem = op_out[o];
      }
    }
  }

  float mix = 0.0f;
  int carriers = 0;
  for (int o = 0; o < kNumOps; ++o) {
    if (alg.ops[o].is_carrier) {
      mix += op_out[o];
      ++carriers;
    }
  }
  if (carriers == 0) {
    // fallback: sum all
    for (int o = 0; o < kNumOps; ++o) mix += op_out[o];
    carriers = kNumOps;
  }
  mix = (mix / float(carriers)) * patch_.master_level;

  // voice done?
  bool any = false;
  for (int o = 0; o < kNumOps; ++o) {
    if (v.ops[o].eg_stage != 0) {
      any = true;
      break;
    }
  }
  if (!any) v.active = false;

  return mix;
}

void Engine::process_arp(int frames) {
  if (!arp_.enabled || held_count_ <= 0) {
    if (arp_note_playing_ >= 0 && !arp_.hold) {
      // release
      for (int i = 0; i < max_voices_; ++i)
        if (voices_[i].active && voices_[i].note == arp_note_playing_)
          release_voice(voices_[i]);
      arp_note_playing_ = -1;
    }
    return;
  }

  // sort held notes
  int notes[kMaxHeld];
  int n = held_count_;
  for (int i = 0; i < n; ++i) notes[i] = held_[i];
  std::sort(notes, notes + n);

  float step_sec = 1.0f / std::max(arp_.rate_hz, 0.1f);
  float gate_sec = step_sec * std::max(0.05f, std::min(arp_.gate, 0.99f));
  float dt = float(frames) / float(sample_rate_);
  arp_phase_ += dt;

  arp_note_timer_ += dt;
  if (arp_note_playing_ >= 0 && arp_note_timer_ >= gate_sec) {
    for (int i = 0; i < max_voices_; ++i)
      if (voices_[i].active && voices_[i].note == arp_note_playing_ && !voices_[i].releasing)
        release_voice(voices_[i]);
  }

  if (arp_phase_ >= step_sec) {
    arp_phase_ -= step_sec;
    arp_note_timer_ = 0.0f;

    if (arp_note_playing_ >= 0) {
      for (int i = 0; i < max_voices_; ++i)
        if (voices_[i].active && voices_[i].note == arp_note_playing_)
          release_voice(voices_[i]);
    }

    int idx = 0;
    switch (arp_.mode) {
      case ArpMode::Up:
        idx = arp_index_ % n;
        arp_index_++;
        break;
      case ArpMode::Down:
        idx = (n - 1) - (arp_index_ % n);
        arp_index_++;
        break;
      case ArpMode::Inclusive:
      case ArpMode::Bidirectional: {
        idx = arp_index_;
        if (idx < 0) idx = 0;
        if (idx >= n) idx = n - 1;
        arp_index_ += arp_dir_;
        if (arp_index_ >= n) {
          arp_dir_ = -1;
          arp_index_ = n - 2;
          if (arp_index_ < 0) arp_index_ = 0;
        } else if (arp_index_ < 0) {
          arp_dir_ = 1;
          arp_index_ = 1;
          if (n == 1) arp_index_ = 0;
        }
        break;
      }
      case ArpMode::Exclusive: {
        idx = arp_index_;
        if (idx < 0) idx = 0;
        if (idx >= n) idx = n - 1;
        arp_index_ += arp_dir_;
        if (arp_index_ >= n - 1) {
          arp_dir_ = -1;
        } else if (arp_index_ <= 0) {
          arp_dir_ = 1;
        }
        break;
      }
      case ArpMode::Random:
        idx = int(age_counter_ * 1103515245u + 12345u) % n;
        age_counter_++;
        break;
      case ArpMode::Order:
      default:
        idx = arp_index_ % n;
        arp_index_++;
        break;
    }
    if (idx < 0) idx = 0;
    if (idx >= n) idx = n - 1;
    int note = notes[idx];
    trigger_note(note, 0.9f);
    arp_note_playing_ = note;
  }
}

void Engine::process_seq(int frames) {
  if (!transport_.seq_playing) return;
  float beats_per_sec = transport_.bpm / 60.0f;
  float step_sec = 1.0f / (beats_per_sec * 4.0f); // 16th notes
  float dt = float(frames) / float(sample_rate_);
  seq_phase_ += dt;

  const SeqPattern& pat = patterns_[transport_.pattern];
  int len = std::max(1, int(pat.length));

  if (seq_phase_ >= step_sec) {
    seq_phase_ -= step_sec;
    if (seq_note_playing_ >= 0) {
      for (int i = 0; i < max_voices_; ++i)
        if (voices_[i].active && voices_[i].note == seq_note_playing_)
          release_voice(voices_[i]);
      seq_note_playing_ = -1;
    }
    transport_.step = uint8_t((transport_.step + 1) % len);
    const SeqStep& st = pat.steps[transport_.step];
    if (st.note >= 0 && st.gate) {
      int note = st.note + octave_ * 12;
      trigger_note(note, st.velocity / 127.0f);
      seq_note_playing_ = note;
    }
  }
}

void Engine::apply_fx(float* L, float* R, int frames) {
  const FxParams& fx = patch_.fx;
  for (int i = 0; i < frames; ++i) {
    float x = 0.5f * (L[i] + R[i]);

    // Filter (one-pole lowpass + mild resonance boost)
    if (fx.filter_on) {
      float c = 0.02f + fx.cutoff * 0.98f;
      lp_z_ += c * (x - lp_z_);
      x = lp_z_ + (x - lp_z_) * fx.resonance * 0.3f;
    }

    // Distortion
    if (fx.dist_on) {
      float d = 1.0f + fx.drive * 8.0f;
      x = soft_clip(x * d) / (1.0f + fx.drive);
    }

    // Chorus
    if (fx.chorus_on) {
      chorus_phase_ += fx.chorus_rate * 2.0f * float(M_PI) / float(sample_rate_);
      if (chorus_phase_ > 2.0f * float(M_PI)) chorus_phase_ -= 2.0f * float(M_PI);
      float mod = 1.0f + fx.chorus_depth * 0.02f * std::sin(chorus_phase_);
      // cheap pseudo-chorus: blend phase-shifted via delay tap
      int tap = int(80.0f * mod) % kDelayMax;
      int idx = (delay_pos_ + kDelayMax - tap) % kDelayMax;
      x = x * 0.7f + delay_buf_[idx] * 0.3f * fx.chorus_depth;
    }

    // Phaser
    if (fx.phaser_on) {
      phaser_phase_ += fx.phaser_rate * 2.0f * float(M_PI) / float(sample_rate_);
      if (phaser_phase_ > 2.0f * float(M_PI)) phaser_phase_ -= 2.0f * float(M_PI);
      float g = 0.3f + 0.5f * fx.phaser_depth * (0.5f + 0.5f * std::sin(phaser_phase_));
      float y = x;
      for (int s = 0; s < 4; ++s) {
        float tmp = phaser_z_[s];
        phaser_z_[s] = y + tmp * g;
        y = tmp - phaser_z_[s] * g;
      }
      x = x * 0.5f + y * 0.5f;
    }

    // Delay
    float delayed = delay_buf_[delay_pos_];
    if (fx.delay_on) {
      int samples = int(fx.delay_time * float(sample_rate_));
      if (samples < 1) samples = 1;
      if (samples >= kDelayMax) samples = kDelayMax - 1;
      int rpos = (delay_pos_ + kDelayMax - samples) % kDelayMax;
      delayed = delay_buf_[rpos];
      x = x * (1.0f - fx.delay_mix) + delayed * fx.delay_mix;
    }

    // write delay line
    delay_buf_[delay_pos_] = x + delayed * (fx.delay_on ? fx.delay_fb : 0.0f);
    delay_pos_ = (delay_pos_ + 1) % kDelayMax;

    // Reverb (stacked one-poles / comb-ish)
    if (fx.reverb_on) {
      float a = 0.6f + fx.reverb_size * 0.35f;
      rev_z_[0] = rev_z_[0] * a + x * (1.0f - a);
      rev_z_[1] = rev_z_[1] * (a * 0.95f) + rev_z_[0] * (1.0f - a * 0.95f);
      rev_z_[2] = rev_z_[2] * (a * 0.9f) + rev_z_[1] * (1.0f - a * 0.9f);
      float wet = (rev_z_[0] + rev_z_[1] + rev_z_[2]) * 0.33f;
      x = x * (1.0f - fx.reverb_mix) + wet * fx.reverb_mix;
    }

    x = soft_clip(x);
    L[i] = x;
    R[i] = x;
  }
}

void Engine::render(float* interleaved_stereo, int frames) {
  ensure_lut();
  process_arp(frames);
  process_seq(frames);

  // mono accum then stereo
  static float L[kBlockSize * 4];
  static float R[kBlockSize * 4];
  if (frames > kBlockSize * 4) frames = kBlockSize * 4;

  for (int i = 0; i < frames; ++i) {
    float s = 0.0f;
    for (int v = 0; v < max_voices_; ++v) {
      if (voices_[v].active) s += render_voice(voices_[v]);
    }
    L[i] = s;
    R[i] = s;
  }

  apply_fx(L, R, frames);

  float peak = 0.0f;
  for (int i = 0; i < frames; ++i) {
    float l = L[i];
    float r = R[i];
    interleaved_stereo[i * 2] = l;
    interleaved_stereo[i * 2 + 1] = r;
    peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
  }
  last_peak_ = peak;
}

} // namespace fm1
