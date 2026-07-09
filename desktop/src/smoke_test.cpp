// Optional: cl /I../shared/include smoke_test.cpp ../shared/src/*.cpp
// Or build with -DFM1_SMOKE=1 target — standalone check
#include "fm1/engine.hpp"
#include <cmath>
#include <cstdio>

int main() {
  fm1::Engine e;
  e.set_sample_rate(48000);
  e.note_on(60, 1.0f);
  float buf[256 * 2];
  float peak = 0.0f;
  for (int b = 0; b < 20; ++b) {
    e.render(buf, 256);
    for (int i = 0; i < 512; ++i) {
      float a = std::fabs(buf[i]);
      if (a > peak) peak = a;
    }
  }
  e.note_off(60);
  for (int b = 0; b < 40; ++b) e.render(buf, 256);
  std::printf("smoke peak=%.4f voices=%d alg=%d ok\n", peak, e.active_voice_count(),
              e.patch().algorithm);
  return peak > 0.001f ? 0 : 1;
}
