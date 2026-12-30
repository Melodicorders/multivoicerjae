// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/playhead.h"

#include <cstdint>
#include <cstdlib>

namespace multivoicer {

void Playhead::Reset(float sample_rate) {
  sample_rate_ = sample_rate;
  is_playing_ = false;
}

Playhead::Change Playhead::Update(bool is_playing, int64_t frame,
                                  int num_samples) {
  constexpr int64_t kSmallestJump = 65;  // some hosts are not exact

  const bool was_playing = is_playing_;
  const int64_t distance = std::llabs(frame - end_frame_);
  is_playing_ = is_playing;
  frame_ = frame;
  end_frame_ = frame + num_samples;
  if (!is_playing) return was_playing ? Change::kStop : Change::kNone;
  if (was_playing && distance < kSmallestJump) return Change::kNone;
  pass_++;
  return Change::kStart;
}

}  // namespace multivoicer
