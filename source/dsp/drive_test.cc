// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/drive.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numeric>
#include <vector>

#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::RmsDb;
using testing_support::Sine;

constexpr float kRate = 48000;

// Drives both channels alike and returns one of them.
std::vector<float> Play(Drive& drive, float weight, std::vector<float> signal) {
  for (float& sample : signal) {
    float frame[2] = {sample, sample};
    drive.Process(2, weight, frame);
    sample = frame[0];
  }
  return signal;
}

// Returns the level of one frequency, over the last second.
double LevelDb(const std::vector<float>& signal, double hz) {
  double cosine = 0, sine = 0;
  for (size_t i = signal.size() - 48000; i < signal.size(); i++) {
    cosine += signal[i] * std::cos(2 * M_PI * hz * i / kRate);
    sine += signal[i] * std::sin(2 * M_PI * hz * i / kRate);
  }
  return 10 * std::log10((cosine * cosine + sine * sine) / (24000. * 24000.));
}

TEST(DriveTest, KeepsTheLevelOfAVoiceAtItsLowestSetting) {
  const std::vector<float> input = Sine(440, 0.1f, kRate, 48000);
  for (DriveModel model :
       {DriveModel::kTape, DriveModel::kTube, DriveModel::kClip}) {
    Drive drive;
    drive.Prepare(kRate);
    drive.Configure(model, 0);
    drive.Rest();
    EXPECT_NEAR(RmsDb(Play(drive, 1, input), 24000, 48000),
                RmsDb(input, 24000, 48000), 1)
        << static_cast<int>(model);
  }
}

TEST(DriveTest, OnlyTheTubeAddsEvenHarmonicsAndItLeavesNoOffset) {
  const std::vector<float> input = Sine(440, 0.1f, kRate, 96000);
  Drive tape, tube;
  tape.Prepare(kRate);
  tube.Prepare(kRate);
  tape.Configure(DriveModel::kTape, 50);
  tube.Configure(DriveModel::kTube, 50);
  tube.Rest();
  const std::vector<float> taped = Play(tape, 1, input);
  const std::vector<float> tubed = Play(tube, 1, input);

  EXPECT_LT(LevelDb(taped, 880), LevelDb(tubed, 880) - 40);
  EXPECT_NEAR(std::accumulate(tubed.end() - 48000, tubed.end(), 0.) / 48000, 0,
              1e-4);
}

TEST(DriveTest, MixesByWeightAndLeavesTheOtherChannelAlone) {
  Drive full, half;
  full.Prepare(kRate);
  half.Prepare(kRate);
  full.Configure(DriveModel::kClip, 80);
  half.Configure(DriveModel::kClip, 80);
  for (float sample : Sine(440, 0.3f, kRate, 4800)) {
    float driven[2] = {sample, sample};
    float mixed[2] = {sample, sample};
    full.Process(1, 1, driven);
    half.Process(1, 0.5f, mixed);
    EXPECT_NEAR(mixed[0], (sample + driven[0]) / 2, 1e-6);
    EXPECT_EQ(mixed[1], sample);
  }
}

TEST(DriveTest, RestForgetsTheOffset) {
  Drive drive;
  drive.Prepare(kRate);
  drive.Configure(DriveModel::kTube, 100);
  drive.Rest();
  Play(drive, 1, Sine(440, 0.5f, kRate, 48000));
  drive.Rest();
  const std::vector<float> rest = Play(drive, 1, std::vector<float>(960));
  for (size_t i = 240; i < rest.size(); i++) EXPECT_NEAR(rest[i], 0, 1e-3);
}

}  // namespace
}  // namespace multivoicer
