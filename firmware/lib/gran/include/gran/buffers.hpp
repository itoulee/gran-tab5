#pragma once

#include "types.hpp"

namespace gran {

// Mono sample bank (heap/PSRAM). Filled at Engine construction.
struct SampleBank {
  float* data[kNumBuffers]{};
  int length = kBufferSamples;
  bool ready = false;

  bool allocate();
  void free();
  void generate_all(int sample_rate);
  const float* buffer(int id) const;
};

const char* buffer_name(int id);

} // namespace gran
