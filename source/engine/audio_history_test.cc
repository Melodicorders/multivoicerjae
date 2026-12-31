// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/audio_history.h"

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::RmsDb;
using testing_support::Sine;

std::unique_ptr<AudioHistory> NewHistory(float sample_rate) {
  auto history = std::make_unique<AudioHistory>();
  history->Prepare(sample_rate);
  return history;
}

TEST(AudioHistoryTest, KeepsTheNewestSamples) {
  auto history = NewHistory(48000);
  EXPECT_EQ(history->At(-1), 0);
  const int written = AudioHistory::kSamples + 1000;
  for (int i = 0; i < written; i++) history->Write(static_cast<float>(i));
  ASSERT_EQ(history->end(), written);
  for (int i = 1000; i < written; i++) {
    ASSERT_EQ(history->At(i), static_cast<float>(i));
  }
}

TEST(AudioHistoryTest, CoarseRateSuitsTheSearch) {
  EXPECT_EQ(NewHistory(8000)->coarse_step(), 1);
  for (float rate : {44100.f, 48000.f, 96000.f, 192000.f, 384000.f}) {
    const float coarse_rate = rate / NewHistory(rate)->coarse_step();
    EXPECT_GT(coarse_rate, 10500) << rate;
    EXPECT_LE(coarse_rate, 21000) << rate;
  }
}

class CoarseCopyTest : public testing::TestWithParam<float> {};

TEST_P(CoarseCopyTest, KeepsLowNotesAndDropsHighOnes) {
  const float rate = GetParam();
  const auto gain_db = [rate](float hz) {
    auto history = NewHistory(rate);
    const std::vector<float> sine =
        Sine(hz, 0.5f, rate, static_cast<int>(rate));
    for (float sample : sine) history->Write(sample);
    std::vector<float> coarse;
    const int newest =
        static_cast<int>(history->end() / history->coarse_step()) - 1;
    for (int i = newest - 4999; i <= newest; i++) {
      coarse.push_back(history->CoarseAt(i));
    }
    return RmsDb(coarse, 0, 5000) - RmsDb(sine, 0, static_cast<int>(rate));
  };
  EXPECT_NEAR(gain_db(200), 0, 0.2);
  EXPECT_LT(gain_db(8000), -15);  // two poles at 2.7 kHz: about -20
}

INSTANTIATE_TEST_SUITE_P(SampleRates, CoarseCopyTest,
                         testing::Values(44100.f, 48000.f, 96000.f, 192000.f));

TEST(AudioHistoryTest, ClearForgetsTheSoundButNotTheTime) {
  auto history = NewHistory(48000);
  for (int i = 0; i < 1000; i++) history->Write(1);
  history->Clear();
  EXPECT_EQ(history->end(), 1000);
  for (int i = 0; i < 1000; i++) ASSERT_EQ(history->At(i), 0);
  for (int i = 0; i < 1000 / history->coarse_step(); i++) {
    ASSERT_EQ(history->CoarseAt(i), 0);
  }
}

}  // namespace
}  // namespace multivoicer
