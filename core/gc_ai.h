/* gridcore core: the enemy choice from its scores (G7 step 6a).
 *
 * The rules measured in docs/research/g5-enemy-choice.md (results 10 to 14);
 * 327 of 327 watched choices and 272 of 272 next seeds are exact:
 *   - the engine scores the candidate tiles in x, then y order, the start
 *     tile last; a tile's total is its position score (ScorePositioning) plus
 *     its best target score (GetTargetScore), each rounded to a whole number,
 *     half to even; the position score alone when it has no target;
 *   - the pawn's last target (targetHistory) scores 1 less from every tile
 *     (measured: more than 0, less than 5; it replaces result 12's rule);
 *   - the first list: the tiles with the top total in that order;
 *   - the second list: the tiles that were the first list before the last
 *     better total came, without those on the x = 0 edge;
 *   - the generator: srand(seed); P draws, one for each tile whose best
 *     target score is above 0 (it picks one of the tile's best targets);
 *     first[r % n]; when the second list has a tile, one draw more: a
 *     multiple of 4 takes a tile of the second list instead (r % n, refused
 *     and tried again without it when its total is 5 or less); the next draw
 *     is the seed of the next enemy. The MSVC generator:
 *     s = s * 214013 + 2531011, output (s >> 16) & 0x7fff.
 * Which edge tiles are options is the caller's part (gs_enemy_options, result 15).
 * No heap, no I/O.
 */
#ifndef GC_AI_H
#define GC_AI_H

#include <stdint.h>

#include "gc_state.h"

#define GC_AI_TARGETS 32

typedef struct {
    GcPoint tile;
    double pos; /* ScorePositioning */
    int ntargets;
    GcPoint targets[GC_AI_TARGETS]; /* in the engine's call order */
    double scores[GC_AI_TARGETS];   /* GetTargetScore */
    int pre; /* draws the scoring of this tile's targets makes before the tile's own draw: 3 per unit
                that a weapon's score tests on a tile (G5 result 15: Board:GetDeployLocScore) */
} GcAiOption;

enum {
    GC_AI_TARGET_TIE = 1 << 0, /* several best targets from the chosen tile: the tile's draw took one */
    GC_AI_EDGE_TOP = 1 << 1,   /* a tile at x = max, y = 0 or y = max has the top total (for the log) */
    GC_AI_NO_WEAPON = 1 << 2,  /* no option has a target: P is 0 */
    GC_AI_PARTIAL_TARGETED = 1 << 3, /* set by the script layer: a queued pawn had no known target (replays) */
    GC_AI_SECOND = 1 << 4, /* the tile is from the second list (1 in 4) */
};

typedef struct {
    GcPoint tile;
    GcPoint target; /* (-1, -1): no target */
    int ties;       /* length of the tie list */
    int draws;      /* P */
    uint32_t next_seed;
    int flags;
} GcAiChoice;

/* The choice of an enemy on tile start. options: the scored tiles in any
   order (sorted here: x, then y, the start tile last); history: the last
   target, or NULL. Returns 0, or -1 when there is no option. */
int gc_ai_choose(GcAiOption *options, int n, GcPoint start, const GcPoint *history, int width, int height,
                 uint32_t seed, GcAiChoice *out);

/* The whole total of an option. */
int gc_ai_total(const GcAiOption *o, const GcPoint *history);

#define GC_AI_GOOD 5 /* above this: a second-list tile can be taken, and edge tiles are no longer scored */

/* Output k (0 = the first) of the MSVC generator after srand(seed). */
int gc_ai_draw(uint32_t seed, int k);

#endif
