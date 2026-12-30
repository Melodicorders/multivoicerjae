// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// How a pad track is stored in a project file: format "MVP4", numbers in the
// computer's own byte order, which is little-endian wherever the plugin runs.
//
//   "MVP4"; int32 number of events
//   per event:  float64 time, uint8 kind, uint8 source, int8 value,
//               uint8 1 if a pad follows
//   per pad:    float32 sample rate, float32 scale of the samples
//               int32 number of samples, of periods, of notes
//               int32 root, int32 third of the triad
//               float32 for each of the values of the sound, see the .cc file
//               int32 copies, int32 pan mode, int32 switches: bit 0 effects on,
//                 bit 1 effects of the automatic voices on, bits 2-3 and 4-5
//                 their drive models, bit 6 PadSnapshot::is_version_3
//     per note: int32 key, copy, copies, side, group, just, automatic
//               float32 level, target, spread, formant offset, glide factor,
//                 vowel home, just cents, pan of an automatic voice
//     float32 place, then length, gain and pitch offset, for all periods
//     int16 samples
//
// Older projects have:
//   "MVP3", from before the chorus and the room: the sound has the first 27
//     values, and bit 6 does not exist.
//   "MVP1", of the first 0.0.1: 10 values and only the copies after them. A
//     note is without the last number of each kind.
#ifndef MULTIVOICER_SONG_PAD_TRACK_FILE_H_
#define MULTIVOICER_SONG_PAD_TRACK_FILE_H_

#include <cstddef>
#include <cstdint>
#include <vector>

#include "song/pad_track.h"

namespace multivoicer {

// Returns the track as "MVP4".
std::vector<uint8_t> WritePadTrack(const PadTrack& track);

// Replaces what is in the track by what was written, in any of the formats. A
// project file is outside data: every size and number is checked, and if
// anything is wrong the track is empty afterwards and the result is false. The
// values of a sound are clamped instead.
bool ReadPadTrack(const uint8_t* bytes, size_t size, PadTrack& track);

}  // namespace multivoicer

#endif  // MULTIVOICER_SONG_PAD_TRACK_FILE_H_
