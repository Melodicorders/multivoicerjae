// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/delay.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace multivoicer {

namespace {

constexpr double kFadeSeconds = 0.02;
constexpr double kLongestSeconds = 0.4;
constexpr double kTailSeconds = 0.005;  // also the rise after a jump

int SecondsToSamples(double seconds, float sample_rate) {
  return static_cast<int>(std::lround(seconds * sample_rate));
}

}  // namespace

void Delay::Prepare(float sample_rate) {
  std::memset(ring_, 0, sizeof ring_);

  fade_length_ = std::max(1, SecondsToSamples(kFadeSeconds, sample_rate));
  longest_tap_ =
      std::min(kRingFrames - 1, SecondsToSamples(kLongestSeconds, sample_rate));
  tail_length_ = std::max(1, SecondsToSamples(kTailSeconds, sample_rate));

  Clear();
}

// The ring is not wiped, which would cost 1 MB of writes on the audio thread:
// Tap() never reads what was written before.
void Delay::Clear() {
  frames_written_ = sound_end_ = passage_start_ = 0;
  passage_count_ = tap_ = next_tap_ = wanted_tap_ = 0;
  fade_left_ = rise_left_ = 0;
}

// The sound from before a jump plays on for 5 ms, fading linearly, while new
// input fades in over the same time. Each such passage keeps its own delay and
// fade. Past 64 of them, the oldest, which is the quietest, is dropped.
void Delay::Jump() {
  const int furthest = std::max(tap_, next_tap_);
  if (sound_end_ &&
      frames_written_ - sound_end_ < static_cast<uint64_t>(furthest)) {
    if (passage_count_ == kMaxPassages) DropOldestPassage();
    passages_[passage_count_++] = {passage_start_, frames_written_,
                                   tap_,           next_tap_,
                                   fade_left_,     tail_length_};
  }

  passage_start_ = frames_written_;
  sound_end_ = 0;
  tap_ = next_tap_ = wanted_tap_ = fade_left_ = 0;
  rise_left_ = tail_length_;
}

void Delay::FadeIn(float* frame) {
  const float gain =
      static_cast<float>(tail_length_ - rise_left_--) / tail_length_;
  frame[0] *= gain;
  frame[1] *= gain;
}

void Delay::AddOldPassages(float& left, float& right) {
  for (int i = 0; i < passage_count_; i++) {
    Passage& passage = passages_[i];
    const auto read = [this, &passage](int delay, int channel) {
      const uint64_t frame = frames_written_ - delay;
      return static_cast<uint64_t>(delay) <= frames_written_ &&
                     frame >= passage.begin && frame < passage.end
                 ? ring_[frame & kRingMask][channel]
                 : 0.f;
    };

    float out[2] = {read(passage.tap, 0), read(passage.tap, 1)};
    if (passage.fade_left) {
      const float weight = FadeWeight(passage.fade_left);
      for (int c = 0; c < 2; c++) {
        out[c] += weight * (read(passage.next_tap, c) - out[c]);
      }
      if (--passage.fade_left == 0) passage.tap = passage.next_tap;
    }

    const float gain = static_cast<float>(passage.tail_left--) / tail_length_;
    left += gain * out[0];
    right += gain * out[1];
  }
  while (passage_count_ && !passages_[0].tail_left) DropOldestPassage();
}

void Delay::DropOldestPassage() {
  passage_count_--;
  for (int i = 0; i < passage_count_; i++) passages_[i] = passages_[i + 1];
}

void Delay::SetDelay(int samples) {
  wanted_tap_ = samples < 0              ? 0
                : samples > longest_tap_ ? longest_tap_
                                         : samples;
  if (IsAtStart()) tap_ = next_tap_ = wanted_tap_;
}

void Delay::Process(float& left, float& right) {
  float* frame = ring_[frames_written_ & kRingMask];
  frame[0] = left;
  frame[1] = right;

  if (rise_left_) FadeIn(frame);
  if (left != 0 || right != 0) sound_end_ = frames_written_ + 1;

  if (tap_ | wanted_tap_ | fade_left_) ReadTaps(left, right);
  if (passage_count_) AddOldPassages(left, right);
  frames_written_++;
}

bool Delay::IsRinging() const {
  const int furthest = std::max(tap_, std::max(next_tap_, wanted_tap_));
  return passage_count_ || (sound_end_ && frames_written_ - sound_end_ <
                                              static_cast<uint64_t>(furthest));
}

const float* Delay::Tap(int delay) const {
  static const float kSilence[2] = {0, 0};
  return static_cast<uint64_t>(delay) <= frames_written_ - passage_start_
             ? ring_[(frames_written_ - delay) & kRingMask]
             : kSilence;
}

float Delay::FadeWeight(int left) const {
  const float x = static_cast<float>(fade_length_ - left) / fade_length_;
  return x * x * (3 - 2 * x);
}

// Moving a tap would bend the pitch, so a new delay opens a second tap and
// crossfades to it over 20 ms along 3x^2 - 2x^3. Changes made during a fade
// wait for it to end, and the latest one wins.
void Delay::ReadTaps(float& left, float& right) {
  if (fade_left_ == 0 && wanted_tap_ != tap_) {
    next_tap_ = wanted_tap_;
    fade_left_ = fade_length_;
  }

  const float* current_frame = Tap(tap_);
  if (fade_left_ == 0) {
    left = current_frame[0];
    right = current_frame[1];
    return;
  }

  const float* next_frame = Tap(next_tap_);
  const float weight = FadeWeight(fade_left_);
  left = current_frame[0] + weight * (next_frame[0] - current_frame[0]);
  right = current_frame[1] + weight * (next_frame[1] - current_frame[1]);
  if (--fade_left_ == 0) tap_ = next_tap_;
}

}  // namespace multivoicer
