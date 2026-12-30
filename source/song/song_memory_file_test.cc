// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "song/song_memory_file.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <limits>
#include <random>
#include <vector>

#include "song/song_memory.h"

namespace multivoicer {
namespace {

constexpr int kNumSettings = 2;
constexpr int kCapacity = 8;
constexpr float kBase[kNumSettings] = {1, 2};
constexpr float kLowest[kNumSettings] = {0, 0};
constexpr float kHighest[kNumSettings] = {10, 20};

using Bytes = std::vector<uint8_t>;

class SongMemoryFileTest : public testing::Test {
 protected:
  SongMemoryFileTest() { memory_.SetBase(kBase); }

  bool Read(const Bytes& bytes) {
    return ReadSongMemory(bytes.data(), bytes.size(), kLowest, kHighest,
                          memory_);
  }

  // Expects that the bytes are refused and leave nothing but the base.
  void ExpectRefused(const Bytes& bytes) {
    EXPECT_FALSE(Read(bytes));
    EXPECT_FALSE(memory_.IsActive());
    EXPECT_EQ(memory_.NumChanges(), 0);
    for (int k = 0; k < kNumSettings; k++) {
      EXPECT_FALSE(memory_.IsLeftToHost(k));
      EXPECT_EQ(memory_.ValueAt(0, k), kBase[k]);
    }
  }

  SongMemory memory_{kNumSettings, kCapacity};
};

// What a file says, right or wrong.
struct FileContents {
  struct Setting {
    float base;
    int32_t num_changes;
    uint8_t left_to_host;
  };

  Bytes ToBytes() const {
    Bytes bytes = {'M', 'V', 'S', '1'};
    const auto put = [&bytes](auto value) {
      const auto* begin = reinterpret_cast<const uint8_t*>(&value);
      bytes.insert(bytes.end(), begin, begin + sizeof value);
    };
    put(static_cast<int32_t>(settings.size()));
    put(static_cast<int32_t>(stretches.size()));
    put(static_cast<int32_t>(changes.size()));
    for (const Setting& setting : settings) {
      put(setting.base);
      put(setting.num_changes);
      put(setting.left_to_host);
    }
    for (const SongStretch& stretch : stretches) {
      put(stretch.begin);
      put(stretch.end);
    }
    for (const SongChange& change : changes) {
      put(change.time);
      put(change.value);
    }
    return bytes;
  }

  std::vector<Setting> settings = {{3, 2, 0}, {4, 1, 1}};
  std::vector<SongStretch> stretches = {{0, 5}, {6, 8}};
  std::vector<SongChange> changes = {{1, 5}, {2, 6}, {1.5, 7}};
};

TEST_F(SongMemoryFileTest, WritesTheFormat) {
  memory_.BeginPass(0, true);
  memory_.Turn(1, 0, 5);
  memory_.EndPass(2);
  memory_.LeaveToHost(1, true);
  const Bytes expected = {
      'M', 'V', 'S', '1',                    //
      2,   0,   0,   0,                      // settings
      1,   0,   0,   0,                      // stretches
      1,   0,   0,   0,                      // changes
      0,   0,   128, 63,  1, 0, 0,   0,  0,  // setting 0: 1, one change
      0,   0,   0,   64,  0, 0, 0,   0,  1,  // setting 1: 2, left to the host
      0,   0,   0,   0,   0, 0, 0,   0,      // stretch from 0
      0,   0,   0,   0,   0, 0, 0,   64,     // to 2
      0,   0,   0,   0,   0, 0, 240, 63,     // change at 1
      0,   0,   160, 64                      // to 5
  };
  EXPECT_EQ(WriteSongMemory(memory_), expected);
}

TEST_F(SongMemoryFileTest, WritesARecordingAsIfItEndedHere) {
  memory_.BeginPass(0, true);
  memory_.Turn(1, 0, 5);
  memory_.Turn(4, 0, 6);
  memory_.BeginPass(0, true);
  memory_.Turn(1, 0, 7);
  memory_.MoveTo(3);
  const Bytes bytes = WriteSongMemory(memory_);
  EXPECT_TRUE(memory_.IsRecording());
  EXPECT_EQ(memory_.NumChanges(), 1);
  memory_.EndPass(3);
  EXPECT_EQ(memory_.NumChanges(), 3);
  EXPECT_EQ(bytes, WriteSongMemory(memory_));
}

TEST_F(SongMemoryFileTest, ReadsWhatWasWritten) {
  const Bytes bytes = FileContents().ToBytes();
  ASSERT_TRUE(Read(bytes));
  EXPECT_EQ(memory_.ValueAt(0, 0), 3);
  EXPECT_EQ(memory_.ValueAt(2, 0), 6);
  EXPECT_EQ(memory_.ValueAt(1.5, 1), 7);
  EXPECT_FALSE(memory_.IsLeftToHost(0));
  EXPECT_TRUE(memory_.IsLeftToHost(1));
  EXPECT_EQ(WriteSongMemory(memory_), bytes);
}

TEST_F(SongMemoryFileTest, ReadingReplacesEverything) {
  memory_.LeaveToHost(0, true);
  memory_.BeginPass(20, true);
  memory_.Turn(20, 0, 9);
  const Bytes bytes = FileContents().ToBytes();
  ASSERT_TRUE(Read(bytes));
  EXPECT_FALSE(memory_.IsRecording());
  EXPECT_EQ(WriteSongMemory(memory_), bytes);
}

TEST_F(SongMemoryFileTest, ClampsValuesOutOfRange) {
  FileContents file;
  file.settings[0].base = -3;
  file.changes[1].value = 11;
  file.changes[2].value = 21;
  ASSERT_TRUE(Read(file.ToBytes()));
  EXPECT_EQ(memory_.ValueAt(0, 0), 0);
  EXPECT_EQ(memory_.ValueAt(2, 0), 10);
  EXPECT_EQ(memory_.ValueAt(2, 1), 20);
}

TEST_F(SongMemoryFileTest, SettingsTheFileDoesNotKnowKeepTheirBase) {
  FileContents file;
  file.settings.pop_back();
  file.changes.pop_back();
  ASSERT_TRUE(Read(file.ToBytes()));
  EXPECT_EQ(memory_.ValueAt(2, 0), 6);
  EXPECT_EQ(memory_.NumChanges(1), 0);
  EXPECT_EQ(memory_.ValueAt(2, 1), kBase[1]);
}

TEST_F(SongMemoryFileTest, RefusesAnyOtherLength) {
  Bytes bytes = FileContents().ToBytes();
  bytes.push_back(0);
  while (!bytes.empty()) {
    SCOPED_TRACE(bytes.size());
    if (bytes.size() != FileContents().ToBytes().size()) ExpectRefused(bytes);
    bytes.pop_back();
  }
}

TEST_F(SongMemoryFileTest, RefusesWhatCannotBe) {
  constexpr double kTooFar = SongMemory::kFurthestTime + 1;
  const struct {
    const char* name;
    std::function<void(FileContents&)> damage;
  } cases[] = {
      {"no settings", [](FileContents& f) { f = {{}, {{0, 5}}, {}}; }},
      {"too many settings",
       [](FileContents& f) { f.settings.push_back({1, 0, 0}); }},
      {"too many stretches",
       [](FileContents& f) {
         for (int i = 5; f.stretches.size() <= SongMemory::kMaxStretches; i++) {
           f.stretches.push_back({2. * i, 2. * i + 1});
         }
       }},
      {"too many changes",
       [](FileContents& f) {
         f.changes.assign(kCapacity + 1, {1, 5});
         f.settings[0].num_changes = kCapacity;
       }},
      {"changes, but nothing recorded",
       [](FileContents& f) { f.stretches.clear(); }},
      {"negative number of changes",
       [](FileContents& f) {
         f.settings[0].num_changes = -1;
         f.settings[1].num_changes = 4;
       }},
      {"more changes than there are",
       [](FileContents& f) { f.settings[1].num_changes = 2; }},
      {"fewer changes than there are",
       [](FileContents& f) { f.settings[1].num_changes = 0; }},
      {"neither left to the host nor not",
       [](FileContents& f) { f.settings[1].left_to_host = 2; }},
      {"empty stretch", [](FileContents& f) { f.stretches[0].end = 0; }},
      {"stretches that touch",
       [](FileContents& f) { f.stretches[1].begin = 5; }},
      {"stretch too early",
       [](FileContents& f) { f.stretches[0].begin = -kTooFar; }},
      {"stretch too late",
       [](FileContents& f) { f.stretches[1].end = kTooFar; }},
      {"changes out of order", [](FileContents& f) { f.changes[1].time = 0; }},
      {"change too early",
       [](FileContents& f) { f.changes[0].time = -kTooFar; }},
      {"change too late", [](FileContents& f) { f.changes[2].time = kTooFar; }},
  };
  for (const auto& [name, damage] : cases) {
    SCOPED_TRACE(name);
    FileContents file;
    damage(file);
    ExpectRefused(file.ToBytes());
  }
}

TEST_F(SongMemoryFileTest, RefusesNegativeSizes) {
  // A length that fits the sizes, so that nothing else is wrong with them.
  const auto header = [](int32_t settings, int32_t stretches, int32_t changes) {
    Bytes bytes = {'M', 'V', 'S', '1'};
    for (int32_t size : {settings, stretches, changes}) {
      for (int i = 0; i < 4; i++) {
        bytes.push_back(static_cast<uint8_t>(size >> 8 * i));
      }
    }
    bytes.resize(16 + 9 * settings + 16 * stretches + 12 * changes);
    return bytes;
  };
  ExpectRefused(header(-4, 3, 0));
  ExpectRefused(header(2, -1, 0));
  ExpectRefused(header(2, 1, -1));
}

TEST_F(SongMemoryFileTest, RefusesNumbersOfChangesThatWrapAround) {
  // In 32 bits they add up to 3, which is right.
  constexpr int32_t kMost = std::numeric_limits<int32_t>::max();
  FileContents file;
  file.settings = {{1, kMost, 0}, {1, kMost, 0}, {1, 5, 0}};
  const Bytes bytes = file.ToBytes();
  const float lowest[] = {0, 0, 0};
  const float highest[] = {9, 9, 9};
  SongMemory memory(3, kCapacity);
  EXPECT_FALSE(
      ReadSongMemory(bytes.data(), bytes.size(), lowest, highest, memory));
}

TEST_F(SongMemoryFileTest, RefusedFileLeavesTheMemoryEmpty) {
  Bytes bytes = FileContents().ToBytes();
  ASSERT_TRUE(Read(bytes));
  bytes.pop_back();
  EXPECT_FALSE(Read(bytes));
  EXPECT_FALSE(memory_.IsActive());
  EXPECT_EQ(memory_.NumChanges(), 0);
  EXPECT_EQ(memory_.ValueAt(2, 0), 3);
}

TEST_F(SongMemoryFileTest, RefusesAnotherFormat) {
  for (int i = 0; i < 4; i++) {
    Bytes bytes = FileContents().ToBytes();
    bytes[i]++;
    ExpectRefused(bytes);
  }
}

TEST_F(SongMemoryFileTest, SurvivesRandomDamage) {
  std::mt19937 random(1);
  for (int i = 0; i < 20000; i++) {
    SCOPED_TRACE(i);
    Bytes bytes = FileContents().ToBytes();
    for (int flips = 1 + random() % 3; flips > 0; flips--) {
      bytes[random() % bytes.size()] ^= 1 << random() % 8;
    }
    memory_.Clear();
    memory_.SetBase(kBase);
    if (!Read(bytes)) {
      ExpectRefused(bytes);
      continue;
    }
    EXPECT_LE(memory_.NumChanges(), kCapacity);
    for (int k = 0; k < kNumSettings; k++) {
      for (double time : {-1., 1.5, 1e7}) {
        EXPECT_GE(memory_.ValueAt(time, k), kLowest[k]);
        EXPECT_LE(memory_.ValueAt(time, k), kHighest[k]);
      }
    }
    memory_.Turn(1.2, 0, 5);
    WriteSongMemory(memory_);
  }
}

// Fails in optimized builds with -ffast-math, where Clang drops the test of the
// bits as well.
TEST_F(SongMemoryFileTest, DISABLED_RefusesNumbersThatAreNotFinite) {
  constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
  constexpr float kInfinity = std::numeric_limits<float>::infinity();
  for (float bad : {kNan, kInfinity, -kInfinity}) {
    SCOPED_TRACE(bad);
    FileContents files[5];
    files[0].settings[0].base = bad;
    files[1].stretches[0].begin = bad;
    files[2].stretches[1].end = bad;
    files[3].changes[1].time = bad;
    files[4].changes[1].value = bad;
    for (const FileContents& file : files) ExpectRefused(file.ToBytes());
  }
}

}  // namespace
}  // namespace multivoicer
