// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_DSP_COMPRESSOR_H_
#define MULTIVOICER_DSP_COMPRESSOR_H_

namespace multivoicer {

// A feed-forward compressor with a soft knee and release smoothed in dB
// (Giannoulis, Massberg and Reiss, JAES 60(6), 2012). For a level x dB, with
// threshold T, ratio R, knee W = 8 dB, s = 1 - 1/R and d = x - T, it reduces by
//   0                      for d <= -W/2
//   d s                    for d >= W/2
//   s (d + W/2)^2 / (2 W)  between,
// smoothed by a 140 ms release and then a 6 ms attack. The peak it measures is
// halved every 8 samples. Off at a threshold of -0.05 dB or more.
class Compressor {
 public:
  // Samples between calls of Update().
  static constexpr int kSamplesPerUpdate = 8;

  // Sets the sample rate in Hz.
  void Prepare(float sample_rate);

  // Works out the gain for the next kSamplesPerUpdate samples.
  void Update(float threshold_db, float ratio);

  // Applies the gain to one frame and tracks its peak.
  void Process(float threshold_db, float frame[2]);

  float reduction_db() const { return reduction_db_; }

 private:
  static constexpr float kKneeDb = 8;

  static bool IsOn(float threshold_db) { return threshold_db < -0.05f; }

  // Returns the gain reduction in dB for a level, by the curve above.
  static float Reduction(float level_db, float threshold_db, float ratio);

  // Half of what a full-scale peak would lose, in dB, so that lowering the
  // threshold does not lower the voice.
  static float MakeUpDb(float threshold_db, float ratio);

  float attack_coefficient_ = 0, release_coefficient_ = 0;
  float release_stage_db_ = 0, attack_stage_db_ = 0;  // the two stages, in dB
  float peak_ = 0;

  float gain_ = 1, gain_step_ = 0;
  float reduction_db_ = 0;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_DSP_COMPRESSOR_H_
