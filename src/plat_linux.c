/* Kokeshi Tracker - Copyright (c) 2027 Yuta Komatsu - MIT License, see LICENSE */
/* Linux without libraries: /dev/fb0, /dev/input, ALSA (or OSS) through raw ioctls.
 * Made for the original RG35XX, where the stock userland is uClibc and differs per firmware.
 * TRK_TEST=dir replaces the devices by files in dir (used by the tests). */
#define _GNU_SOURCE
#include "plat.h"
#include "fm.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/joystick.h>
#include <linux/soundcard.h>
#include <sound/asound.h>
uint32_t fb[SCR_H][SCR_W];
volatile int plat_cpu, plat_xruns, plat_quit, plat_beat, plat_peak; char plat_astat[40];
static const char *test; static FILE *lg;

static int ffd = -1; static uint8_t *fmem; static size_t flen; static struct fb_var_screeninfo vi; static struct fb_fix_screeninfo fi;
void plat_log(const char *f, ...) { if (!lg) lg = stderr; va_list a; va_start(a, f); vfprintf(lg, f, a); va_end(a); fputc('\n', lg); fflush(lg); }
/* The stock governor drops the clock while the editor idles, then the next note starts late. Hold full speed, restore on exit. */
static char gov[4][32]; static int rtok;
static int rdline(const char *p, char *o, int n) { FILE *f = fopen(p, "r"); o[0] = 0; if (!f) return -1; if (!fgets(o, n, f)) o[0] = 0; fclose(f); o[strcspn(o, "\n")] = 0; return 0; }
static int wrline(const char *p, const char *s) { int f = open(p, O_WRONLY); if (f < 0) return -1; int k = write(f, s, strlen(s)) < 0 ? -1 : 0; close(f); return k; }
#define CPUP "/sys/devices/system/cpu/cpu%d/%s"
static void cpu_fast(int on) {
  if (test) return; char p[96];
  for (int i = 0; i < 4; i++) { snprintf(p, 96, CPUP, i, "cpufreq/scaling_governor");
    if (on) { if (rdline(p, gov[i], 32)) continue; int e = wrline(p, "performance"); plat_log("cpu%d governor %s -> performance: %s", i, gov[i], e ? strerror(errno) : "ok"); } else if (gov[i][0]) wrline(p, gov[i]); }
}
void plat_diag(char *o, int n) {
  char p[96], f[32], g[32], c[32]; snprintf(p, 96, CPUP, 0, "cpufreq/scaling_cur_freq"); rdline(p, f, 32); snprintf(p, 96, CPUP, 0, "cpufreq/scaling_governor"); rdline(p, g, 32); rdline("/sys/devices/system/cpu/online", c, 32);
  snprintf(o, n, "%dMHz %.5s C%.5s RT%d PK%d%%", atoi(f) / 1000, g, c, rtok, plat_peak);
}
uint32_t plat_clock_fake; /* tools/viewdemo.c */
uint32_t plat_ms(void) { if (plat_clock_fake) return plat_clock_fake; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000u + t.tv_nsec / 1000000; }
static void onsig(int s) { (void)s; plat_quit = 1; }
static void fbinfo(const char *why);
int plat_video(void) {
  lg = fopen("log.txt", "w"); test = getenv("TRK_TEST");
  signal(SIGTERM, onsig); signal(SIGINT, onsig); signal(SIGHUP, onsig);
  if (test) return 0;
  static const char *n[] = {"/dev/fb0", "/dev/graphics/fb0"};
  for (int i = 0; i < 2 && ffd < 0; i++) ffd = open(n[i], O_RDWR);
  if (ffd < 0) { plat_log("fb open: %s", strerror(errno)); return -1; }
  if (ioctl(ffd, FBIOGET_VSCREENINFO, &vi) || ioctl(ffd, FBIOGET_FSCREENINFO, &fi)) { plat_log("fb info: %s", strerror(errno)); return -1; }
  if (vi.yoffset) { vi.yoffset = 0; ioctl(ffd, FBIOPAN_DISPLAY, &vi); ioctl(ffd, FBIOGET_VSCREENINFO, &vi); }
  fbinfo("start");
  if (vi.bits_per_pixel != 16 && vi.bits_per_pixel != 32) { plat_log("fb: unsupported depth"); return -1; }
  flen = fi.smem_len; fmem = mmap(0, flen, PROT_READ | PROT_WRITE, MAP_SHARED, ffd, 0);
  if (fmem == MAP_FAILED) { fmem = 0; plat_log("fb mmap: %s", strerror(errno)); return -1; }
  return 0;
}
/* copy fb to a screen of any size, keeping 4:3. Rows are built in normal memory: reading or poking the framebuffer is slow */
static void blit(uint8_t *mem, size_t len, int sw, int sh, int x0, int y0, int pitch, const struct fb_var_screeninfo *v) {
  static uint8_t row[4096 * 4]; int bp = v->bits_per_pixel / 8, w = SCR_W, h = SCR_H; if (sh > SCR_H && sw > SCR_W) { h = sh; w = sh * SCR_W / SCR_H; if (w > sw) { w = sw; h = sw * SCR_H / SCR_W; } } else { if (w > sw) w = sw; if (h > sh) h = sh; }
  int ox = (sw - w) / 2 + x0, oy = (sh - h) / 2 + y0, big = w > SCR_W, last = -1, std = bp == 4 && v->red.offset == 16 && v->green.offset == 8 && v->blue.offset == 0; if (w > 4096) return;
  for (int y = 0; y < h; y++) {
    int sy = big ? y * SCR_H / h : y; size_t at = (size_t)(y + oy) * pitch + ox * bp; if (at + (size_t)w * bp > len) break; const uint32_t *s = fb[sy];
    if (sy != last) { last = sy; uint32_t fx = 0, st = big ? ((uint32_t)SCR_W << 16) / w : 1u << 16;
      if (std) { uint32_t *o = (uint32_t *)row; for (int x = 0; x < w; x++, fx += st) o[x] = s[fx >> 16] | 0xff000000u; }
      else for (int x = 0; x < w; x++, fx += st) { uint32_t c = s[fx >> 16], r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
        uint32_t q = r >> (8 - v->red.length) << v->red.offset | g >> (8 - v->green.length) << v->green.offset | b >> (8 - v->blue.length) << v->blue.offset;
        if (v->transp.length) q |= ((1u << v->transp.length) - 1) << v->transp.offset; if (bp == 4) ((uint32_t *)row)[x] = q; else ((uint16_t *)row)[x] = q; } }
    memcpy(mem + at, row, (size_t)w * bp);
  }
}
static void fbinfo(const char *why) {
  plat_log("%s: fb %s %ux%u virt %ux%u off %u,%u bpp %u line %u len %u rgb %u/%u %u/%u %u/%u a %u/%u", why, fi.id, vi.xres, vi.yres, vi.xres_virtual, vi.yres_virtual,
    vi.xoffset, vi.yoffset, vi.bits_per_pixel, fi.line_length, fi.smem_len, vi.red.offset, vi.red.length, vi.green.offset, vi.green.length, vi.blue.offset, vi.blue.length, vi.transp.offset, vi.transp.length);
}
static void fbcheck(void) { /* the mode may change when a HDMI cable is plugged in */
  static int n; if (++n % 30) return; static char hd[32] = "?"; char h[32]; static const char *P[] = {"/sys/class/switch/hdmi/state", "/sys/class/hdmi/hdmi/state"};
  for (int i = 0; i < 2; i++) if (!rdline(P[i], h, 32)) { if (strcmp(h, hd)) { plat_log("%s = %s", P[i], h); strcpy(hd, h); } break; }
  struct fb_var_screeninfo v; struct fb_fix_screeninfo f; if (ioctl(ffd, FBIOGET_VSCREENINFO, &v) || ioctl(ffd, FBIOGET_FSCREENINFO, &f)) return;
  if (v.xres == vi.xres && v.yres == vi.yres && v.bits_per_pixel == vi.bits_per_pixel && f.line_length == fi.line_length && f.smem_len == fi.smem_len && v.yoffset == vi.yoffset && v.xoffset == vi.xoffset) return;
  if (v.bits_per_pixel != 16 && v.bits_per_pixel != 32) return;
  int clr = v.xres != vi.xres || v.yres != vi.yres; if (f.smem_len != flen) { munmap(fmem, flen); flen = f.smem_len; fmem = mmap(0, flen, PROT_READ | PROT_WRITE, MAP_SHARED, ffd, 0); if (fmem == MAP_FAILED) { fmem = 0; plat_log("fb remap: %s", strerror(errno)); return; } }
  vi = v; fi = f; fbinfo("screen changed"); if (clr) for (unsigned y = 0; y < vi.yres; y++) { size_t at = (size_t)(y + vi.yoffset) * fi.line_length; if (at + fi.line_length <= flen) memset(fmem + at, 0, fi.line_length); }
}
static void present(void) {
  if (test) { char p[300], q[300]; snprintf(p, 300, "%s/fb.tmp", test); snprintf(q, 300, "%s/fb.raw", test);
    FILE *f = fopen(p, "wb"); if (f) { fwrite(fb, 1, sizeof fb, f); fclose(f); rename(p, q); }
    int w, h, b; const char *z = getenv("TRK_SCREEN"); if (z && sscanf(z, "%dx%dx%d", &w, &h, &b) == 3) { static uint8_t m[1920 * 1080 * 4]; struct fb_var_screeninfo v = {0}; v.bits_per_pixel = b; v.blue.length = b == 16 ? 5 : 8; v.green = (struct fb_bitfield){b == 16 ? 5 : 8, b == 16 ? 6 : 8, 0}; v.red = (struct fb_bitfield){b == 16 ? 11 : 16, b == 16 ? 5 : 8, 0};
      blit(m, sizeof m, w, h, 0, 0, w * b / 8, &v); snprintf(q, 300, "%s/screen.raw", test); f = fopen(q, "wb"); if (f) { fwrite(m, 1, (size_t)w * h * b / 8, f); fclose(f); } }
    return; }
  if (!fmem) return; fbcheck(); if (!fmem) return; uint32_t z = 0; ioctl(ffd, FBIO_WAITFORVSYNC, &z); blit(fmem, flen, vi.xres, vi.yres, vi.xoffset, vi.yoffset, fi.line_length, &vi);
}
void plat_present(void) { plat_drawing(2); present(); plat_drawing(0); }
/* input: joystick button = n, joystick axis = 0x200+, key event = 0x1000+code */
static int jfd = -1, efd[8], ne; static int8_t ax[16];
void plat_input(void) {
  char p[300] = "/dev/input/js0"; if (test) snprintf(p, 300, "%s/js0", test);
  jfd = open(p, O_RDONLY | O_NONBLOCK); plat_log("js0 %s", jfd < 0 ? strerror(errno) : "ok");
  for (int i = 0; i < 8; i++) { snprintf(p, 300, "/dev/input/event%d", i); int f = open(p, O_RDONLY | O_NONBLOCK); if (f >= 0) { char nm[64] = ""; ioctl(f, EVIOCGNAME(63), nm); plat_log("event%d %s", i, nm); efd[ne++] = f; } }
}
int plat_event(int *raw, int *down) {
  struct js_event j; struct input_event e;
  while (jfd >= 0 && read(jfd, &j, sizeof j) == sizeof j) {
    if (j.type & JS_EVENT_INIT) continue;
    if (j.type == JS_EVENT_BUTTON) { *raw = j.number; *down = j.value != 0; return 1; }
    if (j.type == JS_EVENT_AXIS && j.number < 16) { int n = j.number, s = n == 2 || n == 5 ? j.value > 0 : n > 5 ? (j.value > 0) - (j.value < 0) : (j.value > 16000) - (j.value < -16000), o = ax[j.number]; if (s == o) continue;
      ax[j.number] = s; *raw = 0x200 + j.number * 2 + ((s ? s : o) > 0); *down = s != 0; return 1; }
  }
  for (int i = 0; i < ne; i++) while (read(efd[i], &e, sizeof e) == sizeof e) if (e.type == EV_KEY && e.value < 2) {
    int vk = e.code == KEY_VOLUMEUP || e.code == KEY_VOLUMEDOWN || e.code == 0x6C || e.code == 0x6D; if (jfd >= 0 && !vk) continue; /* with js0 present only the volume keys come from here */ *raw = 0x1000 + e.code; *down = e.value; return 1; }
  return 0;
}
int plat_default_map(int r) {
  /* js0 numbering of the original RG35XX (A B X Y pwr L1 R1 SEL START MENU vol vol L2 R2 left right up down) */
  static const signed char J[18] = {B_A, B_B, B_X, B_Y, -1, B_L1, B_R1, B_SEL, B_START, B_MENU, B_VUP, B_VDN, B_L2, B_R2, B_LEFT, B_RIGHT, B_UP, B_DOWN};
  static const signed char E[15] = {B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y, B_START, B_SEL, B_L1, B_R1, B_L2, B_R2, B_MENU};
  if (r >= 0 && r < 18) return J[r];
  if (r == 0x1000 + KEY_VOLUMEUP || r == 0x106C) return B_VUP;
  if (r == 0x1000 + KEY_VOLUMEDOWN || r == 0x106D) return B_VDN;
  if (r >= 0x105A && r < 0x105A + 15) return E[r - 0x105A];
  /* d-pad = axes 6/7, L2/R2 = axes 2/5 (they idle negative) */
  switch (r) { case 0x205: return B_L2; case 0x20B: return B_R2; case 0x20C: return B_LEFT; case 0x20D: return B_RIGHT; case 0x20E: return B_UP; case 0x20F: return B_DOWN; }
  if (r >= 0x200 && r < 0x204) { static const signed char A[4] = {B_LEFT, B_RIGHT, B_UP, B_DOWN}; return A[r - 0x200]; }
  return -1;
}
/* audio */
static int afd = -1, oss, per; static void (*acb)(int16_t *, int); static pthread_t ath; static volatile int arun;
static struct snd_interval *iv(struct snd_pcm_hw_params *p, int n) { return &p->intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL]; }
static void setiv(struct snd_pcm_hw_params *p, int n, unsigned v) { struct snd_interval *i = iv(p, n); i->min = i->max = v; i->integer = 1; }
static int s32, dummy;
static void hwany(struct snd_pcm_hw_params *p) {
  memset(p, 0, sizeof *p); p->rmask = ~0u;
  for (int i = 0; i <= SNDRV_PCM_HW_PARAM_LAST_MASK - SNDRV_PCM_HW_PARAM_FIRST_MASK; i++) memset(p->masks[i].bits, 255, sizeof p->masks[i].bits);
  for (int i = 0; i <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; i++) p->intervals[i].max = ~0u;
}
static void alsa_caps(void) {
  struct snd_pcm_hw_params p; hwany(&p); if (ioctl(afd, SNDRV_PCM_IOCTL_HW_REFINE, &p)) { plat_log("caps: %s", strerror(errno)); return; }
#define IV(n) iv(&p, SNDRV_PCM_HW_PARAM_##n)->min, iv(&p, SNDRV_PCM_HW_PARAM_##n)->max
  plat_log("caps access %x format %x ch %u-%u rate %u-%u period %u-%u periods %u-%u buffer %u-%u", p.masks[0].bits[0], p.masks[1].bits[0], IV(CHANNELS), IV(RATE), IV(PERIOD_SIZE), IV(PERIODS), IV(BUFFER_SIZE));
}
/* periods == 0: let the driver choose the buffer layout */
static int alsa_open(int rate, int period, int periods, int fmt) {
  struct snd_pcm_hw_params p; hwany(&p); int m[3] = {SNDRV_PCM_ACCESS_RW_INTERLEAVED, fmt, SNDRV_PCM_SUBFORMAT_STD};
  for (int i = 0; i < 3; i++) { memset(p.masks[i].bits, 0, sizeof p.masks[i].bits); p.masks[i].bits[0] = 1u << m[i]; }
  setiv(&p, SNDRV_PCM_HW_PARAM_CHANNELS, 2); setiv(&p, SNDRV_PCM_HW_PARAM_RATE, rate);
  if (periods) { setiv(&p, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, period); setiv(&p, SNDRV_PCM_HW_PARAM_PERIODS, periods); }
  else { struct snd_interval *i = iv(&p, SNDRV_PCM_HW_PARAM_BUFFER_SIZE); i->min = 512; i->max = 8192; }
  if (ioctl(afd, SNDRV_PCM_IOCTL_HW_PARAMS, &p)) { plat_log("alsa %d Hz %dx%d fmt %d: %s", rate, period, periods, fmt, strerror(errno)); return -1; }
  if (ioctl(afd, SNDRV_PCM_IOCTL_PREPARE)) { plat_log("alsa prepare: %s", strerror(errno)); return -1; }
  per = iv(&p, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->min; per = per < 64 ? 64 : per > 2048 ? 2048 : per; fm_sr = rate; s32 = fmt == SNDRV_PCM_FORMAT_S32_LE;
  plat_log("alsa ok %d Hz period %u buffer %u fmt %d", rate, iv(&p, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->min, iv(&p, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->min, fmt); return 0;
}
static struct { float render, gap; int draw; } xl[32]; static int nx; static volatile int drawing; /* what was going on at each dropout, written to the log on exit */
void plat_drawing(int s) { drawing = s; } /* 1 = composing the picture, 2 = copying it to the screen */
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void *athread(void *x) {
  (void)x; static int16_t b[4096 * 2]; static int32_t w32[4096 * 2]; struct sched_param sp = {.sched_priority = 40}; double load = 0;
  rtok = !pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp); if (!rtok) setpriority(PRIO_PROCESS, syscall(SYS_gettid), -20);
  plat_log("rt priority: %s", rtok ? "yes" : "no"); double pk = 0, lastw = now(); int pn = 0;
#if defined(__arm__)
  { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f)); f |= 1u << 24; __asm__ volatile("vmsr fpscr, %0" : : "r"(f)); } /* flush denormals */
#endif
  while (arun) {
    double t = now(); acb(b, per); plat_beat++; double u = (now() - t) * FM_SR / per; load += .03 * (u - load); plat_cpu = (int)(load * 100 + .5);
    if (u > pk) pk = u; if (++pn * per > FM_SR * 2) { plat_peak = (int)(pk * 100); pk = pn = 0; }
    if (dummy) { usleep((useconds_t)(per / FM_SR * 1e6)); continue; }
    if (s32) for (int i = 0; i < per * 2; i++) w32[i] = b[i] * 65536;
    if (test) { if (write(afd, b, per * 4) < 0) break; usleep((useconds_t)(per / FM_SR * 1e6)); continue; }
    if (oss) { if (write(afd, b, per * 4) < 0) usleep(5000); continue; }
    char *s = s32 ? (char *)w32 : (char *)b; int fs = s32 ? 8 : 4, n = per, tries = 0;
    while (n > 0 && tries < 4) {
      struct snd_xferi w = {.buf = s, .frames = n};
      if (ioctl(afd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &w)) { int er = errno; if (er == EINTR) continue;
        plat_xruns++; tries++; if (nx < 32) { double z = now(); xl[nx].render = (float)(u * per / FM_SR * 1e3); xl[nx].gap = (float)((z - lastw) * 1e3); xl[nx++].draw = drawing; } if (er != EPIPE) { plat_log("pcm write: %s", strerror(er)); usleep(20000); } ioctl(afd, SNDRV_PCM_IOCTL_PREPARE); }
      else { s += w.result * fs; n -= w.result; }
    }
    lastw = now();
  }
  return 0;
}
int plat_audio(int period, void (*cb)(int16_t *, int)) {
  acb = cb; per = period; cpu_fast(1); mlockall(MCL_CURRENT | MCL_FUTURE); char q[300]; int er = ENODEV;
  if (test && !getenv("TRK_NOAUDIO")) { snprintf(q, 300, "%s/pcm.raw", test); afd = open(q, O_CREAT | O_TRUNC | O_WRONLY, 0644); goto go; }
  for (int d = 0; d < 4 && !test; d++) {
    snprintf(q, 300, "/dev/snd/pcmC%dD%dp", d >> 1, d & 1); afd = -1;
    for (int k = 0; k < 20 && afd < 0; k++) { afd = open(q, O_RDWR | O_NONBLOCK); if (afd < 0) { if (errno != ENOENT) er = errno; if (errno != EBUSY) break; usleep(100000); } }  /* the menu may still hold it */
    plat_log("%s: %s", q, afd < 0 ? strerror(errno) : "open"); if (afd < 0) continue;
    fcntl(afd, F_SETFL, fcntl(afd, F_GETFL) & ~O_NONBLOCK); alsa_caps();
    static const int R[2] = {48000, 44100}, FM[2] = {SNDRV_PCM_FORMAT_S16_LE, SNDRV_PCM_FORMAT_S32_LE};
    for (int f = 0; f < 2; f++) for (int r = 0; r < 2; r++) { for (int z = period; z <= 2048; z *= 2) for (int c = 4; c >= 2; c -= 2) if (!alsa_open(R[r], z, c, FM[f])) goto go; if (!alsa_open(R[r], 0, 0, FM[f])) goto go; }
    er = errno; close(afd); afd = -1;
  }
  if (!test) { afd = open("/dev/dsp", O_WRONLY | O_NONBLOCK); plat_log("dsp: %s", afd < 0 ? strerror(errno) : "open"); }
  if (afd >= 0) { fcntl(afd, F_SETFL, fcntl(afd, F_GETFL) & ~O_NONBLOCK); int fr = 4 << 16, f = AFMT_S16_LE, c = 2, r = 48000, sh = 0; while ((4 * period) >> sh > 1) sh++; fr |= sh;
    ioctl(afd, SNDCTL_DSP_SETFRAGMENT, &fr); ioctl(afd, SNDCTL_DSP_SETFMT, &f); ioctl(afd, SNDCTL_DSP_CHANNELS, &c); ioctl(afd, SNDCTL_DSP_SPEED, &r); fm_sr = r; oss = 1; plat_log("oss %d Hz", r); }
  else { dummy = 1; snprintf(plat_astat, sizeof plat_astat, "NO AUDIO %.24s", strerror(er)); plat_log("%s", plat_astat); } /* keep the clock running so the editor works */
go: arun = 1; return pthread_create(&ath, 0, athread, 0);
}
void plat_close(void) {
  for (int i = 0; i < nx; i++) plat_log("xrun %d: %.1f ms to render, %.1f ms since the last write, drawing %d", i + 1, xl[i].render, xl[i].gap, xl[i].draw);
  if (arun) { arun = 0; pthread_join(ath, 0); } if (afd >= 0) close(afd); cpu_fast(0);
  plat_log("exit: cpu %d%% xruns %d", plat_cpu, plat_xruns); memset(fb, 0, sizeof fb); if (!test) plat_present();
}
