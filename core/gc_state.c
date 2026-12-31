/* gridcore core: state helpers and RNG. No game rules here. */
#include "gc_state.h"

#include <stdio.h>
#include <string.h>

int gc_state_init(GcState *st, int width, int height, uint32_t seed)
{
    memset(st, 0, sizeof *st);
    if (width < 1 || height < 1 || width > GC_BOARD_MAX || height > GC_BOARD_MAX)
        return -1;
    st->width = (int8_t)width;
    st->height = (int8_t)height;
    gc_rng_seed(&st->rng, seed);
    return 0;
}

int gc_in_board(const GcState *st, GcPoint p)
{
    return p.x >= 0 && p.y >= 0 && p.x < st->width && p.y < st->height;
}

GcTile *gc_tile(GcState *st, GcPoint p)
{
    return gc_in_board(st, p) ? &st->tiles[p.y * st->width + p.x] : NULL;
}

const GcTile *gc_tile_c(const GcState *st, GcPoint p)
{
    return gc_in_board(st, p) ? &st->tiles[p.y * st->width + p.x] : NULL;
}

int gc_mech_damage(const GcState *st)
{
    int n = 0;
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *p = &st->pawns[i];
        int hp = p->health > 0 ? p->health : 0;
        if ((p->flags & GC_PAWN_MECH) && p->max_health > hp)
            n += p->max_health - hp;
    }
    return n;
}

GcPawn *gc_pawn_find(GcState *st, int32_t id)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].id == id)
            return &st->pawns[i];
    return NULL;
}

int gc_pawn_covers(const GcPawn *pawn, GcPoint p)
{
    if (pawn->pos.x == p.x && pawn->pos.y == p.y)
        return 1;
    for (int k = 0; k < pawn->extra_count; k++)
        if (pawn->pos.x + pawn->extra[k].x == p.x && pawn->pos.y + pawn->extra[k].y == p.y)
            return 1;
    return 0;
}

GcPawn *gc_pawn_at(GcState *st, GcPoint p)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (gc_pawn_covers(&st->pawns[i], p))
            return &st->pawns[i];
    return NULL;
}

GcPawn *gc_pawn_add(GcState *st, const GcPawn *pawn)
{
    if (st->pawn_count >= GC_PAWN_MAX || gc_pawn_find(st, pawn->id))
        return NULL;
    int i = st->pawn_count;
    while (i > 0 && st->pawns[i - 1].id > pawn->id) {
        st->pawns[i] = st->pawns[i - 1];
        i--;
    }
    st->pawns[i] = *pawn;
    st->pawns[i].type[GC_TYPE_LEN - 1] = '\0';
    st->pawn_count++;
    if (pawn->id > st->last_id)
        st->last_id = pawn->id;
    return &st->pawns[i];
}

int32_t gc_pawn_next_id(const GcState *st, int32_t first)
{
    int32_t id = first > st->last_id ? first : st->last_id + 1;
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].id >= id)
            id = st->pawns[i].id + 1;
    for (int i = 0; i < st->spawn_count; i++)
        if (st->spawns[i].id >= id)
            id = st->spawns[i].id + 1;
    return id;
}

int gc_tele_pad(const GcState *st, GcPoint p)
{
    for (int i = 0; i < st->tele_count; i++)
        if (st->tele[i].x == p.x && st->tele[i].y == p.y)
            return i;
    return -1;
}

int gc_tele_add(GcState *st, GcPoint a, GcPoint b)
{
    if (st->tele_count + 2 > GC_TELE_MAX || !gc_tile(st, a) || !gc_tile(st, b) || (a.x == b.x && a.y == b.y) ||
        gc_tele_pad(st, a) >= 0 || gc_tele_pad(st, b) >= 0)
        return -1;
    st->tele[st->tele_count++] = a;
    st->tele[st->tele_count++] = b;
    return 0;
}

/* L1: lava is water (terrain 3) with its bit in st->lava; ice over it keeps
   the bit, so that it is lava again when the ice breaks */
int gc_is_lava(const GcState *st, GcPoint p)
{
    return gc_in_board(st, p) && st->tiles[p.y * st->width + p.x].terrain == 3 &&
           ((st->lava >> (p.y * GC_BOARD_MAX + p.x)) & 1u);
}

void gc_set_lava(GcState *st, GcPoint p, int on)
{
    if (!gc_in_board(st, p))
        return;
    uint64_t bit = (uint64_t)1 << (p.y * GC_BOARD_MAX + p.x);
    st->lava = on ? st->lava | bit : st->lava & ~bit;
}

int gc_pawn_remove(GcState *st, int32_t id)
{
    for (int i = 0; i < st->pawn_count; i++) {
        if (st->pawns[i].id == id) {
            memmove(&st->pawns[i], &st->pawns[i + 1], (size_t)(st->pawn_count - i - 1) * sizeof st->pawns[0]);
            st->pawn_count--;
            return 0;
        }
    }
    return -1;
}

static int pawn_equal(const GcPawn *a, const GcPawn *b)
{
    if (a->extra_count != b->extra_count)
        return 0;
    for (int k = 0; k < a->extra_count; k++)
        if (a->extra[k].x != b->extra[k].x || a->extra[k].y != b->extra[k].y)
            return 0;
    return a->id == b->id && strcmp(a->type, b->type) == 0 && a->pos.x == b->pos.x && a->pos.y == b->pos.y &&
           a->health == b->health && a->team == b->team && a->flags == b->flags && a->mites == b->mites && a->no_acid == b->no_acid && a->max_health == b->max_health &&
           (!(a->flags & GC_PAWN_QUEUED) || (a->queue_dir.x == b->queue_dir.x && a->queue_dir.y == b->queue_dir.y &&
                                              a->queue_seq == b->queue_seq && a->queue_skill == b->queue_skill)) &&
           (!(a->flags & GC_PAWN_HISTORY) ||
            (a->last_target.x == b->last_target.x && a->last_target.y == b->last_target.y));
}

int gc_state_equal(const GcState *a, const GcState *b)
{
    if (a->width != b->width || a->height != b->height || a->turn != b->turn || a->team != b->team ||
        a->power != b->power || a->pawn_count != b->pawn_count || memcmp(&a->rng, &b->rng, sizeof a->rng) != 0)
        return 0;
    for (int i = 0; i < a->width * a->height; i++) {
        const GcTile *s = &a->tiles[i], *t = &b->tiles[i];
        if (s->terrain != t->terrain || s->health != t->health || s->flags != t->flags)
            return 0;
    }
    for (int i = 0; i < a->pawn_count; i++)
        if (!pawn_equal(&a->pawns[i], &b->pawns[i]))
            return 0;
    if (a->spawn_count != b->spawn_count || a->structures != b->structures || a->snow != b->snow ||
        a->lava != b->lava || a->spent != b->spent || a->tele_count != b->tele_count ||
        memcmp(a->tele, b->tele, (size_t)a->tele_count * sizeof a->tele[0]) != 0)
        return 0;
    for (int i = 0; i < a->spawn_count; i++)
        if (a->spawns[i].pos.x != b->spawns[i].pos.x || a->spawns[i].pos.y != b->spawns[i].pos.y ||
            a->spawns[i].id != b->spawns[i].id || strcmp(a->spawns[i].type, b->spawns[i].type) != 0)
            return 0;
    return 1;
}

#define DIFF(what, e, a)                                                                      \
    do {                                                                                      \
        if ((e) != (a)) {                                                                     \
            snprintf(buf, cap, "%s: expected %ld, actual %ld", what, (long)(e), (long)(a));   \
            return 1;                                                                         \
        }                                                                                     \
    } while (0)

int gc_overflow_add(int have, int points)
{
    for (; points > 0 && have < GC_OVERFLOW_MAX; points--)
        have += have < 10 ? 2 : 1;
    return have > GC_OVERFLOW_MAX ? GC_OVERFLOW_MAX : have;
}

int gc_state_diff(const GcState *e, const GcState *a, char *buf, size_t cap)
{
    char what[64];
    if (cap > 0)
        buf[0] = '\0';
    DIFF("board width", e->width, a->width);
    DIFF("board height", e->height, a->height);
    DIFF("turn", e->turn, a->turn);
    DIFF("team", e->team, a->team);
    DIFF("power", e->power, a->power);
    for (int y = 0; y < e->height; y++)
        for (int x = 0; x < e->width; x++) {
            const GcTile *s = &e->tiles[y * e->width + x], *t = &a->tiles[y * e->width + x];
            snprintf(what, sizeof what, "tile (%d,%d) terrain", x, y);
            DIFF(what, s->terrain, t->terrain);
            snprintf(what, sizeof what, "tile (%d,%d) health", x, y);
            DIFF(what, s->health, t->health);
            snprintf(what, sizeof what, "tile (%d,%d) flags", x, y);
            DIFF(what, s->flags & ~(uint32_t)GC_TILE_SHIELD, t->flags & ~(uint32_t)GC_TILE_SHIELD);
        }
    /* Both lists are sorted by id: walk them together. */
    int i = 0, j = 0;
    while (i < e->pawn_count || j < a->pawn_count) {
        const GcPawn *p = i < e->pawn_count ? &e->pawns[i] : NULL;
        const GcPawn *q = j < a->pawn_count ? &a->pawns[j] : NULL;
        if (!q || (p && p->id < q->id)) {
            snprintf(buf, cap, "pawn %ld %s: expected at (%d,%d), actual missing", (long)p->id, p->type, p->pos.x,
                     p->pos.y);
            return 1;
        }
        if (!p || q->id < p->id) {
            snprintf(buf, cap, "pawn %ld %s: expected missing, actual at (%d,%d)", (long)q->id, q->type, q->pos.x,
                     q->pos.y);
            return 1;
        }
        if (strcmp(p->type, q->type) != 0) {
            snprintf(buf, cap, "pawn %ld type: expected %s, actual %s", (long)p->id, p->type, q->type);
            return 1;
        }
        snprintf(what, sizeof what, "pawn %ld x", (long)p->id);
        DIFF(what, p->pos.x, q->pos.x);
        snprintf(what, sizeof what, "pawn %ld y", (long)p->id);
        DIFF(what, p->pos.y, q->pos.y);
        snprintf(what, sizeof what, "pawn %ld health", (long)p->id);
        DIFF(what, p->health, q->health);
        snprintf(what, sizeof what, "pawn %ld team", (long)p->id);
        DIFF(what, p->team, q->team);
        snprintf(what, sizeof what, "pawn %ld flags", (long)p->id);
        DIFF(what, p->flags, q->flags);
        i++;
        j++;
    }
    return 0;
}

#undef DIFF

/* ---- RNG: xoshiro128** (Blackman and Vigna, public domain), seeded with splitmix32. */

static uint32_t rotl(uint32_t x, int k)
{
    return (x << k) | (x >> (32 - k));
}

void gc_rng_seed(GcRng *rng, uint32_t seed)
{
    uint32_t z = seed;
    for (int i = 0; i < 4; i++) {
        z += 0x9E3779B9u;
        uint32_t v = z;
        v = (v ^ (v >> 16)) * 0x85EBCA6Bu;
        v = (v ^ (v >> 13)) * 0xC2B2AE35u;
        rng->s[i] = v ^ (v >> 16);
    }
    if ((rng->s[0] | rng->s[1] | rng->s[2] | rng->s[3]) == 0)
        rng->s[0] = 1;
}

uint32_t gc_rng_next(GcRng *rng)
{
    uint32_t *s = rng->s;
    uint32_t result = rotl(s[1] * 5, 7) * 9;
    uint32_t t = s[1] << 9;
    s[2] ^= s[0];
    s[3] ^= s[1];
    s[1] ^= s[2];
    s[0] ^= s[3];
    s[2] ^= t;
    s[3] = rotl(s[3], 11);
    return result;
}

uint32_t gc_rng_below(GcRng *rng, uint32_t n)
{
    uint32_t limit = (uint32_t)(0x100000000ull - (0x100000000ull % n)); /* 0 means 2^32 */
    for (;;) {
        uint32_t v = gc_rng_next(rng);
        if (limit == 0 || v < limit)
            return v % n;
    }
}
