#pragma once
#include "DistrhoPlugin.hpp"
#include <atomic>
#include <cmath>
#include <algorithm>
START_NAMESPACE_DISTRHO
// The order is part of the saved format: hosts store automation by index. Append only. kFrozen, from an early test build, is retired and hidden; its place is kept.
enum P { kSustain,kSlide,kTone,kWidth,kVoices,kLead,kCopies,kDetune,kAttack,kRelease,kFollow,kFrozen,kDrift,kFormant,kTune,kTuneMs,kKey,kScale,
  kPadLevel,kPadTone,kPadWidth,kPadMotion,kPadFormant,kPadDetune,kPadIn,kPadOut,kPadLen,kPadNotes,kPadAgain,kPanStart,kControlKeys,kTranspose,kJust,kCount };
struct D { const char*name,*sym,*unit; float def,lo,hi; uint32_t hints; };
static constexpr uint32_t A=kParameterIsAutomatable, I=A|kParameterIsInteger, G=A|kParameterIsLogarithmic;
static const D defs[kCount]={
 {"Sustain","sustain","",0,0,1,I|kParameterIsBoolean},{"Slide","slide","ms",250,0,1000,A},{"Tone","tone","%",100,0,100,A},{"Width","width","%",70,0,100,A},
 {"Harmony","voices","dB",0,-60,6,A},{"Your voice","lead","dB",0,-60,6,A},{"Copies per key","copies","",1,1,3,I},{"Detune","detune","cents",0,0,50,A},{"Attack","attack","ms",15,2,1000,G},{"Release","release","ms",120,10,5000,G},{"Follow my wobble","follow","%",45,0,100,A},
 {"(retired)","frozen","",1,0,1,I|kParameterIsHidden},{"Drift","drift","cents",5,0,30,A},{"Formant","formant","st",0,-6,6,A},{"Tune my voice","tune","",0,0,1,I|kParameterIsBoolean},{"Tune speed","tunems","ms",30,1,400,G},{"Key","key","",6,0,11,I},{"Scale","scale","",1,0,2,I},
 // the pad: relative to the sound at the moment of the catch, so the defaults mean "exactly as caught"
 {"Pad level","padlevel","dB",0,-60,12,A},{"Pad tone","padtone","%",0,-100,100,A},{"Pad width","padwidth","%",100,0,200,A},{"Pad motion","padmotion","%",60,0,100,A},{"Pad formant","padformant","st",0,-6,6,A},{"Pad detune","paddetune","cents",0,0,50,A},
 {"Pad fade in","padin","ms",120,5,5000,G},{"Pad fade out","padout","ms",900,20,15000,G},{"Catch length","padlen","ms",200,60,800,A},{"Pad notes","padnotes","",0,0,1,I},{"Catch again","padagain","",0,0,1,I|kParameterIsBoolean},{"Pan starts at","panstart","",45,24,72,I},{"Control keys","ctrlkeys","",1,0,1,I},{"Transpose","transpose","st",0,-24,24,I},{"Just triads","justtriads","",0,0,1,I|kParameterIsBoolean} };
// The three lowest keys of a piano, too low to sing, are commands. Being notes, they are recorded with the performance, to the sample, and so survive an export.
// A0: catch. Bb0: let go. B0 held + a key: transpose by that key's distance from middle C
static constexpr int kKeyCatch=21,kKeyLetGo=22,kKeyTranspose=23;
// The one place the version is set: plugin info and window both read it
#define MV_MAJOR 0
#define MV_MINOR 0
#define MV_PATCH 1
#define MV_STR2(a,b,c) #a "." #b "." #c
#define MV_STR(a,b,c) MV_STR2(a,b,c)
#define MV_VERSION MV_STR(MV_MAJOR,MV_MINOR,MV_PATCH)
static constexpr int kNumPrograms=8;
static const char*const progNames[kNumPrograms]={"Start here","Pitch correction only","Re-attack","Slide","Dark choir","Detuned stack","Vowel pad","Vowel keyboard"};
// A preset is the defaults plus these changes
struct Set{ int8_t prog; uint8_t param; float value; };
static const Set sets[]={ {1,kVoices,-60},{1,kTune,1},{1,kTuneMs,25}, {2,kSlide,0},{2,kAttack,14}, {3,kWidth,80}, {4,kSlide,350},{4,kTone,48},{4,kWidth,90},{4,kCopies,2},{4,kDetune,7},{4,kAttack,40},{4,kRelease,220},{4,kDrift,6},{4,kFormant,-0.6f}, {5,kWidth,100},{5,kCopies,2},{5,kDetune,11},{5,kDrift,7},
 {6,kPadIn,350},{6,kPadOut,2800},{6,kPadMotion,75},{6,kPadWidth,130}, {7,kVoices,-60},{7,kPadNotes,1},{7,kPadIn,25},{7,kPadOut,350} };
static inline float progValue(int prog,int param){ float x=defs[param].def; for(const Set&q:sets)if(q.prog==prog&&q.param==param)x=q.value; return x; }
// What the window draws. Written once per block by the audio thread, read by the window; relaxed atomics, no locks.
struct Snapshot { struct V{ std::atomic<float> pitch{0},pan{0},level{0}; std::atomic<int> state{0}; } v[96]; // 48 live, then 48 of the pad. state: 0 off, 1 live, 2 pad, 3 pad waiting for a vowel
  std::atomic<float> sung{0},tone{1}; std::atomic<int> sustained{0},engaged{0},padState{0},offset{0},choosing{0},root{-1},third{4},saved{0},recording{0}; std::atomic<uint32_t> seq{0}; };
class MvPlugin : public Plugin { public: Snapshot snap; std::atomic<int> uiCommand{0}; /* from the window: 1 catch, 2 let go, 3 the Transpose knob was touched, 4 catch again, 5 empty the pad track */ MvPlugin():Plugin(kCount,kNumPrograms,1){} };
END_NAMESPACE_DISTRHO
