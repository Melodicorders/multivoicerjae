// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_PITCH_CORRECTOR_H_
#define MULTIVOICER_ENGINE_PITCH_CORRECTOR_H_

#include <cstdint>

#include "engine/period_tracker.h"
#include "engine/pitch_detector.h"
#include "engine/pitch_line.h"
#include "music/just_intonation.h"

namespace multivoicer {

struct CorrectionSettings {
  bool is_on;      // else pitch() is as sung
  int note_mask;   // the notes to correct to
  int scale_mask;  // the scale of the song
  float speed_ms;
  float amount;   // of the way to the note, 0 to 1
  float vibrato;  // 1 is as sung
  float hold;     // see FindNearestNote()
};

// Finds the note the singer is on, and the pitch that corrects them to it.
//
// The pitch splits into a slow line and the wobble on it (as Melodyne splits
// centre and modulation, but without looking ahead: the split needs 0.12 s of a
// note before it can be trusted, and fades in). The line is pulled to the note;
// the wobble is scaled on its own.
//
// Pitches are in MIDI notes with 69 at 440 Hz, notes count from the reference.
class PitchCorrector {
 public:
  // Update() is called this often, in samples.
  static constexpr int kUpdateInterval = 16;

  // Sets the sample rate and starts anew.
  void Prepare(float sample_rate);

  // Follows the singer. `reference`: how many semitones the reference pitch
  // lies above 440 Hz. `now` is the time in samples.
  void Update(const CorrectionSettings& settings, const Triad& triad,
              float reference, const PitchDetector& detector,
              const PeriodTracker& periods, int64_t now);

  // Returns the note the singer is corrected to, and their note in the scale.
  int note() const { return note_; }
  int scale_note() const { return scale_note_; }

  // Returns the pitch to sing.
  float pitch() const { return pitch_; }
  // Returns by how many semitones the singer is moved when correction is on.
  float correction() const { return line_correction_ + wobble_correction_; }
  // Returns the wobble around the slow line, in semitones. It fades in with
  // each note, and is 0 between vowels.
  float wobble() const { return wobble_; }

  // Returns whether a vowel sounds or has ended less than 50 ms ago.
  bool is_singing() const { return is_singing_; }
  // Returns whether is_singing() was false before the last Update().
  bool was_silent() const { return was_silent_; }

 private:
  // Follows the pitch `sung` of a vowel. `step`: the share of the way that the
  // correction goes now.
  void FollowVowel(const CorrectionSettings& settings, const Triad& triad,
                   float reference, float sung, float step, int64_t now);

  // Returns how far the split can be trusted for a note that began at `since`.
  float Trust(int64_t since, int64_t now) const;

  float sample_rate_ = 0;
  PitchLine line_;
  int note_ = 60;
  int scale_note_ = 60;
  int64_t note_since_ = 0;
  int64_t scale_note_since_ = 0;
  float line_correction_ = 0;
  float wobble_correction_ = 0;
  float wobble_ = 0;
  float pitch_ = 69;
  bool is_singing_ = false;
  bool was_silent_ = true;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_PITCH_CORRECTOR_H_
