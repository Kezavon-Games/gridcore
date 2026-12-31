/* gridcore presentation: the Button Layout page of Options (tester 2026-11-28:
 * "a controls image with a labeled miyoo would be a good addition to the
 * options menu"; 2026-12-30: "could look much better"). Our own drawing of the
 * Miyoo Mini's front, in the frame of the Options page, with the screen that the
 * player left on its display and the battle actions of design notes section 10 beside
 * the buttons. */
#ifndef PR_CONTROLS_H
#define PR_CONTROLS_H

#include "pr_font.h"
#include "pr_text.h"

typedef struct {
    const PrFont *title, *text, *small; /* small: a text that is too long, the hint line; any may be NULL */
    const uint16_t *behind;             /* 640 x 480: the screen that the display shows (NULL: dark) */
} PrControls;

/* draw the whole 640 x 480 page */
void pr_controls_draw(PrFrame *fb, const PrControls *c);

#endif
