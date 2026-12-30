// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_SONG_SONG_MEMORY_H_
#define MULTIVOICER_SONG_SONG_MEMORY_H_

#include <mutex>
#include <vector>

namespace multivoicer {

// From `time` on, a setting has this value.
struct SongChange {
  double time;
  float value;
};

// A part of the song that was recorded: from `begin` up to, not including,
// `end`.
struct SongStretch {
  double begin;
  double end;
};

// What a project file keeps of a SongMemory.
struct SongContents {
  struct Setting {
    float base;
    bool left_to_host;
    int num_changes;
  };

  std::vector<Setting> settings;
  std::vector<SongStretch> stretches;  // in order, never touching
  std::vector<SongChange> changes;     // by setting, then by time
};

// Remembers every setting as a function of song time: a base value, then
// changes, each holding until the next. Times are seconds in the song, settings
// are numbered from 0.
//
// A pass is one run of the playhead without a jump, from BeginPass() to
// EndPass(). In a pass that records, a setting that is turned hides its old
// changes from there on. EndPass() drops those that the pass ran over and
// brings back the rest. Outside a recording, Turn() replaces what was recorded
// at that place and needs no pass.
//
// Time makes no changes by itself, so MoveTo() may be called as seldom as one
// likes. But before a jump or a punch, say where the old pass stops, with
// MoveTo() or EndPass().
//
// Nothing here locks mutex(); the callers do. The audio thread may only try to.
// The main thread holds it for CopyTo(), which is short, and works on the copy.
// Only the constructor and Contents() allocate memory.
class SongMemory {
 public:
  static constexpr int kDefaultCapacity = 65536;  // changes; they take 1 MB
  static constexpr int kMaxStretches = 1024;
  static constexpr double kNever = 1e12;        // s, later than any change
  static constexpr double kFurthestTime = 1e7;  // s, before and after 0

  explicit SongMemory(int num_settings, int capacity = kDefaultCapacity);

  std::mutex& mutex() const { return mutex_; }
  int num_settings() const { return num_settings_; }
  int capacity() const { return capacity_; }

  // Forgets everything but the base values, also the pass.
  void Clear();
  // Sets all base values, unless something was recorded or is being recorded.
  void SetBase(const float* values);

  // Returns whether anything was recorded.
  bool IsActive() const { return num_stretches_ > 0; }
  // Count the changes of one setting or of all, without the hidden ones.
  int NumChanges(int setting) const;
  int NumChanges() const;
  // Counts the changes of all settings as a user sees them: a ride, changes in
  // quick succession, is one.
  int NumMoves() const;

  // A mark for the caller: this setting follows the host's automation. The
  // values here do not depend on it.
  void LeaveToHost(int setting, bool leave) { left_to_host_[setting] = leave; }
  bool IsLeftToHost(int setting) const { return left_to_host_[setting]; }

  float ValueAt(double time, int setting) const;
  // Writes the values of all settings.
  void ValuesAt(double time, float* values) const;
  // Returns when the first change of any setting after `time` is, or kNever.
  double NextChange(double time) const;

  // Begins a pass. One that still records ends at the furthest place that
  // MoveTo() or Turn() named.
  void BeginPass(double time, bool recording);
  // Tells how far the pass has come. Only matters while recording.
  void MoveTo(double time);
  // Gives a setting a new value. While recording it holds until the setting is
  // turned again or the pass ends. Otherwise it replaces the change, or the
  // whole ride, that holds at `time`; where nothing was recorded, only as far
  // as nothing was. Ignores times and values that are not finite. If the memory
  // is full, the value that holds at `time` is overwritten instead.
  void Turn(double time, int setting, float value);
  // Ends a recording. What was recorded before goes on from there, or, if the
  // pass ends where nothing was, from the next recorded stretch.
  void EndPass(double time);

  bool IsRecording() const { return recording_; }
  // Returns how far a recording has come.
  double head() const { return head_; }

  // Copies all but the mutex to a memory of the same size.
  void CopyTo(SongMemory& other) const;

  // Returns what to save. A recording under way is given as if it ended here.
  SongContents Contents() const;
  // Replaces everything. The contents must be in order and fit. Settings that
  // they do not have keep their base value.
  void Restore(const SongContents& contents);

 private:
  // What the pass has done to a setting.
  struct PassEdit {
    double first_turn = kNever;
    // The last so many changes of the setting are hidden. Nobody knows yet how
    // far the pass will go, so they are only parked. The first of them holds
    // the value to go back to, and keeps the room for it.
    int num_parked = 0;
    // If there was no room to park: the value that was overwritten instead.
    bool overflowed = false;
    float overwritten = 0;
  };

  // Changes begin up to, not including, end.
  struct Range {
    int begin;
    int end;
  };

  // Returns the changes of a setting that are not parked.
  Range VisibleChanges(int setting) const;
  // Returns the first visible change after `time`, or the end of them.
  int FirstChangeAfter(double time, int setting) const;
  // Returns the value that holds just before a change of a setting, or before
  // the end of its changes, which start at `begin`.
  float& ValueBefore(int change, int begin, int setting);
  // Returns whether a change and the one before it belong to one ride.
  bool ContinuesRide(int change) const;
  // Returns the change that holds at `time`, or the whole ride if `time` lies
  // within one, from its first change to its last. Empty before all changes.
  Range ChangesToReplace(double time, int setting) const;
  // Returns the place around `time` where nothing was recorded, or all time if
  // `time` was recorded.
  SongStretch GapAround(double time) const;

  // Turns a setting while recording.
  void Record(double time, int setting, float value);
  // Does so for the first time in the pass, which parks the changes from `time`
  // on.
  void RecordFirstTurn(double time, int setting, float value);
  // Turns a setting outside a recording.
  void Replace(double time, int setting, float value);

  // Returns where the old changes go on after a recording that ends at `end`.
  double ResumeTime(double end) const;
  // Gives an overflowed setting back the value that the pass overwrote, unless
  // that is all there is of the pass and no old changes go on after it.
  // `visible` are its changes that are not parked. Returns whether the pass
  // stored any of them.
  bool RestoreOverwritten(int setting, Range visible, double resume);
  // Rewrites a setting's `changes`, parked ones included, as they are after the
  // pass, to `write` and up. Returns the end of what it wrote.
  int FinishSetting(int setting, Range changes, int write, double resume);
  // Moves changes down to `write`. Returns the end of where they are now.
  int MoveDown(Range changes, int write);
  // Makes `new_count` places out of `old_count` ones at `change`, by moving
  // all that comes after them.
  void Resize(int setting, int change, int old_count, int new_count);
  // Remembers what was recorded, as one with the stretches that it touches.
  void AddStretch(double begin, double end);
  // Makes room for a stretch: the two closest count as one from now on.
  void JoinClosestStretches();

  // Returns a time as it is stored; the head for one that is not finite.
  double ClampTime(double time) const;
  void ForgetPass();
  // Forgets the latest answers, below. For whatever adds or hides changes.
  void ForgetAnswers();

  // Returns how many places are taken, by parked changes too.
  int NumStored() const { return offsets_[num_settings_]; }

  const int num_settings_;
  const int capacity_;
  mutable std::mutex mutex_;

  std::vector<SongChange> changes_;  // by setting, then by time
  // The changes of setting k are offsets_[k] up to offsets_[k + 1].
  std::vector<int> offsets_;
  std::vector<float> base_;
  std::vector<bool> left_to_host_;
  std::vector<SongStretch> stretches_;  // in order, never touching
  int num_stretches_ = 0;

  bool recording_ = false;
  double pass_begin_ = 0;
  double head_ = 0;
  std::vector<PassEdit> edits_;

  // The latest answers of NextChange() and NumMoves(), which are asked in every
  // block while a song has few changes. The first holds from answer_begin_ up
  // to next_change_. -kNever and -1: not known.
  mutable double answer_begin_ = 0;
  mutable double next_change_ = -kNever;
  mutable int num_moves_ = -1;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_SONG_SONG_MEMORY_H_
