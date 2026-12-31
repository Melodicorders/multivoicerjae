// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_PERIOD_TRACKER_H_
#define MULTIVOICER_ENGINE_PERIOD_TRACKER_H_

#include <cstdint>

#include "engine/audio_history.h"
#include "engine/pitch_detector.h"

namespace multivoicer {

// Marks where each period of the voice lies, always at the same phase, and
// tells whether a steady vowel is held.
//
// Each place is where the wave is most like the wave around the place before.
// Places lie between samples: rounded to whole ones they would creep along a
// steady voice, always the same way, and put every voice made from it out of
// tune. Without a voice there is a period every 5 ms.
class PeriodTracker {
 public:
  static constexpr int kPeriods = 1024;

  struct Period {
    int64_t sample;    // the sample nearest to `place`
    double place;      // counted as in AudioHistory, but between samples
    float length;      // in samples
    float rms;         // of the samples around it, one period long
    float similarity;  // to the period before; 1 is identical
    bool voiced;
  };

  // Sets the sample rate in Hz and starts anew, with one period at sample 0.
  void Prepare(float sample_rate);

  // Forgets the voice but not where the periods were, for when the host merely
  // stops. `now` is the end of the history.
  void Clear(int64_t now);

  // Call this after every PitchDetector::Update().
  void Update(const AudioHistory& history, const PitchDetector& pitch);

  // Returns how many periods there were. The newest is count() - 1.
  int64_t count() const { return count_; }

  // Returns a period, which must be one of the newest kPeriods.
  const Period& period(int64_t index) const {
    return periods_[index % kPeriods];
  }

  // Returns whether a steady vowel sounds, for three periods at least.
  bool is_held() const { return is_held_; }

  // Returns the time at which the latest vowel became held.
  int64_t held_since() const { return held_since_; }

  // Returns the time at which the latest vowel ended.
  int64_t last_held() const { return last_held_; }

 private:
  // Takes in whether the newest period is part of a steady vowel.
  void UpdateHold(bool is_steady, int64_t now);

  float sample_rate_ = 0;
  int64_t count_ = 0;

  float recent_rms_ = 0;  // the loudest, falling with a time constant of 0.3 s
  int steady_periods_ = 0;
  bool is_held_ = false;
  int64_t held_since_ = 0;
  int64_t last_held_ = 0;
  Period periods_[kPeriods];
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_PERIOD_TRACKER_H_
