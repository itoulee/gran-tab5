#pragma once

#include "types.hpp"
#include "buffers.hpp"

namespace gran {

class Engine {
public:
  Engine();
  ~Engine();

  void set_sample_rate(int sr);
  void set_max_voices(int n);

  void note_on(int midi_note, float velocity = 1.0f);
  void note_off(int midi_note);
  void all_notes_off();

  void set_patch(const Patch& p);
  Patch& patch() { return patch_; }
  const Patch& patch() const { return patch_; }

  PlayMode play_mode() const { return play_mode_; }
  void set_play_mode(PlayMode m) { play_mode_ = m; }

  int octave() const { return octave_; }
  void set_octave(int o) { octave_ = o < -3 ? -3 : (o > 4 ? 4 : o); }
  void octave_up() { set_octave(octave_ + 1); }
  void octave_down() { set_octave(octave_ - 1); }

  int active_preset() const { return active_preset_; }
  void load_preset(int index);
  void save_preset(int index);
  const Patch& preset(int index) const;
  Patch* presets() { return presets_; }

  void init_patch();

  // Interleaved stereo float [-1,1]
  void render(float* interleaved_stereo, int frames);

  float last_peak() const { return last_peak_; }
  float last_peak_l() const { return last_peak_l_; }
  float last_peak_r() const { return last_peak_r_; }
  int active_voice_count() const;
  int active_grain_count() const;
  float cpu_hint() const { return cpu_hint_; }
  const float* scope() const { return scope_; }
  const SampleBank& bank() const { return bank_; }
  bool ok() const { return bank_.ready && presets_; }

private:
  struct Grain {
    bool active = false;
    float pos = 0.f;       // sample index (float)
    float rate = 1.f;      // samples per output sample
    float env_phase = 0.f; // 0..1
    float env_inc = 0.f;
    float amp = 0.f;
    float pan_l = 0.707f;
    float pan_r = 0.707f;
    int buffer_id = 0;
    bool reverse = false;
  };

  struct Voice {
    bool active = false;
    bool releasing = false;
    int note = 0;
    float velocity = 1.f;
    uint32_t age = 0;
    float eg = 0.f;
    int eg_stage = 0; // 0=A 1=D 2=S 3=R 4=dead
    float spawn_accum = 0.f;
  };

  void start_voice(Voice& v, int note, float vel);
  void release_voice(Voice& v);
  void steal_voice();
  void spawn_grain(Voice& v);
  void tick_voice_eg(Voice& v, float dt);
  void apply_fx(float* L, float* R, int frames);
  float read_buffer(int id, float pos) const;
  float frand();

  int sample_rate_ = kSampleRate;
  int max_voices_ = kDefaultVoices;
  Voice voices_[kMaxVoices];
  Grain grains_[kMaxGrains];
  uint32_t age_counter_ = 1;
  uint32_t rng_ = 0xA341316Cu;

  Patch patch_;
  Patch* presets_ = nullptr;
  int active_preset_ = 0;
  int octave_ = 0;
  PlayMode play_mode_ = PlayMode::Poly;
  SampleBank bank_;

  // FX state
  float lp_z_l_ = 0.f, lp_z_r_ = 0.f, bp_z_ = 0.f;
  static constexpr int kDelayMax = kSampleRate / 4;
  float* delay_l_ = nullptr;
  float* delay_r_ = nullptr;
  int delay_pos_ = 0;
  float rev_a_[6]{}, rev_b_[6]{};

  float last_peak_ = 0.f, last_peak_l_ = 0.f, last_peak_r_ = 0.f;
  float cpu_hint_ = 0.f;
  float scope_[kScopeBins]{};
  int scope_fill_ = 0;
};

void init_default_patch(Patch& p);
void build_factory_bank(Patch* presets, int count);

} // namespace gran
