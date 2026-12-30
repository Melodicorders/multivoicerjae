// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/pad_recorder.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "engine/caught_pad.h"
#include "engine/engine.h"
#include "engine/engine_settings.h"
#include "engine/voice.h"
#include "plugin/ui_bridge.h"
#include "song/pad_track.h"
#include "tests/support/signal.h"

namespace multivoicer {

namespace {

constexpr int kSampleRate = 24000;
constexpr int kBlockSize = 240;     // 10 ms
constexpr float kCatchLength = 60;  // ms

using Events = std::vector<std::string>;
using Keys = std::vector<int>;

}  // namespace

// Plays the host, the window and the audio thread. The singer sings unless
// told not to.
class PadRecorderTest : public testing::Test {
 protected:
  PadRecorderTest() {
    pads_->Reset(*engine_, false);
    SetCatchLength(kCatchLength);
    Run(0.5);
  }

  void SetCatchLength(float length_ms) {
    EngineSettings settings;
    settings.pad.length_ms = length_ms;
    engine_->Set(settings);
    pads_->SetPad(length_ms, false);
  }

  // Runs one block at Time(). A song that plays moves on.
  void RunBlock(const std::function<void()>& action = [] {}) {
    pads_->BeginBlock(is_recording_);
    if (starts_) pads_->Start(Time(), ++pass_);
    starts_ = false;
    pads_->SetTime(Time());
    if (pads_->must_chase()) pads_->Chase();
    pads_->PlayClicks();
    action();
    pads_->ClearIfAsked();

    std::vector<float> input(kBlockSize);
    for (int i = 0; is_singing_ && i < kBlockSize; i++) {
      input[i] = voice_[(engine_->now() + i) % kSampleRate];
    }
    std::vector<float> left(kBlockSize);
    std::vector<float> right(kBlockSize);
    engine_->Process(input.data(), left.data(), right.data(), kBlockSize);
    pads_->FinishPiece();
    pads_->EndBlock();
    if (is_playing_) num_blocks_++;
  }

  // Runs one block while another thread holds the track.
  void RunBusyBlock(const std::function<void()>& action = [] {}) {
    std::promise<void> holds;
    std::promise<void> release;
    const auto other = std::async(std::launch::async, [&] {
      const std::lock_guard<std::mutex> lock(pads_->track_.mutex());
      holds.set_value();
      release.get_future().wait();
    });
    holds.get_future().wait();
    RunBlock(action);
    release.set_value();
  }

  void Run(double seconds) {
    for (int i = 0; i < std::lround(seconds * 100); i++) RunBlock();
  }
  // Runs up to a time in the song.
  void RunTo(double time) { Run(time - Time()); }

  void Play(double time, bool is_recording) {
    begin_ = time;
    num_blocks_ = 0;
    is_playing_ = starts_ = true;
    is_recording_ = is_recording;
  }
  void Stop() {
    pads_->BeginBlock(false);
    pads_->Stop();
    pads_->EndBlock();
    is_playing_ = is_recording_ = false;
  }

  double Time() const { return begin_ + num_blocks_ * 0.01; }

  void Press(int key) {
    RunBlock([&] { pads_->NoteOn(key, 1); });
  }
  void Lift(int key) {
    RunBlock([&] { engine_->NoteOff(key); });
  }
  void Click(UiCommand command) {
    RunBlock([&] { pads_->TakeCommand(command); });
  }
  void CatchByKey() {
    RunBlock([&] { pads_->CatchByKey(); });
  }
  void LetGoByKey() {
    RunBlock([&] { pads_->LetGoByKey(); });
  }
  void SetPedal(bool is_down) {
    RunBlock([&] { pads_->SetPedal(is_down); });
  }
  void SetSustain(bool is_on) {
    RunBlock([&] { pads_->SetButtons(is_on, false, false); });
  }

  // Records a chord of one key that is caught at 1 s and let go at 2 s.
  void RecordByKey(int key = 60) {
    Play(0, true);
    Press(key);
    RunTo(1);
    CatchByKey();
    RunTo(2);
    LetGoByKey();
    RunTo(2.5);
    Lift(key);
    Stop();
  }
  // The same by clicks.
  void RecordByClick() {
    Play(0, true);
    Press(60);
    RunTo(1);
    Click(UiCommand::kCatch);
    RunTo(2);
    Click(UiCommand::kLetGo);
    RunTo(2.5);
    Lift(60);
    Stop();
  }

  // Returns the events of the track, such as "1.00 click catch 0".
  Events StoredEvents() const {
    Events events;
    for (int i = 0; i < pads_->track_.num_events(); i++) {
      const PadEvent& event = pads_->track_.event(i);
      const char* const names[] = {"", "catch", "let go", "transpose"};
      char text[64];
      std::snprintf(text, sizeof text, "%.2f %s%s %d", event.time,
                    event.source == PadEvent::Source::kClick ? "click " : "",
                    names[static_cast<int>(event.kind)], event.value);
      events.emplace_back(text);
    }
    return events;
  }

  bool IsOn() const { return engine_->pad().is_on(); }
  Keys PadKeys() const {
    Keys keys;
    for (const Voice& voice : engine_->pad().layer().group()) {
      if (voice.is_on && voice.is_held) keys.push_back(voice.key);
    }
    std::sort(keys.begin(), keys.end());
    return keys;
  }

  const std::vector<float> voice_ =
      testing_support::Voice(200, kSampleRate, kSampleRate);
  const std::unique_ptr<Engine> engine_ = std::make_unique<Engine>(kSampleRate);
  // Too large for the stack.
  const std::unique_ptr<PadRecorder> pads_ = std::make_unique<PadRecorder>();
  bool is_singing_ = true;
  bool is_playing_ = false;
  bool is_recording_ = false;
  bool starts_ = false;
  double begin_ = 0;
  int num_blocks_ = 0;
  uint32_t pass_ = 0;
};

TEST_F(PadRecorderTest, StoresACatchByKeyAndItsEnd) {
  RecordByKey();
  EXPECT_EQ(StoredEvents(), (Events{"1.00 catch 0", "2.00 let go 0"}));
  EXPECT_EQ(pads_->num_catches(), 1);
}

TEST_F(PadRecorderTest, StoresNothingWhileTheSongStands) {
  Press(60);
  CatchByKey();
  Run(0.5);
  EXPECT_TRUE(IsOn());
  LetGoByKey();
  Click(UiCommand::kCatch);
  Run(0.5);
  Click(UiCommand::kLetGo);
  RunBlock([&] { pads_->PlayTranspose(3); });
  EXPECT_EQ(StoredEvents(), Events());
}

TEST_F(PadRecorderTest, ACatchIsStoredOnceMoreKeysCannotCome) {
  Play(0, true);
  Press(60);
  RunTo(1);
  CatchByKey();
  RunTo(1.17);  // the vowel is complete at 1.06
  EXPECT_EQ(StoredEvents(), Events());
  RunTo(1.2);
  EXPECT_EQ(StoredEvents(), Events{"1.00 catch 0"});
}

TEST_F(PadRecorderTest, ACatchLetGoAtOnceIsStored) {
  Play(0, true);
  Press(60);
  RunTo(1);
  CatchByKey();
  RunTo(1.03);
  LetGoByKey();
  EXPECT_EQ(StoredEvents(), (Events{"1.00 catch 0", "1.03 let go 0"}));
}

TEST_F(PadRecorderTest, ACatchThatTheSongEndsIsStored) {
  Play(0, true);
  Press(60);
  RunTo(1);
  CatchByKey();
  RunTo(1.1);
  Stop();
  EXPECT_EQ(StoredEvents(), Events{"1.00 catch 0"});
}

TEST_F(PadRecorderTest, ACatchWithoutAVowelIsNotStored) {
  is_singing_ = false;
  Run(3);
  Play(0, true);
  Press(60);
  CatchByKey();
  RunTo(1);
  LetGoByKey();
  EXPECT_EQ(StoredEvents(), Events());
}

TEST_F(PadRecorderTest, ACatchWithoutAChordIsNotStored) {
  Play(0, true);
  CatchByKey();
  RunTo(1);
  LetGoByKey();
  EXPECT_EQ(StoredEvents(), Events{"0.00 let go 1"});
}

TEST_F(PadRecorderTest, AStartInTheMiddleFindsThePad) {
  RecordByKey();
  Play(1.5, false);
  RunBlock();
  EXPECT_EQ(PadKeys(), Keys{60});
  Play(0.5, false);
  RunBlock();
  EXPECT_FALSE(IsOn());
  Play(1.0005, false);  // hosts may round where they start
  RunBlock();
  EXPECT_FALSE(IsOn());
  Play(1.5, false);
  RunBlock();
  EXPECT_TRUE(IsOn());
  Play(2.2, false);
  RunBlock();
  EXPECT_FALSE(IsOn());
}

TEST_F(PadRecorderTest, OnlyAPadOfTheSongEndsWithIt) {
  RecordByKey();
  Play(1.5, false);
  RunBlock();
  Stop();
  EXPECT_FALSE(IsOn());

  Press(60);
  CatchByKey();
  Play(0, false);
  RunBlock();
  Stop();
  EXPECT_TRUE(IsOn());
}

TEST_F(PadRecorderTest, PlaysClicks) {
  RecordByClick();
  EXPECT_EQ(StoredEvents(),
            (Events{"1.00 click catch 0", "2.00 click let go 0"}));
  for (int i = 0; i < 2; i++) {
    Play(0, false);
    RunTo(1);
    EXPECT_FALSE(IsOn());
    RunBlock();
    EXPECT_EQ(PadKeys(), Keys{60});
    RunTo(2);
    EXPECT_TRUE(IsOn());
    RunBlock();
    EXPECT_FALSE(IsOn());
  }
}

TEST_F(PadRecorderTest, TellsWhenTheNextClickIsDue) {
  RecordByClick();
  Play(0.5, false);
  RunBlock([&] { EXPECT_NEAR(pads_->NextClick(), 1, 1e-9); });
  RunTo(1.5);
  RunBlock([&] { EXPECT_NEAR(pads_->NextClick(), 2, 1e-9); });
  RunTo(2.2);
  RunBlock([&] { EXPECT_EQ(pads_->NextClick(), PadRecorder::kNever); });
  Stop();
  RunBlock([&] { EXPECT_EQ(pads_->NextClick(), PadRecorder::kNever); });
}

TEST_F(PadRecorderTest, EventsOfTheHostAreNoClicks) {
  RecordByClick();
  Play(1.1, true);
  RunBlock();
  RunBlock([&] { pads_->PlayTranspose(2); });
  Play(1.05, false);
  RunBlock([&] { EXPECT_NEAR(pads_->NextClick(), 2, 1e-9); });
}

TEST_F(PadRecorderTest, ClicksWhilePlayingAreNotStored) {
  Play(0, false);
  Press(60);
  Click(UiCommand::kCatch);
  RunTo(1);
  Click(UiCommand::kLetGo);
  EXPECT_EQ(StoredEvents(), Events());
}

TEST_F(PadRecorderTest, RecordedClicksReplaceThoseAfterThem) {
  RecordByClick();
  Play(0, true);
  Press(64);
  RunTo(0.5);
  Click(UiCommand::kCatch);
  RunTo(1.5);
  Stop();
  EXPECT_EQ(StoredEvents(),
            (Events{"0.50 click catch 0", "2.00 click let go 0"}));
  Play(1.8, true);
  RunTo(1.9);
  Click(UiCommand::kLetGo);
  RunTo(2.2);
  EXPECT_EQ(StoredEvents(),
            (Events{"0.50 click catch 0", "1.90 click let go 0"}));
}

TEST_F(PadRecorderTest, RecordingWithoutClicksLeavesClicks) {
  RecordByClick();
  Play(0, true);
  RunTo(2.5);
  EXPECT_EQ(StoredEvents(),
            (Events{"1.00 click catch 0", "2.00 click let go 0"}));
}

TEST_F(PadRecorderTest, HostEventsThatDoNotComeAgainAreErased) {
  RecordByKey();
  pads_->Reset(*engine_, false);
  Play(1.5, false);
  RunTo(2.2);
  EXPECT_TRUE(IsOn());
  RunTo(2.3);
  EXPECT_FALSE(IsOn());
  EXPECT_EQ(StoredEvents(), Events{"1.00 catch 0"});
  Stop();
  Play(0, false);
  RunTo(1.3);
  EXPECT_EQ(StoredEvents(), Events());
}

TEST_F(PadRecorderTest, AMissedEndDoesNotStopAPadThatWasClicked) {
  RecordByKey();
  Play(1.5, false);
  RunBlock();
  Click(UiCommand::kLetGo);
  Press(60);
  Click(UiCommand::kCatch);
  RunTo(2.5);
  EXPECT_TRUE(IsOn());
}

TEST_F(PadRecorderTest, AMissedCatchWithoutAKeyDoesNotStopThePadBefore) {
  Play(0, true);
  Press(60);
  RunTo(0.5);
  CatchByKey();
  RunTo(0.8);
  Lift(60);
  RunTo(2);
  CatchByKey();
  RunTo(2.5);
  Press(64);
  RunTo(3);
  Stop();
  ASSERT_EQ(StoredEvents(),
            (Events{"0.50 catch 0", "2.00 let go 1", "2.50 catch 1"}));
  Play(1.7, false);
  RunTo(2.4);
  EXPECT_EQ(StoredEvents(), (Events{"0.50 catch 0", "2.50 catch 1"}));
  EXPECT_EQ(PadKeys(), Keys{60});
}

TEST_F(PadRecorderTest, AMissedCatchStaysWhileAnotherIsCaught) {
  RecordByKey();
  Play(0.95, true);
  RunBlock([&] { pads_->PlayTranspose(1); });
  Stop();
  SetCatchLength(500);
  Play(0.9, false);
  Press(64);
  RunTo(1.2);
  CatchByKey();
  RunTo(1.5);
  EXPECT_EQ(StoredEvents(), (Events{"1.00 catch 0", "2.00 let go 0"}));
  RunTo(1.9);
  EXPECT_EQ(StoredEvents(), (Events{"1.20 catch 0", "2.00 let go 0"}));
}

TEST_F(PadRecorderTest, ARecordedEventReplacesThatOfTheHostNearby) {
  RecordByKey();
  Play(0, true);
  Press(60);
  RunTo(1.02);
  CatchByKey();
  RunTo(1.22);
  EXPECT_EQ(StoredEvents(), (Events{"1.02 catch 0", "2.00 let go 0"}));
  RunTo(2.02);
  LetGoByKey();
  EXPECT_EQ(StoredEvents(), (Events{"1.02 catch 0", "2.02 let go 0"}));
}

TEST_F(PadRecorderTest, AClickDoesNotReplaceEventsOfTheHost) {
  RecordByKey();
  Play(0, true);
  Press(60);
  RunTo(1.02);
  Click(UiCommand::kCatch);
  RunTo(1.22);
  EXPECT_EQ(StoredEvents(),
            (Events{"1.00 catch 0", "1.02 click catch 0", "2.00 let go 0"}));
  RunTo(2.02);
  Click(UiCommand::kLetGo);
  EXPECT_EQ(StoredEvents(), (Events{"1.02 click catch 0", "2.00 let go 0",
                                    "2.02 click let go 0"}));
}

TEST_F(PadRecorderTest, OnlyTheHostRepeatsACatch) {
  RecordByKey();
  Play(0, false);
  Press(60);
  RunTo(1.1);
  Click(UiCommand::kCatch);
  EXPECT_EQ(engine_->pad().state(), PadState::kCatching);
  Stop();

  LetGoByKey();
  Play(1.05, false);
  RunBlock();
  Stop();
  CatchByKey();  // while the song stands
  EXPECT_EQ(engine_->pad().state(), PadState::kCatching);
}

TEST_F(PadRecorderTest, ACatchThatComesAgainRingsAsStored) {
  RecordByKey();
  const std::vector<uint8_t> saved = pads_->Save();
  is_singing_ = false;
  Play(0, false);
  Press(60);
  RunTo(1.1);  // late, as hosts are
  CatchByKey();
  EXPECT_EQ(engine_->pad().state(), PadState::kRinging);
  RunTo(2.05);
  LetGoByKey();
  EXPECT_FALSE(IsOn());
  RunTo(2.5);
  EXPECT_EQ(StoredEvents(), (Events{"1.00 catch 0", "2.05 let go 0"}));
}

TEST_F(PadRecorderTest, ACatchOfAnEditedChordIsCaughtAnew) {
  RecordByKey();
  Play(0, false);
  Press(64);
  RunTo(1.1);
  CatchByKey();
  EXPECT_EQ(engine_->pad().state(), PadState::kCatching);
  RunTo(1.5);
  EXPECT_EQ(StoredEvents(), (Events{"1.10 catch 0", "2.00 let go 0"}));
  Play(1.6, false);
  RunBlock();
  EXPECT_EQ(PadKeys(), Keys{64});
}

TEST_F(PadRecorderTest, WhileRecordingACatchIsAlwaysNew) {
  RecordByKey();
  Play(0, true);
  Press(60);
  RunTo(1.1);
  CatchByKey();
  EXPECT_EQ(engine_->pad().state(), PadState::kCatching);
}

TEST_F(PadRecorderTest, ACatchWithoutAKeyIsStoredWhereItsChordCame) {
  Play(0, true);
  RunTo(1);
  CatchByKey();
  RunTo(1.5);
  Press(60);
  Press(64);
  RunTo(2);
  Stop();
  EXPECT_EQ(StoredEvents(), (Events{"1.00 let go 1", "1.50 catch 1"}));

  // Between the two the vowel waits, though a transpose lies there too.
  Play(1.3, true);
  RunBlock([&] { pads_->PlayTranspose(2); });
  Play(1.4, false);
  RunBlock();
  EXPECT_TRUE(engine_->pad().is_open());
  EXPECT_EQ(PadKeys(), Keys());
  RunTo(1.5);
  engine_->NoteOff(60);
  Press(60);
  EXPECT_EQ(PadKeys(), Keys{60});
  RunTo(2);
  EXPECT_EQ(StoredEvents().back(), "1.50 catch 1");
}

TEST_F(PadRecorderTest, ACatchThatGotNoChordIsNotOpenLater) {
  Play(0, true);
  RunTo(1);
  CatchByKey();
  RunTo(1.4);
  LetGoByKey();
  Press(60);
  RunTo(2);
  CatchByKey();
  RunTo(2.5);
  ASSERT_EQ(StoredEvents(), (Events{"1.00 let go 1", "2.00 catch 0"}));
  Play(1.5, false);
  RunBlock();
  EXPECT_FALSE(IsOn());
}

TEST_F(PadRecorderTest, AClickInAPauseIsStoredWhereTheVowelCame) {
  is_singing_ = false;
  Run(3);
  Play(0, true);
  Press(60);
  RunTo(1);
  Click(UiCommand::kCatch);
  RunTo(1.5);
  EXPECT_EQ(StoredEvents(), Events{"1.00 click let go 1"});
  is_singing_ = true;
  RunTo(2.5);
  const Events events = StoredEvents();
  ASSERT_EQ(events.size(), 2u);
  EXPECT_GT(std::stod(events[1]), 1.5);
  EXPECT_LT(std::stod(events[1]), 1.7);
  EXPECT_EQ(events[1].substr(5), "click catch 1");
}

TEST_F(PadRecorderTest, ThePedalHoldsThePad) {
  Press(60);
  SetPedal(true);
  Run(0.2);
  SetPedal(true);  // some send it again and again
  EXPECT_TRUE(IsOn());
  SetPedal(false);
  EXPECT_FALSE(IsOn());
}

TEST_F(PadRecorderTest, ThePedalReplacesAPadButDoesNotEndIt) {
  Press(60);
  CatchByKey();
  Run(0.5);
  Press(64);
  SetPedal(true);
  Run(0.5);
  EXPECT_EQ(PadKeys(), (Keys{60, 64}));
  SetPedal(false);
  EXPECT_TRUE(IsOn());
}

TEST_F(PadRecorderTest, ThePedalLeavesAPadThatWasCaughtSince) {
  Press(60);
  SetPedal(true);
  Run(0.5);
  CatchByKey();
  SetPedal(false);
  EXPECT_TRUE(IsOn());
}

TEST_F(PadRecorderTest, AStartForgetsThePedal) {
  Press(60);
  SetPedal(true);
  Run(0.5);
  Play(0, false);
  RunBlock();
  SetPedal(false);
  EXPECT_TRUE(IsOn());
}

TEST_F(PadRecorderTest, ThePedalCatchesAtTheStartIfNoPadIsBack) {
  RecordByKey();
  Press(60);
  Play(1.5, false);
  RunBlock();
  LetGoByKey();
  SetPedal(true);
  EXPECT_TRUE(IsOn());

  Play(0, false);
  Press(60);
  CatchByKey();
  Run(0.5);
  SetPedal(true);
  SetPedal(false);
  EXPECT_TRUE(IsOn());
}

TEST_F(PadRecorderTest, APedalHeldAcrossTheStartKeepsThePadOfTheSong) {
  RecordByKey();
  is_singing_ = false;
  Run(1);
  Play(1.5, false);
  RunBlock();
  SetPedal(true);
  EXPECT_EQ(engine_->pad().state(), PadState::kRinging);
  EXPECT_EQ(PadKeys(), Keys{60});
  SetPedal(false);
  EXPECT_FALSE(IsOn());

  Play(1.3, false);
  RunTo(1.4);
  SetPedal(true);  // too late for that
  EXPECT_EQ(PadKeys(), Keys());
}

TEST_F(PadRecorderTest, SustainIsStoredAsAClick) {
  Play(0, true);
  Press(60);
  RunTo(1);
  SetSustain(true);
  RunTo(2);
  SetSustain(false);
  RunBlock();
  EXPECT_FALSE(IsOn());
  EXPECT_EQ(StoredEvents(),
            (Events{"1.00 click catch 0", "2.00 click let go 0"}));
}

TEST_F(PadRecorderTest, SustainThatTheHostPlaysIsItsOwnFromThenOn) {
  RecordByClick();
  Play(0, false);
  Press(60);
  RunTo(1.05);
  SetSustain(true);
  RunTo(2.05);
  SetSustain(false);
  EXPECT_EQ(StoredEvents(), (Events{"1.00 catch 0", "2.00 let go 0"}));
}

TEST_F(PadRecorderTest, SustainThatIsRecordedStaysAClick) {
  RecordByClick();
  Play(0, true);
  RunTo(1.05);
  SetSustain(true);
  EXPECT_EQ(StoredEvents().front(), "1.00 click catch 0");
}

TEST_F(PadRecorderTest, SustainThatAClickMovesIsNotTheHosts) {
  RecordByClick();
  Play(0, false);
  RunTo(1);
  Click(UiCommand::kCatch);
  SetSustain(true);
  EXPECT_EQ(StoredEvents(),
            (Events{"1.00 click catch 0", "2.00 click let go 0"}));
}

TEST_F(PadRecorderTest, OnlyAChangeOfAButtonCounts) {
  pads_->Reset(*engine_, true);
  Press(60);
  SetSustain(true);
  EXPECT_FALSE(IsOn());
  SetSustain(false);
  SetSustain(true);
  EXPECT_TRUE(IsOn());
  LetGoByKey();
  SetSustain(true);
  EXPECT_FALSE(IsOn());
  pads_->Restart(false);
  SetSustain(true);
  EXPECT_TRUE(IsOn());
}

TEST_F(PadRecorderTest, IgnoredButtonsAreOnlyNoted) {
  Press(60);
  RunBlock([&] { pads_->SetButtons(true, false, true); });
  SetSustain(true);
  EXPECT_FALSE(IsOn());
  CatchByKey();
  Run(0.5);
  Press(64);
  RunBlock([&] { pads_->SetButtons(true, true, true); });
  RunBlock([&] { pads_->SetButtons(true, true, false); });
  EXPECT_EQ(PadKeys(), Keys{60});
}

TEST_F(PadRecorderTest, CatchAgainReplacesAPadThatRings) {
  const auto catch_again = [&](bool is_on) {
    RunBlock([&] { pads_->SetButtons(false, is_on, false); });
  };
  Play(0, true);
  Press(60);
  catch_again(true);
  EXPECT_FALSE(IsOn());
  catch_again(false);
  CatchByKey();
  RunTo(1);
  Press(64);
  catch_again(true);
  EXPECT_EQ(PadKeys(), (Keys{60, 64}));
  RunTo(2);
  EXPECT_EQ(StoredEvents().back(), "1.01 click catch 0");
  Press(67);
  catch_again(true);
  EXPECT_EQ(PadKeys(), (Keys{60, 64}));
}

TEST_F(PadRecorderTest, OnlyCatchAgainReplacesAPad) {
  Press(60);
  Click(UiCommand::kCatch);
  Run(0.5);
  Press(64);
  Click(UiCommand::kCatch);
  EXPECT_EQ(PadKeys(), Keys{60});
  Click(UiCommand::kCatchAgain);
  EXPECT_EQ(PadKeys(), (Keys{60, 64}));
}

TEST_F(PadRecorderTest, ACatchRightAfterAnotherIsTheSame) {
  Play(0, true);
  Press(60);
  RunTo(1);
  CatchByKey();
  RunTo(1.07);
  CatchByKey();
  RunTo(2);
  EXPECT_EQ(StoredEvents(), Events{"1.00 catch 0"});
  CatchByKey();
  RunTo(2.09);
  CatchByKey();
  RunTo(3);
  EXPECT_EQ(StoredEvents(), (Events{"1.00 catch 0", "2.09 catch 0"}));
}

TEST_F(PadRecorderTest, APadThatStopsFollowingKeysIsStoredWithThem) {
  pads_->SetPad(kCatchLength, true);
  Play(0, true);
  Press(60);
  RunTo(0.5);
  CatchByKey();
  RunTo(1.5);
  RunBlock([&] { pads_->SetPad(kCatchLength, false); });
  RunTo(2);
  EXPECT_EQ(StoredEvents(), (Events{"0.50 catch 0", "1.50 click catch 0"}));
  Play(1.8, false);
  RunBlock();
  EXPECT_EQ(PadKeys(), Keys{60});
}

TEST_F(PadRecorderTest, APadThatFollowsKeysIsStoredWithoutAny) {
  pads_->SetPad(kCatchLength, true);
  Play(0, true);
  RunTo(1);
  CatchByKey();
  RunTo(1.5);
  EXPECT_EQ(StoredEvents(), Events{"1.00 catch 0"});
  Press(60);
  RunBlock([&] { pads_->SetPad(kCatchLength, true); });
  RunTo(2);
  Lift(60);
  RunTo(2.2);
  RunBlock([&] { pads_->SetPad(kCatchLength, false); });
  Press(64);
  RunTo(3);
  Stop();
  EXPECT_EQ(StoredEvents(), Events{"1.00 catch 0"});
}

TEST_F(PadRecorderTest, APadThatStopsFollowingKeysInPlaybackIsNotStored) {
  pads_->SetPad(kCatchLength, true);
  Press(60);
  CatchByKey();
  Run(0.5);
  Play(0, false);
  RunBlock([&] { pads_->SetPad(kCatchLength, false); });
  RunTo(1);
  EXPECT_EQ(StoredEvents(), Events());
}

TEST_F(PadRecorderTest, AStartInTheMiddleFindsTheTranspose) {
  Play(0, true);
  RunTo(1);
  RunBlock([&] { pads_->PlayTranspose(-3); });
  RunTo(2);
  RunBlock([&] { pads_->PlayTranspose(5); });
  RunTo(2.5);
  EXPECT_EQ(StoredEvents(), (Events{"1.00 transpose -3", "2.00 transpose 5"}));
  Play(0.5, false);
  RunBlock();
  EXPECT_FALSE(pads_->transpose().has_value());
  pads_->Reset(*engine_, false);
  Play(1.0005, false);  // hosts may round where they start
  RunBlock();
  EXPECT_FALSE(pads_->transpose().has_value());
  Play(1.5, false);
  RunBlock();
  EXPECT_EQ(pads_->transpose(), -3);
  Play(0.5, false);
  RunBlock();
  EXPECT_FALSE(pads_->transpose().has_value());
}

TEST_F(PadRecorderTest, ATransposePlayedBeforeTheSongStays) {
  RunBlock([&] { pads_->PlayTranspose(4); });
  Play(0, false);
  RunBlock();
  EXPECT_EQ(pads_->transpose(), 4);
  Click(UiCommand::kUseTransposeKnob);
  EXPECT_FALSE(pads_->transpose().has_value());
}

TEST_F(PadRecorderTest, NothingIsLostWhileASaveHoldsTheTrack) {
  Play(0, true);
  Press(60);
  RunTo(1);
  RunBusyBlock([&] { pads_->CatchByKey(); });
  RunTo(2);
  RunBusyBlock([&] { pads_->LetGoByKey(); });
  RunBusyBlock([&] { pads_->PlayTranspose(2); });
  RunBlock();
  EXPECT_EQ(StoredEvents(),
            (Events{"1.00 catch 0", "2.00 let go 0", "2.01 transpose 2"}));

  // A start waits for the track too.
  Play(1.5, false);
  RunBusyBlock();
  EXPECT_FALSE(IsOn());
  RunBlock();
  EXPECT_TRUE(IsOn());
}

TEST_F(PadRecorderTest, LeavesATrackAloneThatASaveHolds) {
  RecordByKey();
  is_singing_ = false;
  Play(0, false);
  Press(60);
  RunTo(1);
  RunBusyBlock([&] { pads_->CatchByKey(); });
  EXPECT_NE(engine_->pad().state(), PadState::kRinging);

  is_singing_ = true;
  pads_->Load({});
  Play(0, true);
  Press(60);
  CatchByKey();
  RunTo(0.1);
  RunBusyBlock([&] { pads_->LetGoByKey(); });
  RunBlock();
  EXPECT_EQ(StoredEvents(), Events());

  RecordByClick();
  Play(0, false);
  RunTo(1.05);
  RunBusyBlock([&] { pads_->SetButtons(true, false, false); });
  EXPECT_EQ(StoredEvents().front(), "1.00 click catch 0");
}

TEST_F(PadRecorderTest, TakesNoMoreEventsThanItHasRoomFor) {
  Play(0, true);
  RunBlock();
  for (int i = 0; i < 40; i++) {
    RunBusyBlock();
    pads_->PlayTranspose(1);
  }
  RunBlock();
  EXPECT_GE(StoredEvents().size(), 1u);
  EXPECT_EQ(StoredEvents().back(), "0.32 transpose 1");
}

TEST_F(PadRecorderTest, EmptiesTheTrackOnRequest) {
  RecordByKey();
  RunBusyBlock([&] { pads_->TakeCommand(UiCommand::kClearPadTrack); });
  EXPECT_EQ(StoredEvents().size(), 2u);
  RunBlock();
  EXPECT_EQ(StoredEvents(), Events());
  EXPECT_EQ(pads_->num_catches(), 0);
  EXPECT_TRUE(pads_->Save().empty());
  RecordByKey();
  EXPECT_EQ(StoredEvents().size(), 2u);
}

TEST_F(PadRecorderTest, SavesAndLoads) {
  RecordByKey();
  const Events events = StoredEvents();
  const std::vector<uint8_t> saved = pads_->Save();
  Play(0, true);
  RunBlock([&] { pads_->PlayTranspose(1); });
  RunTo(2.9);
  Stop();
  pads_->Load(saved);
  RunBlock();
  EXPECT_EQ(StoredEvents(), events);
  Play(1.5, false);
  RunBlock();
  EXPECT_EQ(PadKeys(), Keys{60});
  pads_->Load({});
  EXPECT_EQ(StoredEvents(), Events());
}

TEST_F(PadRecorderTest, StartingAnewForgetsWhenSomebodyClicked) {
  RecordByClick();
  Run(1);
  Click(UiCommand::kUseTransposeKnob);
  engine_->Reset();
  pads_->Reset(*engine_, false);
  Play(1, false);
  RunBlock();
  SetSustain(true);
  EXPECT_EQ(StoredEvents().front(), "1.00 catch 0");
}

TEST_F(PadRecorderTest, StartsAnewButKeepsTheTrack) {
  Play(0, true);
  Press(60);
  RunTo(1);
  CatchByKey();
  RunTo(1.5);
  RunBlock([&] { pads_->PlayTranspose(2); });
  const Events events = StoredEvents();
  engine_->Reset();
  pads_->Reset(*engine_, false);
  is_playing_ = is_recording_ = false;
  EXPECT_FALSE(pads_->transpose().has_value());
  RunBlock([&] { pads_->PlayTranspose(3); });
  Run(0.5);
  EXPECT_EQ(StoredEvents(), events);
}

}  // namespace multivoicer
