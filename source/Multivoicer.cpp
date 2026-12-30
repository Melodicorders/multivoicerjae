#include "Shared.hpp"
#include "extra/ScopedDenormalDisable.hpp"
#include "PadTrack.hpp"
#include "extra/Base64.hpp"
#include <memory>
START_NAMESPACE_DISTRHO
class Multivoicer : public MvPlugin {
  std::unique_ptr<Harm> h; std::atomic<float> v[kCount]; std::atomic<bool> dirty{true}; bool pedal=false,pedalOwns=false,button=false,again=false,fresh=false; int64_t expect=-1,lastAt=-1; int lastKey=-1,played=0,knob=0; bool byKey=false,choosing=false; int8_t sounding[128]; /* raw key -> note it started, so a key always ends what it began */ float wheel=0,eL=0,eR=0; float mono[256];
  // where we are in the song, and what of the present belongs to it
  std::unique_ptr<PadTrack> track{new PadTrack}; std::atomic<bool> loaded{false}; bool have=false,rolling=false,born=false,bornKey=false,mirrored=false,takeover=false,wantChase=false,wantClear=false; double now=0,from=0,done=0,chased=-1; uint32_t pass=0; int64_t grabN=-1000000,quiet=0,handsOn=0; struct{ bool on=false; double t=0; uint8_t src=0; } pend;
  static float clean(float x){ uint32_t b; std::memcpy(&b,&x,4); return (b&0x7F800000u)>=0x41000000u?0.f:x; }  // NaN, Inf and |x| >= 8 become 0; bitwise, so fast-math cannot remove it
  static float db(float x){ return x<=-59.5f?0.f:std::pow(10.f,x/20); }
  float g(int i)const{ return v[i].load(std::memory_order_relaxed); }
  // Parameters may arrive on any thread, so setters only store; the audio thread applies them here at the start of a block.
  void apply(){ Params&p=h->p; p.lead=db(g(kLead));p.voices=0.9f*db(g(kVoices));p.slideMs=g(kSlide);p.attackMs=g(kAttack);p.releaseMs=g(kRelease);p.tone=g(kTone)*.01f*(1-wheel);p.width=g(kWidth)*.01f;
    p.unison=(int)(g(kCopies)+.5f);p.detuneCents=g(kDetune);p.follow=g(kFollow)*.01f;p.driftCents=g(kDrift);p.formantSt=g(kFormant);p.tuneLead=g(kTune)>.5f;p.tuneMs=g(kTuneMs);
    static const int sc[3]={0xFFF,0xAB5,0x5AD}; const int m=sc[std::clamp((int)(g(kScale)+.5f),0,2)],k=(int)(g(kKey)+.5f); p.scaleMask=((m<<k)|(m>>(12-k)))&0xFFF; p.panStart=g(kPanStart);
    p.padGain=db(g(kPadLevel));p.padTone=g(kPadTone)*.01f;p.padWidth=g(kPadWidth)*.01f;p.padMotion=g(kPadMotion)*.01f;p.padFormant=g(kPadFormant);p.padDetune=g(kPadDetune);p.padInMs=g(kPadIn);p.padOutMs=g(kPadOut);p.padLenMs=g(kPadLen); h->setPadFollow(g(kPadNotes)>.5f); h->setJust(g(kJust)>.5f);
    const bool b=g(kSustain)>.5f,a=g(kPadAgain)>.5f; if(h->n<quiet){} else if(b!=button)byParameter(b); button=b; if(a&&!again&&h->sustain&&h->n>=quiet)grab(true,rolling&&hostIsRecording?Click:Host); again=a;
    const int t=(int)std::lround(g(kTranspose)); if(t!=knob){knob=t;byKey=bornKey=false;} hostTailSamples=(uint32_t)(0.0022f*std::max(p.releaseMs,p.padOutMs)*h->fs); }
  int offset()const{ return byKey?played:knob; }
  void choose(int key){ played=std::clamp(key-60,-24,24); byKey=true; bornKey=rolling; note(PadTrack::Transpose,PadTrack::Host,played); }
  void lift(int a){ if(sounding[a]>=0){ h->noteOff(sounding[a]); sounding[a]=-1; } }
  // Button, pedal and keys all lead here, and the last action wins
  enum { Host=PadTrack::Host, Click=PadTrack::Click };
  bool grab(bool anew,uint8_t src=Host){ if(h->sustain&&(!anew||h->n-grabN<(int64_t)(0.08f*h->fs)))return false; pedalOwns=false; grabN=h->n; born=rolling; pend.on=false; if(src==Click&&hostIsRecording)takeover=true;
    // Playing back an A0 or a pedal: if this catch is on the pad track and the same keys are down, ring that very pad again. If the chord was edited, catch it anew
    if(src==Host&&rolling&&have&&!hostIsRecording){ const int i=track->find(now,PadTrack::Catch,Host,NEAR); if(i>=0&&track->e[i].shot>=0&&h->sameKeys(track->shot[track->e[i].shot])){ h->load(track->shot[track->e[i].shot]); track->e[i].pass=pass; mirrored=true; return true; } }
    if(h->sustain)recatch(); else h->setSustain(true); if(rolling&&(src==Host||hostIsRecording)){ pend.on=true;pend.t=now;pend.src=src; } mirrored=src==Host; return true; }
  void letGo(uint8_t src=Host){ pedalOwns=false; if(!h->sustain)return; if(src==Click&&hostIsRecording)takeover=true; if(rolling&&!pend.on&&(src==Host||hostIsRecording))note(PadTrack::LetGo,src,0); pend.on=false; h->setSustain(false); }
  // ---- the pad track
  // The Sustain parameter moved without the window: a mapped controller, or automation. While recording, file it as a click, since nothing else may remember it.
  // If the host then plays it back by itself, it is automation after all: from there on the entry only mirrors it
  void byParameter(bool down){ if(rolling&&!hostIsRecording&&have&&h->n>=handsOn){ const int i=track->find(now,down?PadTrack::Catch:PadTrack::LetGo,Click,NEAR); if(i>=0){track->e[i].src=Host;track->e[i].pass=pass;} } const uint8_t src=rolling&&hostIsRecording?Click:Host; if(down)grab(false,src); else letGo(src); }
  static constexpr double NEAR=0.15;   // s: a note that far from its entry is still the same event: hosts shift recordings by their latency
  struct Note{ double t; uint8_t kind,src; int8_t value; }; Note box[32]; int boxed=0;   // written here first, so that a busy lock never loses one
  void note(uint8_t kind,uint8_t src,int value){ if(rolling&&boxed<32)box[boxed++]={now,kind,src,(int8_t)value}; }
  void file(){ for(int i=0;i<boxed;i++){ const Note&b=box[i]; if(b.src==Host){ const int k=track->find(b.t,b.kind,Host,NEAR); if(k>=0)track->erase(k); } track->insert(b.t,b.kind,b.src,b.value,pass); } boxed=0; }
  // commit iff the catch succeeded: the vowel is in, and there is a chord (or the keyboard plays it)
  void commit(bool last=false){ if(!pend.on)return; if(!h->sustain){pend.on=false;return;} if(h->state!=Harm::Ringing||(h->padOpen&&!h->p.padFollow)||(!last&&h->n-grabN<(int64_t)((h->p.padLenMs*0.001f+0.12f)*h->fs)))return; if(!h->p.padFollow&&!h->anyPad())return; if(!have)return;
    if(pend.src==Host){ const int k=track->find(pend.t,PadTrack::Catch,Host,NEAR); if(k>=0)track->erase(k); } const int s=track->room(pend.t); if(s>=0&&h->save(track->shot[s])){ const int i=track->insert(pend.t,PadTrack::Catch,pend.src,0,pass); if(i>=0)track->e[i].shot=s; else track->shot[s].used=false; } pend.on=false; }
  // The song starts here, or has jumped here: make the pad and the transpose what they would be had it played from the top
  void chase(){ wantChase=false; const int i=track->before(from-0.001,true),k=track->before(from-0.001,false); if(i>=0&&track->e[i].kind==PadTrack::Catch){ h->load(track->shot[track->e[i].shot]); born=true; mirrored=track->e[i].src==Host; pedalOwns=false; grabN=h->n; chased=from; } else if(born){ h->setSustain(false); born=false; }
    if(k>=0){played=track->e[k].value;byKey=bornKey=true;} else if(bornKey)byKey=bornKey=false; }
  void begin(double at){ pass++; from=done=at; takeover=false; pend.on=false; chased=-1; pedal=pedalOwns=false; wantChase=true; }
  void stopped(){ have?commit(true):void(); if(born){ h->setSustain(false); born=false; } pend.on=takeover=wantChase=false; }   // a pad that belongs to the song ends with it
  double nextClick()const{ for(int i=0;i<track->n;i++)if(track->e[i].src==Click&&track->e[i].t>=done)return track->e[i].t; return 1e12; }
  void playClicks(){ for(int i=0;i<track->n;){ PadTrack::E&e=track->e[i]; if(e.src!=Click||e.t<done||e.t>now+1e-9){i++;continue;} if(takeover){ track->erase(i); continue; } if(e.kind==PadTrack::Catch){ h->load(track->shot[e.shot]); born=true; mirrored=pedalOwns=false; grabN=h->n; pend.on=false; } else if(e.kind==PadTrack::LetGo&&h->sustain){ h->setSustain(false); pend.on=false; } i++; } done=std::nextafter(now,1e12); }
  // a mirrored entry whose note did not come has been deleted from the clip
  void lapse(){ for(int i=0;i<track->n;){ const PadTrack::E&e=track->e[i]; if(e.src==Host&&e.pass!=pass&&e.t>=from&&e.t<now-NEAR-0.1){ if(e.kind==PadTrack::LetGo&&mirrored&&born)h->setSustain(false); track->erase(i); } else i++; } }
  void recatch(){ if(h->sustain){h->setSustain(false);h->setSustain(true);} }   // the old pad fades out under the new one
  void renew(double r){ h.reset(new Harm(r>1000?(float)r:48000.f)); forget(); }
  void forget(){ pedal=pedalOwns=again=false; button=g(kSustain)>.5f; /* only a change of the button counts, not where it was left */ rolling=born=bornKey=mirrored=takeover=wantChase=pend.on=false; boxed=0; grabN=-1000000; quiet=handsOn=0; wheel=0; expect=-1; byKey=choosing=false; lastKey=-1; std::memset(sounding,-1,sizeof sounding); dirty=true; }
public:
  Multivoicer(){ for(int i=0;i<kCount;i++)v[i]=defs[i].def; renew(getSampleRate()); }
protected:
  const char*getLabel()const override{return "Multivoicer";}
  const char*getDescription()const override{return "Sing, and play the harmony on a MIDI keyboard.";}
  const char*getMaker()const override{return "Jae";}
  const char*getLicense()const override{return "ISC";}
  uint32_t getVersion()const override{return d_version(MV_MAJOR,MV_MINOR,MV_PATCH);}
  int64_t getUniqueId()const override{return d_cconst('J','M','v','c');}
  void initParameter(uint32_t i,Parameter&p)override{ const D&d=defs[i]; p.name=d.name;p.symbol=d.sym;p.unit=d.unit;p.hints=d.hints;p.ranges.def=d.def;p.ranges.min=d.lo;p.ranges.max=d.hi;
    auto en=[&](std::initializer_list<const char*>l){ auto*e=new ParameterEnumerationValue[l.size()]; int k=0; for(auto s:l){e[k].value=d.lo+k;e[k].label=s;k++;} p.enumValues.count=l.size();p.enumValues.restrictedMode=true;p.enumValues.values=e; };
    if(i==kFrozen)en({"-","- "}); if(i==kPadNotes)en({"Held chord","Follow keys"}); if(i==kControlKeys)en({"Off","On"});
    if(i==kKey)en({"C","C#/Db","D","D#/Eb","E","F","F#/Gb","G","G#/Ab","A","A#/Bb","B"});
    if(i==kScale)en({"Chromatic","Major","Natural minor"}); }
  void initProgramName(uint32_t i,String&n)override{ n=progNames[i]; }
  float getParameterValue(uint32_t i)const override{ return g(i); }
  void setParameterValue(uint32_t i,float x)override{ v[i].store(x,std::memory_order_relaxed); dirty.store(true,std::memory_order_release); }
  void loadProgram(uint32_t i)override{ for(int k=0;k<kCount;k++)v[k].store(progValue(i,k),std::memory_order_relaxed); dirty.store(true,std::memory_order_release); }
  void initState(uint32_t,State&s)override{ s.key="pads"; s.label="Pad track"; s.defaultValue="-"; s.hints=kStateIsOnlyForDSP; }
  String getState(const char*key)const override{ if(std::strcmp(key,"pads"))return String(); std::unique_ptr<PadTrack> c(new PadTrack); { std::lock_guard<std::mutex> g(track->m); track->copyTo(*c); } if(!c->n)return String("-"); const std::vector<uint8_t> b=c->pack(); return String::asBase64(b.data(),b.size()); }
  void setState(const char*key,const char*value)override{ if(std::strcmp(key,"pads"))return; std::unique_ptr<PadTrack> c(new PadTrack); if(value&&value[0]&&value[0]!='-'){ const std::vector<uint8_t> b=d_getChunkFromBase64String(value); if(!b.empty())c->unpack(b.data(),b.size()); } { std::lock_guard<std::mutex> g(track->m); track->clear(); c->copyTo(*track); } loaded=true; }
  void sampleRateChanged(double r)override{ renew(r); fresh=false; }
  void activate()override{ if(h&&std::fabs(h->fs-getSampleRate())<1)fresh=true; else renew(getSampleRate()); }   // hosts reset plugins when playback starts or stops: a ringing pad lives through it
  void midi(const MidiEvent&e){ if(e.size<1||e.size>3)return; const uint8_t s=e.data[0]&0xF0,a=e.data[1]&127,b=e.data[2]&127;
    const bool on=s==0x90&&b>0,off=s==0x80||(s==0x90&&!b);
    if((on||off)&&a>=kKeyCatch&&a<=kKeyTranspose&&g(kControlKeys)>.5f){ if(a==kKeyTranspose){ choosing=on; if(on&&lastKey>=0&&h->n-lastAt<(int64_t)(0.03f*h->fs)){ lift(lastKey); choose(lastKey); } } else if(on){ if(a==kKeyCatch)grab(true); else letGo(); } }   // a quantised clip may put the key a hair before B0
    else if(on){ if(choosing){choose(a);return;} const int t=a+offset(); if(t<0||t>127)return; if(sounding[a]>=0&&sounding[a]!=t)lift(a); sounding[a]=(int8_t)t; lastKey=a; lastAt=h->n; h->noteOn(t,b/127.f); } else if(off)lift(a);
    else if(s==0xE0)h->bendT=((b<<7|a)-8192)/8192.f*2;
    else if(s==0xB0){ if(a==64||a==66){ const bool dn=b>=64; if(dn&&!pedal){ if(chased>=0&&now-chased<0.06&&h->sustain)pedalOwns=true; /* the host restates a pedal held across the start: that pad is already back */ else { const bool was=h->sustain; if(grab(true))pedalOwns=!was; } } else if(!dn&&pedal&&pedalOwns)letGo(); pedal=dn; } else if(a==1){wheel=b/127.f;apply();} else if(a==123||a==120){ h->allOff(); std::memset(sounding,-1,sizeof sounding); choosing=false; } } }
  void run(const float**in,float**out,uint32_t N,const MidiEvent*ev,uint32_t ne)override{ const ScopedDenormalDisable sdd; 
    // After a reset: in an export start from nothing, so that the same project always gives the same file; live, keep a ringing pad
    if(fresh){ fresh=false; if(hostIsOffline){ h->reset(); forget(); } else { h->restart(); std::memset(sounding,-1,sizeof sounding); choosing=false; button=g(kSustain)>.5f; } }
    if(loaded.exchange(false))quiet=h->n+(int64_t)(0.2f*h->fs);
    std::unique_lock<std::mutex> lk(track->m,std::try_to_lock); have=lk.owns_lock(); double pos=0;
    { const TimePosition&t=getTimePosition(); const int64_t f=(int64_t)t.frame; if(t.playing){ pos=now=f/(double)h->fs; if(!rolling||std::llabs(f-expect)>64){ if(rolling&&have)commit(true); h->jump(); rolling=true; begin(pos); } expect=f+N; } else { if(rolling){ stopped(); rolling=false; } expect=-1; } }
    if(have&&rolling&&wantChase)chase();
    const bool d=dirty.exchange(false,std::memory_order_acquire); if(const int c=uiCommand.exchange(0,std::memory_order_acquire)){ handsOn=h->n+(int64_t)(0.3f*h->fs); if(c==1)grab(false,Click); else if(c==2)letGo(Click); else if(c==3)byKey=bornKey=false; else if(c==4)grab(true,Click); else wantClear=true; } if(d)apply(); /* the click before the parameter it also moves, so that it is filed as a click */ if(wantClear&&have){ track->clear(); wantClear=false; } uint32_t i=0,k=0;
#ifdef MV_DEMO   // screenshots only: a synthetic singer and a scripted chord
    { static int64_t t=0; static float ph=0,z=0; static float buf[2][8192]; for(uint32_t j=0;j<N;j++){ const float f=233.1f*std::exp2(0.002f*std::sin(2*3.14159f*5*(t+j)/h->fs)); ph+=f/h->fs; if(ph>=1)ph-=1; const float s=(ph<.5f?ph*2:0)*0.2f; z+=0.2f*(s-z); buf[0][j]=buf[1][j]=z; } in=const_cast<const float**>(new const float*[2]{buf[0],buf[1]}); auto at=[&](double sec){const int64_t q=(int64_t)(sec*h->fs);return q>=t&&q<t+N;}; static const int ch[]={42,54,58,61,65,70},c2[]={63,68,73}; if(at(.6))for(int k:ch)h->noteOn(k,.9f); if(at(3.0)){v[kSustain]=1;apply();for(int k:ch)h->noteOff(k);} if(at(3.6))for(int k:c2)h->noteOn(k,1); t+=N; }
#endif
    while(i<N){ now=pos+i/(double)h->fs; uint32_t e=std::min(N,i+256); if(have&&rolling){ playClicks(); const double c=(nextClick()-pos)*h->fs; if(c<N)e=std::min(e,std::max(i+1,(uint32_t)std::ceil(c-1e-6))); }
      while(k<ne&&ev[k].frame<=i)midi(ev[k++]); if(k<ne)e=std::min(e,std::max(i+1,ev[k].frame));
      for(uint32_t j=i;j<e;j++){ const float l=clean(in[0][j]),r=clean(in[1][j]); eL+=1e-4f*(l*l-eL); eR+=1e-4f*(r*r-eR); mono[j-i]=eR<0.001f*eL?l:eL<0.001f*eR?r:0.5f*(l+r); }  // a mic on one side only is still full level
      h->process(mono,out[0]+i,out[1]+i,e-i); i=e; } while(k<ne)midi(ev[k++]);
    if(have){ file(); commit(); if(rolling)lapse(); snap.saved.store(track->catches(),std::memory_order_relaxed); } snap.recording.store(rolling&&hostIsRecording,std::memory_order_relaxed);
    constexpr auto rx=std::memory_order_relaxed; int c=0; for(int q=0;q<96;q++){ const bool pad=q>=48; const auto&x=pad?h->pad_.v[q-48]:h->live_.v[q]; auto&s=snap.v[q]; const bool wait=pad&&x.slot<0; s.pitch.store(x.p2+x.jc*.01f+(pad&&!h->p.padFollow?h->caught.bend:h->bend),rx);s.pan.store(x.panC>9?0:x.panC,rx);s.level.store(wait?1:x.env*x.vel,rx);s.state.store(!x.on?0:wait?3:pad?2:1,rx); if(pad&&x.on&&x.down&&x.uni==0)c++; }
    snap.sung.store(h->voiced?69+12*std::log2(h->fs/h->T/440.f):0,rx); snap.tone.store(h->p.tone,rx); snap.sustained.store(c,rx); snap.engaged.store(h->sustain,rx); snap.padState.store(h->state,rx); snap.offset.store(offset(),rx); snap.choosing.store(choosing,rx); snap.root.store(h->leadRoot,rx); snap.third.store(h->leadThird,rx); snap.seq.fetch_add(1,rx); }
};
Plugin*createPlugin(){ return new Multivoicer(); }
END_NAMESPACE_DISTRHO
