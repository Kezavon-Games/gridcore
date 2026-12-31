/* gridcore present: the pixel loops all pictures go through (2026-12-24,
 * docs/research/performance.md). One row at a time; the caller clips.
 *
 * Written with the compiler's vector types (8 pixels at once): NEON on the
 * Miyoo, SSE2 on the PC, one source, so the PC's tests run the same code.
 * GRIDCORE_PLAIN_BLIT builds the plain loops (the reference of
 * tests/present/test_blit.c; a compiler without vector types gets them too).
 * Each result is equal to the plain loop's to the bit. */
#ifndef PR_BLIT_H
#define PR_BLIT_H

#include <stdint.h>

#include "pr_board.h"

/* c times 0xRRGGBB / 255 a channel. The half step that RGB565 cut off (7/16 of
   a 5-bit step, 3/8 of a 6-bit step) is given back first: without it each
   tinted picture was a step too dark. */
static inline uint16_t pr_mul565(uint16_t c, uint32_t rgb)
{
    unsigned tr = rgb >> 16 & 255u, tg = rgb >> 8 & 255u, tb = rgb & 255u;
    unsigned r = ((c >> 11) * tr + (tr * 7u >> 4)) / 255u, g = ((c >> 5 & 63u) * tg + (tg * 3u >> 3)) / 255u, b = ((c & 31u) * tb + (tb * 7u >> 4)) / 255u;
    return (uint16_t)(r << 11 | g << 5 | b);
}

/* A pixel's 4 bits of alpha in 256ths. The shadows in the game's art are black
   at 77 of 255 (some at 122 to 127): the 4 bits cut that to 68 (and 119), a
   shadow a step too light; a black pixel gets its strength back. */
static inline unsigned pr_alpha256(uint16_t s, unsigned a)
{
    return ((a * 273u + 8u) >> 4) + (s ? 0u : a == 4 ? 9u : a == 7 ? 6u : 0u);
}

/* s over d, a of 256. + 112: the 7/16 of a step that RGB565 cut off, as in
   pr_mul565; a black pixel lost nothing. */
static inline uint16_t pr_blend256(uint16_t s, uint16_t d, unsigned a)
{
    unsigned q = 256u - a, up = 112u - (s ? 0u : a * 7u >> 4);
    unsigned r = ((s >> 11) * a + (d >> 11) * q + up) >> 8, g = ((s >> 5 & 63u) * a + (d >> 5 & 63u) * q + up) >> 8, b = ((s & 31u) * a + (d & 31u) * q + up) >> 8;
    return (uint16_t)(r << 11 | g << 5 | b);
}

/* n pixels of src over dst where the mask has a bit; src and mask are the
   image's row from its first column, sx the first column to draw */
void pr_row_mask1(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n);
/* the same with 4 bits of alpha per pixel: pr_blend256 */
void pr_row_mask4(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n);
/* dst = src times 0xRRGGBB / 255 a channel: pr_mul565 */
void pr_row_mul(uint16_t *dst, const uint16_t *src, int n, uint32_t rgb);
/* the same mask with a fade k (0 to 256), the alpha in 256ths:
   a = ((m 273 + 8) / 16) k / 256, then (s a + d (256 - a) + 128) / 256 */
void pr_row_fade4(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n, int k);
/* pr_row_mask4 weaker: k / 16 of its alpha (1 to 16), a = pr_alpha256 k / 16 */
void pr_row_faint4(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n, int k);
/* one colour c with a of 256 (256: as it is) where the image is solid: the
   outlines (four copies of each unit). flat4: 4 bits of alpha, 12 and more are
   solid (not the soft shadow in the art); flat1: a bit for each pixel */
void pr_row_flat4(uint16_t *dst, const uint8_t *mask, int sx, int n, uint16_t c, unsigned a);
void pr_row_flat1(uint16_t *dst, const uint8_t *mask, int sx, int n, uint16_t c, unsigned a);
/* the pixels of src that are not key */
void pr_row_key(uint16_t *dst, const uint16_t *src, int n, uint16_t key);
void pr_row_fill(uint16_t *dst, int n, uint16_t c);
/* 0x00RRGGBB, the row turned: dst[n - 1 - i] is src[i] */
void pr_row_xrgb_turned(uint32_t *dst, const uint16_t *src, int n);
/* the first and the last pixel that is not key (gone: that is key now and
   was not in old);
   0: none, *x0 and *x1 are left */
int pr_row_ink(const uint16_t *row, int n, uint16_t key, int *x0, int *x1);
int pr_row_gone(const uint16_t *old, const uint16_t *row, int n, uint16_t key, int *x0, int *x1);

/* the plain loops, for the test */
void pr_row_mask1_plain(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n);
void pr_row_mask4_plain(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n);
void pr_row_mul_plain(uint16_t *dst, const uint16_t *src, int n, uint32_t rgb);
void pr_row_fade4_plain(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n, int k);
void pr_row_faint4_plain(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n, int k);
void pr_row_flat4_plain(uint16_t *dst, const uint8_t *mask, int sx, int n, uint16_t c, unsigned a);
void pr_row_flat1_plain(uint16_t *dst, const uint8_t *mask, int sx, int n, uint16_t c, unsigned a);
void pr_row_key_plain(uint16_t *dst, const uint16_t *src, int n, uint16_t key);
void pr_row_xrgb_turned_plain(uint32_t *dst, const uint16_t *src, int n);

/* What to send to the display for the rectangles rects of the picture fb: the
   same, but a whole picture after a whole picture is only the parts that are
   not as before (the menus draw all when a small part moves; 2026-12-24).
   When nearly all of it differs, the next pictures are sent without a look.
   0: the display shows it already. out holds PR_SHOWN_RECTS. */
#define PR_SHOWN_RECTS 12
typedef struct {
    uint16_t px[640 * 480]; /* the last whole picture */
    int ok, wait;
} PrShown;
int pr_shown_change(PrShown *s, const PrFrame *fb, const PrRect *rects, int n, PrRect *out);

#endif
