// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/pitch_corrector.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/period_tracker.h"
#include "engine/pitch_detector.h"
#include "engine/smoothing.h"
#include "music/just_intonation.h"
#include "music/nearest_note.h"

namespace multivoicer {
namespace {

// Closer than this to the slow line, the pitch belongs to its vibrato.
constexpr float kVibratoSemitones = 0.75f;
constexpr float kPauseSeconds = 0.05f;

}  // namespace

void PitchCorrector::Prepare(float sample_rate) {
  *this = PitchCorrector();
  sample_rate_ = sample_rate;
  line_.Prepare(sample_rate);
}

void PitchCorrector::Update(const CorrectionSettings& settings,
                            const Triad& triad, float reference,
                            const PitchDetector& detector,
                            const PeriodTracker& periods, int64_t now) {
  was_silent_ = !is_singing_;
  const float sung = 69 + 12 * (std::log2(sample_rate_ / detector.period()) -
                                std::log2(440.f));
  const float step = SmoothingStep(std::max(settings.speed_ms, 1.f) * 0.001f,
                                   kUpdateInterval, sample_rate_);
  if (detector.voiced()) {
    FollowVowel(settings, triad, reference, sung, step, now);
    is_singing_ = true;
  } else {
    line_correction_ += step * (0 - line_correction_);
    wobble_correction_ = 0;
    wobble_ = 0;
    if (now - periods.last_held() >
        static_cast<int64_t>(kPauseSeconds * sample_rate_)) {
      is_singing_ = false;
    }
  }
  pitch_ = sung + (settings.is_on ? correction() : 0);
}

void PitchCorrector::FollowVowel(const CorrectionSettings& settings,
                                 const Triad& triad, float reference,
                                 float sung, float step, int64_t now) {
  // Inside a vibrato the note is judged by its centre; a real step is taken at
  // once.
  const bool is_near_line =
      is_singing_ && std::fabs(sung - line_.mean()) < kVibratoSemitones;
  const float judged = (is_near_line ? line_.mean() : sung) - reference;

  const NearestNote nearest =
      FindNearestNote(judged, settings.note_mask, triad, note_, settings.hold);
  if (!is_singing_ || (nearest.note != note_ && !is_near_line)) {
    note_since_ = now;
    line_.Start(sung, now);
  } else {
    line_.Add(sung, now);
  }
  note_ = nearest.note;

  const float from_line = sung - line_.mean();
  const float wobble = Trust(note_since_, now) * from_line;
  line_correction_ +=
      step * (settings.amount * (nearest.pitch + reference - (sung - wobble)) -
              line_correction_);
  wobble_correction_ = (settings.vibrato - 1) * wobble;

  const int scale_note = FindNearestNote(judged, settings.scale_mask, Triad(),
                                         scale_note_, settings.hold)
                             .note;
  if (scale_note != scale_note_) scale_note_since_ = now;
  scale_note_ = scale_note;
  wobble_ = Trust(std::max(note_since_, scale_note_since_), now) * from_line;
}

float PitchCorrector::Trust(int64_t since, int64_t now) const {
  return std::clamp(((now - since) / sample_rate_ - 0.12f) / 0.2f, 0.f, 1.f);
}

}  // namespace multivoicer
