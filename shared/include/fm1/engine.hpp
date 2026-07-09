#pragma once

#include "types.hpp"

namespace fm1 {

class Engine {
public:
  Engine();

  void set_sample_rate(int sr);
  void set_max_voices(int n);

  void note_on(int midi_note, float velocity = 1.0f);
  void note_off(int midi_note);
  void all_notes_off();

  void set_patch(const Patch& p);
  Patch& patch() { return patch_; }
  const Patch& patch() const { return patch_; }

  void set_algorithm(int alg_1_based);
  void select_operator(int op) { selected_op_ = op < 0 ? 0 : (op >= kNumOps ? kNumOps - 1 : op); }
  int selected_operator() const { return selected_op_; }

  ArpState& arp() { return arp_; }
  const ArpState& arp() const { return arp_; }
  Transport& transport() { return transport_; }
  const Transport& transport() const { return transport_; }
  SeqPattern& pattern(int i) { return patterns_[i & 15]; }
  const SeqPattern& pattern(int i) const { return patterns_[i & 15]; }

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

  // Held notes for arp (MIDI)
  void hold_note(int midi_note, bool on);

  // Render interleaved stereo float [-1,1]
  void render(float* interleaved_stereo, int frames);

  float last_peak() const { return last_peak_; }
  int active_voice_count() const;

private:
  struct OpVoice {
    float phase = 0.0f;
    float phase_inc = 0.0f;
    float eg = 0.0f;
    float eg_level = 0.0f;
    float eg_rate = 0.0f;
    int eg_stage = 0; // 0 idle, 1 A, 2 D, 3 S, 4 R
    float fb_mem = 0.0f;
  };

  struct Voice {
    bool active = false;
    bool releasing = false;
    int note = 0;
    float velocity = 1.0f;
    uint32_t age = 0;
    OpVoice ops[kNumOps];
  };

  void start_voice(Voice& v, int note, float vel);
  void release_voice(Voice& v);
  void trigger_note(int midi_note, float velocity);
  float render_voice(Voice& v);
  void update_op_inc(Voice& v, int op);
  void tick_eg(OpVoice& op, const OperatorParams& p, float dt, bool gate);
  void process_arp(int frames);
  void process_seq(int frames);
  void apply_fx(float* L, float* R, int frames);

  int sample_rate_ = kSampleRate;
  int max_voices_ = kDefaultVoices;
  Voice voices_[kMaxVoices];
  uint32_t age_counter_ = 1;
  Patch patch_;
  Patch presets_[kNumPresets];
  int active_preset_ = 0;
  int selected_op_ = 0;
  int octave_ = 0;
  PlayMode play_mode_ = PlayMode::Poly;
  ArpState arp_;
  Transport transport_;
  SeqPattern patterns_[kSeqPatterns];

  // held notes for keyboard + arp
  static constexpr int kMaxHeld = 16;
  int held_[kMaxHeld]{};
  int held_count_ = 0;
  int arp_index_ = 0;
  int arp_dir_ = 1;
  int arp_note_playing_ = -1;
  float arp_phase_ = 0.0f;
  float arp_note_timer_ = 0.0f;
  float seq_phase_ = 0.0f;
  int seq_note_playing_ = -1;

  // FX memory
  float lp_z_ = 0.0f;
  float dist_dc_ = 0.0f;
  float chorus_phase_ = 0.0f;
  float phaser_phase_ = 0.0f;
  float phaser_z_[4]{};
  static constexpr int kDelayMax = kSampleRate; // 1s @ 48k
  float delay_buf_[kDelayMax]{};
  int delay_pos_ = 0;
  float rev_z_[4]{};
  float last_peak_ = 0.0f;
};

// Factory init patch helpers
void init_default_patch(Patch& p);
void build_factory_bank(Patch* presets, int count);

} // namespace fm1
