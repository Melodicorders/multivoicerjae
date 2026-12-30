// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_VOICE_GROUP_H_
#define MULTIVOICER_ENGINE_VOICE_GROUP_H_

#include <cstdint>

#include "engine/just_tuner.h"
#include "engine/random.h"
#include "engine/voice.h"
#include "music/pan_shape.h"

namespace multivoicer {

// How keys become notes.
struct PlayingRules {
  float slide_ms;  // time to cover 95% of an interval; below 10, notes restart
  int max_slide;   // 0 to 5: 1, 2, one step of the scale, 5, 12 semitones, any
  int scale_mask;
  bool is_just;
};

// What a new note is made of.
struct NoteStart {
  int copies;           // voices that sing it together, 1 to 3
  int vowel = -1;       // the caught vowel they sing, or -1
  int num_periods = 0;  // of that vowel
};

// What the groups of an engine draw from together. Voices are copied from one
// group to another, so a note has a number that no other group uses.
struct VoiceGroupSource {
  Random random{12345};
  int last_note = 0;
  float scatter_phase = 0;  // 0 to 1, see VoiceGroup::Scatter()
};

// The voices that sing the keys of MIDI or of the pad. With slides on, a new
// key takes over a voice from the chord before it. A released voice waits 50 ms
// for that, and a new key may also start from a voice still held: either way
// one gesture of the hand is one matching between the old chord and the new.
//
// Each single voice sits at its side times the width its pitch allows, and the
// sides are chosen so that they add up to nearly nothing.
//
// `now` is always the time in samples.
class VoiceGroup {
 public:
  static constexpr int kMaxVoices = 48;
  // A chord let go this recently is still where the next one slides from.
  static constexpr float kMemorySeconds = 0.5f;

  // `is_pad`: the voices of the pad drift to a new place, others start there.
  VoiceGroup(bool is_pad, VoiceGroupSource* source);

  // Sets the sample rate and starts anew.
  void Prepare(float sample_rate, const PanShape& pan);

  // Sets how far from the middle notes may be. `width` scales the shape.
  void SetPan(const PanShape& pan, float width);

  Voice* begin() { return voices_; }
  Voice* end() { return voices_ + kMaxVoices; }
  const Voice* begin() const { return voices_; }
  const Voice* end() const { return voices_ + kMaxVoices; }

  JustTuner& tuner() { return tuner_; }
  const JustTuner& tuner() const { return tuner_; }

  // Presses a key: places the note, limits its slide and tunes the chord.
  void Press(int key, float level, const NoteStart& start,
             const PlayingRules& rules, int64_t now);
  // Only places the note.
  void Place(int key, float level, const NoteStart& start,
             const PlayingRules& rules, int64_t now);
  // Starts new voices for a key at the pitch `from`. Returns the note's number.
  int StartNote(int key, float from, float level, const NoteStart& start,
                int64_t now);
  void Lift(int key, const PlayingRules& rules, int64_t now);

  // Returns a voice that is off or, when all are on, the one that is missed
  // least: the quietest that fades. When all are held a copy goes first, then
  // an automatic voice.
  Voice& FindFreeVoice();

  // Tells the tuner that a key was pressed or lifted.
  void TuneAfterKey(bool is_press, const PlayingRules& rules, int64_t now);
  // Judges the chord's tuning now.
  void Retune(const PlayingRules& rules, int64_t now);
  // Goes back to equal temperament.
  void ReleaseTuning(int64_t now);

  // Chooses sides for the notes of the newest gesture.
  void Balance(int64_t now);

  // Does what is due at `now`. To be called for every sample. `has_ended`: a
  // voice has just ended or was released.
  void Update(bool has_ended, const PlayingRules& rules, int64_t now);

  // Moves a voice to its place in the stereo field, and its tuning and glide
  // towards what they are to be. To be called every
  // kUpdateInterval samples.
  void UpdateVoice(const PlayingRules& rules, int64_t now, Voice& voice) const;

 private:
  int64_t Samples(float seconds) const {
    return static_cast<int64_t>(seconds * sample_rate_);
  }
  // Returns the time within which keys belong to one gesture.
  int64_t Gesture() const { return Samples(0.06f); }

  // Returns how far from the middle a pitch may be, 0 to 1.
  float WidthAt(float pitch) const;

  // The steps of Place() with slides on. These return whether they found
  // voices for the key.
  bool KeepSounding(int key, float level);
  bool MoveWaitingNote(int key, float level, const NoteStart& start,
                       int64_t now);
  bool SplitHeldNote(int key, float level, const NoteStart& start, int64_t now);

  // Return the number of the note nearest to the key, or -1: of those that
  // wait for a new key, and of those that fade or were heard just now. The
  // latter is held again.
  int FindWaitingNote(int key) const;
  int ReviveNote(int key, const NoteStart& start, int64_t now);

  // Gives the notes of a gesture their keys anew, so that no two cross.
  void Rematch(int64_t now);

  // Shortens the slides of a gesture to the longest allowed: such a voice
  // starts that much short of its note, on the side it comes from.
  void LimitSlides(const PlayingRules& rules, int64_t now);

  // Places three copies of a note anywhere inside the space its pitch allows,
  // but so that they add up to zero.
  void Scatter(int note);
  // Returns the smallest distance of three places, -1 to 1 in a space of
  // `width`, from each other and from the voices of other notes. `target` is
  // the pitch of the three.
  float SmallestGap(const float (&places)[3], int note, float target,
                    float width) const;

  void ApplyTuning(JustTuner::Decision decision, int64_t now);
  HeldKeys FindHeldKeys() const;
  void ChooseSides(bool has_settled, int64_t now);

  const bool is_pad_;
  VoiceGroupSource* const source_;

  float sample_rate_ = 0;
  float pan_step_ = 0;  // for each update, 0 to 1
  float side_step_ = 0;
  float tuning_step_ = 0;

  PanShape pan_;
  float width_ = 1;
  JustTuner tuner_;
  int64_t settles_at_ = -1;  // when to look at the balance again
  Voice voices_[kMaxVoices] = {};
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_VOICE_GROUP_H_
