// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/voice.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>

#include "engine/audio_history.h"
#include "engine/grain_player.h"
#include "engine/period_tracker.h"
#include "engine/pitch_detector.h"
#include "engine/random.h"
#include "engine/vowel.h"
#include "tests/support/signal.h"

namespace multivoicer {
namespace {

constexpr float kRate = 48000;

TEST(MakeVoiceTest, SpreadsCopiesInTimeAndSpace) {
  Random random(1);
  for (int i = 0; i < 100; i++) {
    for (int copy = 0; copy < 3; copy++) {
      const Voice voice = MakeVoice(60, copy, 3, 60, 1000, kRate, random);
      EXPECT_EQ(voice.spread, copy - 1);
      const float delay_ms[] = {0, 12, 21};
      EXPECT_NEAR(voice.delay_seconds * 1000, delay_ms[copy], copy ? 3 : 0);
      // Up to half a period of 261.6 Hz.
      EXPECT_GE(voice.next_grain, 1004);
      EXPECT_LE(voice.next_grain, 1004 + kRate / 261.6 / 2);
    }
  }
  EXPECT_EQ(MakeVoice(60, 0, 1, 60, 0, kRate, random).spread, 0);
}

TEST(MakeVoiceTest, GlidesFromWhereItStarts) {
  Random random(1);
  const Voice voice = MakeVoice(64, 0, 1, 60.5f, 0, kRate, random);
  EXPECT_TRUE(voice.is_on);
  EXPECT_TRUE(voice.is_held);
  EXPECT_EQ(voice.pitch, 60.5f);
  EXPECT_EQ(voice.half_way, 60.5f);
  EXPECT_EQ(voice.target, 64);
  EXPECT_EQ(voice.envelope, 0);
}

// Voices that follow a singer.
class SungGrainTest : public testing::Test {
 protected:
  SungGrainTest() {
    history_->Prepare(kRate);
    pitch_.Prepare(kRate, history_->coarse_step());
    periods_->Prepare(kRate);
  }

  void Hear(float sample) {
    history_->Write(sample);
    pitch_.Update(*history_);
    periods_->Update(*history_, pitch_);
  }

  float Sing(float hz, bool is_lead, Voice& voice) {
    const int64_t now = history_->end();
    if (now >= voice.next_grain) {
      AddSungGrain({std::log2(hz), 1}, *periods_, is_lead, now, kRate, voice);
    }
    return voice.grains.Play(now, *history_, window_);
  }

  std::unique_ptr<AudioHistory> history_ = std::make_unique<AudioHistory>();
  PitchDetector pitch_;
  std::unique_ptr<PeriodTracker> periods_ = std::make_unique<PeriodTracker>();
  GrainWindow window_;
};

TEST_F(SungGrainTest, SingsItsOwnPitchAsLoudAsTheSinger) {
  for (float hz : {110.f, 165.f, 220.f}) {
    SCOPED_TRACE(hz);
    Voice voice = Voice();
    const auto heard = std::make_unique<AudioHistory>();
    heard->Prepare(kRate);
    PitchDetector heard_pitch;
    heard_pitch.Prepare(kRate, heard->coarse_step());
    double sung = 0;
    double played = 0;
    int count = 0;
    for (float sample : testing_support::Voice(150, kRate, 48000)) {
      Hear(sample);
      const float output = Sing(hz, false, voice);
      heard->Write(output);
      heard_pitch.Update(*heard);
      if (++count > 24000) {
        sung += sample * sample;
        played += output * output;
      }
    }
    EXPECT_TRUE(heard_pitch.voiced());
    EXPECT_NEAR(1200 * std::log2(kRate / heard_pitch.period() / hz), 0, 5);
    EXPECT_NEAR(10 * std::log10(played / sung), 0, 2);
  }
}

TEST_F(SungGrainTest, OnlyTheLeadGoesOnWithoutAPitch) {
  Voice lead = Voice();
  Voice other = Voice();
  double loudness[2] = {};
  for (float sample : testing_support::Noise(1, 0.5f, 24000)) {
    Hear(sample);
    loudness[0] += std::fabs(Sing(220, true, lead));
    loudness[1] += std::fabs(Sing(220, false, other));
  }
  EXPECT_GT(loudness[0], 1000);
  EXPECT_EQ(loudness[1], 0);
}

TEST_F(SungGrainTest, ADelayedCopyStopsLater) {
  Voice voices[2] = {};
  voices[1].delay_seconds = 0.02f;
  int64_t last_heard[2] = {};
  const auto hear = [&](float sample) {
    Hear(sample);
    for (int i = 0; i < 2; i++) {
      if (Sing(220, false, voices[i]) != 0) last_heard[i] = history_->end();
    }
  };
  for (float sample : testing_support::Voice(220, kRate, 24000)) hear(sample);
  for (int i = 0; i < 9600; i++) hear(0);
  // Within a period of 20 ms.
  EXPECT_NEAR(last_heard[1] - last_heard[0], 960, 220);
}

// Voices that sing a caught vowel of 101 periods, 200 samples each.
class CaughtGrainTest : public testing::Test {
 protected:
  CaughtGrainTest() {
    vowel_->num_periods = 101;
    vowel_->num_samples = 101 * 200;
    for (int i = 0; i < 101; i++) {
      vowel_->place[i] = i * 200 + 100;
      vowel_->length[i] = 200;
      vowel_->gain[i] = 1;
    }
    voice_.vowel_home = 0.5f;
    voice_.direction = 1;
  }

  // Adds `count` grains, each when it is due.
  void AddGrains(float motion, int count) {
    for (int i = 0; i < count; i++) {
      AddCaughtGrain({std::log2(240.f), 1}, *vowel_, motion,
                     static_cast<int64_t>(voice_.next_grain), kRate, random_,
                     voice_);
      lowest_ = std::min(lowest_, voice_.period);
      highest_ = std::max(highest_, voice_.period);
    }
  }

  std::unique_ptr<Vowel> vowel_ = std::make_unique<Vowel>();
  Random random_{1};
  Voice voice_ = Voice();
  int lowest_ = 1000;
  int highest_ = -1;
};

TEST_F(CaughtGrainTest, WithoutMotionGoesHomeAndStays) {
  AddGrains(0, 200);  // half a period of the vowel at a time
  EXPECT_EQ(voice_.vowel_position, 50);
  AddGrains(0, 100);
  EXPECT_EQ(voice_.vowel_position, 50);
}

TEST_F(CaughtGrainTest, MotionSetsHowMuchOfTheVowelIsScanned) {
  voice_.vowel_position = 50;
  AddGrains(0.5f, 5000);
  EXPECT_EQ(lowest_, 25);
  EXPECT_EQ(highest_, 75);
  AddGrains(1, 5000);
  EXPECT_EQ(lowest_, 0);
  EXPECT_EQ(highest_, 100);
}

TEST_F(CaughtGrainTest, MotionSetsHowFastTheVowelIsScanned) {
  for (float motion : {0.4f, 1.f}) {
    voice_.vowel_position = 50;
    const int direction = voice_.direction;
    AddGrains(motion, 1);
    EXPECT_NEAR((voice_.vowel_position - 50) * direction, 0.25 + 0.5 * motion,
                1e-5);
  }
}

TEST_F(CaughtGrainTest, KeepsTimeUnlessItFellFarBehind) {
  AddGrains(1, 10);
  EXPECT_NEAR(voice_.next_grain, 10 * 200, 0.01);
  AddCaughtGrain({std::log2(240.f), 1}, *vowel_, 1, 100000, kRate, random_,
                 voice_);
  EXPECT_EQ(voice_.next_grain, 100000);
}

TEST_F(CaughtGrainTest, PlaysThePeriodAtItsGain) {
  for (int i = 0; i < vowel_->num_samples; i++) vowel_->samples[i] = 1;
  vowel_->gain[50] = 0.5f;
  voice_.vowel_position = 50;
  AddGrains(0, 1);
  const auto history = std::make_unique<AudioHistory>();
  EXPECT_NEAR(voice_.grains.Play(200, *history, GrainWindow()), 0.95 * 0.5,
              1e-4);
}

TEST(UpdateDriftTest, WandersAroundZero) {
  Random random(1);
  Voice voice = Voice();
  double sum = 0;
  double squares = 0;
  const int steps = 200000;
  for (int i = 0; i < steps; i++) {
    UpdateDrift(kRate, random, voice);
    sum += voice.drift;
    squares += voice.drift * voice.drift;
  }
  // Steps of up to 0.12, even over their range, that die away with a time
  // constant of 0.35 s, 262 steps, have this standard deviation.
  EXPECT_NEAR(std::sqrt(squares / steps),
              0.12 / std::sqrt(3) * std::sqrt(262.5 / 2), 0.05);
  EXPECT_NEAR(sum / steps, 0, 0.1);
}

TEST(UpdateEnvelopeTest, RisesWhileHeldAndFadesOut) {
  Voice voice = Voice();
  voice.is_on = voice.is_held = true;
  voice.release_speed = 1;
  UpdateEnvelope(0.5f, 0.25f, voice);
  UpdateEnvelope(0.5f, 0.25f, voice);
  EXPECT_FLOAT_EQ(voice.envelope, 0.75f);

  voice.is_held = false;
  UpdateEnvelope(0.5f, 0.25f, voice);
  EXPECT_FLOAT_EQ(voice.envelope, 0.75f * 0.75f);
  voice.release_speed = 2;
  UpdateEnvelope(0.5f, 0.25f, voice);
  EXPECT_FLOAT_EQ(voice.envelope, 0.75f * 0.75f * 0.5f);

  voice.envelope = 2.1e-4f;
  UpdateEnvelope(0.5f, 0.25f, voice);
  EXPECT_TRUE(voice.is_on);
  UpdateEnvelope(0.5f, 0.25f, voice);
  EXPECT_FALSE(voice.is_on);
}

TEST(UpdateEnvelopeTest, NeverFallsBelowZero) {
  Voice voice = Voice();
  voice.envelope = 1;
  voice.release_speed = 6;
  UpdateEnvelope(0.5f, 0.25f, voice);
  EXPECT_EQ(voice.envelope, 0);
}

}  // namespace
}  // namespace multivoicer
