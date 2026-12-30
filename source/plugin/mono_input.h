// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_MONO_INPUT_H_
#define MULTIVOICER_PLUGIN_MONO_INPUT_H_

namespace multivoicer {

// Makes one signal of the two inputs. A microphone that is on one side only
// still comes at full level. What no microphone sends becomes silence.
class MonoInput {
 public:
  void Mix(const float* left, const float* right, float* mono, int num_samples);

 private:
  // The mean squares of late.
  float left_power_ = 0;
  float right_power_ = 0;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_MONO_INPUT_H_
