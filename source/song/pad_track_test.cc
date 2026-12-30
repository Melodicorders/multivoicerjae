// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "song/pad_track.h"

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "engine/pad_snapshot.h"

namespace multivoicer {
namespace {

using Kind = PadEvent::Kind;
using Source = PadEvent::Source;

class PadTrackTest : public testing::Test {
 protected:
  int Add(double time, Kind kind, Source source = Source::kHost,
          int snapshot = -1) {
    return track_.Insert({time, 0, snapshot, kind, source, 0});
  }

  // Adds a catch with a snapshot of its own, and returns the snapshot.
  int AddCatch(double time, Source source) {
    const int snapshot = track_.FindFreeSnapshot(time);
    track_.snapshot(snapshot).is_used = true;
    Add(time, Kind::kCatch, source, snapshot);
    return snapshot;
  }

  std::vector<double> Times() const {
    std::vector<double> times;
    for (int i = 0; i < track_.num_events(); i++) {
      times.push_back(track_.event(i).time);
    }
    return times;
  }

  // Too large for the stack.
  std::unique_ptr<PadTrack> owner_ = std::make_unique<PadTrack>();
  PadTrack& track_ = *owner_;
};

TEST_F(PadTrackTest, KeepsEventsInTheOrderOfTime) {
  EXPECT_EQ(Add(2, Kind::kLetGo), 0);
  EXPECT_EQ(Add(1, Kind::kLetGo), 0);
  EXPECT_EQ(Add(3, Kind::kLetGo), 2);
  EXPECT_EQ(Times(), (std::vector<double>{1, 2, 3}));
}

TEST_F(PadTrackTest, PutsAnEventAfterThoseOfTheSameTime) {
  Add(1, Kind::kLetGo);
  EXPECT_EQ(Add(1, Kind::kCatch), 1);
  EXPECT_EQ(track_.event(1).kind, Kind::kCatch);
}

TEST_F(PadTrackTest, FindsTheNearestEventWithinTheTolerance) {
  Add(1, Kind::kLetGo);
  Add(1.5, Kind::kLetGo);
  Add(2, Kind::kLetGo);
  EXPECT_EQ(track_.Find(1.625, Kind::kLetGo, Source::kHost, 1), 1);
  EXPECT_EQ(track_.Find(2.25, Kind::kLetGo, Source::kHost, 0.25), 2);
  EXPECT_EQ(track_.Find(2.25, Kind::kLetGo, Source::kHost, 0.125), -1);
}

TEST_F(PadTrackTest, FindsOnlyTheGivenKindAndSource) {
  Add(1, Kind::kLetGo, Source::kHost);
  Add(1, Kind::kCatch, Source::kClick);
  Add(2, Kind::kLetGo, Source::kClick);
  EXPECT_EQ(track_.Find(1, Kind::kLetGo, Source::kClick, 5), 2);
}

TEST_F(PadTrackTest, FindsTheLastPadAndTransposeBeforeATime) {
  Add(1, Kind::kTranspose);
  Add(2, Kind::kCatch);
  Add(3, Kind::kTranspose);
  Add(4, Kind::kLetGo);
  EXPECT_EQ(track_.FindPadBefore(5), 3);
  EXPECT_EQ(track_.FindPadBefore(4), 1);
  EXPECT_EQ(track_.FindPadBefore(2), -1);
  EXPECT_EQ(track_.FindTransposeBefore(5), 2);
  EXPECT_EQ(track_.FindTransposeBefore(3), 0);
  EXPECT_EQ(track_.FindTransposeBefore(1), -1);
}

TEST_F(PadTrackTest, CountsTheCatches) {
  Add(1, Kind::kCatch);
  Add(2, Kind::kLetGo);
  Add(3, Kind::kTranspose);
  Add(4, Kind::kCatch);
  EXPECT_EQ(track_.NumCatches(), 2);
}

TEST_F(PadTrackTest, ErasingAnEventFreesItsSnapshot) {
  const int first = AddCatch(1, Source::kHost);
  const int second = AddCatch(2, Source::kHost);
  Add(3, Kind::kLetGo);
  track_.Erase(0);
  EXPECT_EQ(Times(), (std::vector<double>{2, 3}));
  EXPECT_FALSE(track_.snapshot(first).is_used);
  EXPECT_TRUE(track_.snapshot(second).is_used);
}

TEST_F(PadTrackTest, ClearingErasesAll) {
  const int snapshot = AddCatch(1, Source::kClick);
  Add(2, Kind::kLetGo);
  track_.Clear();
  EXPECT_EQ(track_.num_events(), 0);
  EXPECT_FALSE(track_.snapshot(snapshot).is_used);
}

TEST_F(PadTrackTest, AFullTrackDropsTheFirstEventOfTheHost) {
  Add(0, Kind::kLetGo, Source::kClick);
  for (int i = 1; i < PadTrack::kMaxEvents; i++) Add(i, Kind::kLetGo);
  EXPECT_EQ(Add(0.5, Kind::kLetGo), 1);
  EXPECT_EQ(track_.num_events(), PadTrack::kMaxEvents);
  EXPECT_EQ(track_.event(0).time, 0);
  EXPECT_EQ(track_.event(1).time, 0.5);
  EXPECT_EQ(track_.event(2).time, 2);
}

TEST_F(PadTrackTest, ATrackFullOfClicksRefusesAnEventAndItsSnapshot) {
  for (int i = 0; i < PadTrack::kMaxEvents; i++) {
    Add(i, Kind::kLetGo, Source::kClick);
  }
  track_.snapshot(3).is_used = true;
  EXPECT_EQ(Add(5, Kind::kCatch, Source::kClick, 3), -1);
  EXPECT_EQ(track_.num_events(), PadTrack::kMaxEvents);
  EXPECT_FALSE(track_.snapshot(3).is_used);
}

TEST_F(PadTrackTest, WithoutAFreeSnapshotTheFurthestCatchOfTheHostGivesWay) {
  AddCatch(0, Source::kClick);
  const int furthest = AddCatch(1, Source::kHost);
  while (track_.num_events() < PadTrack::kMaxSnapshots) {
    AddCatch(50, Source::kHost);
  }
  Add(-100, Kind::kLetGo);
  EXPECT_EQ(track_.FindFreeSnapshot(40), furthest);
  EXPECT_FALSE(track_.snapshot(furthest).is_used);
  EXPECT_EQ(track_.num_events(), PadTrack::kMaxSnapshots);
  EXPECT_EQ(track_.Find(1, Kind::kCatch, Source::kHost, 1), -1);
}

TEST_F(PadTrackTest, SnapshotsOfClicksNeverGiveWay) {
  while (track_.num_events() < PadTrack::kMaxSnapshots) {
    AddCatch(1, Source::kClick);
  }
  EXPECT_EQ(track_.FindFreeSnapshot(1), -1);
  EXPECT_EQ(track_.num_events(), PadTrack::kMaxSnapshots);
}

TEST_F(PadTrackTest, MarksEventsAsMetByAPass) {
  Add(1, Kind::kLetGo, Source::kClick);
  track_.SetPass(0, 7);
  EXPECT_EQ(track_.event(0).pass, 7u);
  EXPECT_EQ(track_.event(0).source, Source::kClick);
  track_.GiveToHost(0, 8);
  EXPECT_EQ(track_.event(0).pass, 8u);
  EXPECT_EQ(track_.event(0).source, Source::kHost);
}

TEST_F(PadTrackTest, CopiesEventsAndSnapshots) {
  AddCatch(1, Source::kHost);
  const int snapshot = AddCatch(2, Source::kClick);
  track_.Erase(0);
  PadSnapshot& original = track_.snapshot(snapshot);
  original.num_notes = 5;
  original.num_samples = 3;
  original.samples[2] = 99;

  const auto copy = std::make_unique<PadTrack>();
  copy->snapshot(0).is_used = true;
  track_.CopyTo(*copy);
  ASSERT_EQ(copy->num_events(), 1);
  EXPECT_EQ(copy->event(0).time, 2);
  EXPECT_EQ(copy->event(0).snapshot, snapshot);
  EXPECT_FALSE(copy->snapshot(0).is_used);
  EXPECT_TRUE(copy->snapshot(snapshot).is_used);
  EXPECT_EQ(copy->snapshot(snapshot).num_notes, 5);
  EXPECT_EQ(copy->snapshot(snapshot).samples[2], 99);
}

}  // namespace
}  // namespace multivoicer
