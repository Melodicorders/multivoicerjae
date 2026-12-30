// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_SONG_FINITE_H_
#define MULTIVOICER_SONG_FINITE_H_

#include <cstdint>
#include <cstring>

namespace multivoicer {

// Returns whether x is neither infinite nor NaN. It looks at the bits, because
// under -ffast-math the compiler believes that there are no such numbers, and
// drops std::isfinite().
//
// Known fault: when Clang optimizes with -ffast-math it drops this test too, so
// the released plugin lets such numbers through.
inline bool IsFinite(double x) {
  constexpr uint64_t kExponent = 0x7FF0000000000000;
  uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  return (bits & kExponent) != kExponent;
}

}  // namespace multivoicer

#endif  // MULTIVOICER_SONG_FINITE_H_
