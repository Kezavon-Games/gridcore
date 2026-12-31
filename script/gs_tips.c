#include "gs_tips.h"

#include <string.h>

#include "gc_effect.h"

static const char *const KEY[GS_TIP_COUNT] = {
    "Combat",    "Rewards",      "Final",       "PowerGrid",     "IslandNewGame", "Money",      "Weapon",        "Pilot",
    "Cores",     "Cores2",       "Cores3",      "Overpower",     "FullOverpower", "PoweredPilot",
    "Environment", "Shield",     "Armor",       "Jelly",         "Acid",          "Frozen",     "Frozen_Mech",   "Fire",
    "Boosted",   "Infected",     "Water",       "WaterUndo",     "Cracked",       "ExplosiveRock", "Webbed",     "TwoClick",
    "Spawning",  "Pod",          "PodDestroyed", "DamagedMech",  "DeadPilot",     "BuildingDamage", "GridDefense", "Forest",
    "Drowning",  "Shattered",    "PushDamage",  "PushDeath",
    "InfoButton", "ShieldMission", "HackMission", "RepairPlatforms", "Terraform", "VolatileVek",
};

const char *gs_tip_key(int tip)
{
    return tip >= 0 && tip < GS_TIP_COUNT ? KEY[tip] : "";
}

int gs_tip_of(const char *name)
{
    if (strncmp(name, "Tutorial_", 9) == 0)
        name += 9;
    for (int i = 0; i < GS_TIP_COUNT; i++)
        if (strcmp(KEY[i], name) == 0)
            return i;
    return -1;
}

int gs_tip_seen(const int seen[2], int tip)
{
    return tip < 0 || tip >= GS_TIP_COUNT || (seen[tip / GS_TIP_WORD] >> (tip % GS_TIP_WORD) & 1);
}

static void mark1(int seen[2], int tip)
{
    seen[tip / GS_TIP_WORD] |= 1 << (tip % GS_TIP_WORD);
}

void gs_tip_mark(int seen[2], int tip)
{
    static const int pair[][2] = { { GS_TIP_WATER, GS_TIP_WATERUNDO }, { GS_TIP_PUSHDAMAGE, GS_TIP_PUSHDEATH } };
    if (tip < 0 || tip >= GS_TIP_COUNT)
        return;
    mark1(seen, tip);
    for (int i = 0; i < 2; i++)
        if (tip == pair[i][0] || tip == pair[i][1])
            mark1(seen, pair[i][0]), mark1(seen, pair[i][1]);
}

typedef struct {
    const int *seen;
    GsTipEv *out;
    int cap, n;
} List;

static void add(List *l, int tip, int x, int y)
{
    if (l->n >= l->cap || gs_tip_seen(l->seen, tip))
        return;
    for (int i = 0; i < l->n; i++)
        if (l->out[i].tip == tip)
            return;
    l->out[l->n].tip = tip;
    l->out[l->n++].at = (GcPoint){ (int8_t)x, (int8_t)y };
}

enum { T_WATER = 3, T_FOREST = 6, T_HOLE = 9 };

static int lives(const GcPawn *p)
{
    return p->health > 0 && !(p->flags & (GC_PAWN_DEAD | GC_PAWN_CORPSE));
}

static int armored(const GcState *st, const GcPawn *p)
{
    if (p->flags & GC_PAWN_ARMOR)
        return 1;
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *e = &st->pawns[i];
        if (e != p && lives(e) && (e->flags & GC_PAWN_LEADER_ARMOR) && gc_psion_serves(st, e, p))
            return 1;
    }
    return 0;
}

int gs_tips_board(const GcState *st, GcPoint env, const int seen[2], GsTipEv *out, int cap)
{
    List l = { seen, out, cap, 0 };
    if (env.x >= 0)
        add(&l, GS_TIP_ENVIRONMENT, env.x, env.y);
    for (int x = 0; x < st->width; x++)
        for (int y = 0; y < st->height; y++) {
            const GcTile *t = gc_tile_c(st, (GcPoint){ (int8_t)x, (int8_t)y });
            if (t->flags & GC_TILE_SHIELD)
                add(&l, GS_TIP_SHIELD, x, y);
            if (t->flags & GC_TILE_CRACKED)
                add(&l, GS_TIP_CRACKED, x, y);
        }
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *p = &st->pawns[i];
        int x = p->pos.x, y = p->pos.y, mech = (p->flags & GC_PAWN_MECH) && p->team == GC_TEAM_PLAYER;
        if (!lives(p) || !gc_in_board(st, p->pos))
            continue;
        if (strcmp(p->type, "BombRock") == 0) {
            add(&l, GS_TIP_ROCK, x, y);
            continue;
        }
        if (p->flags & GC_PAWN_SHIELD)
            add(&l, GS_TIP_SHIELD, x, y);
        if (armored(st, p) && p->team == GC_TEAM_ENEMY)
            add(&l, GS_TIP_ARMOR, x, y);
        if (p->team == GC_TEAM_ENEMY && strncmp(p->type, "Jelly_", 6) == 0)
            add(&l, GS_TIP_JELLY, x, y);
        if (p->flags & GC_PAWN_ACID)
            add(&l, GS_TIP_ACID, x, y);
        if (p->flags & GC_PAWN_FROZEN)
            add(&l, mech ? GS_TIP_FROZEN_MECH : GS_TIP_FROZEN, x, y);
        if (p->boosted)
            add(&l, GS_TIP_BOOSTED, x, y);
        if (!mech)
            continue;
        if (p->flags & GC_PAWN_FIRE)
            add(&l, GS_TIP_FIRE, x, y);
        if (p->mites)
            add(&l, GS_TIP_INFECTED, x, y);
        if (!(p->flags & GC_PAWN_FLYING) && gc_tile_c(st, p->pos)->terrain == T_WATER && !gc_is_lava(st, p->pos))
            add(&l, GS_TIP_WATER, x, y);
    }
    return l.n;
}

int gs_tips_change(const GsVoiceSnap *a, const GcState *st, const int seen[2], GsTipEv *out, int cap)
{
    List l = { seen, out, cap, 0 };
    if (st->turn < a->turn || a->w != st->width || a->h != st->height || st->power > a->power + 3)
        return 0;
    /* the units: dead or hurt */
    for (int i = 0; i < a->n; i++) {
        if (a->p[i].health <= 0 || (a->p[i].flags & (GC_PAWN_DEAD | GC_PAWN_CORPSE)))
            continue;
        const GcPawn *b = NULL;
        for (int j = 0; j < st->pawn_count; j++)
            if (st->pawns[j].id == a->p[i].id)
                b = &st->pawns[j];
        int alive = b && lives(b), x = a->p[i].x, y = a->p[i].y;
        if (b && gc_in_board(st, b->pos))
            x = b->pos.x, y = b->pos.y;
        if (!gc_in_board(st, (GcPoint){ (int8_t)x, (int8_t)y }))
            continue;
        if ((a->p[i].flags & GC_PAWN_MECH) && a->p[i].team == GC_TEAM_PLAYER) {
            if (!alive)
                add(&l, GS_TIP_DEADPILOT, x, y);
            else if (b->health < a->p[i].health)
                add(&l, GS_TIP_DAMAGEDMECH, x, y);
        } else if (!alive && !(a->p[i].flags & GC_PAWN_FLYING)) {
            GcPoint p = { (int8_t)x, (int8_t)y };
            if (gc_tile_c(st, p)->terrain == T_WATER && !gc_is_lava(st, p))
                add(&l, GS_TIP_DROWNING, x, y);
        }
    }
    for (int x = 0; x < st->width; x++)
        for (int y = 0; y < st->height; y++) {
            GcPoint p = { (int8_t)x, (int8_t)y };
            const GcTile *t = gc_tile_c(st, p);
            int k = y * st->width + x;
            unsigned was = a->t[k].flags, now = t->flags;
            if ((was & GC_TILE_BUILDING) && t->health < a->t[k].health)
                add(&l, GS_TIP_BUILDING, x, y);
            if (!(was & GC_TILE_SPAWNING) && (now & GC_TILE_SPAWNING))
                add(&l, GS_TIP_SPAWNING, x, y);
            if (!(was & GC_TILE_POD) && (now & GC_TILE_POD))
                add(&l, GS_TIP_POD, x, y);
            if ((was & GC_TILE_POD) && !(now & GC_TILE_POD)) {
                const GcPawn *on = gc_pawn_at((GcState *)st, p);
                if (!on || on->team != GC_TEAM_PLAYER) /* else: collected */
                    add(&l, GS_TIP_PODDESTROYED, x, y);
            }
            if (a->t[k].terrain == T_FOREST && !(was & GC_TILE_FIRE) && (now & GC_TILE_FIRE))
                add(&l, GS_TIP_FOREST, x, y);
            if ((was & GC_TILE_CRACKED) && a->t[k].terrain != T_HOLE && t->terrain == T_HOLE)
                add(&l, GS_TIP_SHATTERED, x, y);
        }
    return l.n;
}
