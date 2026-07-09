#pragma once

#include "types.hpp"

namespace fm1 {

// DX7-style algorithm graph.
// For each algorithm (0..31), ops are processed in order; each op has a modulator source mask
// and a carrier flag. Feedback is applied on operator index feedback_op.

struct AlgOp {
  uint8_t mod_mask; // bit i = modulated by operator i (after that op's output this block)
  bool is_carrier;
};

struct Algorithm {
  AlgOp ops[kNumOps];
  uint8_t feedback_op; // which op receives self-feedback
};

// Compact DX7 algorithms 1-32 (index 0 = alg 1).
// Encoding simplified: sequential dependency; carriers summed to output.
const Algorithm& algorithm(int alg_1_based);

} // namespace fm1
