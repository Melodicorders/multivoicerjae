// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/room.h"

namespace multivoicer {
namespace {

constexpr float kFadeSeconds = 0.005f;

}  // namespace

void Room::Prepare(float sample_rate) {
  sample_rate_ = sample_rate;
  reverb_.Prepare(sample_rate);
  Reset();
}

void Room::Reset() {
  is_running_ = false;
  fade_left_ = 0;
}

void Room::Cut() {
  if (is_running_) {
    cut_[0] = output_[0];
    cut_[1] = output_[1];
    fade_left_ = static_cast<int>(kFadeSeconds * sample_rate_);
  }
  is_running_ = false;
}

void Room::SetShape(float decay_seconds, float tone) {
  decay_seconds_ = decay_seconds;
  tone_ = tone;
  if (is_running_) reverb_.SetShape(decay_seconds, tone);
}

void Room::Process(float& left, float& right) {
  const bool has_input = input_[0] != 0 || input_[1] != 0;
  if (is_running_ || has_input) {
    if (!is_running_) {
      // Emptied, it starts as new.
      reverb_.Clear();
      reverb_.SetShape(decay_seconds_, tone_);
      is_running_ = true;
    }
    reverb_.Process(input_[0], input_[1], output_[0], output_[1]);
    left += output_[0];
    right += output_[1];
    if (!has_input && !reverb_.IsRinging()) is_running_ = false;
  }
  input_[0] = input_[1] = 0;

  if (fade_left_ > 0) {
    const float x = fade_left_ / (kFadeSeconds * sample_rate_);
    const float gain = x * x * (3 - 2 * x);
    left += gain * cut_[0];
    right += gain * cut_[1];
    fade_left_--;
  }
}

int Room::FindTailSamples() {
  if (tail_samples_ < 0 || tail_decay_seconds_ != decay_seconds_ ||
      tail_tone_ != tone_) {
    tail_decay_seconds_ = decay_seconds_;
    tail_tone_ = tone_;
    reverb_.SetShape(decay_seconds_, tone_);
    tail_samples_ = reverb_.TailSamples();
  }
  return tail_samples_;
}

}  // namespace multivoicer
