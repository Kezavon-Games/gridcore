/* gridcore present: a small built-in 5 x 7 bitmap font for tools and debug
 * text (our own design, not game art). Cell 6 x 8 pixels. Lowercase letters
 * draw as uppercase; characters without a glyph draw as '?'. The game's own
 * fonts come with G7 step 6 (converted bitmap fonts). */
#ifndef PR_TEXT_H
#define PR_TEXT_H

#include "pr_board.h"

#define PR_CHAR_W 6
#define PR_CHAR_H 8

/* Draw text with its top-left corner at (x, y), clipped to clip. Returns the
   width in pixels. */
int pr_text(PrFrame *fb, int x, int y, const char *text, uint16_t color, PrRect clip);
void pr_fill(PrFrame *fb, PrRect r, uint16_t color); /* clipped to the frame */

#endif
