/* Kokeshi Tracker - Copyright (c) 2027 Yuta Komatsu - MIT License, see LICENSE */
/* factory instruments */
#include "fm.h"
static const FmPatch PAD = {.alg=2,.ratio={1,1,2,1},.detune=7,.fb=.5f,.mix=.4f,.lv2=1.7f,.lv34=1.1f,
 .env2={1.2f,2,.6f,2},.env34={2,3,.5f,2},.amp={.7f,1,.85f,2.2f},.flt={1.5f,2,.5f,2},.cutoff=700,.res=.25f,.fltEnv=1.6f,.hp=120,
 .lfo={{.17f,.35f,FM_LFO_MOD},{.11f,.3f,FM_LFO_CUTOFF}},.vol=.26f,.cho=.6f,.dly=.1f,.rev=.5f};
static const FmPatch BASS = {.alg=1,.ratio={1,1,2,1},.detune=3,.fb=.9f,.mix=.15f,.lv2=2.6f,.lv34=1.4f,
 .env2={.001f,.35f,.15f,.1f},.env34={.001f,.18f,0,.1f},.amp={.002f,.6f,.6f,.09f},.flt={.001f,.3f,.1f,.1f},.cutoff=260,.res=.45f,.fltEnv=2.6f,.hp=25,
 .drive=.35f,.vol=.6f,.rev=.03f};
static const FmPatch BELL = {.alg=2,.ratio={1,3.5f,2,7},.detune=4,.mix=.35f,.lv2=2.2f,.lv34=1.2f,
 .env2={.001f,1.1f,0,.6f},.env34={.001f,.35f,0,.3f},.amp={.001f,1.8f,0,1.2f},.flt={.001f,1,.2f,.6f},.cutoff=2500,.res=.1f,.fltEnv=1.5f,.hp=180,
 .lfo={{.3f,.35f,FM_LFO_PAN}},.vol=.3f,.cho=.25f,.dly=.45f,.rev=.45f};
static const FmPatch KICK = {.alg=7,.ratio={1,1.5f,1,1},.lv2=1.2f,.env2={0,.03f,0,.02f},.env34={0,.02f,0,.02f},.amp={.0006f,.42f,0,.1f},.flt={0,.1f,0,.1f},
 .cutoff=5000,.hp=22,.drive=.3f,.pitchEnv=30,.pitchDec=.09f,.vol=.95f};
static const FmPatch SNARE = {.alg=3,.ratio={1,1.47f,2.31f,3.9f},.fb=2.5f,.mix=.2f,.lv2=2.5f,.lv34=3,.env2={0,.1f,0,.05f},.env34={0,.15f,0,.05f},.amp={.0006f,.2f,0,.08f},
 .flt={0,.1f,0,.1f},.cutoff=6500,.fltEnv=1,.hp=170,.noise=.45f,.drive=.2f,.pitchEnv=7,.pitchDec=.04f,.vol=.7f,.rev=.16f};
static const FmPatch HAT = {.alg=3,.ratio={5.43f,7.9f,9.31f,13.7f},.fb=3,.mix=.3f,.lv2=5,.lv34=5,.env2={0,.1f,.5f,.05f},.env34={0,.1f,.6f,.05f},.amp={.0005f,.055f,0,.03f},
 .flt={0,.1f,0,.1f},.cutoff=14000,.hp=6500,.noise=.3f,.vol=.75f,.pan=.25f,.rev=.05f};
static const FmPatch OHAT = {.alg=3,.ratio={5.43f,7.9f,9.31f,13.7f},.fb=3,.mix=.3f,.lv2=5,.lv34=5,.env2={0,.1f,.5f,.05f},.env34={0,.1f,.6f,.05f},.amp={.0005f,.25f,0,.05f},
 .flt={0,.1f,0,.1f},.cutoff=14000,.hp=6500,.noise=.3f,.vol=.7f,.pan=.25f,.rev=.1f};
static const FmPatch EPNO = {.alg=2,.ratio={1,1,1,14},.detune=5,.mix=.25f,.lv2=1.3f,.lv34=.7f,.env2={.001f,1.5f,.15f,.3f},.env34={.001f,.25f,0,.2f},.amp={.002f,2.5f,.2f,.35f},
 .flt={.001f,1,.3f,.3f},.cutoff=1800,.res=.1f,.fltEnv=1.5f,.hp=60,.drive=.1f,.vol=.42f,.cho=.45f,.rev=.25f,.lfo={{4.5f,.25f,FM_LFO_PAN}}};
static const FmPatch EPCH = {.alg=2,.ratio={1,1,1,14},.detune=5,.mix=.25f,.lv2=1.1f,.lv34=.6f,.env2={.001f,1.8f,.15f,.4f},.env34={.001f,.25f,0,.2f},.amp={.003f,3,.25f,.5f},
 .flt={.001f,1,.3f,.4f},.cutoff=1500,.res=.1f,.fltEnv=1.4f,.hp=90,.drive=.08f,.vol=.5f,.cho=.5f,.rev=.3f,.lfo={{.4f,.25f,FM_LFO_PAN}},.chord=19};
static const FmPatch PLCK = {.alg=0,.ratio={1,2,1,3},.detune=4,.fb=.4f,.mix=.1f,.lv2=2.4f,.lv34=1.5f,.env2={.001f,.25f,0,.1f},.env34={.001f,.12f,0,.1f},.amp={.001f,.5f,0,.25f},
 .flt={.001f,.3f,0,.2f},.cutoff=900,.res=.35f,.fltEnv=3,.hp=80,.vol=.45f,.dly=.35f,.rev=.25f};
static const FmPatch LEAD = {.alg=1,.ratio={1,2,1,1},.detune=9,.fb=1.1f,.mix=.3f,.lv2=1.8f,.lv34=1.6f,.env2={.02f,.5f,.6f,.2f},.env34={.01f,.5f,.5f,.2f},.amp={.01f,.4f,.8f,.2f},
 .flt={.02f,.5f,.5f,.2f},.cutoff=1200,.res=.3f,.fltEnv=1.8f,.hp=100,.drive=.2f,.vol=.36f,.cho=.4f,.dly=.3f,.rev=.2f,.lfo={{5.2f,.12f,FM_LFO_PITCH}}};
static const FmPatch TOM = {.alg=7,.ratio={1,1.5f,1,1},.lv2=.8f,.env2={0,.08f,0,.05f},.amp={.0006f,.35f,0,.1f},.flt={0,.1f,0,.1f},.cutoff=3500,.hp=40,.drive=.15f,.pitchEnv=9,.pitchDec=.14f,.vol=.7f,.rev=.15f};
static const FmPatch RIM = {.alg=3,.ratio={1,2.7f,4.1f,1.6f},.lv2=3,.lv34=2,.env2={0,.02f,0,.02f},.env34={0,.02f,0,.02f},.amp={.0005f,.045f,0,.02f},.flt={0,.1f,0,.1f},.cutoff=8000,.hp=500,.vol=.6f,.rev=.2f};
