// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_PRESSED_KEYS_H_
#define MULTIVOICER_ENGINE_PRESSED_KEYS_H_

#include <cstdint>

namespace multivoicer {

// The keys that are down. A key counts how often it was pressed, since notes of
// one pitch may overlap in a clip: it is up when all of them have ended. Keys
// are 0 to 127.
class PressedKeys {
 public:
  static constexpr int kNumKeys = 128;

  // `is_repeat_ignored`: a key that is down already is not pressed once more.
  void Press(int key, bool is_repeat_ignored);
  // Returns whether the key is up now.
  bool Lift(int key);
  void LiftAll();
  // Counts every key that is down as pressed once.
  void ForgetRepeats();

  bool IsDown(int key) const { return counts_[key] > 0; }

  // Returns the pitch classes that are down, as a mask that counts from C.
  int FindPitchClasses() const;

 private:
  uint8_t counts_[kNumKeys] = {};
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_PRESSED_KEYS_H_
