/* renders a performance view offline: viewdemo VIEW ROW SECONDS video.raw audio.raw   (BGRX 640x480 30 fps, float stereo 48 kHz)
 * optional: [STOP_AT_SECONDS] [sun = print the path of the sun] */
#define main tracker_main
#include "../src/tracker.c"
#undef main
#include <time.h>
extern uint32_t plat_clock_fake;
int main(int c, char **v) {
  int view = atoi(v[1]), row = atoi(v[2]), n = (int)(atof(v[3]) * 30); tabinit(); song_new(1); S.g[G_VIEW] = view; trk = 5; fm_init(&E); cr[SONG] = row; Cmd p = {C_PLAY, M_SONG, 0, row, 0}; docmd(&p); perform_setup(view); perf = 1;
  FILE *a = fopen(v[4], "wb"), *w = fopen(v[5], "wb"); static float f[3200]; double draw_s = 0, worst = 0;
  for (int i = 0; i < n; i++) { if (c > 6 && i == (int)(atof(v[6]) * 30)) { Cmd s = {C_STOP, 0, 0, 0, 0}; docmd(&s); } mixdown(f, 1600); for (int k = 0; k < 1600; k += 2) { scope[scw % 640] = (f[2*k] + f[2*k+1]) * .5f; scw = (scw + 1) % 640; } fwrite(f, 4, 3200, w);
    plat_clock_fake = 10000 + i * 1000 / 30; struct timespec x, y; clock_gettime(CLOCK_MONOTONIC, &x); perform_draw(); clock_gettime(CLOCK_MONOTONIC, &y); double d = y.tv_sec - x.tv_sec + (y.tv_nsec - x.tv_nsec) * 1e-9; draw_s += d; worst = MAX(worst, d); fwrite(fb, 1, sizeof fb, a); if (c > 7) printf("S %d %.2f %.2f %.2f %.1f\n", i, sunx, suny, sunr, ptick); }
  printf("%s: %.2f ms per frame, worst %.2f\n", VIEWN[view], draw_s / n * 1e3, worst * 1e3); return 0;
}
