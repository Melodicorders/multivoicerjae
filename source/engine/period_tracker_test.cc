// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/period_tracker.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "engine/audio_history.h"
#include "engine/pitch_detector.h"
#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::Voice;

constexpr float kRate = 48000;

// A tracker with the history and the pitch it listens to.
class Listener {
 public:
  explicit Listener(float sample_rate) {
    history_->Prepare(sample_rate);
    pitch_.Prepare(sample_rate, history_->coarse_step());
    periods_->Prepare(sample_rate);
  }

  void Hear(float sample) {
    history_->Write(sample);
    pitch_.Update(*history_);
    periods_->Update(*history_, pitch_);
  }
  void Hear(const std::vector<float>& signal) {
    for (float sample : signal) Hear(sample);
  }

  void ForgetVoice() { periods_->Clear(history_->end()); }

  const PeriodTracker& periods() const { return *periods_; }
  const PeriodTracker::Period& newest() const {
    return periods_->period(periods_->count() - 1);
  }

 private:
  std::unique_ptr<AudioHistory> history_ = std::make_unique<AudioHistory>();
  PitchDetector pitch_;
  std::unique_ptr<PeriodTracker> periods_ = std::make_unique<PeriodTracker>();
};

class PeriodPlacesTest : public testing::TestWithParam<float> {};

TEST_P(PeriodPlacesTest, MarksEveryPeriodAtTheSamePhase) {
  const float rate = GetParam();
  for (float hz : {110.f, 220.f}) {
    SCOPED_TRACE(hz);
    Listener listener(rate);
    const std::vector<float> voice = Voice(hz, rate, static_cast<int>(rate));
    listener.Hear({voice.begin(), voice.begin() + voice.size() / 2});
    const int64_t first = listener.periods().count() - 1;
    const double start = listener.newest().place;
    listener.Hear({voice.begin() + voice.size() / 2, voice.end()});

    const int64_t last = listener.periods().count() - 1;
    ASSERT_GT(last - first, hz * 0.45);
    for (int64_t i = first; i <= last; i++) {
      const PeriodTracker::Period& period = listener.periods().period(i);
      ASSERT_TRUE(period.voiced);
      ASSERT_GT(period.similarity, 0.999);
      // Within a hundredth of a period, however far it has come.
      ASSERT_NEAR((period.place - start) * hz / rate, i - first, 0.01);
      ASSERT_LE(std::fabs(period.place - period.sample), 0.5);
    }
  }
}

INSTANTIATE_TEST_SUITE_P(SampleRates, PeriodPlacesTest,
                         testing::Values(44100.f, 48000.f, 96000.f, 192000.f));

TEST(PeriodTrackerTest, MarksSilenceEvery5Ms) {
  Listener listener(kRate);
  listener.Hear(std::vector<float>(48000));
  EXPECT_NEAR(listener.periods().count(), 200, 2);
  for (int64_t i = 1; i < listener.periods().count(); i++) {
    EXPECT_EQ(listener.periods().period(i).place, 240 * i);
    EXPECT_FALSE(listener.periods().period(i).voiced);
  }
}

TEST(PeriodTrackerTest, MeasuresLoudness) {
  Listener listener(kRate);
  listener.Hear(testing_support::Sine(220, 0.3f, kRate, 48000));
  EXPECT_NEAR(listener.newest().rms, 0.3 / std::sqrt(2), 0.002);
}

TEST(PeriodTrackerTest, HoldsAVowelFromItsThirdPeriodToItsEnd) {
  Listener listener(kRate);
  int64_t first_voiced = 0;
  for (float sample : Voice(110, kRate, 48000)) {
    listener.Hear(sample);
    if (first_voiced == 0 && listener.newest().voiced) {
      first_voiced = listener.periods().count() - 1;
      EXPECT_FALSE(listener.periods().is_held());
    }
    if (first_voiced > 0) {
      ASSERT_EQ(listener.periods().is_held(),
                listener.periods().count() - 1 >= first_voiced + 2);
    }
  }
  EXPECT_NEAR(listener.periods().held_since(), 4000, 480);  // 83 ms

  listener.Hear(std::vector<float>(960));  // 20 ms
  EXPECT_FALSE(listener.periods().is_held());
  EXPECT_GT(listener.periods().last_held(), 48000);
}

TEST(PeriodTrackerTest, LetsGoOfAVoiceThatDropsBelow42Percent) {
  for (float share : {0.35f, 0.5f}) {
    Listener listener(kRate);
    std::vector<float> voice = Voice(220, kRate, 28800);
    for (size_t i = 24000; i < voice.size(); i++) voice[i] *= share;
    listener.Hear(voice);
    EXPECT_TRUE(listener.newest().voiced);
    // For 0.1 s, before what counts as loud has fallen too.
    EXPECT_EQ(listener.periods().last_held() > 0, share < 0.42f) << share;
  }
}

TEST(PeriodTrackerTest, IgnoresAVoiceFarBelowTheLoudest) {
  // One second later the level is still at 82% of the singer's, and a voice
  // counts from 7% of the level and is held from 12%.
  struct Case {
    float share;
    bool is_voiced;
    bool is_held;
  };
  for (const Case& c :
       {Case{0.2f, true, true}, {0.09f, true, false}, {0.05f, false, false}}) {
    SCOPED_TRACE(c.share);
    Listener listener(kRate);
    listener.Hear(Voice(220, kRate, 24000));
    std::vector<float> quiet = Voice(220, kRate, 48000);
    for (float& sample : quiet) sample *= c.share;
    listener.Hear(quiet);
    EXPECT_EQ(listener.newest().voiced, c.is_voiced);
    EXPECT_EQ(listener.periods().is_held(), c.is_held);
  }
}

TEST(PeriodTrackerTest, ClearForgetsTheVoiceButNotThePlaces) {
  Listener listener(kRate);
  listener.Hear(Voice(220, kRate, 48000));
  const int64_t count = listener.periods().count();
  const double place = listener.newest().place;
  listener.ForgetVoice();
  EXPECT_FALSE(listener.periods().is_held());
  EXPECT_EQ(listener.periods().last_held(), 0);  // a second ago
  EXPECT_EQ(listener.periods().count(), count);
  EXPECT_EQ(listener.newest().place, place);
  for (int64_t i = 0; i < count; i++) {
    EXPECT_FALSE(listener.periods().period(i).voiced);
  }
}

}  // namespace
}  // namespace multivoicer
