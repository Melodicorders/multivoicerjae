// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tests/compare/scenes.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <string>
#include <vector>

#include "tests/compare/player.h"

namespace {

void Down(Player& p, std::initializer_list<int> keys) {
  for (int key : keys) p.NoteOn(key);
}
void Up(Player& p, std::initializer_list<int> keys) {
  for (int key : keys) p.NoteOff(key);
}

void Chord(Player& p) {
  p.Sing(57, 0.5);
  Down(p, {60, 64, 67});
  p.Sing(57, 2);
  Up(p, {60, 64, 67});
  Down(p, {57, 60, 64});
  p.Sing(59, 2);
  Up(p, {57, 60, 64});
  p.Sing(59, 0.5);
  p.Silence(0.5);
  p.Save();
}

void Full(Player& p) {
  p.SetByHost("tune", 1);
  p.SetByHost("justtriads", 1);
  p.SetByHost("iv1on", 1);
  p.SetByHost("iv2on", 1);
  p.SetByHost("iv2delay", 120);
  p.SetByHost("iv2copies", 2);
  p.SetByHost("comp", -24);
  p.SetByHost("drive", 20);
  p.SetByHost("low", 3);
  p.SetByHost("chorddrive", 30);
  p.SetByHost("chordlp", 8000);
  p.SetByHost("chordchorus", 50);
  for (const char* send : {"roomyou", "roommidi", "roomauto", "roompad"}) {
    p.SetByHost(send, 30);
  }
  p.Play(0, true);
  Down(p, {60, 64, 67});
  p.Sing(57, 2);
  p.Click(1);
  p.Sing(57, 1.5);
  Up(p, {60, 64, 67});
  Down(p, {53, 57, 60});
  p.TurnInWindow("width", 90);
  p.Sing(62, 2);
  p.Click(2);
  p.Sing(60, 1);
  Up(p, {53, 57, 60});
  p.Silence(1.5);
  p.Stop();
  p.Silence(0.2);
  p.Save();
}

void Release(Player& p) {
  p.Control(123, 0);  // all notes off
  p.Silence(0.1);
}

void Presets(Player& p) {
  for (int program = 0; program < 8; ++program) {
    p.LoadProgram(program);
    Down(p, {60, 64, 67});
    p.Sing(57, 0.7);
    p.Click(1);
    p.Sing(58, 0.5);
    Up(p, {60, 64, 67});
    Down(p, {62, 65, 69});
    p.Sing(58, 0.6);
    p.Click(2);
    Up(p, {62, 65, 69});
    p.Silence(0.2);
  }
  p.Save();
}

void Slides(Player& p) {
  p.SetByHost("scale", 1);
  p.SetByHost("key", 0);
  for (int limit = 0; limit < 6; ++limit) {
    p.SetByHost("slidemax", limit);
    p.SetByHost("slide", 300);
    Down(p, {48, 55, 64});
    p.Sing(57, 0.4);
    Up(p, {48, 55, 64});  // overlapping change: voices are adopted
    Down(p, {53, 60, 69});
    p.Sing(57, 0.4);
    Up(p, {53, 60, 69});
    p.Sing(57, 0.02);
    Down(p, {50, 62, 65});  // within the 50 ms a released voice waits
    p.Sing(57, 0.3);
    p.NoteOn(62);  // the same key twice needs two releases
    p.NoteOn(74);  // starts from a voice still held
    p.Sing(57, 0.1);
    p.NoteOff(74);  // lifted soon after it was born
    p.NoteOff(62);
    p.Sing(57, 0.2);
    p.NoteOff(62);
    Up(p, {50, 65});
    p.Sing(57, 0.3);
  }
  p.SetByHost("slide", 0);  // re-attack
  Down(p, {60, 64});
  p.Sing(57, 0.3);
  Down(p, {60, 67});
  p.Sing(57, 0.3);
  Release(p);
  p.Sing(57, 0.5);
}

void Panning(Player& p) {
  for (int shape = 0; shape < 3; ++shape) {
    p.SetByHost("panshape", shape);
    p.SetByHost("width", 40 + 30 * shape);
    p.SetByHost("panstart", 30 + 10 * shape);
    p.SetByHost("panmin", 20 * shape);
    p.SetByHost("panslope", 25 + 30 * shape);
    for (int copies = 1; copies <= 3; ++copies) {
      p.SetByHost("copies", copies);
      Down(p, {36, 55, 64});
      p.Sing(57, 0.25);
      Down(p, {71, 86, 98});
      p.Sing(57, 0.25);
      Up(p, {36, 64, 86});
      p.Sing(57, 0.25);
      Release(p);
    }
  }
  p.SetByHost("copies", 3);
  for (int key = 36; key < 58; ++key) p.NoteOn(key);  // more than 48 voices
  p.Sing(57, 0.5);
  p.SetByHost("iv1on", 1);
  p.Sing(57, 0.3);
  Release(p);
}

void Tuning(Player& p) {
  p.SetByHost("tune", 1);
  p.SetByHost("iv1on", 1);
  for (int scale = 0; scale < 14; ++scale) {
    p.SetByHost("scale", scale);
    p.SetByHost("key", (scale * 5) % 12);
    p.Sing(57.4f + scale % 5, 0.3);
    p.Sing(60.7f, 0.25);
  }
  p.SetByHost("scalemask", 1);  // only the tonic
  p.Sing(61.3f, 0.4);
  p.SetByHost("scale", 1);
  p.SetByHost("key", 0);
  for (float note : {39.2f, 45.6f, 51.0f, 69.4f, 76.6f, 80.8f})
    p.Sing(note, 0.3);
  p.SetByHost("tuneto", 1);
  Down(p, {61, 66});
  p.Sing(63.4f, 0.6);
  Release(p);
  p.SetByHost("tuneto", 0);
  p.SetByHost("justtriads", 1);
  Down(p, {48, 64, 67});  // major, root position
  p.Sing(64.2f, 0.6);
  Down(p, {70});  // no longer a triad
  p.Sing(64.2f, 0.3);
  Release(p);
  Down(p, {57, 60, 64});  // minor
  p.Sing(60.3f, 0.6);
  p.NoteOff(64);
  p.Sing(60.3f, 0.3);
  Release(p);
  Down(p, {64, 67, 72});  // first inversion: left equal tempered
  p.Sing(67.2f, 0.4);
  Release(p);
  for (float ref : {400.0f, 480.0f, 440.0f}) {
    p.SetByHost("refhz", ref);
    Down(p, {60, 64, 67});
    p.Sing(62.3f, 0.4);
    Release(p);
  }
  for (float value : {0.0f, 1.0f}) {
    p.SetByHost("tuneamount", 30 + 70 * value);
    p.SetByHost("tunevib", 150 * value);
    p.SetByHost("tunehold", 100 * value);
    p.SetByHost("tunems", 1 + 300 * value);
    p.Sing(62.45f, 0.4);
    p.Sing(62.55f, 0.4);
  }
}

void AutoVoices(Player& p) {
  const char* on[6] = {"iv1on", "iv2on", "iv3on", "iv4on", "iv5on", "iv6on"};
  const char* lamp[6] = {"iv1act", "iv2act", "iv3act",
                         "iv4act", "iv5act", "iv6act"};
  const char* copies[6] = {"iv1copies", "iv2copies", "iv3copies",
                           "iv4copies", "iv5copies", "iv6copies"};
  const char* delay[6] = {"iv1delay", "iv2delay", "iv3delay",
                          "iv4delay", "iv5delay", "iv6delay"};
  p.SetByHost("scale", 1);
  p.SetByHost("key", 0);
  for (int i = 0; i < 6; ++i) {
    p.SetByHost(on[i], 1);
    p.SetByHost(copies[i], 1 + i % 3);
    p.SetByHost(delay[i], 60 * i);
    p.Sing(57, 0.3);
    p.Sing(60, 0.2);
  }
  for (int i = 0; i < 6; ++i) {
    p.SetByHost(lamp[i], 0);
    p.Sing(62, 0.15);
    p.SetByHost(lamp[i], 1);
    p.SetByHost(copies[i], 1 + (i + 1) % 3);
    p.SetByHost(delay[i], 400 - 60 * i);
    p.Sing(64, 0.15);
  }
  p.SetByHost("ivspread", 40);
  p.SetByHost("ivlate", 30);
  p.Sing(65, 0.5);
  p.SetByHost("tune", 1);
  p.SetByHost("quantize", 1);
  p.Sing(57.3f, 0.6);
  p.Sing(64.4f, 0.6);
  p.SetByHost("justtriads", 1);
  Down(p, {48, 52, 55});
  p.Sing(60.2f, 0.6);
  Release(p);
  p.SetByHost("scale", 0);  // semitones
  p.SetByHost("iv1int", 6);
  p.SetByHost("iv2int", -24);
  p.Sing(62, 0.5);
  p.SetByHost("scale", 12);  // a scale without seven notes
  p.Sing(63, 0.5);
  p.SetByHost("harmformant", 4);
  p.SetByHost("harmlvl", -12);
  p.Sing(63, 0.3);
  p.SetByHost("harmon", 0);
  p.Sing(63, 0.3);
  p.SetByHost("harmon", 1);
  p.Sing(63, 0.3);
  p.Silence(0.6);
  p.Sing(59, 0.4);
}

void Pad(Player& p) {
  p.SetByHost("iv1on", 1);
  // on a vowel
  Down(p, {60, 64, 67});
  p.Sing(57, 0.4);
  p.Click(1);
  p.Sing(57, 0.5);
  Up(p, {60, 64, 67});
  Down(p, {62, 65, 69});
  p.Sing(62, 0.6);
  p.Click(4);  // catch again
  p.Sing(62, 0.5);
  p.SetByHost("padnotes", 1);  // follow the keys
  p.NoteOn(72);
  p.Sing(62, 0.3);
  p.NoteOff(72);
  p.Sing(62, 0.2);
  p.SetByHost("padnotes", 0);
  p.SetByHost("copies", 3);
  p.SetByHost("panshape", 2);
  p.Sing(62, 0.3);
  p.Click(2);
  Release(p);
  p.SetByHost("copies", 1);
  p.SetByHost("panshape", 0);
  // before a vowel
  p.Silence(0.5);
  Down(p, {60, 67});
  p.SetByHost("sustain", 1);
  p.Silence(0.3);
  p.Sing(59, 0.7);
  p.SetByHost("sustain", 0);
  p.Silence(0.2);
  // just after one
  p.Sing(55, 0.5);
  p.Silence(0.1);
  p.Control(64, 127);
  p.Silence(0.4);
  p.Control(64, 0);
  Release(p);
  // before a chord
  p.Sing(57, 0.4);
  p.Control(66, 127);
  p.Sing(57, 0.3);
  Down(p, {64, 71});
  p.Sing(57, 0.5);
  p.Control(66, 0);
  Release(p);
  // every pad control while ringing
  Down(p, {60, 64});
  p.Sing(57, 0.4);
  p.Click(1);
  p.Sing(57, 0.3);
  for (const char* symbol : {"padlevel", "padwidth", "padmotion", "padformant",
                             "padin", "padout", "padlen"}) {
    p.SetByHost(symbol, p.Maximum(symbol));
    p.Sing(57, 0.15);
    p.SetByHost(symbol, p.Minimum(symbol));
    p.Sing(57, 0.15);
    p.SetByHost(symbol, p.Default(symbol));
  }
  p.SetByHost("padagain", 1);
  p.Sing(62, 0.4);
  p.SetByHost("padagain", 0);
  p.SetByHost("justtriads", 1);
  Down(p, {48, 52, 55});
  p.Click(4);
  p.Sing(62, 0.6);
  p.Click(2);
  p.Silence(1.0);
  p.Save();
}

void EffectMoves(Player& p) {
  p.SetByHost("iv1on", 1);
  p.SetByHost("iv2on", 1);
  Down(p, {60, 64, 67});
  p.Sing(57, 0.4);
  p.Click(1);
  p.Sing(57, 0.3);
  const char* symbols[] = {
      "gate",       "comp",        "ratio",      "deess",    "drive",
      "model",      "hp",          "lp",         "lowhz",    "low",
      "highhz",     "high",        "fx",         "chordhp",  "chorddrive",
      "chordmodel", "chordlp",     "chordlowhz", "chordlow", "chordhighhz",
      "chordhigh",  "chordchorus", "chordfx",    "harmhp",   "harmdrive",
      "harmmodel",  "harmlp",      "harmlowhz",  "harmlow",  "harmhighhz",
      "harmhigh",   "harmchorus",  "harmfx",     "padhp",    "paddrive",
      "padmodel",   "padlp",       "padlowhz",   "padlow",   "padhighhz",
      "padhigh",    "padchorus",   "padfx"};
  for (const char* symbol : symbols) {
    const float low = p.Minimum(symbol), high = p.Maximum(symbol);
    p.SetByHost(symbol, high);
    p.Sing(57, 0.1);
    p.SetByHost(symbol, std::round((low + high) / 2));
    p.Sing(57, 0.08);
    p.SetByHost(symbol, low);
    p.Sing(57, 0.08);
    // drive, comp and boosts stay on, so that later moves act on them
    p.SetByHost(symbol, std::round(low + 0.75f * (high - low)));
  }
  p.Silence(0.3);
}

void Room(Player& p) {
  p.SetByHost("iv1on", 1);
  p.SetByHost("roomdecay", 0.3f);
  Down(p, {60, 64});
  for (const char* send : {"roomyou", "roommidi", "roomauto", "roompad"}) {
    p.SetByHost(send, 100);
    p.Sing(57, 0.3);
  }
  p.Click(1);
  p.Sing(57, 0.4);
  for (float decay : {6.0f, 1.0f, 0.3f}) {
    p.SetByHost("roomdecay", decay);
    p.SetByHost("roomtone", decay * 16);
    p.Sing(59, 0.4);
  }
  p.Click(2);
  Release(p);
  p.Silence(3.0);  // until the room has fallen silent
  p.Sing(57, 0.3);
  for (const char* send : {"roomyou", "roommidi", "roomauto", "roompad"}) {
    p.SetByHost(send, 0);
  }
  p.Sing(57, 0.3);
  p.Silence(2.0);
}

void Controls(Player& p) {
  p.SetByHost("iv1on", 1);
  Down(p, {60, 64});
  p.Sing(57, 0.4);
  p.NoteOn(21);  // catch
  p.Sing(57, 0.4);
  p.NoteOff(21);
  p.NoteOn(22);  // let go
  p.Sing(57, 0.2);
  p.NoteOff(22);
  Up(p, {60, 64});
  p.NoteOn(23);  // held with a key: transpose
  p.NoteOn(63);
  p.NoteOff(63);
  p.NoteOff(23);
  Down(p, {60, 64});
  p.Sing(57, 0.4);
  p.NoteOn(67);  // a key and the transpose key almost at once
  p.Sing(57, 0.01);
  p.NoteOn(23);
  p.Sing(57, 0.3);
  p.NoteOff(23);
  Up(p, {60, 64, 67});
  p.SetByHost("transpose", 5);
  Down(p, {60});
  p.Sing(57, 0.3);
  p.TurnInWindow("transpose", -7);
  p.Click(3);
  p.Sing(57, 0.3);
  p.NoteOff(60);
  p.Click(6);  // learn the catch key
  p.NoteOn(36);
  p.Sing(57, 0.1);
  p.NoteOff(36);
  p.Click(6);
  p.Click(7);
  Down(p, {60});
  p.NoteOn(36);
  p.Sing(57, 0.3);
  p.NoteOff(36);
  p.NoteOn(37);
  p.NoteOff(37);
  p.SetByHost("ctrlkeys", 0);
  p.NoteOn(36);
  p.Sing(57, 0.3);
  p.NoteOff(36);
  p.SetByHost("ctrlkeys", 1);
  p.Control(64, 127);
  p.Sing(57, 0.3);
  p.Control(64, 0);
  p.Sing(57, 0.2);
  p.Click(1);
  p.Sing(57, 0.3);
  p.Control(64, 127);  // the pedal does not own a pad it did not catch
  p.Control(64, 0);
  p.Sing(57, 0.2);
  for (float bend : {0.5f, -1.0f, 1.0f, 0.0f}) {
    p.Bend(bend);
    p.Sing(57, 0.2);
  }
  for (int wheel : {30, 127, 0}) {
    p.Control(1, wheel);
    p.Sing(57, 0.2);
  }
  p.Control(120, 0);
  p.Sing(57, 0.2);
  Down(p, {60});
  p.NoteOn(60, 0.0f);  // velocity 0 is a release
  p.Sing(57, 0.3);
  p.Save();
}

void Song(Player& p) {
  p.SetByHost("iv1on", 1);
  p.Play(0, true);
  Down(p, {60, 64, 67});
  p.Sing(57, 0.5);
  p.TurnInWindow("width", 20);
  p.Sing(57, 0.3);
  p.TurnInWindow("width", 90);
  p.Sing(57, 0.3);
  p.Click(1);
  p.Sing(57, 0.5);
  p.SetByHost("chordlp", 3000);
  p.Sing(57, 0.5);
  p.Click(2);
  p.Sing(57, 0.3);
  p.SetByHost("sustain", 1);
  p.Sing(57, 0.4);
  p.SetByHost("sustain", 0);
  p.NoteOn(21);
  p.Sing(57, 0.5);
  p.NoteOff(21);
  p.NoteOn(22);
  p.Sing(57, 0.1);
  p.NoteOff(22);
  Up(p, {60, 64, 67});
  p.Sing(57, 0.3);
  p.Stop();
  p.TurnInWindow("follow", 80);  // waits for Play
  p.Silence(0.2);
  p.Save();
  p.Play(0, false);  // play it back
  Down(p, {60, 64, 67});
  p.Sing(57, 1.5);
  p.TurnInWindow("width", 55);  // changes the stretch around it
  p.Sing(57, 0.5);
  Up(p, {60, 64, 67});
  p.Play(1.2, false);  // jump into the middle
  p.Sing(57, 1.0);
  p.Play(0.4, true);  // record over part of it
  p.TurnInWindow("width", 10);
  p.Sing(57, 0.6);
  p.LoadProgram(3);
  p.Sing(57, 0.4);
  p.Stop();
  p.Silence(0.1);
  const SavedState saved = p.Save();
  p.SetOffline(true);  // export
  p.Restart();
  p.Play(0, false);
  Down(p, {60, 64, 67});
  p.Sing(57, 3.0);
  Up(p, {60, 64, 67});
  p.Stop();
  p.SetOffline(false);
  p.Silence(0.1);
  p.Click(5);  // empty the pad track
  p.ForgetSong();
  p.Silence(0.2);
  p.Save();
  p.Load(saved);
  p.Silence(0.3);
  p.Play(0.2, false);
  p.Sing(57, 1.5);
  p.Save();
}

void Jumps(Player& p) {
  p.SetByHost("iv1on", 1);
  p.SetByHost("iv1delay", 400);
  p.SetByHost("roomyou", 60);
  p.SetByHost("roommidi", 60);
  p.SetByHost("chordchorus", 80);
  p.SetBlockSize(64);
  p.Play(0, false);
  Down(p, {60, 64, 67});
  p.Sing(57, 0.6);
  p.Click(1);
  p.Sing(57, 0.05);
  p.Play(5, false);  // during the catch
  p.Sing(57, 0.6);
  p.Play(2, false);  // while delay and room ring
  p.Sing(59, 0.001);
  p.Play(8, false);  // a second jump within 5 ms
  p.Sing(59, 0.6);
  p.Silence(0.5);
  p.Play(1, false);
  p.Silence(0.4);
  p.Play(3, true);
  p.Sing(62, 0.3);
  p.Click(1);
  p.Sing(62, 0.05);
  p.Play(10, true);
  p.Sing(62, 0.4);
  p.Stop();
  p.Silence(0.5);
  p.Restart();
  p.Sing(62, 0.5);
  p.Save();
}

// ---- saved data ----------------------------------------------------------

const char kBase64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string Encode(const std::string& bytes) {
  std::string text;
  for (size_t i = 0; i < bytes.size(); i += 3) {
    uint32_t block = 0;
    for (size_t k = 0; k < 3; ++k) {
      block = block << 8 |
              (i + k < bytes.size() ? static_cast<uint8_t>(bytes[i + k]) : 0);
    }
    for (size_t k = 0; k < 4; ++k) {
      text += k <= bytes.size() - i ? kBase64[block >> (18 - 6 * k) & 63] : '=';
    }
  }
  return text;
}

std::string Decode(const std::string& text) {
  std::string bytes;
  uint32_t block = 0;
  int bits = 0;
  for (char c : text) {
    const char* at = c ? std::strchr(kBase64, c) : nullptr;
    if (!at) break;
    block = block << 6 | static_cast<uint32_t>(at - kBase64);
    if ((bits += 6) >= 8) bytes += static_cast<char>(block >> (bits -= 8));
  }
  return bytes;
}

template <typename T>
void Put(std::string& out, T value) {
  out.append(reinterpret_cast<const char*>(&value), sizeof value);
}

// A pad track as version 1 or 3 wrote it: one clicked catch and its release.
std::string OldPadTrack(int version, bool automatic = false) {
  const bool first = version == 1;
  const int length = 4000, periods = 10, voices = 2;
  std::string out = first ? "MVP1" : "MVP3";
  Put<int32_t>(out, 2);
  Put<double>(out, 0.3);  // the catch
  for (uint8_t b : {1, 1, 0, 1}) Put(out, b);
  Put<float>(out, 44100);
  Put<float>(out, 1.0f / 32767);
  for (int32_t x : {length, periods, voices, 0, 4}) Put(out, x);
  if (first) {  // gain, width, tone, slope, gain, -, drift, follow, formant,
                // bend
    for (float x :
         {0.9f, 0.7f, 0.6f, 0.5f, 0.9f, 0.0f, 5.0f, 0.45f, 1.0f, 0.0f}) {
      Put(out, x);
    }
    Put<int32_t>(out, 1);  // voices per key
  } else {
    const float fx[27] = {0.9f, 5,   0.45f, 0,   0,    0.7f, 45,   0,     0.02f,
                          20,   30,  180,   3,   4000, -2,   6000, 1,     0.8f,
                          1,    100, 0,     180, 0,    4000, 0,    20000, 1};
    for (float x : fx) Put(out, x);
    for (int32_t x : {1, 2, 1 | 2 | 1 << 2}) Put(out, x);
  }
  for (int k = 0; k < voices; ++k) {
    // key, unison, copies, side, group, just lead
    const int copy = automatic ? k : 0, copies = automatic ? voices : 1;
    const int group = automatic ? 1 : k + 1;
    for (int32_t x : {60 + 4 * k, copy, copies, k ? -1 : 1, group, 0}) {
      Put(out, x);
    }
    if (!first) Put<int32_t>(out, automatic);  // a fixed (automatic) voice
    const float g[8] = {1, 60.0f + 4 * k, 0, 0.001f, 1, 0.5f, 0, 0};
    for (int i = 0; i < (first ? 7 : 8); ++i) Put(out, g[i]);
  }
  for (int k = 0; k < periods; ++k) Put<float>(out, 200 + 300 * k);
  for (int k = 0; k < periods; ++k) Put<float>(out, 200);
  for (int k = 0; k < periods; ++k) Put<float>(out, 1);
  for (int k = 0; k < periods; ++k) Put<float>(out, 0.001f * k);
  for (int i = 0; i < length; ++i) {
    Put<int16_t>(
        out, static_cast<int16_t>(8000 * std::sin(i * 2 * 3.14159265 / 200)));
  }
  Put<double>(out, 1.5);  // let go
  for (uint8_t b : {2, 1, 0, 0}) Put(out, b);
  return out;
}

void LoadAndPlay(Player& p, const SavedState& state, double seconds) {
  p.Load(state);
  p.Play(0.29, false);
  p.Sing(57, seconds);
  p.Stop();
  p.Save();
}

void SavedData(Player& p) {
  // A real project with a short pad and a few turns of a knob.
  p.SetByHost("padlen", 60);
  p.Play(0, true);
  Down(p, {60, 64});
  p.Sing(57, 0.4);
  p.TurnInWindow("width", 30);
  p.Click(1);
  p.Sing(57, 0.4);
  p.TurnInWindow("width", 80);
  p.Sing(57, 0.2);
  p.Click(2);
  p.Sing(57, 0.1);
  Up(p, {60, 64});
  p.Stop();
  p.Silence(0.3);
  const SavedState real = p.Save();
  LoadAndPlay(p, real, 0.8);

  for (int version : {1, 3}) {
    LoadAndPlay(p, {Encode(OldPadTrack(version)), "-"}, 1.6);
  }

  // A pad of automatic voices alone, as versions before 0.0.1 caught it: held,
  // and then made to follow the keys.
  LoadAndPlay(p, {Encode(OldPadTrack(3, true)), "-"}, 1.6);
  p.Play(0.29, false);
  p.Sing(57, 0.4);
  Down(p, {62, 65});
  p.SetByHost("padnotes", 1);
  p.Sing(57, 0.5);
  Up(p, {62, 65});
  p.SetByHost("padnotes", 0);
  p.Stop();
  p.Save();
  p.SetByHost("padnotes", 1);  // loaded while following the keys
  Down(p, {62, 65});
  LoadAndPlay(p, {real.pads, "-"}, 0.6);  // no song memory to say no
  Up(p, {62, 65});
  p.SetByHost("padnotes", 0);

  // Saving in the middle of a recording, and pads that stop following the keys
  // while one is being recorded.
  p.Play(20, true);
  p.SetByHost("padnotes", 1);
  Down(p, {60, 64});
  p.TurnInWindow("width", 40);
  p.Click(1);
  p.Sing(57, 0.5);
  p.Save();
  p.SetByHost("padnotes", 0);
  p.Sing(57, 0.3);
  p.Click(2);
  Up(p, {60, 64});
  p.Stop();
  p.Save();

  const std::string pads = Decode(real.pads), moves = Decode(real.moves);
  for (int i = 0; i < 50; ++i) {  // cut short
    LoadAndPlay(p,
                {Encode(pads.substr(0, pads.size() * i / 50)),
                 Encode(moves.substr(0, moves.size() * i / 50))},
                0.02);
  }
  uint32_t seed = 7;
  const auto next = [&seed] { return seed = seed * 1664525u + 1013904223u; };
  for (int i = 0; i < 100; ++i) {  // a few bytes changed
    SavedState damaged;
    std::string a = pads, b = moves;
    for (int k = 0; k < 1 + i % 3; ++k) {
      // mostly near the front, where the sizes are
      a[(next() >> 8) % (i % 2 ? a.size() : 200)] ^= 1 << (next() >> 29);
      b[(next() >> 8) % b.size()] ^= 1 << (next() >> 29);
    }
    LoadAndPlay(p, {Encode(a), Encode(b)}, 0.02);
  }
  for (int i = 0; i < 100; ++i) {  // nonsense, half of it behind a good header
    std::string a = i % 2 ? "MVP4" : "", b = i % 2 ? "MVS1" : "";
    for (int k = 0; k < static_cast<int>((next() >> 8) % 300); ++k) {
      a += static_cast<char>(next() >> 24);
      b += static_cast<char>(next() >> 24);
    }
    LoadAndPlay(p, {Encode(a), Encode(b)}, 0.01);
  }
  LoadAndPlay(p, {"-", "-"}, 0.2);
  LoadAndPlay(p, {"", ""}, 0.2);
}

void Blocks(Player& p) {
  p.SetByHost("iv1on", 1);
  p.SetByHost("iv1delay", 30);
  p.SetByHost("roommidi", 30);
  p.SetByHost("comp", -20);
  p.Play(0, true);
  for (int size : {1, 7, 64, 511, 4096}) {
    p.SetBlockSize(size);
    Down(p, {60, 64});
    p.Sing(57, size == 1 ? 0.15 : 0.5);
    p.NoteOn(67, 0.5f, size / 2);
    p.TurnInWindow("width", size % 100);
    p.Sing(59, size == 1 ? 0.05 : 0.3);
    p.Click(1);
    p.Sing(59, size == 1 ? 0.05 : 0.4);
    p.Click(2);
    Up(p, {60, 64, 67});
    p.Sing(59, size == 1 ? 0.05 : 0.2);
  }
  p.Stop();
  p.Save();
}

void Rates(Player& p) {
  p.SetByHost("tune", 1);
  p.SetByHost("iv1on", 1);
  p.SetByHost("iv1delay", 100);
  p.SetByHost("drive", 30);
  p.SetByHost("chordchorus", 40);
  p.SetByHost("roomyou", 30);
  SavedState saved;
  for (double rate : {96000.0, 44100.0, 88200.0, 192000.0, 48000.0}) {
    p.SetSampleRate(rate);
    if (!saved.pads.empty()) {
      p.Load(saved);  // caught at another rate
      p.Play(0.4, false);
      p.Sing(57, 0.6);
      p.Stop();
    }
    p.Play(0, true);
    Down(p, {60, 64, 67});
    p.Sing(45, 0.3);
    p.Sing(76, 0.3);
    p.Click(1);
    p.Sing(57, 0.5);
    saved = p.Save();
    p.Click(2);
    Release(p);
    p.Stop();
    p.Silence(0.1);
  }
}

void RoughInput(Player& p) {
  p.SetByHost("tune", 1);
  p.SetByHost("iv1on", 1);
  p.SetByHost("comp", -40);
  p.SetByHost("deess", 100);
  p.SetByHost("gate", -40);
  p.SetByHost("roomyou", 40);
  Down(p, {60, 64});
  p.Silence(0.4);
  uint32_t seed = 3;
  const auto noise = [&seed] {
    seed = seed * 1664525u + 1013904223u;
    return static_cast<int32_t>(seed) / 2147483648.0f;
  };
  p.Input(0.5, [&](float& l, float& r) { l = r = noise(); });
  p.Click(1);
  int i = 0;
  p.Input(0.5,
          [&](float& l, float& r) { l = r = (i++ / 120) % 2 ? 1.0f : -1.0f; });
  p.Sing(57, 0.5);
  p.Input(0.2, [&](float& l, float& r) {
    l = i++ % 700 ? 0.1f : std::numeric_limits<float>::quiet_NaN();
    r = i % 900 ? 0.1f : std::numeric_limits<float>::infinity();
  });
  p.Input(0.2, [&](float& l, float& r) { l = r = i++ % 500 ? 0.0f : 100.0f; });
  p.Sing(57, 0.5);
  i = 0;
  const auto tone = [&i] { return 0.3f * std::sin((i++) * 0.03f); };
  p.Input(0.6, [&](float& l, float& r) { l = tone(), r = 0; });
  p.Input(0.6, [&](float& l, float& r) { l = 0, r = tone(); });
  p.Input(0.3, [&](float& l, float& r) { l = r = 1e-30f; });
  p.Click(2);
  Release(p);
  p.Silence(1.0);
}

void Parameters(Player& p) {
  Down(p, {60, 64, 67});
  p.Play(0, false);
  p.Sing(57, 0.4);
  p.Click(1);
  p.Sing(57, 0.3);
  for (int i = 0; i < p.NumParameters(); ++i) {
    const std::string name = p.Symbol(i);
    const char* symbol = name.c_str();
    for (float value :
         {p.Minimum(symbol), p.Maximum(symbol), p.Default(symbol)}) {
      p.SetByHost(symbol, value);
      p.Sing(57, 0.03);
    }
  }
  p.SetByHost("width", std::numeric_limits<float>::quiet_NaN());
  p.SetByHost("width", 1e9f);
  p.SetByHost("width", -1e5f);
  p.Sing(57, 0.2);
  p.Stop();
  p.Silence(0.2);
  p.Save();
}

// A project played back by the host itself: the pedal and the keys come again,
// and what the pad track mirrored is rung again, or lapses if its note is gone.
void Mirrored(Player& p) {
  p.SetByHost("iv1on", 1);
  const auto take = [&p](bool record, bool pedal, bool chord_edited) {
    p.Restart();
    p.Play(0, record);
    Down(p, {60, 64});
    if (chord_edited) p.NoteOn(67);
    p.Sing(57, 0.3);
    if (pedal) p.Control(64, 127);
    p.Sing(57, 0.8);
    if (pedal) p.Control(64, 0);
    p.Sing(57, 0.4);
    p.SetByHost("sustain", 1);
    p.Sing(57, 0.6);
    p.SetByHost("sustain", 0);
    Up(p, {60, 64});
    if (chord_edited) p.NoteOff(67);
    p.Sing(57, 0.4);
    p.Stop();
    p.Silence(0.1);
    p.Save();
  };
  take(false, true, false);   // filed as the host's
  take(false, true, false);   // the very pad again
  take(false, true, true);    // the chord was edited: caught anew
  take(false, false, false);  // the pedal was deleted from the clip
  take(true, true, false);    // recorded: filed as clicks
  take(false, true, false);   // the host plays it back by itself after all
  p.Play(0.5, false);         // start in the middle of the pedal
  p.Control(64, 127);
  p.Sing(57, 0.5);
  p.Control(64, 0);
  p.Sing(57, 0.3);
}

// A catch pressed where there is nothing clean to catch yet.
void LateVowel(Player& p) {
  Down(p, {60, 64});
  p.Silence(0.5);
  p.Sing(57, 0.05);  // pressed on a blip
  p.Click(1);
  p.Silence(0.5);
  p.Sing(57, 0.6);
  Up(p, {60, 64});
  p.Silence(0.6);
  p.Click(4);  // no key down, but the pad still has its own
  p.Silence(0.2);
  p.Sing(59, 0.7);
  p.Click(2);
  p.Silence(0.3);
  p.Sing(55, 0.03);
  p.Click(1);  // armed, and abandoned
  p.Sing(55, 0.02);
  p.Silence(0.3);
  p.Click(2);
  p.SetByHost("iv1on", 1);
  p.SetByHost("iv1delay", 300);
  p.SetByHost("iv1copies", 2);
  p.Play(0, false);
  Down(p, {60, 64});
  p.Sing(57, 0.6);
  p.SetByHost("iv1delay", 100);
  p.Sing(57, 0.001);
  p.Play(4, false);  // a jump while the delay is still moving
  p.Sing(57, 0.5);
  p.Click(1);
  p.Sing(57, 0.5);
  p.Silence(0.3);
  p.Save();
}

// Both tracks filled to the brim.
void Limits(Player& p) {
  p.SetBlockSize(256);
  p.SetByHost("iv1on", 1);
  p.SetByHost("padlen", p.Minimum("padlen"));
  // more caught pads than there are places for them
  p.Play(0, true);
  Down(p, {60, 64});
  for (int i = 0; i < 104; ++i) {
    p.Click(i % 2 ? 2 : 1);
    p.Sing(57 + i % 5, i % 2 ? 0.03 : 0.3);
  }
  for (int i = 0; i < 104; ++i) {
    p.Click(4);
    p.Sing(57, 0.25);
  }
  p.Click(2);
  Up(p, {60, 64});
  p.Silence(0.1);
  // more events than the pad track holds
  p.SetBlockSize(64);
  for (int i = 0; i < 90; ++i) {
    p.NoteOn(23);
    for (int k = 0; k < 16; ++k) p.NoteOn(55 + (i + k) % 20);
    p.NoteOff(23);
    p.Silence(0.001);
  }
  p.Stop();
  p.Silence(0.1);
  p.Save();
  // more separate recordings than the song memory tells apart
  for (int i = 0; i < 1100; ++i) {
    p.Play(20 + i * 0.5 + (i % 7) * 0.01, true);
    p.TurnInWindow("width", i % 100);
    p.Silence(0.001);
    p.Stop();
    p.Silence(0.001);
  }
  p.Save();
  // more changes than it holds
  p.SetBlockSize(256);
  p.Play(1000, true);
  for (int i = 0; i < 3200; ++i) {
    for (int k = 0; k < p.NumParameters(); ++k) {
      const std::string name = p.Symbol(k);
      const char* symbol = name.c_str();
      if (name == "sustain" || name == "padagain" || name == "transpose") {
        continue;
      }
      p.TurnInWindow(symbol,
                     (i + k) % 2 ? p.Maximum(symbol) : p.Default(symbol));
    }
    p.Silence(0.001);
  }
  p.Stop();
  p.Silence(0.1);
  p.Save();
  p.Play(1001, false);
  p.TurnInWindow("width", 33);  // a turn where the memory is full
  p.Sing(57, 0.3);
  p.Stop();
  p.Save();
}

}  // namespace

const std::vector<Scene>& AllScenes() {
  static const std::vector<Scene> scenes = {
      {"chord", 48000, Chord},
      {"full", 48000, Full},
      {"presets", 48000, Presets},
      {"slides", 48000, Slides},
      {"panning", 48000, Panning},
      {"tuning", 48000, Tuning},
      {"auto_voices", 48000, AutoVoices},
      {"pad", 48000, Pad},
      {"effect_moves", 48000, EffectMoves},
      {"room", 48000, Room},
      {"controls", 48000, Controls},
      {"song", 48000, Song},
      {"jumps", 48000, Jumps},
      {"saved_data", 48000, SavedData},
      {"blocks", 48000, Blocks},
      {"rates", 96000, Rates},
      {"rough_input", 48000, RoughInput},
      {"parameters", 48000, Parameters},
      {"mirrored", 48000, Mirrored},
      {"late_vowel", 48000, LateVowel},
      {"limits", 48000, Limits},
  };
  return scenes;
}
