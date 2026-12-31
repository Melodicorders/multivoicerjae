// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_SONG_PUT_BYTES_H_
#define MULTIVOICER_SONG_PUT_BYTES_H_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace multivoicer {

// Adds `count` numbers to a project file, in the computer's own byte order.
template <typename T>
void Put(const T* values, int count, std::vector<uint8_t>& bytes) {
  const size_t end = bytes.size();
  bytes.resize(end + sizeof(T) * count);
  if (count > 0) std::memcpy(bytes.data() + end, values, sizeof(T) * count);
}

template <typename T>
void Put(T value, std::vector<uint8_t>& bytes) {
  Put(&value, 1, bytes);
}

}  // namespace multivoicer

#endif  // MULTIVOICER_SONG_PUT_BYTES_H_
