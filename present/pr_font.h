/* gridcore present: the game's fonts as converted bitmap fonts (pack images
 * font/KEY, entries font:KEY; tools/convert/pack.py add_fonts). ASCII 32 to
 * 126, and the 24 letters and signs of the page Customize (font/KEY+) from
 * UTF-8 texts; the letters of the other languages: pr_lang.h; what no file
 * has draws as '?'. */
#ifndef PR_FONT_H
#define PR_FONT_H

#include "gd_pack.h"
#include "pr_board.h"

#define PR_FONT_CHARS 95
#define PR_FONT_MORE 24

typedef struct PrFont {
    GdImage im;     /* the glyph strip; row 0 holds the advances */
    int cell_w;     /* width of one cell */
    int height;     /* glyph rows (the image height - 1) */
    int ascent;     /* rows from the top to the baseline */
    int cap_top;    /* the first row with ink of 'E' (the top of the capitals) */
    GdImage more;   /* the second strip: PR_FONT_MORE characters */
    int more_w;     /* its cells' width; 0: the pack has none */
    int lang;       /* its number in the languages' glyph files (pr_lang_font) */
    uint8_t adv[PR_FONT_CHARS + PR_FONT_MORE];
} PrFont;

/* Load font KEY from the pack. 0 on success, -1 when the pack has none. */
int pr_font_load(PrFont *f, const GdPack *pack, const char *key);

/* The first line of TEXT in W pixels (longer when its first word is): its
   bytes, without the spaces at its end; *next: where the next line starts (the
   spaces or the line's end after it are left out). Breaks: pr_lang_word */
size_t pr_font_line(const PrFont *f, const char *text, int w, const char **next);

/* Where a line starts in a text of W pixels: 0, in a right-to-left language
   the rest of its width */
int pr_font_lead(const PrFont *f, const char *line, int w);

/* Tools: each text that is drawn goes to FN (NULL: off) */
void pr_font_watch(void (*fn)(const char *text, int cut)); /* CUT: pixels outside the clip */

/* The width of text in pixels ('\n' ends the line). */
int pr_font_width(const PrFont *f, const char *text);

/* The ink columns of text (alpha >= 8) relative to its start: *x0 the first,
   *x1 the last. Returns 0, or -1 when the text has no ink. */
int pr_font_ink(const PrFont *f, const char *text, int *x0, int *x1);

/* Draw one line with its top-left corner at (x, y) (the top of the cells),
   clipped to clip. Returns the width. */
int pr_font_draw(PrFrame *fb, const PrFont *f, int x, int y, const char *text, uint16_t color, PrRect clip);
/* the same, see-through: see 1 to 15, 15 is opaque */
int pr_font_draw_see(PrFrame *fb, const PrFont *f, int x, int y, const char *text, uint16_t color, int see, PrRect clip);

/* PR_FONT_POWER and a digit N in a text: the box "REACTOR" with N empty
   reactor slots, drawn as one word (tester 2026-12-25: "a box with the reactor
   core slot symbols labeled", for the pilots whose ability needs power).
   LABEL: its word (the Upgrades page's own; default REACTOR). */
#define PR_FONT_POWER '\x01'
void pr_font_power_label(const char *label);
/* The same as a strip of the size R (a portrait's lower edge): the word at the
   left, the slots at the right, narrower when they do not fit. TEXT: from
   PR_FONT_POWER. */
void pr_font_power_strip(PrFrame *fb, const PrFont *f, PrRect r, const char *text);

#endif
