// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/voice.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/grain_player.h"
#include "engine/period_tracker.h"
#include "engine/random.h"
#include "engine/vowel.h"

namespace multivoicer {
namespace {

constexpr float kDriftSeconds = 0.35f;
constexpr float kSilence = 1e-4f;

// Returns the gain that keeps the loudness when periods `length` long are put
// `spacing` apart, up to 8 dB.
float SpacingGain(float spacing, float length) {
  return std::sqrt(std::min(spacing / length, 2.5f));
}

// Sets when the next grain is due. A voice that has fallen behind starts anew.
void Advance(float spacing, int64_t now, Voice& voice) {
  voice.next_grain += spacing;
  if (voice.next_grain < now - spacing * 4) voice.next_grain = now;
}

}  // namespace

Voice MakeVoice(int key, int copy, int copies, float from, int64_t now,
                float sample_rate, Random& random) {
  Voice voice = Voice();
  voice.is_on = voice.is_held = true;
  voice.key = key;
  voice.target = key;
  voice.half_way = voice.pitch = voice.start_pitch = from;
  voice.copy = copy;
  voice.copies = copies;
  voice.side = 1;
  // Copies of a note would be the same instant of the same voice, and fuse into
  // one at the centre. So the second and third sing 9 to 24 ms late, as people
  // do.
  voice.delay_seconds =
      copy == 0 ? 0 : (copy == 1 ? 0.012f : 0.021f) + 0.003f * random.Next();
  voice.spread = copies > 1 ? 2.0f * copy / (copies - 1) - 1 : 0;
  voice.limited_start = -1;
  voice.formant_offset = 0.012f * random.Next();
  voice.vowel_home = 0.5f + 0.35f * random.Next();
  voice.direction = random.Next() > 0 ? 1 : -1;
  // Up to half a period: glottal pulses of a chord should not all land
  // together.
  voice.next_grain = now + 4 +
                     (0.25f + 0.25f * random.Next()) * sample_rate /
                         (440 * std::exp2((key - 69) / 12.f));
  voice.glide_factor = 1 + 0.12f * random.Next();
  voice.level = 1;
  voice.release_speed = 1;
  voice.assigned_at = now;
  voice.pan = kNoPan;
  voice.vowel = -1;
  return voice;
}

void AddSungGrain(const GrainTone& tone, const PeriodTracker& periods,
                  bool is_lead, int64_t now, float sample_rate, Voice& voice) {
  int64_t newest = periods.count() - 1;
  if (voice.delay_seconds > 0) {
    const int64_t until =
        now - static_cast<int64_t>(voice.delay_seconds * sample_rate);
    const int64_t oldest =
        std::max<int64_t>(periods.count() - PeriodTracker::kPeriods / 2, 0);
    while (newest > oldest && periods.period(newest).sample > until) newest--;
  }

  const PeriodTracker::Period& period = periods.period(newest);
  const float length = period.length;
  const float spacing =
      period.voiced ? sample_rate / std::exp2(tone.log2_hz) : length;
  const float gain =
      period.voiced ? SpacingGain(spacing, length) : (is_lead ? 1.f : 0.f);
  voice.grains.Add({voice.next_grain + length, length, gain, tone.speed,
                    period.place, nullptr});
  Advance(spacing, now, voice);
}

void AddCaughtGrain(const GrainTone& tone, const Vowel& vowel, float motion,
                    int64_t now, float sample_rate, Random& random,
                    Voice& voice) {
  const float spacing = sample_rate / std::exp2(tone.log2_hz);
  const int last = vowel.num_periods - 1;

  const float low = (1 - motion) * voice.vowel_home * last;
  const float high = low + motion * last;
  float& position = voice.vowel_position;
  if (high - low > 1) {
    if (random.Next() > 0.985f) voice.direction = -voice.direction;
    if (position <= low) voice.direction = 1;
    if (position >= high) voice.direction = -1;
    position += voice.direction * (0.25f + 0.5f * motion) *
                std::min(1.f, spacing / vowel.length[voice.period]);
  } else {
    position += std::clamp(low - position, -0.5f, 0.5f);
  }
  position = std::clamp(position, 0.f, static_cast<float>(last));
  voice.period = std::clamp(static_cast<int>(std::lround(position)), 0, last);

  const float length = vowel.length[voice.period];
  voice.grains.Add(
      {voice.next_grain + length, length,
       SpacingGain(spacing, length) * 0.95f * vowel.gain[voice.period],
       tone.speed, vowel.place[voice.period], &vowel});
  Advance(spacing, now, voice);
}

void UpdateDrift(float sample_rate, Random& random, Voice& voice) {
  voice.drift += -voice.drift * (kDriftInterval / sample_rate) / kDriftSeconds +
                 0.12f * random.Next();
}

void UpdateEnvelope(float attack, float release, Voice& voice) {
  voice.envelope +=
      (voice.is_held ? attack : std::min(1.f, release * voice.release_speed)) *
      ((voice.is_held ? 1.f : 0.f) - voice.envelope);
  if (!voice.is_held && voice.envelope < kSilence) voice.is_on = false;
}

}  // namespace multivoicer
