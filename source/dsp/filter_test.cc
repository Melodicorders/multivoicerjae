// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/filter.h"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::Noise;
using testing_support::RmsDb;
using testing_support::Sine;

constexpr float kRate = 48000;

// Returns by how many dB the filter raises a sine, once it has settled.
double GainDb(Filter& filter, float hz, float sample_rate) {
  const int samples = static_cast<int>(sample_rate / 2);
  std::vector<float> signal = Sine(hz, 0.5f, sample_rate, samples);
  const double before = RmsDb(signal, samples / 2, samples);
  for (float& sample : signal) sample = filter.Process(0, sample);
  return RmsDb(signal, samples / 2, samples) - before;
}

TEST(WarpFrequencyTest, StopsAt045OfTheSampleRate) {
  EXPECT_NEAR(WarpFrequency(12000, kRate), 1, 1e-6);  // tan(pi / 4)
  EXPECT_NEAR(WarpFrequency(24000, kRate), std::tan(0.45 * M_PI), 1e-4);
}

TEST(FilterTest, PassesItsInputUntilItIsSet) {
  Filter filter;
  for (float sample : {0.f, 1.f, -0.5f, 0.25f}) {
    EXPECT_EQ(filter.Process(0, sample), sample);
  }
}

class FilterResponseTest : public testing::TestWithParam<float> {};

// Butterworth, second order, on the warped frequency axis.
TEST_P(FilterResponseTest, MatchesTheFormula) {
  const float rate = GetParam();
  for (float cutoff : {100.f, 1000.f, 5000.f}) {
    const float warped = WarpFrequency(cutoff, rate);
    for (float hz : {cutoff / 2, cutoff, cutoff * 2}) {
      const double ratio = std::tan(M_PI * hz / rate) / warped;
      const double low_db = -10 * std::log10(1 + std::pow(ratio, 4));
      Filter low, high;
      low.SetLowPass(warped);
      high.SetHighPass(warped);
      EXPECT_NEAR(GainDb(low, hz, rate), low_db, 0.05) << cutoff << " " << hz;
      EXPECT_NEAR(GainDb(high, hz, rate), low_db + 40 * std::log10(ratio), 0.05)
          << cutoff << " " << hz;
    }
  }
}

INSTANTIATE_TEST_SUITE_P(SampleRates, FilterResponseTest,
                         testing::Values(44100.f, 48000.f, 96000.f, 192000.f));

TEST(FilterTest, ShelvesReachTheirGainAndHalfOfItAtTheCorner) {
  const float warped = WarpFrequency(1000, kRate);
  for (float gain_db : {-12.f, 6.f}) {
    Filter low, high;
    low.SetLowShelf(warped, gain_db);
    high.SetHighShelf(warped, gain_db);
    EXPECT_NEAR(GainDb(low, 40, kRate), gain_db, 0.1);
    EXPECT_NEAR(GainDb(low, 1000, kRate), gain_db / 2, 0.05);
    EXPECT_NEAR(GainDb(low, 16000, kRate), 0, 0.1);
    EXPECT_NEAR(GainDb(high, 40, kRate), 0, 0.1);
    EXPECT_NEAR(GainDb(high, 1000, kRate), gain_db / 2, 0.05);
    EXPECT_NEAR(GainDb(high, 16000, kRate), gain_db, 0.1);
  }
}

TEST(FilterTest, SettledLowPassHoldsAConstant) {
  Filter filter;
  filter.SetLowPass(WarpFrequency(1000, kRate));
  for (float sample : Noise(1, 1, 100)) filter.Process(0, sample);
  filter.SettleAt(0, 0.5f);
  for (int i = 0; i < 100; i++) {
    EXPECT_NEAR(filter.Process(0, 0.5f), 0.5f, 1e-6);
  }
}

TEST(FilterTest, KeepsItsChannelsApart) {
  Filter filter;
  filter.SetLowPass(WarpFrequency(1000, kRate));
  for (int i = 0; i < 100; i++) {
    filter.Process(0, 1);
    EXPECT_EQ(filter.Process(1, 0), 0);
  }
}

}  // namespace
}  // namespace multivoicer
