#include <memory>

#include "Shared.hpp"
#include "engine/engine.h"
#include "engine/engine_settings.h"
#include "extra/Base64.hpp"
#include "extra/ScopedDenormalDisable.hpp"
#include "plugin/knob_recorder.h"
#include "song/pad_track.h"
#include "song/pad_track_file.h"
START_NAMESPACE_DISTRHO
class Multivoicer : public MvPlugin {
  std::unique_ptr<multivoicer::Engine> h;
  multivoicer::EngineSettings settings;
  std::atomic<float> v[kNumParameters];
  std::atomic<bool> dirty{true};
  bool pedal = false, pedalOwns = false, button = false, again = false,
       fresh = false;
  int64_t expect = -1, lastAt = -1;
  int lastKey = -1, played = 0, knob = 0;
  bool byKey = false, choosing = false, learning = false;
  int taught = -1, pressed = 0;
  int8_t sounding[128]; /* raw key -> note it started, so a key always ends what
                           it began */
  float wheel = 0, eL = 0, eR = 0;
  float mono[256];
  // where we are in the song, and what of the present belongs to it
  using PadEvent = multivoicer::PadEvent;
  using PadTrack = multivoicer::PadTrack;
  std::unique_ptr<PadTrack> track{new PadTrack};
  std::atomic<bool> loaded{false};
  bool have = false, rolling = false, born = false, bornKey = false,
       mirrored = false, takeover = false, wantChase = false, wantClear = false;
  double now = 0, from = 0, done = 0, chased = -1;
  uint32_t pass = 0;
  int64_t grabN = -1000000, quiet = 0, handsOn = 0;
  struct {
    bool on = false;
    double t = 0;
    PadEvent::Source src = PadEvent::Source::kHost;
    bool late = false; /* it waited for its chord, or a click for its vowel,
                          which came at t */
    bool mute = false; /* a click still waiting for its vowel */
  } pend;
  static float clean(float x) {
    uint32_t b;
    std::memcpy(&b, &x, 4);
    return (b & 0x7F800000u) >= 0x41000000u ? 0.f : x;
  }  // NaN, Inf and |x| >= 8 become 0; bitwise, so fast-math cannot remove it
  static float db(float x) {
    return x <= -39.5f ? 0.f : std::pow(10.f, x / 20);
  }
  int pick(int i, int hi) const { return std::clamp((int)(g(i) + .5f), 0, hi); }
  float par(int i) const {
    return v[i].load(std::memory_order_relaxed);
  }  // the parameter, as the host knows it
  float g(int i) const {
    return knobs.Setting(i);
  }  // the setting, as it is heard
  // Parameters may arrive on any thread, so setters only store; the audio
  // thread applies them here at the start of a block.
  void apply(bool commands = true) {
    multivoicer::EngineSettings& p = settings;
    p.singer.gain = db(g(kSingerLevel));
    p.chord.gain = 0.9f * db(g(kChordLevel));
    p.chord.slide_ms = g(kSlide);
    p.chord.attack_ms = g(kAttack);
    p.chord.release_ms = g(kRelease);
    p.chord.max_slide = (int)(g(kSlideLimit) + .5f);
    p.chord.wheel = wheel;
    p.chord.pan = {static_cast<multivoicer::PanMode>((int)(g(kPanMode) + .5f)),
                   g(kWidth) * .01f, g(kPanStart), g(kPanFloor) * .01f,
                   g(kPanSlope) * .01f / 12};
    p.chord.copies = (int)(g(kCopies) + .5f);
    p.chord.vibrato = g(kVibrato) * .01f;
    p.chord.drift_cents = g(kDrift);
    p.chord.formant_semitones = g(kFormant);
    p.singer.is_corrected = g(kTuneOn) > .5f;
    p.singer.speed_ms = g(kTuneSpeed);
    p.singer.amount = g(kTuneAmount) * .01f;
    p.singer.vibrato = g(kTuneVibrato) * .01f;
    p.singer.hold = g(kTuneHold) * .01f;
    p.singer.follows_keys = g(kTuneTarget) > .5f;
    p.autos.is_diatonic = g(kScale) > .5f;
    // the microphone's strip, then the three on the way out
    multivoicer::EffectsSettings& f = p.microphone_effects;
    f.enabled = g(kInputEffectsOn) > .5f;
    f.gate_db = g(kInputGate);
    f.high_pass_hz = g(kInputHighPass);
    f.de_ess_percent = g(kInputDeEss);
    f.threshold_db = g(kInputThreshold);
    f.ratio = g(kInputRatio);
    f.drive_percent = g(kInputDrive);
    f.low_boost_hz = g(kInputLowBoostHz);
    f.low_boost_db = g(kInputLowBoost);
    f.high_boost_hz = g(kInputHighBoostHz);
    f.high_boost_db = g(kInputHighBoost);
    f.low_pass_hz = g(kInputLowPass);
    f.drive_model =
        static_cast<multivoicer::DriveModel>(pick(kInputDriveModel, 2));
    auto strip = [&](multivoicer::EffectsSettings& q, int at, int model) {
      q.enabled = g(at) > .5f;
      q.high_pass_hz = g(at + 1);
      q.drive_percent = g(at + 2);
      q.low_boost_hz = g(at + 3);
      q.low_boost_db = g(at + 4);
      q.high_boost_hz = g(at + 5);
      q.high_boost_db = g(at + 6);
      q.low_pass_hz = g(at + 7);
      q.drive_model = static_cast<multivoicer::DriveModel>(pick(model, 2));
    };
    strip(p.chord.effects, kChordEffectsOn, kChordDriveModel);
    strip(p.autos.effects, kAutoEffectsOn, kAutoDriveModel);
    strip(p.pad.effects, kPadEffectsOn, kPadDriveModel);
    if (g(kRetiredTone) < 99.5f)
      p.chord.effects.low_pass_hz = std::min(
          p.chord.effects.low_pass_hz,
          std::max(
              300.f,
              250 *
                  std::pow(72.f,
                           g(kRetiredTone) *
                               .01f)));  // Tone, from a project made with 0.0.1
    p.autos.is_on = g(kAutoOn) > .5f;
    p.autos.gain = 0.9f * db(g(kAutoLevel));
    p.autos.formant_semitones = g(kAutoFormant);
    for (int i = 0; i < kNumAutoVoices; i++)
      p.autos.voices[i] = {
          g(AutoVoiceParameter(i, kAutoVoiceOn)) > .5f,
          g(kAutoVoiceActive + i) > .5f,
          (int)std::lround(g(AutoVoiceParameter(i, kAutoVoiceInterval))),
          g(AutoVoiceParameter(i, kAutoVoicePan)) * .01f,
          db(g(AutoVoiceParameter(i, kAutoVoiceLevel))),
          g(kAutoVoiceDelay + i),
          pick(kAutoVoiceCopies + i, 3)};
    p.autos.pan_range = g(kAutoPanRange) * .01f;
    p.autos.delay_range = g(kAutoDelayRange) * .01f;
    p.autos.is_quantized = g(kAutoQuantize) > .5f;
    p.reference_hz = g(kReferenceHz);
    p.chord.effects.chorus = g(kChordChorus) * .01f;
    p.autos.effects.chorus = g(kAutoChorus) * .01f;
    p.pad.effects.chorus = g(kPadChorus) * .01f;
    p.singer.room_send = g(kSingerRoom) * .01f;
    p.chord.room_send = g(kSingerRoom + 1) * .01f;
    p.autos.room_send = g(kSingerRoom + 2) * .01f;
    p.pad.room_send = g(kSingerRoom + 3) * .01f;
    p.room_decay_seconds = g(kRoomDecay);
    p.room_tone = g(kRoomTone) * .01f;

    const int si = pick(kScale, multivoicer::kNumScales - 1);
    int m = si == multivoicer::kCustomScale ? (int)(g(kScaleMask) + .5f) & 0xFFF
                                            : multivoicer::kScales[si].mask;
    if (!m) m = 1;
    const int k = pick(kKey, 11);
    p.scale_mask = multivoicer::ScaleMaskInKey(m, k);
    p.pad.gain = db(g(kPadLevel));
    p.pad.width = g(kPadWidth) * .01f;
    p.pad.motion = g(kPadMotion) * .01f;
    p.pad.formant_semitones = g(kPadFormant);
    p.pad.attack_ms = g(kPadAttack);
    p.pad.release_ms = g(kPadRelease);
    p.pad.length_ms = g(kPadLength);
    h->Set(p);
    {
      const bool f = g(kPadNotes) > .5f;
      if (!f && h->pad().follows_keys() && h->pad().is_on() && rolling &&
          hostIsRecording && h->pad().HasVoices()) {
        pend.on = true;
        pend.t = now;
        pend.src = Click;
        pend.late = pend.mute = false;
      } /* it was filed without keys, since it followed them. From here on it
           keeps these */
      h->SetPadFollowsKeys(f);
    }
    h->SetJustIntonation(g(kJustTriads) > .5f);
    float late = 0;
    for (const auto& q : p.autos.voices)
      late = std::max(
          late,
          q.delay_ms * p.autos.delay_range); /* one just switched off still
                                                     has its tail to play */
    fades = (uint32_t)(0.0022f *
                       std::max(p.chord.release_ms + late / 2.2f,
                                p.pad.release_ms) *
                       h->sample_rate());
    if (!commands) return;
    const bool b = g(kSustain) > .5f, a = g(kCatchAgain) > .5f;
    if (h->now() < quiet) {
    } else if (b != button)
      byParameter(b);
    button = b;
    if (a && !again && h->pad().is_on() && h->now() >= quiet)
      grab(true, rolling && hostIsRecording ? Click : Host);
    again = a;
    const int t = (int)std::lround(g(kTranspose));
    if (t != knob) {
      knob = t;
      byKey = bornKey = false;
    }
  }
  uint32_t fades =
      0;  // samples until every release and delay is over. The room comes on
          // top, and may begin or end without a setting being touched, so the
          // host is told at the end of each block
  int base() const { return (int)(g(kCatchKey) + .5f); }
  int offset() const { return byKey ? played : knob; }
  void choose(int key) {
    played = std::clamp(key - base() - kMiddle, -24, 24);
    byKey = true;
    bornKey = rolling;
    note(PadEvent::Kind::kTranspose, Host, played);
  }
  void lift(int a) {
    if (sounding[a] >= 0) {
      h->NoteOff(sounding[a]);
      sounding[a] = -1;
    }
  }
  // Button, pedal and keys all lead here, and the last action wins
  static constexpr PadEvent::Source Host = PadEvent::Source::kHost;
  static constexpr PadEvent::Source Click = PadEvent::Source::kClick;
  bool grab(bool anew, PadEvent::Source src = Host) {
    if (h->pad().is_on() &&
        (!anew || h->now() - grabN < (int64_t)(0.08f * h->sample_rate())))
      return false;
    pedalOwns = false;
    grabN = h->now();
    born = rolling;
    pend.on = false;
    if (src == Click && hostIsRecording) takeover = true;
    // Playing back an A0 or a pedal: if this catch is on the pad track and the
    // same keys are down, ring that very pad again. If the chord was edited,
    // catch it anew
    if (src == Host && rolling && have && !hostIsRecording) {
      const int i = track->Find(now, PadEvent::Kind::kCatch, Host, NEAR);
      if (i >= 0 && track->event(i).snapshot >= 0 &&
          h->HoldsKeysOf(track->snapshot(track->event(i).snapshot))) {
        h->LoadPad(track->snapshot(track->event(i).snapshot), false);
        track->SetPass(i, pass);
        mirrored = true;
        return true;
      }
    }
    if (h->pad().is_on())
      recatch();
    else
      h->SetSustain(true);
    if (rolling && (src == Host || hostIsRecording)) {
      pend.on = true;
      pend.t = now;
      pend.src = src;
      pend.late = false;
      pend.mute =
          src == Click && h->pad().state() == multivoicer::PadState::kArmed;
      if ((h->pad().is_open() && !h->pad().follows_keys()) || pend.mute)
        note(PadEvent::Kind::kLetGo, src, 1);
    }
    mirrored = src == Host;
    return true;
  }
  void letGo(PadEvent::Source src = Host) {
    pedalOwns = false;
    if (!h->pad().is_on()) return;
    if (src == Click && hostIsRecording) takeover = true;
    commit(true, true); /* however short, it rang */
    if (rolling && !pend.on && (src == Host || hostIsRecording))
      note(PadEvent::Kind::kLetGo, src, 0);
    pend.on = false;
    h->SetSustain(false);
  }
  multivoicer::KnobRecorder knobs{v, bridge};
  bool fed = false;
  static std::vector<uint8_t> decode(const char* value) {
    if (!value || !value[0] || value[0] == '-') return {};
    return d_getChunkFromBase64String(value);
  }
  static String encode(const std::vector<uint8_t>& bytes) {
    if (bytes.empty()) return String("-");
    return String::asBase64(bytes.data(), bytes.size());
  }
  // ---- the pad track
  // The Sustain parameter moved without the window: a mapped controller, or
  // automation. While recording, file it as a click, since nothing else may
  // remember it. If the host then plays it back by itself, it is automation
  // after all: from there on the entry only mirrors it
  void byParameter(bool down) {
    if (rolling && !hostIsRecording && have && h->now() >= handsOn) {
      const int i = track->Find(
          now, down ? PadEvent::Kind::kCatch : PadEvent::Kind::kLetGo, Click,
          NEAR);
      if (i >= 0) {
        track->GiveToHost(i, pass);
      }
    }
    const PadEvent::Source src = rolling && hostIsRecording ? Click : Host;
    if (down)
      grab(false, src);
    else
      letGo(src);
  }
  static constexpr double NEAR =
      0.15;  // s: a note that far from its entry is still the same event: hosts
             // shift recordings by their latency
  struct Note {
    double t;
    PadEvent::Kind kind;
    PadEvent::Source src;
    int8_t value;
  };
  Note box[32];
  int boxed = 0;  // written here first, so that a busy lock never loses one
  void note(PadEvent::Kind kind, PadEvent::Source src, int value) {
    if (rolling && boxed < 32) box[boxed++] = {now, kind, src, (int8_t)value};
  }
  void file() {
    for (int i = 0; i < boxed; i++) {
      const Note& b = box[i];
      if (b.src == Host) {
        const int k = track->Find(b.t, b.kind, Host, NEAR);
        if (k >= 0) track->Erase(k);
      }
      track->Insert({b.t, pass, -1, b.kind, b.src, b.value});
    }
    boxed = 0;
  }
  // commit iff the catch succeeded: the vowel is in, and there is a chord (or
  // the keyboard plays it)
  void commit(bool last = false, bool cut = false) {
    if (!pend.on) return;
    if (!h->pad().is_on()) {
      pend.on = false;
      return;
    }
    if (!(h->pad().state() == multivoicer::PadState::kRinging ||
          (cut && h->pad().state() == multivoicer::PadState::kCatching)) ||
        (h->pad().is_open() && !h->pad().follows_keys() && !last) ||
        (!last && h->now() - grabN <
                      (int64_t)((settings.pad.length_ms * 0.001f + 0.12f) *
                                h->sample_rate())))
      return;
    if (!h->pad().follows_keys() && !h->pad().HasVoices()) return;
    if (!have) return;
    if (pend.src == Host) {
      const int k = track->Find(pend.t, PadEvent::Kind::kCatch, Host, NEAR);
      if (k >= 0) track->Erase(k);
    }
    const int s = track->FindFreeSnapshot(pend.t);
    if (s >= 0 && h->SavePad(track->snapshot(s))) {
      track->Insert(
          {pend.t, pass, s, PadEvent::Kind::kCatch, pend.src, pend.late});
    }
    pend.on = false;
  }
  // The song starts here, or has jumped here: make the pad and the transpose
  // what they would be had it played from the top Between a mirrored catch
  // without a key and its chord, the vowel is there and waits: the host brings
  // the chord, but not the catch again
  void chase() {
    wantChase = false;
    int i = track->FindPadBefore(from - 0.001);
    const int k = track->FindTransposeBefore(from - 0.001);
    bool open = false;
    if (i >= 0 && track->event(i).kind == PadEvent::Kind::kLetGo &&
        track->event(i).source == Host && track->event(i).value) {
      int j = i + 1;
      while (j < track->num_events() &&
             track->event(j).kind == PadEvent::Kind::kTranspose)
        j++;
      if (j < track->num_events() &&
          track->event(j).kind == PadEvent::Kind::kCatch &&
          track->event(j).source == Host && track->event(j).value) {
        i = j;
        open = true;
        track->SetPass(i, pass);
      }
    }
    if (i >= 0 && track->event(i).kind == PadEvent::Kind::kCatch) {
      h->LoadPad(track->snapshot(track->event(i).snapshot), open);
      born = true;
      mirrored = track->event(i).source == Host;
      pedalOwns = false;
      grabN = h->now();
      chased = from;
    } else if (born) {
      h->SetSustain(false);
      born = false;
    }
    if (k >= 0) {
      played = track->event(k).value;
      byKey = bornKey = true;
    } else if (bornKey)
      byKey = bornKey = false;
  }
  void begin(double at) {
    pass++;
    from = done = at;
    takeover = false;
    pend.on = false;
    chased = -1;
    pedal = pedalOwns = false;
    wantChase = true;
  }
  void stopped() {
    have ? commit(true) : void();
    if (born) {
      h->SetSustain(false);
      born = false;
    }
    pend.on = takeover = wantChase = false;
  }  // a pad that belongs to the song ends with it
  double nextClick() const {
    for (int i = 0; i < track->num_events(); i++)
      if (track->event(i).source == Click && track->event(i).time >= done)
        return track->event(i).time;
    return 1e12;
  }
  void playClicks() {
    for (int i = 0; i < track->num_events();) {
      const PadEvent& e = track->event(i);
      if (e.source != Click || e.time < done || e.time > now + 1e-9) {
        i++;
        continue;
      }
      if (takeover) {
        track->Erase(i);
        continue;
      }
      if (e.kind == PadEvent::Kind::kCatch) {
        h->LoadPad(track->snapshot(e.snapshot), false);
        born = true;
        mirrored = pedalOwns = false;
        grabN = h->now();
        pend.on = false;
      } else if (e.kind == PadEvent::Kind::kLetGo && h->pad().is_on()) {
        h->SetSustain(false);
        pend.on = false;
      }
      i++;
    }
    done = std::nextafter(now, 1e12);
  }
  // a mirrored entry whose note did not come has been deleted from the clip. A
  // pad stays while the vowel of another is being caught: that one may be about
  // to take its place, and a stop now would lose both
  void lapse() {
    for (int i = 0; i < track->num_events();) {
      const PadEvent& e = track->event(i);
      if (e.source == Host && e.pass != pass && e.time >= from &&
          e.time < now - NEAR - 0.1 &&
          !(e.kind == PadEvent::Kind::kCatch && pend.on &&
            h->pad().state() == multivoicer::PadState::kCatching)) {
        if (e.kind == PadEvent::Kind::kLetGo && !e.value && mirrored && born)
          h->SetSustain(false);
        track->Erase(i);
      } else
        i++;
    }
  }
  void recatch() {
    if (h->pad().is_on()) {
      h->SetSustain(false);
      h->SetSustain(true);
    }
  }  // the old pad fades out under the new one
  void renew(double r) {
    h.reset(new multivoicer::Engine(r > 1000 ? (float)r : 48000.f));
    forget();
  }
  void forget() {
    pedal = pedalOwns = again = false;
    button =
        g(kSustain) >
        .5f; /* only a change of the button counts, not where it was left */
    rolling = born = bornKey = mirrored = takeover = wantChase = pend.on =
        false;
    boxed = 0;
    grabN = -1000000;
    quiet = handsOn = 0;
    knobs.Reset(h->sample_rate());
    wheel = 0;
    expect = -1;
    byKey = choosing = learning = false;
    taught = -1;
    lastKey = -1;
    std::memset(sounding, -1, sizeof sounding);
    dirty = true;
  }

 public:
  Multivoicer() {
    for (int i = 0; i < kNumParameters; i++)
      v[i] = kParameters[i].default_value;
    renew(getSampleRate());
  }

 protected:
  const char* getLabel() const override { return "Multivoicer"; }
  const char* getDescription() const override {
    return "Sing, and play the harmony on a MIDI keyboard.";
  }
  const char* getMaker() const override { return "Jae"; }
  const char* getLicense() const override { return "GPL-3.0-or-later"; }
  uint32_t getVersion() const override {
    return d_version(MV_MAJOR, MV_MINOR, MV_PATCH);
  }
  int64_t getUniqueId() const override { return d_cconst('J', 'M', 'v', 'c'); }
  void initParameter(uint32_t i, Parameter& p) override {
    const ParameterInfo& d = kParameters[i];
    p.name = d.name;
    p.symbol = d.symbol;
    p.unit = d.unit;
    p.hints = d.hints;
    p.ranges.def = d.default_value;
    p.ranges.min = d.lowest;
    p.ranges.max = d.highest;
    auto en = [&](std::initializer_list<const char*> l) {
      auto* e = new ParameterEnumerationValue[l.size()];
      int k = 0;
      for (auto s : l) {
        e[k].value = d.lowest + k;
        e[k].label = s;
        k++;
      }
      p.enumValues.count = l.size();
      p.enumValues.restrictedMode = true;
      p.enumValues.values = e;
    };
    if (i == kRetiredFrozen) en({"-", "- "});
    if (i == kPadNotes) en({"Held chord", "Follow keys"});
    if (i == kControlKeys) en({"Off", "On"});
    if (i == kKey)
      en({"C", "C#/Db", "D", "D#/Eb", "E", "F", "F#/Gb", "G", "G#/Ab", "A",
          "A#/Bb", "B"});
    if (i == kScale) {
      auto* e = new ParameterEnumerationValue[multivoicer::kNumScales];
      for (int k = 0; k < multivoicer::kNumScales; k++) {
        e[k].value = k;
        e[k].label = multivoicer::kScales[k].name;
      }
      p.enumValues.count = multivoicer::kNumScales;
      p.enumValues.restrictedMode = true;
      p.enumValues.values = e;
    }
    if (i == kInputDriveModel || i == kPadDriveModel || i == kChordDriveModel ||
        i == kAutoDriveModel)
      en({"Tape", "Tube", "Clip"});
    if (i == kWheelOrder) en({"Fifths", "Semitones"});
    if (i == kSlideLimit) en({"1", "2", "Scale step", "5", "12", "No limit"});
    if (i == kPanMode) en({"Standard", "Custom", "Choir"});
    if (i == kTuneTarget) en({"Scale", "Held keys"});
  }
  void initProgramName(uint32_t i, String& n) override { n = kPresetNames[i]; }
  float getParameterValue(uint32_t i) const override { return par(i); }
  void setParameterValue(uint32_t i, float x) override {
    if (i >= kNumParameters || !(std::fabs(x) < 1e6f)) return;
    x = std::clamp(x, kParameters[i].lowest, kParameters[i].highest);
    v[i].store(x, std::memory_order_relaxed);
    dirty.store(true, std::memory_order_release);
  }
  void loadProgram(uint32_t i) override {
    for (int k = 0; k < kNumParameters; k++)
      v[k].store(PresetValue(i, k), std::memory_order_relaxed);
    knobs.AnnouncePreset();
    dirty.store(true, std::memory_order_release);
  }
  void initState(uint32_t i, State& s) override {
    s.key = i ? "moves" : "pads";
    s.label = i ? "Song memory" : "Pad track";
    s.defaultValue = "-";
    s.hints = kStateIsOnlyForDSP;
  }
  String getState(const char* key) const override {
    if (!std::strcmp(key, "moves")) return encode(knobs.Save());
    if (std::strcmp(key, "pads")) return String();
    std::unique_ptr<PadTrack> c(new PadTrack);
    {
      std::lock_guard<std::mutex> g(track->mutex());
      track->CopyTo(*c);
    }
    if (c->num_events() == 0) return String("-");
    return encode(multivoicer::WritePadTrack(*c));
  }
  void setState(const char* key, const char* value) override {
    if (!std::strcmp(key, "moves")) {
      knobs.Load(decode(value));
      loaded = fed = true;
      return;
    }
    if (std::strcmp(key, "pads")) return;
    if (!fed) knobs.Load({});
    fed = false; /* states come in the order of their names: a project without a
                    memory ends the one that was here */
    std::unique_ptr<PadTrack> c(new PadTrack);
    const std::vector<uint8_t> b = decode(value);
    if (!b.empty()) multivoicer::ReadPadTrack(b.data(), b.size(), *c);
    {
      std::lock_guard<std::mutex> g(track->mutex());
      track->Clear();
      c->CopyTo(*track);
    }
    loaded = true;
  }
  void sampleRateChanged(double r) override {
    renew(r);
    fresh = false;
  }
  void activate() override {
    if (h && std::fabs(h->sample_rate() - getSampleRate()) < 1)
      fresh = true;
    else
      renew(getSampleRate());
  }  // hosts reset plugins when playback starts or stops: a ringing pad lives
  // through it
  void midi(const MidiEvent& e) {
    if (e.size < 1 || e.size > 3) return;
    const uint8_t s = e.data[0] & 0xF0, a = e.data[1] & 127,
                  b = e.data[2] & 127;
    const bool on = s == 0x90 && b > 0, off = s == 0x80 || (s == 0x90 && !b);
    const int cmd = a - base();
    if (on)
      bridge.snapshot.last_key.store(
          a + 128 * (++pressed & 255),
          std::memory_order_relaxed);  // commands go by the key as it arrives,
                                       // before any transpose of ours

    if (on && learning) {
      learning = false;
      taught = a;
      v[kCatchKey].store((float)std::min<int>(a, 125),
                         std::memory_order_relaxed);
      bridge.snapshot.learned_key.store(std::min<int>(a, 125),
                                        std::memory_order_relaxed);
      return;
    }  // the window writes it into the parameter, so that the host hears of it
    if (off && a == taught) {
      taught = -1;
      return;
    }
    if ((on || off) && cmd >= 0 && cmd <= 2 && g(kControlKeys) > .5f) {
      if (cmd == 2) {
        choosing = on;
        if (on && lastKey >= 0 &&
            h->now() - lastAt < (int64_t)(0.03f * h->sample_rate())) {
          lift(lastKey);
          choose(lastKey);
        }
      } else if (on) {
        if (cmd == 0)
          grab(true);
        else
          letGo();
      }
    }  // a quantised clip may put the key a hair before B0
    else if (on) {
      if (choosing) {
        choose(a);
        return;
      }
      const int t = a + offset();
      if (t < 0 || t > 127) return;
      if (sounding[a] >= 0 && sounding[a] != t) lift(a);
      sounding[a] = (int8_t)t;
      lastKey = a;
      lastAt = h->now();
      const bool waits = h->pad().is_open() && h->pad().first_key_at() < 0;
      h->NoteOn(t, b / 127.f);
      if (waits && h->pad().first_key_at() >= 0) {
        pend.t = now;
        pend.late = true;
      }
    } else if (off)
      lift(a);
    else if (s == 0xE0)
      h->SetBend(((b << 7 | a) - 8192) / 8192.f * 2);
    else if (s == 0xB0) {
      if (a == 64 || a == 66) {
        const bool dn = b >= 64;
        if (dn && !pedal) {
          if (chased >= 0 && now - chased < 0.06 && h->pad().is_on())
            pedalOwns = true; /* the host restates a pedal held across the
                                 start: that pad is already back */
          else {
            const bool was = h->pad().is_on();
            if (grab(true)) pedalOwns = !was;
          }
        } else if (!dn && pedal && pedalOwns)
          letGo();
        pedal = dn;
      } else if (a == 1) {
        wheel = b / 127.f;
        apply();
      } else if (a == 123 || a == 120) {
        h->AllNotesOff();
        std::memset(sounding, -1, sizeof sounding);
        choosing = false;
      }
    }
  }
  void run(const float** in, float** out, uint32_t N, const MidiEvent* ev,
           uint32_t ne) override {
    const ScopedDenormalDisable sdd;
    // After a reset: in an export start from nothing, so that the same project
    // always gives the same file; live, keep a ringing pad
    if (fresh) {
      fresh = false;
      if (hostIsOffline) {
        h->Reset();
        forget();
      } else {
        h->Restart();
        std::memset(sounding, -1, sizeof sounding);
        choosing = false;
        button = g(kSustain) > .5f;
      }
    }
    if (loaded.exchange(false))
      quiet = h->now() + (int64_t)(0.2f * h->sample_rate());
    std::unique_lock<std::mutex> lk(track->mutex(), std::try_to_lock);
    have = lk.owns_lock();
    double pos = 0;
    {
      const TimePosition& t = getTimePosition();
      const int64_t f = (int64_t)t.frame;
      if (t.playing) {
        pos = now = f / (double)h->sample_rate();
        if (!rolling || std::llabs(f - expect) > 64) {
          if (rolling && have) commit(true);
          h->Jump();
          rolling = true;
          begin(pos);
        }
        expect = f + N;
      } else {
        if (rolling) {
          stopped();
          rolling = false;
        }
        expect = -1;
      }
    }
    const bool d = dirty.exchange(false, std::memory_order_acquire);
    const bool m = knobs.BeginBlock(
        {rolling ? pos
                 : (int64_t)getTimePosition().frame / (double)h->sample_rate(),
         rolling, hostIsRecording, hostIsOffline, pass, h->now(),
         h->now() < quiet},
        d);
    if (have && rolling && wantChase) {
      if (d || m) apply(false);
      chase();
    }  // the pad of this place comes back under the settings of this place
    if (const UiCommand c = bridge.command.exchange(UiCommand::kNone,
                                                    std::memory_order_acquire);
        c != UiCommand::kNone) {
      handsOn = h->now() + (int64_t)(0.3f * h->sample_rate());
      if (c == UiCommand::kCatch)
        grab(false, Click);
      else if (c == UiCommand::kLetGo)
        letGo(Click);
      else if (c == UiCommand::kUseTransposeKnob)
        byKey = bornKey = false;
      else if (c == UiCommand::kCatchAgain)
        grab(true, Click);
      else if (c == UiCommand::kClearPadTrack)
        wantClear = true;
      else
        learning = c == UiCommand::kLearnCatchKey;
    }
    if (d || m)
      apply(); /* the click before the parameter it also moves, so that it is
                  filed as a click */
    if (wantClear && have) {
      track->Clear();
      wantClear = false;
    }
    uint32_t i = 0, k = 0;
#ifdef MV_DEMO  // screenshots only: a synthetic singer and a scripted chord
    {
      static int64_t t = 0;
      static float ph = 0, z = 0;
      static float buf[2][8192];
      for (uint32_t j = 0; j < N; j++) {
        const float f =
            233.1f * std::exp2(0.002f * std::sin(2 * 3.14159f * 5 * (t + j) /
                                                 h->sample_rate()));
        ph += f / h->sample_rate();
        if (ph >= 1) ph -= 1;
        const float s = (ph < .5f ? ph * 2 : 0) * 0.2f;
        z += 0.2f * (s - z);
        buf[0][j] = buf[1][j] = z;
      }
      in = const_cast<const float**>(new const float*[2]{buf[0], buf[1]});
      auto at = [&](double sec) {
        const int64_t q = (int64_t)(sec * h->sample_rate());
        return q >= t && q < t + N;
      };
      static const int ch[] = {18, 30, 46, 54, 58, 61}, c2[] = {63, 68, 73};
      if (at(.6))
        for (int k : ch) h->NoteOn(k, .9f);
      if (getenv("MV_SLIDE") && at(2.55)) {
        static const int n[] = {23, 35, 44, 51, 59, 63};
        for (int k : ch) h->NoteOff(k);
        for (int k : n) h->NoteOn(k, 1);
      }
      if (at(3.0)) {
        v[kSustain] = 1;
        apply();
        for (int k : ch) h->NoteOff(k);
      }
      if (at(3.6))
        for (int k : c2) h->NoteOn(k, 1);
      t += N;
    }
#endif
    while (i < N) {
      now = pos + i / (double)h->sample_rate();
      uint32_t e = std::min(N, i + 256);
      if (knobs.FollowsSong()) {
        if ((knobs.next_change() - pos) * h->sample_rate() <= i + 1e-6) {
          do knobs.MoveTo(std::max(now, knobs.next_change()));
          while ((knobs.next_change() - pos) * h->sample_rate() <= i + 1e-6);
          apply(false);
        }
        const double c = (knobs.next_change() - pos) * h->sample_rate();
        if (c < N)
          e = std::min(e, std::max(i + 1, (uint32_t)std::ceil(c - 1e-6)));
      }  // a change may lie between two samples: it is due on the next
      if (have && rolling) {
        playClicks();
        const double c = (nextClick() - pos) * h->sample_rate();
        if (c < N)
          e = std::min(e, std::max(i + 1, (uint32_t)std::ceil(c - 1e-6)));
      }
      while (k < ne && ev[k].frame <= i) midi(ev[k++]);
      if (k < ne) e = std::min(e, std::max(i + 1, ev[k].frame));
      for (uint32_t j = i; j < e; j++) {
        const float l = clean(in[0][j]), r = clean(in[1][j]);
        eL += 1e-4f * (l * l - eL);
        eR += 1e-4f * (r * r - eR);
        mono[j - i] = eR < 0.001f * eL   ? l
                      : eL < 0.001f * eR ? r
                                         : 0.5f * (l + r);
      }  // a mic on one side only is still full level
      h->Process(mono, out[0] + i, out[1] + i, e - i);
      if (pend.on && pend.mute &&
          h->pad().state() == multivoicer::PadState::kRinging) {
        pend.t = now;
        pend.late = true;
        pend.mute = false;
      }
      i = e;
    }
    while (k < ne) midi(ev[k++]);
    {
      const double z =
          expect /
          (double)
              h->sample_rate(); /* a frame over the rate, as pos will be: the
                                     same place is the same number */
      knobs.EndBlock(z, h->now());
    }
    if (have) {
      file();
      commit();
      if (rolling) lapse();
      bridge.snapshot.num_catches.store(track->NumCatches(),
                                        std::memory_order_relaxed);
    }
    bridge.snapshot.is_recording.store(rolling && hostIsRecording,
                                       std::memory_order_relaxed);
    hostTailSamples = fades + h->FindTailSamples();
    constexpr auto rx = std::memory_order_relaxed;
    int c = 0;
    for (int q = 0; q < UiSnapshot::kFirstAutoVoice; q++) {
      const bool pad = q >= UiSnapshot::kFirstPadVoice;
      const auto& x =
          pad ? h->pad().layer().group().begin()[q - UiSnapshot::kFirstPadVoice]
              : h->chord().begin()[q];
      auto& s = bridge.snapshot.voices[q];
      const bool wait = pad && x.vowel < 0;
      s.pitch.store(x.pitch + x.just_cents * .01f +
                        (pad && !h->pad().follows_keys()
                             ? h->pad().sound().bend - h->reference()
                             : h->bend()),
                    rx);
      s.pan.store(x.pan == multivoicer::kNoPan ? 0 : x.pan, rx);
      s.level.store(wait ? 1 : x.envelope * x.level, rx);
      s.state.store(!x.is_on ? kVoiceOff
                    : wait   ? kVoiceOfWaitingPad
                    : pad    ? kVoiceOfPad
                             : kVoiceOfChord,
                    rx);
      if (pad && x.is_on && x.is_held && x.copy == 0) c++;
    }
    bridge.snapshot.singer_note.store(
        h->pitch().voiced() ? 69 +
                                  12 * std::log2(h->sample_rate() /
                                                 h->pitch().period() / 440.f) -
                                  h->reference()
                            : 0,
        rx);
    for (int i = 0; i < 3 * kNumAutoVoices; i++) {
      const auto& x = h->autos().voice(i % kNumAutoVoices, i / kNumAutoVoices);
      auto& s = bridge.snapshot.voices[UiSnapshot::kFirstAutoVoice + i];
      s.pitch.store(h->autos().pitch(i % kNumAutoVoices) - h->reference(), rx);
      s.pan.store(x.pan == multivoicer::kNoPan ? 0 : x.pan, rx);
      s.level.store(h->pitch().voiced() ? x.envelope * x.level : 0, rx);
      s.state.store(x.is_on && h->corrector().is_singing() ? kVoiceIsAutomatic
                                                           : kVoiceOff,
                    rx);
    }
    bridge.snapshot.wheel.store(wheel, rx);
    bridge.snapshot.correction_cents.store(
        h->pitch().voiced() && settings.singer.is_corrected
            ? 100 * h->corrector().correction()
            : 0,
        rx);
    bridge.snapshot.tuned_note.store(h->corrector().note(), rx);
    bridge.snapshot.compressor_db.store(
        h->microphone_effects().compressor_reduction_db(), rx);
    bridge.snapshot.de_esser_db.store(
        -20 * std::log10(
                  std::max(h->microphone_effects().de_esser_gain(), 1e-3f)),
        rx);
    for (int i = 0; i < 5; i++) {
      bridge.snapshot.meters[i].store(
          std::max(h->TakePeak(static_cast<multivoicer::Engine::Part>(i)),
                   bridge.snapshot.meters[i].load(rx) *
                       std::exp2(-(float)N / (0.12f * h->sample_rate()))),
          rx);
    }
    bridge.snapshot.is_learning.store(learning, rx);
    bridge.snapshot.num_pad_notes.store(c, rx);
    bridge.snapshot.is_pad_on.store(h->pad().is_on(), rx);
    bridge.snapshot.pad_state.store(static_cast<int>(h->pad().state()), rx);
    bridge.snapshot.transpose.store(offset(), rx);
    bridge.snapshot.is_choosing_transpose.store(choosing, rx);
    bridge.snapshot.triad_root.store(h->singer_triad().root, rx);
    bridge.snapshot.triad_third.store(static_cast<int>(h->singer_triad().third),
                                      rx);
    bridge.snapshot.num_blocks.fetch_add(1, rx);
  }
};
Plugin* createPlugin() { return new Multivoicer(); }
END_NAMESPACE_DISTRHO
