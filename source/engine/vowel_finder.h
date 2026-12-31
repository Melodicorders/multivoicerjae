// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_VOWEL_FINDER_H_
#define MULTIVOICER_ENGINE_VOWEL_FINDER_H_

#include <cstdint>
#include <optional>

#include "engine/audio_history.h"
#include "engine/period_tracker.h"
#include "engine/vowel.h"

namespace multivoicer {

// Periods in a row, by their numbers in the tracker.
struct PeriodRun {
  int64_t first;
  int64_t last;
};

// Finds the longest clean run of periods from the time `begin` until now. It
// looks strictly first, then more forgivingly, so a steady vowel is taken clean
// and a rough one is still taken. `level` is how loud the singer is, as
// PitchDetector::level(). Returns nothing if no run is `min_seconds` long.
std::optional<PeriodRun> FindVowel(const PeriodTracker& periods,
                                   const AudioHistory& history, float level,
                                   float sample_rate, int64_t begin,
                                   float min_seconds);

// Copies a run out of the history. Returns false, with the vowel unusable, if
// fewer than four of its periods fit.
bool CopyVowel(const PeriodRun& run, const PeriodTracker& periods,
               const AudioHistory& history, float level, Vowel& vowel);

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_VOWEL_FINDER_H_
