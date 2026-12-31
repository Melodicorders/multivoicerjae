// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/voice_group.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/just_tuner.h"
#include "engine/voice.h"
#include "music/just_intonation.h"
#include "music/pan_shape.h"
#include "music/scale.h"

namespace multivoicer {
namespace {

constexpr int64_t kLongAgo = -1000000;
constexpr float kFar = 1e9f;

// UpdateVoice() is called this often, in samples.
constexpr int kUpdateInterval = 16;

// Released faster than this, a note was cut off and is not taken up again.
constexpr float kFastRelease = 2;

bool IsSlideOn(const PlayingRules& rules) { return rules.slide_ms >= 10; }

bool IsHeld(const Voice& voice) { return voice.is_on && voice.is_held; }

// Returns whether a key that is down holds the voice.
bool IsHeldByKey(const Voice& voice) {
  return IsHeld(voice) && voice.release_in == 0 && !voice.is_auto;
}

bool IsFading(const Voice& voice) {
  return !voice.is_held && voice.released_at > 0 &&
         voice.release_speed < kFastRelease;
}

// Returns the share of the way that a smoother goes in `samples` samples.
float SmoothingStep(float seconds, int samples, float sample_rate) {
  return 1 - std::exp(-samples / (seconds * sample_rate));
}

// Returns how far a voice may slide, in semitones.
float LongestSlide(const Voice& voice, const PlayingRules& rules) {
  constexpr float kSemitones[] = {1, 2, 0, 5, 12, 200};
  constexpr int kScaleStep = 2;
  if (rules.max_slide != kScaleStep) {
    return kSemitones[std::clamp(rules.max_slide, 0, 5)];
  }
  // The distance to the scale's next note on the side it comes from: 1 or 2
  // semitones in a major key, 3 only where the scale itself has such a gap.
  const int direction = voice.start_pitch < voice.key ? -1 : 1;
  for (int i = 1; i < 12; i++) {
    if (IsInScale(rules.scale_mask, voice.key + direction * i)) return i;
  }
  return 12;
}

// A note of one voice, on its side of the middle.
struct SidedNote {
  int note;
  float width;
  int side;
  bool is_new;
};

// Puts each new note on the lighter side, the widest first (greedy number
// partitioning), so that the sum is at most the widest. Returns the sum.
double SideNewNotes(SidedNote* notes, int count) {
  std::sort(notes, notes + count, [](const SidedNote& a, const SidedNote& b) {
    return a.width > b.width;
  });
  double sum = 0;
  for (int i = 0; i < count; i++) {
    if (!notes[i].is_new) sum += notes[i].side * notes[i].width;
  }
  for (int i = 0; i < count; i++) {
    if (!notes[i].is_new) continue;
    if (sum > 1e-6) {
      notes[i].side = -1;
    } else if (sum < -1e-6) {
      notes[i].side = 1;
    }
    sum += notes[i].side * notes[i].width;
  }
  return sum;
}

// Flips single notes, the most helpful first, until the sum is at most the
// widest.
void FlipSides(double sum, SidedNote* notes, int count) {
  float widest = 0;
  for (int i = 0; i < count; i++) widest = std::max(widest, notes[i].width);
  for (int flips = 0; flips < count && std::fabs(sum) > widest + 1e-4;
       flips++) {
    int best = -1;
    double best_sum = std::fabs(sum) - 1e-6;
    for (int i = 0; i < count; i++) {
      const double flipped =
          std::fabs(sum - 2 * notes[i].side * notes[i].width);
      if (flipped < best_sum) {
        best_sum = flipped;
        best = i;
      }
    }
    if (best < 0) return;
    sum -= 2 * notes[best].side * notes[best].width;
    notes[best].side = -notes[best].side;
  }
}

// Lets the voice sing the caught vowel from its own place in it.
void PlaceInVowel(const NoteStart& start, Voice& voice) {
  voice.vowel = start.vowel;
  voice.vowel_position = voice.vowel_home * (start.num_periods - 1);
  voice.period = static_cast<int>(voice.vowel_position);
}

}  // namespace

VoiceGroup::VoiceGroup(bool is_pad, VoiceGroupSource* source)
    : is_pad_(is_pad), source_(source) {}

void VoiceGroup::Prepare(float sample_rate, const PanShape& pan) {
  sample_rate_ = sample_rate;
  pan_step_ = SmoothingStep(0.07f, kUpdateInterval, sample_rate);
  side_step_ = SmoothingStep(0.25f, kUpdateInterval, sample_rate);
  tuning_step_ = SmoothingStep(0.02f, kUpdateInterval, sample_rate);
  SetPan(pan, 1);
  tuner_.Prepare(sample_rate);
  settles_at_ = -1;
  for (Voice& voice : voices_) voice = Voice();
}

void VoiceGroup::SetPan(const PanShape& pan, float width) {
  pan_ = pan;
  width_ = width;
}

void VoiceGroup::Press(int key, float level, const NoteStart& start,
                       const PlayingRules& rules, int64_t now) {
  Place(key, level, start, rules, now);
  LimitSlides(rules, now);
  TuneAfterKey(true, rules, now);
}

void VoiceGroup::Place(int key, float level, const NoteStart& start,
                       const PlayingRules& rules, int64_t now) {
  if (IsSlideOn(rules)) {
    if (KeepSounding(key, level) || MoveWaitingNote(key, level, start, now) ||
        SplitHeldNote(key, level, start, now)) {
      return;
    }
  } else {
    for (Voice& voice : voices_) {
      if (IsHeld(voice) && voice.key == key && !voice.is_auto) {
        voice.is_held = false;
      }
    }
  }
  StartNote(key, key, level, start, now);
  Balance(now);
}

int VoiceGroup::StartNote(int key, float from, float level,
                          const NoteStart& start, int64_t now) {
  const int note = ++source_->last_note;
  for (int copy = 0; copy < start.copies; copy++) {
    Voice& voice = FindFreeVoice();
    voice = MakeVoice(key, copy, start.copies, from, now, sample_rate_,
                      source_->random);
    voice.group = note;
    voice.level = level;
    voice.split_at = kLongAgo;
    if (start.vowel >= 0) PlaceInVowel(start, voice);
  }
  if (start.copies == 3 && pan_.mode == PanMode::kChoir) Scatter(note);
  return note;
}

void VoiceGroup::Lift(int key, const PlayingRules& rules, int64_t now) {
  for (Voice& voice : voices_) {
    if (!IsHeldByKey(voice) || voice.key != key) continue;
    if (!IsSlideOn(rules)) {
      voice.is_held = false;
    } else if (now - voice.split_at < Samples(0.15f)) {
      // Another voice has already gone on from here.
      voice.is_held = false;
      voice.release_speed = 6;
    } else {
      voice.release_in = std::max<int64_t>(1, Samples(0.05f));
    }
  }
  if (!IsSlideOn(rules)) Balance(now);
  TuneAfterKey(false, rules, now);
}

Voice& VoiceGroup::FindFreeVoice() {
  for (Voice& voice : voices_) {
    if (!voice.is_on) return voice;
  }
  Voice* best = voices_;
  for (Voice& voice : voices_) {
    if (!voice.is_held && (best->is_held || voice.envelope < best->envelope)) {
      best = &voice;
    }
  }
  if (!best->is_held) return *best;
  for (Voice& voice : voices_) {
    if (voice.is_auto && (!best->is_auto || voice.copy > best->copy)) {
      best = &voice;
    }
  }
  return *best;
}

void VoiceGroup::TuneAfterKey(bool is_press, const PlayingRules& rules,
                              int64_t now) {
  if (!rules.is_just) return;
  ApplyTuning(tuner_.KeysChanged(FindHeldKeys(), is_press, now), now);
}

void VoiceGroup::Retune(const PlayingRules& rules, int64_t now) {
  if (!rules.is_just) {
    tuner_.CancelJudgement();
    return;
  }
  const bool is_silent = std::none_of(begin(), end(), IsHeld);
  ApplyTuning(tuner_.Judge(FindHeldKeys(), is_silent, now), now);
}

void VoiceGroup::ReleaseTuning(int64_t now) {
  tuner_.ForgetTriad();
  ApplyTuning(JustTuner::Decision::kRelease, now);
}

void VoiceGroup::Balance(int64_t now) {
  settles_at_ = now + Samples(0.12f);
  ChooseSides(false, now);
}

void VoiceGroup::Update(bool has_ended, const PlayingRules& rules,
                        int64_t now) {
  if (has_ended) Balance(now);
  if (now == settles_at_) ChooseSides(true, now);
  if (tuner_.IsDue(now)) Retune(rules, now);
}

void VoiceGroup::UpdateVoice(const PlayingRules& rules, int64_t now,
                             Voice& voice) const {
  // Two smoothing steps in a row cover 95% in 4.74 time constants.
  voice.glide_step =
      IsSlideOn(rules)
          ? SmoothingStep(rules.slide_ms * voice.glide_factor / 4.74f * 0.001f,
                          1, sample_rate_)
          : 1;

  float pan = WidthAt(voice.pitch);
  if (voice.is_auto) {
    pan = std::clamp(voice.auto_pan * width_, -1.f, 1.f);
  } else {
    pan *= voice.copies > 1 ? voice.spread : voice.side;
  }
  const bool is_new =
      !is_pad_ && !voice.is_auto && now - voice.assigned_at < Gesture();
  if (voice.pan == kNoPan || is_new) {
    voice.pan = pan;
  } else {
    const bool changes_side = (pan < 0) != (voice.pan < 0);
    voice.pan += (changes_side ? side_step_ : pan_step_) * (pan - voice.pan);
  }
  // Equal power.
  const float angle = (voice.pan + 1) * 0.25f * static_cast<float>(M_PI);
  voice.pan_gains[0] = std::cos(angle);
  voice.pan_gains[1] = std::sin(angle);

  voice.just_cents += tuning_step_ * (voice.just_target - voice.just_cents);
  voice.just_share +=
      tuning_step_ * ((voice.is_just ? 1.f : 0.f) - voice.just_share);
}

float VoiceGroup::WidthAt(float pitch) const {
  return std::min(1.f, pan_.LimitAt(pitch) * width_);
}

bool VoiceGroup::KeepSounding(int key, float level) {
  bool is_found = false;
  for (Voice& voice : voices_) {
    if (IsHeld(voice) && voice.key == key && !voice.is_auto) {
      voice.release_in = 0;
      voice.level = level;
      is_found = true;
    }
  }
  return is_found;
}

bool VoiceGroup::MoveWaitingNote(int key, float level, const NoteStart& start,
                                 int64_t now) {
  int note = FindWaitingNote(key);
  if (note < 0) note = ReviveNote(key, start, now);
  if (note < 0) return false;

  for (Voice& voice : voices_) {
    if (!IsHeld(voice) || voice.group != note) continue;
    voice.key = key;
    voice.target = key;
    voice.release_in = 0;
    voice.is_carried = true;
    voice.start_pitch = voice.pitch;
    voice.limited_start = -1;
    voice.assigned_at = now;
    voice.level = level;
  }
  Rematch(now);
  Balance(now);
  return true;
}

int VoiceGroup::FindWaitingNote(int key) const {
  int nearest = -1;
  float nearest_distance = kFar;
  for (const Voice& voice : voices_) {
    if (!IsHeld(voice) || voice.release_in == 0) continue;
    const float distance = std::fabs(voice.pitch - key);
    if (distance < nearest_distance) {
      nearest_distance = distance;
      nearest = voice.group;
    }
  }
  return nearest;
}

int VoiceGroup::ReviveNote(int key, const NoteStart& start, int64_t now) {
  int nearest = -1;
  float nearest_distance = kFar;
  for (const Voice& voice : voices_) {
    if (!IsFading(voice) || voice.is_auto || voice.copies != start.copies ||
        now - voice.released_at >= Samples(kMemorySeconds)) {
      continue;
    }
    const float distance = std::fabs(voice.pitch - key);
    if (distance < nearest_distance) {
      nearest_distance = distance;
      nearest = voice.group;
    }
  }
  if (nearest < 0) return -1;

  // Some of its copies may have been given away.
  const auto is_part = [nearest](const Voice& voice) {
    return IsFading(voice) && voice.group == nearest;
  };
  if (std::count_if(begin(), end(), is_part) != start.copies) return -1;

  for (Voice& voice : voices_) {
    if (!is_part(voice)) continue;
    if (!voice.is_on) {
      voice.envelope = 0;
      voice.grains.Clear();
      voice.next_grain = now + 4;
    }
    voice.is_on = voice.is_held = true;
    voice.released_at = 0;
    voice.release_speed = 1;
    voice.split_at = kLongAgo;
    if (start.vowel >= 0 && start.vowel != voice.vowel) {
      PlaceInVowel(start, voice);
    }
  }
  return nearest;
}

bool VoiceGroup::SplitHeldNote(int key, float level, const NoteStart& start,
                               int64_t now) {
  // The nearest from before this gesture; best one that no other voice of the
  // gesture has started from.
  const Voice* parent = nullptr;
  for (bool may_be_split : {false, true}) {
    float nearest_distance = kFar;
    for (const Voice& voice : voices_) {
      if (!IsHeld(voice) || now - voice.assigned_at <= Gesture() ||
          (!may_be_split && now - voice.split_at <= Gesture())) {
        continue;
      }
      const float distance = std::fabs(voice.pitch - key);
      if (distance < nearest_distance) {
        nearest_distance = distance;
        parent = &voice;
      }
    }
    if (parent != nullptr) break;
  }
  if (parent == nullptr) return false;

  // The new note may take the parent's place, so what it needs is copied.
  const float from = parent->pitch;
  const int side = parent->side;
  const int parent_note = parent->group;
  for (Voice& voice : voices_) {
    if (voice.is_on && voice.group == parent_note) voice.split_at = now;
  }
  const int note = StartNote(key, from, level, start, now);
  for (Voice& voice : voices_) {
    if (voice.is_on && voice.group == note) {
      voice.is_carried = true;
      voice.side = side;
    }
  }
  Rematch(now);
  Balance(now);
  return true;
}

void VoiceGroup::Rematch(int64_t now) {
  struct CarriedNote {
    int note;
    float start_pitch;
    int key;
  };
  CarriedNote notes[kMaxVoices];
  int count = 0;
  for (const Voice& voice : voices_) {
    if (!IsHeld(voice) || !voice.is_carried || voice.release_in != 0 ||
        now - voice.assigned_at >= Gesture()) {
      continue;
    }
    const bool is_known = std::any_of(
        notes, notes + count,
        [&voice](const CarriedNote& n) { return n.note == voice.group; });
    if (!is_known) {
      notes[count++] = {voice.group, voice.start_pitch, voice.key};
    }
  }

  int keys[kMaxVoices];
  for (int i = 0; i < count; i++) keys[i] = notes[i].key;
  std::sort(keys, keys + count);
  std::sort(notes, notes + count,
            [](const CarriedNote& a, const CarriedNote& b) {
              return a.start_pitch < b.start_pitch;
            });
  for (int i = 0; i < count; i++) {
    for (Voice& voice : voices_) {
      if (voice.is_on && voice.group == notes[i].note) {
        voice.key = keys[i];
        voice.target = keys[i];
      }
    }
  }
}

void VoiceGroup::LimitSlides(const PlayingRules& rules, int64_t now) {
  if (rules.max_slide >= 5 || !IsSlideOn(rules)) return;
  for (Voice& voice : voices_) {
    if (!IsHeld(voice) || !voice.is_carried || voice.release_in != 0 ||
        now - voice.assigned_at >= Gesture()) {
      continue;
    }
    const float distance = voice.key - voice.start_pitch;
    const float longest = LongestSlide(voice, rules);
    const float start = std::fabs(distance) > longest + 0.01f
                            ? voice.key - std::copysign(longest, distance)
                            : voice.start_pitch;
    // Done again as the keys of a gesture land: only what is new moves it.
    if (std::fabs(start - voice.limited_start) <= 0.01f) continue;
    if (voice.limited_start >= 0 || start != voice.start_pitch) {
      voice.half_way = voice.pitch = start;
    }
    voice.limited_start = start;
  }
}

float VoiceGroup::SmallestGap(const float (&places)[3], int note, float target,
                              float width) const {
  float gap = std::min({std::fabs(places[0] - places[1]),
                        std::fabs(places[1] - places[2]),
                        std::fabs(places[0] - places[2])}) *
              width;
  for (const Voice& voice : voices_) {
    if (!IsHeld(voice) || voice.group == note || voice.copies != 3 ||
        voice.is_auto) {
      continue;
    }
    // Far apart in pitch, two voices may be closer in space.
    const float distance = 0.02f * std::fabs(voice.target - target);
    for (float place : places) {
      gap = std::min(
          gap, std::fabs(place * width - voice.spread * WidthAt(voice.target)) +
                   distance);
    }
  }
  return gap;
}

// For a phase u from 0 to 1 the places are u, u + 1/2 (mod 1) and 3/2 minus
// both. Each of the three runs evenly over the whole width, and their sum never
// changes. The phase goes round by golden steps; one that would put two voices
// on one spot is passed over.
void VoiceGroup::Scatter(int note) {
  float width = 0;
  float target = 60;
  for (const Voice& voice : voices_) {
    if (voice.is_on && voice.group == note) {
      width = WidthAt(voice.target);
      target = voice.target;
    }
  }

  float largest_gap = -1;
  float best[3] = {-0.6666667f, 0, 0.6666667f};
  for (int attempt = 0; attempt < 8; attempt++) {
    float& u = source_->scatter_phase;
    u += 0.61803399f;
    if (u >= 1) u -= 1;
    const float places[3] = {2 * u - 1, u < 0.5f ? 2 * u : 2 * u - 2,
                             u < 0.5f ? 1 - 4 * u : 3 - 4 * u};
    const float gap = SmallestGap(places, note, target, width);
    if (gap > largest_gap) {
      largest_gap = gap;
      std::copy(places, places + 3, best);
    }
    if (gap >= 0.25f * width) break;
  }

  for (Voice& voice : voices_) {
    if (voice.is_on && voice.group == note) {
      voice.spread = best[voice.copy];
      voice.formant_offset *= 2;
    }
  }
}

void VoiceGroup::ApplyTuning(JustTuner::Decision decision, int64_t now) {
  if (decision == JustTuner::Decision::kKeep) return;
  const bool is_just = decision == JustTuner::Decision::kTune;
  const Triad& triad = tuner_.triad();
  for (Voice& voice : voices_) {
    if (!IsHeldByKey(voice)) continue;
    voice.is_just = is_just;
    voice.just_target =
        is_just
            ? CentsFromEqual(PitchClass(voice.key - triad.root), triad.third)
            : 0;
    if (voice.assigned_at == now && !voice.is_carried) {
      voice.just_cents = voice.just_target;
      voice.just_share = is_just;
    }
  }
}

HeldKeys VoiceGroup::FindHeldKeys() const {
  HeldKeys keys;
  for (const Voice& voice : voices_) {
    if (IsHeldByKey(voice)) keys.Add(voice.key);
  }
  return keys;
}

// Held and sliding notes keep their side. Only if the sum is still more than
// the widest note once the hand has settled are some of them flipped.
void VoiceGroup::ChooseSides(bool has_settled, int64_t now) {
  SidedNote notes[kMaxVoices];
  int count = 0;
  for (const Voice& voice : voices_) {
    if (IsHeld(voice) && voice.copies == 1 && !voice.is_auto) {
      notes[count++] = {
          voice.group, WidthAt(voice.target), voice.side,
          !voice.is_carried && now - voice.assigned_at < Gesture()};
    }
  }
  const double sum = SideNewNotes(notes, count);
  if (has_settled) FlipSides(sum, notes, count);
  for (int i = 0; i < count; i++) {
    for (Voice& voice : voices_) {
      if (voice.is_on && voice.group == notes[i].note) {
        voice.side = notes[i].side;
      }
    }
  }
}

}  // namespace multivoicer
