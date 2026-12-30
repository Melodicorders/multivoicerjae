// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/chorus.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::LargestStep;
using testing_support::Noise;
using testing_support::RmsDb;
using testing_support::Sine;

constexpr float kRate = 48000;
constexpr int kFillSamples = 960;  // 20 ms
constexpr int kTailSamples = 240;  // 5 ms

std::unique_ptr<Chorus> NewChorus(float amount) {
  auto chorus = std::make_unique<Chorus>();
  chorus->Prepare(kRate);
  chorus->SetAmount(amount);
  return chorus;
}

// Runs the same signal through both sides and returns the left one.
std::vector<float> Play(Chorus& chorus, std::vector<float> signal) {
  for (float& sample : signal) {
    float right = sample;
    chorus.Process(sample, right);
  }
  return signal;
}

std::vector<float> First(const std::vector<float>& signal, int samples) {
  return {signal.begin(), signal.begin() + samples};
}

TEST(ChorusTest, IsHeardOnlyWhileOnAndOnceFilled) {
  const std::vector<float> input = Noise(1, 0.5f, 24000);
  auto chorus = NewChorus(0);
  EXPECT_EQ(Play(*chorus, input), input);

  for (int round = 0; round < 2; round++) {
    chorus->SetAmount(1);
    const std::vector<float> on = Play(*chorus, input);
    EXPECT_EQ(First(on, kFillSamples), First(input, kFillSamples)) << round;
    EXPECT_NE(on, input) << round;

    chorus->SetAmount(0);
    Play(*chorus, input);
    EXPECT_EQ(Play(*chorus, input), input) << round;
  }
}

TEST(ChorusTest, KeepsTheLoudnessOfHeldNotes) {
  const int turn = static_cast<int>(kRate / 0.2045f);
  const int settled = 4800;
  for (int i = 0; i <= 20; i++) {
    const float hz = 80 * std::pow(12.5f, i / 20.f);  // to 1000
    const std::vector<float> input = Sine(hz, 0.5f, kRate, settled + turn);
    auto chorus = NewChorus(1);
    EXPECT_NEAR(RmsDb(Play(*chorus, input), settled, settled + turn),
                RmsDb(input, settled, settled + turn), 1)
        << hz << " Hz";
  }
}

TEST(ChorusTest, SkipStopsTheSoundButKeepsTheTime) {
  const std::vector<float> input = Noise(1, 0.5f, 24000);
  auto played = NewChorus(1), silent = NewChorus(1);
  Play(*played, input);
  Play(*silent, std::vector<float>(input.size()));
  for (int i = 0; i < 1000; i++) {
    played->Skip();
    silent->Skip();
  }
  const std::vector<float> output = Play(*played, input);
  EXPECT_EQ(First(output, kFillSamples), First(input, kFillSamples));
  EXPECT_EQ(output, Play(*silent, input));

  // What was stopped leaves no tail when the song jumps.
  played->Skip();
  played->Jump();
  EXPECT_EQ(Play(*played, input), input);

  // The echoes move on while skipped.
  auto unskipped = NewChorus(1);
  Play(*unskipped, std::vector<float>(input.size()));
  unskipped->SetAmount(0);
  Play(*unskipped, std::vector<float>(24000));
  unskipped->SetAmount(1);
  auto skipped = NewChorus(0);
  for (int i = 0; i < 48000; i++) skipped->Skip();
  skipped->SetAmount(1);
  EXPECT_EQ(Play(*skipped, input), Play(*unskipped, input));
}

TEST(ChorusTest, JumpFadesTheOldSoundOverFiveMs) {
  const std::vector<float> input = Sine(440, 0.5f, kRate, 48000);
  auto once = NewChorus(1), twice = NewChorus(1);
  std::vector<float> output = Play(*once, input);
  Play(*twice, input);
  once->Jump();
  twice->Jump();
  once->SetAmount(1);
  twice->SetAmount(1);

  // 48000 samples are 440 whole periods, so the input goes on smoothly.
  const std::vector<float> after = Play(*once, First(input, kFillSamples));
  EXPECT_NE(First(after, kTailSamples), First(input, kTailSamples));
  EXPECT_TRUE(std::equal(after.begin() + kTailSamples, after.end(),
                         input.begin() + kTailSamples));
  output.insert(output.end(), after.begin(), after.end());
  EXPECT_LT(LargestStep(output), 2 * LargestStep(input));

  // A second jump during the fade leaves it alone.
  std::vector<float> again = Play(*twice, First(input, kTailSamples / 2));
  twice->Jump();
  const std::vector<float> rest = Play(
      *twice, {input.begin() + kTailSamples / 2, input.begin() + kTailSamples});
  again.insert(again.end(), rest.begin(), rest.end());
  EXPECT_EQ(again, First(after, kTailSamples));
}

}  // namespace
}  // namespace multivoicer
