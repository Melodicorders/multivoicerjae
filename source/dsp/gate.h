// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_DSP_GATE_H_
#define MULTIVOICER_DSP_GATE_H_

namespace multivoicer {

// A gate keyed by another signal. It opens when the key's peak envelope (12 ms
// release) reaches the threshold, and closes after 60 ms in all under half of
// it, so that a decaying note does not chatter. It opens with a 2 ms and closes
// with a 50 ms time constant. Off at -79.5 dB or less.
class Gate {
 public:
  // Sets the sample rate in Hz.
  void Prepare(float sample_rate);

  // Gates one frame. `key` is the signal that opens the gate.
  void Process(float threshold_db, float key, float frame[2]);

 private:
  static constexpr float kOffDb = -79.5f;

  // Returns the threshold as a gain, recomputed only when it changes.
  float Threshold(float db);

  float sample_rate_ = 48000;
  float envelope_release_ = 0;
  float open_coefficient_ = 0, close_coefficient_ = 0;
  float envelope_ = 0;
  float gain_ = 1, target_ = 1;

  int hold_samples_ = 0;  // samples left before it may close
  float threshold_db_ = -999, threshold_ = 0;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_DSP_GATE_H_
