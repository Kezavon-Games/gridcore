/* gridcore presentation: sounds of units and the board. See pr_sound.h. */
#include "pr_sound.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    PrSound *out;
    int n, max;
} List;

static void add(List *l, const char *type, const char *name)
{
    if (!name[0])
        return;
    for (int i = 0; i < l->n; i++)
        if (strcmp(l->out[i].type, type) == 0 && strcmp(l->out[i].name, name) == 0)
            return;
    if (l->n >= l->max)
        return; /* more than the player's voices: not heard */
    snprintf(l->out[l->n].type, sizeof l->out[l->n].type, "%s", type);
    snprintf(l->out[l->n].name, sizeof l->out[l->n].name, "%s", name);
    l->n++;
}

static const GcPawn *find(const GcState *st, int32_t id)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].id == id)
            return &st->pawns[i];
    return NULL;
}

/* on the board and drawn: a frame hides a unit whose strip plays (health 0,
   dead, or off the board), which is no change of the unit */
static int shown(const GcState *st, const GcPawn *p)
{
    return p->health > 0 && !(p->flags & GC_PAWN_DEAD) && gc_in_board(st, p->pos);
}

static void effects(List *l, const PrAnimFrame *f)
{
    for (int i = 0; i < f->nfx; i++) /* the rows' own sounds first */
        if (f->fx[i].kind == PR_ANIM_FX_SOUND)
            add(l, "", f->fx[i].name);
    for (int i = 0; i < f->nfx; i++) {
        const PrAnimFx *e = &f->fx[i];
        if (e->kind == PR_ANIM_FX_FALL && e->alpha != PR_FALL_UP)
            add(l, "", "/enemy/shared/fall");
        if (e->kind != PR_ANIM_FX_ANIM && e->kind != PR_ANIM_FX_HOLD)
            continue;
        if (strncmp(e->name, "pawn_death:", 11) == 0)
            add(l, e->name + 11, "death");
        else if (strncmp(e->name, "pawn_emerge:", 12) == 0)
            add(l, "", "/enemy/shared/crawl_out"); /* animations.lua: BaseEmerge's Sound */
        else if (strcmp(e->name, "Splash") == 0)
            add(l, "", "/props/water_splash");
        else if (strcmp(e->name, "Splash_acid") == 0)
            add(l, "", "/props/acid_splash");
        else if (strcmp(e->name, "Splash_lava") == 0)
            add(l, "", "/props/lava_splash");
    }
}

static void units(List *l, const GcState *a, const GcState *b)
{
    for (int i = 0; i < b->pawn_count; i++) {
        const GcPawn *q = &b->pawns[i], *p = find(a, q->id);
        if (!p || !shown(a, p) || !shown(b, q))
            continue;
        if (q->health < p->health)
            add(l, q->type, "hurt");
        if ((q->flags & GC_PAWN_SHIELD) && !(p->flags & GC_PAWN_SHIELD))
            add(l, "", "/props/shield_activated");
        if (!(q->flags & GC_PAWN_SHIELD) && (p->flags & GC_PAWN_SHIELD))
            add(l, "", "/props/shield_destroyed");
        if ((q->flags & GC_PAWN_FROZEN) && !(p->flags & GC_PAWN_FROZEN))
            add(l, "", "/props/freezing");
    }
}

/* TERRAIN_* values (the engine's constants; core/gc_effect.c) */
enum { T_BUILDING = 1, T_WATER = 3, T_MOUNTAIN = 4, T_ICE = 5, T_FOREST = 6, T_CHASM = 9 };

static void tiles(List *l, const GcState *a, const GcState *b)
{
    if (a->width != b->width || a->height != b->height)
        return;
    for (int i = 0; i < b->width * b->height; i++) {
        const GcTile *p = &a->tiles[i], *q = &b->tiles[i];
        uint16_t on = (uint16_t)(q->flags & ~p->flags), off = (uint16_t)(p->flags & ~q->flags);
        if (p->terrain == T_BUILDING && q->health < p->health)
            add(l, "", q->health <= 0 || q->terrain != T_BUILDING ? "/props/building_destroyed" : "/props/building_destroyed_partial");
        if (p->terrain == T_MOUNTAIN && (q->terrain != T_MOUNTAIN || q->health < p->health))
            add(l, "", q->terrain != T_MOUNTAIN || q->health <= 0 ? "/props/mountain_break" : "/props/mountain_crack");
        if (p->terrain == T_ICE && (q->terrain == T_WATER || (q->terrain == T_ICE && q->health < p->health)))
            add(l, "", "/props/ice_break");
        if (q->terrain == T_CHASM && p->terrain != T_CHASM)
            add(l, "", "/props/ground_break_tile");
        if ((off & GC_TILE_ITEM) && a->item_kind != GC_ITEM_UNKNOWN) /* items.lua: the sSound of each item */
            add(l, "", a->item_kind == GC_ITEM_DEATH ? "/props/exploding_mine" : a->item_kind == GC_ITEM_FREEZE ? "/props/freezing_mine" : "/ui/map/repair_mines");
        if (on & GC_TILE_CRACKED)
            add(l, "", "/props/tile_cracking");
        if (on & GC_TILE_SMOKE)
            add(l, "", "/props/smoke_cloud");
        if ((on & GC_TILE_FIRE) && p->terrain == T_FOREST)
            add(l, "", "/props/forest_fire");
        if (on & GC_TILE_SHIELD)
            add(l, "", "/props/shield_activated");
        if (off & GC_TILE_SHIELD)
            add(l, "", "/props/shield_destroyed");
    }
}

int pr_sound_frame(const GcState *prev, const PrAnimFrame *f, PrSound *out, int max)
{
    List l = { out, 0, max };
    effects(&l, f);
    if (f->walk[0])
        add(&l, f->walk, "move"); /* one sound a move (the sounds last about 1 s, a tile 0.165 s) */
    if (prev) {
        units(&l, prev, &f->st);
        tiles(&l, prev, &f->st);
    }
    return l.n;
}
