// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/knob_recorder.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <vector>

#include "plugin/parameters.h"
#include "plugin/ui_bridge.h"
#include "song/song_memory.h"
#include "song/song_memory_file.h"

namespace multivoicer {

namespace {

constexpr int kSampleRate = 48000;
constexpr double kBlockTime = 0.5;  // s; long, so that tests are short
constexpr int kCapacity = 40;

}  // namespace

// Plays the host, the window and the audio thread.
class KnobRecorderTest : public testing::Test {
 protected:
  KnobRecorderTest() {
    for (int k = 0; k < kNumParameters; k++) {
      parameters_[k] = kParameters[k].default_value;
    }
    knobs_ = std::make_unique<KnobRecorder>(parameters_, *bridge_, kCapacity);
    knobs_->Reset(kSampleRate);
  }

  void SetByHost(int parameter, float value) {
    parameters_[parameter] = value;
    parameters_changed_ = true;
  }

  void TurnInWindow(int parameter, float value) {
    bridge_->turns.Post(parameter, value);
  }

  // Runs one block at time_. A song that plays moves on.
  bool RunBlock() {
    const bool changed =
        knobs_->BeginBlock({time_, is_playing_, is_recording_, is_offline_,
                            pass_, now_, ignores_parameters_},
                           parameters_changed_);
    parameters_changed_ = false;
    now_ += static_cast<int64_t>(kBlockTime * kSampleRate);
    if (is_playing_) time_ += kBlockTime;
    knobs_->EndBlock(time_, now_);
    return changed;
  }

  // Runs one block while another thread holds the memory.
  bool RunBusyBlock() {
    std::promise<void> holds;
    std::promise<void> release;
    const auto other = std::async(std::launch::async, [&] {
      const std::lock_guard<std::mutex> lock(knobs_->song_.mutex());
      holds.set_value();
      release.get_future().wait();
    });
    holds.get_future().wait();
    const bool changed = RunBlock();
    release.set_value();
    return changed;
  }

  void Play(double time, bool is_recording) {
    time_ = time;
    is_playing_ = true;
    is_recording_ = is_recording;
    pass_++;
  }

  void Stop() { is_playing_ = is_recording_ = false; }

  // Lets any echo pass.
  void Wait() {
    const bool was_playing = is_playing_;
    is_playing_ = false;
    for (int i = 0; i < 5; i++) RunBlock();
    is_playing_ = was_playing;
  }

  // Records from 0 to 4 s, and turns a parameter at 1 s.
  void RecordTurn(int parameter, float value) {
    Play(0, true);
    RunBlock();
    RunBlock();
    TurnInWindow(parameter, value);
    for (int i = 0; i < 6; i++) RunBlock();
    Stop();
    Wait();
  }

  float SettingAt(double time, int parameter) {
    time_ = time;
    Stop();
    RunBlock();
    return knobs_->Setting(parameter);
  }

  std::atomic<float> parameters_[kNumParameters];
  // Too large for the stack.
  std::unique_ptr<UiBridge> bridge_ = std::make_unique<UiBridge>();
  std::unique_ptr<KnobRecorder> knobs_;
  bool parameters_changed_ = false;
  double time_ = 0;
  bool is_playing_ = false;
  bool is_recording_ = false;
  bool is_offline_ = false;
  bool ignores_parameters_ = false;
  uint32_t pass_ = 0;
  int64_t now_ = 0;
};

TEST_F(KnobRecorderTest, WithoutARecordingSettingsAreTheParameters) {
  SetByHost(kWidth, 30);
  EXPECT_FALSE(RunBlock());
  Play(0, false);
  RunBlock();
  SetByHost(kDrift, 20);
  RunBlock();
  EXPECT_FALSE(knobs_->FollowsSong());
  EXPECT_EQ(knobs_->Setting(kWidth), 30);
  EXPECT_EQ(knobs_->Setting(kDrift), 20);
  EXPECT_TRUE(knobs_->Save().empty());
}

TEST_F(KnobRecorderTest, PlaysBackWhatWasTurnedInTheWindow) {
  RecordTurn(kWidth, 30);
  EXPECT_EQ(SettingAt(0.75, kWidth), 70);
  EXPECT_EQ(SettingAt(1.25, kWidth), 30);
}

TEST_F(KnobRecorderTest, PlaysBackWhatTheHostTurned) {
  Play(0, true);
  RunBlock();
  RunBlock();
  SetByHost(kWidth, 30);
  RunBlock();
  RunBlock();
  EXPECT_EQ(SettingAt(0.75, kWidth), 70);
  EXPECT_EQ(SettingAt(1.25, kWidth), 30);
}

TEST_F(KnobRecorderTest, CommandsStayWithTheHost) {
  RecordTurn(kWidth, 30);
  SetByHost(kTranspose, 5);
  EXPECT_EQ(SettingAt(1.25, kTranspose), 5);
}

TEST_F(KnobRecorderTest, TellsWhenASettingChangesWithinTheSong) {
  RecordTurn(kWidth, 30);
  Play(0.5, false);
  knobs_->BeginBlock({0.5, true, false, false, pass_, now_, false}, false);
  EXPECT_TRUE(knobs_->FollowsSong());
  EXPECT_EQ(knobs_->next_change(), 1);
  EXPECT_EQ(knobs_->Setting(kWidth), 70);
  knobs_->MoveTo(1);
  EXPECT_EQ(knobs_->Setting(kWidth), 30);
  EXPECT_GT(knobs_->next_change(), 1);
  knobs_->EndBlock(1.5, now_);
  EXPECT_FALSE(knobs_->FollowsSong());
}

TEST_F(KnobRecorderTest, SaysWhetherASettingMayHaveChanged) {
  RecordTurn(kWidth, 30);
  EXPECT_FALSE(RunBlock());
  time_ = 1.25;
  EXPECT_TRUE(RunBlock());
  TurnInWindow(kWidth, 40);
  EXPECT_TRUE(RunBlock());
  EXPECT_FALSE(RunBlock());
}

TEST_F(KnobRecorderTest, AutomationTakesASettingUntilItIsTurned) {
  RecordTurn(kWidth, 30);
  Play(2, false);
  RunBlock();
  SetByHost(kWidth, 55);
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kWidth), 55);
  EXPECT_EQ(SettingAt(0.5, kWidth), 55);
  TurnInWindow(kWidth, 60);
  RunBlock();
  SetByHost(kDrift, 1);
  EXPECT_EQ(SettingAt(0.5, kWidth), 60);
}

TEST_F(KnobRecorderTest, AnEchoOfTheWindowIsNoAutomation) {
  RecordTurn(kDrift, 10);
  Play(2, false);
  TurnInWindow(kWidth, 40);
  RunBlock();
  RunBlock();
  SetByHost(kWidth, 40.001f);  // rounded by the host
  RunBlock();
  parameters_[kWidth] = 90;  // is not looked at
  EXPECT_EQ(knobs_->Setting(kWidth), 40);
}

TEST_F(KnobRecorderTest, RightAfterATurnAnyValueIsAnEcho) {
  RecordTurn(kDrift, 10);
  Play(2, false);
  RunBlock();
  TurnInWindow(kWidth, 40);
  SetByHost(kWidth, 45);
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kWidth), 40);
}

TEST_F(KnobRecorderTest, AnEchoComesWithinTwoSeconds) {
  RecordTurn(kDrift, 10);
  Play(2, false);
  TurnInWindow(kWidth, 40);
  for (int i = 0; i < 4; i++) RunBlock();
  SetByHost(kWidth, 40);
  RunBlock();
  parameters_[kWidth] = 90;
  EXPECT_EQ(SettingAt(3, kWidth), 90);  // so automation has taken it
}

TEST_F(KnobRecorderTest, AnotherValueSoonAfterATurnIsNoEcho) {
  RecordTurn(kDrift, 10);
  Play(2, false);
  TurnInWindow(kWidth, 40);
  RunBlock();
  SetByHost(kWidth, 45);
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kWidth), 45);
}

TEST_F(KnobRecorderTest, AutomationBeforeAnyRecordingTakesNoSetting) {
  Play(0, false);
  RunBlock();
  SetByHost(kWidth, 40);
  RunBlock();
  RecordTurn(kDrift, 10);
  parameters_[kWidth] = 90;  // is not looked at
  EXPECT_EQ(SettingAt(1, kWidth), 40);
}

TEST_F(KnobRecorderTest, WhatAutomationHasTakenStaysWithTheHostWhenItStops) {
  RecordTurn(kWidth, 30);
  Play(2, false);
  RunBlock();
  SetByHost(kWidth, 55);
  RunBlock();
  Stop();
  SetByHost(kWidth, 80);
  RunBlock();
  parameters_[kWidth] = 90;
  EXPECT_EQ(SettingAt(1, kWidth), 90);
}

TEST_F(KnobRecorderTest, RoundingByTheHostIsNoTurn) {
  RecordTurn(kDrift, 10);
  Play(2, false);
  RunBlock();
  SetByHost(kWidth, 70.0005f);
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kWidth), 70);
}

TEST_F(KnobRecorderTest, ATurnWhileTheSongStandsWaitsUntilItPlays) {
  RecordTurn(kWidth, 30);
  SettingAt(2, kWidth);
  TurnInWindow(kWidth, 50);
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kWidth), 50);
  EXPECT_EQ(SettingAt(0.5, kWidth), 50);  // wherever it stands
  Play(2, false);
  RunBlock();
  EXPECT_EQ(SettingAt(2.5, kWidth), 50);
  EXPECT_EQ(SettingAt(0.5, kWidth), 70);
}

TEST_F(KnobRecorderTest, AnExportTakesATurnThatWaitedToWhereTheSongStood) {
  RecordTurn(kWidth, 30);
  SettingAt(2, kWidth);
  TurnInWindow(kWidth, 50);
  RunBlock();
  is_offline_ = true;
  Play(0, false);
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kWidth), 70);
  time_ = 2.5;
  pass_++;
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kWidth), 50);
}

TEST_F(KnobRecorderTest, WhatTheWindowSaidLastCountsWhenARecordingBegins) {
  TurnInWindow(kWidth, 30);  // the host does not know it yet
  Play(0, true);
  RunBlock();
  RunBlock();
  EXPECT_EQ(SettingAt(0.25, kWidth), 30);
}

TEST_F(KnobRecorderTest, APassThatIsOverHoldsWhatWasRecordedUpToItsEnd) {
  RecordTurn(kWidth, 30);
  Play(0, true);
  TurnInWindow(kWidth, 40);
  RunBlock();
  Play(3, true);  // a jump from 0.5
  RunBlock();
  EXPECT_EQ(SettingAt(0.25, kWidth), 40);
  EXPECT_EQ(SettingAt(0.75, kWidth), 70);
}

TEST_F(KnobRecorderTest, APunchBeginsAndEndsARecording) {
  Play(0, false);
  RunBlock();
  RunBlock();
  EXPECT_FALSE(knobs_->FollowsSong());
  is_recording_ = true;
  RunBlock();
  is_recording_ = false;
  RunBlock();
  EXPECT_NE(knobs_->Save().size(), 0u);
  EXPECT_TRUE(bridge_->snapshot.is_song_active);
}

TEST_F(KnobRecorderTest, APresetTurnsAllSettings) {
  RecordTurn(kWidth, 30);
  SettingAt(2, kWidth);
  SetByHost(kWidth, 80);
  SetByHost(kDrift, 8);
  knobs_->AnnouncePreset();
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kWidth), 80);
  EXPECT_EQ(knobs_->Setting(kDrift), 8);
  EXPECT_EQ(knobs_->Setting(kSlide), 250);
}

TEST_F(KnobRecorderTest, IgnoresParametersThatComeWithAProject) {
  RecordTurn(kWidth, 30);
  SettingAt(2, kWidth);
  ignores_parameters_ = true;
  SetByHost(kWidth, 80);
  knobs_->AnnouncePreset();
  RunBlock();
  ignores_parameters_ = false;
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kWidth), 30);
}

TEST_F(KnobRecorderTest, ForgettingTheSongKeepsWhatTheWindowSaid) {
  RecordTurn(kWidth, 30);
  for (int k = 0; k < kNumParameters; k++) {
    TurnInWindow(k, k == kWidth ? 45 : kParameters[k].default_value);
  }
  bridge_->forget_song = true;
  EXPECT_TRUE(knobs_->Save().empty());
  EXPECT_TRUE(RunBlock());
  EXPECT_FALSE(bridge_->forget_song);
  EXPECT_FALSE(bridge_->snapshot.is_song_active);
  EXPECT_EQ(knobs_->Setting(kWidth), 45);
  EXPECT_EQ(parameters_[kWidth], 45);
  EXPECT_TRUE(knobs_->Save().empty());
}

TEST_F(KnobRecorderTest, LoadsWhatItSaved) {
  RecordTurn(kWidth, 30);
  const std::vector<uint8_t> saved = knobs_->Save();
  RecordTurn(kWidth, 90);
  SettingAt(2, kWidth);
  TurnInWindow(kWidth, 10);
  RunBlock();
  bridge_->forget_song = true;
  knobs_->Load(saved);
  EXPECT_EQ(knobs_->Save(), saved);
  EXPECT_TRUE(RunBlock());
  EXPECT_EQ(knobs_->Setting(kWidth), 30);
  EXPECT_EQ(knobs_->Save(), saved);
  knobs_->Load({});
  RunBlock();
  EXPECT_NE(knobs_->Setting(kWidth), 30);
  EXPECT_TRUE(knobs_->Save().empty());
}

TEST_F(KnobRecorderTest, SavesTurnsThatWait) {
  RecordTurn(kWidth, 30);
  SettingAt(2, kWidth);
  TurnInWindow(kWidth, 50);
  const std::vector<uint8_t> before_a_block = knobs_->Save();
  RunBlock();
  EXPECT_EQ(knobs_->Save(), before_a_block);
  knobs_->Load(before_a_block);
  RunBlock();
  EXPECT_EQ(SettingAt(0.5, kWidth), 70);
  EXPECT_EQ(SettingAt(2.5, kWidth), 50);
}

TEST_F(KnobRecorderTest, SavesARecordingUnderWay) {
  Play(0, true);
  RunBlock();
  TurnInWindow(kWidth, 30);
  RunBlock();
  const std::vector<uint8_t> saved = knobs_->Save();
  knobs_->Load(saved);
  EXPECT_EQ(SettingAt(0.25, kWidth), 70);
  EXPECT_EQ(SettingAt(0.75, kWidth), 30);
}

TEST_F(KnobRecorderTest, TheLastQuarterOfTheMemoryIsForTheWindow) {
  Play(0, true);
  RunBlock();
  for (int i = 0; i < 30; i++) {
    SetByHost(kWidth, static_cast<float>(i));
    RunBlock();
  }
  SetByHost(kWidth, 99);
  RunBlock();
  EXPECT_EQ(SettingAt(1, kWidth), 99);  // left to the host
  Play(20, true);
  TurnInWindow(kDrift, 10);
  RunBlock();
  EXPECT_EQ(SettingAt(20.25, kDrift), 10);
}

TEST_F(KnobRecorderTest, TellsTheWindow) {
  RecordTurn(kWidth, 30);
  SettingAt(2, kWidth);
  TurnInWindow(kDrift, 10);
  RunBlock();
  const UiSnapshot& snapshot = bridge_->snapshot;
  EXPECT_TRUE(snapshot.is_song_active);
  EXPECT_FALSE(snapshot.is_song_full);
  EXPECT_EQ(snapshot.num_moves, 1);
  EXPECT_TRUE(snapshot.settings[kWidth].has_changes);
  EXPECT_FALSE(snapshot.settings[kDrift].has_changes);
  EXPECT_EQ(snapshot.settings[kWidth].value, 30);
  EXPECT_EQ(snapshot.settings[kDrift].value, 10);
  EXPECT_EQ(snapshot.settings[kDrift].last_turn, 1u);
}

TEST_F(KnobRecorderTest, NothingIsLostWhileASaveHoldsTheMemory) {
  RecordTurn(kWidth, 30);
  SettingAt(2, kWidth);
  TurnInWindow(kWidth, 50);
  SetByHost(kDrift, 10);
  EXPECT_FALSE(RunBusyBlock());
  EXPECT_FALSE(knobs_->FollowsSong());
  EXPECT_EQ(knobs_->Setting(kWidth), 30);
  EXPECT_TRUE(RunBlock());
  EXPECT_EQ(knobs_->Setting(kWidth), 50);
  EXPECT_EQ(knobs_->Setting(kDrift), 10);
}

TEST_F(KnobRecorderTest, ARecordingCountsTheBlocksThatASaveHeld) {
  RecordTurn(kWidth, 30);
  Play(0, true);
  TurnInWindow(kWidth, 40);
  RunBlock();
  RunBusyBlock();
  Play(3, false);  // a jump from 1
  RunBlock();
  EXPECT_EQ(SettingAt(0.75, kWidth), 40);
}

TEST_F(KnobRecorderTest, TheEndOfARecordingMayChangeSettings) {
  Play(0, true);
  RunBlock();
  TurnInWindow(kWidth, 30);
  RunBlock();
  Stop();
  time_ -= kBlockTime;  // where the last block began
  EXPECT_TRUE(RunBlock());
}

TEST_F(KnobRecorderTest, SettingsThatAnOlderProjectDoesNotKnowAreTheDefaults) {
  RecordTurn(kRoomTone, 90);
  SongMemory older(kWidth + 1);
  older.BeginPass(0, true);
  older.Turn(1, kWidth, 30);
  older.EndPass(2);
  knobs_->Load(WriteSongMemory(older));
  RunBlock();
  EXPECT_EQ(SettingAt(1.5, kWidth), 30);
  EXPECT_EQ(knobs_->Setting(kRoomTone), 50);
}

TEST_F(KnobRecorderTest, SavesNoCommands) {
  RecordTurn(kWidth, 30);
  const std::vector<uint8_t> saved = knobs_->Save();
  TurnInWindow(kTranspose, 5);
  EXPECT_EQ(knobs_->Save(), saved);
}

TEST_F(KnobRecorderTest, ATurnThatWaitsIsSavedAsTakenBackFromTheHost) {
  RecordTurn(kWidth, 30);
  Play(2, false);
  RunBlock();
  SetByHost(kWidth, 55);
  RunBlock();
  SettingAt(2, kWidth);
  TurnInWindow(kWidth, 60);
  knobs_->Load(knobs_->Save());
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kWidth), 60);
}

TEST_F(KnobRecorderTest, ForgettingTheSongIsNoTurnOfTheHost) {
  RecordTurn(kWidth, 30);
  const std::vector<uint8_t> saved = knobs_->Save();
  for (int k = 0; k < kNumParameters; k++) {
    TurnInWindow(k, k == kWidth ? 45 : kParameters[k].default_value);
  }
  bridge_->forget_song = true;
  RunBlock();
  Wait();
  knobs_->Load(saved);
  Play(2, false);
  SetByHost(kDrift, 10);
  RunBlock();
  EXPECT_EQ(knobs_->Setting(kDrift), 10);
  EXPECT_EQ(knobs_->Setting(kWidth), 30);
}

}  // namespace multivoicer
