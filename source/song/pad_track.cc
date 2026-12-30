// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "song/pad_track.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "engine/pad_snapshot.h"

namespace multivoicer {

PadTrack::PadTrack() {
  for (PadSnapshot& snapshot : snapshots_) snapshot.is_used = false;
}

int PadTrack::NumCatches() const {
  return static_cast<int>(
      std::count_if(events_, events_ + num_events_, [](const PadEvent& event) {
        return event.kind == PadEvent::Kind::kCatch;
      }));
}

int PadTrack::Find(double time, PadEvent::Kind kind, PadEvent::Source source,
                   double tolerance) const {
  int nearest = -1;
  double nearest_distance = 0;
  for (int i = 0; i < num_events_; i++) {
    const PadEvent& event = events_[i];
    const double distance = std::fabs(event.time - time);
    if (event.kind != kind || event.source != source || distance > tolerance) {
      continue;
    }
    if (nearest < 0 || distance < nearest_distance) {
      nearest = i;
      nearest_distance = distance;
    }
  }
  return nearest;
}

int PadTrack::FindTransposeBefore(double time) const {
  int last = -1;
  for (int i = 0; i < num_events_ && events_[i].time < time; i++) {
    if (events_[i].kind == PadEvent::Kind::kTranspose) last = i;
  }
  return last;
}

int PadTrack::FindPadBefore(double time) const {
  int last = -1;
  for (int i = 0; i < num_events_ && events_[i].time < time; i++) {
    if (events_[i].kind != PadEvent::Kind::kTranspose) last = i;
  }
  return last;
}

int PadTrack::Insert(const PadEvent& event) {
  if (num_events_ == kMaxEvents) {
    const PadEvent* const oldest =
        std::find_if(events_, events_ + num_events_, [](const PadEvent& other) {
          return other.source == PadEvent::Source::kHost;
        });
    if (oldest == events_ + num_events_) {
      if (event.snapshot >= 0) snapshots_[event.snapshot].is_used = false;
      return -1;
    }
    Erase(static_cast<int>(oldest - events_));
  }

  int index = num_events_;
  while (index > 0 && events_[index - 1].time > event.time) {
    events_[index] = events_[index - 1];
    index--;
  }
  events_[index] = event;
  num_events_++;
  return index;
}

void PadTrack::Erase(int index) {
  const int snapshot = events_[index].snapshot;
  if (snapshot >= 0) snapshots_[snapshot].is_used = false;
  std::copy(events_ + index + 1, events_ + num_events_, events_ + index);
  num_events_--;
}

void PadTrack::Clear() {
  while (num_events_ > 0) Erase(num_events_ - 1);
}

void PadTrack::GiveToHost(int index, uint32_t pass) {
  events_[index].source = PadEvent::Source::kHost;
  events_[index].pass = pass;
}

int PadTrack::FindFreeSnapshot(double time) {
  for (int i = 0; i < kMaxSnapshots; i++) {
    if (!snapshots_[i].is_used) return i;
  }

  int furthest = -1;
  double furthest_distance = 0;
  for (int i = 0; i < num_events_; i++) {
    const PadEvent& event = events_[i];
    if (event.snapshot < 0 || event.source != PadEvent::Source::kHost) continue;
    const double distance = std::fabs(event.time - time);
    if (furthest < 0 || distance > furthest_distance) {
      furthest = i;
      furthest_distance = distance;
    }
  }
  if (furthest < 0) return -1;
  const int snapshot = events_[furthest].snapshot;
  Erase(furthest);
  return snapshot;
}

void PadTrack::CopyTo(PadTrack& other) const {
  other.num_events_ = num_events_;
  std::copy(events_, events_ + num_events_, other.events_);
  for (int i = 0; i < kMaxSnapshots; i++) {
    const PadSnapshot& snapshot = snapshots_[i];
    other.snapshots_[i].is_used = snapshot.is_used;
    if (!snapshot.is_used) continue;
    // The samples come last, and most are not used.
    std::memcpy(&other.snapshots_[i], &snapshot,
                offsetof(PadSnapshot, samples) +
                    sizeof(int16_t) * snapshot.num_samples);
  }
}

}  // namespace multivoicer
