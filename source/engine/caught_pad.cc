// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/caught_pad.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "engine/layer.h"
#include "engine/layer_sound.h"
#include "engine/pad_snapshot.h"
#include "engine/pressed_keys.h"
#include "engine/random.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "engine/vowel_finder.h"
#include "music/pan_shape.h"

namespace multivoicer {
namespace {

constexpr int kUpdateInterval = 16;
constexpr int64_t kLongAgo = -1000000;
constexpr int kMinPeriods = 4;
constexpr int kNumEvenGroups = 6;

// Keys this soon after Sustain belong to one gesture with it.
constexpr float kGestureSeconds = 0.06f;
// The last of them is waited for this long.
constexpr float kLateChordSeconds = 0.03f;
// An open pad takes all keys that come this soon after the first.
constexpr float kOpenSeconds = 0.15f;
// Sustain in a pause still takes a vowel that ended this recently.
constexpr float kRecentSeconds = 0.3f;

// With the chord turned off, the pad takes the chord's normal level.
LayerSound AudibleSound(LayerSound sound) {
  if (sound.gain <= 0) sound.gain = 0.9f;
  return sound;
}

// Returns the index of the first automatic voice that sings together with the
// one at `index`, which may be this one.
int FindFirstCopy(const PadSnapshot::Note* notes, int index) {
  int first = 0;
  while (first < index && !(notes[first].is_auto && notes[first].copies != 1 &&
                            notes[first].group == notes[index].group)) {
    first++;
  }
  return first;
}

}  // namespace

CaughtPad::CaughtPad(LayerSource source, const VoiceGroup* chord,
                     const PressedKeys* keys)
    : source_(source),
      chord_(chord),
      keys_(keys),
      layer_({source.group_source, source.periods, source.pitch, source.history,
              source.window, vowels_}) {}

void CaughtPad::Prepare(float sample_rate, const PanShape& pan,
                        const LayerSound& sound) {
  sample_rate_ = sample_rate;
  wobble_step_ = 1 - std::exp(-kUpdateInterval / (0.02f * sample_rate));
  layer_.Prepare(sample_rate, pan);
  std::memset(vowels_, 0, sizeof(vowels_));

  state_ = PadState::kOff;
  is_open_ = false;
  was_pressed_on_vowel_ = false;
  catch_begin_ = 0;
  pressed_at_ = first_key_at_ = late_chord_at_ = -1;
  sound_ = sound;
  wobble_position_ = 0;
  wobble_direction_ = 1;
  wobble_ = 0;
  vowel_ = -1;
}

void CaughtPad::Restart() {
  if (state_ != PadState::kCatching) return;
  state_ = vowel_ >= 0 && HasVoices() ? PadState::kRinging : PadState::kArmed;
}

void CaughtPad::UpdatePan() { group().SetPan(sound_.pan, settings_.width); }

bool CaughtPad::HasVoices() const {
  return std::any_of(layer_.group().begin(), layer_.group().end(),
                     [](const Voice& voice) {
                       return voice.is_on && voice.is_held && voice.vowel >= 0;
                     });
}

int64_t CaughtPad::CatchLength() const {
  return static_cast<int64_t>(std::min(
      settings_.length_ms * 0.001f * sample_rate_, 0.85f * Vowel::kMaxSamples));
}

void CaughtPad::SetSustain(bool is_on, const LayerSound& sound) {
  if (is_on == this->is_on()) return;
  if (!is_on) {
    state_ = PadState::kOff;
    is_open_ = false;
    for (Voice& voice : group()) {
      if (!voice.is_on) continue;
      voice.is_held = false;
      if (voice.vowel < 0) voice.is_on = false;
    }
    return;
  }

  vowel_ = -1;
  was_pressed_on_vowel_ = source_.periods->is_held();
  pressed_at_ = now();
  late_chord_at_ = -1;
  TakeChord(sound);
  StartCatching();
}

void CaughtPad::StartCatching() {
  const PeriodTracker& periods = *source_.periods;
  if (periods.is_held()) {
    state_ = PadState::kCatching;
    catch_begin_ = now();
    CatchVowel(
        std::max(now() - CatchLength(), periods.held_since() - Samples(0.02f)),
        0.03f);
    return;
  }
  const bool is_recent = now() - periods.last_held() < Samples(kRecentSeconds);
  state_ = is_recent && CatchVowel(periods.last_held() - CatchLength(), 0.04f)
               ? PadState::kRinging
               : PadState::kArmed;
}

bool CaughtPad::Update(const LayerSound& sound) {
  if (state_ == PadState::kOff) return false;
  const uint32_t num_sounds = num_sounds_;
  if (late_chord_at_ >= 0 && now() >= late_chord_at_) TakeLateChord();
  if (state_ == PadState::kArmed && source_.periods->is_held()) {
    WaitForVowel(sound);
  }
  if (state_ == PadState::kCatching) FinishCatching();
  if (is_open_ && first_key_at_ >= 0 &&
      now() - first_key_at_ >= Samples(kOpenSeconds)) {
    is_open_ = false;
  }
  return num_sounds_ != num_sounds;
}

void CaughtPad::WaitForVowel(const LayerSound& sound) {
  const auto is_held = [](const Voice& voice) {
    return voice.is_on && voice.is_held;
  };
  if (std::any_of(chord_->begin(), chord_->end(), is_held) ||
      std::none_of(group().begin(), group().end(), is_held)) {
    TakeChord(sound);
  } else {
    TakeSound(AudibleSound(sound), true);
  }
  state_ = PadState::kCatching;
  catch_begin_ = now();
}

void CaughtPad::FinishCatching() {
  const PeriodTracker& periods = *source_.periods;
  const bool has_ended =
      !periods.is_held() && now() - periods.last_held() > Samples(0.03f);
  if (now() - catch_begin_ < CatchLength() && !has_ended) return;

  // Pressed on a vowel, something must ring. Where it waited for one, a blip
  // does not count.
  if (!CatchVowel(std::min(catch_begin_, now() - CatchLength()), 0.045f) &&
      was_pressed_on_vowel_) {
    CatchVowel(catch_begin_ - CatchLength(), 0.02f);
  }
  state_ = vowel_ >= 0 ? PadState::kRinging : PadState::kArmed;
}

bool CaughtPad::CatchVowel(int64_t begin, float min_seconds) {
  const float level = source_.pitch->level();
  const auto run = FindVowel(*source_.periods, *source_.history, level,
                             sample_rate_, begin, min_seconds);
  if (!run) return false;
  const int index = FreeVowel();
  if (!CopyVowel(*run, *source_.periods, *source_.history, level,
                 vowels_[index])) {
    return false;
  }
  GiveVowel(index);
  return true;
}

int CaughtPad::FreeVowel() {
  float loudness[kNumVowels] = {};
  for (const Voice& voice : group()) {
    if (!voice.is_on) continue;
    if (voice.vowel >= 0) {
      float& loudest = loudness[voice.vowel];
      loudest =
          std::max(loudest, 0.001f + voice.envelope + (voice.is_held ? 1 : 0));
    }
    for (int i = 0; i < kNumVowels; i++) {
      if (voice.grains.IsPlaying(vowels_[i])) {
        loudness[i] = std::max(loudness[i], 0.001f + voice.envelope);
      }
    }
  }
  if (vowel_ >= 0) loudness[vowel_] += 1;

  const int index = static_cast<int>(
      std::min_element(loudness, loudness + kNumVowels) - loudness);
  if (loudness[index] > 0) {
    for (Voice& voice : group()) {
      if (voice.is_on && voice.vowel == index) voice.is_on = false;
    }
  }
  return index;
}

void CaughtPad::GiveVowel(int index) {
  vowel_ = index;
  Random& random = source_.group_source->random;
  const auto last = static_cast<float>(vowels_[index].num_periods - 1);
  for (Voice& voice : group()) {
    if (!voice.is_on || !voice.is_held) continue;
    const bool is_first = voice.vowel < 0;
    voice.vowel = index;
    if (is_first) {
      voice.vowel_home = 0.5f + 0.35f * random.Next();
      voice.direction = random.Next() > 0 ? 1 : -1;
      voice.next_grain = now() + 4 +
                         (0.25f + 0.25f * random.Next()) * sample_rate_ /
                             (440 * std::exp2((voice.key - 69) / 12.f));
    }
    voice.vowel_position = std::clamp(voice.vowel_home * last, 0.f, last);
    voice.period = static_cast<int>(voice.vowel_position);
  }
}

void CaughtPad::TakeSound(const LayerSound& sound, bool is_kept) {
  if (!follows_keys_) {
    for (Voice& voice : group()) {
      if (voice.is_on && !(is_kept && voice.is_held)) {
        voice.bend_offset += sound_.bend - sound.bend;
      }
    }
  }
  sound_ = sound;
  num_sounds_++;
}

void CaughtPad::TakeChord(const LayerSound& sound) {
  TakeSound(AudibleSound(sound), false);
  CopyChord(false);
}

void CaughtPad::TakeLateChord() {
  late_chord_at_ = -1;
  CopyChord(true);
  is_open_ = false;
  if (vowel_ >= 0) GiveVowel(vowel_);
}

void CaughtPad::CopyChord(bool is_late) {
  const auto is_played = [is_late](const Voice& voice) {
    return voice.is_on && voice.is_held && (!is_late || voice.release_in == 0);
  };
  const bool has_chord = std::any_of(chord_->begin(), chord_->end(), is_played);
  if (is_late && !has_chord) return;
  // Without one, the chord that was let go just now.
  const auto was_played = [this](const Voice& voice) {
    return voice.is_on && !voice.is_held && voice.released_at > 0 &&
           now() - voice.released_at < Samples(0.1f);
  };

  UpdatePan();
  ReleaseVoices();
  int count = 0;
  for (const Voice& chord_voice : *chord_) {
    if (has_chord ? !is_played(chord_voice) : !was_played(chord_voice)) {
      continue;
    }
    // As it stands: its pitch in the middle of a slide, its place and level.
    Voice& voice = group().FindFreeVoice();
    voice = chord_voice;
    voice.is_held = true;
    voice.released_at = 0;
    voice.grains.Clear();
    voice.envelope = 0;
    voice.release_in = 0;
    voice.release_speed = 1;
    voice.vowel = -1;
    voice.split_at = kLongAgo;
    voice.next_grain = static_cast<double>(now());
    count++;
  }
  group().tuner().Adopt(chord_->tuner().triad(), now());
  is_open_ = count == 0;
  first_key_at_ = -1;
  layer_.SetNumSounding(count);
  if (count > 0) layer_.JumpToGains(sound_);
}

void CaughtPad::ReleaseVoices() {
  for (Voice& voice : group()) {
    if (!voice.is_on || !voice.is_held) continue;
    voice.is_held = false;
    if (voice.vowel < 0) voice.is_on = false;
  }
}

NoteStart CaughtPad::MakeNoteStart() const {
  if (vowel_ < 0) return {sound_.copies};
  return {sound_.copies, vowel_, vowels_[vowel_].num_periods};
}

void CaughtPad::SetFollowsKeys(bool follows_keys) {
  if (follows_keys == follows_keys_) return;
  follows_keys_ = follows_keys;
  if (!is_on() || !follows_keys) return;

  for (Voice& voice : group()) {
    if (voice.is_on && voice.is_held && !keys_->IsDown(voice.key)) {
      voice.is_held = false;
    }
  }
  for (int key = 0; key < PressedKeys::kNumKeys; key++) {
    if (!keys_->IsDown(key)) continue;
    const bool has_key =
        std::any_of(group().begin(), group().end(), [key](const Voice& voice) {
          return voice.is_on && voice.is_held && voice.key == key;
        });
    if (!has_key) {
      group().Press(key, 1, MakeNoteStart(), settings_.rules, now());
    }
  }
}

void CaughtPad::Press(int key, float level) {
  if (!is_on()) return;
  if (follows_keys_) {
    group().Press(key, level, MakeNoteStart(), settings_.rules, now());
    return;
  }
  if (!is_open_) {
    if (pressed_at_ >= 0 && now() - pressed_at_ < Samples(kGestureSeconds)) {
      late_chord_at_ = now() + Samples(kLateChordSeconds);
    }
    return;
  }
  if (first_key_at_ < 0) first_key_at_ = now();
  group().StartNote(key, static_cast<float>(key), level, MakeNoteStart(),
                    now());
  group().Balance(now());
  group().TuneAfterKey(true, settings_.rules, now());
}

void CaughtPad::Lift(int key) {
  if (is_on() && follows_keys_) group().Lift(key, settings_.rules, now());
}

void CaughtPad::LiftAll() {
  if (!follows_keys_) return;
  group().tuner().ForgetTriad();
  for (Voice& voice : group()) voice.is_held = false;
}

void CaughtPad::UpdateWobble() {
  if (vowel_ < 0) return;
  const Vowel& vowel = vowels_[vowel_];
  if (vowel.num_periods < 2) return;

  const float motion = settings_.motion;
  const float lowest = (1 - motion) * 0.5f * (vowel.num_periods - 1);
  const float highest = lowest + motion * (vowel.num_periods - 1);
  const int period =
      std::clamp(static_cast<int>(wobble_position_), 0, vowel.num_periods - 1);
  wobble_position_ += wobble_direction_ * (0.25f + 0.5f * motion) *
                      kUpdateInterval / std::max(vowel.length[period], 1.f);
  if (wobble_position_ >= highest) {
    wobble_position_ = highest;
    wobble_direction_ = -1;
  }
  if (wobble_position_ <= lowest) {
    wobble_position_ = lowest;
    wobble_direction_ = 1;
  }

  const int before =
      std::clamp(static_cast<int>(wobble_position_), 0, vowel.num_periods - 2);
  const float fraction = std::clamp(wobble_position_ - before, 0.f, 1.f);
  const float* const offset = vowel.pitch_offset + before;
  wobble_ +=
      wobble_step_ * (offset[0] + fraction * (offset[1] - offset[0]) - wobble_);
}

bool CaughtPad::Save(PadSnapshot& snapshot) const {
  if (state_ != PadState::kRinging && state_ != PadState::kCatching) {
    return false;
  }
  if (vowel_ < 0 || vowels_[vowel_].num_periods < kMinPeriods) return false;

  StoreVowel(vowels_[vowel_], sample_rate_, snapshot);
  snapshot.sound = sound_;
  snapshot.triad = layer_.group().tuner().triad();
  snapshot.num_notes = 0;
  if (!follows_keys_) StoreNotes(layer_.group(), snapshot);
  snapshot.is_used = true;
  snapshot.is_version_3 = false;
  return true;
}

void CaughtPad::Load(const PadSnapshot& snapshot, bool is_open) {
  ReleaseVoices();
  state_ = PadState::kRinging;
  is_open_ = is_open;
  first_key_at_ = pressed_at_ = late_chord_at_ = -1;
  vowel_ = -1;
  vowel_ = FreeVowel();
  RestoreVowel(snapshot, sample_rate_, vowels_[vowel_]);
  TakeSound(snapshot.sound, false);
  UpdatePan();
  group().tuner().Restore(snapshot.triad);

  VoiceCount count;
  if (follows_keys_) {
    count = StartPressedKeys();
  } else if (!is_open) {
    count = RestoreNotes(snapshot);
  }
  layer_.SetNumSounding(snapshot.is_version_3 ? count.all : count.with_key);
  if (count.all > 0) layer_.JumpToGains(sound_);
}

CaughtPad::VoiceCount CaughtPad::StartPressedKeys() {
  VoiceCount count;
  for (int key = 0; key < PressedKeys::kNumKeys; key++) {
    if (!keys_->IsDown(key)) continue;
    group().Place(key, 1, MakeNoteStart(), settings_.rules, now());
    count.all++;
    count.with_key++;
  }
  return count;
}

CaughtPad::VoiceCount CaughtPad::RestoreNotes(const PadSnapshot& snapshot) {
  const PadSnapshot::Note* const notes = snapshot.notes;
  // Catches once took the automatic voices too. They are left out, unless there
  // is nothing else.
  const bool has_keys =
      std::any_of(notes, notes + snapshot.num_notes,
                  [](const PadSnapshot::Note& note) { return !note.is_auto; });

  VoiceCount count;
  int last_group = -1;
  int last_even_group = 0;
  int8_t even_groups[VoiceGroup::kMaxVoices] = {};
  for (int i = 0; i < snapshot.num_notes; i++) {
    const PadSnapshot::Note& note = notes[i];
    if (note.is_auto && has_keys) continue;
    if (note.group != last_group) {
      last_group = note.group;
      source_.group_source->last_note++;
    }
    Voice& voice = group().FindFreeVoice();
    RestoreNote(note, voice);
    count.all++;
    if (!note.is_auto) {
      count.with_key++;
      continue;
    }

    if (note.copies == 1) continue;
    even_groups[i] = even_groups[FindFirstCopy(notes, i)];
    if (even_groups[i] == 0) {
      last_even_group = last_even_group % kNumEvenGroups + 1;
      even_groups[i] = static_cast<int8_t>(last_even_group);
    }
    voice.even_group = even_groups[i];
  }
  return count;
}

void CaughtPad::RestoreNote(const PadSnapshot::Note& note, Voice& voice) {
  voice = MakeVoice(note.key, note.copy, note.copies, note.target, now(),
                    sample_rate_, source_.group_source->random);
  voice.group = source_.group_source->last_note;
  voice.target = note.target;
  voice.level = note.level;
  voice.side = note.side;
  voice.spread = note.spread;
  voice.is_auto = note.is_auto;
  voice.auto_pan = note.auto_pan;
  voice.formant_offset = note.formant_offset;
  voice.glide_factor = note.glide_factor;
  voice.just_target = voice.just_cents = note.just_target;
  voice.is_just = note.is_just;
  voice.just_share = note.is_just ? 1 : 0;
  voice.is_carried = true;
  voice.assigned_at = now() - Samples(1);
  voice.split_at = kLongAgo;
  voice.vowel = vowel_;
  voice.vowel_home = note.vowel_home;
  voice.vowel_position = voice.vowel_home * (vowels_[vowel_].num_periods - 1);
  voice.period = static_cast<int>(voice.vowel_position);
}

}  // namespace multivoicer
