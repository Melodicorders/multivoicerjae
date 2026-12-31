// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/pitch_detector.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "engine/audio_history.h"
#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using testing_support::Noise;
using testing_support::Sine;
using testing_support::Voice;

constexpr float kRate = 48000;

// A detector with the history it listens to.
class Listener {
 public:
  explicit Listener(float sample_rate) : sample_rate_(sample_rate) {
    history_->Prepare(sample_rate);
    pitch_.Prepare(sample_rate, history_->coarse_step());
  }

  void Hear(float sample) {
    history_->Write(sample);
    pitch_.Update(*history_);
  }

  // Hears a signal and returns in how many samples there was a pitch.
  int Hear(const std::vector<float>& signal) {
    int voiced = 0;
    for (float sample : signal) {
      Hear(sample);
      voiced += pitch_.voiced();
    }
    return voiced;
  }

  double CentsFrom(double hz) const {
    return 1200 * std::log2(sample_rate_ / pitch_.period() / hz);
  }

  void ForgetVoice() { pitch_.Clear(); }

  const PitchDetector& pitch() const { return pitch_; }

 private:
  float sample_rate_;
  std::unique_ptr<AudioHistory> history_ = std::make_unique<AudioHistory>();
  PitchDetector pitch_;
};

class PitchAccuracyTest : public testing::TestWithParam<float> {};

TEST_P(PitchAccuracyTest, HearsThePitch) {
  const float rate = GetParam();
  for (float hz : {80.f, 110.f, 220.f, 440.f}) {
    SCOPED_TRACE(hz);
    Listener listener(rate);
    const std::vector<float> voice =
        Voice(hz, rate, static_cast<int>(0.5f * rate));
    for (size_t i = 0; i < voice.size(); i++) {
      listener.Hear(voice[i]);
      if (i < 0.1f * rate) continue;
      ASSERT_TRUE(listener.pitch().voiced()) << i;
      ASSERT_NEAR(listener.CentsFrom(hz), 0, 0.5) << i;
    }
  }
}

// A period half way between two coarse lags looks less alike there than two or
// three periods that are not, most of all with strong high harmonics.
TEST_P(PitchAccuracyTest, HearsNotesBetweenCoarseLagsInTheirOctave) {
  const float rate = GetParam();
  for (float hz : {469.f, 511.f, 558.f, 682.f, 723.f, 812.f, 885.f}) {
    Listener listener(rate);
    listener.Hear(Voice(hz, rate, static_cast<int>(0.3f * rate)));
    EXPECT_NEAR(listener.CentsFrom(hz), 0, 0.5) << hz;
  }
}

TEST_P(PitchAccuracyTest, HearsBrightNotesInTheirOctave) {
  const float rate = GetParam();
  for (int key = 45; key <= 80; key++) {
    const float hz = 440 * std::exp2((key - 69) / 12.f);
    // All harmonics are as strong as the first.
    std::vector<float> bright(static_cast<int>(0.3f * rate));
    for (int harmonic = 1; harmonic <= 8; harmonic++) {
      const std::vector<float> sine =
          Sine(harmonic * hz, 0.04f, rate, static_cast<int>(bright.size()));
      for (size_t i = 0; i < bright.size(); i++) bright[i] += sine[i];
    }
    Listener listener(rate);
    listener.Hear(bright);
    EXPECT_NEAR(listener.CentsFrom(hz), 0, 5) << hz;
  }
}

INSTANTIATE_TEST_SUITE_P(SampleRates, PitchAccuracyTest,
                         testing::Values(44100.f, 48000.f, 96000.f, 192000.f));

TEST(PitchDetectorTest, HearsNoPitchInNoise) {
  EXPECT_EQ(Listener(kRate).Hear(Noise(1, 0.3f, 96000)), 0);
}

TEST(PitchDetectorTest, IgnoresWhatIsTooQuiet) {
  // The limit is an RMS of 0.0022, for a sine an amplitude of 0.0031.
  EXPECT_EQ(Listener(kRate).Hear(Sine(220, 0.0028f, kRate, 48000)), 0);
  EXPECT_GT(Listener(kRate).Hear(Sine(220, 0.0034f, kRate, 48000)), 0);
}

TEST(PitchDetectorTest, HearsAMultipleOfAPeriodThatIsTooShort) {
  Listener listener(kRate);
  listener.Hear(Sine(1300, 0.3f, kRate, 24000));
  EXPECT_NEAR(listener.CentsFrom(650), 0, 0.5);
}

TEST(PitchDetectorTest, StaysInTheOctaveOfAVoiceWithStrongEvenHarmonics) {
  // Half a period later the first harmonic is upside down, so half periods are
  // (0.3^2 - 0.08^2) / (0.3^2 + 0.08^2) = 0.87 alike.
  for (float hz : {110.f, 220.f, 400.f}) {
    std::vector<float> voice = Sine(2 * hz, 0.3f, kRate, 24000);
    const std::vector<float> first = Sine(hz, 0.08f, kRate, 24000);
    for (size_t i = 0; i < voice.size(); i++) voice[i] += first[i];
    Listener listener(kRate);
    listener.Hear(voice);
    EXPECT_NEAR(listener.CentsFrom(hz), 0, 0.5) << hz;
  }
}

TEST(PitchDetectorTest, HoldsOnToAVoiceItWouldNotStartWith) {
  // One period of 140 Hz later the second tone is upside down, so two periods
  // are (0.3^2 - 0.126^2) / (0.3^2 + 0.126^2) = 0.7 alike. They match fully
  // only after two, at 70 Hz, which is out of range.
  const std::vector<float> clear = Sine(140, 0.3f, kRate, 48000);
  std::vector<float> rough = Sine(210, 0.126f, kRate, 48000);
  for (size_t i = 0; i < rough.size(); i++) rough[i] += clear[i];

  EXPECT_EQ(Listener(kRate).Hear(rough), 0);
  Listener listener(kRate);
  listener.Hear(clear);
  EXPECT_EQ(listener.Hear(rough), 48000);
}

TEST(PitchDetectorTest, FollowsALeap) {
  Listener listener(kRate);
  listener.Hear(Voice(220, kRate, 48000));
  const std::vector<float> higher = Voice(330, kRate, 24000);
  for (size_t i = 0; i < higher.size(); i++) {
    listener.Hear(higher[i]);
    if (i >= 960) ASSERT_NEAR(listener.CentsFrom(330), 0, 10) << i;  // 20 ms
  }
}

TEST(PitchDetectorTest, MeasuresVibrato) {
  // 50 cents each way, 5.5 times a second. The slow average follows a little.
  Listener listener(kRate);
  float highest = 0, lowest = 0;
  double cycles = 0;
  for (int i = 0; i < 96000; i++) {
    const double seconds = i / 48000.;
    cycles += 220 * std::exp2(std::sin(2 * M_PI * 5.5 * seconds) / 24) / 48000;
    listener.Hear(static_cast<float>(0.3 * std::sin(2 * M_PI * cycles)));
    if (i < 48000) continue;
    highest = std::max(highest, listener.pitch().vibrato_octaves());
    lowest = std::min(lowest, listener.pitch().vibrato_octaves());
  }
  EXPECT_NEAR(1200 * highest, 35, 2);
  EXPECT_NEAR(1200 * lowest, -35, 2);

  listener.Hear(Voice(220, kRate, 96000));
  EXPECT_NEAR(1200 * listener.pitch().vibrato_octaves(), 0, 0.1);
}

TEST(PitchDetectorTest, ClearForgetsOnlyThatAVoiceSounds) {
  Listener listener(kRate);
  listener.Hear(Voice(220, kRate, 24000));
  const float period = listener.pitch().period();
  const float level = listener.pitch().level();
  listener.ForgetVoice();
  EXPECT_FALSE(listener.pitch().voiced());
  EXPECT_EQ(listener.pitch().period(), period);
  EXPECT_EQ(listener.pitch().level(), level);
}

}  // namespace
}  // namespace multivoicer
