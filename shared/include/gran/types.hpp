#pragma once

#include <cstdint>
#include <cstring>

namespace gran {

static constexpr int kSampleRate = 48000;
static constexpr int kBlockSize = 128;
static constexpr int kMaxVoices = 8;
static constexpr int kDefaultVoices = 4;
static constexpr int kMaxGrains = 32;
static constexpr int kNumBuffers = 6;
static constexpr int kBufferSeconds = 1; // mono seconds per buffer
static constexpr int kBufferSamples = kSampleRate * kBufferSeconds;
static constexpr int kNumPresets = 16;
static constexpr int kPianoKeys = 27;
static constexpr int kBaseMidiNote = 48;
static constexpr int kScopeBins = 32;

enum class PlayMode : uint8_t { Poly = 0, Mono };

struct GrainParams {
  float position = 0.25f;      // 0..1 read head
  float grain_size_ms = 40.0f; // 5..200
  float density = 18.0f;       // grains/sec per voice
  float spray = 0.15f;         // position random 0..1
  float pitch = 1.0f;          // ratio multiplier on note
  float pitch_spray = 0.05f;   // 0..1 -> ±1 octave-ish
  float reverse = 0.0f;        // probability 0..1
  float pan_spread = 0.45f;    // stereo scatter
  uint8_t buffer_id = 0;
};

struct EnvParams {
  float attack = 0.01f;
  float decay = 0.2f;
  float sustain = 0.75f;
  float release = 0.35f;
};

struct FxParams {
  bool filter_on = true;
  float cutoff = 0.85f;
  float resonance = 0.12f;

  bool drive_on = false;
  float drive = 0.25f;

  bool delay_on = false;
  float delay_time = 0.28f;
  float delay_fb = 0.32f;
  float delay_mix = 0.22f;

  bool reverb_on = true;
  float reverb_size = 0.4f;
  float reverb_damp = 0.45f;
  float reverb_mix = 0.2f;
};

struct Patch {
  char name[16] = "Init";
  float master_level = 0.7f;
  GrainParams grain;
  EnvParams env;
  FxParams fx;

  void set_name(const char* n) {
    std::memset(name, 0, sizeof(name));
    if (!n) return;
    for (int i = 0; i < 15 && n[i]; ++i) name[i] = n[i];
  }
};

} // namespace gran
