// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/copy_leveler.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace multivoicer {
namespace {

constexpr int kUpdateInterval = 16;
constexpr float kSilence = 1e-9f;

}  // namespace

void CopyLeveler::Prepare(float sample_rate) {
  step_ = 1 - std::exp(-1 / (0.12f * sample_rate));
  for (Side& side : sides_) side = Side();
}

void CopyLeveler::Process(float left_power, float right_power, bool has_copies,
                          int64_t now, float& left, float& right) {
  const float wanted_powers[2] = {left_power, right_power};
  float* const samples[2] = {&left, &right};
  for (int i = 0; i < 2; i++) {
    Side& side = sides_[i];
    float& sample = *samples[i];
    side.wanted_power += step_ * (wanted_powers[i] - side.wanted_power);
    side.power += step_ * (sample * sample - side.power);
    if (now % kUpdateInterval == 0) {
      const float target =
          has_copies ? std::clamp(std::sqrt((side.wanted_power + kSilence) /
                                            (side.power + kSilence)),
                                  0.25f, 4.f)
                     : 1;
      side.gain = std::fabs(target - side.gain) < 1e-4f
                      ? target
                      : side.gain + 0.02f * (target - side.gain);
    }
    sample *= side.gain;
  }
}

}  // namespace multivoicer
