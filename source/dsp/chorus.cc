// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/chorus.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp/filter.h"

namespace multivoicer {

namespace {

constexpr double kSwingSeconds = 0.0018;
constexpr double kRateHz = 0.2045;
constexpr float kWetShare = 0.41f;       // the echoes' share at full amount
constexpr float kHighPassHz = 120;       // what lies below is left alone
constexpr float kGlideSeconds = 0.012f;  // of each stage
constexpr float kFillSeconds = 0.02f;
constexpr float kTailSeconds = 0.005f;
constexpr float kRingSeconds = 0.05f;
constexpr double kHalfSqrt3 = 0.8660254037844386;
constexpr double kCenterSeconds[3] = {0.00885, 0.01285, 0.01745};

}  // namespace

void Chorus::Prepare(float sample_rate) {
  sample_rate_ = sample_rate;
  tail_length_ =
      std::max(1, static_cast<int>(std::lround(kTailSeconds * sample_rate_)));

  int frames = 64;
  while (frames < kRingSeconds * sample_rate_ && frames < kMaxRingFrames) {
    frames *= 2;
  }
  ring_mask_ = frames - 1;
  fill_samples_ = static_cast<int>(std::ceil(kFillSeconds * sample_rate_)) + 4;

  phase_per_sample_ =
      static_cast<uint32_t>(std::llround(kRateHz / sample_rate_ * 4294967296.));
  glide_coefficient_ =
      1 - std::exp(-kSamplesPerUpdate / (kGlideSeconds * sample_rate_));
  for (int i = 0; i < 3; i++) {
    center_delay_[i] = kCenterSeconds[i] * sample_rate_;
  }
  high_pass_.SetHighPass(WarpFrequency(kHighPassHz, sample_rate_));

  for (auto& channel : ring_) {
    for (float& sample : channel) sample = 0;
  }

  Clear();
}

// The ring needs no wiping: nothing is read that was not written since it began
// to fill.
void Chorus::Clear() {
  samples_since_start_ = samples_before_start_ = 0;
  tail_left_ = 0;
  wanted_amount_ = 0;
  running_ = false;
}

// The echoes are longer than the 5 ms tail and take 20 ms to sound again, so
// nothing written after the jump gets into it, and a second jump during the
// tail leaves it alone.
void Chorus::Jump() {
  if (running_ && sounding_) {
    for (int i = 0; i < kEchoes; i++) {
      tail_.echo_delay[i] = echo_delay_[i];
      tail_.echo_delay_step[i] = echo_delay_step_[i];
    }
    tail_.echo_gain = echo_gain_;
    tail_.dry_cut = dry_cut_;
    tail_.high_pass = high_pass_;
    tail_left_ = tail_length_;
  }

  samples_before_start_ += samples_since_start_;
  samples_since_start_ = 0;
  wanted_amount_ = 0;
  running_ = false;
}

void Chorus::SetAmount(float amount) {
  wanted_amount_ = std::clamp(amount, 0.f, 1.f);
}

void Chorus::PlaceEchoes(uint32_t samples_since_start, double* delays) const {
  const double angle = samples_since_start * phase_per_sample_ *
                       (2 * M_PI / 4294967296.);  // wraps at one turn
  const double sine_swing = kSwingSeconds * sample_rate_ * std::sin(angle);
  const double cosine_swing =
      kSwingSeconds * sample_rate_ * kHalfSqrt3 * std::cos(angle);

  // Three sines, a third of a turn apart.
  const double swing[3] = {sine_swing, cosine_swing - sine_swing * 0.5,
                           -cosine_swing - sine_swing * 0.5};
  for (int i = 0; i < 3; i++) {
    delays[i] = center_delay_[i] + swing[i];
    delays[i + 3] = center_delay_[i] - swing[i];
  }
}

void Chorus::UpdateEchoes() {
  if (!sounding_) {
    sounding_ = true;
    PlaceEchoes(samples_since_start_, next_echo_delay_);
  }

  first_stage_amount_ +=
      glide_coefficient_ * (wanted_amount_ - first_stage_amount_);
  amount_ += glide_coefficient_ * (first_stage_amount_ - amount_);
  if (std::fabs(wanted_amount_ - first_stage_amount_) < 1e-4f &&
      std::fabs(wanted_amount_ - amount_) < 1e-4f) {
    first_stage_amount_ = amount_ = wanted_amount_;
  }

  echo_gain_ = next_echo_gain_;
  dry_cut_ = next_dry_cut_;
  const float wet = kWetShare * amount_;
  next_echo_gain_ = wet * -0.57735027f;  // g = -wet / sqrt(3)
  next_dry_cut_ = 1 - std::sqrt(1 - wet * wet);
  echo_gain_step_ = (next_echo_gain_ - echo_gain_) / kSamplesPerUpdate;
  dry_cut_step_ = (next_dry_cut_ - dry_cut_) / kSamplesPerUpdate;

  for (int i = 0; i < kEchoes; i++) echo_delay_[i] = next_echo_delay_[i];
  PlaceEchoes(samples_since_start_ + kSamplesPerUpdate, next_echo_delay_);
  for (int i = 0; i < kEchoes; i++) {
    echo_delay_step_[i] =
        (next_echo_delay_[i] - echo_delay_[i]) / kSamplesPerUpdate;
  }

  if (wanted_amount_ == 0 && amount_ == 0 && echo_gain_ == 0) running_ = false;
}

void Chorus::ProcessTail(float left, float right) {
  const float weight = static_cast<float>(tail_left_--) / tail_length_;
  float echoes[2] = {0, 0};
  for (int i = 0; i < kEchoes; i++) {
    echoes[i / 3] += Read(tail_.echo_delay[i], i / 3);
    tail_.echo_delay[i] += tail_.echo_delay_step[i];
  }

  tail_.left = weight * (tail_.echo_gain * echoes[0] -
                         tail_.dry_cut * tail_.high_pass.Process(0, left));
  tail_.right = weight * (tail_.echo_gain * echoes[1] -
                          tail_.dry_cut * tail_.high_pass.Process(1, right));
}

void Chorus::Skip() {
  running_ = false;
  tail_left_ = 0;
  samples_since_start_++;
}

void Chorus::Process(float& left, float& right) {
  const bool has_tail = tail_left_;
  if (has_tail) ProcessTail(left, right);
  ProcessCurrent(left, right);
  if (has_tail) {
    left += tail_.left;
    right += tail_.right;
  }
}

void Chorus::StartFilling() {
  running_ = true;
  sounding_ = false;
  filling_since_ = samples_since_start_;
  first_stage_amount_ = amount_ = next_echo_gain_ = next_dry_cut_ = 0;
  high_pass_.Clear();
}

void Chorus::ProcessCurrent(float& left, float& right) {
  if (!running_) {
    if (wanted_amount_ == 0) {
      samples_since_start_++;
      return;
    }
    StartFilling();
  }

  const uint32_t index =
      (samples_since_start_ + samples_before_start_) & ring_mask_;
  const float high[2] = {high_pass_.Process(0, left),
                         high_pass_.Process(1, right)};
  for (int c = 0; c < 2; c++) {
    ring_[c][index] = high[c];
    if (index < 3) ring_[c][index + ring_mask_ + 1] = high[c];
  }

  if ((samples_since_start_ & (kSamplesPerUpdate - 1)) == 0 &&
      (sounding_ || static_cast<int>(samples_since_start_ - filling_since_) >=
                        fill_samples_)) {
    UpdateEchoes();
  }

  if (sounding_) {
    float echoes[2] = {0, 0};
    for (int i = 0; i < kEchoes; i++) {
      echoes[i / 3] += Read(echo_delay_[i], i / 3);
      echo_delay_[i] += echo_delay_step_[i];
    }
    left += echo_gain_ * echoes[0] - dry_cut_ * high[0];
    right += echo_gain_ * echoes[1] - dry_cut_ * high[1];
    echo_gain_ += echo_gain_step_;
    dry_cut_ += dry_cut_step_;
  }

  samples_since_start_++;
}

float Chorus::Read(double delay, int channel) const {
  const int whole = static_cast<int>(delay);
  const float x = static_cast<float>(1 - (delay - whole));
  const float* points =
      ring_[channel] +
      ((samples_since_start_ + samples_before_start_ - whole - 2) & ring_mask_);
  return points[1] + x * (points[2] - (1 / 3.f) * points[0] - 0.5f * points[1] -
                          (1 / 6.f) * points[3] +
                          x * (0.5f * (points[0] + points[2]) - points[1] +
                               x * ((1 / 6.f) * (points[3] - points[0]) +
                                    0.5f * (points[1] - points[2]))));
}

}  // namespace multivoicer
