// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_PLUGIN_PARAMETERS_H_
#define MULTIVOICER_PLUGIN_PARAMETERS_H_

#include <cstdint>
#include <vector>

namespace multivoicer {

inline constexpr int kNumAutoVoices = 6;

// The order is part of the saved format, since hosts store automation by
// number: only ever add at the end. Retired parameters keep their place.
enum ParameterId {
  // The keyboard and the voices it plays, which are called the chord.
  kSustain,
  kSlide,
  kRetiredTone,
  kWidth,
  kChordLevel,
  kSingerLevel,
  kCopies,
  kRetiredDetune,
  kAttack,
  kRelease,
  kVibrato,
  kRetiredFrozen,
  kDrift,
  kFormant,
  kTuneOn,
  kTuneSpeed,
  kKey,
  kScale,

  kPadLevel,
  kRetiredPadTone,
  kPadWidth,
  kPadMotion,
  kPadFormant,
  kRetiredPadDetune,
  kPadAttack,
  kPadRelease,
  kPadLength,
  kPadNotes,
  kCatchAgain,
  kPanStart,
  kControlKeys,
  kTranspose,
  kJustTriads,
  kSlideLimit,
  kPanMode,
  kPanFloor,
  kPanSlope,
  kTuneAmount,
  kTuneVibrato,
  kTuneHold,
  kTuneTarget,
  kCatchKey,

  // The effects of the microphone, ahead of everything.
  kInputEffectsOn,
  kInputGate,
  kInputHighPass,
  kInputDeEss,
  kInputThreshold,
  kInputRatio,
  kInputDrive,
  kInputLowBoostHz,
  kInputLowBoost,
  kInputHighBoostHz,
  kInputHighBoost,
  kInputLowPass,
  kRetiredSingerEffects,

  kPadEffectsOn,
  kPadHighPass,
  kPadDrive,
  kPadLowBoostHz,
  kPadLowBoost,
  kPadHighBoostHz,
  kPadHighBoost,
  kPadLowPass,

  // The automatic voices, see AutoVoiceParameter().
  kAutoVoices,
  kAutoOn = kAutoVoices + 4 * kNumAutoVoices,
  kAutoLevel,
  kAutoFormant,

  kChordEffectsOn,
  kChordHighPass,
  kChordDrive,
  kChordLowBoostHz,
  kChordLowBoost,
  kChordHighBoostHz,
  kChordHighBoost,
  kChordLowPass,
  kChordDriveModel,

  kAutoEffectsOn,
  kAutoHighPass,
  kAutoDrive,
  kAutoLowBoostHz,
  kAutoLowBoost,
  kAutoHighBoostHz,
  kAutoHighBoost,
  kAutoLowPass,
  kAutoDriveModel,

  kInputDriveModel,
  kPadDriveModel,
  kScaleMask,
  kWheelOrder,

  // One for each automatic voice.
  kAutoVoiceActive,
  kAutoVoiceDelay = kAutoVoiceActive + kNumAutoVoices,

  kAutoPanRange = kAutoVoiceDelay + kNumAutoVoices,
  kAutoDelayRange,
  kAutoQuantize,
  kReferenceHz,
  kAutoVoiceCopies,  // one for each automatic voice
  kChordChorus = kAutoVoiceCopies + kNumAutoVoices,
  kAutoChorus,
  kPadChorus,

  // What of each goes into the room.
  kSingerRoom,
  kChordRoom,
  kAutoRoom,
  kPadRoom,
  kRoomDecay,
  kRoomTone,
  kNumParameters
};

// The four settings that each automatic voice has at kAutoVoices.
enum AutoVoiceSetting {
  kAutoVoiceOn,
  kAutoVoiceInterval,
  kAutoVoicePan,
  kAutoVoiceLevel
};

constexpr int AutoVoiceParameter(int voice, int setting) {
  return kAutoVoices + 4 * voice + setting;
}

// A parameter as the host sees it.
struct ParameterInfo {
  const char* name;
  const char* symbol;  // part of the saved format
  const char* unit;
  float default_value;
  float lowest;
  float highest;
  uint32_t hints;  // of DPF: kParameterIs...
};

extern const ParameterInfo kParameters[kNumParameters];

// Returns the names of the values of a parameter that is a choice, from the
// lowest up. The others have none.
std::vector<const char*> ParameterChoices(int parameter);

// Returns whether the song remembers a parameter, see SongMemory. It does not
// remember the commands, which the pad track has, the keyboard's own habits,
// how the wheel is drawn, and what nothing reads any more.
bool IsRemembered(int parameter);

}  // namespace multivoicer

#endif  // MULTIVOICER_PLUGIN_PARAMETERS_H_
