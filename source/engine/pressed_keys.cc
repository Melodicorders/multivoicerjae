// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/pressed_keys.h"

#include <algorithm>
#include <cstdint>

namespace multivoicer {

void PressedKeys::Press(int key, bool is_repeat_ignored) {
  constexpr int kMostRepeats = 250;
  if (counts_[key] < (is_repeat_ignored ? 1 : kMostRepeats)) counts_[key]++;
}

bool PressedKeys::Lift(int key) {
  if (counts_[key] > 0) counts_[key]--;
  return counts_[key] == 0;
}

void PressedKeys::LiftAll() {
  for (uint8_t& count : counts_) count = 0;
}

void PressedKeys::ForgetRepeats() {
  for (uint8_t& count : counts_) count = std::min<uint8_t>(count, 1);
}

int PressedKeys::FindPitchClasses() const {
  int mask = 0;
  for (int key = 0; key < kNumKeys; key++) {
    if (IsDown(key)) mask |= 1 << (key % 12);
  }
  return mask;
}

}  // namespace multivoicer
