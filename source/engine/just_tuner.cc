// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/just_tuner.h"

#include <cstdint>

#include "music/just_intonation.h"
#include "music/scale.h"

namespace multivoicer {
namespace {

constexpr float kHandStopsSeconds = 0.06f;

// Keys lifted this soon after a press can complete a triad ...
constexpr float kLiftCompletesSeconds = 0.15f;
// ... or be the end of a chord change, not of a chord.
constexpr float kChordChangeSeconds = 0.25f;

}  // namespace

void HeldKeys::Add(int key) { keys_[key / 64] |= uint64_t{1} << (key % 64); }

Triad HeldKeys::FindTriad() const {
  int lowest = -1;
  int above = 0;  // a bit for each pitch class above the lowest key
  for (int key = 0; key < 128; key++) {
    if ((keys_[key / 64] >> (key % 64) & 1) == 0) continue;
    if (lowest < 0) lowest = key;
    above |= 1 << PitchClass(key - lowest);
  }
  if (above == (1 << 0 | 1 << 4 | 1 << 7)) return {lowest % 12, Third::kMajor};
  if (above == (1 << 0 | 1 << 3 | 1 << 7)) return {lowest % 12, Third::kMinor};
  return {};
}

void JustTuner::Prepare(float sample_rate) {
  *this = JustTuner();
  sample_rate_ = sample_rate;
  pressed_at_ = -1000000;  // long ago
}

JustTuner::Decision JustTuner::KeysChanged(const HeldKeys& keys, bool is_press,
                                           int64_t now) {
  if (is_press) pressed_at_ = now;
  if (is_press || now - pressed_at_ < Samples(kLiftCompletesSeconds)) {
    const Triad found = keys.FindTriad();
    if (found.root >= 0) {
      triad_ = found;
      is_new_ = false;
      return Decision::kTune;
    }
  }
  is_new_ = is_new_ || is_press;
  judge_at_ = now + Samples(kHandStopsSeconds);
  return Decision::kKeep;
}

JustTuner::Decision JustTuner::Judge(const HeldKeys& keys, bool is_silent,
                                     int64_t now) {
  const bool is_new =
      is_new_ || now - pressed_at_ < Samples(kChordChangeSeconds);
  judge_at_ = kNever;
  is_new_ = false;

  const Triad found = keys.FindTriad();
  if (found.root >= 0) {
    triad_ = found;
    return Decision::kTune;
  }
  if (is_new || is_silent) ForgetTriad();
  return is_new ? Decision::kRelease : Decision::kKeep;
}

void JustTuner::Adopt(const Triad& triad, int64_t now) {
  Restore(triad);
  judge_at_ = now + Samples(kHandStopsSeconds);
}

void JustTuner::Restore(const Triad& triad) {
  triad_ = triad;
  is_new_ = false;
  judge_at_ = kNever;
}

}  // namespace multivoicer
