// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// How a song memory is stored in a project file: format "MVS1", numbers in the
// computer's own byte order, which is little-endian wherever the plugin runs.
//
//   "MVS1"; int32 number of settings, of stretches, of changes
//   per setting:   float32 base, int32 number of changes, uint8 left to host
//   per stretch:   float64 begin, float64 end
//   per change:    float64 time, float32 value; by setting, then by time
#ifndef MULTIVOICER_SONG_SONG_MEMORY_FILE_H_
#define MULTIVOICER_SONG_SONG_MEMORY_FILE_H_

#include <cstddef>
#include <cstdint>
#include <vector>

#include "song/song_memory.h"

namespace multivoicer {

// Returns the memory as "MVS1". A recording under way is written as if it ended
// here.
std::vector<uint8_t> WriteSongMemory(const SongMemory& memory);

// Replaces what is in the memory by what was written. A project file is outside
// data: every size, time and value is checked, and if anything is wrong the
// memory is empty afterwards, its base values are as they were, and the result
// is false. A value outside of `lowest` and `highest`, which are given for each
// setting, is clamped, so that a range that changes one day does not cost a
// song. Settings that the file does not know yet keep their base value.
bool ReadSongMemory(const uint8_t* bytes, size_t size, const float* lowest,
                    const float* highest, SongMemory& memory);

}  // namespace multivoicer

#endif  // MULTIVOICER_SONG_SONG_MEMORY_FILE_H_
