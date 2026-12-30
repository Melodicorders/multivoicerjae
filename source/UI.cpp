#include "DistrhoUI.hpp"
#include "Shared.hpp"
#include "Font.hpp"
#include <cstdio>
#include <string>
#include <chrono>
extern "C" int nvgAddFallbackFontId(NVGcontext*,int,int);
START_NAMESPACE_DISTRHO
// ---- palette: slate ground; amber = the live harmony; teal = the pad
static const Color kBg(33,40,50),kPanel(41,50,62),kCone(52,63,78),kLine(86,100,119),kText(233,236,240),kDim(166,177,191),kLive(255,184,92),kHeld(116,214,199),kDark(24,29,37);
static const float W0=1080,H0=560;
// ---- spelled note names: positions on the line of fifths, window [tonic-5, tonic+6]
static std::string noteName(int midi,int key,int scale,bool octave=true){ static const int maj[12]={0,-5,2,-3,4,-1,6,1,-4,3,-2,5},mn[12]={0,7,2,-3,4,-1,6,1,8,3,-2,5}; const int t=(scale==2?mn:maj)[key]; const int pc=((midi%12)+12)%12; int p=(pc*7)%12; while(p>t+6)p-=12; while(p<t-5)p+=12;
  const int q=p+1, li=((q%7)+7)%7, acc=(q-li)/7; static const char L[]="FCGDAEB"; std::string s(1,L[li]); for(int i=0;i<std::abs(acc);i++)s+=acc>0?"\xE2\x99\xAF":"\xE2\x99\xAD"; if(octave){ char b[8]; std::snprintf(b,8,"%d",(int)std::floor((midi-acc)/12.0)-1); s+=b; } return s; }
static std::string keyName(int key,int scale){ return noteName(60+key,key,scale,false); }
class MvUI : public UI {
  float v[kCount]; MvPlugin*const plug; int hot=-1,drag=-1; double lastY=0; float dragU=0; uint64_t seen=0; std::chrono::steady_clock::time_point lastDraw{}; uint32_t lastClick=0; int lastHit=-1; bool moved=false; std::chrono::steady_clock::time_point asked{}; int f5=-1,f6=-1;
  struct Box{ float x,y,w,h; }; 
  static bool isInt(int i){ return defs[i].hints&kParameterIsInteger; }
  bool split()const{ return plug&&plug->snap.saved.load(std::memory_order_relaxed)>0; }
  Box emptyBox()const{ return{950,115,92,28}; }
  static bool isPad(int i){ return i==kSustain||(i>=kPadLevel&&i<=kPadAgain); }
  static bool isKnob(int i){ return (i>=kSlide&&i<=kVoices)||(i>=kPadLevel&&i<=kPadMotion); }
  Box box(int i)const{ static const int left[16]={kLead,kTranspose,kCopies,kDetune,kDrift,kFollow,kFormant,kPanStart,kControlKeys,kAttack,kRelease,kTune,kTuneMs,kKey,kScale,kJust},right[6]={kPadNotes,kPadLen,kPadIn,kPadOut,kPadFormant,kPadDetune};
    if(i==kSustain)return{774,32,268,76}; if(i==kPadAgain)return{774,115,split()?168.f:268.f,28}; if(i>=kSlide&&i<=kVoices)return{24.f+(i-kSlide)*187.3f,322,150,122}; if(i>=kPadLevel&&i<=kPadMotion){ const int c=i-kPadLevel; return{776.f+(c%2)*134,152.f+(c/2)*126,130,122}; }
    for(int c=0;c<16;c++)if(left[c]==i)return{24.f+(c%8)*89.6f,462.f+(c/8)*44,84,38}; for(int c=0;c<6;c++)if(right[c]==i)return{782.f+(c%2)*134,408.f+(c/2)*44,122,38}; return{-99,-99,0,0}; }
  // ---- knob travel: perceptual, so equal turns feel equal
  static float toU(int i,float x){ const D&d=defs[i]; if(i==kSlide)return std::pow(x/1000,1/2.2f); if(d.hints&kParameterIsLogarithmic)return std::log(x/d.lo)/std::log(d.hi/d.lo); return (x-d.lo)/(d.hi-d.lo); }
  static float fromU(int i,float u){ u=std::clamp(u,0.f,1.f); const D&d=defs[i]; if(i==kSlide){ const float x=1000*std::pow(u,2.2f); return x<10?0:x; } if(d.hints&kParameterIsLogarithmic)return d.lo*std::pow(d.hi/d.lo,u); float x=d.lo+u*(d.hi-d.lo); return isInt(i)?std::round(x):x; }
  std::string show(int i)const{ char b[32]; const float x=v[i]; const int n=(int)std::lround(x); switch(i){
    case kSlide: if(x<10)return "Re-attack"; std::snprintf(b,32,"%d ms",n); break;
    case kTone: { if(x>=99.5f)return "Open"; const float hz=250*std::pow(72.f,x*.01f); hz<1000?std::snprintf(b,32,"%.0f Hz",hz):std::snprintf(b,32,"%.1f kHz",hz/1000); break; }
    case kWidth: if(n==0)return "Mono"; std::snprintf(b,32,"%d%%",n); break;
    case kVoices: case kLead: if(x<=-59.5f)return "Off"; std::snprintf(b,32,"%+.1f dB",x); break;
    case kCopies: std::snprintf(b,32,"%d",n); break; case kDetune: case kDrift: std::snprintf(b,32,"%d cents",n); break; case kAttack: case kRelease: case kTuneMs: std::snprintf(b,32,"%d ms",n); break;
    case kFollow: std::snprintf(b,32,"%d%%",n); break; case kFormant: std::snprintf(b,32,"%+.1f st",x); break; case kPadLevel: if(x<=-59.5f)return "Off"; if(std::fabs(x)<.05f)return "As caught"; std::snprintf(b,32,"%+.1f dB",x); break; case kPadTone: if(!n)return "As caught"; std::snprintf(b,32,"%+d%%",n); break; case kPadWidth: if(n==100)return "As caught"; std::snprintf(b,32,"%d%%",n); break;
    case kPadMotion: if(!n)return "Still"; std::snprintf(b,32,"%d%%",n); break; case kPadFormant: if(std::fabs(x)<.05f)return "As caught"; std::snprintf(b,32,"%+.1f st",x); break; case kPadDetune: if(!n)return "As caught"; std::snprintf(b,32,"+%d cents",n); break;
    case kPadIn: case kPadOut: x<999.5f?std::snprintf(b,32,"%d ms",n):std::snprintf(b,32,"%.1f s",x/1000); break; case kPadLen: std::snprintf(b,32,"%d ms",n); break; case kPadNotes: return n?"Follow keys":"Held chord"; case kControlKeys: return n?"On":"Off"; case kTranspose: { const int o=plug&&plug->snap.seq.load(std::memory_order_relaxed)?plug->snap.offset.load(std::memory_order_relaxed):n; if(!o)return "None"; std::snprintf(b,32,"%+d st",o); break; } case kPanStart: return noteName(n,(int)v[kKey],(int)v[kScale]); case kTune: case kJust: return n?"On":"Off"; case kKey: return keyName(n,(int)v[kScale]); case kScale: return n==0?"Chromatic":n==1?"Major":"Minor"; default: return ""; } return b; }
  static const char*label(int i){ static const char*l[kCount]={"Sustain","Slide","Tone","Width","Harmony","Your voice","Copies per key","Detune","Attack","Release","Follow wobble","","Drift","Formant","Tune my voice","Tune speed","Key","Scale","Level","Tone","Width","Motion","Formant","Extra detune","Fade in","Fade out","Catch length","Notes","Catch again","Pan starts at","Control keys","Transpose","Just triads"}; return l[i]; }
  void set(int i,float x){ if(i==kTranspose&&plug)plug->uiCommand.store(3,std::memory_order_relaxed); if(x==v[i])return; v[i]=x; setParameterValue(i,x); repaint(); }
  void once(int i,float x){ editParameter(i,true); set(i,x); editParameter(i,false); }
  int hit(double x,double y)const{ for(int i=0;i<kCount;i++){const Box b=box(i); if(x>=b.x&&x<b.x+b.w&&y>=b.y&&y<b.y+b.h)return i;} return -1; }
  float sc()const{ return getWidth()/W0; }
  void txt(float x,float y,const char*s,float size,const Color&c,int al,bool bold=false){ fontFaceId(bold?f6:f5); fontSize(size); fillColor(c); textAlign(al); text(x,y,s,nullptr); }
  static Color fade(Color c,float a){ c.alpha*=a; return c; }
public:
  MvUI():UI(DISTRHO_UI_DEFAULT_WIDTH,DISTRHO_UI_DEFAULT_HEIGHT),plug(static_cast<MvPlugin*>(static_cast<Plugin*>(getPluginInstancePointer()))){ for(int i=0;i<kCount;i++)v[i]=defs[i].def;
    loadSharedResources(); f5=createFontFromMemory("b5",kBarlow500,sizeof kBarlow500,false); f6=createFontFromMemory("b6",kBarlow600,sizeof kBarlow600,false); const int fb=findFont(NANOVG_DEJAVU_SANS_TTF); if(fb>=0){ nvgAddFallbackFontId(getContext(),f5,fb); nvgAddFallbackFontId(getContext(),f6,fb); }
    const double s=getScaleFactor(); setGeometryConstraints((uint)(W0*0.75*s),(uint)(H0*0.75*s),true); if(s>1.01)setSize((uint)(W0*s),(uint)(H0*s)); }
protected:
  void parameterChanged(uint32_t i,float x)override{ if(i<kCount&&(int)i!=drag){v[i]=x;repaint();} }
  void programLoaded(uint32_t p)override{ if(p<kNumPrograms){for(int i=0;i<kCount;i++)v[i]=progValue(p,i);repaint();} }
  // Redraw for the audio side only when something visible has moved, and at most 20 times a second. Silence costs nothing.
  void uiIdle()override{ if(!plug)return; const auto now=std::chrono::steady_clock::now(); if(now-lastDraw<std::chrono::milliseconds(50))return; constexpr auto rx=std::memory_order_relaxed; uint64_t h=1469598103934665603ull; auto mix=[&](int q){ h=(h^(uint32_t)q)*1099511628211ull; }; const Snapshot&n=plug->snap;
    for(auto&q:n.v){ const int st=q.state.load(rx); mix(st); if(st){ mix((int)std::lround(q.pitch.load(rx)*8)); mix((int)std::lround(q.pan.load(rx)*150)); mix((int)std::lround(q.level.load(rx)*12)); } } const float sg=n.sung.load(rx); mix(sg>0?(int)std::lround(sg*20):0); mix((int)std::lround(n.tone.load(rx)*100)); mix(n.sustained.load(rx)); mix(n.engaged.load(rx)); mix(n.padState.load(rx)); mix(n.offset.load(rx)); mix(n.choosing.load(rx)); mix(n.saved.load(rx)); mix(n.recording.load(rx)); mix(asked.time_since_epoch().count()&&now-asked<std::chrono::seconds(3)); mix(n.root.load(rx)*8+n.third.load(rx));
    if(h!=seen){ seen=h; lastDraw=now; repaint(); } }
  bool onMouse(const MouseEvent&e)override{ const double x=e.pos.getX()/sc(),y=e.pos.getY()/sc(); if(e.press){ const Box q=emptyBox(); if(split()&&x>=q.x&&x<q.x+q.w&&y>=q.y&&y<q.y+q.h){ const auto t=std::chrono::steady_clock::now(); if(t-asked<std::chrono::seconds(3)){ plug->uiCommand.store(5,std::memory_order_release); asked={}; } else asked=t; repaint(); return true; } const int i=hit(x,y); if(i<0)return false; const int dir=e.button==kMouseButtonRight?-1:1; if(e.button!=kMouseButtonLeft&&dir>0)return false;
      if(i==kPadAgain){ if(!engaged())return true; if(plug)plug->uiCommand.store(4,std::memory_order_release); drag=i; editParameter(i,true); set(i,1); return true; }   // momentary: down while pressed
      if(i==kSustain){ const bool on=engaged(); if(plug)plug->uiCommand.store(on?2:1,std::memory_order_release); once(i,on?0:1); return true; }
      if(isInt(i)&&i!=kCopies&&i!=kPanStart&&i!=kTranspose){ const D&d=defs[i]; const int n=(int)(d.hi-d.lo)+1; once(i,d.lo+(((int)std::lround(v[i]-d.lo)+dir)%n+n)%n); return true; }
      if(i==kCopies){ const int n=3; once(i,1+(((int)std::lround(v[i])-1+dir)%n+n)%n); return true; }
      if(e.time-lastClick<350&&lastHit==i&&dir>0){ once(i,defs[i].def); lastHit=-1; return true; } lastClick=e.time; lastHit=i; if(dir<0)return false; drag=i; lastY=y; dragU=toU(i,v[i]); editParameter(i,true); repaint(); return true; }
    if(drag>=0){ if(drag==kPadAgain)set(drag,0); editParameter(drag,false); drag=-1; repaint(); return true; } return false; }
  bool onMotion(const MotionEvent&e)override{ const double x=e.pos.getX()/sc(),y=e.pos.getY()/sc(); if(drag==kPadAgain)return true; if(drag>=0){ const float k=(e.mod&kModifierShift)?0.0008f:0.005f; dragU=std::clamp(dragU+(float)(lastY-y)*k,0.f,1.f); lastY=y; set(drag,fromU(drag,dragU)); return true; } const int h=hit(x,y); if(h!=hot){hot=h;repaint();} return false; }
  bool onScroll(const ScrollEvent&e)override{ const int i=hit(e.pos.getX()/sc(),e.pos.getY()/sc()); if(i<0||i==kPadAgain||i==kSustain||e.delta.getY()==0)return false; const float s=e.delta.getY()>0?1:-1; if(isInt(i))once(i,std::clamp(v[i]+s,defs[i].lo,defs[i].hi)); else { float u=toU(i,v[i]),st=(e.mod&kModifierShift)?0.004f:0.02f,x=v[i]; for(int t=0;t<8&&x==v[i];t++){u+=s*st;x=fromU(i,u);} once(i,x); } return true; }
  void onNanoDisplay()override{ scale(sc(),sc()); beginPath(); rect(0,0,W0,H0); fillColor(kBg); fill(); stage(); beginPath(); roundedRect(760,18,296,524,6); fillColor(kPanel); fill(); sustain(); for(int i=0;i<kCount;i++)if(isKnob(i))knob(i); else if(i!=kSustain&&i!=kPadAgain&&i!=kFrozen)cell(i); txt(1056,551,"Multivoicer " MV_VERSION,11,kDim,ALIGN_RIGHT|ALIGN_MIDDLE); }
  bool engaged()const{ return plug&&plug->snap.seq.load(std::memory_order_relaxed)?plug->snap.engaged.load(std::memory_order_relaxed)!=0:v[kSustain]>.5f; }
  // ---- the stage: pitch runs up, pan runs sideways, and the cone is the pan limit, width x cap(pitch)
  void stage(){ const float x0=24,y0=18,w=712,h=292,kx=30,cx=x0+kx+(w-kx)/2,hw=(w-kx)/2-44; const int lo=36,hi=84; auto Y=[&](float k){return y0+h-10-(k-lo)/(hi-lo)*(h-20);}; const float wd=v[kWidth]*.01f; const int key=(int)std::lround(v[kKey]),sca=(int)std::lround(v[kScale]);
    beginPath(); roundedRect(x0,y0,w,h,6); fillColor(kPanel); fill();
    const float p0=v[kPanStart],p1=p0+36; auto lim=[&](float k){return 1+wd*hw*std::clamp((k-p0)/36.f,0.f,1.f);}; const float at[4]={(float)lo,std::clamp(p0,(float)lo,(float)hi),std::clamp(p1,(float)lo,(float)hi),(float)hi}; beginPath(); moveTo(cx-lim(lo),Y(lo)); for(float k:at)lineTo(cx-lim(k),Y(k)); for(int q=3;q>=0;q--)lineTo(cx+lim(at[q]),Y(at[q])); closePath(); fillColor(kCone); fill();
    bool down[128]={}; bool held[128]={}; if(plug)for(auto&q:plug->snap.v){ const int s=q.state.load(std::memory_order_relaxed); const int k=(int)std::lround(q.pitch.load(std::memory_order_relaxed)); if(s&&s<3&&k>=0&&k<128&&q.level.load(std::memory_order_relaxed)>.3f){(s==2?held:down)[k]=true;} }
    for(int k=lo;k<hi;k++){ static const bool bl[12]={0,1,0,1,0,0,1,0,1,0,1,0}; const float a=Y(k+.5f),b=Y(k-.5f); beginPath(); rect(x0+4,a+.4f,bl[k%12]?15:22,b-a-.8f); fillColor(down[k]?kLive:held[k]?kHeld:bl[k%12]?kDark:kDim); fill(); if(k%12==0){ char t[4]; std::snprintf(t,4,"C%d",k/12-1); txt(x0+30,Y(k),t,12,kDim,ALIGN_LEFT|ALIGN_MIDDLE); beginPath(); moveTo(x0+48,Y(k)); lineTo(x0+w-8,Y(k)); strokeColor(fade(kLine,.35f)); strokeWidth(1); stroke(); } }
    beginPath(); moveTo(cx,Y(lo)); lineTo(cx,Y(hi)); strokeColor(kLine); strokeWidth(1); stroke();
    txt(cx-hw-18,y0+h-14,"Left",12,kDim,ALIGN_CENTER|ALIGN_MIDDLE); txt(cx+hw+18,y0+h-14,"Right",12,kDim,ALIGN_CENTER|ALIGN_MIDDLE);
    int n=0; if(plug){ for(int pass=0;pass<2;pass++)for(auto&q:plug->snap.v){ const int s=q.state.load(std::memory_order_relaxed); if(!s||(s>=2)!=(pass==0))continue; const float lv=std::clamp(q.level.load(std::memory_order_relaxed),0.f,1.f); if(lv<.02f)continue; n++; const float p=q.pitch.load(std::memory_order_relaxed),pn=q.pan.load(std::memory_order_relaxed); if(p<lo-1||p>hi+1)continue; const float x=cx+pn*hw,y=Y(p); const Color c=s>=2?kHeld:kLive; const float al=std::min(1.f,lv*1.3f);
          beginPath(); moveTo(cx,y); lineTo(x,y); strokeColor(fade(c,.45f*al)); strokeWidth(2); stroke(); beginPath(); if(s>=2)roundedRect(x-6,y-6,12,12,2.5f); else circle(x,y,6.5f); if(s==3){ fillColor(kPanel); fill(); strokeColor(c); strokeWidth(2); stroke(); } else { fillColor(fade(c,al)); fill(); }
          if(lv>.3f){ const bool r=pn>=0; float off=12; if(s>=2)for(int o=0;o<48;o++){ const auto&w=plug->snap.v[o]; if(w.state.load(std::memory_order_relaxed)&&w.level.load(std::memory_order_relaxed)>.3f){ const float dp=std::fabs(w.pitch.load(std::memory_order_relaxed)-p); if(dp<.5f&&(w.pan.load(std::memory_order_relaxed)>=0)==r)off=-1; else if(dp<1.6f&&(w.pan.load(std::memory_order_relaxed)>=0)==r&&off>0)off=46; } } if(off>0)txt(x+(r?off:-off),y,noteName((int)std::lround(p),key,sca).c_str(),14,fade(kText,al),(r?ALIGN_LEFT:ALIGN_RIGHT)|ALIGN_MIDDLE,true); } }
      const float sg=plug->snap.sung.load(std::memory_order_relaxed); if(sg>lo&&sg<hi){ beginPath(); circle(cx,Y(sg),5); strokeColor(kText); strokeWidth(2); stroke(); const int r=(int)std::lround(sg); char b[40]; const int jr=plug->snap.root.load(std::memory_order_relaxed),jt=plug->snap.third.load(std::memory_order_relaxed),ov=((r-jr)%12+12)%12; const float aim=jr<0?0:ov==jt?(jt==4?-13.69f:15.64f):ov==7?1.96f:0; /* over a locked triad, 0 cents is the just note */ std::snprintf(b,40,"You: %s  %+d cents",noteName(r,key,sca).c_str(),(int)std::lround(100*(sg-r)-aim)); txt(x0+w-14,y0+16,b,14,kText,ALIGN_RIGHT|ALIGN_MIDDLE); } }
    beginPath(); circle(x0+62,y0+16,5); fillColor(kLive); fill(); txt(x0+73,y0+16,"Live",13,kDim,ALIGN_LEFT|ALIGN_MIDDLE); beginPath(); roundedRect(x0+109,y0+11,10,10,2); fillColor(kHeld); fill(); txt(x0+125,y0+16,"Pad",13,kDim,ALIGN_LEFT|ALIGN_MIDDLE);
    if(plug&&plug->snap.choosing.load(std::memory_order_relaxed)){ txt(cx,Y(80),"Transpose: press a key. Middle C means none.",15,kText,ALIGN_CENTER|ALIGN_MIDDLE); return; }
    if(plug){ const int jr=plug->snap.root.load(std::memory_order_relaxed); if(jr>=0){ const std::string t=noteName(60+jr,key,sca,false)+(plug->snap.third.load(std::memory_order_relaxed)==4?" major, just":" minor, just"); txt(x0+w-14,y0+36,t.c_str(),14,kText,ALIGN_RIGHT|ALIGN_MIDDLE); } }
    if(!n)txt(cx,Y(80),"Sing and hold keys. Your voices appear here.",15,kDim,ALIGN_CENTER|ALIGN_MIDDLE); }
  void sustain(){ const Box b=box(kSustain); constexpr auto rx=std::memory_order_relaxed; const bool on=engaged(); const int n=plug?plug->snap.sustained.load(rx):0,st=plug?plug->snap.padState.load(rx):0; beginPath(); roundedRect(b.x,b.y,b.w,b.h,8); fillColor(on?kHeld:hot==kSustain?kLine:kCone); fill(); if(!on){ beginPath(); roundedRect(b.x+.75f,b.y+.75f,b.w-1.5f,b.h-1.5f,7.5f); strokeColor(kLine); strokeWidth(1.5f); stroke(); }
    const bool ky=v[kControlKeys]>.5f; const char*go=ky?". B\xE2\x99\xAD""0 lets go":""; char t[64]; if(!on&&plug&&plug->snap.recording.load(rx))std::snprintf(t,64,"Recording. A catch is saved in the song."); else if(!on)std::snprintf(t,48,ky?"Click, or press A0 while singing":"Click while singing"); else if(st==1)std::snprintf(t,48,"Sing a vowel"); else if(n)std::snprintf(t,64,n==1?"Holding %d note%s":"Holding %d notes%s",n,go); else std::snprintf(t,48,v[kPadNotes]>.5f?"Play the keys":"Play a chord");
    txt(b.x+b.w/2,b.y+29,"Sustain",24,on?kDark:kText,ALIGN_CENTER|ALIGN_MIDDLE,true); txt(b.x+b.w/2,b.y+54,t,14,on?kDark:kDim,ALIGN_CENTER|ALIGN_MIDDLE);
    const Box a=box(kPadAgain); const bool dn=drag==kPadAgain; beginPath(); roundedRect(a.x+.5f,a.y+.5f,a.w-1,a.h-1,6); if(dn||(on&&hot==kPadAgain)){ fillColor(dn?kHeld:kCone); fill(); } strokeColor(on?kHeld:kLine); strokeWidth(1); stroke(); txt(a.x+a.w/2,a.y+a.h/2,v[kControlKeys]>.5f?"Catch again (A0)":"Catch again",14,dn?kDark:on?kText:fade(kDim,.6f),ALIGN_CENTER|ALIGN_MIDDLE); 
    if(split()){ const Box q=emptyBox(); const bool sure=asked.time_since_epoch().count()&&std::chrono::steady_clock::now()-asked<std::chrono::seconds(3); char c[32]; std::snprintf(c,32,sure?"Clear, sure?":"Clear %d saved",plug->snap.saved.load(rx)); beginPath(); roundedRect(q.x+.5f,q.y+.5f,q.w-1,q.h-1,6); if(sure){ fillColor(kLive); fill(); } strokeColor(sure?kLive:kLine); strokeWidth(1); stroke(); txt(q.x+q.w/2,q.y+q.h/2,c,13,sure?kDark:kDim,ALIGN_CENTER|ALIGN_MIDDLE); } }
  void knob(int i){ const Box b=box(i); const float cx=b.x+b.w/2,cy=b.y+48,r=36,u=toU(i,v[i]); const float a0=0.75f*M_PI,a1=2.25f*M_PI,a=a0+(a1-a0)*u; const bool lit=drag==i||hot==i,pad=isPad(i); const Color ink=pad?kHeld:kText; const float u0=pad&&i!=kPadMotion?toU(i,defs[i].def):0,an=a0+(a1-a0)*u0;
    beginPath(); arc(cx,cy,r+7,a0,a1,CW); strokeColor(kLine); strokeWidth(4); stroke(); if(std::fabs(u-u0)>.004f){ beginPath(); arc(cx,cy,r+7,std::min(an,a),std::max(an,a),CW); strokeColor(ink); strokeWidth(4); stroke(); } if(u0>0){ beginPath(); circle(cx+std::cos(an)*(r+7),cy+std::sin(an)*(r+7),4); fillColor(ink); fill(); }
    beginPath(); circle(cx,cy,r); fillColor(lit?kLine:kCone); fill(); beginPath(); moveTo(cx+std::cos(a)*r*.45f,cy+std::sin(a)*r*.45f); lineTo(cx+std::cos(a)*(r-5),cy+std::sin(a)*(r-5)); strokeColor(kText); strokeWidth(3.5f); lineCap(ROUND); stroke(); lineCap(BUTT);
    if(i==kSlide){ const bool z=v[kSlide]<10; beginPath(); circle(cx+std::cos(a0)*(r+7),cy+std::sin(a0)*(r+7),4.5f); fillColor(z?kLive:kDim); fill(); }
    if(i==kTone&&plug){ const float t=plug->snap.tone.load(std::memory_order_relaxed); if(std::fabs(t*100-v[kTone])>1){ const float q=a0+(a1-a0)*t; beginPath(); circle(cx+std::cos(q)*(r+7),cy+std::sin(q)*(r+7),4.5f); fillColor(kHeld); fill(); } }
    txt(cx,b.y+98,label(i),18,kText,ALIGN_CENTER|ALIGN_MIDDLE,true); txt(cx,b.y+116,show(i).c_str(),14,kDim,ALIGN_CENTER|ALIGN_MIDDLE); }
  void cell(int i){ const Box b=box(i); const bool lit=hot==i||drag==i; if(lit){ beginPath(); roundedRect(b.x-5,b.y-1,b.w+6,b.h+2,4); fillColor(isPad(i)?kCone:kPanel); fill(); } txt(b.x,b.y+9,label(i),12,kDim,ALIGN_LEFT|ALIGN_MIDDLE); txt(b.x,b.y+26,show(i).c_str(),16,kText,ALIGN_LEFT|ALIGN_MIDDLE,true);
    if(!isInt(i)||i==kPanStart||i==kTranspose){ beginPath(); rect(b.x,b.y+35.5f,b.w-8,2); fillColor(kLine); fill(); beginPath(); rect(b.x,b.y+35.5f,(b.w-8)*std::clamp(toU(i,v[i]),0.f,1.f),2); fillColor(isPad(i)?kHeld:kText); fill(); } }
  DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MvUI)
};
UI*createUI(){ return new MvUI(); }
END_NAMESPACE_DISTRHO
