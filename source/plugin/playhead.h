// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_PLAYHEAD_H_
#define MULTIVOICER_PLUGIN_PLAYHEAD_H_

#include <cstdint>

namespace multivoicer {

// Follows where the host is in the song, and notices starts, jumps and stops.
class Playhead {
 public:
  enum class Change { kNone, kStart, kStop };  // a jump is a start

  // Starts anew, with the song standing.
  void Reset(float sample_rate);

  // Takes the host's place at the start of a block, in samples.
  Change Update(bool is_playing, int64_t frame, int num_samples);

  bool is_playing() const { return is_playing_; }
  // Counts the starts.
  uint32_t pass() const { return pass_; }

  // Return where the block begins and, while the song plays, where it ends, in
  // seconds. The next block begins at exactly the same number.
  double time() const { return ToSeconds(frame_); }
  double end_time() const { return ToSeconds(end_frame_); }

 private:
  double ToSeconds(int64_t frame) const {
    return static_cast<double>(frame) / sample_rate_;
  }

  double sample_rate_ = 48000;
  bool is_playing_ = false;
  uint32_t pass_ = 0;
  int64_t frame_ = 0;
  int64_t end_frame_ = 0;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_PLAYHEAD_H_
