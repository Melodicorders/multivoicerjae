#include <memory>

#include "PadTrack.hpp"
#include "Shared.hpp"
#include "SongTrack.hpp"
#include "extra/Base64.hpp"
#include "extra/ScopedDenormalDisable.hpp"
START_NAMESPACE_DISTRHO
class Multivoicer : public MvPlugin {
  std::unique_ptr<Harm> h;
  std::atomic<float> v[kCount];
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
    uint8_t src = 0;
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
    return rules && remembered(i) ? is[i] : par(i);
  }  // the setting, as it is heard
  // Parameters may arrive on any thread, so setters only store; the audio
  // thread applies them here at the start of a block.
  void apply(bool commands = true) {
    Params& p = h->p;
    p.lead = db(g(kLead));
    p.voices = 0.9f * db(g(kVoices));
    p.slideMs = g(kSlide);
    p.attackMs = g(kAttack);
    p.releaseMs = g(kRelease);
    p.maxSlide = (int)(g(kMaxSlide) + .5f);
    p.wheel = wheel;
    p.pan = {static_cast<multivoicer::PanMode>((int)(g(kPanMode) + .5f)),
             g(kWidth) * .01f, g(kPanStart), g(kPanMin) * .01f,
             g(kPanSlope) * .01f / 12};
    p.unison = (int)(g(kCopies) + .5f);
    p.follow = g(kFollow) * .01f;
    p.driftCents = g(kDrift);
    p.formantSt = g(kFormant);
    p.tuneLead = g(kTune) > .5f;
    p.tuneMs = g(kTuneMs);
    p.amount = g(kTuneAmount) * .01f;
    p.vibrato = g(kTuneVib) * .01f;
    p.hold = g(kTuneHold) * .01f;
    p.tuneKeys = g(kTuneTo) > .5f;
    p.diatonic = g(kScale) > .5f;
    // the microphone's strip, then the three on the way out
    multivoicer::EffectsSettings& f = p.fx;
    f.enabled = g(kFxOn) > .5f;
    f.gate_db = g(kGate);
    f.high_pass_hz = g(kHp);
    f.de_ess_percent = g(kDeess);
    f.threshold_db = g(kComp);
    f.ratio = g(kRatio);
    f.drive_percent = g(kDrive);
    f.low_boost_hz = g(kLowHz);
    f.low_boost_db = g(kLow);
    f.high_boost_hz = g(kHighHz);
    f.high_boost_db = g(kHigh);
    f.low_pass_hz = g(kLp);
    f.drive_model = static_cast<multivoicer::DriveModel>(pick(kModel, 2));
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
    strip(p.chordFx, kCFxOn, kCModel);
    strip(p.harmFx, kHFxOn, kHModel);
    strip(p.padFx, kPFxOn, kPModel);
    if (g(kTone) < 99.5f)
      p.chordFx.low_pass_hz = std::min(
          p.chordFx.low_pass_hz,
          std::max(
              300.f,
              250 *
                  std::pow(72.f,
                           g(kTone) *
                               .01f)));  // Tone, from a project made with 0.0.1
    p.harmOn = g(kHarmOn) > .5f;
    p.harm = 0.9f * db(g(kHarmLevel));
    p.harmFormant = g(kHarmFormant);
    for (int i = 0; i < kIvN; i++)
      p.iv[i] = {g(ivp(i, 0)) > .5f,    (int)std::lround(g(ivp(i, 1))),
                 g(ivp(i, 2)) * .01f,   db(g(ivp(i, 3))),
                 g(kIvAct + i) > .5f,   g(kIvDelay + i),
                 pick(kIvCopies + i, 3)};
    p.rangePan = g(kIvSpread) * .01f;
    p.rangeDelay = g(kIvLate) * .01f;
    p.quantize = g(kQuantize) > .5f;
    p.refHz = g(kRefHz);
    p.chordFx.chorus = g(kCChorus) * .01f;
    p.harmFx.chorus = g(kHChorus) * .01f;
    p.padFx.chorus = g(kPChorus) * .01f;
    for (int i = 0; i < 4; i++) p.send[i] = g(kRoomYou + i) * .01f;
    p.decay = g(kRoomDecay);
    p.roomTone = g(kRoomTone) * .01f;

    const int si = pick(kScale, multivoicer::kNumScales - 1);
    int m = si == multivoicer::kCustomScale ? (int)(g(kScaleMask) + .5f) & 0xFFF
                                            : multivoicer::kScales[si].mask;
    if (!m) m = 1;
    const int k = pick(kKey, 11);
    p.scaleMask = multivoicer::ScaleMaskInKey(m, k);
    p.padGain = db(g(kPadLevel));
    p.padWidth = g(kPadWidth) * .01f;
    p.padMotion = g(kPadMotion) * .01f;
    p.padFormant = g(kPadFormant);
    p.padInMs = g(kPadIn);
    p.padOutMs = g(kPadOut);
    p.padLenMs = g(kPadLen);
    {
      const bool f = g(kPadNotes) > .5f;
      if (!f && h->pad_.follows_keys() && h->pad_.is_on() && rolling &&
          hostIsRecording && h->pad_.HasVoices()) {
        pend.on = true;
        pend.t = now;
        pend.src = Click;
        pend.late = pend.mute = false;
      } /* it was filed without keys, since it followed them. From here on it
           keeps these */
      h->setPadFollow(f);
    }
    h->setJust(g(kJust) > .5f);
    float late = 0;
    for (const auto& q : p.iv)
      late =
          std::max(late, q.delay * p.rangeDelay); /* one just switched off still
                                                     has its tail to play */
    fades = (uint32_t)(0.0022f *
                       std::max(p.releaseMs + late / 2.2f, p.padOutMs) * h->fs);
    if (!commands) return;
    const bool b = g(kSustain) > .5f, a = g(kPadAgain) > .5f;
    if (h->n < quiet) {
    } else if (b != button)
      byParameter(b);
    button = b;
    if (a && !again && h->pad_.is_on() && h->n >= quiet)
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
  int base() const { return (int)(g(kKeyBase) + .5f); }
  int offset() const { return byKey ? played : knob; }
  void choose(int key) {
    played = std::clamp(key - base() - kMiddle, -24, 24);
    byKey = true;
    bornKey = rolling;
    note(PadTrack::Transpose, PadTrack::Host, played);
  }
  void lift(int a) {
    if (sounding[a] >= 0) {
      h->noteOff(sounding[a]);
      sounding[a] = -1;
    }
  }
  // Button, pedal and keys all lead here, and the last action wins
  enum { Host = PadTrack::Host, Click = PadTrack::Click };
  bool grab(bool anew, uint8_t src = Host) {
    if (h->pad_.is_on() && (!anew || h->n - grabN < (int64_t)(0.08f * h->fs)))
      return false;
    pedalOwns = false;
    grabN = h->n;
    born = rolling;
    pend.on = false;
    if (src == Click && hostIsRecording) takeover = true;
    // Playing back an A0 or a pedal: if this catch is on the pad track and the
    // same keys are down, ring that very pad again. If the chord was edited,
    // catch it anew
    if (src == Host && rolling && have && !hostIsRecording) {
      const int i = track->find(now, PadTrack::Catch, Host, NEAR);
      if (i >= 0 && track->e[i].shot >= 0 &&
          h->sameKeys(track->shot[track->e[i].shot])) {
        h->load(track->shot[track->e[i].shot]);
        track->e[i].pass = pass;
        mirrored = true;
        return true;
      }
    }
    if (h->pad_.is_on())
      recatch();
    else
      h->setSustain(true);
    if (rolling && (src == Host || hostIsRecording)) {
      pend.on = true;
      pend.t = now;
      pend.src = src;
      pend.late = false;
      pend.mute =
          src == Click && h->pad_.state() == multivoicer::PadState::kArmed;
      if ((h->pad_.is_open() && !h->pad_.follows_keys()) || pend.mute)
        note(PadTrack::LetGo, src, 1);
    }
    mirrored = src == Host;
    return true;
  }
  void letGo(uint8_t src = Host) {
    pedalOwns = false;
    if (!h->pad_.is_on()) return;
    if (src == Click && hostIsRecording) takeover = true;
    commit(true, true); /* however short, it rang */
    if (rolling && !pend.on && (src == Host || hostIsRecording))
      note(PadTrack::LetGo, src, 0);
    pend.on = false;
    h->setSustain(false);
  }
  // ---- the song memory: what every setting is at each place in the song.
  // SongTrack.hpp has the rules; here is who turned what, and where While
  // nothing was recorded it stays out of the way: settings are the parameters.
  // Afterwards they are the song's, and a parameter only tells what the host
  // last said
  typedef SongTrack<kCount> Song;
  std::unique_ptr<Song> song{new Song};
  bool mine = false, rules = false;
  float is[kCount] = {}, known[kCount] = {}, sent[kCount] = {},
        wait[kCount] = {};
  bool waits[kCount] = {};
  int64_t sentAt[kCount] = {};
  uint32_t got[kCount] = {},
           gotAll =
               0;  // is: now; known: the parameter when last looked at; sent:
                   // the window's last turn, and when; wait: turned while the
                   // song stands; got: turns of the window that were dealt with
  bool open = false, taping = false, stale = true, reload = false, fed = false;
  std::atomic<bool> preset{false};
  uint32_t passOf = 0;
  double reached = 0, where = 0, due = 1e12;
  int64_t counted = 0;  // open: a pass of the memory runs, taping: it records,
                        // passOf: it is that pass of the pad track; stale:
                        // parameters to look at; reached: where the last block
                        // ended; where: the playhead; due: the next change
  int64_t echoes() const {
    return (int64_t)(2 * h->fs);
  }  // so long an echo may take
  bool echo(int k, float x) const {
    const int64_t ago = h->n - sentAt[k];
    if (ago >= echoes()) return false;
    if (ago < (int64_t)(.25f * h->fs))
      return true; /* nobody goes from the mouse to a controller so fast, and a
                      fast mouse may have said more than the log holds */
    const float e = 1e-4f * (defs[k].hi - defs[k].lo);
    for (int i = 0;
         i < std::min<int>(LOG, (int)mail[k].n.load(std::memory_order_acquire));
         i++)
      if (std::fabs(x - mail[k].log[i].load(std::memory_order_relaxed)) <= e)
        return true;
    return false;
  }
  // Once a block, before anything is applied. Returns whether a setting may
  // have moved. If a save holds the memory all of it waits for the next block,
  // and nothing is lost
  bool remember(double pos, bool changed) {
    stale |= changed;
    if (!mine) return false;
    const bool ruled = rules, tape = rolling && hostIsRecording;
    bool moved = false;
    const int64_t n = h->n;
    if (reload) {
      reload = open = false;
      for (int k = 0; k < kCount; k++) {
        got[k] = mail[k].n.load(std::memory_order_acquire);
        waits[k] = false;
      }
      moved = true;
    }
    if (forgetSong.exchange(false, std::memory_order_acq_rel)) {
      open = false;
      song->clear();
      for (int k = 0; k < kCount; k++)
        if (remembered(k)) {
          got[k] = mail[k].n.load(std::memory_order_acquire);
          sent[k] = known[k] = mail[k].x.load(std::memory_order_relaxed);
          sentAt[k] = n;
          v[k].store(sent[k], std::memory_order_relaxed);
          waits[k] = false;
        }
      moved = true;
    }
    if (open && (!rolling || pass != passOf || tape != taping)) {
      song->end(rolling && pass == passOf ? pos : reached);
      open = false;
      moved = true;
    }
    if (rolling && !open) {
      if (!song->active()) {
        float b[kCount];
        for (int k = 0; k < kCount; k++) {
          if (const uint32_t c = mail[k].n.load(std::memory_order_acquire);
              c != got[k]) {
            got[k] = c;
            sent[k] = mail[k].x.load(std::memory_order_relaxed);
            sentAt[k] = n;
          }
          known[k] = par(k);
          b[k] = n - sentAt[k] < echoes() ? sent[k] : known[k];
        }
        song->base(b); /* what the window said last counts, though the host may
                          not have handed it back yet */
      }
      song->begin(pos, tape);
      open = true;
      taping = tape;
      passOf = pass;
      moved = true;
      for (int k = 0; k < kCount; k++)
        if (waits[k]) {
          waits[k] = false;
          song->turn(hostIsOffline ? where : pos, k, wait[k]);
        }
    }  // an export is no performance: it must sound as the project would if it
    // were saved now
    if (!rolling) {
      if (where != pos) {
        where = pos;
        moved = true;
      }
    } else if (!hostIsOffline)
      where = pos;
    auto turn = [&](int k, float x) {
      song->host(k, false);
      if (rolling)
        song->turn(pos, k, x);
      else if (song->active()) {
        waits[k] = true;
        wait[k] = x;
      }
      moved = true;
    };
    if (const uint32_t a = mails.load(std::memory_order_acquire); a != gotAll) {
      gotAll = a;
      for (int k = 0; k < kCount; k++)
        if (const uint32_t c = mail[k].n.load(std::memory_order_acquire);
            c != got[k]) {
          got[k] = c;
          sent[k] = mail[k].x.load(std::memory_order_relaxed);
          sentAt[k] = n;
          turn(k, sent[k]);
        }
    }
    if (preset.exchange(false) && n >= quiet) {
      stale = false;
      for (int k = 0; k < kCount; k++)
        if (remembered(k)) {
          known[k] = par(k);
          turn(k, known[k]);
        }
    }  // a program chosen in the host's list sets everything at once
    // a parameter moved. The host hands every turn of the window back, late and
    // slightly rounded; what is not such an echo is automation if the song
    // plays, and else a turn. A setting that automation has taken stays with it
    // until it is turned. While recording, a controller and a curve look alike.
    // Both are stored, until three quarters of the memory are used: from then
    // on the setting is left to the host, which plays a curve by itself, so
    // that room stays for turns
    if (stale) {
      stale = false;
      for (int k = 0; k < kCount; k++)
        if (remembered(k)) {
          const float x = par(k);
          if (std::fabs(x - known[k]) <= 1e-5f * (defs[k].hi - defs[k].lo))
            continue; /* the same, but for the host's rounding */
          known[k] = x;
          moved |= song->host(k);
          if (n < quiet || echo(k, x)) continue;
          sentAt[k] = -1000000;
          if (rolling && (!tape || song->changes() >= Song::most * 3 / 4)) {
            if (song->active() || tape) {
              song->host(k, true);
              moved = true;
            }
          } else if (rolling || !song->host(k))
            turn(k, x);
        }
    }
    rules = song->active();
    if (rules && moved) settle(pos);
    return moved && (rules || ruled);
  }
  void settle(double t) {
    song->at(t, is);
    due = rolling ? song->next(t) : 1e12;
    for (int k = 0; k < kCount; k++)
      if (song->host(k))
        is[k] = par(k);
      else if (waits[k])
        is[k] = wait[k];
  }
  void tell() {
    constexpr auto rx = std::memory_order_relaxed;
    if (!mine) return;
    for (int k = 0; k < kCount; k++) {
      snap.now[k].v.store(is[k], rx);
      snap.now[k].taken.store(got[k], std::memory_order_release);
    }
    snap.rules.store(rules, std::memory_order_release);
    if (h->n - counted > (int64_t)(.03f * h->fs) || h->n < counted) {
      counted = h->n;
      snap.moves.store(song->moves(), rx);
      snap.full.store(song->changes() >= Song::most - 2, rx);
      for (int k = 0; k < kCount; k++)
        snap.now[k].marked.store(song->changes(k) > 0, rx);
    }
  }
  void load(const char* value) {
    std::unique_ptr<Song> c(new Song);
    float d[kCount], lo[kCount], hi[kCount];
    for (int k = 0; k < kCount; k++) {
      d[k] = defs[k].def;
      lo[k] = defs[k].lo;
      hi[k] = defs[k].hi;
    }
    c->base(d);
    if (value && value[0] && value[0] != '-') {
      const std::vector<uint8_t> b = d_getChunkFromBase64String(value);
      if (!b.empty()) c->unpack(b.data(), b.size(), lo, hi);
    }
    std::lock_guard<std::mutex> g(song->m);
    c->copyTo(*song);
    reload = true;
    forgetSong = false;
  }
  // turns that wait are saved as if the song had been played from where it
  // stands; the memory itself goes on waiting
  String store() const {
    std::unique_ptr<Song> c(new Song);
    {
      std::lock_guard<std::mutex> g(song->m);
      if (forgetSong.load()) return String("-");
      song->copyTo(*c);
      if (!reload)
        for (int k = 0; k < kCount; k++) {
          const bool unseen =
              remembered(k) &&
              mail[k].n.load(std::memory_order_acquire) != got[k];
          if (unseen || waits[k]) {
            c->host(k, false);
            c->turn(
                c->rec ? c->head : where, k,
                unseen ? mail[k].x.load(std::memory_order_relaxed) : wait[k]);
          }
        }
    }  // unseen: a host may fall silent at a stop, before a block could tell
    if (c->rec) c->end(c->head);
    if (!c->active()) return String("-");
    const std::vector<uint8_t> b = c->pack();
    return String::asBase64(b.data(), b.size());
  }
  // ---- the pad track
  // The Sustain parameter moved without the window: a mapped controller, or
  // automation. While recording, file it as a click, since nothing else may
  // remember it. If the host then plays it back by itself, it is automation
  // after all: from there on the entry only mirrors it
  void byParameter(bool down) {
    if (rolling && !hostIsRecording && have && h->n >= handsOn) {
      const int i = track->find(now, down ? PadTrack::Catch : PadTrack::LetGo,
                                Click, NEAR);
      if (i >= 0) {
        track->e[i].src = Host;
        track->e[i].pass = pass;
      }
    }
    const uint8_t src = rolling && hostIsRecording ? Click : Host;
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
    uint8_t kind, src;
    int8_t value;
  };
  Note box[32];
  int boxed = 0;  // written here first, so that a busy lock never loses one
  void note(uint8_t kind, uint8_t src, int value) {
    if (rolling && boxed < 32) box[boxed++] = {now, kind, src, (int8_t)value};
  }
  void file() {
    for (int i = 0; i < boxed; i++) {
      const Note& b = box[i];
      if (b.src == Host) {
        const int k = track->find(b.t, b.kind, Host, NEAR);
        if (k >= 0) track->erase(k);
      }
      track->insert(b.t, b.kind, b.src, b.value, pass);
    }
    boxed = 0;
  }
  // commit iff the catch succeeded: the vowel is in, and there is a chord (or
  // the keyboard plays it)
  void commit(bool last = false, bool cut = false) {
    if (!pend.on) return;
    if (!h->pad_.is_on()) {
      pend.on = false;
      return;
    }
    if (!(h->pad_.state() == multivoicer::PadState::kRinging ||
          (cut && h->pad_.state() == multivoicer::PadState::kCatching)) ||
        (h->pad_.is_open() && !h->pad_.follows_keys() && !last) ||
        (!last &&
         h->n - grabN < (int64_t)((h->p.padLenMs * 0.001f + 0.12f) * h->fs)))
      return;
    if (!h->pad_.follows_keys() && !h->pad_.HasVoices()) return;
    if (!have) return;
    if (pend.src == Host) {
      const int k = track->find(pend.t, PadTrack::Catch, Host, NEAR);
      if (k >= 0) track->erase(k);
    }
    const int s = track->room(pend.t);
    if (s >= 0 && h->save(track->shot[s])) {
      const int i =
          track->insert(pend.t, PadTrack::Catch, pend.src, pend.late, pass);
      if (i >= 0)
        track->e[i].shot = s;
      else
        track->shot[s].is_used = false;
    }
    pend.on = false;
  }
  // The song starts here, or has jumped here: make the pad and the transpose
  // what they would be had it played from the top Between a mirrored catch
  // without a key and its chord, the vowel is there and waits: the host brings
  // the chord, but not the catch again
  void chase() {
    wantChase = false;
    int i = track->before(from - 0.001, true);
    const int k = track->before(from - 0.001, false);
    bool open = false;
    if (i >= 0 && track->e[i].kind == PadTrack::LetGo &&
        track->e[i].src == Host && track->e[i].value) {
      int j = i + 1;
      while (j < track->n && track->e[j].kind == PadTrack::Transpose) j++;
      if (j < track->n && track->e[j].kind == PadTrack::Catch &&
          track->e[j].src == Host && track->e[j].value) {
        i = j;
        open = true;
        track->e[i].pass = pass;
      }
    }
    if (i >= 0 && track->e[i].kind == PadTrack::Catch) {
      h->load(track->shot[track->e[i].shot], open);
      born = true;
      mirrored = track->e[i].src == Host;
      pedalOwns = false;
      grabN = h->n;
      chased = from;
    } else if (born) {
      h->setSustain(false);
      born = false;
    }
    if (k >= 0) {
      played = track->e[k].value;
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
      h->setSustain(false);
      born = false;
    }
    pend.on = takeover = wantChase = false;
  }  // a pad that belongs to the song ends with it
  double nextClick() const {
    for (int i = 0; i < track->n; i++)
      if (track->e[i].src == Click && track->e[i].t >= done)
        return track->e[i].t;
    return 1e12;
  }
  void playClicks() {
    for (int i = 0; i < track->n;) {
      PadTrack::E& e = track->e[i];
      if (e.src != Click || e.t < done || e.t > now + 1e-9) {
        i++;
        continue;
      }
      if (takeover) {
        track->erase(i);
        continue;
      }
      if (e.kind == PadTrack::Catch) {
        h->load(track->shot[e.shot]);
        born = true;
        mirrored = pedalOwns = false;
        grabN = h->n;
        pend.on = false;
      } else if (e.kind == PadTrack::LetGo && h->pad_.is_on()) {
        h->setSustain(false);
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
    for (int i = 0; i < track->n;) {
      const PadTrack::E& e = track->e[i];
      if (e.src == Host && e.pass != pass && e.t >= from &&
          e.t < now - NEAR - 0.1 &&
          !(e.kind == PadTrack::Catch && pend.on &&
            h->pad_.state() == multivoicer::PadState::kCatching)) {
        if (e.kind == PadTrack::LetGo && !e.value && mirrored && born)
          h->setSustain(false);
        track->erase(i);
      } else
        i++;
    }
  }
  void recatch() {
    if (h->pad_.is_on()) {
      h->setSustain(false);
      h->setSustain(true);
    }
  }  // the old pad fades out under the new one
  void renew(double r) {
    h.reset(new Harm(r > 1000 ? (float)r : 48000.f));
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
    quiet = handsOn = counted = 0;
    std::fill(sentAt, sentAt + kCount, (int64_t)-1000000);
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
    for (int i = 0; i < kCount; i++) v[i] = known[i] = defs[i].def;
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
    const D& d = defs[i];
    p.name = d.name;
    p.symbol = d.sym;
    p.unit = d.unit;
    p.hints = d.hints;
    p.ranges.def = d.def;
    p.ranges.min = d.lo;
    p.ranges.max = d.hi;
    auto en = [&](std::initializer_list<const char*> l) {
      auto* e = new ParameterEnumerationValue[l.size()];
      int k = 0;
      for (auto s : l) {
        e[k].value = d.lo + k;
        e[k].label = s;
        k++;
      }
      p.enumValues.count = l.size();
      p.enumValues.restrictedMode = true;
      p.enumValues.values = e;
    };
    if (i == kFrozen) en({"-", "- "});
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
    if (i == kModel || i == kPModel || i == kCModel || i == kHModel)
      en({"Tape", "Tube", "Clip"});
    if (i == kWheel) en({"Fifths", "Semitones"});
    if (i == kMaxSlide) en({"1", "2", "Scale step", "5", "12", "No limit"});
    if (i == kPanMode) en({"Standard", "Custom", "Choir"});
    if (i == kTuneTo) en({"Scale", "Held keys"});
  }
  void initProgramName(uint32_t i, String& n) override { n = progNames[i]; }
  float getParameterValue(uint32_t i) const override { return par(i); }
  void setParameterValue(uint32_t i, float x) override {
    if (i >= kCount || !(std::fabs(x) < 1e6f)) return;
    x = std::clamp(x, defs[i].lo, defs[i].hi);
    v[i].store(x, std::memory_order_relaxed);
    dirty.store(true, std::memory_order_release);
  }
  void loadProgram(uint32_t i) override {
    for (int k = 0; k < kCount; k++)
      v[k].store(progValue(i, k), std::memory_order_relaxed);
    preset = true;
    dirty.store(true, std::memory_order_release);
  }
  void initState(uint32_t i, State& s) override {
    s.key = i ? "moves" : "pads";
    s.label = i ? "Song memory" : "Pad track";
    s.defaultValue = "-";
    s.hints = kStateIsOnlyForDSP;
  }
  String getState(const char* key) const override {
    if (!std::strcmp(key, "moves")) return store();
    if (std::strcmp(key, "pads")) return String();
    std::unique_ptr<PadTrack> c(new PadTrack);
    {
      std::lock_guard<std::mutex> g(track->m);
      track->copyTo(*c);
    }
    if (!c->n) return String("-");
    const std::vector<uint8_t> b = c->pack();
    return String::asBase64(b.data(), b.size());
  }
  void setState(const char* key, const char* value) override {
    if (!std::strcmp(key, "moves")) {
      load(value);
      loaded = fed = true;
      return;
    }
    if (std::strcmp(key, "pads")) return;
    if (!fed) load("-");
    fed = false; /* states come in the order of their names: a project without a
                    memory ends the one that was here */
    std::unique_ptr<PadTrack> c(new PadTrack);
    if (value && value[0] && value[0] != '-') {
      const std::vector<uint8_t> b = d_getChunkFromBase64String(value);
      if (!b.empty()) c->unpack(b.data(), b.size());
    }
    {
      std::lock_guard<std::mutex> g(track->m);
      track->clear();
      c->copyTo(*track);
    }
    loaded = true;
  }
  void sampleRateChanged(double r) override {
    renew(r);
    fresh = false;
  }
  void activate() override {
    if (h && std::fabs(h->fs - getSampleRate()) < 1)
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
      snap.heard.store(
          a + 128 * (++pressed & 255),
          std::memory_order_relaxed);  // commands go by the key as it arrives,
                                       // before any transpose of ours

    if (on && learning) {
      learning = false;
      taught = a;
      v[kKeyBase].store((float)std::min<int>(a, 125),
                        std::memory_order_relaxed);
      snap.learnt.store(std::min<int>(a, 125), std::memory_order_relaxed);
      return;
    }  // the window writes it into the parameter, so that the host hears of it
    if (off && a == taught) {
      taught = -1;
      return;
    }
    if ((on || off) && cmd >= 0 && cmd <= 2 && g(kControlKeys) > .5f) {
      if (cmd == 2) {
        choosing = on;
        if (on && lastKey >= 0 && h->n - lastAt < (int64_t)(0.03f * h->fs)) {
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
      lastAt = h->n;
      const bool waits = h->pad_.is_open() && h->pad_.first_key_at() < 0;
      h->noteOn(t, b / 127.f);
      if (waits && h->pad_.first_key_at() >= 0) {
        pend.t = now;
        pend.late = true;
      }
    } else if (off)
      lift(a);
    else if (s == 0xE0)
      h->bendT = ((b << 7 | a) - 8192) / 8192.f * 2;
    else if (s == 0xB0) {
      if (a == 64 || a == 66) {
        const bool dn = b >= 64;
        if (dn && !pedal) {
          if (chased >= 0 && now - chased < 0.06 && h->pad_.is_on())
            pedalOwns = true; /* the host restates a pedal held across the
                                 start: that pad is already back */
          else {
            const bool was = h->pad_.is_on();
            if (grab(true)) pedalOwns = !was;
          }
        } else if (!dn && pedal && pedalOwns)
          letGo();
        pedal = dn;
      } else if (a == 1) {
        wheel = b / 127.f;
        apply();
      } else if (a == 123 || a == 120) {
        h->allOff();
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
        h->reset();
        forget();
      } else {
        h->restart();
        std::memset(sounding, -1, sizeof sounding);
        choosing = false;
        button = g(kSustain) > .5f;
      }
    }
    if (loaded.exchange(false)) quiet = h->n + (int64_t)(0.2f * h->fs);
    std::unique_lock<std::mutex> lk(track->m, std::try_to_lock);
    have = lk.owns_lock();
    double pos = 0;
    {
      const TimePosition& t = getTimePosition();
      const int64_t f = (int64_t)t.frame;
      if (t.playing) {
        pos = now = f / (double)h->fs;
        if (!rolling || std::llabs(f - expect) > 64) {
          if (rolling && have) commit(true);
          h->jump();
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
    std::unique_lock<std::mutex> ls(song->m, std::try_to_lock);
    mine = ls.owns_lock();
    const bool m = remember(
        rolling ? pos : (int64_t)getTimePosition().frame / (double)h->fs, d);
    if (have && rolling && wantChase) {
      if (d || m) apply(false);
      chase();
    }  // the pad of this place comes back under the settings of this place
    if (const int c = uiCommand.exchange(0, std::memory_order_acquire)) {
      handsOn = h->n + (int64_t)(0.3f * h->fs);
      if (c == 1)
        grab(false, Click);
      else if (c == 2)
        letGo(Click);
      else if (c == 3)
        byKey = bornKey = false;
      else if (c == 4)
        grab(true, Click);
      else if (c == 5)
        wantClear = true;
      else
        learning = c == 6;
    }
    if (d || m)
      apply(); /* the click before the parameter it also moves, so that it is
                  filed as a click */
    if (wantClear && have) {
      track->clear();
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
            233.1f *
            std::exp2(0.002f * std::sin(2 * 3.14159f * 5 * (t + j) / h->fs));
        ph += f / h->fs;
        if (ph >= 1) ph -= 1;
        const float s = (ph < .5f ? ph * 2 : 0) * 0.2f;
        z += 0.2f * (s - z);
        buf[0][j] = buf[1][j] = z;
      }
      in = const_cast<const float**>(new const float*[2]{buf[0], buf[1]});
      auto at = [&](double sec) {
        const int64_t q = (int64_t)(sec * h->fs);
        return q >= t && q < t + N;
      };
      static const int ch[] = {18, 30, 46, 54, 58, 61}, c2[] = {63, 68, 73};
      if (at(.6))
        for (int k : ch) h->noteOn(k, .9f);
      if (getenv("MV_SLIDE") && at(2.55)) {
        static const int n[] = {23, 35, 44, 51, 59, 63};
        for (int k : ch) h->noteOff(k);
        for (int k : n) h->noteOn(k, 1);
      }
      if (at(3.0)) {
        v[kSustain] = 1;
        apply();
        for (int k : ch) h->noteOff(k);
      }
      if (at(3.6))
        for (int k : c2) h->noteOn(k, 1);
      t += N;
    }
#endif
    while (i < N) {
      now = pos + i / (double)h->fs;
      uint32_t e = std::min(N, i + 256);
      if (mine && rules && rolling) {
        if ((due - pos) * h->fs <= i + 1e-6) {
          do settle(std::max(now, due));
          while ((due - pos) * h->fs <= i + 1e-6);
          apply(false);
        }
        const double c = (due - pos) * h->fs;
        if (c < N)
          e = std::min(e, std::max(i + 1, (uint32_t)std::ceil(c - 1e-6)));
      }  // a change may lie between two samples: it is due on the next
      if (have && rolling) {
        playClicks();
        const double c = (nextClick() - pos) * h->fs;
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
      h->process(mono, out[0] + i, out[1] + i, e - i);
      if (pend.on && pend.mute &&
          h->pad_.state() == multivoicer::PadState::kRinging) {
        pend.t = now;
        pend.late = true;
        pend.mute = false;
      }
      i = e;
    }
    while (k < ne) midi(ev[k++]);
    {
      const double z =
          expect / (double)h->fs; /* a frame over the rate, as pos will be: the
                                     same place is the same number */
      if (mine && open) song->run(z);
      if (rolling && (mine || pass == passOf)) reached = z;
    }
    tell();
    if (have) {
      file();
      commit();
      if (rolling) lapse();
      snap.saved.store(track->catches(), std::memory_order_relaxed);
    }
    snap.recording.store(rolling && hostIsRecording, std::memory_order_relaxed);
    hostTailSamples = fades + h->roomTail();
    constexpr auto rx = std::memory_order_relaxed;
    int c = 0;
    for (int q = 0; q < 96; q++) {
      const bool pad = q >= 48;
      const auto& x = pad ? h->pad_.layer().group().begin()[q - 48]
                          : h->live_.group().begin()[q];
      auto& s = snap.v[q];
      const bool wait = pad && x.vowel < 0;
      s.pitch.store(
          x.pitch + x.just_cents * .01f +
              (pad && !h->pad_.follows_keys() ? h->pad_.sound().bend - h->ref
                                              : h->bend),
          rx);
      s.pan.store(x.pan == multivoicer::kNoPan ? 0 : x.pan, rx);
      s.level.store(wait ? 1 : x.envelope * x.level, rx);
      s.state.store(!x.is_on ? 0 : wait ? 3 : pad ? 2 : 1, rx);
      if (pad && x.is_on && x.is_held && x.copy == 0) c++;
    }
    snap.sung.store(
        h->pitch.voiced()
            ? 69 + 12 * std::log2(h->fs / h->pitch.period() / 440.f) - h->ref
            : 0,
        rx);
    for (int i = 0; i < 3 * kIvN; i++) {
      const auto& x = h->autos.voice(i % kIvN, i / kIvN);
      auto& s = snap.v[96 + i];
      s.pitch.store(h->autos.pitch(i % kIvN) - h->ref, rx);
      s.pan.store(x.pan == multivoicer::kNoPan ? 0 : x.pan, rx);
      s.level.store(h->pitch.voiced() ? x.envelope * x.level : 0, rx);
      s.state.store(x.is_on && h->corrector.is_singing() ? 4 : 0, rx);
    }
    snap.wheel.store(wheel, rx);
    snap.fixed.store(h->pitch.voiced() && h->p.tuneLead
                         ? 100 * h->corrector.correction()
                         : 0,
                     rx);
    snap.note.store(h->corrector.note(), rx);
    snap.press.store(h->inC.compressor_reduction_db(), rx);
    snap.ess.store(-20 * std::log10(std::max(h->inC.de_esser_gain(), 1e-3f)),
                   rx);
    for (int i = 0; i < 5; i++) {
      snap.meter[i].store(
          std::max(h->peak[i], snap.meter[i].load(rx) *
                                   std::exp2(-(float)N / (0.12f * h->fs))),
          rx);
      h->peak[i] = 0;
    }
    snap.learning.store(learning, rx);
    snap.sustained.store(c, rx);
    snap.engaged.store(h->pad_.is_on(), rx);
    snap.padState.store(static_cast<int>(h->pad_.state()), rx);
    snap.offset.store(offset(), rx);
    snap.choosing.store(choosing, rx);
    snap.root.store(h->leadTriad.root, rx);
    snap.third.store(static_cast<int>(h->leadTriad.third), rx);
    snap.seq.fetch_add(1, rx);
  }
};
Plugin* createPlugin() { return new Multivoicer(); }
END_NAMESPACE_DISTRHO
