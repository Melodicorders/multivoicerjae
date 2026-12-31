// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "song/song_memory.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <vector>

#include "song/finite.h"

namespace multivoicer {

namespace {

// Changes closer than this belong to one ride.
constexpr double kRideSeconds = 0.25;
// Turns closer than this are stored as one change.
constexpr double kMergeSeconds = 0.005;

}  // namespace

// Filling the vectors with zeros claims their pages here rather than on the
// audio thread.
SongMemory::SongMemory(int num_settings, int capacity)
    : num_settings_(num_settings),
      capacity_(capacity),
      changes_(capacity),
      offsets_(num_settings + 1),
      base_(num_settings),
      left_to_host_(num_settings),
      stretches_(kMaxStretches),
      edits_(num_settings) {}

void SongMemory::Clear() {
  recording_ = false;
  num_stretches_ = 0;
  std::fill(offsets_.begin(), offsets_.end(), 0);
  std::fill(left_to_host_.begin(), left_to_host_.end(), false);
  ForgetPass();
}

void SongMemory::SetBase(const float* values) {
  if (num_stretches_ || recording_) return;
  std::copy_n(values, num_settings_, base_.begin());
}

int SongMemory::NumChanges(int setting) const {
  const Range changes = VisibleChanges(setting);
  return changes.end - changes.begin;
}

int SongMemory::NumChanges() const {
  int count = 0;
  for (int k = 0; k < num_settings_; k++) count += NumChanges(k);
  return count;
}

int SongMemory::NumMoves() const {
  if (num_moves_ >= 0) return num_moves_;

  num_moves_ = 0;
  for (int k = 0; k < num_settings_; k++) {
    const Range changes = VisibleChanges(k);
    for (int i = changes.begin; i < changes.end; i++) {
      num_moves_ += i == changes.begin || !ContinuesRide(i);
    }
  }
  return num_moves_;
}

float SongMemory::ValueAt(double time, int setting) const {
  const int next = FirstChangeAfter(time, setting);
  return next > offsets_[setting] ? changes_[next - 1].value : base_[setting];
}

void SongMemory::ValuesAt(double time, float* values) const {
  for (int k = 0; k < num_settings_; k++) values[k] = ValueAt(time, k);
}

double SongMemory::NextChange(double time) const {
  if (time >= answer_begin_ && time < next_change_) return next_change_;

  double earliest = kNever;
  for (int k = 0; k < num_settings_; k++) {
    const int next = FirstChangeAfter(time, k);
    if (next < VisibleChanges(k).end) {
      earliest = std::min(earliest, changes_[next].time);
    }
  }
  answer_begin_ = time;
  next_change_ = earliest;
  return earliest;
}

void SongMemory::BeginPass(double time, bool recording) {
  EndPass(head_);
  pass_begin_ = head_ = ClampTime(time);
  recording_ = recording;
}

void SongMemory::MoveTo(double time) {
  if (recording_) head_ = std::max(head_, ClampTime(time));
}

void SongMemory::Turn(double time, int setting, float value) {
  if (!IsFinite(time) || !IsFinite(value)) return;
  ForgetAnswers();
  time = ClampTime(time);
  if (recording_) {
    Record(time, setting, value);
  } else if (num_stretches_) {
    Replace(time, setting, value);
  }
}

void SongMemory::EndPass(double time) {
  if (!recording_) return;
  recording_ = false;
  const double end = std::max(head_, ClampTime(time));
  const double resume = ResumeTime(end);

  int read = 0;
  int write = 0;
  for (int k = 0; k < num_settings_; k++) {
    const Range changes = {read, offsets_[k + 1]};
    offsets_[k] = write;
    write = FinishSetting(k, changes, write, resume);
    read = changes.end;
  }
  offsets_[num_settings_] = write;
  ForgetPass();

  if (end > pass_begin_) AddStretch(pass_begin_, end);
}

void SongMemory::CopyTo(SongMemory& other) const {
  other.ForgetAnswers();
  std::copy_n(changes_.begin(), NumStored(), other.changes_.begin());
  other.offsets_ = offsets_;
  other.base_ = base_;
  other.left_to_host_ = left_to_host_;
  std::copy_n(stretches_.begin(), num_stretches_, other.stretches_.begin());
  other.num_stretches_ = num_stretches_;
  other.recording_ = recording_;
  other.pass_begin_ = pass_begin_;
  other.head_ = head_;
  other.edits_ = edits_;
}

SongContents SongMemory::Contents() const {
  if (recording_) {
    SongMemory ended(num_settings_, capacity_);
    CopyTo(ended);
    ended.EndPass(head_);
    return ended.Contents();
  }

  SongContents contents;
  for (int k = 0; k < num_settings_; k++) {
    contents.settings.push_back({base_[k], left_to_host_[k], NumChanges(k)});
  }
  contents.stretches.assign(stretches_.begin(),
                            stretches_.begin() + num_stretches_);
  contents.changes.assign(changes_.begin(), changes_.begin() + NumStored());
  return contents;
}

void SongMemory::Restore(const SongContents& contents) {
  Clear();
  const int num_known = static_cast<int>(contents.settings.size());
  for (int k = 0; k < num_settings_; k++) {
    offsets_[k + 1] = offsets_[k];
    if (k >= num_known) continue;
    const SongContents::Setting& setting = contents.settings[k];
    base_[k] = setting.base;
    left_to_host_[k] = setting.left_to_host;
    offsets_[k + 1] += setting.num_changes;
  }
  std::copy(contents.changes.begin(), contents.changes.end(), changes_.begin());
  std::copy(contents.stretches.begin(), contents.stretches.end(),
            stretches_.begin());
  num_stretches_ = static_cast<int>(contents.stretches.size());
}

SongMemory::Range SongMemory::VisibleChanges(int setting) const {
  return {offsets_[setting],
          offsets_[setting + 1] - edits_[setting].num_parked};
}

int SongMemory::FirstChangeAfter(double time, int setting) const {
  const Range changes = VisibleChanges(setting);
  const auto first = std::upper_bound(
      changes_.begin() + changes.begin, changes_.begin() + changes.end, time,
      [](double t, const SongChange& change) { return t < change.time; });
  return static_cast<int>(first - changes_.begin());
}

float& SongMemory::ValueBefore(int change, int begin, int setting) {
  return change > begin ? changes_[change - 1].value : base_[setting];
}

bool SongMemory::ContinuesRide(int change) const {
  return changes_[change].time - changes_[change - 1].time < kRideSeconds;
}

SongMemory::Range SongMemory::ChangesToReplace(double time, int setting) const {
  const Range all = VisibleChanges(setting);
  const int next = FirstChangeAfter(time, setting);
  if (next == all.begin) return {next, next};

  Range found = {next - 1, next};
  const bool in_ride = next < all.end && ContinuesRide(next);
  if (in_ride || changes_[found.begin].time == time) {
    while (found.begin > all.begin && ContinuesRide(found.begin)) found.begin--;
    while (found.end < all.end && ContinuesRide(found.end)) found.end++;
  }
  return found;
}

SongStretch SongMemory::GapAround(double time) const {
  int next = 0;
  while (next < num_stretches_ && stretches_[next].end <= time) next++;
  if (next < num_stretches_ && stretches_[next].begin <= time) {
    return {-kNever, kNever};
  }
  return {next > 0 ? stretches_[next - 1].end : -kNever,
          next < num_stretches_ ? stretches_[next].begin : kNever};
}

void SongMemory::Record(double time, int setting, float value) {
  time = std::max(time, pass_begin_);
  head_ = std::max(head_, time);
  PassEdit& edit = edits_[setting];
  if (edit.first_turn == kNever) {
    RecordFirstTurn(time, setting, value);
    return;
  }

  const Range visible = VisibleChanges(setting);
  const bool has_changes = visible.end > visible.begin;
  float& latest_value = ValueBefore(visible.end, visible.begin, setting);
  if (has_changes && time - changes_[visible.end - 1].time < kMergeSeconds) {
    latest_value = value;
  } else if (edit.num_parked > 1 && changes_[visible.end + 1].time <= time) {
    // The pass ran over a parked change and can no longer end before it, so the
    // place of the one before is free.
    changes_[visible.end] = {time, value};
    edit.num_parked--;
  } else if (NumStored() < capacity_ && !edit.overflowed) {
    Resize(setting, visible.end, 0, 1);
    changes_[visible.end] = {time, value};
  } else {
    latest_value = value;
  }
}

void SongMemory::RecordFirstTurn(double time, int setting, float value) {
  const Range changes = VisibleChanges(setting);
  const auto first_parked = std::lower_bound(
      changes_.begin() + changes.begin, changes_.begin() + changes.end, time,
      [](const SongChange& change, double t) { return change.time < t; });
  const int first = static_cast<int>(first_parked - changes_.begin());
  float& old_value = ValueBefore(first, changes.begin, setting);

  PassEdit& edit = edits_[setting];
  edit.first_turn = time;
  edit.num_parked = changes.end - first;
  if (NumStored() + 2 > capacity_) {
    edit.overflowed = true;
    edit.overwritten = old_value;
    old_value = value;
    return;
  }

  // One place for the change and one, parked, for the value to go back to.
  const float value_to_go_back_to = old_value;
  Resize(setting, first, 0, 2);
  changes_[first] = {time, value};
  changes_[first + 1] = {-kNever, value_to_go_back_to};
  edit.num_parked++;
}

void SongMemory::Replace(double time, int setting, float value) {
  const Range all = VisibleChanges(setting);
  Range replaced = ChangesToReplace(time, setting);
  const SongStretch gap = GapAround(time);

  const double first_time =
      replaced.begin < replaced.end ? changes_[replaced.begin].time : -kNever;
  const double from = std::max(first_time, gap.begin);
  while (replaced.begin < replaced.end &&
         changes_[replaced.begin].time < from) {
    replaced.begin++;
  }
  while (replaced.end > replaced.begin &&
         changes_[replaced.end - 1].time >= gap.end) {
    replaced.end--;
  }

  // What was recorded after the gap keeps the value it has now.
  const float old_value = ValueBefore(replaced.end, all.begin, setting);
  const bool goes_back =
      gap.end < kNever &&
      (replaced.end == all.end || changes_[replaced.end].time > gap.end) &&
      old_value != value;

  const int num_replaced = replaced.end - replaced.begin;
  const int num_needed = (from > -kNever) + goes_back;
  if (NumStored() - num_replaced + num_needed > capacity_) {
    const int next = FirstChangeAfter(time, setting);
    ValueBefore(next, all.begin, setting) = value;
    return;
  }

  Resize(setting, replaced.begin, num_replaced, num_needed);
  int write = replaced.begin;
  if (from > -kNever) {
    changes_[write++] = {from, value};
  } else {
    base_[setting] = value;
  }
  if (goes_back) changes_[write] = {gap.end, old_value};
}

double SongMemory::ResumeTime(double end) const {
  // A pass of no length changes nothing.
  if (end <= pass_begin_) return end;
  int next = 0;
  while (next < num_stretches_ && stretches_[next].end <= end) next++;
  return next < num_stretches_ ? std::max(end, stretches_[next].begin) : kNever;
}

bool SongMemory::RestoreOverwritten(int setting, Range visible, double resume) {
  const PassEdit& edit = edits_[setting];
  int first = visible.end;
  while (first > visible.begin && changes_[first - 1].time >= edit.first_turn) {
    first--;
  }
  const bool stored_any = first < visible.end;
  if (stored_any || resume < kNever) {
    ValueBefore(first, visible.begin, setting) = edit.overwritten;
  }
  return stored_any;
}

int SongMemory::FinishSetting(int setting, Range changes, int write,
                              double resume) {
  const PassEdit& edit = edits_[setting];
  int visible_end = changes.end - edit.num_parked;
  bool turned = edit.first_turn != kNever;
  if (edit.overflowed) {
    // If nothing of the pass was stored and the old changes go on, all stays
    // as it was.
    turned =
        RestoreOverwritten(setting, {changes.begin, visible_end}, resume) ||
        resume == kNever;
  }
  if (!turned) return MoveDown(changes, write);

  int first_resumed = visible_end;
  while (first_resumed < changes.end &&
         changes_[first_resumed].time <= resume) {
    first_resumed++;
  }
  while (visible_end > changes.begin &&
         changes_[visible_end - 1].time >= resume) {
    visible_end--;
  }

  const int first_written = write;
  write = MoveDown({changes.begin, visible_end}, write);
  if (resume == kNever) return write;

  const SongChange old = changes_[first_resumed - 1];
  const float value_before = ValueBefore(write, first_written, setting);
  if (old.time == resume || old.value != value_before) {
    changes_[write++] = {resume, old.value};
  }
  return MoveDown({first_resumed, changes.end}, write);
}

int SongMemory::MoveDown(Range changes, int write) {
  const int count = changes.end - changes.begin;
  if (changes.begin != write) {
    std::memmove(changes_.data() + write, changes_.data() + changes.begin,
                 count * sizeof(SongChange));
  }
  return write + count;
}

void SongMemory::Resize(int setting, int change, int old_count, int new_count) {
  if (old_count == new_count) return;
  std::memmove(changes_.data() + change + new_count,
               changes_.data() + change + old_count,
               (NumStored() - change - old_count) * sizeof(SongChange));
  for (int k = setting + 1; k <= num_settings_; k++) {
    offsets_[k] += new_count - old_count;
  }
}

void SongMemory::AddStretch(double begin, double end) {
  int first = 0;
  while (first < num_stretches_ && stretches_[first].end < begin) first++;
  int last = first;
  for (; last < num_stretches_ && stretches_[last].begin <= end; last++) {
    begin = std::min(begin, stretches_[last].begin);
    end = std::max(end, stretches_[last].end);
  }

  if (first == last && num_stretches_ == kMaxStretches) {
    JoinClosestStretches();
    AddStretch(begin, end);
    return;
  }
  std::memmove(stretches_.data() + first + 1, stretches_.data() + last,
               (num_stretches_ - last) * sizeof(SongStretch));
  num_stretches_ += 1 + first - last;
  stretches_[first] = {begin, end};
}

void SongMemory::JoinClosestStretches() {
  const auto gap_before = [this](int i) {
    return stretches_[i].begin - stretches_[i - 1].end;
  };
  int closest = 1;
  for (int i = 2; i < num_stretches_; i++) {
    if (gap_before(i) < gap_before(closest)) closest = i;
  }
  stretches_[closest - 1].end = stretches_[closest].end;
  std::memmove(stretches_.data() + closest, stretches_.data() + closest + 1,
               (num_stretches_ - closest - 1) * sizeof(SongStretch));
  num_stretches_--;
}

double SongMemory::ClampTime(double time) const {
  return IsFinite(time) ? std::clamp(time, -kFurthestTime, kFurthestTime)
                        : head_;
}

void SongMemory::ForgetPass() {
  ForgetAnswers();
  std::fill(edits_.begin(), edits_.end(), PassEdit());
}

void SongMemory::ForgetAnswers() {
  next_change_ = -kNever;
  num_moves_ = -1;
}

}  // namespace multivoicer
