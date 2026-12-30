// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_DSP_DE_ESSER_H_
#define MULTIVOICER_DSP_DE_ESSER_H_

#include "dsp/filter.h"

namespace multivoicer {

// Turns down only the band above 5.5 kHz, when it outweighs the rest of the
// voice, whatever the level. With r = envelope of the band / envelope of the
// whole, p = amount in percent and t = 0.62 - 0.004 p, the band's gain for r >
// t is max((t / r)^(1.2 + 0.018 p), 10^((-3 - 0.15 p) / 20)), and 1 otherwise.
class DeEsser {
 public:
  // Sets the sample rate in Hz.
  void Prepare(float sample_rate);

  // Sets the split. Out of use, it clears the split filter and returns the gain
  // to 1; the envelopes are kept.
  void Configure(bool in_use);

  // Chooses the gain of the band from the envelopes so far.
  void Update(bool in_use, float amount_percent);

  // `weight` is 0 to 1. With one channel the two samples are equal and only one
  // is filtered.
  void Process(int channels, float weight, float frame[2]);

  float reported_gain() const { return reported_gain_; }

 private:
  static constexpr float kSplitHz = 5500;

  float sample_rate_ = 48000;

  float band_release_ = 0, full_release_ = 0;
  float down_coefficient_ = 0, up_coefficient_ = 0;

  Filter split_;
  float band_envelope_ = 0, full_envelope_ = 0;

  float gain_ = 1, target_ = 1;
  float reported_gain_ = 0;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_DSP_DE_ESSER_H_
