// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/just_tuner.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <initializer_list>

#include "music/just_intonation.h"

namespace multivoicer {
namespace {

using Decision = JustTuner::Decision;

constexpr int64_t kSecond = 48000;
constexpr int64_t kMs = kSecond / 1000;

HeldKeys Keys(std::initializer_list<int> keys) {
  HeldKeys held;
  for (int key : keys) held.Add(key);
  return held;
}

const HeldKeys kNoKeys;
const HeldKeys kCMajor = Keys({60, 64, 67});
const HeldKeys kFMinor = Keys({65, 68, 72});
const HeldKeys kFifth = Keys({60, 67});

TEST(HeldKeysTest, FindsTriadsInRootPositionInAnyVoicing) {
  struct Case {
    HeldKeys keys;
    int root;
    Third third;
  };
  for (const Case& c : {
           Case{kCMajor, 0, Third::kMajor},
           {kFMinor, 5, Third::kMinor},
           {Keys({35, 78, 87}), 11, Third::kMajor},         // spread out
           {Keys({63, 64, 67}), -1, Third::kNone},          // not a triad
           {Keys({45, 52, 60, 64, 69}), 9, Third::kMinor},  // doubled
           {Keys({64, 67, 72}), -1, Third::kNone},          // an inversion
           {Keys({60, 64, 67, 70}), -1, Third::kNone},      // a seventh chord
           {kFifth, -1, Third::kNone},
           {kNoKeys, -1, Third::kNone},
       }) {
    const Triad triad = c.keys.FindTriad();
    if (c.third == Third::kNone) {
      EXPECT_EQ(triad.root, -1);
    } else {
      EXPECT_EQ(triad.root, c.root);
      EXPECT_EQ(triad.third, c.third);
    }
  }
}

class JustTunerTest : public testing::Test {
 protected:
  JustTunerTest() { tuner_.Prepare(kSecond); }

  // Plays C major at `now` and lets it be judged.
  void PlayCMajor(int64_t now) {
    ASSERT_EQ(tuner_.KeysChanged(kCMajor, true, now), Decision::kTune);
    ASSERT_EQ(tuner_.triad().root, 0);
  }

  JustTuner tuner_;
};

TEST_F(JustTunerTest, TunesATriadAsItsLastKeyLands) {
  EXPECT_EQ(tuner_.KeysChanged(kFifth, true, kSecond), Decision::kKeep);
  EXPECT_EQ(tuner_.triad().root, -1);
  EXPECT_EQ(tuner_.KeysChanged(kCMajor, true, kSecond + 1), Decision::kTune);
  EXPECT_EQ(tuner_.triad().root, 0);
  EXPECT_EQ(tuner_.triad().third, Third::kMajor);
}

TEST_F(JustTunerTest, JudgesOnce60MsAfterTheLastKey) {
  EXPECT_FALSE(tuner_.IsDue(0));
  tuner_.KeysChanged(kFifth, true, kSecond);
  tuner_.KeysChanged(kFifth, true, kSecond + 30 * kMs);
  EXPECT_FALSE(tuner_.IsDue(kSecond + 60 * kMs));
  EXPECT_TRUE(tuner_.IsDue(kSecond + 90 * kMs));
  tuner_.Judge(kFifth, false, kSecond + 90 * kMs);
  EXPECT_FALSE(tuner_.IsDue(kSecond + 90 * kMs));

  tuner_.KeysChanged(kFifth, true, kSecond);
  tuner_.CancelJudgement();
  EXPECT_FALSE(tuner_.IsDue(kSecond + 60 * kMs));
}

TEST_F(JustTunerTest, ANewChordThatIsNoTriadReleasesTheTuning) {
  PlayCMajor(kSecond);
  EXPECT_EQ(tuner_.KeysChanged(kFifth, true, 3 * kSecond), Decision::kKeep);
  EXPECT_EQ(tuner_.triad().root, 0);
  // Judged late, so that only the press itself can be the reason.
  EXPECT_EQ(tuner_.Judge(kFifth, false, 4 * kSecond), Decision::kRelease);
  EXPECT_EQ(tuner_.triad().root, -1);
  EXPECT_EQ(tuner_.triad().third, Third::kMajor);
  EXPECT_EQ(tuner_.Judge(kFifth, false, 5 * kSecond), Decision::kKeep);
}

TEST_F(JustTunerTest, LiftingFingersKeepsTheTuning) {
  PlayCMajor(kSecond);
  EXPECT_EQ(tuner_.KeysChanged(kFifth, false, 2 * kSecond), Decision::kKeep);
  EXPECT_EQ(tuner_.Judge(kFifth, false, 2 * kSecond + 60 * kMs),
            Decision::kKeep);
  EXPECT_EQ(tuner_.triad().root, 0);
  // With the last voice gone the triad is over, but nothing is left to tune.
  EXPECT_EQ(tuner_.Judge(kNoKeys, true, 3 * kSecond), Decision::kKeep);
  EXPECT_EQ(tuner_.triad().root, -1);
}

TEST_F(JustTunerTest, ALiftRightAfterAPressBelongsToTheChordChange) {
  // The old chord's last key goes: a triad within 150 ms, not after.
  tuner_.KeysChanged(kFifth, true, kSecond);
  EXPECT_EQ(tuner_.KeysChanged(kFMinor, false, kSecond + 150 * kMs),
            Decision::kKeep);
  EXPECT_EQ(tuner_.KeysChanged(kFMinor, false, kSecond + 149 * kMs),
            Decision::kTune);
  EXPECT_EQ(tuner_.triad().root, 5);

  // No triad is left: released within 250 ms of the press, not after.
  for (int ms : {249, 250}) {
    PlayCMajor(2 * kSecond);
    EXPECT_EQ(tuner_.Judge(kFifth, false, 2 * kSecond + ms * kMs),
              ms < 250 ? Decision::kRelease : Decision::kKeep);
  }
}

TEST_F(JustTunerTest, FindsATriadWhenJudging) {
  EXPECT_EQ(tuner_.Judge(kFMinor, false, kSecond), Decision::kTune);
  EXPECT_EQ(tuner_.triad().root, 5);
  EXPECT_EQ(tuner_.triad().third, Third::kMinor);
}

TEST_F(JustTunerTest, ExpectNewChordCountsAsAPress) {
  PlayCMajor(kSecond);
  tuner_.ExpectNewChord();
  EXPECT_EQ(tuner_.Judge(kFifth, false, 3 * kSecond), Decision::kRelease);
}

TEST_F(JustTunerTest, PrepareStartsAnew) {
  // Nothing was pressed yet, so a lift at the very start completes no triad.
  EXPECT_EQ(tuner_.KeysChanged(kFMinor, false, 0), Decision::kKeep);

  PlayCMajor(kSecond);
  tuner_.KeysChanged(kFifth, true, kSecond);
  tuner_.Prepare(kSecond);
  EXPECT_EQ(tuner_.triad().root, -1);
  EXPECT_FALSE(tuner_.IsDue(kSecond + 60 * kMs));
  EXPECT_EQ(tuner_.Judge(kFifth, false, 0), Decision::kKeep);
}

TEST_F(JustTunerTest, TakesOverATriad) {
  const Triad e_minor = {4, Third::kMinor};
  tuner_.ExpectNewChord();
  tuner_.Adopt(e_minor, kSecond);
  EXPECT_EQ(tuner_.triad().root, 4);
  EXPECT_EQ(tuner_.triad().third, Third::kMinor);
  EXPECT_TRUE(tuner_.IsDue(kSecond + 60 * kMs));
  EXPECT_EQ(tuner_.Judge(kFifth, false, kSecond + 60 * kMs), Decision::kKeep);

  tuner_.Adopt(e_minor, kSecond);
  tuner_.Restore({7, Third::kMajor});
  EXPECT_EQ(tuner_.triad().root, 7);
  EXPECT_FALSE(tuner_.IsDue(kSecond + 60 * kMs));
}

}  // namespace
}  // namespace multivoicer
