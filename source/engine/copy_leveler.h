// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_COPY_LEVELER_H_
#define MULTIVOICER_ENGINE_COPY_LEVELER_H_

#include <cstdint>

namespace multivoicer {

// Holds the sum of a voice's copies at an even level. Copies sing one pitch, so
// by chance they add up or cancel for seconds on end. On either side their sum
// is held at the power that strangers' voices would have, with 0.12 s to react
// and 12 dB to do it in.
class CopyLeveler {
 public:
  // Sets the sample rate and starts anew.
  void Prepare(float sample_rate);

  // Levels one frame of the sum. `left_power` and `right_power` are the sums of
  // the copies' squares. `has_copies`: more than one is playing; else the level
  // goes back to what it is by itself. `now` is the time in samples.
  void Process(float left_power, float right_power, bool has_copies,
               int64_t now, float& left, float& right);

  // Returns whether the sum passes unchanged.
  bool IsNeutral() const { return sides_[0].gain == 1 && sides_[1].gain == 1; }

 private:
  struct Side {
    float wanted_power = 0;
    float power = 0;
    float gain = 1;
  };

  float step_ = 0;  // for each sample, 0 to 1
  Side sides_[2];
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_COPY_LEVELER_H_
