// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/ui_bridge.h"

#include <gtest/gtest.h>

#include <memory>

#include "plugin/parameters.h"

namespace multivoicer {
namespace {

class TurnMailboxTest : public testing::Test {
 protected:
  // Too large for the stack.
  std::unique_ptr<TurnMailbox> owner_ = std::make_unique<TurnMailbox>();
  TurnMailbox& turns_ = *owner_;
};

TEST_F(TurnMailboxTest, CountsTheTurnsOfEachParameterAndOfAll) {
  turns_.Post(kWidth, 1);
  turns_.Post(kWidth, 2);
  turns_.Post(kDrift, 3);
  EXPECT_EQ(turns_.Count(kWidth), 2u);
  EXPECT_EQ(turns_.Count(kDrift), 1u);
  EXPECT_EQ(turns_.Count(kSlide), 0u);
  EXPECT_EQ(turns_.total(), 3u);
}

TEST_F(TurnMailboxTest, HoldsTheLatestValue) {
  turns_.Post(kWidth, 1);
  turns_.Post(kWidth, 2);
  turns_.Post(kDrift, 3);
  EXPECT_EQ(turns_.Latest(kWidth), 2);
  EXPECT_EQ(turns_.Latest(kDrift), 3);
}

TEST_F(TurnMailboxTest, RemembersOnlyWhatWasPosted) {
  EXPECT_FALSE(turns_.Remembers(kWidth, 0, 0.5f));
  turns_.Post(kWidth, 10);
  turns_.Post(kWidth, 20);
  EXPECT_TRUE(turns_.Remembers(kWidth, 10, 0.5f));
  EXPECT_TRUE(turns_.Remembers(kWidth, 20.5f, 0.5f));
  EXPECT_TRUE(turns_.Remembers(kWidth, 9.5f, 0.5f));
  EXPECT_FALSE(turns_.Remembers(kWidth, 9.25f, 0.5f));
  EXPECT_FALSE(turns_.Remembers(kWidth, 0, 0.5f));
  EXPECT_FALSE(turns_.Remembers(kDrift, 10, 0.5f));
}

TEST_F(TurnMailboxTest, ForgetsTheOldestTurn) {
  for (int i = 0; i <= 256; i++) {
    turns_.Post(kWidth, static_cast<float>(i));
  }
  EXPECT_FALSE(turns_.Remembers(kWidth, 0, 0.25f));
  EXPECT_TRUE(turns_.Remembers(kWidth, 1, 0.25f));
  EXPECT_TRUE(turns_.Remembers(kWidth, 256, 0.25f));
}

}  // namespace
}  // namespace multivoicer
