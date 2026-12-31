// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_JUST_TUNER_H_
#define MULTIVOICER_ENGINE_JUST_TUNER_H_

#include <cstdint>

#include "music/just_intonation.h"

namespace multivoicer {

struct Triad {
  int root = -1;  // the pitch class, 0 to 11 from C, or -1 for no triad
  Third third = Third::kNone;
};

// The keys a chord is judged by.
class HeldKeys {
 public:
  void Add(int key);

  // Returns the triad in root position, in any voicing, that the keys make:
  // the pitch classes above the lowest are exactly {0, 3, 7} or {0, 4, 7}.
  // Without one, its root is -1.
  Triad FindTriad() const;

 private:
  uint64_t keys_[2] = {};  // a bit for each key
};

// Decides which triad a chord is tuned to, and when. A chord is judged when a
// key lands and again 60 ms after the hand stops. Lifting fingers never
// detunes what is left: only a new key, or a new triad, changes the tuning.
class JustTuner {
 public:
  enum class Decision {
    kKeep,    // leave the voices as they are
    kTune,    // tune them to triad()
    kRelease  // back to equal temperament
  };

  // Sets the sample rate and starts anew.
  void Prepare(float sample_rate);

  // Takes in that a key was pressed or, if not `is_press`, lifted. `now` is a
  // time in samples, as in all the functions below.
  Decision KeysChanged(const HeldKeys& keys, bool is_press, int64_t now);

  // Returns whether the chord is to be judged now.
  bool IsDue(int64_t now) const { return now == judge_at_; }

  // Judges the chord. `is_silent`: no voice is held at all.
  Decision Judge(const HeldKeys& keys, bool is_silent, int64_t now);

  // Has the next judgement treat the chord as new.
  void ExpectNewChord() { is_new_ = true; }

  // Takes the triad of another chord, to be judged in 60 ms.
  void Adopt(const Triad& triad, int64_t now);

  // Takes a triad that is not to be judged before the next key.
  void Restore(const Triad& triad);

  // Forgets the triad, but not that there is something to judge.
  void ForgetTriad() { triad_.root = -1; }

  // Drops the judgement that is due.
  void CancelJudgement() { judge_at_ = kNever; }

  // After the root is forgotten, the third is still that of the last triad:
  // saved pads contain it.
  const Triad& triad() const { return triad_; }

 private:
  static constexpr int64_t kNever = -1;

  int64_t Samples(float seconds) const {
    return static_cast<int64_t>(seconds * sample_rate_);
  }

  float sample_rate_ = 0;
  Triad triad_;
  bool is_new_ = false;  // keys were pressed that no judgement has seen
  int64_t judge_at_ = kNever;
  int64_t pressed_at_ = 0;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_JUST_TUNER_H_
