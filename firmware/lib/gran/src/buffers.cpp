#include "gran/buffers.hpp"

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

uint32_t xorshift(uint32_t& s) {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s;
}

float frand(uint32_t& s) {
  return float(xorshift(s) & 0xFFFFFF) / float(0x1000000);
}

void normalize_peak(float* b, int n, float target = 0.85f) {
  float peak = 1e-6f;
  for (int i = 0; i < n; ++i) {
    float a = std::fabs(b[i]);
    if (a > peak) peak = a;
  }
  float g = target / peak;
  for (int i = 0; i < n; ++i) b[i] *= g;
}

// 0 Soft sine pad with slow AM
void gen_sine_pad(float* b, int n, int sr) {
  uint32_t rng = 1;
  for (int i = 0; i < n; ++i) {
    float t = float(i) / float(sr);
    float ph = t * 110.f;
    float s = std::sin(2.f * float(M_PI) * ph);
    s += 0.35f * std::sin(2.f * float(M_PI) * ph * 2.01f);
    s += 0.18f * std::sin(2.f * float(M_PI) * ph * 3.02f);
    float am = 0.65f + 0.35f * std::sin(2.f * float(M_PI) * t * 0.7f);
    float env = 0.5f - 0.5f * std::cos(2.f * float(M_PI) * float(i) / float(n));
    b[i] = s * am * env * 0.5f;
    (void)rng;
  }
  normalize_peak(b, n);
}

// 1 Detuned saw stack
void gen_saw_stack(float* b, int n, int sr) {
  for (int i = 0; i < n; ++i) {
    float t = float(i) / float(sr);
    float s = 0.f;
    const float freqs[] = {82.4f, 82.7f, 164.9f, 165.4f, 247.5f};
    for (float f : freqs) {
      float ph = std::fmod(t * f, 1.f);
      s += 2.f * ph - 1.f;
    }
    float env = 0.5f - 0.5f * std::cos(2.f * float(M_PI) * float(i) / float(n));
    b[i] = (s / 5.f) * env * 0.55f;
  }
  normalize_peak(b, n);
}

// 2 Noise bursts / impulse train
void gen_noise_bursts(float* b, int n, int sr) {
  uint32_t rng = 0xC0FFEEu;
  std::memset(b, 0, sizeof(float) * n);
  int period = sr / 8;
  for (int i = 0; i < n; ++i) {
    int local = i % period;
    if (local < period / 6) {
      float e = 1.f - float(local) / float(period / 6);
      b[i] = (frand(rng) * 2.f - 1.f) * e * e;
    } else {
      b[i] *= 0.f;
    }
    // light tone glue
    float t = float(i) / float(sr);
    b[i] += 0.08f * std::sin(2.f * float(M_PI) * t * 220.f);
  }
  normalize_peak(b, n, 0.9f);
}

// 3 Pluck-ish decaying harmonics
void gen_pluck(float* b, int n, int sr) {
  uint32_t rng = 42;
  float f0 = 146.8f;
  for (int i = 0; i < n; ++i) {
    float t = float(i) / float(sr);
    float s = 0.f;
    for (int h = 1; h <= 12; ++h) {
      float damp = std::exp(-t * (0.8f + 0.35f * h));
      s += (1.f / float(h)) * damp * std::sin(2.f * float(M_PI) * f0 * h * t);
    }
    // excitation click
    if (i < 64) s += (frand(rng) * 2.f - 1.f) * (1.f - float(i) / 64.f);
    float loop = 0.5f - 0.5f * std::cos(2.f * float(M_PI) * float(i) / float(n));
    b[i] = s * loop * 0.4f;
  }
  normalize_peak(b, n);
}

// 4 Evolving FM-like (pre-rendered)
void gen_fm_evolve(float* b, int n, int sr) {
  for (int i = 0; i < n; ++i) {
    float t = float(i) / float(sr);
    float mod_idx = 1.5f + 3.5f * (0.5f + 0.5f * std::sin(2.f * float(M_PI) * t * 0.35f));
    float m = std::sin(2.f * float(M_PI) * 220.f * t * 2.f);
    float c = std::sin(2.f * float(M_PI) * 220.f * t + mod_idx * m);
    float c2 = std::sin(2.f * float(M_PI) * 110.f * t + 0.7f * mod_idx * m);
    float env = 0.5f - 0.5f * std::cos(2.f * float(M_PI) * float(i) / float(n));
    b[i] = (0.65f * c + 0.35f * c2) * env * 0.55f;
  }
  normalize_peak(b, n);
}

// 5 Chord cluster
void gen_chord(float* b, int n, int sr) {
  const float freqs[] = {130.81f, 164.81f, 196.f, 246.94f, 329.63f};
  for (int i = 0; i < n; ++i) {
    float t = float(i) / float(sr);
    float s = 0.f;
    for (float f : freqs) {
      s += std::sin(2.f * float(M_PI) * f * t);
      s += 0.25f * std::sin(2.f * float(M_PI) * f * 2.f * t);
    }
    float am = 0.7f + 0.3f * std::sin(2.f * float(M_PI) * t * 0.5f);
    float env = 0.5f - 0.5f * std::cos(2.f * float(M_PI) * float(i) / float(n));
    b[i] = (s / 6.f) * am * env;
  }
  normalize_peak(b, n);
}

} // namespace

bool SampleBank::allocate() {
  free();
  length = kBufferSamples;
  for (int i = 0; i < kNumBuffers; ++i) {
    data[i] = static_cast<float*>(large_alloc(sizeof(float) * length));
    if (!data[i]) {
      free();
      return false;
    }
    std::memset(data[i], 0, sizeof(float) * length);
  }
  ready = true;
  return true;
}

void SampleBank::free() {
  for (int i = 0; i < kNumBuffers; ++i) {
    large_free(data[i]);
    data[i] = nullptr;
  }
  ready = false;
}

void SampleBank::generate_all(int sample_rate) {
  if (!ready) return;
  int n = length;
  gen_sine_pad(data[0], n, sample_rate);
  gen_saw_stack(data[1], n, sample_rate);
  gen_noise_bursts(data[2], n, sample_rate);
  gen_pluck(data[3], n, sample_rate);
  gen_fm_evolve(data[4], n, sample_rate);
  gen_chord(data[5], n, sample_rate);
}

const float* SampleBank::buffer(int id) const {
  if (!ready) return nullptr;
  if (id < 0) id = 0;
  if (id >= kNumBuffers) id = kNumBuffers - 1;
  return data[id];
}

const char* buffer_name(int id) {
  static const char* names[kNumBuffers] = {
      "SinePad", "SawStack", "NoiseHit", "Pluck", "FMEvolve", "Chord"};
  if (id < 0 || id >= kNumBuffers) return "?";
  return names[id];
}

} // namespace gran
