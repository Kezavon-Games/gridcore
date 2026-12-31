/* gridcore core: damage and push. Every rule names its evidence. */
#include "gc_effect.h"

#include <string.h>

enum { T_ROAD = 0, T_BUILDING = 1, T_RUBBLE = 2, T_WATER = 3, T_MOUNTAIN = 4, T_ICE = 5, T_FOREST = 6, T_SAND = 7, T_HOLE = 9 };
enum { DIR_NONE = 4, DIR_FLIP = 6, TERRAIN_NO_CHANGE = 10, DAMAGE_ZERO = 500, DAMAGE_DEATH = 1000, EFFECT_CREATE = 1, EFFECT_REMOVE = 2 }; /* engine constants (recorder) */

static const int8_t DX[4] = { 0, 1, 0, -1 }, DY[4] = { -1, 0, 1, 0 };

static GcPawn *live_pawn_at(GcState *st, int x, int y, int *unverified)
{
    GcPoint t = { (int8_t)x, (int8_t)y };
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (p->health <= 0 || !gc_pawn_covers(p, t))
            continue;
        if (p->extra_count > 0)
            *unverified = 1; /* hits on and pushes of multi-tile pawns: not seen yet */
        return p;
    }
    return NULL;
}

/* A pawn at 0 health that stays on the board (D8) covers the tile. D15b: one
   that the hit itself killed and that will go does not block a later push
   (Brute_PierceShot, logs 1383 and 0829: 2 of 2); one that died by its bump
   does (log 0771: 1 of 1). D15c: a killed one that still lies on the tile blocks
   for less than 0.2 s after the hit (lab 2026-12-25: 0 to 0.18 s yes, 0.2 s and
   more no; Ranged_Crack's rockets, 0.15 s apart: 25 of 25 unit types). */
static int corpse_at(const GcState *st, int x, int y)
{
    GcPoint t = { (int8_t)x, (int8_t)y };
    if (gc_in_board(st, t) && gc_tile_c(st, t)->terrain == T_HOLE)
        return 0; /* M12b: not in a chasm: the pushed unit falls (lab 2026-12-23 `wreckhole`) */
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].health <= 0 && (!st->pawns[i].hit_dead || st->fx_at - st->pawns[i].hit_at < 20) && gc_pawn_covers(&st->pawns[i], t) &&
            /* M12c: nor one that drowned (labdiff 2026-12-25); a wreck does */
            (gc_tile_c(st, t)->terrain != T_WATER || (st->pawns[i].flags & (GC_PAWN_MECH | GC_PAWN_CORPSE | GC_PAWN_DEAD))))
            return 1;
    return 0;
}

/* a destroyed mech on the tile */
static GcPawn *wreck_at(GcState *st, int x, int y)
{
    GcPoint t = { (int8_t)x, (int8_t)y };
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].health <= 0 && (st->pawns[i].flags & GC_PAWN_MECH) && gc_pawn_covers(&st->pawns[i], t))
            return &st->pawns[i];
    return NULL;
}

static void catch_fire(GcState *st, GcPawn *p, int *unverified);
static int bump_damage(const GcState *st, const GcPawn *p, int *unverified);
static void hurt_tile(GcState *st, GcTile *t, int n, int *unverified);

/* W8: smoke or ice on a unit ends the webs it holds; the held unit is free
   (lab probes web_smoke and web_ice, 2026-12-22; tester's note 2026-12-11). */
static void end_webs_of(GcState *st, const GcPawn *by)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].web_by1 == by->id + 1)
            st->pawns[i].web_by1 = 0;
}

int gc_secret_open(const GcState *st, GcPoint p)
{
    if (!gc_in_board(st, p))
        return 0;
    const GcTile *t = &st->tiles[p.y * st->width + p.x];
    return (t->flags & GC_TILE_SECRET) && t->terrain != 4 && t->terrain != 5;
}

/* SO: a mech on the open object uses it (VM 2026-12-24: a move, and a mech put
   there); a Vek there changes nothing, nor does damage on the tile */
void gc_secret_step(GcState *st, const GcPawn *p)
{
    if (!(p->flags & GC_PAWN_MECH) || p->health <= 0 || !gc_secret_open(st, p->pos))
        return;
    st->tiles[p->pos.y * st->width + p->pos.x].flags &= (uint16_t)~GC_TILE_SECRET;
    st->secret = GC_SECRET_USED;
}

/* PV4: Nanofilter Mending: smoke on a mech's tile is a repair: +1 health to
   its cap, its fire and acid go, the smoke is used up, also at full health
   (lab 2026-12-22: 5 of 5, by a smoke row and by a push into smoke; a walk
   into smoke: gc_move_end) */
void gc_heal_smoke(GcState *st, GcPawn *p)
{
    if (!(st->squad & GC_SQ_HEAL_SMOKE) || !(p->flags & GC_PAWN_MECH) || p->health <= 0 || !gc_in_board(st, p->pos))
        return;
    GcTile *t = &st->tiles[p->pos.y * st->width + p->pos.x];
    if (!(t->flags & GC_TILE_SMOKE))
        return;
    t->flags &= (uint16_t)~GC_TILE_SMOKE;
    int m = st->mend_n++ % 4;
    st->mend[m].id = p->id;
    st->mend[m].lost = p->flags & (GC_PAWN_FIRE | GC_PAWN_ACID);
    st->mend[m].gain = 0;
    p->flags &= ~(uint32_t)(GC_PAWN_FIRE | GC_PAWN_ACID);
    if (p->max_health > 0 && p->health < gc_health_cap(st, p)) {
        p->health = (int16_t)(p->health + 1);
        st->mend[m].gain = 1;
    }
}

/* N1: the Vek Mites leave a unit that burns, has acid or is frozen (the
   game's text, Status_infected_Text); damage: hurt_pawn, a repair: H1. */
void gc_shed_mites(GcState *st)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].mites && ((st->pawns[i].flags & (GC_PAWN_FIRE | GC_PAWN_ACID | GC_PAWN_FROZEN)) || st->pawns[i].health <= 0))
            st->pawns[i].mites = 0;
}

/* the item of tile T is used up or destroyed; a repair platform leaves its dark plate (GcState.spent) */
static void item_gone(GcState *st, GcTile *t)
{
    t->flags &= (uint16_t)~GC_TILE_ITEM;
    int i = (int)(t - st->tiles);
    if (st->item_kind == GC_ITEM_REPAIR)
        st->spent |= (uint64_t)1 << (i / st->width * GC_BOARD_MAX + i % st->width);
}

/* I4: a repair platform (Item_Repair_Mine: a row of -10; the game's text:
   "Any unit that steps on this space will trigger the device, fully healing
   it"). The platform is used up; the unit's mites leave (a repair).
   Its fire and acid go too (lab probe platform 2026-12-23: 3 of 3), and its ice
   as with each healing row (H3; not seen with a platform). */
void gc_use_platform(GcState *st, GcPawn *p, GcTile *t)
{
    item_gone(st, t);
    int cap = p->flags & GC_PAWN_MECH ? gc_health_cap(st, p) : p->max_health;
    if (cap > p->health)
        p->health = (int16_t)(p->health + 10 < cap ? p->health + 10 : cap);
    p->mites = 0;
    if (p->flags & GC_PAWN_FROZEN)
        t->flags &= (uint16_t)~GC_TILE_FROZEN;
    p->flags &= ~(uint32_t)(GC_PAWN_FIRE | GC_PAWN_ACID | GC_PAWN_FROZEN);
}

static void burn_forest(GcState *st, GcPawn *p);
/* F8: a burning unit that comes onto a forest sets it on fire: road with fire
   (corpus 2026-12-22: 29 of 29, walks and pushes, mechs and Vek, flyers too).
   F9: on a smoky tile the unit's fire goes out, and a smoky forest stays (corpus
   5 of 5, run 32 5 of 5). In the game both come one frame after the landing. */
void gc_burn_forest(GcState *st, GcPawn *p)
{
    if (p->health > 0)
        burn_forest(st, p);
}

/* F8b: a dead one that its last hit pushes into a forest lights it too (lab
   2026-12-23 `wreckhole`; logs 1398, 1403: 2 of 2); one without fire does not */
static void burn_forest(GcState *st, GcPawn *p)
{
    if (!(p->flags & GC_PAWN_FIRE) || !gc_in_board(st, p->pos))
        return;
    GcTile *t = &st->tiles[p->pos.y * st->width + p->pos.x];
    if (t->flags & GC_TILE_SMOKE)
        p->flags &= ~(uint32_t)GC_PAWN_FIRE;
    if (t->terrain != T_FOREST || (t->flags & (GC_TILE_BUILDING | GC_TILE_SMOKE)))
        return;
    t->terrain = T_ROAD;
    t->flags = (uint16_t)((t->flags & ~(GC_TILE_FROZEN | GC_TILE_ACID)) | GC_TILE_FIRE);
}

static void hurt_pawn(GcState *st, GcPawn *p, int n, int *unverified)
{
    if (n <= 0)
        return;
    /* PV6: Networked Shielding: a mech takes no damage in the player's turn,
       hits, bumps and DAMAGE_DEATH (lab 2026-12-22); fire and acid still
       stick, and the damage comes again from End Turn on. A shield or ice on
       the mech stays (not measured). */
    if ((st->squad & GC_SQ_TURN_SHIELD) && (p->flags & GC_PAWN_MECH) && st->team == GC_TEAM_PLAYER && !st->turn_ended)
        return;
    /* S8: DAMAGE_DEATH goes through a shield and through ice (lab probe
       death_shield 2026-12-23: 3 shielded or frozen Scorpions, all gone).
       Armor can take 1 off it before */
    if (n >= DAMAGE_DEATH - 1 && (p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN))) {
        if ((p->flags & GC_PAWN_FROZEN) && gc_in_board(st, p->pos))
            st->tiles[p->pos.y * st->width + p->pos.x].flags &= (uint16_t)~GC_TILE_FROZEN;
        p->flags &= ~(uint32_t)(GC_PAWN_SHIELD | GC_PAWN_FROZEN);
    }
    if (p->flags & GC_PAWN_SHIELD) {
        /* S2: a shield takes the hit and is gone; no damage (run 19 case
         * enemy_shield_hit: 1 damage on a shielded Hornet1). Seen once. */
        if (p->flags & (GC_PAWN_FROZEN | GC_PAWN_ACID) || p->extra_count > 0 || n != 1)
            *unverified = 1;
        p->flags &= ~(uint32_t)GC_PAWN_SHIELD;
        /* S4 (run 21, an ArtilleryDefault push bump): a FireflyBoss on a burning
         * tile, whose shield had blocked the fire (S4), burned when a bump broke
         * the shield. Seen once. */
        if (gc_in_board(st, p->pos) && (st->tiles[p->pos.y * st->width + p->pos.x].flags & GC_TILE_FIRE))
            catch_fire(st, p, unverified);
        /* run 32 (2 cases): a shielded Firefly1 on an acid tile took the acid
         * when a hit broke its shield; the tile lost it */
        if (gc_in_board(st, p->pos) && (st->tiles[p->pos.y * st->width + p->pos.x].flags & GC_TILE_ACID) &&
            st->tiles[p->pos.y * st->width + p->pos.x].terrain == T_ROAD && !p->no_acid) {
            st->tiles[p->pos.y * st->width + p->pos.x].flags &= (uint16_t)~GC_TILE_ACID;
            p->flags |= GC_PAWN_ACID;
        }
        return;
    }
    if (p->flags & GC_PAWN_FROZEN) {
        /* S1: a hit on a frozen pawn does no damage; it thaws the pawn, and the
         * tile under it loses its frozen flag (run 14). */
        if (p->extra_count > 0 || p->health <= 0)
            *unverified = 1;
        p->flags &= ~(uint32_t)GC_PAWN_FROZEN;
        if (gc_in_board(st, p->pos))
            st->tiles[p->pos.y * st->width + p->pos.x].flags &= (uint16_t)~GC_TILE_FROZEN;
        return;
    }
    p->health = (int16_t)(p->health - n); /* D1 */
    p->mites = 0; /* N1 */
}

/* F2: a pawn catches fire. A frozen pawn thaws instead of staying frozen
 * (run 17 case enemy_frozen_fire: frozen Scorpion1 -> on fire, not frozen; its
 * tile went from frozen to fire). Shields and multi-tile pawns: not seen. */
static void catch_fire(GcState *st, GcPawn *p, int *unverified)
{
    if (p->extra_count > 0)
        *unverified = 1;
    if (p->flags & GC_PAWN_SHIELD) {
        /* S4: a shield blocks fire; the shield stays (run 20 shield_fire:
         * shielded Firefly1, its tile burned). Seen once, from a fire row. */
        if (p->flags & GC_PAWN_FROZEN)
            *unverified = 1;
        return;
    }
    if (p->flags & GC_PAWN_FROZEN) {
        p->flags &= ~(uint32_t)GC_PAWN_FROZEN;
        if (gc_in_board(st, p->pos))
            st->tiles[p->pos.y * st->width + p->pos.x].flags &= (uint16_t)~GC_TILE_FROZEN;
    }
    /* T8b: a fire-immune mech (Passive_FlameImmune) does not catch fire from
       a fire row either (corpus 2026-12-19: Flamethrower and Ignite on such
       mechs, 30 misses, none burned in the game) */
    if (p->flags & GC_PAWN_FIRE_IMMUNE)
        return;
    p->flags |= GC_PAWN_FIRE;
}

/* no Vek comes out of a tile that became water or a chasm */
static void drop_spawns(GcState *st, int x, int y)
{
    int kept = 0;
    for (int i = 0; i < st->spawn_count; i++)
        if (st->spawns[i].pos.x != x || st->spawns[i].pos.y != y)
            st->spawns[kept++] = st->spawns[i];
    st->spawn_count = (int8_t)kept;
}

/* D5, D6: damage to a tile (also when a pawn stands on it). */
/* G1: the grid defense saves a building: it keeps its health, the grid its
   power. D6c: a frozen one thaws, as any hit does (D6b); the converter marks
   such a hit as resisted (corpus 2026-12-22) */
static void resisted(GcState *st, GcTile *t)
{
    int i = (int)(t - st->tiles);
    t->flags &= (uint16_t)~GC_TILE_FROZEN;
    if (st->nresist < (int)(sizeof st->resist / sizeof st->resist[0]))
        st->resist[st->nresist++] = (GcPoint){ (int8_t)(i % st->width), (int8_t)(i / st->width) };
}

/* PV1b: a shield takes the hit before the grid defense */
static int grid_roll(GcState *st, const GcTile *t)
{
    return st->grid_defense > 0 && (t->flags & (GC_TILE_BUILDING | GC_TILE_SHIELD)) == GC_TILE_BUILDING && t->health > 0 &&
           (int)gc_rng_below(&st->rng, 100) < st->grid_defense;
}

/* G1b: a bump and a dead unit's explosion roll the grid defense as a hit does
   (lab 2026-12-25, grid defense 19 %: 11 of 54 bumps, 10 of 54 explosions, 7 of
   42 hits) */
static void bump_tile(GcState *st, GcTile *t, int *unverified)
{
    if (grid_roll(st, t))
        resisted(st, t);
    else
        hurt_tile(st, t, 1, unverified);
}

static void hurt_tile(GcState *st, GcTile *t, int n, int *unverified)
{
    if (n <= 0)
        return;
    /* S5: a hit or a bump on a shielded building or mountain takes the shield
       and does no damage; DAMAGE_DEATH goes through (lab probes shield_hits,
       shield_bump, shield_building, 2026-12-22) */
    if (t->flags & GC_TILE_SHIELD) {
        t->flags &= (uint16_t)~GC_TILE_SHIELD;
        if (n < DAMAGE_DEATH)
            return;
    }
    if (t->flags & GC_TILE_BUILDING) {
        if (t->health <= 0) {
            *unverified = 1; /* a destroyed building that kept its flag (seen once): no evidence for a new hit */
            return;
        }
        /* D6b: a hit on a frozen building thaws it and does no damage (log
           0601 run 006, Mission_FreezeBldg: an artillery hit on a frozen
           building, flags 72 -> 64, health 2 kept, no power lost) */
        if (t->flags & GC_TILE_FROZEN) {
            t->flags &= (uint16_t)~GC_TILE_FROZEN;
            return;
        }
        /* D6: the building loses health up to what it has; grid power drops by
         * the same amount. At 0 it becomes terrain 2 and is no longer a building. */
        int lost = n < t->health ? n : t->health;
        t->health = (int8_t)(t->health - lost);
        st->power = (int16_t)(st->power > lost ? st->power - lost : 0);
        int idx = (int)(t - st->tiles), sx = idx % st->width, sy = idx / st->width;
        int structure = (st->structures >> (sy * GC_BOARD_MAX + sx)) & 1u;
        if (t->health == 0 && !structure) { /* a destroyed structure keeps terrain 1 and its flag (M1) */
            t->terrain = T_RUBBLE;
            t->flags &= (uint16_t)~GC_TILE_BUILDING;
        }
        /* PV1: Auto-Shields: a building that took damage and stands gets a
           shield; the hit that uses it up gives no new one (lab 2026-12-22) */
        if (lost > 0 && t->health > 0 && (st->squad & GC_SQ_AUTO_SHIELD))
            t->flags |= GC_TILE_SHIELD;
        return;
    }
    if (t->flags & GC_TILE_CRACKED) {
        /* D17: a hit on cracked ground makes a chasm (run 28 enemy_acid_hit:
         * cracked road under a Blobber1; Mission_Crack). Seen once, on road. */
        if (t->terrain != T_ROAD)
            *unverified = 1;
        t->terrain = T_HOLE; /* smoke stays (lab probe crack, 2026-12-22) */
        /* D18f: no pod and no spawn mark on a chasm, whatever made it: no Vek
           comes out (all recordings to log 1533: 96 of 96 marks gone, 6 of
           them by a hit on cracked ground) */
        t->flags &= (uint16_t)~(GC_TILE_CRACKED | GC_TILE_FIRE | GC_TILE_ACID | GC_TILE_FROZEN | GC_TILE_POD | GC_TILE_SPAWNING);
        int at = (int)(t - st->tiles);
        drop_spawns(st, at % st->width, at / st->width);
        return;
    }
    switch (t->terrain) {
    case T_MOUNTAIN:
        /* D5: a mountain loses 1 health per hit, whatever the damage; at 0 it becomes terrain 2.
           D5b (M1): DAMAGE_DEATH (1000) destroys it at once (log 0601
           Mission_Terraform: 2 mountains at health 2 became rubble).
           D5c: ice takes the hit or the bump, as on a building (D6b): it breaks
           and the mountain keeps its health (VM lab 2026-12-26: a hit of 2 and a
           bump, 1 of 1 each). DAMAGE_DEATH goes through: PROVISIONAL, as S5 */
        if (t->flags & GC_TILE_FROZEN) {
            t->flags &= (uint16_t)~GC_TILE_FROZEN;
            if (n < DAMAGE_DEATH)
                break;
        }
        t->health = (int8_t)(t->health > 1 && n < DAMAGE_DEATH ? t->health - 1 : 0);
        if (t->health == 0)
            t->terrain = T_RUBBLE;
        break;
    case T_FOREST:
        t->terrain = T_ROAD;
        /* damaged forest burns; the fire ends smoke there (run 29: a punched
         * smoky forest became road on fire only) */
        t->flags = (uint16_t)((t->flags & ~GC_TILE_SMOKE) | GC_TILE_FIRE);
        break;
    case T_SAND:
        t->terrain = T_ROAD;
        t->flags |= GC_TILE_SMOKE; /* damaged sand becomes smoke */
        break;
    case T_ICE:
        /* D13: ice has 2 health (recorder v10). A hit of any damage takes 1
         * (cracked ice); at 0 it becomes water (run 14: 2 tiles; run 15: 2 hits
         * 2 -> 1 with damage 1 and 2, one hit 1 -> water). Health 0 means the
         * log did not read it (before v10): the result is not known. */
        if (t->health <= 0) {
            *unverified = 1;
        } else if (t->health > 1) {
            t->health = 1;
        } else {
            t->health = 0;
            t->terrain = T_WATER;
        }
        break;
    case T_ROAD:
    case T_RUBBLE:
    case T_WATER:
        break; /* no change seen */
    default:
        *unverified = 1;
        break;
    }
}

/* D16: a push moves a destroyed mech (D12) one tile (run 26: an Artillery
 * side push moved a TankMech wreck onto an empty road tile).
 * D16b: a wreck pushed against a unit, a mountain or a building bumps it for 1
 * and stays (corpus 2026-12-23: 5 of 5 units, 2 of 2 mountains, 1 of 1
 * buildings). Against another wreck it stays (lab probe wreckpush 2026-12-25).
 * D16c: also into water and onto a chasm (wind, log 1528: 1 of 1 each) and onto
 * ice, which holds (the same probe). */
static void push_wreck(GcState *st, int x, int y, int dir, int *unverified)
{
    GcPoint at = { (int8_t)x, (int8_t)y };
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *w = &st->pawns[i];
        if (w->health > 0 || !(w->flags & GC_PAWN_MECH) || !gc_pawn_covers(w, at))
            continue;
        int nx = x + DX[dir], ny = y + DY[dir];
        if (nx < 0 || ny < 0 || nx >= st->width || ny >= st->height)
            return;
        GcTile *t = &st->tiles[ny * st->width + nx];
        int v = 0;
        GcPawn *o = live_pawn_at(st, nx, ny, &v);
        if (o) {
            hurt_pawn(st, o, bump_damage(st, o, unverified), unverified);
            return;
        }
        if (t->health > 0 && (t->terrain == T_MOUNTAIN || (t->flags & GC_TILE_BUILDING)) && !corpse_at(st, nx, ny)) {
            bump_tile(st, t, unverified);
            return;
        }
        if (w->extra_count > 0 || corpse_at(st, nx, ny) || t->terrain == T_MOUNTAIN || (t->flags & GC_TILE_BUILDING)) {
            *unverified = 1;
            return;
        }
        if (w->flags & GC_PAWN_FROZEN) { /* Z4: its ice goes with it (log 0783: 1 of 1) */
            gc_tile(st, w->pos)->flags &= (uint16_t)~GC_TILE_FROZEN;
            t->flags |= GC_TILE_FROZEN;
        }
        w->pos.x = (int8_t)nx;
        w->pos.y = (int8_t)ny;
        return;
    }
}

/* D20: a crack row (iCrack; lab probe crack, 2026-12-22, one tile each): after
 * the row's damage, road, forest, sand and rubble become cracked road; fire and
 * acid on them go, smoke stays, the unit on it is not touched. Ice and a
 * mountain lose 1 health instead. Water and a chasm: no change.
 * A cracked tile stays cracked. D20b: a pod and a mine on it are gone, on ice
 * the mine too (logs 1486 to 1697: 1 of 1, 3 of 3, 1 of 1). A standing building: no change, its health
 * too; one that the row's own damage destroyed leaves cracked road (lab
 * 2026-12-22, 3 hits). A destroyed mission structure: not measured. */
static void crack_tile(GcState *st, GcTile *t, int *unverified)
{
    if (t->flags & GC_TILE_BUILDING) {
        if (t->health <= 0)
            *unverified = 1;
        return;
    }
    switch (t->terrain) {
    case T_ROAD:
    case T_RUBBLE:
    case T_FOREST:
    case T_SAND:
        t->terrain = T_ROAD;
        t->flags = (uint16_t)((t->flags & ~(GC_TILE_FIRE | GC_TILE_ACID | GC_TILE_POD)) | GC_TILE_CRACKED);
        if ((t->flags & GC_TILE_ITEM) && st->item_kind != GC_ITEM_UNKNOWN)
            item_gone(st, t);
        break;
    case T_ICE:
        if ((t->flags & GC_TILE_ITEM) && st->item_kind != GC_ITEM_UNKNOWN)
            item_gone(st, t);
        /* fall through */
    case T_MOUNTAIN: /* also after the row's own damage: 1 more (labdiff 2026-12-25: 5 of 5) */
        hurt_tile(st, t, 1, unverified);
        break;
    default:
        break;
    }
}

/* Status fields of one row (EFFECT_CREATE). Evidence: the run 17 test cases
 * (one case each) unless named otherwise. Cases not seen are unverified. */
static void apply_status(GcState *st, const GcDamage *r, GcTile *t, GcPawn *p, int *unverified)
{
    int alive = p && p->health > 0;
    if (r->fire == EFFECT_CREATE && alive && (p->flags & GC_PAWN_FIRE_ABSORB)) {
        /* M4b: a mech with the squad passive (Passive_FireBoost) takes the
           fire of a row: no fire on it or its tile (log 0601 runs 045, 067,
           096: 4 tiles under such mechs stayed without fire), and Boost.
           Its forest is ground after it (corpus 2026-12-23: 4 of 4); the
           smoke there ends, as with a fire (log 1506: 1 of 1) */
        p->boosted = 1;
        t->flags &= (uint16_t)~GC_TILE_SMOKE;
        /* its ice melts, so the push of the same row can hurt it (log 0776
           Mission_SnowStorm: 1 of 1, a bump took 1 health) */
        if (p->flags & GC_PAWN_FROZEN) {
            p->flags &= ~(uint32_t)GC_PAWN_FROZEN;
            if (t->terrain != T_ICE)
                t->flags &= (uint16_t)~GC_TILE_FROZEN;
        }
        if (t->terrain == T_FOREST && !(t->flags & GC_TILE_BUILDING))
            t->terrain = T_ROAD;
    } else if (r->fire == EFFECT_CREATE) {
        int melted = 0;
        /* F3: fire sets the tile on fire (road: fire_road; with a dying pawn:
         * run 15 FireflyAtk1); a forest becomes road on fire (fire_forest, runs
         * 17 and 18); water does not burn (fire_water, runs 17 and 18). Fire
         * ends smoke and frozen on the tile (run 18 enemy_frozen_fire: a
         * frozen + smoke tile became fire only). The pawn burns through F2,
         * flyers too (run 18 flyer_fire: Hornet2). */
        if (t->flags & GC_TILE_BUILDING) {
            /* F6: a standing building tile gets the fire flag; the building
               keeps its health (log 0601 runs 044 and 096, Science_RainingFire:
               flags 64 -> 65, 4 tiles; other fire weapons on buildings: not
               seen); its ice melts (log 0780: 1 of 1, as on the ground) and its
               smoke ends (log 1497: 1 of 1); F6d: its A.C.I.D. too (log 1802: 2 of 2) */
            t->flags = (uint16_t)((t->flags & ~(GC_TILE_FROZEN | GC_TILE_SMOKE | GC_TILE_ACID)) | GC_TILE_FIRE);
        } else if (t->terrain == T_ROAD || t->terrain == T_FOREST || t->terrain == T_SAND) {
            /* run 19 fire_acid_road: fire also ends acid; run 22 fire_sand: sand
             * becomes road on fire, like a forest */
            t->terrain = T_ROAD;
            t->flags = (uint16_t)((t->flags & ~(GC_TILE_FROZEN | GC_TILE_SMOKE | GC_TILE_ACID)) | GC_TILE_FIRE);
        } else if (t->terrain == T_RUBBLE || t->terrain == T_MOUNTAIN) {
            /* run 24 fire_rubble: rubble (terrain 2) burns and stays rubble;
               corpus 2026-12-19: rubble under a pawn too (12 of 12), and a
               mountain gets the fire flag and stays a mountain (20 of 20) */
            t->flags = (uint16_t)((t->flags & ~(GC_TILE_SMOKE | GC_TILE_ACID)) | GC_TILE_FIRE);
        } else if (t->terrain == T_ICE) {
            /* run 32 flyer_fire: also under a live flyer (the flyer burns, F2);
               corpus 2026-12-19: under a walking pawn too (15 of 15 water) */
            melted = 1;
            /* F4: fire melts ice into water at once, intact or cracked, with no
             * fire (run 19: fire_ice, fire_cracked_ice, hit_fire_ice; run 15:
             * FireflyAtk1 on intact ice under a PunchMech that the same row
             * destroyed). */
            t->terrain = T_WATER;
            t->health = 0;
            /* F4b: fire ends its acid too, as on the ground (log 0780: 1 of 1), and its smoke (labdiff: 2 of 2) */
            t->flags &= (uint16_t)~(GC_TILE_ACID | GC_TILE_SMOKE);
        } else if (t->terrain == T_WATER && !p) {
            /* nothing */
        } else {
            *unverified = 1;
        }
        /* P18: fire on an empty tile destroys its pod (all logs, 2026-12-27: 5 of 5) */
        if (!p && (t->flags & GC_TILE_FIRE))
            t->flags &= (uint16_t)~GC_TILE_POD;
        /* I2c: fire uses up a mine on an empty tile, also without damage
           (corpus 2026-12-23: 2 of 2) */
        if (!p && (t->flags & GC_TILE_ITEM) && st->item_kind != GC_ITEM_UNKNOWN)
            item_gone(st, t);
        GcPawn *w = alive ? NULL : wreck_at(st, r->x, r->y);
        if (w && (w->flags & GC_PAWN_DEAD) && !(w->flags & GC_PAWN_FIRE_IMMUNE) && (t->flags & GC_TILE_FIRE))
            w->flags |= GC_PAWN_FIRE; /* D19c: a wreck burns (corpus 2026-12-22: 4 of 4) */
        if (alive && !(t->flags & GC_TILE_FIRE)) {
            if (!melted)
                *unverified = 1; /* a pawn on a tile that cannot burn: not seen */
            catch_fire(st, p, unverified);
        }
    }
    if (r->smoke == EFFECT_CREATE) {
        /* Z1: smoke gives a road, forest or water tile the smoke flag; the
         * terrain and a pawn on it do not change (smoke_road, smoke_forest,
         * enemy_smoke: Scorpion1 on road; smoke_water; runs 17 to 19). Smoke
         * ends fire on the tile (run 19 smoke_fire_road). */
        /* run 24: smoke on a chasm under a flyer, on ice under a pawn */
        /* run 32 enemy_smoke: smoke on rubble under a pawn */
        /* Z1b (corpus 2026-12-19, smoke rows of attacks, queued attacks and
           effects): every tile kind gets smoke: buildings 55 of 55,
           mountains 26 of 26, rubble 5 of 5, sand 28 of 28, ice 11 of 11,
           chasm 6 of 7, forest under a pawn 9 of 9, ground 522 of 537 (the
           15 others under a flyer: not explained; runs 20, 21 had smoke
           under a flyer); was: not seen */
        t->flags = (uint16_t)((t->flags & ~GC_TILE_FIRE) | GC_TILE_SMOKE);
        if (alive)
            end_webs_of(st, p); /* W8 */
        if (alive)
            gc_heal_smoke(st, p); /* PV4 */
    }
    /* A3f: a shield keeps the acid off the unit: its tile takes it, as an empty
       one (labdiff 2026-12-25) */
    GcPawn *shielded = r->acid == EFFECT_CREATE && alive && (p->flags & GC_PAWN_SHIELD) ? p : NULL;
    if (shielded)
        p = NULL, alive = 0;
    /* A3g: a unit that the row kills and pushes takes the acid along; it falls
       where the body lands (labdiff 2026-12-25: 2 of 2), as A4's older acid */
    int carried = r->acid == EFFECT_CREATE && p && !alive && r->push >= 0 && r->push < DIR_NONE && !p->no_acid &&
                  !(p->flags & (GC_PAWN_MECH | GC_PAWN_CORPSE | GC_PAWN_UNPUSHABLE));
    if (carried)
        p->flags |= GC_PAWN_ACID;
    GcPawn *wreck = r->acid == EFFECT_CREATE && !alive && !shielded ? wreck_at(st, r->x, r->y) : NULL;
    if (r->acid == EFFECT_CREATE && !alive && !wreck && !carried && (t->flags & GC_TILE_FIRE))
        /* A5: acid puts a burning tile out (log 0601 runs 103, 104,
           CentipedeAtk1: two burning road tiles became acid only), a building
           too (log 0795: 1 of 1) */
        t->flags &= (uint16_t)~GC_TILE_FIRE;
    if (r->acid == EFFECT_CREATE && !carried) {
        /* A3: acid gives an empty road or water tile the acid flag (acid_road,
         * acid_water: the water stays water); on a pawn, the pawn gets acid and
         * the tile does not (enemy_acid: a flying Hornet1, run 17; a Scorpion1
         * on road, run 18). */
        if (alive) {
            if (p->extra_count > 0 || t->terrain != T_ROAD)
                *unverified = 1;
            if (!p->no_acid) /* A10 */
                p->flags |= GC_PAWN_ACID;
            /* A3d: a walker in water: the water gets it too (corpus 2026-12-23:
               6 of 6); under a flyer it does not (32 of 32) */
            if (t->terrain == T_WATER && !(p->flags & GC_PAWN_FLYING) && !gc_is_lava(st, (GcPoint){ r->x, r->y }))
                t->flags |= GC_TILE_ACID;
        } else if (wreck) {
            /* A3b (corpus 2026-12-22, CentipedeAtk1): a mech that this row
               destroys takes the acid (22 of 22), an older wreck does not (2
               of 2); the tile under it gets no acid (28 of 28), its fire stays */
            if (!(wreck->flags & GC_PAWN_DEAD))
                wreck->flags |= GC_PAWN_ACID;
        } else if (p && (p->flags & GC_PAWN_CORPSE)) {
            /* A3e: a unit that leaves a body (the train) and that this row
               kills: its tiles get no acid, as under a mech (log 0741: 1 of 1;
               acid trains that something else kills leave none: 3 of 3); the
               water of both tiles of the dam gets it (log 1691: 1 of 1) */
            if (t->terrain == T_WATER) {
                t->flags |= GC_TILE_ACID;
                p->flags |= GC_PAWN_ACID;
            }
        } else if (!p && (t->terrain == T_FOREST || t->terrain == T_SAND) && !(t->flags & GC_TILE_BUILDING)) {
            /* run 20 acid_forest: acid destroys the forest (road with acid);
               sand too (corpus 2026-12-19: 16 of 16 empty sand tiles became
               road with acid) */
            t->terrain = T_ROAD;
            t->flags |= GC_TILE_ACID;
        } else if (gc_is_lava(st, (GcPoint){ r->x, r->y })) {
            /* L1: no change */
        } else if (!p && (t->terrain == T_ROAD || t->terrain == T_WATER || t->terrain == T_ICE) &&
                   !(t->flags & GC_TILE_BUILDING)) {
            /* run 20 acid_ice: the ice keeps its health and gets acid */
            t->flags |= GC_TILE_ACID;
        } else if ((!p || !alive) && (t->terrain == T_BUILDING || t->terrain == T_RUBBLE || (t->flags & GC_TILE_BUILDING) ||
                                      (!alive && p && (t->terrain == T_ROAD || t->terrain == T_ICE || t->terrain == T_WATER)))) {
            /* A4 (log 0601, CentipedeAtk1, 7 tiles in runs 053, 103, 104): a
               building tile gets acid, standing or destroyed (flags 64 -> 68,
               or rubble with acid); rubble gets acid, also a mountain the hit
               turned to rubble; a road tile whose pawn this row killed gets it
               (a Scarab1, run 103); ice too, and the water when the ice broke
               (logs 1255, 1283: 2 of 2) */
            t->flags |= GC_TILE_ACID;
        } else {
            *unverified = 1;
        }
    }
    if (shielded)
        p = shielded, alive = 1;
    if (r->shield == -1 && p) /* S7: the robot leader's repair ends its shield (lab probe shield_off
                                 2026-12-23: -1 with 0 damage and with -5, 2 of 2; EFFECT_REMOVE does
                                 nothing to a shield, 2 of 2) */
        p->flags &= ~(uint32_t)GC_PAWN_SHIELD;
    if (r->shield == EFFECT_CREATE) {
        /* S3: a shield row shields the pawn (run 19 enemy_shield: a flying
         * Hornet1 on road). */
        int house = !alive && ((t->flags & GC_TILE_BUILDING) || t->terrain == T_MOUNTAIN) && t->health > 0;
        if (!house && (!alive || !(p->flags & GC_PAWN_FLYING) || p->extra_count > 0))
            *unverified = 1;
        if (alive)
            p->flags |= GC_PAWN_SHIELD;
        /* S5: a building takes a shield (preview recordings 2026-12-21,
           Science_Shield and Science_LocalShield: its dome), a mountain too
           (lab probe shield_hits 2026-12-22: the first hit did nothing) */
        else if (house)
            t->flags |= GC_TILE_SHIELD;
    }
    if (r->frozen == EFFECT_CREATE) {
        /* Z2: freezing a pawn freezes it and gives its tile the frozen flag
         * (enemy_frozen: Scorpion1 on road, runs 17 and 18); an empty road tile
         * does not change (frozen_road, runs 17 and 18). Z3: empty water becomes
         * ice with 2 health (frozen_water, run 18). */
        if (gc_is_lava(st, (GcPoint){ r->x, r->y })) /* Z15: no ice on lava, nor on a flyer over it (labdiff: 6 of 6) */
            return;
        if (alive && (p->flags & GC_PAWN_SHIELD)) {
            /* S6: ice does nothing to a shielded unit; the shield stays, the
               tile gets no ice (log 1407, Mission_SnowStorm: 2 of 2). Its water
               or fire: not seen */
            if (t->terrain != T_ROAD || (t->flags & GC_TILE_FIRE))
                *unverified = 1;
            return;
        }
        if (alive) {
            if ((t->terrain != T_ROAD && t->terrain != T_WATER && t->terrain != T_ICE && t->terrain != T_HOLE) ||
                ((t->terrain == T_WATER || t->terrain == T_HOLE) && !(p->flags & GC_PAWN_FLYING)) ||
                p->extra_count > 0)
                *unverified = 1;
            /* Z5: a frozen flyer over a chasm falls and dies (run 24
             * flyer_frozen: Hornet1; a blast psion then exploded it, P2) */
            int falls = (p->flags & GC_PAWN_FLYING) && t->terrain == T_HOLE;
            if (falls)
                p->health = 0;
            p->flags = (p->flags & ~(uint32_t)GC_PAWN_FIRE) | GC_PAWN_FROZEN;
            end_webs_of(st, p); /* lab probe web_ice */
            /* run 21 fire_frozen: freezing a burning Firefly1 also ended the
             * fire on its tile. flyer_frozen: water under a flying Hornet1
             * froze to ice with 2 health (Z3). */
            t->flags = (uint16_t)((t->flags & ~GC_TILE_FIRE) | (falls ? 0 : GC_TILE_FROZEN));
            if (t->terrain == T_WATER || t->terrain == T_ICE) {
                /* run 24 enemy_frozen: cracked ice under a Scarab1 went back to 2 */
                t->terrain = T_ICE;
                t->health = 2;
            }
        } else if (!p && (t->flags & GC_TILE_BUILDING) && t->health > 0) {
            /* Z8: freezing a building gives it the frozen
             * flag; D6b thaws it. The grid defense can resist it (G2). A
             * shielded one does not freeze (lab probe shield_building). */
            if (!(t->flags & GC_TILE_SHIELD))
                t->flags |= GC_TILE_FROZEN;
        } else if (!p && t->terrain == T_BUILDING && t->health <= 0) {
            t->flags |= GC_TILE_FROZEN; /* Z12: a destroyed structure too (2 of 2) */
        } else if (!p && t->terrain == T_WATER && !(t->flags & GC_TILE_BUILDING)) {
            t->terrain = T_ICE;
            t->health = 2;
        } else if (!p && t->terrain == T_MOUNTAIN) {
            /* Z9 (corpus 2026-12-19): a mountain gets the frozen flag (45 of 45) */
            t->flags |= GC_TILE_FROZEN;
        } else if (!p && (t->terrain == T_ICE || t->terrain == T_RUBBLE || t->terrain == T_SAND)) {
            /* corpus 2026-12-19: empty ice 35 of 35, rubble 1, sand 1: no change;
               Z3b: cracked ice is whole again (log 0780: 2 of 2) */
            if (t->terrain == T_ICE)
                t->health = 2;
        } else if (p && (t->terrain == T_ICE || t->terrain == T_WATER)) {
            t->terrain = T_ICE;
            t->health = 2; /* under a unit that this row killed too (labdiff) */
        } else if (p || (t->terrain != T_ROAD && t->terrain != T_FOREST)) {
            *unverified = 1; /* run 20 frozen_forest: an empty forest does not change */
        }
        /* Z12: a wreck freezes with its tile (corpus 2026-12-23: 3 of 3) */
        for (int i = 0; !alive && i < st->pawn_count && t->terrain != T_WATER && t->terrain != T_ICE && t->terrain != T_HOLE; i++) {
            GcPawn *w = &st->pawns[i];
            if ((w->flags & GC_PAWN_MECH) && (w->flags & GC_PAWN_DEAD) && w->pos.x == r->x && w->pos.y == r->y) {
                w->flags |= GC_PAWN_FROZEN;
                t->flags |= GC_TILE_FROZEN;
            }
        }
        /* Z11: it ends the fire of an empty tile too (corpus 2026-12-22: road
           20 of 20, a building 2 of 2) */
        t->flags &= (uint16_t)~GC_TILE_FIRE;
    }
}

/* D2: push one tile. Edge: nothing. Blocked by a pawn, mountain or building:
 * no move, 1 damage to the pushed pawn and to what it hit (bump). */
/* A pawn arrives on tile (nx, ny) by a push or a movement row (M1): the tile
 * effects of a push landing (Z4, A4, F1, D10, D4). */
static void enter_tile(GcState *st, GcPawn *p, int nx, int ny, int *unverified)
{
    GcTile *t = &st->tiles[ny * st->width + nx];
    if (t->terrain != T_ROAD && t->terrain != T_RUBBLE && t->terrain != T_WATER && t->terrain != T_FOREST &&
        t->terrain != T_SAND && t->terrain != T_HOLE && t->terrain != T_ICE)
        *unverified = 1; /* lava, ...: no evidence (ice: run 23, a Beetle1 stood on it) */
    /* Z4: the tile frozen flag goes with a frozen pawn; A4: a pawn pushed
     * onto an acid tile takes the acid (run 21: a frozen flying Hornet1 pushed
     * onto acid became frozen + acid; the old tile lost its frozen flag, the
     * new one lost its acid and got the frozen flag). Seen once. */
    if (p->flags & GC_PAWN_FROZEN) {
        if (gc_in_board(st, p->pos))
            st->tiles[p->pos.y * st->width + p->pos.x].flags &= (uint16_t)~GC_TILE_FROZEN;
        /* Z4b: water breaks the ice of a massive flyer, which then flies over it (others drown, run 32): no
           acid either (a belt onto acid water, log 0802: 1 of 1; lava: not seen) */
        if ((p->flags & GC_PAWN_FLYING) && (p->flags & GC_PAWN_MASSIVE) && t->terrain == T_WATER && !gc_is_lava(st, (GcPoint){ (int8_t)nx, (int8_t)ny }))
            p->flags &= ~(uint32_t)GC_PAWN_FROZEN;
        else
            t->flags |= GC_TILE_FROZEN;
    }
    int walks = !(p->flags & GC_PAWN_FLYING) || (p->flags & GC_PAWN_FROZEN);
    int lava = gc_is_lava(st, (GcPoint){ (int8_t)nx, (int8_t)ny });
    if (lava) {
        /* L1 (corpus 2026-12-22, the final battles): lava never takes acid (7
         * of 7). A walker that lives in it burns: below, after the move */
    } else if (t->terrain == T_WATER) {
        /* A4b (corpus 2026-12-22): a live walker in acid water gets the acid,
         * the water keeps it (pushes and leaps: 36 of 36; walks 22 of 22,
         * M5); a flyer does not (15 of 16; run 22: Jelly_Explode1); a mech
         * that is destroyed on its way does not (1). A4c: an acid walker makes
         * the water acid, also when it drowns (26 of 28), and keeps its own;
         * an acid flyer does not (4 of 4) */
        if (walks && (p->flags & GC_PAWN_ACID))
            t->flags |= GC_TILE_ACID;
        else if (walks && (t->flags & GC_TILE_ACID) && p->health > 0 && !(p->flags & GC_PAWN_SHIELD) && !p->no_acid)
            p->flags |= GC_PAWN_ACID;
        /* M3b: water puts a walker's fire out (corpus 2026-12-22: 10 of 10) */
        if (walks)
            p->flags &= ~(uint32_t)GC_PAWN_FIRE;
    } else if ((t->flags & GC_TILE_ACID) && t->terrain == T_ICE) {
        /* acid ice keeps its acid: run 23 push_enemy (a burning Beetle1 onto
         * acid ice: it did not take the acid) */
    } else if ((t->flags & GC_TILE_ACID) && p->health <= 0 && (p->flags & GC_PAWN_MECH)) {
        /* A4d: a mech that is destroyed on its way leaves the acid of the tile
         * where it ends (corpus 2026-12-22: 12 of 12). A leap lands first and
         * takes it (4 of 4); one that comes back to life takes it (L1f,
         * gc_mech_attack) */
    } else if ((t->flags & GC_TILE_ACID) && (p->no_acid || (p->flags & GC_PAWN_SHIELD))) {
        /* A4g: a shield keeps it off, the tile keeps it (lab probe 2026-12-25:
         * pushes and moves, walkers, a flyer, a mech, 18 of 18). A10: no_acid
         * the same (PROVISIONAL: no recording yet) */
    } else if (t->flags & GC_TILE_ACID) {
        if (t->terrain != T_ROAD)
            *unverified = 1;
        t->flags &= (uint16_t)~GC_TILE_ACID;
        p->flags |= GC_PAWN_ACID;
    }
    p->pos.x = (int8_t)nx;
    p->pos.y = (int8_t)ny;
    /* A4f: a long unit takes the acid under its other tiles too (corpus
       2026-12-23: the train's second tile, 3 of 3) */
    for (int k = 0; k < p->extra_count && p->health > 0 && !p->no_acid && !(p->flags & GC_PAWN_SHIELD); k++) {
        GcPoint e = { (int8_t)(nx + p->extra[k].x), (int8_t)(ny + p->extra[k].y) };
        GcTile *et = gc_in_board(st, e) ? gc_tile(st, e) : NULL;
        if (et && (et->flags & GC_TILE_ACID) && et->terrain == T_ROAD) {
            et->flags &= (uint16_t)~GC_TILE_ACID;
            p->flags |= GC_PAWN_ACID;
        }
    }
    /* tester N12 (2026-11-26): a webbed pawn pushed out of the web is free (a
       mech webbed by a Vek, pushed by a friendly artillery shot, could move
       again in the game; ours kept it held because the webber stood still);
       lab probe web_push 2026-12-23: the same */
    if (p->web_by1 > 0)
        p->web_by1 = 0;
    gc_heal_smoke(st, p); /* PV4 */
    /* D17: a live pawn pushed onto a pod tile ends the pod (log 0601 run
       098: a Jelly_Regen1, flags 32 -> 0); a pawn the same row killed does
       not (run 032: a dead Scorpion1 pushed onto a pod, the pod stayed).
       A pawn the same row killed, pushed onto an item, uses the item (run
       007: a dead pawn on a freeze mine, the item gone, no frozen flag); live
       pawns: rules I1 and I3 below. */
    if (p->health > 0)
        t->flags &= (uint16_t)~GC_TILE_POD;
    gc_secret_step(st, p); /* SO */
    if ((t->flags & GC_TILE_ITEM) && p->health <= 0 && st->item_kind != GC_ITEM_UNKNOWN)
        item_gone(st, t);
    /* F1: a pawn pushed onto a burning tile catches fire (runs 10, 13, 14, 17:
     * Jelly_Health1, Firefly1, three Hornet1, flyers included). */
    if ((t->flags & GC_TILE_FIRE) && (p->flags & GC_PAWN_FIRE_ABSORB) && p->health > 0) {
        t->flags &= (uint16_t)~GC_TILE_FIRE; /* M4b: as a walk, M4 */
        p->boosted = 1;
    } else if (t->flags & GC_TILE_FIRE) {
        if (p->flags & GC_PAWN_FROZEN)
            *unverified = 1; /* a frozen pawn pushed onto fire: not seen */
        catch_fire(st, p, unverified);
    }
    burn_forest(st, p); /* F8, F8b, F9 */
    /* D10: a ground pawn pushed into a chasm dies (Beetle1, run 10). */
    if (t->terrain == T_HOLE) {
        if ((p->flags & GC_PAWN_FLYING) && !(p->flags & GC_PAWN_FROZEN))
            *unverified = 1; /* flyers pushed over a chasm: not seen */
        else if (p->flags & GC_PAWN_FLYING)
            p->health = 0; /* a frozen flyer falls (Z5) */
        else
            p->health = 0;
    }
    /* D4: a ground pawn that cannot be in water drowns. Z6: a frozen flyer
     * cannot fly and drowns too (run 32: two frozen Jelly_Explode1). */
    int grounded = !(p->flags & GC_PAWN_FLYING) || (p->flags & GC_PAWN_FROZEN);
    if (t->terrain == T_WATER && grounded && !(p->flags & GC_PAWN_MASSIVE))
        p->health = 0;
    if (lava && grounded && p->health > 0) { /* L1 */
        if (p->flags & GC_PAWN_FIRE_ABSORB)
            p->boosted = 1; /* as M4: no fire, a boost (2 of 2 thrown mechs) */
        else
            catch_fire(st, p, unverified);
    }
    /* a flyer pushed over water does not drown (run 22: Jelly_Explode1) */
    /* Z4: a frozen pawn that drowns or falls takes the frozen flag with it
     * (run 29: a frozen Firefly1 pushed into water; the water got no flag) */
    if (p->health <= 0 && (t->terrain == T_WATER || t->terrain == T_HOLE))
        t->flags &= (uint16_t)~GC_TILE_FROZEN;
    /* I1: a pawn pushed onto a mine dies and the mine is used (items.lua:
     * Item_Mine deals DAMAGE_DEATH; Mines replays of logs 0560 to 0581: a
     * Spider1 and a flying Hornet1 pushed onto mines died; no live pawn was
     * ever on a mine tile in 5 missions). Shields and frozen pawns: not seen. */
    if ((t->flags & GC_TILE_ITEM) && p->health > 0 && st->item_kind == GC_ITEM_DEATH) {
        if (p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN | GC_PAWN_MECH))
            *unverified = 1;
        p->health = 0;
        t->flags &= (uint16_t)~GC_TILE_ITEM;
    }
    /* I3: a pawn pushed onto a freeze mine (items.lua: Freeze_Mine, iFrozen)
     * is frozen, the mine is used and the tile gets the frozen flag (fixtures
     * freezemines_run16: a Firefly1 and a Scorpion1) */
    if ((t->flags & GC_TILE_ITEM) && p->health > 0 && st->item_kind == GC_ITEM_FREEZE) {
        if (p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN))
            *unverified = 1;
        p->flags = (p->flags & ~(uint32_t)GC_PAWN_FIRE) | GC_PAWN_FROZEN; /* Z2b: ice ends its fire (corpus 2026-12-23: 5 of 5) */
        t->flags = (uint16_t)((t->flags & ~GC_TILE_ITEM) | GC_TILE_FROZEN);
    }
    if ((t->flags & GC_TILE_ITEM) && p->health > 0 && st->item_kind == GC_ITEM_REPAIR)
        gc_use_platform(st, p, t); /* I4 */
}

static int blast_of(GcState *st, int i, int *unverified);

static void push_pawn(GcState *st, GcPawn *p, int dir, int *unverified)
{
    if (p->flags & GC_PAWN_UNPUSHABLE)
        return; /* D11: Pushable = false (Filler_Pawn, run 10): no move, no bump */
    int nx = p->pos.x + DX[dir], ny = p->pos.y + DY[dir];
    if (nx < 0 || ny < 0 || nx >= st->width || ny >= st->height)
        return;
    GcTile *t = &st->tiles[ny * st->width + nx];
    /* P2d: a Vek that the hit killed there has exploded before this push: the
       pushed unit was still beside it (log 0829: 1 of 1) */
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].health <= 0 && st->pawns[i].hit_dead == 1 && gc_pawn_covers(&st->pawns[i], (GcPoint){ (int8_t)nx, (int8_t)ny })) {
            blast_of(st, i, unverified);
            st->pawns[i].hit_dead = 2;
        }
    if (corpse_at(st, nx, ny)) {
        /* D15: a corpse or a destroyed mech (D8, D12) blocks a push; the pushed
         * pawn stays (run 25: a killed acid Hornet1 pushed toward a destroyed
         * TankMech stayed, and its acid dropped on its own tile). The bump
         * damage: as a bump on a live unit (D15c, lab 2026-12-25: 1, and 2 with
         * Force Amp, 8 of 8). */
        hurt_pawn(st, p, bump_damage(st, p, unverified), unverified);
        return;
    }
    GcPawn *o = live_pawn_at(st, nx, ny, unverified);
    if (o) {
        if ((p->flags | o->flags) & (GC_PAWN_ACID | GC_PAWN_SHIELD))
            *unverified = 1; /* bump damage to an acid (A1) or shielded (S2) pawn: not seen */
        hurt_pawn(st, p, bump_damage(st, p, unverified), unverified);
        hurt_pawn(st, o, bump_damage(st, o, unverified), unverified);
        return;
    }
    if (t->terrain == T_MOUNTAIN || t->terrain == T_BUILDING || (t->flags & GC_TILE_BUILDING)) {
        if (p->flags & (GC_PAWN_ACID | GC_PAWN_SHIELD))
            *unverified = 1;
        hurt_pawn(st, p, bump_damage(st, p, unverified), unverified);
        if (t->flags & GC_TILE_BUILDING)
            *unverified = 1; /* bump into a building: not seen yet */
        bump_tile(st, t, unverified);
        return;
    }
    enter_tile(st, p, nx, ny, unverified);
}

/* D16: the damage of a bump to pawn p: 1, and 1 more for a Vek while a live
 * pawn has GC_PAWN_FORCE_AMP (the squad passive; log 0601, 5 bumps on Vek).
 * A mech's bump with the passive: not seen. */
static int bump_damage(const GcState *st, const GcPawn *p, int *unverified)
{
    int amp = 0;
    for (int i = 0; i < st->pawn_count; i++)
        if ((st->pawns[i].flags & GC_PAWN_FORCE_AMP) && st->pawns[i].health > 0)
            amp = 1;
    if (!amp)
        return 1;
    if (p->team != GC_TEAM_ENEMY) {
        *unverified = 1;
        return 1;
    }
    return 2;
}

/* D13b: the ice broke under a ground unit that stays there: it drowns, as on a
 * push into water (D4); massive units live (corpus 2026-12-23: 5 of 5 units
 * without a push gone, 2 of 2 mechs alive; log 1403: a Starfish1) */
static void drown_on(const GcTile *t, int was_ice, GcPawn *p)
{
    if (was_ice && t->terrain == T_WATER && p && p->health > 0 && !(p->flags & GC_PAWN_MASSIVE) &&
        (!(p->flags & GC_PAWN_FLYING) || (p->flags & GC_PAWN_FROZEN)))
        p->health = 0;
}

/* P2: a pawn that died explodes when a live LEADER_EXPLODE pawn of its team is
 * on the board: 1 damage to each adjacent tile and the pawn on it. Evidence:
 * run 10, three Vek deaths with Jelly_Explode1 alive; the damaged tiles are next
 * to the tile where the dead pawn ended (after its push, D7). */
static int blast_of(GcState *st, int i, int *unverified)
{
    GcPawn *d = &st->pawns[i];
    int psion = 0;
    for (int j = 0; j < st->pawn_count; j++) {
        const GcPawn *e = &st->pawns[j];
        if (!(e->flags & GC_PAWN_LEADER_EXPLODE) || !gc_psion_serves(st, e, d))
            continue;
        if (j == i || e->health <= 0)
            *unverified = 1; /* the psion's own death, or psion and pawn die together: not seen */
        else
            psion = 1;
    }
    if (!psion)
        return 0;
    if (d->extra_count > 0)
        *unverified = 1;
    for (int k = 0; k < 4; k++) {
        int x = d->pos.x + DX[k], y = d->pos.y + DY[k];
        if (x < 0 || y < 0 || x >= st->width || y >= st->height)
            continue;
        GcPawn *o = live_pawn_at(st, x, y, unverified);
        if (o) {
            *unverified = 1; /* explosion damage to a pawn: not seen */
            hurt_pawn(st, o, 1, unverified);
        }
        GcTile *et = &st->tiles[y * st->width + x];
        int burned = (et->flags & GC_TILE_FIRE) != 0, ice = et->terrain == T_ICE;
        bump_tile(st, et, unverified);
        drown_on(et, ice, o);
        et->flags &= (uint16_t)~GC_TILE_POD; /* P15: the blast destroys a pod (corpus 2026-12-22, logs 0601 to 0741) */
        /* F2 (run 32): a pawn on a forest that the explosion set on fire burns */
        if (o && o->health > 0 && !burned && (et->flags & GC_TILE_FIRE))
            catch_fire(st, o, unverified);
    }
    /* the dead pawn's own tile is hit too (run 24: ice under the dead
     * Scorpion1 cracked; road tiles before showed no change) */
    if (gc_in_board(st, d->pos)) {
        GcTile *own = &st->tiles[d->pos.y * st->width + d->pos.x];
        /* A2d: its acid is there first: sand or forest is road with acid
           (settle), so no smoke and no fire (corpus 2026-12-23: 3 of 3) */
        int acid = (d->flags & GC_PAWN_ACID) && !(d->flags & (GC_PAWN_CORPSE | GC_PAWN_MECH)) &&
                   (own->terrain == T_SAND || own->terrain == T_FOREST);
        if (!acid)
            hurt_tile(st, own, 1, unverified);
        else { /* before the next explosion hits it (log 0769: 1 of 1) */
            own->terrain = T_ROAD;
            own->flags |= GC_TILE_ACID;
        }
    }
    return 1;
}

static void explode_dead(GcState *st, const int16_t *hp0, int *unverified)
{
    /* P2c: a unit that an explosion kills explodes too, wherever it is in the
       list (corpus 2026-12-23: logs 0741_168, 0741_381, 0741_505) */
    int8_t done[GC_PAWN_MAX] = { 0 };
    for (int i = 0; i < st->pawn_count; i++) {
        if (hp0[i] <= 0 || st->pawns[i].health > 0 || done[i] || st->pawns[i].hit_dead == 2)
            continue;
        done[i] = 1;
        if (blast_of(st, i, unverified))
            i = -1; /* again from the start: the ones it killed */
    }
}

/* P3: weapon damage to a pawn is 1 less while a live LEADER_ARMOR pawn of its
 * team is on the board. Evidence: run 11, one Tank shot (1 damage) did nothing
 * to a Scarab1 with Jelly_Armor1 alive; the bump of the same push did its full
 * 1 damage to the Scarab and to a Firefly1, so bumps (D2) are not reduced.
 * P4: a pawn with its own armor (GC_PAWN_ARMOR) takes 1 less weapon damage. */
/* P3b: an armor psion that an earlier row of the same effect killed still
 * serves (hp0: the healths at the effect's start; the laser through a
 * Jelly_Armor1 into a Vek behind it, logs 1228 and 1274: 2 of 2). */
static int armor_damage(const GcState *st, const GcPawn *p, int n, const GcTile *t, const int16_t *hp0, int *unverified)
{
    int psion = 0;
    for (int j = 0; j < st->pawn_count; j++) {
        const GcPawn *e = &st->pawns[j];
        if (!(e->flags & GC_PAWN_LEADER_ARMOR) || !gc_psion_serves(st, e, p) || (hp0 ? hp0[j] : e->health) <= 0)
            continue;
        if (e == p)
            *unverified = 1; /* a hit on the armor psion itself: not seen */
        else
            psion = 1;
    }
    if (n <= 0)
        return n;
    /* A4: acid cancels armor, the psion's and the pawn's own (corpus
       2026-12-19: acid Vek with Jelly_Armor1 alive died of 1 damage doubled
       and left acid; ours took the armor first: 31 tile misses) */
    if (p->flags & GC_PAWN_ACID)
        return n;
    if (p->flags & GC_PAWN_ARMOR) {
        if (psion)
            *unverified = 1; /* own armor and an armor psion: not seen */
        return n - 1;
    }
    if (!psion)
        return n;
    if (n != 1 || (t->flags & GC_TILE_BUILDING) || t->terrain != T_ROAD)
        *unverified = 1; /* seen: 1 damage on a road tile only */
    return n - 1;
}

/* What follows damage: death explosions (P2), the health psion (P1),
 * burrowing (B1, only after an effect) and the removal of dead pawns (D3). */
static void settle(GcState *st, const int16_t *hp0, int burrow, int *unverified)
{
    int8_t psion_loss[GC_PAWN_MAX] = { 0 }; /* B1b */
    explode_dead(st, hp0, unverified);
    for (int i = 0; i < st->pawn_count; i++) /* F9: smoke that came to a burning unit */
        gc_burn_forest(st, &st->pawns[i]);
    /* P1: when a health psion dies, every other live pawn of its team loses 1 health. */
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *d = &st->pawns[i];
        if (d->health > 0 || !(d->flags & GC_PAWN_LEADER_HEALTH))
            continue;
        for (int j = 0; j < st->pawn_count; j++) {
            GcPawn *o = &st->pawns[j];
            if (j == i || !gc_psion_serves(st, d, o) || o->health <= 0 || o->psion_free)
                continue; /* P1c: a unit that never had the +1 keeps its health */
            if (psion_loss[j] || gc_health_psion_for(st, o, d->id))
                continue; /* P1d: one +1 for all health psions; it goes with the last one */
            /* P1b (checked 2026-11-16 against an tester observation, "it doesn't
               kill Vek that are at 1 health"): the recordings say it does. 22
               psion deaths in logs 0601 to 0662: Vek at 1 health are gone after
               it (Hornet1, Scarab1, Firefly1, Scorpion1, BeetleBoss, BlobBoss),
               and a change to "stays at 1" made a corpus mission worse. One
               exception: a Spiderling1 at 1 stayed at 1 (log 0662_005); open
               (did it get the bonus at all?). The max health goes down too
               (the bonus goes; PROVISIONAL, max health is core only). */
            if (o->health <= 1)
                *unverified = 1;
            psion_loss[j]++;
            o->health = (int16_t)(o->health - 1); /* the max stays the type's (T12b) */
            if (o->health <= 0 && st->psion_kills < 100)
                st->psion_kills++;
        }
    }
    /* B1 (G1): a Burrows pawn that lost health in this effect and lives goes
     * off the board (position -1,-1; logs 0052 to 0087: 84 of 85 weapon hits,
     * and 45 hits by a bump or explosion with no row on its tile). B1b: the
     * health that goes with the health psion (P1) is no hit: it stays up
     * (corpus 2026-12-22, log 0741) */
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (burrow && (p->flags & GC_PAWN_BURROWS) && p->health > 0 && p->health < hp0[i] - psion_loss[i]) {
            if (p->extra_count > 0)
                *unverified = 1;
            p->pos.x = -1;
            p->pos.y = -1;
            /* B1c: its fire goes out, its acid stays (corpus 2026-12-23: 3 of 3, 12 of 12) */
            p->flags &= ~(uint32_t)GC_PAWN_FIRE;
        }
    }
    /* D3: pawns at 0 health or less are removed (they leave GetPawns).
     * D8: except Corpse pawns: they stay at 0 health with the dead flag (Dam_Pawn, run 10).
     * D12: mechs too (a destroyed PunchMech stayed at 0 health, flags dead + mech, run 14). */
    int n = 0;
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        int stays = (p->flags & (GC_PAWN_CORPSE | GC_PAWN_MECH)) != 0;
        if (p->health <= 0 && !(p->flags & GC_PAWN_DEAD) && st->death_count < 8) {
            st->deaths[st->death_count].id = p->id;
            int blast = 0; /* 4: a live Blast Psion serves it, explode_dead did its explosion (P2) */
            for (int j = 0; j < st->pawn_count; j++)
                blast |= j != i && (st->pawns[j].flags & GC_PAWN_LEADER_EXPLODE) && st->pawns[j].health > 0 && gc_psion_serves(st, &st->pawns[j], p);
            st->deaths[st->death_count].psion = (int8_t)((gc_psion_bonus(st, GC_PSION_FIRE, p) ? 1 : 0) | (gc_psion_bonus(st, GC_PSION_SPIDER, p) ? 2 : 0) | (blast ? 4 : 0));
            memcpy(st->deaths[st->death_count].type, p->type, sizeof p->type);
            st->deaths[st->death_count++].pos = p->pos;
        }
        if (p->health <= 0 && stays) {
            if (p->health < 0)
                *unverified = 1; /* overkill on a corpse: health clamp not seen */
            p->health = 0;
            /* D19: a wreck is not flying (corpus: 24295 dead mech states, 0
               flying; a destroyed JetMech kept the flag in ours) */
            /* D19b: its fire ends when it dies (corpus 2026-12-22: 58 of 58);
               a later fire row sets the wreck on fire (apply_status) */
            /* D19d: and its turn: a mech destroyed by another unit is not
               active any more (corpus 2026-12-22: 15 of 15) */
            if (!(p->flags & GC_PAWN_DEAD)) {
                p->wreck_flies = (p->flags & GC_PAWN_FLYING) != 0;
                /* A2e: a flyer with acid falls into the water: the water gets it (log 1701: 1 of 1) */
                GcTile *under = gc_tile(st, p->pos);
                if (p->wreck_flies && (p->flags & GC_PAWN_ACID) && under && under->terrain == T_WATER && !gc_is_lava(st, p->pos))
                    under->flags |= GC_TILE_ACID;
                p->flags &= ~(uint32_t)(GC_PAWN_FIRE | GC_PAWN_ACTIVE);
            }
            p->flags = (p->flags | GC_PAWN_DEAD) & ~(uint32_t)GC_PAWN_FLYING;
        }
        /* A2: an acid pawn that dies leaves acid on its tile (enemy_acid_hit:
         * the Hornet1 died over road, the road got acid). */
        if (p->health <= 0 && !stays && (p->flags & GC_PAWN_ACID) && gc_in_board(st, p->pos)) {
            GcTile *t = &st->tiles[p->pos.y * st->width + p->pos.x];
            if (t->terrain == T_HOLE || gc_is_lava(st, p->pos))
                ; /* run 28: an acid Blobber1 that fell into a chasm left no acid; lava: L1 */
            else if ((t->terrain == T_FOREST || t->terrain == T_SAND) && !(t->flags & GC_TILE_BUILDING))
                /* run 30: a dead acid Jelly_Health1 pushed onto a forest: road with acid (as A3);
                   sand too (corpus 2026-12-22: 17 of 17) */
                t->terrain = T_ROAD, t->flags = (uint16_t)((t->flags & ~GC_TILE_FIRE) | GC_TILE_ACID);
            else if ((t->terrain != T_ROAD && t->terrain != T_WATER && t->terrain != T_RUBBLE && t->terrain != T_ICE) ||
                     (t->flags & GC_TILE_BUILDING))
                *unverified = 1; /* run 19 push_enemy: an acid Scorpion1 drowned, the water got acid */
            else { /* run 27: acid dropped on a burning tile ended the fire (2 cases);
                      A2b: rubble and ice get it too (corpus 2026-12-22) */
                t->flags = (uint16_t)((t->flags & ~(GC_TILE_FIRE | GC_TILE_POD)) | GC_TILE_ACID); /* P16: and a pod (2 of 2) */
                /* A2c: a unit that this effect put on the tile takes the acid
                   (corpus 2026-12-22, BlobBossAtk: 3 of 3) */
                for (int j = 0; j < st->pawn_count && t->terrain == T_ROAD; j++) {
                    GcPawn *q = j < i ? NULL : &st->pawns[j];
                    if (j < n)
                        q = &st->pawns[j]; /* the ones already kept */
                    if (q && q->id != p->id && q->health > 0 && !(q->flags & GC_PAWN_SHIELD) && !q->no_acid && gc_pawn_covers(q, p->pos)) {
                        q->flags |= GC_PAWN_ACID;
                        t->flags &= (uint16_t)~GC_TILE_ACID;
                        break;
                    }
                }
            }
        }
        /* Z13b: the ice of a unit that dies frozen (the health psion's death
           takes its last health) goes from the tile too (log 0769: 1 of 1) */
        if (p->health <= 0 && !stays && (p->flags & GC_PAWN_FROZEN) && gc_in_board(st, p->pos))
            st->tiles[p->pos.y * st->width + p->pos.x].flags &= (uint16_t)~GC_TILE_FROZEN;
        if (p->health > 0 || stays)
            st->pawns[n++] = *p;
    }
    st->pawn_count = (int16_t)n;
    /* M4c: a mech with Passive_FireBoost never stands on a burning tile, not
       as a wreck either (corpus 2026-12-23: 0 of 76404 states): fire that an
       effect makes under it (its forest is hit) goes out and gives the Boost
       (5 of 5, two of them destroyed by the hit) */
    for (int i = 0; i < n; i++) {
        GcPawn *p = &st->pawns[i];
        GcTile *t = p->flags & GC_PAWN_FIRE_ABSORB && gc_in_board(st, p->pos) ? &st->tiles[p->pos.y * st->width + p->pos.x] : NULL;
        if (t && ((t->flags & GC_TILE_FIRE) || (p->flags & GC_PAWN_FIRE))) {
            t->flags &= (uint16_t)~GC_TILE_FIRE;
            p->flags &= ~(uint32_t)GC_PAWN_FIRE;
            p->boosted = 1;
        }
    }
    /* PV4b: the smoke of hit sand is used too, by a mech that is still there
       at the end (log 1376: 2 of 2); Kick Back rides away from it (log 0836) */
    for (int i = 0; i < n; i++)
        gc_heal_smoke(st, &st->pawns[i]);
    gc_arrogance(st); /* PL1 */
}

/* M1 (G4): a movement row moves the live pawn on `from` to `to` and lands it
 * there like a push (enter_tile). Evidence: the G3 replay of log 0102 (Prime_Shift
 * throws: the thrown pawn ends on MoveEnd, and the next row damages it there).
 * No pawn on `from`, a tile outside the board or an occupied `to`: not seen. */
static void move_row(GcState *st, const GcDamage *r, const int16_t *hp0, int *unverified)
{
    if (!gc_in_board(st, r->from) || !gc_in_board(st, r->to)) {
        *unverified = 1;
        return;
    }
    GcPawn *p = live_pawn_at(st, r->from.x, r->from.y, unverified);
    if (!p) {
        /* M1d: a mech that an earlier row destroyed still makes its jump, as a
           wreck (Brute_KickBack, corpus 2026-12-23: 3 of 3) */
        p = wreck_at(st, r->from.x, r->from.y);
        if (p && !live_pawn_at(st, r->to.x, r->to.y, unverified) && !corpse_at(st, r->to.x, r->to.y))
            p->pos = r->to;
        else {
            *unverified = 1;
            /* M1e: a unit that this effect killed is still moved, and leaves its acid at the end tile
               (a Burnbug's pull of a dead acid unit into water, log 1478: 1 of 1). PROVISIONAL */
            for (int i = 0; i < st->pawn_count; i++) {
                GcPawn *d = &st->pawns[i];
                if (hp0[i] > 0 && d->health <= 0 && d->extra_count == 0 && d->pos.x == r->from.x && d->pos.y == r->from.y &&
                    !(d->flags & (GC_PAWN_CORPSE | GC_PAWN_MECH)) && !live_pawn_at(st, r->to.x, r->to.y, unverified)) {
                    d->pos = r->to;
                    break;
                }
            }
        }
        return;
    }
    if (r->to.x == r->from.x && r->to.y == r->from.y)
        return;
    if (live_pawn_at(st, r->to.x, r->to.y, unverified) || p->extra_count > 0)
        *unverified = 1;
    enter_tile(st, p, r->to.x, r->to.y, unverified);
}

/* D18 (G4 step 6): a row with iTerrain sets the tile's terrain (log 0109,
 * Board:AddEffect rows of the Dam, Tides and Cataclysm missions: 49 of 49
 * tiles, road to water or chasm, a mountain to chasm, sand to chasm, road to
 * road). A pawn on the tile then lands like a pushed pawn (D4 drowning, D10
 * falling). Not verified: terrain values other than road, water and chasm, a
 * building on the tile, a row that also has damage, tile flags other than
 * fire and the spawn mark, the tile health. */
static void set_terrain(GcState *st, const GcDamage *r, GcPawn *p, int *unverified)
{
    GcTile *t = &st->tiles[r->y * st->width + r->x];
    if ((r->terrain != T_ROAD && r->terrain != T_WATER && r->terrain != T_HOLE) || (t->flags & GC_TILE_BUILDING) ||
        r->damage != 0 || (t->flags & ~(GC_TILE_FIRE | GC_TILE_SPAWNING)))
        *unverified = 1;
    /* M1: iTerrain 14 (TERRAIN_LAVA, the final battle's volcano) reads back as
       water (3) in every recorded state (log 0601: 15 of 15 such rows); the
       lava's own effects (fire) are not modelled yet */
    t->terrain = (int8_t)(r->terrain == 14 ? T_WATER : r->terrain);
    gc_set_lava(st, (GcPoint){ r->x, r->y }, r->terrain == 14);
    /* L1: acid that was on the tile stays (corpus 2026-12-22: 3 of 3) */
    t->health = 0;
    /* P9: a pod on a tile that becomes a chasm falls in (tester 2026-11-28:
       a Cataclysm column fell under a pod, the pod stayed in the air; the
       game's Env_Cataclysm does not avoid pods). Measured (G5 matrix,
       tools/interaction_matrix.py): corpus 0601 to 0725, 10 of 10 pods gone
       (8 Cataclysm, 2 Seismic) */
    /* P12: a pod on a tile that becomes water is gone too (corpus 0600 to
       0738: 21 of 21 pod tiles that turned to water, no pod after: dams,
       tidal waves); a building row on a pod's tile: 1 of 1 (log 0732) */
    if (t->terrain == T_HOLE || t->terrain == T_WATER || r->terrain == T_BUILDING)
        t->flags &= (uint16_t)~GC_TILE_POD;
    /* D18d: a building row (iTerrain TERRAIN_BUILDING) makes a building of 2
       health with the building flag (log 0601 Mission_Final runs 009, 084,
       094, 110: road -> "tile 1 2 64" at the plan step) */
    if (r->terrain == T_BUILDING) {
        t->health = 2;
        t->flags |= GC_TILE_BUILDING;
    }
    /* water and chasm end the fire (1 case) and the spawn mark: no Vek
       comes out there (corpus 0601 to 0712: 16 of 16 marked tiles that became
       water or chasm lost the mark; Dam, Tides, Cataclysm, Final_Cave). The
       waiting Vek leaves the spawn list too (tester L4, 2026-11-20: ours still
       emerged on the flooded tile). Whether the game moves it elsewhere: not
       seen. */
    if (t->terrain == T_WATER || r->terrain == T_HOLE) {
        t->flags &= (uint16_t)~(GC_TILE_FIRE | GC_TILE_SPAWNING);
        /* D18f: a chasm keeps no acid and no crack, but the smoke (corpus
           2026-12-23: 8 of 8, 145 of 145, 94 of 94); water keeps acid; D18h:
           water has no crack either (log 1692: 2 of 2) */
        t->flags &= (uint16_t)~GC_TILE_CRACKED;
        if (r->terrain == T_HOLE)
            t->flags &= (uint16_t)~GC_TILE_ACID;
        drop_spawns(st, r->x, r->y);
    }
    /* D18c (M1): new sand: the row's own EFFECT_REMOVE ends the fire and the
       smoke (log 0601 Mission_Terraform: 6 of 6 plain sand). Without it the
       smoke stays on the sand, and a burning tile is burning road, as fire on
       sand (lab probe tilehits 2026-12-25) */
    else if (t->terrain == T_SAND) {
        if (r->fire == EFFECT_REMOVE)
            t->flags &= (uint16_t)~GC_TILE_FIRE;
        if (r->smoke == EFFECT_REMOVE)
            t->flags &= (uint16_t)~GC_TILE_SMOKE;
        /* D18e: on an acid tile the new sand is road with the acid at once, as
           A3 on sand (corpus 2026-12-22, Terraformer rows: 10 of 10) */
        if (t->flags & (GC_TILE_ACID | GC_TILE_FIRE))
            t->terrain = T_ROAD;
    }
    else if (t->flags & (GC_TILE_FIRE | GC_TILE_SPAWNING))
        *unverified = 1;
    if (!p)
        return;
    int grounded = !(p->flags & GC_PAWN_FLYING) || (p->flags & GC_PAWN_FROZEN);
    if (r->terrain == T_HOLE && grounded)
        p->health = 0;
    if ((r->terrain == T_WATER || r->terrain == 14) && grounded && !(p->flags & GC_PAWN_MASSIVE))
        p->health = 0;
    if (r->terrain == 14 && grounded && p->health > 0) {
        *unverified = 1; /* a pawn that lives on new lava: not measured; as L1 */
        catch_fire(st, p, unverified);
    }
    /* a burning pawn that stays in the new water stops burning (1 case: a
       mech); one that flies over it burns on (log 1497, Mission_Dam: 1 of 1) */
    if (r->terrain == T_WATER && grounded && p->health > 0 && (p->flags & GC_PAWN_FIRE)) {
        if (!(p->flags & GC_PAWN_MECH))
            *unverified = 1;
        p->flags &= ~(uint32_t)GC_PAWN_FIRE;
    }
}

static void log_warp(GcState *st, int32_t id, GcPoint from, GcPoint to)
{
    if (st->nwarp >= GC_TELE_MAX)
        return;
    st->warp[st->nwarp].id = id;
    st->warp[st->nwarp].from = from;
    st->warp[st->nwarp++].to = to;
}

/* TP1 (Mission_Teleporter; the game's tooltip: "End movement here to warp to
 * the matching pad. Swap with any present unit"): each live unit in ids that
 * is on a pad and was not there before (was[k]) goes to the matching pad, the
 * unit there (a wreck too) to the first one, both with the effects of a
 * landing. A unit that dies on the pad stays (corpus 0601 to 0817, 57 battles,
 * walks, pushes, leaps and the shooter's recoil). */
void gc_warp(GcState *st, const int32_t *ids, const GcPoint *was, int n)
{
    int unverified = 0, warped = 0;
    int16_t hp0[GC_PAWN_MAX];
    if (st->tele_count == 0)
        return;
    for (int i = 0; i < st->pawn_count; i++)
        hp0[i] = st->pawns[i].health;
    int32_t done[GC_PAWN_MAX];
    int nd = 0;
    for (int k = 0; k < n; k++) {
        GcPawn *p = gc_pawn_find(st, ids[k]);
        int pad = p ? gc_tele_pad(st, p->pos) : -1, seen = 0;
        for (int d = 0; d < nd; d++)
            seen |= done[d] == ids[k];
        if (pad < 0 || seen || p->health <= 0 || (p->flags & GC_PAWN_DEAD) || (p->pos.x == was[k].x && p->pos.y == was[k].y))
            continue;
        GcPoint from = p->pos, to = st->tele[pad ^ 1];
        const GcTile *t = gc_tile_c(st, to);
        if (!t || t->terrain == T_MOUNTAIN || ((t->flags & GC_TILE_BUILDING) && t->health > 0))
            continue; /* not seen: the script puts pads on free ground */
        for (int j = 0; j < st->pawn_count; j++) {
            GcPawn *o = &st->pawns[j];
            if (o != p && o->pos.x == to.x && o->pos.y == to.y) {
                log_warp(st, o->id, to, from);
                enter_tile(st, o, from.x, from.y, &unverified);
                if (nd < GC_PAWN_MAX)
                    done[nd++] = o->id;
            }
        }
        log_warp(st, p->id, from, to);
        enter_tile(st, p, to.x, to.y, &unverified);
        warped = 1;
    }
    if (warped)
        settle(st, hp0, 0, &unverified);
}

int gc_apply_effect(GcState *st, const GcDamage *rows, int count)
{
    int unverified = 0;
    int16_t hp0[GC_PAWN_MAX];
    for (int i = 0; i < st->pawn_count; i++)
        hp0[i] = st->pawns[i].health;
    int32_t ids[GC_PAWN_MAX];
    GcPoint was[GC_PAWN_MAX];
    int n0 = st->tele_count > 0 ? st->pawn_count : 0;
    st->nwarp = 0;
    st->nresist = 0;
    for (int i = 0; i < n0; i++) {
        ids[i] = st->pawns[i].id;
        was[i] = st->pawns[i].pos;
    }
    int power0 = st->power;
    uint8_t skip[256] = { 0 };
    st->fx_at = 0;
    int pushed_row = -1; /* D21: the last row that pushed a unit, and the unit */
    int32_t pushed_id = 0;
    GcTile *mine = NULL; /* I3c */
    GcPoint mine_at = { 0, 0 };
    for (int i = 0; i < count; i++) {
        const GcDamage *r = &rows[i];
        if (i < 256 && skip[i])
            continue;
        if (r->moves) {
            /* M2: a swap (Science_Swap: AddTeleport(p1, p2) then AddTeleport(p2,
               p1)): a move onto a live pawn with the reverse move later in the
               rows moves both at once (tester 2026-12-19: "Teleporter weapon
               does not work": one after the other, the second move took the
               first pawn back) */
            GcPawn *a = gc_in_board(st, r->from) ? live_pawn_at(st, r->from.x, r->from.y, &unverified) : NULL;
            GcPawn *b = gc_in_board(st, r->to) ? live_pawn_at(st, r->to.x, r->to.y, &unverified) : NULL;
            int rev = -1;
            for (int j = i + 1; a && b && a != b && j < count && j < 256 && rev < 0; j++)
                if (rows[j].moves && rows[j].from.x == r->to.x && rows[j].from.y == r->to.y && rows[j].to.x == r->from.x &&
                    rows[j].to.y == r->from.y)
                    rev = j;
            if (rev >= 0) {
                if (a->extra_count > 0 || b->extra_count > 0)
                    unverified = 1;
                enter_tile(st, a, r->to.x, r->to.y, &unverified);
                enter_tile(st, b, r->from.x, r->from.y, &unverified);
                skip[rev] = 1;
                continue;
            }
            /* M2b: a move onto a tile whose unit lives is not done (lab probe
               move_onto 2026-12-23, AddMove: the mover stayed; the goo boss
               on a shielded unit). Other movement rows: CLOSE MODEL */
            if (a && b && a != b && b->health > 0)
                continue;
            /* M2c: nor onto a building that stands: the grid defense or a shield
               saved it from the goo leader (all logs, 2026-12-27: 16 of 16) */
            const GcTile *onto = gc_tile_c(st, r->to);
            if (a && onto && (onto->flags & GC_TILE_BUILDING) && onto->health > 0)
                continue;
            /* I3c: a unit that a row moves onto a freeze mine is frozen after
               the effect's other rows: a leap's own damage comes first and does
               not thaw it (Prime_Leap, logs 1259 and 1335: 3 of 3) */
            GcTile *mt = gc_in_board(st, r->to) ? &st->tiles[r->to.y * st->width + r->to.x] : NULL;
            int late_mine = mt && (mt->flags & GC_TILE_ITEM) && st->item_kind == GC_ITEM_FREEZE && !mine;
            if (late_mine)
                mt->flags &= (uint16_t)~GC_TILE_ITEM;
            move_row(st, r, hp0, &unverified);
            if (late_mine)
                mine = mt, mine_at = r->to;
            continue;
        }
        if (r->x < 0 || r->y < 0 || r->x >= st->width || r->y >= st->height)
            continue; /* rows outside the board (seen: (-1,-1), (8,4)) change nothing */
        if ((r->fire != 0 && r->fire != EFFECT_CREATE) || (r->smoke != 0 && r->smoke != EFFECT_CREATE) ||
            (r->acid != 0 && r->acid != EFFECT_CREATE) || (r->frozen != 0 && r->frozen != EFFECT_CREATE) ||
            (r->shield != 0 && r->shield != EFFECT_CREATE && r->shield != -1))
            unverified = 1; /* removal (EFFECT_REMOVE): no evidence yet */
        st->fx_at = (int16_t)(st->fx_at + (r->soon > 0 ? r->soon - 1 : 20)); /* D15c */
        GcPawn *p = live_pawn_at(st, r->x, r->y, &unverified);
        /* D21: a row at the same instant on the same tile as a row that pushed a
           unit away hits that unit too, and does not push it again
           (Brute_TC_Ricochet with both shots on one unit: VM 2026-12-25, 10 of
           10: two hits, one push, one bump) */
        int again = 0;
        for (int k = i; k > 0 && rows[k].now && !again; k--)
            again = pushed_row == k - 1 && rows[k - 1].x == r->x && rows[k - 1].y == r->y;
        if (again) {
            p = gc_pawn_find(st, pushed_id);
            if (p && p->health <= 0)
                p = NULL;
            pushed_row = i;
        }
        /* D18b (M1): a row with damage sets its terrain after the tile took
           the damage (log 0601 Mission_Terraform: DAMAGE_DEATH rows with
           iTerrain sand left sand, not the ground and smoke of damaged sand:
           8 tiles). Rows without damage: before, as D18 measured. */
        int was_ice = st->tiles[r->y * st->width + r->x].terrain == T_ICE;
        int late_terrain = r->terrain != TERRAIN_NO_CHANGE && r->damage > 0 && r->damage != DAMAGE_ZERO;
        if (r->terrain != TERRAIN_NO_CHANGE && !late_terrain)
            set_terrain(st, r, p, &unverified);
        int damage = r->damage;
        if (damage == DAMAGE_ZERO) {
            /* D9: DAMAGE_ZERO does not damage the tile (a building kept its
             * health, run 10). Its effect on a pawn is not seen. */
            if (p)
                unverified = 1;
            damage = 0;
        }
        GcTile *t = &st->tiles[r->y * st->width + r->x];
        /* P10: damage on a pod tile with no unit on it destroys the pod (tester
           2026-11-29: "attacking the tile with the time pod is supposed to
           destroy it"; corpus 0601 to 0725: 7 of 7 such rows, the pod gone) */
        if (damage > 0 && !p && (t->flags & GC_TILE_POD))
            t->flags &= (uint16_t)~GC_TILE_POD;
        /* V1: Vek Hormones (enemy_ff) on an enemy's weapon damage to an
           enemy; with armor or acid: the order is not measured */
        int ffd = damage;
        if (p && st->enemy_ff_now > 0 && p->team == GC_TEAM_ENEMY && damage > 0 && damage < DAMAGE_ZERO) {
            ffd = damage + st->enemy_ff_now;
            if (p->flags & (GC_PAWN_ARMOR | GC_PAWN_ACID | GC_PAWN_LEADER_ARMOR))
                unverified = 1;
        }
        int pawn_damage = p ? st->blast ? ffd : armor_damage(st, p, ffd, t, hp0, &unverified) : 0;
        /* S10: a shield or ice takes the hit before the armor does, the unit's own or the psion's
           (all logs, 2026-12-27: 1 damage took the shield 9 of 9, the ice 3 of 3) */
        if (p && pawn_damage == 0 && ffd > 0 && p->health > 0 && ((p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN)) || r->shield == EFFECT_CREATE))
            pawn_damage = ffd;
        if (p && !st->blast && pawn_damage < ffd && (p->flags & GC_PAWN_MECH) && (p->flags & GC_PAWN_ARMOR) &&
            !(p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN)) && p->health > 0)
            st->armor_took++;
        /* A1: an acid pawn takes double damage (run 17 case enemy_acid_hit: 1
         * damage killed a 2-health acid Hornet1). Seen once, with 1 damage. */
        if (p && !st->blast && (p->flags & GC_PAWN_ACID) && pawn_damage > 0 && !(p->flags & GC_PAWN_FROZEN)) {
            if (pawn_damage != 1)
                unverified = 1;
            pawn_damage *= 2;
        }
        int burning = (t->flags & GC_TILE_FIRE) != 0;
        /* S9: a row with damage and a shield shields first: the shield takes this
           damage and is gone; a mountain or a building the same (labdiff
           2026-12-25: 11 of 11) */
        int shield_first = r->shield == EFFECT_CREATE && damage > 0 && damage < DAMAGE_ZERO &&
                           (p ? p->health > 0 && pawn_damage > 0 : ((t->flags & GC_TILE_BUILDING) || t->terrain == T_MOUNTAIN) && t->health > 0);
        if (shield_first && p)
            p->flags |= GC_PAWN_SHIELD;
        else if (shield_first)
            t->flags |= GC_TILE_SHIELD;
        /* S1: the hit that thaws a frozen pawn does not reach the tile (run 15:
         * ice under a frozen Snowtank2 kept its 2 health). Seen on ice only. */
        int shield_hit = p && (p->flags & GC_PAWN_SHIELD) && pawn_damage > 0;
        int thaw = (p && (p->flags & GC_PAWN_FROZEN) && pawn_damage > 0) || shield_hit;
        if (pawn_damage >= DAMAGE_DEATH - 1) /* S8; it reaches the tile (lab probe tilehits 2026-12-25: 5 of 5, shield and ice) */
            thaw = shield_hit = 0;
        /* S2: the hit that a shield takes does not reach the tile either (run
         * 21 enemy_shield_hit: the forest under a shielded FireflyBoss stayed
         * forest). */
        if (p)
            hurt_pawn(st, p, pawn_damage, &unverified);
        if (p && p->health <= 0 && !(p->flags & (GC_PAWN_CORPSE | GC_PAWN_MECH)))
            p->hit_dead = 1, p->hit_at = st->fx_at; /* D15b */
        /* H1 (M1, tester: "unable to repair"): negative damage heals a live pawn up
           to its max health (Skill_Repair: SpaceDamage(p, -1); log 0500s/0600s:
           3 recorded repairs of a damaged mech gave +1). Its fire and acid go
           (EFFECT_REMOVE, the repair rows), and the tile's fire too (2026-11-28:
           corpus 0601, 0702, 0707, 0712 and held-out 0723, a repair on a
           burning tile: the tile put out 38 of 38; was "the tile keeps its
           own", not measured). */
        /* H4: a healing row revives a wreck: -1 gives 1 health, -10 the full
           health; acid and ice go, it flies again, and it burns if its tile
           does (lab 2026-12-23 `revive`: JetMech, RocketMech, PulseMech) */
        for (int i = 0; !p && damage < 0 && t->terrain != T_HOLE && i < st->pawn_count; i++) {
            GcPawn *w = &st->pawns[i];
            if (!(w->flags & GC_PAWN_MECH) || !(w->flags & GC_PAWN_DEAD) || w->pos.x != r->x || w->pos.y != r->y)
                continue;
            int cap = gc_health_cap(st, w);
            w->health = (int16_t)(-damage < cap || cap <= 0 ? -damage : cap);
            w->flags &= ~(uint32_t)(GC_PAWN_DEAD | GC_PAWN_ACID | GC_PAWN_FROZEN | GC_PAWN_FIRE);
            if (w->wreck_flies)
                w->flags |= GC_PAWN_FLYING;
            w->wreck_flies = 0;
            t->flags &= (uint16_t)~GC_TILE_FROZEN;
            if ((t->flags & GC_TILE_FIRE) && r->fire != EFFECT_REMOVE)
                catch_fire(st, w, &unverified);
            break;
        }
        /* Z12b: a hit thaws a frozen wreck and its tile (log 1407: 1 of 1;
           lab probe tilehits 2026-12-25) */
        for (int i = 0; !p && damage > 0 && damage < DAMAGE_ZERO && i < st->pawn_count; i++) {
            GcPawn *w = &st->pawns[i];
            if (!(w->flags & GC_PAWN_MECH) || !(w->flags & GC_PAWN_DEAD) || !(w->flags & GC_PAWN_FROZEN) ||
                w->pos.x != r->x || w->pos.y != r->y)
                continue;
            w->flags &= ~(uint32_t)GC_PAWN_FROZEN;
            t->flags &= (uint16_t)~GC_TILE_FROZEN;
        }
        if (p && damage < 0 && damage != DAMAGE_ZERO && p->health > 0) {
            /* only up to a known max health; without one, no change (log 0601
               Mission_Survive: a DoubletankMech at full health stayed at 2) */
            if (p->max_health > 0) {
                int hp = p->health - damage, cap = p->flags & GC_PAWN_MECH ? gc_health_cap(st, p) : p->max_health;
                p->health = (int16_t)(hp < cap ? hp : cap > p->health ? cap : p->health);
            } else
                unverified = 1;
            p->mites = 0; /* N1 */
            /* H3: ice and acid go, at full health too; fire: below */
            if (p->flags & GC_PAWN_FROZEN)
                st->tiles[p->pos.y * st->width + p->pos.x].flags &= (uint16_t)~GC_TILE_FROZEN;
            p->flags &= ~(uint32_t)(GC_PAWN_ACID | GC_PAWN_FROZEN);
        }
        if (p && r->fire == EFFECT_REMOVE && (!gc_is_lava(st, p->pos) || (p->flags & GC_PAWN_FLYING)))
            p->flags &= ~(uint32_t)GC_PAWN_FIRE;
        if (r->fire == EFFECT_REMOVE)
            t->flags &= (uint16_t)~GC_TILE_FIRE;
        if (p && r->acid == EFFECT_REMOVE)
            p->flags &= ~(uint32_t)GC_PAWN_ACID;

        /* I2: damage on a mine tile with no pawn uses the mine (log 0581 Mines:
         * a HornetAtk1 hit on an empty mine tile; the mine was gone after it);
         * a freeze mine too (corpus 2026-12-22: 14 of 14 mines, 16 of 16
         * freeze mines; rows without damage leave it: 25 of 30, on the 5
         * others something landed). A repair platform stays (lab probe
         * platform_hit 2026-12-23: damage 1, 3, twice 1: 3 of 3; log 1414) */
        if (!p && damage > 0 && (t->flags & GC_TILE_ITEM) && st->item_kind != GC_ITEM_UNKNOWN && st->item_kind != GC_ITEM_REPAIR)
            item_gone(st, t);
        /* PV1b: a shield takes the hit before the grid defense (log 0601 run
           109: the Digger's 2 damage on the building that Auto-Shields had
           shielded, marked as resisted by the converter; the next hit
           destroyed the building) */
        int dome = (t->flags & (GC_TILE_BUILDING | GC_TILE_SHIELD)) == (GC_TILE_BUILDING | GC_TILE_SHIELD);
        /* G1c: DAMAGE_DEATH too (lab 2026-12-25: 7 of 48 buildings of 1 health
           stayed; weapdiff 1500, case 41) */
        int roll = damage > 0 && damage != DAMAGE_ZERO && grid_roll(st, t);
        if ((r->resisted || roll) && !dome && (t->flags & GC_TILE_BUILDING)) {
            resisted(st, t);
        } else if (!thaw)
            hurt_tile(st, t, damage, &unverified);
        else if (shield_hit ? t->terrain != T_FOREST && t->terrain != T_ROAD
                            : t->terrain != T_ICE && t->terrain != T_ROAD && t->terrain != T_RUBBLE && t->terrain != T_WATER)
            unverified = 1;
        if (late_terrain)
            set_terrain(st, r, p && p->health > 0 ? p : NULL, &unverified);
        /* D17: a ground pawn on a tile that just became a chasm falls (D10) */
        /* D17b: one that the same row pushes gets off it first (corpus
           2026-12-23: 16 units lived beside their new chasm); a blocked push
           leaves it there: below, after the push */
        int off = r->push >= 0 && r->push < DIR_NONE;
        /* D17c: a later row that moves it off its tile saves it too (Kick Back
           from cracked ground: its own hit opens the chasm, then it charges
           away; log 1495) */
        int jumps = 0;
        for (int k = i + 1; p && !jumps && k < count; k++)
            jumps = rows[k].moves && rows[k].from.x == p->pos.x && rows[k].from.y == p->pos.y;
        if (p && !off && !again && !jumps && p->health > 0 && t->terrain == T_HOLE && !(p->flags & GC_PAWN_FLYING))
            p->health = 0;
        if (r->crack == EFFECT_CREATE)
            crack_tile(st, t, &unverified);
        uint64_t bit = (uint64_t)1 << (r->y * GC_BOARD_MAX + r->x); /* Z10: the snow ground */
        if (r->fire == EFFECT_CREATE || (t->flags & GC_TILE_FIRE))
            st->snow &= ~bit;
        if (r->frozen == EFFECT_CREATE && t->terrain != T_WATER && t->terrain != T_ICE && t->terrain != T_HOLE)
            st->snow |= bit;
        /* G2: the grid defense resists ice too (corpus 2026-12-23, snow storms:
           12 of 84 living buildings stayed free, 14 %; log 0124: 6 of 28), but
           not the ice of another source (lab probe ice_buildings 2026-12-23: 96
           of 96 froze, corpus 9 of 9) */
        GcDamage no_ice;
        const GcDamage *rs = r;
        if (r->frozen == EFFECT_CREATE && damage == 0 && !dome && !p && (t->flags & GC_TILE_BUILDING) && t->health > 0 && !(t->flags & GC_TILE_FROZEN) &&
            (r->resisted || (st->env_now && st->grid_defense > 0 && (int)gc_rng_below(&st->rng, 100) < st->grid_defense))) {
            no_ice = *r;
            no_ice.frozen = 0;
            rs = &no_ice;
        }
        GcDamage no_shield;
        if (shield_first) {
            no_shield = *rs;
            no_shield.shield = 0;
            rs = &no_shield;
        }
        if (r->fire == EFFECT_REMOVE) { /* F7: also the fire of the forest that this row hit (labdiff: 2 of 2) */
            t->flags &= (uint16_t)~GC_TILE_FIRE;
            if (p && (!gc_is_lava(st, p->pos) || (p->flags & GC_PAWN_FLYING))) /* lava sets it on fire again */
                p->flags &= ~(uint32_t)GC_PAWN_FIRE;
        }
        if (r->smoke == EFFECT_REMOVE) /* Z14: the smoke of the sand that this row hit too (labdiff: 2 of 2) */
            t->flags &= (uint16_t)~GC_TILE_SMOKE;
        apply_status(st, rs, t, p, &unverified);
        /* H3: each healing row takes the unit's acid, fire and ice, the acid of
           the same row too; a burning tile sets it on fire again (labdiff
           2026-12-25; lab 2026-12-23 `healrow`, `healfire`: on burning tiles) */
        if (p && damage < 0 && damage != DAMAGE_ZERO && p->health > 0) {
            int in_lava = gc_is_lava(st, p->pos) && !(p->flags & GC_PAWN_FLYING);
            int lit = (p->flags & GC_PAWN_FIRE) && !(p->flags & GC_PAWN_SHIELD) && ((t->flags & GC_TILE_FIRE) || r->fire == EFFECT_CREATE || in_lava);
            p->flags &= ~(uint32_t)(GC_PAWN_ACID | (lit ? 0 : GC_PAWN_FIRE));
        }
        if (r->item) { /* M1: a mine placed by the row (Snowmine bots: Freeze_Mine) */
            t->flags |= GC_TILE_ITEM;
            if (st->item_kind == GC_ITEM_UNKNOWN)
                st->item_kind = r->item;
            else if (st->item_kind != r->item)
                unverified = 1; /* two kinds of item in one mission: not seen */
        }
        /* M4c: also when the row then pushes it off its forest (log 0769,
           BeetleAtk1: 1 of 1) */
        if (p && (p->flags & GC_PAWN_FIRE_ABSORB) && !burning && (t->flags & GC_TILE_FIRE)) {
            t->flags &= (uint16_t)~GC_TILE_FIRE;
            p->boosted = 1;
        }
        /* F5 (M1): a pawn on a tile that this row sets on fire burns even when
           the row pushes it away (log 0601: 14 of 14 pushed pawns that are not
           fire immune; the 2 others were InfernoMechs with Flame Shielding) */
        if (p && p->health > 0 && r->fire == EFFECT_CREATE && r->push >= 0 && r->push < DIR_NONE &&
            (t->flags & GC_TILE_FIRE) && !(p->flags & (GC_PAWN_FIRE | GC_PAWN_FIRE_IMMUNE)))
            catch_fire(st, p, &unverified);
        /* D7: a pawn that this damage killed is still pushed (its bump hurts what it hits). */
        if (p && !again && r->push >= 0 && r->push < DIR_NONE) {
            pushed_row = i;
            pushed_id = p->id;
            push_pawn(st, p, r->push, &unverified);
        }
        else if (!p && !again && r->push >= 0 && r->push < DIR_NONE)
            push_wreck(st, r->x, r->y, r->push, &unverified);
        else if (r->push == DIR_FLIP) {
            /* M3: DIR_FLIP (6; Prime_ShieldBash "Flip = true"): the pawn's queued
               attack turns around (tester 2026-12-19: the preview did not show
               the Vek change direction; its text: "flipping its attack
               direction"). Lab probe flip 2026-12-25, on the screen: 3 of 3
               attacks turned to the opposite side, a second flip turned them
               back. A pawn without one: no change. */
            if (p && p->health > 0 && (p->flags & GC_PAWN_QUEUED)) {
                p->queue_dir.x = (int8_t)-p->queue_dir.x;
                p->queue_dir.y = (int8_t)-p->queue_dir.y;
            }
        } else if (r->push != DIR_NONE && !(r->push >= 0 && r->push < DIR_NONE))
            unverified = 1;
        /* F2: a pawn that is still on a tile that started to burn (a damaged
         * forest, D5, or a fire row) catches fire, flyers too (runs 6, 10, 13,
         * 14: five pawns). A pawn pushed off a damaged forest does not (runs 5,
         * 6, 10, 11: five pawns); it burns only if it lands on fire (F1). */
        /* F2b: nor does one that jumps off it later in the same effect
           (Brute_KickBack on its own forest, log 0815: 1 of 1) */
        int leaves = 0;
        for (int k = i + 1; k < count && r->fire != EFFECT_CREATE; k++)
            leaves |= rows[k].moves && rows[k].from.x == r->x && rows[k].from.y == r->y && (rows[k].to.x != r->x || rows[k].to.y != r->y);
        if (p && p->health > 0 && !burning && !leaves && (t->flags & GC_TILE_FIRE) && p->pos.x == r->x && p->pos.y == r->y)
            catch_fire(st, p, &unverified);
        /* F4c: the water puts out a unit that still stands in it (labdiff
           2026-12-25: 5 of 5); one that the row pushes out of it burns on
           (corpus: 6 of 6, Science_RainingFire and Prime_Flamethrower on ice) */
        if (p && r->fire == EFFECT_CREATE && p->pos.x == r->x && p->pos.y == r->y && t->terrain == T_WATER && !gc_is_lava(st, p->pos) &&
            (!(p->flags & GC_PAWN_FLYING) || (p->flags & GC_PAWN_FROZEN)))
            p->flags &= ~(uint32_t)GC_PAWN_FIRE;
        if (p && p->pos.x == r->x && p->pos.y == r->y) {
            drown_on(t, was_ice, p);
            if (off && !jumps && p->health > 0 && t->terrain == T_HOLE && !(p->flags & GC_PAWN_FLYING))
                p->health = 0; /* D17b */
        }
    }
    for (int i = 0; mine && i < st->pawn_count; i++) /* I3c */
        if (st->pawns[i].health > 0 && !(st->pawns[i].flags & GC_PAWN_DEAD) && gc_pawn_covers(&st->pawns[i], mine_at)) {
            st->pawns[i].flags = (st->pawns[i].flags & ~(uint32_t)GC_PAWN_FIRE) | GC_PAWN_FROZEN; /* Z2b: ice ends its fire (corpus 2026-12-23: 5 of 5) */
            mine->flags |= GC_TILE_FROZEN;
            break;
        }
    settle(st, hp0, 1, &unverified);
    gc_warp(st, ids, was, n0); /* TP1 */
    gc_shed_mites(st);
    /* PV2: Critical Shields: when the grid power falls to 1, each standing
       building gets a shield, each time (lab 2026-12-22: 2 -> 1, twice). That
       the rows of the same effect still hit is not measured. */
    if ((st->squad & GC_SQ_CRIT_SHIELD) && power0 > 1 && st->power == 1)
        for (int i = 0; i < st->width * st->height; i++)
            if ((st->tiles[i].flags & GC_TILE_BUILDING) && st->tiles[i].health > 0)
                st->tiles[i].flags |= GC_TILE_SHIELD;
    return unverified ? GC_FX_UNVERIFIED : GC_FX_OK;
}

/* PV7: Void Shocker: an enemy whose queued attack took no health from a unit
 * or a building loses void_shock (lab 2026-12-22: a shot at ice, a hit on a
 * shielded building and one that the grid resisted: 3 of 3; an attack that
 * hurt a mech: no shock). Armor (the armor psion lived) and acid do not
 * change it. before: the state before the attack. */
int gc_void_shock(GcState *st, const GcState *before, int32_t id)
{
    GcPawn *a = gc_pawn_find(st, id);
    if (st->void_shock <= 0 || !a || a->team != GC_TEAM_ENEMY || a->health <= 0 || (a->flags & GC_PAWN_DEAD))
        return 0;
    for (int i = 0; i < before->pawn_count; i++) {
        const GcPawn *o = &before->pawns[i], *n = gc_pawn_find(st, o->id);
        if (o->health > 0 && (!n || n->health < o->health))
            return 0;
    }
    for (int i = 0; i < st->width * st->height; i++)
        if ((before->tiles[i].flags & GC_TILE_BUILDING) && st->tiles[i].health < before->tiles[i].health)
            return 0;
    int unverified = 0;
    int16_t hp0[GC_PAWN_MAX];
    for (int i = 0; i < st->pawn_count; i++)
        hp0[i] = st->pawns[i].health;
    st->shock_n++;
    st->shocked = id;
    hurt_pawn(st, a, st->void_shock, &unverified);
    settle(st, hp0, 1, &unverified);
    return 1;
}

/* T9 (G3): when the player ends the turn, each burning pawn on the board loses
 * 1 health (logs 0095 to 0099). Acid does not double it (2 of 2). */
int gc_burn(GcState *st)
{
    int unverified = 0;
    int16_t hp0[GC_PAWN_MAX];
    for (int i = 0; i < st->pawn_count; i++)
        hp0[i] = st->pawns[i].health;
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (!(p->flags & GC_PAWN_FIRE) || p->health <= 0 || !gc_in_board(st, p->pos))
            continue;
        if (gc_psion_bonus(st, GC_PSION_FIRE, p)) /* PN1: it burns on, without damage */
            continue;
        if (p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN))
            unverified = 1; /* not seen */
        p->health = (int16_t)(p->health - 1);
        p->mites = 0;
        if (p->health <= 0) /* a mech destroyed by fire is no longer burning (3 of 3) */
            p->flags &= ~(uint32_t)GC_PAWN_FIRE;
    }
    settle(st, hp0, 1, &unverified); /* B1c: a burning Burrower goes down (3 of 3) */
    return unverified ? GC_FX_UNVERIFIED : GC_FX_OK;
}

/* T13: the Psion Tyrant (Leader = LEADER_TENTACLE, Jelly_Lava1): at End Turn
 * each live unit of the player's team loses 1, mechs, deployed units and
 * neutral ones (corpus, 232 battles: 303 mechs and 63 BigBombs at -1). Own
 * armor stops it (9 of 9), a shield takes it (2 of 2), ice on the unit
 * breaks instead, acid does not double it; forest, sand and ice under a unit
 * stay as they are (VM lab 2026-12-22, one unit each). */
int gc_tyrant_hit(GcState *st)
{
    int unverified = 0;
    int16_t hp0[GC_PAWN_MAX];
    for (int i = 0; i < st->pawn_count; i++)
        hp0[i] = st->pawns[i].health;
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (p->team != GC_TEAM_PLAYER || p->health <= 0 || (p->flags & GC_PAWN_DEAD) || !gc_in_board(st, p->pos))
            continue;
        /* S10: a shield or ice takes it before the armor (log 1813: 1 of 1) */
        int n = p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN) ? 1 : armor_damage(st, p, 1, &st->tiles[p->pos.y * st->width + p->pos.x], NULL, &unverified);
        hurt_pawn(st, p, n, &unverified);
    }
    settle(st, hp0, 0, &unverified);
    return unverified ? GC_FX_UNVERIFIED : GC_FX_OK;
}

/* V2: Storm Generator (smoke_damage): each live enemy on a smoke tile takes
 * smoke_damage at End Turn, after the fire and before the regeneration and
 * the environment (until 2026-12-23 ours came after the environment: the log
 * can write the state after End Turn before any of them). */
int gc_storm(GcState *st)
{
    int unverified = 0;
    int16_t hp0[GC_PAWN_MAX];
    for (int i = 0; i < st->pawn_count; i++)
        hp0[i] = st->pawns[i].health;
    /* a shield or ice: as a hit, not seen */
    for (int i = 0; st->smoke_damage > 0 && i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (p->team != GC_TEAM_ENEMY || p->health <= 0 || (p->flags & GC_PAWN_DEAD) || !gc_in_board(st, p->pos))
            continue;
        if (!(st->tiles[p->pos.y * st->width + p->pos.x].flags & GC_TILE_SMOKE))
            continue;
        if (p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN))
            unverified = 1;
        if (!(p->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN)))
            st->smoke_hurt = (int16_t)(st->smoke_hurt + st->smoke_damage);
        hurt_pawn(st, p, st->smoke_damage, &unverified);
    }
    settle(st, hp0, 0, &unverified);
    return unverified ? GC_FX_UNVERIFIED : GC_FX_OK;
}

/* T10 (G3): at the start of an enemy turn, each live pawn on a marked spawn
 * tile loses 1 health, and the tile stays marked (logs 0099 to 0101: 57 of 58
 * pawns, mechs and Vek, flyers too; 21 of them died). */
int gc_block_spawns(GcState *st)
{
    int unverified = 0;
    int16_t hp0[GC_PAWN_MAX];
    for (int i = 0; i < st->pawn_count; i++)
        hp0[i] = st->pawns[i].health;
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        const GcTile *t = gc_in_board(st, p->pos) ? &st->tiles[p->pos.y * st->width + p->pos.x] : NULL;
        if (!t || !(t->flags & GC_TILE_SPAWNING) || p->health <= 0 || (p->flags & GC_PAWN_DEAD))
            continue;
        /* T10c: the spawn stays blocked this turn even
           when the hit kills the pawn (replay corpus: 827 of 832 pawns that
           died on a marked tile at an enemy turn start, psions 81 of 84; no
           Vek emerged there before the next player turn) */
        for (int k = 0; k < st->spawn_count; k++)
            if (st->spawns[k].pos.x == p->pos.x && st->spawns[k].pos.y == p->pos.y)
                st->spawns[k].blocked = 1;
        /* PV3: Stabilizers: the Vek stays blocked and the mech takes no damage
           (lab 2026-12-22: 2 of 2) */
        if ((st->squad & GC_SQ_NO_BLOCK_HIT) && (p->flags & GC_PAWN_MECH))
            continue;
        /* T10b: a shield takes the blocked Vek's hit and is gone; the health
           stays (log 0601, run 048: a shielded PunchMech on a marked tile kept
           3 health, flags 577 -> 576); the acid or fire of its tile comes to it,
           as with each hit that breaks a shield (S2; logs 1778, 1807: 2 of 2) */
        if (p->flags & GC_PAWN_SHIELD) {
            hurt_pawn(st, p, 1, &unverified);
            continue;
        }
        /* T10e: a frozen unit thaws and keeps its health, as any hit does
           (S1); its tile loses the frozen flag (logs 1259, 1283: 3 of 3) */
        if (p->flags & GC_PAWN_FROZEN) {
            p->flags &= ~(uint32_t)GC_PAWN_FROZEN;
            st->tiles[p->pos.y * st->width + p->pos.x].flags &= (uint16_t)~GC_TILE_FROZEN;
            continue;
        }
        if (p->flags & (GC_PAWN_ARMOR | GC_PAWN_LEADER_ARMOR) || p->extra_count)
            unverified = 1; /* not seen */
        /* T10f: Force Amp: a Vek loses 2, a mech 1 (corpus, squads with
           Passive_ForceAmp: 3 of 3 Vek that lived, 9 of 9 mechs) */
        p->health = (int16_t)(p->health - (p->team == GC_TEAM_ENEMY ? bump_damage(st, p, &unverified) : 1));
        p->mites = 0; /* N1: health lost */
    }
    settle(st, hp0, 0, &unverified);
    return unverified ? GC_FX_UNVERIFIED : GC_FX_OK;
}
