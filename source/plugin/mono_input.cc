// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/mono_input.h"

#include <cstdint>
#include <cstring>

namespace multivoicer {

namespace {

// Returns 0 for infinity, for what is no number, and from 8 up. Looks at the
// bits, since fast maths would remove a comparison.
float Clean(float sample) {
  uint32_t bits;
  std::memcpy(&bits, &sample, sizeof bits);
  constexpr uint32_t kExponent = 0x7F800000;
  constexpr uint32_t kExponentOf8 = 0x41000000;
  return (bits & kExponent) >= kExponentOf8 ? 0.f : sample;
}

}  // namespace

void MonoInput::Mix(const float* left, const float* right, float* mono,
                    int num_samples) {
  constexpr float kStep = 1e-4f;
  constexpr float kSilentShare = 0.001f;  // of the other side's power

  for (int i = 0; i < num_samples; i++) {
    const float l = Clean(left[i]);
    const float r = Clean(right[i]);
    left_power_ += kStep * (l * l - left_power_);
    right_power_ += kStep * (r * r - right_power_);
    if (right_power_ < kSilentShare * left_power_) {
      mono[i] = l;
    } else if (left_power_ < kSilentShare * right_power_) {
      mono[i] = r;
    } else {
      mono[i] = 0.5f * (l + r);
    }
  }
}

}  // namespace multivoicer
