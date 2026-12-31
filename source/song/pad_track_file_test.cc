// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "song/pad_track_file.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <vector>

#include "dsp/drive.h"
#include "dsp/effects_strip.h"
#include "engine/layer_sound.h"
#include "engine/pad_snapshot.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/just_intonation.h"
#include "music/pan_shape.h"
#include "song/pad_track.h"

namespace multivoicer {
namespace {

using Bytes = std::vector<uint8_t>;

// What a file says, right or wrong: a clicked catch, then a transpose by the
// host.
struct FileContents {
  explicit FileContents(char version = '4') : version(version) {
    if (version == '3') sound.resize(27);
    if (version != '1') return;
    // width and tone are the numbers 3 and 2; 0, 1 and 5 are not used
    sound = {9, 9, 0.5f, 0.5f, 2, 9, 30, 1, -3, 4};
    note_numbers.pop_back();
    note_values.pop_back();
  }

  Bytes ToBytes() const {
    Bytes bytes = {'M', 'V', 'P', static_cast<uint8_t>(version)};
    const auto put = [&bytes](auto value) {
      const auto* begin = reinterpret_cast<const uint8_t*>(&value);
      bytes.insert(bytes.end(), begin, begin + sizeof value);
    };
    const auto put_all = [&put](const auto& values) {
      for (const auto value : values) put(value);
    };
    put(num_events);
    put(catch_time);
    put_all(catch_bytes);
    put(sample_rate);
    put(scale);
    put_all(sizes);
    put_all(sound);
    put(copies);
    if (version != '1') put_all(std::vector<int32_t>{pan_mode, switches});
    put_all(note_numbers);
    put_all(note_values);
    put_all(place);
    put_all(length);
    put_all(gain);
    put_all(pitch_offset);
    put_all(samples);
    put(transpose_time);
    put_all(transpose_bytes);
    return bytes;
  }

  char version;
  int32_t num_events = 2;
  double catch_time = 1.5;
  std::vector<uint8_t> catch_bytes = {1, 1, 1, 1};  // kind, source, value, pad
  float sample_rate = 44100;
  float scale = 0.5f;
  std::vector<int32_t> sizes = {16, 4, 1, 7, 3};  // ..., root, third
  std::vector<float> sound = {
      2,  30,   1,    -3,  4,   0.25f, 50,   0.125f, 0.5f,  30, 40,
      70, 5,    1600, -6,  300, 3,     1.5f, 6,      31,    41, 71,
      6,  1601, -7,   301, 4,   0.75f, 0.5f, 0.375f, 0.625f};
  int32_t copies = 2;
  int32_t pan_mode = 2;
  int32_t switches = 1 | 1 << 2 | 2 << 4;
  std::vector<int32_t> note_numbers = {60, 1, 3, -1, 5, 1, 1};
  std::vector<float> note_values = {2,     61,    0.5f, -0.25f,
                                    1.25f, 0.75f, 62,   -0.5f};
  std::vector<float> place = {0, 4, 8, 15};
  std::vector<float> length = {4, 5, 6, 7};
  std::vector<float> gain = {1, 2, 3, 4};
  std::vector<float> pitch_offset = {0, 0.25f, -0.25f, 1};
  std::vector<int16_t> samples = {0, 1, 2,  3,  4,  5,  6,  7,
                                  8, 9, 10, 11, 12, 13, 14, -15};
  double transpose_time = 2.5;
  std::vector<uint8_t> transpose_bytes = {3, 0, 0xFB, 0};  // by -5
};

class PadTrackFileTest : public testing::Test {
 protected:
  bool Read(const Bytes& bytes) {
    return ReadPadTrack(bytes.data(), bytes.size(), track_);
  }

  void ExpectRefused(const Bytes& bytes) {
    EXPECT_FALSE(Read(bytes));
    EXPECT_EQ(track_.num_events(), 0);
    for (int i = 0; i < PadTrack::kMaxSnapshots; i++) {
      EXPECT_FALSE(track_.snapshot(i).is_used);
    }
  }

  // Too large for the stack.
  std::unique_ptr<PadTrack> owner_ = std::make_unique<PadTrack>();
  PadTrack& track_ = *owner_;
};

void ExpectEffects(const EffectsSettings& effects,
                   const std::vector<float>& expected) {
  EXPECT_EQ(
      (std::vector<float>{effects.high_pass_hz, effects.drive_percent,
                          effects.low_boost_hz, effects.low_boost_db,
                          effects.high_boost_hz, effects.high_boost_db,
                          effects.low_pass_hz, effects.trim, effects.chorus}),
      expected);
}

TEST_F(PadTrackFileTest, WritesWhatItRead) {
  for (const int32_t is_version_3 : {0, 1}) {
    FileContents file;
    file.switches |= is_version_3 << 6;
    ASSERT_TRUE(Read(file.ToBytes()));
    EXPECT_EQ(WritePadTrack(track_), file.ToBytes());
  }
}

TEST_F(PadTrackFileTest, ReadsTheEvents) {
  ASSERT_TRUE(Read(FileContents().ToBytes()));
  ASSERT_EQ(track_.num_events(), 2);
  EXPECT_EQ(track_.event(0).time, 1.5);
  EXPECT_EQ(track_.event(0).kind, PadEvent::Kind::kCatch);
  EXPECT_EQ(track_.event(0).source, PadEvent::Source::kClick);
  EXPECT_EQ(track_.event(0).value, 1);
  EXPECT_EQ(track_.event(0).snapshot, 0);
  EXPECT_EQ(track_.event(0).pass, 0u);
  EXPECT_TRUE(track_.snapshot(0).is_used);
  EXPECT_EQ(track_.event(1).time, 2.5);
  EXPECT_EQ(track_.event(1).kind, PadEvent::Kind::kTranspose);
  EXPECT_EQ(track_.event(1).source, PadEvent::Source::kHost);
  EXPECT_EQ(track_.event(1).value, -5);
  EXPECT_EQ(track_.event(1).snapshot, -1);
}

TEST_F(PadTrackFileTest, ReadsTheSound) {
  ASSERT_TRUE(Read(FileContents().ToBytes()));
  const PadSnapshot& snapshot = track_.snapshot(0);
  EXPECT_FALSE(snapshot.is_version_3);
  const LayerSound& sound = snapshot.sound;
  EXPECT_EQ(sound.gain, 2);
  EXPECT_EQ(sound.drift_cents, 30);
  EXPECT_EQ(sound.vibrato, 1);
  EXPECT_EQ(sound.formant_semitones, -3);
  EXPECT_EQ(sound.bend, 4);
  EXPECT_EQ(sound.copies, 2);
  EXPECT_EQ(sound.pan.mode, PanMode::kChoir);
  EXPECT_EQ(sound.pan.width, 0.25f);
  EXPECT_EQ(sound.pan.start_note, 50);
  EXPECT_EQ(sound.pan.floor, 0.125f);
  EXPECT_EQ(sound.pan.slope, 0.5f);
  EXPECT_EQ(sound.auto_gain, 1.5f);
  EXPECT_EQ(sound.auto_formant_semitones, 6);
  EXPECT_EQ(sound.room_send, 0.375f);
  EXPECT_EQ(sound.auto_room_send, 0.625f);
  ExpectEffects(sound.effects, {30, 40, 70, 5, 1600, -6, 300, 3, 0.75f});
  ExpectEffects(sound.auto_effects, {31, 41, 71, 6, 1601, -7, 301, 4, 0.5f});
  EXPECT_TRUE(sound.effects.enabled);
  EXPECT_FALSE(sound.auto_effects.enabled);
  EXPECT_EQ(sound.effects.drive_model, DriveModel::kTube);
  EXPECT_EQ(sound.auto_effects.drive_model, DriveModel::kClip);
}

TEST_F(PadTrackFileTest, ReadsTheChordAndTheVowel) {
  ASSERT_TRUE(Read(FileContents().ToBytes()));
  const PadSnapshot& snapshot = track_.snapshot(0);
  EXPECT_EQ(snapshot.triad.root, 7);
  EXPECT_EQ(snapshot.triad.third, static_cast<Third>(3));
  ASSERT_EQ(snapshot.num_notes, 1);
  const PadSnapshot::Note& note = snapshot.notes[0];
  EXPECT_EQ(note.key, 60);
  EXPECT_EQ(note.copy, 1);
  EXPECT_EQ(note.copies, 3);
  EXPECT_EQ(note.side, -1);
  EXPECT_EQ(note.group, 5);
  EXPECT_TRUE(note.is_just);
  EXPECT_TRUE(note.is_auto);
  EXPECT_EQ(note.level, 2);
  EXPECT_EQ(note.target, 61);
  EXPECT_EQ(note.spread, 0.5f);
  EXPECT_EQ(note.formant_offset, -0.25f);
  EXPECT_EQ(note.glide_factor, 1.25f);
  EXPECT_EQ(note.vowel_home, 0.75f);
  EXPECT_EQ(note.just_target, 62);
  EXPECT_EQ(note.auto_pan, -0.5f);
  EXPECT_EQ(snapshot.sample_rate, 44100);
  EXPECT_EQ(snapshot.scale, 0.5f);
  EXPECT_EQ(snapshot.num_samples, 16);
  EXPECT_EQ(snapshot.num_periods, 4);
  EXPECT_EQ(snapshot.place[3], 15);
  EXPECT_EQ(snapshot.length[3], 7);
  EXPECT_EQ(snapshot.gain[3], 4);
  EXPECT_EQ(snapshot.pitch_offset[3], 1);
  EXPECT_EQ(snapshot.samples[15], -15);
}

TEST_F(PadTrackFileTest, Version3HasNoChorusAndNoRoom) {
  FileContents file('3');
  ASSERT_TRUE(Read(file.ToBytes()));
  const PadSnapshot& snapshot = track_.snapshot(0);
  EXPECT_TRUE(snapshot.is_version_3);
  EXPECT_EQ(snapshot.sound.effects.chorus, 0);
  EXPECT_EQ(snapshot.sound.auto_effects.chorus, 0);
  EXPECT_EQ(snapshot.sound.room_send, 0);
  EXPECT_EQ(snapshot.sound.auto_room_send, 0);
  EXPECT_EQ(snapshot.sound.auto_effects.trim, 4);
}

TEST_F(PadTrackFileTest, Version1IsTranslated) {
  ASSERT_TRUE(Read(FileContents('1').ToBytes()));
  const PadSnapshot& snapshot = track_.snapshot(0);
  EXPECT_TRUE(snapshot.is_version_3);
  const LayerSound& sound = snapshot.sound;
  EXPECT_EQ(sound.gain, 2);
  EXPECT_EQ(sound.drift_cents, 30);
  EXPECT_EQ(sound.vibrato, 1);
  EXPECT_EQ(sound.formant_semitones, -3);
  EXPECT_EQ(sound.bend, 4);
  EXPECT_EQ(sound.copies, 2);
  EXPECT_EQ(sound.auto_gain, 0.9f);
  EXPECT_EQ(sound.pan.mode, PanMode::kCustom);
  EXPECT_FLOAT_EQ(sound.pan.LimitAt(45), 0);
  EXPECT_FLOAT_EQ(sound.pan.LimitAt(81), 0.5f);
  EXPECT_FLOAT_EQ(sound.effects.low_pass_hz, 250 * std::sqrt(72.f));
  const PadSnapshot::Note& note = snapshot.notes[0];
  EXPECT_TRUE(note.is_just);
  EXPECT_FALSE(note.is_auto);
  EXPECT_EQ(note.auto_pan, 0);
  EXPECT_EQ(snapshot.samples[15], -15);
}

TEST_F(PadTrackFileTest, Version1WithFullToneHasNoLowPass) {
  FileContents file('1');
  file.sound[2] = 0.96f;
  ASSERT_TRUE(Read(file.ToBytes()));
  EXPECT_EQ(track_.snapshot(0).sound.effects.low_pass_hz, 20000);
}

TEST_F(PadTrackFileTest, Version1SpreadsCopiesEvenly) {
  const struct {
    int copy;
    int copies;
    float spread;
  } cases[] = {{0, 1, 0}, {0, 2, -1}, {1, 2, 1}, {1, 3, 0}, {2, 3, 1}};
  for (const auto& c : cases) {
    SCOPED_TRACE(testing::Message() << c.copy << " of " << c.copies);
    FileContents file('1');
    file.note_numbers[1] = c.copy;
    file.note_numbers[2] = c.copies;
    ASSERT_TRUE(Read(file.ToBytes()));
    EXPECT_EQ(track_.snapshot(0).notes[0].spread, c.spread);
  }
}

TEST_F(PadTrackFileTest, ClampsTheValuesOfASound) {
  const std::vector<float> lowest = {
      0, 0, 0,   -24, -24, 0,  0,   0,    0,   20,  0, 60, -12, 1500, -12, 200,
      0, 0, -24, 20,  0,   60, -12, 1500, -12, 200, 0, 0,  0,   0,    0};
  const std::vector<float> highest = {
      8,   100,   2,     24,    24,    1,  127, 1,  1,    1000, 100,
      600, 12,    12000, 12,    20000, 16, 8,   24, 1000, 100,  600,
      12,  12000, 12,    20000, 16,    1,  1,   1,  1};
  const struct {
    float written;
    const std::vector<float>& read;
  } cases[] = {{-1e5f, lowest}, {1e5f, highest}};
  for (const auto& c : cases) {
    FileContents file;
    file.sound.assign(31, c.written);
    ASSERT_TRUE(Read(file.ToBytes()));
    file.sound = c.read;
    EXPECT_EQ(WritePadTrack(track_), file.ToBytes());
  }
}

TEST_F(PadTrackFileTest, ClampsTheValuesOfAVersion1Sound) {
  FileContents file('1');
  file.sound.assign(10, 1e5f);
  ASSERT_TRUE(Read(file.ToBytes()));
  const LayerSound& high = track_.snapshot(0).sound;
  EXPECT_EQ(high.gain, 8);
  EXPECT_EQ(high.drift_cents, 100);
  EXPECT_EQ(high.vibrato, 2);
  EXPECT_EQ(high.formant_semitones, 24);
  EXPECT_EQ(high.bend, 24);
  EXPECT_FLOAT_EQ(high.pan.LimitAt(81), 1);

  file.sound.assign(10, -1e5f);
  ASSERT_TRUE(Read(file.ToBytes()));
  const LayerSound& low = track_.snapshot(0).sound;
  EXPECT_EQ(low.gain, 0);
  EXPECT_EQ(low.drift_cents, 0);
  EXPECT_EQ(low.vibrato, 0);
  EXPECT_EQ(low.formant_semitones, -24);
  EXPECT_EQ(low.bend, -24);
  EXPECT_FLOAT_EQ(low.effects.low_pass_hz, 250);
  EXPECT_FLOAT_EQ(low.pan.LimitAt(81), 0);
}

TEST_F(PadTrackFileTest, ClampsTheValuesOfANote) {
  const struct {
    float written;
    std::vector<float> read;
  } cases[] = {{-200, {0, 61, -1, -1, 0.5f, 0, -200, -1}},
               {200, {8, 61, 1, 1, 2, 1, 200, 1}}};
  for (const auto& c : cases) {
    FileContents file;
    file.note_values.assign(8, c.written);
    file.note_values[1] = 61;
    ASSERT_TRUE(Read(file.ToBytes()));
    file.note_values = c.read;
    EXPECT_EQ(WritePadTrack(track_), file.ToBytes());
  }
}

TEST_F(PadTrackFileTest, ReadingReplacesEverything) {
  track_.snapshot(5).is_used = true;
  track_.Insert({9, 1, 5, PadEvent::Kind::kCatch, PadEvent::Source::kHost, 0});
  ASSERT_TRUE(Read(FileContents().ToBytes()));
  EXPECT_EQ(track_.num_events(), 2);
  EXPECT_FALSE(track_.snapshot(5).is_used);
}

TEST_F(PadTrackFileTest, RefusesAFileThatEndsEarly) {
  for (const char version : {'1', '3', '4'}) {
    Bytes bytes = FileContents(version).ToBytes();
    ASSERT_TRUE(Read(bytes));
    while (!bytes.empty()) {
      bytes.pop_back();
      SCOPED_TRACE(testing::Message() << version << ", " << bytes.size());
      ExpectRefused(bytes);
    }
  }
}

TEST_F(PadTrackFileTest, RefusesUnknownFormats) {
  ExpectRefused(FileContents('2').ToBytes());
  ExpectRefused(FileContents('5').ToBytes());
  Bytes bytes = FileContents().ToBytes();
  bytes[2] = 'S';
  ExpectRefused(bytes);
}

TEST_F(PadTrackFileTest, RefusesMoreThanTheTrackHolds) {
  // A track of transposes is short and has all its events.
  const auto transposes = [](int32_t count) {
    Bytes bytes = {'M', 'V', 'P', '4'};
    for (int i = 0; i < 4; i++) bytes.push_back(count >> 8 * i & 255);
    for (int i = 0; i < count; i++) {
      bytes.insert(bytes.end(), {0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 1, 0});
    }
    return bytes;
  };
  EXPECT_TRUE(Read(transposes(PadTrack::kMaxEvents)));
  ExpectRefused(transposes(PadTrack::kMaxEvents + 1));

  // The pads of a file, over and over.
  const auto pads = [](int32_t count) {
    FileContents file;
    file.transpose_time = file.catch_time;
    const Bytes both = file.ToBytes();
    Bytes bytes(both.begin(), both.begin() + 4);
    for (int i = 0; i < 4; i++) bytes.push_back(count >> 8 * i & 255);
    for (int i = 0; i < count; i++) {
      bytes.insert(bytes.end(), both.begin() + 8, both.end() - 12);
    }
    return bytes;
  };
  EXPECT_TRUE(Read(pads(PadTrack::kMaxSnapshots)));
  ExpectRefused(pads(PadTrack::kMaxSnapshots + 1));
}

TEST_F(PadTrackFileTest, RefusesWhatCannotBe) {
  // Static, since not every compiler lets a lambda use them otherwise.
  static constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
  static constexpr float kInfinity = std::numeric_limits<float>::infinity();
  const struct {
    const char* name;
    std::function<void(FileContents&)> damage;
  } cases[] = {
      {"fewer than no events", [](auto& f) { f.num_events = -1; }},
      {"time is not a number", [](auto& f) { f.catch_time = kNan; }},
      {"time is infinite", [](auto& f) { f.transpose_time = kInfinity; }},
      {"time goes back", [](auto& f) { f.transpose_time = 1; }},
      {"time is too early", [](auto& f) { f.catch_time = -2e9; }},
      {"time is too late", [](auto& f) { f.transpose_time = 1.1e7; }},
      {"kind 0", [](auto& f) { f.transpose_bytes[0] = 0; }},
      {"kind 4", [](auto& f) { f.transpose_bytes[0] = 4; }},
      {"source 2", [](auto& f) { f.transpose_bytes[1] = 2; }},
      {"value 25", [](auto& f) { f.transpose_bytes[2] = 25; }},
      {"value -25", [](auto& f) { f.transpose_bytes[2] = 0xE7; }},
      {"value -128", [](auto& f) { f.transpose_bytes[2] = 0x80; }},
      {"pad mark 2", [](auto& f) { f.transpose_bytes[3] = 2; }},
      {"a pad without a catch", [](auto& f) { f.catch_bytes[0] = 2; }},
      {"a catch without a pad", [](auto& f) { f.transpose_bytes[0] = 1; }},
      {"sample rate too low", [](auto& f) { f.sample_rate = 3999; }},
      {"sample rate too high", [](auto& f) { f.sample_rate = 4.1e5f; }},
      {"sample rate not a number", [](auto& f) { f.sample_rate = kNan; }},
      {"scale too large", [](auto& f) { f.scale = 1.1f; }},
      {"third 2", [](auto& f) { f.sizes[4] = 2; }},
      {"third 5", [](auto& f) { f.sizes[4] = 5; }},
      {"root -2", [](auto& f) { f.sizes[3] = -2; }},
      {"root 12", [](auto& f) { f.sizes[3] = 12; }},
      {"sound not a number", [](auto& f) { f.sound[30] = kNan; }},
      {"sound infinite", [](auto& f) { f.sound[0] = -kInfinity; }},
      {"sound too large", [](auto& f) { f.sound[3] = -1.1e5f; }},
      {"no copies", [](auto& f) { f.copies = 0; }},
      {"four copies", [](auto& f) { f.copies = 4; }},
      {"pan mode -1", [](auto& f) { f.pan_mode = -1; }},
      {"pan mode 3", [](auto& f) { f.pan_mode = 3; }},
      {"switches -1", [](auto& f) { f.switches = ~0x3F; }},
      {"switches 128", [](auto& f) { f.switches = 128; }},
      {"drive model 3", [](auto& f) { f.switches = 3 << 2; }},
      {"automatic drive model 3", [](auto& f) { f.switches = 3 << 4; }},
      {"key -1", [](auto& f) { f.note_numbers[0] = -1; }},
      {"key 128", [](auto& f) { f.note_numbers[0] = 128; }},
      {"copy -1", [](auto& f) { f.note_numbers[1] = -1; }},
      {"copy 3 of 3", [](auto& f) { f.note_numbers[1] = 3; }},
      {"note without copies", [](auto& f) { f.note_numbers[2] = 0; }},
      {"note with four copies", [](auto& f) { f.note_numbers[2] = 4; }},
      {"side 0", [](auto& f) { f.note_numbers[3] = 0; }},
      {"note not a number", [](auto& f) { f.note_values[7] = kNan; }},
      {"note too large", [](auto& f) { f.note_values[6] = 201; }},
      {"target -1", [](auto& f) { f.note_values[1] = -1; }},
      {"target 128", [](auto& f) { f.note_values[1] = 128; }},
      {"place -1", [](auto& f) { f.place[0] = -1; }},
      {"place after the samples", [](auto& f) { f.place[3] = 16; }},
      {"place not a number", [](auto& f) { f.place[1] = kNan; }},
      {"length 3", [](auto& f) { f.length[2] = 3; }},
      {"length too large", [](auto& f) { f.length[2] = 1.1e5f; }},
      {"gain too large", [](auto& f) { f.gain[2] = 1.1e5f; }},
      {"pitch offset too large", [](auto& f) { f.pitch_offset[2] = -1.1f; }},
  };
  for (const auto& c : cases) {
    SCOPED_TRACE(c.name);
    FileContents file;
    c.damage(file);
    ExpectRefused(file.ToBytes());
  }
}

TEST_F(PadTrackFileTest, RefusesSizesThatDoNotFit) {
  // Long enough that only the checks can refuse it.
  const auto with_sizes = [](int num_samples, int num_periods, int num_notes) {
    FileContents file;
    file.num_events = 1;
    file.sizes = {num_samples, num_periods, 0, 7, 3};
    file.note_numbers.clear();
    file.note_values.clear();
    file.samples.assign(num_samples, 1);
    for (auto* list : {&file.gain, &file.pitch_offset, &file.place}) {
      list->assign(num_periods, 0);
    }
    file.length.assign(num_periods, 4);
    Bytes bytes = file.ToBytes();
    // The numbers of a note come before its values, so notes go in as bytes.
    FileContents one;
    // One note too many would set the number of periods to that of its copy.
    // With 0 the rest of the file would pass.
    one.note_numbers[1] = 0;
    const Bytes with_note = one.ToBytes();
    constexpr int kNumNotesAt = 20 + 8 + 8;
    constexpr int kNotesAt = 20 + 8 + 20 + 4 * 31 + 12;
    constexpr int kNoteSize = 60;
    for (int i = 0; i < 4; i++) {
      bytes[kNumNotesAt + i] = num_notes >> 8 * i & 255;
    }
    for (int i = 0; i < num_notes; i++) {
      bytes.insert(bytes.begin() + kNotesAt, with_note.begin() + kNotesAt,
                   with_note.begin() + kNotesAt + kNoteSize);
    }
    return bytes;
  };
  constexpr int kMaxSamples = PadSnapshot::kMaxSamples;
  constexpr int kMaxPeriods = Vowel::kMaxPeriods;
  constexpr int kMaxNotes = VoiceGroup::kMaxVoices;
  EXPECT_TRUE(Read(with_sizes(16, 4, 0)));
  EXPECT_TRUE(Read(with_sizes(kMaxSamples, kMaxPeriods, kMaxNotes)));
  ExpectRefused(with_sizes(15, 4, 0));
  ExpectRefused(with_sizes(16, 3, 0));
  ExpectRefused(with_sizes(kMaxSamples + 1, 4, 0));
  ExpectRefused(with_sizes(16, kMaxPeriods + 1, 0));
  ExpectRefused(with_sizes(16, 4, kMaxNotes + 1));
  ExpectRefused(with_sizes(16, 4, -1));
}

TEST_F(PadTrackFileTest, WithoutARootTheThirdDoesNotMatter) {
  FileContents file;
  file.sizes[3] = -1;
  file.sizes[4] = 0;
  ASSERT_TRUE(Read(file.ToBytes()));
  EXPECT_EQ(track_.snapshot(0).triad.root, -1);
}

TEST_F(PadTrackFileTest, SurvivesDamageAnywhere) {
  std::mt19937 random(1);
  for (const char version : {'1', '3', '4'}) {
    const Bytes whole = FileContents(version).ToBytes();
    for (int i = 0; i < 3000; i++) {
      SCOPED_TRACE(testing::Message() << version << ", " << i);
      Bytes bytes = whole;
      bytes[random() % bytes.size()] = static_cast<uint8_t>(random());
      if (!Read(bytes)) {
        ASSERT_EQ(track_.num_events(), 0);
        continue;
      }
      // What was accepted is accepted again.
      const Bytes written = WritePadTrack(track_);
      ASSERT_TRUE(Read(written));
      ASSERT_EQ(WritePadTrack(track_), written);
    }
  }
}

}  // namespace
}  // namespace multivoicer
