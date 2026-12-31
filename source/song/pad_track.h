// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_SONG_PAD_TRACK_H_
#define MULTIVOICER_SONG_PAD_TRACK_H_

#include <cstdint>
#include <mutex>

#include "engine/pad_snapshot.h"

namespace multivoicer {

// Something that happened to the pad at a place in the song.
struct PadEvent {
  // The numbers are those of the project file.
  enum class Kind : uint8_t { kCatch = 1, kLetGo = 2, kTranspose = 3 };
  // The host plays its own events again, as keys, pedal or automation: ours
  // only mirror them. Clicks have no other record.
  enum class Source : uint8_t { kHost = 0, kClick = 1 };

  static constexpr int kMaxValue = 24;  // and -24 at least

  double time;    // in seconds
  uint32_t pass;  // the run of the playhead that last met it
  int snapshot;   // the number of the pad that was caught, or -1
  Kind kind;
  Source source;
  // Of a transpose, the semitones. Of the others, 1 if a catch waited for its
  // chord, see PadTrack.
  int8_t value;
};

// The pad as a function of song time.
//
// MIDI carries changes only. Whether a pad rings depends on all of them, so a
// song started in the middle has lost it. This track stores the state instead:
// each catch that succeeded with its vowel, chord and sound.
//
// Events of the host are there for a start after them, and are to be erased if
// their note does not come any more. The track itself plays the clicks.
//
// A catch without a key waits for its chord, and only the chord makes a pad. So
// it is two events of value 1: the older pad is let go at the catch, and the
// catch is where the chord came. A click that waits for the voice is stored the
// same way; a catch by key is not, since on playback it waits for the voice
// again.
//
// Nothing here locks mutex(); the callers do. The audio thread may only try to.
// The main thread holds it for CopyTo(), which is short, and works on the copy.
class PadTrack {
 public:
  static constexpr int kMaxEvents = 1024;
  static constexpr int kMaxSnapshots = 96;

  PadTrack();

  std::mutex& mutex() const { return mutex_; }

  // The events are numbered from 0 in the order of time.
  int num_events() const { return num_events_; }
  const PadEvent& event(int index) const { return events_[index]; }
  int NumCatches() const;

  // Returns the event nearest to `time` and at most `tolerance` away, or -1.
  int Find(double time, PadEvent::Kind kind, PadEvent::Source source,
           double tolerance) const;
  // Return the last event before `time`, or -1: the last transpose, and the
  // last of the others.
  int FindTransposeBefore(double time) const;
  int FindPadBefore(double time) const;

  // Puts an event after those of the same time, and returns its number. If the
  // track is full the first event of the host makes room. If there is none it
  // returns -1 and frees the event's snapshot.
  int Insert(const PadEvent& event);
  // Erases an event and frees its snapshot.
  void Erase(int index);
  void Clear();

  // Marks an event as met by a pass.
  void SetPass(int index, uint32_t pass) { events_[index].pass = pass; }
  // Makes a click an event of the host, met by a pass.
  void GiveToHost(int index, uint32_t pass);

  // Returns the number of a free snapshot. If there is none the event of the
  // host that is furthest from `time` is erased; clicks never are. Returns -1
  // if all belong to clicks. It stays free until it is filled.
  int FindFreeSnapshot(double time);
  PadSnapshot& snapshot(int index) { return snapshots_[index]; }
  const PadSnapshot& snapshot(int index) const { return snapshots_[index]; }

  // Copies all but the mutex.
  void CopyTo(PadTrack& other) const;

 private:
  mutable std::mutex mutex_;
  int num_events_ = 0;
  PadEvent events_[kMaxEvents];
  PadSnapshot snapshots_[kMaxSnapshots];
};

}  // namespace multivoicer

#endif  // MULTIVOICER_SONG_PAD_TRACK_H_
