/* Kokeshi Tracker - Copyright (c) 2027 Yuta Komatsu - MIT License, see LICENSE */
/* fm.h - 8 track / 4-op FM engine. Plain C99, no dependencies but libm. */
#ifndef FM_H
#define FM_H
extern float fm_sr;                 /* output rate, set before fm_init */
#define FM_SR fm_sr
#define FM_TRACKS 8
#define FM_VOICES 16                  /* one per track, the others are shared by the chords */
typedef struct { float a, d, s, r; } FmAdsr;              /* sec, sec, 0..1, sec */
typedef struct { float rate, depth; int dst; } FmLfo;     /* Hz, amount, FM_LFO_* */
enum { FM_LFO_OFF, FM_LFO_PITCH, FM_LFO_MOD, FM_LFO_CUTOFF, FM_LFO_PAN };
typedef struct {
  int   alg;              /* 0..7 */
  float ratio[4];         /* operators 1..4 */
  float detune;           /* cents, spread over operators */
  float fb;               /* operator 4 self feedback, radians */
  float mix;              /* 0 = output 1, 1 = output 2 */
  float lv2, lv34;         /* modulation index (radians) of op 2, and of ops 3+4 */
  FmAdsr env2, env34, amp, flt;
  float cutoff, res, fltEnv, hp;  /* Hz, 0..1, octaves, Hz */
  float drive, noise;     /* 0..1 */
  float pitchEnv, pitchDec; /* semitones, sec */
  FmLfo lfo[2];
  float vol, pan;         /* 0..1, -1..1 */
  float cho, dly, rev;    /* sends 0..1 */
  int   chord;            /* index into fm_chords, 0 = single note */
} FmPatch;
typedef struct { float v; int st; } FmEnvState;
typedef struct {
  FmPatch p; float note, vel, gain, ph[4], out3[2], inc[4];
  FmEnvState eA, eB, eAmp, eF; float pe, lp[2];
  float s1, s2, t1, t2, h1, g, k, gl, gr, modk, hpA; unsigned rng; int tick;
} FmVoice;
typedef struct {
  FmVoice v[FM_VOICES]; int extra;  /* how many shared voices new chords may use */
  int own[FM_VOICES], off[FM_VOICES];   /* track and interval of each voice */
  int clean;                                   /* 1 = no output saturation (stems) */
  float delayTime, delayFb, revDecay, master;  /* sec, 0..1, sec, gain */
  float cb[2][4096]; int cw; float cp;
  float db[2][96000]; int dw; float df[2];
  float rb[8][8192]; int rw; float rf[8], rp;
} FmEngine;
void fm_init(FmEngine *e);
#define FM_CHORDS 25
extern const struct FmChord { const char *name; int n, iv[3]; } fm_chords[FM_CHORDS];
void fm_voice_on(FmEngine *e, int voice, const FmPatch *p, float midi, float vel);
void fm_note_on(FmEngine *e, int trk, const FmPatch *p, float midi, float vel);   /* plays the chord of the patch */
void fm_note_off(FmEngine *e, int trk);
void fm_render(FmEngine *e, float *stereo, int frames);
#endif
