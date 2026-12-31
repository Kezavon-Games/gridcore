/* gridcore core: movement. Every rule names its evidence. */
#include "gc_move.h"

#include <stdlib.h>
#include <string.h>

/* Engine terrain values (constants recorded in run 1). */
enum { T_ROAD = 0, T_BUILDING = 1, T_UNKNOWN2 = 2, T_WATER = 3, T_MOUNTAIN = 4, T_FOREST = 6, T_ICE = 5, T_SAND = 7, T_HOLE = 9 };

/* Path profile bits. Profiles with non-empty recorded reach lists: 16
 * (ArchiveArtillery), 18 (mechs), 96 (ground enemies), 97 (flyers), 98
 * (FireflyBoss). Only these are verified (34, Dam_Pawn, only had speed 0). */
enum { PROF_FLYER = 1, PROF_WATER = 2 };

static int verified_profile(int profile)
{
    return profile == 16 || profile == 18 || profile == 20 || profile == 96 || profile == 97 || profile == 98;
}
/* M14 (G1, logs 0060 to 0087: 1845 of 1853 lists exact): profile 20 (mechs,
 * value 16 + 4) passes through every pawn and enters water. With enemies
 * blocking, 42.7 % exact; with water blocked, 54.2 %. M16: so does profile 4
 * (PATH_ROADRUNNER, no team; Board:GetPath of the last battle's crossing
 * path): 29 of 31 recorded paths exact; units block 10, water blocks 15
 * (2026-12-23). With units in the way a full board had no path at all and the
 * script searched without end. */
static int passes_pawns(int profile)
{
    return profile == 20 || profile == 4;
}

/* M7: a pawn also occupies its extra tiles (type field ExtraSpaces).
 * M12: a destroyed pawn that stays on the board (D8, D12) over a chasm does not
 * occupy its tile: it fell in (run 22: flyers could stop on the chasm under a
 * destroyed TankMech in 29 reach lists). */
static const GcPawn *pawn_on(const GcState *st, GcPoint p)
{
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *o = &st->pawns[i];
        if (!gc_pawn_covers(o, p))
            continue;
        if (o->health <= 0 && (o->flags & GC_PAWN_DEAD) && gc_tile_c(st, o->pos)->terrain == T_HOLE)
            continue;
        return o;
    }
    return NULL;
}

/* Rule M5 (weak evidence, 2 lists): during deployment (turn 0), mechs that are
 * still being placed (active) do not block other pawns. */
static const GcPawn *blocker_on(const GcState *st, GcPoint p)
{
    const GcPawn *o = pawn_on(st, p);
    if (o && st->turn == 0 && (o->flags & GC_PAWN_MECH) && (o->flags & GC_PAWN_ACTIVE))
        return NULL;
    return o;
}

/* Can the pawn pass through tile p? Sets *unverified for terrain with no evidence. */
static int can_enter(const GcState *st, const GcPawn *me, int profile, GcPoint p, int *unverified)
{
    const GcTile *t = gc_tile_c(st, p);
    /* M1: flyers pass over every tile and every pawn. */
    if (profile & PROF_FLYER)
        return 1;
    switch (t->terrain) {
    case T_ROAD:
    case T_FOREST:
    case T_SAND:
    case T_UNKNOWN2: /* value 2: no TERRAIN_* constant has it; meaning unknown */
    case T_ICE:      /* M9 (run 10) */
        break; /* M2: passable */
    case T_BUILDING:
    case T_MOUNTAIN:
        return 0; /* M2: block ground pawns */
    case T_HOLE:
        return 0; /* M8: chasm blocks ground pawns (profiles 18 and 96, run 10) */
    case T_WATER:
        if (!(profile & PROF_WATER) && !passes_pawns(profile))
            return 0; /* M3; M14 */
        break;
    default:
        *unverified = 1; /* lava, ice, acid, ...: no evidence yet */
        break;
    }
    /* M4: enemy pawns block; allied pawns can be passed through, except
     * allied pawns whose type has NonGrid = true (M6). */
    const GcPawn *o = blocker_on(st, p);
    if (o && !passes_pawns(profile) && (o->team != me->team || (o->flags & GC_PAWN_NONGRID)))
        return 0;
    return 1;
}

/* Can the pawn end its move on tile p? */
static int can_stop(const GcState *st, int profile, GcPoint p, int *unverified)
{
    const GcTile *t = gc_tile_c(st, p);
    if (pawn_on(st, p))
        return 0; /* M4: never on an occupied tile (deploying mechs included) */
    if (profile & PROF_FLYER) {
        if (t->terrain == T_BUILDING || t->terrain == T_MOUNTAIN)
            return 0; /* M1: flyers do not stop on buildings or mountains */
        if (t->terrain != T_ROAD && t->terrain != T_WATER && t->terrain != T_FOREST && t->terrain != T_SAND &&
            t->terrain != T_UNKNOWN2 && t->terrain != T_HOLE && t->terrain != T_ICE) /* M8, M9 */
            *unverified = 1;
    }
    return 1;
}

/* M10: a jumper (type Jumper = true, Leaper1, run 11) lands on any tile within
 * `speed` steps (Manhattan distance); what is between does not matter. It does
 * not land on a pawn, a building, a mountain or water. Seen: profile 102 only,
 * landing tiles road, forest, ice and terrain 2 (runs 11 and 14), and sand
 * (G1, logs 0052 to 0087: 31635 sand tiles allowed, none refused).
 * M13 (G1): profile 103 (Burrower1, Burrower2) moves the same way, but does
 * not land on ice or a chasm: logs 0052 to 0087, 6338 lists, no tile beyond the
 * Manhattan range, ice refused 8742 times and never allowed. */
static int jumper_reach(const GcState *st, const GcPawn *me, int speed, int profile, GcPointSet *out)
{
    int unverified = profile != 102 && profile != 103;
    for (int y = 0; y < st->height; y++)
        for (int x = 0; x < st->width; x++) {
            int d = abs(x - me->pos.x) + abs(y - me->pos.y);
            GcPoint p = { (int8_t)x, (int8_t)y };
            if (d == 0 || d > speed || pawn_on(st, p))
                continue;
            switch (gc_tile_c(st, p)->terrain) {
            case T_ROAD:
            case T_FOREST:
            case T_SAND:     /* G1 */
            case T_UNKNOWN2: /* run 14 */
                break;
            case T_ICE: /* run 14; M13 */
                if (profile == 103)
                    continue;
                break;
            case T_BUILDING:
            case T_MOUNTAIN:
            case T_WATER:
                continue;
            case T_HOLE: /* G1: 7820 (102) and 1641 (103) chasm tiles refused, none allowed */
                if (profile == 102 || profile == 103)
                    continue;
                unverified = 1;
                continue;
            default:
                unverified = 1; /* sand, ice, chasm, ...: no jumper evidence */
                continue;
            }
            if (me->extra_count > 0)
                unverified = 1;
            out->tiles[out->count++] = p;
        }
    return unverified ? GC_REACH_UNVERIFIED : GC_REACH_OK;
}

int gc_reachable(const GcState *st, int32_t pawn_id, int speed, int profile, GcPointSet *out)
{
    out->count = 0;
    const GcPawn *me = NULL;
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].id == pawn_id)
            me = &st->pawns[i];
    if (!me || !gc_in_board(st, me->pos))
        return GC_REACH_BAD_PAWN;

    int unverified = !verified_profile(profile);
    if ((me->flags & GC_PAWN_JUMPER) || profile == 103)
        return jumper_reach(st, me, speed, profile, out);
    int8_t dist[GC_BOARD_MAX * GC_BOARD_MAX];
    GcPoint queue[GC_BOARD_MAX * GC_BOARD_MAX];
    memset(dist, -1, sizeof dist);
    int head = 0, tail = 0;
    dist[me->pos.y * st->width + me->pos.x] = 0;
    queue[tail++] = me->pos;
    static const int8_t dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    /* Breadth-first search: one step per tile, up to speed steps. */
    while (head < tail) {
        GcPoint c = queue[head++];
        int d = dist[c.y * st->width + c.x];
        if (d >= speed)
            continue;
        for (int k = 0; k < 4; k++) {
            GcPoint n = { (int8_t)(c.x + dx[k]), (int8_t)(c.y + dy[k]) };
            if (!gc_in_board(st, n) || dist[n.y * st->width + n.x] >= 0)
                continue;
            if (!can_enter(st, me, profile, n, &unverified))
                continue;
            dist[n.y * st->width + n.x] = (int8_t)(d + 1);
            queue[tail++] = n;
        }
    }
    for (int y = 0; y < st->height; y++)
        for (int x = 0; x < st->width; x++) {
            GcPoint p = { (int8_t)x, (int8_t)y };
            if (dist[y * st->width + x] > 0 && can_stop(st, profile, p, &unverified))
                out->tiles[out->count++] = p;
        }
    return unverified ? GC_REACH_UNVERIFIED : GC_REACH_OK;
}

int gc_shortest_path(const GcState *st, const GcPawn *me, GcPoint from, GcPoint to, int profile, GcPoint *out, int max)
{
    if (!gc_in_board(st, from) || !gc_in_board(st, to) || (from.x == to.x && from.y == to.y))
        return 0;
    int unverified = 0, w = st->width;
    int8_t dist[GC_BOARD_MAX * GC_BOARD_MAX]; /* the steps to the end */
    GcPoint queue[GC_BOARD_MAX * GC_BOARD_MAX];
    memset(dist, -1, sizeof dist);
    int head = 0, tail = 0;
    dist[to.y * w + to.x] = 0;
    queue[tail++] = to;
    static const int8_t dx[4] = { -1, 0, 0, 1 }, dy[4] = { 0, -1, 1, 0 };
    while (head < tail && dist[from.y * w + from.x] < 0) {
        GcPoint c = queue[head++];
        for (int k = 0; k < 4; k++) {
            GcPoint n = { (int8_t)(c.x + dx[k]), (int8_t)(c.y + dy[k]) };
            if (!gc_in_board(st, n) || dist[n.y * w + n.x] >= 0 ||
                (!(n.x == from.x && n.y == from.y) && !can_enter(st, me, profile, n, &unverified)))
                continue;
            dist[n.y * w + n.x] = (int8_t)(dist[c.y * w + c.x] + 1);
            queue[tail++] = n;
        }
    }
    int len = dist[from.y * w + from.x];
    if (len <= 0 || len > max)
        return 0;
    /* M15: of the steps that stay on a shortest path the first of left, up,
       down, right (lab probe 2026-12-22: Board:GetPath of 315 pairs with
       profile 97, all equal, and 315 with 96, 313 equal) */
    GcPoint c = from;
    for (int i = 0; i < len; i++)
        for (int k = 0; k < 4; k++) {
            GcPoint n = { (int8_t)(c.x + dx[k]), (int8_t)(c.y + dy[k]) };
            if (gc_in_board(st, n) && dist[n.y * w + n.x] == len - 1 - i) {
                out[i] = c = n;
                break;
            }
        }
    return len;
}

int gc_move_path(const GcState *st, int32_t pawn_id, int speed, int profile, GcPoint to, GcPoint *out, int max)
{
    const GcPawn *me = NULL;
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].id == pawn_id)
            me = &st->pawns[i];
    int unverified = 0;
    if (!me || (me->flags & GC_PAWN_JUMPER) || profile == 103 || !gc_in_board(st, to) ||
        !can_enter(st, me, profile, to, &unverified))
        return 0;
    return gc_shortest_path(st, me, me->pos, to, profile, out, speed < max ? speed : max);
}

int gc_point_set_has(const GcPointSet *set, GcPoint p)
{
    for (int i = 0; i < set->count; i++)
        if (set->tiles[i].x == p.x && set->tiles[i].y == p.y)
            return 1;
    return 0;
}
