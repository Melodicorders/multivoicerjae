// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/engine.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <new>
#include <vector>

#include "engine/audio_history.h"
#include "engine/caught_pad.h"
#include "engine/engine_settings.h"
#include "engine/pad_snapshot.h"
#include "engine/pitch_detector.h"
#include "engine/voice.h"
#include "music/pan_shape.h"
#include "tests/support/signal.h"

namespace multivoicer {
namespace {

using Part = Engine::Part;

constexpr float kRate = 48000;

// Returns the pitch heard at the end of a sound.
float PitchOf(const std::vector<float>& sound) {
  const auto history = std::make_unique<AudioHistory>();
  history->Prepare(kRate);
  PitchDetector detector;
  detector.Prepare(kRate, history->coarse_step());
  for (float sample : sound) {
    history->Write(sample);
    detector.Update(*history);
  }
  return 69 + 12 * std::log2(kRate / detector.period() / 440);
}

float Peak(const std::vector<float>& sound) {
  float peak = 0;
  for (float sample : sound) peak = std::max(peak, std::fabs(sample));
  return peak;
}

// Only the singer is heard at first, at 200 Hz.
class EngineTest : public testing::Test {
 protected:
  static EngineSettings PlainSettings() {
    EngineSettings settings;
    settings.chord.drift_cents = 0;
    settings.chord.slide_ms = 0;
    return settings;
  }

  // Returns the left side. The settings hold from here on.
  std::vector<float> Play(Engine& engine, double seconds, bool sings = true,
                          int block_size = 256) {
    engine.Set(settings_);
    const auto count = static_cast<int>(std::lround(seconds * kRate));
    std::vector<float> input(count);
    for (int i = 0; i < count; i++) {
      input[i] = sings ? voice_[(engine.now() + i) % 48000] : 0;
    }
    std::vector<float> left(count);
    std::vector<float> right(count);
    for (int i = 0; i < count; i += block_size) {
      engine.Process(&input[i], &left[i], &right[i],
                     std::min(block_size, count - i));
    }
    return left;
  }
  std::vector<float> Play(double seconds, bool sings = true) {
    return Play(*engine_, seconds, sings);
  }

  void MuteSinger() { settings_.singer.gain = 0; }

  int NumHeld() const {
    return static_cast<int>(std::count_if(
        engine_->chord().begin(), engine_->chord().end(),
        [](const Voice& voice) { return voice.is_on && voice.is_held; }));
  }

  const std::vector<float> voice_ =
      testing_support::Voice(200, kRate, static_cast<int>(kRate));
  EngineSettings settings_ = PlainSettings();
  const std::unique_ptr<Engine> engine_ = std::make_unique<Engine>(kRate);
};

TEST_F(EngineTest, PassesTheSingerOn) {
  Play(0.5);
  const auto start = static_cast<int>(engine_->now() % 48000);
  const std::vector<float> sound = Play(0.1);
  for (int i = 0; i < 4800; i += 100) {
    ASSERT_NEAR(sound[i], 0.75 * voice_[(start + i) % 48000], 2e-3);
  }
  settings_.singer.gain = 0.5f;
  Play(0.5);
  EXPECT_NEAR(Peak(Play(0.1)) / Peak(sound), 0.5, 0.01);
}

TEST_F(EngineTest, CorrectsTheSinger) {
  // 200 Hz is 55.35.
  settings_.singer.is_corrected = true;
  settings_.scale_mask = 1 << 9;  // A
  Play(1);
  EXPECT_NEAR(PitchOf(Play(0.5)), 57, 0.05);

  engine_->NoteOn(65, 1);
  settings_.chord.gain = 0;
  settings_.singer.follows_keys = true;
  Play(1);
  EXPECT_NEAR(PitchOf(Play(0.5)), 53, 0.05);
}

TEST_F(EngineTest, StartsAtTheReference) {
  settings_.reference_hz = 466.16f;
  Play(0.001);
  EXPECT_NEAR(engine_->reference(), 1, 1e-3);
}

TEST_F(EngineTest, SingsTheKeysWithBendAndReference) {
  MuteSinger();
  Play(0.3);
  engine_->NoteOn(60, 1);
  Play(0.3);
  EXPECT_NEAR(PitchOf(Play(0.5)), 60, 0.05);
  engine_->SetBend(2);
  settings_.reference_hz = 466.16f;
  Play(0.5);
  EXPECT_NEAR(PitchOf(Play(0.5)), 63, 0.05);
  EXPECT_NEAR(engine_->bend(), 2, 1e-3);
  EXPECT_NEAR(engine_->reference(), 1, 1e-3);
  engine_->NoteOff(60);
  Play(1);
  EXPECT_LT(Peak(Play(0.1)), 1e-3);
}

TEST_F(EngineTest, SingsAtAnInterval) {
  MuteSinger();
  settings_.autos.voices[0].is_listed = true;
  settings_.autos.voices[0].semitones = 7;
  Play(0.5);
  EXPECT_NEAR(PitchOf(Play(0.5)), 62.35, 0.1);
  settings_.autos.is_on = false;
  Play(1);
  EXPECT_LT(Peak(Play(0.1)), 1e-3);
}

TEST_F(EngineTest, IgnoresWhatIsNoKey) {
  for (int key : {-1, 128}) {
    engine_->NoteOn(key, 1);
    engine_->NoteOff(key);
  }
  EXPECT_EQ(NumHeld(), 0);
}

TEST_F(EngineTest, AfterAJumpARepeatedKeyIsNotCountedTwice) {
  Play(0.1);
  engine_->NoteOn(60, 1);
  engine_->Jump();
  engine_->NoteOn(60, 1);
  engine_->NoteOff(60);
  EXPECT_EQ(NumHeld(), 0);

  // What was counted twice before is forgotten.
  Play(0.01);
  engine_->NoteOn(60, 1);
  engine_->NoteOn(60, 1);
  engine_->Jump();
  engine_->NoteOff(60);
  EXPECT_EQ(NumHeld(), 0);

  engine_->Jump();
  Play(0.01);
  engine_->NoteOn(60, 1);
  engine_->NoteOn(60, 1);
  engine_->NoteOff(60);
  EXPECT_EQ(NumHeld(), 1);
}

TEST_F(EngineTest, ChangesTheCopiesOfHeldNotes) {
  Play(0.1);
  engine_->NoteOn(60, 1);
  engine_->NoteOn(64, 1);
  EXPECT_EQ(NumHeld(), 2);
  settings_.chord.copies = 2;
  Play(0.01);
  EXPECT_EQ(NumHeld(), 4);
  settings_.chord.copies = 1;
  settings_.chord.pan.mode = PanMode::kChoir;
  Play(0.01);
  EXPECT_EQ(NumHeld(), 6);
}

TEST_F(EngineTest, TunesTriadsWhenAsked) {
  settings_.singer.is_corrected = true;
  engine_->SetJustIntonation(true);
  Play(0.3);
  for (int key : {60, 64, 67}) engine_->NoteOn(key, 1);
  Play(0.5);
  EXPECT_EQ(engine_->singer_triad().root, 0);
  const auto third_cents = [this] {
    for (const Voice& voice : engine_->chord()) {
      if (voice.is_on && voice.is_held && voice.key == 64) {
        return voice.just_cents;
      }
    }
    return 99.f;
  };
  EXPECT_NEAR(third_cents(), -13.7, 0.5);
  engine_->SetJustIntonation(false);
  Play(1);
  EXPECT_EQ(engine_->singer_triad().root, -1);
  EXPECT_NEAR(third_cents(), 0, 0.5);
}

TEST_F(EngineTest, APadKeepsItsTuningAndTunesTheSinger) {
  engine_->SetJustIntonation(true);
  Play(1);
  for (int key : {60, 64, 67}) engine_->NoteOn(key, 1);
  Play(0.5);
  engine_->SetSustain(true);
  Play(0.5);
  for (int key : {60, 64, 67}) engine_->NoteOff(key);
  Play(1);
  EXPECT_EQ(engine_->singer_triad().root, 0);

  engine_->SetJustIntonation(false);
  Play(1);
  for (const Voice& voice : engine_->pad().layer().group()) {
    if (voice.is_on && voice.is_held && voice.key == 64) {
      EXPECT_NEAR(voice.just_cents, -13.7, 0.5);
    }
  }
}

TEST_F(EngineTest, ARestartEndsACatch) {
  Play(1);
  engine_->NoteOn(60, 1);
  engine_->SetSustain(true);
  EXPECT_EQ(engine_->pad().state(), PadState::kCatching);
  engine_->Restart();
  EXPECT_EQ(engine_->pad().state(), PadState::kRinging);
}

TEST_F(EngineTest, SoundsTheSameWithAnyBlockSize) {
  // The pad waits, and catches a new sound in the middle of a block.
  std::vector<float> sounds[2];
  for (int i = 0; i < 2; i++) {
    settings_ = PlainSettings();
    engine_->Reset();
    engine_->NoteOn(60, 1);
    engine_->Set(settings_);
    engine_->SetSustain(true);
    settings_.chord.gain = 0.3f;
    sounds[i] = Play(*engine_, 1, true, i == 0 ? 48000 : 64);
    EXPECT_EQ(engine_->pad().state(), PadState::kRinging);
  }
  EXPECT_EQ(sounds[0], sounds[1]);
}

TEST_F(EngineTest, ThePadRingsOnThroughAllNotesOffAndRestart) {
  MuteSinger();
  Play(1);
  engine_->NoteOn(60, 1);
  Play(0.1);
  engine_->SetSustain(true);
  Play(0.5);
  engine_->AllNotesOff();
  EXPECT_EQ(NumHeld(), 0);
  Play(1, false);
  EXPECT_NEAR(PitchOf(Play(0.5, false)), 60, 0.1);
  engine_->Restart();
  EXPECT_NEAR(PitchOf(Play(0.5, false)), 60, 0.1);
  engine_->SetSustain(false);
  Play(3, false);
  EXPECT_LT(Peak(Play(0.1, false)), 1e-3);
}

TEST_F(EngineTest, ThePadIsRelativeToWhatItCaught) {
  MuteSinger();
  Play(1);
  engine_->NoteOn(60, 1);
  engine_->SetBend(1);
  Play(0.5);
  engine_->SetSustain(true);
  engine_->NoteOff(60);
  Play(1);
  engine_->SetBend(0);
  Play(0.5);
  EXPECT_NEAR(PitchOf(Play(0.5)), 61, 0.1);
  const float loud = Peak(Play(0.5));
  settings_.pad.gain = 0.5f;
  Play(0.5);
  EXPECT_NEAR(Peak(Play(0.5)) / loud, 0.5, 0.1);

  engine_->NoteOn(60, 1);
  settings_.chord.gain = 0;
  engine_->SetPadFollowsKeys(true);
  Play(1.5);
  EXPECT_NEAR(PitchOf(Play(0.5)), 60, 0.1);
}

TEST_F(EngineTest, StoresAPadAndKnowsItsKeys) {
  const auto snapshot = std::make_unique<PadSnapshot>();
  Play(1);
  engine_->NoteOn(60, 1);
  engine_->NoteOn(64, 1);
  engine_->SetSustain(true);
  Play(0.5);
  ASSERT_TRUE(engine_->SavePad(*snapshot));
  EXPECT_TRUE(engine_->HoldsKeysOf(*snapshot));
  snapshot->notes[2] = snapshot->notes[0];
  snapshot->notes[2].key = 90;
  snapshot->notes[2].is_auto = true;
  snapshot->num_notes = 3;
  EXPECT_TRUE(engine_->HoldsKeysOf(*snapshot));
  engine_->NoteOff(64);
  EXPECT_FALSE(engine_->HoldsKeysOf(*snapshot));
  engine_->NoteOn(64, 1);
  engine_->NoteOn(67, 1);
  EXPECT_FALSE(engine_->HoldsKeysOf(*snapshot));

  engine_->Reset();
  engine_->LoadPad(*snapshot, false);
  EXPECT_TRUE(engine_->pad().HasVoices());
}

TEST_F(EngineTest, SendsEachPartToTheRoom) {
  EXPECT_EQ(engine_->FindTailSamples(), 0);
  float* const sends[] = {&settings_.singer.room_send,
                          &settings_.chord.room_send,
                          &settings_.autos.room_send, &settings_.pad.room_send};
  for (float* send : sends) {
    SCOPED_TRACE(send - sends[0]);
    settings_ = PlainSettings();
    settings_.autos.voices[0].is_listed = true;
    *send = 1;
    engine_->Reset();
    engine_->Set(settings_);
    EXPECT_GT(engine_->FindTailSamples(), 0);
    Play(1);
    engine_->NoteOn(60, 1);
    engine_->SetSustain(true);
    Play(0.5);
    EXPECT_GT(engine_->FindTailSamples(), kRate);
    // What is still heard when all parts have faded is the room.
    engine_->SetSustain(false);
    engine_->AllNotesOff();
    settings_.pad.release_ms = 100;
    Play(0.7, false);
    EXPECT_GT(Peak(Play(0.1, false)), 1e-4);
  }
  settings_ = PlainSettings();
  engine_->Reset();
  Play(1);
  Play(0.7, false);
  EXPECT_LT(Peak(Play(0.1, false)), 1e-4);
}

TEST_F(EngineTest, ACaughtPadBringsItsSendsAlong) {
  const auto snapshot = std::make_unique<PadSnapshot>();
  Play(1);
  engine_->NoteOn(84, 1);
  engine_->SetSustain(true);
  Play(0.5);
  ASSERT_TRUE(engine_->SavePad(*snapshot));

  // Returns what the room rings with after the pad.
  const auto play_room = [&] {
    engine_->Reset();
    engine_->Set(settings_);
    engine_->LoadPad(*snapshot, false);
    Play(1, false);
    engine_->SetSustain(false);
    Play(0.7, false);
    return Peak(Play(0.1, false));
  };
  settings_.pad.release_ms = 100;
  EXPECT_LT(play_room(), 1e-4);
  snapshot->sound.room_send = 1;
  const float loud = play_room();
  EXPECT_GT(loud, 1e-3);

  // It goes through the pad's effects and fader.
  settings_.pad.effects.low_pass_hz = 200;
  EXPECT_LT(play_room(), 0.2 * loud);
  settings_.pad.effects.low_pass_hz = 20000;
  settings_.pad.gain = 0;
  EXPECT_LT(play_room(), 0.1 * loud);

  // The automatic voices, which old projects caught, have a send of their own.
  settings_.pad.gain = 1;
  snapshot->sound.room_send = 0;
  snapshot->sound.auto_room_send = 1;
  EXPECT_LT(play_room(), 1e-4);
  snapshot->notes[0].is_auto = true;
  EXPECT_GT(play_room(), 1e-3);
}

TEST_F(EngineTest, TheWheelClosesTheFilter) {
  MuteSinger();
  Play(0.5);
  engine_->NoteOn(84, 1);
  Play(0.3);
  const float open = Peak(Play(0.2));
  settings_.chord.wheel = 1;
  Play(0.3);
  EXPECT_LT(Peak(Play(0.2)), 0.2 * open);
}

TEST_F(EngineTest, OnlyTheMicrophoneHasDynamics) {
  MuteSinger();
  Play(0.5);
  engine_->NoteOn(60, 1);
  Play(0.5);
  const float before = Peak(Play(0.2));
  settings_.chord.effects.threshold_db = -40;
  settings_.chord.effects.gate_db = -10;
  Play(0.5);
  EXPECT_NEAR(Peak(Play(0.2)) / before, 1, 0.05);
}

TEST_F(EngineTest, NeverReachesFullScale) {
  settings_.singer.gain = 20;
  Play(0.5);
  const float peak = Peak(Play(0.1));
  EXPECT_GT(peak, 0.9);
  EXPECT_LT(peak, 1);
}

TEST_F(EngineTest, MetersEachPart) {
  settings_.autos.voices[0].is_listed = true;
  Play(1);
  engine_->NoteOn(60, 1);
  engine_->SetSustain(true);
  Play(0.5);
  for (int i = 0; i < Engine::kNumParts; i++) {
    SCOPED_TRACE(i);
    EXPECT_GT(engine_->TakePeak(static_cast<Part>(i)), 0.01);
    EXPECT_EQ(engine_->TakePeak(static_cast<Part>(i)), 0);
  }
  Play(0.1);
  EXPECT_NEAR(engine_->TakePeak(Part::kMicrophone), Peak(voice_), 0.01);
  EXPECT_NEAR(engine_->TakePeak(Part::kSinger), 0.75 * Peak(voice_), 0.01);
}

TEST_F(EngineTest, SoundsTheSameAfterResetAndInAnyMemory) {
  settings_.chord.drift_cents = 10;
  settings_.chord.copies = 3;
  settings_.chord.room_send = 0.5f;
  settings_.reference_hz = 442;
  settings_.singer.is_corrected = true;
  settings_.autos.voices[0].is_listed = true;
  const auto play_all = [this](Engine& engine) {
    engine.Set(settings_);
    std::vector<float> sound = Play(engine, 0.5);
    engine.NoteOn(60, 1);
    engine.SetSustain(true);
    const std::vector<float> rest = Play(engine, 0.5);
    sound.insert(sound.end(), rest.begin(), rest.end());
    return sound;
  };
  const std::vector<float> first = play_all(*engine_);
  engine_->SetBend(1);
  Play(0.1);
  engine_->Reset();
  EXPECT_EQ(play_all(*engine_), first);

  void* const memory = operator new(sizeof(Engine));
  std::memset(memory, 0x3e, sizeof(Engine));
  auto* const engine = new (memory) Engine(kRate);
  EXPECT_EQ(play_all(*engine), first);
  engine->~Engine();
  operator delete(memory);
}

}  // namespace
}  // namespace multivoicer
