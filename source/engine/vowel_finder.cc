// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/vowel_finder.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "engine/audio_history.h"
#include "engine/period_tracker.h"
#include "engine/vowel.h"

namespace multivoicer {
namespace {

using Period = PeriodTracker::Period;

// What a clean period is.
struct Strictness {
  float min_similarity;     // to the one before
  float max_length_change;  // from the one before, as a share
  float min_loudness;       // as a share of the singer's level
  bool wants_long_run;      // almost half of the time searched
};

constexpr Strictness kStrictnesses[] = {
    {0.95f, 0.03f, 0.12f, true},  {0.92f, 0.035f, 0.12f, true},
    {0.88f, 0.045f, 0.12f, true}, {0.82f, 0.06f, 0.12f, false},
    {0.74f, 0.08f, 0.07f, false}, {0.62f, 0.12f, 0.07f, false}};

constexpr int kMinPeriods = 4;

// Returns how far the grains around a period reach to either side.
int64_t Reach(const Period& period) {
  return static_cast<int64_t>(1.8f * period.length);
}

// The periods that may be taken.
class Candidates {
 public:
  Candidates(const PeriodTracker& periods, float level, int64_t begin)
      : periods_(periods),
        level_(level),
        begin_(begin),
        oldest_(std::max<int64_t>(
            2, periods.count() - PeriodTracker::kPeriods + 2)) {}

  // Returns the newest whose grains are complete at `now`.
  int64_t FindNewest(int64_t now) const {
    int64_t newest = periods_.count() - 1;
    while (newest > oldest_ && periods_.period(newest).sample +
                                       Reach(periods_.period(newest)) + 4 >=
                                   now) {
      newest--;
    }
    return newest;
  }

  // Returns the longest clean run up to `newest`, or an empty one.
  PeriodRun FindLongestRun(int64_t newest, const Strictness& strictness) const {
    PeriodRun longest = {0, 0};
    int64_t longest_samples = 0;
    int64_t last = newest;
    while (last > oldest_ && periods_.period(last).sample >= begin_) {
      if (!IsClean(last, strictness)) {
        last--;
        continue;
      }
      int64_t first = last;
      while (IsClean(first, strictness) &&
             last - first < Vowel::kMaxPeriods - 1) {
        first--;
      }
      const PeriodRun run = {first, last};
      if (Samples(run) > longest_samples) {
        longest_samples = Samples(run);
        longest = run;
      }
      last = first - 1;
    }
    return longest;
  }

  int64_t Samples(const PeriodRun& run) const {
    return periods_.period(run.last).sample - periods_.period(run.first).sample;
  }

  // Takes the quiet ends off a run, and the first and last period of a long
  // one.
  PeriodRun Trim(PeriodRun run) const {
    float loudest = 0;
    for (int64_t i = run.first; i <= run.last; i++) {
      loudest = std::max(loudest, periods_.period(i).rms);
    }
    const float quiet = 0.35f * loudest;
    while (run.last - run.first > 5 && periods_.period(run.last).rms < quiet) {
      run.last--;
    }
    while (run.last - run.first > 5 && periods_.period(run.first).rms < quiet) {
      run.first++;
    }
    if (run.last - run.first > 12) {
      run.last--;
      run.first++;
    }
    return run;
  }

 private:
  bool IsClean(int64_t index, const Strictness& strictness) const {
    if (index <= oldest_) return false;
    const Period& period = periods_.period(index);
    const Period& before = periods_.period(index - 1);
    return period.voiced && before.voiced && period.sample >= begin_ &&
           period.similarity > strictness.min_similarity &&
           std::fabs(period.length / before.length - 1) <
               strictness.max_length_change &&
           period.rms > strictness.min_loudness * level_;
  }

  const PeriodTracker& periods_;
  const float level_;
  const int64_t begin_;
  const int64_t oldest_;
};

// Turns the loudness of the periods, which `gain` holds, into the gains that
// make them even, and finds how far each is off the median pitch.
void LevelPeriods(float level, Vowel& vowel) {
  const int num_periods = vowel.num_periods;
  float lengths[Vowel::kMaxPeriods];
  std::copy_n(vowel.length, num_periods, lengths);
  std::nth_element(lengths, lengths + num_periods / 2, lengths + num_periods);
  const float median = lengths[num_periods / 2];

  float sum = 0;
  for (int i = 0; i < num_periods; i++) sum += vowel.gain[i];
  const float target = std::max(sum / num_periods, 0.35f * level);
  for (int i = 0; i < num_periods; i++) {
    vowel.gain[i] = target / std::max(vowel.gain[i], 1e-6f);
    vowel.pitch_offset[i] =
        std::clamp(std::log2(median / vowel.length[i]), -0.06f, 0.06f);
  }
}

}  // namespace

std::optional<PeriodRun> FindVowel(const PeriodTracker& periods,
                                   const AudioHistory& history, float level,
                                   float sample_rate, int64_t begin,
                                   float min_seconds) {
  const int64_t now = history.end();
  begin = std::max(
      {begin, now - AudioHistory::kSamples + 4096, static_cast<int64_t>(1)});
  const Candidates candidates(periods, level, begin);
  const int64_t newest = candidates.FindNewest(now);

  for (const Strictness& strictness : kStrictnesses) {
    float min_samples = min_seconds * sample_rate;
    if (strictness.wants_long_run) {
      min_samples = std::max(min_samples, 0.45f * (now - begin));
    }
    const PeriodRun run = candidates.FindLongestRun(newest, strictness);
    if (candidates.Samples(run) >= static_cast<int64_t>(min_samples) &&
        run.last - run.first >= kMinPeriods) {
      return candidates.Trim(run);
    }
  }
  return std::nullopt;
}

bool CopyVowel(const PeriodRun& run, const PeriodTracker& periods,
               const AudioHistory& history, float level, Vowel& vowel) {
  const Period& first = periods.period(run.first);
  const Period& last = periods.period(run.last);
  const int64_t begin = first.sample - Reach(first) - 8;
  const int64_t end = last.sample + Reach(last) + 8;
  vowel.num_samples =
      static_cast<int>(std::min<int64_t>(end - begin, Vowel::kMaxSamples));

  int count = 0;
  for (int64_t i = run.first; i <= run.last && count < Vowel::kMaxPeriods;
       i++) {
    const Period& period = periods.period(i);
    const auto place = static_cast<float>(period.place - begin);
    if (place + 1.8f * period.length + 4 > vowel.num_samples) break;
    vowel.place[count] = place;
    vowel.length[count] = period.length;
    vowel.gain[count] = period.rms;
    count++;
  }
  if (count < kMinPeriods) return false;
  vowel.num_periods = count;

  LevelPeriods(level, vowel);
  for (int i = 0; i < vowel.num_samples; i++) {
    vowel.samples[i] = history.At(begin + i);
  }
  return true;
}

}  // namespace multivoicer
