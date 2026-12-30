// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "song/song_memory_file.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

#include "song/finite.h"
#include "song/song_memory.h"

namespace multivoicer {

namespace {

constexpr char kFormat[] = {'M', 'V', 'S', '1'};

// Sizes in the file, in bytes.
constexpr size_t kHeaderSize = 16;
constexpr size_t kSettingSize = 9;
constexpr size_t kStretchSize = 16;
constexpr size_t kChangeSize = 12;

template <typename T>
void Put(T value, std::vector<uint8_t>& bytes) {
  const size_t end = bytes.size();
  bytes.resize(end + sizeof value);
  std::memcpy(bytes.data() + end, &value, sizeof value);
}

// Returns the next number and moves on. There must be enough bytes left.
template <typename T>
T Take(const uint8_t*& bytes) {
  T value;
  std::memcpy(&value, bytes, sizeof value);
  bytes += sizeof value;
  return value;
}

// Reads the numbers of settings, stretches and changes, and makes that many in
// `contents`. Returns false if they do not fit the memory or the file.
bool ReadHeader(const uint8_t*& bytes, size_t size, const SongMemory& memory,
                SongContents& contents) {
  if (size < kHeaderSize || std::memcmp(bytes, kFormat, sizeof kFormat)) {
    return false;
  }
  bytes += sizeof kFormat;
  const auto num_settings = Take<int32_t>(bytes);
  const auto num_stretches = Take<int32_t>(bytes);
  const auto num_changes = Take<int32_t>(bytes);
  if (num_settings < 1 || num_settings > memory.num_settings() ||
      num_stretches < 0 || num_stretches > SongMemory::kMaxStretches ||
      num_changes < 0 || num_changes > memory.capacity() ||
      (num_changes && !num_stretches) ||
      size != kHeaderSize + kSettingSize * num_settings +
                  kStretchSize * num_stretches + kChangeSize * num_changes) {
    return false;
  }
  contents.settings.resize(num_settings);
  contents.stretches.resize(num_stretches);
  contents.changes.resize(num_changes);
  return true;
}

// These read the next part of the file into the places that ReadHeader() made.
// They return false if something in it cannot be.
bool ReadSettings(const uint8_t*& bytes, const float* lowest,
                  const float* highest, SongContents& contents) {
  int num_left = static_cast<int>(contents.changes.size());
  for (size_t k = 0; k < contents.settings.size(); k++) {
    const auto base = Take<float>(bytes);
    const auto num_changes = Take<int32_t>(bytes);
    const auto left_to_host = Take<uint8_t>(bytes);
    if (!IsFinite(base) || num_changes < 0 || num_changes > num_left ||
        left_to_host > 1) {
      return false;
    }
    contents.settings[k] = {std::clamp(base, lowest[k], highest[k]),
                            left_to_host == 1, num_changes};
    num_left -= num_changes;
  }
  return num_left == 0;
}

bool ReadStretches(const uint8_t*& bytes, SongContents& contents) {
  const SongStretch* previous = nullptr;
  for (SongStretch& stretch : contents.stretches) {
    stretch.begin = Take<double>(bytes);
    stretch.end = Take<double>(bytes);
    if (!IsFinite(stretch.begin) || !IsFinite(stretch.end) ||
        stretch.begin < -SongMemory::kFurthestTime ||
        stretch.end > SongMemory::kFurthestTime ||
        stretch.begin >= stretch.end ||
        (previous && stretch.begin <= previous->end)) {
      return false;
    }
    previous = &stretch;
  }
  return true;
}

bool ReadChanges(const uint8_t*& bytes, const float* lowest,
                 const float* highest, SongContents& contents) {
  auto change = contents.changes.begin();
  for (size_t k = 0; k < contents.settings.size(); k++) {
    double earliest = -SongMemory::kFurthestTime;
    for (int i = 0; i < contents.settings[k].num_changes; i++, ++change) {
      const auto time = Take<double>(bytes);
      const auto value = Take<float>(bytes);
      if (!IsFinite(time) || !IsFinite(value) || time < earliest ||
          time > SongMemory::kFurthestTime) {
        return false;
      }
      *change = {time, std::clamp(value, lowest[k], highest[k])};
      earliest = time;
    }
  }
  return true;
}

}  // namespace

std::vector<uint8_t> WriteSongMemory(const SongMemory& memory) {
  const SongContents contents = memory.Contents();
  std::vector<uint8_t> bytes(std::begin(kFormat), std::end(kFormat));
  bytes.reserve(kHeaderSize + kSettingSize * contents.settings.size() +
                kStretchSize * contents.stretches.size() +
                kChangeSize * contents.changes.size());

  Put(static_cast<int32_t>(contents.settings.size()), bytes);
  Put(static_cast<int32_t>(contents.stretches.size()), bytes);
  Put(static_cast<int32_t>(contents.changes.size()), bytes);
  for (const SongContents::Setting& setting : contents.settings) {
    Put(setting.base, bytes);
    Put(static_cast<int32_t>(setting.num_changes), bytes);
    Put(static_cast<uint8_t>(setting.left_to_host), bytes);
  }
  for (const SongStretch& stretch : contents.stretches) {
    Put(stretch.begin, bytes);
    Put(stretch.end, bytes);
  }
  for (const SongChange& change : contents.changes) {
    Put(change.time, bytes);
    Put(change.value, bytes);
  }
  return bytes;
}

bool ReadSongMemory(const uint8_t* bytes, size_t size, const float* lowest,
                    const float* highest, SongMemory& memory) {
  memory.Clear();
  SongContents contents;
  if (!ReadHeader(bytes, size, memory, contents) ||
      !ReadSettings(bytes, lowest, highest, contents) ||
      !ReadStretches(bytes, contents) ||
      !ReadChanges(bytes, lowest, highest, contents)) {
    return false;
  }
  memory.Restore(contents);
  return true;
}

}  // namespace multivoicer
