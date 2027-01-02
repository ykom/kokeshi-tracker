/* Kokeshi Tracker - Copyright (c) 2027 Yuta Komatsu - MIT License, see LICENSE */
/* song / chain / phrase tracker with an 8 track FM engine */
#define _GNU_SOURCE
#include "plat.h"
#include "presets.h"
#include "font.h"
#include "smallfont.h"
#include "tinyfont.h"
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <sys/param.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#define VERSION "0.3.0-beta"
#define NT FM_TRACKS
#define E_ 0xFF
#define OFF 0xFE
#define CLAMP(x,a,b) ((x)<(a)?(a):(x)>(b)?(b):(x))
/* ---------- parameters: one byte each, every one usable as a per-step FX ---------- */
enum { LIN, EXP, TIM, RAT, ENU, BIP };
typedef struct { const char *nm, *full; short off; char ty; float lo, hi; const char *unit; } Param;
#define F(x) offsetof(FmPatch, x)
static const Param PR[] = {
 {"ALG","ALGORITHM",F(alg),ENU,0,7,""},{"RT1","RATIO 1",F(ratio[0]),RAT,0,0,""},{"RT2","RATIO 2",F(ratio[1]),RAT,0,0,""},{"RT3","RATIO 3",F(ratio[2]),RAT,0,0,""},{"RT4","RATIO 4",F(ratio[3]),RAT,0,0,""},
 {"DET","DETUNE",F(detune),LIN,0,64,"cent"},{"FBK","FEEDBACK",F(fb),LIN,0,4,""},{"MIX","OUTPUT MIX",F(mix),LIN,0,1,""},
 {"2AM","OP2 AMOUNT",F(lv2),LIN,0,12,""},{"2AT","OP2 ATTACK",F(env2.a),TIM,0,0,"s"},{"2DC","OP2 DECAY",F(env2.d),TIM,0,0,"s"},{"2SU","OP2 SUSTAIN",F(env2.s),LIN,0,1,""},
 {"3AM","OP3+4 AMOUNT",F(lv34),LIN,0,12,""},{"3AT","OP3+4 ATTACK",F(env34.a),TIM,0,0,"s"},
 {"3DC","OP3+4 DECAY",F(env34.d),TIM,0,0,"s"},{"3SU","OP3+4 SUSTAIN",F(env34.s),LIN,0,1,""},
 {"ATK","AMP ATTACK",F(amp.a),TIM,0,0,"s"},{"DEC","AMP DECAY",F(amp.d),TIM,0,0,"s"},{"SUS","AMP SUSTAIN",F(amp.s),LIN,0,1,""},{"REL","AMP RELEASE",F(amp.r),TIM,0,0,"s"},
 {"CUT","FILTER CUTOFF",F(cutoff),EXP,20,20000,"Hz"},{"RES","RESONANCE",F(res),LIN,0,1,""},{"FEN","FILTER ENV",F(fltEnv),BIP,16,0,"oct"},{"FAT","FILTER ATTACK",F(flt.a),TIM,0,0,"s"},{"FDC","FILTER DECAY",F(flt.d),TIM,0,0,"s"},{"FSU","FILTER SUSTAIN",F(flt.s),LIN,0,1,""},
 {"HPF","LOW CUT",F(hp),EXP,10,10000,"Hz"},{"DRV","OVERDRIVE",F(drive),LIN,0,1,""},
 {"NOI","NOISE",F(noise),LIN,0,1,""},{"PEN","PITCH ENV",F(pitchEnv),BIP,3,0,"semi"},{"PDC","PITCH DECAY",F(pitchDec),TIM,0,0,"s"},
 {"L1S","LFO1 SPEED",F(lfo[0].rate),EXP,.02f,20,"Hz"},{"L1D","LFO1 DEPTH",F(lfo[0].depth),LIN,0,4,""},{"L1T","LFO1 TARGET",F(lfo[0].dst),ENU,0,4,""},
 {"L2S","LFO2 SPEED",F(lfo[1].rate),EXP,.02f,20,"Hz"},{"L2D","LFO2 DEPTH",F(lfo[1].depth),LIN,0,4,""},{"L2T","LFO2 TARGET",F(lfo[1].dst),ENU,0,4,""},
 {"VOL","VOLUME",F(vol),LIN,0,1,""},{"PAN","PAN",F(pan),BIP,127,0,""},{"CHO","CHORUS SEND",F(cho),LIN,0,1,""},{"DLY","DELAY SEND",F(dly),LIN,0,1,""},{"REV","REVERB SEND",F(rev),LIN,0,1,""},{"CHD","CHORD",F(chord),ENU,0,FM_CHORDS - 1,""}};
#define NP ((int)(sizeof PR / sizeof *PR))
/* fx codes are stored in songs, so they never change: 1..42 = parameter 0..41, 43..46 = these, later parameters follow */
enum { XARP = 43, XRET, XKIL, XDEL, XMORE, NFX = XMORE + sizeof PR / sizeof *PR - 42 };
static int fxpar(int c) { return c >= 1 && c < XARP ? c - 1 : c >= XMORE && c < NFX ? c - XMORE + 42 : -1; }
static const char *XN[] = {"ARP","RET","KIL","DEL"}, *XF[] = {"ARPEGGIO +x +y","RETRIGGER every n ticks","NOTE OFF after n ticks","DELAY NOTE n ticks"};
static const char *ALGS[] = {"4>3>2>1","4>3>1  2>1","2>1  4>3","2+3+4>1","4>3>1  2","4>1+2+3","4>3>1+2","2>1  3  4"};
static const char *LDST[] = {"OFF","PITCH","FM AMOUNT","CUTOFF","PAN"};
static float b2f0(int i, int b) {
  const Param *p = &PR[i];
  switch (p->ty) { case LIN: return p->lo + (p->hi - p->lo) * b / 255.f; case EXP: return b ? p->lo * powf(p->hi / p->lo, (b - 1) / 254.f) : 0;
    case TIM: return b ? .0005f * powf(24000.f, (b - 1) / 254.f) : 0; case RAT: return (b ? b : 1) / 16.f; case BIP: return (b - 128) / p->lo; }
  return b;
}
static float btab[NP][256];
static void tabinit(void) { for (int i = 0; i < NP; i++) for (int b = 0; b < 256; b++) btab[i][b] = b2f0(i, b); }
#define b2f(i, b) btab[i][(b) & 255]
static int f2b(int i, float f) { int best = 0; float d = 1e9f; for (int b = 0; b < 256; b++) { float e = fabsf(b2f(i, b) - f); if (e < d) { d = e; best = b; } } return best; }
static void pset(FmPatch *p, int i, int b) {
  char *a = (char *)p + PR[i].off;
  if (PR[i].ty == ENU) *(int *)a = CLAMP(b, 0, (int)PR[i].hi); else *(float *)a = b2f(i, b);
  if (i == 19 || PR[i].off == F(amp.r)) p->env2.r = p->env34.r = p->flt.r = p->amp.r;
}
/* INST pages. Each parameter has a short name and a Japanese explanation */
#define NPG 6
static const char *PGN[NPG] = {"FM", "MOD", "AMP", "FILTER", "LFO", "OUT"};
static const signed char PG[NPG][8] = {{0,1,2,3,4,5,6,7}, {8,9,10,11,12,13,14,15}, {16,17,18,19,42,-1,-1,-1}, {20,21,22,23,24,25,26,-1}, {29,30,31,32,33,34,35,36}, {37,38,27,28,39,40,41,-1}};
static int pgn(int g) { int n = 0; while (n < 8 && PG[g][n] >= 0) n++; return n; }
static const char *LN[NP] = {"ALGORITHM","RATIO 1","RATIO 2","RATIO 3","RATIO 4","DETUNE","FEEDBACK","OUT MIX","2 AMOUNT","2 ATTACK","2 DECAY","2 SUSTAIN","3+4 AMOUNT","3+4 ATTACK","3+4 DECAY","3+4 SUST",
 "ATTACK","DECAY","SUSTAIN","RELEASE","CUTOFF","RESONANCE","ENV DEPTH","ENV ATK","ENV DECAY","ENV SUS","LOW CUT","DRIVE","NOISE","PITCH ENV","PITCH DEC","LFO1 SPEED","LFO1 DEPTH","LFO1 DEST","LFO2 SPEED","LFO2 DEPTH","LFO2 DEST",
 "VOLUME","PAN","CHORUS","DELAY","REVERB","CHORD"};
static const char *JH[NP][2] = {
 {"How the 4 waves are wired together","Upper boxes shake the boxes below; the bottom is what you hear"},
 {"Base pitch, normally 1.00","0.50 = one octave down, 2.00 = one octave up"},
 {"Pitch ratio of operator 2","Whole numbers sound clean, 3.50 sounds like a bell"},
 {"Pitch ratio of operator 3: a second set of overtones","Higher values add brighter partials"},
 {"Pitch ratio of operator 4","High values add sparkle: try 14.00 for an e-piano attack"},
 {"Detunes the 4 waves against each other","More = thicker, slowly beating sound"},
 {"How much operator 4 shakes itself","More = closer to a saw wave, then noise"},
 {"Blend of the outputs: 00 = orange, FF = blue","Mixes a second tone on top of the first"},
 {"How hard op 2 shakes: the main brightness knob","More = more overtones"},
 {"Time until full brightness","Long = the sound slowly opens up"},
 {"Time for the brightness to settle","Short = plucked, long = singing"},
 {"Brightness left while the note is held","00 = ends as a soft round tone"},
 {"How hard operators 3 and 4 shake","Adds a second colour next to operator 2"},
 {"Time until 3+4 are at full strength","00 = the colour is right on the attack"},
 {"Time until 3+4 fade","Short = only a click at the start of the note"},
 {"Amount of 3+4 left while the note is held",""},
 {"Time until full volume","Short = punchy, long = fades in"},
 {"Time to fall to the sustain level","With sustain at 00 this is the length of the note"},
 {"Volume while the note is held","00 = drums and plucks, FF = organ"},
 {"Time to fade out after OFF","Long = the note rings on"},
 {"Removes everything above this frequency","Lower = darker. Start here"},
 {"Boosts the sound around the cutoff","More = whistling, squelchy"},
 {"How far the filter moves over time, 80 = none","Above 80 it opens, then closes again"},
 {"Time for the filter to open",""},
 {"Time for the filter to close","Short = snappy bass"},
 {"Filter opening while the note is held",""},
 {"Removes everything below this frequency","Raise it on everything but bass for a cleaner mix"},
 {"Distortion","More = fatter and louder"},
 {"Amount of noise","For snares and hats"},
 {"Pitch bend at the start of the note, 80 = none","Raise it for the thump of a kick"},
 {"Time until the pitch settles","Short = kick, long = laser"},
 {"Speed of LFO 1",""},{"Depth of LFO 1","00 = off"},{"What LFO 1 moves","Pitch, FM amount, cutoff or pan"},
 {"Speed of LFO 2",""},{"Depth of LFO 2","00 = off"},{"What LFO 2 moves","Pitch, FM amount, cutoff or pan"},
 {"Volume of this instrument",""},{"Left / right position, 80 = centre",""},{"Amount sent to the chorus","Widens pads and e-pianos"},{"Amount sent to the delay","Set the time on the PROJECT screen"},{"Amount sent to the reverb","Set the length on the PROJECT screen"},{"Plays a chord from one note","Also as FX CHD on a step. Up to 8 extra notes at once"}};
static const char *HELP[] = {"SAME ON EVERY SCREEN","R1 + B       Copy      (press again: whole phrase, chain...)","R1 + X       Clear     (press again: whole phrase, chain...)","             Keep holding and use the PAD to grow the area","R1 + A       Paste","R1 + Y       Undo","",
 "R1 + L/R     Change screen        R1 + U/D   Volume","A            Insert               A + PAD    Change value","A + B        Delete one value     X          Open / note OFF","B + L/R      Next track / inst.   SELECT     Rename inst.","B + X        Duplicate phrase or chain to a new number","START        Play / stop          R1 + START Play the song","Y            Mute track           MENU       Save/songs/wav","L2           Performance screen   (L/R: view, U/D: track)"};
/* ---------- song ---------- */
typedef struct { uint8_t note, vel, inst, fx[2], fv[2]; } Step;
enum { G_BPM, G_SWING, G_MASTER, G_DTIME, G_DFB, G_REV, G_KDELAY, G_KRATE, G_BUF, G_VIEW, NG };
typedef struct { char magic[8]; int g[16]; uint8_t song[64][NT], chain[128][16][2]; Step ph[255][16]; uint8_t inst[32][64]; char iname[32][8]; } Song;
static Song S;
static const struct { const char *nm, *unit; int lo, hi, big; } GP[NG] = {{"TEMPO","bpm",40,240,10},{"SWING","%",0,45,5},{"MASTER VOLUME","%",0,100,10},{"DELAY TIME","steps",1,8,1},{"DELAY FEEDBACK","%",0,90,10},
 {"REVERB DECAY","x0.1s",3,150,10},{"KEY REPEAT DELAY","ms",80,600,50},{"KEY REPEAT RATE","ms",15,200,10},{"AUDIO BUFFER","x64 (restart)",1,32,4},{"PERFORM VIEW","L2 to open",0,3,1}};
static void put(int p, int r, int n, int v, int i, int c, int cv) { S.ph[p][r] = (Step){n, v, i, {c, 0}, {cv, 0}}; }
static int fxc(const char *n) { for (int i = 0; i < NP; i++) if (!strcmp(PR[i].nm, n)) return i < 42 ? i + 1 : XMORE + i - 42; return 0; }
static const int DEFG[NG] = {120, 14, 80, 3, 45, 35, 220, 45, 8, 0}; static uint8_t initp[64];
static void song_new(int demo) {
  memset(&S, 0, sizeof S); memcpy(S.magic, "KOKESHI", 8); memset(S.song, E_, sizeof S.song);
  for (int c = 0; c < 128; c++) for (int r = 0; r < 16; r++) S.chain[c][r][0] = E_;
  for (int p = 0; p < 255; p++) for (int r = 0; r < 16; r++) S.ph[p][r].note = S.ph[p][r].vel = S.ph[p][r].inst = E_;
  memcpy(S.g, DEFG, sizeof DEFG);
  const FmPatch *pp[] = {&PAD,&BASS,&BELL,&KICK,&SNARE,&HAT,&OHAT,&EPNO,&PLCK,&LEAD,&TOM,&RIM,&EPCH}; static const char *nn[] = {"PAD","BASS","BELL","KICK","SNARE","HAT","OPENHAT","EPIANO","PLUCK","LEAD","TOM","RIM","EPCHORD"};
  for (int k = 0; k < 32; k++) { const FmPatch *q = pp[k < 13 ? k : 7]; snprintf(S.iname[k], 8, "%s", k < 13 ? nn[k] : "INIT");
    for (int i = 0; i < NP; i++) S.inst[k][i] = f2b(i, PR[i].ty == ENU ? (float)*(const int *)((const char *)q + PR[i].off) : *(const float *)((const char *)q + PR[i].off)); }
  if (!demo) return;
  S.g[G_BPM] = 86;
  static const int CH[4][4] = {{50,57,60,65},{46,53,57,62},{53,60,64,67},{48,55,59,64}}, BA[4] = {38,34,41,36}, ML[8] = {77,-1,76,72,-1,69,-1,72};
  static const int PN[4] = {52, 102, 153, 204}; int CUT = fxc("CUT"), AMT = fxc("2AM"), PANX = fxc("PAN"), RTA = fxc("RT2");
  for (int t = 0; t < 4; t++) for (int b = 0; b < 4; b++) { int p = t * 4 + b; put(p, 0, CH[b][t], 204, 0, PANX, PN[t]); S.ph[p][15].note = OFF; S.chain[t][b][0] = p; }
  for (int b = 0; b < 4; b++) {
    const char *pt = "x..x..x...x.o.x."; int p = 0x10 + b, base = f2b(20, 260); S.chain[4][b][0] = p;
    for (int s = 0; s < 16; s++) { if (pt[s] != '.') { put(p, s, BA[b] + (pt[s] == 'o' ? 12 : 0), 230, 1, CUT, base + (b * 16 + s) % 32 * 22 / 32); if (s == 10) { S.ph[p][s].fx[1] = AMT; S.ph[p][s].fv[1] = 96; } } else if (s % 3 == 2) S.ph[p][s].note = OFF; }
    p = 0x18 + b; S.chain[5][b][0] = p;
    for (int s = 0; s < 16; s += 2) { int n = ML[(s / 2 + b * 3) % 8]; if (n > 0) { put(p, s, n, 153 + 25 * (s % 3), 2, 0, 0); if ((s + b) % 5 == 0) { S.ph[p][s].fx[0] = RTA; S.ph[p][s].fv[0] = 80; } } }
  }
  const char *k = "x.....x..x......", *sn = "....x..o....x...", *h = "x.xox.x.x.xox.xx";
  for (int s = 0; s < 16; s++) { if (sn[s] != '.') put(0x20, s, 55, sn[s] == 'o' ? 64 : 230, 4, 0, 0); else if (k[s] != '.') put(0x20, s, 31, 242, 3, 0, 0);
    if (h[s] != '.') put(0x21, s, 72, h[s] == 'o' ? 115 : 204, s == 14 ? 6 : 5, 0, 0); }
  for (int b = 0; b < 4; b++) { S.chain[6][b][0] = 0x20; S.chain[7][b][0] = 0x21; }
  for (int r = 0; r < 4; r++) for (int t = 0; t < 8; t++) if (t < 4 || (t == 5 && r > 0) || r > 1) S.song[r][t] = t;
}
#define MAGIC "KOKESHI"
static int song_write(const char *path) { memcpy(S.magic, MAGIC, 8); FILE *f = fopen("songs/save.tmp", "wb"); if (!f) return -1; int ok = fwrite(&S, sizeof S, 1, f) == 1; ok &= !fflush(f) && !fsync(fileno(f)); ok &= !fclose(f); if (!ok || rename("songs/save.tmp", path)) return -1; sync(); return 0; }
static int song_read(const char *path) { /* S is only replaced by a complete, checked song */
  static Song t; FILE *f = fopen(path, "rb"); if (!f) return -1; int ok = fread(&t, sizeof t, 1, f) == 1 && (!memcmp(t.magic, MAGIC, 8) || !memcmp(t.magic, "FMTRK01", 8)); fclose(f); if (!ok) return -1;
  memcpy(t.magic, MAGIC, 8); t.g[15] = CLAMP(t.g[15], 0, 100); for (int i = 0; i < 32; i++) t.iname[i][7] = 0;
  for (int i = 0; i < NG; i++) t.g[i] = CLAMP(t.g[i], GP[i].lo, GP[i].hi); for (int r = 0; r < 64; r++) for (int i = 0; i < NT; i++) if (t.song[r][i] > 127) t.song[r][i] = E_;
  for (int q = 0; q < 255; q++) for (int r = 0; r < 16; r++) { Step *s = &t.ph[q][r]; if (s->note > 119 && s->note < OFF) s->note = E_; if (s->inst > 31) s->inst = E_; for (int k = 0; k < 2; k++) if (s->fx[k] >= NFX) s->fx[k] = 0; }
  S = t; return 0;
}
/* ---------- sequencer, runs in the audio thread ---------- */
enum { M_STOP, M_PHRASE, M_CHAIN, M_SONG };
typedef struct { int on, srow, chain, crow, ph, row, inst, arp, arpv, ret, kil, del, age; float note, vel; FmPatch p; } Trk;
static FmEngine E; static Trk T[NT]; static volatile int mode, muted[NT]; static int tick; static float left;
typedef struct { int op, a, b, c, d; } Cmd; static Cmd ring[64]; static volatile unsigned rh, rt;
enum { C_PLAY, C_STOP, C_NOTE, C_OFF };
static void cmd(int op, int a, int b, int c, int d) { if (rh - rt >= 64) return; ring[rh & 63] = (Cmd){op, a, b, c, d}; __sync_synchronize(); rh++; }
static float scope[640]; static volatile int scw;
static void mkpatch(FmPatch *p, int i) { memset(p, 0, sizeof *p); for (int k = 0; k < NP; k++) pset(p, k, S.inst[i & 31][k]); }
static int clen(int c) { int n = 0; if (c < 128) while (n < 16 && S.chain[c][n][0] != E_) n++; return n; }
static int rowlen(int r) { int m = 0; for (int i = 0; i < NT; i++) { int n = clen(S.song[r][i]); m = MAX(m, n); } return m; }
static void locate(Trk *t) { if (mode != M_PHRASE) t->ph = S.chain[t->chain][t->crow][0]; if (t->ph == E_) t->on = 0; }
static void advance(Trk *t) { if (++t->row < 16) return; t->row = 0; if (mode == M_PHRASE) return; if (++t->crow > 15 || S.chain[t->chain][t->crow][0] == E_) t->crow = 0; locate(t); }
/* song mode: all tracks change row together. A row lasts as long as its longest chain, shorter chains repeat, empty cells rest */
static int gs, gp, gr, once, ended, steps; /* once: stop at the end instead of looping (export) */
static void songstep(void) {
  if (ended) return; steps++;
  if (++gs > 15) { gs = 0; if (++gp >= rowlen(gr)) { gp = 0; if (gr + 1 < 64 && rowlen(gr + 1)) gr++; else if (once) { ended = 1; for (int i = 0; i < NT; i++) { if (T[i].on) fm_note_off(&E, i); T[i].on = 0; } return; } else while (gr > 0 && rowlen(gr - 1)) gr--; } }
  for (int i = 0; i < NT; i++) { Trk *t = &T[i]; int c = S.song[gr][i], n = clen(c), was = t->on; t->srow = gr; t->row = gs; t->on = n > 0; if (n) { t->chain = c; t->crow = gp % n; t->ph = S.chain[c][t->crow][0]; } else if (was) fm_note_off(&E, i); }
}
/* what each voice did, for the performance screen */
typedef struct { float tick, pk, lev[FM_VOICES], note[FM_VOICES]; uint8_t trk[FM_VOICES], hit, mode, row, phr; } VH; /* row, phr: song position at this very moment */
static VH vh[1024]; static volatile uint32_t vhw; static int hits;
static void trig(int tn) { Trk *t = &T[tn]; if (muted[tn]) return; hits |= 1 << tn; fm_note_on(&E, tn, &t->p, t->note, t->vel); }
static void step(int tn) {
  Trk *t = &T[tn]; Step s = S.ph[t->ph][t->row]; int hit = s.note < 120, del = 0; t->arp = t->ret = t->kil = 0; t->age = 0;
  if (s.inst != E_) t->inst = s.inst; if (hit) { mkpatch(&t->p, t->inst); int tr = mode == M_PHRASE ? 0 : (int8_t)S.chain[t->chain][t->crow][1]; t->note = CLAMP(s.note + tr, 0, 127); t->vel = (s.vel == E_ ? 204 : s.vel) / 255.f; }
  for (int k = 0; k < 2; k++) { int c = s.fx[k], v = s.fv[k]; if (!c) continue;
    int k1 = fxpar(c); if (k1 >= 0) { pset(&t->p, k1, v); if (!hit) for (int q = 0; q < FM_VOICES; q++) if (E.own[q] == tn) { pset(&E.v[q].p, k1, v); E.v[q].tick = 0; } }
    else if (c == XARP) { t->arp = 1; t->arpv = v; } else if (c == XRET) t->ret = v ? v : 1; else if (c == XKIL) t->kil = v ? v : 1; else if (c == XDEL) del = v; }
  t->del = 0; if (s.note == OFF) fm_note_off(&E, tn); else if (hit) { if (del) t->del = del; else trig(tn); }
}
static void dotick(void) {
  if (mode == M_SONG && tick % 6 == 0) songstep();
  for (int i = 0; i < NT; i++) { Trk *t = &T[i]; if (!t->on) continue;
    if (tick % 6 == 0) { if (mode != M_SONG) { if (t->row < 0) t->row = 0; else advance(t); } if (!t->on) { fm_note_off(&E, i); continue; } step(i); continue; }
    t->age++; if (t->del && t->age == t->del) { trig(i); t->del = 0; } if (t->ret && t->age % t->ret == 0) trig(i); if (t->kil && t->age == t->kil) fm_note_off(&E, i);
    if (t->arp) { int a[3] = {0, t->arpv >> 4, t->arpv & 15}; for (int q = 0; q < FM_VOICES; q++) if (E.own[q] == i) { E.v[q].note = t->note + a[t->age / 2 % 3] + (q < NT ? 0 : E.off[q]); E.v[q].tick = 0; } } }
}
static void docmd(Cmd *c) {
  if (c->op == C_NOTE) { FmPatch p; mkpatch(&p, c->d); fm_note_on(&E, c->a, &p, c->b, c->c / 255.f); }
  else if (c->op == C_OFF) fm_note_off(&E, c->a);
  else if (c->op == C_STOP) { mode = M_STOP; for (int i = 0; i < NT; i++) { T[i].on = 0; fm_note_off(&E, i); } }
  else { mode = c->a; tick = 0; left = 0; ended = steps = 0; gs = -1; gp = 0; gr = CLAMP(c->c, 0, 63); for (int i = 0; i < NT; i++) { Trk *t = &T[i]; fm_note_off(&E, i); int in = t->inst; memset(t, 0, sizeof *t); t->inst = in; t->row = -1; t->on = mode != M_SONG && i == c->b;
    if (!t->on) continue; t->chain = c->c; t->crow = mode == M_CHAIN ? c->d : 0; t->ph = c->c; locate(t); } }
}
static volatile int xreq, xack; /* export: the editor borrows the engine, the audio thread plays silence */
static void mixdown(float *f, int n) { /* sequencer + engine */
  E.master = S.g[G_MASTER] * .0106f; E.delayFb = S.g[G_DFB] * .01f; E.revDecay = S.g[G_REV] * .1f; E.delayTime = S.g[G_DTIME] * 15.f / S.g[G_BPM]; if (E.delayTime > 1.9f) E.delayTime = 1.9f;
  for (int at = 0; at < n;) { int m = MIN(n - at, 256);
    if (mode) { if (left < 1) { dotick(); float sw = S.g[G_SWING] * .01f; left += fm_sr * 2.5f / S.g[G_BPM] * (tick / 6 & 1 ? 1 - sw : 1 + sw); tick++; } if (m > left) m = (int)left; left -= m; }
    fm_render(&E, f + 2 * at, m); at += m;
    if (xreq) continue; VH *h = &vh[vhw & 1023]; float sw = S.g[G_SWING] * .01f, len = fm_sr * 2.5f / S.g[G_BPM] * ((tick - 1) / 6 & 1 ? 1 - sw : 1 + sw); h->mode = mode; h->tick = mode ? tick - CLAMP(left / len, 0.f, 1.f) : h[(vhw & 1023) ? -1 : 1023].tick + m * S.g[G_BPM] / (fm_sr * 2.5f); h->row = gr; h->phr = gp; h->hit = hits; hits = 0; h->pk = 0;
    for (int i = (at - m) * 2; i < at * 2; i += 4) { float a = fabsf(f[i]); if (a > h->pk) h->pk = a; }
    for (int i = 0; i < FM_VOICES; i++) { const FmVoice *v = &E.v[i]; h->lev[i] = v->eAmp.v * v->p.vol * v->vel * v->gain; h->note[i] = v->note; h->trk[i] = E.own[i] < 0 ? 255 : E.own[i]; } __sync_synchronize(); vhw++; }
}
static void audio(int16_t *o, int n) {
  static float f[2 * 4096]; static float vg = 1; if (xreq) { xack = 1; memset(o, 0, n * 4); return; }
  while (rt != rh) { __sync_synchronize(); docmd(&ring[rt & 63]); rt++; }
  E.extra = plat_cpu > 88 ? 2 : plat_cpu > 78 ? 5 : FM_VOICES - FM_TRACKS; /* thin out chords before the sound breaks up */
  mixdown(f, n); float vt = (100 - S.g[15]) * .01f; vt *= vt;
  for (int i = 0; i < n; i++) { vg += .002f * (vt - vg); o[2*i] = (int16_t)(f[2*i] * vg * 32000); o[2*i+1] = (int16_t)(f[2*i+1] * vg * 32000); if (!(i & 1)) { scope[scw % 640] = (f[2*i] + f[2*i+1]) * .5f; scw = (scw + 1) % 640; } }
}
/* ---------- drawing ---------- */
enum { BG = 0x10131A, BAND = 0x181D27, TXT = 0xD8DEE9, DIM = 0x4C566A, MIDC = 0x8FA0B8, CURC = 0xFFB454, PLAYC = 0x7FDBA5, NOTEC = 0xFFFFFF, FXC = 0x7CC4FF, VALC = 0xB8D7F0, SELC = 0x3A4A6B, HOT = 0xFF6B6B };
static void box(int x, int y, int w, int h, uint32_t c) { for (int j = MAX(y, 0); j < y + h && j < SCR_H; j++) for (int i = MAX(x, 0); i < x + w && i < SCR_W; i++) fb[j][i] = c; }
static void text(int x, int y, uint32_t c, const char *s) {
  for (; *s; s++, x += 16) { if (*s <= 32 || *s > 126 || x < 0 || x > SCR_W - 16 || y < 0 || y > SCR_H - 22) continue; const unsigned char *g = FONT[*s - 32];
    for (int j = 0; j < 22; j++) for (int i = 0; i < 16; i++) { int a = *g++; if (!a) continue; uint32_t *d = &fb[y + j][x + i]; if (a > 250) { *d = c; continue; }
      uint32_t rb = ((*d & 0xFF00FF) * (256 - a) + (c & 0xFF00FF) * a) >> 8 & 0xFF00FF, gr = ((*d & 0xFF00) * (256 - a) + (c & 0xFF00) * a) >> 8 & 0xFF00; *d = rb | gr; } }
}
/* small text, 10 px per character */
static int jtext(int x, int y, uint32_t c, const char *s) {
  for (; *s; s++, x += 10) { if (*s <= 32 || *s > 126 || x < 0 || x > SCR_W - 10 || y < 0 || y > SCR_H - 24) continue; const unsigned char *g = SF[*s - 33];
    for (int j = 0; j < 24; j++) for (int i = 0; i < 10; i++) { int a = *g++; if (!a) continue; uint32_t *d = &fb[y + j][x + i];
      uint32_t rb = ((*d & 0xFF00FF) * (256 - a) + (c & 0xFF00FF) * a) >> 8 & 0xFF00FF, gr = ((*d & 0xFF00) * (256 - a) + (c & 0xFF00) * a) >> 8 & 0xFF00; *d = rb | gr; } }
  return x;
}
static void line(int x0, int y0, int x1, int y1, uint32_t c) { int n = MAX(abs(x1 - x0), abs(y1 - y0)); for (int i = 0; i <= n; i++) box(x0 + (x1 - x0) * i / MAX(n, 1), y0 + (y1 - y0) * i / MAX(n, 1), 2, 2, c); }
static void textf(int x, int y, uint32_t c, const char *f, ...) { char b[80]; va_list a; va_start(a, f); vsnprintf(b, 80, f, a); va_end(a); text(x, y, c, b); }
/* ---------- editor ---------- */
enum { PROJ, SONG, CHAIN, PHRASE, INST, NS }; static const char *SN[] = {"PROJECT", "SONG", "CHAIN", "PHRASE", "INST"};
enum { T_CH, T_PH, T_TR, T_NOTE, T_VEL, T_INST, T_FX, T_FV, T_PAR };
static int scr = PHRASE, cr[NS], cc[NS], trk, curCh, curPh, curIn, held, popup, help, dirty = 1, selOn, selR, selC, tapR = -1, tapC, prevT = -1; static uint32_t tapAt, msgAt; static char msg[40];
static Step last = {60, 204, 7, {21, XARP}, {0x80, 0x37}}; static int lastCh, lastPh;
static int keymap[B_COUNT];
#define ROWS(s) ((s) == SONG ? 64 : (s) == INST ? pgn(cc[INST]) : (s) == PROJ ? NG : 16)
#define COLS(s) ((s) == SONG ? NT : (s) == CHAIN ? 2 : (s) == PHRASE ? 7 : (s) == INST ? NPG : 1)
static void say(const char *m) { snprintf(msg, 40, "%s", m); msgAt = plat_ms(); }
static uint8_t *cell(int s, int r, int c, int *ty) {
  switch (s) { case SONG: *ty = T_CH; return &S.song[r][c]; case CHAIN: *ty = c ? T_TR : T_PH; return &S.chain[curCh][r][c];
    case PHRASE: { static const char o[7] = {0,1,2,3,5,4,6}, t[7] = {T_NOTE, T_VEL, T_INST, T_FX, T_FV, T_FX, T_FV}; *ty = t[c]; return (uint8_t *)&S.ph[curPh][r] + o[c]; }
    case INST: { int k = PG[c][r]; *ty = T_PAR; return &S.inst[curIn][k]; } }
  *ty = -1; return 0;
}
static int empty(int ty, int v) { return ty == T_FX ? v == 0 : ty == T_CH || ty == T_PH || ty == T_NOTE || ty == T_VEL || ty == T_INST ? v == E_ : 0; }
static void preview(void) {
  if (mode) return; int n = last.note, v = last.vel, i = last.inst;
  if (scr == PHRASE) { Step *s = &S.ph[curPh][cr[PHRASE]]; if (s->note < 120) n = s->note; else if (cc[PHRASE] == 0) return; if (s->vel != E_) v = s->vel; if (s->inst != E_) i = s->inst; }
  if (scr == INST) { i = curIn; if (i == 3) n = 31; }
  prevT = trk; cmd(C_NOTE, trk, n, v, i);
}
static int fresh(int ty) { /* next unused chain or phrase */
  if (ty == T_CH) { for (int c = 0; c < 128; c++) { int u = S.chain[c][0][0] != E_; for (int i = 0; i < 64 * NT && !u; i++) u = S.song[i / NT][i % NT] == c; if (!u) return c; } return -1; }
  for (int p = 0; p < 255; p++) { int u = 0; for (int c = 0; c < 128 && !u; c++) for (int r = 0; r < 16; r++) u |= S.chain[c][r][0] == p; for (int r = 0; r < 16 && !u; r++) { Step *s = &S.ph[p][r]; u = s->note != E_ || s->inst != E_ || s->fx[0] || s->fx[1]; } if (!u) return p; } return -1;
}
static void remember(int ty, int v) { if (ty == T_CH) lastCh = v; if (ty == T_PH) lastPh = v; if (ty == T_NOTE && v < 120) last.note = v; if (ty == T_VEL) last.vel = v; if (ty == T_INST) last.inst = v; if (ty == T_FX && v) last.fx[0] = v; if (ty == T_FV) last.fv[0] = v; }
static void press_a(void) {
  int r = cr[scr], c = cc[scr], ty; uint8_t *v = cell(scr, r, c, &ty); uint32_t t = plat_ms(); if (!v) return;
  if (ty == T_PAR) { preview(); return; }
  int dbl = tapR == r && tapC == c && t - tapAt < 350; tapR = r; tapC = c; tapAt = t;
  if (dbl && (ty == T_CH || ty == T_PH)) { int n = fresh(ty); if (n >= 0) { *v = n; remember(ty, n); say("NEW"); } tapR = -1; return; }
  if (empty(ty, *v) || (ty == T_NOTE && *v == OFF)) {
    if (ty == T_CH) *v = lastCh; else if (ty == T_PH) *v = lastPh; else if (ty == T_VEL) *v = last.vel; else if (ty == T_INST) *v = last.inst; else if (ty == T_FX) { *v = last.fx[0]; }
    else if (ty == T_NOTE) { Step *s = &S.ph[curPh][r]; s->note = last.note; s->vel = last.vel; s->inst = last.inst; }
  } else { remember(ty, *v); say("HOLD A + PAD TO CHANGE"); }
  if (ty == T_NOTE || ty == T_VEL || ty == T_INST) preview();
}
static void nudge(int d, int big) {
  int r = cr[scr], c = cc[scr], ty; if (scr == INST && r >= ROWS(INST)) return; uint8_t *v = cell(scr, r, c, &ty); tapR = -1;
  if (scr == PROJ) { S.g[r] = CLAMP(S.g[r] + d * (big ? GP[r].big : 1), GP[r].lo, GP[r].hi); return; }
  int k = scr == INST ? PG[c][r] : 0, hi = ty == T_CH ? 127 : ty == T_PH || ty == T_VEL ? 254 : ty == T_NOTE ? 119 : ty == T_INST ? 31 : ty == T_FX ? NFX - 1 : 255, lo = ty == T_FX ? 1 : ty == T_NOTE ? 12 : 0;
  int st = big ? ty == T_NOTE ? 12 : ty == T_INST || ty == T_FX ? 4 : 16 : 1;
  if (ty == T_PAR && PR[k].ty == ENU) { hi = (int)PR[k].hi; st = big && hi > 8 ? 4 : 1; }
  if (ty == T_TR) { *v += d * (big ? 12 : 1); return; } if (empty(ty, *v) || (ty == T_NOTE && *v == OFF)) return;
  if (ty == T_FV) { int q = fxpar(S.ph[curPh][r].fx[c > 4]); if (q >= 0 && PR[q].ty == ENU) { hi = (int)PR[q].hi; st = big && hi > 8 ? 4 : 1; *v = MIN(*v, hi); } }
  *v = CLAMP(*v + d * st, lo, hi); remember(ty, *v); if (ty == T_NOTE || ty == T_VEL || ty == T_INST || ty == T_PAR) preview();
}
static void wipe(int s, int r, int c) { int ty; uint8_t *v = cell(s, r, c, &ty); if (!v || ty == T_PAR) return; if (ty == T_NOTE) { Step *p = &S.ph[curPh][r]; p->note = p->vel = p->inst = E_; return; } *v = ty == T_FX || ty == T_FV || ty == T_TR ? 0 : E_; if (ty == T_FX) *cell(s, r, c + 1, &ty) = 0; }
static int hop, hmode; /* R1+B / R1+X held: 1 copy, 2 clear. hmode 1 = whole rows, 2 = cells, 3 = INST pages */
static void range(int *r0, int *r1, int *c0, int *c1) { int r = cr[scr], c = cc[scr]; *r0 = MIN(r, selR); *r1 = MAX(r, selR); *c0 = MIN(c, selC); *c1 = MAX(c, selC); if (hmode == 1 && scr != INST) *c0 = 0, *c1 = COLS(scr) - 1; }
/* undo: one entry per key press that changed something (holding A while nudging counts as one) */
static Song U[32], pre; static int un;
static void checkpoint(void) { pre.g[15] = S.g[15]; pre.g[G_VIEW] = S.g[G_VIEW]; if (!memcmp(&pre, &S, sizeof S)) return; if (un == 32) { memmove(U, U + 1, sizeof U - sizeof *U); un = 31; } U[un++] = pre; pre = S; }
static void undo(void) { if (!un) { say("NOTHING TO UNDO"); return; } int v = S.g[15]; S = U[--un]; S.g[15] = v; S.g[G_VIEW] = pre.g[G_VIEW]; pre = S; say("UNDO"); }
/* One clipboard, the same three keys everywhere. The unit follows the screen; pressing the key again takes the larger unit. */
enum { K_NONE, K_STEP, K_PHRASE, K_CROW, K_CHAIN, K_CELL, K_SROW, K_INST, K_PAGE, K_SET, K_BLOCK };
static const char *KN[] = {"", "STEP", "PHRASE", "CHAIN ROW", "CHAIN", "CELL", "SONG ROW", "INSTRUMENT", "PAGE", "SETTINGS", "BLOCK"};
static struct { int kind, num, page, scr, h, w, col; Step st[16]; uint8_t ch[16][2], row[NT], in[64], b[64][NT]; char nm[8]; int g[NG]; uint8_t pm[64], gm[NG]; char what[24]; } K;
static int lastOp, lastScr, lastR, lastC, lvl; static uint32_t opAt;
static int again(int op) { /* 0 first press, 1 repeated on the same spot */
  uint32_t t = plat_ms(); int same = lastOp == op && lastScr == scr && lastR == cr[scr] && lastC == cc[scr] && t - opAt < 1500; lvl = same ? !lvl : 0; lastOp = op; lastScr = scr; lastR = cr[scr]; lastC = cc[scr]; opAt = t; return lvl;
}
static int unit(int l) { switch (scr) { case SONG: return l ? K_SROW : K_CELL; case CHAIN: return l ? K_CHAIN : K_CROW; case PHRASE: return l ? K_PHRASE : K_STEP; case INST: return l ? K_INST : K_PAGE; } return K_SET; }
static void saykind(const char *v, int k, int l) { char m[40]; if (l || k == K_SET || k == K_BLOCK) snprintf(m, 40, "%s %s", v, KN[k]); else snprintf(m, 40, "%s %s (AGAIN:%s)", v, KN[k], KN[unit(1)]); say(m); }
static void clr(int ty, uint8_t *v) { *v = ty == T_FX || ty == T_FV || ty == T_TR ? 0 : E_; }
static void describe(char *o) { /* the marked range in words */
  int a, b, c, d; range(&a, &b, &c, &d); int h = b - a + 1, w = d - c + 1; const char *s = h > 1 ? "S" : "";
  if (scr == INST) { if (hmode == 3) snprintf(o, 24, "%d PAGE%s", w, w > 1 ? "S" : ""); else snprintf(o, 24, "%d PARAMETER%s", h, s); }
  else if (scr == PROJ) snprintf(o, 24, "%d SETTING%s", h, s); else if (hmode == 1) snprintf(o, 24, "%d %s%s", h, scr == PHRASE ? "STEP" : "ROW", s); else snprintf(o, 24, "%dx%d CELLS", w & 255, h & 255);
}
static void pmask(uint8_t *m) { int a, b, c, d; range(&a, &b, &c, &d); memset(m, 0, 64); if (hmode == 3) { for (int g = c; g <= d; g++) for (int i = 0; i < pgn(g); i++) m[(int)PG[g][i]] = 1; } else for (int i = a; i <= b; i++) m[(int)PG[cc[INST]][i]] = 1; }
static void copy(void) {
  int r = cr[scr], l = again(1); K.kind = unit(l); K.what[0] = 0;
  switch (K.kind) { case K_STEP: K.st[0] = S.ph[curPh][r]; break; case K_PHRASE: memcpy(K.st, S.ph[curPh], sizeof K.st); K.num = curPh; break; case K_CROW: memcpy(K.ch[0], S.chain[curCh][r], 2); break; case K_CHAIN: memcpy(K.ch, S.chain[curCh], sizeof K.ch); K.num = curCh; break;
    case K_CELL: K.num = S.song[r][cc[SONG]]; break; case K_SROW: memcpy(K.row, S.song[r], NT); break; case K_SET: memcpy(K.g, S.g, sizeof K.g); memset(K.gm, 1, NG); break;
    case K_INST: case K_PAGE: memcpy(K.in, S.inst[curIn], 64); memcpy(K.nm, S.iname[curIn], 8); K.num = curIn; K.page = cc[INST]; memset(K.pm, 0, 64); for (int i = 0; i < pgn(K.page); i++) K.pm[(int)PG[K.page][i]] = 1; break; }
  saykind("COPIED", K.kind, l);
}
/* the range was grown with the pad while the keys were held; runs when they are released */
static void finish(void) {
  int op = hop, a, b, c, d, ty; hop = 0; if (!selOn) return; range(&a, &b, &c, &d); char w[24], m[40]; describe(w);
  if (op == 1) { snprintf(K.what, 24, "%s", w);
    if (scr == INST) { K.kind = K_PAGE; K.page = hmode == 3 ? c : cc[INST]; memcpy(K.in, S.inst[curIn], 64); pmask(K.pm); } else if (scr == PROJ) { K.kind = K_SET; memcpy(K.g, S.g, sizeof K.g); for (int i = 0; i < NG; i++) K.gm[i] = i >= a && i <= b; }
    else { K.kind = K_BLOCK; K.scr = scr; K.h = b - a + 1; K.w = d - c + 1; K.col = c; for (int i = a; i <= b; i++) for (int j = c; j <= d; j++) K.b[i - a][j - c] = *cell(scr, i, j, &ty); } }
  else if (scr == INST) { uint8_t k[64]; pmask(k); for (int i = 0; i < NP; i++) if (k[i]) S.inst[curIn][i] = initp[i]; } else if (scr == PROJ) { for (int i = a; i <= b; i++) S.g[i] = DEFG[i]; }
  else for (int i = a; i <= b; i++) for (int j = c; j <= d; j++) { uint8_t *v = cell(scr, i, j, &ty); clr(ty, v); }
  cr[scr] = selR; cc[scr] = selC; if (scr == SONG) trk = cc[SONG]; selOn = hmode = lastOp = 0; snprintf(m, 40, "%s %s", op == 1 ? "COPIED" : "CLEARED", w); say(m);
}
static void grow(int dx, int dy) {
  if (!selOn) { if (hop == 2) { int v = S.g[15]; S = pre; S.g[15] = v; } selOn = 1; selR = cr[scr]; selC = cc[scr]; hmode = scr == SONG ? 2 : 1; }   /* the first press acted on one unit: start over with the range */
  if (scr == INST) { if (dx) hmode = 3, cr[INST] = 0, cc[INST] = CLAMP(cc[INST] + dx, 0, NPG - 1); else if (hmode != 3) cr[INST] = CLAMP(cr[INST] + dy, 0, ROWS(INST) - 1); return; }
  if (dx && scr != PROJ) hmode = 2, cc[scr] = CLAMP(cc[scr] + dx, 0, COLS(scr) - 1); cr[scr] = CLAMP(cr[scr] + dy, 0, ROWS(scr) - 1);
}
static void paste(void) {
  int r = cr[scr], ok = 0, ty;
  if (!K.kind) { say("NOTHING COPIED YET"); return; }
  if (scr == PHRASE) { if (K.kind == K_STEP) S.ph[curPh][r] = K.st[0], ok = 1; if (K.kind == K_PHRASE) memcpy(S.ph[curPh], K.st, sizeof K.st), ok = 1; if (K.kind == K_INST) S.ph[curPh][r].inst = K.num, ok = 1; }
  if (scr == CHAIN) { if (K.kind == K_CROW) memcpy(S.chain[curCh][r], K.ch[0], 2), ok = 1; if (K.kind == K_CHAIN) memcpy(S.chain[curCh], K.ch, sizeof K.ch), ok = 1; if (K.kind == K_PHRASE) S.chain[curCh][r][0] = K.num, ok = 1; }
  if (scr == SONG) { if (K.kind == K_CELL || K.kind == K_CHAIN) S.song[r][cc[SONG]] = K.num, ok = 1; if (K.kind == K_SROW) memcpy(S.song[r], K.row, NT), ok = 1; }
  if (scr == INST) { if (K.kind == K_INST) memcpy(S.inst[curIn], K.in, 64), memcpy(S.iname[curIn], K.nm, 8), ok = 1; if (K.kind == K_PAGE) { for (int k = 0; k < NP; k++) if (K.pm[k]) S.inst[curIn][k] = K.in[k]; cc[INST] = K.page; cr[INST] = CLAMP(cr[INST], 0, pgn(K.page) - 1); ok = 1; } }
  if (scr == PROJ && K.kind == K_SET) { for (int i = 0; i < NG; i++) if (K.gm[i]) S.g[i] = K.g[i]; ok = 1; }
  if (K.kind == K_BLOCK && K.scr == scr) { ok = 1; for (int i = 0; i < K.h; i++) for (int j = 0; j < K.w; j++) { int y = r + i, x = scr == SONG ? cc[SONG] + j : K.col + j; if (y < ROWS(scr) && x < COLS(scr)) *cell(scr, y, x, &ty) = K.b[i][j]; } }
  if (ok) { char m[40]; snprintf(m, 40, "PASTED %s", K.what[0] ? K.what : KN[K.kind]); say(m); } else { char m[40]; snprintf(m, 40, "CANNOT PASTE %s HERE", KN[K.kind]); say(m); }
}
static void clear(void) {
  int r = cr[scr];
  int l = again(2), k = unit(l); static const Step e = {E_, E_, E_, {0, 0}, {0, 0}};
  switch (k) { case K_STEP: S.ph[curPh][r] = e; break; case K_PHRASE: for (int i = 0; i < 16; i++) S.ph[curPh][i] = e; break; case K_CROW: S.chain[curCh][r][0] = E_; S.chain[curCh][r][1] = 0; break; case K_CHAIN: for (int i = 0; i < 16; i++) S.chain[curCh][i][0] = E_, S.chain[curCh][i][1] = 0; break;
    case K_CELL: S.song[r][cc[SONG]] = E_; break; case K_SROW: memset(S.song[r], E_, NT); break;
    case K_INST: case K_PAGE: for (int i = 0; i < NP; i++) { int in = k == K_INST; for (int q = 0; q < pgn(cc[INST]); q++) in |= PG[cc[INST]][q] == i; if (in) S.inst[curIn][i] = initp[i]; } if (k == K_INST) snprintf(S.iname[curIn], 8, "INIT"); break;
    case K_SET: S.g[r] = DEFG[r]; say("RESET TO DEFAULT"); return; }
  saykind("CLEARED", k, l);
}
static void go(int d) {
  int n = scr + d, r = cr[scr]; if (n < 0 || n >= NS) return;
  if (d > 0 && scr == SONG) { trk = cc[SONG]; if (S.song[r][trk] != E_) curCh = S.song[r][trk]; }
  if (d > 0 && scr == CHAIN && S.chain[curCh][r][0] != E_) curPh = S.chain[curCh][r][0];
  if (d > 0 && scr == PHRASE) for (int i = r; i >= 0; i--) if (S.ph[curPh][i].inst != E_) { curIn = S.ph[curPh][i].inst; break; }
  scr = n;
}
static void jump(int dx, int dy) { /* B + direction */
  if (scr == SONG) cr[SONG] = CLAMP(cr[SONG] + dy * 16, 0, 63);
  else if (scr == INST) { curIn = CLAMP(curIn + dx + dy * 4, 0, 31); last.inst = curIn; }
  else if (scr == CHAIN || scr == PHRASE) {
    if (dx) { int t = trk + dx; if (t < 0 || t >= NT) return; trk = cc[SONG] = t; int c = S.song[cr[SONG]][t]; if (c == E_) { say("TRACK EMPTY IN SONG ROW"); return; } curCh = c; if (S.chain[c][cr[CHAIN]][0] == E_) cr[CHAIN] = 0; if (S.chain[c][cr[CHAIN]][0] != E_) curPh = S.chain[c][cr[CHAIN]][0]; }
    if (dy) { int n = scr == CHAIN ? CLAMP(cr[SONG] + dy, 0, 63) : CLAMP(cr[CHAIN] + dy, 0, 15);
      if (scr == CHAIN) { if (S.song[n][trk] != E_) { cr[SONG] = n; curCh = S.song[n][trk]; } } else if (S.chain[curCh][n][0] != E_) { cr[CHAIN] = n; curPh = S.chain[curCh][n][0]; } } }
}
static void clone(void) {
  int ty, n; if (scr != SONG && scr != CHAIN) return; uint8_t *v = scr == CHAIN ? cell(CHAIN, cr[CHAIN], 0, &ty) : cell(SONG, cr[SONG], cc[SONG], &ty); if (*v == E_) { say("EMPTY"); return; }
  if ((n = fresh(ty)) < 0) { say("FULL"); return; } if (ty == T_CH) memcpy(S.chain[n], S.chain[*v], sizeof S.chain[0]); else memcpy(S.ph[n], S.ph[*v], sizeof S.ph[0]);
  char m[32]; snprintf(m, 32, "%s %02X > NEW %02X", ty == T_CH ? "CHAIN" : "PHRASE", *v, n); *v = n; remember(ty, n); say(m);
}
/* ---------- song files: songs/NAME.kok ---------- */
#define NLEN 12
static char cur[NLEN + 1] = "DEMO", FN[200][NLEN + 1], nbuf[NLEN + 1]; static Song saved; static int expo, files, fsel, fn, naming, npos, ask, delAt = -1; static uint32_t delT;
static char *fpath(const char *n) { static char b[2][48]; static int k; k ^= 1; snprintf(b[k], 48, "songs/%.12s.kok", n); return b[k]; }
/* audio buffer and performance view belong to the device, not to the song: audio.cfg */
static int bufcfg = 8, viewcfg;
static void buf_load(void) { FILE *f = fopen("audio.cfg", "r"); int v, w = 0; if (f) { if (fscanf(f, "%d %d", &v, &w) >= 1) viewcfg = CLAMP(w, 0, 3), bufcfg = CLAMP(v, GP[G_BUF].lo, GP[G_BUF].hi); fclose(f); } S.g[G_BUF] = bufcfg; S.g[G_VIEW] = viewcfg; }
static void buf_save(void) { if (S.g[G_BUF] == bufcfg && S.g[G_VIEW] == viewcfg) return; bufcfg = S.g[G_BUF]; viewcfg = S.g[G_VIEW]; FILE *f = fopen("audio.cfg", "w"); if (f) { fprintf(f, "%d %d\n", bufcfg, viewcfg); fclose(f); } }
static int modified(void) { saved.g[G_BUF] = S.g[G_BUF]; saved.g[G_VIEW] = S.g[G_VIEW]; saved.g[15] = S.g[15]; return memcmp(&saved, &S, sizeof S) != 0; }
static int fcmp(const void *a, const void *b) { return strcmp(a, b); }
static int exists(const char *n) { struct stat st; return !stat(fpath(n), &st); }
static void scan(void) { /* every song with a usable name */
  fn = 0; DIR *d = opendir("songs"); struct dirent *e; if (!d) return;
  while (fn < 200 && (e = readdir(d))) { int l = (int)strlen(e->d_name) - 4; if (l > 0 && l <= NLEN && !strcasecmp(e->d_name + l, ".kok")) { memcpy(FN[fn], e->d_name, l); FN[fn++][l] = 0; } }
  closedir(d); qsort(FN, fn, sizeof *FN, fcmp); fsel = CLAMP(fsel, 0, MAX(fn - 1, 0));
}
static void fselect(const char *n) { for (int i = 0; i < fn; i++) if (!strcmp(FN[i], n)) fsel = i; }
static void freename(char *o) { for (int i = 1; i < 1000; i++) { snprintf(o, NLEN + 1, "SONG%02d", i); if (!exists(o) && strcmp(o, cur)) return; } }
static void remember_song(void) { FILE *f = fopen("last.cfg", "w"); if (f) { fprintf(f, "%s\n", cur); fclose(f); } }
static int save_song(void) { if (song_write(fpath(cur))) { say("SAVE FAILED"); return -1; } saved = S; remember_song(); char m[32]; snprintf(m, 32, "SAVED %s", cur); say(m); return 0; }
static void song_opened(void) { saved = pre = S; un = 0; memset(cr, 0, sizeof cr); memset(cc, 0, sizeof cc); scr = SONG; trk = 0; curIn = 0; curCh = S.song[0][0] < 128 ? S.song[0][0] : 0; curPh = S.chain[curCh][0][0] == E_ ? 0 : S.chain[curCh][0][0]; }
static void stop_wait(void) { cmd(C_STOP, 0, 0, 0, 0); for (int i = 0; i < 60 && (mode || rt != rh); i++) usleep(5000); }
static void switch_song(int act) { /* 1 load the selected one, 2 new */
  ask = 0; stop_wait(); int vol = S.g[15], bf = S.g[G_BUF], vw = S.g[G_VIEW]; char m[32];
  if (act == 1) { if (song_read(fpath(FN[fsel]))) { say("CANNOT READ THIS FILE"); return; } strcpy(cur, FN[fsel]); snprintf(m, 32, "LOADED %s", cur); remember_song(); }
  else { char n[NLEN + 1]; freename(n); song_new(0); strcpy(cur, n); snprintf(m, 32, "NEW SONG %s", cur); }
  S.g[15] = vol; S.g[G_BUF] = bf; S.g[G_VIEW] = vw; song_opened(); files = 0; say(m);
}
static int dup_file(const char *from, const char *to) {
  FILE *i = fopen(fpath(from), "rb"), *o = i ? fopen(fpath(to), "wb") : 0; int ok = o != 0; char k[4096]; size_t q;
  while (ok && (q = fread(k, 1, sizeof k, i)) > 0) ok = fwrite(k, 1, q, o) == q;
  if (o && fclose(o)) ok = 0; if (i) fclose(i); if (o && !ok) unlink(fpath(to)); sync(); return ok;
}
static char letter(char c, int d) { static const char CS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_ "; const char *q = strchr(CS, c); int n = (int)sizeof CS - 1, k = q && *q ? (int)(q - CS) : n - 1; return CS[(k + d + n) % n]; }
/* instrument name, edited in the title line: SELECT on INST */
static int iname; static char ibuf[8];
static void iname_start(void) { int l = (int)strlen(S.iname[curIn]); memset(ibuf, ' ', 7); ibuf[7] = 0; memcpy(ibuf, S.iname[curIn], MIN(l, 7)); iname = 1; npos = 0; }
static void iname_press(int b, int rep) {
  if (b == B_LEFT || b == B_RIGHT) npos = CLAMP(npos + (b == B_RIGHT ? 1 : -1), 0, 6); if (b == B_UP || b == B_DOWN) ibuf[npos] = letter(ibuf[npos], b == B_DOWN ? 1 : -1); if (rep) return;
  if (b == B_X) ibuf[npos] = ' '; if (b == B_B || b == B_MENU) iname = 0;
  if (b == B_A || b == B_SEL) { int l = 7; while (l && ibuf[l - 1] == ' ') l--; memset(S.iname[curIn], 0, 8); memcpy(S.iname[curIn], ibuf, l); iname = 0; say(l ? "RENAMED" : "NAME REMOVED"); }
}
static void files_press(int b, int rep) {
  int dx = (b == B_RIGHT) - (b == B_LEFT), dy = (b == B_DOWN) - (b == B_UP), sh = (held >> B_L1 & 1) | (held >> B_R1 & 1);
  if (ask) { int a = ask; if (rep) return; if (b == B_A) { char k[NLEN + 1] = ""; if (fn) strcpy(k, FN[fsel]); ask = 0; if (save_song()) return; scan(); fselect(k); switch_song(a); } else if (b == B_X) switch_song(a); else if (b == B_B || b == B_MENU) ask = 0; return; }
  if (naming) {
    if (dx) npos = CLAMP(npos + dx, 0, NLEN - 1);
    if (dy) nbuf[npos] = letter(nbuf[npos], dy);
    if (rep) return;
    if (b == B_X) nbuf[npos] = ' '; if (b == B_B || b == B_MENU) naming = 0;
    if (b == B_A) { char n[NLEN + 1], o[NLEN + 1]; strcpy(n, nbuf); strcpy(o, FN[fsel]); int l = NLEN; while (l && n[l - 1] == ' ') n[--l] = 0; for (int i = 0; i < l; i++) if (n[i] == ' ') n[i] = '_';
      if (!l) { say("NAME IS EMPTY"); return; } if (!strcmp(n, o)) { naming = 0; return; } if (exists(n) || !strcmp(n, cur)) { say("NAME IN USE"); return; }
      if (rename(fpath(o), fpath(n))) { say("RENAME FAILED"); return; } sync(); if (!strcmp(o, cur)) { strcpy(cur, n); remember_song(); } naming = 0; scan(); fselect(n); say("RENAMED"); }
    return;
  }
  if (dy || dx) { fsel = CLAMP(fsel + dy + dx * 10, 0, MAX(fn - 1, 0)); return; } if (rep) return;
  if (b == B_B || b == B_MENU) { files = 0; return; }
  if (b == B_X && !sh) { if (modified()) ask = 2; else switch_song(2); return; }
  if (!fn) { if (b == B_A || b == B_Y || b == B_X || b == B_SEL) say("NO SONG SAVED YET"); return; }
  if (b == B_A) { if (modified()) ask = 1; else switch_song(1); }
  if (b == B_SEL) { memset(nbuf, ' ', NLEN); nbuf[NLEN] = 0; memcpy(nbuf, FN[fsel], strlen(FN[fsel])); for (int i = 0; i < NLEN; i++) if (nbuf[i] >= 'a' && nbuf[i] <= 'z') nbuf[i] -= 32; naming = 1; npos = 0; }
  if (b == B_Y) { char n[NLEN + 1]; freename(n); int ok = dup_file(FN[fsel], n); scan(); if (ok) fselect(n); say(ok ? "DUPLICATED" : "COPY FAILED"); }
  if (b == B_X && sh) { if (!strcmp(FN[fsel], cur)) { say("THIS SONG IS OPEN"); return; } uint32_t t = plat_ms(); if (delAt == fsel && t - delT < 2000) { int e = unlink(fpath(FN[fsel])); sync(); delAt = -1; scan(); say(e ? "DELETE FAILED" : "DELETED"); } else { delAt = fsel; delT = t; say("PRESS AGAIN TO DELETE"); } }
}
static void quit_save(void) { if (save_song()) popup = 0; else plat_quit = 2; }
static void export_press(int b); static int perf; static void perform_press(int b, int rep);
/* output volume, kept as attenuation in g[15] so that older song files mean "full" */
static void volume(int d) { S.g[15] = CLAMP(S.g[15] - d * 5, 0, 100); char m[24]; snprintf(m, 24, "VOLUME %d", 100 - S.g[15]); say(m); dirty = 1; }
static void open_cell(void) { /* X on SONG / CHAIN: go inside, creating what is missing */
  int ty, n; uint8_t *v = cell(scr, cr[scr], cc[scr], &ty); if (scr == CHAIN && ty == T_TR) v = &S.chain[curCh][cr[CHAIN]][0], ty = T_PH;
  if (*v == E_) { if ((n = fresh(ty)) < 0) { say("FULL"); return; } *v = n; remember(ty, n); say(ty == T_CH ? "NEW CHAIN" : "NEW PHRASE"); }
  int s = scr; go(1); cr[scr] = 0; if (s == CHAIN) cc[PHRASE] = 0; else cc[CHAIN] = 0;
}
static void press(int b, int rep) {
#define H(x) (held >> (x) & 1)
  int sh = H(B_L1) | H(B_R1); dirty = 1;
  if (!rep && !hop && !(b >= B_UP && H(B_A))) checkpoint();
  if (help) { if (!rep) help = 0; return; } if (perf && !popup) { perform_press(b, rep); return; } if (!popup && b == B_L2) { perf = 1; return; } if (b == B_R2) { if (!popup) help = 1; return; }
  if (expo) { if (!rep) export_press(b); return; } if (iname) { iname_press(b, rep); return; } if (files) { files_press(b, rep); return; }
  if (popup) { if (rep) return; if (b == B_A) { save_song(); popup = 0; } else if (b == B_SEL) { popup = 0; expo = 1; } else if (b == B_Y) { popup = 0; files = 1; naming = ask = 0; msgAt = 0; scan(); fselect(cur); } else if (b == B_START) quit_save(); else if (b == B_X) plat_quit = 2; else if (b == B_B || b == B_MENU) popup = 0; return; }
  int dx = (b == B_RIGHT) - (b == B_LEFT), dy = (b == B_DOWN) - (b == B_UP);
  if (dx || dy) {
    if (hop) grow(dx, dy); else if (sh) { if (dy) volume(-dy); else if (!rep) go(dx); } else if (H(B_A)) nudge(dx ? dx : -dy, dy != 0); else if (H(B_B)) jump(dx, dy);
    else { int R = ROWS(scr), C = COLS(scr); if (scr == SONG) cr[scr] = CLAMP(cr[scr] + dy, 0, R - 1); else cr[scr] = (cr[scr] + dy + R) % R; cc[scr] = CLAMP(cc[scr] + dx, 0, C - 1); if (scr == SONG) trk = cc[SONG]; if (scr == INST) cr[INST] = CLAMP(cr[INST], 0, ROWS(INST) - 1); }
    return;
  }
  if (rep || hop) return;
  switch (b) {
    case B_MENU: popup = 1; break;
    case B_START: if (mode && !sh) cmd(C_STOP, 0, 0, 0, 0); else if (sh || scr == SONG || scr == PROJ) cmd(C_PLAY, M_SONG, 0, cr[SONG], 0); else if (scr == CHAIN) cmd(C_PLAY, M_CHAIN, trk, curCh, S.chain[curCh][cr[CHAIN]][0] != E_ ? cr[CHAIN] : 0); else cmd(C_PLAY, M_PHRASE, trk, curPh, 0); break;
    case B_A: if (sh) paste(); else if (H(B_B)) wipe(scr, cr[scr], cc[scr]); else press_a(); break;
    case B_B: if (sh) { copy(); hop = 1; } else if (H(B_A) && scr != PROJ) wipe(scr, cr[scr], cc[scr]); break;
    case B_X: if (sh) { clear(); hop = 2; } else if (scr == PROJ) plat_xruns = 0; else if (H(B_B)) clone(); else if (scr == SONG || scr == CHAIN) open_cell(); else if (scr == PHRASE) { uint8_t *n = &S.ph[curPh][cr[PHRASE]].note; *n = *n == OFF ? E_ : OFF; S.ph[curPh][cr[PHRASE]].vel = S.ph[curPh][cr[PHRASE]].inst = E_; } break;
    case B_SEL: if (scr == INST && !sh) iname_start(); break;
    case B_Y: if (sh) { undo(); break; } muted[trk] ^= 1; if (muted[trk]) cmd(C_OFF, trk, 0, 0, 0); break;
  }
}
static void release(int b) { if (hop && (b == (hop == 1 ? B_B : B_X) || b == B_L1 || b == B_R1)) finish(); if (b == B_A && prevT >= 0) { cmd(C_OFF, prevT, 0, 0, 0); prevT = -1; } dirty = 1; }
/* ---------- screens ---------- */
#define GY 92
#define RH 21
static void notestr(char *o, int n) { static const char *N = "C-C#D-D#E-F-F#G-G#A-A#B-"; if (n == E_) strcpy(o, "---"); else if (n == OFF) strcpy(o, "OFF"); else sprintf(o, "%.2s%d", N + n % 12 * 2, MAX(n / 12 - 1, 0)); }
static void valstr(char *o, int k, int b);
static const char *fxname(int c) { int k = fxpar(c); return !c ? "---" : k >= 0 ? PR[k].nm : XN[c - XARP]; }
static void field(int s, int r, int c, int x, int y, uint32_t col, const char *t) {
  int cur = scr == s && cr[s] == r && cc[s] == c, w = (int)strlen(t) * 16; if (selOn) { int a, b, d, e; range(&a, &b, &d, &e); if (r >= a && r <= b && c >= d && c <= e) box(x - 1, y, w + 2, RH, SELC); }
  if (cur) { box(x - 1, y, w + 2, RH, CURC); col = BG; } text(x, y - 1, col, t);
}
static void valstr(char *o, int k, int b) {
  if (PR[k].off == F(chord)) { snprintf(o, 40, "%s", fm_chords[CLAMP(b, 0, FM_CHORDS - 1)].name); return; }
  if (k == 0) { snprintf(o, 40, "%d  %s", b, ALGS[b & 7]); return; } if (PR[k].off == F(lfo[0].dst) || PR[k].off == F(lfo[1].dst)) { snprintf(o, 40, "%s", LDST[CLAMP(b, 0, 4)]); return; }
  float f = b2f(k, b); snprintf(o, 40, fabsf(f) >= 100 ? "%.0f %s" : (PR[k].ty == TIM && f < 1) ? "%.3f %s" : "%.2f %s", f, PR[k].unit);
}
static int lastraw; static uint32_t stall;
/* ---- INST pages ---- */
#define GX 356
#define GYT 92
#define GW 272
#define GH 184
static const unsigned char AM[8][4] = {{2,4,8,0},{6,0,8,0},{2,0,8,0},{14,0,0,0},{4,0,8,0},{8,8,8,0},{4,4,8,0},{2,0,0,0}}, AY[8] = {2,4,4,4,2,6,2,12};
static const signed char AP[8][4][2] = {{{1,0},{1,1},{1,2},{1,3}},{{1,0},{0,1},{2,1},{2,2}},{{0,0},{0,1},{2,0},{2,1}},{{1,0},{0,1},{1,1},{2,1}},{{0,0},{2,0},{0,1},{0,2}},{{0,0},{1,0},{2,0},{1,1}},{{0,0},{2,0},{1,1},{1,2}},{{0,0},{0,1},{1,0},{2,0}}};
static void stext(int x, int y, uint32_t c, const char *f, ...) { char b[64]; va_list a; va_start(a, f); vsnprintf(b, 64, f, a); va_end(a); jtext(x, y, c, b); }
static void g_alg(const uint8_t *v) {
  static const char *N[4] = {"1", "2", "3", "4"}; int a = v[0] & 7, X[4], Y[4]; for (int i = 0; i < 4; i++) { X[i] = GX + 16 + AP[a][i][0] * 86; Y[i] = GYT + 142 - AP[a][i][1] * 44; }
  for (int i = 0; i < 4; i++) for (int m = 0; m < 4; m++) if (AM[a][i] >> m & 1) line(X[m] + 33, Y[m] + 28, X[i] + 33, Y[i], MIDC);
  for (int i = 0; i < 4; i++) { int out = i == 0 || AY[a] >> i & 1; uint32_t c = i == 0 ? CURC : out ? FXC : DIM; int hot = cc[INST] == 0 && cr[INST] == i + 1; box(X[i], Y[i], 68, 30, hot ? 0xFFFFFF : c); box(X[i] + 2, Y[i] + 2, 64, 26, BG); stext(X[i] + 5, Y[i] + 2, c == DIM ? TXT : c, "%s", N[i]); stext(X[i] + 27, Y[i] + 2, MIDC, "%.1f", b2f(1 + i, v[1 + i]));
    if (i == 3 && v[6]) stext(X[i] + 24, Y[i] - 24, HOT, "FB"); if (out) line(X[i] + 33, Y[i] + 30, X[i] + 33, Y[i] + 36, c); }
}
static void g_env(int y0, int h, const uint8_t *v, int a, int d, int s, int rl, float amt, uint32_t c, int hot) { /* time axis follows the knob positions, not seconds */
  int w[4] = {v[a] * 60 / 255 + 1, v[d] * 80 / 255 + 1, 50, v[rl] * 70 / 255 + 1}, x = GX + 5, base = y0 + h; float su = v[s] / 255.f, from = 0; int px = x, py = base;
  for (int k = 0; k < 4; k++) { float to = k == 0 ? 1 : k == 3 ? 0 : su; for (int i = 1; i <= w[k]; i++) { float t = (float)i / w[k], e = k == 0 ? t : 1 - expf(-4.6f * t), q = from + (to - from) * e; int ny = base - (int)(q * amt * h); line(px, py, x + i, ny, k == hot ? 0xFFFFFF : c); px = x + i; py = ny; } x += w[k]; from = to; }
}
static void g_filter(const uint8_t *v) {
  float fc = b2f(20, v[20]), k = 2 - 1.9f * b2f(21, v[21]), hp = b2f(26, v[26]), top = fc * exp2f(b2f(22, v[22]));
  for (int p = 1; p >= 0; p--) { float f0 = CLAMP(p ? top : fc, 20.f, 20000.f); int py = 0; for (int i = 0; i < GW - 8; i++) { float f = 20 * powf(1000.f, i / (float)(GW - 9)), w = f / f0, u = 1 - w * w, q = f / (hp + .01f);
      float m = 1 / sqrtf((u * u + k * k * w * w) * (u * u + 2.56f * w * w)) * (q / sqrtf(1 + q * q)); float db = 20 * log10f(m + 1e-6f) + 6; int y = CLAMP(GYT + 60 - (int)(db * 2.4f), GYT + 4, GYT + GH - 26); if (i) line(GX + 3 + i, py, GX + 4 + i, y, p ? 0x3A4A6B : CURC); py = y; } }
  stext(GX + 6, GYT + GH - 24, DIM, "20Hz"); stext(GX + 112, GYT + GH - 24, DIM, "630"); stext(GX + GW - 46, GYT + GH - 24, DIM, "20k");
}
static void g_lfo(const uint8_t *v) {
  for (int l = 0; l < 2; l++) { int y = GYT + 46 + l * 90, py = y; float rt = b2f(31 + l * 3, v[31 + l * 3]), dp = b2f(32 + l * 3, v[32 + l * 3]) / 4; if (v[33 + l * 3] == 0) dp = 0; uint32_t c = l ? FXC : CURC; box(GX + 4, y, GW - 8, 1, DIM);
    for (int i = 1; i < GW - 8; i++) { int ny = y - (int)(sinf(6.2832f * rt * 4 * i / (GW - 8)) * sqrtf(dp) * 30); line(GX + 3 + i, py, GX + 4 + i, ny, c); py = ny; } stext(GX + 6, y - 44, c, "LFO%d > %s", l + 1, LDST[CLAMP(v[33 + l * 3], 0, 4)]); }
  stext(GX + GW - 46, GYT + GH - 24, DIM, "4sec");
}
static void g_out(const uint8_t *v) {
  static const char *N[] = {"VOL", "CHORUS", "DELAY", "REVERB"}; static const char K[] = {37, 39, 40, 41};
  for (int i = 0; i < 4; i++) { int y = GYT + 12 + i * 32; stext(GX + 8, y, MIDC, "%s", N[i]); box(GX + 78, y + 8, 184, 8, BAND); box(GX + 78, y + 8, 184 * v[(int)K[i]] / 255, 8, i ? 0x2C6E8F : CURC); }
  int y = GYT + 148; stext(GX + 8, y, MIDC, "L"); stext(GX + GW - 20, y, MIDC, "R"); box(GX + 26, y + 11, GW - 56, 2, DIM); box(GX + 26 + (GW - 64) * v[38] / 255, y + 4, 8, 16, CURC);
}
/* two cycles of the real engine output at its brightest moment */
static float wv[GW]; static uint8_t wkey[65]; static int wsil;
static void wave_update(void) {
  static FmEngine W; static float o[2 * 1700]; static int init; if (init && !memcmp(wkey, S.inst[curIn], NP)) return; if (!init) { fm_init(&W); init = 1; } memcpy(wkey, S.inst[curIn], NP);
  FmPatch q; mkpatch(&q, curIn); q.cho = q.dly = q.rev = q.pan = q.pitchEnv = 0; q.vol = .8f; q.lfo[0].dst = q.lfo[1].dst = 0; q.env2.a = q.env34.a = q.amp.a = q.flt.a = 0; W.master = .5f;
  W.v[0].eAmp.st = 0; W.v[0].eAmp.v = 0; fm_voice_on(&W, 0, &q, 48, 1); fm_render(&W, o, 960 + 734); float m = 0; for (int i = 0; i < GW; i++) { float a = 960 + 733.f * i / GW; int k = (int)a; a -= k; wv[i] = o[2*k] * (1 - a) + o[2*k+2] * a; m = MAX(m, fabsf(wv[i])); }
  wsil = m < 1e-4f; if (!wsil) for (int i = 0; i < GW; i++) wv[i] /= m;
}
static void draw_inst(void) {
  const uint8_t *v = S.inst[curIn]; int g = cc[INST]; char b[48];
  for (int i = 0, x = 8; i < NPG; i++) { int w = (int)strlen(PGN[i]) * 16; if (selOn && hmode == 3 && i >= MIN(selC, g) && i <= MAX(selC, g)) box(x - 4, 60, w + 8, 24, SELC); if (i == g) box(x - 4, 60, w + 8, 24, CURC); text(x, 60, i == g ? BG : selOn && hmode == 3 && i >= MIN(selC, g) && i <= MAX(selC, g) ? 0xFFFFFF : DIM, PGN[i]); x += w + 28; }
  for (int i = 0; i < pgn(g); i++) { int k = PG[g][i], y = GYT + 2 + i * 34, cur = cr[INST] == i; if (cur) box(4, y - 3, 344, 30, BAND); stext(12, y, cur ? 0xFFFFFF : MIDC, "%s", LN[k]); sprintf(b, "%02X", v[k]); field(INST, i, g, 128, y + 1, TXT, b);
    if (k == 0) b[0] = 0; else valstr(b, k, v[k]); stext(174, y, cur ? TXT : MIDC, "%s", b); if (PR[k].ty != ENU) { float f = v[k] / 255.f; box(272, y + 9, 72, 5, cur ? DIM : BAND); if (PR[k].ty == BIP) { int z = (v[k] - 128) * 36 / 128; box(z < 0 ? 308 + z : 308, y + 9, abs(z) + 1, 5, cur ? CURC : 0x2C6E8F); } else box(272, y + 9, (int)(72 * f), 5, cur ? CURC : 0x2C6E8F); } }
  box(GX, GYT, GW, GH, 0x0B0D12); int h = cr[INST];
  if (g == 0) g_alg(v); else if (g == 1) { stext(GX + 6, GYT + 2, CURC, "2"); g_env(GYT + 10, 74, v, 9, 10, 11, 19, sqrtf(v[8] / 255.f), CURC, h == 1 ? 0 : h == 2 ? 1 : h == 3 ? 2 : -1); stext(GX + 6, GYT + 92, FXC, "3+4"); g_env(GYT + 100, 74, v, 13, 14, 15, 19, sqrtf(v[12] / 255.f), FXC, h == 5 ? 0 : h == 6 ? 1 : h == 7 ? 2 : -1); }
  else if (g == 2) g_env(GYT + 14, GH - 28, v, 16, 17, 18, 19, 1, CURC, h); else if (g == 3) g_filter(v); else if (g == 4) g_lfo(v); else g_out(v);
  wave_update(); int y0 = GYT + GH + 42, py = y0; box(GX, GYT + GH + 6, GW, 74, 0x0B0D12); box(GX, y0, GW, 1, BAND); if (!wsil) for (int i = 0; i < GW - 2; i++) { int y = y0 - (int)(wv[i] * 32); line(GX + i - (i > 0), i ? py : y, GX + i, y, PLAYC); py = y; }
  int k = PG[g][CLAMP(h, 0, pgn(g) - 1)]; box(0, 376, SCR_W, 58, BG); jtext(12, 378, TXT, JH[k][0]); jtext(12, 405, MIDC, JH[k][1]);
}
static void doll(int cx, int cy, int s) { /* the mascot, s = pixel size */
  for (int y = -12; y <= 30; y++) for (int x = -14; x <= 14; x++) { uint32_t c = 0, hair = 0x2A2026, wood = 0xF2D6A8; int ax = abs(x);
    if (y <= 11 && x * x * 100 / 169 + y * y * 100 / 144 <= 100) { c = wood; if (y < -6 || (y < -4 && ax > 3) || (y < 1 && ax > 9)) c = hair; if (y == -10 && ax < 5) c = HOT; if (y == 2 && ax >= 4 && ax <= 6) c = hair; if (y == 7 && ax <= 1) c = HOT; if (y == 4 && x == 0) c = 0xC99B66; }
    else if (y >= 9 && ax <= 8 + (y > 26)) { c = wood; if (y == 13 || y == 14 || y >= 27) c = HOT; int fy = y - 20, d = x * x + fy * fy; if (d <= 14) c = HOT; if (d <= 2) c = CURC; if (ax >= 5 && ax <= 7 && abs(fy) <= 1) c = PLAYC; }
    if (c) box(cx + x * s, cy + y * s, s, s, c); }
}
static void draw_files(void) {
  box(0, 0, SCR_W, SCR_H, BG); text(6, 2, CURC, "SONGS"); textf(118, 2, MIDC, "NOW: %s%s", cur, modified() ? "*" : ""); doll(560, 130, 4); jtext(505, 268, DIM, VERSION); int top = CLAMP(fsel - 7, 0, MAX(fn - 14, 0));
  if (!fn) text(20, 60, DIM, "NO SONG SAVED YET");
  for (int i = 0; i < 14 && i + top < fn; i++) { int k = i + top, y = 42 + i * 25, s = k == fsel; if (s) box(12, y, 440, 24, naming ? BAND : CURC);
    if (!(s && naming)) { text(20, y, s ? BG : !strcmp(FN[k], cur) ? PLAYC : TXT, FN[k]); continue; }
    box(19 + npos * 16, y, 18, 24, CURC); for (int q = 0; q < NLEN; q++) { char o[2] = {nbuf[q] == ' ' ? '.' : nbuf[q], 0}; text(20 + q * 16, y, q == npos ? BG : nbuf[q] == ' ' ? DIM : TXT, o); } }
  box(0, 400, SCR_W, 1, DIM); if (msgAt && plat_ms() - msgAt < 1600) text(6, 402, PLAYC, msg); else text(6, 402, MIDC, naming ? "PAD:CHOOSE LETTERS" : "A:LOAD  X:NEW  Y:DUPLICATE");
  text(6, 426, DIM, naming ? "A:OK  B:CANCEL  X:BLANK" : "SELECT:RENAME  R+X:DELETE"); if (!naming) text(6, 450, DIM, "B:BACK");
  if (ask) { box(110, 150, 420, 180, CURC); box(113, 153, 414, 174, BG); textf(140, 166, HOT, "%s NOT SAVED", cur); text(140, 206, TXT, "A   SAVE FIRST"); text(140, 242, HOT, "X   DISCARD CHANGES"); text(140, 278, MIDC, "B   BACK"); }
}
static void draw_export(void);
#include "perform.h"
static int mapbtn0(int r);
static void draw(void) {
  if (perf && !popup && !files && !expo) { perform_draw(); return; }
  char b[48]; box(0, 0, SCR_W, SCR_H, BG);
  for (int x = 0, o = scw, py = 28; x < SCR_W; x++) { int y = 28 - (int)(scope[(o + x) % 640] * 26); int a = MIN(y, py), z = MAX(y, py); box(x, a, 1, z - a + 1, 0x2C6E8F); py = y; }
  textf(6, 2, CURC, "%s", SN[scr]); if (scr == PROJ) textf(134, 2, TXT, "%s%s", cur, modified() ? "*" : ""); if (scr == CHAIN) textf(102, 2, TXT, "%02X", curCh); if (scr == PHRASE) textf(118, 2, TXT, "%02X", curPh); if (scr == INST) { textf(86, 2, TXT, "%02X", curIn); if (!iname) text(134, 2, TXT, S.iname[curIn]); else { box(133, 2, 7 * 16 + 2, 22, SELC); box(133 + npos * 16, 2, 18, 22, CURC); for (int i = 0; i < 7; i++) { char o[2] = {ibuf[i] == ' ' ? '.' : ibuf[i], 0}; text(134 + i * 16, 2, i == npos ? BG : ibuf[i] == ' ' ? DIM : TXT, o); } } }
  textf(426, 2, MIDC, "%dbpm", S.g[G_BPM]); textf(554, 2, plat_cpu > 80 ? HOT : DIM, "%3d%%", plat_cpu); 
  if (plat_astat[0]) text(176, 26, HOT, plat_astat); else if (stall && plat_ms() - stall > 1000) text(176, 26, HOT, "AUDIO STALLED"); else if (plat_xruns) textf(474, 26, HOT, "XRUN%4d", plat_xruns % 10000);
  if (mode) text(6, 26, PLAYC, mode == M_SONG ? "> SONG" : mode == M_CHAIN ? "> CHAIN" : "> PHRASE");
  int top = scr == SONG ? CLAMP(cr[SONG] - 8, 0, 48) : 0, wide = scr == SONG || scr == INST ? 632 : scr == PROJ ? 632 : 500;
  if (scr != INST && scr != PROJ) for (int i = 0; i < 16; i++) { if ((i + top) % 4 == 0) box(4, GY + i * RH, wide, RH, BAND); textf(6, GY + i * RH - 1, (i + top) % 4 ? DIM : MIDC, scr == SONG ? "%02X" : "%X", i + top); }
  if (scr == SONG) { for (int t = 0; t < NT; t++) { int x = 56 + t * 72; textf(x, GY - 24, muted[t] ? HOT : t == trk ? CURC : MIDC, muted[t] ? "M%d" : "T%d", t + 1);
      for (int i = 0; i < 16; i++) { int r = i + top, v = S.song[r][t]; if (v == E_) strcpy(b, "--"); else sprintf(b, "%02X", v); if (mode == M_SONG && T[t].on && T[t].srow == r) text(x - 16, GY + i * RH - 1, PLAYC, ">"); field(SONG, r, t, x, GY + i * RH, v == E_ ? DIM : TXT, b); } } }
  if (scr == CHAIN) { text(56, GY - 24, MIDC, "PH  TSP"); for (int i = 0; i < 16; i++) { int y = GY + i * RH, v = S.chain[curCh][i][0]; if (v == E_) strcpy(b, "--"); else sprintf(b, "%02X", v);
      if (mode >= M_CHAIN && T[trk].on && T[trk].chain == curCh && T[trk].crow == i) text(36, y - 1, PLAYC, ">"); field(CHAIN, i, 0, 56, y, v == E_ ? DIM : TXT, b); sprintf(b, "%+03d", (int8_t)S.chain[curCh][i][1]); field(CHAIN, i, 1, 120, y, S.chain[curCh][i][1] ? FXC : DIM, b); } }
  if (scr == PHRASE) { static const int X[7] = {44, 112, 164, 220, 276, 336, 392}; text(44, GY - 24, MIDC, "NTE"); text(112, GY - 24, MIDC, "VL"); text(164, GY - 24, MIDC, "IN"); text(220, GY - 24, MIDC, "FX1"); text(336, GY - 24, MIDC, "FX2");
    for (int i = 0; i < 16; i++) { Step *s = &S.ph[curPh][i]; int y = GY + i * RH; int on = 0; for (int t = 0; t < NT; t++) on |= mode && T[t].on && T[t].ph == curPh && T[t].row == i; if (on) { box(4, y, wide, RH, 0x21402F); text(24, y - 1, PLAYC, ">"); }
      notestr(b, s->note); field(PHRASE, i, 0, X[0], y, s->note == E_ ? DIM : s->note == OFF ? HOT : NOTEC, b);
      for (int c = 1; c < 7; c++) { int ty; uint8_t v = *cell(PHRASE, i, c, &ty); int e = empty(ty, v); uint32_t col = c < 3 ? MIDC : VALC; if (ty == T_FX) { strcpy(b, fxname(v)); col = FXC; } else { if (ty == T_FV) e = !(c == 4 ? s->fx[0] : s->fx[1]); if (e) strcpy(b, "--"); else sprintf(b, "%02X", v); } field(PHRASE, i, c, X[c], y, e ? DIM : col, b); } } }
  if (scr == INST) draw_inst();
  if (scr == PROJ) for (int i = 0; i < NG; i++) { int y = GY - 12 + i * 29; text(20, y - 1, MIDC, GP[i].nm); if (i == G_VIEW) strcpy(b, VIEWN[S.g[i] & 3]); else sprintf(b, "%3d", S.g[i]); field(PROJ, i, 0, 320, y, TXT, b); text(i == G_VIEW ? 432 : 384, y - 1, DIM, GP[i].unit); }
  if (scr == CHAIN || scr == PHRASE) for (int t = 0; t < NT; t++) { int y = GY + t * 42; float lv = E.v[t].eAmp.v * E.v[t].p.vol * E.v[t].vel; textf(516, y - 1, muted[t] ? HOT : t == trk ? CURC : DIM, "%d", t + 1); if (E.v[t].eAmp.st && lv > .002f) { notestr(b, CLAMP((int)E.v[t].note, 0, 119)); text(540, y - 1, TXT, b); } box(516, y + 24, 112, 5, BAND); box(516, y + 24, (int)(112 * CLAMP(lv * 1.3f, 0.f, 1.f)), 5, PLAYC); }
  if (scr == PROJ) { static char dg[64]; static uint32_t at; if (!dg[0] || plat_ms() - at > 1000) { plat_diag(dg, 64); at = plat_ms(); } text(20, 382, DIM, dg); text(20, 406, DIM, "X:RESET XRUN COUNT"); }
  /* footer: what the cursor is on */
  box(0, 434, SCR_W, 1, DIM); int ty = -1, r = cr[scr], c = cc[scr]; uint8_t *v = cell(scr, r, c, &ty);
  if (!selOn && !iname && msgAt && plat_ms() - msgAt < 1200) text(6, 436, PLAYC, msg);
  else if (selOn) { char w[24]; describe(w); textf(6, 436, FXC, "%s %s", hop == 2 ? "CLEAR" : "COPY", w); }
  else if (ty == T_PAR) text(6, 436, iname ? CURC : DIM, iname ? "PAD:LETTERS A:OK B:CANCEL X:BLANK" : "A+PAD:EDIT B+PAD:INST SEL:RENAME");
  else if (ty == T_FX || ty == T_FV) { Step *s = &S.ph[curPh][r]; int k = c > 4, fx = s->fx[k]; if (!fx) text(6, 436, DIM, "FX: PRESS A TO ADD"); else if (fxpar(fx) >= 0) { int q = fxpar(fx); valstr(b, q, s->fv[k]); char z[64]; snprintf(z, 64, "%s %s", LN[q], b); int x = jtext(6, 435, TXT, z) + 16; if (x + (int)strlen(JH[q][0]) * 10 <= 636) jtext(x, 435, MIDC, JH[q][0]); } else text(6, 436, TXT, XF[fx - XARP]); }
  else if (ty == T_INST && *v != E_) textf(6, 436, TXT, "INSTRUMENT %02X %s", *v, S.iname[*v & 31]);
  else text(6, 436, DIM, scr == PROJ ? "A+PAD:EDIT  R+B:COPY  R+A:PASTE" : scr == PHRASE ? "A+PAD:EDIT  R+B:COPY  R+A:PASTE" : "X:OPEN A+PAD:EDIT R+B:COPY R+A:PASTE");
  for (int i = 0; i < NS; i++) { static const char *n[] = {"PRJ", "SNG", "CHN", "PHR", "INS"}; text(6 + i * 64, 457, i == scr ? CURC : DIM, n[i]); } { static const char *BN[B_COUNT] = {"A","B","X","Y","L1","R1","L2","R2","SEL","START","MENU","UP","DOWN","LEFT","RIGHT"}; /* shows what is held: proves the buttons arrive */
    b[0] = 0; for (int i = 0; i < B_COUNT; i++) if (held >> i & 1 && strlen(b) < 12) { if (b[0]) strcat(b, "+"); strcat(b, BN[i]); }
    if (b[0]) text(632 - (int)strlen(b) * 16, 457, PLAYC, b); else if (lastraw >= 0 && mapbtn0(lastraw) < 0) textf(504, 457, HOT, "KEY %X", lastraw); else text(516, 457, DIM, "R2:HELP"); }
  if (help) { box(8, 8, 624, 464, CURC); box(11, 11, 618, 458, BG); for (int i = 0; i < (int)(sizeof HELP / sizeof *HELP); i++) jtext(20, 18 + i * 28, i == 0 ? CURC : i < 6 ? FXC : TXT, HELP[i]); }
  if (files) draw_files();
  if (popup) { int m = modified(); static const char *K[] = {"A", "START", "Y", "SELECT", "X", "B"}, *V[] = {"SAVE", "SAVE + EXIT", "SONGS", "EXPORT WAV", "EXIT", "BACK"}; box(110, 110, 420, 266, CURC); box(113, 113, 414, 260, BG);
    for (int i = 0; i < 6; i++) { uint32_t c = i == 4 && m ? HOT : i == 2 || i == 3 ? FXC : i == 5 ? MIDC : TXT; text(140, 124 + i * 41, c, K[i]); text(256, 124 + i * 41, c, i == 4 && m ? "EXIT, NO SAVE" : V[i]); } }
  if (expo) draw_export();
}
/* ---------- buttons: check once, teach if the numbering is different ---------- */
static int getbtn(int ms) { uint32_t t = plat_ms(); int r, d; while (!plat_quit && plat_ms() - t < (uint32_t)ms) { while (plat_event(&r, &d)) if (d) return r; usleep(5000); } return -1; }
static void setup_keys(void) {
  static const char *N[B_COUNT] = {"A", "B", "X", "Y", "L1", "R1", "L2", "R2", "SELECT", "START", "MENU", "UP", "DOWN", "LEFT", "RIGHT"};
  FILE *f = fopen("keys2.cfg", "r"); int n = 0; if (f) { while (n < B_COUNT && fscanf(f, "%d", &keymap[n]) == 1) n++; fclose(f); } if (n == B_COUNT) return;
  for (int i = 0; i < B_COUNT; i++) keymap[i] = -1; 
  box(0, 0, SCR_W, SCR_H, BG); doll(320, 90, 5); text(200, 290, CURC, "KOKESHI TRACKER"); text(256, 350, TXT, "PRESS A"); jtext(245, 412, MIDC, "by Yuta Komatsu"); jtext(270, 440, DIM, VERSION); plat_present(); int r = -1; while (r < 0 && !plat_quit) r = getbtn(1000); if (plat_quit) return;
  plat_log("first button raw %d", r);
  if (plat_default_map(r) == B_A) { keymap[0] = -2; } else { keymap[0] = r;
    for (int i = 1; i < B_COUNT && !plat_quit; i++) { box(0, 0, SCR_W, SCR_H, BG); text(120, 120, CURC, "BUTTON SETUP"); textf(120, 200, TXT, "PRESS  %s", N[i]); text(120, 260, DIM, "(WAIT 6 SEC TO SKIP)"); plat_present(); keymap[i] = getbtn(6000); plat_log("%s raw %d", N[i], keymap[i]); } }
  f = fopen("keys2.cfg", "w"); if (f) { for (int i = 0; i < B_COUNT; i++) fprintf(f, "%d ", keymap[i]); fclose(f); }
}
static int mapbtn0(int r) { if (keymap[0] == -2 || r == 0x106C || r == 0x106D || r == 0x1072 || r == 0x1073) return plat_default_map(r); for (int i = 0; i < B_COUNT; i++) if (keymap[i] == r) return i; return -1; }
static void boot_song(void) { /* last song, else the first one, else a song from before the program was renamed, else the demo */
  mkdir("songs", 0755); scan(); char n[32] = ""; FILE *f = fopen("last.cfg", "r"); if (f) { if (fscanf(f, "%12s", n) != 1) n[0] = 0; fclose(f); }
  if (n[0] && !song_read(fpath(n))) { snprintf(cur, sizeof cur, "%.12s", n); return; } for (int i = 0; i < fn; i++) if (!song_read(fpath(FN[i]))) { strcpy(cur, FN[i]); return; }
  if (!song_read("../FMTracker/song.fmt")) { strcpy(cur, "SONG01"); int e = song_write(fpath(cur)); plat_log("imported the old FMTracker song: %s", e ? "not saved" : "ok"); if (!e) remember_song(); say("OLD SONG IMPORTED"); return; }
  plat_log("demo song"); song_new(1);
}
static int lastraw;
static int mapbtn(int r) { lastraw = r; dirty = 1; return mapbtn0(r); }
/* ---------- WAV export: wav/NAME_01.wav, or one file per track ---------- */
static char xres[3][40]; static int xfrom, xsteps;
static void export_range(void) { /* the block of song rows around the cursor, played once */
  xfrom = cr[SONG]; xsteps = 0; while (xfrom > 0 && rowlen(xfrom - 1) && rowlen(xfrom)) xfrom--; for (int q = xfrom; q < 64 && rowlen(q); q++) xsteps += rowlen(q) * 16;
}
static void draw_export(void) {
  box(80, 110, 480, 250, CURC); box(83, 113, 474, 244, BG); text(110, 124, CURC, "EXPORT WAV");
  if (expo == 2) { for (int i = 0; i < 3; i++) text(110, 170 + i * 36, i ? TXT : PLAYC, xres[i]); text(110, 316, MIDC, "B   BACK"); return; }
  export_range(); if (!xsteps) { text(110, 180, HOT, "NO SONG AT THE CURSOR"); text(110, 316, MIDC, "B   BACK"); return; }
  int s = (int)(xsteps * 15.f / S.g[G_BPM]); textf(110, 160, MIDC, "ROW %02X - END  %d:%02d", xfrom, s / 60, s % 60); text(110, 210, TXT, "A   STEREO MIX"); text(110, 250, TXT, "Y   ONE FILE PER TRACK"); text(110, 316, MIDC, "B   BACK");
}
static void put32(uint8_t *b, uint32_t v) { for (int i = 0; i < 4; i++) b[i] = v >> (8 * i); }
static void wavhead(FILE *f, uint32_t frames) { /* 24 bit stereo */
  uint8_t h[44]; memcpy(h, "RIFF....WAVEfmt ", 16); uint32_t d = frames * 6, sr = (uint32_t)fm_sr; put32(h + 4, 36 + d); put32(h + 16, 16); put32(h + 20, 1 | 2 << 16); put32(h + 24, sr); put32(h + 28, sr * 6); put32(h + 32, 6 | 24 << 16); memcpy(h + 36, "data", 4); put32(h + 40, d); fwrite(h, 1, 44, f);
}
static int xpoll(int part, int parts, float done, const char *name) { /* progress screen, 1 = cancelled */
  static uint32_t at; int q, d, stop = plat_quit != 0; while (plat_event(&q, &d)) { int b = mapbtn(q); if (b < 0 || b >= B_COUNT) continue; if (d) { held |= 1 << b; if (b == B_B || b == B_MENU) stop = 1; } else held &= ~(1 << b); }
  uint32_t t = plat_ms(); if (t - at < 60) return stop; at = t; float pr = (part + CLAMP(done, 0.f, 1.f)) / parts, a = t * .0073f;
  box(0, 0, SCR_W, SCR_H, BG); doll(320 + (int)(sinf(a) * 14), 110 - (int)(fabsf(sinf(a)) * 16), 5); textf(140, 292, CURC, "EXPORTING %3d%%", (int)(pr * 100)); box(140, 326, 360, 14, BAND); box(140, 326, (int)(360 * pr), 14, CURC); text(140, 352, MIDC, name); text(140, 420, DIM, "B:CANCEL"); plat_present(); return stop;
}
static int export_file(const char *path, int trk1, int part, int parts) { /* trk1: -1 = mix, else a single track. 0 ok, 1 cancelled, 2 write error */
  static float f[2 * 1024]; static uint8_t o[6 * 1024]; FILE *w = fopen(path, "wb"); if (!w) return 2; setvbuf(w, 0, _IOFBF, 1 << 16); wavhead(w, 0);
  float sr = fm_sr; int keep[NT]; for (int i = 0; i < NT; i++) { keep[i] = muted[i]; if (trk1 >= 0) muted[i] = i != trk1; }
  fm_init(&E); fm_sr = sr; E.clean = trk1 >= 0; Cmd c = {C_PLAY, M_SONG, 0, xfrom, 0}; docmd(&c); once = 1; uint32_t n = 0; int quiet = 0, tail = 0, err = 0;
  while (!err) { mixdown(f, 1024); float pk = 0;
    for (int i = 0; i < 2048; i++) { float v = f[i]; if (v > 1) v = 1; if (v < -1) v = -1; pk = MAX(pk, fabsf(v)); int q = (int)(v * 8388607.f); o[3*i] = q; o[3*i+1] = q >> 8; o[3*i+2] = q >> 16; }
    if (fwrite(o, 6, 1024, w) != 1024) err = 2; n += 1024; if (ended) { tail += 1024; quiet = pk < 1e-4f ? quiet + 1024 : 0; if (quiet > sr * .25f || tail > sr * 15) break; }
    if (xpoll(part, parts, (float)steps / (xsteps + 24), strrchr(path, '/') + 1)) err = err ? err : 1; }
  once = ended = 0; mode = M_STOP; E.clean = 0; for (int i = 0; i < NT; i++) muted[i] = keep[i]; if (!err) { if (fseek(w, 0, SEEK_SET)) err = 2; wavhead(w, n); } if (fflush(w) || ferror(w)) err = err ? err : 2; if (fclose(w)) err = err ? err : 2; if (err) unlink(path); return err;
}
static int xgo; /* the export reads the buttons itself, so it is started by the main loop, not from inside a key press */
static void export_press(int b) { if (b == B_B || b == B_MENU) expo = 0; else if (expo == 1 && (b == B_A || b == B_Y)) { export_range(); if (xsteps) xgo = b + 1; } }
static void export_run(int b) {
  stop_wait(); xack = 0; xreq = 1; for (int i = 0; i < 60 && !xack; i++) usleep(5000); mkdir("wav", 0755);
  char p0[64], p1[72]; struct stat st; int k = 1, err = 0, made = 0, use[NT] = {0}, parts = 0; /* first free number, for the mix and the tracks alike */
  for (; k < 100; k++) { int hit = 0; snprintf(p0, 64, "wav/%s_%02d", cur, k); for (int i = 0; i <= NT; i++) { if (i) snprintf(p1, 72, "%s_T%d.wav", p0, i); else snprintf(p1, 72, "%s.wav", p0); hit |= !stat(p1, &st); } if (!hit) break; }
  if (b == B_A) { snprintf(p1, 72, "%s.wav", p0); err = export_file(p1, -1, 0, 1); made = !err; }
  else { for (int i = 0; i < NT; i++) { for (int q = xfrom; q < 64 && rowlen(q); q++) use[i] |= clen(S.song[q][i]) > 0; parts += use[i]; } for (int i = 0; i < NT && !err; i++) if (use[i]) { snprintf(p1, 72, "%s_T%d.wav", p0, i + 1); err = export_file(p1, i, made, parts); made += !err; }
    if (err) for (int i = 0; i < NT; i++) { snprintf(p1, 72, "%s_T%d.wav", p0, i + 1); unlink(p1); } }
  float sr = fm_sr; fm_init(&E); fm_sr = sr; sync(); __sync_synchronize(); xreq = 0; dirty = 1; expo = 2; xres[1][0] = xres[2][0] = 0;
  if (err) { snprintf(xres[0], 40, "%s", err == 1 ? "CANCELLED" : "WRITE ERROR"); if (err == 2) snprintf(xres[1], 40, "IS THE SD CARD FULL?"); } else { snprintf(xres[0], 40, "DONE: %d FILE%s", made, made > 1 ? "S" : ""); snprintf(xres[1], 40, "Kokeshi/wav/"); if (b == B_A) snprintf(xres[2], 40, "%.20s.wav", p0 + 4); else snprintf(xres[2], 40, "%.20s_T1..T8", p0 + 4); }
}
int main(int argc, char **argv) {
  tabinit(); { static const FmPatch I = {.alg=7,.ratio={1,1,1,1},.env2={0,.3f,.5f,.1f},.env34={0,.3f,.5f,.1f},.amp={.003f,.3f,.8f,.1f},.flt={0,.3f,0,.1f},.cutoff=20000,.vol=.45f};
    for (int i = 0; i < NP; i++) initp[i] = f2b(i, PR[i].ty == ENU ? (float)*(const int *)((const char *)&I + PR[i].off) : *(const float *)((const char *)&I + PR[i].off)); }
  if (argc > 1 && !strcmp(argv[1], "-bench")) { /* demo song, as fast as possible */
    song_new(1); fm_init(&E); cmd(C_PLAY, M_SONG, 0, argc > 2 ? atoi(argv[2]) : 2, 0); static int16_t o[512]; uint32_t t = plat_ms(); FILE *f = argc > 3 ? fopen(argv[3], "wb") : 0;
    int seen = -1, sec = argc > 4 ? atoi(argv[4]) : 20; for (int i = 0; i < 48000 * sec / 256; i++) { audio(o, 256); int st = gr << 8; for (int k = 0; k < NT; k++) st |= T[k].on << k; if (sec != 20 && st != seen) { seen = st; printf("%5.1fs row %02X tracks", i * 256 / 48000., gr); for (int k = 0; k < NT; k++) printf(" %s", T[k].on ? (char[]){'T', '1' + k, 0} : "--"); puts(""); } if (f) fwrite(o, 4, 256, f); } if (f) fclose(f); printf("%d s rendered in %u ms\n", sec, plat_ms() - t); return 0; }
  if (argc > 1 && !strcmp(argv[1], "-version")) { puts(VERSION); return 0; }
  if (plat_video()) { plat_close(); return 1; }
  plat_log("Kokeshi Tracker " VERSION);
  plat_input(); setup_keys(); boot_song(); buf_load();
  fm_init(&E); plat_audio(S.g[G_BUF] * 64, audio); song_opened();
  uint32_t rept = 0, next = 0, anim = 0; int repb = -1;
  while (!plat_quit) { int r, d; uint32_t t = plat_ms();
    while (plat_event(&r, &d)) { int b = mapbtn(r); if (b < 0) continue; if (b >= B_COUNT) { static uint32_t at; static int src; /* js0 and event may both report it */ int ev = r >= 0x1000; if (d && !(src && ev != src - 1 && t - at < 2000)) { src = ev + 1; at = t; volume(b == B_VUP ? 1 : -1); } continue; } if (d) { press(b, 0); held |= 1 << b; if (b >= B_UP) { repb = b; rept = t + S.g[G_KDELAY]; } } else { held &= ~(1 << b); release(b); if (b == repb) repb = -1; } }
    if (xgo) { int b = xgo - 1; xgo = 0; repb = -1; export_run(b); }
    if (repb >= 0 && (int32_t)(t - rept) >= 0) { press(repb, 1); rept = t + S.g[G_KRATE]; }
    { static int bt; if (bt != plat_beat) { bt = plat_beat; stall = t; } }
    if ((int32_t)(t - next) >= 0) { static int was; int busy = 0; for (int i = 0; i < NT; i++) busy |= E.v[i].eAmp.st; busy |= mode || (perf && t - pact < 2500) || (msgAt && t - msgAt < 1400); if (dirty || ((busy || was || t - stall > 500) && (int32_t)(t - anim) >= 0)) { dirty = 0; anim = t + 32; was = busy; plat_drawing(1); draw(); plat_present(); } next = t + 16; }
    usleep(2000); }
  if (plat_quit == 1 && modified()) song_write(fpath(cur)); /* killed by the system: keep the work */
  buf_save(); plat_close(); return 0;
}
