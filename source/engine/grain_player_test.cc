// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/grain_player.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <memory>

#include "engine/audio_history.h"
#include "engine/vowel.h"
#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::Sine;

constexpr float kRate = 48000;

class GrainPlayerTest : public testing::Test {
 protected:
  GrainPlayerTest() {
    history_->Prepare(kRate);
    for (float sample : Sine(200, 0.5f, kRate, 9600)) history_->Write(sample);
    vowel_->num_samples = 1000;
    for (int i = 0; i < Vowel::kMaxSamples; i++) vowel_->samples[i] = 1;
  }

  float Play(int64_t now) { return player_.Play(now, *history_, window_); }

  std::unique_ptr<AudioHistory> history_ = std::make_unique<AudioHistory>();
  std::unique_ptr<Vowel> vowel_ = std::make_unique<Vowel>();
  GrainWindow window_;
  GrainPlayer player_;
};

TEST_F(GrainPlayerTest, GrainsHalfTheirLengthApartGiveTheSoundBack) {
  for (int centre = 4800; centre <= 7200; centre += 240) {
    player_.Add({static_cast<double>(centre), 240, 1, 1,
                 static_cast<double>(centre), nullptr});
  }
  for (int now = 4800; now <= 7200; now++) {
    ASSERT_NEAR(Play(now), history_->At(now), 1e-5) << now;
  }
}

TEST_F(GrainPlayerTest, AGrainFadesInAndOutAroundItsCentre) {
  player_.Add({1000.5, 100, 0.5f, 1, 500, vowel_.get()});
  for (int now = 850; now <= 1150; now++) {
    const double distance = std::fabs(now - 1000.5) / 100;
    const double hann =
        distance < 1 ? 0.5 * (1 + std::cos(M_PI * distance)) : 0;
    ASSERT_NEAR(Play(now), 0.5 * hann, 1e-5) << now;
  }
}

TEST_F(GrainPlayerTest, SpeedMovesTheSoundInsideTheGrain) {
  for (float speed : {0.8f, 1.25f}) {
    GrainPlayer player;
    player.Add({5000, 400, 1, speed, 6000.25, nullptr});
    for (int now = 4700; now < 5300; now++) {
      const double place = 6000.25 + (now - 5000) * speed;
      const double sine = 0.5 * std::sin(2 * M_PI * 200 * place / kRate);
      ASSERT_NEAR(player.Play(now, *history_, window_),
                  sine * window_.At(std::fabs(now - 5000) / 400.f), 1e-4)
          << now;
    }
  }
}

TEST_F(GrainPlayerTest, IsSilentOutsideTheVowel) {
  // From the third sample before the end the curve would need one beyond it.
  player_.Add({1000, 100, 1, 1, 0, vowel_.get()});
  EXPECT_EQ(Play(1000), 0);
  EXPECT_GT(Play(1001), 0.9f);
  player_.Clear();
  player_.Add({2000, 100, 1, 1, 997, vowel_.get()});
  EXPECT_GT(Play(2000), 0.9f);
  EXPECT_EQ(Play(2001), 0);
}

TEST_F(GrainPlayerTest, KnowsWhichVowelsAreInUse) {
  const auto other = std::make_unique<Vowel>();
  EXPECT_FALSE(player_.IsPlaying(*vowel_));
  player_.Add({1000, 100, 1, 1, 500, vowel_.get()});
  Play(500);
  EXPECT_TRUE(player_.IsPlaying(*vowel_));  // it has yet to start
  EXPECT_FALSE(player_.IsPlaying(*other));
  Play(1099);
  EXPECT_TRUE(player_.IsPlaying(*vowel_));
  Play(1100);
  EXPECT_FALSE(player_.IsPlaying(*vowel_));
}

TEST_F(GrainPlayerTest, ClearStopsAGrainInItsMiddle) {
  player_.Add({1000, 100, 1, 1, 500, vowel_.get()});
  EXPECT_FLOAT_EQ(Play(1000), 1);
  player_.Clear();
  EXPECT_EQ(Play(1001), 0);
}

TEST_F(GrainPlayerTest, DropsAGrainWhenAllArePlaying) {
  for (int i = 0; i < GrainPlayer::kMaxGrains + 1; i++) {
    player_.Add({1000, 100, 1, 1, 500, vowel_.get()});
  }
  EXPECT_FLOAT_EQ(Play(1000), GrainPlayer::kMaxGrains);

  // The place of one that has ended is free again.
  EXPECT_EQ(Play(1100), 0);
  player_.Add({1200, 100, 1, 1, 500, vowel_.get()});
  EXPECT_FLOAT_EQ(Play(1200), 1);
}

}  // namespace
}  // namespace multivoicer
