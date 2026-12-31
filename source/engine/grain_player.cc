// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/grain_player.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

#include "engine/audio_history.h"
#include "engine/vowel.h"

namespace multivoicer {
namespace {

// Returns the curve through `b` and `c` at `fraction` of the way between them
// (Catmull-Rom); `a` and `d` are their neighbours.
float Interpolate(float a, float b, float c, float d, float fraction) {
  return b + 0.5f * fraction *
                 (c - a +
                  fraction * (2 * a - 5 * b + 4 * c - d +
                              fraction * (3 * (b - c) + d - a)));
}

}  // namespace

GrainWindow::GrainWindow() {
  for (int i = 0; i < kSteps + 2; i++) {
    values_[i] = 0.5f * (1 + std::cos(M_PI * std::min(i, kSteps) /
                                      static_cast<double>(kSteps)));
  }
}

float GrainWindow::At(float distance) const {
  const float place = distance * kSteps;
  const int index = static_cast<int>(place);
  return values_[index] +
         (place - index) * (values_[index + 1] - values_[index]);
}

void GrainPlayer::Add(const Grain& grain) {
  for (Slot& slot : slots_) {
    if (!slot.is_on) {
      slot = {grain, true};
      return;
    }
  }
}

void GrainPlayer::Clear() {
  for (Slot& slot : slots_) slot.is_on = false;
}

float GrainPlayer::Play(int64_t now, const AudioHistory& history,
                        const GrainWindow& window) {
  float sum = 0;
  for (Slot& slot : slots_) {
    if (!slot.is_on) continue;
    const Grain& grain = slot.grain;
    const float distance = static_cast<float>(now - grain.centre);
    if (distance >= grain.half_length) {
      slot.is_on = false;
      continue;
    }
    if (distance <= -grain.half_length) continue;

    const double place = grain.source + distance * grain.speed;
    const int64_t before = static_cast<int64_t>(std::floor(place));
    const float fraction = static_cast<float>(place - before);
    float sample;
    if (grain.vowel == nullptr) {
      sample =
          Interpolate(history.At(before - 1), history.At(before),
                      history.At(before + 1), history.At(before + 2), fraction);
    } else {
      if (before < 1 || before > grain.vowel->num_samples - 3) continue;
      const float* samples = grain.vowel->samples + before;
      sample = Interpolate(samples[-1], samples[0], samples[1], samples[2],
                           fraction);
    }
    sum += grain.gain * window.At(std::fabs(distance) / grain.half_length) *
           sample;
  }
  return sum;
}

bool GrainPlayer::IsPlaying(const Vowel& vowel) const {
  return std::any_of(std::begin(slots_), std::end(slots_),
                     [&vowel](const Slot& slot) {
                       return slot.is_on && slot.grain.vowel == &vowel;
                     });
}

}  // namespace multivoicer
