// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/engine_display.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "engine/caught_pad.h"
#include "engine/engine.h"
#include "engine/engine_settings.h"
#include "plugin/parameters.h"
#include "plugin/ui_bridge.h"
#include "tests/support/signal.h"

namespace multivoicer {
namespace {

constexpr int kSampleRate = 24000;
constexpr int kBlockSize = 240;  // 10 ms
constexpr float kNote = 55.35f;  // the singer's, 200 Hz

class EngineDisplayTest : public testing::Test {
 protected:
  EngineDisplayTest() {
    settings_.chord.slide_ms = 0;
    settings_.chord.drift_cents = 0;
    settings_.chord.vibrato = 0;
  }

  void Run(double seconds, bool is_singing = true) {
    engine_->Set(settings_);
    for (int block = 0; block < std::lround(seconds * 100); block++) {
      std::vector<float> input(kBlockSize);
      for (int i = 0; is_singing && i < kBlockSize; i++) {
        input[i] = voice_[(engine_->now() + i) % kSampleRate];
      }
      std::vector<float> left(kBlockSize);
      std::vector<float> right(kBlockSize);
      engine_->Process(input.data(), left.data(), right.data(), kBlockSize);
      ShowEngine(*engine_, settings_.singer.is_corrected, kBlockSize, shown_);
    }
  }

  // Returns the first voice from `begin` that is shown in a state, or none.
  const UiSnapshot::Voice* Find(int begin, DisplayState state) const {
    const auto* const voice = std::find_if(
        shown_.voices + begin, shown_.voices + UiSnapshot::kNumVoices,
        [state](const UiSnapshot::Voice& v) { return v.state == state; });
    return voice == shown_.voices + UiSnapshot::kNumVoices ? nullptr : voice;
  }

  const std::vector<float> voice_ =
      testing_support::Voice(200, kSampleRate, kSampleRate);
  EngineSettings settings_;
  const std::unique_ptr<Engine> engine_ = std::make_unique<Engine>(kSampleRate);
  UiSnapshot shown_;
};

TEST_F(EngineDisplayTest, ShowsTheChord) {
  Run(0.1);
  EXPECT_EQ(Find(0, kVoiceOfChord), nullptr);
  for (const UiSnapshot::Voice& voice : shown_.voices) {
    EXPECT_LE(std::fabs(voice.pan), 1);
  }
  engine_->NoteOn(60, 0.5f);
  engine_->SetBend(1);
  Run(1);
  const UiSnapshot::Voice* const voice = Find(0, kVoiceOfChord);
  ASSERT_NE(voice, nullptr);
  EXPECT_NEAR(voice->pitch, 61, 0.05);
  EXPECT_NEAR(voice->level, 0.675, 0.05);  // what half a velocity makes
  engine_->NoteOff(60);
  Run(2);
  EXPECT_EQ(Find(0, kVoiceOfChord), nullptr);
}

TEST_F(EngineDisplayTest, ShowsWhereAVoiceStands) {
  settings_.chord.pan.width = 1;
  engine_->NoteOn(84, 1);
  engine_->NoteOn(88, 1);
  Run(1);
  float widest = 0;
  for (int i = 0; i < UiSnapshot::kFirstPadVoice; i++) {
    widest = std::max(widest, std::fabs(shown_.voices[i].pan.load()));
  }
  EXPECT_GT(widest, 0.5);
}

TEST_F(EngineDisplayTest, ShowsThePadAsItWasCaught) {
  settings_.reference_hz = 440 * std::exp2(1 / 24.f);
  settings_.chord.copies = 2;
  Run(1);
  engine_->NoteOn(60, 1);
  engine_->NoteOn(64, 1);
  Run(0.5);
  engine_->SetSustain(true);
  Run(1);
  engine_->SetBend(2);
  Run(1);
  EXPECT_TRUE(shown_.is_pad_on);
  EXPECT_EQ(shown_.pad_state, static_cast<int>(PadState::kRinging));
  EXPECT_EQ(shown_.num_pad_notes, 2);
  const auto* const voice = Find(UiSnapshot::kFirstPadVoice, kVoiceOfPad);
  ASSERT_NE(voice, nullptr);
  EXPECT_LT(voice - shown_.voices, UiSnapshot::kFirstAutoVoice);
  EXPECT_NEAR(voice->pitch, 60, 0.1);
  EXPECT_NEAR(voice->level, 1, 0.1);

  engine_->SetSustain(false);
  Run(0.1);
  EXPECT_FALSE(shown_.is_pad_on);
  EXPECT_EQ(shown_.num_pad_notes, 0);
}

TEST_F(EngineDisplayTest, APadThatFollowsKeysBends) {
  engine_->SetPadFollowsKeys(true);
  Run(1);
  engine_->NoteOn(60, 1);
  engine_->SetSustain(true);
  Run(1);
  engine_->SetBend(2);
  Run(1);
  const auto* const voice = Find(UiSnapshot::kFirstPadVoice, kVoiceOfPad);
  ASSERT_NE(voice, nullptr);
  EXPECT_NEAR(voice->pitch, 62, 0.1);
}

TEST_F(EngineDisplayTest, ShowsAPadThatWaitsForItsVowel) {
  Run(3, false);
  engine_->NoteOn(60, 1);
  engine_->SetSustain(true);
  Run(0.1, false);
  EXPECT_EQ(shown_.pad_state, static_cast<int>(PadState::kArmed));
  const auto* const voice =
      Find(UiSnapshot::kFirstPadVoice, kVoiceOfWaitingPad);
  ASSERT_NE(voice, nullptr);
  EXPECT_EQ(voice->level, 1);
}

TEST_F(EngineDisplayTest, ShowsTheAutomaticVoicesWhileThereIsASinger) {
  settings_.autos.voices[2].is_listed = true;
  settings_.autos.voices[2].semitones = 5;
  settings_.autos.voices[2].copies = 2;
  settings_.reference_hz = 440 * std::exp2(1 / 24.f);
  Run(1);
  const int first = UiSnapshot::kFirstAutoVoice + 2;
  for (int voice : {first, first + kNumAutoVoices}) {
    EXPECT_EQ(shown_.voices[voice].state, kVoiceIsAutomatic);
    EXPECT_NEAR(shown_.voices[voice].pitch, kNote + 5 - 0.5, 0.1);
    EXPECT_GT(shown_.voices[voice].level, 0.3);
  }
  EXPECT_EQ(shown_.voices[first + 2 * kNumAutoVoices].state, kVoiceOff);
  EXPECT_EQ(shown_.voices[first + 1].state, kVoiceOff);
  Run(1, false);
  EXPECT_EQ(shown_.voices[first].state, kVoiceOff);
  EXPECT_EQ(shown_.voices[first].level, 0);
}

TEST_F(EngineDisplayTest, ShowsTheSinger) {
  Run(1);
  EXPECT_NEAR(shown_.singer_note, kNote, 0.05);
  EXPECT_EQ(shown_.correction_cents, 0);
  settings_.singer.is_corrected = true;
  settings_.scale_mask = 1 << 8;  // G sharp
  Run(1);
  EXPECT_EQ(shown_.tuned_note, 56);
  EXPECT_NEAR(shown_.correction_cents, 65, 8);
  settings_.reference_hz = 440 * std::exp2(1 / 24.f);
  Run(1);
  EXPECT_NEAR(shown_.singer_note, kNote - 0.5, 0.05);
  Run(1, false);
  EXPECT_EQ(shown_.singer_note, 0);
  EXPECT_EQ(shown_.correction_cents, 0);
}

TEST_F(EngineDisplayTest, ShowsTheTriadOfTheSinger) {
  engine_->SetJustIntonation(true);
  for (int key : {62, 65, 69}) engine_->NoteOn(key, 1);
  Run(1);
  EXPECT_EQ(shown_.triad_root, 2);
  EXPECT_EQ(shown_.triad_third, 3);
  float highest = 0;
  for (int i = 0; i < UiSnapshot::kFirstPadVoice; i++) {
    const UiSnapshot::Voice& voice = shown_.voices[i];
    if (voice.state == kVoiceOff || voice.pitch > 67) continue;
    highest = std::max(highest, voice.pitch.load());
  }
  EXPECT_NEAR(highest, 65.16, 0.05);  // a pure third is 16 cents wider
}

TEST_F(EngineDisplayTest, MetersFallByHalfInAnEighthOfASecond) {
  settings_.singer.gain = 0;
  Run(1);
  const int microphone = static_cast<int>(Engine::Part::kMicrophone);
  const int singer = static_cast<int>(Engine::Part::kSinger);
  EXPECT_GT(shown_.meters[microphone], 0.1);
  EXPECT_LT(shown_.meters[singer], 1e-3);
  Run(0.5, false);
  const float before = shown_.meters[microphone];
  Run(0.12, false);
  EXPECT_NEAR(shown_.meters[microphone] / before, 0.5, 0.01);
}

TEST_F(EngineDisplayTest, ShowsWhatTheCompressorTakesOff) {
  Run(1);
  EXPECT_NEAR(shown_.compressor_db, 0, 0.01);
  EXPECT_NEAR(shown_.de_esser_db, 0, 0.5);
  settings_.microphone_effects.threshold_db = -40;
  Run(1);
  EXPECT_GT(shown_.compressor_db, 5);
  EXPECT_EQ(shown_.compressor_db,
            engine_->microphone_effects().compressor_reduction_db());
}

}  // namespace
}  // namespace multivoicer
