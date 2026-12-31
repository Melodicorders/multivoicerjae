// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/room.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace multivoicer {
namespace {

constexpr int kRate = 48000;
constexpr int kFadeSamples = 240;  // 5 ms

class RoomTest : public testing::Test {
 protected:
  RoomTest() {
    room_->Prepare(kRate);
    room_->SetShape(0.3f, 0.5f);
  }

  // Plays silence and returns the left side of what the room gives.
  std::vector<float> Play(int samples) {
    std::vector<float> sound;
    for (int i = 0; i < samples; i++) {
      float left = 0;
      float right = 0;
      room_->Process(left, right);
      sound.push_back(left);
    }
    return sound;
  }
  // Sends one click, and returns what follows.
  std::vector<float> Click(int samples) {
    room_->Send(0.5f, 0.5f);
    return Play(samples);
  }

  const std::unique_ptr<Room> room_ = std::make_unique<Room>();
};

float Peak(const std::vector<float>& sound, int begin = 0) {
  float peak = 0;
  for (size_t i = begin; i < sound.size(); i++) {
    peak = std::max(peak, std::fabs(sound[i]));
  }
  return peak;
}

TEST_F(RoomTest, RunsFromTheFirstInputUntilItIsSilent) {
  EXPECT_EQ(Peak(Play(100)), 0);
  EXPECT_FALSE(room_->IsRunning());
  EXPECT_GT(Peak(Click(kRate / 10)), 0.001);
  EXPECT_TRUE(room_->IsRunning());
  Play(3 * kRate);
  EXPECT_FALSE(room_->IsRunning());
}

TEST_F(RoomTest, AddsToTheFrameAndTakesInAllThatWasSent) {
  const std::vector<float> once = Click(kRate / 10);
  room_->Reset();
  room_->Send(0.25f, 0.25f);
  room_->Send(0.25f, 0.25f);
  for (float expected : once) {
    float left = 1;
    float right = 1;
    room_->Process(left, right);
    ASSERT_EQ(left, 1 + expected);
  }
}

TEST_F(RoomTest, StartsAsNewAfterAReset) {
  const std::vector<float> first = Click(kRate / 10);
  room_->Reset();
  EXPECT_EQ(Peak(Play(100)), 0);
  EXPECT_EQ(Click(kRate / 10), first);
}

TEST_F(RoomTest, ACutFadesItsLastValueOut) {
  const float last = Click(kRate / 20).back();
  ASSERT_NE(last, 0);
  room_->Cut();
  EXPECT_FALSE(room_->IsRunning());
  const std::vector<float> fade = Play(kFadeSamples + 100);
  EXPECT_FLOAT_EQ(fade[0], last);
  EXPECT_NEAR(fade[kFadeSamples / 4] / last, 0.844, 0.001);
  EXPECT_NEAR(fade[kFadeSamples / 2] / last, 0.5, 0.01);
  EXPECT_NE(fade[kFadeSamples - 1], 0);
  EXPECT_EQ(Peak(fade, kFadeSamples), 0);
}

TEST_F(RoomTest, ASecondCutLetsTheFirstFadeEnd) {
  Click(kRate / 20);
  room_->Cut();
  const std::vector<float> fade = Play(kFadeSamples / 2);
  room_->Cut();
  const float next = Play(1)[0];
  EXPECT_NE(next, 0);
  EXPECT_LT(std::fabs(next), std::fabs(fade.back()));
}

TEST_F(RoomTest, AResetAlsoEndsAFade) {
  Click(kRate / 20);
  room_->Cut();
  room_->Reset();
  EXPECT_EQ(Peak(Play(kFadeSamples)), 0);
}

TEST_F(RoomTest, StartsWithTheShapeThatWasSet) {
  Click(kRate);  // 0.3 s, where the reverb by itself would have 2 s
  EXPECT_LT(Peak(Play(100)), 1e-6);
}

TEST_F(RoomTest, ChangesItsShapeWhileItRuns) {
  Click(100);
  Play(kRate / 10);
  room_->SetShape(3, 0.5f);
  Click(kRate);
  EXPECT_GT(Peak(Play(100)), 1e-4);
}

TEST_F(RoomTest, KnowsItsTail) {
  // Before anything has sounded, and for each new shape.
  const int short_tail = room_->FindTailSamples();
  EXPECT_NEAR(short_tail, 0.4 * kRate, 0.2 * kRate);
  room_->SetShape(3, 0.5f);
  EXPECT_GT(room_->FindTailSamples(), 5 * short_tail);
  room_->SetShape(0.3f, 0.5f);
  EXPECT_EQ(room_->FindTailSamples(), short_tail);
  room_->SetShape(0.3f, 0);
  EXPECT_NE(room_->FindTailSamples(), short_tail);
}

}  // namespace
}  // namespace multivoicer
