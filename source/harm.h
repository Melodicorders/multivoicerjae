// Real-time vocal harmonizer core. No allocation, locks or I/O after construction.
// Two layers share one singer: the live harmony, and a pad made from a caught vowel. Each has its own voices, filter, level and pan.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
struct Params {
  float attackMs=15, releaseMs=120, slideMs=250;                 // slideMs: time to cover 95% of the interval; below 10 = re-attack
  float tone=1;                                                 // 0 dark .. 1 open: low-pass on the live harmony only
  float width=0.7f, panStart=45;                                // pan cap of the highest notes; notes at or below panStart stay central
  float detuneCents=0; int unison=1; float follow=0.45f, driftCents=5, formantTrack=0.08f, formantSt=0;
  float lead=1.0f, voices=0.9f; bool tuneLead=false; float tuneMs=35; int scaleMask=0xFFF; bool just=false;   // just: root-position triads are tuned 4:5:6 or 10:12:15 above a root that stays in 12TET
  // the pad: everything is relative to the sound at the moment of the catch, so the neutral setting is exactly "as caught"
  float padGain=1, padTone=0, padWidth=1, padFormant=0, padDetune=0, padMotion=0.6f, padInMs=120, padOutMs=900, padLenMs=200; bool padFollow=false;
};
struct Harm {
  static constexpr float MEMORY=0.5f;   // s: a chord let go this recently is still where the next one slides from
  static constexpr int RB=1<<19, RM=RB-1, DB=1<<14, DM=DB-1, NM=1024, MAXV=48, MAXG=20, WT=2048, SL=1<<17, NSL=8, FM=720;
  struct Mark{ int64_t pos; float T,rms,sim; bool v; };   // sim: how alike this period and the previous one are, 1 = identical
  struct Grain{ double c; float L,g,phi; double src; int slot; bool on; };      // c: output time of centre, src: source position of centre
  struct Slot{ float buf[SL]; float at[FM],T[FM],g[FM],dev[FM]; int n,len; };     // a caught vowel: its samples, and per period its place, length, gain and pitch offset
  struct Voice{ bool on,down,reused; int grp,uni,U,sign,key,slot,walk,dir; int64_t orphan,asg,child,rel; float panC,pan[2],from,vel,relMul,env,tgt,p1,p2,rc,rf,drift,glideK,gk,wpos,spot; double next; float jt,jc,jk; bool jl; Grain g[MAXG]; };   // j*: just intonation, cents: target, current, how far locked, locked
  struct Layer{ int jr,jm; int64_t jAt,jPress; bool jNew; Voice v[MAXV]; int64_t balAt; double net; float nSm,toneS,widthS,gain,tg,ta,tw,z[2][2]; };
  struct Fx{ float attack,release,tone,width,gain,detune,drift,follow,formant,bend; int unison; };      // the effects a layer is playing with
  enum { Off, Armed, Catching, Ringing };
  float fs; Params p; float in[RB],dec[DB],win[WT+2]; float dAcc,d1,d2; int64_t n; Mark mk[NM]; int64_t nm; float T,Tprev,clar; bool voiced; int hop; float level;
  float lfFast,lfSlow,dev; Layer live_,pad_; Slot sl[NSL]; bool live; int good; int64_t lastLive,liveStart; float sus; uint32_t rng; Voice ld; float ldTarget,ldP; uint8_t phys[128]; /* how many times each key is down: overlapping repeats in a clip count twice */ int grpN; float bend,bendT,gLead;
  bool sustain,padOpen,pressedLive; int state,curSlot; int64_t t0,padOpenAt,pressAt,chordAt; Fx caught; uint32_t catches; float padAt,padDir,padWob; int leadRoot,leadThird;   // the triad the singer is tuned to
  int TMIN,TMAX; long detects; int DEC; float dk,r44;   // DEC: decimation of the coarse pitch search, chosen so its rate stays near 11 kHz; r44: 44100/fs
  Harm(float fs_):fs(std::clamp(fs_,8000.f,384000.f)){ DEC=1; while(DEC<32&&fs/(DEC*2)>10500)DEC*=2; dk=1-std::exp(-2*(float)M_PI*2707/fs); r44=44100/fs; reset(); }
  void reset(){ std::memset(in,0,sizeof in);std::memset(dec,0,sizeof dec);std::memset(&live_,0,sizeof live_);std::memset(&pad_,0,sizeof pad_);std::memset(sl,0,sizeof sl);std::memset(&ld,0,sizeof ld);std::memset(mk,0,sizeof mk);
    for(int i=0;i<WT+2;i++)win[i]=0.5f*(1+std::cos(M_PI*std::min(i,WT)/(double)WT)); dAcc=d1=d2=0;n=0;nm=0;T=Tprev=fs/200;clar=0;voiced=false;hop=std::max(1,(int)(fs*0.0025f/DEC))*DEC;level=0;lfFast=lfSlow=0;dev=0;live=false;good=0;sus=0;rng=12345;ldP=0;std::memset(phys,0,sizeof phys);grpN=0;lastLive=-1000000;liveStart=0;bend=bendT=0;gLead=0;ldTarget=0;
    for(Layer*y:{&live_,&pad_}){y->balAt=-1;y->jr=-1;y->jAt=-1;y->jPress=-1000000;y->nSm=1;y->toneS=1;y->widthS=p.width;y->tg=1;y->ta=0.3f;y->tw=1;} sustain=false;padOpen=false;pressedLive=false;state=Off;curSlot=-1;t0=0;padOpenAt=-1;pressAt=-1;chordAt=-1;catches=0;leadRoot=-1;leadThird=4;padAt=0;padDir=1;padWob=0;caught=liveFx();
    TMIN=(int)(fs/900);TMAX=(int)(fs/75);detects=0; for(auto&m:mk)m.T=T; mk[0].pos=0;nm=1; ld.next=0; }
  // Forget the singer and the keys but keep a ringing pad, for when the host merely stops and restarts the audio
  void restart(){ live_.jr=-1; live_.jAt=-1; leadRoot=-1; for(auto&x:live_.v)x.on=false; std::memset(phys,0,sizeof phys); std::memset(in,0,sizeof in); std::memset(dec,0,sizeof dec); voiced=live=false; good=0; for(auto&m:mk)m.v=false; lastLive=n-(int64_t)fs; if(state==Catching)state=curSlot>=0&&anyPad()?Ringing:Armed; }
  bool anyPad()const{ for(auto&x:pad_.v)if(x.on&&x.down&&x.slot>=0)return true; return false; }
  // The host moved the playhead. Some hosts then repeat the note-on of every note already sounding, without a note-off: do not count those as a second finger
  bool jumped=false; void jump(){ jumped=true; for(auto&c:phys)c=std::min<uint8_t>(c,1); }
  Fx liveFx()const{ return {p.attackMs,p.releaseMs,p.tone,p.width,p.voices,p.detuneCents,p.driftCents,p.follow,p.formantSt,bend,std::clamp(p.unison,1,3)}; }
  Fx catchFx()const{ Fx f=liveFx(); if(f.gain<=0)f.gain=0.9f; return f; }   // with the harmony switched off, the pad takes the normal harmony level
  Fx padFx()const{ Fx f=caught; f.attack=p.padInMs;f.release=p.padOutMs;f.tone=std::clamp(f.tone+p.padTone,0.f,1.f);f.width=std::clamp(f.width*p.padWidth,0.f,1.f);f.gain*=p.padGain;f.detune+=p.padDetune;f.formant+=p.padFormant; if(p.padFollow)f.bend=bend; return f; }
  float rnd(){ rng=rng*1664525u+1013904223u; return (int32_t)rng*(1.0f/2147483648.0f); }
  // ---- period detection: normalized square difference, coarse at fs/4 then refined
  float ncc(int64_t end,int W,int tau)const{ float a=0,b=1e-9f; for(int i=0;i<W;i++){ float x=in[(end-i)&RM],y=in[(end-i-tau)&RM]; a+=x*y; b+=x*x+y*y; } return 2*a/b; }
  void detect(){ detects++; const int64_t dn=n/DEC-1; const int lo=TMIN/DEC,hi=TMAX/DEC; float x[1024]; const int W=hi; const int L=std::min(1024,W+hi+4); for(int i=0;i<L;i++)x[i]=dec[(dn-i)&DM];
    float r[400]; float e0=0; for(int i=0;i<W;i++)e0+=x[i]*x[i]; const float rms=std::sqrt(e0/W);
    float best=0; for(int t=lo-1;t<=hi+1;t++){ int w=std::min(W,std::max(t*2,60)); float a=0,b=1e-7f; for(int i=0;i<w;i++){a+=x[i]*x[i+t];b+=x[i]*x[i]+x[i+t]*x[i+t];} r[t]=2*a/b; if(t>=lo&&r[t]>best)best=r[t]; }
    level=std::max(rms,level*0.9995f); bool loud=rms>0.0022f; float on=voiced?0.62f:0.80f;
    if(best<on||!loud){ voiced=false; clar=best; return; }
    // candidates: peaks. Prefer the shortest near-best lag; bias toward continuity
    int pick=0; float ps=-1; for(int t=lo;t<=hi;t++) if(r[t]>=r[t-1]&&r[t]>r[t+1]&&r[t]>0.8f*best){ float s=r[t]-0.03f*std::log2((float)t/lo)*0.6f; if(voiced){ float d=std::fabs(std::log2(t*DEC/T)); s-=0.12f*std::min(d,1.0f); } if(s>ps){ps=s;pick=t;} }
    if(!pick){voiced=false;return;}
    float rr[2*32+3]; int c0=pick*DEC-DEC-1,bi=1; for(int k=0;k<2*DEC+3;k++){ int tau=c0+k; rr[k]=ncc(n-1,std::max(tau*2,160),tau); if(k&&k<2*DEC+2&&rr[k]>rr[bi])bi=k; }
    float a=rr[bi-1],b=rr[bi],c=rr[bi+1],d=a-2*b+c; float off=std::fabs(d)>1e-9f?std::clamp(0.5f*(a-c)/d,-1.f,1.f):0; float Tn=c0+bi+off;
    bool was=voiced; voiced=true; clar=b; Tprev=T; T=was&&std::fabs(std::log2(Tn/T))<0.12f?0.5f*T+0.5f*Tn:Tn;
    float lf=std::log2(fs/T); float dt=hop/fs; if(!was){lfFast=lfSlow=lf;} lfFast+=(lf-lfFast)*(1-std::exp(-dt/0.008f)); lfSlow+=(lf-lfSlow)*(1-std::exp(-dt/0.15f)); dev=0.04f*std::tanh((lfFast-lfSlow)/0.04f); }
  // ---- analysis epochs, kept in phase with the previous one by local correlation
  void marks(){ Mark&m0=mk[(nm-1)%NM]; float P=voiced?T:fs*0.005f; const int half=(int)(P*0.5f); int R=voiced?(int)(P*0.15f)+1:0;
    if(n-1<m0.pos+(int64_t)(P)+R+half) return; int64_t c=m0.pos+(int64_t)(P+0.5f),bp=c; if(voiced){ float bs=-1e9f; for(int64_t j=c-R;j<=c+R;j++){ float a=0,x2=1e-9f; for(int i=-half;i<=half;i+=2){ float u=in[(j+i)&RM]; a+=u*in[(m0.pos+i)&RM]; x2+=u*u; }
        float s=m0.v?a/std::sqrt(x2):0; s=m0.v?s:std::fabs(in[j&RM]); float env=0; for(int i=-8;i<=8;i+=2)env+=std::fabs(in[(j+i)&RM]); s=m0.v?s*(1+0.02f*env/(env+0.3f)):s; if(s>bs){bs=s;bp=j;} } }
    float e=0; int k=0; for(int i=-half;i<=half;i+=2,k++){float u=in[(bp+i)&RM];e+=u*u;} float r=std::sqrt(e/std::max(k,1)); bool ok=voiced&&r>0.07f*level; float sm=0; if(ok&&m0.v){ float ab=0,aa=1e-9f,bb=1e-9f; for(int i=-half;i<=half;i+=2){ const float u=in[(bp+i)&RM],w=in[(m0.pos+i)&RM]; ab+=u*w;aa+=u*u;bb+=w*w; } sm=ab/std::sqrt(aa*bb); } sus=std::max(r,sus*std::exp(-P/(0.30f*fs))); mk[nm%NM]={bp,P,r,sm,ok}; nm++; const bool steady=ok&&r>0.42f*sus&&r>0.12f*level; good=steady?good+1:0;
    if(!steady&&live){ live=false; lastLive=n; } else if(good>=3&&!live){ live=true; liveStart=n; } }
  // ---- the catch. Pressing Sustain keeps the next padLenMs of vowel, the chord, and every effect as set at that moment.
  //      Until that stretch is complete the pad already rings on the part of this vowel sung so far, then moves over to the full catch.
  //      Pressed in a pause, it takes the vowel just finished (within 0.3 s); otherwise it waits for the next one.
  int64_t span()const{ return (int64_t)std::min(p.padLenMs*0.001f*fs,0.85f*SL); }
  void setSustain(bool on){ if(on==sustain)return; sustain=on; if(!on){ state=Off; padOpen=false; for(auto&x:pad_.v)if(x.on){ x.down=false; if(x.slot<0)x.on=false; } return; }
    curSlot=-1; pressedLive=live; pressAt=n; chordAt=-1; takeChord(); if(live){ state=Catching; t0=n; const int s=grab(std::max(n-span(),liveStart-(int64_t)(0.02f*fs)),n,0.03f); if(s>=0)give(s); }
    else if(n-lastLive<(int64_t)(0.3f*fs)){ const int s=grab(lastLive-span(),n,0.04f); if(s>=0){give(s);state=Ringing;} else state=Armed; } else state=Armed; }
  // copy the chord as it stands: pitches mid-slide, pans, copies and loudness included
  void takeChord(bool late=false){ if(late){ bool any=false; for(auto&q:live_.v)if(q.on&&q.down&&!q.orphan)any=true; if(!any)return; } else caught=catchFx(); catches++; int k=0; for(auto&x:pad_.v)if(x.on&&x.down){ x.down=false; if(x.slot<0)x.on=false; } bool any=false; for(const auto&q:live_.v)if(q.on&&q.down&&(!late||!q.orphan))any=true; for(const auto&q:live_.v)if(any?(q.on&&q.down&&(!late||!q.orphan)):(!late&&q.on&&!q.down&&q.rel>0&&n-q.rel<(int64_t)(0.1f*fs))){ Voice&x=*freeVoice(pad_); x=q; x.down=true; x.rel=0; for(auto&g:x.g)g.on=false; x.env=0;x.orphan=0;x.relMul=1;x.slot=-1;x.child=-1000000;x.next=(double)n; k++; } pad_.jr=live_.jr; pad_.jm=live_.jm; pad_.jNew=false; pad_.jAt=n+gest(); padOpen=!k; padOpenAt=-1; pad_.toneS=padFx().tone; pad_.widthS=padFx().width; pad_.nSm=std::max(k,1); if(k)pad_.gain=padFx().gain; }
  void give(int s){ curSlot=s; for(auto&x:pad_.v)if(x.on&&x.down){ const bool first=x.slot<0; x.slot=s; if(first){ x.spot=0.5f+0.35f*rnd(); x.dir=rnd()>0?1:-1; x.next=n+4+(0.25f+0.25f*rnd())*fs/(440*std::exp2((x.key-69)/12.f)); } x.wpos=std::clamp(x.spot*(sl[s].n-1),0.f,(float)(sl[s].n-1)); x.walk=(int)x.wpos; } }
  void lateChord(){ if(chordAt<0||n<chordAt)return; chordAt=-1; const int s=curSlot; takeChord(true); padOpen=false; if(s>=0)give(s); }
  void watch(){ if(state==Armed&&live){ bool keys=false,kept=false; for(auto&x:live_.v)if(x.on&&x.down)keys=true; for(auto&x:pad_.v)if(x.on&&x.down)kept=true; if(keys||!kept)takeChord(); else { caught=catchFx(); catches++; } state=Catching; t0=n; } if(state!=Catching)return; const bool ended=!live&&n-lastLive>(int64_t)(0.03f*fs); if(n-t0<span()&&!ended)return;
    int s=grab(std::min(t0,n-span()),n,0.045f); if(s<0&&pressedLive)s=grab(t0-span(),n,0.02f); /* pressed on a vowel: something must ring. Waiting for one: a blip does not count */ if(s>=0)give(s); state=(s>=0||curSlot>=0)?Ringing:Armed; }
  // Copy the longest clean run of periods between a and b into a free slot. Strict first, then more forgiving, so a steady vowel is taken clean and a rough one is still taken.
  int grab(int64_t a,int64_t b,float need){ a=std::max({a,n-RB+4096,(int64_t)1}); static const float Q[6]={0.95f,0.92f,0.88f,0.82f,0.74f,0.62f},D[6]={0.03f,0.035f,0.045f,0.06f,0.08f,0.12f}; const int64_t lo=std::max<int64_t>(2,nm-NM+2); int64_t bh=-1,bl=0,bs=0;
    for(int q=0;q<6;q++){ const int64_t want=(int64_t)(q<3?std::max(need*fs,0.45f*(b-a)):need*fs); bs=0; int64_t i=nm-1; while(i>lo&&mk[i%NM].pos+(int64_t)(1.8f*mk[i%NM].T)+4>=n)i--; while(i>lo&&mk[i%NM].pos>=a){ auto ok=[&](int64_t k){ const Mark&m=mk[k%NM],&w=mk[(k-1)%NM]; return k>lo&&m.v&&w.v&&m.pos>=a&&m.sim>Q[q]&&std::fabs(m.T/w.T-1)<D[q]&&m.rms>(q<4?0.12f:0.07f)*level; };
        if(!ok(i)){i--;continue;} int64_t j=i; while(ok(j)&&i-j<FM-1)j--; const int64_t d=mk[i%NM].pos-mk[j%NM].pos; if(d>bs){bs=d;bh=i;bl=j;} i=j-1; } if(bs>=want&&bh-bl>=4)break; bh=-1; }
    if(bh<0)return -1; float mx=0; for(int64_t k=bl;k<=bh;k++)mx=std::max(mx,mk[k%NM].rms); while(bh-bl>5&&mk[bh%NM].rms<0.35f*mx)bh--; while(bh-bl>5&&mk[bl%NM].rms<0.35f*mx)bl++; if(bh-bl>12){bh--;bl++;}
    const int s=freeSlot(); Slot&S=sl[s]; const int64_t base=mk[bl%NM].pos-(int64_t)(1.8f*mk[bl%NM].T)-8,end=mk[bh%NM].pos+(int64_t)(1.8f*mk[bh%NM].T)+8; S.len=(int)std::min<int64_t>(end-base,SL); float tot=0; int c=0; float tmp[FM]; for(int64_t k=bl;k<=bh&&c<FM;k++){ const Mark&m=mk[k%NM]; const float at=(float)(m.pos-base); if(at+1.8f*m.T+4>S.len)break; S.at[c]=at;S.T[c]=m.T;S.g[c]=m.rms;tot+=m.rms;tmp[c]=m.T;c++; } if(c<4)return -1;
    S.n=c; std::nth_element(tmp,tmp+c/2,tmp+c); const float med=tmp[c/2],tgt=std::max(tot/c,0.35f*level); for(int k=0;k<c;k++){ S.g[k]=tgt/std::max(S.g[k],1e-6f); S.dev[k]=std::clamp(std::log2(med/S.T[k]),-0.06f,0.06f); } for(int k=0;k<S.len;k++)S.buf[k]=in[(base+k)&RM]; return s; }
  int freeSlot(){ float e[NSL]={0}; for(auto&x:pad_.v)if(x.on){ if(x.slot>=0)e[x.slot]=std::max(e[x.slot],0.001f+x.env+(x.down?1:0)); for(auto&g:x.g)if(g.on&&g.slot>=0)e[g.slot]=std::max(e[g.slot],0.001f+x.env); } if(curSlot>=0)e[curSlot]+=1; int b=0; for(int i=1;i<NSL;i++)if(e[i]<e[b])b=i; if(e[b]>0)for(auto&x:pad_.v)if(x.on&&x.slot==b)x.on=false; return b; }
  // held chord: the pad keeps the chord it caught. follow keys: it plays whatever you play, with the caught vowel
  void setPadFollow(bool f){ if(f==p.padFollow)return; p.padFollow=f; if(!sustain||!f)return; for(auto&x:pad_.v)if(x.on&&x.down&&!phys[x.key])x.down=false; for(int k=0;k<128;k++)if(phys[k]){ bool has=false; for(auto&x:pad_.v)if(x.on&&x.down&&x.key==k)has=true; if(!has)press(pad_,k,1); } }
  // ---- a caught pad as a value: everything needed to make it ring again, at any sample rate
  static constexpr int CAP=44000;
  struct Shot{ bool used,open; float fs,scale; int len,n,nv,jr,jm; Fx fx; struct N{ int key,uni,U,sign,grp; float vel,tgt,rc,rf,glideK,spot,jt; int jl; } v[MAXV]; float at[FM],T[FM],g[FM],dev[FM]; int16_t pcm[CAP]; };
  bool save(Shot&s)const{ if(!sustain||state!=Ringing||curSlot<0)return false; const Slot&S=sl[curSlot]; if(S.n<4)return false; int d=std::max(1,(int)std::ceil(fs/48000-0.01f)); while(S.len/d>CAP)d++;
    s.fs=fs/d; s.len=S.len/d; s.n=S.n; float mx=1e-6f; for(int i=0;i<S.len;i++)mx=std::max(mx,std::fabs(S.buf[i])); s.scale=mx/32767; for(int i=0;i<s.len;i++){ float a=0; for(int k=0;k<d;k++)a+=S.buf[i*d+k]; s.pcm[i]=(int16_t)std::lround(std::clamp(a/(d*s.scale),-32767.f,32767.f)); }
    for(int k=0;k<S.n;k++){ s.at[k]=S.at[k]/d;s.T[k]=S.T[k]/d;s.g[k]=S.g[k];s.dev[k]=S.dev[k]; } s.fx=caught; s.jr=pad_.jr; s.jm=pad_.jm; s.open=false; s.nv=0; if(!p.padFollow)for(auto&x:pad_.v)if(x.on&&x.down&&s.nv<MAXV)s.v[s.nv++]={x.key,x.uni,x.U,x.sign,x.grp,x.vel,x.tgt,x.rc,x.rf,x.glideK,x.spot,x.jt,x.jl}; s.used=true; return true; }
  void load(const Shot&s){ for(auto&x:pad_.v)if(x.on&&x.down){ x.down=false; if(x.slot<0)x.on=false; } sustain=true; state=Ringing; padOpen=false; padOpenAt=pressAt=chordAt=-1; curSlot=-1; const int c=freeSlot(); Slot&S=sl[c]; const float r=fs/s.fs; S.len=std::min((int)(s.len*r),SL); S.n=s.n;
    if(std::fabs(r-1)<1e-4f)for(int i=0;i<S.len;i++)S.buf[i]=s.pcm[i]*s.scale; else for(int i=0;i<S.len;i++){ const double q=i/(double)r; const int k=std::min((int)q,s.len-2); const float f=(float)(q-k); S.buf[i]=(s.pcm[k]+f*(s.pcm[k+1]-s.pcm[k]))*s.scale; }
    for(int k=0;k<s.n;k++){ S.at[k]=std::min(s.at[k]*r,(float)(S.len-1));S.T[k]=s.T[k]*r;S.g[k]=s.g[k];S.dev[k]=s.dev[k]; } curSlot=c; caught=s.fx; catches++; pad_.jr=s.jr; pad_.jm=s.jm; pad_.jAt=-1; pad_.jNew=false; int k=0,last=-1;
    if(p.padFollow){ for(int q=0;q<128;q++)if(phys[q]){place(pad_,q,1);k++;} } else for(int i=0;i<s.nv;i++){ const Shot::N&q=s.v[i]; Voice&x=*freeVoice(pad_); initVoice(x,q.key,q.uni,q.U,q.tgt); if(q.grp!=last){last=q.grp;grpN++;} x.grp=grpN; x.tgt=q.tgt; x.vel=q.vel;x.sign=q.sign;x.rc=q.rc;x.rf=q.rf;x.glideK=q.glideK;x.spot=q.spot;x.jt=x.jc=q.jt;x.jl=q.jl!=0;x.jk=x.jl; x.reused=true; x.asg=n-(int64_t)fs; x.child=-1000000; x.slot=c; x.wpos=x.spot*(S.n-1); x.walk=(int)x.wpos; k++; }
    pad_.toneS=padFx().tone; pad_.widthS=padFx().width; pad_.nSm=std::max(k,1); if(k)pad_.gain=padFx().gain; }
  // are exactly these keys down now?
  bool sameKeys(const Shot&s)const{ bool a[128]={}; for(int i=0;i<s.nv;i++)if(s.v[i].key>=0&&s.v[i].key<128)a[s.v[i].key]=true; for(int k=0;k<128;k++)if(a[k]!=(phys[k]>0))return false; return true; }
  // ---- keys
  float cap(float key)const{ return std::clamp((key-p.panStart)/36.f,0.f,1.f); }   // pan cap: 0 at panStart and below, 1 three octaves above
  void initVoice(Voice&x,int key,int u,int U,float from){ std::memset(&x,0,sizeof x); x.on=x.down=true;x.key=key;x.tgt=key; x.p1=x.p2=x.from=from; x.uni=u;x.U=U; x.sign=1; x.rc=rnd(); x.rf=0.012f*rnd(); x.spot=0.5f+0.35f*rnd(); x.dir=rnd()>0?1:-1;
    x.next=n+4+(0.25f+0.25f*rnd())*fs/(440*std::exp2((key-69)/12.f)); /* up to half a period: glottal pulses of a chord should not all land together */ x.glideK=1+0.12f*rnd(); x.vel=1; x.relMul=1; x.asg=n; x.panC=99; x.slot=-1; }
  static Voice* freeVoice(Layer&Y){ for(auto&x:Y.v)if(!x.on)return &x; Voice*b=Y.v; for(auto&x:Y.v)if(!x.down&&(b->down||x.env<b->env))b=&x; return b; }
  int64_t gest()const{ return (int64_t)(0.06f*fs); }
  bool sliding()const{ return p.slideMs>=10; }
  void noteOn(int key,float vel){ if(key<0||key>127)return; if(phys[key]<(jumped?1:250))phys[key]++; const float g=0.35f+0.65f*vel; press(live_,key,g); if(!sustain)return; if(!p.padFollow&&!padOpen&&pressAt>=0&&n-pressAt<gest())chordAt=n+(int64_t)(0.03f*fs);
    if(p.padFollow)press(pad_,key,g); else if(padOpen){ if(padOpenAt<0)padOpenAt=n; if(n-padOpenAt<(int64_t)(0.15f*fs)){ spawn(pad_,key,caught.unison,(float)key,g); balance(pad_); tune(pad_,true); } else padOpen=false; } }   // caught without a chord: the pad takes the next one played
  void noteOff(int key){ if(key<0||key>127)return; if(phys[key]>0&&--phys[key]>0)return; lift(live_,key); if(sustain&&p.padFollow)lift(pad_,key); }
  // In slide mode a released voice waits 50 ms for a new key to adopt it, and a new key may also start from a voice still held:
  // either way one gesture is one matching between the old chord and the new
  // ---- just triads. The rule: the pitch classes above the bass are exactly {0,3,7} or {0,4,7}, i.e. a root-position triad in any voicing.
  //      The root keeps its 12TET pitch; the others move by the cents below. A chord is judged when a key lands and again 60 ms after the hand stops,
  //      and lifting fingers never detunes what is left: only a new key, or a new triad, changes the tuning.
  static float cents(int above,int third){ return above==third?(third==4?-13.6863f:15.6413f):above==7?1.9550f:0.f; }   // 5/4, 6/5, 3/2
  static int over(int key,int root){ return ((key-root)%12+12)%12; }
  static bool triad(const Layer&Y,int&root,int&third){ int lo=999; for(auto&x:Y.v)if(x.on&&x.down&&!x.orphan)lo=std::min(lo,x.key); if(lo==999)return false; int m=0; for(auto&x:Y.v)if(x.on&&x.down&&!x.orphan)m|=1<<over(x.key,lo); third=m==0x91?4:m==0x89?3:0; root=lo%12; return third!=0; }
  void settle(Layer&Y,bool lock){ if(!lock)Y.jr=-1; for(auto&x:Y.v)if(x.on&&x.down&&!x.orphan){ x.jl=lock; x.jt=lock?cents(over(x.key,Y.jr),Y.jm):0; if(x.asg==n&&!x.reused){x.jc=x.jt;x.jk=lock;} } }
  void tune(Layer&Y,bool pressed){ if(!p.just)return; if(pressed)Y.jPress=n; int r,t; if((pressed||n-Y.jPress<(int64_t)(0.15f*fs))&&triad(Y,r,t)){ Y.jr=r;Y.jm=t;Y.jNew=false; settle(Y,true); } else { Y.jNew=Y.jNew||pressed; Y.jAt=n+gest(); } }
  void retune(Layer&Y){ Y.jAt=-1; if(!p.just)return; int r,t; if(triad(Y,r,t)){ Y.jr=r;Y.jm=t; settle(Y,true); } else if(Y.jNew||n-Y.jPress<(int64_t)(0.25f*fs))settle(Y,false); /* keys lifted right after a press are the end of a chord change, not of a chord */ else { bool any=false; for(auto&x:Y.v)if(x.on&&x.down)any=true; if(!any)Y.jr=-1; } Y.jNew=false; }
  void setJust(bool on){ if(on==p.just)return; p.just=on; for(Layer*Y:{&live_,&pad_}){ if(Y==&pad_&&!p.padFollow)continue; /* a held pad stays as caught */ if(on){Y->jNew=true;retune(*Y);} else settle(*Y,false); } }
  void press(Layer&Y,int key,float g){ place(Y,key,g); tune(Y,true); }
  void place(Layer&Y,int key,float g){ const int U=&Y==&pad_?caught.unison:std::clamp(p.unison,1,3); const bool sl_=sliding();
    if(sl_){ bool same=false; for(auto&x:Y.v)if(x.on&&x.down&&x.key==key){ x.orphan=0;x.vel=g;same=true; } if(same)return; }   // a common tone simply stays
    else for(auto&x:Y.v)if(x.on&&x.down&&x.key==key)x.down=false;
    if(sl_){ int bg=-1; float bd=1e9f; for(auto&x:Y.v)if(x.on&&x.down&&x.orphan>0){ float d=std::fabs(x.p2-key); if(d<bd){bd=d;bg=x.grp;} }
      if(bg<0){ for(auto&x:Y.v)if(!x.down&&x.rel>0&&x.relMul<2&&n-x.rel<(int64_t)(MEMORY*fs)&&x.U==U){ float d=std::fabs(x.p2-key); if(d<bd){bd=d;bg=x.grp;} }   // already fading, or just gone: pick it up where it was
        if(bg>=0){ int c=0; for(auto&x:Y.v)if(!x.down&&x.rel>0&&x.relMul<2&&x.grp==bg)c++; if(c!=U)bg=-1; else for(auto&x:Y.v)if(!x.down&&x.rel>0&&x.relMul<2&&x.grp==bg){ if(!x.on){x.env=0;for(auto&g:x.g)g.on=false;x.next=n+4;} x.on=x.down=true;x.rel=0;x.relMul=1;x.child=-1000000; if(&Y==&pad_)x.slot=curSlot>=0?curSlot:x.slot; } } }
      if(bg>=0){ for(auto&x:Y.v)if(x.on&&x.down&&x.grp==bg){ x.key=key;x.tgt=key;x.orphan=0;x.reused=true;x.from=x.p2;x.asg=n;x.vel=g; } rematch(Y); balance(Y); return; }
      Voice*par=nullptr; for(int pass=0;pass<2&&!par;pass++){ bd=1e9f; for(auto&x:Y.v)if(x.on&&x.down&&n-x.asg>gest()&&(pass||n-x.child>gest())){ float d=std::fabs(x.p2-key); if(d<bd){bd=d;par=&x;} } }
      if(par){ const float from=par->p2; const int sg=par->sign,pg=par->grp; for(auto&x:Y.v)if(x.on&&x.grp==pg)x.child=n; const int ng=spawn(Y,key,U,from,g); for(auto&x:Y.v)if(x.on&&x.grp==ng){x.reused=true;x.sign=sg;} rematch(Y); balance(Y); return; } }
    spawn(Y,key,U,(float)key,g); balance(Y); }
  int spawn(Layer&Y,int key,int U,float from,float g){ ++grpN; for(int u=0;u<U;u++){ Voice&x=*freeVoice(Y); initVoice(x,key,u,U,from); x.grp=grpN; x.vel=g; x.child=-1000000; if(&Y==&pad_&&curSlot>=0){ x.slot=curSlot; x.wpos=x.spot*(sl[curSlot].n-1); x.walk=(int)x.wpos; } } return grpN; }
  // keys of one gesture arrive in any order: re-pair sorted origins with sorted keys (least total motion, no crossings)
  void rematch(Layer&Y){ struct G{int grp;float from;int key;}; G a[MAXV]; int na=0; for(auto&x:Y.v)if(x.on&&x.down&&x.reused&&!x.orphan&&n-x.asg<gest()){ bool dup=false; for(int i=0;i<na;i++)if(a[i].grp==x.grp)dup=true; if(!dup)a[na++]={x.grp,x.from,x.key}; }
    int k[MAXV]; for(int i=0;i<na;i++)k[i]=a[i].key; std::sort(k,k+na); std::sort(a,a+na,[](const G&p,const G&q){return p.from<q.from;}); for(int i=0;i<na;i++)for(auto&x:Y.v)if(x.on&&x.grp==a[i].grp){x.key=k[i];x.tgt=k[i];} }
  void lift(Layer&Y,int key){ for(auto&x:Y.v)if(x.on&&x.down&&x.key==key&&!x.orphan){ if(!sliding()){x.down=false;} else if(n-x.child<(int64_t)(0.15f*fs)){ x.down=false; x.relMul=6; } else x.orphan=std::max<int64_t>(1,(int64_t)(0.05f*fs)); } if(!sliding())balance(Y); tune(Y,false); }
  void allOff(){ live_.jr=-1; if(p.padFollow)pad_.jr=-1; for(auto&x:live_.v)x.down=false; if(p.padFollow)for(auto&x:pad_.v)x.down=false; std::memset(phys,0,sizeof phys); }   // hosts send this when the transport stops: a held pad survives it
  void silence(){ for(auto&x:live_.v)x.on=false; for(auto&x:pad_.v)x.on=false; std::memset(phys,0,sizeof phys); }
  // ---- pan. Each note sits at sign * width * cap(pitch). net = sum of signed caps.
  //      New notes of a gesture: widest first, each to the lighter side (greedy number partition), so |net| <= widest cap.
  //      Held and sliding notes keep their side, unless |net| still exceeds that bound 120 ms after the hand settles; then the single best flip.
  void balance(Layer&Y,bool settled=false){ if(!settled)Y.balAt=n+(int64_t)(0.12f*fs); struct G{int grp;float c;int s;bool fresh;}; G a[MAXV]; int na=0; float mx=0; for(auto&x:Y.v)if(x.on&&x.down&&x.U==1){ G g={x.grp,cap(x.tgt),x.sign,!x.reused&&n-x.asg<gest()}; a[na++]=g; mx=std::max(mx,g.c); }
    std::sort(a,a+na,[](const G&p,const G&q){return p.c>q.c;}); double B=0; for(int i=0;i<na;i++)if(!a[i].fresh)B+=a[i].s*a[i].c; for(int i=0;i<na;i++)if(a[i].fresh){ a[i].s=B>1e-6?-1:B<-1e-6?1:a[i].s; B+=a[i].s*a[i].c; }
    if(settled)for(int it=0;it<na&&std::fabs(B)>mx+1e-4;it++){ int bi=-1; double bb=std::fabs(B)-1e-6; for(int i=0;i<na;i++){ double t=std::fabs(B-2*a[i].s*a[i].c); if(t<bb){bb=t;bi=i;} } if(bi<0)break; B-=2*a[bi].s*a[bi].c; a[bi].s=-a[bi].s; }
    Y.net=B; for(int i=0;i<na;i++)for(auto&x:Y.v)if(x.on&&x.grp==a[i].grp)x.sign=a[i].s; }
  // ---- grains. Each voice re-spaces single periods of the source at its own pitch; the source is the singer now, or a caught vowel
  static Grain* room(Voice&x){ for(auto&q:x.g)if(!q.on)return &q; return nullptr; }
  void advance(Voice&x,float Tout){ x.next+=Tout; if(x.next<n-Tout*4)x.next=n; }
  void emitLive(Voice&x,float lt,float phi,bool lead){ const Mark&m=mk[(nm-1)%NM]; const float Ts=m.T,Tout=m.v?fs/std::exp2(lt):Ts; const float gg=m.v?std::sqrt(std::min(Tout/Ts,2.5f)):(lead?1.f:0.f); if(Grain*g=room(x))*g={(double)x.next+Ts,Ts,gg,phi,(double)m.pos,-1,true}; advance(x,Tout); }
  // the pad scans its vowel back and forth. Motion sets how much of it, how fast, and how much of its own wobble survives; at 0 it stands still on one period
  void emitPad(Voice&x,float lt,float phi,float follow){ const Slot&S=sl[x.slot]; const float m=p.padMotion,lo=(1-m)*x.spot*(S.n-1),hi=lo+m*(S.n-1); lt+=follow*m*(S.dev[x.walk]*(1-x.jk)+padWob*x.jk); const float Tout=fs/std::exp2(lt); if(hi-lo>1){ if(rnd()>0.985f)x.dir=-x.dir; if(x.wpos<=lo)x.dir=1; if(x.wpos>=hi)x.dir=-1; x.wpos+=x.dir*(0.25f+0.5f*m)*std::min(1.f,Tout/S.T[x.walk]); } else x.wpos+=std::clamp(lo-x.wpos,-0.5f,0.5f);
    x.wpos=std::clamp(x.wpos,0.f,(float)(S.n-1)); x.walk=std::clamp((int)std::lround(x.wpos),0,S.n-1); const float Ts=S.T[x.walk]; if(Grain*g=room(x))*g={(double)x.next+Ts,Ts,std::sqrt(std::min(Tout/Ts,2.5f))*0.95f*S.g[x.walk],phi,S.at[x.walk],x.slot,true}; advance(x,Tout); }
  // Unlocked pad voices each carry the wobble of the period they happen to be on, like a choir. In a locked triad that would pull the ratios apart,
  // so there all of them share one wobble: a single reader that walks the caught vowel back and forth
  void sharedWobble(){ if(curSlot<0)return; const Slot&S=sl[curSlot]; if(S.n<2)return; const float m=p.padMotion,lo=(1-m)*0.5f*(S.n-1),hi=lo+m*(S.n-1); padAt+=padDir*(0.25f+0.5f*m)*16/std::max(S.T[std::clamp((int)padAt,0,S.n-1)],1.f); if(padAt>=hi){padAt=hi;padDir=-1;} if(padAt<=lo){padAt=lo;padDir=1;} const int k=std::clamp((int)padAt,0,S.n-2); const float w=std::clamp(padAt-k,0.f,1.f); padWob+=kj*(S.dev[k]+w*(S.dev[k+1]-S.dev[k])-padWob); }
  float sum(Voice&x){ float s=0; for(auto&g:x.g)if(g.on){ float d=(float)(n-g.c); if(d>=g.L){g.on=false;continue;} if(d<=-g.L)continue; float w=std::fabs(d)/g.L*WT; int wi=(int)w; float W=win[wi]+(w-wi)*(win[wi+1]-win[wi]); double sp=g.src+d*g.phi; int64_t si=(int64_t)std::floor(sp); float f=(float)(sp-si); float a,b,c,e;
        if(g.slot<0){a=in[(si-1)&RM];b=in[si&RM];c=in[(si+1)&RM];e=in[(si+2)&RM];} else{const Slot&S=sl[g.slot];int q=(int)si;if(q<1||q>S.len-3)continue;a=S.buf[q-1];b=S.buf[q];c=S.buf[q+1];e=S.buf[q+2];}
        float y=b+0.5f*f*(c-a+f*(2*a-5*b+4*c-e+f*(3*(b-c)+e-a))); s+=g.g*W*y; }
    return s; }
  static float safe(float x){ const float a=std::fabs(x); if(a<=0.7f)return x; const float y=0.7f+0.29f*std::tanh((a-0.7f)/0.29f); return x<0?-y:y; } // linear below -3 dBFS, never reaches 0
  static float coef(float ms,float fs){ return ms<=0?1:1-std::exp(-1/(ms*0.001f*fs)); }
  struct K{ float a,r,s; };
  // one layer, one sample: voices, level, tone, added to the output
  void mix(Layer&Y,const Fx&f,const K&k,bool pad,float&L,float&R){ float yl=0,yr=0; int act=0; bool ended=false; for(auto&q:Y.v){ if(!q.on)continue; if(q.orphan>0&&--q.orphan==0){q.down=false;ended=true;} if(!q.down&&!q.rel)q.rel=n; if(q.down||q.env>0.05f)act++; if(pad&&q.slot<0)continue;
      if((n&15)==0||q.panC>9){ q.gk=sliding()?coef(p.slideMs*q.glideK/4.74f,fs):1; const float c=Y.widthS*cap(q.p2); const float t=q.U>1?c*(2.0f*q.uni/(q.U-1)-1):c*q.sign; if(q.panC>9||(!pad&&n-q.asg<gest()))q.panC=t; else q.panC+=((t<0)!=(q.panC<0)?kp2:kp)*(t-q.panC); const float th=(q.panC+1)*0.25f*(float)M_PI; q.pan[0]=std::cos(th);q.pan[1]=std::sin(th); q.jc+=kj*(q.jt-q.jc); q.jk+=kj*((q.jl?1.f:0.f)-q.jk); }
      q.p1+=q.gk*(q.tgt-q.p1); q.p2+=q.gk*(q.p1-q.p2); if((n&63)==0)q.drift+=-q.drift*(64/fs)/0.35f+0.12f*rnd();
      if(n>=q.next){ const float cents=f.detune*(q.U>1?2.0f*q.uni/(q.U-1)-1:q.rc)+f.drift*q.drift*(1-q.jk)+q.jc;   /* independent drift is what makes voices beat, so a locked triad has none */
        const float lt=std::log2(440.f)+(q.p2+f.bend+cents*0.01f-69)/12; const float phi=std::exp2((q.p2-57)*p.formantTrack/12+f.formant/12+q.rf); if(pad)emitPad(q,lt,phi,f.follow); else emitLive(q,lt+f.follow*dev,phi,false); }
      q.env+=(q.down?k.a:std::min(1.f,k.r*q.relMul))*((q.down?1.f:0.f)-q.env); if(!q.down&&q.env<1e-4f){q.on=false;ended=true;continue;}
      const float s=sum(q)*q.env*q.vel; yl+=s*q.pan[0]*1.2f; yr+=s*q.pan[1]*1.2f; }
    if(ended)balance(Y); if(n==Y.balAt)balance(Y,true); if(n==Y.jAt)retune(Y);
    if(act)Y.nSm+=0.0003f*r44*(act-Y.nSm); Y.gain+=0.004f*r44*(f.gain-Y.gain); Y.widthS+=0.001f*r44*(f.width-Y.widthS); const float ng=Y.gain/std::sqrt(std::max(Y.nSm,1.f)); yl*=ng; yr*=ng;
    Y.toneS+=0.001f*r44*(f.tone-Y.toneS); if((n&15)==0){ const float hz=250*std::pow(72.f,Y.toneS); Y.tg=std::tan((float)M_PI*std::min(hz,0.45f*fs)/fs); Y.ta=1/(1+Y.tg*(Y.tg+1.41421356f)); Y.tw=std::clamp((Y.toneS-0.95f)/0.05f,0.f,1.f); } // 250 Hz .. 18 kHz, bypassed when fully open
    for(int c=0;c<2;c++){ float&y=c?yr:yl; float*z=Y.z[c]; const float v3=y-z[1],v1=Y.ta*(z[0]+Y.tg*v3),v2=z[1]+Y.tg*v1; z[0]=2*v1-z[0]; z[1]=2*v2-z[1]; y=v2+(y-v2)*Y.tw; }
    L+=yl; R+=yr; }
  float kp=0,kp2=0,kj=0;
  void process(const float*x,float*L,float*R,int N){ jumped=false; const float kt=coef(p.tuneMs,fs); kp=1-std::exp(-16/(0.07f*fs)); kp2=1-std::exp(-16/(0.25f*fs)); kj=1-std::exp(-16/(0.02f*fs)); Fx fl=liveFx(),fp=padFx(); const K kl{coef(fl.attack/2.2f,fs),coef(fl.release/2.2f,fs),0},kq{coef(fp.attack/2.2f,fs),coef(fp.release/2.2f,fs),0};
    for(int i=0;i<N;i++){ in[n&RM]=x[i]; d1+=dk*(x[i]-d1); d2+=dk*(d1-d2); dAcc+=d2; if((n+1)%DEC==0){dec[(n/DEC)&DM]=dAcc/DEC;dAcc=0;} n++; if(n%hop==0&&n>4*TMAX)detect();
      marks(); if(state!=Off){ const uint32_t c=catches; lateChord(); if(state!=Ringing)watch(); if(c!=catches)fp=padFx(); }
      bend+=0.002f*r44*(bendT-bend); fl.bend=bend; if(p.padFollow)fp.bend=bend; gLead+=0.004f*r44*(p.lead-gLead);
      float yl=0,yr=0; mix(live_,fl,kl,false,yl,yr); mix(pad_,fp,kq,true,yl,yr); float l=x[i];
      if((n&15)==0&&pad_.jr>=0)sharedWobble();
      if((n&63)==0){ leadRoot=-1; if(p.just){ bool keys=false; for(auto&q:live_.v)if(q.on&&q.down)keys=true; const Layer&Y=keys?live_:pad_; if(Y.jr>=0&&(keys||anyPad())){leadRoot=Y.jr;leadThird=Y.jm;} } }
      if(p.tuneLead){ float lf=std::log2(fs/T); float st=69+12*(lf-std::log2(440.f)); if(voiced){ float b=99,bq=st,at=st; for(int o=(int)st-3;o<=(int)st+3;o++){ const int a=leadRoot<0?-1:over(o,leadRoot); if((p.scaleMask>>((o%12+12)%12)&1)||a==0||a==7||(a>0&&a==leadThird)){ const float w=o+(a<0?0:cents(a,leadThird)*0.01f); float d=std::fabs(w-st)-(o==(int)ldTarget?0.25f:0); if(d<b){b=d;bq=o;at=w;} } } ldTarget=bq; ldP+=kt*((at-st)-ldP);} else ldP+=kt*(0-ldP); if(n>=ld.next)emitLive(ld,lf+ldP/12,1,true); l=sum(ld); }
      L[i]=safe(yl+gLead*l*0.75f); R[i]=safe(yr+gLead*l*0.75f); } }
};
