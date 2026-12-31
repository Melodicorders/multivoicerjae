// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_CAUGHT_PAD_H_
#define MULTIVOICER_ENGINE_CAUGHT_PAD_H_

#include <cstdint>

#include "engine/layer.h"
#include "engine/layer_sound.h"
#include "engine/pad_snapshot.h"
#include "engine/pressed_keys.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/pan_shape.h"

namespace multivoicer {

struct PadSettings {
  float length_ms;  // of the vowel to catch
  float motion;     // how much of the caught vowel moves, 0 to 1
  float width;      // scales how far from the middle voices may be
  PlayingRules rules;
};

enum class PadState {
  kOff,
  kArmed,     // waits for a vowel
  kCatching,  // the vowel still sounds
  kRinging
};

// The pad. Pressing Sustain catches the next stretch of vowel, the chord, and
// the sound as set at that moment.
//
// Until that stretch is complete the pad already rings on the part of this
// vowel sung so far, then moves over to the full catch. Pressed in a pause, it
// takes the vowel just finished; otherwise it waits for the next one.
//
// The pad keeps the chord it caught, or follows the keys: then it plays
// whatever they do, with the caught vowel. Caught without a chord it is open:
// it takes the next one played.
class CaughtPad {
 public:
  // The pad fills in the vowels of `source`. `chord` are the voices it
  // catches, `keys` the keys it may follow.
  CaughtPad(LayerSource source, const VoiceGroup* chord,
            const PressedKeys* keys);

  // Sets the sample rate and starts anew, switched off. Whether it follows the
  // keys stays. `sound` is what is taken for the last one caught.
  void Prepare(float sample_rate, const PanShape& pan, const LayerSound& sound);
  // Goes on after the host has stopped, with the singer forgotten.
  void Restart();

  // To be called after every change.
  void Set(const PadSettings& settings) { settings_ = settings; }
  // Places the voices by the width that is set now. To be called before each
  // block.
  void StartBlock() { UpdatePan(); }

  // Catches or lets go. `sound` is what the chord plays with now.
  void SetSustain(bool is_on, const LayerSound& sound);
  void SetFollowsKeys(bool follows_keys);

  // Tells the pad about a key, after `keys` and `chord` were told.
  void Press(int key, float level);
  void Lift(int key);
  // Lets all keys go that the pad follows.
  void LiftAll();

  // Goes on by one sample. Returns whether sound() has changed.
  bool Update(const LayerSound& sound);
  // Moves the wobble on. To be called every kUpdateInterval samples.
  void UpdateWobble();

  // Returns false if there is no pad to store.
  bool Save(PadSnapshot& snapshot) const;
  // Makes a stored pad ring. `is_open`: only its vowel, and it waits for a
  // chord.
  void Load(const PadSnapshot& snapshot, bool is_open);

  // Returns whether a held voice has a vowel to sing.
  bool HasVoices() const;

  PadState state() const { return state_; }
  bool is_on() const { return state_ != PadState::kOff; }
  bool is_open() const { return is_open_; }
  // Returns the time of the first key after it was opened, or -1.
  int64_t first_key_at() const { return first_key_at_; }
  bool follows_keys() const { return follows_keys_; }
  const LayerSound& sound() const { return sound_; }
  Layer& layer() { return layer_; }
  const Layer& layer() const { return layer_; }

  // Returns the wobble that the voices of a locked triad share, in octaves: a
  // single reader walks the caught vowel back and forth.
  float wobble() const { return wobble_; }

 private:
  static constexpr int kNumVowels = 8;

  int64_t now() const { return source_.history->end(); }
  int64_t Samples(float seconds) const {
    return static_cast<int64_t>(seconds * sample_rate_);
  }
  VoiceGroup& group() { return layer_.group(); }

  // Returns the length of the stretch to catch.
  int64_t CatchLength() const;

  // Starts to catch with the vowel that sounds now, if any.
  void StartCatching();
  void WaitForVowel(const LayerSound& sound);
  void FinishCatching();

  // Catches a vowel sung since `begin`, and gives it to the voices. Returns
  // whether there was one.
  bool CatchVowel(int64_t begin, float min_seconds);
  // Returns a vowel that is not heard, or least. Ends the voices that sing it.
  int FreeVowel();
  void GiveVowel(int index);

  // Takes over a sound. The voices that are heard keep their pitch when the
  // bend changes; `is_kept`: but those still held go along.
  void TakeSound(const LayerSound& sound, bool is_kept);
  void TakeChord(const LayerSound& sound);
  // Takes the chord once more, for the keys that came shortly after the catch.
  void TakeLateChord();
  // Replaces the pad's voices with those of the chord. `is_late`: only with
  // those of keys that are down.
  void CopyChord(bool is_late);
  void ReleaseVoices();
  void UpdatePan();

  NoteStart MakeNoteStart() const;

  // Return how many voices they started, in all and with a key.
  struct VoiceCount {
    int all = 0;
    int with_key = 0;
  };
  VoiceCount StartPressedKeys();
  VoiceCount RestoreNotes(const PadSnapshot& snapshot);
  void RestoreNote(const PadSnapshot::Note& note, Voice& voice);

  LayerSource source_;
  const VoiceGroup* const chord_;
  const PressedKeys* const keys_;
  PadSettings settings_ = {};
  float sample_rate_ = 0;
  float wobble_step_ = 0;  // for each update, 0 to 1

  PadState state_ = PadState::kOff;
  bool follows_keys_ = false;
  bool is_open_ = false;
  bool was_pressed_on_vowel_ = false;
  int64_t catch_begin_ = 0;
  int64_t pressed_at_ = -1;  // Sustain, or -1
  int64_t first_key_at_ = -1;
  int64_t late_chord_at_ = -1;  // when to take it, or -1
  uint32_t num_sounds_ = 0;     // how often sound_ has changed
  LayerSound sound_ = {};

  float wobble_position_ = 0;
  float wobble_direction_ = 1;
  float wobble_ = 0;

  int vowel_ = -1;  // the one caught last, or -1
  Layer layer_;
  Vowel vowels_[kNumVowels];
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_CAUGHT_PAD_H_
