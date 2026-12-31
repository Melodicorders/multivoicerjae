// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "song/pad_track_file.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "dsp/effects_strip.h"
#include "engine/layer_sound.h"
#include "engine/pad_snapshot.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/just_intonation.h"
#include "music/pan_shape.h"
#include "song/finite.h"
#include "song/pad_track.h"
#include "song/put_bytes.h"

namespace multivoicer {
namespace {

constexpr double kEarliestTime = -1e9;
constexpr double kLatestTime = 1e7;
constexpr int kNumDriveModels = 3;
constexpr int kNumPanModes = 3;

// The values of a sound in the order of the file.
constexpr int kNumSoundValues = 31;
constexpr int kNumSoundValuesVersion3 = 27;
constexpr int kNumSoundValuesVersion1 = 10;

struct SoundValue {
  float* value;
  float lowest;
  float highest;
};

struct SoundValues {
  SoundValue all[kNumSoundValues];
};

SoundValues ListValues(LayerSound& sound) {
  EffectsSettings& effects = sound.effects;
  EffectsSettings& auto_effects = sound.auto_effects;
  return {{{&sound.gain, 0, 8},
           {&sound.drift_cents, 0, 100},
           {&sound.vibrato, 0, 2},
           {&sound.formant_semitones, -24, 24},
           {&sound.bend, -24, 24},
           {&sound.pan.width, 0, 1},
           {&sound.pan.start_note, 0, 127},
           {&sound.pan.floor, 0, 1},
           {&sound.pan.slope, 0, 1},
           {&effects.high_pass_hz, 20, 1000},
           {&effects.drive_percent, 0, 100},
           {&effects.low_boost_hz, 60, 600},
           {&effects.low_boost_db, -12, 12},
           {&effects.high_boost_hz, 1500, 12000},
           {&effects.high_boost_db, -12, 12},
           {&effects.low_pass_hz, 200, 20000},
           {&effects.trim, 0, 16},
           {&sound.auto_gain, 0, 8},
           {&sound.auto_formant_semitones, -24, 24},
           {&auto_effects.high_pass_hz, 20, 1000},
           {&auto_effects.drive_percent, 0, 100},
           {&auto_effects.low_boost_hz, 60, 600},
           {&auto_effects.low_boost_db, -12, 12},
           {&auto_effects.high_boost_hz, 1500, 12000},
           {&auto_effects.high_boost_db, -12, 12},
           {&auto_effects.low_pass_hz, 200, 20000},
           {&auto_effects.trim, 0, 16},
           {&effects.chorus, 0, 1},
           {&auto_effects.chorus, 0, 1},
           {&sound.room_send, 0, 1},
           {&sound.auto_room_send, 0, 1}}};
}

void PutSound(LayerSound sound, bool is_version_3,
              std::vector<uint8_t>& bytes) {
  for (const SoundValue& value : ListValues(sound).all) {
    Put(*value.value, bytes);
  }
  Put<int32_t>(sound.copies, bytes);
  Put(static_cast<int32_t>(sound.pan.mode), bytes);
  const EffectsSettings& effects = sound.effects;
  const EffectsSettings& auto_effects = sound.auto_effects;
  Put<int32_t>(static_cast<int>(effects.enabled) |
                   static_cast<int>(auto_effects.enabled) << 1 |
                   static_cast<int>(effects.drive_model) << 2 |
                   static_cast<int>(auto_effects.drive_model) << 4 |
                   is_version_3 << 6,
               bytes);
}

void PutNote(const PadSnapshot::Note& note, std::vector<uint8_t>& bytes) {
  const int32_t numbers[] = {note.key,   note.copy,    note.copies, note.side,
                             note.group, note.is_just, note.is_auto};
  const float values[] = {
      note.level,        note.target,     note.spread,      note.formant_offset,
      note.glide_factor, note.vowel_home, note.just_target, note.auto_pan};
  Put(numbers, 7, bytes);
  Put(values, 8, bytes);
}

void PutSnapshot(const PadSnapshot& snapshot, std::vector<uint8_t>& bytes) {
  Put(snapshot.sample_rate, bytes);
  Put(snapshot.scale, bytes);
  Put<int32_t>(snapshot.num_samples, bytes);
  Put<int32_t>(snapshot.num_periods, bytes);
  Put<int32_t>(snapshot.num_notes, bytes);
  Put<int32_t>(snapshot.triad.root, bytes);
  Put(static_cast<int32_t>(snapshot.triad.third), bytes);
  PutSound(snapshot.sound, snapshot.is_version_3, bytes);
  for (int i = 0; i < snapshot.num_notes; i++) {
    PutNote(snapshot.notes[i], bytes);
  }
  Put(snapshot.place, snapshot.num_periods, bytes);
  Put(snapshot.length, snapshot.num_periods, bytes);
  Put(snapshot.gain, snapshot.num_periods, bytes);
  Put(snapshot.pitch_offset, snapshot.num_periods, bytes);
  Put(snapshot.samples, snapshot.num_samples, bytes);
}

bool IsWithin(int value, int lowest, int highest) {
  return value >= lowest && value <= highest;
}

// Returns whether all values are finite and at most `limit` from 0.
bool AreWithin(const float* values, int count, float limit) {
  return std::all_of(values, values + count, [limit](float value) {
    return IsFinite(value) && std::fabs(value) <= limit;
  });
}

// Reads a file from its start. The functions return false if what they are to
// read is not all there, or cannot be.
class Reader {
 public:
  Reader(const uint8_t* bytes, size_t size) : next_(bytes), num_left_(size) {}

  bool ReadHeader(int& num_events);
  // `has_snapshot`: a pad follows, to be read with ReadSnapshot().
  bool ReadEvent(double earliest, PadEvent& event, bool& has_snapshot);
  bool ReadSnapshot(PadSnapshot& snapshot);

 private:
  template <typename T>
  bool Read(T* values, int count) {
    const size_t size = sizeof(T) * count;
    if (num_left_ < size) return false;
    std::memcpy(values, next_, size);
    next_ += size;
    num_left_ -= size;
    return true;
  }
  template <typename T>
  bool Read(T& value) {
    return Read(&value, 1);
  }

  bool ReadSizes(PadSnapshot& snapshot);
  bool ReadSound(PadSnapshot& snapshot);
  bool ReadSoundVersion1(LayerSound& sound);
  bool ReadNote(PadSnapshot::Note& note);
  bool ReadVowel(PadSnapshot& snapshot);

  const uint8_t* next_;
  size_t num_left_;
  int version_ = 0;  // 1, 3 or 4
};

bool Reader::ReadHeader(int& num_events) {
  char format[4];
  int32_t count;
  if (!Read(format, 4) || !Read(count)) return false;
  if (std::memcmp(format, "MVP", 3) != 0) return false;
  version_ = format[3] - '0';
  num_events = count;
  return (version_ == 1 || version_ == 3 || version_ == 4) &&
         IsWithin(count, 0, PadTrack::kMaxEvents);
}

bool Reader::ReadEvent(double earliest, PadEvent& event, bool& has_snapshot) {
  uint8_t kind;
  uint8_t source;
  uint8_t has;
  if (!Read(event.time) || !Read(kind) || !Read(source) || !Read(event.value) ||
      !Read(has)) {
    return false;
  }
  if (!IsFinite(event.time) || event.time < earliest ||
      event.time > kLatestTime || !IsWithin(kind, 1, 3) || source > 1 ||
      has > 1 ||
      !IsWithin(event.value, -PadEvent::kMaxValue, PadEvent::kMaxValue)) {
    return false;
  }
  event.pass = 0;
  event.snapshot = -1;
  event.kind = static_cast<PadEvent::Kind>(kind);
  event.source = static_cast<PadEvent::Source>(source);
  has_snapshot = has == 1;
  return has_snapshot == (event.kind == PadEvent::Kind::kCatch);
}

bool Reader::ReadSnapshot(PadSnapshot& snapshot) {
  if (!ReadSizes(snapshot) || !ReadSound(snapshot)) return false;
  for (int i = 0; i < snapshot.num_notes; i++) {
    if (!ReadNote(snapshot.notes[i])) return false;
  }
  return ReadVowel(snapshot);
}

bool Reader::ReadSizes(PadSnapshot& snapshot) {
  int32_t num_samples;
  int32_t num_periods;
  int32_t num_notes;
  int32_t root;
  int32_t third;
  if (!Read(snapshot.sample_rate) || !Read(snapshot.scale) ||
      !Read(num_samples) || !Read(num_periods) || !Read(num_notes) ||
      !Read(root) || !Read(third)) {
    return false;
  }
  if (!AreWithin(&snapshot.sample_rate, 1, 4e5f) ||
      snapshot.sample_rate < 4000 || !AreWithin(&snapshot.scale, 1, 1) ||
      !IsWithin(num_samples, 16, PadSnapshot::kMaxSamples) ||
      !IsWithin(num_periods, 4, Vowel::kMaxPeriods) ||
      !IsWithin(num_notes, 0, VoiceGroup::kMaxVoices) ||
      !IsWithin(root, -1, 11) || (root >= 0 && !IsWithin(third, 3, 4))) {
    return false;
  }
  snapshot.num_samples = num_samples;
  snapshot.num_periods = num_periods;
  snapshot.num_notes = num_notes;
  snapshot.triad = {root, static_cast<Third>(third)};
  return true;
}

bool Reader::ReadSound(PadSnapshot& snapshot) {
  LayerSound& sound = snapshot.sound;
  sound = LayerSound();
  snapshot.is_version_3 = true;
  if (version_ == 1) return ReadSoundVersion1(sound);

  // What an older file does not have is 0.
  float values[kNumSoundValues] = {};
  int32_t copies;
  int32_t pan_mode;
  int32_t switches;
  if (!Read(values,
            version_ == 3 ? kNumSoundValuesVersion3 : kNumSoundValues) ||
      !Read(copies) || !Read(pan_mode) || !Read(switches)) {
    return false;
  }
  const int drive_model = switches >> 2 & 3;
  const int auto_drive_model = switches >> 4 & 3;
  if (!AreWithin(values, kNumSoundValues, 1e5f) || !IsWithin(copies, 1, 3) ||
      !IsWithin(pan_mode, 0, kNumPanModes - 1) || !IsWithin(switches, 0, 127) ||
      drive_model >= kNumDriveModels || auto_drive_model >= kNumDriveModels) {
    return false;
  }

  const SoundValues list = ListValues(sound);
  for (int i = 0; i < kNumSoundValues; i++) {
    const SoundValue& entry = list.all[i];
    *entry.value = std::clamp(values[i], entry.lowest, entry.highest);
  }
  sound.copies = copies;
  sound.pan.mode = static_cast<PanMode>(pan_mode);
  sound.effects.enabled = (switches & 1) != 0;
  sound.auto_effects.enabled = (switches >> 1 & 1) != 0;
  sound.effects.drive_model = static_cast<DriveModel>(drive_model);
  sound.auto_effects.drive_model = static_cast<DriveModel>(auto_drive_model);
  if (version_ == 4) snapshot.is_version_3 = switches >> 6 != 0;
  return true;
}

// Its tone becomes a low-pass filter, and its width a straight pan line from
// A2. Its detune is dropped.
bool Reader::ReadSoundVersion1(LayerSound& sound) {
  float values[kNumSoundValuesVersion1];
  int32_t copies;
  if (!Read(values, kNumSoundValuesVersion1) || !Read(copies) ||
      !AreWithin(values, kNumSoundValuesVersion1, 1e5f) ||
      !IsWithin(copies, 1, 3)) {
    return false;
  }
  const float tone = std::clamp(values[2], 0.f, 1.f);
  const float width = std::clamp(values[3], 0.f, 1.f);
  sound.gain = std::clamp(values[4], 0.f, 8.f);
  sound.drift_cents = std::clamp(values[6], 0.f, 100.f);
  sound.vibrato = std::clamp(values[7], 0.f, 2.f);
  sound.formant_semitones = std::clamp(values[8], -24.f, 24.f);
  sound.bend = std::clamp(values[9], -24.f, 24.f);
  sound.copies = copies;
  sound.pan.mode = PanMode::kCustom;
  sound.pan.start_note = 45;
  sound.pan.floor = 0;
  sound.pan.slope = width / 36;
  sound.effects.low_pass_hz = tone > 0.95f ? 20000 : 250 * std::pow(72.f, tone);
  sound.auto_gain = 0.9f;
  return true;
}

bool Reader::ReadNote(PadSnapshot::Note& note) {
  const bool is_version_1 = version_ == 1;
  int32_t numbers[7] = {};
  float values[8] = {};
  if (!Read(numbers, is_version_1 ? 6 : 7) ||
      !Read(values, is_version_1 ? 7 : 8)) {
    return false;
  }
  const auto [key, copy, copies, side, group, is_just, is_auto] = numbers;
  const auto [level, target, spread, formant_offset, glide_factor, vowel_home,
              just_target, auto_pan] = values;
  if (!IsWithin(key, 0, 127) || !IsWithin(copies, 1, 3) ||
      !IsWithin(copy, 0, copies - 1) || (side != 1 && side != -1) ||
      !AreWithin(values, 8, 200) || target < 0 || target > 127) {
    return false;
  }

  note.key = key;
  note.copy = copy;
  note.copies = copies;
  note.side = side;
  note.group = group;
  note.level = std::clamp(level, 0.f, 8.f);
  note.target = target;
  // The first version placed copies evenly.
  note.spread = std::clamp(spread, -1.f, 1.f);
  if (is_version_1) {
    note.spread = copies > 1 ? 2.f * copy / (copies - 1) - 1 : 0;
  }
  note.formant_offset = std::clamp(formant_offset, -1.f, 1.f);
  note.glide_factor = std::clamp(glide_factor, 0.5f, 2.f);
  note.vowel_home = std::clamp(vowel_home, 0.f, 1.f);
  note.just_target = just_target;
  note.is_just = is_just != 0;
  note.is_auto = is_auto != 0;
  note.auto_pan = std::clamp(auto_pan, -1.f, 1.f);
  return true;
}

bool Reader::ReadVowel(PadSnapshot& snapshot) {
  const int count = snapshot.num_periods;
  if (!Read(snapshot.place, count) || !Read(snapshot.length, count) ||
      !Read(snapshot.gain, count) || !Read(snapshot.pitch_offset, count) ||
      !Read(snapshot.samples, snapshot.num_samples)) {
    return false;
  }
  if (!AreWithin(snapshot.place, count, 1e6f) ||
      !AreWithin(snapshot.length, count, 1e5f) ||
      !AreWithin(snapshot.gain, count, 1e5f) ||
      !AreWithin(snapshot.pitch_offset, count, 1)) {
    return false;
  }
  for (int i = 0; i < count; i++) {
    if (snapshot.place[i] < 0 || snapshot.place[i] >= snapshot.num_samples ||
        snapshot.length[i] < 4) {
      return false;
    }
  }
  return true;
}

// Reads all events into an empty track.
bool ReadEvents(Reader& reader, PadTrack& track) {
  int num_events;
  if (!reader.ReadHeader(num_events)) return false;
  int num_snapshots = 0;
  double earliest = kEarliestTime;
  for (int i = 0; i < num_events; i++) {
    PadEvent event;
    bool has_snapshot;
    if (!reader.ReadEvent(earliest, event, has_snapshot)) return false;
    earliest = event.time;
    if (has_snapshot) {
      if (num_snapshots == PadTrack::kMaxSnapshots) return false;
      PadSnapshot& snapshot = track.snapshot(num_snapshots);
      if (!reader.ReadSnapshot(snapshot)) return false;
      snapshot.is_used = true;
      event.snapshot = num_snapshots++;
    }
    track.Insert(event);
  }
  return true;
}

}  // namespace

std::vector<uint8_t> WritePadTrack(const PadTrack& track) {
  std::vector<uint8_t> bytes;
  Put("MVP4", 4, bytes);
  Put<int32_t>(track.num_events(), bytes);
  for (int i = 0; i < track.num_events(); i++) {
    const PadEvent& event = track.event(i);
    Put(event.time, bytes);
    Put(event.kind, bytes);
    Put(event.source, bytes);
    Put(event.value, bytes);
    Put<uint8_t>(event.snapshot >= 0, bytes);
    if (event.snapshot >= 0) PutSnapshot(track.snapshot(event.snapshot), bytes);
  }
  return bytes;
}

bool ReadPadTrack(const uint8_t* bytes, size_t size, PadTrack& track) {
  track.Clear();
  Reader reader(bytes, size);
  if (ReadEvents(reader, track)) return true;
  track.Clear();
  return false;
}

}  // namespace multivoicer
