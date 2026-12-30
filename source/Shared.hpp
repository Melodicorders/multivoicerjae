#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>

#include "DistrhoPlugin.hpp"
START_NAMESPACE_DISTRHO
// The order is part of the saved format: hosts store automation by index.
// Append only. Retired parameters stay in place, hidden: kFrozen, both tones
// (now the filters), both detunes.
enum P {
  kSustain,
  kSlide,
  kTone,
  kWidth,
  kVoices,
  kLead,
  kCopies,
  kDetune,
  kAttack,
  kRelease,
  kFollow,
  kFrozen,
  kDrift,
  kFormant,
  kTune,
  kTuneMs,
  kKey,
  kScale,
  kPadLevel,
  kPadTone,
  kPadWidth,
  kPadMotion,
  kPadFormant,
  kPadDetune,
  kPadIn,
  kPadOut,
  kPadLen,
  kPadNotes,
  kPadAgain,
  kPanStart,
  kControlKeys,
  kTranspose,
  kJust,
  kMaxSlide,
  kPanMode,
  kPanMin,
  kPanSlope,
  kTuneAmount,
  kTuneVib,
  kTuneHold,
  kTuneTo,
  kKeyBase,
  kFxOn,
  kGate,
  kHp,
  kDeess,
  kComp,
  kRatio,
  kDrive,
  kLowHz,
  kLow,
  kHighHz,
  kHigh,
  kLp,
  kLeadFx,
  kPFxOn,
  kPHp,
  kPDrive,
  kPLowHz,
  kPLow,
  kPHighHz,
  kPHigh,
  kPLp,
  kIv,
  kHarmOn = kIv + 24,
  kHarmLevel,
  kHarmFormant,
  kCFxOn,
  kCHp,
  kCDrive,
  kCLowHz,
  kCLow,
  kCHighHz,
  kCHigh,
  kCLp,
  kCModel,
  kHFxOn,
  kHHp,
  kHDrive,
  kHLowHz,
  kHLow,
  kHHighHz,
  kHHigh,
  kHLp,
  kHModel,
  kModel,
  kPModel,
  kScaleMask,
  kWheel,
  kIvAct,
  kIvDelay = kIvAct + 6,
  kIvSpread = kIvDelay + 6,
  kIvLate,
  kQuantize,
  kRefHz,
  kIvCopies,
  kCChorus = kIvCopies + 6,
  kHChorus,
  kPChorus,
  kRoomYou,
  kRoomMidi,
  kRoomAuto,
  kRoomPad,
  kRoomDecay,
  kRoomTone,
  kCount
};  // kIv: six voices x (on, interval, pan, level)
static constexpr int kIvN = 6;
static constexpr int ivp(int voice, int what) { return kIv + 4 * voice + what; }
struct D {
  const char *name, *sym, *unit;
  float def, lo, hi;
  uint32_t hints;
};
static constexpr uint32_t A = kParameterIsAutomatable,
                          I = A | kParameterIsInteger,
                          G = A | kParameterIsLogarithmic,
                          B = I | kParameterIsBoolean, H = kParameterIsHidden;
static const D defs[kCount] = {
    {"Sustain", "sustain", "", 0, 0, 1, I | kParameterIsBoolean},
    {"Slide", "slide", "ms", 250, 0, 1000, A},
    {"(retired) Tone", "tone", "%", 100, 0, 100, A | H},
    {"Width", "width", "%", 70, 0, 100, A},
    {"MIDI level", "voices", "dB", 0, -40, 6, A},
    {"Your voice", "lead", "dB", 0, -40, 6, A},
    {"Voices per note", "copies", "", 1, 1, 3, I},
    {"(retired) Detune", "detune", "cents", 0, 0, 50, A | H},
    {"Attack", "attack", "ms", 15, 2, 1000, G},
    {"Release", "release", "ms", 120, 10, 5000, G},
    {"Follow my wobble", "follow", "%", 45, 0, 100, A},
    {"(retired)", "frozen", "", 1, 0, 1, I | kParameterIsHidden},
    {"Drift", "drift", "cents", 5, 0, 30, A},
    {"Formant", "formant", "st", 0, -6, 6, A},
    {"Tune my voice", "tune", "", 0, 0, 1, I | kParameterIsBoolean},
    {"Tune speed", "tunems", "ms", 30, 1, 400, G},
    {"Key", "key", "", 6, 0, 11, I},
    {"Scale", "scale", "", 1, 0, 13, I},
    // the pad: relative to the sound at the moment of the catch, so the
    // defaults mean "exactly as caught"
    {"Pad level", "padlevel", "dB", 0, -40, 12, A},
    {"(retired) Pad tone", "padtone", "%", 0, -100, 100, A | H},
    {"Pad width", "padwidth", "%", 100, 0, 200, A},
    {"Pad motion", "padmotion", "%", 60, 0, 100, A},
    {"Pad formant", "padformant", "st", 0, -6, 6, A},
    {"(retired) Pad detune", "paddetune", "cents", 0, 0, 50, A | H},
    {"Pad attack", "padin", "ms", 120, 5, 5000, G},
    {"Pad release", "padout", "ms", 900, 20, 15000, G},
    {"Pad loop", "padlen", "ms", 200, 60, 800, A},
    {"Pad notes", "padnotes", "", 0, 0, 1, I},
    {"Catch again", "padagain", "", 0, 0, 1, I | kParameterIsBoolean},
    {"Pan starts at", "panstart", "", 45, 12, 96, I},
    {"Control keys", "ctrlkeys", "", 1, 0, 1, I},
    {"Transpose", "transpose", "st", 0, -24, 24, I},
    {"Just triads", "justtriads", "", 0, 0, 1, I | kParameterIsBoolean},
    {"Slide limit", "slidemax", "", 5, 0, 5, I},
    {"Pan shape", "panshape", "", 0, 0, 2, I},
    {"Pan floor", "panmin", "%", 0, 0, 100, A},
    {"Pan slope", "panslope", "%/oct", 25, 0, 100, A},
    {"Tune amount", "tuneamount", "%", 100, 0, 100, A},
    {"Tune vibrato", "tunevib", "%", 100, 0, 150, A},
    {"Tune stickiness", "tunehold", "cents", 25, 0, 100, A},
    {"Tune to", "tuneto", "", 0, 0, 1, I},
    {"Catch key", "keybase", "", 21, 0, 125, I},
    // the microphone's effects, ahead of everything
    {"Input effects", "fx", "", 1, 0, 1, B},
    {"Gate", "gate", "dB", -80, -80, -20, A},
    {"Input high-pass", "hp", "Hz", 20, 20, 1000, G},
    {"De-ess", "deess", "%", 0, 0, 100, A},
    {"Compress", "comp", "dB", 0, -50, 0, A},
    {"Ratio", "ratio", ":1", 3, 1.5f, 12, G},
    {"Input drive", "drive", "%", 0, 0, 100, A},
    {"Input low boost at", "lowhz", "Hz", 180, 60, 600, G},
    {"Input low boost", "low", "dB", 0, -12, 12, A},
    {"Input high boost at", "highhz", "Hz", 4000, 1500, 12000, G},
    {"Input high boost", "high", "dB", 0, -12, 12, A},
    {"Input low-pass", "lp", "Hz", 20000, 300, 20000, G},
    {"(retired) Effects on you", "leadfx", "", 0, 0, 1, B | H},
    {"Pad effects", "padfx", "", 1, 0, 1, B},
    {"Pad high-pass", "padhp", "Hz", 20, 20, 1000, G},
    {"Pad drive", "paddrive", "%", 0, 0, 100, A},
    {"Pad low boost at", "padlowhz", "Hz", 180, 60, 600, G},
    {"Pad low boost", "padlow", "dB", 0, -12, 12, A},
    {"Pad high boost at", "padhighhz", "Hz", 4000, 1500, 12000, G},
    {"Pad high boost", "padhigh", "dB", 0, -12, 12, A},
    {"Pad low-pass", "padlp", "Hz", 20000, 300, 20000, G},
#define IV(n, d)                                                    \
  {"Auto " #n, "iv" #n "on", "", 0, 0, 1, B},                       \
      {"Auto " #n " interval", "iv" #n "int", "st", d, -24, 24, I}, \
      {"Auto " #n " pan", "iv" #n "pan", "", 0, -100, 100, A}, {    \
    "Auto " #n " level", "iv" #n "lvl", "dB", 0, -40, 6, A          \
  }
    IV(1, 4),
    IV(2, 7),
    IV(3, -5),
    IV(4, 12),
    IV(5, -12),
    IV(6, -8),
    {"Auto", "harmon", "", 1, 0, 1, B},
    {"Auto level", "harmlvl", "dB", 0, -40, 6, A},
    {"Auto formant", "harmformant", "st", 0, -6, 6, A},
#define STRIP(N, n)                                                 \
  {N " effects", n "fx", "", 1, 0, 1, B},                           \
      {N " high-pass", n "hp", "Hz", 20, 20, 1000, G},              \
      {N " drive", n "drive", "%", 0, 0, 100, A},                   \
      {N " low boost at", n "lowhz", "Hz", 180, 60, 600, G},        \
      {N " low boost", n "low", "dB", 0, -12, 12, A},               \
      {N " high boost at", n "highhz", "Hz", 4000, 1500, 12000, G}, \
      {N " high boost", n "high", "dB", 0, -12, 12, A},             \
      {N " low-pass", n "lp", "Hz", 20000, 300, 20000, G}, {        \
    N " drive model", n "model", "", 0, 0, 2, I                     \
  }
    STRIP("MIDI", "chord"),
    STRIP("Auto", "harm"),
    {"Input drive model", "model", "", 0, 0, 2, I},
    {"Pad drive model", "padmodel", "", 0, 0, 2, I},
    {"Custom scale", "scalemask", "", 0xAB5, 1, 4095, kParameterIsInteger},
    {"Wheel order", "wheel", "", 0, 0, 1, kParameterIsInteger},
#define ACT(n) {"Auto " #n " active", "iv" #n "act", "", 1, 0, 1, B}
#define LATE(n) {"Auto " #n " delay", "iv" #n "delay", "ms", 0, 0, 400, A}
    ACT(1),
    ACT(2),
    ACT(3),
    ACT(4),
    ACT(5),
    ACT(6),
    LATE(1),
    LATE(2),
    LATE(3),
    LATE(4),
    LATE(5),
    LATE(6),
    {"Auto spread", "ivspread", "%", 100, 0, 100, A},
    {"Auto delay range", "ivlate", "%", 100, 0, 100, A},
    {"Auto quantize", "quantize", "", 0, 0, 1, B},
    {"Reference pitch", "refhz", "Hz", 440, 400, 480, A},
#define COPIES(n) {"Auto " #n " copies", "iv" #n "copies", "", 1, 1, 3, I}
    COPIES(1),
    COPIES(2),
    COPIES(3),
    COPIES(4),
    COPIES(5),
    COPIES(6),
    {"MIDI chorus", "chordchorus", "%", 0, 0, 100, A},
    {"Auto chorus", "harmchorus", "%", 0, 0, 100, A},
    {"Pad chorus", "padchorus", "%", 0, 0, 100, A},
    {"Room, you", "roomyou", "%", 0, 0, 100, A},
    {"Room, MIDI", "roommidi", "%", 0, 0, 100, A},
    {"Room, Auto", "roomauto", "%", 0, 0, 100, A},
    {"Room, Pad", "roompad", "%", 0, 0, 100, A},
    {"Room decay", "roomdecay", "s", 2, .3f, 6, G},
    {"Room tone", "roomtone", "%", 50, 0, 100, A}};
// What the song remembers (SongTrack.hpp): all settings but the commands, which
// the pad track has, the keyboard's own habits, how the wheel is drawn, and the
// retired ones that nothing reads any more
static constexpr bool remembered(int i) {
  return !(i == kSustain || i == kPadAgain || i == kTranspose ||
           i == kControlKeys || i == kKeyBase || i == kWheel || i == kDetune ||
           i == kFrozen || i == kPadTone || i == kPadDetune || i == kLeadFx);
}
#undef COPIES
#undef ACT
#undef LATE
#undef IV
#undef STRIP
// ---- scales. mask: bit k = k semitones above the tonic. sig: how many sharps
// its signature has when the tonic is C. low: where its notes begin on the line
// of fifths, seen from the tonic
struct Scale {
  const char* name;
  int mask, sig, low;
};
static constexpr int kNumScales = 14, kCustom = 13;
static const Scale scales[kNumScales] = {
    {"Chromatic", 0xFFF, 0, -5},        {"Major", 0xAB5, 0, -5},
    {"Minor", 0x5AD, -3, -5},           {"Harmonic minor", 0x9AD, -3, -5},
    {"Melodic minor", 0xAAD, -3, -5},   {"Dorian", 0x6AD, -2, -5},
    {"Phrygian", 0x5AB, -4, -5},        {"Lydian", 0xAD5, 1, -5},
    {"Mixolydian", 0x6B5, -1, -5},      {"Locrian", 0x56B, -5, -6},
    {"Major pentatonic", 0x295, 0, -5}, {"Minor pentatonic", 0x4A9, -3, -5},
    {"Blues", 0x4E9, -3, -6},           {"Custom", 0, 0, -5}};
// Three neighbouring keys, by default the lowest of a piano, too low to sing,
// are commands. Being notes, they are recorded with the performance, to the
// sample, and so survive an export. First (A0): catch. Second: let go. Third
// held + a key: transpose by that key's distance from middle C, which is 39
// above the first. A keyboard with a transpose of its own sends A0 as another
// note, so the first key can be taught (kKeyBase), and all else is measured
// from it
static constexpr int kMiddle = 39;
// The one place the version is set: plugin info and window both read it
#define MV_MAJOR 0
#define MV_MINOR 0
#define MV_PATCH 2
#define MV_STR2(a, b, c) #a "." #b "." #c
#define MV_STR(a, b, c) MV_STR2(a, b, c)
#define MV_VERSION MV_STR(MV_MAJOR, MV_MINOR, MV_PATCH)
static constexpr int kNumPrograms = 8;
static const char* const progNames[kNumPrograms] = {
    "Start here", "Pitch correction only",
    "Re-attack",  "Slide",
    "Dark slide", "Choir",
    "Vowel pad",  "Vowel keyboard"};
// A preset is the defaults plus these changes
struct Set {
  int8_t prog;
  uint8_t param;
  float value;
};
static const Set sets[] = {
    {1, kVoices, -40},   {1, kTune, 1},        {1, kTuneMs, 25},
    {2, kSlide, 0},      {2, kAttack, 14},     {3, kWidth, 80},
    {4, kSlide, 350},    {4, kCLp, 2000},      {4, kWidth, 90},
    {4, kCopies, 2},     {4, kAttack, 40},     {4, kRelease, 220},
    {4, kDrift, 6},      {4, kFormant, -0.6f}, {5, kPanMode, 2},
    {5, kPanSlope, 30},  {5, kDrift, 8},       {5, kAttack, 30},
    {6, kPadIn, 350},    {6, kPadOut, 2800},   {6, kPadMotion, 75},
    {6, kPadWidth, 130}, {7, kVoices, -40},    {7, kPadNotes, 1},
    {7, kPadIn, 25},     {7, kPadOut, 350}};
static inline float progValue(int prog, int param) {
  float x = defs[param].def;
  for (const Set& q : sets)
    if (q.prog == prog && q.param == param) x = q.value;
  return x;
}
// What the window draws. Written once per block by the audio thread, read by
// the window; relaxed atomics, no locks.
static constexpr int kDots = 96 + 3 * kIvN;
struct Snapshot {
  struct V {
    std::atomic<float> pitch{0}, pan{0}, level{0};
    std::atomic<int> state{0};
  } v[kDots];  // 48 live, 48 of the pad, 6 x 3 of the harmonizer: voice i's
               // copy c at 96+i+6c. state: 0 off, 1 live, 2 pad, 3 pad waiting
               // for a vowel, 4 harmonizer
  std::atomic<float> sung{0}, wheel{0}, fixed{0}, press{0}, ess{0},
      meter[5] =
          {};  // fixed: how far the singer's pitch is being moved, cents.
               // press, ess: dB taken off by the compressor and the de-esser.
               // meter: microphone, singer, chord, harmonizer, pad. heard: the
               // last key, exactly as the keyboard sent it, + 128 x a count
  std::atomic<int> sustained{0}, engaged{0}, padState{0}, offset{0},
      choosing{0}, root{-1}, third{4}, note{0}, learnt{-1}, learning{0},
      heard{-1}, saved{0}, recording{0};
  std::atomic<uint32_t> seq{0};
  // the song memory. rules: the settings are the song's, and v holds them, not
  // the parameters. taken: the last turn of the window that v knows of. marked:
  // it changes in the song. moves: how many changes, a ride as one
  struct S {
    std::atomic<float> v{0};
    std::atomic<uint32_t> taken{0};
    std::atomic<bool> marked{false};
  } now[kCount];
  std::atomic<int> moves{0};
  std::atomic<bool> rules{false}, full{false};
};
class MvPlugin : public Plugin {
 public:
  Snapshot snap;
  std::atomic<int> uiCommand{
      0}; /* from the window: 1 catch, 2 let go, 3 the Transpose knob was
             touched, 4 catch again, 5 empty the pad track, 6 learn the catch
             key, 7 never mind */
  std::atomic<bool> forgetSong{
      false}; /* empty the song memory and keep what the window last told of
                 every setting; apart from the others, so that none overwrites
                 it */
  // a setting turned in the window, told directly: the way through the host
  // does not say who turned it. n goes up at each turn, and the latest one
  // counts Its last LOG values are kept, to know them again when the host hands
  // them back
  static constexpr int LOG = 256;
  struct Mail {
    std::atomic<float> x{0}, log[LOG] = {};
    std::atomic<uint32_t> n{0};
  } mail[kCount];
  std::atomic<uint32_t> mails{0};
  void post(int i, float x) {
    mail[i].log[mail[i].n.load(std::memory_order_relaxed) % LOG].store(
        x, std::memory_order_relaxed);
    mail[i].x.store(x, std::memory_order_relaxed);
    mail[i].n.fetch_add(1, std::memory_order_release);
    mails.fetch_add(1, std::memory_order_release);
  }
  MvPlugin() : Plugin(kCount, kNumPrograms, 2) {}
};
END_NAMESPACE_DISTRHO
