// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/vowel_finder.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "engine/audio_history.h"
#include "engine/period_tracker.h"
#include "engine/pitch_detector.h"
#include "engine/vowel.h"
#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::Noise;
using testing_support::Voice;

constexpr int kRate = 48000;

class VowelFinderTest : public testing::Test {
 protected:
  VowelFinderTest() {
    history_->Prepare(kRate);
    pitch_.Prepare(kRate, history_->coarse_step());
    periods_->Prepare(kRate);
  }

  void Hear(const std::vector<float>& signal, float gain = 1) {
    for (float sample : signal) {
      history_->Write(gain * sample);
      pitch_.Update(*history_);
      periods_->Update(*history_, pitch_);
    }
  }
  void Sing(double seconds, float gain = 1, float hz = 200) {
    Hear(Voice(hz, kRate, Samples(seconds)), gain);
  }
  void Pause(double seconds) { Hear(std::vector<float>(Samples(seconds))); }

  // Looks for a vowel in the last `seconds`.
  std::optional<PeriodRun> Find(double seconds, float min_seconds) const {
    return FindVowel(*periods_, *history_, pitch_.level(), kRate,
                     history_->end() - Samples(seconds), min_seconds);
  }
  bool Copy(const PeriodRun& run) {
    return CopyVowel(run, *periods_, *history_, pitch_.level(), *vowel_);
  }

  static int Samples(double seconds) {
    return static_cast<int>(std::lround(seconds * kRate));
  }
  const PeriodTracker::Period& PeriodAt(int64_t index) const {
    return periods_->period(index);
  }
  double SecondsAt(int64_t index) const {
    return static_cast<double>(PeriodAt(index).sample) / kRate;
  }

  const std::unique_ptr<AudioHistory> history_ =
      std::make_unique<AudioHistory>();
  PitchDetector pitch_;
  const std::unique_ptr<PeriodTracker> periods_ =
      std::make_unique<PeriodTracker>();
  const std::unique_ptr<Vowel> vowel_ = std::make_unique<Vowel>();
};

TEST_F(VowelFinderTest, TakesWhatWasSungSinceTheBeginning) {
  Sing(1);
  const std::optional<PeriodRun> run = Find(0.3, 0.05f);
  ASSERT_TRUE(run);
  EXPECT_GE(SecondsAt(run->first), 0.7);
  EXPECT_LT(SecondsAt(run->first), 0.72);
  // The grains around the last period are complete.
  const PeriodTracker::Period& last = PeriodAt(run->last);
  EXPECT_LT(last.sample + 1.8 * last.length, kRate);
  EXPECT_GT(SecondsAt(run->last), 0.97);
}

TEST_F(VowelFinderTest, FindsNothingInSilenceAndNoise) {
  Pause(0.5);
  EXPECT_FALSE(Find(0.5, 0.02f));
  Hear(Noise(1, 0.3f, kRate / 2));
  EXPECT_FALSE(Find(0.5, 0.02f));
}

TEST_F(VowelFinderTest, FindsNothingShorterThanAsked) {
  Pause(0.3);
  Sing(0.2);
  Pause(0.05);
  EXPECT_FALSE(Find(0.5, 0.25f));
  EXPECT_TRUE(Find(0.5, 0.1f));
}

TEST_F(VowelFinderTest, TakesTheLongestOfSeveral) {
  Sing(0.4);
  Pause(0.1);
  Sing(0.2);
  Pause(0.1);
  const std::optional<PeriodRun> run = Find(0.8, 0.05f);
  ASSERT_TRUE(run);
  EXPECT_LT(SecondsAt(run->last), 0.42);
  for (int64_t i = run->first; i <= run->last; i++) {
    EXPECT_TRUE(PeriodAt(i).voiced) << i;
  }
}

TEST_F(VowelFinderTest, PrefersTheCleanPartOfAVowel) {
  std::vector<float> voice = Voice(200, kRate, kRate);
  const std::vector<float> noise = Noise(1, 0.12f, kRate);
  for (int i = kRate * 6 / 10; i < kRate; i++) voice[i] += noise[i];
  Hear(voice);

  const std::optional<PeriodRun> clean = Find(0.7, 0.05f);
  ASSERT_TRUE(clean);
  EXPECT_LT(SecondsAt(clean->last), 0.62);

  // Where nothing better is, it takes the rough part.
  const std::optional<PeriodRun> rough = Find(0.35, 0.05f);
  ASSERT_TRUE(rough);
  float least_similar = 1;
  for (int64_t i = rough->first; i <= rough->last; i++) {
    least_similar = std::min(least_similar, PeriodAt(i).similarity);
  }
  EXPECT_LT(least_similar, 0.95);
}

TEST_F(VowelFinderTest, LeavesQuietEndsOut) {
  // Comes up and dies away by 20 dB in 0.1 s.
  std::vector<float> voice = Voice(200, kRate, kRate / 2);
  for (int i = 0; i < kRate / 2; i++) {
    const double seconds = static_cast<double>(i) / kRate;
    const double quiet = std::max({0.0, 0.1 - seconds, seconds - 0.4});
    voice[i] *= static_cast<float>(std::pow(10, -10 * quiet));
  }
  Hear(voice);
  const std::optional<PeriodRun> run = Find(0.5, 0.05f);
  ASSERT_TRUE(run);
  float quietest = 1;
  float loudest = 0;
  for (int64_t i = run->first; i <= run->last; i++) {
    quietest = std::min(quietest, PeriodAt(i).rms);
    loudest = std::max(loudest, PeriodAt(i).rms);
  }
  EXPECT_GT(quietest, 0.35 * loudest);
  EXPECT_LT(quietest, 0.45 * loudest);
}

TEST_F(VowelFinderTest, LeavesAVowelOutThatIsTooQuiet) {
  Sing(0.5);
  Sing(0.3, 0.05f);
  EXPECT_FALSE(Find(0.25, 0.05f));
}

TEST_F(VowelFinderTest, PrefersALoudVowelToALongerQuietOne) {
  Sing(0.3);
  Sing(0.35, 0.1f);
  const std::optional<PeriodRun> run = Find(0.62, 0.05f);
  ASSERT_TRUE(run);
  EXPECT_LT(SecondsAt(run->last), 0.32);
}

TEST_F(VowelFinderTest, NeedsMoreThanAFewPeriods) {
  Sing(0.5, 1, 80);
  EXPECT_FALSE(Find(0.06, 0.02f));
  EXPECT_TRUE(Find(0.12, 0.02f));
}

TEST_F(VowelFinderTest, TakesALongRoughVowelRatherThanAShortCleanOne) {
  std::vector<float> voice = Voice(200, kRate, kRate);
  const std::vector<float> noise = Noise(1, 0.06f, kRate);
  for (int i = kRate / 2; i < kRate; i++) voice[i] += noise[i];
  Hear(voice);
  const std::optional<PeriodRun> run = Find(0.65, 0.05f);
  ASSERT_TRUE(run);
  EXPECT_GT(SecondsAt(run->last), 0.7);
}

TEST_F(VowelFinderTest, StaysAmongThePeriodsThatAreKept) {
  Sing(3, 1, 300);
  Pause(0.1);
  Sing(1.3, 1, 300);
  ASSERT_GT(periods_->count(), PeriodTracker::kPeriods);
  const std::optional<PeriodRun> run = Find(5, 0.05f);
  ASSERT_TRUE(run);
  EXPECT_GT(run->first, periods_->count() - PeriodTracker::kPeriods);
  EXPECT_LT(SecondsAt(run->last), 3.05);  // the longer one, as far as is kept
}

TEST_F(VowelFinderTest, CopiesTheSoundAndItsPeriods) {
  Sing(0.5);
  const std::optional<PeriodRun> run = Find(0.3, 0.05f);
  ASSERT_TRUE(run);
  ASSERT_TRUE(Copy(*run));

  ASSERT_EQ(vowel_->num_periods, run->last - run->first + 1);
  for (int i = 0; i < vowel_->num_periods; i++) {
    const PeriodTracker::Period& period = PeriodAt(run->first + i);
    EXPECT_NEAR(vowel_->length[i], 240, 0.5);
    EXPECT_NEAR(vowel_->gain[i], 1, 0.01);
    EXPECT_NEAR(vowel_->pitch_offset[i], 0, 0.002);
    // A grain reaches 1.8 periods to either side.
    ASSERT_GE(vowel_->place[i] - 1.8 * 240, 0);
    ASSERT_LT(vowel_->place[i] + 1.8 * 240, vowel_->num_samples);
    const auto nearest = static_cast<int>(std::lround(vowel_->place[i]));
    EXPECT_EQ(vowel_->samples[nearest], history_->At(period.sample)) << i;
  }
}

TEST_F(VowelFinderTest, EvensOutTheLoudness) {
  std::vector<float> voice = Voice(200, kRate, kRate / 2);
  for (int i = 0; i < kRate / 2; i++) voice[i] *= 1 - 1.f * i / kRate;
  Hear(voice);
  const std::optional<PeriodRun> run = Find(0.4, 0.05f);
  ASSERT_TRUE(run);
  ASSERT_TRUE(Copy(*run));
  float sum = 0;
  for (int i = 0; i < vowel_->num_periods; i++) {
    sum += PeriodAt(run->first + i).rms;
  }
  for (int i = 0; i < vowel_->num_periods; i++) {
    EXPECT_NEAR(vowel_->gain[i] * PeriodAt(run->first + i).rms,
                sum / vowel_->num_periods, 1e-4);
  }

  // A quiet vowel comes up to 35% of the singer's level.
  ASSERT_TRUE(CopyVowel(*run, *periods_, *history_, 10, *vowel_));
  EXPECT_NEAR(vowel_->gain[0] * PeriodAt(run->first).rms, 3.5, 1e-3);
}

TEST_F(VowelFinderTest, KnowsHowFarEachPeriodIsOffTheMedianPitch) {
  // A fast slide of an octave: the ends are further off than is kept.
  std::vector<float> voice;
  double phase = 0;
  for (int i = 0; i < kRate / 2; i++) {
    phase += 150 * std::exp2(2.0 * i / kRate) / kRate;
    double sample = 0;
    for (int k = 1; k <= 6; k++) sample += std::sin(2 * M_PI * k * phase) / k;
    voice.push_back(static_cast<float>(0.15 * sample));
  }
  Hear(voice);
  const std::optional<PeriodRun> run = Find(0.3, 0.05f);
  ASSERT_TRUE(run);
  ASSERT_TRUE(Copy(*run));
  const int num_periods = vowel_->num_periods;
  EXPECT_EQ(vowel_->pitch_offset[0], -0.06f);
  EXPECT_NEAR(vowel_->pitch_offset[num_periods / 2], 0, 0.01);
  EXPECT_EQ(vowel_->pitch_offset[num_periods - 1], 0.06f);
}

TEST_F(VowelFinderTest, CopiesNoMoreThanFits) {
  Sing(4, 1, 110);
  const std::optional<PeriodRun> run = Find(3.5, 0.05f);
  ASSERT_TRUE(run);
  ASSERT_TRUE(Copy(*run));
  EXPECT_EQ(vowel_->num_samples, Vowel::kMaxSamples);
  EXPECT_LT(vowel_->num_periods, run->last - run->first);
  const int last = vowel_->num_periods - 1;
  EXPECT_LT(vowel_->place[last] + 1.8f * vowel_->length[last],
            Vowel::kMaxSamples);
}

TEST_F(VowelFinderTest, DoesNotCopyLessThanFourPeriods) {
  Sing(0.5);
  const int64_t last = periods_->count() - 5;
  EXPECT_FALSE(Copy({last - 2, last}));
  EXPECT_TRUE(Copy({last - 3, last}));
}

}  // namespace
}  // namespace multivoicer
