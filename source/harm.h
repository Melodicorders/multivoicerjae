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
#include "engine/audio_history.h"
#include "engine/auto_voices.h"
#include "engine/copy_leveler.h"
#include "engine/grain_player.h"
#include "engine/just_tuner.h"
#include "engine/period_tracker.h"
#include "engine/pitch_corrector.h"
#include "engine/pitch_detector.h"
#include "engine/random.h"
#include "engine/voice.h"
#include "engine/voice_group.h"
#include "engine/vowel.h"
#include "music/interval.h"
#include "music/just_intonation.h"
#include "music/pan_shape.h"
#include "music/scale.h"

struct Params {
  float attackMs = 15, releaseMs = 120, slideMs = 250;
  int maxSlide =
      5;  // slideMs: time to cover 95% of the interval; below 10 = re-attack.
          // maxSlide: 1, 2, one step of the scale, 5, 12 semitones, no limit
  multivoicer::PanShape pan;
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
  using Voice = multivoicer::Voice;
  using PeriodTracker = multivoicer::PeriodTracker;
  static constexpr int MAXV = multivoicer::VoiceGroup::kMaxVoices, NSL = 8;
  struct Layer {
    multivoicer::VoiceGroup group;
    float nSm = 1, gain = 0, hgain = 0;
  };
  struct Fx {
    float gain, drift, follow, formant, bend;
    int unison;
    multivoicer::PanShape pan;
    multivoicer::EffectsSettings fx;
    float hgain, hformant;
    multivoicer::EffectsSettings hfx;
    float wet = 0, hwet = 0;
  };  // what a layer is playing with. h: its harmonizer voices. wet: its send
      // into the room
  enum { Off, Armed, Catching, Ringing };
  float fs;
  Params p;
  multivoicer::GrainWindow window;
  int64_t n;
  multivoicer::PitchDetector pitch;
  multivoicer::PeriodTracker periods;
  multivoicer::VoiceGroupSource source;
  Layer live_{{false, &source}}, pad_{{true, &source}};
  multivoicer::Vowel sl[NSL];
  Voice ld;
  multivoicer::CopyLeveler padLevelers[6];  // for the copies of its automatic
                                            // voices
  multivoicer::AutoVoices autos{
      {&source.random, &periods, &history, &window, &live_.group}};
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
  multivoicer::PitchCorrector corrector;
  int lastU;
  float tw;
  bool choir;
  uint8_t phys[128]; /* how many times each key is down: overlapping repeats in
                        a clip count twice */
  float bend, bendT, gLead,
      ref; /* ref: semitones refHz lies above 440, gliding. Keys, notes and
              scales count from refHz; pitches (the singer's, a key + its bend)
              from 440. ivAt: the pitch each interval voice is asked to sing
              now, without its drift */
  bool sustain, padOpen, pressedLive;
  int state, curSlot;
  int64_t t0, padOpenAt, pressAt, chordAt;
  Fx caught;
  uint32_t catches;
  float padAt, padDir, padWob;
  multivoicer::Triad leadTriad;  // the triad the singer is tuned to
  float r44;                     // 44100/fs
  // The 2 MB of sound comes last: in between, it slows the rest down by 3%.
  multivoicer::AudioHistory history;
  Harm(float fs_) : fs(std::clamp(fs_, 8000.f, 384000.f)) {
    r44 = 44100 / fs;
    autos.Prepare(fs);
    room_.Prepare(fs);
    roomOn = false;
    reset();
  }
  void reset() {
    history.Prepare(fs);
    std::memset(sl, 0, sizeof sl);
    std::memset((void*)&ld, 0, sizeof ld);
    n = 0;
    pitch.Prepare(fs, history.coarse_step());
    periods.Prepare(fs);
    source = multivoicer::VoiceGroupSource();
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
    corrector.Prepare(fs);
    lastU = effU();
    choir = p.pan.mode == multivoicer::PanMode::kChoir;
    tw = 0;
    autos.Reset();
    for (auto& leveler : padLevelers) leveler.Prepare(fs);
    hush();
    std::memset(phys, 0, sizeof phys);
    bend = bendT = ref = 0;
    gLead = 0;
    for (Layer* y : {&live_, &pad_}) {
      y->group.Prepare(fs, p.pan);
      y->nSm = 1;
      y->gain = y->hgain = 0;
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
    leadTriad = {-1, multivoicer::Third::kMajor};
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
    ld.next_grain = 0;
  }
  void hush() { autos.ClearDelays(); }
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
    live_.group.tuner().ForgetTriad();
    live_.group.tuner().CancelJudgement();
    leadTriad.root = -1;
    for (auto& x : live_.group) x.is_on = false;
    std::memset(phys, 0, sizeof phys);
    history.Clear();
    pitch.Clear();
    periods.Clear(n);
    if (state == Catching) state = curSlot >= 0 && anyPad() ? Ringing : Armed;
  }
  bool anyPad() const {
    for (auto& x : pad_.group)
      if (x.is_on && x.is_held && x.vowel >= 0) return true;
    return false;
  }
  // The host moved the playhead. Some hosts then repeat the note-on of every
  // note already sounding, without a note-off: do not count those as a second
  // finger
  //    What delays and choruses hold from before is heard on for 5 ms, falling
  bool jumped = false;
  void jump() {
    autos.Jump();
    for (multivoicer::EffectsStrip* c :
         {&chordC, &harmC, &caughtC, &caughtH, &padC, &padS})
      c->Jump();
    empty();
    jumped = true;
    for (auto& c : phys) c = std::min<uint8_t>(c, 1);
  }
  int effU() const {
    return p.pan.mode == multivoicer::PanMode::kChoir
               ? 3
               : std::clamp(p.unison, 1, 3);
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
  // ---- the catch. Pressing Sustain keeps the next padLenMs of vowel, the
  // chord, and every effect as set at that moment.
  //      Until that stretch is complete the pad already rings on the part of
  //      this vowel sung so far, then moves over to the full catch. Pressed in
  //      a pause, it takes the vowel just finished (within 0.3 s); otherwise it
  //      waits for the next one.
  int64_t span() const {
    return (int64_t)std::min(p.padLenMs * 0.001f * fs,
                             0.85f * multivoicer::Vowel::kMaxSamples);
  }
  void setSustain(bool on) {
    if (on == sustain) return;
    sustain = on;
    if (!on) {
      state = Off;
      padOpen = false;
      for (auto& x : pad_.group)
        if (x.is_on) {
          x.is_held = false;
          if (x.vowel < 0) x.is_on = false;
        }
      return;
    }
    curSlot = -1;
    pressedLive = periods.is_held();
    pressAt = n;
    chordAt = -1;
    takeChord();
    if (periods.is_held()) {
      state = Catching;
      t0 = n;
      const int s = grab(
          std::max(n - span(), periods.held_since() - (int64_t)(0.02f * fs)), n,
          0.03f);
      if (s >= 0) give(s);
    } else if (n - periods.last_held() < (int64_t)(0.3f * fs)) {
      const int s = grab(periods.last_held() - span(), n, 0.04f);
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
      for (auto& q : live_.group)
        if (q.is_on && q.is_held && !q.release_in) any = true;
      if (!any) return;
    } else
      take(catchFx());
    padPan();
    catches++;
    int k = 0;
    for (auto& x : pad_.group)
      if (x.is_on && x.is_held) {
        x.is_held = false;
        if (x.vowel < 0) x.is_on = false;
      }
    bool any = false;
    for (const auto& q : live_.group)
      if (q.is_on && q.is_held && (!late || !q.release_in)) any = true;
    for (const auto& q : live_.group)
      if (any ? (q.is_on && q.is_held && (!late || !q.release_in))
              : (!late && q.is_on && !q.is_held && q.released_at > 0 &&
                 n - q.released_at < (int64_t)(0.1f * fs))) {
        Voice& x = pad_.group.FindFreeVoice();
        x = q;
        x.is_held = true;
        x.released_at = 0;
        x.grains.Clear();
        x.envelope = 0;
        x.release_in = 0;
        x.release_speed = 1;
        x.vowel = -1;
        x.split_at = -1000000;
        x.next_grain = (double)n;
        k++;
      }
    pad_.group.tuner().Adopt(live_.group.tuner().triad(), n);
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
      for (auto& x : pad_.group)
        if (x.is_on && !(kept && x.is_held))
          x.bend_offset += caught.bend - f.bend;
    caught = f;
  }
  void padPan() { pad_.group.SetPan(caught.pan, p.padWidth); }
  void give(int s) {
    curSlot = s;
    for (auto& x : pad_.group)
      if (x.is_on && x.is_held) {
        const bool first = x.vowel < 0;
        x.vowel = s;
        if (first) {
          x.vowel_home = 0.5f + 0.35f * source.random.Next();
          x.direction = source.random.Next() > 0 ? 1 : -1;
          x.next_grain = n + 4 +
                         (0.25f + 0.25f * source.random.Next()) * fs /
                             (440 * std::exp2((x.key - 69) / 12.f));
        }
        x.vowel_position = std::clamp(x.vowel_home * (sl[s].num_periods - 1),
                                      0.f, (float)(sl[s].num_periods - 1));
        x.period = (int)x.vowel_position;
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
    if (state == Armed && periods.is_held()) {
      bool keys = false, kept = false;
      for (auto& x : live_.group)
        if (x.is_on && x.is_held) keys = true;
      for (auto& x : pad_.group)
        if (x.is_on && x.is_held) kept = true;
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
    const bool ended =
        !periods.is_held() && n - periods.last_held() > (int64_t)(0.03f * fs);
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
    a = std::max(
        {a, n - multivoicer::AudioHistory::kSamples + 4096, (int64_t)1});
    static const float Q[6] = {0.95f, 0.92f, 0.88f, 0.82f, 0.74f, 0.62f},
                       D[6] = {0.03f, 0.035f, 0.045f, 0.06f, 0.08f, 0.12f};
    const int64_t lo =
        std::max<int64_t>(2, periods.count() - PeriodTracker::kPeriods + 2);
    int64_t bh = -1, bl = 0, bs = 0;
    for (int q = 0; q < 6; q++) {
      const int64_t want =
          (int64_t)(q < 3 ? std::max(need * fs, 0.45f * (b - a)) : need * fs);
      bs = 0;
      int64_t i = periods.count() - 1;
      while (i > lo && periods.period(i).sample +
                               (int64_t)(1.8f * periods.period(i).length) + 4 >=
                           n)
        i--;
      while (i > lo && periods.period(i).sample >= a) {
        auto ok = [&](int64_t k) {
          const PeriodTracker::Period &m = periods.period(k),
                                      &w = periods.period(k - 1);
          return k > lo && m.voiced && w.voiced && m.sample >= a &&
                 m.similarity > Q[q] &&
                 std::fabs(m.length / w.length - 1) < D[q] &&
                 m.rms > (q < 4 ? 0.12f : 0.07f) * pitch.level();
        };
        if (!ok(i)) {
          i--;
          continue;
        }
        int64_t j = i;
        while (ok(j) && i - j < multivoicer::Vowel::kMaxPeriods - 1) j--;
        const int64_t d = periods.period(i).sample - periods.period(j).sample;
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
    for (int64_t k = bl; k <= bh; k++) mx = std::max(mx, periods.period(k).rms);
    while (bh - bl > 5 && periods.period(bh).rms < 0.35f * mx) bh--;
    while (bh - bl > 5 && periods.period(bl).rms < 0.35f * mx) bl++;
    if (bh - bl > 12) {
      bh--;
      bl++;
    }
    const int s = freeSlot();
    multivoicer::Vowel& S = sl[s];
    const int64_t base = periods.period(bl).sample -
                         (int64_t)(1.8f * periods.period(bl).length) - 8,
                  end = periods.period(bh).sample +
                        (int64_t)(1.8f * periods.period(bh).length) + 8;
    S.num_samples =
        (int)std::min<int64_t>(end - base, multivoicer::Vowel::kMaxSamples);
    float tot = 0;
    int c = 0;
    float tmp[multivoicer::Vowel::kMaxPeriods];
    for (int64_t k = bl; k <= bh && c < multivoicer::Vowel::kMaxPeriods; k++) {
      const PeriodTracker::Period& m = periods.period(k);
      const float at = (float)(m.place - base);
      if (at + 1.8f * m.length + 4 > S.num_samples) break;
      S.place[c] = at;
      S.length[c] = m.length;
      S.gain[c] = m.rms;
      tot += m.rms;
      tmp[c] = m.length;
      c++;
    }
    if (c < 4) return -1;
    S.num_periods = c;
    std::nth_element(tmp, tmp + c / 2, tmp + c);
    const float med = tmp[c / 2],
                tgt = std::max(tot / c, 0.35f * pitch.level());
    for (int k = 0; k < c; k++) {
      S.gain[k] = tgt / std::max(S.gain[k], 1e-6f);
      S.pitch_offset[k] =
          std::clamp(std::log2(med / S.length[k]), -0.06f, 0.06f);
    }
    for (int k = 0; k < S.num_samples; k++) S.samples[k] = history.At(base + k);
    return s;
  }
  int freeSlot() {
    float e[NSL] = {0};
    for (auto& x : pad_.group)
      if (x.is_on) {
        if (x.vowel >= 0)
          e[x.vowel] =
              std::max(e[x.vowel], 0.001f + x.envelope + (x.is_held ? 1 : 0));
        for (int i = 0; i < NSL; i++)
          if (x.grains.IsPlaying(sl[i]))
            e[i] = std::max(e[i], 0.001f + x.envelope);
      }
    if (curSlot >= 0) e[curSlot] += 1;
    int b = 0;
    for (int i = 1; i < NSL; i++)
      if (e[i] < e[b]) b = i;
    if (e[b] > 0)
      for (auto& x : pad_.group)
        if (x.is_on && x.vowel == b) x.is_on = false;
    return b;
  }
  // held chord: the pad keeps the chord it caught. follow keys: it plays
  // whatever you play, with the caught vowel
  void setPadFollow(bool f) {
    if (f == p.padFollow) return;
    p.padFollow = f;
    if (!sustain || !f) return;
    for (auto& x : pad_.group)
      if (x.is_on && x.is_held && !phys[x.key]) x.is_held = false;
    for (int k = 0; k < 128; k++)
      if (phys[k]) {
        bool has = false;
        for (auto& x : pad_.group)
          if (x.is_on && x.is_held && x.key == k) has = true;
        if (!has) pad_.group.Press(k, 1, padNote(), rules(), n);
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
    float at[multivoicer::Vowel::kMaxPeriods],
        T[multivoicer::Vowel::kMaxPeriods], g[multivoicer::Vowel::kMaxPeriods],
        dev[multivoicer::Vowel::kMaxPeriods];
    int16_t pcm[CAP];
  };
  bool save(Shot& s) const {
    if (!sustain || (state != Ringing && state != Catching) || curSlot < 0)
      return false;
    const multivoicer::Vowel& S = sl[curSlot];
    if (S.num_periods < 4) return false;
    int d = std::max(1, (int)std::ceil(fs / 48000 - 0.01f));
    while (S.num_samples / d > CAP) d++;
    s.fs = fs / d;
    s.len = S.num_samples / d;
    s.n = S.num_periods;
    float mx = 1e-6f;
    for (int i = 0; i < S.num_samples; i++)
      mx = std::max(mx, std::fabs(S.samples[i]));
    s.scale = mx / 32767;
    for (int i = 0; i < s.len; i++) {
      float a = 0;
      for (int k = 0; k < d; k++) a += S.samples[i * d + k];
      s.pcm[i] = (int16_t)std::lround(
          std::clamp(a / (d * s.scale), -32767.f, 32767.f));
    }
    for (int k = 0; k < S.num_periods; k++) {
      s.at[k] = S.place[k] / d;
      s.T[k] = S.length[k] / d;
      s.g[k] = S.gain[k];
      s.dev[k] = S.pitch_offset[k];
    }
    s.fx = caught;
    s.jr = pad_.group.tuner().triad().root;
    s.jm = static_cast<int>(pad_.group.tuner().triad().third);
    s.open = false;
    s.nv = 0;
    if (!p.padFollow)
      for (auto& x : pad_.group)
        if (x.is_on && x.is_held && s.nv < MAXV)
          s.v[s.nv++] = {x.key,          x.copy,       x.copies,
                         x.side,         x.group,      x.level,
                         x.target,       x.spread,     x.formant_offset,
                         x.glide_factor, x.vowel_home, x.just_target,
                         x.is_just,      x.is_auto,    x.auto_pan};
    s.used = true;
    s.v3 = false;
    return true;
  }
  // its keys, if it has any. Up to baseline-4 a catch took the automatic voices
  // too: a pad of nothing else still rings them open: the vowel alone, waiting
  // for its chord as it did
  void load(const Shot& s, bool open = false) {
    for (auto& x : pad_.group)
      if (x.is_on && x.is_held) {
        x.is_held = false;
        if (x.vowel < 0) x.is_on = false;
      }
    sustain = true;
    state = Ringing;
    padOpen = open;
    padOpenAt = pressAt = chordAt = -1;
    curSlot = -1;
    const int c = freeSlot();
    multivoicer::Vowel& S = sl[c];
    const float r = fs / s.fs;
    S.num_samples = std::min((int)(s.len * r), multivoicer::Vowel::kMaxSamples);
    S.num_periods = s.n;
    if (std::fabs(r - 1) < 1e-4f)
      for (int i = 0; i < S.num_samples; i++) S.samples[i] = s.pcm[i] * s.scale;
    else
      for (int i = 0; i < S.num_samples; i++) {
        const double q = i / (double)r;
        const int k = std::min((int)q, s.len - 2);
        const float f = (float)(q - k);
        S.samples[i] = (s.pcm[k] + f * (s.pcm[k + 1] - s.pcm[k])) * s.scale;
      }
    for (int k = 0; k < s.n; k++) {
      S.place[k] = std::min(s.at[k] * r, (float)(S.num_samples - 1));
      S.length[k] = s.T[k] * r;
      S.gain[k] = s.g[k];
      S.pitch_offset[k] = s.dev[k];
    }
    curSlot = c;
    take(s.fx);
    padPan();
    catches++;
    pad_.group.tuner().Restore({s.jr, static_cast<multivoicer::Third>(s.jm)});
    int k = 0, last = -1, autos = 0, ev = 0;
    int8_t of[MAXV] = {0};
    bool keys = false;
    for (int i = 0; i < s.nv; i++)
      if (!s.v[i].fixed) keys = true;
    if (p.padFollow) {
      for (int q = 0; q < 128; q++)
        if (phys[q]) {
          pad_.group.Place(q, 1, padNote(), rules(), n);
          k++;
        }
    } else
      for (int i = 0; i < (open ? 0 : s.nv); i++) {
        const Shot::N& q = s.v[i];
        if (q.fixed && keys) continue;
        Voice& x = pad_.group.FindFreeVoice();
        initVoice(x, q.key, q.uni, q.U, q.tgt);
        if (q.grp != last) {
          last = q.grp;
          source.last_note++;
        }
        x.group = source.last_note;
        x.target = q.tgt;
        x.level = q.vel;
        x.side = q.sign;
        x.spread = q.pos;
        x.is_auto = q.fixed != 0;
        x.auto_pan = q.fix;
        x.formant_offset = q.rf;
        x.glide_factor = q.glideK;
        x.vowel_home = q.spot;
        x.just_target = x.just_cents = q.jt;
        x.is_just = q.jl != 0;
        x.just_share = x.is_just;
        x.is_carried = true;
        x.assigned_at = n - (int64_t)fs;
        x.split_at = -1000000;
        x.vowel = c;
        x.vowel_position = x.vowel_home * (S.num_periods - 1);
        x.period = (int)x.vowel_position;
        if (q.fixed) {
          autos++;
          if (q.U > 1) {
            int e = 0;
            for (int j = 0; j < i && !e; j++)
              if (s.v[j].fixed && s.v[j].grp == q.grp) e = of[j];
            x.even_group = of[i] = e ? e : ev = ev % 6 + 1;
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
  multivoicer::PlayingRules rules() const {
    return {p.slideMs, p.maxSlide, p.scaleMask, p.just};
  }
  multivoicer::NoteStart liveNote() const { return {effU()}; }
  multivoicer::NoteStart padNote() const {
    if (curSlot < 0) return {caught.unison};
    return {caught.unison, curSlot, sl[curSlot].num_periods};
  }
  void initVoice(Voice& x, int key, int u, int U, float from) {
    x = multivoicer::MakeVoice(key, u, U, from, n, fs, source.random);
  }
  // the number of voices per note changed: re-voice what is held, one copy
  // fading under the other
  void revoice() {
    const int U = effU(), was = lastU;
    const bool c = p.pan.mode == multivoicer::PanMode::kChoir;
    if (U == was && c == choir) return;
    choir = c;
    lastU = U;
    if (U == was && U == 1) return;
    for (int k = 0; k < 128; k++)
      if (phys[k]) {
        float g = 0;
        for (auto& x : live_.group)
          if (x.is_on && x.is_held && x.key == k) {
            g = x.level;
            x.is_held = false;
            x.release_speed = 3;
          }
        if (g > 0) live_.group.StartNote(k, k, g, {U}, n);
      }
    live_.group.Balance(n);
    live_.group.tuner().ExpectNewChord();
    live_.group.Retune(rules(), n);
  }
  int64_t gest() const { return (int64_t)(0.06f * fs); }
  void noteOn(int key, float vel) {
    if (key < 0 || key > 127) return;
    if (phys[key] < (jumped ? 1 : 250)) phys[key]++;
    const float g = 0.35f + 0.65f * vel;
    live_.group.Press(key, g, liveNote(), rules(), n);
    if (!sustain) return;
    if (!p.padFollow && !padOpen && pressAt >= 0 && n - pressAt < gest())
      chordAt = n + (int64_t)(0.03f * fs);
    if (p.padFollow)
      pad_.group.Press(key, g, padNote(), rules(), n);
    else if (padOpen) {
      if (padOpenAt < 0) padOpenAt = n;
      pad_.group.StartNote(key, key, g, padNote(), n);
      pad_.group.Balance(n);
      pad_.group.TuneAfterKey(true, rules(), n);
    }
  }  // caught without a chord: the pad takes the next one played, all that
  // comes within 0.15 s of its first key. process() then closes it
  void noteOff(int key) {
    if (key < 0 || key > 127) return;
    if (phys[key] > 0 && --phys[key] > 0) return;
    live_.group.Lift(key, rules(), n);
    if (sustain && p.padFollow) pad_.group.Lift(key, rules(), n);
  }
  // the pitch class of a key above a root
  static int over(int key, int root) {
    return multivoicer::PitchClass(key - root);
  }
  void setJust(bool on) {
    if (on == p.just) return;
    p.just = on;
    for (Layer* Y : {&live_, &pad_}) {
      if (Y == &pad_ && !p.padFollow) continue; /* a held pad stays as caught */
      if (on) {
        Y->group.tuner().ExpectNewChord();
        Y->group.Retune(rules(), n);
      } else {
        Y->group.ReleaseTuning(n);
      }
    }
  }
  void allOff() {
    hush();
    live_.group.tuner().ForgetTriad();
    if (p.padFollow) pad_.group.tuner().ForgetTriad();
    for (auto& x : live_.group) x.is_held = false;
    if (p.padFollow)
      for (auto& x : pad_.group) x.is_held = false;
    std::memset(phys, 0, sizeof phys);
  }  // hosts send this when the transport stops: a held pad survives it
  void silence() {
    hush();
    for (auto& x : live_.group) x.is_on = false;
    for (auto& x : pad_.group) x.is_on = false;
    std::memset(phys, 0, sizeof phys);
  }
  void emitLive(Voice& x, float lt, float phi, bool lead) {
    multivoicer::AddSungGrain({lt, phi}, periods, lead, n, fs, x);
  }
  // Motion also sets how much of the vowel's own wobble survives
  void emitPad(Voice& x, float lt, float phi, float follow) {
    const multivoicer::Vowel& S = sl[x.vowel];
    lt +=
        follow * p.padMotion *
        (S.pitch_offset[x.period] * (1 - x.just_share) + padWob * x.just_share);
    multivoicer::AddCaughtGrain({lt, phi}, S, p.padMotion, n, fs, source.random,
                                x);
  }
  // Unlocked pad voices each carry the wobble of the period they happen to be
  // on, like a choir. In a locked triad that would pull the ratios apart, so
  // there all of them share one wobble: a single reader that walks the caught
  // vowel back and forth
  void sharedWobble() {
    if (curSlot < 0) return;
    const multivoicer::Vowel& S = sl[curSlot];
    if (S.num_periods < 2) return;
    const float m = p.padMotion, lo = (1 - m) * 0.5f * (S.num_periods - 1),
                hi = lo + m * (S.num_periods - 1);
    padAt +=
        padDir * (0.25f + 0.5f * m) * 16 /
        std::max(S.length[std::clamp((int)padAt, 0, S.num_periods - 1)], 1.f);
    if (padAt >= hi) {
      padAt = hi;
      padDir = -1;
    }
    if (padAt <= lo) {
      padAt = lo;
      padDir = 1;
    }
    const int k = std::clamp((int)padAt, 0, S.num_periods - 2);
    const float w = std::clamp(padAt - k, 0.f, 1.f);
    padWob += kj * (S.pitch_offset[k] +
                    w * (S.pitch_offset[k + 1] - S.pitch_offset[k]) - padWob);
  }
  float sum(Voice& x) { return x.grains.Play(n, history, window); }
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
  // one layer, one sample: voices, strip, fader, added to the output
  void mix(Layer& Y, const Fx& f, const K& k, bool pad, float& L, float& R) {
    float yl = 0, yr = 0, fl = 0, fr = 0, cp[6][4];
    int act = 0, evs = 0;
    bool ended = false;
    for (auto& q : Y.group) {
      if (!q.is_on) continue;
      if (q.release_in > 0 && --q.release_in == 0) {
        q.is_held = false;
        ended = true;
      }
      if (!q.is_held && !q.released_at) q.released_at = n;
      if (!q.is_auto && (q.is_held || q.envelope > 0.05f)) act++;
      if (pad && q.vowel < 0) continue;
      if ((n & 15) == 0 || q.pan == multivoicer::kNoPan)
        Y.group.UpdateVoice(rules(), n, q);
      q.half_way += q.glide_step * (q.target - q.half_way);
      q.pitch += q.glide_step * (q.half_way - q.pitch);
      if ((n & 63) == 0) multivoicer::UpdateDrift(fs, source.random, q);
      if (n >= q.next_grain) {
        const float cents =
            f.drift * q.drift * (1 - q.just_share) +
            q.just_cents; /* independent drift is what makes voices
                                     beat, so a locked triad has none */
        const float bd = keep(f.bend + q.bend_offset),
                    lt = std::log2(440.f) +
                         (q.pitch + bd + cents * 0.01f - 69) / 12;
        const float phi = std::exp2((q.pitch - 57) * p.formantTrack / 12 +
                                    (q.is_auto ? f.hformant : f.formant) / 12 +
                                    q.formant_offset);
        if (pad)
          emitPad(q, lt, phi, f.follow);
        else
          emitLive(q, lt + f.follow * pitch.vibrato_octaves(), phi, false);
      }
      multivoicer::UpdateEnvelope(k.a, k.r, q);
      if (!q.is_on) {
        ended = true;
        continue;
      }
      const float s = sum(q) * q.envelope * q.level * 1.2f;
      if (q.even_group) {
        const int e = q.even_group - 1;
        if (!(evs >> e & 1)) {
          evs |= 1 << e;
          std::memset(cp[e], 0, sizeof cp[e]);
        }
        const float a = s * q.pan_gains[0], b = s * q.pan_gains[1];
        cp[e][0] += a;
        cp[e][1] += b;
        cp[e][2] += a * a;
        cp[e][3] += b * b;
      } else if (q.is_auto) {
        fl += s * q.pan_gains[0];
        fr += s * q.pan_gains[1];
      } else {
        yl += s * q.pan_gains[0];
        yr += s * q.pan_gains[1];
      }
    }
    if (evs)
      for (int e = 0; e < 6; e++)
        if (evs >> e & 1) {
          padLevelers[e].Process(cp[e][2], cp[e][3], true, n, cp[e][0],
                                 cp[e][1]);
          fl += cp[e][0];
          fr += cp[e][1];
        }
    if (!pad) autos.Process(n, fl, fr);
    Y.group.Update(ended, rules(), n);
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
  multivoicer::AutoSettings autoSettings(const Fx& f, float attack,
                                         float release) const {
    multivoicer::AutoSettings s = {};
    for (int i = 0; i < multivoicer::AutoSettings::kNumVoices; i++) {
      const Params::Iv& v = p.iv[i];
      s.voices[i] = {v.on && p.harmOn,
                     v.active,
                     v.semis,
                     v.pan,
                     v.gain,
                     v.delay * p.rangeDelay,
                     std::clamp(v.copies, 1, 3)};
    }
    s.pan_range = p.rangePan;
    s.is_quantized = p.quantize;
    s.is_singer_corrected = p.tuneLead;
    s.is_diatonic = p.diatonic;
    s.vibrato = p.follow;
    s.attack = attack;
    s.release = release;
    s.drift_cents = f.drift;
    s.formant_tracking = p.formantTrack;
    s.formant_semitones = f.hformant;
    s.rules = rules();
    return s;
  }
  multivoicer::CorrectionSettings correction() const {
    int mask = p.scaleMask;
    if (p.tuneKeys) {
      int held = 0;
      for (int k = 0; k < 128; k++)
        if (phys[k]) held |= 1 << (k % 12);
      if (held) mask = held;
    }
    return {p.tuneLead, mask,      p.scaleMask, p.tuneMs,
            p.amount,   p.vibrato, p.hold};
  }
  float kj = 0;
  void process(const float* x, float* L, float* R, int N) {
    jumped = false;
    if (roomOn) room_.SetShape(p.decay, p.roomTone);
    live_.group.SetPan(p.pan, 1);
    revoice();
    padPan();
    kj = 1 - std::exp(-16 / (0.02f * fs));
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
    autos.Set(autoSettings(fl, kl.a, kl.r));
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
      history.Write(m);
      n = history.end();
      pitch.Update(history);
      periods.Update(history, pitch);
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
        if (pad_.group.tuner().triad().root >= 0) sharedWobble();
        if ((n & 63) == 0) {
          leadTriad.root = -1;
          if (p.just) {
            bool keys = false;
            for (auto& q : live_.group)
              if (q.is_on && q.is_held) keys = true;
            const Layer& Y = keys ? live_ : pad_;
            if (Y.group.tuner().triad().root >= 0 && (keys || anyPad())) {
              leadTriad = Y.group.tuner().triad();
            }
          }
        }
        corrector.Update(correction(), leadTriad, ref, pitch, periods, n);
        autos.Follow(corrector, pitch.voiced(), leadTriad, ref, n);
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
        if (ld.next_grain < n - 4000) ld.next_grain = (double)n;
        if (n >= ld.next_grain)
          emitLive(ld, (corrector.pitch() - 69) / 12 + std::log2(440.f), 1,
                   true);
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
