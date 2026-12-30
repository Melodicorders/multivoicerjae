// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

// Scales as 12-bit masks: bit k stands for the note k semitones above the
// tonic. Notes are MIDI numbers; pitch class 0 is C.
#ifndef MULTIVOICER_MUSIC_SCALE_H_
#define MULTIVOICER_MUSIC_SCALE_H_

#include <bitset>

namespace multivoicer {

struct Scale {
  const char* name;
  int mask;
  // How many sharps (negative: flats) its signature has when the tonic is C.
  int signature;
  // Where its notes begin on the line of fifths, seen from the tonic.
  int lowest_fifth;
};

inline constexpr int kNumScales = 14;
inline constexpr int kCustomScale = 13;  // the mask is the user's own

inline constexpr Scale kScales[kNumScales] = {
    {"Chromatic", 0xFFF, 0, -5},        {"Major", 0xAB5, 0, -5},
    {"Minor", 0x5AD, -3, -5},           {"Harmonic minor", 0x9AD, -3, -5},
    {"Melodic minor", 0xAAD, -3, -5},   {"Dorian", 0x6AD, -2, -5},
    {"Phrygian", 0x5AB, -4, -5},        {"Lydian", 0xAD5, 1, -5},
    {"Mixolydian", 0x6B5, -1, -5},      {"Locrian", 0x56B, -5, -6},
    {"Major pentatonic", 0x295, 0, -5}, {"Minor pentatonic", 0x4A9, -3, -5},
    {"Blues", 0x4E9, -3, -6},           {"Custom", 0, 0, -5}};

// Returns 0 to 11, also for negative notes.
inline int PitchClass(int note) { return (note % 12 + 12) % 12; }

// Turns a mask from the tonic to count from C. `key` is the tonic's pitch
// class.
inline int ScaleMaskInKey(int mask, int key) {
  return ((mask << key) | (mask >> (12 - key))) & 0xFFF;
}

// Returns whether a note is in a mask that counts from C.
inline bool IsInScale(int mask, int note) {
  return mask >> PitchClass(note) & 1;
}

// Returns how many notes a mask holds.
inline int NumNotes(int mask) {
  return static_cast<int>(std::bitset<12>(mask).count());
}

}  // namespace multivoicer

#endif  // MULTIVOICER_MUSIC_SCALE_H_
