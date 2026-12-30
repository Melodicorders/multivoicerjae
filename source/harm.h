// Real-time vocal harmonizer core. No allocation, locks or I/O after
// construction. The microphone is cleaned and coloured first, once, and
// everything is made from the result: the singer (tuned), the chord (one voice
// per key), the harmonizer (voices at an interval from the singer) and the pad
// (a caught vowel). The last three each leave through a strip of effects of
// their own.
#pragma once
#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "dsp/delay.h"
#include "dsp/effects_strip.h"
#include "dsp/reverb.h"
// How far from the centre a note may sit, 0..1, as a function of its pitch
struct Pan {
  int mode = 0;
  float width = 0.7f, start = 45, min = 0,
        slope = 0.0208f;  // 0 standard: pitch ~ pan^2, a parabola with its tip
                          // at A2. 1 custom: a floor, then a straight line. 2
                          // choir: fills the custom shape
  float at(float k) const {
    if (mode == 0) {
      const float u = std::clamp((k - 45) / 36.f, 0.f, 1.f);
      return width * std::sqrt(u);
    }
    return std::clamp(min + slope * std::max(k - start, 0.f), 0.f, 1.f);
  }
};
struct Params {
  float attackMs = 15, releaseMs = 120, slideMs = 250;
  int maxSlide =
      5;  // slideMs: time to cover 95% of the interval; below 10 = re-attack.
          // maxSlide: 1, 2, one step of the scale, 5, 12 semitones, no limit
  Pan pan;
  int unison = 1;
  float follow = 0.45f, driftCents = 5, formantTrack = 0.08f, formantSt = 0;
  float wheel = 0;  // wheel: closes the chord's low-pass, for the hand
  float lead = 1.0f, voices = 0.9f, harm = 0.9f, harmFormant = 0;
  bool harmOn = true;
  multivoicer::EffectsSettings fx, chordFx, harmFx,
      padFx;  // fx: the microphone's
  float send[4] = {0, 0, 0, 0}, decay = 2,
        roomTone = 0.5f;  // how much of the singer, MIDI, Auto and the pad goes
                          // into the room, after the faders; the room's decay,
                          // s, and tone, 0 to 1
  // the singer: pitch = a slow line + the wobble on it. The line goes to the
  // note, by amount, at speed; the wobble is scaled apart
  bool tuneLead = false, tuneKeys = false;
  float tuneMs = 35, amount = 1, vibrato = 1, hold = 0.25f;
  int scaleMask = 0xFFF;
  bool diatonic = false;
  bool just = false;
  float refHz =
      440;  // refHz, 400 to 480: what MIDI 69 means. just: root-position triads
            // are tuned 4:5:6 or 10:12:15 above a root that stays in 12TET
  struct Iv {
    bool on = false;
    int semis = 4;
    float pan = 0, gain = 1;
    bool active = true;
    float delay = 0;
    int copies = 1;
  } iv[6];
  float rangePan = 1, rangeDelay = 1;
  bool quantize =
      false;  // voices at an interval from the singer. on: in the list. active:
              // its lamp. delay: ms, 0 to 400. copies: 1 to 3 sing it. The
              // ranges, 0 to 1, scale every pan and every delay. quantize: each
              // sings the exact note its interval names, whatever the singer's
              // own pitch. With diatonic, a scale of seven notes takes semis as
              // a generic interval (3 and 4 are both "a third"); any other
              // scale takes its own note nearest to it
  // the pad: everything is relative to the sound at the moment of the catch, so
  // the neutral setting is exactly "as caught"
  float padGain = 1, padWidth = 1, padFormant = 0, padMotion = 0.6f,
        padInMs = 120, padOutMs = 900, padLenMs = 200;
  bool padFollow = false;
};
struct Harm {
  static constexpr float MEMORY = 0.5f;  // s: a chord let go this recently is
                                         // still where the next one slides from
  static constexpr int RB = 1 << 19, RM = RB - 1, DB = 1 << 14, DM = DB - 1,
                       NM = 1024, MAXV = 48, MAXG = 20, WT = 2048, SL = 1 << 17,
                       NSL = 8, FM = 720;
  struct Mark {
    int64_t pos;
    double at;
    float T, rms, sim;
    bool v;
  };  // at: its place, between samples; pos: the sample nearest to it. sim: how
      // alike this period and the previous one are, 1 = identical
  struct Grain {
    double c;
    float L, g, phi;
    double src;
    int slot;
    bool on;
  };  // c: output time of centre, src: source position of centre
  struct Slot {
    float buf[SL];
    float at[FM], T[FM], g[FM], dev[FM];
    int n, len;
  };  // a caught vowel: its samples, and per period its place, length, gain and
      // pitch offset
  struct Voice {
    bool on, down, reused, fixed;
    int grp, uni, U, sign, key, slot, walk, dir;
    int64_t orphan, asg, child, rel;
    float panC, pan[2], from, lim, vel, relMul, env, tgt, p1, p2, pos, late,
        fix, rf, drift, glideK, gk, wpos, spot;
    double next;
    float jt, jc, jk, off;
    bool jl;
    int8_t ev;
    Grain g[MAXG];
  };  // j*: just intonation, cents: target, current, how far locked, locked.
      // off: semitones that keep a fading pad where it was when the next catch
      // changed the bend all pad voices share. ev: in the pad, 1 to 6 for the
      // copies of one automatic voice, whose sum is held even; else 0
  struct Layer {
    int jr, jm;
    int64_t jAt, jPress;
    bool jNew;
    Voice v[MAXV];
    int64_t balAt;
    double net;
    float nSm, gain, hgain;
    Pan pan;
    float mul;
  };  // mul: the pad's own width on top of the caught shape
  struct Fx {
    float gain, drift, follow, formant, bend;
    int unison;
    Pan pan;
    multivoicer::EffectsSettings fx;
    float hgain, hformant;
    multivoicer::EffectsSettings hfx;
    float wet = 0, hwet = 0;
  };  // what a layer is playing with. h: its harmonizer voices. wet: its send
      // into the room
  enum { Off, Armed, Catching, Ringing };
  float fs;
  Params p;
  float buf[RB], dec[DB], win[WT + 2];
  float dAcc, d1, d2;
  int64_t n;
  Mark mk[NM];
  int64_t nm;
  float T, Tprev, clar;
  bool voiced;
  int hop;
  float level;
  float lfFast, lfSlow, dev;
  Layer live_, pad_;
  Slot sl[NSL];
  bool live;
  int good;
  int64_t lastLive, liveStart;
  float sus;
  uint32_t rng, rng2; /* rng2: for copies of automatic voices, so that neither
                         the others nor a ringing pad hear the count change */
  Voice ld;
  Voice iv[18]; /* voice i's copy c is i+6c */
  multivoicer::Delay echo[6];
  bool seat[18], listed[18];
  float shade[18], part[6];
  struct Even {
    float want[2], got[2], g[2];
  } even[6], evenP[6];
  /* part: what each copy gets of its voice's level. even: see mix */ /* seat,
                                                                             listed,
                                                                             shade:
                                                                             a
                                                                             voice
                                                                             as
                                                                             it
                                                                             would
                                                                             be
                                                                             were
                                                                             its
                                                                             lamp
                                                                             never
                                                                             out:
                                                                             there
                                                                             at
                                                                             all,
                                                                             in
                                                                             the
                                                                             list,
                                                                             its
                                                                             envelope.
                                                                             The
                                                                             random
                                                                             numbers
                                                                             are
                                                                             shared,
                                                                             so
                                                                             a
                                                                             dark
                                                                             voice
                                                                             draws
                                                                             its
                                                                             own
                                                                             as
                                                                             long
                                                                             as
                                                                             a
                                                                             lit
                                                                             one
                                                                             would;
                                                                             else
                                                                             the
                                                                             others,
                                                                             and
                                                                             a
                                                                             ringing
                                                                             pad,
                                                                             would
                                                                             hear
                                                                             the
                                                                             lamp
                                                                           */
  multivoicer::EffectsStrip inC, chordC, harmC, caughtC, caughtH, padC,
      padS; /* padS: the pad's strip once more, for what a caught pad brought
               into the room */
  multivoicer::Reverb room_;
  float sendG[4], wetG[2], inRoom[2], last[2], cut[2];
  int cutN, tailN = -1;
  float tailOf[2];
  bool roomOn;
  float padG, peak[5]; /* loudest sample since the window last looked:
                          microphone, singer, chord, harmonizer, pad */
  int note, ivNote, lastU;
  int64_t since, ivSince;
  float slow, line_[256], corr, wob, leadOut, ivD[6], ivAt[6], spread, tw;
  bool sung, choir;
  int lineN, lineAt;
  int64_t lineT;
  double lineSum;
  uint8_t phys[128]; /* how many times each key is down: overlapping repeats in
                        a clip count twice */
  int grpN;
  float bend, bendT, gLead,
      ref; /* ref: semitones refHz lies above 440, gliding. Keys, notes and
              scales count from refHz; pitches (slow, leadOut, a key + its bend)
              from 440. ivAt: the pitch each interval voice is asked to sing
              now, without its drift */
  bool sustain, padOpen, pressedLive;
  int state, curSlot;
  int64_t t0, padOpenAt, pressAt, chordAt;
  Fx caught;
  uint32_t catches;
  float padAt, padDir, padWob;
  int leadRoot, leadThird;  // the triad the singer is tuned to
  int TMIN, TMAX;
  long detects;
  int DEC;
  float dk, r44;  // DEC: decimation of the coarse pitch search, chosen so its
                  // rate stays near 11 kHz; r44: 44100/fs
  Harm(float fs_) : fs(std::clamp(fs_, 8000.f, 384000.f)) {
    DEC = 1;
    while (DEC < 32 && fs / (DEC * 2) > 10500) DEC *= 2;
    dk = 1 - std::exp(-2 * (float)M_PI * 2707 / fs);
    r44 = 44100 / fs;
    for (auto& e : echo) e.Prepare(fs);
    room_.Prepare(fs);
    roomOn = false;
    reset();
  }
  void reset() {
    std::memset(buf, 0, sizeof buf);
    std::memset(dec, 0, sizeof dec);
    std::memset((void*)&live_, 0, sizeof live_);
    std::memset((void*)&pad_, 0, sizeof pad_);
    std::memset(sl, 0, sizeof sl);
    std::memset((void*)&ld, 0, sizeof ld);
    std::memset((void*)iv, 0, sizeof iv);
    std::memset(mk, 0, sizeof mk);
    for (int i = 0; i < WT + 2; i++)
      win[i] = 0.5f * (1 + std::cos(M_PI * std::min(i, WT) / (double)WT));
    dAcc = d1 = d2 = 0;
    n = 0;
    nm = 0;
    T = Tprev = fs / 200;
    clar = 0;
    voiced = false;
    hop = std::max(1, (int)(fs * 0.0025f / DEC)) * DEC;
    level = 0;
    lfFast = lfSlow = 0;
    dev = 0;
    live = false;
    good = 0;
    sus = 0;
    rng = 12345;
    rng2 = 54321;
    inC.Prepare(fs, 1);
    for (multivoicer::EffectsStrip* c :
         {&chordC, &harmC, &caughtC, &caughtH, &padC, &padS})
      c->Prepare(fs);
    cutN = 0;
    empty();
    cutN = 0;
    for (float& g : sendG) g = 0;
    wetG[0] = wetG[1] = 0;
    padG = 1;
    for (auto& v : peak) v = 0;
    note = ivNote = 60;
    lastU = effU();
    choir = p.pan.mode == 2;
    since = ivSince = 0;
    slow = 69;
    lineN = lineAt = 0;
    lineT = 0;
    lineSum = 0;
    corr = wob = 0;
    spread = 0;
    tw = 0;
    leadOut = 69;
    sung = false;
    for (auto& d : ivD) d = 0;
    for (auto& d : ivAt) d = 69;
    for (auto& d : seat) d = false;
    for (auto& d : part) d = 1;
    for (auto* w : {even, evenP})
      for (int i = 0; i < 6; i++) w[i] = {{0, 0}, {0, 0}, {1, 1}};
    hush();
    std::memset(phys, 0, sizeof phys);
    grpN = 0;
    lastLive = -1000000;
    liveStart = 0;
    bend = bendT = ref = 0;
    gLead = 0;
    for (Layer* y : {&live_, &pad_}) {
      y->balAt = -1;
      y->jr = -1;
      y->jAt = -1;
      y->jPress = -1000000;
      y->nSm = 1;
      y->pan = p.pan;
      y->mul = 1;
    }
    sustain = false;
    padOpen = false;
    pressedLive = false;
    state = Off;
    curSlot = -1;
    t0 = 0;
    padOpenAt = -1;
    pressAt = -1;
    chordAt = -1;
    catches = 0;
    leadRoot = -1;
    leadThird = 4;
    padAt = 0;
    padDir = 1;
    padWob = 0;
    {
      const Params now = p;
      p = Params();
      caught = liveFx();
      p = now;
    } /* as in a new engine, whatever is set, or a second export would differ
         from the first at its first catch */
    TMIN = (int)(fs / 900);
    TMAX = (int)(fs / 75);
    detects = 0;
    for (auto& m : mk) m.T = T;
    mk[0].pos = 0;
    nm = 1;
    ld.next = 0;
  }
  void hush() {
    for (auto& e : echo) e.Clear();
  }
  // the room falls silent at once, but for 5 ms in which its last value fades,
  // or it would tick
  void empty() {
    if (roomOn) {
      cut[0] = last[0];
      cut[1] = last[1];
      cutN = (int)(0.005f * fs);
    }
    roomOn = false;
    last[0] = last[1] = 0;
  }
  // Forget the singer and the keys but keep a ringing pad, for when the host
  // merely stops and restarts the audio
  void restart() {
    hush();
    empty();
    live_.jr = -1;
    live_.jAt = -1;
    leadRoot = -1;
    for (auto& x : live_.v) x.on = false;
    std::memset(phys, 0, sizeof phys);
    std::memset(buf, 0, sizeof buf);
    std::memset(dec, 0, sizeof dec);
    voiced = live = false;
    good = 0;
    for (auto& m : mk) m.v = false;
    lastLive = n - (int64_t)fs;
    if (state == Catching) state = curSlot >= 0 && anyPad() ? Ringing : Armed;
  }
  bool anyPad() const {
    for (auto& x : pad_.v)
      if (x.on && x.down && x.slot >= 0) return true;
    return false;
  }
  // The host moved the playhead. Some hosts then repeat the note-on of every
  // note already sounding, without a note-off: do not count those as a second
  // finger
  //    What delays and choruses hold from before is heard on for 5 ms, falling
  bool jumped = false;
  void jump() {
    for (auto& e : echo) e.Jump();
    for (multivoicer::EffectsStrip* c :
         {&chordC, &harmC, &caughtC, &caughtH, &padC, &padS})
      c->Jump();
    empty();
    jumped = true;
    for (auto& c : phys) c = std::min<uint8_t>(c, 1);
  }
  int effU() const {
    return p.pan.mode == 2 ? 3 : std::clamp(p.unison, 1, 3);
  }  // choir is always three to a note
  static multivoicer::EffectsSettings strip(multivoicer::EffectsSettings f) {
    f.gate_db = -80;
    f.de_ess_percent = 0;
    f.threshold_db = 0;
    f.trim = 1;
    return f;
  }  // dynamics belong to the microphone
  multivoicer::EffectsSettings chordSet() const {
    multivoicer::EffectsSettings f = strip(p.chordFx);
    if (p.wheel > 0.001f)
      f.low_pass_hz =
          f.low_pass_hz * std::exp2(p.wheel * std::log2(250 / f.low_pass_hz));
    return f;
  }
  Fx liveFx() const {
    return {p.voices,   p.driftCents,  p.follow,        p.formantSt,
            bend + ref, effU(),        p.pan,           chordSet(),
            p.harm,     p.harmFormant, strip(p.harmFx), p.send[1],
            p.send[2]};
  }
  Fx catchFx() const {
    Fx f = liveFx();
    if (f.gain <= 0) f.gain = 0.9f;
    return f;
  }  // the microphone's effects are in the caught sound already; the strips are
  // remembered. With the chord turned off, the pad takes its normal level
  Fx padFx() const {
    Fx f = caught;
    f.formant += p.padFormant;
    f.hformant += p.padFormant;
    if (p.padFollow) f.bend = bend + ref;
    return f;
  }
  float rnd() { return rnd(rng); }
  static float rnd(uint32_t& g) {
    g = g * 1664525u + 1013904223u;
    return (int32_t)g * (1.0f / 2147483648.0f);
  }
  // ---- period detection: normalized square difference, coarse at fs/4 then
  // refined
  float ncc(int64_t end, int W, int tau) const {
    float a = 0, b = 1e-9f;
    for (int i = 0; i < W; i++) {
      float x = buf[(end - i) & RM], y = buf[(end - i - tau) & RM];
      a += x * y;
      b += x * x + y * y;
    }
    return 2 * a / b;
  }
  void detect() {
    detects++;
    const int64_t dn = n / DEC - 1;
    const int lo = TMIN / DEC, hi = TMAX / DEC;
    float x[1024];
    const int W = hi;
    const int L = std::min(1024, W + hi + 4);
    for (int i = 0; i < L; i++) x[i] = dec[(dn - i) & DM];
    float r[400];
    float e0 = 0;
    for (int i = 0; i < W; i++) e0 += x[i] * x[i];
    const float rms = std::sqrt(e0 / W);
    float best = 0;
    for (int t = lo - 1; t <= hi + 1; t++) {
      int w = std::min(W, std::max(t * 2, 60));
      float a = 0, b = 1e-7f;
      for (int i = 0; i < w; i++) {
        a += x[i] * x[i + t];
        b += x[i] * x[i] + x[i + t] * x[i + t];
      }
      r[t] = 2 * a / b;
      if (t >= lo && r[t] > best) best = r[t];
    }
    level = std::max(rms, level * 0.9995f);
    bool loud = rms > 0.0022f;
    float on = voiced ? 0.62f : 0.80f;
    if (best < on || !loud) {
      voiced = false;
      clar = best;
      return;
    }
    // candidates: peaks. Prefer the shortest near-best lag; bias toward
    // continuity
    int pick = 0;
    float ps = -1;
    for (int t = lo; t <= hi; t++)
      if (r[t] >= r[t - 1] && r[t] > r[t + 1] && r[t] > 0.8f * best) {
        float s = r[t] - 0.03f * std::log2((float)t / lo) * 0.6f;
        if (voiced) {
          float d = std::fabs(std::log2(t * DEC / T));
          s -= 0.12f * std::min(d, 1.0f);
        }
        if (s > ps) {
          ps = s;
          pick = t;
        }
      }
    if (!pick) {
      voiced = false;
      return;
    }
    float rr[2 * 32 + 3];
    int c0 = pick * DEC - DEC - 1, bi = 1;
    for (int k = 0; k < 2 * DEC + 3; k++) {
      int tau = c0 + k;
      rr[k] = ncc(n - 1, std::max(tau * 2, 160), tau);
      if (k && k < 2 * DEC + 2 && rr[k] > rr[bi]) bi = k;
    }
    float a = rr[bi - 1], b = rr[bi], c = rr[bi + 1], d = a - 2 * b + c;
    float off =
        std::fabs(d) > 1e-9f ? std::clamp(0.5f * (a - c) / d, -1.f, 1.f) : 0;
    float Tn = c0 + bi + off;
    bool was = voiced;
    voiced = true;
    clar = b;
    Tprev = T;
    T = was && std::fabs(std::log2(Tn / T)) < 0.12f ? 0.5f * T + 0.5f * Tn : Tn;
    float lf = std::log2(fs / T);
    float dt = hop / fs;
    if (!was) {
      lfFast = lfSlow = lf;
    }
    lfFast += (lf - lfFast) * (1 - std::exp(-dt / 0.008f));
    lfSlow += (lf - lfSlow) * (1 - std::exp(-dt / 0.15f));
    dev = 0.04f * std::tanh((lfFast - lfSlow) / 0.04f);
  }
  // ---- analysis epochs, kept in phase with the previous one by local
  // correlation. They lie between samples: rounded to whole ones they creep
  // along a dead steady voice, always the same way, and put every voice made
  // from it out of tune the wave at p and its slope there, through a cubic
  // B-spline. It is no exact reading, but it dulls breath nearly alike wherever
  // p falls; the one in sum() dulls it most half way between two samples, and
  // marks would then lock to such places as they did to whole ones
  float tap(double p, float& d) const {
    const int64_t i = (int64_t)std::floor(p);
    const float f = (float)(p - i), a = buf[(i - 1) & RM], b = buf[i & RM],
                c = buf[(i + 1) & RM], e = buf[(i + 2) & RM],
                u = 0.5f * (c - a), v = a - 2 * b + c,
                w = 0.5f * (e - a + 3 * (b - c));
    d = u + f * (v + f * w);
    return (a + 4 * b + c) * (1 / 6.f) +
           f * (u + f * (0.5f * v + f * w * (1 / 3.f)));
  }
  // From near x on to where this period is most alike the one around a:
  // Newton's steps on their correlation. Both are read between samples, so what
  // the reading shifts depends on the fraction of each place alone and cancels
  // from mark to mark. The bias of a parabola through the correlation would add
  // up. Then a little towards the louder side, as far as the loudness in
  // marks() moves the top of the correlation: without it marks drift off the
  // pulse of a real voice. At most 0.00025 of a period, 0.43 cents while it
  // lasts
  double align(double a, double x, int64_t bp, int half, float P, double lo,
               double hi) const {
    float k = 0;
    for (int q = 0; q < 3; q++) {
      float uw = 0, uu = 1e-9f, dw = 0, du = 0, dd = 1e-9f, d, z;
      for (int i = -half; i <= half - 2; i += 2) {
        const float w = tap(a + i, z), u = tap(x + i, d);
        uw += u * w;
        uu += u * u;
        dw += d * w;
        du += d * u;
        dd += d * d;
      }
      const float g = uw / uu;
      if (g < 0.1f) break;
      x = std::clamp(x + std::clamp((dw - g * du) / (g * dd), -1.f, 1.f), lo,
                     hi);
      k = dd / uu;
    }
    if (k <= 0) return x;
    float env = 0.3f;
    for (int i = -8; i <= 8; i += 2) env += std::fabs(buf[(bp + i) & RM]);
    const float up =
        0.02f * 0.3f * 0.5f *
        (std::fabs(buf[(bp + 9) & RM]) - std::fabs(buf[(bp - 9) & RM])) /
        (env * env);
    return std::clamp(x + std::clamp(up / k, -2.5e-4f * P, 2.5e-4f * P), lo,
                      hi);
  }
  void marks() {
    Mark& m0 = mk[(nm - 1) % NM];
    float P = voiced ? T : fs * 0.005f;
    const int half = (int)(P * 0.5f);
    int R = voiced ? (int)(P * 0.15f) + 1 : 0;
    int64_t c = m0.pos + (int64_t)(P + 0.5f), bp = c;
    if (n - 1 < c + R + std::max(half, 9)) return;
    if (voiced) {
      float bs = -1e9f;
      for (int64_t j = c - R; j <= c + R; j++) {
        float a = 0, x2 = 1e-9f;
        for (int i = -half; i <= half; i += 2) {
          float u = buf[(j + i) & RM];
          a += u * buf[(m0.pos + i) & RM];
          x2 += u * u;
        }
        float s = m0.v ? a / std::sqrt(x2) : 0;
        s = m0.v ? s : std::fabs(buf[j & RM]);
        float env = 0;
        for (int i = -8; i <= 8; i += 2) env += std::fabs(buf[(j + i) & RM]);
        s = m0.v ? s * (1 + 0.02f * env / (env + 0.3f)) : s;
        if (s > bs) {
          bs = s;
          bp = j;
        }
      }
    }
    float e = 0;
    int k = 0;
    for (int i = -half; i <= half; i += 2, k++) {
      float u = buf[(bp + i) & RM];
      e += u * u;
    }
    float r = std::sqrt(e / std::max(k, 1));
    bool ok = voiced && r > 0.07f * level;
    float sm = 0;
    if (ok && m0.v) {
      float ab = 0, aa = 1e-9f, bb = 1e-9f;
      for (int i = -half; i <= half; i += 2) {
        const float u = buf[(bp + i) & RM], w = buf[(m0.pos + i) & RM];
        ab += u * w;
        aa += u * u;
        bb += w * w;
      }
      sm = ab / std::sqrt(aa * bb);
    }
    sus = std::max(r, sus * std::exp(-P / (0.30f * fs)));
    const double by = m0.at - m0.pos,
                 at = voiced && m0.v ? align(m0.at, bp + by, bp, half, P,
                                             c - R + by, c + R + by)
                                     : (double)bp;
    mk[nm % NM] = {(int64_t)std::llround(at), at, P, r, sm, ok};
    nm++;
    const bool steady = ok && r > 0.42f * sus && r > 0.12f * level;
    good = steady ? good + 1 : 0;
    if (!steady && live) {
      live = false;
      lastLive = n;
    } else if (good >= 3 && !live) {
      live = true;
      liveStart = n;
    }
  }
  // ---- the catch. Pressing Sustain keeps the next padLenMs of vowel, the
  // chord, and every effect as set at that moment.
  //      Until that stretch is complete the pad already rings on the part of
  //      this vowel sung so far, then moves over to the full catch. Pressed in
  //      a pause, it takes the vowel just finished (within 0.3 s); otherwise it
  //      waits for the next one.
  int64_t span() const {
    return (int64_t)std::min(p.padLenMs * 0.001f * fs, 0.85f * SL);
  }
  void setSustain(bool on) {
    if (on == sustain) return;
    sustain = on;
    if (!on) {
      state = Off;
      padOpen = false;
      for (auto& x : pad_.v)
        if (x.on) {
          x.down = false;
          if (x.slot < 0) x.on = false;
        }
      return;
    }
    curSlot = -1;
    pressedLive = live;
    pressAt = n;
    chordAt = -1;
    takeChord();
    if (live) {
      state = Catching;
      t0 = n;
      const int s = grab(
          std::max(n - span(), liveStart - (int64_t)(0.02f * fs)), n, 0.03f);
      if (s >= 0) give(s);
    } else if (n - lastLive < (int64_t)(0.3f * fs)) {
      const int s = grab(lastLive - span(), n, 0.04f);
      if (s >= 0) {
        give(s);
        state = Ringing;
      } else
        state = Armed;
    } else
      state = Armed;
  }
  // copy the chord as it stands: pitches mid-slide, pans, copies and loudness
  // included. Keys only: the automatic voices sing on over the pad
  void takeChord(bool late = false) {
    if (late) {
      bool any = false;
      for (auto& q : live_.v)
        if (q.on && q.down && !q.orphan) any = true;
      if (!any) return;
    } else
      take(catchFx());
    padPan();
    catches++;
    int k = 0;
    for (auto& x : pad_.v)
      if (x.on && x.down) {
        x.down = false;
        if (x.slot < 0) x.on = false;
      }
    bool any = false;
    for (const auto& q : live_.v)
      if (q.on && q.down && (!late || !q.orphan)) any = true;
    for (const auto& q : live_.v)
      if (any ? (q.on && q.down && (!late || !q.orphan))
              : (!late && q.on && !q.down && q.rel > 0 &&
                 n - q.rel < (int64_t)(0.1f * fs))) {
        Voice& x = *freeVoice(pad_);
        x = q;
        x.down = true;
        x.rel = 0;
        for (auto& g : x.g) g.on = false;
        x.env = 0;
        x.orphan = 0;
        x.relMul = 1;
        x.slot = -1;
        x.child = -1000000;
        x.next = (double)n;
        k++;
      }
    pad_.jr = live_.jr;
    pad_.jm = live_.jm;
    pad_.jNew = false;
    pad_.jAt = n + gest();
    padOpen = !k;
    padOpenAt = -1;
    pad_.nSm = std::max(k, 1);
    if (k) {
      pad_.gain = caught.gain;
      pad_.hgain = caught.hgain;
    }
  }
  void take(const Fx& f, bool kept = false) {
    if (!p.padFollow)
      for (auto& x : pad_.v)
        if (x.on && !(kept && x.down)) x.off += caught.bend - f.bend;
    caught = f;
  }
  void padPan() {
    pad_.pan = caught.pan;
    pad_.mul = p.padWidth;
  }
  void give(int s) {
    curSlot = s;
    for (auto& x : pad_.v)
      if (x.on && x.down) {
        const bool first = x.slot < 0;
        x.slot = s;
        if (first) {
          x.spot = 0.5f + 0.35f * rnd();
          x.dir = rnd() > 0 ? 1 : -1;
          x.next = n + 4 +
                   (0.25f + 0.25f * rnd()) * fs /
                       (440 * std::exp2((x.key - 69) / 12.f));
        }
        x.wpos = std::clamp(x.spot * (sl[s].n - 1), 0.f, (float)(sl[s].n - 1));
        x.walk = (int)x.wpos;
      }
  }
  void lateChord() {
    if (chordAt < 0 || n < chordAt) return;
    chordAt = -1;
    const int s = curSlot;
    takeChord(true);
    padOpen = false;
    if (s >= 0) give(s);
  }
  void watch() {
    if (state == Armed && live) {
      bool keys = false, kept = false;
      for (auto& x : live_.v)
        if (x.on && x.down) keys = true;
      for (auto& x : pad_.v)
        if (x.on && x.down) kept = true;
      if (keys || !kept)
        takeChord();
      else {
        take(catchFx(), true);
        catches++;
      }
      state = Catching;
      t0 = n;
    }
    if (state != Catching) return;
    const bool ended = !live && n - lastLive > (int64_t)(0.03f * fs);
    if (n - t0 < span() && !ended) return;
    int s = grab(std::min(t0, n - span()), n, 0.045f);
    if (s < 0 && pressedLive)
      s = grab(t0 - span(), n,
               0.02f); /* pressed on a vowel: something must ring. Waiting for
                          one: a blip does not count */
    if (s >= 0) give(s);
    state = (s >= 0 || curSlot >= 0) ? Ringing : Armed;
  }
  // Copy the longest clean run of periods between a and b into a free slot.
  // Strict first, then more forgiving, so a steady vowel is taken clean and a
  // rough one is still taken.
  int grab(int64_t a, int64_t b, float need) {
    a = std::max({a, n - RB + 4096, (int64_t)1});
    static const float Q[6] = {0.95f, 0.92f, 0.88f, 0.82f, 0.74f, 0.62f},
                       D[6] = {0.03f, 0.035f, 0.045f, 0.06f, 0.08f, 0.12f};
    const int64_t lo = std::max<int64_t>(2, nm - NM + 2);
    int64_t bh = -1, bl = 0, bs = 0;
    for (int q = 0; q < 6; q++) {
      const int64_t want =
          (int64_t)(q < 3 ? std::max(need * fs, 0.45f * (b - a)) : need * fs);
      bs = 0;
      int64_t i = nm - 1;
      while (i > lo && mk[i % NM].pos + (int64_t)(1.8f * mk[i % NM].T) + 4 >= n)
        i--;
      while (i > lo && mk[i % NM].pos >= a) {
        auto ok = [&](int64_t k) {
          const Mark &m = mk[k % NM], &w = mk[(k - 1) % NM];
          return k > lo && m.v && w.v && m.pos >= a && m.sim > Q[q] &&
                 std::fabs(m.T / w.T - 1) < D[q] &&
                 m.rms > (q < 4 ? 0.12f : 0.07f) * level;
        };
        if (!ok(i)) {
          i--;
          continue;
        }
        int64_t j = i;
        while (ok(j) && i - j < FM - 1) j--;
        const int64_t d = mk[i % NM].pos - mk[j % NM].pos;
        if (d > bs) {
          bs = d;
          bh = i;
          bl = j;
        }
        i = j - 1;
      }
      if (bs >= want && bh - bl >= 4) break;
      bh = -1;
    }
    if (bh < 0) return -1;
    float mx = 0;
    for (int64_t k = bl; k <= bh; k++) mx = std::max(mx, mk[k % NM].rms);
    while (bh - bl > 5 && mk[bh % NM].rms < 0.35f * mx) bh--;
    while (bh - bl > 5 && mk[bl % NM].rms < 0.35f * mx) bl++;
    if (bh - bl > 12) {
      bh--;
      bl++;
    }
    const int s = freeSlot();
    Slot& S = sl[s];
    const int64_t base = mk[bl % NM].pos - (int64_t)(1.8f * mk[bl % NM].T) - 8,
                  end = mk[bh % NM].pos + (int64_t)(1.8f * mk[bh % NM].T) + 8;
    S.len = (int)std::min<int64_t>(end - base, SL);
    float tot = 0;
    int c = 0;
    float tmp[FM];
    for (int64_t k = bl; k <= bh && c < FM; k++) {
      const Mark& m = mk[k % NM];
      const float at = (float)(m.at - base);
      if (at + 1.8f * m.T + 4 > S.len) break;
      S.at[c] = at;
      S.T[c] = m.T;
      S.g[c] = m.rms;
      tot += m.rms;
      tmp[c] = m.T;
      c++;
    }
    if (c < 4) return -1;
    S.n = c;
    std::nth_element(tmp, tmp + c / 2, tmp + c);
    const float med = tmp[c / 2], tgt = std::max(tot / c, 0.35f * level);
    for (int k = 0; k < c; k++) {
      S.g[k] = tgt / std::max(S.g[k], 1e-6f);
      S.dev[k] = std::clamp(std::log2(med / S.T[k]), -0.06f, 0.06f);
    }
    for (int k = 0; k < S.len; k++) S.buf[k] = buf[(base + k) & RM];
    return s;
  }
  int freeSlot() {
    float e[NSL] = {0};
    for (auto& x : pad_.v)
      if (x.on) {
        if (x.slot >= 0)
          e[x.slot] = std::max(e[x.slot], 0.001f + x.env + (x.down ? 1 : 0));
        for (auto& g : x.g)
          if (g.on && g.slot >= 0)
            e[g.slot] = std::max(e[g.slot], 0.001f + x.env);
      }
    if (curSlot >= 0) e[curSlot] += 1;
    int b = 0;
    for (int i = 1; i < NSL; i++)
      if (e[i] < e[b]) b = i;
    if (e[b] > 0)
      for (auto& x : pad_.v)
        if (x.on && x.slot == b) x.on = false;
    return b;
  }
  // held chord: the pad keeps the chord it caught. follow keys: it plays
  // whatever you play, with the caught vowel
  void setPadFollow(bool f) {
    if (f == p.padFollow) return;
    p.padFollow = f;
    if (!sustain || !f) return;
    for (auto& x : pad_.v)
      if (x.on && x.down && !phys[x.key]) x.down = false;
    for (int k = 0; k < 128; k++)
      if (phys[k]) {
        bool has = false;
        for (auto& x : pad_.v)
          if (x.on && x.down && x.key == k) has = true;
        if (!has) press(pad_, k, 1);
      }
  }
  // ---- a caught pad as a value: everything needed to make it ring again, at
  // any sample rate
  static constexpr int CAP = 44000;
  struct Shot {
    bool used, open,
        v3 = false; /* v3: caught before keys and automatic voices were counted
                       apart. The file keeps it; it is heard only if a pad of
                       automatic voices alone is made to follow the keys, whose
                       first ones then start as quiet as they did */
    float fs, scale;
    int len, n, nv, jr, jm;
    Fx fx;
    struct N {
      int key, uni, U, sign, grp;
      float vel, tgt, pos, rf, glideK, spot, jt;
      int jl, fixed;
      float fix;
    } v[MAXV];
    float at[FM], T[FM], g[FM], dev[FM];
    int16_t pcm[CAP];
  };
  bool save(Shot& s) const {
    if (!sustain || (state != Ringing && state != Catching) || curSlot < 0)
      return false;
    const Slot& S = sl[curSlot];
    if (S.n < 4) return false;
    int d = std::max(1, (int)std::ceil(fs / 48000 - 0.01f));
    while (S.len / d > CAP) d++;
    s.fs = fs / d;
    s.len = S.len / d;
    s.n = S.n;
    float mx = 1e-6f;
    for (int i = 0; i < S.len; i++) mx = std::max(mx, std::fabs(S.buf[i]));
    s.scale = mx / 32767;
    for (int i = 0; i < s.len; i++) {
      float a = 0;
      for (int k = 0; k < d; k++) a += S.buf[i * d + k];
      s.pcm[i] = (int16_t)std::lround(
          std::clamp(a / (d * s.scale), -32767.f, 32767.f));
    }
    for (int k = 0; k < S.n; k++) {
      s.at[k] = S.at[k] / d;
      s.T[k] = S.T[k] / d;
      s.g[k] = S.g[k];
      s.dev[k] = S.dev[k];
    }
    s.fx = caught;
    s.jr = pad_.jr;
    s.jm = pad_.jm;
    s.open = false;
    s.nv = 0;
    if (!p.padFollow)
      for (auto& x : pad_.v)
        if (x.on && x.down && s.nv < MAXV)
          s.v[s.nv++] = {x.key,  x.uni, x.U,   x.sign,  x.grp,
                         x.vel,  x.tgt, x.pos, x.rf,    x.glideK,
                         x.spot, x.jt,  x.jl,  x.fixed, x.fix};
    s.used = true;
    s.v3 = false;
    return true;
  }
  // its keys, if it has any. Up to baseline-4 a catch took the automatic voices
  // too: a pad of nothing else still rings them open: the vowel alone, waiting
  // for its chord as it did
  void load(const Shot& s, bool open = false) {
    for (auto& x : pad_.v)
      if (x.on && x.down) {
        x.down = false;
        if (x.slot < 0) x.on = false;
      }
    sustain = true;
    state = Ringing;
    padOpen = open;
    padOpenAt = pressAt = chordAt = -1;
    curSlot = -1;
    const int c = freeSlot();
    Slot& S = sl[c];
    const float r = fs / s.fs;
    S.len = std::min((int)(s.len * r), SL);
    S.n = s.n;
    if (std::fabs(r - 1) < 1e-4f)
      for (int i = 0; i < S.len; i++) S.buf[i] = s.pcm[i] * s.scale;
    else
      for (int i = 0; i < S.len; i++) {
        const double q = i / (double)r;
        const int k = std::min((int)q, s.len - 2);
        const float f = (float)(q - k);
        S.buf[i] = (s.pcm[k] + f * (s.pcm[k + 1] - s.pcm[k])) * s.scale;
      }
    for (int k = 0; k < s.n; k++) {
      S.at[k] = std::min(s.at[k] * r, (float)(S.len - 1));
      S.T[k] = s.T[k] * r;
      S.g[k] = s.g[k];
      S.dev[k] = s.dev[k];
    }
    curSlot = c;
    take(s.fx);
    padPan();
    catches++;
    pad_.jr = s.jr;
    pad_.jm = s.jm;
    pad_.jAt = -1;
    pad_.jNew = false;
    int k = 0, last = -1, autos = 0, ev = 0;
    int8_t of[MAXV] = {0};
    bool keys = false;
    for (int i = 0; i < s.nv; i++)
      if (!s.v[i].fixed) keys = true;
    if (p.padFollow) {
      for (int q = 0; q < 128; q++)
        if (phys[q]) {
          place(pad_, q, 1);
          k++;
        }
    } else
      for (int i = 0; i < (open ? 0 : s.nv); i++) {
        const Shot::N& q = s.v[i];
        if (q.fixed && keys) continue;
        Voice& x = *freeVoice(pad_);
        initVoice(x, q.key, q.uni, q.U, q.tgt);
        if (q.grp != last) {
          last = q.grp;
          grpN++;
        }
        x.grp = grpN;
        x.tgt = q.tgt;
        x.vel = q.vel;
        x.sign = q.sign;
        x.pos = q.pos;
        x.fixed = q.fixed != 0;
        x.fix = q.fix;
        x.rf = q.rf;
        x.glideK = q.glideK;
        x.spot = q.spot;
        x.jt = x.jc = q.jt;
        x.jl = q.jl != 0;
        x.jk = x.jl;
        x.reused = true;
        x.asg = n - (int64_t)fs;
        x.child = -1000000;
        x.slot = c;
        x.wpos = x.spot * (S.n - 1);
        x.walk = (int)x.wpos;
        if (q.fixed) {
          autos++;
          if (q.U > 1) {
            int e = 0;
            for (int j = 0; j < i && !e; j++)
              if (s.v[j].fixed && s.v[j].grp == q.grp) e = of[j];
            x.ev = of[i] = e ? e : ev = ev % 6 + 1;
          }
        }
        k++;
      }
    pad_.nSm = std::max(s.v3 ? k : k - autos, 1);
    if (k) {
      pad_.gain = caught.gain;
      pad_.hgain = caught.hgain;
    }
  }
  // are exactly these keys down now?
  bool sameKeys(const Shot& s) const {
    bool a[128] = {};
    for (int i = 0; i < s.nv; i++)
      if (!s.v[i].fixed && s.v[i].key >= 0 && s.v[i].key < 128)
        a[s.v[i].key] = true;
    for (int k = 0; k < 128; k++)
      if (a[k] != (phys[k] > 0)) return false;
    return true;
  }
  // ---- keys
  float cap(const Layer& Y, float key) const {
    return std::min(1.f, Y.pan.at(key) * Y.mul);
  }
  void initVoice(Voice& x, int key, int u, int U, float from) {
    std::memset(&x, 0, sizeof x);
    x.on = x.down = true;
    x.key = key;
    x.tgt = key;
    x.p1 = x.p2 = x.from = from;
    x.uni = u;
    x.U = U;
    x.sign = 1;
    x.late = u == 0 ? 0 : (u == 1 ? 0.012f : 0.021f) + 0.003f * rnd();
    x.pos = U > 1 ? 2.0f * u / (U - 1) - 1 : 0;
    x.lim = -1;
    x.rf = 0.012f * rnd();
    x.spot = 0.5f + 0.35f * rnd();
    x.dir = rnd() > 0 ? 1 : -1;
    x.next =
        n + 4 +
        (0.25f + 0.25f * rnd()) * fs /
            (440 * std::exp2((key - 69) /
                             12.f)); /* up to half a period: glottal pulses of a
                                        chord should not all land together */
    x.glideK = 1 + 0.12f * rnd();
    x.vel = 1;
    x.relMul = 1;
    x.asg = n;
    x.panC = 99;
    x.slot = -1;
  }
  static Voice* freeVoice(Layer& Y) {
    for (auto& x : Y.v)
      if (!x.on) return &x;
    Voice* b = Y.v;
    for (auto& x : Y.v)
      if (!x.down && (b->down || x.env < b->env)) b = &x;
    if (b->down)
      for (auto& x : Y.v)
        if (x.fixed && (!b->fixed || x.uni > b->uni)) b = &x;
    return b;
  }  // when all are held, a copy goes first, then an automatic voice
  // the number of voices per note changed: re-voice what is held, one copy
  // fading under the other
  void revoice() {
    const int U = effU(), was = lastU;
    const bool c = p.pan.mode == 2;
    if (U == was && c == choir) return;
    choir = c;
    lastU = U;
    if (U == was && U == 1) return;
    for (int k = 0; k < 128; k++)
      if (phys[k]) {
        float g = 0;
        for (auto& x : live_.v)
          if (x.on && x.down && x.key == k) {
            g = x.vel;
            x.down = false;
            x.relMul = 3;
          }
        if (g > 0) spawn(live_, k, U, (float)k, g);
      }
    balance(live_);
    live_.jNew = true;
    retune(live_);
  }
  int64_t gest() const { return (int64_t)(0.06f * fs); }
  bool sliding() const { return p.slideMs >= 10; }
  void noteOn(int key, float vel) {
    if (key < 0 || key > 127) return;
    if (phys[key] < (jumped ? 1 : 250)) phys[key]++;
    const float g = 0.35f + 0.65f * vel;
    press(live_, key, g);
    if (!sustain) return;
    if (!p.padFollow && !padOpen && pressAt >= 0 && n - pressAt < gest())
      chordAt = n + (int64_t)(0.03f * fs);
    if (p.padFollow)
      press(pad_, key, g);
    else if (padOpen) {
      if (padOpenAt < 0) padOpenAt = n;
      spawn(pad_, key, caught.unison, (float)key, g);
      balance(pad_);
      tune(pad_, true);
    }
  }  // caught without a chord: the pad takes the next one played, all that
  // comes within 0.15 s of its first key. process() then closes it
  void noteOff(int key) {
    if (key < 0 || key > 127) return;
    if (phys[key] > 0 && --phys[key] > 0) return;
    lift(live_, key);
    if (sustain && p.padFollow) lift(pad_, key);
  }
  // In slide mode a released voice waits 50 ms for a new key to adopt it, and a
  // new key may also start from a voice still held: either way one gesture is
  // one matching between the old chord and the new
  // ---- just triads. The rule: the pitch classes above the bass are exactly
  // {0,3,7} or {0,4,7}, i.e. a root-position triad in any voicing.
  //      The root keeps its 12TET pitch; the others move by the cents below. A
  //      chord is judged when a key lands and again 60 ms after the hand stops,
  //      and lifting fingers never detunes what is left: only a new key, or a
  //      new triad, changes the tuning.
  static float cents(int above, int third) {
    return above == third ? (third == 4 ? -13.6863f : 15.6413f)
           : above == 7   ? 1.9550f
                          : 0.f;
  }  // 5/4, 6/5, 3/2
  static int over(int key, int root) { return ((key - root) % 12 + 12) % 12; }
  static bool triad(const Layer& Y, int& root, int& third) {
    int lo = 999;
    for (auto& x : Y.v)
      if (x.on && x.down && !x.orphan && !x.fixed) lo = std::min(lo, x.key);
    if (lo == 999) return false;
    int m = 0;
    for (auto& x : Y.v)
      if (x.on && x.down && !x.orphan && !x.fixed) m |= 1 << over(x.key, lo);
    third = m == 0x91 ? 4 : m == 0x89 ? 3 : 0;
    root = lo % 12;
    return third != 0;
  }
  void settle(Layer& Y, bool lock) {
    if (!lock) Y.jr = -1;
    for (auto& x : Y.v)
      if (x.on && x.down && !x.orphan && !x.fixed) {
        x.jl = lock;
        x.jt = lock ? cents(over(x.key, Y.jr), Y.jm) : 0;
        if (x.asg == n && !x.reused) {
          x.jc = x.jt;
          x.jk = lock;
        }
      }
  }
  void tune(Layer& Y, bool pressed) {
    if (!p.just) return;
    if (pressed) Y.jPress = n;
    int r, t;
    if ((pressed || n - Y.jPress < (int64_t)(0.15f * fs)) && triad(Y, r, t)) {
      Y.jr = r;
      Y.jm = t;
      Y.jNew = false;
      settle(Y, true);
    } else {
      Y.jNew = Y.jNew || pressed;
      Y.jAt = n + gest();
    }
  }
  void retune(Layer& Y) {
    Y.jAt = -1;
    if (!p.just) return;
    int r, t;
    if (triad(Y, r, t)) {
      Y.jr = r;
      Y.jm = t;
      settle(Y, true);
    } else if (Y.jNew || n - Y.jPress < (int64_t)(0.25f * fs))
      settle(Y, false); /* keys lifted right after a press are the end of a
                           chord change, not of a chord */
    else {
      bool any = false;
      for (auto& x : Y.v)
        if (x.on && x.down) any = true;
      if (!any) Y.jr = -1;
    }
    Y.jNew = false;
  }
  void setJust(bool on) {
    if (on == p.just) return;
    p.just = on;
    for (Layer* Y : {&live_, &pad_}) {
      if (Y == &pad_ && !p.padFollow) continue; /* a held pad stays as caught */
      if (on) {
        Y->jNew = true;
        retune(*Y);
      } else
        settle(*Y, false);
    }
  }
  void press(Layer& Y, int key, float g) {
    place(Y, key, g);
    limit(Y);
    tune(Y, true);
  }
  void place(Layer& Y, int key, float g) {
    const int U = &Y == &pad_ ? caught.unison : effU();
    const bool sl_ = sliding();
    if (sl_) {
      bool same = false;
      for (auto& x : Y.v)
        if (x.on && x.down && x.key == key && !x.fixed) {
          x.orphan = 0;
          x.vel = g;
          same = true;
        }
      if (same) return;
    }  // a common tone simply stays
    else
      for (auto& x : Y.v)
        if (x.on && x.down && x.key == key && !x.fixed) x.down = false;
    if (sl_) {
      int bg = -1;
      float bd = 1e9f;
      for (auto& x : Y.v)
        if (x.on && x.down && x.orphan > 0) {
          float d = std::fabs(x.p2 - key);
          if (d < bd) {
            bd = d;
            bg = x.grp;
          }
        }
      if (bg < 0) {
        for (auto& x : Y.v)
          if (!x.down && x.rel > 0 && x.relMul < 2 &&
              n - x.rel < (int64_t)(MEMORY * fs) && x.U == U && !x.fixed) {
            float d = std::fabs(x.p2 - key);
            if (d < bd) {
              bd = d;
              bg = x.grp;
            }
          }  // already fading, or just gone: pick it up where it was
        if (bg >= 0) {
          int c = 0;
          for (auto& x : Y.v)
            if (!x.down && x.rel > 0 && x.relMul < 2 && x.grp == bg) c++;
          if (c != U)
            bg = -1;
          else
            for (auto& x : Y.v)
              if (!x.down && x.rel > 0 && x.relMul < 2 && x.grp == bg) {
                if (!x.on) {
                  x.env = 0;
                  for (auto& g : x.g) g.on = false;
                  x.next = n + 4;
                }
                x.on = x.down = true;
                x.rel = 0;
                x.relMul = 1;
                x.child = -1000000;
                if (&Y == &pad_) x.slot = curSlot >= 0 ? curSlot : x.slot;
              }
        }
      }
      if (bg >= 0) {
        for (auto& x : Y.v)
          if (x.on && x.down && x.grp == bg) {
            x.key = key;
            x.tgt = key;
            x.orphan = 0;
            x.reused = true;
            x.from = x.p2;
            x.lim = -1;
            x.asg = n;
            x.vel = g;
          }
        rematch(Y);
        balance(Y);
        return;
      }
      Voice* par = nullptr;
      for (int pass = 0; pass < 2 && !par; pass++) {
        bd = 1e9f;
        for (auto& x : Y.v)
          if (x.on && x.down && n - x.asg > gest() &&
              (pass || n - x.child > gest())) {
            float d = std::fabs(x.p2 - key);
            if (d < bd) {
              bd = d;
              par = &x;
            }
          }
      }
      if (par) {
        const float from = par->p2;
        const int sg = par->sign, pg = par->grp;
        for (auto& x : Y.v)
          if (x.on && x.grp == pg) x.child = n;
        const int ng = spawn(Y, key, U, from, g);
        for (auto& x : Y.v)
          if (x.on && x.grp == ng) {
            x.reused = true;
            x.sign = sg;
          }
        rematch(Y);
        balance(Y);
        return;
      }
    }
    spawn(Y, key, U, (float)key, g);
    balance(Y);
  }
  int spawn(Layer& Y, int key, int U, float from, float g) {
    ++grpN;
    for (int u = 0; u < U; u++) {
      Voice& x = *freeVoice(Y);
      initVoice(x, key, u, U, from);
      x.grp = grpN;
      x.vel = g;
      x.child = -1000000;
      if (&Y == &pad_ && curSlot >= 0) {
        x.slot = curSlot;
        x.wpos = x.spot * (sl[curSlot].n - 1);
        x.walk = (int)x.wpos;
      }
    }
    if (U == 3 && Y.pan.mode == 2) scatter(Y, grpN);
    return grpN;
  }
  // choir: three singers per note, anywhere inside the space its pitch allows,
  // at places that always add up to zero, so that every note is level by
  // itself. For u in 0..1 take u, u+1/2 (mod 1) and 3/2 minus both: each of the
  // three runs evenly over the whole width, and their sum never changes. u goes
  // round by golden steps; a step that would put two voices on one spot is
  // passed over
  void scatter(Layer& Y, int grp) {
    float c = 0;
    for (auto& x : Y.v)
      if (x.on && x.grp == grp) c = cap(Y, x.tgt);
    float best = -1, b[3] = {-0.6666667f, 0, 0.6666667f};
    for (int t = 0; t < 8; t++) {
      spread += 0.61803399f;
      if (spread >= 1) spread -= 1;
      const float u = spread, q[3] = {2 * u - 1, u < 0.5f ? 2 * u : 2 * u - 2,
                                      u < 0.5f ? 1 - 4 * u : 3 - 4 * u};
      float d = std::min({std::fabs(q[0] - q[1]), std::fabs(q[1] - q[2]),
                          std::fabs(q[0] - q[2])}) *
                c;
      for (auto& x : Y.v)
        if (x.on && x.down && x.grp != grp && x.U == 3 && !x.fixed)
          for (float v : q)
            d = std::min(d, std::fabs(v * c - x.pos * cap(Y, x.tgt)) +
                                0.02f * std::fabs(x.tgt - tgtOf(Y, grp)));
      if (d > best) {
        best = d;
        for (int i = 0; i < 3; i++) b[i] = q[i];
      }
      if (d >= 0.25f * c) break;
    }
    for (auto& x : Y.v)
      if (x.on && x.grp == grp) {
        x.pos = b[x.uni];
        x.rf *= 2;
      }
  }
  static float tgtOf(const Layer& Y, int grp) {
    for (auto& x : Y.v)
      if (x.on && x.grp == grp) return x.tgt;
    return 60;
  }
  void rematch(Layer& Y) {
    struct G {
      int grp;
      float from;
      int key;
    };
    G a[MAXV];
    int na = 0;
    for (auto& x : Y.v)
      if (x.on && x.down && x.reused && !x.orphan && n - x.asg < gest()) {
        bool dup = false;
        for (int i = 0; i < na; i++)
          if (a[i].grp == x.grp) dup = true;
        if (!dup) a[na++] = {x.grp, x.from, x.key};
      }
    int k[MAXV];
    for (int i = 0; i < na; i++) k[i] = a[i].key;
    std::sort(k, k + na);
    std::sort(a, a + na,
              [](const G& p, const G& q) { return p.from < q.from; });
    for (int i = 0; i < na; i++)
      for (auto& x : Y.v)
        if (x.on && x.grp == a[i].grp) {
          x.key = k[i];
          x.tgt = k[i];
        }
  }
  // A voice with farther to go than the limit starts that much short of its
  // note, on the side it comes from. One step of the scale is the distance to
  // the scale's next note on that side: 1 or 2 semitones in a major key, 3 only
  // where the scale itself has such a gap. Done again as the keys of a gesture
  // land
  float reach(const Voice& x) const {
    static const float M[6] = {1, 2, 0, 5, 12, 200};
    if (p.maxSlide != 2) return M[std::clamp(p.maxSlide, 0, 5)];
    const int d = x.from < x.key ? -1 : 1;
    for (int i = 1; i < 12; i++)
      if (p.scaleMask >> ((((x.key + d * i) % 12) + 12) % 12) & 1)
        return (float)i;
    return 12;
  }
  void limit(Layer& Y) {
    if (p.maxSlide >= 5 || !sliding()) return;
    for (auto& x : Y.v)
      if (x.on && x.down && x.reused && !x.orphan && n - x.asg < gest()) {
        const float d = x.key - x.from, r = reach(x),
                    s = std::fabs(d) > r + 0.01f ? x.key - std::copysign(r, d)
                                                 : x.from;
        if (std::fabs(s - x.lim) > 0.01f) {
          if (x.lim >= 0 || s != x.from) x.p1 = x.p2 = s;
          x.lim = s;
        }
      }
  }
  void lift(Layer& Y, int key) {
    for (auto& x : Y.v)
      if (x.on && x.down && x.key == key && !x.orphan && !x.fixed) {
        if (!sliding()) {
          x.down = false;
        } else if (n - x.child < (int64_t)(0.15f * fs)) {
          x.down = false;
          x.relMul = 6;
        } else
          x.orphan = std::max<int64_t>(1, (int64_t)(0.05f * fs));
      }
    if (!sliding()) balance(Y);
    tune(Y, false);
  }
  void allOff() {
    hush();
    live_.jr = -1;
    if (p.padFollow) pad_.jr = -1;
    for (auto& x : live_.v) x.down = false;
    if (p.padFollow)
      for (auto& x : pad_.v) x.down = false;
    std::memset(phys, 0, sizeof phys);
  }  // hosts send this when the transport stops: a held pad survives it
  void silence() {
    hush();
    for (auto& x : live_.v) x.on = false;
    for (auto& x : pad_.v) x.on = false;
    std::memset(phys, 0, sizeof phys);
  }
  // ---- pan. Each note sits at sign * width * cap(pitch). net = sum of signed
  // caps.
  //      New notes of a gesture: widest first, each to the lighter side (greedy
  //      number partition), so |net| <= widest cap. Held and sliding notes keep
  //      their side, unless |net| still exceeds that bound 120 ms after the
  //      hand settles; then the single best flip.
  void balance(Layer& Y, bool settled = false) {
    if (!settled) Y.balAt = n + (int64_t)(0.12f * fs);
    struct G {
      int grp;
      float c;
      int s;
      bool fresh;
    };
    G a[MAXV];
    int na = 0;
    float mx = 0;
    for (auto& x : Y.v)
      if (x.on && x.down && x.U == 1 && !x.fixed) {
        G g = {x.grp, cap(Y, x.tgt), x.sign, !x.reused && n - x.asg < gest()};
        a[na++] = g;
        mx = std::max(mx, g.c);
      }
    std::sort(a, a + na, [](const G& p, const G& q) { return p.c > q.c; });
    double B = 0;
    for (int i = 0; i < na; i++)
      if (!a[i].fresh) B += a[i].s * a[i].c;
    for (int i = 0; i < na; i++)
      if (a[i].fresh) {
        a[i].s = B > 1e-6 ? -1 : B < -1e-6 ? 1 : a[i].s;
        B += a[i].s * a[i].c;
      }
    if (settled)
      for (int it = 0; it < na && std::fabs(B) > mx + 1e-4; it++) {
        int bi = -1;
        double bb = std::fabs(B) - 1e-6;
        for (int i = 0; i < na; i++) {
          double t = std::fabs(B - 2 * a[i].s * a[i].c);
          if (t < bb) {
            bb = t;
            bi = i;
          }
        }
        if (bi < 0) break;
        B -= 2 * a[bi].s * a[bi].c;
        a[bi].s = -a[bi].s;
      }
    Y.net = B;
    for (int i = 0; i < na; i++)
      for (auto& x : Y.v)
        if (x.on && x.grp == a[i].grp) x.sign = a[i].s;
  }
  // ---- grains. Each voice re-spaces single periods of the source at its own
  // pitch; the source is the singer now, or a caught vowel
  static Grain* room(Voice& x) {
    for (auto& q : x.g)
      if (!q.on) return &q;
    return nullptr;
  }
  void advance(Voice& x, float Tout) {
    x.next += Tout;
    if (x.next < n - Tout * 4) x.next = n;
  }
  // copies of a note would be the same instant of the same voice, and fuse into
  // one at the centre. So the second and third sing 9 to 26 ms late, as people
  // do
  void emitLive(Voice& x, float lt, float phi, bool lead) {
    auto i = nm - 1;
    if (x.late > 0) {
      const int64_t to = n - (int64_t)(x.late * fs);
      for (int k = 0;
           k < NM / 2 && i > nm - NM / 2 && i > 0 && mk[i % NM].pos > to; k++)
        i--;
    }
    const Mark& m = mk[i % NM];
    const float Ts = m.T, Tout = m.v ? fs / std::exp2(lt) : Ts;
    const float gg =
        m.v ? std::sqrt(std::min(Tout / Ts, 2.5f)) : (lead ? 1.f : 0.f);
    if (Grain* g = room(x))
      *g = {(double)x.next + Ts, Ts, gg, phi, m.at, -1, true};
    advance(x, Tout);
  }
  // the pad scans its vowel back and forth. Motion sets how much of it, how
  // fast, and how much of its own wobble survives; at 0 it stands still on one
  // period
  void emitPad(Voice& x, float lt, float phi, float follow) {
    const Slot& S = sl[x.slot];
    const float m = p.padMotion, lo = (1 - m) * x.spot * (S.n - 1),
                hi = lo + m * (S.n - 1);
    lt += follow * m * (S.dev[x.walk] * (1 - x.jk) + padWob * x.jk);
    const float Tout = fs / std::exp2(lt);
    if (hi - lo > 1) {
      if (rnd() > 0.985f) x.dir = -x.dir;
      if (x.wpos <= lo) x.dir = 1;
      if (x.wpos >= hi) x.dir = -1;
      x.wpos += x.dir * (0.25f + 0.5f * m) * std::min(1.f, Tout / S.T[x.walk]);
    } else
      x.wpos += std::clamp(lo - x.wpos, -0.5f, 0.5f);
    x.wpos = std::clamp(x.wpos, 0.f, (float)(S.n - 1));
    x.walk = std::clamp((int)std::lround(x.wpos), 0, S.n - 1);
    const float Ts = S.T[x.walk];
    if (Grain* g = room(x))
      *g = {(double)x.next + Ts,
            Ts,
            std::sqrt(std::min(Tout / Ts, 2.5f)) * 0.95f * S.g[x.walk],
            phi,
            S.at[x.walk],
            x.slot,
            true};
    advance(x, Tout);
  }
  // Unlocked pad voices each carry the wobble of the period they happen to be
  // on, like a choir. In a locked triad that would pull the ratios apart, so
  // there all of them share one wobble: a single reader that walks the caught
  // vowel back and forth
  void sharedWobble() {
    if (curSlot < 0) return;
    const Slot& S = sl[curSlot];
    if (S.n < 2) return;
    const float m = p.padMotion, lo = (1 - m) * 0.5f * (S.n - 1),
                hi = lo + m * (S.n - 1);
    padAt += padDir * (0.25f + 0.5f * m) * 16 /
             std::max(S.T[std::clamp((int)padAt, 0, S.n - 1)], 1.f);
    if (padAt >= hi) {
      padAt = hi;
      padDir = -1;
    }
    if (padAt <= lo) {
      padAt = lo;
      padDir = 1;
    }
    const int k = std::clamp((int)padAt, 0, S.n - 2);
    const float w = std::clamp(padAt - k, 0.f, 1.f);
    padWob += kj * (S.dev[k] + w * (S.dev[k + 1] - S.dev[k]) - padWob);
  }
  float sum(Voice& x) {
    float s = 0;
    for (auto& g : x.g)
      if (g.on) {
        float d = (float)(n - g.c);
        if (d >= g.L) {
          g.on = false;
          continue;
        }
        if (d <= -g.L) continue;
        float w = std::fabs(d) / g.L * WT;
        int wi = (int)w;
        float W = win[wi] + (w - wi) * (win[wi + 1] - win[wi]);
        double sp = g.src + d * g.phi;
        int64_t si = (int64_t)std::floor(sp);
        float f = (float)(sp - si);
        float a, b, c, e;
        if (g.slot < 0) {
          a = buf[(si - 1) & RM];
          b = buf[si & RM];
          c = buf[(si + 1) & RM];
          e = buf[(si + 2) & RM];
        } else {
          const Slot& S = sl[g.slot];
          int q = (int)si;
          if (q < 1 || q > S.len - 3) continue;
          a = S.buf[q - 1];
          b = S.buf[q];
          c = S.buf[q + 1];
          e = S.buf[q + 2];
        }
        float y =
            b +
            0.5f * f *
                (c - a +
                 f * (2 * a - 5 * b + 4 * c - e + f * (3 * (b - c) + e - a)));
        s += g.g * W * y;
      }
    return s;
  }
  static float safe(float x) {
    const float a = std::fabs(x);
    if (a <= 0.7f) return x;
    const float y = 0.7f + 0.29f * std::tanh((a - 0.7f) / 0.29f);
    return x < 0 ? -y : y;
  }  // linear below -3 dBFS, never reaches 0
  static float keep(float x) {
    volatile float v = x;
    return v;
  }  // -ffast-math reorders a sum whenever the code around it changes, and with
  // it the last bits of a pitch. This one stays in the order of the baseline
  static float coef(float ms, float fs) {
    return ms <= 0 ? 1 : 1 - std::exp(-1 / (ms * 0.001f * fs));
  }
  struct K {
    float a, r, s;
  };
  // one voice's place in the stereo field, and the slow things about it. Every
  // 16 samples
  void place16(Layer& Y, Voice& q, bool pad) {
    q.gk = sliding() ? coef(p.slideMs * q.glideK / 4.74f, fs) : 1;
    const float c = cap(Y, q.p2),
                t = q.fixed   ? std::clamp(q.fix * (pad ? Y.mul : 1), -1.f, 1.f)
                    : q.U > 1 ? c * q.pos
                              : c * q.sign;
    if (q.panC > 9 || (!pad && !q.fixed && n - q.asg < gest()))
      q.panC = t;
    else
      q.panC += ((t < 0) != (q.panC < 0) ? kp2 : kp) * (t - q.panC);
    const float th = (q.panC + 1) * 0.25f * (float)M_PI;
    q.pan[0] = std::cos(th);
    q.pan[1] = std::sin(th);
    q.jc += kj * (q.jt - q.jc);
    q.jk += kj * ((q.jl ? 1.f : 0.f) - q.jk);
  }
  // Copies sing one pitch, so by chance they add up or cancel for seconds on
  // end. On either side their sum is held at the power that strangers' voices
  // would have, with 0.12 s to react and 12 dB to do it in
  void hold(Even& v, float& l, float& r, float wl, float wr, bool many) {
    const float w[2] = {wl, wr};
    float* o[2] = {&l, &r};
    for (int c = 0; c < 2; c++) {
      v.want[c] += kv * (w[c] - v.want[c]);
      v.got[c] += kv * (*o[c] * *o[c] - v.got[c]);
      if ((n & 15) == 0) {
        const float t = many ? std::clamp(std::sqrt((v.want[c] + 1e-9f) /
                                                    (v.got[c] + 1e-9f)),
                                          0.25f, 4.f)
                             : 1;
        v.g[c] =
            std::fabs(t - v.g[c]) < 1e-4f ? t : v.g[c] + 0.02f * (t - v.g[c]);
      }
      *o[c] *= v.g[c];
    }
  }
  // one layer, one sample: voices, strip, fader, added to the output
  void mix(Layer& Y, const Fx& f, const K& k, bool pad, float& L, float& R) {
    float yl = 0, yr = 0, fl = 0, fr = 0, cp[6][4];
    int act = 0, evs = 0;
    bool ended = false;
    for (auto& q : Y.v) {
      if (!q.on) continue;
      if (q.orphan > 0 && --q.orphan == 0) {
        q.down = false;
        ended = true;
      }
      if (!q.down && !q.rel) q.rel = n;
      if (!q.fixed && (q.down || q.env > 0.05f)) act++;
      if (pad && q.slot < 0) continue;
      if ((n & 15) == 0 || q.panC > 9) place16(Y, q, pad);
      q.p1 += q.gk * (q.tgt - q.p1);
      q.p2 += q.gk * (q.p1 - q.p2);
      if ((n & 63) == 0)
        q.drift += -q.drift * (64 / fs) / 0.35f + 0.12f * rnd();
      if (n >= q.next) {
        const float cents = f.drift * q.drift * (1 - q.jk) +
                            q.jc; /* independent drift is what makes voices
                                     beat, so a locked triad has none */
        const float bd = keep(f.bend + q.off),
                    lt = std::log2(440.f) +
                         (q.p2 + bd + cents * 0.01f - 69) / 12;
        const float phi =
            std::exp2((q.p2 - 57) * p.formantTrack / 12 +
                      (q.fixed ? f.hformant : f.formant) / 12 + q.rf);
        if (pad)
          emitPad(q, lt, phi, f.follow);
        else
          emitLive(q, lt + f.follow * dev, phi, false);
      }
      q.env += (q.down ? k.a : std::min(1.f, k.r * q.relMul)) *
               ((q.down ? 1.f : 0.f) - q.env);
      if (!q.down && q.env < 1e-4f) {
        q.on = false;
        ended = true;
        continue;
      }
      const float s = sum(q) * q.env * q.vel * 1.2f;
      if (q.ev) {
        const int e = q.ev - 1;
        if (!(evs >> e & 1)) {
          evs |= 1 << e;
          std::memset(cp[e], 0, sizeof cp[e]);
        }
        const float a = s * q.pan[0], b = s * q.pan[1];
        cp[e][0] += a;
        cp[e][1] += b;
        cp[e][2] += a * a;
        cp[e][3] += b * b;
      } else if (q.fixed) {
        fl += s * q.pan[0];
        fr += s * q.pan[1];
      } else {
        yl += s * q.pan[0];
        yr += s * q.pan[1];
      }
    }
    if (evs)
      for (int e = 0; e < 6; e++)
        if (evs >> e & 1) {
          hold(evenP[e], cp[e][0], cp[e][1], cp[e][2], cp[e][3], true);
          fl += cp[e][0];
          fr += cp[e][1];
        }
    if (!pad)
      for (int i = 0; i < 6; i++) {
        multivoicer::Delay& e = echo[i];
        float l = 0, r = 0, wl = 0, wr = 0;
        int any = 0;
        for (int j = i; j < 18; j += 6) {
          Voice& q = iv[j];
          if (seat[j]) {
            if (!q.on && (n & 63) == 0) rnd(j < 6 ? rng : rng2);
            shade[j] +=
                (listed[j] ? k.a : k.r) * ((listed[j] ? 1.f : 0.f) - shade[j]);
            if (!listed[j] && shade[j] < 1e-4f) seat[j] = false;
          }
          if (!q.on) continue;
          if ((n & 15) == 0 || q.panC > 9) place16(Y, q, false);
          if (n >= q.next) {
            const float at = ivAt[i];
            emitLive(
                q,
                std::log2(440.f) +
                    (keep(at + q.drift * (1 - q.jk) * f.drift * 0.01f) - 69) /
                        12,
                std::exp2((at - 57) * p.formantTrack / 12 + f.hformant / 12 +
                          q.rf),
                false);
          }
          if ((n & 63) == 0)
            q.drift +=
                -q.drift * (64 / fs) / 0.35f + 0.12f * rnd(j < 6 ? rng : rng2);
          q.env += (q.down ? k.a : k.r) * ((q.down ? 1.f : 0.f) - q.env);
          if (!q.down && q.env < 1e-4f)
            q.on = false;
          else {
            any++;
            const float s = sum(q) * q.env * q.vel * 1.2f;
            l += s * q.pan[0];
            r += s * q.pan[1];
            wl += s * q.pan[0] * (s * q.pan[0]);
            wr += s * q.pan[1] * (s * q.pan[1]);
          }
        }
        if (any > 1 || copies(i) > 1 || even[i].g[0] != 1 || even[i].g[1] != 1)
          hold(even[i], l, r, wl, wr, any > 1);
        if (any || e.IsRinging()) {
          if ((n & 15) == 0 || e.IsAtStart())
            e.SetDelay(
                (int)std::lround(p.iv[i].delay * p.rangeDelay * 0.001f * fs));
          e.Process(l, r);
          fl += l;
          fr += r;
        } else
          e.Clear();
      }  // a voice that has gone off is followed until its tail is over
    if (ended) balance(Y);
    if (n == Y.balAt) balance(Y, true);
    if (n == Y.jAt) retune(Y);
    if (act) Y.nSm += 0.0003f * r44 * (act - Y.nSm);
    Y.gain += 0.004f * r44 * (f.gain - Y.gain);
    Y.hgain += 0.004f * r44 * (f.hgain - Y.hgain);
    const float ng = 1 / std::sqrt(std::max(Y.nSm, 1.f));
    yl *= ng;
    yr *= ng;  // a chord of n is held at the loudness of one; an interval voice
               // has its own fader and is left alone
    multivoicer::EffectsStrip &c = pad ? caughtC : chordC,
                              &h = pad ? caughtH : harmC;
    c.Process(yl, yr, 0);
    h.Process(fl, fr, 0);
    yl *= Y.gain;
    yr *= Y.gain;
    fl *= Y.hgain;
    fr *= Y.hgain;
    if (!pad) {
      hear(2, yl, yr);
      hear(3, fl, fr);
    }
    float wl = 0, wr = 0;
    if (pad) {
      glide(wetG[0], f.wet);
      glide(wetG[1], f.hwet);
      if (wetG[0] > 0 || wetG[1] > 0) {
        wl = wetG[0] * yl + wetG[1] * fl;
        wr = wetG[0] * yr + wetG[1] * fr;
        padS.Process(wl, wr, 0);
      }
    } else if (sendG[1] > 0 || sendG[2] > 0)
      into(sendG[1] * yl + sendG[2] * fl, sendG[1] * yr + sendG[2] * fr);
    yl += fl;
    yr += fr;
    if (pad) {
      padC.Process(yl, yr, 0);
      padG += 0.004f * r44 * (p.padGain - padG);
      yl *= padG;
      yr *= padG;
      hear(4, yl, yr);
      if (sendG[3] > 0 || wetG[0] > 0 || wetG[1] > 0)
        into(sendG[3] * yl + padG * wl, sendG[3] * yr + padG * wr);
    }
    L += yl;
    R += yr;
  }
  int roomTail() {
    if (!roomOn && p.send[0] <= 0 && p.send[1] <= 0 && p.send[2] <= 0 &&
        p.send[3] <= 0 && caught.wet <= 0 && caught.hwet <= 0)
      return 0;
    if (tailN < 0 || tailOf[0] != p.decay || tailOf[1] != p.roomTone) {
      tailOf[0] = p.decay;
      tailOf[1] = p.roomTone;
      room_.SetShape(p.decay, p.roomTone);
      tailN = room_.TailSamples();
    }
    return tailN;
  }  // samples, for the host
  void into(float a, float b) {
    inRoom[0] += a;
    inRoom[1] += b;
  }
  void glide(float& g, float to) {
    if (g != to) {
      g += 0.004f * r44 * (to - g);
      if (std::fabs(to - g) < 1e-5f) g = to;
    }
  }
  void hear(int i, float a, float b) {
    const float m = std::max(std::fabs(a), std::fabs(b));
    if (m > peak[i]) peak[i] = m;
  }
  // ---- the singer's note. Pitch splits into a slow line and the wobble on it
  // (as Melodyne splits centre and modulation, but causally, so the split needs
  // 0.12 s of a note
  //      before it can be trusted, and fades in). The line is pulled to the
  //      target; the wobble is scaled on its own. A note in hand is let go only
  //      when the next is nearer by 'hold'
  static int steps(int semis) {
    static const int M[12] = {0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6};
    const int a = std::abs(semis), d = a / 12 * 7 + M[a % 12];
    return semis < 0 ? -d : d;
  }
  int nearest(int mask, float st, int cur, bool triadToo, float& at) const {
    float b = 99;
    int bq = (int)std::lround(st);
    at = st;
    for (int o = (int)st - 6; o <= (int)st + 7; o++) {
      const int a = leadRoot < 0 || !triadToo ? -1 : over(o, leadRoot);
      if ((mask >> ((o % 12 + 12) % 12) & 1) || a == 0 || a == 7 ||
          (a > 0 && a == leadThird)) {
        const float w = o + (a < 0 ? 0 : cents(a, leadThird) * 0.01f),
                    d = std::fabs(w - st) - (o == cur ? p.hold : 0);
        if (d < b) {
          b = d;
          bq = o;
          at = w;
        }
      }
    }
    return bq;
  }
  bool in(int o) const { return p.scaleMask >> ((o % 12 + 12) % 12) & 1; }
  bool seven() const { return std::bitset<12>(p.scaleMask).count() == 7; }
  int ivTarget(int i) const {
    const int s = p.iv[i].semis,
              at = p.quantize && p.tuneLead
                       ? note
                       : ivNote; /* quantized, it stands on the note the singer
                                    is moved to */
    if (!p.diatonic || !s) return at + s;
    const int d = s < 0 ? -1 : 1;
    if (seven()) {
      int o = at;
      for (int k = std::abs(steps(s)); k > 0; k--) do
          o += d;
        while (!in(o));
      return o;
    }
    for (int k = 0; k < 12; k++) {
      if (at + s - d * k != at && in(at + s - d * k)) return at + s - d * k;
      if (in(at + s + d * k)) return at + s + d * k;
    }
    return at + s;
  }  // the nearest note of the scale, the one nearer the singer if two are
  bool inTriad(int o) const {
    const int a = leadRoot < 0 ? -1 : over(o, leadRoot);
    return a == 0 || a == 7 || (a > 0 && a == leadThird);
  }  // a note of the just triad the keys hold: a quantized voice there is
  // tuned, and stops drifting, as a key is
  // the slow line: the mean pitch of the last 0.18 s of the note, one point per
  // ms. A window one vibrato period long is blind to the vibrato (its first
  // zero is at 5.6 Hz)
  void lineStart(float st) {
    lineN = lineAt = 0;
    lineSum = 0;
    lineT = 0;
    lineAdd(st);
  }
  void lineAdd(float st) {
    if (lineN && n - lineT < (int64_t)(0.001f * fs)) return;
    lineT = n;
    if (lineN == 180)
      lineSum -= line_[(lineAt - 180) & 255];
    else
      lineN++;
    line_[lineAt & 255] = st;
    lineSum += st;
    if (((++lineAt) & 255) == 0) {
      lineSum = 0;
      for (int i = 1; i <= lineN; i++) lineSum += line_[(lineAt - i) & 255];
    }
    slow = (float)(lineSum / lineN);
  }
  // At 440 the reference must cost not one bit, and under -ffast-math even
  // adding 0 reorders a sum, so that case is compiled on its own
  void follow16() {
    if (ref == 0)
      follow<false>();
    else
      follow<true>();
  }
  template <bool R>
  void follow() {
    const bool fresh = !sung;
    float vib = 0;
    const float ref = R ? this->ref : 0.f,
                st = 69 + 12 * (std::log2(fs / T) - std::log2(440.f));
    const float kt =
        1 - std::exp(-16 / (std::max(p.tuneMs, 1.f) * 0.001f * fs));
    if (voiced) {
      int m = p.scaleMask;
      if (p.tuneKeys) {
        int h = 0;
        for (int k = 0; k < 128; k++)
          if (phys[k]) h |= 1 << (k % 12);
        if (h) m = h;
      }
      const bool calm = sung && std::fabs(st - slow) < 0.75f;
      const float line =
          calm ? slow : st; /* inside a vibrato the note is judged by its
                               centre; a real step is taken at once */
      float at;
      const int q = nearest(m, line - ref, note, true, at);
      if ((q != note && !calm) || !sung) {
        since = n;
        lineStart(st);
      } else
        lineAdd(st);
      note = q;
      const float w = std::clamp(((n - since) / fs - 0.12f) / 0.2f, 0.f, 1.f),
                  mod = w * (st - slow);
      corr += kt * (p.amount * (at + ref - (st - mod)) - corr);
      wob = (p.vibrato - 1) * mod;
      float x;
      const int was = ivNote;
      ivNote = nearest(p.scaleMask, line - ref, ivNote, false, x);
      if (ivNote != was) ivSince = n;
      vib = std::clamp(((n - std::max(since, ivSince)) / fs - 0.12f) / 0.2f,
                       0.f, 1.f) *
            (st - slow);
      const float kg = 1 - std::exp(-16 / (0.02f * fs));
      for (int i = 0; i < 6; i++) {
        const float d = (float)(ivTarget(i) - ivNote);
        ivD[i] = !sung || !iv[i].on ? d : ivD[i] + kg * (d - ivD[i]);
      }
      sung = true;
    } else {
      corr += kt * (0 - corr);
      wob = 0;
      if (n - lastLive > (int64_t)(0.05f * fs)) sung = false;
    }
    leadOut = st + (p.tuneLead ? corr + wob : 0);
    // Quantize: the note itself, with the singer's vibrato, as deep as a
    // chord's voice has it, in place of a line parallel to the singer's. The
    // chord's own measure of it (dev) takes a leap for a wobble and needs 0.4 s
    // to settle; the slow line starts anew with each note. It glides there with
    // a time constant of 3 ms, within 10 cents in 15 ms after a leap. ivD
    // follows, so that switching off starts from here
    if (p.quantize) {
      const float kq = 1 - std::exp(-16 / (0.003f * fs));
      for (int i = 0; i < 6; i++) {
        const int o = ivTarget(i);
        const bool in3 = inTriad(o);
        for (int j = i; j < 18; j += 6) iv[j].jl = in3;
        const float to = keep(
            o + ref + (in3 ? cents(over(o, leadRoot), leadThird) * 0.01f : 0) +
            p.follow * 0.48f * std::tanh(vib / 0.48f));
        ivAt[i] = fresh || !iv[i].on ? to : ivAt[i] + kq * (to - ivAt[i]);
        ivD[i] = ivAt[i] - leadOut;
      }
    } else {
      for (auto& q : iv) q.jl = false;
      for (int i = 0; i < 6; i++) ivAt[i] = leadOut + ivD[i];
    }
    // each copy starts a part of a period after the first, the two sides the
    // same distance from the middle, so that none of three leans on another
    for (int i = 0; i < 6; i++) {
      float top = 0, all = 0;
      for (int j = i; j < 18; j += 6)
        if (iv[j].on) {
          top = std::max(top, iv[j].env);
          all += iv[j].env * iv[j].env;
        }
      const float to =
          top > 1e-3f ? std::sqrt(top * top / all) : share(copies(i));
      part[i] = std::fabs(to - part[i]) < 1e-4f
                    ? to
                    : part[i] + 0.05f * (to - part[i]);
    }  // by how far each has come up or died away
    for (int j = 0; j < 18; j++) {
      Voice& q = iv[j];
      const int i = j % 6, c = j / 6;
      const Params::Iv& s = p.iv[i];
      const bool on = s.on && p.harmOn && c < copies(i);
      if (on && !seat[j]) {
        if (c) std::swap(rng, rng2);
        initVoice(q, 60, c, copies(i), 60);
        if (c) {
          std::swap(rng, rng2);
          q.late = c == 1 ? 0.012f : 0.021f;
        }
        q.env = shade[j] = 0;
        q.fixed = seat[j] = true;
        if (c)
          q.next = std::max(iv[i].next, (double)n) +
                   (c == 1 ? 0.19 : 0.81) * fs /
                       (440 * std::exp2((ivAt[i] - 69) / 12));
      }
      listed[j] = on;
      if (on && s.active) {
        if (!q.on) q.panC = 99;
        q.on = q.down = true;
      } else
        q.down = false;
      if (!on && !q.on) continue;
      q.vel += 0.05f * (s.gain * part[i] - q.vel);
      if (c < copies(i)) q.fix = beside(i, c, copies(i));
    }
  }
  int copies(int i) const { return std::clamp(p.iv[i].copies, 1, 3); }
  static float share(int c) {
    static const float w[4] = {1, 1, 0.70710678f, 0.57735027f};
    return w[c];
  }  // together as loud as one
  float beside(int i, int k, int c) const {
    static const float d[4][3] = {
        {0, 0, 0}, {0, 0, 0}, {-0.35f, 0.35f, 0}, {0, 0.35f, -0.35f}};
    return c == 1 ? p.iv[i].pan * p.rangePan
                  : std::clamp((p.iv[i].pan + d[c][k]) * p.rangePan, -1.f, 1.f);
  }
  float kp = 0, kp2 = 0, kj = 0, kv = 0;
  void process(const float* x, float* L, float* R, int N) {
    jumped = false;
    if (roomOn) room_.SetShape(p.decay, p.roomTone);
    live_.pan = p.pan;
    live_.mul = 1;
    revoice();
    padPan();
    kp = 1 - std::exp(-16 / (0.07f * fs));
    kp2 = 1 - std::exp(-16 / (0.25f * fs));
    kj = 1 - std::exp(-16 / (0.02f * fs));
    kv = 1 - std::exp(-1 / (0.12f * fs));
    const float refT =
        p.refHz == 440
            ? 0
            : 12 * std::log2(p.refHz /
                             440); /* 440 gives 0 to the bit, whatever the
                                      compiler does with the division */
    if (!n) {
      ref = refT;
      std::memcpy(sendG, p.send, sizeof sendG);
    }
    Fx fl = liveFx(), fp = padFx();
    const K kl{coef(p.attackMs / 2.2f, fs), coef(p.releaseMs / 2.2f, fs), 0},
        kq{coef(p.padInMs / 2.2f, fs), coef(p.padOutMs / 2.2f, fs), 0};
    inC.SetTarget(p.fx);
    chordC.SetTarget(fl.fx);
    harmC.SetTarget(fl.hfx);
    caughtC.SetTarget(caught.fx);
    caughtH.SetTarget(caught.hfx);
    padC.SetTarget(strip(p.padFx));
    padS.SetTarget(strip(p.padFx));
    for (int i = 0; i < N; i++) {
      float m = x[i], m2 = m;
      hear(0, m, m);
      inC.Process(m, m2, m);
      buf[n & RM] = m;
      d1 += dk * (m - d1);
      d2 += dk * (d1 - d2);
      dAcc += d2;
      if ((n + 1) % DEC == 0) {
        dec[(n / DEC) & DM] = dAcc / DEC;
        dAcc = 0;
      }
      n++;
      if (n % hop == 0 && n > 4 * TMAX) detect();
      marks();
      if (state != Off) {
        const uint32_t c = catches;
        lateChord();
        if (state != Ringing) watch();
        if (c != catches) {
          fp = padFx();
          caughtC.SetTarget(caught.fx);
          caughtH.SetTarget(caught.hfx);
        }
        if (padOpen && padOpenAt >= 0 && n - padOpenAt >= (int64_t)(0.15f * fs))
          padOpen = false;
      }
      bend += 0.002f * r44 * (bendT - bend);
      ref = std::fabs(refT - ref) < 1e-6f ? refT
                                          : ref + 0.002f * r44 * (refT - ref);
      fl.bend = bend + ref;
      if (p.padFollow) fp.bend = bend + ref;
      gLead += 0.004f * r44 * (p.lead - gLead);
      if ((n & 15) == 0) {
        if (pad_.jr >= 0) sharedWobble();
        if ((n & 63) == 0) {
          leadRoot = -1;
          if (p.just) {
            bool keys = false;
            for (auto& q : live_.v)
              if (q.on && q.down) keys = true;
            const Layer& Y = keys ? live_ : pad_;
            if (Y.jr >= 0 && (keys || anyPad())) {
              leadRoot = Y.jr;
              leadThird = Y.jm;
            }
          }
        }
        follow16();
      }
      for (int k = 0; k < 4; k++) glide(sendG[k], p.send[k]);
      inRoom[0] = inRoom[1] = 0;
      float yl = 0, yr = 0;
      mix(live_, fl, kl, false, yl, yr);
      mix(pad_, fp, kq, true, yl, yr);
      float l = m;
      tw += 0.002f * r44 * ((p.tuneLead ? 1.0f : 0.0f) - tw);
      if (!p.tuneLead && tw < 1e-3f) tw = 0;
      if (p.tuneLead || tw > 0) {
        if (ld.next < n - 4000) ld.next = (double)n;
        if (n >= ld.next)
          emitLive(ld, (leadOut - 69) / 12 + std::log2(440.f), 1, true);
        l += tw * (sum(ld) - l);
      }
      l *= gLead * 0.75f;
      hear(1, l, l);
      if (sendG[0] > 0) into(sendG[0] * l, sendG[0] * l);
      float a = yl + l, b = yr + l;
      // the room, for as long as something goes in or still rings. Before it
      // sounds again it is emptied, so that it starts as new
      if (roomOn || inRoom[0] != 0 || inRoom[1] != 0) {
        if (!roomOn) {
          room_.Clear();
          room_.SetShape(p.decay, p.roomTone);
          roomOn = true;
        }
        room_.Process(inRoom[0], inRoom[1], last[0], last[1]);
        a += last[0];
        b += last[1];
        if (!room_.IsRinging() && inRoom[0] == 0 && inRoom[1] == 0) {
          roomOn = false;
          last[0] = last[1] = 0;
        }
      }
      if (cutN > 0) {
        const float w = cutN / (0.005f * fs), g = w * w * (3 - 2 * w);
        a += g * cut[0];
        b += g * cut[1];
        cutN--;
      }
      L[i] = safe(a);
      R[i] = safe(b);
    }
  }
};
