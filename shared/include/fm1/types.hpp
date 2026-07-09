#pragma once

#include <cstdint>
#include <cstring>

namespace fm1 {

static constexpr int kNumOps = 6;
static constexpr int kNumAlgs = 32;
static constexpr int kMaxVoices = 12;
static constexpr int kDefaultVoices = 8;
static constexpr int kNumPresets = 128;
static constexpr int kSeqSteps = 16;
static constexpr int kSeqPatterns = 16;
static constexpr int kSampleRate = 48000;
static constexpr int kBlockSize = 256;
static constexpr int kPianoKeys = 27;
static constexpr int kBaseMidiNote = 48; // C3 for key 0 at octave 0

enum class ArpMode : uint8_t {
  Up = 0,
  Down,
  Inclusive,
  Exclusive,
  Bidirectional,
  Random,
  Order,
  Count
};

enum class PlayMode : uint8_t { Poly = 0, Mono };

struct OperatorParams {
  float ratio = 1.0f;      // frequency ratio vs note
  float fixed_hz = 0.0f;   // if > 0, fixed frequency
  float level = 0.75f;     // 0..1 output level
  float feedback = 0.0f;   // 0..1 (used on feedback op)
  float detune = 0.0f;     // cents-ish -1..1
  float attack = 0.01f;    // seconds
  float decay = 0.2f;
  float sustain = 0.7f;    // 0..1
  float release = 0.3f;
};

struct FxParams {
  bool filter_on = true;
  float cutoff = 0.85f;    // 0..1
  float resonance = 0.1f;

  bool dist_on = false;
  float drive = 0.3f;

  bool chorus_on = false;
  float chorus_rate = 0.4f;
  float chorus_depth = 0.3f;

  bool phaser_on = false;
  float phaser_rate = 0.3f;
  float phaser_depth = 0.4f;

  bool delay_on = false;
  float delay_time = 0.25f; // seconds (max ~1s)
  float delay_fb = 0.35f;
  float delay_mix = 0.25f;

  bool reverb_on = true;
  float reverb_size = 0.4f;
  float reverb_mix = 0.2f;
};

struct Patch {
  char name[16] = "Init";
  uint8_t algorithm = 1; // 1..32
  float feedback = 0.15f;
  float master_level = 0.7f;
  OperatorParams ops[kNumOps];
  FxParams fx;

  void set_name(const char* n) {
    std::memset(name, 0, sizeof(name));
    if (!n) return;
    for (int i = 0; i < 15 && n[i]; ++i) name[i] = n[i];
  }
};

struct SeqStep {
  int8_t note = -1; // -1 rest, else MIDI note (absolute or relative to root)
  uint8_t velocity = 100;
  bool gate = true;
};

struct SeqPattern {
  SeqStep steps[kSeqSteps];
  uint8_t length = 16;
};

struct ArpState {
  bool enabled = false;
  ArpMode mode = ArpMode::Up;
  float rate_hz = 8.0f;
  float gate = 0.5f; // 0..1 fraction of step
  bool hold = false;
};

struct Transport {
  float bpm = 120.0f;
  bool seq_playing = false;
  bool seq_recording = false;
  uint8_t pattern = 0;
  uint8_t step = 0;
};

} // namespace fm1
