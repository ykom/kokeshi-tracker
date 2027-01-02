/* Kokeshi Tracker - Copyright (c) 2027 Yuta Komatsu - MIT License, see LICENSE */
/* The performance screen: four ways to watch the music. Part of tracker.c.
 * Everything drawn comes from the real voices. Time is measured in ticks, so the ink stays when the music stops.
 * Geometry, paper and grain are computed once per view; a frame is then mostly table lookups. */
#define NVIEW 4
#define TPH 96                       /* ticks per phrase */
static const char *VIEWN[NVIEW] = {"ROKURO", "EMAKI", "YAMA", "YORU"};
static int perf; static uint32_t pact; static int ptext = 1, pview = -1;
enum { PAPER = 0xEFE7D8, SUMI = 0x24211F, SHU = 0xC2352B, NIGHT = 0x0D111C, KINARI = 0xE9E1CF, HOMURA = 0xFF5E3A };
static uint32_t pbg[SCR_H][SCR_W], ink, red; static uint8_t grn[256][256]; static float ptick; static uint32_t prd;
/* ---- small helpers ---- */
static inline void mixc(uint32_t *d, uint32_t c, int a) { uint32_t q = *d; uint32_t rb = ((q & 0xFF00FF) * (256 - a) + (c & 0xFF00FF) * a) >> 8 & 0xFF00FF, g = ((q & 0xFF00) * (256 - a) + (c & 0xFF00) * a) >> 8 & 0xFF00; *d = rb | g; }
static inline void ppx(int x, int y, uint32_t c, int a) { if ((unsigned)x < SCR_W && (unsigned)y < SCR_H && a > 0) mixc(&fb[y][x], c, a > 256 ? 256 : a); }
static float hsh(int x, int y) { unsigned h = x * 374761393u + y * 668265263u; h = (h ^ h >> 13) * 1274126177u; return ((h ^ h >> 16) & 65535) / 65535.f; }
static float vnoise(float x, float y) { int i = (int)floorf(x), j = (int)floorf(y); float u = x - i, v = y - j; u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v); return (hsh(i, j) * (1 - u) + hsh(i + 1, j) * u) * (1 - v) + (hsh(i, j + 1) * (1 - u) + hsh(i + 1, j + 1) * u) * v; }
static void pline(float x0, float y0, float x1, float y1, float w, uint32_t c, int a) {
  float dx = x1 - x0, dy = y1 - y0, L = dx * dx + dy * dy + 1e-6f; int steep = fabsf(dy) > fabsf(dx); float m = steep ? dx / (dy ? dy : 1) : dy / (dx ? dx : 1), nw = sqrtf(1 + m * m); (void)L;
  if (steep) { if (y0 > y1) { float t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; } for (int y = (int)y0; y <= (int)y1; y++) { float cx = x0 + (y - y0) * m; for (int x = (int)(cx - w * nw - 1); x <= (int)(cx + w * nw + 1); x++) { float d = fabsf(x - cx) / nw, k = w - d + .5f; if (k > 0) ppx(x, y, c, (int)(a * MIN(k, 1.f))); } } }
  else { if (x0 > x1) { float t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; } for (int x = (int)x0; x <= (int)x1; x++) { float cy = y0 + (x - x0) * m; for (int y = (int)(cy - w * nw - 1); y <= (int)(cy + w * nw + 1); y++) { float d = fabsf(y - cy) / nw, k = w - d + .5f; if (k > 0) ppx(x, y, c, (int)(a * MIN(k, 1.f))); } } }
}
static void ptxt(int x, int y, uint32_t c, int al, const char *s) { for (; *s; s++, x += 7) if (*s > 32 && *s < 127) { const uint8_t *g = TF[*s - 33]; for (int j = 0; j < 14; j++) for (int i = 0; i < 7; i++, g++) if (*g) ppx(x + i, y + j, c, *g * al >> 8); } }
static void pbig(int x, int y, uint32_t c, const char *s, int step) { for (; *s; s++, x += step) if (*s > 32 && *s < 127) { const uint8_t *g = FONT[*s - 32]; for (int j = 0; j < 22; j++) for (int i = 0; i < 16; i++, g++) if (*g) ppx(x + i, y + j, c, *g); } }
static void phl(int x0, int x1, int y, int a) { for (int x = x0; x < x1; x++) ppx(x, y, ink, a); }
/* ---- ring views: one turn = one phrase, one ring per track ---- */
#define BINS 720
#define MSZ 460
static uint16_t mbin[MSZ][MSZ]; static uint8_t mtrk[MSZ][MSZ], mdst[MSZ][MSZ], mgrn[MSZ][MSZ]; static int8_t medg[MSZ][MSZ];
static int rcx, rcy, rr0, rdr; static float lay[NT][BINS], born[NT][BINS], plev[NT]; static int lastbin = -1;
static void ring_setup(int cx, int cy, int r0, int dr) {
  rcx = cx; rcy = cy; rr0 = r0; rdr = dr;
  for (int y = 0; y < MSZ; y++) for (int x = 0; x < MSZ; x++) { float dx = x - MSZ / 2, dy = y - MSZ / 2, r = sqrtf(dx * dx + dy * dy); int t = (int)((r - r0) / dr + .5f); mtrk[y][x] = 255; if (r < r0 - dr * .6f || t < 0 || t >= NT) continue;
    float an = atan2f(dx, -dy) / 6.2831853f, d = fabsf(r - r0 - t * dr); if (an < 0) an += 1; if (d > 13) continue; mtrk[y][x] = t; mbin[y][x] = (int)(an * BINS) % BINS; mdst[y][x] = (uint8_t)(d * 16);
    mgrn[y][x] = (uint8_t)(CLAMP((vnoise(an * 300 + t * 31, (r - r0) * .55f) - .66f) * 3, 0.f, .6f) * 255); medg[y][x] = (int8_t)((vnoise(an * 160 + t * 9, r * .2f) - .5f) * 35);
    int X = x + cx - MSZ / 2, Y = y + cy - MSZ / 2; if ((unsigned)X < SCR_W && (unsigned)Y < SCR_H && d < .9f) mixc(&pbg[Y][X], ink, (int)((.9f - d) * 36)); }
}
static void ring_draw(int sel) {
  static uint8_t ht[NT][BINS], al[NT][BINS], dr[NT][BINS];
  for (int t = 0; t < NT; t++) for (int b = 0; b < BINS; b++) { float l = lay[t][b], k = (ptick - born[t][b]) / TPH; if (l < .012f || k > 1 || k < 0) { al[t][b] = 0; continue; } float s = sqrtf(l); ht[t][b] = (uint8_t)MIN((.7f + rdr * .44f * s) * 16, 200.f); al[t][b] = (uint8_t)(255 * (.92f * (1 - k) * (1 - k * .35f) + .03f)); dr[t][b] = (uint8_t)(255 * CLAMP(1.3f - l * 1.6f, 0.f, 1.f)); }
  for (int y = 0; y < MSZ; y++) { int Y = y + rcy - MSZ / 2; if ((unsigned)Y >= SCR_H) continue; for (int x = 0; x < MSZ; x++) { int t = mtrk[y][x]; if (t == 255) continue; int b = mbin[y][x], a = al[t][b]; if (!a) continue; int c = ht[t][b] + medg[y][x] - mdst[y][x]; if (c <= 0) continue; if (c < 16) a = a * c >> 4;
    a -= a * (mgrn[y][x] * dr[t][b] >> 8) >> 8; int X = x + rcx - MSZ / 2; if ((unsigned)X < SCR_W) mixc(&fb[Y][X], t == sel ? red : ink, a); } }
}
/* ---- ink blots: a spreading stain with a darker rim ---- */
typedef struct { float x, y, at, v; int shape, sel; uint32_t ms; } Blot; static Blot BL[48]; static int nbl; static float bshape[8][64]; static uint8_t bang[49][49], bdist[49][49];
static void blot(float x, float y, float v, int sel) { BL[nbl % 48] = (Blot){x, y, ptick, v, nbl * 5 & 7, sel, plat_ms()}; nbl++; }
static void blots_draw(float scroll) {
  uint32_t t = plat_ms(); for (int n = 0; n < 48; n++) { Blot *o = &BL[n]; float g = (t - o->ms) * .001f; if (o->v <= 0 || g > 1.5f) continue; float R = 4 + o->v * 13 * (1 - expf(-g * 7)), f = 1 - g / 1.5f; int al = (int)(f * f * 160), bx = (int)(o->x - scroll * (ptick - o->at)), by = (int)o->y; const float *w = bshape[o->shape];
    for (int y = 0; y < 49; y++) for (int x = 0; x < 49; x++) { float e = R * w[bang[y][x]] - bdist[y][x] * .125f; if (e < -1) continue; float c = MIN(e * .5f + .5f, 1.f), rim = 1 - fabsf(e - 1.5f) * .4f; ppx(bx + x - 24, by + y - 24, o->sel ? red : ink, (int)(al * c * (.55f + (rim > 0 ? .6f * rim : 0)))); } }
}
/* ---- scrolling view: a picture scroll, pitch upwards, time to the right ---- */
#define EHEAD 452
#define EPX 2.3333f                  /* pixels per tick */
typedef struct { int16_t y[FM_VOICES]; uint8_t h[FM_VOICES], trk[FM_VOICES]; } Col; static Col ecol[512]; static int ecur = -1;
static int pitchy(float n) { return (int)(392 - (CLAMP(n, 20.f, 100.f) - 24) * 4.3f); }
/* ---- mountain view: every beat is a new range, its peaks are the notes that sounded ---- */
#define NR 15
static float rdg[NR][SCR_W / 4 + 2]; static int rbeat[NR], rcur = -1; static uint8_t crest[1024];
/* ---- time: follows the music, and runs on for a while after the stop so that the picture can fade away ---- */
static int pplay, prow, pphr; static float pstart, pstop = -1, plimit = -1, sun0, suncyc = 768, sunen, sunx, suny, sunr; static VH plast;
static float pprog(void) { /* position in the block of song rows, 0..1 */
  float f = CLAMP((ptick - pstart) / TPH, 0.f, 1.f); if (plast.mode != M_SONG) return f; int a = prow, n = 0, at = 0; while (a > 0 && rowlen(a - 1)) a--; for (int q = a; q < 64 && rowlen(q); q++) { if (q == prow) at = n + pphr; n += rowlen(q); } return n ? MIN((at + f) / n, 1.f) : 0;
}
static void sun_cycle(float from, int first) { /* one day lasts until the song repeats, but never less than 4 phrases */
  int n = 8, rest = 8; if (plast.mode == M_SONG) { int a = prow; n = rest = 0; while (a > 0 && rowlen(a - 1)) a--; for (int q = a; q < 64 && rowlen(q); q++) { n += rowlen(q); if (q >= prow) rest += rowlen(q); } rest -= pphr; if (!first) rest = n; if (n < 1) n = rest = 8; while (rest < 4) rest += n; }
  sun0 = from; suncyc = rest * TPH;
}
static float hist[596]; static int histx;
static void perform_reset(void) { for (int t = 0; t < NT; t++) { plev[t] = 0; for (int b = 0; b < BINS; b++) lay[t][b] = 0, born[t][b] = -1e6f; } memset(ecol, 0, sizeof ecol); memset(rdg, 0, sizeof rdg); memset(BL, 0, sizeof BL); memset(hist, 0, sizeof hist); for (int i = 0; i < NR; i++) rbeat[i] = -1000; lastbin = ecur = rcur = -1; histx = 0; sunen = 0; }
static void hills(int beat) { for (int i = 0; i < NR; i++) rbeat[i] = beat - NR + 1 + i; rcur = NR - 1; } /* quiet hills, so that the sun has something to rise from */
static void perform_feed(void) {
  int lag = S.g[G_BUF] * 64 * 4 / 256 - 5; uint32_t w = vhw - (uint32_t)MAX(lag, 0); /* draw what is heard now, not what was just computed */
  if ((int32_t)(w - prd) > 900) prd = w - 900; float pk = 0;
  for (; (int32_t)(w - prd) > 0; prd++) { const VH *h = &vh[prd & 1023];
    for (int t = 0; t < NT; t++) plev[t] = h->lev[t];
    if (h->mode) {
      if (!pplay || h->tick < ptick - 2) { perform_reset(); ptick = pstart = h->tick - fmodf(h->tick, TPH); pplay = 1; prow = h->row; pphr = h->phr; plast = *h; hills((int)(h->tick / 24)); sun_cycle(h->tick, 1); }
      ptick = h->tick; plast = *h; if (h->row != prow || h->phr != pphr || ptick - pstart > TPH + 1) { prow = h->row; pphr = h->phr; pstart = floorf(ptick / TPH + .02f) * TPH; }
      if (ptick - sun0 >= suncyc) sun_cycle(sun0 + suncyc, 0); pstop = ptick;
    } else {
      if (pplay) { pplay = 0; plimit = pview == 1 ? ptick + EHEAD / EPX + 8 : pview == 2 ? ptick + 24 * NR : ceilf((ptick + TPH) / TPH) * TPH; }
      if (ptick >= plimit) continue; ptick = MIN(ptick + S.g[G_BPM] * 256 / (fm_sr * 2.5f), plimit); /* afterglow */
    }
    pact = plat_ms(); float ph = fmodf(ptick / TPH, 1); pk = MAX(pk, h->pk); float low = 0; for (int i = 0; i < NT; i++) if (h->note[i] < 46) low = MAX(low, h->lev[i]); sunen += (low - sunen) * (low > sunen ? .137f : .0203f); /* the sun swells with the low notes, at the moment they are heard */
    if (pview == 0 || pview == 3) { int b = (int)(ph * BINS) % BINS, q = lastbin < 0 ? b : lastbin, guard = 0; for (;;) { for (int t = 0; t < NT; t++) lay[t][q] = h->lev[t], born[t][q] = ptick; if (q == b || ++guard > BINS) break; q = (q + 1) % BINS; } lastbin = b; }
    if (pview == 1) { int c = (int)(ptick * EPX), q = ecur < 0 || c - ecur > 500 ? c : ecur + 1; for (; q <= c; q++) memset(&ecol[q & 511], 0, sizeof(Col)); ecur = c; Col *o = &ecol[c & 511]; for (int i = 0; i < FM_VOICES; i++) { uint8_t k = h->lev[i] < .006f ? 0 : (uint8_t)MIN((.6f + 9.5f * sqrtf(h->lev[i])) * 16, 250.f); if (k > o->h[i]) o->h[i] = k; o->y[i] = pitchy(h->note[i]); o->trk[i] = h->trk[i]; } for (q = c - 1; q > c - 4 && q >= 0; q--) { Col *z = &ecol[q & 511]; int e = 1; for (int i = 0; i < FM_VOICES; i++) e &= !z->h[i]; if (!e) break; *z = *o; } }
    if (pview == 2) { int bt = (int)(ptick / 24); if (rcur < 0 || rbeat[rcur] != bt) { rcur = (rcur + 1) % NR; rbeat[rcur] = bt; memset(rdg[rcur], 0, sizeof rdg[0]); } float *g = rdg[rcur];
      for (int i = 0; i < FM_VOICES; i++) { if (h->lev[i] < .01f) continue; float cx = (h->note[i] - 22) * (SCR_W / 4) / 66.f, pw = 118 * sqrtf(MIN(h->lev[i] * 1.2f, 1.f)), sg = 9 + (h->note[i] < 48 ? 9 : 0); for (int x = MAX(0, (int)(cx - sg * 3)); x <= MIN(SCR_W / 4, (int)(cx + sg * 3)); x++) { float u = fabsf(x - cx) / sg, v = pw / (1 + u * u * 1.4f) - pw * .07f; if (v > g[x]) g[x] += (v - g[x]) * .25f; } } }
    for (int t = 0; t < NT; t++) if (h->hit >> t & 1) { float v = CLAMP(h->lev[t] * 1.6f + .3f, .3f, 1.f); if (pview == 0 || pview == 3) { float a = ph * 6.2831853f, r = rr0 + t * rdr; blot(rcx + sinf(a) * r, rcy - cosf(a) * r, v, t == trk); } else if (pview == 1) for (int i = 0; i < FM_VOICES; i++) if (h->trk[i] == t && (i < NT || h->lev[i] > .003f)) blot(EHEAD, pitchy(h->note[i]), i < NT ? v : v * .7f, t == trk); } }
  int x = (int)(pprog() * 594); if (pplay && (unsigned)x < 594) { if (x < histx - 4) memset(hist, 0, sizeof hist); histx = x; hist[x] = MAX(hist[x], pk); }
}
/* ---- set up a view: paper, colours, tables ---- */
static void perform_setup(int v) {
  static int once_; if (!once_) { once_ = 1; for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) grn[y][x] = (uint8_t)(vnoise(x * .11f, y * .8f) * 255); for (int i = 0; i < 1024; i++) crest[i] = (uint8_t)((vnoise(i * .045f, 3) * .5f + vnoise(i * .14f, 9) * .3f + vnoise(i * .45f, 5) * .2f) * 255);
    for (int s = 0; s < 8; s++) for (int a = 0; a < 64; a++) { float an = a * 6.2831853f / 64, c = cosf(an), n = sinf(an); bshape[s][a] = .66f + .45f * vnoise(c * 1.1f + s * 7 + 50, n * 1.1f + s * 3 + 50) + .22f * vnoise(c * 4 + s + 50, n * 4 + s * 5 + 50); }
    for (int y = 0; y < 49; y++) for (int x = 0; x < 49; x++) { float a = atan2f(y - 24, x - 24) / 6.2831853f; bang[y][x] = (int)((a < 0 ? a + 1 : a) * 64) & 63; bdist[y][x] = (uint8_t)MIN(sqrtf((x - 24) * (x - 24) + (y - 24) * (y - 24)) * 8, 255.f); } }
  int night = v == 3; uint32_t base = night ? NIGHT : PAPER; ink = night ? KINARI : SUMI; red = night ? HOMURA : SHU; pview = v; perform_reset(); pplay = 0; plimit = -1; hills((int)(ptick / 24)); sun0 = ptick + 9; suncyc = 768; float k = night ? .45f : 1;
  static int8_t tile[256][256]; for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) tile[y][x] = (int8_t)((grn[y][x] / 255.f - .5f) * 6 + (hsh(x, y) - .5f) * 4 + (grn[(y * 3 + 40) & 255][(x + 90) & 255] > 222 ? -4 : 0));
  for (int y = 0; y < SCR_H; y++) for (int x = 0; x < SCR_W; x++) { int n = (int)((tile[y & 255][(x + (y >> 8) * 97) & 255] + (grn[y / 7 & 255][x / 9 & 255] / 255.f - .5f) * 5) * k); int c[3] = {(int)(base >> 16) + n, (int)(base >> 8 & 255) + n, (int)(base & 255) + n}; for (int i = 0; i < 3; i++) c[i] = CLAMP(c[i], 0, 255); pbg[y][x] = c[0] << 16 | c[1] << 8 | c[2]; }
  if (v == 0) ring_setup(208, 212, 38, 20); if (v == 3) ring_setup(320, 240, 46, 24);
}
static void ring_marks(float ph, int sel) {
  int r0 = rr0 + (NT - 1) * rdr + 12; for (int s = 0; s < 16; s++) { float a = s / 16.f * 6.2831853f, r1 = r0 + (s % 4 ? 3 : 8); pline(rcx + sinf(a) * r0, rcy - cosf(a) * r0, rcx + sinf(a) * r1, rcy - cosf(a) * r1, .6f, ink, s % 4 ? 90 : 200); }
  if (mode) for (int t = 0; t < NT; t++) if (T[t].on && T[t].ph < 255) for (int q = 0; q < 16; q++) { if (S.ph[T[t].ph][q].note >= 120) continue; float a = (q + (q & 1 ? S.g[G_SWING] * .01f : 0)) / 16.f; if (a < ph) continue; float r = rr0 + t * rdr, x = rcx + sinf(a * 6.2831853f) * r, y = rcy - cosf(a * 6.2831853f) * r; for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) if (abs(i) + abs(j) < 4) ppx((int)(x + .5f) + i, (int)(y + .5f) + j, t == sel ? red : ink, abs(i) + abs(j) == 3 ? 45 : 125); }
}
static void needle(float ph) { float a = ph * 6.2831853f, r = rr0 + (NT - 1) * rdr + 20; pline(rcx, rcy, rcx + sinf(a) * r, rcy - cosf(a) * r, .8f, red, 230); for (int y = -3; y <= 3; y++) for (int x = -3; x <= 3; x++) if (x * x + y * y < 11) ppx(rcx + x, rcy + y, red, 256); }
static void head(int x, int x1) { char b[48]; pbig(x, 22, ink, cur, 18); phl(x, x1, 52, 200); int s = (int)(MAX(MIN(ptick, pstop), 0.f) * 2.5f / S.g[G_BPM]); snprintf(b, 48, "%d BPM", S.g[G_BPM]); ptxt(x, 58, ink, 230, b); snprintf(b, 48, "%02d:%02d", s / 60, s % 60); ptxt(x1 - 35, 58, ink, 230, b); }
static void strip(int x0, int w, int y) { char b[32]; if (plast.mode == M_SONG) { snprintf(b, 32, "ROW %02X", prow); ptxt(x0, y - 34, red, 256, b); snprintf(b, 32, "PHRASE %d/%d", pphr + 1, MAX(rowlen(prow), 1)); ptxt(x0 + 56, y - 34, ink, 150, b); } phl(x0, x0 + w, y, 64); for (int i = 0; i < w; i++) { int h = (int)(MIN(hist[i * 594 / w], 1.f) * 17 * 16); for (int j = -18; j <= 18; j++) { int c = h - abs(j) * 16 + 8; if (c > 0) ppx(x0 + i, y + j, ink, MIN(c, 16) * 13); } } }
static void perform_draw(void) {
  if (pview != S.g[G_VIEW]) { perform_setup(S.g[G_VIEW]); prd = vhw; } perform_feed(); memcpy(fb, pbg, sizeof fb); float ph = fmodf(ptick / TPH, 1); int sel = trk; char b[48];
  if (pview == 0 || pview == 3) { ring_draw(sel); ring_marks(ph, sel); blots_draw(0); needle(ph); }
  if (pview == 0 && ptext) {
    head(420, 618);
    for (int t = 0; t < NT; t++) { int y = 88 + t * 23; uint32_t c = t == sel ? red : ink; int on = muted[t] ? 50 : plev[t] > .004f ? 256 : 110; snprintf(b, 48, "%d", t + 1); ptxt(420, y, c, on, b); ptxt(436, y, c, on, muted[t] ? "MUTE" : T[t].on || !mode ? S.iname[T[t].inst & 31] : "-"); if (plev[t] > .004f) { notestr(b, CLAMP((int)E.v[t].note, 12, 119)); ptxt(498, y, c, 230, b); } phl(530, 618, y + 8, 40);
      int w = (int)(88 * sqrtf(MIN(plev[t] * 1.5f, 1.f))); for (int x = 0; x < w; x++) { int h = (int)((3.2f * (1 - .55f * x / 88) + (grn[t * 7][x * 2 & 255] / 255.f - .5f)) * 16); for (int j = -4; j <= 4; j++) { int k = h - abs(j) * 16 + 8; if (k > 0) ppx(530 + x, y + 8 + j, c, MIN(k, 16) * 14); } } }
    ptxt(420, 282, ink, 140, "WAVE"); phl(420, 618, 340, 40); int st = scw, z = 0; for (int i = 0; i < 300; i++) if (scope[(st + i) % 640] <= 0 && scope[(st + i + 1) % 640] > 0) { z = i; break; } float py = 340; for (int i = 0; i < 198; i++) { float v = 340 - CLAMP(scope[(st + z + i * 3 / 2) % 640] * 78, -42.f, 42.f); if (i) pline(419 + i, py, 420 + i, v, .8f, ink, 230); py = v; }
    strip(24, 594, 454);
  }
  if (pview == 1) {
    int c0 = (int)(ptick * EPX); for (int x = 0; x < EHEAD; x++) { int c = c0 - (EHEAD - 1 - x); if (c < 0) continue; if (c % 224 == 0) for (int y = 86; y < 404; y++) ppx(x, y, ink, 60); else if (c % 56 == 0) for (int y = 86; y < 404; y += 4) ppx(x, y, ink, 50); const Col *o = &ecol[c & 511]; int fade = x < 130 ? x * 256 / 130 : 256;
      for (int i = 0; i < FM_VOICES; i++) { int h = o->h[i]; if (!h) continue; h += (grn[i * 9 + 3][c & 255] - 128) >> 4; int y0 = o->y[i], r = (h >> 4) + 1; uint32_t col = o->trk[i] == sel ? red : ink; for (int j = -r; j <= r; j++) { int k = h - abs(j) * 16 + 8; if (k <= 0) continue; int a = MIN(k, 16) * 14, g = grn[(y0 + j) * 3 & 255][c & 255]; if (g > 178 && h < 110) a -= a * (g - 178) >> 7; ppx(x, y0 + j, col, a * fade >> 8); } } }
    if (mode) for (int t = 0; t < NT; t++) if (T[t].on && T[t].ph < 255 && !muted[t]) for (int q = 0; q < 16; q++) { int n = S.ph[T[t].ph][q].note; float d = (q - ph * 16) * 6 * EPX; if (n >= 120 || d < 3 || d > 180) continue; int tr = mode == M_PHRASE ? 0 : (int8_t)S.chain[T[t].chain][T[t].crow][1], y = pitchy(n + tr), a = (int)(150 - d * .6f); for (int j = -3; j <= 3; j++) for (int i = -3; i <= 3; i++) { int e = i * i + j * j; if (e > 4 && e < 11) ppx(EHEAD + (int)d + i, y + j, t == sel ? red : ink, a); } }
    pline(EHEAD, 84, EHEAD, 404, .7f, red, 220); blots_draw(EPX);
    if (ptext) { head(24, 618); for (int t = 0; t < NT; t++) { int x = 24 + t * 75; snprintf(b, 48, "%d %s", t + 1, muted[t] ? "MUTE" : T[t].on || !mode ? S.iname[T[t].inst & 31] : "-"); ptxt(x, 422, t == sel ? red : ink, muted[t] ? 50 : plev[t] > .004f ? 256 : 110, b); int w = (int)(66 * sqrtf(MIN(plev[t] * 1.5f, 1.f))); for (int i = 0; i < w; i++) for (int j = 0; j < 3; j++) ppx(x + i, 440 + j, t == sel ? red : ink, 220); phl(x, x + 66, 441, 40); } }
  }
  if (pview == 2) {
    /* the sun crosses the sky once per round of the song, rises and sets behind the hills */
    float p = CLAMP((ptick - sun0) / suncyc, 0.f, 1.f), R = 42 + 14 * sunen, sx = 70 + p * 500, sy = 296 - 198 * sinf(p * 3.14159f);
    if (!pplay && plimit > pstop) { float g = CLAMP((ptick - pstop) / (plimit - pstop) * 1.25f, 0.f, 1.f); g = g * g * (3 - 2 * g); sy += (296 - sy) * g; } /* stopped: it sets where it is */
    sunx = sx; suny = sy; sunr = R;
    for (int y = (int)(sy - R - 2); y <= sy + R + 2; y++) for (int x = (int)(sx - R - 2); x <= sx + R + 2; x++) { float d2 = (x - sx) * (x - sx) + (y - sy) * (y - sy); if (d2 > (R + 1) * (R + 1)) continue; float k = R - sqrtf(d2) + .5f; ppx(x, y, red, (int)(225 * CLAMP(k, 0.f, 1.f)) - (grn[y & 255][x & 255] > 190 ? 40 : 0)); }
    float now = ptick / 24; static int16_t hide[SCR_W]; for (int x = 0; x < SCR_W; x++) hide[x] = SCR_H; /* front to back, drawing only what is still visible */
    for (int n = NR; n >= 1; n--) { int i = (rcur + n) % NR; if (rcur < 0 || rbeat[i] < -900) continue; float z = now - rbeat[i]; if (z < 0 || z > NR - 1) continue; float pz = expf(-z * .2f), by = 196 + 250 * pz, sc = .35f + .75f * pz, rise = MIN(z * 1.6f + .25f, 1.f); int dark = (int)(225 * pz + 22), seed = rbeat[i] * 173, deep = (int)(50 + 90 * pz); if (z > NR - 4) dark = (int)(dark * (NR - 1 - z) / 3);
      static int16_t top[SCR_W]; static uint8_t vein[SCR_W]; int y0 = SCR_H, y1 = 0; uint16_t ramp[256]; for (int d = 0; d < 256; d++) ramp[d] = d < deep ? dark * (deep - d) / deep : 0;
      for (int x = 0; x < SCR_W; x++) { int q = x >> 2; float f = (x & 3) * .25f, h = rdg[i][q] * (1 - f) + rdg[i][q + 1] * f; h = (h * (.72f + crest[(x + seed) & 1023] * .0019f) + crest[(x * 2 + seed * 3) & 1023] * .06f + 4) * sc * rise; top[x] = (int16_t)MAX(by - h, 0.f); vein[x] = grn[(x + seed) & 255][(seed >> 3) & 255] >> 4; if (top[x] < hide[x]) { y0 = MIN(y0, top[x]); y1 = MAX(y1, MIN(hide[x], top[x] + deep + 60)); } }
      for (int y = y0; y < y1 && y < SCR_H; y++) { uint32_t *o = fb[y]; const uint32_t *b0 = pbg[y]; for (int x = 0; x < SCR_W; x++) { int d = y - top[x]; if (d < 0 || y >= hide[x] || d >= deep + 60) continue; uint32_t m = b0[x]; int a = ramp[d] - (vein[x] * d >> 6); if (a > 0) mixc(&m, ink, a); o[x] = m; } }
      for (int x = 0; x < SCR_W; x++) hide[x] = MIN(hide[x], top[x]); }
    if (ptext) { pbig(24, 22, ink, cur, 18); snprintf(b, 48, "%d BPM", S.g[G_BPM]); ptxt(26, 48, ink, 200, b); }
  }
  if (pview == 3 && ptext) { ptxt(24, 24, ink, 180, cur); snprintf(b, 48, "%d BPM", S.g[G_BPM]); ptxt(24, 40, ink, 110, b); snprintf(b, 48, "%d %s", sel + 1, muted[sel] ? "MUTE" : S.iname[T[sel].inst & 31]); ptxt(24, 442, red, 256, b); }
  if (msgAt && plat_ms() - msgAt < 1400) ptxt(320 - (int)strlen(msg) * 7 / 2, 462, red, 256, msg);
}
static void volume(int d); static void checkpoint(void);
static void perform_press(int b, int rep) { /* L2 in and out, left/right view, up/down track, Y mute, X text */
  int sh = (held >> B_L1 & 1) | (held >> B_R1 & 1); if (b == B_UP || b == B_DOWN) { int d = b == B_DOWN ? 1 : -1; if (sh) volume(-d); else if (!rep) cc[SONG] = trk = (trk + d + NT) % NT; return; } if (rep) return;
  switch (b) { case B_LEFT: case B_RIGHT: S.g[G_VIEW] = (S.g[G_VIEW] + (b == B_RIGHT ? 1 : NVIEW - 1)) % NVIEW; say(VIEWN[S.g[G_VIEW]]); break;
    case B_L2: case B_B: case B_MENU: perf = 0; break; case B_X: ptext ^= 1; break; case B_Y: muted[trk] ^= 1; if (muted[trk]) cmd(C_OFF, trk, 0, 0, 0); break;
    case B_START: if (mode) cmd(C_STOP, 0, 0, 0, 0); else cmd(C_PLAY, M_SONG, 0, cr[SONG], 0); break; }
}
