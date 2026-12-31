/* gridcore platform: one window for all our programs (tester 2026-12-29, GKD
 * Pixel 2: "the transition screens blink black at the end of the map zoom").
 *
 * The menus and each battle are programs of their own. The Miyoo's screen keeps
 * the last picture between two of them; under a window system the window goes
 * with its program, and the screen was black until the next one had loaded. So
 * gridcore_screen holds the window for the whole game, starts the launcher
 * script and shows what the programs put into shared memory. The buttons, the
 * sound and the motor stay with the programs.
 *
 * One picture is on its way at most: gp_share_put waits until the one before is
 * shown, then returns at once (the program goes on while the picture is sent). */
#ifndef GP_SHARE_H
#define GP_SHARE_H

#include <stdint.h>

#include "pr_blit.h"

#define GP_SHARE_ENV "GRIDCORE_SCREEN" /* "MEMORY_FD,SOCKET_FD", from the window's program */

typedef struct GpShareMem GpShareMem;
typedef struct {
    GpShareMem *mem; /* NULL: not in use */
    int fd;          /* this side's end of the socket */
    int gone;        /* the other side has ended */
    int key[16], keys; /* came while a picture was waited for: code * 2 + down */
} GpShare;

/* the window's side */
int gp_share_make(GpShare *s, char *env, int cap); /* 0, or -1. env: the value of GP_SHARE_ENV for the programs */
void gp_share_started(GpShare *s);                 /* the first program runs: its end of the socket is closed here */
/* The next picture's changed parts (out: PR_SHOWN_RECTS), 0: none within MS */
int gp_share_take(GpShare *s, PrRect *out, int ms);
const uint16_t *gp_share_pixels(const GpShare *s); /* 640 x 480 */
void gp_share_shown(GpShare *s);                   /* that picture is on the screen */
void gp_share_send_key(GpShare *s, int code, int down);
void gp_share_send_quit(GpShare *s); /* for this program and the next ones */

/* a program's side */
int gp_share_join(GpShare *s, const char *env); /* 0, or -1: a window of its own */
void gp_share_put(GpShare *s, const PrFrame *fb, const PrRect *rects, int n);
int gp_share_key(GpShare *s, int *code, int *down); /* 1: a key; 0: none */
int gp_share_quit(const GpShare *s);                /* the window was closed, or its program is gone */

void gp_share_close(GpShare *s);

#endif
