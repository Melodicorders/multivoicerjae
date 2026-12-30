// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/caught_pad.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <vector>

#include "engine/audio_history.h"
#include "engine/grain_player.h"
#include "engine/layer.h"
#include "engine/layer_sound.h"
#include "engine/pad_snapshot.h"
#include "engine/period_tracker.h"
#include "engine/pitch_detector.h"
#include "engine/pressed_keys.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/just_intonation.h"
#include "music/pan_shape.h"
#include "tests/support/signal.h"

namespace multivoicer {
namespace {

constexpr float kRate = 48000;
constexpr PlayingRules kRules = {0, 5, 0xFFF, false};

LayerSound PlainSound() {
  LayerSound sound = {};
  sound.gain = sound.auto_gain = 1;
  sound.copies = 1;
  return sound;
}

// A pad beside a chord. The singer is silent until Sing().
class CaughtPadTest : public testing::Test {
 protected:
  CaughtPadTest() {
    history_->Prepare(kRate);
    pitch_.Prepare(kRate, history_->coarse_step());
    periods_->Prepare(kRate);
    chord_.Prepare(kRate, PanShape());
    pad_->Prepare(kRate, PanShape(), sound_);
    pad_->Set(settings_);
    Rest(0.5);
  }

  void Sing(double seconds) { Pass(seconds, true); }
  void Rest(double seconds) { Pass(seconds, false); }

  void Pass(double seconds, bool is_singing) {
    for (int i = 0; i < std::lround(seconds * kRate); i++) {
      history_->Write(is_singing ? voice_[history_->end() % 48000] : 0);
      pitch_.Update(*history_);
      periods_->Update(*history_, pitch_);
      if (pad_->Update(sound_)) num_changes_++;
    }
  }

  // Plays a key as the engine does: the chord first.
  void Press(int key) {
    keys_.Press(key, false);
    chord_.Press(key, 1, {1}, kRules, history_->end());
    pad_->Press(key, 1);
  }
  void Lift(int key) {
    keys_.Lift(key);
    chord_.Lift(key, kRules, history_->end());
    pad_->Lift(key);
  }

  // Returns the keys that the pad holds, in order.
  std::vector<int> HeldKeys() const {
    std::vector<int> keys;
    for (const Voice& voice : pad_->layer().group()) {
      if (voice.is_on && voice.is_held) keys.push_back(voice.key);
    }
    std::sort(keys.begin(), keys.end());
    return keys;
  }

  // Returns the vowel of the first voice held, or -1.
  int HeldVowel() const {
    for (const Voice& voice : pad_->layer().group()) {
      if (voice.is_on && voice.is_held) return voice.vowel;
    }
    return -1;
  }

  using Keys = std::vector<int>;

  const std::vector<float> voice_ =
      testing_support::Voice(200, kRate, static_cast<int>(kRate));
  const std::unique_ptr<AudioHistory> history_ =
      std::make_unique<AudioHistory>();
  const std::unique_ptr<PeriodTracker> periods_ =
      std::make_unique<PeriodTracker>();
  PitchDetector pitch_;
  GrainWindow window_;
  VoiceGroupSource source_;
  VoiceGroup chord_{false, &source_};
  PressedKeys keys_;
  LayerSound sound_ = PlainSound();
  PadSettings settings_ = {300, 0.5f, 1, kRules};
  const std::unique_ptr<CaughtPad> pad_ = std::make_unique<CaughtPad>(
      LayerSource{&source_, periods_.get(), &pitch_, history_.get(), &window_,
                  nullptr},
      &chord_, &keys_);
  int num_changes_ = 0;
};

TEST_F(CaughtPadTest, PressedOnAVowelItRingsAtOnceThenTakesTheFullCatch) {
  Sing(1);
  Press(60);
  Press(64);
  pad_->SetSustain(true, sound_);
  EXPECT_EQ(pad_->state(), PadState::kCatching);
  EXPECT_TRUE(pad_->HasVoices());
  EXPECT_EQ(HeldKeys(), (Keys{60, 64}));
  const int first_vowel = HeldVowel();
  Sing(0.29);
  EXPECT_EQ(pad_->state(), PadState::kCatching);
  Sing(0.02);
  EXPECT_EQ(pad_->state(), PadState::kRinging);
  EXPECT_NE(HeldVowel(), first_vowel);
}

TEST_F(CaughtPadTest, TheCatchEndsWithTheVowel) {
  Sing(1);
  Press(60);
  pad_->SetSustain(true, sound_);
  Sing(0.1);
  Rest(0.15);
  EXPECT_EQ(pad_->state(), PadState::kRinging);
}

TEST_F(CaughtPadTest, PressedInAPauseItTakesTheVowelJustSung) {
  Sing(1);
  Rest(0.2);
  Press(60);
  pad_->SetSustain(true, sound_);
  EXPECT_EQ(pad_->state(), PadState::kRinging);
  EXPECT_TRUE(pad_->HasVoices());
}

TEST_F(CaughtPadTest, LaterItWaitsForTheNextVowelAndTheChordOfThen) {
  Sing(1);
  Rest(0.6);
  Press(60);
  pad_->SetSustain(true, sound_);
  EXPECT_EQ(pad_->state(), PadState::kArmed);
  EXPECT_FALSE(pad_->HasVoices());
  Rest(0.2);
  Lift(60);
  Press(65);
  sound_.gain = 0.4f;
  Sing(0.8);
  EXPECT_EQ(pad_->state(), PadState::kRinging);
  EXPECT_EQ(HeldKeys(), Keys{65});
  EXPECT_EQ(pad_->sound().gain, 0.4f);
  EXPECT_EQ(num_changes_, 1);
}

TEST_F(CaughtPadTest, WaitingItKeepsItsChordIfNoneIsHeldWhenTheVowelComes) {
  Press(60);
  pad_->SetSustain(true, sound_);
  Lift(60);
  Rest(0.3);
  sound_.gain = 0.4f;
  sound_.bend = 2;
  Sing(0.8);
  EXPECT_EQ(HeldKeys(), Keys{60});
  EXPECT_TRUE(pad_->HasVoices());
  // The chord bends along.
  for (const Voice& voice : pad_->layer().group()) {
    EXPECT_EQ(voice.bend_offset, 0);
  }
  EXPECT_EQ(pad_->sound().gain, 0.4f);
}

TEST_F(CaughtPadTest, TakesTheChordLetGoJustNow) {
  Sing(1);
  Press(60);
  Sing(0.1);
  Lift(60);
  for (Voice& voice : chord_) {
    if (voice.is_on) voice.released_at = history_->end();
  }
  Sing(0.09);
  pad_->SetSustain(true, sound_);
  EXPECT_EQ(HeldKeys(), Keys{60});
  pad_->SetSustain(false, sound_);
  Sing(0.02);
  pad_->SetSustain(true, sound_);
  EXPECT_EQ(HeldKeys(), Keys{});
  EXPECT_TRUE(pad_->is_open());
}

TEST_F(CaughtPadTest, TakesKeysThatComeShortlyAfterSustain) {
  Sing(1);
  Press(60);
  pad_->SetSustain(true, sound_);
  Sing(0.05);
  Press(64);
  Sing(0.02);
  EXPECT_EQ(HeldKeys(), Keys{60});
  Sing(0.02);
  EXPECT_EQ(HeldKeys(), (Keys{60, 64}));
  EXPECT_TRUE(pad_->HasVoices());
  Press(67);
  Sing(0.1);
  EXPECT_EQ(HeldKeys(), (Keys{60, 64}));
}

TEST_F(CaughtPadTest, TheLateChordIsOfKeysStillDown) {
  Sing(1);
  Press(60);
  pad_->SetSustain(true, sound_);
  Press(64);
  Lift(64);
  Lift(60);
  Sing(0.1);
  EXPECT_EQ(HeldKeys(), Keys{60});

  pad_->SetSustain(false, sound_);
  Press(65);
  pad_->SetSustain(true, sound_);
  for (Voice& voice : chord_) {
    if (voice.is_held) voice.release_in = 9999;  // it waits for a new key
  }
  Press(67);
  Sing(0.1);
  EXPECT_EQ(HeldKeys(), Keys{67});
}

TEST_F(CaughtPadTest, OpenItTakesTheNextChord) {
  Sing(1);
  pad_->SetSustain(true, sound_);
  EXPECT_TRUE(pad_->is_open());
  EXPECT_EQ(pad_->first_key_at(), -1);
  Sing(1);
  Press(60);
  EXPECT_EQ(pad_->first_key_at(), history_->end());
  Sing(0.14);
  Press(64);
  EXPECT_TRUE(pad_->is_open());
  Sing(0.02);
  EXPECT_FALSE(pad_->is_open());
  Press(67);
  EXPECT_EQ(HeldKeys(), (Keys{60, 64}));
  EXPECT_TRUE(pad_->HasVoices());

  Lift(60);
  Lift(64);
  Lift(67);
  pad_->SetSustain(false, sound_);
  Sing(0.2);
  pad_->SetSustain(true, sound_);
  EXPECT_TRUE(pad_->is_open());
  pad_->SetSustain(false, sound_);
  EXPECT_FALSE(pad_->is_open());
}

TEST_F(CaughtPadTest, TakesTheTuningOfTheChordOrTheSnapshot) {
  const auto snapshot = std::make_unique<PadSnapshot>();
  Sing(1);
  Press(60);
  chord_.tuner().Restore({2, Third::kMajor});
  pad_->SetSustain(true, sound_);
  EXPECT_EQ(pad_->layer().group().tuner().triad().root, 2);
  ASSERT_TRUE(pad_->Save(*snapshot));
  snapshot->triad = {5, Third::kMinor};
  pad_->Load(*snapshot, false);
  EXPECT_EQ(pad_->layer().group().tuner().triad().root, 5);
}

TEST_F(CaughtPadTest, LetsGo) {
  Sing(1);
  Press(60);
  pad_->SetSustain(true, sound_);
  pad_->SetSustain(false, sound_);
  EXPECT_EQ(pad_->state(), PadState::kOff);
  EXPECT_EQ(HeldKeys(), Keys{});
  // It fades. A voice that waits for a vowel ends at once.
  const auto is_on = [](const Voice& voice) { return voice.is_on; };
  const VoiceGroup& group = pad_->layer().group();
  EXPECT_TRUE(std::any_of(group.begin(), group.end(), is_on));
  pad_->Prepare(kRate, PanShape(), sound_);
  Rest(1);
  pad_->SetSustain(true, sound_);
  EXPECT_EQ(HeldKeys(), Keys{60});
  pad_->SetSustain(false, sound_);
  EXPECT_FALSE(std::any_of(group.begin(), group.end(), is_on));
}

TEST_F(CaughtPadTest, FollowsTheKeysOrKeepsItsChord) {
  Sing(1);
  Press(60);
  pad_->SetSustain(true, sound_);
  Sing(0.5);
  Lift(60);
  Press(64);
  EXPECT_EQ(HeldKeys(), Keys{60});

  pad_->SetFollowsKeys(true);
  EXPECT_EQ(HeldKeys(), Keys{64});
  Press(67);
  EXPECT_EQ(HeldKeys(), (Keys{64, 67}));
  EXPECT_TRUE(pad_->HasVoices());
  Lift(64);
  EXPECT_EQ(HeldKeys(), Keys{67});

  pad_->SetFollowsKeys(false);
  pad_->LiftAll();
  EXPECT_EQ(HeldKeys(), Keys{67});
  pad_->SetFollowsKeys(true);
  pad_->LiftAll();
  EXPECT_EQ(HeldKeys(), Keys{});
}

TEST_F(CaughtPadTest, RingsWithTheChordTurnedOff) {
  sound_.gain = 0;
  Sing(1);
  Press(60);
  pad_->SetSustain(true, sound_);
  EXPECT_EQ(pad_->sound().gain, 0.9f);
}

TEST_F(CaughtPadTest, OldVoicesKeepTheirPitchWhenTheBendChanges) {
  Sing(1);
  Press(60);
  sound_.bend = 2;
  pad_->SetSustain(true, sound_);
  pad_->SetSustain(false, sound_);
  sound_.bend = 0;
  pad_->SetSustain(true, sound_);
  std::vector<float> bends;
  for (const Voice& voice : pad_->layer().group()) {
    if (voice.is_on) bends.push_back(voice.bend_offset);
  }
  std::sort(bends.begin(), bends.end());
  EXPECT_EQ(bends, (std::vector<float>{0, 2}));
}

TEST_F(CaughtPadTest, AfterAStopItRingsOnOrWaits) {
  Sing(1);
  Press(60);
  pad_->SetSustain(true, sound_);
  pad_->Restart();
  EXPECT_EQ(pad_->state(), PadState::kRinging);

  pad_->SetSustain(false, sound_);
  Rest(1);
  pad_->SetSustain(true, sound_);
  while (pad_->state() == PadState::kArmed) Sing(0.001);
  EXPECT_EQ(pad_->state(), PadState::kCatching);
  pad_->Restart();
  EXPECT_EQ(pad_->state(), PadState::kArmed);
}

TEST_F(CaughtPadTest, SavesAndLoads) {
  const auto snapshot = std::make_unique<PadSnapshot>();
  EXPECT_FALSE(pad_->Save(*snapshot));
  Press(60);
  pad_->SetSustain(true, sound_);
  EXPECT_FALSE(pad_->Save(*snapshot));
  Press(64);
  sound_.gain = 0.4f;
  Sing(1);
  ASSERT_TRUE(pad_->Save(*snapshot));
  EXPECT_TRUE(snapshot->is_used);
  EXPECT_EQ(snapshot->num_notes, 2);

  pad_->Prepare(kRate, PanShape(), PlainSound());
  pad_->Load(*snapshot, false);
  EXPECT_EQ(pad_->state(), PadState::kRinging);
  EXPECT_EQ(HeldKeys(), (Keys{60, 64}));
  EXPECT_TRUE(pad_->HasVoices());
  EXPECT_EQ(pad_->sound().gain, 0.4f);
  // They are not part of the gesture of a key pressed now.
  for (const Voice& voice : pad_->layer().group()) {
    if (voice.is_on) EXPECT_LT(voice.assigned_at, history_->end() - 4800);
  }

  pad_->Load(*snapshot, true);
  EXPECT_EQ(HeldKeys(), Keys{});
  EXPECT_TRUE(pad_->is_open());

  Lift(60);
  pad_->SetFollowsKeys(true);
  pad_->Load(*snapshot, false);
  EXPECT_EQ(HeldKeys(), Keys{64});
  ASSERT_TRUE(pad_->Save(*snapshot));
  EXPECT_EQ(snapshot->num_notes, 0);
}

TEST_F(CaughtPadTest, LoadsAutomaticVoicesOnlyIfThereIsNothingElse) {
  const auto snapshot = std::make_unique<PadSnapshot>();
  Press(60);
  pad_->SetSustain(true, sound_);
  Sing(1);
  ASSERT_TRUE(pad_->Save(*snapshot));
  snapshot->num_notes = 4;
  for (int i = 1; i < 4; i++) {
    snapshot->notes[i] = snapshot->notes[0];
    snapshot->notes[i].key = 60 + i;
    snapshot->notes[i].is_auto = true;
    snapshot->notes[i].copies = 2;
    snapshot->notes[i].group = i == 3 ? 9 : 8;
  }
  pad_->Load(*snapshot, false);
  EXPECT_EQ(HeldKeys(), Keys{60});

  // The copies of a note are held even together.
  snapshot->notes[0].is_auto = true;
  snapshot->notes[0].copies = 1;
  pad_->Load(*snapshot, false);
  EXPECT_EQ(HeldKeys(), (Keys{60, 61, 62, 63}));
  int even_groups[4] = {};
  for (const Voice& voice : pad_->layer().group()) {
    if (voice.is_on && voice.is_held) {
      even_groups[voice.key - 60] = voice.even_group;
    }
  }
  EXPECT_EQ(even_groups[0], 0);
  EXPECT_NE(even_groups[1], 0);
  EXPECT_EQ(even_groups[1], even_groups[2]);
  EXPECT_NE(even_groups[1], even_groups[3]);
}

TEST_F(CaughtPadTest, AutomaticVoicesDoNotMakeTheKeysQuieter) {
  const auto snapshot = std::make_unique<PadSnapshot>();
  Press(60);
  pad_->SetSustain(true, sound_);
  Sing(1);
  ASSERT_TRUE(pad_->Save(*snapshot));
  snapshot->num_notes = 4;
  for (int i = 0; i < 4; i++) {
    snapshot->notes[i] = snapshot->notes[0];
    snapshot->notes[i].is_auto = true;
  }
  // They have a fader of their own, so the keys start as loud as one note. Old
  // files counted them.
  for (bool is_old : {false, true}) {
    snapshot->is_version_3 = is_old;
    pad_->Load(*snapshot, false);
    LayerFrame frame = {1, 1, 1, 1, 1, false};
    pad_->layer().Finish(sound_, history_->end(), frame);
    EXPECT_NEAR(frame.left, is_old ? 0.5 : 1, 1e-3);
  }
}

TEST_F(CaughtPadTest, WobblesWithTheCaughtVowel) {
  const auto snapshot = std::make_unique<PadSnapshot>();
  Press(60);
  pad_->SetSustain(true, sound_);
  pad_->UpdateWobble();
  EXPECT_EQ(pad_->wobble(), 0);
  Sing(1);
  ASSERT_TRUE(pad_->Save(*snapshot));

  // Up in the first half of the vowel and down in the second.
  const int count = snapshot->num_periods;
  for (int i = 0; i < count; i++) {
    snapshot->pitch_offset[i] = i < count / 2 ? 0.01f : -0.01f;
  }
  settings_.motion = 1;
  pad_->Prepare(kRate, PanShape(), sound_);
  pad_->Set(settings_);
  pad_->Load(*snapshot, false);
  float lowest = 0;
  float highest = 0;
  int num_turns = 0;
  for (int i = 0; i < 6000; i++) {
    const float before = pad_->wobble();
    pad_->UpdateWobble();
    lowest = std::min(lowest, pad_->wobble());
    highest = std::max(highest, pad_->wobble());
    if (before * pad_->wobble() < 0) num_turns++;
  }
  EXPECT_NEAR(lowest, -0.01, 0.001);
  EXPECT_NEAR(highest, 0.01, 0.001);
  EXPECT_GE(num_turns, 3);
}

TEST_F(CaughtPadTest, StartsTheSameInAnyMemory) {
  // A pad reads the vowels it has not caught yet too.
  void* const memory = operator new(sizeof(CaughtPad));
  std::memset(memory, 0x3e, sizeof(CaughtPad));
  auto* const pad = new (memory) CaughtPad(
      {&source_, periods_.get(), &pitch_, history_.get(), &window_, nullptr},
      &chord_, &keys_);
  pad->Prepare(kRate, PanShape(), sound_);
  const auto* const bytes = reinterpret_cast<const unsigned char*>(pad);
  int longest = 0;
  int length = 0;
  for (size_t i = 0; i < sizeof(CaughtPad); i++) {
    length = bytes[i] == 0x3e ? length + 1 : 0;
    longest = std::max(longest, length);
  }
  EXPECT_LT(longest, 1024);
  pad->~CaughtPad();
  operator delete(memory);
}

}  // namespace
}  // namespace multivoicer
