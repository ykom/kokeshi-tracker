/* Kokeshi Tracker - Copyright (c) 2027 Yuta Komatsu - MIT License, see LICENSE */
#ifndef PLAT_H
#define PLAT_H
#include <stdint.h>
#define SCR_W 640
#define SCR_H 480
enum { B_A, B_B, B_X, B_Y, B_L1, B_R1, B_L2, B_R2, B_SEL, B_START, B_MENU, B_UP, B_DOWN, B_LEFT, B_RIGHT, B_COUNT, B_VUP = B_COUNT, B_VDN };
extern uint32_t fb[SCR_H][SCR_W];                     /* XRGB8888 drawing buffer */
int  plat_video(void);                                /* 0 = ok */
void plat_present(void);
void plat_drawing(int state);                         /* 1 while composing a picture: only for the dropout log */
void plat_input(void);
int  plat_event(int *raw, int *down);                 /* raw button ids; 1 if an event was read */
int  plat_default_map(int raw);                       /* -> B_* or -1 */
int  plat_audio(int period, void (*cb)(int16_t *, int));
void plat_close(void);
uint32_t plat_ms(void);
void plat_log(const char *fmt, ...);
extern volatile int plat_cpu, plat_xruns, plat_quit, plat_beat, plat_peak;  /* cpu: percent of real time */
void plat_diag(char *o, int n);                       /* one line about clock and load */
extern char plat_astat[40];                           /* audio problem to show, or empty */
#endif
