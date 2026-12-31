// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plugin/parameters.h"

#include <cstdint>
#include <vector>

#include "DistrhoDetails.hpp"
#include "music/scale.h"

namespace multivoicer {

namespace {

constexpr uint32_t kHidden = DISTRHO_NAMESPACE::kParameterIsHidden;
constexpr uint32_t kStepsByHand = DISTRHO_NAMESPACE::kParameterIsInteger;
// These can be automated.
constexpr uint32_t kSmooth = DISTRHO_NAMESPACE::kParameterIsAutomatable;
constexpr uint32_t kLogarithmic =
    kSmooth | DISTRHO_NAMESPACE::kParameterIsLogarithmic;
constexpr uint32_t kSteps = kSmooth | DISTRHO_NAMESPACE::kParameterIsInteger;
constexpr uint32_t kSwitch = kSteps | DISTRHO_NAMESPACE::kParameterIsBoolean;

}  // namespace

const ParameterInfo kParameters[kNumParameters] = {
    {"Sustain", "sustain", "", 0, 0, 1, kSwitch},
    {"Slide", "slide", "ms", 250, 0, 1000, kSmooth},
    {"(retired) Tone", "tone", "%", 100, 0, 100, kSmooth | kHidden},
    {"Width", "width", "%", 70, 0, 100, kSmooth},
    {"MIDI level", "voices", "dB", 0, -40, 6, kSmooth},
    {"Your voice", "lead", "dB", 0, -40, 6, kSmooth},
    {"Voices per note", "copies", "", 1, 1, 3, kSteps},
    {"(retired) Detune", "detune", "cents", 0, 0, 50, kSmooth | kHidden},
    {"Attack", "attack", "ms", 15, 2, 1000, kLogarithmic},
    {"Release", "release", "ms", 120, 10, 5000, kLogarithmic},
    {"Follow my wobble", "follow", "%", 45, 0, 100, kSmooth},
    {"(retired)", "frozen", "", 1, 0, 1, kSteps | kHidden},
    {"Drift", "drift", "cents", 5, 0, 30, kSmooth},
    {"Formant", "formant", "st", 0, -6, 6, kSmooth},
    {"Tune my voice", "tune", "", 0, 0, 1, kSwitch},
    {"Tune speed", "tunems", "ms", 30, 1, 400, kLogarithmic},
    {"Key", "key", "", 6, 0, 11, kSteps},
    {"Scale", "scale", "", 1, 0, 13, kSteps},

    // Relative to the sound at the moment of the catch, so the defaults mean
    // "exactly as caught".
    {"Pad level", "padlevel", "dB", 0, -40, 12, kSmooth},
    {"(retired) Pad tone", "padtone", "%", 0, -100, 100, kSmooth | kHidden},
    {"Pad width", "padwidth", "%", 100, 0, 200, kSmooth},
    {"Pad motion", "padmotion", "%", 60, 0, 100, kSmooth},
    {"Pad formant", "padformant", "st", 0, -6, 6, kSmooth},
    {"(retired) Pad detune", "paddetune", "cents", 0, 0, 50, kSmooth | kHidden},
    {"Pad attack", "padin", "ms", 120, 5, 5000, kLogarithmic},
    {"Pad release", "padout", "ms", 900, 20, 15000, kLogarithmic},
    {"Pad loop", "padlen", "ms", 200, 60, 800, kSmooth},
    {"Pad notes", "padnotes", "", 0, 0, 1, kSteps},
    {"Catch again", "padagain", "", 0, 0, 1, kSwitch},
    {"Pan starts at", "panstart", "", 45, 12, 96, kSteps},
    {"Control keys", "ctrlkeys", "", 1, 0, 1, kSteps},
    {"Transpose", "transpose", "st", 0, -24, 24, kSteps},
    {"Just triads", "justtriads", "", 0, 0, 1, kSwitch},
    {"Slide limit", "slidemax", "", 5, 0, 5, kSteps},
    {"Pan shape", "panshape", "", 0, 0, 2, kSteps},
    {"Pan floor", "panmin", "%", 0, 0, 100, kSmooth},
    {"Pan slope", "panslope", "%/oct", 25, 0, 100, kSmooth},
    {"Tune amount", "tuneamount", "%", 100, 0, 100, kSmooth},
    {"Tune vibrato", "tunevib", "%", 100, 0, 150, kSmooth},
    {"Tune stickiness", "tunehold", "cents", 25, 0, 100, kSmooth},
    {"Tune to", "tuneto", "", 0, 0, 1, kSteps},
    {"Catch key", "keybase", "", 21, 0, 125, kSteps},

    {"Input effects", "fx", "", 1, 0, 1, kSwitch},
    {"Gate", "gate", "dB", -80, -80, -20, kSmooth},
    {"Input high-pass", "hp", "Hz", 20, 20, 1000, kLogarithmic},
    {"De-ess", "deess", "%", 0, 0, 100, kSmooth},
    {"Compress", "comp", "dB", 0, -50, 0, kSmooth},
    {"Ratio", "ratio", ":1", 3, 1.5f, 12, kLogarithmic},
    {"Input drive", "drive", "%", 0, 0, 100, kSmooth},
    {"Input low boost at", "lowhz", "Hz", 180, 60, 600, kLogarithmic},
    {"Input low boost", "low", "dB", 0, -12, 12, kSmooth},
    {"Input high boost at", "highhz", "Hz", 4000, 1500, 12000, kLogarithmic},
    {"Input high boost", "high", "dB", 0, -12, 12, kSmooth},
    {"Input low-pass", "lp", "Hz", 20000, 300, 20000, kLogarithmic},
    {"(retired) Effects on you", "leadfx", "", 0, 0, 1, kSwitch | kHidden},

    {"Pad effects", "padfx", "", 1, 0, 1, kSwitch},
    {"Pad high-pass", "padhp", "Hz", 20, 20, 1000, kLogarithmic},
    {"Pad drive", "paddrive", "%", 0, 0, 100, kSmooth},
    {"Pad low boost at", "padlowhz", "Hz", 180, 60, 600, kLogarithmic},
    {"Pad low boost", "padlow", "dB", 0, -12, 12, kSmooth},
    {"Pad high boost at", "padhighhz", "Hz", 4000, 1500, 12000, kLogarithmic},
    {"Pad high boost", "padhigh", "dB", 0, -12, 12, kSmooth},
    {"Pad low-pass", "padlp", "Hz", 20000, 300, 20000, kLogarithmic},

    {"Auto 1", "iv1on", "", 0, 0, 1, kSwitch},
    {"Auto 1 interval", "iv1int", "st", 4, -24, 24, kSteps},
    {"Auto 1 pan", "iv1pan", "", 0, -100, 100, kSmooth},
    {"Auto 1 level", "iv1lvl", "dB", 0, -40, 6, kSmooth},
    {"Auto 2", "iv2on", "", 0, 0, 1, kSwitch},
    {"Auto 2 interval", "iv2int", "st", 7, -24, 24, kSteps},
    {"Auto 2 pan", "iv2pan", "", 0, -100, 100, kSmooth},
    {"Auto 2 level", "iv2lvl", "dB", 0, -40, 6, kSmooth},
    {"Auto 3", "iv3on", "", 0, 0, 1, kSwitch},
    {"Auto 3 interval", "iv3int", "st", -5, -24, 24, kSteps},
    {"Auto 3 pan", "iv3pan", "", 0, -100, 100, kSmooth},
    {"Auto 3 level", "iv3lvl", "dB", 0, -40, 6, kSmooth},
    {"Auto 4", "iv4on", "", 0, 0, 1, kSwitch},
    {"Auto 4 interval", "iv4int", "st", 12, -24, 24, kSteps},
    {"Auto 4 pan", "iv4pan", "", 0, -100, 100, kSmooth},
    {"Auto 4 level", "iv4lvl", "dB", 0, -40, 6, kSmooth},
    {"Auto 5", "iv5on", "", 0, 0, 1, kSwitch},
    {"Auto 5 interval", "iv5int", "st", -12, -24, 24, kSteps},
    {"Auto 5 pan", "iv5pan", "", 0, -100, 100, kSmooth},
    {"Auto 5 level", "iv5lvl", "dB", 0, -40, 6, kSmooth},
    {"Auto 6", "iv6on", "", 0, 0, 1, kSwitch},
    {"Auto 6 interval", "iv6int", "st", -8, -24, 24, kSteps},
    {"Auto 6 pan", "iv6pan", "", 0, -100, 100, kSmooth},
    {"Auto 6 level", "iv6lvl", "dB", 0, -40, 6, kSmooth},

    {"Auto", "harmon", "", 1, 0, 1, kSwitch},
    {"Auto level", "harmlvl", "dB", 0, -40, 6, kSmooth},
    {"Auto formant", "harmformant", "st", 0, -6, 6, kSmooth},

    {"MIDI effects", "chordfx", "", 1, 0, 1, kSwitch},
    {"MIDI high-pass", "chordhp", "Hz", 20, 20, 1000, kLogarithmic},
    {"MIDI drive", "chorddrive", "%", 0, 0, 100, kSmooth},
    {"MIDI low boost at", "chordlowhz", "Hz", 180, 60, 600, kLogarithmic},
    {"MIDI low boost", "chordlow", "dB", 0, -12, 12, kSmooth},
    {"MIDI high boost at", "chordhighhz", "Hz", 4000, 1500, 12000,
     kLogarithmic},
    {"MIDI high boost", "chordhigh", "dB", 0, -12, 12, kSmooth},
    {"MIDI low-pass", "chordlp", "Hz", 20000, 300, 20000, kLogarithmic},
    {"MIDI drive model", "chordmodel", "", 0, 0, 2, kSteps},

    {"Auto effects", "harmfx", "", 1, 0, 1, kSwitch},
    {"Auto high-pass", "harmhp", "Hz", 20, 20, 1000, kLogarithmic},
    {"Auto drive", "harmdrive", "%", 0, 0, 100, kSmooth},
    {"Auto low boost at", "harmlowhz", "Hz", 180, 60, 600, kLogarithmic},
    {"Auto low boost", "harmlow", "dB", 0, -12, 12, kSmooth},
    {"Auto high boost at", "harmhighhz", "Hz", 4000, 1500, 12000, kLogarithmic},
    {"Auto high boost", "harmhigh", "dB", 0, -12, 12, kSmooth},
    {"Auto low-pass", "harmlp", "Hz", 20000, 300, 20000, kLogarithmic},
    {"Auto drive model", "harmmodel", "", 0, 0, 2, kSteps},

    {"Input drive model", "model", "", 0, 0, 2, kSteps},
    {"Pad drive model", "padmodel", "", 0, 0, 2, kSteps},
    {"Custom scale", "scalemask", "", 0xAB5, 1, 4095, kStepsByHand},
    {"Wheel order", "wheel", "", 0, 0, 1, kStepsByHand},

    {"Auto 1 active", "iv1act", "", 1, 0, 1, kSwitch},
    {"Auto 2 active", "iv2act", "", 1, 0, 1, kSwitch},
    {"Auto 3 active", "iv3act", "", 1, 0, 1, kSwitch},
    {"Auto 4 active", "iv4act", "", 1, 0, 1, kSwitch},
    {"Auto 5 active", "iv5act", "", 1, 0, 1, kSwitch},
    {"Auto 6 active", "iv6act", "", 1, 0, 1, kSwitch},

    {"Auto 1 delay", "iv1delay", "ms", 0, 0, 400, kSmooth},
    {"Auto 2 delay", "iv2delay", "ms", 0, 0, 400, kSmooth},
    {"Auto 3 delay", "iv3delay", "ms", 0, 0, 400, kSmooth},
    {"Auto 4 delay", "iv4delay", "ms", 0, 0, 400, kSmooth},
    {"Auto 5 delay", "iv5delay", "ms", 0, 0, 400, kSmooth},
    {"Auto 6 delay", "iv6delay", "ms", 0, 0, 400, kSmooth},

    {"Auto spread", "ivspread", "%", 100, 0, 100, kSmooth},
    {"Auto delay range", "ivlate", "%", 100, 0, 100, kSmooth},
    {"Auto quantize", "quantize", "", 0, 0, 1, kSwitch},
    {"Reference pitch", "refhz", "Hz", 440, 400, 480, kSmooth},

    {"Auto 1 copies", "iv1copies", "", 1, 1, 3, kSteps},
    {"Auto 2 copies", "iv2copies", "", 1, 1, 3, kSteps},
    {"Auto 3 copies", "iv3copies", "", 1, 1, 3, kSteps},
    {"Auto 4 copies", "iv4copies", "", 1, 1, 3, kSteps},
    {"Auto 5 copies", "iv5copies", "", 1, 1, 3, kSteps},
    {"Auto 6 copies", "iv6copies", "", 1, 1, 3, kSteps},

    {"MIDI chorus", "chordchorus", "%", 0, 0, 100, kSmooth},
    {"Auto chorus", "harmchorus", "%", 0, 0, 100, kSmooth},
    {"Pad chorus", "padchorus", "%", 0, 0, 100, kSmooth},

    {"Room, you", "roomyou", "%", 0, 0, 100, kSmooth},
    {"Room, MIDI", "roommidi", "%", 0, 0, 100, kSmooth},
    {"Room, Auto", "roomauto", "%", 0, 0, 100, kSmooth},
    {"Room, Pad", "roompad", "%", 0, 0, 100, kSmooth},
    {"Room decay", "roomdecay", "s", 2, 0.3f, 6, kLogarithmic},
    {"Room tone", "roomtone", "%", 50, 0, 100, kSmooth},
};

std::vector<const char*> ParameterChoices(int parameter) {
  switch (parameter) {
    case kRetiredFrozen:
      return {"-", "- "};
    case kPadNotes:
      return {"Held chord", "Follow keys"};
    case kControlKeys:
      return {"Off", "On"};
    case kKey:
      return {"C",     "C#/Db", "D",     "D#/Eb", "E",     "F",
              "F#/Gb", "G",     "G#/Ab", "A",     "A#/Bb", "B"};
    case kScale: {
      std::vector<const char*> names;
      for (const Scale& scale : kScales) names.push_back(scale.name);
      return names;
    }
    case kInputDriveModel:
    case kPadDriveModel:
    case kChordDriveModel:
    case kAutoDriveModel:
      return {"Tape", "Tube", "Clip"};
    case kWheelOrder:
      return {"Fifths", "Semitones"};
    case kSlideLimit:
      return {"1", "2", "Scale step", "5", "12", "No limit"};
    case kPanMode:
      return {"Standard", "Custom", "Choir"};
    case kTuneTarget:
      return {"Scale", "Held keys"};
    default:
      return {};
  }
}

bool IsRemembered(int parameter) {
  switch (parameter) {
    case kSustain:
    case kCatchAgain:
    case kTranspose:
    case kControlKeys:
    case kCatchKey:
    case kWheelOrder:
    case kRetiredDetune:
    case kRetiredFrozen:
    case kRetiredPadTone:
    case kRetiredPadDetune:
    case kRetiredSingerEffects:
      return false;
    default:
      return true;
  }
}

}  // namespace multivoicer
