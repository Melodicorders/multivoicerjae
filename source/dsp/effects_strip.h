// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_DSP_EFFECTS_STRIP_H_
#define MULTIVOICER_DSP_EFFECTS_STRIP_H_

#include <cmath>
#include <cstdint>

#include "dsp/chorus.h"
#include "dsp/compressor.h"
#include "dsp/de_esser.h"
#include "dsp/drive.h"
#include "dsp/filter.h"
#include "dsp/gate.h"
#include "dsp/inlining.h"

namespace multivoicer {

// The controls of one strip. As set here, every stage is neutral.
struct EffectsSettings {
  bool enabled = true;
  float gate_db = -80;  // -80: off
  float high_pass_hz = 20;
  float de_ess_percent = 0;
  float threshold_db = 0;  // of the compressor; 0: off
  float ratio = 3;
  float drive_percent = 0;
  float low_boost_hz = 180;
  float low_boost_db = 0;
  float high_boost_hz = 4000;
  float high_boost_db = 0;
  float low_pass_hz = 20000;
  float trim = 1;  // output gain
  DriveModel drive_model = DriveModel::kTape;
  float chorus = 0;  // 0 to 1
};

// One strip of effects. In order: gate, compress, de-ess, drive, high-pass,
// low-pass, low boost, high boost, chorus (stereo only). Drive follows the
// compressor, so that it bites evenly, and precedes the low-pass, which can
// take its edge off. A stage at its neutral setting is skipped.
//
// New settings glide in two stages of 12 ms, updated every 4 samples.
class EffectsStrip {
 public:
  // Sets the sample rate in Hz and 1 or 2 channels, and starts anew. The first
  // settings then hold at once, except that a tube or clip drive fades in.
  void Prepare(float sample_rate, int channels = 2);

  void SetTarget(const EffectsSettings& settings) { target_ = settings; }

  // Runs one frame through the stages. `gate_key` is the signal the gate
  // listens to: the microphone.
  void Process(float& left, float& right, float gate_key);

  // Restarts the chorus, for a jump in the song.
  void Jump();

  float compressor_reduction_db() const { return compressor_.reduction_db(); }
  float de_esser_gain() const { return de_esser_.reported_gain(); }

 private:
  // How much of each switchable stage is mixed in, 0 to 1.
  struct Mix {
    float high_pass = 0;
    float low_pass = 0;
    float strip = 1;  // 0: the whole strip is bypassed
    float de_esser = 0;
    float drive = 0;
  };

  // Samples between glide steps while something moves, and at rest.
  static constexpr int kMovingStep = 4;
  static constexpr int kRestingStep = 16;

  // Returns whether a boost or cut is big enough to run its filter.
  static bool BoostIsOn(float boost_db) { return std::fabs(boost_db) > 0.01f; }

  // Moves the settings one step towards the target, and configures the stages
  // if anything moved.
  void Glide();
  // Passes the current settings on to the stages, and clears those not in use.
  void ConfigureStages();

  float sample_rate_ = 48000;
  uint64_t samples_processed_ = 0;  // processed since Prepare()
  int channels_ = 2;

  EffectsSettings target_;
  EffectsSettings first_stage_;
  EffectsSettings current_;

  Mix mix_;
  Mix mix_first_stage_;
  float glide_coefficient_ = 0;

  bool snap_to_target_ = true;  // the next glide step jumps to the target
  bool moving_ = true;          // the last one changed something
  float unfiltered_[2] = {};    // where the low-pass wakes up

  Gate gate_;
  Compressor compressor_;
  DeEsser de_esser_;
  Drive drive_;
  Filter high_pass_, low_pass_, low_boost_, high_boost_;
  Chorus chorus_;
};

// Forced into its five callers: left to itself the compiler calls it, which
// costs 3% of the engine's time.
MULTIVOICER_ALWAYS_INLINE void EffectsStrip::Process(float& left, float& right,
                                                     float gate_key) {
  const int step = moving_ ? kMovingStep : kRestingStep;
  if ((samples_processed_ & (step - 1)) == 0) Glide();
  if ((samples_processed_ & (Compressor::kSamplesPerUpdate - 1)) == 0) {
    compressor_.Update(current_.threshold_db, current_.ratio);
    de_esser_.Update(mix_.de_esser > 0, current_.de_ess_percent);
  }
  samples_processed_++;

  if (mix_.strip == 0) {
    chorus_.Skip();
    return;
  }

  float frame[2] = {left, right};
  gate_.Process(current_.gate_db, gate_key, frame);
  compressor_.Process(current_.threshold_db, frame);
  if (mix_.de_esser > 0) de_esser_.Process(channels_, mix_.de_esser, frame);
  if (mix_.drive > 0) {
    drive_.Process(channels_, mix_.drive, frame);
  } else {
    drive_.Rest();
  }
  if (mix_.high_pass > 0) {
    for (int c = 0; c < channels_; c++) {
      frame[c] += mix_.high_pass * (high_pass_.Process(c, frame[c]) - frame[c]);
    }
  }
  if (mix_.low_pass > 0) {
    for (int c = 0; c < channels_; c++) {
      frame[c] += mix_.low_pass * (low_pass_.Process(c, frame[c]) - frame[c]);
    }
  } else {
    unfiltered_[0] = frame[0];
    unfiltered_[1] = frame[1];
  }
  if (BoostIsOn(current_.low_boost_db)) {
    for (int c = 0; c < channels_; c++) {
      frame[c] = low_boost_.Process(c, frame[c]);
    }
  }
  if (BoostIsOn(current_.high_boost_db)) {
    for (int c = 0; c < channels_; c++) {
      frame[c] = high_boost_.Process(c, frame[c]);
    }
  }

  if (channels_ == 1) {
    frame[1] = frame[0];
  } else {
    chorus_.Process(frame[0], frame[1]);
  }

  left += mix_.strip * (frame[0] * current_.trim - left);
  right += mix_.strip * (frame[1] * current_.trim - right);
}

}  // namespace multivoicer

#endif  // MULTIVOICER_DSP_EFFECTS_STRIP_H_
