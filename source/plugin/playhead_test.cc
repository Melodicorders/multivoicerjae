// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/playhead.h"

#include <gtest/gtest.h>

namespace multivoicer {
namespace {

using Change = Playhead::Change;

class PlayheadTest : public testing::Test {
 protected:
  PlayheadTest() { playhead_.Reset(1000); }

  Playhead playhead_;
};

TEST_F(PlayheadTest, NoticesStartAndStop) {
  EXPECT_EQ(playhead_.Update(false, 0, 100), Change::kNone);
  EXPECT_FALSE(playhead_.is_playing());
  EXPECT_EQ(playhead_.Update(true, 500, 100), Change::kStart);
  EXPECT_TRUE(playhead_.is_playing());
  EXPECT_EQ(playhead_.Update(true, 600, 100), Change::kNone);
  EXPECT_EQ(playhead_.Update(false, 700, 100), Change::kStop);
  EXPECT_FALSE(playhead_.is_playing());
  EXPECT_EQ(playhead_.Update(false, 700, 100), Change::kNone);
  EXPECT_EQ(playhead_.Update(true, 700, 100), Change::kStart);
}

TEST_F(PlayheadTest, AJumpIsAStart) {
  playhead_.Update(true, 0, 100);
  EXPECT_EQ(playhead_.Update(true, 164, 100), Change::kNone);
  EXPECT_EQ(playhead_.Update(true, 200, 100), Change::kNone);  // 64 back
  EXPECT_EQ(playhead_.Update(true, 365, 100), Change::kStart);
  EXPECT_EQ(playhead_.Update(true, 400, 100), Change::kStart);
}

TEST_F(PlayheadTest, CountsTheStarts) {
  const auto first = playhead_.pass();
  playhead_.Update(true, 0, 100);
  EXPECT_EQ(playhead_.pass(), first + 1);
  playhead_.Update(true, 100, 100);
  EXPECT_EQ(playhead_.pass(), first + 1);
  playhead_.Update(true, 500, 100);
  EXPECT_EQ(playhead_.pass(), first + 2);
  playhead_.Reset(1000);
  playhead_.Update(true, 600, 100);
  EXPECT_EQ(playhead_.pass(), first + 3);
}

TEST_F(PlayheadTest, StandsAfterAReset) {
  playhead_.Update(true, 0, 100);
  playhead_.Reset(1000);
  EXPECT_FALSE(playhead_.is_playing());
  EXPECT_EQ(playhead_.Update(true, 100, 100), Change::kStart);
}

TEST_F(PlayheadTest, ABlockEndsWhereTheNextBegins) {
  playhead_.Reset(44100);
  playhead_.Update(true, 12345, 77);
  EXPECT_DOUBLE_EQ(playhead_.time(), 12345 / 44100.);
  const double end = playhead_.end_time();
  playhead_.Update(true, 12345 + 77, 77);
  EXPECT_EQ(playhead_.time(), end);
}

TEST_F(PlayheadTest, KnowsThePlaceWhileTheSongStands) {
  playhead_.Update(false, 2500, 100);
  EXPECT_EQ(playhead_.time(), 2.5);
}

}  // namespace
}  // namespace multivoicer
