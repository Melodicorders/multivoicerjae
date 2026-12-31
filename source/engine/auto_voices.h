// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_AUTO_VOICES_H_
#define MULTIVOICER_ENGINE_AUTO_VOICES_H_

#include <cstdint>

#include "dsp/delay.h"
#include "engine/audio_history.h"
#include "engine/copy_leveler.h"
#include "engine/grain_player.h"
#include "engine/period_tracker.h"
#include "engine/pitch_corrector.h"
#include "engine/random.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "music/just_intonation.h"

namespace multivoicer {

struct AutoVoiceSettings {
  bool is_listed = false;  // it exists
  bool is_lit = true;      // and is to be heard
  int semitones = 4;       // from the singer
  float pan = 0;           // -1 to 1
  float gain = 1;
  float delay_ms = 0;
  int copies = 1;  // 1 to 3 sing it
};

struct AutoSettings {
  static constexpr int kNumVoices = 6;

  AutoVoiceSettings voices[kNumVoices];
  float pan_range;  // scales every pan, 0 to 1

  // Each voice sings the exact note its interval names, whatever the singer's
  // own pitch. Else it runs parallel to the singer.
  bool is_quantized;
  bool is_singer_corrected;
  // Intervals follow the scale, see NoteAtInterval(); else they are exact.
  bool is_diatonic;
  float vibrato;  // of a quantized voice, 1 is the singer's

  // For each sample, the share of the way that envelopes go.
  float attack;
  float release;
  float drift_cents;
  // How far the formants go along with the pitch, 0 to 1, and by how many
  // semitones they are moved.
  float formant_tracking;
  float formant_semitones;

  PlayingRules rules;
};

// What the automatic voices share with the rest of the engine.
struct AutoVoicesSource {
  Random* random;
  const PeriodTracker* periods;
  const AudioHistory* history;
  const GrainWindow* window;
  const VoiceGroup* group;  // moves their pan and tuning as its own
};

// The automatic voices: they sing along at an interval from the singer, without
// keys.
//
// `now` is always the time in samples. Pitches are in MIDI notes with 69 at
// 440 Hz.
class AutoVoices {
 public:
  static constexpr int kNumVoices = AutoSettings::kNumVoices;
  static constexpr int kMaxCopies = 3;

  explicit AutoVoices(const AutoVoicesSource& source) : source_(source) {}

  // Sets the sample rate, claims the memory of the delays and starts anew. Not
  // for the audio thread.
  void Prepare(float sample_rate);
  // Starts anew.
  void Reset();

  // Silences what the delays hold: at once, or for a jump in the song, over
  // 5 ms.
  void ClearDelays();
  void Jump();

  void Set(const AutoSettings& settings) { settings_ = settings; }

  // Follows the singer. To be called after each PitchCorrector::Update().
  // `is_voiced`: a vowel sounds now. `reference`: how many semitones the
  // reference pitch lies above 440 Hz.
  void Follow(const PitchCorrector& singer, bool is_voiced, const Triad& triad,
              float reference, int64_t now);

  // Adds the next frame to `left` and `right`.
  void Process(int64_t now, float& left, float& right);

  const Voice& voice(int index, int copy) const {
    return seats_[index][copy].voice;
  }
  // Returns the pitch a voice is asked to sing.
  float pitch(int index) const { return pitches_[index]; }

 private:
  static constexpr int kCopiesSeed = 54321;

  // The place of a voice, or of one copy.
  //
  // The random numbers are shared. So a voice that is not lit draws its own for
  // as long as a lit one would; else the others, and a ringing pad, would hear
  // the lamp. `lit_envelope` is the envelope it would have.
  struct Seat {
    Voice voice;
    bool is_taken;
    bool is_listed;
    float lit_envelope;
  };

  // Returns the note a voice is to sing.
  int FindNote(int index, const PitchCorrector& singer) const;

  void UpdatePitches(const PitchCorrector& singer, bool is_voiced,
                     const Triad& triad, float reference);
  void UpdateCopyGain(int index);
  void UpdateSeat(int index, int copy, int64_t now);

  // Puts a new voice, not heard yet, into a seat.
  void TakeSeat(int index, int copy, int64_t now);

  // Returns where a copy sits, -1 to 1.
  float PanOf(int index, int copy) const;

  // Goes on with a seat that may be dark.
  void ProcessSeat(int index, int copy, int64_t now);
  // Replaces the frame of a voice with the delayed one.
  void PassThroughDelay(int index, bool is_playing, int64_t now,
                        float (&frame)[2]);
  void AddGrain(int index, int64_t now, Voice& voice);

  // Copies have their own random numbers, so that neither the others nor a
  // ringing pad hear their count change.
  Random& RandomOf(int copy) {
    return copy == 0 ? *source_.random : copies_random_;
  }

  const AutoVoicesSource source_;
  AutoSettings settings_ = {};
  float sample_rate_ = 0;
  float interval_step_ = 0;  // for each update, 0 to 1
  float quantized_step_ = 0;

  Random copies_random_{kCopiesSeed};
  float intervals_[kNumVoices] = {};  // from the singer, in semitones
  float pitches_[kNumVoices] = {};
  float copy_gains_[kNumVoices] = {};
  CopyLeveler levelers_[kNumVoices];
  Seat seats_[kNumVoices][kMaxCopies] = {};
  Delay delays_[kNumVoices];
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_AUTO_VOICES_H_
