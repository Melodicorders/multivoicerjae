// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/pitch_corrector.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>

#include "engine/audio_history.h"
#include "engine/period_tracker.h"
#include "engine/pitch_detector.h"
#include "engine/smoothing.h"
#include "music/just_intonation.h"

namespace multivoicer {
namespace {

constexpr float kRate = 48000;
constexpr int kChromatic = 0xFFF;
constexpr int kCMajorScale = 0xAB5;

class PitchCorrectorTest : public testing::Test {
 protected:
  PitchCorrectorTest() {
    history_->Prepare(kRate);
    detector_.Prepare(kRate, history_->coarse_step());
    periods_->Prepare(kRate);
    corrector_.Prepare(kRate);
  }

  // Sings a pitch with a vibrato of 5.6 Hz, `depth` semitones to either side.
  void Sing(double pitch, double seconds, double depth = 0) {
    for (int i = 0; i < seconds * kRate; i++) {
      time_ += 1 / kRate;
      const double now = pitch + depth * std::sin(2 * M_PI * 5.6 * time_);
      phase_ += 440 * std::exp2((now - 69) / 12) / kRate;
      double sample = 0;
      for (int k = 1; k <= 6; k++) {
        sample += std::sin(2 * M_PI * k * phase_) / k;
      }
      loudness_ *= fade_;
      Hear(static_cast<float>(0.15 * loudness_ * sample));
      lowest_ = std::min(lowest_, corrector_.pitch());
      highest_ = std::max(highest_, corrector_.pitch());
    }
  }
  // Lets the voice die away, by 60 dB in 0.1 s.
  void FadeOut(double pitch, double seconds, double depth) {
    fade_ = std::pow(0.001, 1 / (0.1 * kRate));
    Sing(pitch, seconds, depth);
    fade_ = 1;
    loudness_ = 1;
  }
  void Pause(double seconds) {
    for (int i = 0; i < seconds * kRate; i++) Hear(0);
  }

  // Returns the range of the pitch from now on.
  void StartMeasuring() {
    lowest_ = 1000;
    highest_ = -1000;
  }
  float middle() const { return (highest_ + lowest_) / 2; }
  float range() const { return highest_ - lowest_; }

  CorrectionSettings settings_ = {true, kChromatic, kChromatic, 10,
                                  1,    1,          0.25f};
  Triad triad_;
  float reference_ = 0;
  PitchCorrector corrector_;

 private:
  void Hear(float sample) {
    history_->Write(sample);
    detector_.Update(*history_);
    periods_->Update(*history_, detector_);
    if (history_->end() % kUpdateInterval == 0) {
      corrector_.Update(settings_, triad_, reference_, detector_, *periods_,
                        history_->end());
    }
  }

  std::unique_ptr<AudioHistory> history_ = std::make_unique<AudioHistory>();
  PitchDetector detector_;
  std::unique_ptr<PeriodTracker> periods_ = std::make_unique<PeriodTracker>();
  double time_ = 0;
  double phase_ = 0;
  double loudness_ = 1;
  double fade_ = 1;
  float lowest_ = 0;
  float highest_ = 0;
};

TEST_F(PitchCorrectorTest, MovesTheSingerToTheNote) {
  Sing(57.3, 0.6);
  EXPECT_EQ(corrector_.note(), 57);
  EXPECT_NEAR(corrector_.pitch(), 57, 0.01);
  EXPECT_NEAR(corrector_.correction(), -0.3, 0.01);
}

TEST_F(PitchCorrectorTest, MovesTheSingerByTheAmount) {
  settings_.amount = 0.5f;
  Sing(57.3, 0.6);
  EXPECT_NEAR(corrector_.pitch(), 57.15, 0.01);
}

TEST_F(PitchCorrectorTest, WhenOffOnlySaysWhatItWouldDo) {
  settings_.is_on = false;
  Sing(57.3, 0.6);
  EXPECT_NEAR(corrector_.pitch(), 57.3, 0.01);
  EXPECT_NEAR(corrector_.correction(), -0.3, 0.01);
}

TEST_F(PitchCorrectorTest, SpeedIsATimeConstant) {
  settings_.speed_ms = 200;
  Sing(57.3, 0.5);
  settings_.amount = 0;  // back to the pitch as sung
  Sing(57.3, 0.2);
  EXPECT_NEAR(corrector_.correction() / -0.3, 0.918 * 0.368, 0.03);
}

TEST_F(PitchCorrectorTest, TunesToTheReferenceAndTheTriad) {
  reference_ = 0.4f;
  Sing(57.7, 0.6);
  EXPECT_EQ(corrector_.note(), 57);
  EXPECT_NEAR(corrector_.pitch(), 57.4, 0.01);
  triad_ = {5, Third::kMajor};  // F, with A as its third
  Sing(57.7, 0.3);
  EXPECT_NEAR(corrector_.pitch(), 57.4 - 0.137, 0.01);
}

TEST_F(PitchCorrectorTest, KeepsTheVibratoAndScalesIt) {
  // Corrected fast, the vibrato would be flattened if it were not split off.
  for (float vibrato : {0.f, 1.f, 2.f}) {
    SCOPED_TRACE(vibrato);
    settings_.vibrato = vibrato;
    Sing(57.3, 0.8, 0.3);
    StartMeasuring();
    Sing(57.3, 0.5, 0.3);
    EXPECT_NEAR(middle(), 57, 0.05);
    EXPECT_NEAR(range(), 0.6 * vibrato, 0.1);
  }
}

TEST_F(PitchCorrectorTest, AVibratoAcrossTwoNotesStaysOnOne) {
  Sing(57.3, 0.5, 0.6);
  for (int i = 0; i < 50; i++) {
    Sing(57.3, 0.01, 0.6);
    ASSERT_EQ(corrector_.note(), 57);
  }
}

TEST_F(PitchCorrectorTest, FollowsAStepAtOnce) {
  Sing(57, 0.5);
  Sing(59, 0.05);
  EXPECT_EQ(corrector_.note(), 59);
  EXPECT_NEAR(corrector_.pitch(), 59, 0.05);
}

TEST_F(PitchCorrectorTest, TrustsTheWobbleOnlyAfterAWhile) {
  Sing(57, 0.5, 0.3);
  // A new note: nothing for 0.12 s, all of it after 0.32 s.
  Sing(60, 0.03);
  float largest = 0;
  for (int i = 0; i < 80; i++) {
    Sing(60, 0.001, 0.3);
    largest = std::max(largest, std::fabs(corrector_.wobble()));
  }
  EXPECT_EQ(largest, 0);
  Sing(60, 0.3, 0.3);
  for (int i = 0; i < 200; i++) {
    Sing(60, 0.001, 0.3);
    largest = std::max(largest, std::fabs(corrector_.wobble()));
  }
  EXPECT_NEAR(largest, 0.3, 0.05);
}

TEST_F(PitchCorrectorTest, KnowsTheScaleNoteApartFromTheKeys) {
  settings_.note_mask = 1 << 0;  // only C is held
  settings_.scale_mask = kCMajorScale;
  Sing(57.8, 0.5);
  EXPECT_EQ(corrector_.note(), 60);
  EXPECT_EQ(corrector_.scale_note(), 57);

  // A new scale note is a new note for the wobble too.
  Sing(59, 0.05);
  EXPECT_EQ(corrector_.note(), 60);
  EXPECT_EQ(corrector_.scale_note(), 59);
  EXPECT_EQ(corrector_.wobble(), 0);
}

TEST_F(PitchCorrectorTest, HasNoWobbleAfterAVowelThatDiesAway) {
  Sing(57.3, 0.5, 0.3);
  FadeOut(57.3, 0.5, 0.3);
  EXPECT_FALSE(corrector_.is_singing());
  EXPECT_EQ(corrector_.wobble(), 0);
}

TEST_F(PitchCorrectorTest, StopsSinging50MsAfterTheVowel) {
  EXPECT_FALSE(corrector_.is_singing());
  Sing(57.3, 0.5, 0.3);
  EXPECT_TRUE(corrector_.is_singing());
  EXPECT_FALSE(corrector_.was_silent());
  Pause(0.04);
  EXPECT_TRUE(corrector_.is_singing());
  Pause(0.03);
  EXPECT_FALSE(corrector_.is_singing());
  EXPECT_TRUE(corrector_.was_silent());
  Pause(0.1);
  EXPECT_NEAR(corrector_.correction(), 0, 1e-3);
}

}  // namespace
}  // namespace multivoicer
