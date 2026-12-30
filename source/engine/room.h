// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_ROOM_H_
#define MULTIVOICER_ENGINE_ROOM_H_

#include "dsp/reverb.h"

namespace multivoicer {

// The room that all parts of the engine send into. It runs only for as long as
// something goes in or still rings.
class Room {
 public:
  // Sets the sample rate and claims the memory. Not for the audio thread.
  void Prepare(float sample_rate);
  // Silences the room at once.
  void Reset();
  // Silences the room for a jump in the song. Its last value fades out over
  // 5 ms, or it would tick.
  void Cut();

  // Sets the decay and the tone, 0 (dark) to 1 (bright).
  void SetShape(float decay_seconds, float tone);

  // Adds to what goes in with the next frame.
  void Send(float left, float right) {
    input_[0] += left;
    input_[1] += right;
  }

  // Adds the room's sound to a frame.
  void Process(float& left, float& right);

  bool IsRunning() const { return is_running_; }

  // Returns how long the room rings on after its input, in samples.
  int FindTailSamples();

 private:
  float sample_rate_ = 0;
  bool is_running_ = false;
  float decay_seconds_ = 2;
  float tone_ = 0.5f;
  float input_[2] = {};
  float output_[2] = {};

  float cut_[2] = {};  // the output when it was cut
  int fade_left_ = 0;  // samples of its fade still to come

  // The tail for the shape it was last found for, or -1.
  int tail_samples_ = -1;
  float tail_decay_seconds_ = 0;
  float tail_tone_ = 0;

  Reverb reverb_;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_ROOM_H_
