/* Kokeshi Tracker - Copyright (c) 2027 Yuta Komatsu - MIT License, see LICENSE */
#include "fm.h"
#include <math.h>
#include <string.h>
#define TAU 6.28318530718f
#define CTL 16                       /* control-rate divider */
float fm_sr = 48000.f;
static float sintab[2049], thtab[2050]; static int ready;
static inline float th(float x) {    /* tanh by table: libm version is slow on Cortex-A9 */
  float a = fabsf(x) * 256.f; if (a >= 2047.f) return x < 0 ? -1.f : 1.f;
  int i = (int)a; a = thtab[i] + (thtab[i+1] - thtab[i]) * (a - i); return x < 0 ? -a : a;
}
static inline float sn(float ph) {   /* ph in turns, any sign */
  float x = (ph - floorf(ph)) * 2048.f; int i = (int)x; if (i > 2047) i = 2047;
  return sintab[i] + (sintab[i+1] - sintab[i]) * (x - i);
}
/* operators are evaluated 4,3,2,1 (index 3..0). bit n of mod[op] = index n modulates it; x, y = carriers of output 1 and 2 */
static const struct { unsigned char mod[4], x, y; } ALG[8] = {
  {{2,4,8,0},1,2}, {{6,0,8,0},1,4}, {{2,0,8,0},1,4}, {{14,0,0,0},1,4},
  {{4,0,8,0},1,2}, {{8,8,8,0},1,6}, {{4,4,8,0},1,2}, {{2,0,0,0},1,12}};
static inline float coef(float sec) { return sec < .0005f ? 1.f : 1.f - expf(-4.6f / (sec * FM_SR)); }
typedef struct { float a, d, r; } EC;
static inline float env(FmEnvState *e, const FmAdsr *p, const EC *c) {
  if (e->st == 1) { e->v += c->a * (1.02f - e->v); if (e->v >= 1.f) { e->v = 1.f; e->st = 2; } }
  else if (e->st == 2) { e->v += c->d * (p->s - e->v); if (p->s <= 0 && e->v < 1e-5f) { e->v = 0; e->st = 0; } }
  else if (e->st == 3) { e->v += c->r * (0.f - e->v); if (e->v < 1e-5f) { e->v = 0; e->st = 0; } }
  return e->v;
}
void fm_init(FmEngine *e) {
  if (!ready) { for (int i = 0; i <= 2048; i++) sintab[i] = sinf(TAU * i / 2048.f); for (int i = 0; i < 2050; i++) thtab[i] = tanhf(i / 256.f); ready = 1; }
  memset(e, 0, sizeof *e);
  e->extra = FM_VOICES - FM_TRACKS; e->delayTime = .375f; e->delayFb = .45f; e->revDecay = 3.f; e->master = .5f;
  for (int i = 0; i < FM_VOICES; i++) { e->v[i].rng = 7919u * (i + 1); e->v[i].gain = 1; e->own[i] = i < FM_TRACKS ? i : -1; }
}
const struct FmChord fm_chords[FM_CHORDS] = {{"OFF",0,{0}},{"OCTAVE",1,{12}},{"FIFTH",1,{7}},{"FIFTH+OCT",2,{7,12}},{"MAJOR",2,{4,7}},{"MINOR",2,{3,7}},{"SUS2",2,{2,7}},{"SUS4",2,{5,7}},{"DIM",2,{3,6}},{"AUG",2,{4,8}},
 {"MAJ7",3,{4,7,11}},{"MIN7",3,{3,7,10}},{"7",3,{4,7,10}},{"MIN7B5",3,{3,6,10}},{"6",3,{4,7,9}},{"MIN6",3,{3,7,9}},{"ADD9",3,{4,7,14}},{"MIN ADD9",3,{3,7,14}},{"MAJ9",3,{4,11,14}},{"MIN9",3,{3,10,14}},{"7SUS4",3,{5,7,10}},
 {"MAJ7 OPEN",3,{7,11,16}},{"MIN7 OPEN",3,{7,10,15}},{"MIN11",3,{10,15,17}},{"QUARTAL",3,{5,10,15}}};
void fm_voice_on(FmEngine *e, int t, const FmPatch *p, float n, float vel) {
  FmVoice *v = &e->v[t];
  if (v->eAmp.st == 0) { memset(v->ph, 0, sizeof v->ph); v->s1 = v->s2 = v->t1 = v->t2 = v->h1 = 0; v->out3[0] = v->out3[1] = 0; }
  v->p = *p; v->note = n; v->vel = vel; v->pe = 1; v->tick = 0;
  v->eA.st = v->eB.st = v->eAmp.st = v->eF.st = 1; v->eA.v = v->eB.v = v->eF.v = 0; /* amp keeps level: no click */
}
static void voice_off(FmVoice *v);
void fm_note_on(FmEngine *e, int t, const FmPatch *p, float n, float vel) {
  const struct FmChord *c = &fm_chords[p->chord < 0 || p->chord >= FM_CHORDS ? 0 : p->chord]; int used[FM_VOICES] = {0}, got = 0, slot[3];
  const int top = FM_TRACKS + e->extra;
  for (int k = 0; k < c->n; k++) { int b = -1; /* a voice this track already has, else a silent one, else the quietest one that is fading out */
    for (int i = FM_TRACKS; i < top && b < 0; i++) if (!used[i] && e->own[i] == t) b = i;
    for (int i = FM_TRACKS; i < top && b < 0; i++) if (!used[i] && !e->v[i].eAmp.st) b = i;
    if (b < 0) for (int i = FM_TRACKS; i < top; i++) if (!used[i] && e->v[i].eAmp.st == 3 && (b < 0 || e->v[i].eAmp.v < e->v[b].eAmp.v)) b = i;
    if (b < 0) break; used[b] = 1; slot[got++] = b; }
  for (int i = FM_TRACKS; i < FM_VOICES; i++) if (!used[i] && e->own[i] == t) { voice_off(&e->v[i]); e->own[i] = -1; }
  float g = got ? 1.f / sqrtf(1.f + got * .8f) : 1.f; fm_voice_on(e, t, p, n, vel); e->v[t].gain = g;
  for (int k = 0; k < got; k++) { int i = slot[k]; fm_voice_on(e, i, p, n + c->iv[k], vel); e->v[i].gain = g; e->own[i] = t; e->off[i] = c->iv[k]; }
}
void fm_note_off(FmEngine *e, int t) { for (int i = 0; i < FM_VOICES; i++) if (e->own[i] == t) voice_off(&e->v[i]); }
static void voice_off(FmVoice *v) {
  FmEnvState *s[4] = {&v->eA, &v->eB, &v->eAmp, &v->eF};
  for (int i = 0; i < 4; i++) if (s[i]->st) s[i]->st = 3;
}
static void control(FmVoice *v) {
  FmPatch *p = &v->p; float pit = 0, mod = 0, cut = 0, pan = p->pan;
  for (int i = 0; i < 2; i++) {
    float l = sn(v->lp[i]) * p->lfo[i].depth; v->lp[i] += p->lfo[i].rate * CTL / FM_SR; v->lp[i] -= floorf(v->lp[i]);
    switch (p->lfo[i].dst) { case FM_LFO_PITCH: pit += l; break; case FM_LFO_MOD: mod += l; break;
      case FM_LFO_CUTOFF: cut += l; break; case FM_LFO_PAN: pan += l; break; }
  }
  pit += p->pitchEnv * v->pe; v->pe *= expf(-4.6f * CTL / ((p->pitchDec + .001f) * FM_SR));
  float f = 440.f * exp2f((v->note + pit - 69.f) / 12.f);
  static const float sp[4] = {0, 1, -1, .6f};
  for (int i = 0; i < 4; i++) v->inc[i] = f * p->ratio[i] * exp2f(p->detune * sp[i] / 1200.f) / FM_SR;
  /* darken modulation on high notes: keeps aliasing down, as on real instruments */
  float ks = exp2f(-(v->note - 60.f) / 36.f); if (ks > 1.3f) ks = 1.3f;
  v->modk = ks * (1.f + mod) * (.55f + .45f * v->vel);
  float fc = p->cutoff * exp2f(p->fltEnv * v->eF.v + cut + (v->note - 60.f) / 36.f);
  if (fc < 20) fc = 20; if (fc > 20000) fc = 20000;
  v->g = tanf(3.14159265f * fc / FM_SR); v->k = 2.f - 1.9f * p->res;
  v->hpA = 1.f - expf(-TAU * p->hp / FM_SR);
  if (pan < -1) pan = -1; if (pan > 1) pan = 1;
  float a = (pan + 1.f) * .125f; v->gl = sn(a + .25f) * p->vol * v->vel * v->gain; v->gr = sn(a) * p->vol * v->vel * v->gain;
}
static void chorus(FmEngine *e, float in, float *l, float *r) {
  e->cb[0][e->cw] = in; e->cp += .55f / FM_SR; if (e->cp >= 1) e->cp -= 1;
  for (int c = 0; c < 2; c++) {
    float d = 620.f + 210.f * sn(e->cp + c * .25f); int i = (int)d; float f = d - i;
    float y = e->cb[0][(e->cw - i) & 4095] * (1 - f) + e->cb[0][(e->cw - i - 1) & 4095] * f;
    if (c) *r = y; else *l = y;
  }
  e->cw = (e->cw + 1) & 4095;
}
void fm_render(FmEngine *e, float *out, int n) {
  static const int RL[8] = {1559, 1907, 2371, 2903, 3461, 4201, 5077, 6311};
  float rg[8]; for (int i = 0; i < 8; i++) rg[i] = powf(10.f, -3.f * RL[i] / (e->revDecay * FM_SR));
  int dn = (int)(e->delayTime * FM_SR); if (dn > 95999) dn = 95999; if (dn < 1) dn = 1;
  enum { BK = 64 };
  while (n > 0) {
    int m = n < BK ? n : BK; float L[BK] = {0}, R[BK] = {0}, sc[BK] = {0}, sd[BK] = {0}, sr[BK] = {0};
    for (int t = 0; t < FM_VOICES; t++) {
      FmVoice *v = &e->v[t]; if (!v->eAmp.st) continue; FmPatch *p = &v->p;
      const FmAdsr *ad[4] = {&p->env2, &p->env34, &p->amp, &p->flt}; EC c[4];
      for (int i = 0; i < 4; i++) { c[i].a = coef(ad[i]->a); c[i].d = coef(ad[i]->d); c[i].r = coef(ad[i]->r); }
      float dg = 1.f + p->drive * 7.f, dn2 = 1.f / tanhf(dg * .7f) * .7f;
      for (int s = 0; s < m; s++) {
        if (v->tick-- <= 0) { control(v); v->tick = CTL - 1; }
        float lv[4]; float ea = env(&v->eA, &p->env2, &c[0]), eb = env(&v->eB, &p->env34, &c[1]);
        float am = env(&v->eAmp, &p->amp, &c[2]); env(&v->eF, &p->flt, &c[3]);
        lv[0] = 1; lv[1] = ea; lv[2] = eb; lv[3] = eb;
        float o[4]; const unsigned char *M = ALG[p->alg & 7].mod;
        for (int i = 3; i >= 0; i--) {
          float pm = 0;
          for (int q = i + 1; q < 4; q++) if (M[i] >> q & 1) pm += o[q] * (q == 1 ? p->lv2 : p->lv34);
          pm *= v->modk; if (i == 3) pm += p->fb * .5f * (v->out3[0] + v->out3[1]);
          v->ph[i] += v->inc[i]; v->ph[i] -= (int)v->ph[i];
          o[i] = sn(v->ph[i] + pm * (1.f / TAU)) ; if (i == 3) { v->out3[1] = v->out3[0]; v->out3[0] = o[3]; }
          o[i] *= lv[i];
        }
        float y = 0; for (int i = 1; i < 4; i++) if (ALG[p->alg & 7].y >> i & 1) y += o[i];
        float x = o[0] * (1 - p->mix) + y * p->mix;
        if (p->noise > 0) { v->rng = v->rng * 1664525u + 1013904223u; x = x * (1 - p->noise) + ((int)v->rng * 4.656613e-10f) * p->noise; }
        x *= am; if (p->drive > 0) x = th(x * dg) * dn2;
        /* two TPT state variable low-passes = 24 dB/oct */
        float g = v->g, k = v->k, a1 = 1.f / (1.f + g * (g + k));
        float b = a1 * (v->s1 + g * (x - v->s2)), l = v->s2 + g * b; v->s1 = 2*b - v->s1; v->s2 = 2*l - v->s2;
        float a2 = 1.f / (1.f + g * (g + 1.6f));
        b = a2 * (v->t1 + g * (l - v->t2)); l = v->t2 + g * b; v->t1 = 2*b - v->t1; v->t2 = 2*l - v->t2;
        v->h1 += v->hpA * (l - v->h1); l -= v->h1;
        float xl = l * v->gl, xr = l * v->gr, mo = (xl + xr) * .7f;
        L[s] += xl; R[s] += xr; sc[s] += mo * p->cho; sd[s] += mo * p->dly; sr[s] += mo * p->rev;
      }
    }
    for (int s = 0; s < m; s++) {
      float cl, cr; chorus(e, sc[s], &cl, &cr);
      int ri = e->dw - dn; if (ri < 0) ri += 96000;
      float dl = e->db[0][ri], dr = e->db[1][ri];
      e->df[0] += .28f * (dl - e->df[0]); e->df[1] += .28f * (dr - e->df[1]);
      e->db[0][e->dw] = sd[s] + e->df[1] * e->delayFb + 1e-18f; e->db[1][e->dw] = e->df[0]; /* ping-pong */
      if (++e->dw >= 96000) e->dw = 0;
      /* 8 line feedback delay network, Householder matrix, slowly modulated */
      float in = sr[s] + (dl + dr) * .2f + (cl + cr) * .15f, q[8], sum = 0;
      e->rp += .31f / FM_SR; if (e->rp >= 1) e->rp -= 1; float md = (sn(e->rp) + 1.f) * 9.f; int mi = (int)md; float mf = md - mi;
      for (int i = 0; i < 8; i++) {
        float y;
        if (i < 2) y = e->rb[i][(e->rw - RL[i] - mi) & 8191] * (1 - mf) + e->rb[i][(e->rw - RL[i] - mi - 1) & 8191] * mf;
        else y = e->rb[i][(e->rw - RL[i]) & 8191];
        e->rf[i] += .42f * (y - e->rf[i]); q[i] = e->rf[i] * rg[i]; sum += q[i];
      }
      for (int i = 0; i < 8; i++) e->rb[i][e->rw] = q[i] - sum * .25f + (i & 1 ? -in : in) * .35f + 1e-18f;
      e->rw = (e->rw + 1) & 8191;
      float l = L[s] + cl + dl + (q[0] - q[3] + q[4] - q[7]) * .8f, r = R[s] + cr + dr + (q[1] - q[2] + q[5] - q[6]) * .8f;
      l *= e->master; r *= e->master; out[2*s] = e->clean ? l : th(l); out[2*s+1] = e->clean ? r : th(r);
    }
    out += 2 * m; n -= m;
  }
}
