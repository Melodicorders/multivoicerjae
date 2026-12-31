// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/pad_snapshot.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>

#include "engine/voice.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/pan_shape.h"

namespace multivoicer {
namespace {

class PadSnapshotTest : public testing::Test {
 protected:
  // Makes a vowel of slow waves, with four periods.
  void MakeVowel(int num_samples) {
    vowel_->num_samples = num_samples;
    for (int i = 0; i < num_samples; i++) {
      vowel_->samples[i] = 0.5f * std::sin(0.01f * i);
    }
    vowel_->num_periods = 4;
    for (int i = 0; i < 4; i++) {
      vowel_->place[i] = 200.5f + 200 * i;
      vowel_->length[i] = 200 + i;
      vowel_->gain[i] = 1 + 0.1f * i;
      vowel_->pitch_offset[i] = 0.01f * i;
    }
  }

  // Stores the vowel at one sample rate and restores it at another.
  void Pass(float from, float to) {
    StoreVowel(*vowel_, from, *snapshot_);
    RestoreVowel(*snapshot_, to, *restored_);
  }

  const std::unique_ptr<Vowel> vowel_ = std::make_unique<Vowel>();
  const std::unique_ptr<Vowel> restored_ = std::make_unique<Vowel>();
  const std::unique_ptr<PadSnapshot> snapshot_ =
      std::make_unique<PadSnapshot>();
};

TEST_F(PadSnapshotTest, KeepsAVowelAtItsRate) {
  for (float rate : {44100.f, 48000.f}) {
    SCOPED_TRACE(rate);
    MakeVowel(2000);
    Pass(rate, rate);
    EXPECT_EQ(snapshot_->sample_rate, rate);
    ASSERT_EQ(restored_->num_samples, 2000);
    for (int i = 0; i < 2000; i++) {
      ASSERT_NEAR(restored_->samples[i], vowel_->samples[i], 1e-5) << i;
    }
    ASSERT_EQ(restored_->num_periods, 4);
    for (int i = 0; i < 4; i++) {
      EXPECT_EQ(restored_->place[i], vowel_->place[i]);
      EXPECT_EQ(restored_->length[i], vowel_->length[i]);
      EXPECT_EQ(restored_->gain[i], vowel_->gain[i]);
      EXPECT_EQ(restored_->pitch_offset[i], vowel_->pitch_offset[i]);
    }
  }
}

TEST_F(PadSnapshotTest, StoresHighRatesAtAPartOfThem) {
  MakeVowel(4000);
  Pass(96000, 96000);
  EXPECT_EQ(snapshot_->sample_rate, 48000);
  EXPECT_EQ(snapshot_->num_samples, 2000);
  EXPECT_EQ(snapshot_->place[1], vowel_->place[1] / 2);
  EXPECT_EQ(snapshot_->length[1], vowel_->length[1] / 2);
  // A stored sample is the mean of two, so it stands half a sample later.
  for (int i = 2; i < 3998; i++) {
    ASSERT_NEAR(restored_->samples[i], 0.5 * std::sin(0.01 * (i + 0.5)), 1e-4);
  }
  EXPECT_EQ(restored_->place[1], vowel_->place[1]);
}

TEST_F(PadSnapshotTest, StoresALongVowelAtALowerRate) {
  MakeVowel(Vowel::kMaxSamples);
  Pass(48000, 48000);
  EXPECT_EQ(snapshot_->sample_rate, 16000);
  EXPECT_LE(snapshot_->num_samples, PadSnapshot::kMaxSamples);
  EXPECT_NEAR(restored_->num_samples, Vowel::kMaxSamples, 3);
}

TEST_F(PadSnapshotTest, RestoresAtAnotherRate) {
  MakeVowel(2000);
  Pass(48000, 72000);
  ASSERT_EQ(restored_->num_samples, 3000);
  for (int i = 0; i < 2997; i++) {
    ASSERT_NEAR(restored_->samples[i], 0.5 * std::sin(0.01 * i / 1.5), 1e-4);
  }
  EXPECT_EQ(restored_->place[1], 1.5f * vowel_->place[1]);
  EXPECT_EQ(restored_->length[1], 1.5f * vowel_->length[1]);
}

TEST_F(PadSnapshotTest, RestoresNoMoreThanFits) {
  MakeVowel(40000);
  vowel_->place[3] = 39000;
  Pass(48000, 192000);
  EXPECT_EQ(restored_->num_samples, Vowel::kMaxSamples);
  EXPECT_EQ(restored_->place[3], Vowel::kMaxSamples - 1);
}

TEST_F(PadSnapshotTest, UsesTheWholeRangeForAQuietVowel) {
  MakeVowel(2000);
  for (int i = 0; i < 2000; i++) vowel_->samples[i] *= 0.001f;
  StoreVowel(*vowel_, 48000, *snapshot_);
  EXPECT_EQ(*std::max_element(snapshot_->samples, snapshot_->samples + 2000),
            32767);

  std::fill_n(vowel_->samples, 2000, 0.f);
  StoreVowel(*vowel_, 48000, *snapshot_);
  EXPECT_EQ(snapshot_->samples[0], 0);
}

TEST_F(PadSnapshotTest, StoresTheHeldVoices) {
  VoiceGroupSource source;
  const auto group = std::make_unique<VoiceGroup>(true, &source);
  group->Prepare(48000, PanShape());
  for (int key : {60, 64, 67}) group->StartNote(key, key, 0.8f, {1}, 0);
  for (Voice& voice : *group) {
    if (voice.is_on && voice.key == 64) voice.is_held = false;
    if (voice.is_on && voice.key == 67) {
      voice.is_auto = true;
      voice.auto_pan = -0.5f;
      voice.just_target = 2;
      voice.is_just = true;
    }
  }
  StoreNotes(*group, *snapshot_);
  // Again, in place of the first.
  StoreNotes(*group, *snapshot_);
  ASSERT_EQ(snapshot_->num_notes, 2);
  EXPECT_EQ(snapshot_->notes[0].key, 60);
  EXPECT_EQ(snapshot_->notes[0].target, 60);
  EXPECT_EQ(snapshot_->notes[0].level, 0.8f);
  EXPECT_FALSE(snapshot_->notes[0].is_auto);
  EXPECT_EQ(snapshot_->notes[1].key, 67);
  EXPECT_TRUE(snapshot_->notes[1].is_auto);
  EXPECT_TRUE(snapshot_->notes[1].is_just);
  EXPECT_EQ(snapshot_->notes[1].auto_pan, -0.5f);
  EXPECT_EQ(snapshot_->notes[1].just_target, 2);
}

}  // namespace
}  // namespace multivoicer
