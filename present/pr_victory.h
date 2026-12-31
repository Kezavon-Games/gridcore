/* The victory scene after the final cave (Mission_Final_Cave, MissionEnd):
 * the explosion, the first battle's island with its hole and the light out of
 * it, the Earth with the sunrise, and the way down to the Victory page.
 * Every time and place here is measured in the VM video of 2026-12-22
 * (vrec_20261222_215416.gcv, 21:54:36 to 21:55:17; docs/research/
 * anim-audit.md). The art is in the lava set's pack (tools/convert/pack.py,
 * victory_images). No sprite is scaled here: the converter makes the sizes. */
#ifndef PR_VICTORY_H
#define PR_VICTORY_H

#include "gc_state.h"
#include "gd_pack.h"
#include "pr_board.h"

/* the explosion: it opens from the bomb; all white after PR_BLAST_WHITE_MS,
   the next picture comes out of the white after PR_BLAST_MS */
#define PR_BLAST_SIZES 12
#define PR_BLAST_WHITE_MS 610
#define PR_BLAST_MS 1500
#define PR_BLAST_UP 23 /* its middle over the middle of the bomb's tile */
/* which size shows t ms after the start: 0 to PR_BLAST_SIZES - 1, -1 none
   yet, PR_BLAST_SIZES: white */
int pr_blast_size(int t);
/* the size's picture with its middle at (cx, cy); 0, -1: not in the pack */
int pr_blast_draw(const GdPack *pack, int size, int cx, int cy, PrFrame *fb);

/* the board alone (640 x 480 pixels) as it is now; work: a board to draw with */
void pr_board_still(const PrBoard *b, const GcState *st, PrBoard *work, uint16_t *pix);

/* the island with its hole: the picture, and how deep (x + y) the front tile
   is that shows at each pixel (0: none in front of any hole) */
typedef struct {
    int n;
    struct {
        int16_t x, y; /* the lower corner of the hole's tile */
        uint8_t depth;
    } hole[GC_BOARD_MAX * GC_BOARD_MAX];
    uint16_t pix[640 * 480];
    uint8_t front[640 * 480];
} PrIsland;
/* from the battle's board after its tiles fell away (pr_board_bounce,
   PR_BOUNCE_FALL); work is a board to draw with. The holes' count */
int pr_island_make(const PrBoard *b, const GcState *st, PrBoard *work, PrIsland *out);

/* the scene, ms after its first picture (all white) */
#define PR_ISLAND_CLEAR_MS 1450  /* out of the white */
#define PR_LIGHT_MS 3170         /* the light starts to rise */
#define PR_LIGHT_UP_MS 410       /* all of it is up; slower and slower (a quarter sine) */
#define PR_LIGHT_ROWS(h) ((h) * 202 / 469) /* the part of the column over the tile's lower corner (12 strips of 9 pictures fitted: 1 to 8 % off) */
#define PR_LIGHT_WHITE_MS 3580   /* the white comes back ... */
#define PR_LIGHT_WHITE_END 4030
#define PR_EARTH_MS 4500         /* the Earth out of the white */
#define PR_EARTH_CLEAR_MS 900
#define PR_SUN_MS 5430           /* the sun comes round the Earth */
#define PR_SUN_UP_MS 3000
#define PR_RISE_MS 9130          /* the picture moves up, faster for PR_RISE_EASE_MS */
#define PR_RISE_EASE_MS 1200
#define PR_RISE_PX 48            /* the page, pixels a second (the game's 36.4 of 360 rows) */
#define PR_RISE_EARTH_PX 73      /* the Earth (twice the page's 36.4: its art is not on our larger page) */
/* how far something with this speed is up, ms after PR_RISE_MS */
int pr_rise_px(int t, int px_s);

/* the light, the first `ms` of its way up, over the island in fb */
void pr_island_light(const GdPack *pack, const PrIsland *is, int ms, PrFrame *fb);
/* src towards white: white 0 to 32 */
void pr_white(const uint16_t *src, int white, uint16_t *out);
/* the Earth: sun 0 to 256 (how far the sun is round it), up: pixels */
void pr_earth_draw(const GdPack *pack, int stars, int sun, int up, PrFrame *fb);

#endif
