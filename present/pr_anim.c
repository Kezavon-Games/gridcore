/* gridcore present: short animations. See pr_anim.h. */
#include "pr_cap.h"
#include "pr_anim.h"

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

#include "pr_board.h"

enum { T_BUILDING = 1, T_MOUNTAIN = 4 }; /* engine terrain values (recorder) */

static PrAnimLength g_length; /* set once by the caller (the pack lookup) */
static void *g_length_ctx;
static void frame_fx(PrAnim *a, GcPoint at, int kind, int dx, int dy, const char *name);
static void frame_fx_at(PrAnim *a, int k, GcPoint at, int kind, const char *name);
/* 1: this row's damage falls on a living unit whose armor stops all of it
   (VM video 2026-12-23 05:20:58) */
static int armor_stops(const GcState *before, const GcState *after, const GcDamage *row)
{
    if (row->moves || row->damage != 1 || !gc_in_board(before, (GcPoint){ row->x, row->y }))
        return 0;
    const GcPawn *p = gc_pawn_at((GcState *)before, (GcPoint){ row->x, row->y }), *z = p ? gc_pawn_find((GcState *)after, p->id) : NULL;
    return p && z && p->health > 0 && z->health == p->health && !(z->flags & GC_PAWN_DEAD) &&
           !(p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN | GC_PAWN_ACID)) && pr_armored(before, p);
}

/* 1: its armor makes the hit smaller: the same shell, no longer rest (VM
   recording 2026-12-30, Jelly_Armor1: 2 damage, 1 health lost) */
static int armor_takes(const GcState *before, const GcState *after, const GcDamage *row)
{
    if (row->moves || row->damage < 2 || !gc_in_board(before, (GcPoint){ row->x, row->y }))
        return 0;
    const GcPawn *p = gc_pawn_at((GcState *)before, (GcPoint){ row->x, row->y }), *z = p ? gc_pawn_find((GcState *)after, p->id) : NULL;
    return p && z && p->health > z->health && z->health > 0 && !(z->flags & GC_PAWN_DEAD) &&
           !(p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN | GC_PAWN_ACID)) && pr_armored(before, p);
}

/* the unit that this row heals, not a mech (their repair starts with the
   button press); NULL: none */
static const GcPawn *row_heals(const GcState *before, const GcState *after, const GcDamage *row)
{
    if (row->moves || row->damage >= 0 || row->damage <= -100 || !gc_in_board(before, (GcPoint){ row->x, row->y }))
        return NULL;
    const GcPawn *p = gc_pawn_at((GcState *)before, (GcPoint){ row->x, row->y }), *z = p ? gc_pawn_find((GcState *)after, p->id) : NULL;
    return p && z && !(p->flags & GC_PAWN_MECH) && p->health > 0 && z->health > p->health ? p : NULL;
}

static void attack_frames(PrAnim *a, const GcState *before, const GcState *after, GcPoint from, const GcDamage *rows,
                          const GsRowFx *fx, int n);

void pr_anim_clear(PrAnim *a)
{
    a->n = 0;
    a->cur = 0;
    a->at = 0;
    a->nhp0 = 0;
}

int pr_anim_add(PrAnim *a, const GcState *st, const uint8_t *marks, int ms)
{
    if (a->n >= PR_ANIM_MAX) {
        pr_cap_full("animation frames");
        return -1;
    }
    PrAnimFrame *f = &a->f[a->n++];
    f->st = *st;
    if (marks)
        memcpy(f->marks, marks, sizeof f->marks);
    else
        memset(f->marks, 0, sizeof f->marks);
    f->ms = (uint16_t)ms;
    memset(f->dmg, 0, sizeof f->dmg);
    f->nfx = 0;
    f->nslide = 0;
    f->label_x = f->label_y = -1;
    f->label_blocked = 0;
    f->arc_fx = -1;
    f->retreat = 0;
    f->env_off = 0;
    f->self_aim = 0;
    f->env_end = 0;
    f->env_rest = 0;
    f->face_id = 0;
    f->face_dx = 0;
    f->walk[0] = 0;
    return 0;
}

void pr_anim_env_step(PrAnim *a, int n0, const GcState *before, const GcState *after, const GcDamage *rows,
                      const GsRowFx *fx, int n)
{
    if (n0 < 0 || a->n <= n0)
        return;
    a->f[n0].env_off = 2;
    memset(a->f[n0].env_tiles, 0, sizeof a->f[n0].env_tiles);
    for (int i = 0; i < n; i++)
        if (gc_in_board(after, (GcPoint){ rows[i].x, rows[i].y })) /* a chasm too: bare for 0.53 s, then it sinks (Seismic, VM video 2026-12-23 09:52:25) */
            a->f[n0].env_tiles[rows[i].y] |= (uint8_t)(1u << rows[i].x);
    int same = before->pawn_count == after->pawn_count;
    for (int i = 0; same && i < after->width * after->height; i++)
        same = !pr_anim_tile_changed(before, after, i % after->width, i / after->width);
    for (int i = 0; same && i < after->pawn_count; i++)
        same = before->pawns[i].health == after->pawns[i].health && before->pawns[i].pos.x == after->pawns[i].pos.x &&
               before->pawns[i].pos.y == after->pawns[i].pos.y;
    int shots = 0;
    /* the script's own delay runs on an empty tile too: a lightning storm's
       strikes come 1.83 s apart (VM video 2026-12-23 08:34:40) */
    for (int k = 0; fx && k < n; k++)
        shots |= fx[k].delay > 0;
    for (int k = n0; k < a->n; k++)
        for (int e = 0; e < a->f[k].nfx; e++)
            shots |= a->f[k].fx[e].kind == PR_ANIM_FX_IMAGE;
    if (same && !shots) { /* nothing to wait for */
        for (int k = n0; k < a->n; k++)
            a->f[k].ms = 33; /* one picture of the device: its strips still start */
        a->f[a->n - 1].env_end = 2;
    } else {
        a->f[a->n - 1].env_end = 1;
        PrAnimFrame *f = &a->f[a->n - 1];
        for (int k = 0; fx && k < n; k++)
            if (strncmp(fx[k].anim, "LightningBolt", 13) == 0) {
                f->env_rest = PR_ANIM_ENV_END_BOLT_MS;
                if (a->n == n0 + 2) /* the next step starts 0.84 s after the strike */
                    f->ms = PR_ANIM_ENV_BOLT_MS - PR_ANIM_ENV_GAP_MS;
            } else if (fx[k].kind == GS_FX_AIRSTRIKE || fx[k].kind == GS_FX_AIRSTRIKE_Y)
                f->env_rest = PR_ANIM_ENV_END_BOMB_MS;
            else if (rows[k].frozen == 1 && !f->env_rest)
                f->env_rest = PR_ANIM_ENV_END_ICE_MS;
    }
}

int pr_anim_env_column(PrAnim *a, int n0, const GcState *before, const GcDamage *rows, int n)
{
    uint8_t hole[GC_BOARD_MAX] = { 0 }, any = 0;
    for (int i = 0; i < n; i++)
        if (rows[i].terrain == 9 && gc_in_board(before, (GcPoint){ rows[i].x, rows[i].y })) {
            hole[rows[i].y] |= (uint8_t)(1u << rows[i].x);
            any = 1;
        }
    if (!any || n0 < 0 || a->n <= n0)
        return 0;
    a->f[n0].env_off = 2;
    for (int y = 0; y < GC_BOARD_MAX; y++)
        a->f[n0].env_tiles[y] = (uint8_t)~hole[y];
    int last = -1, ms = 0;
    for (int k = n0; k < a->n; k++) {
        const GcState *was = k == n0 ? before : &a->f[k - 1].st, *now = &a->f[k].st;
        for (int i = 0; i < now->width * now->height; i++)
            if (now->tiles[i].terrain == 9 && was->tiles[i].terrain != 9)
                last = k;
    }
    for (int k = last; last >= 0 && k < a->n; k++)
        ms += a->f[k].ms;
    if (last >= 0 && ms < PR_ANIM_ENV_COLUMN_MS)
        a->f[a->n - 1].ms = (uint16_t)(a->f[a->n - 1].ms + PR_ANIM_ENV_COLUMN_MS - ms);
    return 1;
}

void pr_anim_env_rest(PrAnim *a, int more)
{
    if (a->n == 0 || !a->f[a->n - 1].env_end)
        return;
    PrAnimFrame *f = &a->f[a->n - 1];
    if (!more)
        f->ms = (uint16_t)(f->ms + (f->env_rest ? f->env_rest : PR_ANIM_ENV_END_MS));
    else if (f->env_end == 1)
        f->ms = (uint16_t)(f->ms + PR_ANIM_ENV_GAP_MS);
    f->env_end = 0;
}

int pr_anim_env_plan(PrAnim *a, const GcState *st, const uint8_t tiles[GC_BOARD_MAX], int more)
{
    uint8_t was[GC_BOARD_MAX] = { 0 }, any = 0;
    for (int k = a->n - 1; k >= 0; k--)
        if (a->f[k].env_off) {
            if (a->f[k].env_off == 3)
                memcpy(was, a->f[k].env_tiles, sizeof was);
            break;
        }
    for (int y = 0; y < GC_BOARD_MAX; y++)
        any |= tiles[y];
    if (!any || memcmp(was, tiles, sizeof was) == 0 || pr_anim_add(a, st, NULL, more ? PR_ANIM_ENV_PLAN_MS : 33) != 0)
        return -1;
    a->f[a->n - 1].env_off = 3;
    memcpy(a->f[a->n - 1].env_tiles, tiles, sizeof was);
    return a->n - 1;
}

static int pawn_index_at(const GcState *st, int x, int y)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].pos.x == x && st->pawns[i].pos.y == y && !(st->pawns[i].flags & GC_PAWN_DEAD) &&
            st->pawns[i].health > 0)
            return i;
    return -1;
}

static const GcPawn *find_id(const GcState *st, int32_t id)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].id == id)
            return &st->pawns[i];
    return NULL;
}

int pr_anim_tile_changed(const GcState *a, const GcState *b, int x, int y)
{
    int k = y * a->width + x;
    if (memcmp(&a->tiles[k], &b->tiles[k], sizeof a->tiles[k]) != 0)
        return 1;
    const uint32_t turn_flags = (uint32_t)(GC_PAWN_CORE_ONLY | GC_PAWN_ACTIVE | GC_PAWN_ENEMY_ACTIVE);
    for (int pass = 0; pass < 2; pass++) {
        const GcState *s = pass ? b : a;
        for (int i = 0; i < s->pawn_count; i++) {
            const GcPawn *q = &s->pawns[i];
            if (q->pos.x != x || q->pos.y != y)
                continue;
            const GcPawn *r = find_id(pass ? a : b, q->id);
            if (!r || r->pos.x != q->pos.x || r->pos.y != q->pos.y || r->health != q->health ||
                ((r->flags ^ q->flags) & ~turn_flags))
                return 1;
        }
    }
    return 0;
}

int pr_anim_path(const GcState *before, int32_t id, GcPoint to, GcPoint *out, int max)
{
    const GcPawn *m = find_id(before, id);
    if (!m || !gc_in_board(before, m->pos) || !gc_in_board(before, to))
        return 0;
    int w = before->width, h = before->height;
    int flying = (m->flags & GC_PAWN_FLYING) != 0;
    /* a jumper (Leaper) or burrower: straight to its landing tile (tester
       2026-11-28: "a leaper vek move an insane amount of tiles": the walking
       path went around mountains; the rule moved it at most its speed); a
       jumper's step is a leap (pr_anim_move_path) */
    if ((m->flags & (GC_PAWN_JUMPER | GC_PAWN_BURROWS)) && max > 0 && (m->pos.x != to.x || m->pos.y != to.y)) {
        out[0] = to;
        return 1;
    }
    /* breadth-first search from the end tile: the steps to it from each tile */
    int8_t dist[GC_BOARD_MAX * GC_BOARD_MAX];
    int queue[GC_BOARD_MAX * GC_BOARD_MAX], qh = 0, qt = 0;
    memset(dist, -1, sizeof dist);
    int goal = to.y * w + to.x, start = m->pos.y * w + m->pos.x;
    if (goal == start)
        return 0;
    dist[goal] = 0;
    queue[qt++] = goal;
    static const int dx[4] = { -1, 0, 0, 1 }, dy[4] = { 0, -1, 1, 0 }; /* M15: left, up, down, right */
    while (qh < qt && dist[start] < 0) {
        int c = queue[qh++], cx = c % w, cy = c / w;
        for (int d = 0; d < 4; d++) {
            int x = cx + dx[d], y = cy + dy[d];
            if (x < 0 || y < 0 || x >= w || y >= h || dist[y * w + x] >= 0)
                continue;
            int k = y * w + x;
            if (k != start) {
                const GcTile *t = &before->tiles[k];
                int pi = pawn_index_at(before, x, y);
                if (!flying && (t->terrain == T_MOUNTAIN || (t->flags & GC_TILE_BUILDING) ||
                                t->terrain == T_BUILDING))
                    continue;
                if (pi >= 0 && before->pawns[pi].id != id)
                    continue;
            }
            dist[k] = (int8_t)(dist[c] + 1);
            queue[qt++] = k;
        }
    }
    if (dist[start] < 0)
        return 0;
    int n = 0;
    for (int c = start; n < max && c != goal; n++) /* of the steps on a shortest path the first (gc_shortest_path, M15) */
        for (int d = 0; d < 4; d++) {
            int x = c % w + dx[d], y = c / w + dy[d];
            if (x >= 0 && y >= 0 && x < w && y < h && dist[y * w + x] == dist[c] - 1) {
                c = y * w + x;
                out[n] = (GcPoint){ (int8_t)x, (int8_t)y };
                break;
            }
        }
    return n;
}

void pr_anim_move(PrAnim *a, const GcState *before, int32_t id, GcPoint to)
{
    GcPoint path[GC_BOARD_MAX * GC_BOARD_MAX];
    int n = pr_anim_path(before, id, to, path, GC_BOARD_MAX * GC_BOARD_MAX);
    pr_anim_move_path(a, before, id, path, n, to);
}

/* frame k (when it was added) starts the move of a unit of this type */
static void walk_starts(PrAnim *a, int k, const char *type)
{
    if (k < a->n)
        snprintf(a->f[k].walk, sizeof a->f[k].walk, "%s", type);
}

void pr_anim_move_path(PrAnim *a, const GcState *before, int32_t id, const GcPoint *path, int n, GcPoint to)
{
    if (!find_id(before, id) || !gc_in_board(before, to))
        return;
    GcState s = *before;
    GcPawn *p = NULL;
    for (int i = 0; i < s.pawn_count; i++)
        if (s.pawns[i].id == id)
            p = &s.pawns[i];
    int first = a->n; /* the move's first frame: its sound */
    /* a burrowing pawn (Burrows = true: the Burrowers) travels under the
       ground: its emerge strip backwards at the start, then forwards at the
       end tile (tester K24 2026-11-19: "the Burrower moves across the map
       instead of burrowing and re-emerging"). CLOSE MODEL: the game's
       burrow and its timing are not measured; the strips are the game's. */
    if ((p->flags & GC_PAWN_BURROWS) && g_length && (p->pos.x != to.x || p->pos.y != to.y)) {
        char name[GC_TYPE_LEN + 16];
        snprintf(name, sizeof name, "pawn_emerge:%s", p->type);
        int ms = g_length(g_length_ctx, name);
        if (ms > 0) {
            ms = ms > 3000 ? 3000 : ms;
            GcPoint from = p->pos;
            p->pos = (GcPoint){ -1, -1 };
            if (pr_anim_add(a, &s, NULL, (int)ms) == 0)
                frame_fx(a, from, PR_ANIM_FX_REVERSE, 0, 0, name);
            walk_starts(a, first, p->type);
            p->pos = to;
            int16_t hp = p->health;
            uint32_t fl = p->flags;
            p->health = 0; /* not drawn until its strip ends (as pr_anim_emerge) */
            p->flags = (p->flags | GC_PAWN_DEAD) & ~(uint32_t)GC_PAWN_CORPSE;
            if (pr_anim_add(a, &s, NULL, (int)ms) == 0)
                frame_fx(a, to, PR_ANIM_FX_ANIM, 0, 0, name);
            p->health = hp;
            p->flags = fl;
            return;
        }
    }
    /* a jumper (Leaper, Spider Leader) leaps: the arc and the time of a mech's
       leap for any distance (VM videos 2026-12-23: the Spider Leader 10:06:14,
       2 tiles in 0.82 s, 56 px high; a Leaper 12:35:18, 4 tiles) */
    if ((p->flags & GC_PAWN_JUMPER) && (p->pos.x != to.x || p->pos.y != to.y)) {
        GcPoint from = p->pos;
        p->pos = to;
        if (pr_anim_add(a, &s, NULL, PR_ANIM_LEAP_MS) == 0) {
            PrAnimFrame *f = &a->f[a->n - 1];
            f->slide[0] = (PrAnimSlide){ .id = id, .dx = (int8_t)(from.x - to.x), .dy = (int8_t)(from.y - to.y), .hop = 3 };
            f->nslide = 1;
        }
        walk_starts(a, first, p->type);
        return;
    }
    if (n == 0) { /* no path: one step */
        p->pos = to;
        pr_anim_add(a, &s, NULL, PR_ANIM_STEP_MS);
        walk_starts(a, first, p->type);
        return;
    }
    for (int i = 0; i < n; i++) {
        GcPoint from = p->pos;
        p->pos = path[i];
        if (pr_anim_add(a, &s, NULL, PR_ANIM_STEP_MS) == 0) {
            PrAnimFrame *f = &a->f[a->n - 1];
            f->slide[0] = (PrAnimSlide){ id, (int8_t)(from.x - p->pos.x), (int8_t)(from.y - p->pos.y), 0, 0, 0 };
            f->nslide = 1;
            /* no turn to the step either: whether the game mirrors a walker
               (its Pawn field IgnoreFlip, true for the trains, suggests it) is
               not measured yet */
        }
    }
    walk_starts(a, first, p->type);
}

/* the rows of the attack being added (pr_anim_attack_fx), for add_deaths */
static const GcDamage *g_rows;
static int g_nrows;
static const GcState *g_nopush; /* the state after the acting rows without their pushes; NULL: not known */

static GcPoint landing(const GcState *before, const GcPawn *r);

/* The last frame: the pawns of after that are alive in before on another
   tile glide from there. */
static void add_push_slides(PrAnim *a, const GcState *before, const GcState *after)
{
    if (a->n == 0)
        return;
    PrAnimFrame *f = &a->f[a->n - 1];
    for (int i = 0; i < after->pawn_count && f->nslide < PR_ANIM_SLIDES; i++) {
        const GcPawn *q = &after->pawns[i];
        const GcPawn *r = find_id(before, q->id);
        if (!r || (r->flags & GC_PAWN_DEAD) || !gc_in_board(before, r->pos) || !gc_in_board(after, q->pos) ||
            (r->pos.x == q->pos.x && r->pos.y == q->pos.y))
            continue;
        f->slide[f->nslide++] = (PrAnimSlide){ q->id, (int8_t)(r->pos.x - q->pos.x), (int8_t)(r->pos.y - q->pos.y), 0, 0, 0 };
    }
    /* a blocked push (a row pushes the pawn, it stays and loses health: the
       bump, rules D2): out towards the push and back */
    static const int8_t pdx[4] = { 0, 1, 0, -1 }, pdy[4] = { -1, 0, 1, 0 };
    for (int k = 0; k < g_nrows && g_rows; k++) {
        const GcDamage *w = &g_rows[k];
        if (w->moves || w->push < 0 || w->push > 3)
            continue;
        for (int i = 0; i < after->pawn_count && f->nslide < PR_ANIM_SLIDES; i++) {
            const GcPawn *q = &after->pawns[i];
            const GcPawn *r = find_id(before, q->id);
            if (!r || r->pos.x != w->x || r->pos.y != w->y || q->pos.x != r->pos.x || q->pos.y != r->pos.y || q->health <= 0 ||
                (r->flags & GC_PAWN_UNPUSHABLE)) /* the dam: no push, no bump */
                continue;
            /* it bumps when something is there, also when ice or a shield took the hit (lab 2026-12-26, statelab.py) */
            GcPoint to = { (int8_t)(r->pos.x + pdx[w->push]), (int8_t)(r->pos.y + pdy[w->push]) }, end = landing(before, r);
            if (!gc_in_board(before, to) || end.x != r->pos.x || end.y != r->pos.y)
                continue;
            f->slide[f->nslide++] = (PrAnimSlide){ q->id, pdx[w->push], pdy[w->push], 1, 0, 0 };
        }
    }
}


/* where a pawn that this attack pushed and killed ends: the core pushes a
   killed pawn too (rule D7), then removes it; so its death plays on the tile
   it is pushed to (tester 2026-11-11: "attacks that should be moving enemy
   units after they are hit"); blocked by the edge, a mountain, a building or
   a pawn: its own tile */
static GcPoint landing(const GcState *before, const GcPawn *r)
{
    static const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    for (int i = 0; i < g_nrows; i++) {
        const GcDamage *w = &g_rows[i];
        if (w->moves || w->x != r->pos.x || w->y != r->pos.y || w->push < 0 || w->push > 3)
            continue;
        GcPoint d = { (int8_t)(r->pos.x + dx[w->push]), (int8_t)(r->pos.y + dy[w->push]) };
        const GcTile *t = gc_tile_c(before, d);
        if (!t || t->terrain == 4 /* mountain */ || (t->flags & GC_TILE_BUILDING))
            return r->pos;
        for (int k = 0; k < before->pawn_count; k++) {
            const GcPawn *o = &before->pawns[k];
            /* its extra tiles too (tester 2026-12-10: a Vek pushed into the
               dam's second tile drowned as on open water) */
            if (o->id != r->id && o->health > 0 && !(o->flags & GC_PAWN_DEAD) && gc_pawn_covers(o, d))
                return r->pos;
        }
        return d;
    }
    return r->pos;
}

/* frame_fx on frame f (not only the last) */
const char *pr_anim_why(int why)
{
    static const char *n[] = { "", "hit", "push", "bump", "water", "chasm", "other" };
    return why >= 0 && why <= PR_WHY_OTHER ? n[why] : "";
}

static void fx_on(PrAnimFrame *f, GcPoint at, int kind, const char *name, int why)
{
    if (f->nfx >= PR_ANIM_FX) {
        pr_cap_full("frame effects");
        return;
    }
    PrAnimFx *e = &f->fx[f->nfx++];
    e->at = at;
    e->kind = (int8_t)kind;
    e->why = (int8_t)why;
    e->dx = e->dy = 0;
    e->dead = 0;
    snprintf(e->name, sizeof e->name, "%s", name);
}

/* who died, for the psion's gift beside its bar */
static uint8_t dead_bits(const GcPawn *r)
{
    return (uint8_t)(PR_DEAD | (r->team & PR_DEAD_TEAM) | (GC_IS_MINOR(r) ? PR_DEAD_MINOR : 0) | (r->flags & GC_PAWN_MECH ? PR_DEAD_MECH : 0));
}

/* The strip that shows pawn r die at tile at of state after, started by
   frame f; its length in ms, -1 when the pack has none.
   - A ground unit on a tile that is now a chasm falls (tester 2026-11-17:
     "the Vek have their standard death animation instead of dropping to
     their deaths"): its picture goes down out of sight (VM lab 2026-12-26).
   - A ground unit that dies in water (tester 2026-11-26: "no animation when a
     Vek is killed by being pushed into the water"): the game's Splash
     (Splash_acid in acid water, Splash_lava on lava; animations.lua; the
     engine plays them, no script does; VM lab 2026-12-26).
   - Else its death strip (pawn_death:TYPE), held. */
static int death_fx_one(PrAnimFrame *f, const GcPawn *r, GcPoint at, const GcState *after, int why);

/* r is gone from after and a new unit (an id not in before) stands on its
   tile: it was replaced in place, as an egg that hatches (WebeggHatch1,
   SpiderlingHatch1: one row with sPawn on the egg's tile, no damage; log
   0772, 25 of 25 hatches). No death animation (tester 2026-12-13: the eggs
   exploded at their hatch with a Blast Psion on the board) */
static GcPoint g_crushed = { -1, -1 }; /* a dropped unit lands there in this step */
static int replaced_in_place(const GcState *before, const GcState *after, const GcPawn *r)
{
    if (find_id(after, r->id))
        return 0;
    if (gc_psion_bonus(before, GC_PSION_SPIDER, r))
        return 0; /* it dies and leaves an egg (VM recording 2026-12-30, Jelly_Spider1) */
    if (r->pos.x == g_crushed.x && r->pos.y == g_crushed.y)
        return 0; /* the final cave's bomb lands on a Vek: it dies (VM video 2026-12-22 21:49:04) */
    for (int j = 0; j < after->pawn_count; j++) {
        const GcPawn *n = &after->pawns[j];
        if (n->pos.x == r->pos.x && n->pos.y == r->pos.y && n->health > 0 && !find_id(before, n->id))
            return 1;
    }
    return 0;
}

/* A unit that explodes as it dies: Explodes = true (Volatile Vek, Boom Bots,
   the Tumblebug's rock) or a live Blast Psion of its team (rule P2; tester
   2026-11-27: "there is no explosion animation"). Measured (VM lab 2026-12-26,
   four kinds, the same picture; a plain Scorpion: none): at the death, with the
   damage, explo_fire1 on its own tile over its death strip, and exploout1_0 to
   _3 on the four tiles beside it (the four places agree to the pixel).
   (Before: ExploAir1 on the four tiles, and only with the psion.) */
static int death_fx(PrAnimFrame *f, const GcPawn *r, GcPoint at, const GcState *after, int why)
{
    int ms = death_fx_one(f, r, at, after, why);
    int blast = -1;
    for (int i = 0; i < after->shown_count && i < 8; i++) /* the script layer's death step knows */
        if (after->shown[i].id == r->id)
            blast = after->shown[i].blast;
    for (int j = 0; j < after->pawn_count && blast < 0; j++) {
        const GcPawn *e = &after->pawns[j];
        if ((e->flags & GC_PAWN_LEADER_EXPLODE) && e->id != r->id && e->health > 0 && !(e->flags & GC_PAWN_DEAD) &&
            gc_in_board(after, e->pos) && gc_psion_serves(after, e, r))
            blast = 1;
    }
    if (blast <= 0 || !gc_in_board(after, at))
        return ms;
    int bms = g_length ? g_length(g_length_ctx, "explo_fire1") : -1;
    if (bms <= 0)
        return ms;
    static const int8_t ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
    fx_on(f, at, PR_ANIM_FX_ANIM, "explo_fire1", why);
    for (int k = 0; k < 4; k++) {
        GcPoint q = { (int8_t)(at.x + ddx[k]), (int8_t)(at.y + ddy[k]) };
        char name[16];
        snprintf(name, sizeof name, "exploout1_%d", k);
        if (gc_in_board(after, q))
            fx_on(f, q, PR_ANIM_FX_ANIM, name, why);
    }
    return ms > bms ? ms : bms;
}

static int death_fx_one(PrAnimFrame *f, const GcPawn *r, GcPoint at, const GcState *after, int why)
{
    char name[GC_TYPE_LEN + 16];
    const GcTile *ft = gc_tile_c(after, at);
    /* VM lab 2026-12-26 (blastlab.py): what dies over a chasm or in water goes down, a flyer
       and a boss too, at once (fly_kill_chasm, fly_kill_water, boss_kill_water), or at the end
       of the push that killed it (fly_dead_chasm, dead_water). A mech (falllab.py): alive into
       a chasm it falls the same; killed over one its wreck is gone; in water its wreck stays,
       with no splash */
    int landed = why == PR_WHY_LANDED, goes = landed || !(r->flags & GC_PAWN_MECH);
    int fly = (r->flags & GC_PAWN_FLYING) != 0;
    if (ft && (goes || !fly) && ft->terrain == 9) {
        /* tester 2026-11-27 ("it shows the Vek burrowing rather than
           falling"): its own picture drops out of sight (was its emerge
           strip backwards; VM lab 2026-12-26) */
        snprintf(name, sizeof name, landed || (fly && !(r->flags & GC_PAWN_FROZEN)) ? "pawn_death:%s" : "pawn:%s", r->type);
        if (!g_length || g_length(g_length_ctx, name) > 0) {
            int n = f->nfx;
            fx_on(f, at, PR_ANIM_FX_FALL, name, PR_WHY_CHASM);
            if (f->nfx > n)
                f->fx[n].alpha = !landed && (r->flags & GC_PAWN_FROZEN) != 0; /* with its ice block (ice_chasm, fly_ice_chasm) */
            return PR_ANIM_FALL_MS;
        }
    }
    if (ft && (goes || !(r->flags & (GC_PAWN_FLYING | GC_PAWN_MASSIVE))) && ft->terrain == 3) {
        /* the splash only, no corpse stays (tester 2026-11-27: "a death
           animation plays while the Vek is sitting on top of the tile"; lab
           fall_water, dead_water); a strip that a push began ends there */
        const char *sp = (ft->flags & GC_TILE_ACID) ? "Splash_acid" : gc_is_lava(after, at) ? "Splash_lava" : "Splash";
        int ms = g_length ? g_length(g_length_ctx, sp) : -1;
        if (ms > 0) {
            if (landed)
                fx_on(f, at, PR_ANIM_FX_SINK, "", PR_WHY_WATER);
            fx_on(f, at, PR_ANIM_FX_ANIM, sp, PR_WHY_WATER);
            return ms;
        }
    }
    if (landed)
        return 0; /* on the ground its strip goes on */
    if ((r->flags & GC_PAWN_CORPSE) && g_length) { /* a wreck without a picture of its own IS its death picture (the board draws it, the push moves it; VM lab 2026-12-26, Artillery Support) */
        snprintf(name, sizeof name, "pawn_broken:%s", r->type);
        if (g_length(g_length_ctx, name) < 0)
            return 0;
    }
    snprintf(name, sizeof name, "pawn_death:%s", r->type);
    int ms = g_length ? g_length(g_length_ctx, name) : -1;
    if (ms >= 0) {
        int n = f->nfx;
        fx_on(f, at, PR_ANIM_FX_HOLD, name, why);
        if (f->nfx > n) { /* its health bar */
            f->fx[n].dx = r->max_health > r->health ? r->max_health : r->health;
            f->fx[n].dy = r->health;
            f->fx[n].alpha = (uint8_t)(((r->flags & GC_PAWN_FLYING) != 0) | ((r->flags & GC_PAWN_ACID) ? 2 : 0));
            f->fx[n].dead = dead_bits(r);
        }
    }
    return ms;
}

static void hide_in(PrAnimFrame *f, int32_t id)
{
    for (int k = 0; k < f->st.pawn_count; k++)
        if (f->st.pawns[k].id == id) {
            f->st.pawns[k].health = 0;
            f->st.pawns[k].flags |= GC_PAWN_DEAD;
            f->st.pawns[k].flags &= ~(uint32_t)(GC_PAWN_CORPSE | GC_PAWN_MECH);
        }
}

/* A row of the attack being added pushes pawn r (rule D2): 1, with *to
   its landing tile (its own tile when the push is blocked: the bump). */
/* where pawn r died: the core's record (GcState.deaths, the tile it ended on,
   D7) when the state has it, else the push rows' landing (tester 2026-12-18:
   a Vek thrown into a chasm, and one pushed into water, died on the tile
   they started on) */
static GcPoint died_at(const GcState *after, const GcState *before, const GcPawn *r)
{
    for (int i = 0; after && i < after->death_count && i < 8; i++)
        if (after->deaths[i].id == r->id && gc_in_board(after, after->deaths[i].pos))
            return after->deaths[i].pos;
    for (int i = 0; after && i < after->shown_count && i < 8; i++) /* after the script's death step */
        if (after->shown[i].id == r->id && gc_in_board(after, after->shown[i].pos))
            return after->shown[i].pos;
    return before ? landing(before, r) : r->pos;
}

static int pushed_by_rows(const GcState *before, const GcPawn *r, GcPoint *to)
{
    for (int i = 0; i < g_nrows && g_rows; i++) {
        const GcDamage *w = &g_rows[i];
        if (!w->moves && w->x == r->pos.x && w->y == r->pos.y && w->push >= 0 && w->push <= 3) {
            *to = landing(before, r);
            return 1;
        }
    }
    return 0;
}

/* The last frame starts the death animation (death_fx) of each pawn alive
   in before and destroyed in after; with hide, that frame no longer draws
   those pawns (its state is before: the strip's first frame shows the
   pawn). With skip_pushed, a pawn that a row pushes is left out: it first
   glides or bumps (add_pushed_dying), then dies (tester 2026-11-27: "pushed
   into the water it showed the regular death instead of being pushed into
   the water"; "pushed into a mountain and dies: the regular death instead of
   the impact"). Returns the longest strip in ms, 0 when none. */
static int add_deaths_ex(PrAnim *a, const GcState *before, const GcState *after, int hide, int skip_pushed)
{
    if (a->n == 0)
        return 0;
    PrAnimFrame *f = &a->f[a->n - 1];
    int longest = 0;
    for (int i = 0; i < before->pawn_count; i++) {
        const GcPawn *r = &before->pawns[i];
        if (r->health <= 0 || (r->flags & GC_PAWN_DEAD))
            continue;
        const GcPawn *q = find_id(after, r->id);
        if (q && q->health > 0 && !(q->flags & GC_PAWN_DEAD))
            continue;
        if (replaced_in_place(before, after, r))
            continue;
        GcPoint to;
        if (skip_pushed && gc_in_board(before, r->pos) && !(q && (q->flags & GC_PAWN_CORPSE)) &&
            pushed_by_rows(before, r, &to))
            continue; /* a wreck (a mech) keeps the old path: it dies at the hit */
        GcPoint at = q && gc_in_board(after, q->pos) ? q->pos : died_at(after, before, r);
        /* water made under it: it drowns as a unit pushed into water (preview
           recording 2026-12-22, Support_Waterdrill: the splash only) */
        const GcTile *t0 = gc_tile_c(before, at), *t1 = gc_tile_c(after, at);
        int sinks = t0 && t1 && t0->terrain != 3 && t1->terrain == 3;
        int ms = death_fx(f, r, at, after, sinks ? PR_WHY_PUSH : PR_WHY_HIT);
        if (ms < 0)
            continue;
        if (hide)
            hide_in(f, r->id);
        if (ms > longest)
            longest = ms;
    }
    return longest;
}

static int add_deaths(PrAnim *a, const GcState *before, const GcState *after, int hide)
{
    return add_deaths_ex(a, before, after, hide, 0);
}

/* The last frame (state after): each pawn that a row pushed and that is
   destroyed in after is put back on its landing tile and glides there (or
   bumps on its own tile). Alive, when only its new tile kills it: when the
   next frame starts, the pawn is gone and catch_deaths starts its death there
   (water: the splash; a chasm: the fall). Killed by the hit: PrAnimSlide.hit.
   VM lab 2026-12-26. The bump: tester's description. */
static void add_pushed_dying(PrAnim *a, const GcState *before, const GcState *after)
{
    if (a->n == 0)
        return;
    PrAnimFrame *f = &a->f[a->n - 1];
    static const int8_t pdx[4] = { 0, 1, 0, -1 }, pdy[4] = { -1, 0, 1, 0 };
    for (int i = 0; i < before->pawn_count && f->nslide < PR_ANIM_SLIDES; i++) {
        const GcPawn *r = &before->pawns[i];
        if (r->health <= 0 || (r->flags & GC_PAWN_DEAD) || !gc_in_board(before, r->pos))
            continue;
        const GcPawn *q = find_id(after, r->id);
        if (q && q->health > 0 && !(q->flags & GC_PAWN_DEAD))
            continue;
        if (replaced_in_place(before, after, r))
            continue;
        GcPoint to;
        if ((q && (q->flags & GC_PAWN_CORPSE)) || !pushed_by_rows(before, r, &to) || !gc_in_board(before, to))
            continue;
        const GcPawn *alone = g_nopush ? find_id(g_nopush, r->id) : NULL; /* the hit without its push: acid, armor, ice and a shield counted */
        int hit = g_nopush && (!alone || alone->health <= 0 || (alone->flags & GC_PAWN_DEAD));
        /* a mech that the hit kills goes as its wreck, from the hit on, into water too; over a chasm the wreck is gone where it lands (VM lab 2026-12-26, falllab.py) */
        int ter = gc_tile_c(after, to)->terrain;
        if (hit && (r->flags & GC_PAWN_MECH) && q && q->pos.x == to.x && q->pos.y == to.y && ter != 9)
            continue;
        GcPawn *v = NULL;
        for (int k = 0; k < f->st.pawn_count; k++)
            if (f->st.pawns[k].id == r->id)
                v = &f->st.pawns[k];
        if (!v) {
            if (f->st.pawn_count >= GC_PAWN_MAX)
                continue;
            /* keep the array sorted by id */
            int at = f->st.pawn_count;
            while (at > 0 && f->st.pawns[at - 1].id > r->id) {
                f->st.pawns[at] = f->st.pawns[at - 1];
                at--;
            }
            v = &f->st.pawns[at];
            f->st.pawn_count++;
        }
        *v = *r;
        v->pos = to;
        if (hit && (r->flags & GC_PAWN_MECH) && ter == 9) {
            v->health = 0;
            v->flags |= GC_PAWN_DEAD;
        }
        char name[GC_TYPE_LEN + 16];
        snprintf(name, sizeof name, "pawn_death:%s", r->type);
        hit = hit && g_length && g_length(g_length_ctx, name) >= 0;
        if (hit) { /* it dies while it goes: the strip from now on, in place of the unit */
            int n = f->nfx;
            fx_on(f, to, PR_ANIM_FX_HOLD, name, PR_WHY_HIT);
            if (f->nfx > n) {
                f->fx[n].dx = r->max_health > r->health ? r->max_health : r->health;
                f->fx[n].dy = r->health;
                f->fx[n].alpha = (uint8_t)(((r->flags & GC_PAWN_FLYING) != 0) | ((r->flags & GC_PAWN_ACID) ? 2 : 0));
                f->fx[n].dead = dead_bits(r);
                f->fx[n].with = 1;
                f->fx[n].unit = r->id;
            }
            hide_in(f, r->id);
        }
        if (to.x == r->pos.x && to.y == r->pos.y) {
            int dir = 0;
            for (int k = 0; k < g_nrows; k++)
                if (!g_rows[k].moves && g_rows[k].x == r->pos.x && g_rows[k].y == r->pos.y && g_rows[k].push >= 0 &&
                    g_rows[k].push <= 3)
                    dir = g_rows[k].push;
            f->slide[f->nslide++] = (PrAnimSlide){ r->id, pdx[dir], pdy[dir], 1, (int8_t)hit, 0 };
        } else
            f->slide[f->nslide++] =
                (PrAnimSlide){ r->id, (int8_t)(r->pos.x - to.x), (int8_t)(r->pos.y - to.y), 0, (int8_t)hit, 0 };
    }
}

/* Tester 2026-11-26 ("lots of units without death animations in various
   circumstances": a blocker killed at the emerge step, a Vek on a mine in
   the enemy turn, ...): when frame i starts, each pawn that frame i-1 shows
   alive on the board and frame i shows dead or not at all gets its death
   strip, unless frame i already starts one for its type (the paths that
   know their deaths: attacks, add_deaths). */
static void catch_deaths(PrAnim *a, int i)
{
    if (i <= 0 || i >= a->n)
        return;
    const GcState *s0 = &a->f[i - 1].st;
    PrAnimFrame *f = &a->f[i];
    for (int k = 0; k < s0->pawn_count; k++) {
        const GcPawn *r = &s0->pawns[k];
        int came = 0; /* killed by the hit, it has reached its new tile */
        for (int e = 0; e < a->f[i - 1].nslide && gc_in_board(s0, r->pos); e++) {
            const PrAnimSlide *sl = &a->f[i - 1].slide[e];
            came |= sl->id == r->id && sl->hit && (!sl->part1 || sl->part1 == 255);
        }
        if (came) {
            death_fx(f, r, r->pos, &f->st, PR_WHY_LANDED);
            continue;
        }
        if (r->health <= 0 || (r->flags & GC_PAWN_DEAD) || !gc_in_board(s0, r->pos))
            continue;
        const GcPawn *q = find_id(&f->st, r->id);
        if (q && q->health > 0 && !(q->flags & GC_PAWN_DEAD))
            continue;
        if (q && (q->flags & GC_PAWN_CORPSE) && !(q->flags & GC_PAWN_DEAD) && q->health <= 0)
            continue; /* a wreck that stays (Dam_Pawn) */
        if (replaced_in_place(s0, &f->st, r))
            continue;
        int known = 0;
        for (int e = 0; e < f->nfx && !known; e++) {
            const char *c = strchr(f->fx[e].name, ':');
            known = (c && strcmp(c + 1, r->type) == 0) ||
                    (strncmp(f->fx[e].name, "Splash", 6) == 0 && f->fx[e].at.x == r->pos.x && f->fx[e].at.y == r->pos.y);
        }
        if (known)
            continue;
        GcPoint at = q && gc_in_board(&f->st, q->pos) ? q->pos : died_at(&f->st, NULL, r);
        int why = PR_WHY_OTHER;
        for (int e = 0; e < a->f[i - 1].nslide; e++)
            if (a->f[i - 1].slide[e].id == r->id)
                why = a->f[i - 1].slide[e].bump ? PR_WHY_BUMP : PR_WHY_PUSH;
        death_fx(f, r, at, &f->st, why);
    }
}

/* A pawn that a hit sent underground (a Burrower: alive, off the board after
   the effect, rule B1) plays its emerge strip backwards on its tile (tester
   2026-11-18: "the Burrower's model just blinks away"; as the mission end's
   burrow). Returns the strip's length in ms, 0 when none. */
static int add_burrows(PrAnim *a, const GcState *before, const GcState *after)
{
    int longest = 0;
    for (int i = 0; i < before->pawn_count; i++) {
        const GcPawn *r = &before->pawns[i];
        if (r->health <= 0 || (r->flags & GC_PAWN_DEAD) || !gc_in_board(before, r->pos))
            continue;
        const GcPawn *q = find_id(after, r->id);
        if (!q || q->health <= 0 || (q->flags & GC_PAWN_DEAD) || gc_in_board(after, q->pos))
            continue;
        char name[GC_TYPE_LEN + 16];
        snprintf(name, sizeof name, "pawn_emerge:%s", r->type);
        int ms = g_length ? g_length(g_length_ctx, name) : -1;
        if (ms <= 0)
            continue;
        frame_fx(a, landing(before, r), PR_ANIM_FX_REVERSE, 0, 0, name);
        if (a->n > 0) /* the strip draws it from here on */
            for (int k = 0; k < a->f[a->n - 1].st.pawn_count; k++)
                if (a->f[a->n - 1].st.pawns[k].id == r->id)
                    a->f[a->n - 1].st.pawns[k].pos = (GcPoint){ -1, -1 };
        if (ms > longest)
            longest = ms;
    }
    return longest;
}

int pr_anim_progress(const PrAnim *a, uint32_t now)
{
    if (a->cur >= a->n || a->at == 0 || a->f[a->cur].ms == 0)
        return 256;
    uint32_t d = now - a->at;
    return d >= a->f[a->cur].ms ? 256 : (int)(d * 256u / a->f[a->cur].ms);
}

static void add_push_slides(PrAnim *a, const GcState *before, const GcState *after);

static const int8_t *g_pieces; /* pr_anim_set_buildings */
static const int16_t *g_structs; /* pr_anim_set_structures: a mission structure's tile (no collapse strips) */
void pr_anim_set_structures(const int16_t *structure_on)
{
    g_structs = structure_on;
}

void pr_anim_set_buildings(const int8_t *pieces)
{
    g_pieces = pieces;
}

/* The collapse strips of what the attack destroyed, on the last frame added:
   each building piece that broke (health h0 to h1: pieces h1 to h0 - 1) and a
   mountain that became rubble. Returns the longest strip's time (0: none). */
static int g_no_people;
void pr_anim_set_no_people(int on)
{
    g_no_people = on;
}

int pr_anim_casualties(GcPoint at, int lost)
{
    if (g_no_people && lost > 0)
        return -1;
    uint32_t h = (uint32_t)(at.x * 73 + at.y * 151 + 17) * 2654435761u;
    return lost < 1 ? 0 : lost * (70 + (int)((h >> 16) % 81u));
}

static int add_collapses(PrAnim *a, const GcState *before, const GcState *after)
{
    int longest = 0;
    if (a->n == 0 || !g_length)
        return 0;
    for (int y = 0; y < before->height && y < after->height; y++)
        for (int x = 0; x < before->width && x < after->width; x++) {
            const GcTile *t0 = &before->tiles[y * before->width + x], *t1 = &after->tiles[y * after->width + x];
            char name[40];
            if (t1->terrain == 9 /* chasm */ && t0->terrain == 3 /* water */) { /* it drains (pr_board.c) */
                longest = PR_BOARD_DRAIN_MS > longest ? PR_BOARD_DRAIN_MS : longest;
                continue;
            }
            if (t0->terrain == 4 /* mountain */ && t1->terrain == 9) { /* it sinks whole (VM video 1376_002 at 157.9 s) */
                longest = PR_BOARD_DROP_MS > longest ? PR_BOARD_DROP_MS : longest;
                continue;
            }
            if (t0->terrain == 4 /* mountain */ && t1->terrain != 4) {
                int ms = g_length(g_length_ctx, "Mountain_Collapse");
                if (ms > 0) {
                    frame_fx(a, (GcPoint){ (int8_t)x, (int8_t)y }, PR_ANIM_FX_ANIM, 0, 0, "Mountain_Collapse");
                    longest = ms > longest ? ms : longest;
                }
                continue;
            }
            if (t0->terrain != 1 /* building */ || !g_pieces || t0->health <= 0)
                continue;
            /* a mission structure (Board:AddUniqueBuilding: the dam, a tower,
               a power plant): its broken picture, not the building pieces'
               collapse (the game's animations.lua has the strips for
               BuildingNA only; tester 2026-12-03: "special buildings play the
               tower collapsing animation") */
            if (g_structs && g_structs[y * before->width + x] >= 0)
                continue;
            /* the piece count; the board forgets it when a preview already drew
               the tile as destroyed: then the health before (a whole building) */
            int n = g_pieces[y * before->width + x];
            if (n < t0->health)
                n = t0->health;
            int h1 = t1->terrain == 1 ? t1->health : 0;
            if (h1 < t0->health) /* POWER LOST and the casualties (videos 1280_001, 1328_001) */
                frame_fx(a, (GcPoint){ (int8_t)x, (int8_t)y }, PR_ANIM_FX_ALERT,
                         pr_anim_casualties((GcPoint){ (int8_t)x, (int8_t)y }, t0->health - (h1 < 0 ? 0 : h1)), 0, "Alert_Power");
            for (int k = h1 < 0 ? 0 : h1; k < t0->health && k < n && n >= 1 && n <= 4; k++) {
                snprintf(name, sizeof name, "Building%dA_Collapse%d", n, k);
                int ms = g_length(g_length_ctx, name);
                if (ms <= 0)
                    continue;
                frame_fx(a, (GcPoint){ (int8_t)x, (int8_t)y }, PR_ANIM_FX_ANIM, 0, 0, name);
                longest = ms > longest ? ms : longest;
            }
        }
    return longest;
}

void pr_anim_attack(PrAnim *a, const GcState *before, const GcState *after)
{
    uint8_t hit[GC_BOARD_MAX * GC_BOARD_MAX], none[GC_BOARD_MAX * GC_BOARD_MAX];
    memset(hit, 0, sizeof hit);
    memset(none, 0, sizeof none);
    int any = 0;
    for (int y = 0; y < before->height; y++)
        for (int x = 0; x < before->width; x++)
            if (pr_anim_tile_changed(before, after, x, y)) {
                hit[y * before->width + x] = PR_MARK_HIT;
                any = 1;
            }
    if (!any)
        return;
    /* only pawns moved (no tile, building or health change: the train's
       Train_Move): no orange flash, the move only (tester 2026-11-28: "the
       orange squares that appear as the train moves"; the game's video
       0725_089: no tile marks, the train outlined in yellow while it moves,
       the outline not drawn yet) */
    int tiles_same = 1;
    for (int i = 0; i < before->width * before->height && tiles_same; i++)
        tiles_same = before->tiles[i].terrain == after->tiles[i].terrain && before->tiles[i].health == after->tiles[i].health &&
                     before->tiles[i].flags == after->tiles[i].flags;
    for (int i = 0; i < before->pawn_count && tiles_same; i++) {
        const GcPawn *p0 = &before->pawns[i], *p1 = gc_pawn_find((GcState *)after, p0->id);
        tiles_same = p1 && p1->health == p0->health;
    }
    if (tiles_same) {
        /* the moving unit's tiles outlined in yellow while it moves (game
           video 0725_089: the train in a yellow box), at its new place */
        uint8_t box[GC_BOARD_MAX * GC_BOARD_MAX];
        memset(box, 0, sizeof box);
        for (int i = 0; i < after->pawn_count; i++) {
            const GcPawn *p1 = &after->pawns[i], *p0 = gc_pawn_find((GcState *)before, p1->id);
            if (!p0 || (p0->pos.x == p1->pos.x && p0->pos.y == p1->pos.y))
                continue;
            for (int e = -1; e < p1->extra_count; e++) {
                int x = p1->pos.x + (e < 0 ? 0 : p1->extra[e].x), y = p1->pos.y + (e < 0 ? 0 : p1->extra[e].y);
                if (x >= 0 && y >= 0 && x < after->width && y < after->height)
                    box[y * after->width + x] = PR_MARK_OUTLINE;
            }
        }
        pr_anim_add(a, after, box, PR_ANIM_PUSH_MS);
        add_push_slides(a, before, after);
        pr_anim_add(a, after, box, PR_ANIM_FLASH_MS * 2);
        return;
    }
    for (int k = 0; k < 3; k++) {
        pr_anim_add(a, before, hit, PR_ANIM_FLASH_MS);
        if (k < 2)
            pr_anim_add(a, before, none, PR_ANIM_FLASH_MS * 2 / 3);
    }
    pr_anim_add(a, after, hit, PR_ANIM_PUSH_MS);
    add_push_slides(a, before, after);
    int fall = add_collapses(a, before, after);
    int die = add_deaths(a, before, after, 0);
    {
        int bu = add_burrows(a, before, after);
        die = bu > die ? bu : die;
    }
    die = die > 0 ? die - PR_ANIM_PUSH_MS + PR_ANIM_CORPSE_MS : 0;
    if (fall - PR_ANIM_PUSH_MS > die)
        die = fall - PR_ANIM_PUSH_MS;
    pr_anim_add(a, after, hit, die > PR_ANIM_FLASH_MS * 2 ? die : PR_ANIM_FLASH_MS * 2);
}

const PrAnimFrame *pr_anim_frame(PrAnim *a, uint32_t now)
{
    if (a->cur >= a->n) {
        pr_anim_clear(a);
        return NULL;
    }
    if (a->at == 0)
        a->at = now ? now : 1;
    if (now < a->at)
        now = a->at; /* the clock's first moment, 0 */
    while (a->cur < a->n && now - a->at >= a->f[a->cur].ms) {
        a->at += a->f[a->cur].ms;
        a->cur++;
        catch_deaths(a, a->cur);
    }
    if (a->cur >= a->n) {
        pr_anim_clear(a);
        return NULL;
    }
    return &a->f[a->cur];
}

/* pawn id's record in state s becomes the one of from (not there: it goes) */
static void take_pawn(GcState *s, const GcState *from, int32_t id)
{
    const GcPawn *q = find_id(from, id);
    for (int k = 0; k < s->pawn_count; k++)
        if (s->pawns[k].id == id) {
            if (q)
                s->pawns[k] = *q;
            else {
                memmove(&s->pawns[k], &s->pawns[k + 1], (size_t)(s->pawn_count - k - 1) * sizeof s->pawns[0]);
                s->pawn_count--;
            }
            return;
        }
    if (q)
        gc_pawn_add(s, q);
}

void pr_anim_emerge(PrAnim *a, const GcState *before, const GcState *hit, const GcState *after)
{
    struct {
        GcPoint at;
        const GcPawn *on; /* the unit on the mark; NULL: the Vek NEW comes out */
        int32_t id;
        int start, len, dies;
    } ev[GC_SPAWN_MAX + 8];
    int n = 0, t = 0, end = 0;
    for (int i = 0; i < before->spawn_count + after->pawn_count && n < (int)(sizeof ev / sizeof ev[0]); i++) {
        const GcPawn *q = NULL, *on = NULL;
        GcPoint at;
        if (i < before->spawn_count) {
            at = before->spawns[i].pos;
            q = find_id(after, before->spawns[i].id);
            for (int k = 0; k < before->pawn_count && !on; k++)
                if (gc_pawn_covers(&before->pawns[k], at) && (before->pawns[k].health > 0 || (before->pawns[k].flags & (GC_PAWN_MECH | GC_PAWN_CORPSE))))
                    on = &before->pawns[k];
        } else { /* a new unit that no mark of the list names */
            q = &after->pawns[i - before->spawn_count];
            at = q->pos;
            for (int k = 0; k < n; k++)
                if (ev[k].id == q->id)
                    q = NULL, k = n;
        }
        if (q && (q->health <= 0 || !gc_in_board(after, q->pos) || find_id(hit, q->id)))
            q = NULL;
        if (!q && !on)
            continue;
        ev[n].at = q ? q->pos : at;
        ev[n].on = q ? NULL : on;
        ev[n].id = q ? q->id : on->id;
        ev[n].start = t;
        ev[n].dies = 0;
        ev[n].len = 0;
        int step = PR_SPAWN_STEP_MS;
        char name[GC_TYPE_LEN + 16];
        if (q) {
            snprintf(name, sizeof name, "pawn_emerge:%s", q->type);
            ev[n].len = g_length ? g_length(g_length_ctx, name) : 0;
            if (ev[n].len < 0)
                ev[n].len = 0;
        } else {
            const GcPawn *h = find_id(hit, on->id);
            ev[n].dies = on->health > 0 && (!h || h->health <= 0 || (h->flags & GC_PAWN_DEAD));
        }
        if (ev[n].dies) {
            static PrAnimFrame probe;
            memset(&probe, 0, sizeof probe);
            int die = death_fx(&probe, on, on->pos, hit, PR_WHY_HIT) + PR_ANIM_CORPSE_MS;
            step = die > step ? die : step;
        }
        t += step;
        end = ev[n].start + ev[n].len > end ? ev[n].start + ev[n].len : end;
        n++;
    }
    end = t > end ? t : end;
    static GcState s;
    s = *before;
    for (t = 0; t < end;) {
        int next = end, last = t >= ev[n - 1].start;
        if (last)
            s = *after;
        for (int k = 0; k < n; k++) {
            int cut[3] = { ev[k].start, ev[k].on ? ev[k].start + PR_SPAWN_BOUNCE_MS : ev[k].start, ev[k].start + ev[k].len };
            for (int c = 0; c < 3; c++)
                if (cut[c] > t && cut[c] < next)
                    next = cut[c];
            if (!ev[k].on && last && ev[k].start + ev[k].len > t) /* not drawn until its strip ends */
                take_pawn(&s, before, ev[k].id);
            if (ev[k].start > t || last)
                continue;
            if (ev[k].dies) /* a psion's gift goes with it */
                for (int i = 0; i < before->pawn_count; i++) {
                    int later = 0;
                    for (int j = k + 1; j < n; j++)
                        later |= ev[j].on && ev[j].id == before->pawns[i].id;
                    if (!later)
                        take_pawn(&s, hit, before->pawns[i].id);
                }
            if (ev[k].on || ev[k].start + ev[k].len <= t)
                take_pawn(&s, ev[k].on ? hit : after, ev[k].id);
            s.tiles[ev[k].at.y * s.width + ev[k].at.x] = (ev[k].on ? hit : after)->tiles[ev[k].at.y * s.width + ev[k].at.x];
        }
        if (pr_anim_add(a, &s, NULL, next - t) < 0)
            return;
        PrAnimFrame *f = &a->f[a->n - 1];
        for (int k = 0; k < n; k++) {
            if (ev[k].on && ev[k].start + PR_SPAWN_BOUNCE_MS == t)
                frame_fx(a, ev[k].at, PR_ANIM_FX_BOUNCE, PR_SPAWN_BOUNCE, 0, "");
            if (ev[k].start != t)
                continue;
            if (ev[k].on) {
                f->label_x = ev[k].at.x;
                f->label_y = ev[k].at.y;
                f->label_blocked = 1;
                if (ev[k].dies)
                    death_fx(f, ev[k].on, ev[k].on->pos, hit, PR_WHY_HIT);
            } else if (ev[k].len > 0) {
                char name[GC_TYPE_LEN + 16];
                snprintf(name, sizeof name, "pawn_emerge:%s", find_id(after, ev[k].id)->type);
                frame_fx(a, ev[k].at, PR_ANIM_FX_ANIM, 0, 0, name);
            }
        }
        t = next;
    }
}

void pr_anim_lost_cut(PrAnim *a, GcState *now)
{
    int k = a->cur;
    while (k < a->n && a->f[k].st.power > 0)
        k++;
    if (k >= a->n) {
        if (pr_anim_add(a, now, NULL, PR_LOST_WAIT_MS) < 0)
            a->f[k = a->n - 1].st = *now;
    } else
        a->n = k + 1;
    PrAnimFrame *f = &a->f[k];
    if (f->ms < PR_LOST_WAIT_MS)
        f->ms = PR_LOST_WAIT_MS;
    *now = f->st;
}

void pr_anim_lost(PrAnim *a, const GcState *before, GcState *after)
{
    static GcState s;
    uint8_t marks[GC_BOARD_MAX * GC_BOARD_MAX];
    int32_t vek[GC_PAWN_MAX], mech[8];
    int start[GC_PAWN_MAX], len[GC_PAWN_MAX], n = 0, nm = 0, t = 0;
    memcpy(marks, a->f[a->n - 1].marks, sizeof marks);
    for (int i = 0; i < GC_BOARD_MAX * GC_BOARD_MAX; i++) /* the hit's own marks go, the queued attacks' stay */
        if (marks[i] == PR_MARK_HIT || marks[i] == PR_MARK_STRIKE || marks[i] == PR_MARK_HURT)
            marks[i] = 0;
    for (int i = 0; i < after->pawn_count; i++) {
        const GcPawn *q = &after->pawns[i];
        if (q->health <= 0 || (q->flags & GC_PAWN_DEAD) || !gc_in_board(after, q->pos))
            continue;
        if (find_id(before, q->id)) {
            if ((q->flags & GC_PAWN_MECH) && nm < 8)
                mech[nm++] = q->id;
            continue;
        }
        char name[GC_TYPE_LEN + 16];
        snprintf(name, sizeof name, "pawn_emerge:%s", q->type);
        int ms = g_length ? g_length(g_length_ctx, name) : 0;
        vek[n] = q->id;
        start[n] = n * PR_LOST_GAP_MS;
        len[n++] = ms > 0 ? ms : 0;
    }
    int travel = n ? start[n - 1] + PR_LOST_TRAVEL_MS : 0;
    int end = travel + (nm ? (nm - 1) * PR_LOST_MECH_MS + PR_LOST_BEAM_MS : 0) + 200;
    for (int i = 0; i < n; i++) /* a strip never ends after the scene */
        if (start[i] + len[i] > end)
            end = start[i] + len[i];
    while (t < end) {
        int next = end;
        s = *after;
        s.pawn_count = 0;
        for (int i = 0; i < after->pawn_count; i++) {
            GcPawn p = after->pawns[i];
            int out = 0;
            for (int k = 0; k < n; k++)
                if (vek[k] == p.id) {
                    int up = start[k] + len[k];
                    if (start[k] > t && start[k] < next)
                        next = start[k];
                    if (up > t && up < next)
                        next = up;
                    out = up > t; /* not out yet */
                    if (start[k] <= t)
                        marks[p.pos.y * after->width + p.pos.x] = PR_MARK_ATTACKER;
                }
            for (int k = 0; k < nm; k++)
                if (mech[k] == p.id) {
                    int go = travel + k * PR_LOST_MECH_MS + PR_LOST_SEEN_MS, off = go - PR_LOST_SEEN_MS + PR_LOST_OFF_MS;
                    if (go > t && go < next)
                        next = go;
                    if (off > t && off < next)
                        next = off;
                    if (off <= t)
                        p.flags |= GC_PAWN_UNPOWERED;
                }
            if (!out)
                s.pawns[s.pawn_count++] = p;
        }
        if (pr_anim_add(a, &s, marks, next - t) < 0)
            break;
        for (int k = 0; k < n; k++)
            if (start[k] == t && len[k] > 0) {
                const GcPawn *q = find_id(after, vek[k]);
                char name[GC_TYPE_LEN + 16];
                snprintf(name, sizeof name, "pawn_emerge:%s", q->type);
                frame_fx(a, q->pos, PR_ANIM_FX_ANIM, 0, 0, name);
            }
        for (int k = 0; k < nm; k++)
            if (travel + k * PR_LOST_MECH_MS + PR_LOST_SEEN_MS == t)
                frame_fx(a, find_id(after, mech[k])->pos, PR_ANIM_FX_ANIM, 0, 0, "Mech_TimeTravel");
        t = next;
    }
    for (int i = 0; i < after->pawn_count; i++)
        for (int k = 0; k < nm; k++)
            if (after->pawns[i].id == mech[k])
                after->pawns[i].flags |= GC_PAWN_UNPOWERED;
}

void pr_anim_farewell(PrAnim *a, GcState *st)
{
    uint8_t marks[GC_BOARD_MAX * GC_BOARD_MAX];
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (!(p->flags & GC_PAWN_MECH) || p->health <= 0 || (p->flags & GC_PAWN_DEAD) || !gc_in_board(st, p->pos))
            continue; /* a wreck stays (PROVISIONAL: the video's squad was whole) */
        memset(marks, 0, sizeof marks);
        marks[p->pos.y * st->width + p->pos.x] = PR_MARK_PUSHED; /* its sprite outlined, no tile edge, no health bar */
        if (pr_anim_add(a, st, marks, PR_LOST_SEEN_MS) < 0)
            return;
        frame_fx(a, p->pos, PR_ANIM_FX_VOICE, p->id, 0, "TimeTravel_Win");
        pr_anim_add(a, st, marks, PR_BYE_OFF_MS - PR_LOST_SEEN_MS);
        frame_fx(a, p->pos, PR_ANIM_FX_ANIM, 0, 0, "Mech_TimeTravel");
        p->flags |= GC_PAWN_UNPOWERED;
        pr_anim_add(a, st, NULL, PR_LOST_BEAM_MS - PR_BYE_OFF_MS);
    }
    pr_anim_add(a, st, NULL, PR_BYE_END_MS);
}

void pr_anim_mark_unit(PrAnim *a, int k, int32_t id, uint8_t mark, const uint8_t *under)
{
    for (; k < a->n; k++) {
        PrAnimFrame *f = &a->f[k];
        for (int i = 0; under && i < GC_BOARD_MAX * GC_BOARD_MAX; i++)
            if (!f->marks[i])
                f->marks[i] = under[i];
        const GcPawn *p = find_id(&f->st, id);
        if (p && p->health > 0 && gc_in_board(&f->st, p->pos))
            for (int i = 0; i < f->st.width * f->st.height; i++) /* its extra tiles too: the train's box (VM video 2026-12-23 12:11:05) */
                if (gc_pawn_covers(p, (GcPoint){ (int8_t)(i % f->st.width), (int8_t)(i / f->st.width) }))
                    f->marks[i] = mark;
    }
}

void pr_anim_hurt(PrAnim *a, const GcState *before, const GcState *after, int ms, int together, const char *alert,
                  const char *fx0, const char *fx1)
{
    static GcState s, was;
    s = *before;
    int first = 1;
    for (int i = 0; i < before->pawn_count; i++) {
        const GcPawn *b = &before->pawns[i], *q = find_id(after, b->id);
        if (b->health <= 0 || (b->flags & GC_PAWN_DEAD) || !gc_in_board(before, b->pos) || (q && q->health == b->health))
            continue;
        was = s;
        for (int k = 0; k < s.pawn_count; k++)
            if (s.pawns[k].id == b->id) {
                if (q)
                    s.pawns[k] = *q;
                else { /* gone: it died */
                    s.pawns[k].health = 0;
                    s.pawns[k].flags |= GC_PAWN_DEAD;
                }
            }
        if (first || !together) {
            if (pr_anim_add(a, &s, NULL, ms) < 0)
                return;
        } else
            a->f[a->n - 1].st = s;
        first = 0;
        if (fx0)
            frame_fx(a, b->pos, PR_ANIM_FX_ANIM, 0, 0, fx0);
        if (fx1)
            frame_fx(a, b->pos, PR_ANIM_FX_ANIM, 0, 0, fx1);
        if (alert)
            frame_fx(a, b->pos, PR_ANIM_FX_ALERT, 0, 0, alert);
        int die = add_deaths(a, &was, &s, 0);
        if (die > 0 && die + PR_ANIM_CORPSE_MS > a->f[a->n - 1].ms)
            a->f[a->n - 1].ms = (uint16_t)(die + PR_ANIM_CORPSE_MS);
    }
}

void pr_anim_fx(PrAnim *a, GcPoint at, int kind, int dx, int dy, const char *name)
{
    frame_fx(a, at, kind, dx, dy, name);
}

void pr_anim_pod(PrAnim *a, const GcState *st, GcPoint at)
{
    int ftl = st->secret == GC_SECRET_POD; /* SO: the strange pod, the same fall (video 2026-12-24) */
    if (pr_anim_add(a, st, NULL, 2400) < 0)
        return;
    frame_fx(a, at, PR_ANIM_FX_ALERT, 0, 0, "Alert_Incoming");
    /* its sounds: the bank's events by
       their names; the whistle's loud part (0.2 to 0.6 s) covers the 0.56 s of
       the fall. CLOSE MODEL: the recordings have no sound */
    frame_fx(a, (GcPoint){ -1, -1 }, PR_ANIM_FX_SOUND, 0, 0, "/ui/battle/pod_incoming_warning");
    for (int k = 14; k > 0; k--) { /* 465 pixels a second to the right, half of it down */
        if (pr_anim_add(a, st, NULL, 40) < 0)
            return;
        int dx = -k * 37 / 2 - 20, dy = -k * 8;
        if (k == 14)
            frame_fx(a, (GcPoint){ -1, -1 }, PR_ANIM_FX_SOUND, 0, 0, "/props/pod_incoming");
        frame_fx(a, at, PR_ANIM_FX_IMAGE, -k * 37 / 2 - 5, 17, "combat/pod/pod_shadow.png");
        frame_fx(a, at, PR_ANIM_FX_IMAGE, dx, dy, ftl ? "combat/pod/pod_air_ftl.png" : "combat/pod/pod_air.png");
        frame_fx(a, at, PR_ANIM_FX_IMAGE, dx, dy, ftl ? "combat/pod/pod_glow_ftl.png" : "combat/pod/pod_glow.png");
        frame_fx(a, at, PR_ANIM_FX_IMAGE, dx, dy, ftl ? "combat/pod/pod_lines_ftl.png" : "combat/pod/pod_lines.png");
    }
    if (pr_anim_add(a, st, NULL, 1000) < 0)
        return;
    frame_fx(a, at, PR_ANIM_FX_POD, 0, 0, "");
    frame_fx(a, (GcPoint){ -1, -1 }, PR_ANIM_FX_SOUND, 0, 0, "/props/pod_impact");
    frame_fx(a, at, PR_ANIM_FX_BURST, 0, 0, "Emitter_Pod_Burst");
}

void pr_anim_marks(PrAnim *a, const GcState *before, const GcState *after)
{
    static GcState s;
    s = *after;
    int n = s.width * s.height;
    for (int i = 0; i < n; i++) /* not marked yet */
        if ((after->tiles[i].flags & GC_TILE_SPAWNING) && !(before->tiles[i].flags & GC_TILE_SPAWNING))
            s.tiles[i].flags &= (uint16_t)~GC_TILE_SPAWNING;
    for (int i = 0; i < n; i++) {
        if (s.tiles[i].flags == after->tiles[i].flags)
            continue;
        s.tiles[i].flags = after->tiles[i].flags;
        if (pr_anim_add(a, &s, NULL, PR_ANIM_WARN_MS) < 0)
            return;
        frame_fx(a, (GcPoint){ (int8_t)(i % s.width), (int8_t)(i / s.width) }, PR_ANIM_FX_ALERT, 0, 0, "Alert_Warning");
    }
}

/* The Vek leave at the mission's end (VM lab 2026-12-26, tools/vm/falllab.py
   `end`, and 6 mission ends of the bot): the first at once, one each 500 ms,
   by columns (x, then y); a Vek in ice stays and has its 500 ms; the band
   MISSION COMPLETE 4.1 s after the start, whatever their number.
   On the ground its emerge strip backwards, a flyer too; a flyer over water or
   a chasm flies up, at a constant speed; a ground unit in water: the splash. */
void pr_anim_burrow(PrAnim *a, const GcState *st)
{
    static GcState gone;
    gone = *st;
    int left = PR_RETREAT_MS, n0 = a->n;
    for (int k = 0; k < st->width * st->height; k++) {
        GcPoint at = { (int8_t)(k / st->height), (int8_t)(k % st->height) };
        GcPawn *v = NULL;
        for (int i = 0; i < gone.pawn_count && !v; i++)
            if (gone.pawns[i].team == GC_TEAM_ENEMY && gone.pawns[i].health > 0 && !(gone.pawns[i].flags & GC_PAWN_DEAD) && gone.pawns[i].pos.x == at.x && gone.pawns[i].pos.y == at.y)
                v = &gone.pawns[i];
        if (!v)
            continue;
        char name[GC_TYPE_LEN + 16];
        int kind = PR_ANIM_FX_REVERSE, ms = 0, ice = (v->flags & GC_PAWN_FROZEN) != 0;
        const GcTile *t = gc_tile_c(st, at);
        snprintf(name, sizeof name, "pawn_emerge:%s", v->type);
        if (t->terrain == 3 || t->terrain == 9) {
            if (v->flags & GC_PAWN_FLYING) {
                kind = PR_ANIM_FX_FALL;
                snprintf(name, sizeof name, "pawn:%s", v->type);
            } else {
                kind = PR_ANIM_FX_ANIM;
                snprintf(name, sizeof name, "%s", t->flags & GC_TILE_ACID ? "Splash_acid" : gc_is_lava(st, at) ? "Splash_lava" : "Splash");
            }
        }
        if (!ice) {
            ms = g_length ? g_length(g_length_ctx, name) : -1;
            v->pos = (GcPoint){ -1, -1 };
        }
        if (pr_anim_add(a, &gone, NULL, PR_RETREAT_STEP_MS) < 0)
            return;
        if (ms > 0) {
            frame_fx(a, at, kind, 0, 0, name);
            if (kind == PR_ANIM_FX_FALL && a->f[a->n - 1].nfx > 0)
                a->f[a->n - 1].fx[a->f[a->n - 1].nfx - 1].alpha = PR_FALL_UP;
        }
        left -= PR_RETREAT_STEP_MS;
    }
    if (a->n == n0) { /* no Vek left */
        if (pr_anim_add(a, &gone, NULL, PR_RETREAT_MS) < 0)
            return;
    } else
        a->f[a->n - 1].ms = (uint16_t)(left + PR_RETREAT_STEP_MS > PR_RETREAT_LAST_MS ? left + PR_RETREAT_STEP_MS : PR_RETREAT_LAST_MS);
    a->f[n0].retreat = 1;
}

void pr_anim_death_shells(PrAnim *a, const GcState *before, const GcState *after, int from_frame,
                          const GsDeathShell *s, int n)
{
    if (n <= 0 || a->n == 0)
        return;
    /* the units the shells make: new in after, on a shell's tile */
    int32_t ids[8];
    int nid = 0;
    for (int i = 0; i < n; i++) {
        const GcPawn *q = gc_pawn_at((GcState *)after, s[i].to);
        if (q && !find_id(before, q->id) && nid < 8)
            ids[nid++] = q->id;
    }
    if (nid == 0)
        return;
    for (int f = from_frame < 0 ? 0 : from_frame; f < a->n; f++)
        for (int k = 0; k < nid; k++)
            hide_in(&a->f[f], ids[k]);
    static GcState hidden;
    hidden = a->f[a->n - 1].st;
    int frames = PR_ANIM_SHELL_FRAMES / 2; /* a short hop: about 0.6 s (the game's) */
    for (int k = 1; k <= frames; k++) {
        double u = (double)k / frames;
        if (pr_anim_add(a, &hidden, NULL, PR_ANIM_SPLIT_MS / frames) < 0)
            return;
        for (int i = 0; i < n; i++) {
            int ox, lift;
            pr_board_tile_px(s[i].to.x - s[i].from.x, s[i].to.y - s[i].from.y, (int)(u * 256.0), 256, &ox, &lift);
            lift -= (int)(4.0 * PR_ANIM_SHELL_PEAK * u * (1.0 - u));
            char name[72];
            size_t il = strlen(s[i].image);
            snprintf(name, sizeof name, "%.60s%s", s[i].image, il > 4 && strcmp(s[i].image + il - 4, ".png") == 0 ? "" : ".png");
            frame_fx(a, s[i].from, PR_ANIM_FX_IMAGE, ox, lift, name);
        }
    }
    /* they land; each new unit flashes bright green (tester 2026-11-27 look
       list; comparison 0724_391 at 85 s: the new Goos bright as they land;
       the colour ours) */
    if (pr_anim_add(a, after, NULL, 200 + PR_BOARD_FLASH_SOLID_MS) == 0)
        for (int k = 0; k < nid; k++) {
            const GcPawn *q = find_id(after, ids[k]);
            if (q)
                frame_fx(a, q->pos, PR_ANIM_FX_FLASH, 0, 0, "50FF50"); /* the colour, hex */
        }
}

void pr_anim_set_length(PrAnimLength f, void *ctx)
{
    g_length = f;
    g_length_ctx = ctx;
}

static void frame_fx(PrAnim *a, GcPoint at, int kind, int dx, int dy, const char *name)
{
    if (a->n == 0)
        return;
    PrAnimFrame *f = &a->f[a->n - 1];
    if (f->nfx >= PR_ANIM_FX) {
        pr_cap_full("frame effects");
        return;
    }
    PrAnimFx *e = &f->fx[f->nfx++];
    e->at = at;
    e->kind = (int8_t)kind;
    e->why = 0;
    e->dx = (int16_t)dx;
    e->dy = (int16_t)dy;
    e->alpha = 0;
    e->dead = 0;
    snprintf(e->name, sizeof e->name, "%s", name);
}

/* an effect on frame k (not the last one): a sound at the attack's start */
static void frame_fx_at(PrAnim *a, int k, GcPoint at, int kind, const char *name)
{
    if (k < 0 || k >= a->n)
        return;
    PrAnimFrame *f = &a->f[k];
    if (f->nfx >= PR_ANIM_FX) {
        pr_cap_full("frame effects");
        return;
    }
    PrAnimFx *e = &f->fx[f->nfx++];
    memset(e, 0, sizeof *e);
    e->at = at;
    e->kind = (int8_t)kind;
    snprintf(e->name, sizeof e->name, "%s", name);
}

/* the item's own animation when it is used (items.lua, sAnimation) */
static const char *item_anim(const GcState *st)
{
    return st->item_kind == GC_ITEM_DEATH ? "ExploAir2" : st->item_kind == GC_ITEM_REPAIR ? "HealingTile" : NULL;
}

/* tester M8 (2026-11-21: "no mine activation"): an Old Earth mine that
   went off between before and after (its tile lost the item): the mine's
   own animation (items.lua: Item_Mine's damage, sAnimation ExploAir2) on
   that tile, in the last frame. A freeze mine has none (sAnimation ""); its
   ice block shows the result. */
static void mine_blasts(PrAnim *a, const GcState *before, const GcState *after)
{
    const char *anim = item_anim(before);
    if (a->n == 0 || !anim)
        return;
    for (int y = 0; y < before->height; y++)
        for (int x = 0; x < before->width; x++) {
            const GcTile *t0 = gc_tile_c(before, (GcPoint){ (int8_t)x, (int8_t)y });
            const GcTile *t1 = gc_tile_c(after, (GcPoint){ (int8_t)x, (int8_t)y });
            if (t0 && t1 && (t0->flags & GC_TILE_ITEM) && !(t1->flags & GC_TILE_ITEM))
                frame_fx(a, (GcPoint){ (int8_t)x, (int8_t)y }, PR_ANIM_FX_ANIM, 0, 0, anim);
        }
}

void pr_anim_items(PrAnim *a, const GcState *before, const GcState *after)
{
    const char *anim = item_anim(before);
    if (!anim)
        return;
    int any = 0;
    for (int i = 0; i < before->width * before->height && !any; i++)
        any = (before->tiles[i].flags & GC_TILE_ITEM) && !(after->tiles[i].flags & GC_TILE_ITEM);
    if (!any)
        return;
    int ms = g_length ? g_length(g_length_ctx, anim) : -1;
    if (pr_anim_add(a, after, NULL, ms > 0 ? ms : 400) == 0)
        mine_blasts(a, before, after);
}

static int g_impact = -1; /* attack_frames: the impact's frame */
#define TL_LATE 16
static struct { GcPoint at; int until, frame; } g_tl_bump[TL_LATE]; /* what is hit by a bump, when, in which frame */
static int g_tl_nbump;

int pr_anim_shake_ms(const char *script)
{
    const char *p = script ? strstr(script, "StartShake(") : NULL;
    if (!p)
        return 0;
    double t = strtod(p + 11, NULL);
    if (!(t > 0.0))
        return 0;
    if (t > 30.0)
        t = 30.0;
    return (int)(t * 1000.0 + 0.5);
}

static char g_launch[64], g_hit[64]; /* pr_anim_weapon_sounds */

void pr_anim_weapon_sounds(const char *launch, const char *impact)
{
    snprintf(g_launch, sizeof g_launch, "%s", launch ? launch : "");
    snprintf(g_hit, sizeof g_hit, "%s", impact ? impact : "");
}

/* the weapon's sound on frame k, unless a row of the attack plays it */
static void weapon_sound(PrAnim *a, int k, const char *name, const GsRowFx *fx, int n)
{
    if (name[0] != '/') /* none, or the base weapon's "default" (no sound of the pack has that name) */
        return;
    for (int i = 0; i < n; i++)
        if (strcmp(fx[i].sound, name) == 0)
            return;
    frame_fx_at(a, k, (GcPoint){ -1, -1 }, PR_ANIM_FX_SOUND, name);
}

GcPoint pr_anim_walk_end(const GcState *after, int32_t id)
{
    for (int i = 0; i < after->nwarp; i++)
        if (after->warp[i].id == id)
            return after->warp[i].from;
    const GcPawn *p = find_id(after, id);
    return p ? p->pos : (GcPoint){ -1, -1 };
}

void pr_anim_warps(PrAnim *a, const GcState *after)
{
    for (int half = 0; half < 2 && after->nwarp > 0; half++) {
        if (pr_anim_add(a, after, NULL, PR_ANIM_RIFT_MS) != 0)
            return;
        PrAnimFrame *f = &a->f[a->n - 1];
        for (int i = 0; i < after->nwarp; i++) {
            GcPoint from = after->warp[i].from, to = after->warp[i].to;
            frame_fx(a, half ? to : from, PR_ANIM_FX_ANIM, 0, 0, "UnitRift");
            if (f->nslide < PR_ANIM_SLIDES)
                f->slide[f->nslide++] =
                    (PrAnimSlide){ .id = after->warp[i].id, .dx = (int8_t)(from.x - to.x), .dy = (int8_t)(from.y - to.y),
                                   .hop = 6, .part0 = half ? 128 : 0, .part1 = half ? 255 : 127 };
        }
    }
}

static GcPawn *pawn_of(GcState *st, int32_t id)
{
    for (int k = 0; k < st->pawn_count; k++)
        if (st->pawns[k].id == id)
            return &st->pawns[k];
    return NULL;
}

/* PV4: *mid: after as it was before its new repairs by smoke, the smoke still
   on their tiles; 0: no new one */
static int unmend(GcState *mid, const GcState *before, const GcState *after)
{
    int n = (uint8_t)(after->mend_n - before->mend_n);
    *mid = *after;
    mid->mend_n = before->mend_n;
    for (int i = 0; i < n && i < 4; i++) {
        int m = (uint8_t)(after->mend_n - 1 - i) % 4;
        GcPawn *p = pawn_of(mid, after->mend[m].id);
        if (!p || p->health <= after->mend[m].gain || !gc_in_board(mid, p->pos))
            continue;
        p->health = (int16_t)(p->health - after->mend[m].gain);
        p->flags |= after->mend[m].lost;
        mid->tiles[p->pos.y * mid->width + p->pos.x].flags |= GC_TILE_SMOKE;
    }
    return n;
}

void pr_anim_mends(PrAnim *a, const GcState *before, const GcState *after)
{
    int n = (uint8_t)(after->mend_n - before->mend_n);
    if (n == 0 || pr_anim_add(a, after, NULL, PR_ANIM_MEND_MS) < 0)
        return;
    for (int i = 0; i < n && i < 4; i++) {
        int m = (uint8_t)(after->mend_n - 1 - i) % 4;
        const GcPawn *p = find_id(after, after->mend[m].id);
        if (p && p->health > 0 && gc_in_board(after, p->pos)) {
            frame_fx(a, p->pos, PR_ANIM_FX_REVERSE, 0, 0, "SmokeAppear"); /* 0.24 s (lab clip m_push 2026-12-26) */
            frame_fx(a, p->pos, PR_ANIM_FX_HEAL, 0, after->mend[m].gain, "");
        }
    }
}

static int g_quiet; /* attack_frames: when all strips and glides of the rows have ended, ms from its start; -1 unknown */

/* The explosions of the units that this attack killed (gs_death_blast), each
   round when the effect before it has ended; n0: the attack's first frame */
static void add_blasts(PrAnim *a, int n0, const GcState *before, const GcState *after)
{
    static const int8_t dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    int whole = g_quiet;
    if (a->n > n0 && whole >= 0) { /* the attack's last frame ends there */
        int t = 0;
        for (int i = n0; i < a->n - 1; i++)
            t += a->f[i].ms;
        a->f[a->n - 1].ms = (uint16_t)(whole - t > 33 ? whole - t : 33);
    }
    for (uint8_t n = before->blast_n; n != after->blast_n; n++) {
        const GsDeathBlast *b = gs_death_blast(n);
        static GcState s;
        if (!b)
            continue;
        s = (uint8_t)(n + 1) == after->blast_n ? *after : b->after;
        for (int k = 0; k < s.shown_count && k < 8; k++)
            s.shown[k].blast = 0; /* drawn here, not with a death */
        for (int k = 0; k < s.death_count && k < 8 && s.shown_count < 8; k++) { /* killed by this round: their own explosion is the next one */
            s.shown[s.shown_count].id = s.deaths[k].id;
            s.shown[s.shown_count].pos = s.deaths[k].pos;
            s.shown[s.shown_count++].blast = 0;
        }
        int ms = g_length ? g_length(g_length_ctx, "explo_fire1") : -1;
        if (pr_anim_add(a, &s, NULL, (uint32_t)(ms > 0 ? ms : PR_ANIM_SETTLE_MS)) < 0)
            return;
        PrAnimFrame *f = &a->f[a->n - 1];
        for (int k = b->first; k < b->last && ms > 0; k++) {
            GcPoint at = b->after.shown[k].pos;
            if (!b->after.shown[k].blast || !gc_in_board(after, at))
                continue;
            fx_on(f, at, PR_ANIM_FX_ANIM, "explo_fire1", PR_WHY_OTHER);
            for (int d = 0; d < 4; d++) {
                GcPoint q = { (int8_t)(at.x + dx[d]), (int8_t)(at.y + dy[d]) };
                char name[16];
                snprintf(name, sizeof name, "exploout1_%d", d);
                if (gc_in_board(after, q))
                    fx_on(f, q, PR_ANIM_FX_ANIM, name, PR_WHY_OTHER);
            }
        }
        int die = add_deaths(a, &b->before, &s, 0), fall = add_collapses(a, &b->before, &s);
        if ((uint8_t)(n + 1) == after->blast_n) { /* the board settles */
            die = die > 0 ? die + PR_ANIM_CORPSE_MS : 0;
            die = die > fall ? die : fall;
            if (die > f->ms)
                f->ms = (uint16_t)die;
        }
    }
}

/* PV7: *mid: after as it was before the Void Shocker's hit, which comes only
   when the attack took no health: all health and buildings as in before */
static void unshock(GcState *mid, const GcState *before, const GcState *after)
{
    *mid = *after;
    mid->shock_n = before->shock_n;
    mid->blast_n = before->blast_n; /* its own explosion: with the hit (add_shock) */
    for (int i = 0; i < before->pawn_count; i++) {
        const GcPawn *b = &before->pawns[i];
        if (b->health <= 0 || (b->flags & GC_PAWN_DEAD) || !gc_in_board(before, b->pos))
            continue;
        GcPawn *p = pawn_of(mid, b->id);
        if (p && p->health > 0 && !(p->flags & GC_PAWN_DEAD)) {
            if (p->health < b->health)
                p->health = b->health;
            continue;
        }
        GcPoint at = p && gc_in_board(after, p->pos) ? p->pos : died_at(after, before, b);
        if (!p) {
            if (mid->pawn_count >= GC_PAWN_MAX)
                continue;
            int k = mid->pawn_count++; /* the array stays sorted by id */
            for (; k > 0 && mid->pawns[k - 1].id > b->id; k--)
                mid->pawns[k] = mid->pawns[k - 1];
            p = &mid->pawns[k];
        }
        *p = *b;
        p->pos = at;
        p->flags &= ~(uint32_t)GC_PAWN_QUEUED;
    }
    for (int i = 0; i < before->width * before->height; i++)
        if ((before->tiles[i].flags & GC_TILE_BUILDING) && after->tiles[i].health < before->tiles[i].health)
            mid->tiles[i] = before->tiles[i];
}

/* The Void Shocker's hit (VM videos 2026-12-26, a Hornet and a Scorpion: the
   lightning on the Vek, the weapon's name beside it, the lost health, when the
   attack's pictures have ended) */
static void add_shock(PrAnim *a, const GcState *mid, const GcState *after)
{
    const GcPawn *v = find_id(mid, after->shocked);
    if (!v || !gc_in_board(mid, v->pos) || pr_anim_add(a, after, NULL, PR_ANIM_SHOCK_MS) < 0)
        return;
    frame_fx(a, v->pos, PR_ANIM_FX_ANIM, 0, 0, "LightningBolt_Animated");
    frame_fx(a, v->pos, PR_ANIM_FX_ALERT, 0, 0, "Passive_VoidShock_Name");
    int die = add_deaths(a, mid, after, 0);
    if (die > 0 && die + PR_ANIM_CORPSE_MS > a->f[a->n - 1].ms)
        a->f[a->n - 1].ms = (uint16_t)(die + PR_ANIM_CORPSE_MS);
}

void pr_anim_attack_fx(PrAnim *a, const GcState *before, const GcState *after, GcPoint from, const GcDamage *rows,
                       const GsRowFx *fx, int n)
{
    if (after->shock_n != before->shock_n) {
        static GcState calm; /* the inner call does not come here */
        unshock(&calm, before, after);
        pr_anim_attack_fx(a, before, &calm, from, rows, fx, n);
        add_shock(a, &calm, after);
        return;
    }
    if (after->mend_n != before->mend_n) {
        static GcState raw;
        unmend(&raw, before, after);
        pr_anim_attack_fx(a, before, &raw, from, rows, fx, n);
        pr_anim_mends(a, before, after);
        return;
    }
    const GsDeathBlast *blast = after->blast_n != before->blast_n ? gs_death_blast(before->blast_n) : NULL;
    if (blast) {
        static GcState calm;
        int n0 = a->n;
        calm = blast->before; /* its blast_n is that of before */
        g_quiet = -1;
        pr_anim_attack_fx(a, before, &calm, from, rows, fx, n);
        add_blasts(a, n0, before, after);
        return;
    }
    if (after->nwarp > 0) { /* TP1: the attack up to the pads, then the warps */
        static GcState mid;
        mid = *after;
        mid.nwarp = 0;
        for (int i = 0; i < after->nwarp; i++)
            for (int k = 0; k < mid.pawn_count; k++)
                if (mid.pawns[k].id == after->warp[i].id)
                    mid.pawns[k].pos = after->warp[i].from;
        pr_anim_attack_fx(a, before, &mid, from, rows, fx, n);
        pr_anim_warps(a, after);
        return;
    }
    int any = 0, n0 = a->n;
    g_impact = -1;
    if (n0 == 0)
        for (int i = 0; i < before->pawn_count; i++) {
            a->hp0_id[a->nhp0] = before->pawns[i].id;
            a->hp0[a->nhp0++] = before->pawns[i].health;
        }
    for (int i = 0; i < n; i++)
        /* a row that only sets a status acts at once too (preview recording
           2026-12-21, Science_SmokeDefense: the smoke starts with the shot) */
        any |= fx[i].kind != GS_FX_NONE || fx[i].anim[0] || fx[i].delay > 0.0f || rows[i].smoke == 1 || rows[i].fire == 1 ||
               rows[i].acid == 1 || rows[i].frozen == 1 || rows[i].shield == 1 || row_heals(before, after, &rows[i]) != NULL;
    int walks = 0, plain = 0; /* damage alone acts at once (VM recording 2026-12-30, Jelly_Lava1); with a walk (BlobBossAtk): not recorded */
    for (int i = 0; i < n; i++) {
        walks |= rows[i].moves;
        plain |= rows[i].x >= 0 && !rows[i].moves && rows[i].damage > 0;
    }
    any |= plain && !walks;
    /* one move and nothing else (Science_TC_Control): the normal walk, tile by
       tile on the game's path (preview recording 2026-12-22, _AB) */
    int nmove = 0, mover = -1;
    for (int i = 0; i < n; i++) {
        if (rows[i].moves && fx[i].kind == GS_FX_NONE)
            for (int k = 0; k < before->pawn_count; k++)
                if (before->pawns[k].health > 0 && before->pawns[k].pos.x == rows[i].from.x && before->pawns[k].pos.y == rows[i].from.y)
                    mover = k;
        nmove += rows[i].moves ? 1 : rows[i].x >= 0 ? 100 : 0;
    }
    for (int i = 0; i < n && nmove == 1 && mover >= 0; i++)
        if (rows[i].moves) {
            const GcPawn *z = find_id(after, before->pawns[mover].id);
            if (z && z->pos.x == rows[i].to.x && z->pos.y == rows[i].to.y && (z->pos.x != rows[i].from.x || z->pos.y != rows[i].from.y))
            {
                int wait = 0; /* the delays before it */
                for (int k = 0; k < i; k++)
                    wait += fx[k].delay > 0.0f ? (int)(fx[k].delay * 1000.0f + 0.5f) : 0;
                if (wait > 0)
                    pr_anim_add(a, before, NULL, (uint32_t)wait);
                pr_anim_move(a, before, z->id, z->pos);
            }
        }
    g_tl_nbump = 0;
    if (a->n > n0)
        any = 1;
    else if (!any)
        pr_anim_attack(a, before, after);
    else
        attack_frames(a, before, after, from, rows, fx, n);
    /* no turn to the target (tester 2026-11-12: units do not turn when they
       attack; video 0601_026 at 1:33: the Artillery Mech after its shot is
       drawn as its art file) */
    /* the board shakes from the impact (the longest of the rows' shakes); a
       shake with its own delay shakes in its turn (attack_frames) */
    int shake = 0, waited = 0;
    for (int i = 0; i < n; i++) {
        waited |= i > 0 && fx[i - 1].delay > 0.0f;
        int ms = fx[i].delay > 0.0f || (from.x < 0 && any && waited) ? 0 : pr_anim_shake_ms(fx[i].script); /* the mission's own: in its turn */
        if (ms > shake)
            shake = ms;
    }
    if (after->nresist > 0 && a->n == n0) /* nothing else changed: a picture for the label */
        pr_anim_add(a, after, NULL, PR_ANIM_SETTLE_MS);
    int at = g_impact >= n0 && g_impact < a->n ? g_impact : n0, last = at;
    for (int i = 0; i < after->nresist && at < a->n; i++) { /* the grid defense: the building flashes green, RESISTED (video 1328_001) */
        int k = at;
        for (int m = 0; m < g_tl_nbump; m++) /* at the bump (lab 2026-12-26, V3 into a building) */
            if (g_tl_bump[m].at.x == after->resist[i].x && g_tl_bump[m].at.y == after->resist[i].y && g_tl_bump[m].frame >= at && g_tl_bump[m].frame < a->n)
                k = g_tl_bump[m].frame;
        last = k > last ? k : last;
        frame_fx_at(a, k, after->resist[i], PR_ANIM_FX_ALERT, "Alert_Resisted");
        frame_fx_at(a, k, after->resist[i], PR_ANIM_FX_FLASH, "132FF32"); /* PR_BOARD_FLASH_SLOW */
    }
    if (after->nresist > 0 && at < a->n) { /* the label stays before the next one acts */
        int left = PR_ANIM_RESIST_MS;
        for (int k = last; k < a->n; k++)
            left -= a->f[k].ms;
        if (left > 0)
            a->f[a->n - 1].ms = (uint16_t)(a->f[a->n - 1].ms + left);
    }
    if (shake > 0 && at < a->n && a->f[at].nfx < PR_ANIM_FX) {
        PrAnimFx *e = &a->f[at].fx[a->f[at].nfx++];
        memset(e, 0, sizeof *e);
        e->at = (GcPoint){ -1, -1 };
        e->kind = PR_ANIM_FX_SHAKE;
        e->dx = (int16_t)(shake > 32000 ? 32000 : shake);
        snprintf(e->name, sizeof e->name, "StartShake");
    }
    for (int i = 0; i < n; i++) { /* a move bonus: the unit flashes green (preview recording 2026-12-22, Passive_Boosters) */
        int bx, by;
        if (strstr(fx[i].script, "AddMoveBonus(") && sscanf(fx[i].script, "Board:GetPawn(Point(%d,%d))", &bx, &by) == 2 && n0 < a->n &&
            a->f[n0].nfx < PR_ANIM_FX) {
            PrAnimFx *e = &a->f[n0].fx[a->f[n0].nfx++];
            memset(e, 0, sizeof *e);
            e->at = (GcPoint){ (int8_t)bx, (int8_t)by };
            e->kind = PR_ANIM_FX_FLASH;
            snprintf(e->name, sizeof e->name, "32FF32");
        }
        const char *al = strstr(fx[i].script, "Board:AddAlert(Point(");
        char id[48];
        if (al && sscanf(al, "Board:AddAlert(Point(%d,%d),\"%47[A-Za-z0-9_]", &bx, &by, id) == 3 && n0 < a->n && a->f[at].nfx < PR_ANIM_FX) {
            PrAnimFx *e = &a->f[at].fx[a->f[at].nfx++]; /* Passive_VoidShock (recording 2026-12-22), the Goo boss */
            memset(e, 0, sizeof *e);
            e->at = (GcPoint){ (int8_t)bx, (int8_t)by };
            e->kind = PR_ANIM_FX_ALERT;
            snprintf(e->name, sizeof e->name, "%s", id);
        }
    }
    for (int i = 0; i < n && a->n > 0; i++) { /* SetWeather(strength, 0 rain 2 snow, Point, Point size, seconds): the lightning; the Blizzard, the snow storm. Acid rain (1): Advanced Edition only */
        const char *w = strstr(fx[i].script, "Board:SetWeather(");
        int str, kind, wx, wy, ww, wh, sec;
        PrAnimFrame *f = &a->f[n0 < a->n ? n0 : a->n - 1];
        if (!w || sscanf(w, "Board:SetWeather(%d,%d,Point( %d, %d ),Point( %d, %d ),%d", &str, &kind, &wx, &wy, &ww, &wh, &sec) != 7 || (kind != 0 && kind != 2) || sec < 0 ||
            f->nfx >= PR_ANIM_FX)
            continue;
        PrAnimFx *e = &f->fx[f->nfx++];
        memset(e, 0, sizeof *e);
        e->at = (GcPoint){ (int8_t)wx, (int8_t)wy };
        e->kind = kind == 0 ? PR_ANIM_FX_RAIN : PR_ANIM_FX_SNOWFALL;
        e->dx = (int16_t)ww;
        e->dy = (int16_t)wh;
        e->alpha = (uint8_t)(sec < 1 ? 1 : sec > 15 ? 15 : sec);
    }
    /* last: a full frame loses a sound, not a picture */
    weapon_sound(a, n0, g_launch, fx, n);
    weapon_sound(a, at, g_hit, fx, n);
    g_launch[0] = g_hit[0] = 0;
}

/* ---- the attack's timeline (measured 2026-12-21 on the game's own weapon
   previews: docs/research/weapon-previews.md). The game runs a SkillEffect's
   rows in their order; a row's fDelay says how long the next one waits:
   > 0 seconds, 0 not at all, < 0 until this row's flight, move or strike is
   over. A row acts (damage, push, strip, sound) when it arrives. */
#define TL_ROWS 256
#define TL_SHOTS 24
#define TL_GLIDES 24
#define TL_TIMES 400

enum { SHOT_BULLET, SHOT_SHELL, SHOT_BEAM, SHOT_PLANE, SHOT_DROP };
typedef struct {
    int row, t0, dur, kind;
    GcPoint s, t;
} TlShot;
typedef struct {
    PrAnimSlide s;
    int t0, dur;
    int keep; /* a pushed unit that dies when the glide ends: it is put back into the frames */
    GcPawn pawn;
} TlGlide;

static int g_tl_at[TL_ROWS];       /* when each row acts, ms */
static TlShot g_tl_shot[TL_SHOTS];
static TlGlide g_tl_glide[TL_GLIDES];
static int g_tl_time[TL_TIMES];

static int step_dir(int v) { return (v > 0) - (v < 0); }

static void image_png(char *out, size_t cap, const char *image)
{
    size_t il = strlen(image); /* the game passes it with or without .png */
    snprintf(out, cap, "%.48s%s", image, il > 4 && strcmp(image + il - 4, ".png") == 0 ? "" : ".png");
}

/* The pictures of shot h at its time el on the last frame */
static void shot_draw(PrAnim *a, const TlShot *h, const GsRowFx *fx, int el)
{
    char name[56];
    int len = abs(h->t.x - h->s.x) + abs(h->t.y - h->s.y);
    int dx = step_dir(h->t.x - h->s.x), dy = step_dir(h->t.y - h->s.y);
    double u = h->dur > 0 ? (double)el / h->dur : 1.0;
    if (u > 1.0)
        u = 1.0;
    int ox, oy;
    if (h->kind == SHOT_BULLET) {
        snprintf(name, sizeof name, "%s_%s.png", fx->image, dx > 0 ? "R" : dx < 0 ? "L" : dy > 0 ? "D" : "U");
        pr_board_tile_px(h->t.x - h->s.x, h->t.y - h->s.y, (int)(u * 256.0), 256, &ox, &oy);
        frame_fx(a, h->s, PR_ANIM_FX_IMAGE, ox, oy, name);
    } else if (h->kind == SHOT_SHELL) {
        char png[56];
        image_png(png, sizeof png, fx->image);
        pr_board_tile_px(h->t.x - h->s.x, h->t.y - h->s.y, (int)(u * 256.0), 256, &ox, &oy);
        int peak = pr_board_arc_height(len);
        frame_fx(a, h->s, PR_ANIM_FX_SHADOW, ox, oy, "");
        oy -= (int)(4.0 * peak * u * (1.0 - u));
        /* the shell turned along its arc: the converter's copy NAME@K
           (K x 22.5 degrees clockwise from up; K 0: the image) */
        int ex, ey;
        pr_board_tile_px(h->t.x - h->s.x, h->t.y - h->s.y, 1, 1, &ex, &ey);
        double deg = atan2(ex, -(ey - 4.0 * peak * (1.0 - 2.0 * u))) * 180.0 / 3.14159265358979;
        int kk = ((int)floor(deg / 22.5 + 0.5) % 16 + 16) % 16;
        if (kk)
            snprintf(name, sizeof name, "%.48s@%d", png, kk);
        else
            snprintf(name, sizeof name, "%s", png);
        frame_fx(a, h->s, PR_ANIM_FX_IMAGE, ox, oy, name);
        /* the volcano's fireball: the first half of its flight is behind the
           mountain it comes from (VM video 2026-12-23 18:37:15; places of 9
           pictures fit this arc) */
        PrAnimFrame *hf = &a->f[a->n - 1];
        if (u < 0.5 && hf->nfx > 0 && gc_in_board(&hf->st, h->s) && gc_tile_c(&hf->st, h->s)->terrain == 4)
            hf->fx[hf->nfx - 1].alpha = PR_FX_UNDER;
    } else if (h->kind == SHOT_PLANE) {
        image_png(name, sizeof name, fx->image);
        /* AddReverseAirstrike: along y, the same picture (CLOSE MODEL: no clip of
           the bomb line in that direction) */
        int along_y = fx->kind == GS_FX_AIRSTRIKE_Y;
        pr_board_tile_px(!along_y, along_y, (el - PR_ANIM_PLANE_AT_MS) * 256 / PR_ANIM_PLANE_TILE_MS, 256, &ox, &oy);
        frame_fx(a, along_y ? (GcPoint){ h->t.x, 0 } : (GcPoint){ 0, h->t.y }, PR_ANIM_FX_IMAGE, ox, oy, name);
    } else if (h->kind == SHOT_DROP) {
        /* the shadow's six pictures: their starts in 1/100 of the fall (the same clips) */
        static const int at[6] = { 0, 37, 50, 63, 76, 92 };
        int f = 0;
        while (f < 5 && el * 100 >= at[f + 1] * h->dur)
            f++;
        frame_fx(a, h->t, PR_ANIM_FX_DROP_SHADOW, f, 0, "");
        image_png(name, sizeof name, fx->image);
        frame_fx(a, h->t, PR_ANIM_FX_IMAGE, 0, -(int)(pr_board_dropper_height() * (1.0 - u)), name);
    } else { /* a laser (the game's LaserArt: effects/laser*, an AddProjectile
           with tile pieces _start, _R / _U (+ 1, 2), _hit, not a bullet; tester
           2026-12-11: "the beam is off center"): the beam stands on every
           tile from the shooter to the end at once (pr_beam_piece); the push
           beam's clip 2026-12-18 13:48:30: about 0.33 s, then 0.12 s to fade */
        int f0 = a->f[a->n - 1].nfx, fade = el < PR_ANIM_BEAM_MS ? 0 : 12 - 4 * ((el - PR_ANIM_BEAM_MS) / 40);
        for (int k = 0; k <= len; k++) {
            pr_beam_piece(fx->image, dx, dy, k, len, name, sizeof name);
            frame_fx(a, (GcPoint){ (int8_t)(h->s.x + dx * k), (int8_t)(h->s.y + dy * k) }, PR_ANIM_FX_IMAGE, 0, 0, name);
        }
        snprintf(name, sizeof name, "%.44s_start.png", fx->image);
        frame_fx(a, h->s, PR_ANIM_FX_IMAGE, 0, 0, name);
        snprintf(name, sizeof name, "%.44s_hit.png", fx->image);
        const GcState *now = &a->f[a->n - 1].st;
        for (int k = 1; k <= len; k++) { /* the hit star on each unit, building and mountain, and at the end */
            GcPoint c = { (int8_t)(h->s.x + dx * k), (int8_t)(h->s.y + dy * k) };
            const GcTile *ct = &now->tiles[c.y * now->width + c.x];
            int on = k == len || (ct->flags & GC_TILE_BUILDING) || ct->terrain == 4;
            for (int i = 0; i < now->pawn_count && !on; i++)
                on = now->pawns[i].health > 0 && now->pawns[i].pos.x == c.x && now->pawns[i].pos.y == c.y;
            if (on)
                frame_fx(a, c, PR_ANIM_FX_IMAGE, 0, 0, name);
        }
        for (int q = f0; q < a->f[a->n - 1].nfx; q++)
            a->f[a->n - 1].fx[q].alpha = (uint8_t)(fade < 0 ? 4 : fade);
    }
}

static int tl_add_time(int nt, int t)
{
    for (int i = 0; i < nt; i++)
        if (g_tl_time[i] == t)
            return nt;
    if (nt < TL_TIMES)
        g_tl_time[nt++] = t;
    return nt;
}

/* The glides that the last frame's helpers added since slide s0 become
   timeline glides from t0; the frame keeps none. */
static int take_glides(PrAnim *a, int s0, const GcState *now, int ng, int t0, int dur)
{
    PrAnimFrame *f = &a->f[a->n - 1];
    for (int q = s0; q < f->nslide && ng < TL_GLIDES; q++) {
        TlGlide *g = &g_tl_glide[ng++];
        g->s = f->slide[q];
        g->t0 = t0;
        g->dur = g->s.bump ? PR_ANIM_BUMP_MS : dur > 0 ? dur : 1;
        const GcPawn *in = find_id(&f->st, g->s.id), *st = find_id(now, g->s.id);
        g->keep = in && (in->health > 0 || g->s.hit) && (!st || st->health <= 0 || (st->flags & GC_PAWN_DEAD));
        if (g->keep)
            g->pawn = *in;
    }
    f->nslide = s0;
    return ng;
}

/* What a bump does shows when the pushed unit is back on its tile, about 390 ms
   after the hit (lab 2026-12-26, tools/vm/statelab.py, 8 cases: 378 to 440 ms):
   the lost health of both, a death, the end of ice or a shield, a building's or
   mountain's damage. Until then the units and tiles are as the rows leave them
   without their pushes. Also the acid of a unit that dies in a push: it is on
   the ground when the unit arrives. */
static struct {
    GcPawn pawn; /* id -1: a tile */
    int at;
    GcTile tile;
    int until;
} g_tl_late[TL_LATE];
static int g_tl_nlate;
static int g_late_power, g_late_power_until; /* the grid before the building's loss */

static void late_pawn(const GcState *hit, const GcState *now, int32_t id, int until)
{
    const GcPawn *h = find_id(hit, id), *z = find_id(now, id);
    if (!h || h->health <= 0 || (h->flags & GC_PAWN_DEAD) || (z && memcmp(h, z, sizeof *h) == 0))
        return; /* the hit itself destroys it: at once */
    if (g_tl_nlate >= TL_LATE) {
        pr_cap_full("late units");
        return;
    }
    g_tl_late[g_tl_nlate].pawn = *h;
    g_tl_late[g_tl_nlate++].until = until;
}

static void late_tile(const GcState *now, GcPoint at, const GcTile *t, int until)
{
    const GcTile *z = gc_tile_c(now, at);
    if (!z || !t || (z->terrain == t->terrain && z->health == t->health && z->flags == t->flags))
        return;
    if (g_tl_nlate >= TL_LATE) {
        pr_cap_full("late tiles");
        return;
    }
    g_tl_late[g_tl_nlate].pawn.id = -1;
    g_tl_late[g_tl_nlate].at = at.y * now->width + at.x;
    g_tl_late[g_tl_nlate].tile = *t;
    g_tl_late[g_tl_nlate++].until = until;
}

static void put_pawn(GcState *st, const GcPawn *p);

/* st as it shows at time cur; with at_end, what ends at cur still holds */
static void late_put(GcState *st, int cur, int at_end)
{
    for (int k = 0; k < g_tl_nlate; k++) {
        if (at_end ? cur > g_tl_late[k].until : cur >= g_tl_late[k].until)
            continue;
        if (g_tl_late[k].pawn.id >= 0)
            put_pawn(st, &g_tl_late[k].pawn);
        else
            st->tiles[g_tl_late[k].at] = g_tl_late[k].tile;
    }
    if (at_end ? cur <= g_late_power_until : cur < g_late_power_until)
        st->power = (int16_t)g_late_power;
}

/* the bumps of the acting rows (g_rows) at cur: before (the rows' own moves
   done), hit (after the rows without their pushes), now */
static void late_bumps(const GcState *before, const GcState *hit, const GcState *now, int cur)
{
    static const int8_t pdx[4] = { 0, 1, 0, -1 }, pdy[4] = { -1, 0, 1, 0 };
    for (int k = 0; k < g_nrows; k++) {
        const GcDamage *w = &g_rows[k];
        if (w->moves || w->push < 0 || w->push > 3)
            continue;
        for (int i = 0; i < before->pawn_count; i++) {
            const GcPawn *r = &before->pawns[i];
            if (r->health <= 0 || (r->flags & (GC_PAWN_DEAD | GC_PAWN_UNPUSHABLE)) || r->pos.x != w->x || r->pos.y != w->y)
                continue;
            GcPoint to = { (int8_t)(w->x + pdx[w->push]), (int8_t)(w->y + pdy[w->push]) }, end = landing(before, r);
            const GcPawn *h = find_id(hit, r->id);
            int dead = !h || h->health <= 0 || (h->flags & GC_PAWN_DEAD);
            if (!gc_in_board(before, to))
                continue;
            if (dead) { /* its acid */
                const GcTile *t0 = gc_tile_c(before, end), *t1 = gc_tile_c(now, end);
                if (t1->terrain != 3 && !(t0->flags & GC_TILE_ACID) && (t1->flags & GC_TILE_ACID)) {
                    GcTile dry = *t1;
                    dry.flags &= (uint16_t)~GC_TILE_ACID;
                    late_tile(now, end, &dry, cur + PR_ANIM_PUSH_MS);
                }
                continue;
            }
            if (!gc_in_board(hit, h->pos))
                continue;
            if (end.x != r->pos.x || end.y != r->pos.y) { /* what waits on the tile where it goes acts when it is there (lab 2026-12-26, b10 to b12) */
                const uint32_t S = GC_PAWN_FIRE | GC_PAWN_ACID | GC_PAWN_FROZEN | GC_PAWN_SHIELD;
                const GcPawn *z = find_id(now, r->id);
                if (z && z->health > 0 && !(z->flags & GC_PAWN_DEAD)) {
                    static GcState was;
                    was = *now;
                    GcPawn *w0 = gc_pawn_find(&was, r->id);
                    w0->flags = (w0->flags & ~S) | (h->flags & S);
                    w0->health = h->health;
                    late_pawn(&was, now, r->id, cur + PR_ANIM_PUSH_MS);
                }
                late_tile(now, end, gc_tile_c(hit, end), cur + PR_ANIM_PUSH_MS);
                continue;
            }
            int until = cur + PR_ANIM_BUMP_MS;
            if (g_tl_nbump < TL_LATE) {
                g_tl_bump[g_tl_nbump].at = to;
                g_tl_bump[g_tl_nbump].frame = -1;
                g_tl_bump[g_tl_nbump++].until = until;
            }
            late_pawn(hit, now, r->id, until);
            late_tile(now, r->pos, gc_tile_c(hit, r->pos), until);
            for (int m = 0; m < before->pawn_count; m++)
                if (before->pawns[m].id != r->id && before->pawns[m].health > 0 && gc_pawn_covers(&before->pawns[m], to))
                    late_pawn(hit, now, before->pawns[m].id, until);
            late_tile(now, to, gc_tile_c(hit, to), until);
            if (hit->power != now->power && (gc_tile_c(hit, to)->flags & GC_TILE_BUILDING)) {
                g_late_power = hit->power;
                g_late_power_until = until;
            }
        }
    }
}

static void put_pawn(GcState *st, const GcPawn *p)
{
    for (int k = 0; k < st->pawn_count; k++)
        if (st->pawns[k].id == p->id) {
            st->pawns[k] = *p;
            return;
        }
    if (st->pawn_count >= GC_PAWN_MAX)
        return;
    int at = st->pawn_count++; /* the array stays sorted by id */
    while (at > 0 && st->pawns[at - 1].id > p->id) {
        st->pawns[at] = st->pawns[at - 1];
        at--;
    }
    st->pawns[at] = *p;
}

static void attack_frames(PrAnim *a, const GcState *before, const GcState *after, GcPoint from, const GcDamage *rows,
                          const GsRowFx *fx, int n)
{
    if (n > TL_ROWS)
        n = TL_ROWS;
    int nshot = 0, t = 0, shell = 0, nlunge = 0;
    struct { int32_t id; int t, dx, dy; } lunge[8];
    static GcState walk; /* where the units stand for the next row (a dash, then its lunge) */
    walk = *before;
    /* 1. the clock of the rows */
    int fly_dur[8], fly_row[8], nfly = 0, first_hit = -1;
    for (int i = 0; i < n; i++) {
        GcPoint at = { rows[i].x, rows[i].y };
        int busy = 0; /* how long the row's own flight, move or strike takes */
        g_tl_at[i] = t;
        if (rows[i].moves) {
            int d = abs(rows[i].to.x - rows[i].from.x) + abs(rows[i].to.y - rows[i].from.y);
            int leap = fx[i].kind == GS_FX_LEAP, other = rows[i].from.x != from.x || rows[i].from.y != from.y;
            int walks = fx[i].kind == GS_FX_NONE; /* AddMove: a walk's speed, no trail */
            busy = fx[i].kind == GS_FX_TELEPORT ? 2 * PR_ANIM_RIFT_MS : leap && other ? PR_ANIM_THROW_MS : leap ? PR_ANIM_LEAP_MS
                   : walks ? PR_ANIM_STEP_MS * d : PR_ANIM_CHARGE_MS * d;
            if (nfly < 8) {
                fly_dur[nfly] = busy;
                fly_row[nfly++] = i;
            }
            for (int k = 0; k < walk.pawn_count; k++)
                if (walk.pawns[k].pos.x == rows[i].from.x && walk.pawns[k].pos.y == rows[i].from.y && walk.pawns[k].health > 0) {
                    walk.pawns[k].pos = rows[i].to;
                    break;
                }
        } else if ((fx[i].kind == GS_FX_PROJECTILE || fx[i].kind == GS_FX_ARTILLERY) && gc_in_board(before, at)) {
            GcPoint s = gc_in_board(before, fx[i].from) ? fx[i].from : from;
            int len = abs(at.x - s.x) + abs(at.y - s.y);
            int kind = fx[i].kind == GS_FX_ARTILLERY ? SHOT_SHELL : pr_beam_is_laser(fx[i].image) ? SHOT_BEAM : SHOT_BULLET;
            if (len > 0 && gc_in_board(before, s)) {
                busy = kind == SHOT_SHELL ? PR_ANIM_SHELL_MS : kind == SHOT_BEAM ? PR_ANIM_BEAM_MS + PR_ANIM_BEAM_FADE_MS
                                                                                 : PR_ANIM_SHOT_MS * len;
                if (nshot < TL_SHOTS && fx[i].image[0])
                    g_tl_shot[nshot++] = (TlShot){ i, t, busy, kind, s, at };
                shell |= kind == SHOT_SHELL;
            }
            g_tl_at[i] = kind == SHOT_BEAM ? t : t + busy; /* a beam is there at once */
            if (kind == SHOT_BEAM)
                busy = 0; /* and FULL_DELAY after it is no wait: both legs of a bent beam stand
                             together (preview recording 2026-12-22, Prime_TC_BendBeam) */
        } else if ((fx[i].kind == GS_FX_AIRSTRIKE || fx[i].kind == GS_FX_AIRSTRIKE_Y) && fx[i].image[0] && gc_in_board(before, fx[i].from)) {
            busy = PR_ANIM_PLANE_MS; /* only the plane's own flight: no row waits for it */
            if (nshot < TL_SHOTS)
                g_tl_shot[nshot++] = (TlShot){ i, t, busy, SHOT_PLANE, fx[i].from, fx[i].from };
            g_tl_at[i] = t;
            busy = 0;
        } else if (fx[i].kind == GS_FX_DROP && gc_in_board(before, at)) {
            /* no row waits for it: its fDelay is the row's own (0) */
            int twice = nshot > 0 && g_tl_shot[nshot - 1].kind == SHOT_DROP && g_tl_shot[nshot - 1].t0 == t &&
                        g_tl_shot[nshot - 1].t.x == at.x && g_tl_shot[nshot - 1].t.y == at.y; /* the scripts drop each pylon twice: one picture */
            if (nshot < TL_SHOTS && fx[i].image[0] && !twice)
                g_tl_shot[nshot++] = (TlShot){ i, t, PR_ANIM_DROPPER_MS, SHOT_DROP, at, at };
            g_tl_at[i] = t + PR_ANIM_DROPPER_MS;
        } else if (fx[i].kind == GS_FX_MELEE && nlunge < 8 && gc_in_board(before, fx[i].from) && gc_in_board(before, at)) {
            /* the attacker's lunge toward the row's tile, then the strike: each
               melee row has its own, and its fDelay runs from the lunge's start
               (lab recordings 2026-12-22: the Scorpion leader's four strikes,
               fDelay 0.35, one each 0.37 s with a lunge each; the Hornet
               leader, 0.25: the next tiles 0.09 s after the first one's hit) */
            int lunge_dx = step_dir(at.x - fx[i].from.x), lunge_dy = step_dir(at.y - fx[i].from.y);
            for (int k = 0; k < walk.pawn_count && (lunge_dx || lunge_dy); k++) {
                const GcPawn *q = &walk.pawns[k];
                if (q->pos.x != fx[i].from.x || q->pos.y != fx[i].from.y || q->health <= 0 || (q->flags & GC_PAWN_DEAD))
                    continue;
                lunge[nlunge].id = q->id;
                lunge[nlunge].t = t;
                lunge[nlunge].dx = lunge_dx;
                lunge[nlunge++].dy = lunge_dy;
                busy = PR_ANIM_LUNGE_MS;
                g_tl_at[i] = t + busy;
                /* FULL_DELAY waits until the pushed unit stands again (VM recording 2026-12-30, Jelly_Regen1: the
                   next row's effect 1.37 s after the hit, 1 s of it a delay row) */
                if (rows[i].push >= 0 && rows[i].push <= 3 && gc_pawn_at(&walk, at))
                    busy += PR_ANIM_PUSH_MS;
                break;
            }
        }
        /* a chasm in place of water: FULL_DELAY waits until it has drained
           (preview recording 2026-12-21, Support_Waterdrill) */
        if (rows[i].terrain == 9 && gc_in_board(before, at) && gc_tile_c(before, at)->terrain == 3)
            busy += PR_BOARD_DRAIN_MS;
        if (at.x >= 0 && first_hit < 0 && (rows[i].damage || fx[i].anim[0] || (rows[i].push >= 0 && rows[i].push <= 3)))
            first_hit = g_tl_at[i];
        t += fx[i].delay > 0.0f ? (int)(fx[i].delay * 1000.0f + 0.5f) : fx[i].delay < 0.0f ? busy : 0;
    }
    if (first_hit < 0)
        first_hit = 0;
    /* 2. the times where something starts or ends */
    int nt = tl_add_time(0, 0), ng = 0, end = first_hit, nrift = 0;
    struct { GcPoint at; int t; } rift[8]; /* the second strip of each teleport */
    for (int i = 0; i < n; i++) {
        nt = tl_add_time(nt, g_tl_at[i]);
        if (g_tl_at[i] > end)
            end = g_tl_at[i];
    }
    for (int k = 0; k < nlunge && ng < TL_GLIDES; k++) {
        nt = tl_add_time(nt, lunge[k].t);
        g_tl_glide[ng++] = (TlGlide){ .s = { .id = lunge[k].id, .dx = (int8_t)lunge[k].dx, .dy = (int8_t)lunge[k].dy, .hop = 4 },
                                      .t0 = lunge[k].t, .dur = PR_ANIM_LUNGE_MS };
    }
    for (int k = 0; k < nshot; k++) {
        const TlShot *h = &g_tl_shot[k];
        int step = h->kind == SHOT_SHELL ? 50 : h->kind == SHOT_BEAM ? h->dur : 28;
        if (h->kind == SHOT_DROP) { /* many fall at a time (the final cave): one beat for all, a picture of the device each */
            nt = tl_add_time(nt, h->t0);
            for (int e = (h->t0 / 33 + 1) * 33; e < h->t0 + h->dur; e += 33)
                nt = tl_add_time(nt, e);
        } else
            for (int e = 0; e < h->dur; e += step)
                nt = tl_add_time(nt, h->t0 + e);
        if (h->kind == SHOT_BEAM)
            for (int e = PR_ANIM_BEAM_MS; e < h->dur; e += 40)
                nt = tl_add_time(nt, h->t0 + e);
        nt = tl_add_time(nt, h->t0 + h->dur);
        if (h->t0 + h->dur > end)
            end = h->t0 + h->dur;
    }
    for (int k = 0; k < nfly; k++)
        if (g_tl_at[fly_row[k]] + fly_dur[k] > end)
            end = g_tl_at[fly_row[k]] + fly_dur[k];
    /* 3. the frames. The state at a time: the rows that have acted by then */
    static GcState now, was;
    static GcDamage act[TL_ROWS];
    static const char *act_script[TL_ROWS];
    was = *before;
    now = *before;
    for (int k = 0; k < now.pawn_count; k++) /* the boost ends when the shot leaves, not when it lands (lab clip boosted 2026-12-22) */
        if (now.pawns[k].boosted && now.pawns[k].pos.x == from.x && now.pawns[k].pos.y == from.y) {
            const GcPawn *z = find_id(after, now.pawns[k].id);
            now.pawns[k].boosted = z && z->boosted;
        }
    was = now;
    int last_act = 0, settle = 0;
    g_tl_nlate = 0;
    g_late_power_until = 0;
    g_tl_nbump = 0;
    for (int i = 0; i < n; i++)
        last_act = g_tl_at[i] > last_act ? g_tl_at[i] : last_act;
    for (int cur = 0, guard = 0; guard < TL_TIMES * 2; guard++) {
        int next = -1;
        /* the rows that act now */
        int na = 0, stage = 0;
        for (int i = 0; i < n; i++)
            if (g_tl_at[i] == cur) {
                act_script[na] = fx[i].script;
                act[na++] = rows[i];
                stage = 1;
            }
        if (stage) {
            was = now;
            if (cur >= last_act)
                now = *after;
            else if (na > 0) {
                now.death_count = 0;
                gc_apply_effect(&now, act, na);
                /* the tiles a row's script changes (Board:SetCustomTile): not
                   in the core's effect (tester 2026-11-27: the Terraformer
                   "turns the tiles in a wave") */
                for (int i = 0; i < na; i++)
                {
                    int id, mx, my; /* a mech that the row puts on the board */
                    const char *sp = act_script[i] ? strstr(act_script[i], "Board:GetPawn(") : NULL;
                    if (sp && sscanf(sp, "Board:GetPawn(%d):SetSpace(Point( %d , %d ))", &id, &mx, &my) == 3 && !find_id(&now, id) && find_id(after, id))
                        gc_pawn_add(&now, find_id(after, id));
                    if (act_script[i] && strstr(act_script[i], "SetCustomTile") && gc_in_board(&now, (GcPoint){ act[i].x, act[i].y }))
                        now.tiles[act[i].y * now.width + act[i].x] = after->tiles[act[i].y * after->width + act[i].x];
                }
            }
        }
        if (pr_anim_add(a, &now, NULL, 1) != 0)
            break;
        PrAnimFrame *f = &a->f[a->n - 1];
        static GcState nopush, vis; /* the rows without their pushes; what shows now */
        int pushes = 0;
        if (stage) {
            g_rows = act;
            g_nrows = na;
            static GcDamage still[TL_ROWS];
            for (int i = 0; i < na; i++) {
                still[i] = act[i];
                if (!act[i].moves && act[i].push >= 0 && act[i].push <= 3)
                    still[i].push = -1, pushes = 1;
                /* a later row on what waits for its bump: no waiting */
                for (int k = 0; k < g_tl_nlate; k++) {
                    GcPoint q = g_tl_late[k].pawn.id >= 0 ? g_tl_late[k].pawn.pos : (GcPoint){ (int8_t)(g_tl_late[k].at % now.width), (int8_t)(g_tl_late[k].at / now.width) };
                    if (!act[i].moves && q.x == act[i].x && q.y == act[i].y && g_tl_late[k].until > cur)
                        g_tl_late[k].until = cur;
                }
            }
            if (pushes) {
                nopush = was;
                nopush.death_count = 0;
                gc_apply_effect(&nopush, still, na);
            }
            /* the rows' own moves, then the pushes */
            static GcState mid;
            mid = was;
            for (int k = 0; k < nfly; k++) {
                const GcDamage *w = &rows[fly_row[k]];
                if (g_tl_at[fly_row[k]] != cur)
                    continue;
                for (int m = 0; m < mid.pawn_count; m++) {
                    GcPawn *q = &mid.pawns[m];
                    const GcPawn *q0 = find_id(&was, q->id);
                    if (!q0 || q0->pos.x != w->from.x || q0->pos.y != w->from.y || q->pos.x != w->from.x ||
                        q->pos.y != w->from.y || q->health <= 0 || (w->from.x == w->to.x && w->from.y == w->to.y))
                        continue;
                    q->pos = w->to;
                    if (fx[fly_row[k]].kind == GS_FX_TELEPORT) {
                        frame_fx(a, w->from, PR_ANIM_FX_ANIM, 0, 0, "UnitRift");
                        if (nrift < 8) {
                            rift[nrift].at = w->to;
                            rift[nrift++].t = cur + PR_ANIM_RIFT_MS;
                            nt = tl_add_time(nt, cur + PR_ANIM_RIFT_MS);
                        }
                    }
                    if (ng < TL_GLIDES) {
                        TlGlide *g = &g_tl_glide[ng++];
                        const GcPawn *z = find_id(&now, q->id);
                        *g = (TlGlide){ .s = { .id = q->id, .dx = (int8_t)(w->from.x - w->to.x), .dy = (int8_t)(w->from.y - w->to.y),
                                               .hop = fx[fly_row[k]].kind == GS_FX_TELEPORT ? 6 : fx[fly_row[k]].kind == GS_FX_LEAP ? 3 : w->to.x != w->from.x && w->to.y != w->from.y ? 7 : fx[fly_row[k]].kind == GS_FX_CHARGE ? 5 : 0 },
                                        .t0 = cur, .dur = fly_dur[k] > 0 ? fly_dur[k] : 1 };
                        g->keep = !z || z->health <= 0 || (z->flags & GC_PAWN_DEAD);
                        if (g->keep)
                            g->pawn = *q;
                    }
                    break;
                }
            }
            for (int i = 0; i < n; i++) /* the rows' strips, the deaths over them */
                if (g_tl_at[i] == cur && fx[i].anim[0] && rows[i].x >= 0 && g_length && g_length(g_length_ctx, fx[i].anim) >= 0)
                    frame_fx(a, (GcPoint){ rows[i].x, rows[i].y }, PR_ANIM_FX_ANIM, 0, 0, fx[i].anim);
            for (int i = 0; i < n; i++)
                if (g_tl_at[i] == cur && fx[i].kind == GS_FX_DROP && fx[i].spawn[0])
                    g_crushed = (GcPoint){ rows[i].x, rows[i].y };
            if (pushes)
                late_bumps(&mid, &nopush, &now, cur);
            g_nopush = pushes ? &nopush : NULL;
            vis = now;
            late_put(&vis, cur, 0);
            f->st = vis;
            if (add_deaths_ex(a, &mid, &vis, 1, 1) > 0 && g_crushed.x >= 0 && cur + PR_ANIM_CRUSH_MS > settle)
                settle = cur + PR_ANIM_CRUSH_MS;
            g_crushed = (GcPoint){ -1, -1 };
            add_burrows(a, &mid, &vis);
            add_push_slides(a, &mid, &vis);
            add_pushed_dying(a, &mid, &vis);
            g_nopush = NULL;
            int g0 = ng;
            ng = take_glides(a, 0, &now, ng, cur, PR_ANIM_PUSH_MS);
            f->st = now;
            if (ng > g0 && cur + PR_ANIM_PUSH_MS > settle)
                settle = cur + PR_ANIM_PUSH_MS;
            for (int k = 0; k < g_tl_nlate; k++)
                nt = tl_add_time(nt, g_tl_late[k].until);
            int fall = add_collapses(a, &was, &vis);
            if (fall > 0 && cur + fall > settle)
                settle = cur + fall;
            mine_blasts(a, &was, &vis);
            g_rows = NULL;
            g_nrows = 0;
            for (int i = 0; i < n; i++) {
                if (g_tl_at[i] != cur)
                    continue;
                GcPoint at = { rows[i].x, rows[i].y };
                if (fx[i].kind == GS_FX_DROP && gc_in_board(before, at)) { /* it lands: stones and a dark cloud (lab clips 2026-12-22) */
                    frame_fx(a, at, PR_ANIM_FX_RUBBLE, 0, 0, "");
                    frame_fx(a, at, PR_ANIM_FX_BURST, 0, 0, "Emitter_Pod_Burst");
                    if (rows[i].terrain == 1) /* TERRAIN_BUILDING: a pylon */
                        frame_fx(a, at, PR_ANIM_FX_BUILD, 0, 0, "");
                }
                int who, mx, my;
                char ev[48];
                const char *sp = strstr(fx[i].script, "Board:GetPawn(");
                if (sp && strstr(sp, ":SpawnAnimation()") && sscanf(sp, "Board:GetPawn(%d):SetSpace(Point( %d , %d ))", &who, &mx, &my) == 3)
                    frame_fx(a, (GcPoint){ (int8_t)mx, (int8_t)my }, PR_ANIM_FX_LAND, who, 0, "");
                if (sscanf(fx[i].script, "PrepareVoiceEvent(\"%47[^\"]\",%d)", ev, &who) == 2)
                    frame_fx(a, (GcPoint){ -1, -1 }, PR_ANIM_FX_VOICE, who, 0, ev);
                /* M4: a tile's sound (SpaceDamage.sSound) when its row acts;
                   AddSound's row at (-1, -1) in its turn */
                if (fx[i].sound[0])
                    frame_fx(a, rows[i].x >= 0 ? at : (GcPoint){ -1, -1 }, PR_ANIM_FX_SOUND, 0, 0, fx[i].sound);
                if (armor_stops(&was, &now, &rows[i])) {
                    frame_fx(a, at, PR_ANIM_FX_ARMOR, gc_pawn_at(&was, at)->id, 0, "combat/icons/icon_armor.png");
                    settle = cur + PR_ANIM_ARMOR_REST_MS;
                } else if (armor_takes(&was, &now, &rows[i]))
                    frame_fx(a, at, PR_ANIM_FX_ARMOR, gc_pawn_at(&was, at)->id, 0, "combat/icons/icon_armor.png");
                const GcPawn *hl = row_heals(&was, &now, &rows[i]); /* where it stands by now: an earlier row can push it there (Jelly_Regen_Tooltip) */
                if (hl) {
                    frame_fx(a, at, PR_ANIM_FX_HEAL, 0, find_id(&now, hl->id)->health - hl->health, "");
                    settle = cur + PR_ANIM_HEAL_REST_MS;
                }
                int bx, by;
                char bn[48];
                if (sscanf(fx[i].script, "Board:AddBurst(Point( %d, %d ),\"%47[^\"]\"", &bx, &by, bn) == 3 &&
                    gc_in_board(before, (GcPoint){ (int8_t)bx, (int8_t)by }))
                    frame_fx(a, (GcPoint){ (int8_t)bx, (int8_t)by }, PR_ANIM_FX_BURST, 0, 0, bn);
                if (from.x < 0 && strstr(fx[i].script, "Board:Slide(")) { /* Mission_Final's end */
                    frame_fx(a, (GcPoint){ -1, -1 }, PR_ANIM_FX_SLIDE_UP, 0, 0, "Slide");
                    settle = cur + PR_BOARD_SLIDE_MS;
                }
                /* an effect of the mission itself: the shake in its turn (VM video 2026-12-22 21:48:32, Mission_Final's end) */
                if ((fx[i].delay > 0.0f || (from.x < 0 && cur > 0)) && pr_anim_shake_ms(fx[i].script) > 0) /* the ground shakes before the rocket goes (lab clip satellite) */
                    frame_fx(a, (GcPoint){ -1, -1 }, PR_ANIM_FX_SHAKE, pr_anim_shake_ms(fx[i].script), 0, "StartShake");
                const char *ca = strstr(fx[i].script, ":SetCustomAnim(\"");
                if (ca && strstr(fx[i].script, ":FlyAway()") && sscanf(ca, ":SetCustomAnim(\"%47[^\"]\"", bn) == 1 && gc_in_board(before, at))
                    frame_fx(a, at, PR_ANIM_FX_FLYAWAY, 0, 0, bn);
                if (fx[i].bounce && gc_in_board(before, fx[i].bounce_at))
                    frame_fx(a, fx[i].bounce_at, PR_ANIM_FX_BOUNCE, fx[i].bounce, 0, "");
            }
            if (g_impact < 0 && cur >= first_hit)
                g_impact = a->n - 1;
            for (int k = 0; k < ng; k++) {
                nt = tl_add_time(nt, g_tl_glide[k].t0 + g_tl_glide[k].dur);
                if (g_tl_glide[k].t0 + g_tl_glide[k].dur > end)
                    end = g_tl_glide[k].t0 + g_tl_glide[k].dur;
            }
        }
        for (int k = 0; k < nrift; k++)
            if (rift[k].t == cur)
                frame_fx(a, rift[k].at, PR_ANIM_FX_ANIM, 0, 0, "UnitRift");
        for (int k = 0; k < g_tl_nbump; k++)
            if (g_tl_bump[k].until == cur)
                g_tl_bump[k].frame = a->n - 1;
        int ends = 0;
        for (int k = 0; k < g_tl_nlate; k++)
            ends |= g_tl_late[k].until == cur && g_tl_late[k].pawn.id < 0;
        if (ends) { /* the bump's damage to a building or a mountain */
            vis = now;
            late_put(&vis, cur, 1);
            static GcState then;
            then = now;
            late_put(&then, cur, 0);
            int fall = add_collapses(a, &vis, &then);
            if (fall > 0 && cur + fall > settle)
                settle = cur + fall;
            mine_blasts(a, &vis, &then);
            for (int k = 0; k < g_tl_nlate; k++) { /* a unit takes the acid of a pool: green crystals (lab 2026-12-26, "V5|pool") */
                GcPoint q = { (int8_t)(g_tl_late[k].at % now.width), (int8_t)(g_tl_late[k].at / now.width) };
                if (g_tl_late[k].until == cur && g_tl_late[k].pawn.id < 0 && g_tl_late[k].tile.terrain != 3 && (g_tl_late[k].tile.flags & GC_TILE_ACID) &&
                    !(gc_tile_c(&then, q)->flags & GC_TILE_ACID))
                    frame_fx(a, q, PR_ANIM_FX_ANIM, 0, 0, "Splash_acid");
            }
        }
        late_put(&f->st, cur, 0);
        for (int i = 0; i < nt; i++)
            if (g_tl_time[i] > cur && (next < 0 || g_tl_time[i] < next))
                next = g_tl_time[i];
        for (int k = 0; k < ng; k++) {
            const TlGlide *g = &g_tl_glide[k];
            int g_end = g->t0 + g->dur;
            if (cur < g->t0 || cur >= g_end || f->nslide >= PR_ANIM_SLIDES)
                continue;
            if (g->keep)
                put_pawn(&f->st, &g->pawn);
            int later = 0; /* a newer glide of the same unit takes over */
            for (int m = k + 1; m < ng; m++)
                later |= g_tl_glide[m].s.id == g->s.id && cur >= g_tl_glide[m].t0 &&
                         cur < g_tl_glide[m].t0 + g_tl_glide[m].dur;
            if (later)
                continue;
            f->slide[f->nslide] = g->s;
            if (cur > g->t0 || (next > 0 && next < g_end)) {
                f->slide[f->nslide].part0 = (uint8_t)((cur - g->t0) * 255 / g->dur);
                int p1 = ((next > 0 && next < g_end ? next : g_end) - g->t0) * 255 / g->dur;
                f->slide[f->nslide].part1 = (uint8_t)(p1 > 0 ? p1 : 1);
            }
            f->nslide++;
        }
        for (int k = 0; k < nshot; k++)
            if (cur >= g_tl_shot[k].t0 && cur < g_tl_shot[k].t0 + g_tl_shot[k].dur) {
                int nx = next > 0 && next < g_tl_shot[k].t0 + g_tl_shot[k].dur ? next : g_tl_shot[k].t0 + g_tl_shot[k].dur;
                shot_draw(a, &g_tl_shot[k], &fx[g_tl_shot[k].row],
                          g_tl_shot[k].kind == SHOT_BEAM ? cur - g_tl_shot[k].t0 : (cur + nx) / 2 - g_tl_shot[k].t0);
            }
        if (next < 0)
            break;
        f->ms = (uint16_t)(next - cur);
        cur = next;
    }
    /* the rest until the board is settled (the recorder's measured length
       from the first hit; pr_anim.h, PR_ANIM_SETTLE_MS) */
    g_quiet = end > last_act ? end : last_act;
    for (int i = 0; i < n; i++) {
        int ms = fx[i].anim[0] && rows[i].x >= 0 && g_length ? g_length(g_length_ctx, fx[i].anim) : 0;
        if (g_tl_at[i] + ms > g_quiet)
            g_quiet = g_tl_at[i] + ms;
    }
    int whole = first_hit + (shell ? PR_ANIM_SHELL_REST_MS : PR_ANIM_SETTLE_MS);
    if (settle > whole)
        whole = settle;
    if (a->n > 0)
        a->f[a->n - 1].ms = (uint16_t)(whole - end > 100 ? whole - end : 100);
}

int pr_anim_leaps(const PrAnimFrame *f, int32_t id)
{
    for (int k = 0; f && k < f->nslide; k++)
        if (f->slide[k].id == id && (f->slide[k].hop == 3 || f->slide[k].hop == 5))
            return 1;
    return 0;
}

int pr_anim_merge_fx(PrAnim *a, int k)
{
    int between = 0;
    for (int i = k + 1; i < a->n - 1; i++)
        between += a->f[i].ms;
    if (k < 0 || k >= a->n - 1 || between > 33)
        return -1;
    PrAnimFrame *f = &a->f[a->n - 1];
    for (int i = 0; i < a->f[k].nfx && f->nfx < PR_ANIM_FX; i++)
        f->fx[f->nfx++] = a->f[k].fx[i];
    memmove(&a->f[k], &a->f[k + 1], (size_t)(a->n - 1 - k) * sizeof a->f[0]);
    a->n--;
    return 0;
}
