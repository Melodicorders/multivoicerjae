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
#include "engine/audio_history.h"
#include "engine/auto_voices.h"
#include "engine/caught_pad.h"
#include "engine/grain_player.h"
#include "engine/just_tuner.h"
#include "engine/layer.h"
#include "engine/layer_sound.h"
#include "engine/pad_snapshot.h"
#include "engine/period_tracker.h"
#include "engine/pitch_corrector.h"
#include "engine/pitch_detector.h"
#include "engine/pressed_keys.h"
#include "engine/random.h"
#include "engine/room.h"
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
};
struct Harm {
  using Voice = multivoicer::Voice;
  using PeriodTracker = multivoicer::PeriodTracker;
  static constexpr int MAXV = multivoicer::VoiceGroup::kMaxVoices;
  using Layer = multivoicer::Layer;
  using Fx = multivoicer::LayerSound;
  float fs;
  Params p;
  multivoicer::GrainWindow window;
  int64_t n;
  multivoicer::PitchDetector pitch;
  multivoicer::PeriodTracker periods;
  multivoicer::VoiceGroupSource source;
  multivoicer::PressedKeys keys;
  Layer live_{{&source, &periods, &pitch, &history, &window, nullptr}};
  multivoicer::CaughtPad pad_{
      {&source, &periods, &pitch, &history, &window, nullptr},
      &live_.group(),
      &keys};
  Voice ld;
  multivoicer::AutoVoices autos{
      {&source.random, &periods, &history, &window, &live_.group()}};
  multivoicer::EffectsStrip inC, padC,
      padS; /* padS: the pad's strip once more, for what a caught pad brought
               into the room */
  multivoicer::Room room_;
  float sendG[4], wetG[2];
  float padG, peak[5]; /* loudest sample since the window last looked:
                          microphone, singer, chord, harmonizer, pad */
  multivoicer::PitchCorrector corrector;
  int lastU;
  float tw;
  bool choir;
  float bend, bendT, gLead,
      ref; /* ref: semitones refHz lies above 440, gliding. Keys, notes and
              scales count from refHz; pitches (the singer's, a key + its bend)
              from 440. ivAt: the pitch each interval voice is asked to sing
              now, without its drift */
  multivoicer::Triad leadTriad;  // the triad the singer is tuned to
  float r44;                     // 44100/fs
  // The 2 MB of sound comes last: in between, it slows the rest down by 3%.
  multivoicer::AudioHistory history;
  Harm(float fs_) : fs(std::clamp(fs_, 8000.f, 384000.f)) {
    r44 = 44100 / fs;
    autos.Prepare(fs);
    room_.Prepare(fs);
    reset();
  }
  void reset() {
    history.Prepare(fs);
    std::memset((void*)&ld, 0, sizeof ld);
    n = 0;
    pitch.Prepare(fs, history.coarse_step());
    periods.Prepare(fs);
    source = multivoicer::VoiceGroupSource();
    inC.Prepare(fs, 1);
    for (multivoicer::EffectsStrip* c : {&padC, &padS}) c->Prepare(fs);
    room_.Reset();
    for (float& g : sendG) g = 0;
    wetG[0] = wetG[1] = 0;
    padG = 1;
    for (auto& v : peak) v = 0;
    corrector.Prepare(fs);
    lastU = effU();
    choir = p.pan.mode == multivoicer::PanMode::kChoir;
    tw = 0;
    autos.Reset();
    hush();
    keys.LiftAll();
    bend = bendT = ref = 0;
    gLead = 0;
    live_.Prepare(fs, p.pan);
    leadTriad = {-1, multivoicer::Third::kMajor};
    {
      const Params now = p;
      p = Params();
      pad_.Prepare(fs, now.pan, liveFx());
      p = now;
    } /* as in a new engine, whatever is set, or a second export would differ
         from the first at its first catch */
    ld.next_grain = 0;
  }
  void hush() { autos.ClearDelays(); }
  // Forget the singer and the keys but keep a ringing pad, for when the host
  // merely stops and restarts the audio
  void restart() {
    hush();
    room_.Cut();
    live_.group().tuner().ForgetTriad();
    live_.group().tuner().CancelJudgement();
    leadTriad.root = -1;
    for (auto& x : live_.group()) x.is_on = false;
    keys.LiftAll();
    history.Clear();
    pitch.Clear();
    periods.Clear(n);
    pad_.Restart();
  }
  // The host moved the playhead. Some hosts then repeat the note-on of every
  // note already sounding, without a note-off: do not count those as a second
  // finger
  //    What delays and choruses hold from before is heard on for 5 ms, falling
  bool jumped = false;
  void jump() {
    autos.Jump();
    for (multivoicer::EffectsStrip* c : {&padC, &padS}) c->Jump();
    live_.Jump();
    pad_.layer().Jump();
    room_.Cut();
    jumped = true;
    keys.ForgetRepeats();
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
  Fx padFx() const {
    Fx f = pad_.sound();
    f.formant_semitones += p.padFormant;
    f.auto_formant_semitones += p.padFormant;
    if (pad_.follows_keys()) f.bend = bend + ref;
    return f;
  }
  // To be called before every event, since the knobs may have moved.
  void setPad() { pad_.Set({p.padLenMs, p.padMotion, p.padWidth, rules()}); }
  void setSustain(bool on) {
    setPad();
    pad_.SetSustain(on, liveFx());
  }
  void setPadFollow(bool f) {
    setPad();
    pad_.SetFollowsKeys(f);
  }
  using Shot = multivoicer::PadSnapshot;
  bool save(Shot& s) const { return pad_.Save(s); }
  void load(const Shot& s, bool open = false) {
    setPad();
    pad_.Load(s, open);
  }
  // are exactly these keys down now?
  bool sameKeys(const Shot& s) const {
    bool a[128] = {};
    for (int i = 0; i < s.num_notes; i++)
      if (!s.notes[i].is_auto && s.notes[i].key >= 0 && s.notes[i].key < 128)
        a[s.notes[i].key] = true;
    for (int k = 0; k < 128; k++)
      if (a[k] != keys.IsDown(k)) return false;
    return true;
  }
  // ---- keys
  multivoicer::PlayingRules rules() const {
    return {p.slideMs, p.maxSlide, p.scaleMask, p.just};
  }
  multivoicer::NoteStart liveNote() const { return {effU()}; }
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
      if (keys.IsDown(k)) {
        float g = 0;
        for (auto& x : live_.group())
          if (x.is_on && x.is_held && x.key == k) {
            g = x.level;
            x.is_held = false;
            x.release_speed = 3;
          }
        if (g > 0) live_.group().StartNote(k, k, g, {U}, n);
      }
    live_.group().Balance(n);
    live_.group().tuner().ExpectNewChord();
    live_.group().Retune(rules(), n);
  }
  void noteOn(int key, float vel) {
    if (key < 0 || key > 127) return;
    keys.Press(key, jumped);
    const float g = 0.35f + 0.65f * vel;
    live_.group().Press(key, g, liveNote(), rules(), n);
    setPad();
    pad_.Press(key, g);
  }
  void noteOff(int key) {
    if (key < 0 || key > 127) return;
    if (!keys.Lift(key)) return;
    live_.group().Lift(key, rules(), n);
    setPad();
    pad_.Lift(key);
  }
  // the pitch class of a key above a root
  static int over(int key, int root) {
    return multivoicer::PitchClass(key - root);
  }
  void setJust(bool on) {
    if (on == p.just) return;
    p.just = on;
    for (Layer* Y : {&live_, &pad_.layer()}) {
      if (Y == &pad_.layer() && !pad_.follows_keys())
        continue; /* a held pad stays as caught */
      if (on) {
        Y->group().tuner().ExpectNewChord();
        Y->group().Retune(rules(), n);
      } else {
        Y->group().ReleaseTuning(n);
      }
    }
  }
  void allOff() {
    hush();
    live_.group().tuner().ForgetTriad();
    for (auto& x : live_.group()) x.is_held = false;
    pad_.LiftAll();
    keys.LiftAll();
  }  // hosts send this when the transport stops: a held pad survives it
  void emitLive(Voice& x, float lt, float phi, bool lead) {
    multivoicer::AddSungGrain({lt, phi}, periods, lead, n, fs, x);
  }
  float sum(Voice& x) { return x.grains.Play(n, history, window); }
  static float safe(float x) {
    const float a = std::fabs(x);
    if (a <= 0.7f) return x;
    const float y = 0.7f + 0.29f * std::tanh((a - 0.7f) / 0.29f);
    return x < 0 ? -y : y;
  }  // linear below -3 dBFS, never reaches 0
  static float coef(float ms, float fs) {
    return ms <= 0 ? 1 : 1 - std::exp(-1 / (ms * 0.001f * fs));
  }
  // one layer, one sample, added to the output
  void mix(Layer& Y, const Fx& f, bool pad, float& L, float& R) {
    multivoicer::LayerFrame frame = Y.PlayVoices(f, pad_.wobble(), n);
    if (!pad) autos.Process(n, frame.auto_left, frame.auto_right);
    Y.Finish(f, n, frame);
    float yl = frame.left, yr = frame.right, fl = frame.auto_left,
          fr = frame.auto_right;
    if (!pad) {
      hear(2, yl, yr);
      hear(3, fl, fr);
    }
    float wl = 0, wr = 0;
    if (pad) {
      glide(wetG[0], f.room_send);
      glide(wetG[1], f.auto_room_send);
      if (wetG[0] > 0 || wetG[1] > 0) {
        wl = wetG[0] * yl + wetG[1] * fl;
        wr = wetG[0] * yr + wetG[1] * fr;
        padS.Process(wl, wr, 0);
      }
    } else if (sendG[1] > 0 || sendG[2] > 0)
      room_.Send(sendG[1] * yl + sendG[2] * fl, sendG[1] * yr + sendG[2] * fr);
    yl += fl;
    yr += fr;
    if (pad) {
      padC.Process(yl, yr, 0);
      padG += 0.004f * r44 * (p.padGain - padG);
      yl *= padG;
      yr *= padG;
      hear(4, yl, yr);
      if (sendG[3] > 0 || wetG[0] > 0 || wetG[1] > 0)
        room_.Send(sendG[3] * yl + padG * wl, sendG[3] * yr + padG * wr);
    }
    L += yl;
    R += yr;
  }
  int roomTail() {
    if (!room_.IsRunning() && p.send[0] <= 0 && p.send[1] <= 0 &&
        p.send[2] <= 0 && p.send[3] <= 0 && pad_.sound().room_send <= 0 &&
        pad_.sound().auto_room_send <= 0)
      return 0;
    room_.SetShape(p.decay, p.roomTone);
    return room_.FindTailSamples();
  }  // samples, for the host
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
    s.drift_cents = f.drift_cents;
    s.formant_tracking = p.formantTrack;
    s.formant_semitones = f.auto_formant_semitones;
    s.rules = rules();
    return s;
  }
  multivoicer::CorrectionSettings correction() const {
    const int held = p.tuneKeys ? keys.FindPitchClasses() : 0;
    const int mask = held ? held : p.scaleMask;
    return {p.tuneLead, mask,      p.scaleMask, p.tuneMs,
            p.amount,   p.vibrato, p.hold};
  }
  void process(const float* x, float* L, float* R, int N) {
    jumped = false;
    room_.SetShape(p.decay, p.roomTone);
    live_.group().SetPan(p.pan, 1);
    revoice();
    setPad();
    pad_.StartBlock();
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
    const float attack = coef(p.attackMs / 2.2f, fs),
                release = coef(p.releaseMs / 2.2f, fs);
    live_.Set({attack, release, p.formantTrack, 0, rules()});
    pad_.layer().Set({coef(p.padInMs / 2.2f, fs), coef(p.padOutMs / 2.2f, fs),
                      p.formantTrack, p.padMotion, rules()});
    autos.Set(autoSettings(fl, attack, release));
    inC.SetTarget(p.fx);
    live_.SetEffects(fl);
    pad_.layer().SetEffects(pad_.sound());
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
      if (pad_.Update(fl)) {
        fp = padFx();
        pad_.layer().SetEffects(pad_.sound());
      }
      bend += 0.002f * r44 * (bendT - bend);
      ref = std::fabs(refT - ref) < 1e-6f ? refT
                                          : ref + 0.002f * r44 * (refT - ref);
      fl.bend = bend + ref;
      if (pad_.follows_keys()) fp.bend = bend + ref;
      gLead += 0.004f * r44 * (p.lead - gLead);
      if ((n & 15) == 0) {
        if (pad_.layer().group().tuner().triad().root >= 0) pad_.UpdateWobble();
        if ((n & 63) == 0) {
          leadTriad.root = -1;
          if (p.just) {
            bool any = false;
            for (auto& q : live_.group())
              if (q.is_on && q.is_held) any = true;
            const Layer& Y = any ? live_ : pad_.layer();
            if (Y.group().tuner().triad().root >= 0 &&
                (any || pad_.HasVoices())) {
              leadTriad = Y.group().tuner().triad();
            }
          }
        }
        corrector.Update(correction(), leadTriad, ref, pitch, periods, n);
        autos.Follow(corrector, pitch.voiced(), leadTriad, ref, n);
      }
      for (int k = 0; k < 4; k++) glide(sendG[k], p.send[k]);
      float yl = 0, yr = 0;
      mix(live_, fl, false, yl, yr);
      mix(pad_.layer(), fp, true, yl, yr);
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
      if (sendG[0] > 0) room_.Send(sendG[0] * l, sendG[0] * l);
      float a = yl + l, b = yr + l;
      room_.Process(a, b);
      L[i] = safe(a);
      R[i] = safe(b);
    }
  }
};
