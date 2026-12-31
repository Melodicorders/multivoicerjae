// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_PITCH_DETECTOR_H_
#define MULTIVOICER_ENGINE_PITCH_DETECTOR_H_

#include <cstdint>

#include "engine/audio_history.h"

namespace multivoicer {

// Finds the period of a voice from 75 to 900 Hz, every 2.5 ms.
//
// The period is the lag at which the signal is most like itself, by the
// normalised square difference of McLeod and Wyvill, "A Smarter Way to Find
// Pitch" (2005): 2 sum(x y) / sum(x^2 + y^2), which is 1 for two equal
// stretches. All lags are compared in the coarse copy first, and those around
// the best one again at the full rate, with a parabola between them. So are its
// whole fractions, since a period between two coarse lags can be missed there
// and a multiple of it found.
class PitchDetector {
 public:
  // Sets the sample rate in Hz and the step of the history's coarse copy, and
  // starts anew.
  void Prepare(float sample_rate, int coarse_step);

  // Forgets that a voice sounds, but not how it was.
  void Clear() { voiced_ = false; }

  // Call this after every AudioHistory::Write().
  void Update(const AudioHistory& history);

  bool voiced() const { return voiced_; }

  // Returns the period in samples. Without a voice it is the last one found.
  float period() const { return period_; }

  // Returns the loudest RMS so far, falling to 0.9995 of itself every
  // 2.5 ms.
  float level() const { return level_; }

  // Returns how far the pitch is above its average of the last 150 ms, in
  // octaves and limited to 0.04, half a semitone.
  float vibrato_octaves() const { return vibrato_octaves_; }

 private:
  // At most 21 kHz / 75 Hz lags, and one more at each end.
  static constexpr int kMaxCoarseLags = 400;

  void Detect(const AudioHistory& history);

  // Fills in the similarity at each coarse lag and returns the RMS of the
  // newest longest period.
  float CompareCoarsely(const AudioHistory& history, float* similarity) const;

  // Returns the coarse lag that is the period, or 0 if there is no peak.
  int ChooseLag(const float* similarity, float best) const;

  struct Peak {
    float lag;  // in samples
    float similarity;
  };

  // Returns the period in samples: the coarse lag or a whole fraction of it.
  float FindPeriod(const AudioHistory& history, int coarse_lag) const;

  // Returns the highest peak near a coarse lag.
  Peak Refine(const AudioHistory& history, int coarse_lag) const;

  float sample_rate_ = 0;
  int coarse_step_ = 1;
  int interval_ = 1;  // samples from one search to the next
  int shortest_period_ = 0;
  int longest_period_ = 0;

  bool voiced_ = false;
  float period_ = 0;
  float level_ = 0;
  float quick_pitch_ = 0;  // log2 of Hz, averaged over 8 ms
  float slow_pitch_ = 0;   // the same over 150 ms
  float vibrato_octaves_ = 0;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_PITCH_DETECTOR_H_
