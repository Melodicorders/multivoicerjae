// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_ENGINE_H_
#define MULTIVOICER_ENGINE_ENGINE_H_

#include <cstdint>

#include "dsp/effects_strip.h"
#include "engine/audio_history.h"
#include "engine/auto_voices.h"
#include "engine/caught_pad.h"
#include "engine/engine_settings.h"
#include "engine/grain_player.h"
#include "engine/layer.h"
#include "engine/layer_sound.h"
#include "engine/pad_snapshot.h"
#include "engine/period_tracker.h"
#include "engine/pitch_corrector.h"
#include "engine/pitch_detector.h"
#include "engine/pressed_keys.h"
#include "engine/room.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "music/just_intonation.h"

namespace multivoicer {

// Makes many voices of one, in real time.
//
// The microphone is cleaned and coloured first, and everything is made from the
// result: the singer, whose pitch may be corrected, the chord of MIDI keys, the
// automatic voices and the pad. The last three have effects of their own. All
// share one room.
//
// Only the constructor claims memory. All calls belong on one thread. Pitches
// count from 440 Hz, notes and keys from the reference pitch.
class Engine {
 public:
  // What has a meter.
  enum class Part { kMicrophone, kSinger, kChord, kAuto, kPad };
  static constexpr int kNumParts = 5;

  explicit Engine(float sample_rate);

  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Starts anew, like a new engine with the same settings.
  void Reset();
  // Forgets the singer and the keys but keeps a ringing pad, for when the host
  // stops and starts the audio.
  void Restart();
  // Prepares for a jump in the song. Some hosts then repeat the notes that
  // sound already, so until the next Process() a key that is down is not
  // counted twice.
  void Jump();

  void Set(const EngineSettings& settings) { settings_ = settings; }
  // Tunes triads in root position pure, above a root in equal temperament. A
  // pad that keeps its chord stays as it is.
  void SetJustIntonation(bool is_just);
  void SetBend(float semitones) { bend_target_ = semitones; }

  // `velocity` is 0 to 1. Keys outside 0 to 127 are ignored.
  void NoteOn(int key, float velocity);
  void NoteOff(int key);
  // Lifts all keys. A pad that keeps its chord rings on: hosts call this when
  // the song stops.
  void AllNotesOff();
  // Returns whether the keys that are down are exactly those of a stored pad.
  bool HoldsKeysOf(const PadSnapshot& snapshot) const;

  // These are CaughtPad's, with the sound as it is now.
  void SetSustain(bool is_on);
  void SetPadFollowsKeys(bool follows_keys);
  bool SavePad(PadSnapshot& snapshot) const { return pad_.Save(snapshot); }
  void LoadPad(const PadSnapshot& snapshot, bool is_open);

  void Process(const float* input, float* left, float* right, int num_samples);

  // Returns how long the room rings on after its input, in samples.
  int FindTailSamples();

  // Returns the loudest sample of a part since the last call.
  float TakePeak(Part part);

  float sample_rate() const { return sample_rate_; }
  // Returns the time in samples.
  int64_t now() const { return now_; }
  float bend() const { return bend_; }
  // Returns how many semitones the reference pitch lies above 440 Hz.
  float reference() const { return reference_; }

  const EffectsStrip& microphone_effects() const { return microphone_effects_; }
  const PitchDetector& pitch() const { return pitch_; }
  const PitchCorrector& corrector() const { return corrector_; }
  // Returns the triad the singer is tuned to.
  const Triad& singer_triad() const { return singer_triad_; }
  const VoiceGroup& chord() const { return chord_.group(); }
  const AutoVoices& autos() const { return autos_; }
  const CaughtPad& pad() const { return pad_; }

 private:
  // The parts that send to the room.
  enum Send { kSingerSend, kChordSend, kAutoSend, kPadSend, kNumSends };

  // Return the settings for the parts, from settings_.
  PlayingRules Rules() const;
  LayerSound ChordSound() const;
  LayerSound PadSound() const;
  AutoSettings FindAutoSettings(float attack, float release) const;
  CorrectionSettings FindCorrectionSettings() const;

  // Returns the share of the way that an envelope goes in one sample.
  float EnvelopeStep(float milliseconds) const;

  // Tells the pad the settings. To be called before each of its events.
  void UpdatePadSettings();

  void StartBlock();
  // When the number of copies has changed, starts the notes that are held anew:
  // the old voices fade out under the new.
  void UpdateCopies();

  // The steps of Process().
  float Listen(float input);
  void MoveGlides();
  void UpdateTuning();
  void UpdateSingerTriad();
  void PlayChord(float& left, float& right);
  void PlayPad(float& left, float& right);
  float PlaySinger(float microphone);

  // Moves a send towards its setting, and stops there.
  void MoveSend(float target, float& send) const;
  void Measure(Part part, float left, float right);

  const float sample_rate_;
  // For each sample, the share of the way that faders and pitches go.
  const float fader_step_;
  const float pitch_step_;

  EngineSettings settings_;
  bool is_just_ = false;
  int64_t now_ = 0;
  bool has_jumped_ = false;

  GrainWindow window_;
  PitchDetector pitch_;
  PeriodTracker periods_;
  VoiceGroupSource source_;
  PressedKeys keys_;

  Layer chord_;
  LayerSound chord_sound_ = {};
  int copies_ = 1;  // of each note of the chord, as last played
  bool is_choir_ = false;

  CaughtPad pad_;
  LayerSound pad_sound_ = {};
  float pad_gain_ = 1;
  // The effects of the pad, and once more for what it brought into the room
  // when it was caught.
  EffectsStrip pad_effects_;
  EffectsStrip pad_room_effects_;

  AutoVoices autos_;

  EffectsStrip microphone_effects_;
  PitchCorrector corrector_;
  Triad singer_triad_;
  Voice singer_voice_ = {};     // sings the corrected pitch
  float singer_voice_mix_ = 0;  // how much of it is heard, 0 to 1
  float singer_gain_ = 0;

  float bend_ = 0;  // in semitones
  float bend_target_ = 0;
  float reference_ = 0;
  float reference_target_ = 0;

  Room room_;
  float sends_[kNumSends] = {};
  float caught_send_ = 0;  // of the pad, as it was caught
  float caught_auto_send_ = 0;

  float peaks_[kNumParts] = {};

  // These 2 MB come last: in between, they slow the rest down by 3%.
  AudioHistory history_;
};

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_ENGINE_H_
