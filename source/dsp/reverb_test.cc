// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/reverb.h"

#include <gtest/gtest.h>

#include <memory>
#include <tuple>
#include <vector>

#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::Noise;
using testing_support::RmsDb;
using testing_support::Sine;

constexpr float kRate = 48000;

std::unique_ptr<Reverb> NewReverb(float decay_seconds, float tone,
                                  float sample_rate = kRate) {
  auto reverb = std::make_unique<Reverb>();
  reverb->Prepare(sample_rate);
  reverb->SetShape(decay_seconds, tone);
  return reverb;
}

// Runs a signal through both sides and returns the outputs, left and right in
// turn.
std::vector<float> Play(Reverb& reverb, const std::vector<float>& input) {
  std::vector<float> output;
  output.reserve(2 * input.size());
  for (float sample : input) {
    float left, right;
    reverb.Process(sample, sample, left, right);
    output.push_back(left);
    output.push_back(right);
  }
  return output;
}

// Returns by how many dB a narrow band around `hz` fades from 0.1 s to
// `seconds` + 0.1 s after its end. A single tone would not do: it can stop in a
// dip between two resonances.
double LossDb(float decay_seconds, float hz, float sample_rate, float seconds) {
  std::vector<float> band(static_cast<size_t>(sample_rate));
  for (int i = 0; i < 24; i++) {
    const std::vector<float> tone =
        Sine(hz * (0.9f + 0.2f * i / 23), 0.02f, sample_rate,
             static_cast<int>(sample_rate));
    for (size_t k = 0; k < band.size(); k++) band[k] += tone[k];
  }
  auto reverb = NewReverb(decay_seconds, 0.5f, sample_rate);
  Play(*reverb, band);
  const int window = static_cast<int>(0.4f * sample_rate);  // 0.2 s, stereo
  const int start = window / 2;
  const int later = 2 * static_cast<int>(seconds * sample_rate);
  const std::vector<float> tail =
      Play(*reverb, std::vector<float>((start + window + later) / 2 + 1));
  return RmsDb(tail, start, start + window) -
         RmsDb(tail, start + later, start + later + window);
}

class ReverbDecayTest
    : public testing::TestWithParam<std::tuple<float, float>> {};

TEST_P(ReverbDecayTest, FallsBy60DbInTheDecayTime) {
  const auto [sample_rate, decay] = GetParam();
  EXPECT_NEAR(LossDb(decay, 1000, sample_rate, decay / 2), 30, 2);
}

INSTANTIATE_TEST_SUITE_P(SampleRates, ReverbDecayTest,
                         testing::Combine(testing::Values(44100.f, 48000.f,
                                                          96000.f, 192000.f),
                                          testing::Values(1.f, 3.f)));

TEST(ReverbTest, HighsFallFaster) {
  EXPECT_GT(LossDb(2, 8000, kRate, 0.5f), LossDb(2, 1000, kRate, 0.5f) + 6);
}

TEST(ReverbTest, StartsAnewOnceItHasFallenSilent) {
  auto used = NewReverb(0.3f, 0.5f);
  Play(*used, Noise(1, 0.5f, 4800));
  int samples = 0;
  while (used->IsRinging() && samples < 10 * kRate) {
    Play(*used, {0});
    samples++;
  }
  ASSERT_FALSE(used->IsRinging());
  EXPECT_EQ(Play(*used, std::vector<float>(1000)), std::vector<float>(2000));

  const std::vector<float> input = Noise(2, 0.5f, 24000);
  EXPECT_EQ(Play(*used, input), Play(*NewReverb(0.3f, 0.5f), input));
}

TEST(ReverbTest, ReportsATailThatIsLongEnough) {
  for (float decay : {0.3f, 2.f, 6.f}) {
    auto reverb = NewReverb(decay, 0.5f);
    Play(*reverb, Sine(200, 0.5f, kRate, 48000));
    const int tail = reverb->TailSamples();
    const std::vector<float> output =
        Play(*reverb, std::vector<float>(tail + 4800));
    EXPECT_LT(RmsDb(output, 2 * tail, 2 * tail + 9600),
              RmsDb(output, 0, 9600) - 60)
        << decay;
  }
}

TEST(ReverbTest, LimitsItsSettings) {
  const std::vector<float> input = Noise(1, 0.5f, 24000);
  EXPECT_EQ(Play(*NewReverb(0, -1), input), Play(*NewReverb(0.3f, 0), input));
  EXPECT_EQ(Play(*NewReverb(60, 2), input), Play(*NewReverb(6, 1), input));
}

TEST(ReverbTest, ClearForgetsSoundAndSettings) {
  const std::vector<float> input = Noise(1, 0.5f, 24000);
  auto used = NewReverb(6, 1);
  Play(*used, input);
  used->Clear();
  EXPECT_EQ(Play(*used, input), Play(*NewReverb(2, 0.5f), input));
}

TEST(ReverbTest, GlidesFromWhereItWas) {
  // Two alike, brought to rest by a glide so that it leaves a last step behind.
  const std::vector<float> input = Noise(1, 0.5f, 48000);
  auto moved = NewReverb(2, 0.5f), kept = NewReverb(2, 0.5f);
  for (Reverb* reverb : {moved.get(), kept.get()}) {
    Play(*reverb, {input.begin(), input.begin() + 1000});
    reverb->SetShape(6, 1);
    Play(*reverb, {input.begin() + 1000, input.begin() + 32001});
  }
  // A glide moves at every 16th sample, so nothing may change before that.
  moved->SetShape(0.3f, 0);
  const std::vector<float> next(input.begin() + 32001, input.begin() + 32016);
  EXPECT_EQ(Play(*moved, next), Play(*kept, next));

  const std::vector<float> later(input.begin() + 32016, input.end());
  EXPECT_NE(Play(*moved, later), Play(*kept, later));
}

}  // namespace
}  // namespace multivoicer
