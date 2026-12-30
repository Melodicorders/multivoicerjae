#include <bitset>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "DistrhoUI.hpp"
#include "Font.hpp"
#include "Shared.hpp"
#include "Voicings.hpp"
extern "C" int nvgAddFallbackFontId(NVGcontext*, int, int);
#ifdef _WIN32
extern "C" {
__declspec(dllimport) int __stdcall GetSystemMetrics(int);
__declspec(dllimport) int __stdcall GetCursorPos(struct tagPOINT*);
__declspec(dllimport) int __stdcall ScreenToClient(struct HWND__*,
                                                   struct tagPOINT*);
__declspec(dllimport) int __stdcall GetClientRect(struct HWND__*,
                                                  struct tagRECT*);
}
struct tagPOINT {
  long x, y;
};
struct tagRECT {
  long l, t, r, b;
};
#endif
START_NAMESPACE_DISTRHO
// ---- palette. A colour means one thing everywhere: ivory = the singer, blue =
// the keyboard, amber = the chord, rose = the harmonizer, teal = the pad
static const Color kBg(20, 21, 33), kPanel(36, 38, 57), kEdge(54, 57, 83),
    kCone(58, 62, 92), kLine(94, 100, 136), kText(240, 240, 246),
    kDim(170, 174, 198), kDark(17, 18, 28);
static const Color kYou(255, 241, 214), kKeys(140, 164, 255),
    kLive(255, 180, 84), kHarm(255, 122, 164), kHeld(92, 222, 200);
static const float W0 = 1320, H0 = 800;
// Every pitch class has a colour, 30 degrees of hue per fifth, all equally
// light (OKLCH). Near keys look near: a modulation to the dominant is the
// smallest step there is
static Color oklch(float L, float C, float deg) {
  const float h = deg * (float)M_PI / 180, a = C * std::cos(h),
              b = C * std::sin(h), l = L + .3963377774f * a + .2158037573f * b,
              m = L - .1055613458f * a - .0638541728f * b,
              s = L - .0894841775f * a - 1.2914855480f * b;
  auto g = [](float x) {
    x = std::clamp(x, 0.f, 1.f);
    return x <= .0031308f ? 12.92f * x : 1.055f * std::pow(x, 1 / 2.4f) - .055f;
  };
  const float l3 = l * l * l, m3 = m * m * m, s3 = s * s * s;
  return Color(g(4.0767416621f * l3 - 3.3077115913f * m3 + .2309699292f * s3),
               g(-1.2684380046f * l3 + 2.6097574011f * m3 - .3413193965f * s3),
               g(-.0041960863f * l3 - .7034186147f * m3 + 1.7076147010f * s3),
               1.f);
}
static Color hueOf(float fifths, float L = .77f, float C = .125f) {
  return oklch(L, C, 25 + 30 * fifths);
}
using Clock = std::chrono::steady_clock;
using multivoicer::kCustomScale;
using multivoicer::kNumScales;
using multivoicer::kScales;
static constexpr auto rx = std::memory_order_relaxed;
struct Box {
  float x, y, w, h;
  bool has(double a, double b) const {
    return a >= x && a < x + w && b >= y && b < y + h;
  }
};
// ---- spelled note names, on the line of fifths. The tonic takes the spelling
// whose signature has the fewest accidentals; the scale's notes follow from it
static int tonicPos(int key, int scale) {
  int t = (key * 7) % 12;
  const int sig = kScales[scale].signature;
  const int lo = sig < -1 ? -6 : -5;
  while (t + sig > lo + 11) t -= 12;
  while (t + sig < lo) t += 12;
  return t;
}
static std::string noteName(int midi, int key, int scale, bool octave = true) {
  const int t = tonicPos(key, scale) + kScales[scale].lowest_fifth,
            pc = ((midi % 12) + 12) % 12;
  int p = (pc * 7) % 12;
  while (p > t + 11) p -= 12;
  while (p < t) p += 12;
  const int q = p + 1, li = ((q % 7) + 7) % 7, acc = (q - li) / 7;
  static const char L[] = "FCGDAEB";
  std::string s(1, L[li]);
  for (int i = 0; i < std::abs(acc); i++)
    s += acc > 0 ? "\xE2\x99\xAF" : "\xE2\x99\xAD";
  if (octave) {
    char b[8];
    std::snprintf(b, 8, "%d", (int)std::floor((midi - acc) / 12.0) - 1);
    s += b;
  }
  return s;
}
static std::string keyName(int key, int scale) {
  return noteName(60 + key, key, scale, false);
}
// ---- intervals. In a key they are generic (a third is a third, whatever the
// key makes of it), and stored as the major or perfect one
static const int kGen[7] = {0, 2, 4, 5, 7, 9, 11};
static int genOf(int semis) {
  static const int M[12] = {0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6};
  const int a = std::abs(semis);
  return a / 12 * 7 + M[a % 12];
}
static int semisOf(int gen) { return gen / 7 * 12 + kGen[gen % 7]; }
static std::string intervalName(int semis, bool dia) {
  const int a = std::abs(semis);
  if (!a) return "Unison";
  char b[16];
  if (dia) {
    const int g = genOf(a) + 1;
    if (g == 8) return "Octave";
    if (g == 15) return "2 octaves";
    std::snprintf(b, 16, "%d%s", g, g == 2 ? "nd" : g == 3 ? "rd" : "th");
    return b;
  }
  static const char* q[12] = {"P", "m", "M", "m", "M", "P",
                              "A", "P", "m", "M", "m", "M"};
  static const int d[12] = {1, 2, 2, 3, 3, 4, 4, 5, 6, 6, 7, 7};
  if (a == 6) return "Tritone";
  if (a == 12) return "Octave";
  if (a == 24) return "2 octaves";
  std::snprintf(b, 16, "%s%d", q[a % 12], d[a % 12] + a / 12 * 7);
  return b;
}

class MvUI : public UI {
  enum Kind { KNOB, SEG, ROCK, CELL, STEP, PAN, MODEL, FADER, MENU, SEND };
  struct Item {
    int p;
    Kind k;
    Box b;
    const char* label;
    Color c;
    int sub;
  };
  float v[kNumParameters], hv[kNumParameters];
  MvPlugin* const plug;
  std::vector<Item> items;
  int f5 = -1, f6 = -1;
  int hot = -1, drag = -1, hotSeg = -1;
  double lastY = 0, lastX = 0;
  float dragU = 0;
  uint32_t lastClick = 0;
  int lastHit = -1;
  Clock::time_point asked{}, keyAt{};
  int keySeen = -1;
  uint64_t seen = 0;
  Clock::time_point lastDraw{}, lastTick{};
  bool due = false, ruled = false;
  Clock::time_point
      askedAll{};  // v: what is shown; hv: what the host has. They part when
                   // the song rules (ruled): then the settings are the song's
  int tab = 0, edit = -1;
  std::string buf;
  int menu = -1; /* 100: the scales, 200: the voicings */
  int hotRow = -1, hotPart = 0;
  float wheelA = 0, lightA = 0;
  bool wheelDrag = false;
  float wheelFrom = 0, grabA = 0;
  int grip = 0, gem = -1, env = 0;
  float gemPan = 0;
  // the pop-up beside an automatic voice: whose it is, where its wheel stands
  // (in steps, up is positive), and the clocks that open and close it
  int pop = -1;
  float reel = 0, reelFrom = 0;
  double reelY = 0;
  bool reeling = false, held = false, popWait = false;
  int reelKind = 0, restOn = -1,
      mute = -1; /* mute: closed with Escape, so it stays closed until the mouse
                    has left that interval */
  double restX = 0, restY = 0;
  Clock::time_point restAt{}, leftAt{};
  // the voicings: the user's own, as they stood when the menu was opened; the
  // name being typed; a removal waiting to be confirmed; what went wrong last
  std::vector<Voicing> mine;
  bool naming = false;
  std::string nm;
  int below = 0, going = -1;
  const char* woe = nullptr;
  Clock::time_point goingAt{};
  struct Trail {
    float x[40], y[40];
    Clock::time_point t[40];
    int n = 0, at = 0;
    float lx = 0, ly = -99;
    int st = 0;
  } trail[UiSnapshot::kNumVoices];
  // ================================================================ layout:
  // three columns, read down and then across. What comes in | the voices | what
  // goes out
  static constexpr float LX = 14, LW = 384, MX = 418, MW = 528, RX = 966,
                         RW = 340;
  const Box micB{LX, 36, LW, 226}, tuneB{LX, 272, LW, 340},
      keysP{LX, 622, LW, 164}, chordB{MX, 36, 259, 266},
      harmB{MX + 269, 36, 259, 266}, stageB{MX, 312, MW, 474},
      padB{RX, 36, RW, 310}, fxB{RX, 356, RW, 238}, outB{RX, 604, RW, 182};
  static constexpr float WX = LX + 130, WY = 424, WR = 112, Wr = 70;
  const float cx0 = MX + 36 + (MW - 36) / 2, half = (MW - 36) / 2 - 42;
  static constexpr int lo = 12, hi = 108;
  Box envB(int w) const {
    return w == 1 ? Box{chordB.x + 14, chordB.y + 38, chordB.w - 28, 50}
                  : Box{padB.x + 16, padB.y + 124, padB.w - 32, 48};
  }  // 1 the chord's envelope, 2 the pad's
  int mode() const { return (int)std::lround(v[kPanMode]); }
  int key() const { return std::clamp((int)std::lround(v[kKey]), 0, 11); }
  int scale_() const {
    return std::clamp((int)std::lround(v[kScale]), 0, kNumScales - 1);
  }
  bool semi() const { return v[kWheelOrder] > .5f; }
  int mask() const {
    const int s = scale_();
    return s == kCustomScale ? (int)std::lround(v[kScaleMask]) | 1
                             : kScales[s].mask;
  }
  bool inKey(int midi) const {
    return mask() >> ((((midi - key()) % 12) + 12) % 12) & 1;
  }
  static int formantOf(int t) {
    static const int q[3] = {kFormant, kAutoFormant, kPadFormant};
    return q[t];
  }
  static int stripOf(int t) {
    static const int q[3] = {kChordEffectsOn, kAutoEffectsOn, kPadEffectsOn};
    return q[t];
  }
  static int chorusOf(int t) {
    static const int q[3] = {kChordChorus, kAutoChorus, kPadChorus};
    return q[t];
  }
  static int modelOf(int t) {
    static const int q[3] = {kChordDriveModel, kAutoDriveModel, kPadDriveModel};
    return q[t];
  }
  static Color colorOf(int t) {
    return t == 0 ? kLive : t == 1 ? kHarm : kHeld;
  }
  void layout() {
    items.clear();
    auto K = [&](int p, float x, float y, float r, const char* l, Color c,
                 int sub = -1) {
      items.push_back(
          {p, KNOB, {x - r - 9, y - r - 6, 2 * r + 18, 2 * r + 32}, l, c, sub});
    };
    auto add = [&](int p, Kind k, Box b, const char* l, Color c, int sub = -1) {
      items.push_back({p, k, b, l, c, sub});
    };
    // the microphone, in the order the sound passes: two rows of four
    add(kInputEffectsOn, ROCK, {LX + LW - 56, 42, 42, 22}, "", kYou);
    {
      struct F {
        int p, sub;
        const char* l;
      };
      static const F f[8] = {
          {kInputGate, -1, "Gate"},
          {kInputThreshold, kInputRatio, "Compress"},
          {kInputDeEss, -1, "De-ess"},
          {kInputDrive, -2, "Drive"},
          {kInputHighPass, -1, "High-pass"},
          {kInputLowPass, -1, "Low-pass"},
          {kInputLowBoost, kInputLowBoostHz, "Low boost"},
          {kInputHighBoost, kInputHighBoostHz, "High boost"}};
      for (int i = 0; i < 8; i++) {
        const float x = LX + 50 + (i % 4) * 94.7f, y = 100 + (i / 4) * 94;
        K(f[i].p, x, y, 20, f[i].l, kYou, f[i].sub >= 0 ? f[i].sub : -1);
        if (f[i].sub >= 0)
          add(f[i].sub, CELL, {x - 34, y + 45, 68, 17}, "", kYou);
        if (f[i].sub == -2)
          add(kInputDriveModel, MODEL, {x - 42, y + 44, 84, 20}, "", kYou);
      }
    }
    // tuning
    add(kTuneOn, ROCK, {LX + LW - 56, 278, 42, 22}, "", kYou);
    add(kReferenceHz, CELL, {LX + LW - 158, 279, 90, 20}, "A4", kYou);
    add(kScale, MENU, {LX + 254, 312, LW - 268, 30}, "", kYou);
    add(kWheelOrder, SEG, {LX + 254, 348, LW - 268, 24}, "", kYou);
    {
      const int q[4] = {kTuneSpeed, kTuneAmount, kTuneVibrato, kTuneHold};
      const char* l[4] = {"Speed", "Amount", "Vibrato", "Stickiness"};
      for (int i = 0; i < 4; i++)
        K(q[i], LX + 283 + (i % 2) * 61, 412 + (i / 2) * 76, 19, l[i], kYou);
    }
    add(kTuneTarget, SEG, {LX + 16, 572, 208, 26}, "", kYou);
    add(kJustTriads, ROCK, {LX + 242, 574, 42, 22}, "Just triads", kYou);
    // the keyboard
    add(kTranspose, STEP, {LX + 16, 680, 134, 34}, "Transpose", kKeys);
    add(kControlKeys, ROCK, {LX + 174, 660, 42, 22}, "Commands", kKeys);
    // the chord
    add(kAttack, CELL, {chordB.x + 12, chordB.y + 92, 114, 20}, "Attack",
        kLive);
    add(kRelease, CELL, {chordB.x + chordB.w - 126, chordB.y + 92, 114, 20},
        "Release", kLive);
    K(kSlide, chordB.x + 46, chordB.y + 148, 21, "Slide", kLive);
    add(kSlideLimit, SEG, {chordB.x + 92, chordB.y + 136, 154, 24},
        "No farther than", kLive);
    K(kVibrato, chordB.x + 148, chordB.y + 223, 15, "Follow you", kLive);
    K(kDrift, chordB.x + 214, chordB.y + 223, 15, "Drift", kLive);
    add(kCopies, SEG, {chordB.x + 12, chordB.y + 224, 90, 24}, "Voices per key",
        kLive);
    add(kAutoOn, ROCK, {harmB.x + harmB.w - 56, 42, 42, 22}, "", kHarm);
    add(kAutoQuantize, ROCK, {harmB.x + 14, harmB.y + 230, 42, 22}, "Quantize",
        kHarm);
    add(kAutoPanRange, CELL, {harmB.x + 130, harmB.y + 222, 120, 19}, "Spread",
        kHarm);
    add(kAutoDelayRange, CELL, {harmB.x + 130, harmB.y + 241, 120, 19},
        "Delay range", kHarm);
    // the shape of the space
    add(kPanMode, PAN, {MX + MW - 134, 318, 120, 28}, "", kText);
    if (mode() == 0)
      add(kWidth, CELL, {MX + MW - 226, 320, 82, 24}, "Width", kText);
    else {
      add(kPanStart, CELL, {MX + MW - 420, 320, 84, 24}, "From", kText);
      add(kPanFloor, CELL, {MX + MW - 334, 320, 82, 24}, "Floor", kText);
      add(kPanSlope, CELL, {MX + MW - 250, 320, 108, 24}, "Slope", kText);
    }
    // the pad
    add(kPadAttack, CELL, {RX + 14, padB.y + 176, 126, 20}, "Attack", kHeld);
    add(kPadRelease, CELL, {RX + RW - 140, padB.y + 176, 126, 20}, "Release",
        kHeld);
    {
      const int q[3] = {kPadLength, kPadMotion, kPadWidth};
      const char* l[3] = {"Loop", "Motion", "Width"};
      for (int i = 0; i < 3; i++)
        K(q[i], RX + 62 + i * 108, padB.y + 223, 17, l[i], kHeld);
    }
    add(kPadNotes, SEG, {RX + 16, padB.y + 274, RW - 32, 26}, "", kHeld);
    // the strips on the way out
    {
      const int t = tab, b = stripOf(t);
      const Color c = colorOf(t);
      add(b, ROCK, {RX + RW - 56, 362, 42, 22}, "", c);
      struct F {
        int p, sub;
        const char* l;
      };
      const F f[8] = {{formantOf(t), -1, "Formant"},
                      {b + 2, -2, "Drive"},
                      {b + 1, -1, "High-pass"},
                      {b + 7, -1, "Low-pass"},
                      {b + 4, b + 3, "Low boost"},
                      {b + 6, b + 5, "High boost"},
                      {-1, -1, ""},
                      {chorusOf(t), -1, "Chorus"}};
      for (int i = 0; i < 8; i++) {
        if (f[i].p < 0) continue;
        const float x = RX + 46 + (i % 4) * 82.7f, y = 424 + (i / 4) * 94;
        K(f[i].p, x, y, 20, f[i].l, c, f[i].sub >= 0 ? f[i].sub : -1);
        if (f[i].sub >= 0) add(f[i].sub, CELL, {x - 34, y + 45, 68, 17}, "", c);
        if (f[i].sub == -2)
          add(modelOf(t), MODEL, {x - 42, y + 44, 84, 20}, "", c);
      }
    }
    {
      const int q[4] = {kSingerLevel, kChordLevel, kAutoLevel, kPadLevel};
      const char* l[4] = {"You", "MIDI", "Auto", "Pad"};
      const Color c[4] = {kYou, kLive, kHarm, kHeld};
      for (int i = 0; i < 4; i++) {
        add(q[i], FADER, {RX + 14, 636 + i * 27.f, RW - 58, 26}, l[i], c[i],
            i + 1);
        add(kSingerRoom + i, SEND, {RX + RW - 42, 637 + i * 27.f, 28, 24}, "",
            c[i]);
      }
      add(kRoomDecay, CELL, {RX + 84, 750, 112, 20}, "Decay", kText);
      add(kRoomTone, CELL, {RX + 206, 750, 100, 20}, "Tone", kText);
    }
  }
  bool locked(int p) const {
    return p == kCopies && mode() == 2;
  }  // choir always sings three to a note; the count underneath is kept
  Box sustainB() const { return {RX + 16, padB.y + 36, RW - 32, 48}; }
  Box againB() const {
    return {RX + 16, padB.y + 91, split() ? 190.f : RW - 32, 25};
  }
  Box emptyB() const { return {RX + 214, padB.y + 91, RW - 230, 25}; }
  Box keyB(int i) const {
    return i == 1 ? Box{LX + 213, 692, 34, 46}
                  : Box{LX + 174 + i * 28.f, 692, 56, 76};
  }
  Box learnB() const { return {LX + LW - 68, 660, 54, 22}; }
  Box plusB() const { return {harmB.x + harmB.w - 94, 42, 28, 22}; }
  Box tabB() const { return {RX + 100, 362, 178, 22}; }
  static float tabX(int k) {
    static const float q[4] = {0, .35f, .69f, 1};
    return q[k];
  }
  bool split() const {
    return plug && plug->bridge().snapshot.num_catches.load(rx) > 0;
  }
  int rows(int* r) const {
    int n = 0;
    for (int i = 0; i < kNumAutoVoices; i++)
      if (v[AutoVoiceParameter(i, kAutoVoiceOn)] > .5f) r[n++] = i;
    return n;
  }
  Box rowB(int k) const {
    return {harmB.x + 10, harmB.y + 42 + k * 29.f, harmB.w - 20, 27};
  }
  Box partB(int k, int part) const {
    const Box r = rowB(k);
    switch (part) {
      case 1:
        return {r.x + 20, r.y + 1, 96, 25};
      case 2:
        return {r.x + 119, r.y + 1, 50, 25};
      case 3:
        return {r.x + 170, r.y + 1, 48, 25};
      case 4:
        return {r.x + 219, r.y + 1, 20, 25};
      default:
        return {r.x, r.y + 1, 18, 25};
    }
  }  // 1 interval, 2 pan, 3 level, 4 delete, 5 lamp
  // the pop-up stands left of its row, over the MIDI panel, so that every row
  // stays in reach
  int rowOf(int voice) const {
    int r[kNumAutoVoices];
    const int n = rows(r);
    for (int k = 0; k < n; k++)
      if (r[k] == voice) return k;
    return 0;
  }
  Box popB() const {
    const Box r = rowB(rowOf(pop));
    return {harmB.x - 230, std::max(r.y + r.h / 2 - 84, 30.f), 236, 168};
  }
  Box reelB() const {
    const Box b = popB();
    return {b.x + 12, b.y + 14, 112, 140};
  }
  Box copiesB() const {
    const Box b = popB();
    return {b.x + 136, b.y + 34, 88, 26};
  }
  Box lateB() const {
    const Box b = popB();
    return {b.x + 136, b.y + 104, 88, 24};
  }
  Box lateValB() const {
    const Box b = popB();
    return {b.x + 176, b.y + 82, 50, 20};
  }
  // ================================================================ values
  static bool isInt(int i) {
    return kParameters[i].hints & kParameterIsInteger;
  }
  static bool down(int i) {
    return i == kInputThreshold;
  }  // the knob turns toward the lower number, since that is more of it
  static bool isLp(int i) {
    return i == kInputLowPass || i == kPadLowPass || i == kChordLowPass ||
           i == kAutoLowPass;
  }
  static bool isHp(int i) {
    return i == kInputHighPass || i == kPadHighPass || i == kChordHighPass ||
           i == kAutoHighPass;
  }
  static bool isDrive(int i) {
    return i == kInputDrive || i == kPadDrive || i == kChordDrive ||
           i == kAutoDrive;
  }
  static bool isShelf(int i) {
    return i == kInputLowBoost || i == kInputHighBoost || i == kPadLowBoost ||
           i == kPadHighBoost || i == kChordLowBoost || i == kChordHighBoost ||
           i == kAutoLowBoost || i == kAutoHighBoost;
  }
  static bool isFormant(int i) {
    return i == kFormant || i == kAutoFormant || i == kPadFormant;
  }
  static int modelFor(int drive) {
    return drive == kInputDrive   ? kInputDriveModel
           : drive == kPadDrive   ? kPadDriveModel
           : drive == kChordDrive ? kChordDriveModel
                                  : kAutoDriveModel;
  }
  static bool isStage(int i) {
    return isLp(i) || isHp(i) || isDrive(i) || isShelf(i) || i == kInputGate ||
           i == kInputDeEss || i == kInputThreshold || isChorus(i);
  }
  static bool isChorus(int i) { return i >= kChordChorus && i <= kPadChorus; }
  static bool isSend(int i) { return i >= kSingerRoom && i <= kPadRoom; }
  bool dead(int i) const {
    if (isChorus(i))
      return v[i == kChordChorus  ? kChordEffectsOn
               : i == kAutoChorus ? kAutoEffectsOn
                                  : kPadEffectsOn] < .5f;
    if (i == kRoomDecay || i == kRoomTone)
      return v[kSingerRoom] + v[kChordRoom] + v[kAutoRoom] + v[kPadRoom] < .5f;
    if (i == kAutoQuantize || i == kAutoPanRange || i == kAutoDelayRange)
      return v[kAutoOn] < .5f;
    if (i >= kInputGate && i <= kInputLowPass) return v[kInputEffectsOn] < .5f;
    if (i >= kPadHighPass && i <= kPadLowPass) return v[kPadEffectsOn] < .5f;
    if (i >= kChordHighPass && i <= kChordDriveModel)
      return v[kChordEffectsOn] < .5f;
    if (i >= kAutoHighPass && i <= kAutoDriveModel)
      return v[kAutoEffectsOn] < .5f;
    if (i == kInputDriveModel) return v[kInputEffectsOn] < .5f;
    if (i == kPadDriveModel) return v[kPadEffectsOn] < .5f;
    if (i == kTuneSpeed || (i >= kTuneAmount && i <= kTuneTarget))
      return v[kTuneOn] < .5f;
    if (i == kSlideLimit) return v[kSlide] < 10;
    return false;
  }
  static float toU(int i, float x) {
    const ParameterInfo& d = kParameters[i];
    if (i == kSlide) return std::pow(x / 1000, 1 / 2.2f);
    float u = (d.hints & kParameterIsLogarithmic)
                  ? std::log(x / d.lowest) / std::log(d.highest / d.lowest)
                  : (x - d.lowest) / (d.highest - d.lowest);
    return down(i) ? 1 - u : u;
  }
  static float fromU(int i, float u) {
    u = std::clamp(u, 0.f, 1.f);
    const ParameterInfo& d = kParameters[i];
    if (i == kSlide) {
      const float x = 1000 * std::pow(u, 2.2f);
      return x < 10 ? 0 : x;
    }
    if (down(i)) u = 1 - u;
    if (d.hints & kParameterIsLogarithmic)
      return d.lowest * std::pow(d.highest / d.lowest, u);
    float x = d.lowest + u * (d.highest - d.lowest);
    return isInt(i) ? std::round(x) : x;
  }
  std::string hz(float x) const {
    char b[32];
    if (x < 999.5f)
      std::snprintf(b, 32, "%.0f Hz", x);
    else
      std::snprintf(b, 32, "%.1f kHz", x / 1000);
    return b;
  }
  std::string show(int i) const {
    char b[32];
    const float x = v[i];
    const int n = (int)std::lround(x);
    auto F = [&](const char* f, double q) {
      std::snprintf(b, 32, f, q);
      return std::string(b);
    };
    if (i >= kAutoVoices && i < kAutoVoices + 24) {
      const int w = (i - kAutoVoices) % 4;
      if (w == 2)
        return !n ? "Centre" : F(n < 0 ? "L %.0f" : "R %.0f", std::abs(n));
      if (w == 3) return x <= -39.5f ? "Off" : F("%+.1f dB", x);
      return F("%.0f", x);
    }
    if (isHp(i)) return x < 20.5f ? "Off" : hz(x);
    if (isLp(i)) return x > 19900 ? "Off" : hz(x);
    if (isDrive(i) || i == kInputDeEss || isChorus(i) || isSend(i))
      return x < .5f ? "Off" : F("%.0f%%", x);
    if (isShelf(i)) return std::fabs(x) < .05f ? "Off" : F("%+.1f dB", x);
    if (isFormant(i)) return std::fabs(x) < .05f ? "As sung" : F("%+.1f st", x);
    if (i >= kAutoVoiceDelay && i < kAutoVoiceDelay + kNumAutoVoices)
      return F("%.0f ms", x);
    switch (i) {
      case kReferenceHz:
        return F(std::fabs(x - n) < .05f ? "%.0f Hz" : "%.1f Hz", x);
      case kAutoPanRange:
      case kAutoDelayRange:
      case kRoomTone:
        return F("%.0f%%", x);
      case kRoomDecay:
        return F("%.1f s", x);
      case kSlide:
        return x < 10 ? "Re-attack" : F("%.0f ms", x);
      case kWidth:
      case kPanFloor:
        return F("%.0f%%", x);
      case kPanSlope:
        return F("%.0f%%/oct", x);
      case kChordLevel:
      case kSingerLevel:
      case kAutoLevel:
      case kPadLevel:
        return x <= -39.5f ? "Off" : F("%+.1f dB", x);
      case kDrift:
      case kTuneHold:
        return F("%.0f cents", x);
      case kAttack:
      case kRelease:
      case kTuneSpeed:
      case kPadAttack:
      case kPadRelease:
      case kPadLength:
        return x < 999.5f ? F("%.0f ms", x) : F("%.1f s", x / 1000);
      case kVibrato:
      case kTuneAmount:
      case kTuneVibrato:
        return F("%.0f%%", x);
      case kPadWidth:
        return n == 100 ? "As caught" : F("%.0f%%", x);
      case kPadMotion:
        return !n ? "Still" : F("%.0f%%", x);
      case kInputGate:
        return x <= -79.5f ? "Off" : F("%.0f dB", x);
      case kInputThreshold:
        return x > -.5f ? "Off" : F("%.0f dB", x);
      case kInputRatio:
        return F("%.1f : 1", x);
      case kInputLowBoostHz:
      case kInputHighBoostHz:
      case kPadLowBoostHz:
      case kPadHighBoostHz:
      case kChordLowBoostHz:
      case kChordHighBoostHz:
      case kAutoLowBoostHz:
      case kAutoHighBoostHz:
        return hz(x);
      case kPanStart:
        return noteName(n, 0, 1);
      case kTranspose: {
        const int o = offset();
        return o ? F("%+.0f", o) : "0";
      }
      default:
        return F("%.0f", x);
    }
  }
  int offset() const {
    return plug && plug->bridge().snapshot.num_blocks.load(rx)
               ? plug->bridge().snapshot.transpose.load(rx)
               : (int)std::lround(v[kTranspose]);
  }
  static float neutral(int i) {
    if (isShelf(i) || isFormant(i)) return .5f;
    if (isLp(i)) return 1;
    if (i == kPadWidth) return toU(i, kParameters[i].default_value);
    return 0;
  }
  void set(int i, float x) {
    x = std::clamp(x, kParameters[i].lowest, kParameters[i].highest);
    if (i == kTranspose && plug)
      plug->bridge().command.store(UiCommand::kUseTransposeKnob, rx);
    if (x == v[i]) return;
    v[i] = hv[i] = x;
    if (plug && IsRemembered(i)) plug->bridge().turns.Post(i, x);
    setParameterValue(i, x);
    if (i == kChordLowPass && v[kRetiredTone] < 99.5f) once(kRetiredTone, 100);
    if (i == kPanMode) layout();
    repaint();
  }
  void once(int i, float x) {
    editParameter(i, true);
    set(i, x);
    editParameter(i, false);
  }
  // ---- the song memory: once something was recorded, a setting is what it is
  // at this place in the song. It is shown as it moves, but never under the
  // hand that holds it, nor before the plugin knows of the last turn made here
  bool rules() const {
    return plug &&
           plug->bridge().snapshot.is_song_active.load(std::memory_order_acquire);
  }
  bool busy(int i) const {
    return i == drag || i == edit || (env && i == envParam(env)) ||
           (gem >= 0 && (i == AutoVoiceParameter(gem, kAutoVoiceInterval) ||
                         i == AutoVoiceParameter(gem, kAutoVoicePan))) ||
           (reeling && i == AutoVoiceParameter(pop, kAutoVoiceInterval)) ||
           (wheelDrag && i == kKey) ||
           (grip && (grip == 1 ? i == kPanStart || i == kPanFloor
                               : i == kPanSlope || i == kWidth));
  }
  bool follow() {
    const bool r = rules();
    bool go = false, shape = false;
    if (!r && ruled)
      for (int i = 0; i < kNumParameters; i++)
        if (IsRemembered(i)) parameterChanged(i, hv[i]);
    ruled = r;
    if (!r) return false;
    auto now = [&](int i) {
      return plug->bridge().snapshot.settings[i].value.load(rx);
    };
    for (int i = 0; i < kNumParameters; i++) {
      if (!IsRemembered(i) || busy(i) ||
          plug->bridge().snapshot.settings[i].last_turn.load(
              std::memory_order_acquire) != plug->bridge().turns.Count(i))
        continue;
      const float x =
          i == kChordLowPass ? toned(now(i), now(kRetiredTone)) : now(i);
      if (x != v[i]) {
        v[i] = x;
        go = true;
        shape |= i == kPanMode;
      }
    }
    if (shape) layout();
    return go;
  }
  static float toned(float lp, float tone) {
    return tone < 99.5f
               ? std::min(lp,
                          std::max(300.f, 250 * std::pow(72.f, tone * .01f)))
               : lp;
  }  // Tone, from a 0.0.1 project, is shown where it now lives
  int moves() const {
    return plug ? plug->bridge().snapshot.num_moves.load(rx) : 0;
  }
  bool marked(int i) const {
    return plug && (plug->bridge().snapshot.settings[i].has_changes.load(rx) ||
                    (i == kScale && marked(kScaleMask)) ||
                    (i == kChordLowPass && marked(kRetiredTone)));
  }
  void mark(int i, float x, float y) {
    if (marked(i)) dot(x, y, 2.5f, kText);
  }
  Box movesB() const { return {W0 - 200, H0 - 15, 100, 15}; }
  // the memory goes, the settings stay as they are shown: they become the
  // host's parameters, and the plugin is told at once
  void clearMoves() {
    for (int i = 0; i < kNumParameters; i++)
      if (IsRemembered(i)) plug->bridge().turns.Post(i, v[i]);
    plug->bridge().forget_song.store(true, std::memory_order_release);
    for (int i = 0; i < kNumParameters; i++)
      if (IsRemembered(i) && hv[i] != v[i]) {
        hv[i] = v[i];
        editParameter(i, true);
        setParameterValue(i, v[i]);
        editParameter(i, false);
      }
  }
  // "C3", "250", "4k", "1.2 s"
  void typed() {
    const int i = edit;
    edit = -1;
    repaint();
    if (i < 0 || buf.empty()) return;
    if (i == kPanStart && std::isalpha((unsigned char)buf[0])) {
      static const int pc[7] = {9, 11, 0, 2, 4, 5, 7};
      const int c = std::toupper((unsigned char)buf[0]) - 'A';
      if (c < 0 || c > 6) return;
      size_t k = 1;
      int n = pc[c];
      while (k < buf.size() && (buf[k] == '#' || buf[k] == 'b')) {
        n += buf[k] == '#' ? 1 : -1;
        k++;
      }
      if (k >= buf.size()) return;
      once(i, n + 12 * (std::atoi(buf.c_str() + k) + 1));
      return;
    }
    char* e = nullptr;
    float x = std::strtof(buf.c_str(), &e);
    if (e == buf.c_str()) return;
    while (*e == ' ') e++;
    const bool ms =
        i == kSlide || i == kAttack || i == kRelease || i == kTuneSpeed ||
        i == kPadAttack || i == kPadRelease || i == kPadLength ||
        (i >= kAutoVoiceDelay && i < kAutoVoiceDelay + kNumAutoVoices);
    if (*e == 'k' || *e == 'K' || (ms && *e == 's')) x *= 1000;
    if (i == kInputThreshold || i == kInputGate) x = -std::fabs(x);
    once(i, isInt(i) ? std::round(x) : x);
  }
  // ================================================================ when to
  // draw A mouse may report a thousand times a second. So a wish to redraw is
  // only noted, and granted 30 times a second, or 60 while something is
  // dragged. Every repaint(), the library's own included, comes through here
  void repaint() noexcept override {
    due = true;
    grant(Clock::now());
  }
  void grant(Clock::time_point now) noexcept {
    if (!due || now - lastDraw < std::chrono::milliseconds(
                                     drag >= 0 || reeling || gem >= 0 || grip ||
                                             env || wheelDrag
                                         ? 16
                                         : 33))
      return;
    due = false;
    lastDraw = now;
    UI::repaint();
  }
  // ================================================================ drawing
  // kit
  float sc() const { return getWidth() / W0; }
  static Color fade(Color c, float a) {
    c.alpha *= a;
    return c;
  }
  static Color mix(Color a, Color b, float t) {
    a.red += (b.red - a.red) * t;
    a.green += (b.green - a.green) * t;
    a.blue += (b.blue - a.blue) * t;
    return a;
  }
  void txt(float x, float y, const char* s, float size, const Color& c, int al,
           bool bold = false) {
    if (!*s) return;
    fontFaceId(bold ? f6 : f5);
    fontSize(size);
    fillColor(c);
    textAlign(al);
    text(x, y, s, nullptr);
  }
  void mid(float x, float y, const std::string& s, float size, const Color& c,
           bool bold = false) {
    txt(x, y, s.c_str(), size, c, ALIGN_CENTER | ALIGN_MIDDLE, bold);
  }
  void rr(const Box& b, float r, const Color& c) {
    beginPath();
    roundedRect(b.x, b.y, b.w, b.h, r);
    fillColor(c);
    fill();
  }
  void ring(const Box& b, float r, const Color& c, float w = 1) {
    beginPath();
    roundedRect(b.x + w / 2, b.y + w / 2, b.w - w, b.h - w, r);
    strokeColor(c);
    strokeWidth(w);
    stroke();
  }
  void dot(float x, float y, float r, const Color& c) {
    beginPath();
    circle(x, y, r);
    fillColor(c);
    fill();
  }
  void line(float a, float b, float c, float d, const Color& k, float w) {
    beginPath();
    moveTo(a, b);
    lineTo(c, d);
    strokeColor(k);
    strokeWidth(w);
    lineCap(ROUND);
    stroke();
    lineCap(BUTT);
  }
  void tri(float x, float y, float s, bool up, const Color& c) {
    const float d = up ? -s : s;
    beginPath();
    moveTo(x - s, y - d * .55f);
    lineTo(x + s, y - d * .55f);
    lineTo(x, y + d * .65f);
    closePath();
    fillColor(c);
    fill();
  }
  // a panel: its colour washes down from the top, where its picture and its
  // name are. ground: only that much of it is painted, the caller does the rest
  enum Icon { MIC, FORK, PIANO, CHORD, HARM, SPACE, PADI, FX, OUT };
  void panel(const Box& b, Icon ic, const char* name, const Color& c,
             float on = 1, float ground = 0) {
    beginPath();
    roundedRect(b.x, b.y, b.w, ground ? ground + 9 : b.h, 9);
    fillPaint(linearGradient(b.x, b.y, b.x, b.y + 70,
                             mix(kPanel, c, .20f * on + .04f), kPanel));
    fill();
    ring(b, 9, mix(kEdge, c, .22f));
    beginPath();
    roundedRect(b.x + 10, b.y, b.w - 20, 2.5f, 1.2f);
    fillColor(fade(c, on > .5f ? .95f : .35f));
    fill();
    const float x = b.x + 22, y = b.y + 18;
    const Color k = on > .5f ? c : kDim;
    strokeColor(k);
    strokeWidth(1.8f);
    switch (ic) {
      case MIC:
        beginPath();
        roundedRect(x - 3.5f, y - 8, 7, 11, 3.5f);
        fillColor(k);
        fill();
        beginPath();
        arc(x, y - 1, 6.5f, .1f, (float)M_PI - .1f, CW);
        moveTo(x, y + 6);
        lineTo(x, y + 9);
        stroke();
        break;
      case FORK:
        beginPath();
        moveTo(x - 5, y - 9);
        lineTo(x - 5, y - 3);
        arc(x, y - 3, 5, (float)M_PI, 0, CCW);
        lineTo(x + 5, y - 9);
        moveTo(x, y + 2);
        lineTo(x, y + 9);
        stroke();
        break;
      case PIANO:
        beginPath();
        roundedRect(x - 9, y - 7, 18, 14, 2);
        fillColor(k);
        fill();
        for (int i = 0; i < 3; i++) {
          beginPath();
          rect(x - 6.3f + i * 5, y - 7, 2.6f, 8);
          fillColor(kPanel);
          fill();
        }
        break;
      case CHORD:
        for (int i = 0; i < 3; i++) dot(x, y - 6 + i * 6, 2.7f, k);
        break;
      case HARM:
        dot(x - 5, y + 3, 3.2f, k);
        beginPath();
        moveTo(x + 5, y - 9);
        lineTo(x + 10, y - 4);
        lineTo(x + 5, y + 1);
        lineTo(x, y - 4);
        closePath();
        fillColor(k);
        fill();
        break;
      case SPACE:
        beginPath();
        for (int i = -8; i <= 8; i++) {
          const float u = i / 8.f;
          i == -8 ? moveTo(x + u * 9, y - 8)
                  : lineTo(x + u * 9, y + 7 - u * u * 15);
        }
        stroke();
        break;
      case PADI:
        beginPath();
        roundedRect(x - 8, y - 5, 9, 9, 2);
        fillColor(k);
        fill();
        line(x + 3, y - .5f, x + 10, y - .5f, k, 2);
        break;
      case FX:
        for (int i = 0; i < 3; i++) {
          const float q = x - 6 + i * 6;
          line(q, y - 8, q, y + 8, fade(k, .55f), 1.6f);
          dot(q, y + (i == 1 ? -3 : i == 0 ? 3 : 1), 2.8f, k);
        }
        break;
      case OUT:
        beginPath();
        moveTo(x - 8, y - 3);
        lineTo(x - 4, y - 3);
        lineTo(x + 1, y - 8);
        lineTo(x + 1, y + 8);
        lineTo(x - 4, y + 3);
        lineTo(x - 8, y + 3);
        closePath();
        fillColor(k);
        fill();
        beginPath();
        arc(x + 1, y, 5, -.8f, .8f, CW);
        stroke();
        beginPath();
        arc(x + 1, y, 9, -.8f, .8f, CW);
        stroke();
        break;
    }
    txt(b.x + 40, y + .5f, name, 17, on > .5f ? kText : kDim,
        ALIGN_LEFT | ALIGN_MIDDLE, true);
  }
  // a cable: the way of a sound from one panel to the next. It lights up with
  // what runs through it
  float level(int i) const {
    if (!plug) return 0;
    const float m = plug->bridge().snapshot.meters[i].load(rx);
    return m < 1e-4f ? 0 : std::clamp((20 * std::log10(m) + 54) / 54, 0.f, 1.f);
  }
  void cable(std::initializer_list<float> p, const Color& c, float lv) {
    const float* q = p.begin();
    const int n = (int)p.size() / 2;
    for (int pass = 0; pass < 2; pass++) {
      beginPath();
      moveTo(q[0], q[1]);
      for (int i = 1; i < n - 1; i++)
        arcTo(q[2 * i], q[2 * i + 1], q[2 * i + 2], q[2 * i + 3], 5);
      lineTo(q[2 * n - 2], q[2 * n - 1]);
      strokeColor(pass ? mix(mix(kLine, c, .45f), c, lv) : fade(c, .28f * lv));
      strokeWidth(pass ? 2.4f : 8);
      stroke();
    }
    const float dx = q[2 * n - 2] - q[2 * n - 4],
                dy = q[2 * n - 1] - q[2 * n - 3],
                L = std::max(std::hypot(dx, dy), 1e-3f), ux = dx / L,
                uy = dy / L, x = q[2 * n - 2], y = q[2 * n - 1];
    beginPath();
    moveTo(x + ux * 6, y + uy * 6);
    lineTo(x - uy * 5, y + ux * 5);
    lineTo(x + uy * 5, y - ux * 5);
    closePath();
    fillColor(mix(mix(kLine, c, .6f), c, lv));
    fill();
  }
  // a rocker, like a light switch lying on its side: the pressed half sinks,
  // the other stands up and catches light
  void rocker(const Item& q) {
    const Box b = q.b;
    const bool on = v[q.p] > .5f;
    const float h = b.w / 2;
    rr({b.x - 2, b.y - 2, b.w + 4, b.h + 4}, 6, kDark);
    beginPath();
    roundedRect(b.x, b.y, b.w, b.h, 4);
    fillPaint(
        linearGradient(b.x, b.y, b.x + b.w, b.y,
                       on ? mix(kLine, kText, .22f) : mix(kDark, kPanel, .5f),
                       on ? mix(kDark, q.c, .45f) : mix(kLine, kText, .12f)));
    fill();
    beginPath();
    rect(b.x + h - .75f, b.y + 1, 1.5f, b.h - 2);
    fillColor(fade(kDark, .8f));
    fill();
    const float lx = b.x + b.w - 10;
    beginPath();
    rect(lx - 1, b.y + 6, 2.4f, b.h - 12);
    fillColor(on ? q.c : fade(kDim, .55f));
    fill();
    beginPath();
    circle(b.x + 10, b.y + b.h / 2, 3);
    strokeColor(on ? fade(kDim, .5f) : kText);
    strokeWidth(1.5f);
    stroke();
    if (hot >= 0 && &items[hot] == &q)
      ring({b.x - 2, b.y - 2, b.w + 4, b.h + 4}, 6, kLine);
    if (q.label[0]) {
      std::string l = q.label;
      if (q.p == kJustTriads && plug &&
          plug->bridge().snapshot.triad_root.load(rx) >= 0)
        l = noteName(60 + plug->bridge().snapshot.triad_root.load(rx), key(),
                     scale_(), false) +
            (plug->bridge().snapshot.triad_third.load(rx) == 4 ? "  4:5:6"
                                                             : "  10:12:15");
      txt(b.x + b.w + 10, b.y + b.h / 2 + .5f, l.c_str(), 14, on ? kText : kDim,
          ALIGN_LEFT | ALIGN_MIDDLE);
    }
  }
  bool isHot(int p) const {
    return (hot >= 0 && items[hot].p == p) || drag == p;
  }
  void knob(const Item& q) {
    const int i = q.p;
    const float r = (q.b.w - 18) / 2, cx = q.b.x + q.b.w / 2,
                cy = q.b.y + r + 6, a0 = .75f * (float)M_PI,
                a1 = 2.25f * (float)M_PI,
                u = std::clamp(toU(i, v[i]), 0.f, 1.f), u0 = neutral(i),
                a = a0 + (a1 - a0) * u, an = a0 + (a1 - a0) * u0;
    const bool lit = isHot(i) || edit == i,
               off = isStage(i) && std::fabs(u - u0) < .006f, de = dead(i);
    const Color ink = de ? fade(kDim, .5f) : q.c;
    beginPath();
    arc(cx, cy, r + 4, a0, a1, CW);
    strokeColor(kDark);
    strokeWidth(3.5f);
    stroke();
    if (std::fabs(u - u0) > .004f) {
      beginPath();
      arc(cx, cy, r + 4, std::min(an, a), std::max(an, a), CW);
      strokeColor(ink);
      strokeWidth(3.5f);
      stroke();
    }
    beginPath();
    circle(cx, cy, r - 1);
    fillPaint(
        linearGradient(cx, cy - r, cx, cy + r,
                       mix(mix(kLine, q.c, .18f), kText, lit ? .24f : .08f),
                       mix(kPanel, kLine, .35f)));
    fill();
    dot(cx, cy, r - 5, mix(kPanel, mix(kLine, q.c, .06f), lit ? .7f : .55f));
    line(cx + std::cos(a) * r * .36f, cy + std::sin(a) * r * .36f,
         cx + std::cos(a) * (r - 5), cy + std::sin(a) * (r - 5),
         off || de ? kDim : kText, r < 17 ? 2.4f : 3);
    // what the compressor and the de-esser are doing right now, on their own
    // knobs
    if (plug && !de && !off && (i == kInputThreshold || i == kInputDeEss)) {
      const float g =
          std::clamp(i == kInputThreshold
                         ? plug->bridge().snapshot.compressor_db.load(rx)
                         : plug->bridge().snapshot.de_esser_db.load(rx),
                     0.f, 24.f) /
          24;
      if (g > .01f) {
        beginPath();
        arc(cx, cy, r + 8.5f, a1 - (a1 - a0) * g, a1, CW);
        strokeColor(kText);
        strokeWidth(2);
        stroke();
      }
    }
    if (i == kChordLowPass && plug &&
        plug->bridge().snapshot.wheel.load(rx) > .004f) {
      const float f = v[i] * std::exp2(plug->bridge().snapshot.wheel.load(rx) *
                                       std::log2(250 / v[i])),
                  w = a0 + (a1 - a0) *
                               std::clamp(toU(i, std::max(f, 300.f)), 0.f, 1.f);
      dot(cx + std::cos(w) * (r + 4), cy + std::sin(w) * (r + 4), 4, kText);
    }
    if (i == kSlide)
      dot(cx + std::cos(a0) * (r + 4), cy + std::sin(a0) * (r + 4), 4,
          v[i] < 10 ? kLive : kLine);
    // the name, or while you touch it the value, or while you type what you
    // typed
    const float y = cy + r + 15;
    if (edit == i) {
      typing({cx - 34, y - 10, 68, 20});
      return;
    }
    if (lit) {
      mid(cx, y, show(i), 14, kText, true);
      return;
    }
    if (isDrive(i)) {
      static const char* n[3] = {"Tape drive", "Tube drive", "Clip drive"};
      int m = (int)std::lround(v[modelFor(i)]);
      if (hot >= 0 && items[hot].p == modelFor(i)) m = hotSeg;
      mid(cx, y, n[std::clamp(m, 0, 2)], 14, kDim);
      return;
    }
    mid(cx, y, q.label, 14, kDim);
  }
  void typing(const Box& b) {
    rr(b, 4, kText);
    const std::string s = buf.empty() ? show(edit) : buf;
    mid(b.x + b.w / 2, b.y + b.h / 2, s, 14,
        buf.empty() ? fade(kDark, .45f) : kDark, true);
  }
  std::vector<std::string> names(int p) const {
    switch (p) {
      case kTuneTarget:
        return {"To the scale", "To held keys"};
      case kPadNotes:
        return {"Keeps its chord", "Follows the keys"};
      case kSlideLimit:
        return {"1", "2", "Step", "5", "12", "\xE2\x88\x9E"};
      case kWheelOrder:
        return {"5ths", "Semitones"};
      default:
        return {"1", "2", "3"};
    }
  }
  float segW(int p, int k, float w) const {
    if (p == kSlideLimit) {
      static const float q[6] = {.13f, .13f, .26f, .13f, .18f, .17f};
      return q[k] * w;
    }
    if (p == kWheelOrder) return w * (k ? .62f : .38f);
    return w / names(p).size();
  }
  static int segVal(int p, int k) { return p == kCopies ? k + 1 : k; }
  void seg(const Item& q) {
    const auto n = names(q.p);
    const bool lk = locked(q.p), de = lk || dead(q.p);
    rr(q.b, 5, kDark);
    float x = q.b.x;
    for (size_t k = 0; k < n.size(); k++) {
      const float w = segW(q.p, (int)k, q.b.w);
      const Box c{x + 2, q.b.y + 2, w - 4, q.b.h - 4};
      x += w;
      const bool on = lk ? k == 2
                         : segVal(q.p, (int)k) == (int)std::lround(v[q.p]),
                 h = hot >= 0 && items[hot].p == q.p && hotSeg == (int)k && !lk;
      if (on)
        rr(c, 4, de ? kLine : q.c);
      else if (h)
        rr(c, 4, kEdge);
      mid(c.x + c.w / 2, c.y + c.h / 2 + .5f, n[k], 14,
          on   ? kDark
          : de ? fade(kDim, .5f)
               : kDim,
          on);
    }
    if (q.label[0]) {
      const Color c = de ? fade(kDim, .55f) : kDim;
      mid(q.b.x + q.b.w / 2, q.b.y - 12, q.label, 13, c);
      if (q.p == kSlideLimit) {
        static const char* t[6] = {
            "1 semitone", "2 semitones", "one step of the scale",
            "a fourth",   "an octave",   "any distance"};
        mid(q.b.x + q.b.w / 2, q.b.y + q.b.h + 13,
            t[std::clamp((int)std::lround(v[q.p]), 0, 5)], 13, c);
      }
    }
  }
  void step(const Item& q) {
    const Box b = q.b;
    const bool h = hot >= 0 && items[hot].p == q.p;
    const std::string s = show(q.p);
    rr(b, 6, kDark);
    if (s != "0") ring(b, 6, fade(q.c, .7f), 1.5f);
    if (edit == q.p)
      typing({b.x + 34, b.y + 4, b.w - 68, b.h - 8});
    else
      mid(b.x + b.w / 2, b.y + b.h / 2 + .5f, s, 22, s == "0" ? kDim : q.c,
          true);
    for (int k = 0; k < 2; k++) {
      const float x = k ? b.x + b.w - 19 : b.x + 19, y = b.y + b.h / 2;
      const Color c = h && hotSeg == k ? kText : kDim;
      line(x - 6, y, x + 6, y, c, 2.4f);
      if (k) line(x, y - 6, x, y + 6, c, 2.4f);
    }
    txt(b.x + 2, b.y - 13, q.label, 14, kDim, ALIGN_LEFT | ALIGN_MIDDLE);
  }
  void cell(const Item& q) {
    const bool lit = isHot(q.p);
    const float y = q.b.y + q.b.h / 2;
    if (edit == q.p) {
      typing(q.b);
      return;
    }
    if (lit) rr(q.b, 4, kEdge);
    if (q.label[0]) {
      const float a = dead(q.p) && !lit ? .5f : 1;
      txt(q.b.x + 6, y, q.label, 13, fade(kDim, a), ALIGN_LEFT | ALIGN_MIDDLE);
      txt(q.b.x + q.b.w - 6, y, show(q.p).c_str(), 14, fade(kText, a),
          ALIGN_RIGHT | ALIGN_MIDDLE, true);
    } else
      mid(q.b.x + q.b.w / 2, y, show(q.p), 13,
          lit         ? kText
          : dead(q.p) ? fade(kDim, .5f)
                      : fade(kDim, .85f));
  }
  void send(const Item& q) {
    const float cx = q.b.x + q.b.w / 2, cy = q.b.y + q.b.h / 2,
                a0 = .75f * (float)M_PI, a1 = 2.25f * (float)M_PI,
                a = a0 + (a1 - a0) * toU(q.p, v[q.p]);
    const bool lit = isHot(q.p);
    beginPath();
    arc(cx, cy, 9, a0, a1, CW);
    strokeColor(kDark);
    strokeWidth(3);
    stroke();
    if (v[q.p] > .5f) {
      beginPath();
      arc(cx, cy, 9, a0, a, CW);
      strokeColor(q.c);
      strokeWidth(3);
      stroke();
    }
    dot(cx, cy, 6.5f, lit ? mix(kLine, kText, .25f) : kLine);
    line(cx + std::cos(a) * 1.5f, cy + std::sin(a) * 1.5f,
         cx + std::cos(a) * 5.5f, cy + std::sin(a) * 5.5f,
         v[q.p] > .5f || lit ? kText : kDim, 1.8f);
  }
  // three pictures of the panorama: a bowl, a floor with straight sides, the
  // same filled with singers
  void panIcons(const Item& q) {
    rr(q.b, 5, kDark);
    for (int k = 0; k < 3; k++) {
      const Box c{q.b.x + k * 40 + 2, q.b.y + 2, 36, q.b.h - 4};
      const bool on = mode() == k,
                 h = hot >= 0 && items[hot].p == kPanMode && hotSeg == k;
      if (on)
        rr(c, 4, kText);
      else if (h)
        rr(c, 4, kEdge);
      const Color ink = on ? kDark : kDim;
      const float x = c.x + c.w / 2, t = c.y + 5, b = c.y + c.h - 4;
      beginPath();
      if (k == 0) {
        for (int i = -10; i <= 10; i++) {
          const float u = i / 10.f, px = x + u * 12, py = b - u * u * (b - t);
          i == -10 ? moveTo(px, py) : lineTo(px, py);
        }
      } else {
        moveTo(x - 12, t);
        lineTo(x - 4, b);
        lineTo(x + 4, b);
        lineTo(x + 12, t);
      }
      strokeColor(ink);
      strokeWidth(1.8f);
      stroke();
      if (k == 2)
        for (int i = 0; i < 6; i++) {
          static const float d[6][2] = {{-6, 3}, {0, 3.5f}, {6, 3},
                                        {-3, 8}, {3, 8},    {0, 12}};
          dot(x + d[i][0], t + d[i][1], 1.4f, ink);
        }
    }
  }
  // the three drives, as the curves they are: in runs sideways, out runs up
  void models(const Item& q) {
    const bool de = dead(q.p);
    for (int k = 0; k < 3; k++) {
      const Box c{q.b.x + k * 28 + 1, q.b.y, 26, q.b.h};
      const bool on = (int)std::lround(v[q.p]) == k,
                 h = hot >= 0 && items[hot].p == q.p && hotSeg == k;
      rr(c, 4, on ? (de ? kLine : q.c) : h ? kEdge : kDark);
      beginPath();
      for (int i = -12; i <= 12; i++) {
        const float x = i / 12.f;
        const float y = k == 0   ? std::tanh(2.4f * x)
                        : k == 1 ? (x > 0 ? .45f * std::tanh(4 * x)
                                          : 1.15f * x + .15f * x * x)
                                 : std::clamp(2.2f * x, -1.f, 1.f);
        const float px = c.x + 13 + x * 9,
                    py = c.y + c.h / 2 - (k == 1 ? 1.5f : 0) - y * 6;
        i == -12 ? moveTo(px, py) : lineTo(px, py);
      }
      strokeColor(on ? kDark : de ? fade(kDim, .5f) : kDim);
      strokeWidth(1.8f);
      stroke();
    }
  }
  void menuBtn(const Item& q) {
    const bool h = isHot(q.p) || menu == 100;
    rr(q.b, 6, h ? kEdge : kDark);
    const std::string s =
        scale_() ? keyName(key(), scale_()) + " " + kScales[scale_()].name
                 : kScales[0].name;
    txt(q.b.x + 9, q.b.y + q.b.h / 2 + .5f, s.c_str(), s.size() > 17 ? 13 : 15,
        kText, ALIGN_LEFT | ALIGN_MIDDLE, true);
    tri(q.b.x + q.b.w - 10, q.b.y + q.b.h / 2, 4, false, kDim);
  }
  // a fader lying down, with the level running inside it
  void fader(const Item& q) {
    const float y = q.b.y + q.b.h / 2, x0 = q.b.x + 88, w = q.b.w - 88 - 62,
                u = std::clamp(toU(q.p, v[q.p]), 0.f, 1.f);
    const bool lit = isHot(q.p);
    txt(q.b.x + 6, y, q.label, 15, lit ? kText : mix(q.c, kText, .35f),
        ALIGN_LEFT | ALIGN_MIDDLE, true);
    rr({x0, y - 5, w, 10}, 5, kDark);
    const float m = level(q.sub);
    if (m > .01f) {
      beginPath();
      roundedRect(x0 + 2, y - 3, std::max((w - 4) * m, 6.f), 6, 3);
      fillPaint(linearGradient(x0, y, x0 + w, y, fade(q.c, .35f), q.c));
      fill();
    }
    const float z = x0 + toU(q.p, 0) * w;
    beginPath();
    rect(z - .6f, y - 9, 1.2f, 18);
    fillColor(fade(kDim, .5f));
    fill();
    const float x = x0 + w * u;
    rr({x - 6, y - 10, 12, 20}, 4, lit ? kText : mix(kText, q.c, .25f));
    beginPath();
    rect(x - .8f, y - 6, 1.6f, 12);
    fillColor(kDark);
    fill();
    if (edit == q.p)
      typing({q.b.x + q.b.w - 60, y - 10, 60, 20});
    else
      txt(q.b.x + q.b.w - 4, y, show(q.p).c_str(), 14, lit ? kText : kDim,
          ALIGN_RIGHT | ALIGN_MIDDLE);
  }
  // attack and release, drawn as the loudness of one note: up, held, away. Drag
  // either corner sideways
  void envPts(int w, float& a, float& s, float& e) const {
    const Box b = envB(w);
    a = b.x + 6 +
        toU(w == 1 ? kAttack : kPadAttack, v[w == 1 ? kAttack : kPadAttack]) *
            b.w * .38f;
    s = b.x + b.w * .56f;
    e = s + 8 +
        toU(w == 1 ? kRelease : kPadRelease,
            v[w == 1 ? kRelease : kPadRelease]) *
            (b.w * .44f - 16);
  }
  int envHit(double x, double y) const {
    for (int w = 1; w <= 2; w++)
      if (envB(w).has(x, y)) {
        const Box b = envB(w);
        return w * 2 - 1 + (x > b.x + b.w * .47f);
      }
    return 0;
  }  // 1, 2: the chord's attack, release. 3, 4: the pad's
  static int envParam(int h) {
    static const int q[5] = {-1, kAttack, kRelease, kPadAttack, kPadRelease};
    return q[h];
  }
  void envelope(int w, const Color& c) {
    const Box b = envB(w);
    float a, s, e;
    envPts(w, a, s, e);
    rr(b, 6, kDark);
    const float y0 = b.y + b.h - 7, y1 = b.y + 9, x0 = b.x + 6;
    auto path = [&] {
      moveTo(x0, y0);
      for (int i = 1; i <= 12; i++) {
        const float u = i / 12.f;
        lineTo(x0 + (a - x0) * u, y0 + (y1 - y0) * (1 - std::exp(-3.5f * u)) /
                                           (1 - std::exp(-3.5f)));
      }
      lineTo(s, y1);
      for (int i = 1; i <= 14; i++) {
        const float u = i / 14.f;
        lineTo(s + (e - s) * u,
               y0 + (y1 - y0) * (std::exp(-3.5f * u) - std::exp(-3.5f)) /
                        (1 - std::exp(-3.5f)));
      }
    };
    beginPath();
    path();
    closePath();
    fillPaint(linearGradient(b.x, y1, b.x, y0, fade(c, .42f), fade(c, .05f)));
    fill();
    beginPath();
    path();
    strokeColor(c);
    strokeWidth(2);
    stroke();
    const int h = env ? env : envHit(lastX, lastY);
    dot(a, y1, h == w * 2 - 1 ? 5.5f : 4, h == w * 2 - 1 ? kText : c);
    dot(e, y0, h == w * 2 ? 5.5f : 4, h == w * 2 ? kText : c);
  }
  // ================================================================ the key
  // wheel, the tonic on top
  float place(int pc) const {
    return semi() ? (float)pc : (float)((pc * 7) % 12);
  }
  float wheelTarget() const { return -place(key()); }  // in steps of 30 degrees
  void wheel() {
    const bool de = scale_() == 0;
    const float st = (float)M_PI / 6;
    const int k = key(), s = scale_();
    dot(WX, WY, WR + 5, kDark);
    const bool lit = !de && (hotRow == -2 || wheelDrag);
    for (int pc = 0; pc < 12; pc++) {
      const bool in = de || inKey(pc), top = pc == k && !de;
      const float c = (place(pc) + wheelA) * st - (float)M_PI / 2,
                  f = (float)((pc * 7) % 12);
      beginPath();
      arc(WX, WY, WR, c - st / 2 + .012f, c + st / 2 - .012f, CW);
      arc(WX, WY, Wr, c + st / 2 - .018f, c - st / 2 + .018f, CCW);
      closePath();
      const Color h = hueOf(f);
      fillColor(de    ? mix(kPanel, h, .30f)
                : top ? hueOf(f, .86f, .12f)
                : in  ? mix(kPanel, h, lit ? .80f : .70f)
                      : mix(kDark, h, lit ? .17f : .11f));
      fill();
      const std::string n =
          in && !de
              ? noteName(60 + pc, k, s, false)
              : keyName(pc,
                        std::max(s, 1) == kCustomScale ? 1 : std::max(s, 1));
      mid(WX + std::cos(c) * (WR + Wr) / 2, WY + std::sin(c) * (WR + Wr) / 2, n,
          top  ? 21
          : in ? 17
               : 15,
          de   ? fade(kText, .55f)
          : in ? kDark
               : fade(kDim, .65f),
          !de && in);
    }
    dot(WX, WY, Wr - 3, kPanel);
    // the middle is a tuner: ivory where you sing, and the note's own colour
    // where the tuning puts you
    const float sg = plug ? plug->bridge().snapshot.singer_note.load(rx) : 0;
    const float R = Wr - 13, sp = .95f;
    beginPath();
    arc(WX, WY, R, -(float)M_PI / 2 - sp, -(float)M_PI / 2 + sp, CW);
    strokeColor(kDark);
    strokeWidth(4.5f);
    stroke();
    beginPath();
    rect(WX - 1, WY - R - 5, 2, 10);
    fillColor(kDim);
    fill();
    if (sg > 0) {
      const int jr = plug->bridge().snapshot.triad_root.load(rx),
                jt = plug->bridge().snapshot.triad_third.load(rx),
                r = v[kTuneOn] > .5f ? plug->bridge().snapshot.tuned_note.load(rx)
                                     : (int)std::lround(sg),
                ov = ((r - jr) % 12 + 12) % 12;
      const float aim = jr < 0     ? 0
                        : ov == jt ? (jt == 4 ? -13.69f : 15.64f)
                        : ov == 7  ? 1.96f
                                   : 0,
                  c = 100 * (sg - r) - aim;
      const Color h =
          hueOf((float)((((r % 12) + 12) % 12 * 7) % 12), .80f, .13f);
      auto pin = [&](float x, const Color& q, float z) {
        const float a = -(float)M_PI / 2 + sp * std::clamp(x / 60, -1.f, 1.f);
        dot(WX + std::cos(a) * R, WY + std::sin(a) * R, z, q);
      };
      if (v[kTuneOn] > .5f)
        pin(c + plug->bridge().snapshot.correction_cents.load(rx), h, 6.5f);
      pin(c, kYou, 4);
      char b[16];
      mid(WX, WY - 1, noteName(r, k, s), 32, h, true);
      std::snprintf(b, 16, "%+d", (int)std::lround(c));
      mid(WX, WY + 27, b, 15, kDim);
    } else if (s == kCustomScale)
      mid(WX, WY, hotRow == -2 ? "Add or remove" : "Click notes", 14, kDim);
  }
  // ================================================================ the stage:
  // pitch runs up, pan runs sideways
  float Y(float k) const {
    return stageB.y + stageB.h - 12 - (k - lo) / (hi - lo) * (stageB.h - 60);
  }
  float pitchAt(double y) const {
    return lo + (float)((stageB.y + stageB.h - 12 - y) / (stageB.h - 60)) *
                    (hi - lo);
  }
  float limit(float k) const {
    if (mode() == 0)
      return v[kWidth] * .01f *
             std::sqrt(std::clamp((k - 45) / 36.f, 0.f, 1.f));
    return std::clamp(v[kPanFloor] * .01f + v[kPanSlope] * .01f / 12 *
                                                std::max(k - v[kPanStart], 0.f),
                      0.f, 1.f);
  }
  // the outline from the floor up, as (pan, pitch) points
  int outline(float* p, float* k) const {
    int n = 0;
    auto add = [&](float a, float b) {
      p[n] = a;
      k[n++] = b;
    };
    const float s = v[kPanSlope] * .01f / 12, f = v[kPanFloor] * .01f,
                b = v[kPanStart], w = v[kWidth] * .01f;
    if (mode() == 0) {
      add(0, lo);
      for (int i = 0; i <= 24; i++) {
        const float u = i / 24.f;
        add(w * u, 45 + 36 * u * u);
      }
      add(w, hi);
    } else {
      add(f, lo);
      add(f, b);
      const float e = s > 1e-5f ? b + (1 - f) / s : 1e9f;
      if (e < hi) add(1, e);
      add(limit(hi), hi);
    }
    return n;
  }
  // grips: 1 = corner of the floor (pitch and floor at once), 2 = the slope, or
  // in Standard the width
  void gripAt(int g, float& k, float& p) const {
    if (g == 1) {
      k = v[kPanStart];
      p = v[kPanFloor] * .01f;
    } else if (mode() == 0) {
      k = 81;
      p = v[kWidth] * .01f;
    } else {
      k = std::min(v[kPanStart] + 30, 100.f);
      p = limit(k);
      if (p >= .999f) {
        const float s = v[kPanSlope] * .01f / 12;
        if (s > 1e-5f)
          k = std::max(
              v[kPanStart] + 3,
              std::min(k, v[kPanStart] + (1 - v[kPanFloor] * .01f) / s));
      }
    }
  }
  int gripHit(double x, double y) const {
    for (int g = 2; g >= (mode() ? 1 : 2); g--) {
      float k, p;
      gripAt(g, k, p);
      const float dx = (float)std::fabs(x - cx0) - p * half,
                  dy = (float)y - Y(k);
      if (dx * dx + dy * dy < 150) return g;
    }
    return 0;
  }
  int gemHit(double x, double y) const {
    if (plug)
      for (int i = 0; i < 3 * kNumAutoVoices; i++) {
        const auto& q = plug->bridge().snapshot.voices[96 + i];
        if (q.state.load(rx) && q.level.load(rx) > .05f) {
          const float dx = (float)x - cx0 - half * q.pan.load(rx),
                      dy = (float)y - Y(q.pitch.load(rx));
          if (dx * dx + dy * dy < 120) return i;
        }
      }
    return -1;
  }  // which diamond: voice i's copy c is i+6c
  void gemTo(double x, double y) {
    const float sg = plug->bridge().snapshot.singer_note.load(rx);
    if (v[kAutoPanRange] > .5f)
      set(AutoVoiceParameter(gem, kAutoVoicePan),
          std::round(100 * std::clamp(((float)(x - cx0) / half + gemPan) /
                                          (v[kAutoPanRange] * .01f),
                                      -1.f, 1.f)));
    if (sg <= 0) return;
    const float d = pitchAt(y) - sg;
    int best = 0;
    for (int s = -24; s <= 24; s++)
      if (std::fabs(s - d) < std::fabs(best - d) && semisAt(stepOf(s)) == s)
        best = s;
    if (std::fabs(best - d) <
        std::fabs(v[AutoVoiceParameter(gem, kAutoVoiceInterval)] - d) - .6f)
      set(AutoVoiceParameter(gem, kAutoVoiceInterval), (float)best);
  }
  void stage() {
    const Box s = stageB;
    panel(s, SPACE, "Space", kText, .6f, 70);
    const float cx = cx0;
    const int ky = key(), sca = scale_();
    const float top = Y(hi), bot = Y(lo);
    // the room is lit in the tonic's colour
    {
      const Color c = sca ? hueOf(lightA, .72f, .15f) : kLine;
      beginPath();
      roundedRect(s.x + 1, s.y + 62, s.w - 2, s.h - 63, 8);
      fillPaint(radialGradient(cx, bot + 30, 10, 430,
                               mix(kPanel, c, sca ? .30f : .21f), kPanel));
      fill();
    }
    scissor(s.x + 1, s.y + 36, s.w - 2, s.h - 38);
    for (int k = lo; k <= hi; k += 12)
      line(s.x + 52, Y(k), s.x + s.w - 10, Y(k), fade(kLine, .20f), 1);
    float op[40], ok[40];
    const int on = outline(op, ok);
    beginPath();
    moveTo(cx - 1, bot);
    for (int i = 0; i < on; i++) lineTo(cx - 1 - half * op[i], Y(ok[i]));
    for (int i = on - 1; i >= 0; i--) lineTo(cx + 1 + half * op[i], Y(ok[i]));
    closePath();
    fillColor(fade(kText, .055f));
    fill();
    if (mode() == 2) {
      for (int k = lo + 3; k < hi; k += 4) {
        const float w = half * limit(k);
        for (float x = (k / 4 % 2) ? 9 : 0; x < w - 4; x += 18) {
          dot(cx + x, Y(k), 1.2f, fade(kText, .16f));
          if (x > 0) dot(cx - x, Y(k), 1.2f, fade(kText, .16f));
        }
      }
    }
    line(cx, bot, cx, top, fade(kText, .16f), 1);
    resetScissor();
    bool dn[128] = {}, hd[128] = {}, hm[128] = {};
    if (plug)
      for (auto& q : plug->bridge().snapshot.voices) {
        const int st = q.state.load(rx), k = (int)std::lround(q.pitch.load(rx));
        if (st && st != 3 && k >= 0 && k < 128 && q.level.load(rx) > .3f)
          (st == 2 ? hd : st == 4 ? hm : dn)[k] = true;
      }
    for (int k = lo; k <= hi; k++) {
      static const bool bl[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
      const float a = Y(k + .5f), b = Y(k - .5f);
      const bool real = k >= 21;
      beginPath();
      rect(s.x + 8, a + .3f, bl[k % 12] ? 15 : 23, b - a - .6f);
      fillColor(dn[k]   ? kLive
                : hm[k] ? kHarm
                : hd[k] ? kHeld
                        : fade(bl[k % 12] ? kDark : kDim, real ? 1.f : .35f));
      fill();
      if (k % 12 == 0 && k < hi) {
        char t[4];
        std::snprintf(t, 4, "C%d", k / 12 - 1);
        txt(s.x + 35, Y(k), t, 12, kDim, ALIGN_LEFT | ALIGN_MIDDLE);
      }
    }
    mid(cx - half - 26, bot - 6, "L", 13, kDim);
    mid(cx + half + 26, bot - 6, "R", 13, kDim);
    // the outline and its grips
    const bool lit = grip || gripHit(lastX, lastY) > 0;
    for (int sgn = -1; sgn <= 1; sgn += 2) {
      beginPath();
      for (int i = 0; i < on; i++) {
        const float x = cx + sgn * (1 + half * op[i]);
        i ? lineTo(x, Y(ok[i])) : moveTo(x, Y(ok[i]));
      }
      strokeColor(fade(kText, lit ? .75f : .38f));
      strokeWidth(1.6f);
      stroke();
      for (int g = mode() ? 1 : 2; g <= 2; g++) {
        float k, p;
        gripAt(g, k, p);
        const float x = cx + sgn * p * half, y = Y(k);
        if (g == 1 && p < .01f && sgn < 0) continue;
        const bool h = grip == g || (!grip && gripHit(lastX, lastY) == g);
        beginPath();
        if (g == 1)
          roundedRect(x - 4.5f, y - 4.5f, 9, 9, 2);
        else
          circle(x, y, 5);
        fillColor(h ? kText : kPanel);
        fill();
        strokeColor(h ? kText : kDim);
        strokeWidth(1.6f);
        stroke();
      }
    }
    int n = 0;
    struct Lab {
      float x, y, y0;
      bool r;
      std::string t;
      Color c;
      int k, st;
      float ax;
    };
    std::vector<Lab> labs;
    if (plug) {
      const auto now = Clock::now();
      // a slide leaves a trail, paler than the voice, that catches up with it
      for (int i = 0; i < UiSnapshot::kNumVoices; i++) {
        Trail& t = trail[i];
        const Color c = mix(t.st == 4   ? kHarm
                            : t.st >= 2 ? kHeld
                                        : kLive,
                            kDim, .55f);
        float px = 0, py = 0;
        bool have = false;
        for (int j = t.n - 1; j >= 0; j--) {
          const int q = (t.at - 1 - j + 80) % 40;
          const float age = std::chrono::duration<float>(now - t.t[q]).count();
          if (age > 1.1f) continue;
          const float x = cx + t.x[q] * half, y = Y(t.y[q]);
          if (have) {
            const float a = 1 - age / 1.1f;
            line(px, py, x, y, fade(c, .75f * a), 2 + 7 * a);
          }
          px = x;
          py = y;
          have = true;
        }
      }
      for (int pass = 0; pass < 2; pass++)
        for (auto& q : plug->bridge().snapshot.voices) {
          const int st = q.state.load(rx);
          const bool pad = st == 2 || st == 3;
          if (!st || pad != (pass == 0)) continue;
          const float lv = std::clamp(q.level.load(rx), 0.f, 1.f);
          if (lv < .02f) continue;
          n++;
          const float p = q.pitch.load(rx), pn = q.pan.load(rx);
          if (p < lo - 1 || p > hi + 1) continue;
          const float x = cx + pn * half, y = Y(p),
                      al = std::min(1.f, lv * 1.3f);
          const Color c = pad ? kHeld : st == 4 ? kHarm : kLive;
          line(cx, y, x, y, fade(c, .3f * al), 1.5f);
          beginPath();
          if (pad)
            roundedRect(x - 5.5f, y - 5.5f, 11, 11, 2.5f);
          else if (st == 4) {
            moveTo(x, y - 7.5f);
            lineTo(x + 7.5f, y);
            lineTo(x, y + 7.5f);
            lineTo(x - 7.5f, y);
            closePath();
            const int me = (int)(&q - plug->bridge().snapshot.voices) - 96,
                      on = gem >= 0 ? gem : gemHit(lastX, lastY);
            if (on >= 0 && me % kNumAutoVoices == on % kNumAutoVoices) {
              strokeColor(kText);
              strokeWidth(5);
              stroke();
            }
          } else
            circle(x, y, 6);
          if (st == 3) {
            fillColor(kPanel);
            fill();
            strokeColor(c);
            strokeWidth(2);
            stroke();
          } else {
            fillColor(fade(c, al));
            fill();
            strokeColor(kDark);
            strokeWidth(1);
            stroke();
          }
          if (lv > .25f) {
            const int k = (int)std::lround(p);
            Lab L{x,
                  y,
                  y,
                  pn >= 0,
                  noteName(k, ky, sca),
                  fade(mix(c, kText, .55f), al),
                  k,
                  st,
                  std::fabs(pn) * (al > .6f ? 1 : .01f)};
            bool dup = false;
            for (auto& o : labs)
              if (o.k == k) {
                dup = true;
                if (o.st != L.st ? L.c.alpha > o.c.alpha : L.ax > o.ax) o = L;
              }
            if (!dup) labs.push_back(L);
          }
        }
      // one name per note, on the side of its widest voice, pushed apart where
      // notes are close
      for (int side = 0; side < 2; side++) {
        std::vector<Lab*> l;
        for (auto& o : labs)
          if (o.r == (side == 1)) l.push_back(&o);
        std::sort(l.begin(), l.end(),
                  [](Lab* a, Lab* b) { return a->y < b->y; });
        for (int it = 0; it < 12; it++)
          for (size_t i = 1; i < l.size(); i++) {
            const float d = 13.5f - (l[i]->y - l[i - 1]->y);
            if (d > 0) {
              l[i]->y += d / 2;
              l[i - 1]->y -= d / 2;
            }
          }
        for (auto* o : l) {
          float x = o->x;
          for (auto* u : l)
            if (std::fabs(u->y0 - o->y) < 9)
              x = side ? std::max(x, u->x) : std::min(x, u->x);
          {
            fontFaceId(f6);
            fontSize(14);
            Rectangle<float> bb;
            textBounds(0, 0, o->t.c_str(), nullptr, bb);
            const float w = bb.getWidth() + 6;
            rr({side ? x + 9 : x - 9 - w, o->y - 7.5f, w, 15}, 3,
               fade(kPanel, .80f));
          }
          txt(x + (side ? 12 : -12), o->y, o->t.c_str(), 14, o->c,
              (side ? ALIGN_LEFT : ALIGN_RIGHT) | ALIGN_MIDDLE, true);
        }
      }
      const float sg = plug->bridge().snapshot.singer_note.load(rx);
      if (sg > lo && sg < hi) {
        const float o =
            sg + (v[kTuneOn] > .5f
                      ? plug->bridge().snapshot.correction_cents.load(rx) * .01f
                      : 0);
        dot(cx, Y(o), 5, kPanel);
        beginPath();
        circle(cx, Y(o), 5);
        strokeColor(kYou);
        strokeWidth(2.4f);
        stroke();
      }
      if (plug->bridge().snapshot.is_choosing_transpose.load(rx)) {
        mid(cx, Y(98), "Press a key: middle C is no transpose", 15, kText);
        return;
      }
      if (plug->bridge().snapshot.is_learning.load(rx)) {
        mid(cx, Y(98), "Press the lowest key of your keyboard", 15, kText);
        return;
      }
    }
    if (!n) mid(cx, Y(96), "Sing, and hold keys", 15, kDim);
  }
  // ================================================================ the pad
  bool engaged() const {
    return plug && plug->bridge().snapshot.num_blocks.load(rx)
               ? plug->bridge().snapshot.is_pad_on.load(rx) != 0
               : v[kSustain] > .5f;
  }
  static bool sure(Clock::time_point t) {
    return t.time_since_epoch().count() &&
           Clock::now() - t < std::chrono::seconds(3);
  }
  void padPanel() {
    const bool on = engaged(), h = hotRow == -3;
    panel(padB, PADI, "Pad", kHeld);
    const Box b = sustainB();
    const int n = plug ? plug->bridge().snapshot.num_pad_notes.load(rx) : 0,
              st = plug ? plug->bridge().snapshot.pad_state.load(rx) : 0;
    if (on) {
      beginPath();
      roundedRect(b.x - 12, b.y - 12, b.w + 24, b.h + 24, 18);
      fillPaint(boxGradient(b.x, b.y, b.w, b.h, 10, 14, fade(kHeld, .35f),
                            fade(kHeld, 0)));
      fill();
    }
    rr({b.x - 2, b.y - 2, b.w + 4, b.h + 4}, 9, kDark);
    beginPath();
    roundedRect(b.x, b.y + (on ? 1 : 0), b.w, b.h - (on ? 1 : 0), 7);
    fillPaint(on ? linearGradient(b.x, b.y, b.x, b.y + b.h,
                                  mix(kHeld, kDark, .16f), kHeld)
                 : linearGradient(
                       b.x, b.y, b.x, b.y + b.h,
                       mix(mix(kLine, kHeld, .25f), kText, h ? .16f : .02f),
                       mix(kPanel, mix(kLine, kHeld, .2f), h ? .7f : .5f)));
    fill();
    char t[48];
    if (!on)
      std::snprintf(t, 48, "%s",
                    plug && plug->bridge().snapshot.is_recording.load(rx)
                        ? "Recording: a catch is saved"
                        : "");
    else if (st == 1)
      std::snprintf(t, 48, "Sing a vowel");
    else if (n)
      std::snprintf(t, 48, n == 1 ? "%d note" : "%d notes", n);
    else
      std::snprintf(t, 48, "%s",
                    v[kPadNotes] > .5f ? "Play the keys" : "Play a chord");
    mid(b.x + b.w / 2, b.y + (t[0] ? 18 : 24), "Sustain", 22,
        on ? kDark : kText, true);
    if (t[0]) mid(b.x + b.w / 2, b.y + 37, t, 14, on ? kDark : kDim);
    const Box a = againB();
    const bool dn = drag == kCatchAgain;
    rr(a, 5, dn ? kHeld : on && hotRow == -4 ? kEdge : kDark);
    mid(a.x + a.w / 2, a.y + a.h / 2 + .5f, "Catch again", 14,
        dn   ? kDark
        : on ? kText
             : fade(kDim, .5f));
    if (split()) {
      const Box q = emptyB();
      char c[32];
      std::snprintf(c, 32, sure(asked) ? "Clear all?" : "%d in song",
                    plug->bridge().snapshot.num_catches.load(rx));
      rr(q, 5, sure(asked) ? kLive : hotRow == -5 ? kEdge : kDark);
      mid(q.x + q.w / 2, q.y + q.h / 2 + .5f, c, 13,
          sure(asked) ? kDark : kDim);
    }
    envelope(2, kHeld);
  }
  // ================================================================ the
  // keyboard: what arrives, what it is moved by, and the three keys that are
  // commands
  void keyboard() {
    panel(keysP, PIANO, "Keyboard", kKeys);
    const int bs = (int)std::lround(v[kCatchKey]);
    const bool ck = v[kControlKeys] > .5f,
               ln = plug && plug->bridge().snapshot.is_learning.load(rx);
    const int hd = plug ? plug->bridge().snapshot.last_key.load(rx) : -1;
    const bool fresh = keyAt.time_since_epoch().count() &&
                       Clock::now() - keyAt < std::chrono::milliseconds(1500);
    {
      const float y = 732;
      const float x = LX + 16;
      if (hd >= 0) {
        const int raw = hd & 127, cmd = raw - bs;
        const bool isCmd = ck && cmd >= 0 && cmd <= 2;
        static const char* w[3] = {"Catch", "Let go", "Transpose"};
        const Color c = fresh ? kKeys : kDim;
        if (isCmd)
          txt(x + 2, y, w[cmd], 16, c, ALIGN_LEFT | ALIGN_MIDDLE, true);
        else {
          txt(x + 2, y, noteName(raw, 0, 1).c_str(), 16, c,
              ALIGN_LEFT | ALIGN_MIDDLE, true);
          line(x + 40, y, x + 56, y, c, 2);
          tri(x + 58, y, 0, true, c);
          beginPath();
          moveTo(x + 62, y);
          lineTo(x + 55, y - 4.5f);
          lineTo(x + 55, y + 4.5f);
          closePath();
          fillColor(c);
          fill();
          txt(x + 72, y, noteName(raw + offset(), 0, 1).c_str(), 16, c,
              ALIGN_LEFT | ALIGN_MIDDLE, true);
        }
      } else
        txt(x + 2, y, "Play a key", 14, fade(kDim, .7f),
            ALIGN_LEFT | ALIGN_MIDDLE);
    }
    // the left end of a piano, whatever notes it sends: two white keys and the
    // black one between them are commands, the rest goes on to the right
    static const char* w[3] = {"Catch", "Let go", "Transpose"};
    const float X = LX + 174, T = 692;
    rr({X - 7, T - 3, 5, 82}, 2, kLine);
    scissor(X, T, 194, 76);
    for (int i : {0, 2, 3, 4, 1, 5}) {
      const bool cmd = i < 3, bl = i == 1 || i == 5, lt = ln && i == 0,
                 hit = cmd && fresh && ck && (hd & 127) == bs + i;
      const Box q = cmd      ? keyB(i)
                    : i == 5 ? Box{X + 151, T, 34, 46}
                             : Box{X + 56.f * (i - 1), T, 56, 76};
      if (bl) rr({q.x - 2, q.y - 6, q.w + 4, q.h + 8}, 4, kPanel);
      rr({q.x + (bl ? 0 : 1), q.y - 6, q.w - (bl ? 0 : 2), q.h + 6}, 4,
         lt || hit ? kKeys
         : bl      ? mix(kDark, kKeys, cmd && ck ? .22f : 0)
                   : fade(mix(kDim, kText, hotRow == -6 && i == 0 ? .6f : .25f),
                     cmd && (ck || ln) ? 1.f : .28f));
      if (!cmd) continue;
      const Color c = bl && !hit ? kText : kDark;
      mid(q.x + q.w / 2, q.y + q.h - (bl ? 12 : 14), lt ? "Press it" : w[i], 12,
          fade(c, ck || lt ? 1.f : .6f), true);
    }
    resetScissor();
    txt(LX + LW - 16, 671, ln ? "Cancel" : "Learn", 14,
        hotRow == -6 ? kText : kDim, ALIGN_RIGHT | ALIGN_MIDDLE);
  }
  // ================================================================ the
  // harmonizer: a list
  void list() {
    const bool on = v[kAutoOn] > .5f;
    panel(harmB, HARM, "Auto", kHarm, on ? 1.f : 0.f);
    int r[kNumAutoVoices];
    const int n = rows(r);
    if (n < kNumAutoVoices) {
      const Box p = plusB();
      rr(p, 5, hotRow == -7 ? kLine : kDark);
      const float x = p.x + p.w / 2, y = p.y + p.h / 2;
      line(x - 5.5f, y, x + 5.5f, y, kHarm, 2.2f);
      line(x, y - 5.5f, x, y + 5.5f, kHarm, 2.2f);
    }
    {
      const Box b = voicB();
      const Voicing* w = current();
      const bool h = hotRow == -10 || menu == 200;
      rr(b, 5, h ? kLine : kDark);
      std::string t = w ? w->name : "Voicing";
      const size_t k =
          w && w->group != "Yours" ? t.rfind(" (") : std::string::npos;
      if (k != std::string::npos) t.resize(k);
      fontFaceId(w ? f6 : f5);
      float z = 13;
      fontSize(z);
      textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
      Rectangle<float> q;
      const float tw = textBounds(0, 0, t.c_str(), nullptr, q);
      if (tw > b.w - 24)
        z = std::max(10.f, std::floor(z * (b.w - 24) / tw * 2) / 2);
      scissor(b.x, b.y, b.w - 16, b.h);
      txt(b.x + 7, b.y + b.h / 2 + .5f, t.c_str(), z, w ? kText : kDim,
          ALIGN_LEFT | ALIGN_MIDDLE, w != nullptr);
      resetScissor();
      tri(b.x + b.w - 9, b.y + b.h / 2, 3.5f, false, kDim);
    }
    if (!n) {
      mid(harmB.x + harmB.w / 2, harmB.y + 146, "Add a voice that follows you",
          14, kDim);
      return;
    }
    for (int k = 0; k < n; k++) {
      const int i = r[k];
      const Box a = partB(k, 1), p = partB(k, 2), l = partB(k, 3),
                d = partB(k, 4), m = partB(k, 5);
      auto H = [&](int q) { return hotRow == k && hotPart == q; };
      const bool lit = v[kAutoVoiceActive + i] > .5f;
      const int s = heard(i), cp = (int)std::lround(v[kAutoVoiceCopies + i]);
      const Color hc = on && lit ? kHarm : kLine;
      const float al = on && lit ? 1 : .45f;
      // its lamp
      {
        const float x = m.x + 8, y = m.y + m.h / 2;
        dot(x, y, 5, lit ? hc : kDark);
        beginPath();
        circle(x, y, 5);
        strokeColor(H(5) ? kText : lit ? hc : kLine);
        strokeWidth(1.4f);
        stroke();
      }
      // its interval, how many sing it, and which way it lies
      {
        rr(a, 5, H(1) || pop == i ? kEdge : kDark);
        if (pop == i) ring(a, 5, fade(kHarm, .8f));
        const std::string t = nameOf(s), c = cp > 1 ? std::string("\xC3\x97") +
                                                          std::to_string(cp)
                                                    : "";
        auto W = [&](const std::string& q, int f, float z) {
          if (q.empty()) return 0.f;
          fontFaceId(f);
          fontSize(z);
          textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
          Rectangle<float> b;
          return textBounds(0, 0, q.c_str(), nullptr, b);
        };
        float z = 15, w1 = W(t, f6, z), w2 = W(c, f6, 13);
        const float room = a.w - 12 - (s ? 15 : 0) - (cp > 1 ? w2 + 4 : 0);
        if (w1 > room) {
          z *= room / w1;
          w1 = room;
        }
        float x = a.x + (a.w - (w1 + (cp > 1 ? w2 + 4 : 0) + (s ? 15 : 0))) / 2;
        const float y = a.y + a.h / 2 + .5f;
        txt(x, y, t.c_str(), z, fade(kText, al), ALIGN_LEFT | ALIGN_MIDDLE,
            true);
        x += w1;
        if (cp > 1) {
          txt(x + 4, y, c.c_str(), 13, hc, ALIGN_LEFT | ALIGN_MIDDLE, true);
          x += w2 + 4;
        }
        if (s) tri(x + 10, y - .5f, 4.5f, s > 0, hc);
      }
      const float y = p.y + p.h / 2;
      for (int q = 2; q <= 3; q++) {
        const Box b = q == 2 ? p : l;
        const int id = AutoVoiceParameter(i, q);
        const bool lt = H(q) || drag == id;
        if (edit == id) {
          typing(b);
          continue;
        }
        if (lt) {
          rr(b, 5, kEdge);
          mid(b.x + b.w / 2, y - 6, show(id), 12, kText, true);
        }
        const float yy = lt ? y + 7 : y, x0 = b.x + 7, w = b.w - 14,
                    u = toU(id, v[id]);
        beginPath();
        rect(x0, yy - 1.5f, w, 3);
        fillColor(kDark);
        fill();
        if (q == 2) {
          const float c = x0 + w / 2, x = x0 + w * u;
          beginPath();
          rect(std::min(c, x), yy - 1.5f, std::fabs(x - c), 3);
          fillColor(hc);
          fill();
          beginPath();
          rect(c - .75f, yy - 4, 1.5f, 8);
          fillColor(kDim);
          fill();
        } else {
          beginPath();
          rect(x0, yy - 1.5f, w * u, 3);
          fillColor(hc);
          fill();
        }
        dot(x0 + w * u, yy, 5, fade(kText, al));
      }
      const float x = d.x + d.w / 2;
      const Color c = H(4) ? kText : fade(kDim, .7f);
      line(x - 4, y - 4, x + 4, y + 4, c, 1.8f);
      line(x + 4, y - 4, x - 4, y + 4, c, 1.8f);
      for (int q = 1; q <= 3; q++) {
        const Box b = partB(k, q);
        mark(AutoVoiceParameter(i, q), b.x + b.w - 1, b.y + 1);
      }
      if (marked(kAutoVoiceActive + i) ||
          marked(AutoVoiceParameter(i, kAutoVoiceOn)))
        dot(m.x + 15, m.y + 5, 2.5f, kText);
    }
  }
  // ================================================================ the
  // pop-up: a reel of intervals, how many sing it, how late The reel counts
  // steps of the scale, or semitones in Chromatic. The one in the middle sounds
  static constexpr float TURN = .42f, RAD = 80;
  // The steps: in a scale of seven notes a 3rd is a 3rd, whatever the key makes
  // of it. In any other the notes themselves are counted, from the tonic up and
  // down, two octaves each way; in Chromatic those are the semitones
  int notes() const { return (int)std::bitset<32>(mask() & 0xFFF).count(); }
  bool seven() const { return notes() == 7; }
  int reach() const { return seven() ? 14 : 2 * notes(); }
  int semisAt(int step) const {
    const int a = std::abs(step), g = step < 0 ? -1 : 1;
    if (seven()) return g * semisOf(a);
    const int n = notes();
    int b[12], k = 0;
    for (int q = 0; q < 12; q++)
      if (mask() >> q & 1) b[k++] = q;
    const int i = a % n;
    return g * (a / n * 12 + (i ? (g > 0 ? b[i] : 12 - b[n - i]) : 0));
  }
  int stepOf(int semis) const {
    if (seven()) return (semis < 0 ? -1 : 1) * genOf(semis);
    int best = 0;
    for (int a = 0; a <= reach(); a++)
      for (int st : {a, -a})
        if (std::abs(semisAt(st) - semis) < std::abs(semisAt(best) - semis))
          best = st;
    return best;
  }
  int heard(int voice) const {
    return semisAt(stepOf(
        (int)std::lround(v[AutoVoiceParameter(voice, kAutoVoiceInterval)])));
  }
  std::string nameOf(int semis) const { return intervalName(semis, seven()); }
  int kind() const { return mask(); }
  float reelTarget() const {
    return pop < 0 ? 0
                   : (float)stepOf((int)std::lround(
                         v[AutoVoiceParameter(pop, kAutoVoiceInterval)]));
  }
  void reelTo(int step) {
    step = std::clamp(step, -reach(), reach());
    if (step != (int)reelTarget())
      set(AutoVoiceParameter(pop, kAutoVoiceInterval), (float)semisAt(step));
  }
  bool free() const {
    return !held && drag < 0 && gem < 0 && !grip && !env && !wheelDrag &&
           !reeling && edit < 0 && menu < 0;
  }
  void show(int voice, bool wait) {
    pop = voice;
    reelKind = kind();
    reel = reelTarget();
    leftAt = {};
    popWait = wait;
    repaint();
  }  // wait: stay until the mouse has been here once
  void shut() {
    if (pop < 0) return;
    if (edit == kAutoVoiceDelay + pop) edit = -1;
    if (reeling) {
      reeling = false;
      editParameter(AutoVoiceParameter(pop, kAutoVoiceInterval), false);
    }
    pop = -1;
    restOn = -1;
    repaint();
  }
  int chipAt(double x, double y) const {
    if (pop >= 0 && popB().has(x, y)) return -1;
    int r[kNumAutoVoices];
    const int n = rows(r);
    for (int k = 0; k < n; k++)
      if (partB(k, 1).has(x, y)) return r[k];
    return -1;
  }
  // opens after 150 ms of rest on an interval, closes 300 ms after the mouse
  // has left both row and pop-up, and does neither during a drag
  void hover(Clock::time_point now) {
    if (pop >= 0 && v[AutoVoiceParameter(pop, kAutoVoiceOn)] < .5f) shut();
    if (!free()) return;
    const int c = chipAt(lastX, lastY);
    if (c != mute) mute = -1;
    if (c != restOn) {
      restOn = c;
      restAt = now;
      restX = lastX;
      restY = lastY;
    } else if (c >= 0 && c != pop && c != mute) {
      if (std::hypot(lastX - restX, lastY - restY) > 3) {
        restAt = now;
        restX = lastX;
        restY = lastY;
      } else if (now - restAt >= std::chrono::milliseconds(150))
        show(c, false);
    }
    if (pop >= 0) {
      if (popB().has(lastX, lastY) || rowB(rowOf(pop)).has(lastX, lastY)) {
        popWait = false;
        leftAt = {};
      } else if (!popWait) {
        if (!leftAt.time_since_epoch().count())
          leftAt = now;
        else if (now - leftAt >= std::chrono::milliseconds(300))
          shut();
      }
    }
  }
  bool settleReel() {
    if (pop < 0) return false;
    if (reelKind != kind()) {
      reelKind = kind();
      reel = reelFrom = reelTarget();
      reelY = lastY;
      return true;
    }
    if (reeling) return false;
    const float d = reelTarget() - reel;
    if (d == 0) return false;
    reel = std::fabs(d) < .02f ? reelTarget() : reel + d * .35f;
    return true;
  }  // it always comes to rest on an interval
  void popUp() {
    const Box b = popB(), w = reelB(), q = copiesB(), d = lateB(),
              t = lateValB();
    const float ry = rowB(rowOf(pop)).y + 13.5f;
    rr({b.x - 3, b.y - 3, b.w + 6, b.h + 8}, 11, fade(kDark, .7f));
    rr(b, 9, kPanel);
    ring(b, 9, mix(kLine, kHarm, .55f), 1.2f);
    beginPath();
    moveTo(b.x + b.w - 1, ry - 7);
    lineTo(b.x + b.w + 7, ry);
    lineTo(b.x + b.w - 1, ry + 7);
    closePath();
    fillColor(mix(kLine, kHarm, .55f));
    fill();
    // the reel. Everything is drawn twice: in the dark, and in the lit window
    // over it
    const float cx = w.x + w.w / 2, cy = w.y + w.h / 2;
    const Box lit{w.x + 4, cy - 15, w.w - 8, 30};
    const int now = (int)std::lround(reel);
    rr(w, 7, kDark);
    for (int pass = 0; pass < 2; pass++) {
      save();
      if (pass) {
        rr(lit, 5, kHarm);
        scissor(lit.x, lit.y, lit.w, lit.h);
      } else
        scissor(w.x, w.y, w.w, w.h);
      for (int k = -3; k <= 3; k++) {
        const int st = now + k;
        if (std::abs(st) > reach()) continue;
        const float o = (st - reel) * TURN;
        if (std::fabs(o) > 1.45f) continue;
        const float z = std::cos(o), y = cy - RAD * std::sin(o);
        const int m = semisAt(st);
        const std::string n = nameOf(m);
        const float px =
            std::max(9.f, 2 * std::floor(z * 8.5f) +
                              1); /* five sizes: a letter is made anew for every
                                     size it is shown in */
        const Color c = pass ? kDark : fade(kText, .10f + .85f * z * z);
        mid(cx - (m ? 6 : 0), y + .5f, n, px, c, pass == 1);
        if (m) {
          fontFaceId(pass ? f6 : f5);
          fontSize(px);
          Rectangle<float> bb;
          const float tw = textBounds(0, 0, n.c_str(), nullptr, bb);
          tri(cx - 6 + tw / 2 + 10 * z, y, 4.5f * z, m > 0,
              pass ? kDark : fade(kHarm, .10f + .85f * z * z));
        }
      }
      restore();
    }
    if (reeling || w.has(lastX, lastY)) ring(w, 7, kLine);
    txt(q.x + 1, q.y - 12, "Copies", 13, kDim, ALIGN_LEFT | ALIGN_MIDDLE);
    rr(q, 5, kDark);
    for (int k = 0; k < 3; k++) {
      const Box c{q.x + k * q.w / 3 + 2, q.y + 2, q.w / 3 - 4, q.h - 4};
      const bool on = (int)std::lround(v[kAutoVoiceCopies + pop]) == k + 1;
      if (on)
        rr(c, 4, kHarm);
      else if (c.has(lastX, lastY))
        rr(c, 4, kEdge);
      mid(c.x + c.w / 2, c.y + c.h / 2 + .5f, std::to_string(k + 1), 14,
          on ? kDark : kDim, on);
    }
    const int id = kAutoVoiceDelay + pop;
    txt(d.x + 1, t.y + t.h / 2, "Delay", 13, kDim, ALIGN_LEFT | ALIGN_MIDDLE);
    if (edit == id)
      typing(t);
    else {
      if (t.has(lastX, lastY) && drag < 0) rr(t, 4, kEdge);
      txt(t.x + t.w - 4, t.y + t.h / 2, show(id).c_str(), 14, kText,
          ALIGN_RIGHT | ALIGN_MIDDLE, true);
    }
    const float y = d.y + d.h / 2, x0 = d.x + 6, W = d.w - 12,
                u = toU(id, v[id]);
    rr({x0, y - 2, W, 4}, 2, kDark);
    rr({x0, y - 2, std::max(W * u, 1.f), 4}, 2, kHarm);
    mark(kAutoVoiceCopies + pop, q.x + q.w + 2, q.y - 3);
    mark(id, d.x + d.w + 2, t.y - 1);
    dot(x0 + W * u, y, drag == id || d.has(lastX, lastY) ? 7 : 6, kText);
    if (v[id] > .5f && v[kAutoDelayRange] < 99.5f) {
      char c[32];
      std::snprintf(c, 32, "Sounds at %.0f ms",
                    v[id] * v[kAutoDelayRange] * .01f);
      txt(d.x + 1, d.y + d.h + 12, c, 12, kDim, ALIGN_LEFT | ALIGN_MIDDLE);
    }
  }
  // the scale menu: two columns
  Box menuB() const { return {LX + LW - 14 - 300, 346, 300, 7 * 27 + 14}; }
  // ================================================================ the
  // voicings: the built-in ones, his own, and a line to keep what the list
  // holds now
  Box voicB() const { return {harmB.x + 80, 42, 81, 22}; }
  int ownRows() const { return std::min(((int)mine.size() + 1) / 2, 5); }
  Box voicesB() const {
    return {harmB.x + harmB.w - 404, 68, 404,
            8 + 20 + 9 * 24 + (mine.empty() ? 0 : 28 + ownRows() * 24.f) + 42};
  }
  Box keepB() const {
    const Box b = voicesB();
    return {b.x + 8, b.y + b.h - 34, b.w - 16, 26};
  }
  Box voicingB(int i) const {
    const Box b = voicesB();
    const float w = (b.w - 24) / 2, y = b.y + 28;
    if (i < 16)
      return i < 4   ? Box{b.x + 8, y + i * 24, w, 23}
             : i < 7 ? Box{b.x + 8, y + 26 + i * 24, w, 23}
                     : Box{b.x + 16 + w, y + (i - 7) * 24, w, 23};
    i -= 100;
    return {b.x + 8 + (i % 2) * (w + 8),
            y + 9 * 24 + 28 + (i / 2 - below) * 24.f, w, 23};
  }  // 0-15 the built-in ones, 100 and up his own
  // -1 nothing, 999 outside, 0-15 and 100- a voicing, 1100- its cross, 900 the
  // line at the bottom
  int voicingAt(double x, double y) const {
    if (!voicesB().has(x, y)) return 999;
    if (keepB().has(x, y)) return 900;
    for (int i = 0; i < 16; i++)
      if (voicingB(i).has(x, y)) return i;
    for (int j = 2 * below;
         j < std::min(2 * (below + ownRows()), (int)mine.size()); j++) {
      const Box q = voicingB(100 + j);
      if (q.has(x, y)) return x > q.x + q.w - 24 ? 1100 + j : 100 + j;
    }
    return -1;
  }
  Voicing::Voices listed() const {
    Voicing::Voices l;
    int r[kNumAutoVoices];
    const int n = rows(r);
    for (int k = 0; k < n; k++)
      l.push_back({seven()
                       ? heard(r[k])
                       : (int)std::lround(
                             v[AutoVoiceParameter(r[k], kAutoVoiceInterval)]),
                   v[AutoVoiceParameter(r[k], kAutoVoicePan)]});
    return l;
  }
  const Voicing* current() const {
    const auto l = listed();
    const Voicing* w = Voicing::match(l);
    return w ? w : Voicing::match(l, mine);
  }
  bool leaving(int j) const {
    return going == j && Clock::now() - goingAt < std::chrono::seconds(3);
  }
  void use(const Voicing& w) {
    if (pop >= 0) shut();
    for (int k = 0; k < kNumAutoVoices; k++) {
      if (k < w.n) {
        once(AutoVoiceParameter(k, kAutoVoiceInterval), (float)w.v[k].interval);
        once(AutoVoiceParameter(k, kAutoVoicePan), (float)w.v[k].pan);
        once(kAutoVoiceActive + k, 1);
      }
      once(AutoVoiceParameter(k, kAutoVoiceOn), k < w.n ? 1.f : 0.f);
    }
    if (v[kAutoOn] < .5f) once(kAutoOn, 1);
  }
  void readMine() {
    bool ok;
    mine = loadVoicings(&ok);
    if (!ok) woe = "The voicings file cannot be read";
    below = std::clamp(below, 0,
                       std::max(0, ((int)mine.size() + 1) / 2 - ownRows()));
  }
  void keep() {
    naming = false;
    const size_t a = nm.find_first_not_of(' ');
    if (a == std::string::npos) return;
    const Voicing w =
        Voicing::of(nm.substr(a, nm.find_last_not_of(' ') - a + 1), listed());
    woe = saveVoicing(w) ? nullptr : "The voicings file cannot be written";
    readMine();
  }
  void pressVoicing(double x, double y) {
    const int s = voicingAt(x, y);
    if (naming && s != 900) {
      naming = false;
      if (s != 999) {
        repaint();
        return;
      }
    }
    woe = nullptr;
    if (s == 999)
      menu = -1;
    else if (s == 900) {
      if (!listed().empty()) {
        naming = true;
        nm.clear();
        getWindow().focus();
      }
    } else if (s >= 1100) {
      const int j = s - 1100;
      if (leaving(j)) {
        woe = removeVoicing(mine[j].name)
                  ? nullptr
                  : "The voicings file cannot be written";
        going = -1;
        readMine();
      } else {
        going = j;
        goingAt = Clock::now();
      }
    } else if (s >= 0) {
      use(s < 100 ? Voicing::table()[s] : Voicing(mine[s - 100]));
      menu = -1;
    }
    repaint();
  }
  void drawVoicings() {
    const Box b = voicesB();
    rr({b.x - 3, b.y - 3, b.w + 6, b.h + 8}, 9, fade(kDark, .7f));
    rr(b, 7, kPanel);
    ring(b, 7, mix(kLine, kHarm, .4f));
    const int h = voicingAt(lastX, lastY);
    const Voicing* now = current();
    const auto& t = Voicing::table();
    auto head = [&](int i, const char* s) {
      const Box q = voicingB(i);
      txt(q.x + 9, q.y - 10, s, 13, mix(kDim, kHarm, .5f),
          ALIGN_LEFT | ALIGN_MIDDLE, true);
    };
    head(0, "Triads");
    head(4, "7ths");
    head(7, "Others");
    if (!mine.empty()) head(100 + 2 * below, "Yours");
    auto entry = [&](int i, const Voicing& w, bool own) {
      const Box q = voicingB(i);
      const bool on =
          now && now->name == w.name && (now->group == "Yours") == own;
      if (on)
        rr(q, 4, kHarm);
      else if (h == i || h == i + 1000)
        rr(q, 4, kEdge);
      std::string n = w.name, f;
      const size_t k = own ? std::string::npos : n.rfind(" (");
      if (k != std::string::npos) {
        f = n.substr(k + 2, n.size() - k - 3);
        n.resize(k);
      }
      const bool x = own && (h == i || h == i + 1000 || leaving(i - 100));
      scissor(q.x, q.y, q.w - (x ? 26 : 4), q.h);
      txt(q.x + 9, q.y + 12, n.c_str(), 14, on ? kDark : kText,
          ALIGN_LEFT | ALIGN_MIDDLE, on);
      resetScissor();
      if (!f.empty())
        txt(q.x + q.w - 8, q.y + 12, f.c_str(), 12,
            on ? fade(kDark, .7f) : kDim, ALIGN_RIGHT | ALIGN_MIDDLE);
      if (x) {
        const float cx = q.x + q.w - 13, cy = q.y + 11.5f;
        if (leaving(i - 100)) {
          rr({q.x + q.w - 70, q.y + 2, 66, 19}, 4, kLive);
          mid(q.x + q.w - 37, cy + .5f, "Remove?", 13, kDark);
        } else {
          const Color c = h == i + 1000 ? (on ? kDark : kText)
                          : on          ? fade(kDark, .6f)
                                        : kDim;
          line(cx - 4, cy - 4, cx + 4, cy + 4, c, 1.8f);
          line(cx + 4, cy - 4, cx - 4, cy + 4, c, 1.8f);
        }
      }
    };
    for (int i = 0; i < 16; i++) entry(i, t[i], false);
    for (int j = 2 * below;
         j < std::min(2 * (below + ownRows()), (int)mine.size()); j++)
      entry(100 + j, mine[j], true);
    const Box q = keepB();
    const bool any = !listed().empty();
    if (naming) {
      rr(q, 5, kText);
      txt(q.x + 10, q.y + q.h / 2 + .5f,
          nm.empty() ? "Name, then Enter" : nm.c_str(), 14,
          nm.empty() ? fade(kDark, .45f) : kDark, ALIGN_LEFT | ALIGN_MIDDLE,
          true);
    } else {
      rr(q, 5, h == 900 && any ? kEdge : kDark);
      mid(q.x + q.w / 2, q.y + q.h / 2 + .5f,
          woe ? woe : "Save the list as a voicing", 14,
          woe   ? kLive
          : any ? kText
                : fade(kDim, .5f));
    }
  }
  int menuAt(double x, double y) const {
    const Box b = menuB();
    if (!b.has(x, y)) return 999;
    return (x > b.x + b.w / 2 ? 7 : 0) +
           std::clamp((int)((y - b.y - 7) / 27), 0, 6);
  }
  void drawMenu() {
    const Box b = menuB();
    rr({b.x - 3, b.y - 3, b.w + 6, b.h + 8}, 9, fade(kDark, .7f));
    rr(b, 7, kPanel);
    ring(b, 7, mix(kLine, kYou, .4f));
    const int h = menuAt(lastX, lastY);
    for (int i = 0; i < kNumScales; i++) {
      const Box q{b.x + 7 + (i / 7) * (b.w / 2 - 3), b.y + 7 + (i % 7) * 27.f,
                  b.w / 2 - 11, 26};
      const bool on = scale_() == i;
      if (on)
        rr(q, 4, kYou);
      else if (h == i)
        rr(q, 4, kEdge);
      txt(q.x + 9, q.y + 13.5f, kScales[i].name, 15, on ? kDark : kText,
          ALIGN_LEFT | ALIGN_MIDDLE, on);
    }
  }

 public:
  MvUI()
      : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT),
        plug(static_cast<MvPlugin*>(
            static_cast<Plugin*>(getPluginInstancePointer()))) {
    for (int i = 0; i < kNumParameters; i++)
      v[i] = hv[i] = kParameters[i].default_value;
    layout();
    readMine();
    wheelA = wheelTarget();
    lightA = (float)((key() * 7) % 12);
    loadSharedResources();
    f5 = createFontFromMemory("b5", kBarlow500, sizeof kBarlow500, false);
    f6 = createFontFromMemory("b6", kBarlow600, sizeof kBarlow600, false);
    const int fb = findFont(NANOVG_DEJAVU_SANS_TTF);
    if (fb >= 0) {
      nvgAddFallbackFontId(getContext(), f5, fb);
      nvgAddFallbackFontId(getContext(), f6, fb);
    }
    double s = getScaleFactor();
#ifdef _WIN32  // open no larger than the screen can show, with room for the \
               // host around it
    {
      const int sw = GetSystemMetrics(0), sh = GetSystemMetrics(1);
      if (sw > 200 && sh > 200) s = std::min({s, .94 * sw / W0, .86 * sh / H0});
    }
#endif
    s = std::max(s, .6);
    setGeometryConstraints((uint)(W0 * .6), (uint)(H0 * .6), true);
    if (std::fabs(s - 1) > .01) setSize((uint)(W0 * s), (uint)(H0 * s));
  }

 protected:
  void parameterChanged(uint32_t i, float x) override {
    if (i < kNumParameters) hv[i] = x;
    if (i < kNumParameters && (int)i != drag && !(IsRemembered(i) && rules())) {
      v[i] = x;
      if (i == kChordLowPass || i == kRetiredTone)
        v[kChordLowPass] = toned(v[kChordLowPass], v[kRetiredTone]);
      if (i == kPanMode) layout();
      if (i == kWheelOrder) wheelA = wheelTarget();
      repaint();
    }
  }
  void programLoaded(uint32_t p) override {
    if (p < kNumPresets) {
      for (int i = 0; i < kNumParameters; i++) v[i] = hv[i] = PresetValue(p, i);
      layout();
      repaint();
    }
  }
  // Redraw only when something visible has moved, and at most 30 times a
  // second. Silence costs nothing.
  void uiIdle() override {
#ifdef MV_DEMO  // screenshots only: MV_SET="index=value,..."
    {
      static bool did = false;
      if (!did) {
        did = true;
        if (const char* e = getenv("MV_SET")) {
          std::string t = e;
          size_t p = 0;
          while (p < t.size()) {
            const int i = std::atoi(t.c_str() + p);
            const size_t q = t.find('=', p);
            if (q == std::string::npos) break;
            if (i >= 1000)
              show((int)std::atof(t.c_str() + q + 1), true);
            else
              once(i, (float)std::atof(t.c_str() + q + 1));
            p = t.find(',', q);
            if (p == std::string::npos) break;
            p++;
          }
        }
        if (getenv("MV_TAB")) {
          tab = std::atoi(getenv("MV_TAB"));
          layout();
        }
      }
    }
#endif
    const auto now = Clock::now();
#ifdef _WIN32  // no event tells that the mouse has left the window, so it is \
               // looked for
    if (!held && lastX >= 0) {
      tagPOINT q;
      tagRECT b;
      HWND__* const w = (HWND__*)getWindow().getNativeWindowHandle();
      if (w && GetCursorPos(&q) && ScreenToClient(w, &q) &&
          GetClientRect(w, &b) &&
          (q.x < b.l || q.y < b.t || q.x >= b.r || q.y >= b.b)) {
        lastX = lastY = -1;
        hot = hotSeg = hotRow = -1;
        hotPart = 0;
        repaint();
      }
    }
#endif
    hover(now);
    grant(now);
    if (now - lastTick < std::chrono::milliseconds(33)) return;
    lastTick = now;
    bool go = follow();
    go |= settleReel();
    auto ease = [&](float& a, float t) {
      float d = t - a;
      d -= 12 * std::round(d / 12);
      if (std::fabs(d) > .003f) {
        a += d * .35f;
        if (std::fabs(d) < .02f) a = t;
        go = true;
      }
    };
    if (!wheelDrag) ease(wheelA, wheelTarget());
    ease(lightA, (float)((key() * 7) % 12));
    if (plug) {
      const int l = plug->bridge().snapshot.learned_key.exchange(-1, rx);
      if (l >= 0) {
        once(kCatchKey, (float)l);
        if (v[kControlKeys] < .5f) once(kControlKeys, 1);
      }
      const UiSnapshot& n = plug->bridge().snapshot;
      {
        const int k = n.last_key.load(rx);
        if (k != keySeen) {
          keySeen = k;
          keyAt = now;
          go = true;
        }
      }
      uint64_t h = 1469598103934665603ull;
      auto mx = [&](int q) { h = (h ^ (uint32_t)q) * 1099511628211ull; };
      for (int i = 0; i < 5; i++) mx((int)std::lround(level(i) * 60));
      mx(now - keyAt < std::chrono::milliseconds(1500));
      for (int i = 0; i < UiSnapshot::kNumVoices; i++) {
        auto& q = n.voices[i];
        const int st = q.state.load(rx);
        mx(st);
        Trail& t = trail[i];
        const float x = q.pan.load(rx), y = q.pitch.load(rx),
                    lv = q.level.load(rx);
        if (st) {
          mx((int)std::lround(y * 8));
          mx((int)std::lround(x * 150));
          mx((int)std::lround(lv * 12));
        }
        if (!st || st != t.st || lv < .05f) {
          t.n = 0;
          t.st = st;
          t.lx = x;
          t.ly = y;
        } else if (std::fabs(y - t.ly) > .12f) {
          if (t.n == 0 ||
              now - t.t[(t.at + 39) % 40] > std::chrono::milliseconds(120)) {
            t.x[t.at] = t.lx;
            t.y[t.at] = t.ly;
            t.t[t.at] = now;
            t.at = (t.at + 1) % 40;
            t.n = std::min(t.n + 1, 40);
          }
          t.x[t.at] = x;
          t.y[t.at] = y;
          t.t[t.at] = now;
          t.at = (t.at + 1) % 40;
          t.n = std::min(t.n + 1, 40);
          t.lx = x;
          t.ly = y;
        } else {
          t.lx = x;
        }
        if (t.n &&
            now - t.t[(t.at + 39) % 40] < std::chrono::milliseconds(1150))
          go = true;
      }
      const float sg = n.singer_note.load(rx);
      mx(sg > 0 ? (int)std::lround(sg * 20) : 0);
      mx((int)std::lround(n.wheel.load(rx) * 100));
      mx((int)std::lround(n.correction_cents.load(rx) / 4));
      mx((int)std::lround(n.compressor_db.load(rx) * 3));
      mx((int)std::lround(n.de_esser_db.load(rx) * 3));
      mx(n.tuned_note.load(rx));
      mx(n.is_learning.load(rx));
      mx(n.num_pad_notes.load(rx));
      mx(n.is_pad_on.load(rx));
      mx(n.pad_state.load(rx));
      mx(n.transpose.load(rx));
      mx(n.is_choosing_transpose.load(rx));
      mx(n.num_catches.load(rx));
      mx(menu == 200 && going >= 0 && leaving(going));
      mx(n.is_recording.load(rx));
      mx(sure(asked) * 2 + sure(askedAll));
      mx(moves());
      for (int i = 0; i < kNumParameters; i++)
        if (marked(i)) mx(i);
      mx(n.triad_root.load(rx) * 8 + n.triad_third.load(rx));
      if (h != seen) {
        seen = h;
        go = true;
      }
    }
    if (go) repaint();
  }
  int hitItem(double x, double y) const {
    for (size_t i = 0; i < items.size(); i++)
      if (items[i].b.has(x, y)) return (int)i;
    return -1;
  }
  // -2 the wheel, -3 sustain, -4 catch again, -5 clear, -6 learn, -7 add a
  // voice, -8 the effects tab, -9 an envelope, -10 the voicings, -11 the
  // changes in the song, 0.. a harmonizer row
  int hitArea(double x, double y, int& part) const {
    part = 0;
    const float d = (float)std::hypot(x - WX, y - WY);
    if (d > Wr - 3 && d < WR + 6) return -2;
    if (sustainB().has(x, y)) return -3;
    if (againB().has(x, y)) return -4;
    if (split() && emptyB().has(x, y)) return -5;
    if ((keyB(0).has(x, y) && !keyB(1).has(x, y)) || learnB().has(x, y))
      return -6;
    int r[kNumAutoVoices];
    const int n = rows(r);
    if (n < kNumAutoVoices && plusB().has(x, y)) return -7;
    if (voicB().has(x, y)) return -10;
    if (tabB().has(x, y)) return -8;
    if (moves() && movesB().has(x, y)) return -11;
    if (const int e = envHit(x, y)) {
      part = e;
      return -9;
    }
    for (int k = 0; k < n; k++)
      for (int q = 1; q <= 5; q++)
        if (partB(k, q).has(x, y)) {
          part = q;
          return k;
        }
    return -1;
  }
  int segAt(const Item& q, double x) const {
    if (q.k == STEP)
      return x < q.b.x + 36 ? 0 : x >= q.b.x + q.b.w - 36 ? 1 : -1;
    if (q.k == PAN) return std::clamp((int)((x - q.b.x) / 40), 0, 2);
    if (q.k == MODEL) return std::clamp((int)((x - q.b.x) / 28), 0, 2);
    const int n = (int)names(q.p).size();
    double a = q.b.x;
    for (int k = 0; k < n; k++) {
      a += segW(q.p, k, q.b.w);
      if (x < a) return k;
    }
    return n - 1;
  }
  static bool hasSeg(Kind k) {
    return k == SEG || k == PAN || k == STEP || k == MODEL;
  }
  void turnTo(int f) {
    f = ((f % 12) + 12) % 12;
    set(kKey, (float)(semi() ? f : (f * 7) % 12));
  }
  void toggleNote(int pc) {
    const int b = ((pc - key()) % 12 + 12) % 12;
    if (!b) return;
    const int m = mask() ^ (1 << b);
    once(kScaleMask, (float)m);
    if (scale_() != kCustomScale) once(kScale, kCustomScale);
    repaint();
  }
  float angle(double x, double y) const {
    return (float)(std::atan2(y - WY, x - WX) + M_PI / 2) / ((float)M_PI / 6);
  }
  bool begin(int p, double y, uint32_t time) {
    if (time - lastClick < 350 && lastHit == p) {
      once(p, kParameters[p].default_value);
      lastHit = -1;
      return true;
    }
    lastClick = time;
    lastHit = p;
    drag = p;
    lastY = y;
    dragU = toU(p, v[p]);
    editParameter(p, true);
    repaint();
    return true;
  }
  float moved = 0, pressV = 0;
  bool still = false;
  Box track{0, 0, 0, 0};
  void slideTo(double x) {
    set(drag, fromU(drag, (float)((x - track.x) / track.w)));
  }  // small sliders and faders go where you point
  bool slider(int p, const Box& t, double x, double y, uint32_t time) {
    still = false;
    if (time - lastClick < 350 && lastHit == p) return begin(p, y, time);
    begin(p, y, time);
    track = t;
    slideTo(x);
    return true;
  }
  void open(int p) {
    edit = p;
    buf.clear();
    getWindow().focus();
    repaint();
  }
  void gripEdit(bool on) {
    if (grip == 1) {
      editParameter(kPanStart, on);
      editParameter(kPanFloor, on);
    } else
      editParameter(mode() ? kPanSlope : kWidth, on);
  }
  // a press inside the pop-up
  void press(double x, double y, uint32_t time) {
    popWait = false;
    if (reelB().has(x, y)) {
      reeling = true;
      reelFrom = reel;
      reelY = y;
      moved = 0;
      editParameter(AutoVoiceParameter(pop, kAutoVoiceInterval), true);
    } else if (copiesB().has(x, y))
      once(kAutoVoiceCopies + pop,
           (float)(1 + std::clamp((int)((x - copiesB().x) / (copiesB().w / 3)),
                                  0, 2)));
    else if (lateValB().has(x, y))
      open(kAutoVoiceDelay + pop);
    else if (lateB().has(x, y)) {
      const Box d = lateB();
      slider(kAutoVoiceDelay + pop, {d.x + 6, d.y, d.w - 12, d.h}, x, y, time);
    }
    repaint();
  }
  bool onMouse(const MouseEvent& e) override {
    const double x = e.pos.getX() / sc(), y = e.pos.getY() / sc();
    lastX = x;
    if (e.button == kMouseButtonLeft) held = e.press;
    restOn = -1;
    if (e.press) {
      const bool right = e.button == kMouseButtonRight;
      if (right) {
        int part;
        if (menu < 0 && edit < 0 && hitArea(x, y, part) == -2 && scale_()) {
          const int f = (int)std::lround(angle(x, y) - wheelA);
          const int g = ((f % 12) + 12) % 12;
          toggleNote(semi() ? g : (g * 7) % 12);
          return true;
        }
        return false;
      }
      if (e.button != kMouseButtonLeft) return false;
      if (edit >= 0) typed();
      if (menu == 200) {
        pressVoicing(x, y);
        return true;
      }
      if (menu >= 0) {
        const int s = menuAt(x, y);
        if (s < kNumScales) once(kScale, (float)s);
        menu = -1;
        repaint();
        return true;
      }
      if (pop >= 0) {
        if (popB().has(x, y)) {
          press(x, y, e.time);
          return true;
        }
        if (!rowB(rowOf(pop)).has(x, y)) shut();
      }
      const int i = hitItem(x, y);
      if (i < 0) {
        if (const int d = gemHit(x, y); d >= 0) {
          const int g = d % kNumAutoVoices;
          gem = g;
          gemPan = v[AutoVoiceParameter(g, kAutoVoicePan)] * .01f *
                       v[kAutoPanRange] * .01f -
                   (float)(x - cx0) / half;
          editParameter(AutoVoiceParameter(g, kAutoVoiceInterval), true);
          editParameter(AutoVoiceParameter(g, kAutoVoicePan), true);
          return true;
        }
        if (const int g = gripHit(x, y)) {
          if (e.time - lastClick < 350 && lastHit == -100 - g) {
            if (g == 1) {
              once(kPanStart, kParameters[kPanStart].default_value);
              once(kPanFloor, 0);
            } else
              once(mode() ? kPanSlope : kWidth,
                   kParameters[mode() ? kPanSlope : kWidth].default_value);
            lastHit = -1;
            return true;
          }
          lastClick = e.time;
          lastHit = -100 - g;
          grip = g;
          gripEdit(true);
          repaint();
          return true;
        }
      }
      if (i >= 0) {
        const Item q = items[i];
        if (locked(q.p)) return true;
        switch (q.k) {
          case ROCK:
            once(q.p, v[q.p] > .5f ? 0 : 1);
            return true;
          case SEG:
            once(q.p, (float)segVal(q.p, segAt(q, x)));
            if (q.p == kWheelOrder) {
              wheelA = wheelTarget();
              repaint();
            }
            return true;
          case PAN:
          case MODEL:
            once(q.p, (float)segAt(q, x));
            return true;
          case MENU:
            menu = 100;
            repaint();
            return true;
          case STEP: {
            const int s = segAt(q, x);
            if (s < 0) {
              if (e.time - lastClick < 350 && lastHit == q.p) {
                once(q.p, 0);
                lastHit = -1;
              } else {
                lastClick = e.time;
                lastHit = q.p;
                open(q.p);
              }
            } else {
              const float t =
                  std::clamp((float)offset() + (s ? 1 : -1), -24.f, 24.f);
              if (t == v[q.p] && plug)
                plug->bridge().command.store(UiCommand::kUseTransposeKnob, rx);
              once(q.p, t);
            }
            return true;
          }
          case SEND:
            return begin(q.p, y, e.time);
          case KNOB:
            if (y > q.b.y + q.b.h - 20 && lastHit != q.p) {
              open(q.p);
              lastHit = -1;
              return true;
            }
            return begin(q.p, y, e.time);
          case CELL:
            pressV = v[q.p];
            still = true;
            return begin(q.p, y, e.time);
          case FADER: {
            const Box t{q.b.x + 88, q.b.y, q.b.w - 150, q.b.h};
            if (x > t.x + t.w + 6) {
              open(q.p);
              return true;
            }
            if (x < t.x - 10) return true;
            return slider(q.p, t, x, y, e.time);
          }
        }
      }
      int part = 0;
      const int a = hitArea(x, y, part);
      if (a == -2) {
        if (scale_() == 0) return true;
        wheelDrag = true;
        wheelFrom = wheelA;
        grabA = angle(x, y);
        moved = 0;
        editParameter(kKey, true);
        return true;
      }
      if (a == -3) {
        const bool on = engaged();
        if (plug)
          plug->bridge().command.store(on ? UiCommand::kLetGo : UiCommand::kCatch,
                                     std::memory_order_release);
        once(kSustain, on ? 0 : 1);
        return true;
      }
      if (a == -4) {
        if (!engaged()) return true;
        if (plug)
          plug->bridge().command.store(UiCommand::kCatchAgain,
                                     std::memory_order_release);
        drag = kCatchAgain;
        editParameter(kCatchAgain, true);
        set(kCatchAgain, 1);
        return true;
      }  // momentary: down while pressed
      if (a == -5) {
        if (sure(asked)) {
          plug->bridge().command.store(UiCommand::kClearPadTrack,
                                     std::memory_order_release);
          asked = {};
        } else
          asked = Clock::now();
        repaint();
        return true;
      }
      if (a == -11) {
        if (sure(askedAll)) {
          clearMoves();
          askedAll = {};
        } else
          askedAll = Clock::now();
        repaint();
        return true;
      }
      if (a == -6) {
        if (plug)
          plug->bridge().command.store(plug->bridge().snapshot.is_learning.load(rx)
                                         ? UiCommand::kStopLearning
                                         : UiCommand::kLearnCatchKey,
                                     std::memory_order_release);
        return true;
      }
      if (a == -10) {
        shut();
        woe = nullptr;
        readMine();
        going = -1;
        naming = false;
        menu = 200;
        repaint();
        return true;
      }
      if (a == -7) {
        for (int k = 0; k < kNumAutoVoices; k++)
          if (v[AutoVoiceParameter(k, kAutoVoiceOn)] < .5f) {
            static const float pn[6] = {-40, 40, -70, 70, -20, 20};
            const int d =
                (int)kParameters[AutoVoiceParameter(k, kAutoVoiceInterval)]
                    .default_value;
            once(AutoVoiceParameter(k, kAutoVoiceInterval),
                 (float)semisAt(
                     stepOf((d < 0 ? -1 : 1) *
                            semisOf(genOf(d))))); /* major or perfect: what a
                                                     6th becomes in Chromatic */
            once(AutoVoiceParameter(k, kAutoVoicePan), pn[k]);
            once(AutoVoiceParameter(k, kAutoVoiceLevel), 0);
            once(kAutoVoiceActive + k, 1);
            once(kAutoVoiceDelay + k, 0);
            once(kAutoVoiceCopies + k, 1);
            once(AutoVoiceParameter(k, kAutoVoiceOn), 1);
            if (v[kAutoOn] < .5f) once(kAutoOn, 1);
            show(k, true);
            break;
          }
        repaint();
        return true;
      }
      if (a == -8) {
        {
          const float u = (float)((x - tabB().x) / tabB().w);
          tab = u < tabX(1) ? 0 : u < tabX(2) ? 1 : 2;
        }
        layout();
        repaint();
        return true;
      }
      if (a == -9) {
        const int p = envParam(part);
        if (e.time - lastClick < 350 && lastHit == p) {
          once(p, kParameters[p].default_value);
          lastHit = -1;
          return true;
        }
        lastClick = e.time;
        lastHit = p;
        env = part;
        dragU = toU(p, v[p]);
        editParameter(p, true);
        repaint();
        return true;
      }
      if (a >= 0) {
        int r[kNumAutoVoices];
        rows(r);
        if (part == 1) {
          mute = -1;
          if (pop != r[a]) show(r[a], false);
          getWindow().focus();
        } else if (part == 5)
          once(kAutoVoiceActive + r[a],
               v[kAutoVoiceActive + r[a]] > .5f ? 0 : 1);
        else if (part == 4)
          once(AutoVoiceParameter(r[a], kAutoVoiceOn), 0);
        else {
          const Box b = partB(a, part);
          return slider(AutoVoiceParameter(r[a], part),
                        {b.x + 7, b.y, b.w - 14, b.h}, x, y, e.time);
        }
        return true;
      }
      return false;
    }
    if (reeling) {
      reeling = false;
      if (moved < 3)
        reelTo((int)std::lround(
            reel +
            std::asin(std::clamp((float)(reelB().y + reelB().h / 2 - y) / RAD,
                                 -1.f, 1.f)) /
                TURN));
      editParameter(AutoVoiceParameter(pop, kAutoVoiceInterval), false);
      repaint();
      return true;
    }  // a click turns to the interval clicked
    if (gem >= 0) {
      editParameter(AutoVoiceParameter(gem, kAutoVoiceInterval), false);
      editParameter(AutoVoiceParameter(gem, kAutoVoicePan), false);
      gem = -1;
      return true;
    }
    if (env) {
      editParameter(envParam(env), false);
      env = 0;
      repaint();
      return true;
    }
    if (grip) {
      gripEdit(false);
      grip = 0;
      repaint();
      return true;
    }
    if (wheelDrag) {
      wheelDrag = false;
      if (moved < .25f) {
        const int f = (int)std::lround(angle(x, y) - wheelFrom),
                  g = ((f % 12) + 12) % 12;
        if (scale_() == kCustomScale)
          toggleNote(semi() ? g : (g * 7) % 12);
        else
          turnTo(f);
      }
      editParameter(kKey, false);
      repaint();
      return true;
    }  // a click brings a key to the top; in a custom scale it adds or removes
    // a note
    if (drag >= 0) {
      if (drag == kCatchAgain) set(drag, 0);
      const int p = drag;
      editParameter(p, false);
      drag = -1;
      track.w = 0;
      if (still && v[p] == pressV) open(p);
      still = false;
      repaint();
      return true;
    }
    return false;
  }  // a click that did not drag: type
  bool onMotion(const MotionEvent& e) override {
    const double x = e.pos.getX() / sc(), y = e.pos.getY() / sc();
    if (drag == kCatchAgain) return true;
    if (reeling) {
      moved = std::max(moved, (float)std::fabs(y - reelY));
      reel = std::clamp(reelFrom + (float)(y - reelY) / 28, -(float)reach(),
                        (float)reach());
      if (moved >= 3) reelTo((int)std::lround(reel));
      lastX = x;
      lastY = y;
      repaint();
      return true;
    }
    const float k = (e.mod & kModifierShift) ? .0008f : .005f;
    if (gem >= 0) {
      gemTo(x, y);
      lastX = x;
      lastY = y;
      return true;
    }
    if (env) {
      const int p = envParam(env);
      dragU = std::clamp(dragU + (float)(x - lastX) * k * 1.6f, 0.f, 1.f);
      lastX = x;
      lastY = y;
      set(p, fromU(p, dragU));
      return true;
    }
    if (grip) {
      const float p = std::clamp((float)(std::fabs(x - cx0) / half), 0.f, 1.f),
                  q = pitchAt(y);
      if (grip == 1) {
        set(kPanStart, std::round(q));
        set(kPanFloor, p < .015f ? 0 : std::round(100 * p));
      } else if (mode() == 0)
        set(kWidth, std::round(100 * p));
      else if (q > v[kPanStart] + 2)
        set(kPanSlope, std::round(100 * std::max(0.f, p - v[kPanFloor] * .01f) *
                                  12 / (q - v[kPanStart])));
      lastX = x;
      lastY = y;
      repaint();
      return true;
    }
    if (wheelDrag) {
      float d = angle(x, y) - grabA;
      d -= 12 * std::round(d / 12);
      moved = std::max(moved, std::fabs(d));
      if (moved >= .25f) {
        wheelA = wheelFrom + d;
        turnTo((int)std::lround(-wheelA));
        repaint();
      }
      return true;
    }
    if (drag >= 0) {
      if (track.w > 0) {
        slideTo(x);
        lastX = x;
        lastY = y;
        return true;
      }
      if (std::fabs(lastY - y) > .5) still = false;
      dragU = std::clamp(dragU + (float)(lastY - y) * k, 0.f, 1.f);
      lastY = y;
      lastX = x;
      set(drag, fromU(drag, dragU));
      return true;
    }
    const int g = gripHit(x, y), g0 = gripHit(lastX, lastY);
    lastX = x;
    lastY = y;
    if (pop >= 0 && popB().has(x, y)) {
      hot = hotSeg = hotRow = -1;
      hotPart = 0;
      repaint();
      return false;
    }
    int part = 0;
    const int h = menu >= 0 ? -1 : hitItem(x, y),
              s = h >= 0 && hasSeg(items[h].k) ? segAt(items[h], x) : -1,
              a = menu >= 0 || h >= 0 ? -1 : hitArea(x, y, part);
    if (menu >= 0 || h != hot || s != hotSeg || a != hotRow ||
        part != hotPart || g != g0) {
      hot = h;
      hotSeg = s;
      hotRow = a;
      hotPart = part;
      repaint();
    }
    return false;
  }
  bool onScroll(const ScrollEvent& e) override {
    const double x = e.pos.getX() / sc(), y = e.pos.getY() / sc();
    if (e.delta.getY() != 0 && menu == 200) {
      const int b =
          std::clamp(below - (e.delta.getY() > 0 ? 1 : -1), 0,
                     std::max(0, ((int)mine.size() + 1) / 2 - ownRows()));
      if (b != below) {
        below = b;
        repaint();
      }
      return true;
    }
    if (e.delta.getY() == 0 || menu >= 0) return false;
    const float s = e.delta.getY() > 0 ? 1 : -1;
    if (pop >= 0 && popB().has(x, y)) {
      popWait = false;
      if (reelB().has(x, y)) {
        if (!reeling) {
          editParameter(AutoVoiceParameter(pop, kAutoVoiceInterval), true);
          reelTo((int)std::lround(reelTarget()) + (int)s);
          editParameter(AutoVoiceParameter(pop, kAutoVoiceInterval), false);
        }
      } else if (copiesB().has(x, y))
        once(kAutoVoiceCopies + pop, v[kAutoVoiceCopies + pop] + s);
      else if (drag < 0 && (lateB().has(x, y) || lateValB().has(x, y)))
        once(kAutoVoiceDelay + pop,
             std::round(v[kAutoVoiceDelay + pop] + 5 * s));
      repaint();
      return true;
    }
    int p = -1;
    const int i = hitItem(x, y);
    if (i >= 0)
      p = items[i].p;
    else {
      int part = 0;
      const int a = hitArea(x, y, part);
      if (a == -2) {
        if (scale_()) {
          editParameter(kKey, true);
          turnTo((int)place(key()) + (int)s);
          editParameter(kKey, false);
        }
        return true;
      }
      if (a == -9) p = envParam(part);
      int r[kNumAutoVoices];
      rows(r);
      if (a >= 0 && part >= 1 && part <= 3) p = AutoVoiceParameter(r[a], part);
    }
    if (p < 0 || locked(p)) return false;
    if (p >= kAutoVoices && p < kAutoVoices + 24 &&
        (p - kAutoVoices) % 4 == 1) {
      once(p, (float)semisAt(std::clamp(stepOf((int)std::lround(v[p])) + (int)s,
                                        -reach(), reach())));
      return true;
    }
    if (isInt(p)) {
      once(p, (p == kTranspose ? (float)offset() : v[p]) + s);
      if (p == kWheelOrder) {
        wheelA = wheelTarget();
        repaint();
      }
    } else {
      float u = toU(p, v[p]), st = (e.mod & kModifierShift) ? .004f : .02f,
            q = v[p];
      for (int t = 0; t < 8 && q == v[p]; t++) {
        u += s * st;
        q = fromU(p, u);
      }
      once(p, q);
    }
    return true;
  }
  bool onKeyboard(const KeyboardEvent& e) override {
    if (naming && menu == 200) {
      if (!e.press) return true;
      if (e.key == kKeyEnter || e.key == kKeyPadEnter)
        keep();
      else if (e.key == kKeyEscape)
        naming = false;
      else if (e.key == kKeyBackspace)
        while (!nm.empty()) {
          const char c = nm.back();
          nm.pop_back();
          if ((c & 0xC0) != 0x80) break;
        }
      repaint();
      return true;
    }
    if (edit < 0) {
      if (e.press && e.key == kKeyEscape && (menu >= 0 || pop >= 0)) {
        menu = -1;
        naming = false;
        shut();
        mute = chipAt(lastX, lastY);
        repaint();
        return true;
      }
      return false;
    }
    if (!e.press) return true;
    if (e.key == kKeyEnter || e.key == kKeyPadEnter)
      typed();
    else if (e.key == kKeyEscape) {
      edit = -1;
    } else if (e.key == kKeyBackspace && !buf.empty())
      buf.pop_back();
    repaint();
    return true;
  }
  bool onCharacterInput(const CharacterInputEvent& e) override {
    if (naming && menu == 200) {
      if (e.character >= 32 && e.character != 127 &&
          nm.size() + std::strlen(e.string) <= (size_t)Voicing::NAME)
        nm += e.string;
      repaint();
      return true;
    }
    if (edit < 0) return false;
    if (e.character >= 32 && e.character < 127 && buf.size() < 9) {
      buf += (char)e.character;
      repaint();
    }
    return true;
  }
  void onNanoDisplay() override {
    scale(sc(), sc());
    {
      const Paint ground = linearGradient(
          0, 0, W0, H0,
          mix(kBg, hueOf(lightA, .45f, .10f), scale_() ? .16f : 0), kBg);
      static const Box g[] = {
          {0, 0, W0, 46},     {0, 776, W0, 24},    {0, 46, 24, 730},
          {388, 46, 40, 730}, {936, 46, 40, 730},  {1296, 46, 24, 730},
          {24, 252, 364, 30}, {24, 602, 364, 30},  {428, 292, 508, 30},
          {667, 46, 30, 246}, {976, 336, 320, 30}, {976, 584, 320, 30}};
      for (const Box& b : g) {
        beginPath();
        rect(b.x, b.y, b.w, b.h);
        fillPaint(ground);
        fill();
      }
    }  // only where no panel covers it: painting the same place twice is what
    // costs
    // ---- the three columns
    {
      const char* n[3] = {"In", "Voices", "Out"};
      const float x[3] = {LX, MX, RX}, w[3] = {LW, MW, RW};
      for (int i = 0; i < 3; i++) {
        mid(x[i] + w[i] / 2, 19, n[i], 15, fade(kText, .75f), true);
        const float t = i == 1 ? 30 : 16;
        line(x[i] + 6, 19, x[i] + w[i] / 2 - t - 8, 19, fade(kLine, .5f), 1);
        line(x[i] + w[i] / 2 + t + 8, 19, x[i] + w[i] - 6, 19, fade(kLine, .5f),
             1);
      }
    }
    panel(micB, MIC, "Microphone", kYou, v[kInputEffectsOn] > .5f ? 1.f : .6f);
    {
      const float m = level(0), x = LX + 142, w = 172;
      rr({x, 48, w, 10}, 5, kDark);
      if (m > .01f) {
        beginPath();
        roundedRect(x + 2, 50, std::max((w - 4) * m, 6.f), 6, 3);
        fillPaint(linearGradient(x, 0, x + w, 0, fade(kYou, .3f), kYou));
        fill();
      }
    }
    panel(tuneB, FORK, "Tune", hueOf(lightA, .80f, .13f), v[kTuneOn] > .5f);
    wheel();
    keyboard();
    panel(chordB, CHORD, "MIDI", kLive);
    envelope(1, kLive);
    list();
    stage();
    padPanel();
    {
      const Color c = colorOf(tab);
      panel(fxB, FX, "Effects", c, v[stripOf(tab)] > .5f);
      const Box t = tabB();
      rr(t, 5, kDark);
      static const char* n[3] = {"MIDI", "Auto", "Pad"};
      for (int k = 0; k < 3; k++) {
        const Box b{t.x + tabX(k) * t.w + 2, t.y + 2,
                    (tabX(k + 1) - tabX(k)) * t.w - 4, t.h - 4};
        const bool on = tab == k;
        if (on) rr(b, 4, colorOf(k));
        mid(b.x + b.w / 2, b.y + b.h / 2 + .5f, n[k], 13,
            on ? kDark : mix(kDim, colorOf(k), .5f), on);
      }
    }
    panel(outB, OUT, "Mix", kText, .6f);
    {
      int t = -1;
      for (int k = 0; k < 4; k++)
        if (isHot(kSingerRoom + k)) t = kSingerRoom + k;
      mid(RX + RW - 28, 625, t < 0 ? "Room" : show(t), 13, t < 0 ? kDim : kText,
          t >= 0);
      txt(RX + 20, 760, "Room", 15, mix(kDim, kText, .5f),
          ALIGN_LEFT | ALIGN_MIDDLE, true);
      line(RX + 16, 746.5f, RX + RW - 16, 746.5f, fade(kLine, .35f), 1);
    }
    // ---- the way through: each arrow glows with the sound that takes it
    const float me = level(0),
                ky = plug && plug->bridge().snapshot.num_blocks.load(rx)
                         ? level(2)
                         : 0;
    cable({LX + 110, 262, LX + 110, 266}, kYou, me);
    cable({LX + LW, 440, 408, 440, 408, 72, MX - 7, 72}, kYou, me);
    cable({LX + LW, 704, 403, 704, 403, 96, MX - 7, 96}, kKeys, ky);
    cable({chordB.x + chordB.w, 72, harmB.x - 6, 72}, kYou, me);
    cable({chordB.x + 130, 302, chordB.x + 130, 306}, kLive, level(2));
    cable({harmB.x + 130, 302, harmB.x + 130, 306}, kHarm, level(3));
    cable({MX + MW, 330, RX - 7, 330}, kHeld, level(4));
    cable({MX + MW, 460, RX - 7, 460}, kLive, level(2));
    cable({MX + MW, 484, RX - 7, 484}, kHarm, level(3));
    cable({MX + MW, 700, RX - 7, 700}, kYou, level(1));
    cable({RX + 170, 346, RX + 170, 350}, kHeld, level(4));
    cable({RX + 140, 594, RX + 140, 598}, kLive, level(2));
    cable({RX + 170, 594, RX + 170, 598}, kHarm, level(3));
    cable({RX + 200, 594, RX + 200, 598}, kHeld, level(4));
    {
      const Item* a = nullptr;
      for (auto& q : items) {
        if (q.k == KNOB && isStage(q.p)) {
          if (a && std::fabs(a->b.y - q.b.y) < 2 && q.b.x > a->b.x)
            line(a->b.x + a->b.w + 1, a->b.y + 26, q.b.x - 1, q.b.y + 26,
                 fade(q.c, .28f), 1.5f);
          a = &q;
        }
      }
    }
    for (auto& q : items) switch (q.k) {
        case KNOB:
          knob(q);
          break;
        case SEG:
          seg(q);
          break;
        case ROCK:
          rocker(q);
          break;
        case CELL:
          cell(q);
          break;
        case STEP:
          step(q);
          break;
        case PAN:
          panIcons(q);
          break;
        case MODEL:
          models(q);
          break;
        case FADER:
          fader(q);
          break;
        case MENU:
          menuBtn(q);
          break;
        case SEND:
          send(q);
          break;
      }
    for (auto& q : items) {
      const Box& b = q.b;
      if (q.k == KNOB) {
        const float r = (b.w - 18) / 2 + 11;
        mark(q.p, b.x + b.w / 2 + r * .72f,
             b.y + (b.w - 18) / 2 + 6 - r * .72f);
      } else if (q.k == SEND)
        mark(q.p, b.x + b.w / 2 + 10.5f, b.y + b.h / 2 - 9);
      else if (q.k == FADER)
        mark(q.p, b.x + b.w - 58, b.y + 4);
      else
        mark(q.p, b.x + b.w + (q.k == ROCK ? 6 : 1),
             b.y + (q.k == CELL   ? 3
                    : q.k == ROCK ? 2
                                  : -2));
    }
    mark(kKey, WX + (WR + 11) * .72f, WY - (WR + 11) * .72f);
    txt(W0 - 14, H0 - 7, "Multivoicer " MV_VERSION, 11, kDim,
        ALIGN_RIGHT | ALIGN_MIDDLE);
    if (const int n = moves()) {
      char c[40];
      const bool full = plug->bridge().snapshot.is_song_full.load(rx);
      std::snprintf(c, 40,
                    sure(askedAll) ? "Clear all?"
                    : full         ? "Song memory full"
                    : n == 1       ? "%d change in song"
                                   : "%d changes in song",
                    n);
      const Box b = movesB();
      txt(b.x + b.w - 6, H0 - 7, c, 11,
          sure(askedAll) || full ? kLive
          : hotRow == -11        ? kText
                                 : kDim,
          ALIGN_RIGHT | ALIGN_MIDDLE, sure(askedAll));
    }
    if (pop >= 0) popUp();
    if (menu == 200)
      drawVoicings();
    else if (menu >= 0)
      drawMenu();
  }
  DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MvUI)
};
UI* createUI() { return new MvUI(); }
END_NAMESPACE_DISTRHO
