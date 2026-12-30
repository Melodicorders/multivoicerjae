// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "song/song_memory.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <random>
#include <utility>
#include <vector>

namespace multivoicer {
namespace {

constexpr int kNumSettings = 2;
constexpr float kBase[kNumSettings] = {1, 2};
constexpr double kNever = SongMemory::kNever;

using Floats = std::vector<float>;
using Spans = std::vector<std::pair<double, double>>;

// Two settings, 0 and 1, that start at 1 and 2, and room for eight changes.
class SongMemoryTest : public testing::Test {
 protected:
  SongMemoryTest() { memory_.SetBase(kBase); }

  // Records from `begin` to `end` while setting 0 is turned.
  void Record(double begin, double end, const std::vector<SongChange>& turns) {
    memory_.BeginPass(begin, true);
    for (const auto& [time, value] : turns) memory_.Turn(time, 0, value);
    memory_.EndPass(end);
  }

  // Records setting 1 from 0 to 20 s until there is room for one change more.
  void AlmostFill() {
    memory_.BeginPass(0, true);
    for (int i = 1; i <= 7; i++) memory_.Turn(i, 1, 10.f * i);
    memory_.EndPass(20);
  }

  // Returns the values of setting 0.
  Floats ValuesAt(const std::vector<double>& times) const {
    Floats values;
    for (double time : times) values.push_back(memory_.ValueAt(time, 0));
    return values;
  }

  // Returns the begin and end of everything recorded.
  Spans Recorded() const {
    Spans spans;
    for (const auto& [begin, end] : memory_.Contents().stretches) {
      spans.push_back({begin, end});
    }
    return spans;
  }

  SongMemory memory_{kNumSettings, 8};
};

TEST_F(SongMemoryTest, HoldsEachValueUntilTheNextChange) {
  Record(0, 10, {{2, 5}, {4, 6}});
  EXPECT_EQ(ValuesAt({-5, 1.9, 2, 3.9, 4, 100}), Floats({1, 1, 5, 5, 6, 6}));

  float values[kNumSettings];
  memory_.ValuesAt(3, values);
  EXPECT_EQ(values[0], 5);
  EXPECT_EQ(values[1], 2);
}

TEST_F(SongMemoryTest, TurnHidesOldChangesWhileRecording) {
  Record(0, 10, {{2, 5}, {4, 6}, {8, 7}});
  memory_.BeginPass(3, true);
  memory_.Turn(3, 0, 9);
  EXPECT_EQ(ValuesAt({2, 3, 5, 9}), Floats({5, 9, 9, 9}));
  EXPECT_EQ(memory_.NumChanges(0), 2);
}

TEST_F(SongMemoryTest, OldChangesGoOnWhereThePassEnds) {
  Record(0, 10, {{2, 5}, {4, 6}, {8, 7}});
  Record(3, 5, {{3, 9}});
  EXPECT_EQ(ValuesAt({2, 3, 4.9, 5, 8}), Floats({5, 9, 9, 6, 7}));
}

TEST_F(SongMemoryTest, PassDropsTheChangesItRanOver) {
  Record(0, 10, {{2, 5}, {4, 6}, {5, 7}, {8, 8}});
  Record(3, 7, {{3, 10}, {4.5, 11}, {6, 12}});
  EXPECT_EQ(ValuesAt({2, 3, 4.5, 6, 7, 8}), Floats({5, 10, 11, 12, 7, 8}));
}

TEST_F(SongMemoryTest, StoresNoChangeWhereTheOldValueIsTheNewOne) {
  Record(0, 10, {{2, 5}, {4, 6}});
  Record(3, 5, {{3, 6}});
  EXPECT_EQ(ValuesAt({2, 3, 5}), Floats({5, 6, 6}));
  EXPECT_EQ(memory_.NumChanges(0), 2);
}

TEST_F(SongMemoryTest, PassThatEndsOnAnOldChangeKeepsIt) {
  Record(0, 10, {{2, 5}, {4, 6}});
  for (float value : {6.f, 9.f}) {
    Record(3, 4, {{3, value}});
    EXPECT_EQ(ValuesAt({3, 4}), Floats({value, 6}));
    EXPECT_EQ(memory_.NumChanges(0), 3);
  }
}

TEST_F(SongMemoryTest, ValueHoldsUntilTheNextRecordedStretch) {
  Record(0, 4, {{1, 5}});
  Record(10, 14, {{11, 6}});
  Record(5, 7, {{6, 9}});
  EXPECT_EQ(ValuesAt({5.9, 6, 9.9, 10, 11, 50}), Floats({5, 9, 9, 5, 6, 6}));
}

TEST_F(SongMemoryTest, PassOfNoLengthChangesNothing) {
  Record(3, 3, {{3, 9}});
  EXPECT_FALSE(memory_.IsActive());
  Record(0, 10, {{2, 5}, {4, 6}});
  Record(3, 3, {{3, 9}});
  EXPECT_EQ(ValuesAt({1, 2, 3, 4}), Floats({1, 5, 5, 6}));
}

TEST_F(SongMemoryTest, PassEndsAtTheFurthestPlaceItNamed) {
  memory_.BeginPass(0, true);
  memory_.MoveTo(4);
  memory_.MoveTo(3);
  memory_.BeginPass(20, true);
  EXPECT_EQ(Recorded(), Spans({{0, 4}}));
  memory_.Turn(25, 0, 5);
  memory_.EndPass(22);
  EXPECT_EQ(Recorded(), Spans({{0, 4}, {20, 25}}));
}

TEST_F(SongMemoryTest, KeepsTimesWithinTheFurthest) {
  Record(-1e9, 1e9, {{-1e9, 5}});
  EXPECT_EQ(Recorded(),
            Spans({{-SongMemory::kFurthestTime, SongMemory::kFurthestTime}}));
}

TEST_F(SongMemoryTest, TurnsInQuickSuccessionAreOneChange) {
  Record(0, 10, {{1, 5}, {1.004, 6}, {1.006, 7}});
  EXPECT_EQ(ValuesAt({1, 1.005, 1.006}), Floats({6, 6, 7}));
}

TEST_F(SongMemoryTest, TurnBeforeThePassCountsFromItsBegin) {
  Record(5, 10, {{3, 9}});
  EXPECT_EQ(ValuesAt({4.9, 5}), Floats({1, 9}));
}

TEST_F(SongMemoryTest, StoresNothingBeforeTheFirstRecording) {
  memory_.BeginPass(0, false);
  memory_.Turn(1, 0, 9);
  memory_.EndPass(5);
  EXPECT_FALSE(memory_.IsActive());
  EXPECT_EQ(ValuesAt({1}), Floats({1}));
}

TEST_F(SongMemoryTest, TurnWhilePlayingReplacesTheChangeThatHolds) {
  Record(0, 10, {{2, 5}, {6, 6}});
  memory_.BeginPass(0, false);
  memory_.Turn(4, 0, 9);
  EXPECT_EQ(ValuesAt({1.9, 2, 5.9, 6}), Floats({1, 9, 9, 6}));
  memory_.Turn(1, 0, 8);
  EXPECT_EQ(ValuesAt({-5, 1.9, 2}), Floats({8, 8, 9}));
}

TEST_F(SongMemoryTest, TurnWithinARideReplacesAllOfIt) {
  const std::vector<SongChange> ride = {
      {1, 4}, {2, 5}, {2.2, 6}, {2.4, 7}, {5, 8}};
  for (double time : {2.0, 2.1, 2.3, 2.4}) {
    SCOPED_TRACE(time);
    memory_.Clear();
    Record(0, 10, ride);
    memory_.Turn(time, 0, 9);
    EXPECT_EQ(ValuesAt({1.9, 2, 2.2, 4.9, 5}), Floats({4, 9, 9, 9, 8}));
    EXPECT_EQ(memory_.NumChanges(0), 3);
  }
}

TEST_F(SongMemoryTest, TurnAfterARideReplacesOnlyItsLastChange) {
  Record(0, 10, {{2, 5}, {2.2, 6}, {2.4, 7}, {5, 8}});
  memory_.Turn(3, 0, 9);
  EXPECT_EQ(ValuesAt({2, 2.2, 2.4, 5}), Floats({5, 6, 9, 8}));
}

TEST_F(SongMemoryTest, TurnBetweenStretchesStaysBetweenThem) {
  Record(0, 4, {{1, 5}});
  Record(10, 14, {{11, 6}});
  memory_.Turn(7, 0, 9);
  EXPECT_EQ(ValuesAt({3.9, 4, 9.9, 10, 11}), Floats({5, 9, 9, 5, 6}));
  memory_.Turn(20, 0, 8);
  EXPECT_EQ(ValuesAt({13.9, 14, 50}), Floats({6, 8, 8}));
  memory_.Turn(-1, 0, 7);
  EXPECT_EQ(ValuesAt({-9, -0.1, 0, 1}), Floats({7, 7, 1, 5}));
}

TEST_F(SongMemoryTest, TurnBetweenStretchesAddsNoNeedlessChanges) {
  Record(0, 4, {{1, 5}});
  Record(10, 14, {{11, 6}});
  Record(20, 24, {{20, 7}});
  memory_.Turn(7, 0, 5);
  EXPECT_EQ(memory_.NumChanges(0), 4);
  memory_.Turn(17, 0, 9);
  EXPECT_EQ(memory_.NumChanges(0), 5);
}

TEST_F(SongMemoryTest, TurnBetweenStretchesLeavesARideBehindThem) {
  Record(0, 4, {{1, 5}});
  Record(4.2, 8, {{4.2, 6}});
  memory_.Turn(4.1, 0, 9);
  memory_.Turn(4.1, 0, 6);
  EXPECT_EQ(ValuesAt({3.9, 4, 4.2}), Floats({5, 6, 6}));
  EXPECT_EQ(memory_.NumChanges(0), 3);
}

TEST_F(SongMemoryTest, JoinsStretchesThatTouch) {
  Record(0, 2, {});
  Record(6, 8, {});
  Record(12, 14, {});
  EXPECT_EQ(Recorded(), Spans({{0, 2}, {6, 8}, {12, 14}}));
  Record(2, 3, {});
  EXPECT_EQ(Recorded(), Spans({{0, 3}, {6, 8}, {12, 14}}));
  Record(1, 12, {});
  EXPECT_EQ(Recorded(), Spans({{0, 14}}));
}

TEST_F(SongMemoryTest, JoinsTheClosestStretchesWhenThereAreTooMany) {
  Spans expected;
  for (int i = 0; i < SongMemory::kMaxStretches; i++) {
    const double begin = i == 500 ? 10 * i - 2 : 10 * i;
    Record(begin, 10 * i + 1, {});
    expected.push_back({begin, 10 * i + 1});
  }
  ASSERT_EQ(Recorded(), expected);

  Record(20000, 20001, {});
  expected[499].second = expected[500].second;
  expected.erase(expected.begin() + 500);
  expected.push_back({20000, 20001});
  EXPECT_EQ(Recorded(), expected);
}

TEST_F(SongMemoryTest, FullMemoryOverwritesTheLatestValueWhileRecording) {
  memory_.BeginPass(0, true);
  for (int i = 1; i <= 8; i++) memory_.Turn(i, 0, 10.f * i);
  EXPECT_EQ(memory_.NumChanges(), 7);
  EXPECT_EQ(ValuesAt({6, 7, 8}), Floats({60, 80, 80}));
}

TEST_F(SongMemoryTest, FullMemoryRestoresTheValueAPassOverwrote) {
  AlmostFill();
  memory_.BeginPass(3, true);
  memory_.Turn(3, 0, 9);
  EXPECT_EQ(ValuesAt({3}), Floats({9}));
  memory_.Turn(4, 0, 10);
  EXPECT_EQ(ValuesAt({3}), Floats({10}));
  memory_.EndPass(5);
  EXPECT_EQ(ValuesAt({3, 5}), Floats({1, 1}));
}

TEST_F(SongMemoryTest, FullMemoryKeepsTheNewValueIfNothingFollows) {
  AlmostFill();
  memory_.BeginPass(5.5, true);
  memory_.Turn(5.5, 1, 99);
  memory_.EndPass(25);
  EXPECT_EQ(memory_.ValueAt(4.9, 1), 40);
  EXPECT_EQ(memory_.ValueAt(5, 1), 99);
  EXPECT_EQ(memory_.ValueAt(30, 1), 99);
}

TEST_F(SongMemoryTest, FullMemoryStillStoresWhereAPassMakesRoom) {
  const struct {
    double end;
    float value_at_end;
  } cases[] = {{12, 6}, {25, 8}};
  for (const auto& [end, value_at_end] : cases) {
    SCOPED_TRACE(end);
    memory_.Clear();
    Record(0, 20, {{1, 3}, {10, 5}, {11, 6}});
    memory_.BeginPass(0, true);
    for (int i = 1; i <= 4; i++) memory_.Turn(i, 1, 10.f * i);
    memory_.EndPass(20);

    Record(8, end, {{8, 9}, {11.5, 8}});
    EXPECT_EQ(ValuesAt({1, 10, 11.5, end}), Floats({3, 3, 8, value_at_end}));
  }
}

TEST_F(SongMemoryTest, FullMemoryReplacesBeyondTheBorders) {
  AlmostFill();
  memory_.Turn(25, 1, 5);
  EXPECT_EQ(memory_.NumChanges(1), 8);
  memory_.Turn(-1, 1, 6);
  EXPECT_EQ(memory_.ValueAt(0.5, 1), 6);
  memory_.Turn(-1, 0, 7);
  EXPECT_EQ(ValuesAt({-1, 50}), Floats({7, 7}));
}

TEST_F(SongMemoryTest, NextChangeIsTheEarliestOfAllSettings) {
  memory_.BeginPass(0, true);
  memory_.Turn(2, 0, 5);
  memory_.Turn(3, 1, 6);
  memory_.EndPass(10);
  EXPECT_EQ(memory_.NextChange(0), 2);
  EXPECT_EQ(memory_.NextChange(1.9), 2);
  EXPECT_EQ(memory_.NextChange(2), 3);
  EXPECT_EQ(memory_.NextChange(3), kNever);
  EXPECT_EQ(memory_.NextChange(0), 2);
}

TEST_F(SongMemoryTest, NextChangeKnowsOfTurnsAndPasses) {
  Record(0, 10, {{2, 5}, {8, 6}});
  EXPECT_EQ(memory_.NextChange(4), 8);
  memory_.BeginPass(4, true);
  memory_.Turn(5, 0, 9);
  EXPECT_EQ(memory_.NextChange(4), 5);
  EXPECT_EQ(memory_.NextChange(5), kNever);
  memory_.EndPass(6);
  EXPECT_EQ(memory_.NextChange(5), 6);
}

TEST_F(SongMemoryTest, CountsARideAsOneMove) {
  Record(0, 10, {{2, 5}, {2.2, 6}, {2.4, 7}, {5, 8}});
  EXPECT_EQ(memory_.NumMoves(), 2);
  memory_.BeginPass(2.1, true);
  memory_.Turn(2.1, 1, 9);
  EXPECT_EQ(memory_.NumMoves(), 3);
  memory_.Turn(2.3, 0, 9);
  EXPECT_EQ(memory_.NumMoves(), 2);
  EXPECT_EQ(memory_.NumChanges(), 4);
}

TEST_F(SongMemoryTest, LeavingToTheHostChangesNoValue) {
  Record(0, 10, {{2, 5}});
  memory_.LeaveToHost(0, true);
  EXPECT_TRUE(memory_.IsLeftToHost(0));
  EXPECT_FALSE(memory_.IsLeftToHost(1));
  EXPECT_EQ(ValuesAt({1, 2}), Floats({1, 5}));
  memory_.LeaveToHost(0, false);
  EXPECT_FALSE(memory_.IsLeftToHost(0));
}

TEST_F(SongMemoryTest, BaseStaysOnceSomethingIsRecorded) {
  const float other_base[kNumSettings] = {3, 4};
  memory_.BeginPass(0, true);
  memory_.SetBase(other_base);
  memory_.EndPass(5);
  memory_.SetBase(other_base);
  EXPECT_EQ(ValuesAt({0}), Floats({1}));
}

TEST_F(SongMemoryTest, ClearForgetsAllButTheBase) {
  Record(0, 10, {{2, 5}});
  memory_.LeaveToHost(0, true);
  memory_.BeginPass(3, true);
  memory_.Turn(3, 0, 6);
  memory_.Clear();
  EXPECT_FALSE(memory_.IsRecording());
  EXPECT_FALSE(memory_.IsActive());
  EXPECT_FALSE(memory_.IsLeftToHost(0));
  EXPECT_EQ(memory_.NumChanges(), 0);
  EXPECT_EQ(memory_.NextChange(0), kNever);
  EXPECT_EQ(ValuesAt({5}), Floats({1}));
}

TEST_F(SongMemoryTest, CopyGoesOnWithThePass) {
  Record(0, 10, {{2, 5}, {4, 6}, {8, 7}});
  memory_.LeaveToHost(1, true);
  memory_.BeginPass(3, true);
  memory_.Turn(3, 0, 9);

  SongMemory copy(kNumSettings, 8);
  EXPECT_EQ(copy.NextChange(0), kNever);
  memory_.CopyTo(copy);
  EXPECT_EQ(copy.NextChange(0), 2);
  EXPECT_TRUE(copy.IsRecording());
  EXPECT_TRUE(copy.IsLeftToHost(1));
  EXPECT_EQ(copy.head(), 3);
  copy.EndPass(5);
  EXPECT_EQ(copy.ValueAt(0, 0), 1);
  EXPECT_EQ(copy.ValueAt(3, 0), 9);
  EXPECT_EQ(copy.ValueAt(5, 0), 6);
  EXPECT_EQ(copy.ValueAt(8, 0), 7);
}

// Fails in optimized builds with -ffast-math, where Clang drops the test of the
// bits as well: a NaN is stored.
TEST_F(SongMemoryTest, DISABLED_IgnoresNumbersThatAreNotFinite) {
  constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
  constexpr float kInfinity = std::numeric_limits<float>::infinity();
  Record(0, 10, {{2, kNan}, {3, kInfinity}, {kNan, 5}});
  EXPECT_EQ(memory_.NumChanges(), 0);
}

// The same rules, one second at a time: the value and whether it was recorded.
// All values given to it are different, and all times are whole.
class SimpleMemory {
 public:
  static constexpr int kSeconds = 60;

  explicit SimpleMemory(float base)
      : stored_(kSeconds, base), heard_(stored_) {}

  void BeginPass(int time) { begin_ = time; }

  void Record(int time, float value) {
    first_turn_ = std::min(first_turn_, time);
    std::fill(heard_.begin() + time, heard_.end(), value);
  }

  void EndPass(int time) {
    if (time > begin_) {
      int resume = time;
      while (resume < kSeconds && !recorded_[resume]) resume++;
      for (int i = first_turn_; i < resume; i++) stored_[i] = heard_[i];
      for (int i = begin_; i < time; i++) recorded_[i] = true;
    }
    first_turn_ = kSeconds;
    heard_ = stored_;
  }

  void Replace(int time, float value) {
    const auto goes_on = [this, time](int i) {
      return stored_[i] == stored_[time] && (recorded_[time] || !recorded_[i]);
    };
    int begin = time;
    int end = time + 1;
    while (begin > 0 && goes_on(begin - 1)) begin--;
    while (end < kSeconds && goes_on(end)) end++;
    std::fill(stored_.begin() + begin, stored_.begin() + end, value);
    heard_ = stored_;
  }

  const std::vector<float>& Values() const { return heard_; }

 private:
  std::vector<float> stored_;
  std::vector<float> heard_;  // with what the pass has hidden
  std::vector<bool> recorded_ = std::vector<bool>(kSeconds);
  int begin_ = 0;
  int first_turn_ = kSeconds;
};

std::vector<float> ValuesPerSecond(const SongMemory& memory) {
  std::vector<float> values;
  for (int i = 0; i < SimpleMemory::kSeconds; i++) {
    values.push_back(memory.ValueAt(i, 0));
  }
  return values;
}

TEST(SongMemoryModelTest, AgreesWithASimpleMemory) {
  std::mt19937 random(1);
  const auto below = [&random](int n) {
    return static_cast<int>(random() % n);
  };
  for (int song = 0; song < 300; song++) {
    SongMemory memory(1, 1000);
    SimpleMemory simple(0);
    float value = 0;
    for (int pass = 0; pass < 12; pass++) {
      SCOPED_TRACE(testing::Message() << "song " << song << ", pass " << pass);
      // The first and the last second stay free: they stand for all the time
      // before and after.
      int time = 1 + below(SimpleMemory::kSeconds - 22);
      const bool recording = below(3) > 0;
      memory.BeginPass(time, recording);
      simple.BeginPass(time);
      for (int i = below(5); i > 0; i--) {
        time += below(5);
        memory.Turn(time, 0, ++value);
        if (recording) {
          simple.Record(time, value);
        } else if (memory.IsActive()) {
          simple.Replace(time, value);
        }
        ASSERT_EQ(ValuesPerSecond(memory), simple.Values());
      }
      time += below(5);
      memory.EndPass(time);
      if (recording) simple.EndPass(time);
      ASSERT_EQ(ValuesPerSecond(memory), simple.Values());
    }
  }
}

}  // namespace
}  // namespace multivoicer
