/* gridcore core: movement (reachable tiles).
 *
 * Evidence: Board:GetReachable lists from recorder run 5 (docs/research/rules.md,
 * "Movement"). Cases with no evidence are reported, not guessed.
 */
#ifndef GC_MOVE_H
#define GC_MOVE_H

#include "gc_state.h"

typedef struct {
    int count;
    GcPoint tiles[GC_BOARD_MAX * GC_BOARD_MAX]; /* row order (y, then x) */
} GcPointSet;

enum {
    GC_REACH_OK = 0,
    GC_REACH_UNVERIFIED = 1, /* the search met a case with no evidence yet; result may be wrong */
    GC_REACH_BAD_PAWN = -1,  /* no such pawn, or not on the board */
};

/* Tiles that pawn pawn_id can move to with the given move speed and path
 * profile (Pawn:GetMoveSpeed, Pawn:GetPathProf). The start tile is not included. */
int gc_reachable(const GcState *st, int32_t pawn_id, int speed, int profile, GcPointSet *out);

/* A shortest path of pawn pawn_id to tile to over the tiles that pawn can
 * pass (the rules of gc_reachable), at most speed steps: the tiles after the
 * start, to last, written to out (at most max); returns their count, or 0
 * when there is none (to is the start tile, a jumper or leaper: no ground
 * path). Of several shortest paths: M15, gc_shortest_path. */
int gc_move_path(const GcState *st, int32_t pawn_id, int speed, int profile, GcPoint to, GcPoint *out, int max);

/* The game's shortest path (Board:GetPath) from one tile to another for a unit
 * of ME's team: the tiles after from, to last; the count, 0 when there is none
 * or more than max. The two ends themselves always pass. */
int gc_shortest_path(const GcState *st, const GcPawn *me, GcPoint from, GcPoint to, int profile, GcPoint *out, int max);

int gc_point_set_has(const GcPointSet *set, GcPoint p);

#endif
