// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/gate.h"

#include <cmath>

#include "dsp/decibels.h"

namespace multivoicer {

namespace {

constexpr float kEnvelopeReleaseSeconds = 0.012f;
constexpr float kOpenSeconds = 0.002f;
constexpr float kCloseSeconds = 0.05f;
constexpr float kHoldSeconds = 0.06f;
constexpr float kCloseRatio = 0.5f;   // of the threshold, below which it closes
constexpr float kOpenGain = 0.9999f;  // counts as fully open

}  // namespace

void Gate::Prepare(float sample_rate) {
  sample_rate_ = sample_rate;
  envelope_release_ = std::exp(-1 / (kEnvelopeReleaseSeconds * sample_rate));
  open_coefficient_ = 1 - std::exp(-1 / (kOpenSeconds * sample_rate));
  close_coefficient_ = 1 - std::exp(-1 / (kCloseSeconds * sample_rate));
}

void Gate::Process(float threshold_db, float key, float frame[2]) {
  const bool on = threshold_db > kOffDb;
  if (!on && gain_ >= kOpenGain) return;

  const float level = std::fabs(key);
  envelope_ = level > envelope_ ? level : envelope_ * envelope_release_;

  const float threshold = on ? Threshold(threshold_db) : 0;
  if (envelope_ >= threshold) {
    target_ = 1;
    hold_samples_ = static_cast<int>(kHoldSeconds * sample_rate_);
  } else if (envelope_ < kCloseRatio * threshold) {
    if (hold_samples_ > 0) {
      hold_samples_--;
    } else {
      target_ = 0;
    }
  }

  gain_ += (target_ > gain_ ? open_coefficient_ : close_coefficient_) *
           (target_ - gain_);
  frame[0] *= gain_;
  frame[1] *= gain_;
}

float Gate::Threshold(float db) {
  if (db != threshold_db_) {
    threshold_db_ = db;
    threshold_ = DbToGain(db);
  }
  return threshold_;
}

}  // namespace multivoicer
