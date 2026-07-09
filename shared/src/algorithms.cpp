#include "fm1/algorithms.hpp"

namespace fm1 {

// Helper macros for readable tables
// mod_mask bits: bit n means "modulated by op n" (0-based)
// Carriers contribute to mix; modulators only feed others.

static constexpr Algorithm kAlgs[kNumAlgs] = {
    // 1: 1→2→3→4→5→6c  (stack)  actually classic: 6->5->4->3->2->1c with fb on 6
    {{{0x00, false}, {0x01, false}, {0x02, false}, {0x04, false}, {0x08, false}, {0x10, true}}, 0},
    // 2
    {{{0x00, false}, {0x01, false}, {0x02, false}, {0x04, false}, {0x08, true}, {0x00, true}}, 0},
    // 3
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x00, false}, {0x08, false}, {0x10, true}}, 3},
    // 4
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x00, false}, {0x08, true}, {0x00, true}}, 3},
    // 5
    {{{0x00, false}, {0x01, true}, {0x00, false}, {0x04, true}, {0x00, false}, {0x10, true}}, 0},
    // 6
    {{{0x00, false}, {0x01, true}, {0x00, false}, {0x04, true}, {0x00, false}, {0x10, true}}, 4},
    // 7
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x00, false}, {0x08, true}, {0x10, true}}, 0},
    // 8
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x00, false}, {0x08, true}, {0x10, true}}, 3},
    // 9
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x00, false}, {0x08, true}, {0x10, true}}, 1},
    // 10
    {{{0x00, false}, {0x01, true}, {0x00, false}, {0x04, false}, {0x08, true}, {0x10, true}}, 2},
    // 11
    {{{0x00, false}, {0x01, true}, {0x00, false}, {0x04, false}, {0x08, true}, {0x10, true}}, 0},
    // 12
    {{{0x00, false}, {0x01, true}, {0x02, true}, {0x00, false}, {0x08, true}, {0x10, true}}, 1},
    // 13
    {{{0x00, false}, {0x01, true}, {0x02, true}, {0x00, false}, {0x08, true}, {0x10, true}}, 0},
    // 14
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x00, false}, {0x08, false}, {0x18, true}}, 0},
    // 15
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x00, false}, {0x08, false}, {0x18, true}}, 1},
    // 16
    {{{0x00, false}, {0x01, true}, {0x00, false}, {0x04, true}, {0x00, false}, {0x10, true}}, 0},
    // 17 (variant)
    {{{0x00, false}, {0x01, true}, {0x00, false}, {0x04, true}, {0x10, true}, {0x00, true}}, 0},
    // 18
    {{{0x00, false}, {0x01, false}, {0x03, true}, {0x00, false}, {0x08, true}, {0x10, true}}, 0},
    // 19
    {{{0x00, false}, {0x01, true}, {0x00, false}, {0x04, true}, {0x08, true}, {0x00, true}}, 0},
    // 20
    {{{0x00, false}, {0x01, true}, {0x02, true}, {0x00, false}, {0x08, true}, {0x00, true}}, 0},
    // 21
    {{{0x00, false}, {0x01, true}, {0x02, true}, {0x04, true}, {0x00, false}, {0x10, true}}, 0},
    // 22
    {{{0x00, false}, {0x01, true}, {0x00, false}, {0x04, true}, {0x08, true}, {0x10, true}}, 0},
    // 23
    {{{0x00, false}, {0x01, true}, {0x00, false}, {0x04, true}, {0x00, true}, {0x00, true}}, 0},
    // 24
    {{{0x00, false}, {0x01, true}, {0x00, true}, {0x00, true}, {0x00, true}, {0x00, true}}, 0},
    // 25
    {{{0x00, false}, {0x01, true}, {0x00, true}, {0x00, true}, {0x00, true}, {0x00, true}}, 0},
    // 26
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x00, false}, {0x08, true}, {0x00, true}}, 0},
    // 27
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x00, false}, {0x08, true}, {0x00, true}}, 1},
    // 28
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x04, true}, {0x00, true}, {0x00, true}}, 0},
    // 29
    {{{0x00, false}, {0x01, true}, {0x00, false}, {0x04, true}, {0x00, true}, {0x00, true}}, 0},
    // 30
    {{{0x00, false}, {0x01, false}, {0x02, true}, {0x00, true}, {0x00, true}, {0x00, true}}, 0},
    // 31
    {{{0x00, false}, {0x01, true}, {0x00, true}, {0x00, true}, {0x00, true}, {0x00, true}}, 0},
    // 32: all carriers
    {{{0x00, true}, {0x00, true}, {0x00, true}, {0x00, true}, {0x00, true}, {0x00, true}}, 0},
};

const Algorithm& algorithm(int alg_1_based) {
  int i = alg_1_based - 1;
  if (i < 0) i = 0;
  if (i >= kNumAlgs) i = kNumAlgs - 1;
  return kAlgs[i];
}

} // namespace fm1
