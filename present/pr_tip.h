/* gridcore presentation: the yellow box of a first-time tip (gs_tips.h).
 *
 * The look and the times are measured on the real game (VM recording
 * 2026-12-24 17:15:16, docs/research/tips.md): a thin white line grows from
 * the middle, a black box with a white edge opens up and down, then the
 * finished box stands: a yellow frame, dark glass, the title, the words, and
 * an arrow to what it is about. A ring of dots fills; then the button to
 * dismiss it shows. It closes the same way backwards. */
#ifndef PR_TIP_H
#define PR_TIP_H

#include "pr_board.h"
#include "pr_font.h"

#define PR_TIP_LINE_MS 100  /* the line grows */
#define PR_TIP_OPEN_MS 230  /* the box is there */
#define PR_TIP_READY_MS 1030 /* the ring is full: it can be dismissed */
#define PR_TIP_CLOSE_MS 170
#define PR_TIP_LINES 14

enum { PR_TIP_TILE, PR_TIP_SIDE, PR_TIP_UNDER }; /* as GS_TIP_AT_* */

typedef struct {
    PrRect box;           /* with the frame */
    PrRect all;           /* everything it draws: the box, its shadow and the arrow */
    int arrow;            /* 0 none, 1 points left, 2 right, 3 up, 4 down */
    int ax, ay;           /* the arrow's point */
    int keep;             /* 1: nothing to dismiss */
    int n;
    char title[144], line[PR_TIP_LINES][216], dismiss[96];
    const PrFont *bold, *font;
} PrTip;

/* Lay it out. TEXT: '\n' ends a line; "\1NAME\1" is a button's picture
 * (pr_glyph.h). (x, y): PR_TIP_TILE the middle of the tile; PR_TIP_SIDE the
 * middle of the right edge of a part of the interface; PR_TIP_UNDER the
 * middle of its lower edge. */
void pr_tip_layout(PrTip *t, const PrFont *bold, const PrFont *font, const char *title, const char *text, const char *dismiss, int place, int x, int y, int keep);

/* Which picture shows OPEN ms after it came (and CLOSING ms after it was
 * dismissed, -1: not): the same number, the same picture. 0: nothing (gone). */
int pr_tip_phase(const PrTip *t, int open, int closing);
void pr_tip_draw(const PrTip *t, PrFrame *fb, int phase);

#endif
