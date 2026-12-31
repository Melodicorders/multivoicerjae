// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/midi_input.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "engine/engine.h"
#include "engine/engine_settings.h"
#include "engine/voice.h"
#include "plugin/pad_recorder.h"
#include "plugin/parameters.h"
#include "plugin/ui_bridge.h"

namespace multivoicer {
namespace {

constexpr int kSampleRate = 24000;
constexpr int kNoteOn = 0x90;
constexpr int kNoteOff = 0x80;
constexpr int kControl = 0xB0;
constexpr int kBend = 0xE0;

using Notes = std::vector<int>;

class MidiInputTest : public testing::Test {
 protected:
  MidiInputTest() {
    for (int k = 0; k < kNumParameters; k++) {
      parameters_[k] = kParameters[k].default_value;
    }
    EngineSettings settings;
    settings.chord.slide_ms = 0;  // or a note waits for the next when lifted
    engine_->Set(settings);
    pads_->Reset(*engine_, false);
    midi_.Reset(*engine_);
    Wait(1);
  }

  void Press(int key, int velocity = 100) {
    midi_.Receive(kNoteOn, key, velocity);
  }
  void Lift(int key) { midi_.Receive(kNoteOff, key, 64); }
  // Holds the third command key while another is pressed.
  void Transpose(int key) {
    Wait(0.1);  // or a key just pressed is taken for that other
    Press(first_ + 2);
    Press(key);
    Lift(key);
    Lift(first_ + 2);
  }

  void Wait(double seconds) {
    const auto count = static_cast<int>(std::lround(seconds * kSampleRate));
    std::vector<float> input(count);
    std::vector<float> left(count);
    std::vector<float> right(count);
    engine_->Process(input.data(), left.data(), right.data(), count);
  }

  // Returns the notes that are held, in order.
  Notes Held() const {
    Notes notes;
    for (const Voice& voice : engine_->chord()) {
      if (voice.is_on && voice.is_held) notes.push_back(voice.key);
    }
    std::sort(notes.begin(), notes.end());
    return notes;
  }
  bool IsPadOn() const { return engine_->pad().is_on(); }

  std::atomic<float> parameters_[kNumParameters];
  const std::unique_ptr<Engine> engine_ = std::make_unique<Engine>(kSampleRate);
  // Too large for the stack.
  const std::unique_ptr<UiBridge> bridge_ = std::make_unique<UiBridge>();
  const std::unique_ptr<PadRecorder> pads_ = std::make_unique<PadRecorder>();
  MidiInput midi_{parameters_, *bridge_, *pads_};
  const int first_ = 21;  // A0
};

TEST_F(MidiInputTest, PlaysNotes) {
  Press(60);
  Press(64);
  EXPECT_EQ(Held(), (Notes{60, 64}));
  Lift(60);
  EXPECT_EQ(Held(), Notes{64});
  Press(64, 0);  // many keyboards lift a key like this
  EXPECT_EQ(Held(), Notes());
}

TEST_F(MidiInputTest, AHarderPressIsLouder) {
  const auto level = [&](int velocity) {
    Press(60, velocity);
    const float found =
        std::find_if(engine_->chord().begin(), engine_->chord().end(),
                     [](const Voice& voice) { return voice.is_held; })
            ->level;
    Lift(60);
    Wait(1);
    return found;
  };
  EXPECT_NEAR(level(127) / level(1), 1 / 0.355, 0.01);
}

TEST_F(MidiInputTest, EveryChannelPlays) {
  midi_.Receive(kNoteOn | 5, 60, 100);
  EXPECT_EQ(Held(), Notes{60});
  midi_.Receive(kNoteOff | 9, 60, 0);
  EXPECT_EQ(Held(), Notes());
}

TEST_F(MidiInputTest, BrokenBytesAreCutToTheirRange) {
  midi_.Receive(kNoteOn, 128 + 60, 100);
  EXPECT_EQ(Held(), Notes{60});
}

TEST_F(MidiInputTest, OtherMessagesDoNothing) {
  EXPECT_FALSE(midi_.Receive(0xA0, 60, 100));
  EXPECT_FALSE(midi_.Receive(0xC0, 60, 0));
  EXPECT_FALSE(midi_.Receive(kControl, 7, 100));
  EXPECT_FALSE(midi_.Receive(0xF8, 0, 0));
  EXPECT_EQ(Held(), Notes());
  EXPECT_FALSE(IsPadOn());
}

TEST_F(MidiInputTest, BendsByTwoSemitones) {
  midi_.Receive(kBend, 127, 127);
  Wait(1);
  EXPECT_NEAR(engine_->bend(), 2, 0.001);
  midi_.Receive(kBend, 0, 0);
  Wait(1);
  EXPECT_NEAR(engine_->bend(), -2, 0.001);
  midi_.Receive(kBend, 0, 64);
  Wait(1);
  EXPECT_NEAR(engine_->bend(), 0, 0.001);
  midi_.Receive(kBend, 64, 64);  // the fine half
  Wait(1);
  EXPECT_NEAR(engine_->bend(), 2 / 128., 0.0005);
}

TEST_F(MidiInputTest, SaysWhenTheWheelMoves) {
  EXPECT_TRUE(midi_.Receive(kControl, 1, 127));
  EXPECT_EQ(midi_.wheel(), 1);
  EXPECT_TRUE(midi_.Receive(kControl, 1, 0));
  EXPECT_EQ(midi_.wheel(), 0);
}

TEST_F(MidiInputTest, BothPedalsHoldThePad) {
  for (int pedal : {64, 66}) {
    EXPECT_FALSE(midi_.Receive(kControl, pedal, 64));
    EXPECT_TRUE(IsPadOn());
    midi_.Receive(kControl, pedal, 63);
    EXPECT_FALSE(IsPadOn());
  }
}

TEST_F(MidiInputTest, TheHostCanLiftAllKeys) {
  for (int controller : {120, 123}) {
    Press(60);
    Press(first_ + 2);
    midi_.Receive(kControl, controller, 0);
    EXPECT_EQ(Held(), Notes());
    EXPECT_FALSE(midi_.is_choosing_transpose());
  }
}

TEST_F(MidiInputTest, CommandKeysCatchAndLetGo) {
  Press(first_);
  EXPECT_TRUE(IsPadOn());
  Lift(first_);
  EXPECT_TRUE(IsPadOn());
  EXPECT_EQ(Held(), Notes());
  Press(first_ + 1);
  EXPECT_FALSE(IsPadOn());
  Lift(first_ + 1);
  EXPECT_EQ(Held(), Notes());
  Press(first_ + 3);
  Press(first_ - 1);
  EXPECT_EQ(Held(), (Notes{first_ - 1, first_ + 3}));
}

TEST_F(MidiInputTest, CommandKeysCanBeSwitchedOff) {
  parameters_[kControlKeys] = 0;
  Press(first_);
  Press(first_ + 2);
  EXPECT_FALSE(IsPadOn());
  EXPECT_FALSE(midi_.is_choosing_transpose());
  EXPECT_EQ(Held(), (Notes{first_, first_ + 2}));
  Lift(first_);
  Lift(first_ + 2);
  EXPECT_EQ(Held(), Notes());
}

TEST_F(MidiInputTest, TransposesByTheDistanceFromMiddleC) {
  Press(first_ + 2);
  EXPECT_TRUE(midi_.is_choosing_transpose());
  Lift(first_);
  EXPECT_TRUE(midi_.is_choosing_transpose());
  Press(63);
  Lift(63);
  Lift(first_ + 2);
  EXPECT_FALSE(midi_.is_choosing_transpose());
  EXPECT_EQ(midi_.transpose(), 3);
  EXPECT_EQ(Held(), Notes());
  Press(60);
  EXPECT_EQ(Held(), Notes{63});
  Lift(60);
  EXPECT_EQ(Held(), Notes());
}

TEST_F(MidiInputTest, TransposesByTwoOctavesAtMost) {
  Transpose(100);
  EXPECT_EQ(midi_.transpose(), 24);
  Transpose(30);
  EXPECT_EQ(midi_.transpose(), -24);
}

TEST_F(MidiInputTest, AKeyEndsTheNoteItStarted) {
  Press(60);
  Transpose(65);
  Press(48);
  Lift(60);
  EXPECT_EQ(Held(), Notes{53});
}

TEST_F(MidiInputTest, AKeyPressedAgainAfterATransposeChangesItsNote) {
  Press(60);
  Transpose(65);
  Press(60);
  EXPECT_EQ(Held(), Notes{65});
  Lift(60);
  EXPECT_EQ(Held(), Notes());
}

TEST_F(MidiInputTest, OverlappingNotesOfAKeyEndWithTheLast) {
  Press(60);
  Press(60);
  Lift(60);
  EXPECT_EQ(Held(), Notes{60});
  Lift(60);
  EXPECT_EQ(Held(), Notes());

  Press(60);
  Lift(60);
  EXPECT_EQ(Held(), Notes());
}

TEST_F(MidiInputTest, ATransposeEndsAllOverlappingNotesOfAKey) {
  Press(60);
  Press(60);
  Transpose(65);
  Press(60);
  EXPECT_EQ(Held(), Notes{65});
  Lift(60);
  EXPECT_EQ(Held(), Notes());
}

TEST_F(MidiInputTest, AKeyIsLiftedNoMoreOftenThanItWasPressed) {
  Press(60);
  Transpose(65);
  Press(55);  // the same note from another key
  Lift(60);
  Lift(60);
  EXPECT_EQ(Held(), Notes{60});
  Press(60);
  EXPECT_EQ(Held(), (Notes{60, 65}));
  Transpose(62);
  Press(60);
  EXPECT_EQ(Held(), (Notes{60, 62}));
}

TEST_F(MidiInputTest, NotesBeyondTheLastAreNotPlayed) {
  Transpose(84);
  Press(103);
  EXPECT_EQ(Held(), Notes{127});
  Lift(103);
  Press(104);
  EXPECT_EQ(Held(), Notes());
  Transpose(36);
  parameters_[kControlKeys] = 0;
  Press(24);
  EXPECT_EQ(Held(), Notes{0});
  Lift(24);
  Press(23);
  EXPECT_EQ(Held(), Notes());
}

TEST_F(MidiInputTest, AKeyThatPlaysNoNoteDoesNotTranspose) {
  for (int knob : {70, -70}) {
    midi_.SetTransposeKnob(knob);
    Press(62);
    Press(first_ + 2);
    EXPECT_EQ(midi_.transpose(), knob);
    Lift(first_ + 2);
  }
}

TEST_F(MidiInputTest, TheKeyMayComeJustBeforeTheTransposeKey) {
  Press(62);
  Wait(0.02);
  Press(first_ + 2);
  EXPECT_EQ(midi_.transpose(), 2);
  EXPECT_EQ(Held(), Notes());
  Lift(62);
  Lift(first_ + 2);

  Press(65);
  Wait(0.04);
  Press(first_ + 2);
  EXPECT_EQ(midi_.transpose(), 2);
  EXPECT_EQ(Held(), Notes{67});
}

TEST_F(MidiInputTest, TheKnobAndTheKeysTransposeInTurn) {
  midi_.SetTransposeKnob(4);
  EXPECT_EQ(midi_.transpose(), 4);
  Transpose(62);
  EXPECT_EQ(midi_.transpose(), 2);
  midi_.SetTransposeKnob(4);  // was not moved
  EXPECT_EQ(midi_.transpose(), 2);
  midi_.SetTransposeKnob(5);
  EXPECT_EQ(midi_.transpose(), 5);
}

TEST_F(MidiInputTest, LearnsTheFirstCommandKey) {
  midi_.SetLearning(true);
  EXPECT_TRUE(midi_.is_learning());
  Press(36);
  EXPECT_FALSE(midi_.is_learning());
  EXPECT_FALSE(IsPadOn());
  EXPECT_EQ(parameters_[kCatchKey], 36);
  EXPECT_EQ(bridge_->snapshot.learned_key, 36);
  Lift(36);

  Press(36);
  EXPECT_TRUE(IsPadOn());
  Press(37);
  EXPECT_FALSE(IsPadOn());
  Press(38);
  Press(36 + 39 + 5);
  EXPECT_EQ(midi_.transpose(), 5);
  EXPECT_EQ(Held(), Notes());
  Lift(38);
  Press(21);
  EXPECT_EQ(Held(), Notes{26});
}

TEST_F(MidiInputTest, LearnsNoKeyWithoutRoomForTheOthers) {
  midi_.SetLearning(true);
  Press(127);
  EXPECT_EQ(parameters_[kCatchKey], 125);
  EXPECT_EQ(bridge_->snapshot.learned_key, 125);
  // It is the third command key now, and yet its end is none.
  Press(127);
  EXPECT_TRUE(midi_.is_choosing_transpose());
  Lift(127);
  EXPECT_TRUE(midi_.is_choosing_transpose());
  Lift(127);
  EXPECT_FALSE(midi_.is_choosing_transpose());
}

TEST_F(MidiInputTest, CanStopLearning) {
  midi_.SetLearning(true);
  midi_.SetLearning(false);
  Press(60);
  EXPECT_EQ(Held(), Notes{60});
  EXPECT_EQ(parameters_[kCatchKey], 21);
  EXPECT_EQ(bridge_->snapshot.learned_key, -1);
}

TEST_F(MidiInputTest, ShowsEachKeyAsItArrives) {
  Transpose(62);
  Press(60);
  const int shown = bridge_->snapshot.last_key;
  EXPECT_EQ(shown % 128, 60);
  Lift(60);
  EXPECT_EQ(bridge_->snapshot.last_key, shown);
  Press(60);
  EXPECT_EQ(bridge_->snapshot.last_key, shown + 128);
  for (int i = 0; i < 256; i++) Press(60);
  EXPECT_EQ(bridge_->snapshot.last_key, shown + 128);
}

TEST_F(MidiInputTest, AfterARestartAllKeysAreUp) {
  Press(60);
  Wait(0.1);
  Press(first_ + 2);
  midi_.Receive(kControl, 1, 127);
  midi_.SetLearning(true);
  engine_->Restart();
  midi_.Restart();
  EXPECT_FALSE(midi_.is_choosing_transpose());
  EXPECT_TRUE(midi_.is_learning());
  EXPECT_EQ(midi_.wheel(), 1);
  midi_.SetLearning(false);

  // Its old end must not end what another key plays now.
  Transpose(59);
  Press(61);
  Lift(60);
  EXPECT_EQ(Held(), Notes{60});
}

TEST_F(MidiInputTest, StartsAnew) {
  midi_.Receive(kControl, 1, 127);
  midi_.SetLearning(true);
  Press(60);  // is learned
  midi_.SetLearning(true);
  parameters_[kCatchKey] = 21;
  engine_->Reset();
  midi_.Reset(*engine_);
  EXPECT_EQ(midi_.wheel(), 0);
  EXPECT_FALSE(midi_.is_learning());
  Press(60);
  Lift(60);
  EXPECT_EQ(Held(), Notes());

  // A key from before is not taken for one just before the transpose key.
  Press(62);
  engine_->Reset();
  midi_.Reset(*engine_);
  Press(first_ + 2);
  EXPECT_EQ(midi_.transpose(), 0);
}

}  // namespace
}  // namespace multivoicer
