// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/voice_group.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <random>
#include <utility>
#include <vector>

#include "engine/voice.h"
#include "music/pan_shape.h"

namespace multivoicer {
namespace {

constexpr int64_t kMs = 48;  // at 48 kHz
constexpr int kChromatic = 0xFFF;
constexpr int kCMajorScale = 0xAB5;
constexpr int kAnySlide = 5;

constexpr PlayingRules kSlides = {250, kAnySlide, kChromatic, false};
constexpr PlayingRules kNoSlides = {0, kAnySlide, kChromatic, false};

class VoiceGroupTest : public testing::Test {
 protected:
  VoiceGroupTest() { group_->Prepare(48000, PanShape()); }

  void Press(int key, const PlayingRules& rules = kSlides, int copies = 1) {
    group_->Press(key, 1, {copies}, rules, now_);
  }

  // Lets time pass. The voices sing at once what they are to sing.
  void Wait(int64_t samples) {
    for (int64_t i = 0; i < samples; i++) {
      now_++;
      bool has_ended = false;
      for (Voice& voice : *group_) {
        if (!voice.is_on) continue;
        if (voice.release_in > 0 && --voice.release_in == 0) {
          voice.is_held = false;
          has_ended = true;
        }
        if (!voice.is_held && voice.released_at == 0) voice.released_at = now_;
        voice.pitch = voice.target;
        voice.envelope = voice.is_held ? 1 : 0.5f;
      }
      group_->Update(has_ended, kSlides, now_);
    }
  }

  // Returns the held voices from low to high.
  std::vector<Voice> Held() const {
    std::vector<Voice> held;
    for (const Voice& voice : *group_) {
      if (voice.is_on && voice.is_held) held.push_back(voice);
    }
    std::sort(held.begin(), held.end(), [](const Voice& a, const Voice& b) {
      return a.key != b.key ? a.key < b.key : a.copy < b.copy;
    });
    return held;
  }

  int NumOn() const {
    return static_cast<int>(
        std::count_if(group_->begin(), group_->end(),
                      [](const Voice& voice) { return voice.is_on; }));
  }

  // Returns the sum of the single voices' places, and the widest.
  std::pair<float, float> Balance() const {
    float sum = 0;
    float widest = 0;
    for (const Voice& voice : Held()) {
      const float width = PanShape().LimitAt(voice.target);
      sum += voice.side * width;
      widest = std::max(widest, width);
    }
    return {std::fabs(sum), widest};
  }

  int64_t now_ = 48000;
  VoiceGroupSource source_;
  std::unique_ptr<VoiceGroup> group_ =
      std::make_unique<VoiceGroup>(false, &source_);
};

TEST_F(VoiceGroupTest, WithoutSlidesAKeyAlwaysStartsAnew) {
  Press(60, kNoSlides);
  Wait(500 * kMs);
  Press(60, kNoSlides);
  EXPECT_EQ(Held().size(), 1u);
  EXPECT_EQ(NumOn(), 2);
  Press(67, kNoSlides);
  EXPECT_EQ(Held()[1].start_pitch, 67);
  group_->Lift(60, kNoSlides, now_);
  EXPECT_EQ(Held().size(), 1u);
}

TEST_F(VoiceGroupTest, WithSlidesAKeyPressedAgainSoundsOn) {
  Press(60);
  Wait(500 * kMs);
  group_->Lift(60, kSlides, now_);
  group_->Press(60, 0.5f, {1}, kSlides, now_);
  EXPECT_EQ(NumOn(), 1);
  EXPECT_EQ(Held()[0].release_in, 0);
  EXPECT_EQ(Held()[0].level, 0.5f);
  EXPECT_FALSE(Held()[0].is_carried);
}

TEST_F(VoiceGroupTest, AReleasedVoiceWaits50MsForANewKey) {
  for (int ms : {49, 51}) {
    group_->Prepare(48000, PanShape());
    Press(60);
    Wait(500 * kMs);
    group_->Lift(60, kSlides, now_);
    Wait(ms * kMs);
    EXPECT_EQ(Held().size(), ms < 50 ? 1u : 0u);
    if (ms > 50) continue;
    Press(64);
    ASSERT_EQ(NumOn(), 1);
    EXPECT_EQ(Held()[0].target, 64);
    EXPECT_EQ(Held()[0].start_pitch, 60);

    // It is ready to go on from there.
    Wait(500 * kMs);
    group_->Lift(64, kSlides, now_);
    Press(67);
    EXPECT_EQ(Held()[0].start_pitch, 64);
  }
}

TEST_F(VoiceGroupTest, AReleasedVoiceAlsoWaitsAtTheVeryStart) {
  now_ = 0;
  Press(60);
  Wait(10 * kMs);
  group_->Lift(60, kSlides, now_);
  EXPECT_EQ(Held().size(), 1u);
}

TEST_F(VoiceGroupTest, TakesUpANoteThatWasLetGoWithin500Ms) {
  for (int ms : {495, 505}) {
    for (bool is_off : {false, true}) {
      SCOPED_TRACE(testing::Message() << ms << " ms, " << is_off);
      group_->Prepare(48000, PanShape());
      Press(60);
      Wait(500 * kMs);
      group_->Lift(60, kSlides, now_);
      Wait(50 * kMs + ms * kMs);  // it waited for 50 ms
      const bool is_late = ms > 500;
      if (is_off) {
        for (Voice& voice : *group_) voice.is_on = false;
      }
      Press(64);
      ASSERT_EQ(Held().size(), 1u);
      EXPECT_EQ(Held()[0].start_pitch, is_late ? 64 : 60);
      if (!is_late) {
        EXPECT_EQ(Held()[0].envelope, is_off ? 0 : 0.5f);
        EXPECT_EQ(Held()[0].released_at, 0);
      }
    }
  }
}

TEST_F(VoiceGroupTest, DoesNotTakeUpANoteWithMissingCopies) {
  Press(60, kSlides, 3);
  Wait(500 * kMs);
  group_->Lift(60, kSlides, now_);
  Wait(100 * kMs);
  group_->begin()[1] = Voice();
  Press(64, kSlides, 3);
  ASSERT_EQ(Held().size(), 3u);
  for (const Voice& voice : Held()) EXPECT_EQ(voice.start_pitch, 64);
}

TEST_F(VoiceGroupTest, TakesUpTheNearestNoteWithAsManyCopies) {
  Press(55);
  Press(62, kSlides, 3);
  Wait(500 * kMs);
  group_->Lift(55, kSlides, now_);
  group_->Lift(62, kSlides, now_);
  Wait(100 * kMs);
  Press(64);
  ASSERT_EQ(Held().size(), 1u);
  EXPECT_EQ(Held()[0].start_pitch, 55);
}

TEST_F(VoiceGroupTest, MoreKeysThanVoicesStartFromTheNearest) {
  Press(48);
  Press(60);
  Wait(500 * kMs);
  Press(62);
  EXPECT_EQ(Held().size(), 3u);
  EXPECT_EQ(Held()[2].start_pitch, 60);
  EXPECT_EQ(Held()[2].side, Held()[1].side);
  // 60 has given a voice already, so the next comes from 48.
  Press(63);
  EXPECT_EQ(Held()[2].start_pitch, 48);
}

TEST_F(VoiceGroupTest, AVoiceThatSplitGoesFastWhenItsKeyIsLifted) {
  Press(60);
  Wait(500 * kMs);
  Press(64);
  Wait(149 * kMs);
  group_->Lift(60, kSlides, now_);
  EXPECT_EQ(Held().size(), 1u);
  EXPECT_EQ(group_->begin()->release_speed, 6);

  Wait(2 * kMs);  // 64 has not split, so it waits
  group_->Lift(64, kSlides, now_);
  EXPECT_EQ(Held()[0].release_in, 50 * kMs);
}

TEST_F(VoiceGroupTest, NotesOfAGestureDoNotCross) {
  for (int key : {48, 60, 72}) Press(key);
  Wait(500 * kMs);
  for (int key : {48, 60, 72}) group_->Lift(key, kSlides, now_);
  // In this order the nearest voice of each would cross another's way.
  for (int key : {62, 61, 60}) Press(key);
  const std::vector<Voice> held = Held();
  ASSERT_EQ(held.size(), 3u);
  EXPECT_EQ(held[0].key, 60);
  EXPECT_EQ(held[0].start_pitch, 48);
  EXPECT_EQ(held[1].key, 61);
  EXPECT_EQ(held[1].start_pitch, 60);
  EXPECT_EQ(held[2].key, 62);
  EXPECT_EQ(held[2].start_pitch, 72);
}

TEST_F(VoiceGroupTest, LimitsHowFarANoteSlides) {
  struct Case {
    int max_slide;
    int key;
    float start;
  };
  for (const Case& c : {Case{0, 72, 71},
                        {1, 72, 70},
                        {3, 72, 67},
                        {4, 74, 62},
                        {5, 84, 60},
                        {4, 48, 60},
                        {0, 48, 49},
                        // One step of C major, from below and from above.
                        {2, 72, 71},
                        {2, 74, 72},
                        {2, 52, 53},
                        {2, 50, 52}}) {
    SCOPED_TRACE(testing::Message() << c.max_slide << " to " << c.key);
    group_->Prepare(48000, PanShape());
    Press(60);
    Wait(500 * kMs);
    group_->Lift(60, kSlides, now_);
    Press(c.key, {250, c.max_slide, kCMajorScale, false});
    EXPECT_EQ(Held()[0].pitch, c.start);
    EXPECT_EQ(Held()[0].half_way, c.start);
  }
}

TEST_F(VoiceGroupTest, KeepsTheSidesBalanced) {
  std::mt19937 random(1);
  for (int round = 0; round < 200; round++) {
    // Keys come and go, each a gesture of its own.
    const int key = 50 + static_cast<int>(random() % 40);
    if (random() % 2) {
      Press(key);
    } else {
      group_->Lift(key, kSlides, now_);
    }
    Wait(200 * kMs);
    const auto [sum, widest] = Balance();
    // Flipping one note at a time can stop a little above the widest.
    ASSERT_LE(sum, widest * 1.01f) << "round " << round;
  }
}

TEST_F(VoiceGroupTest, AChordIsBalancedAsItLands) {
  for (int key : {55, 60, 64, 67, 72, 76}) {
    Press(key);
    const auto [sum, widest] = Balance();
    EXPECT_LE(sum, widest + 1e-6f) << key;
  }
}

TEST_F(VoiceGroupTest, HeldNotesChangeSidesOnlyOnceTheHandHasSettled) {
  for (int key : {60, 64, 67, 72}) Press(key);
  Wait(500 * kMs);
  std::vector<int> right;
  for (const Voice& voice : Held()) {
    if (voice.side > 0) right.push_back(voice.key);
  }
  ASSERT_EQ(right.size(), 2u);
  // Without the voices of one side, the others lean.
  for (int key : right) group_->Lift(key, kNoSlides, now_);
  Wait(119 * kMs);
  EXPECT_EQ(Held()[0].side, Held()[1].side);
  Wait(2 * kMs);
  EXPECT_NE(Held()[0].side, Held()[1].side);
}

TEST_F(VoiceGroupTest, AChoirIsSpreadEvenlyAroundTheMiddle) {
  PanShape choir;
  choir.mode = PanMode::kChoir;
  choir.floor = 1;
  group_->Prepare(48000, choir);
  for (int key : {60, 61, 62}) {
    Press(key, kNoSlides, 3);
    float sum = 0;
    float gap = 2;
    const std::vector<Voice> held = Held();
    for (size_t i = held.size() - 3; i < held.size(); i++) {
      sum += held[i].spread;
      for (size_t j = 0; j < i; j++) {
        gap = std::min(gap, std::fabs(held[i].spread - held[j].spread) +
                                0.02f * (held[i].key - held[j].key));
      }
    }
    EXPECT_NEAR(sum, 0, 1e-6);
    EXPECT_GT(gap, 0.1f);
  }
}

TEST_F(VoiceGroupTest, FindsTheVoiceThatIsMissedLeast) {
  for (Voice& voice : *group_) {
    voice.is_on = voice.is_held = true;
    voice.envelope = 1;
  }
  Voice* const voices = group_->begin();
  EXPECT_EQ(&group_->FindFreeVoice(), voices);
  voices[7].copy = 1;
  voices[8].copy = 2;
  // Only among automatic voices does the copy count.
  EXPECT_EQ(&group_->FindFreeVoice(), voices);
  voices[5].is_auto = true;
  EXPECT_EQ(&group_->FindFreeVoice(), voices + 5);
  voices[8].is_auto = true;
  EXPECT_EQ(&group_->FindFreeVoice(), voices + 8);
  voices[20].is_held = voices[21].is_held = false;
  voices[21].envelope = 0.5f;
  EXPECT_EQ(&group_->FindFreeVoice(), voices + 21);
  voices[30].is_on = false;
  EXPECT_EQ(&group_->FindFreeVoice(), voices + 30);
}

TEST_F(VoiceGroupTest, TunesATriadAndLetsItGo) {
  const PlayingRules just = {0, kAnySlide, kChromatic, true};
  for (int key : {62, 66, 69}) Press(key, just);
  std::vector<Voice> held = Held();
  EXPECT_EQ(held[0].just_target, 0);
  EXPECT_NEAR(held[1].just_target, -13.7, 0.1);
  EXPECT_NEAR(held[2].just_target, 2, 0.1);
  // What has just started is in tune at once.
  EXPECT_EQ(held[1].just_cents, held[1].just_target);
  EXPECT_EQ(held[1].just_share, 1);

  group_->ReleaseTuning(now_ + 1);
  held = Held();
  EXPECT_EQ(held[1].just_target, 0);
  EXPECT_NE(held[1].just_cents, 0);  // it glides there
  EXPECT_EQ(group_->tuner().triad().root, -1);
}

TEST_F(VoiceGroupTest, AVoiceThatWaitsIsNoPartOfTheTriad) {
  const PlayingRules just = {250, kAnySlide, kChromatic, true};
  for (int key : {60, 64, 70, 67}) Press(key, just);
  EXPECT_EQ(Held()[1].just_target, 0);
  group_->Lift(70, just, now_ + 1);
  EXPECT_EQ(Held().size(), 4u);
  EXPECT_NE(Held()[1].just_target, 0);
  EXPECT_EQ(Held()[3].just_target, 0);
}

TEST_F(VoiceGroupTest, OnlyThePadDriftsToANewPlace) {
  for (bool is_pad : {false, true}) {
    VoiceGroup group(is_pad, &source_);
    group.Prepare(48000, PanShape());
    Voice& voice = *group.begin();
    group.StartNote(81, 81, 1, {1}, now_);
    group.UpdateVoice(kSlides, now_, voice);
    EXPECT_FLOAT_EQ(voice.pan, 0.7f);
    EXPECT_NEAR(std::hypot(voice.pan_gains[0], voice.pan_gains[1]), 1, 1e-6);
    EXPECT_GT(voice.pan_gains[1], voice.pan_gains[0]);

    voice.side = -1;
    group.UpdateVoice(kSlides, now_, voice);
    if (is_pad) {
      EXPECT_GT(voice.pan, 0.69f);
    } else {
      EXPECT_FLOAT_EQ(voice.pan, -0.7f);
    }
  }
}

TEST_F(VoiceGroupTest, AGlideCovers95PercentInTheTimeSet) {
  Voice voice = MakeVoice(72, 0, 1, 60, 0, 48000, source_.random);
  voice.glide_factor = 1;
  group_->UpdateVoice(kSlides, now_, voice);
  for (int i = 0; i < 250 * kMs; i++) {
    voice.half_way += voice.glide_step * (voice.target - voice.half_way);
    voice.pitch += voice.glide_step * (voice.half_way - voice.pitch);
  }
  EXPECT_NEAR(voice.pitch, 60 + 12 * 0.95, 0.02);
}

TEST_F(VoiceGroupTest, ANoteOfThePadStartsAtItsPlaceInTheVowel) {
  group_->StartNote(60, 60, 1, {2, 3, 101}, now_);
  for (const Voice& voice : Held()) {
    EXPECT_EQ(voice.vowel, 3);
    EXPECT_FLOAT_EQ(voice.vowel_position, voice.vowel_home * 100);
    EXPECT_EQ(voice.period, static_cast<int>(voice.vowel_position));
  }
}

TEST_F(VoiceGroupTest, ANoteThePadTakesUpMovesToItsPlaceInANewVowel) {
  constexpr int kOldVowel = 3, kNewVowel = 4;
  group_->Press(60, 1, {2, kOldVowel, 101}, kSlides, now_);
  Wait(500 * kMs);
  group_->Lift(60, kSlides, now_);
  Wait(100 * kMs);
  group_->Press(64, 1, {2, kNewVowel, 11}, kSlides, now_);
  ASSERT_EQ(Held().size(), 2u);
  for (const Voice& voice : Held()) {
    EXPECT_EQ(voice.start_pitch, 60);
    EXPECT_EQ(voice.vowel, kNewVowel);
    EXPECT_FLOAT_EQ(voice.vowel_position, voice.vowel_home * 10);
    EXPECT_EQ(voice.period, static_cast<int>(voice.vowel_position));
  }
}

TEST_F(VoiceGroupTest, ANoteThePadTakesUpGoesOnInItsVowel) {
  group_->Press(60, 1, {1, 3, 101}, kSlides, now_);
  Wait(500 * kMs);
  group_->Lift(60, kSlides, now_);
  Wait(100 * kMs);
  group_->begin()->vowel_position = 20.5f;
  group_->begin()->period = 20;
  group_->Press(64, 1, {1, 3, 101}, kSlides, now_);
  ASSERT_EQ(Held().size(), 1u);
  EXPECT_EQ(Held()[0].start_pitch, 60);
  EXPECT_EQ(Held()[0].vowel_position, 20.5f);
  EXPECT_EQ(Held()[0].period, 20);
}

}  // namespace
}  // namespace multivoicer
