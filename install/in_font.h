/* The game's outline fonts (TrueType) as strips of letters for the interface:
 * the same result as tools/convert/ttf.py and pack.py font_image. */
#ifndef IN_FONT_H
#define IN_FONT_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const unsigned char *d;
    size_t n;
    uint32_t head, hhea, cmap, hmtx, loca, glyf, sub; /* sub: the cmap's part of format 4 */
    int upem, ascent, descent, nhm, long_loca;
} InFont;

int in_font_open(InFont *f, const unsigned char *data, size_t n); /* 0, or -1: not such a font */

/* The strip of the characters chars[count]: RGBA (the caller frees), row 0 the advances.
 * spare: the font for a character that f has not (or NULL). ascent: in pixels. */
unsigned char *in_font_strip(const InFont *f, const InFont *spare, const uint16_t *chars, int count, int size, int tracking,
                             int *w, int *h, int *ascent);

/* One letter: the covered parts of 16 of each pixel (the caller frees), rows from the ascent
 * line down. 0; 1: the font has no such letter; -1: no memory */
typedef struct {
    int adv, w, h, ascent;
    unsigned char *share;
} InLetter;
int in_font_letter(const InFont *f, uint32_t c, int size, InLetter *out);

#endif
