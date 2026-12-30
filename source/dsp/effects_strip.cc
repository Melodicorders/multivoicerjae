// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/effects_strip.h"

#include <cmath>
#include <new>

#include "dsp/filter.h"

namespace multivoicer {

namespace {

constexpr float kGlideSeconds = 0.012f;  // of each stage
constexpr float kSettledTolerance = 1e-4f;
// Beyond these a stage is switched in.
constexpr float kHighPassOnHz = 20.5f;
constexpr float kLowPassOnHz = 19500;
constexpr float kOnPercent = 0.005f;

// Moves `value` one step towards `target`, or all the way when `at_once`.
// moved() tells whether anything had to move; the first step always counts, so
// that the stages get configured.
class Glider {
 public:
  Glider(float coefficient, bool at_once)
      : coefficient_(coefficient), at_once_(at_once), moved_(at_once) {}

  void Linear(float& value, float target) {
    if (value == target) return;
    value = at_once_ ? target : value + coefficient_ * (target - value);
    if (std::fabs(target - value) <
        kSettledTolerance * (1 + std::fabs(target))) {
      value = target;
    }
    moved_ = true;
  }

  // In equal ratios, for frequencies.
  void Logarithmic(float& value, float target) {
    if (value == target) return;
    value = at_once_
                ? target
                : value * std::exp2(coefficient_ * std::log2(target / value));
    if (std::fabs(target / value - 1) < kSettledTolerance) value = target;
    moved_ = true;
  }

  // Both stages: `first_stage` follows the target and `value` follows it.
  void Linear(float& value, float& first_stage, float target) {
    Linear(first_stage, target);
    Linear(value, first_stage);
  }
  void Logarithmic(float& value, float& first_stage, float target) {
    Logarithmic(first_stage, target);
    Logarithmic(value, first_stage);
  }

  bool moved() const { return moved_; }

 private:
  float coefficient_;
  bool at_once_;
  bool moved_;
};

// Moves the settings one step, the gate threshold all the way. Leaves out the
// on/off switch, the drive model and the chorus, which Glide() sees to.
void GlideSettings(const EffectsSettings& target, EffectsSettings& first_stage,
                   EffectsSettings& current, Glider& glide) {
  glide.Logarithmic(current.high_pass_hz, first_stage.high_pass_hz,
                    target.high_pass_hz);
  glide.Logarithmic(current.low_pass_hz, first_stage.low_pass_hz,
                    target.low_pass_hz);
  glide.Logarithmic(current.low_boost_hz, first_stage.low_boost_hz,
                    target.low_boost_hz);
  glide.Logarithmic(current.high_boost_hz, first_stage.high_boost_hz,
                    target.high_boost_hz);
  glide.Linear(current.low_boost_db, first_stage.low_boost_db,
               target.low_boost_db);
  glide.Linear(current.high_boost_db, first_stage.high_boost_db,
               target.high_boost_db);
  glide.Linear(current.de_ess_percent, first_stage.de_ess_percent,
               target.de_ess_percent);
  glide.Linear(current.drive_percent, first_stage.drive_percent,
               target.drive_percent);
  glide.Linear(current.threshold_db, first_stage.threshold_db,
               target.threshold_db);
  glide.Linear(current.ratio, first_stage.ratio, target.ratio);
  glide.Linear(current.trim, first_stage.trim, target.trim);

  current.gate_db = target.gate_db;
}

}  // namespace

void EffectsStrip::Prepare(float sample_rate, int channels) {
  // In place, since the chorus makes the strip too big for the stack.
  new (this) EffectsStrip();

  sample_rate_ = sample_rate;
  channels_ = channels;
  if (channels_ > 1) chorus_.Prepare(sample_rate);

  glide_coefficient_ =
      1 - std::exp(-kMovingStep / (kGlideSeconds * sample_rate));

  gate_.Prepare(sample_rate);
  compressor_.Prepare(sample_rate);
  de_esser_.Prepare(sample_rate);
  drive_.Prepare(sample_rate);
}

void EffectsStrip::Glide() {
  const EffectsSettings& target = target_;
  EffectsSettings& current = current_;

  chorus_.SetAmount(target.chorus);
  Glider glide(glide_coefficient_, snap_to_target_);

  GlideSettings(target, first_stage_, current, glide);

  const bool low_pass_was_on = mix_.low_pass > 0;
  Mix& first_stage_mix = mix_first_stage_;
  glide.Linear(mix_.high_pass, first_stage_mix.high_pass,
               target.high_pass_hz > kHighPassOnHz);
  glide.Linear(mix_.low_pass, first_stage_mix.low_pass,
               target.low_pass_hz < kLowPassOnHz);
  glide.Linear(mix_.strip, first_stage_mix.strip, target.enabled);
  glide.Linear(mix_.de_esser, first_stage_mix.de_esser,
               target.de_ess_percent > kOnPercent);
  glide.Linear(mix_.drive, first_stage_mix.drive,
               target.drive_percent > kOnPercent &&
                   target.drive_model == current.drive_model);
  moving_ = glide.moved();

  // Another drive model fades in through silence.
  if (target.drive_model != current.drive_model && mix_.drive <= 0) {
    current.drive_model = target.drive_model;
    moving_ = true;
  }

  if (!moving_) return;
  // The low-pass wakes up where the sound is, not at zero.
  if (mix_.low_pass > 0 && !low_pass_was_on) {
    for (int c = 0; c < 2; c++) low_pass_.SettleAt(c, unfiltered_[c]);
  }
  ConfigureStages();
  snap_to_target_ = false;
}

void EffectsStrip::ConfigureStages() {
  const auto warp = [this](float hz) {
    return WarpFrequency(hz, sample_rate_);
  };
  const EffectsSettings& current = current_;
  if (mix_.high_pass > 0) {
    high_pass_.SetHighPass(warp(current.high_pass_hz));
  } else {
    high_pass_.Clear();
  }
  if (mix_.low_pass > 0) {
    low_pass_.SetLowPass(warp(current.low_pass_hz));
  } else {
    low_pass_.Clear();
  }
  de_esser_.Configure(mix_.de_esser > 0);
  if (BoostIsOn(current.low_boost_db)) {
    low_boost_.SetLowShelf(warp(current.low_boost_hz), current.low_boost_db);
  } else {
    low_boost_.Clear();
  }
  if (BoostIsOn(current.high_boost_db)) {
    high_boost_.SetHighShelf(warp(current.high_boost_hz),
                             current.high_boost_db);
  } else {
    high_boost_.Clear();
  }
  drive_.Configure(current.drive_model, current.drive_percent);
}

// The chorus amount goes to the target at once: when the next glide step comes
// depends on what was played before.
void EffectsStrip::Jump() {
  chorus_.Jump();
  chorus_.SetAmount(target_.chorus);
}

}  // namespace multivoicer
