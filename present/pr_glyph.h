/* gridcore presentation: controller button glyphs (our own drawing). The
 * game in controller mode names each action by its pad button; the Miyoo's
 * buttons carry the same labels, so the hints show
 * A, B, X and Y as coloured round buttons, the shoulder and system buttons
 * as small rounded plates, and the D-pad as a cross. */
#ifndef PR_GLYPH_H
#define PR_GLYPH_H

#include "pr_font.h"
#include "pr_text.h"

/* 1 when name is a button pr_glyph_draw knows ("A", "B", "X", "Y", "L1",
   "R1", "L2", "R2", "SELECT", "SEL", "START", "MENU", "UP / DOWN",
   "LEFT / RIGHT", "D-PAD"), else 0 */
int pr_glyph_known(const char *name);

/* the glyph's width for font f (its height: pr_glyph_height) */
int pr_glyph_width(const PrFont *f, const char *name);
int pr_glyph_height(const PrFont *f);

/* draw the glyph with its left edge at x, centred on the row cy; returns
   its width (0: not a known button, nothing drawn) */
int pr_glyph_draw(PrFrame *fb, const PrFont *f, int x, int cy, const char *name);

/* the glyph fitted into r (a face button: a disc of r's height, centred; a
   plate: r itself); dim: greyed (the action is not available now) */
void pr_glyph_draw_in(PrFrame *fb, const PrFont *f, PrRect r, const char *name, int dim);

/* 1: pr_hint_line draws nothing (a backdrop for an overlay: the screen
   behind without its button hints; tester 2026-12-02) */
extern int pr_hints_off;

/* the y to give pr_font_draw so that the capitals of f sit centred on cy */
int pr_text_y_centred(const PrFont *f, int cy);

/* A hint line: segments split by four spaces; a segment "KEYS: WORDS" whose
   KEYS are buttons (several joined by " OR ") is drawn as glyphs and the
   words, any other segment as plain text. Measure (draw 0) or draw, centred
   on cx; returns the width. */
extern int pr_hint_gap; /* between two hints, 16; the caller puts it back */
int pr_hint_line(PrFrame *fb, const PrFont *f, int cx, int cy, const char *hint, uint16_t color, int draw);

#endif
