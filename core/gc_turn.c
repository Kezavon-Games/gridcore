/* gridcore core: the inputs of a mission and the rules between actions (G3).
 * Evidence: docs/research/rules.md, "Turns" (rules T1 to T5). */
#include "gc_turn.h"

#include <stdio.h>
#include <string.h>

int gc_deploy(GcState *st, int32_t id, GcPoint p)
{
    GcPawn *pawn = gc_pawn_find(st, id);
    if (!pawn || !gc_in_board(st, p))
        return GC_TURN_BAD_INPUT;
    for (int i = 0; i < st->pawn_count; i++) { /* the mech that stands there takes the old place, also off the board (logs 1387: 2 of 2) */
        GcPawn *o = &st->pawns[i];
        if (o != pawn && (o->flags & GC_PAWN_MECH) && o->pos.x == p.x && o->pos.y == p.y)
            o->pos = pawn->pos;
    }
    pawn->pos = p;
    return GC_TURN_OK;
}

/* T4: a pawn becomes active at its team's turn start unless it is dead or
 * neutral. */
static int can_activate(const GcPawn *p)
{
    return !(p->flags & (GC_PAWN_DEAD | GC_PAWN_NEUTRAL | GC_PAWN_UNPOWERED)) && p->health > 0 && p->psion != GC_PSION_INERT;
}

/* T1: when the player confirms the deployment, the mechs are no longer
 * active. The enemy turn 0 starts after it (and after a time pod lands). */
int gc_end_deployment(GcState *st)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].flags & GC_PAWN_MECH)
            st->pawns[i].flags &= ~(uint32_t)GC_PAWN_ACTIVE;
    return GC_TURN_OK;
}

int gc_arrive_item(GcState *st, int32_t id)
{
    GcPawn *pawn = gc_pawn_find(st, id);
    GcTile *t = pawn ? gc_tile(st, pawn->pos) : NULL;
    /* P11: a live unit made on a pod's tile ends the pod (corpus 0600 to
       0738: a Wall 9 of 9, a thrown rock 1 of 1; tester 2026-12-08: "various
       actions that should destroy the time pod") */
    if (t && pawn->health > 0)
        t->flags &= ~(uint32_t)GC_TILE_POD;
    if (!t || !(t->flags & GC_TILE_ITEM) || pawn->health <= 0)
        return 0;
    GcPoint p = pawn->pos;
    if (st->item_kind == GC_ITEM_DEATH) {
        t->flags &= ~(uint32_t)GC_TILE_ITEM;
        GcDamage death = { p.x, p.y, 1000 /* DAMAGE_DEATH */, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 };
        gc_apply_effect(st, &death, 1);
        return 1;
    }
    if (st->item_kind == GC_ITEM_FREEZE) {
        pawn->flags = (pawn->flags & ~(uint32_t)GC_PAWN_FIRE) | GC_PAWN_FROZEN; /* Z2b: ice ends its fire (corpus 2026-12-23: 5 of 5) */
        t->flags = (uint16_t)((t->flags & ~GC_TILE_ITEM) | GC_TILE_FROZEN);
        return 1;
    }
    if (st->item_kind == GC_ITEM_REPAIR) {
        gc_use_platform(st, pawn, t);
        return 1;
    }
    return 0;
}

/* T2: a move after a Sidestep attack ends the mech's turn.
 * T8: the tile where a move ends: a time pod there is gone; fire sets the
 * pawn on fire (not a fire-immune mech); acid goes from the tile to the pawn,
 * but water keeps its acid and gives it only to a pawn in the water. */
static int move_end(GcState *st, int32_t id, GcPoint p)
{
    GcPawn *pawn = gc_pawn_find(st, id);
    GcTile *t = gc_tile(st, p);
    if (!pawn || !t)
        return GC_TURN_BAD_INPUT;
    pawn->pos = p;
    if (pawn->flags & GC_PAWN_ATTACKED)
        pawn->flags &= ~(uint32_t)(GC_PAWN_ACTIVE | GC_PAWN_ATTACKED);
    gc_heal_smoke(st, pawn); /* PV4 */
    t->flags &= ~(uint32_t)GC_TILE_POD;
    gc_secret_step(st, pawn);
    /* I1: a pawn that ends its move on a mine dies (DAMAGE_DEATH, items.lua)
     * and the mine is used (log 0560 Mines: a Jelly_Regen1 moved onto a mine
     * and left the board; enemies do not avoid mines, gs_board.c) */
    /* I1b (was: a jumper is safe): a Leaper's landing sets it off too; the
       log shows it alive on the mine for one state, then both are gone
       (corpus 2026-12-23: 10 of 10) */
    if ((t->flags & GC_TILE_ITEM) && st->item_kind == GC_ITEM_DEATH) {
        t->flags &= ~(uint32_t)GC_TILE_ITEM;
        GcDamage death = { p.x, p.y, 1000 /* DAMAGE_DEATH */, 4, 0, 0, 0, 0, 0, 10, 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 };
        gc_apply_effect(st, &death, 1);
        return GC_TURN_OK;
    }
    /* I3 (M1): a pawn that ends its move on a freeze mine is frozen, the mine
     * is used and the tile gets the frozen flag (log 0601, Mission_BotDefense
     * and Mission_FreezeMines: the tile has flag 8 and no item after the move) */
    if ((t->flags & GC_TILE_ITEM) && st->item_kind == GC_ITEM_FREEZE && pawn->health > 0) {
        pawn->flags = (pawn->flags & ~(uint32_t)GC_PAWN_FIRE) | GC_PAWN_FROZEN; /* Z2b: ice ends its fire (corpus 2026-12-23: 5 of 5) */
        t->flags = (uint16_t)((t->flags & ~GC_TILE_ITEM) | GC_TILE_FROZEN);
        return GC_TURN_OK;
    }
    if ((t->flags & GC_TILE_ITEM) && st->item_kind == GC_ITEM_REPAIR && pawn->health > 0)
        gc_use_platform(st, pawn, t); /* I4 */
    /* M2: a move onto a burning tile sets the pawn on fire, except through a
       shield (the shield stays; log 0601 runs 009, 094, 103: shielded mechs
       moved onto fire, flags 609 kept; as S4 for fire rows) */
    /* M4: with the squad passive (GC_PAWN_FIRE_ABSORB) the mech puts the
       burning tile out and stays as it is (6 of 6, log 0601) */
    if ((t->flags & GC_TILE_FIRE) && (pawn->flags & GC_PAWN_FIRE_ABSORB)) {
        t->flags &= ~(uint32_t)GC_TILE_FIRE;
        pawn->boosted = 1;
    }
    if ((t->flags & GC_TILE_FIRE) && !(pawn->flags & (GC_PAWN_FIRE_IMMUNE | GC_PAWN_SHIELD)))
        pawn->flags |= GC_PAWN_FIRE;
    gc_burn_forest(st, pawn); /* F8, F9 */
    /* M3: a burning ground pawn that moves into water is no longer on fire
       (log 0601 run 023: a burning PunchMech moved into water, fire flag
       gone). Seen once. */
    int swims = t->terrain == 3 /* TERRAIN_WATER */ && !(pawn->flags & GC_PAWN_FLYING);
    /* L1: lava sets it on fire instead (corpus 2026-12-22, final battles) */
    if (swims && gc_is_lava(st, p)) {
        if (pawn->flags & GC_PAWN_FIRE_ABSORB)
            pawn->boosted = 1; /* as M4 */
        else if (!(pawn->flags & (GC_PAWN_FIRE_IMMUNE | GC_PAWN_SHIELD)))
            pawn->flags |= GC_PAWN_FIRE;
        return GC_TURN_OK; /* it takes no acid there */
    }
    if (swims)
        pawn->flags &= ~(uint32_t)GC_PAWN_FIRE;
    /* M5: a shield keeps the acid of the tile off the pawn; the tile keeps
       it (log 0601 run 047: a shielded PunchMech moved onto acid, flags 609
       kept, the tile still 4); as M2 for fire */
    if (swims && (pawn->flags & GC_PAWN_ACID))
        t->flags |= GC_TILE_ACID; /* A4c: an acid walker makes the water acid (corpus 2026-12-22: 9 of 10) */
    if ((t->flags & GC_TILE_ACID) && !(pawn->flags & GC_PAWN_SHIELD) && !pawn->no_acid) {
        if (swims) {
            pawn->flags |= GC_PAWN_ACID;
        } else if (t->terrain != 3 && t->terrain != 5 /* ice keeps its acid (corpus 2026-12-22: 2 of 2), as A4 */) {
            pawn->flags |= GC_PAWN_ACID;
            t->flags &= ~(uint32_t)GC_TILE_ACID;
        }
    }
    return GC_TURN_OK;
}

int gc_move_end(GcState *st, int32_t id, GcPoint p)
{
    const GcPawn *pawn = gc_pawn_find(st, id);
    GcPoint was = pawn ? pawn->pos : p;
    st->nwarp = 0;
    st->nresist = 0;
    int rc = move_end(st, id, p);
    if (rc == GC_TURN_OK)
        gc_warp(st, &id, &was, 1); /* TP1 */
    gc_shed_mites(st);
    return rc;
}

/* L1g: each Vek that drowns in the flood of a broken dam is a kill of the mech
 * that broke it: +1 health (corpus 2026-12-23: 5 of 5 dams with drowned Vek, 5
 * of 5 without: no heal). A mech at 0 health: not seen, no change. */
int gc_mission_effect(GcState *st, const GcDamage *rows, int count)
{
    int flood = 0, before = 0, after = 0;
    GcPawn *me = st->last_attacker > 0 ? gc_pawn_find(st, st->last_attacker - 1) : NULL;
    for (int i = 0; i < count; i++)
        flood |= rows[i].terrain == 3;
    int32_t id = me ? me->id : -1;
    int heals = me && flood && st->team == GC_TEAM_PLAYER && (me->flags & GC_PAWN_LEECH) && me->health > 0;
    st->last_attacker = 0;
    for (int i = 0; i < st->pawn_count; i++)
        before += st->pawns[i].team == GC_TEAM_ENEMY && st->pawns[i].health > 0;
    st->env_now = 1; /* G2 */
    int rc = gc_apply_effect(st, rows, count);
    st->env_now = 0;
    if (!heals || !(me = gc_pawn_find(st, id)) || me->health <= 0)
        return rc;
    for (int i = 0; i < st->pawn_count; i++)
        after += st->pawns[i].team == GC_TEAM_ENEMY && st->pawns[i].health > 0;
    int up = (before - after) * (st->leech_heal > 1 ? st->leech_heal : 1);
    if (up > me->max_health - me->health)
        up = me->max_health - me->health;
    if (up > 0)
        me->health = (int16_t)(me->health + up);
    return rc;
}

/* Boost: +1 on each damage row (not the special amounts DAMAGE_ZERO 500 and
   DAMAGE_DEATH 1000), then the Boost goes. PN3: the Raging Psion's Boost
   serves each attack of the other Vek, queued ones too (turndiff 2026-12-25);
   it is not used up */
static const GcDamage *gc_boost_rows(GcState *st, int32_t id, const GcDamage *rows, int count)
{
    static GcDamage boosted[256];
    GcPawn *me = gc_pawn_find(st, id);
    if (!me || (!me->boosted && !gc_psion_bonus(st, GC_PSION_BOOST, me)) || count <= 0 || count > 256)
        return rows;
    for (int i = 0; i < count; i++) {
        boosted[i] = rows[i];
        if (boosted[i].damage > 0 && boosted[i].damage < 500)
            boosted[i].damage = (int16_t)(boosted[i].damage + 1);
        else if (boosted[i].damage < 0) /* BO2: a repair heals 1 more (corpus 2026-12-23: 14 of 14 boosted repairs heal 2) */
            boosted[i].damage = (int16_t)(boosted[i].damage - 1);
    }
    me->boosted = 0;
    return boosted;
}

/* T2: an attack ends the mech's turn, except with the pilot skill Sidestep. */
static int mech_attack(GcState *st, int32_t id, const GcDamage *rows, int count)
{
    if (!gc_pawn_find(st, id))
        return GC_TURN_BAD_INPUT;
    int32_t live[GC_PAWN_MAX];
    int nlive = 0;
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].team == GC_TEAM_ENEMY && st->pawns[i].health > 0 && !(st->pawns[i].flags & GC_PAWN_DEAD))
            live[nlive++] = st->pawns[i].id;
    /* H2: a repair from a water or smoke tile does nothing; the action is
       spent (corpus 0601 to 0725, damaged mechs repairing: water 0 of 37
       healed, smoke 0 of 11, other tiles 920 of 934). Other weapons from
       there: no case (the bot never fires from them). */
    {
        const GcPawn *a = gc_pawn_find(st, id);
        const GcTile *at = a ? gc_tile_c(st, a->pos) : NULL;
        int repair = 0;
        for (int i = 0; i < count; i++)
            repair |= rows[i].damage < 0 && rows[i].x == (a ? a->pos.x : -9) && rows[i].y == (a ? a->pos.y : -9);
        if (repair && at && ((at->flags & GC_TILE_SMOKE) || (at->terrain == 3 && !(a->flags & GC_PAWN_FLYING)))) {
            GcPawn *w = gc_pawn_find(st, id);
            w->flags &= ~(uint32_t)GC_PAWN_ACTIVE;
            return GC_FX_OK;
        }
    }
    rows = gc_boost_rows(st, id, rows, count);
    const GcPawn *me = gc_pawn_find(st, id);
    int alive_before = me && me->health > 0 && !(me->flags & GC_PAWN_DEAD);
    /* a wreck loses it (D19); a revive gets it back. Its old fire stays out
       (D19b; corpus 2026-12-22: 13 of 15 burning mechs came back without it) */
    uint32_t fly_before = me ? me->flags & GC_PAWN_FLYING : 0;
    st->psion_kills = 0;
    st->leeched = 0;
    int rc = gc_apply_effect(st, rows, count);
    GcPawn *pawn = gc_pawn_find(st, id); /* the effect can move or remove pawns */
    /* L1b: a leech mech that its own attack brought to 0 (the Unstable
       Cannon's self-damage) and that killed with it comes back at 1: the
       health stops at 0, then the +1 (log 0741, Unstable Cannon shots with a
       kill: from 1 health 198 + 105 of 303 end at 1; from 2 with self-damage
       2: 91 of 95 at 1; without a kill from 1: 92 of 95 destroyed) */
    int revive = pawn && (pawn->flags & GC_PAWN_MECH) && alive_before && pawn->health <= 0 &&
                 gc_in_board(st, pawn->pos) && gc_tile_c(st, pawn->pos)->terrain != 9 /* a chasm */;
    if (pawn && (pawn->flags & GC_PAWN_LEECH) && (pawn->health > 0 || revive) && pawn->max_health > pawn->health) {
        int kills = 0; /* L1 */
        for (int i = 0; i < nlive; i++) {
            const GcPawn *e = gc_pawn_find(st, live[i]);
            kills += !e || e->health <= 0 || (e->flags & GC_PAWN_DEAD);
        }
        /* L1d: a Vek the health psion's death took with it is not a kill
           (log 0741: the 7 multi-kill shots that +1 a kill overhealed each
           had a Jelly_Health1 among the dead) */
        kills -= st->psion_kills < kills ? st->psion_kills : kills;
        /* L1c: +1 for each kill, to the max health (log 0741, Leap and
           Unstable shots with 2 or more kills: 98 of 113 fit +1 a kill,
           15 fit +1 an attack) */
        kills *= st->leech_heal > 1 ? st->leech_heal : 1; /* L1e: the heal per kill */
        if (kills > pawn->max_health - (pawn->health > 0 ? pawn->health : 0))
            kills = pawn->max_health - (pawn->health > 0 ? pawn->health : 0);
        st->leeched = (int8_t)(kills > 0 ? kills : 0);
        if (kills > 0 && pawn->health <= 0) {
            pawn->health = (int16_t)kills;
            pawn->flags = (pawn->flags & ~(uint32_t)GC_PAWN_DEAD) | fly_before;
            pawn->wreck_flies = 0;
            int n = 0; /* its death record goes (no mech loss) */
            for (int i = 0; i < st->death_count; i++)
                if (st->deaths[i].id != pawn->id)
                    st->deaths[n++] = st->deaths[i];
            st->death_count = n;
            /* L1f: alive again on an acid tile, it takes the acid (corpus
               2026-12-22: 9 Unstable Cannon shots) */
            GcTile *at = gc_tile(st, pawn->pos);
            at->flags &= (uint16_t)~GC_TILE_POD; /* P17: and takes a pod there (5 of 5) */
            int in_lava = gc_is_lava(st, pawn->pos) && !(pawn->flags & GC_PAWN_FLYING);
            if (((at->flags & GC_TILE_FIRE) || in_lava) &&
                !(pawn->flags & (GC_PAWN_FIRE_IMMUNE | GC_PAWN_SHIELD | GC_PAWN_FIRE_ABSORB)))
                pawn->flags |= GC_PAWN_FIRE; /* and its fire (2 of 2), or the lava's (L1; 3 of 3) */
            if (!in_lava && (at->flags & GC_TILE_ACID) && (at->terrain == 0 || (at->terrain == 3 && !(pawn->flags & GC_PAWN_FLYING))) &&
                !(pawn->flags & GC_PAWN_SHIELD) && !pawn->no_acid) {
                pawn->flags |= GC_PAWN_ACID;
                if (at->terrain == 0)
                    at->flags &= (uint16_t)~GC_TILE_ACID;
            }
        } else if (kills > 0)
            pawn->health = (int16_t)(pawn->health + kills);
    }
    gc_arrogance(st); /* PL1 */
    if (pawn) {
        if (pawn->flags & GC_PAWN_SIDESTEP)
            pawn->flags |= GC_PAWN_ATTACKED;
        else
            pawn->flags &= ~(uint32_t)GC_PAWN_ACTIVE;
    }
    return rc;
}

int gc_mech_attack(GcState *st, int32_t id, const GcDamage *rows, int count)
{
    int rc = mech_attack(st, id, rows, count);
    st->last_attacker = rc >= 0 ? id + 1 : 0;
    return rc;
}

/* T3: when the player ends the turn, no pawn of the player's team is active.
 * T9: then the burning pawns take their fire damage, before the queued
 * attacks. */
/* T12: while a regeneration psion (LEADER_REGEN) lives, each other live pawn
 * of its team below its max health gains 1 when the player ends the turn.
 * Logs 0095 to 0102 (first settled state after the end_turn request, regen
 * psion alive): below max 127 of 165 +1 (the 38 others: the heal came in a
 * later state of the enemy phase), at max 270 of 271 unchanged, the psion
 * itself 69 of 69 unchanged, burning pawns below max 10 of 10 unchanged
 * (fire -1, regen +1). Not verified: an unknown max health, a burning pawn at
 * 1 health (order of fire and regen), a health psion alive (it raises the
 * max), the boss psion (LEADER_BOSS: not modelled). */
static int regenerate(GcState *st)
{
    int unverified = 0;
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *r = &st->pawns[i];
        if (!(r->flags & GC_PAWN_LEADER_REGEN) || r->health <= 0 || (r->flags & GC_PAWN_DEAD))
            continue;
        for (int j = 0; j < st->pawn_count; j++) {
            GcPawn *p = &st->pawns[j];
            if (!gc_psion_serves(st, r, p) || (p->flags & (GC_PAWN_LEADER_REGEN | GC_PAWN_DEAD)) || p->health <= 0)
                continue;
            if (p->max_health <= 0) {
                unverified = 1;
                continue;
            }
            /* T12b: a live health psion of the team (the boss is both) raises
               the cap by its +1, for a unit that has it (not psion_free; log
               0601 run 025 and logs 0702, 0707 JellyBoss: Vek healed to their
               base max + 1, 5 checks) */
            int cap = gc_health_cap(st, p);
            if (p->health < cap)
                p->health = (int16_t)(p->health + 1);
        }
        break; /* two regen psions: not seen; one heal */
    }
    return unverified;
}

/* T12c: the skill Technician (log 1391 Mission_Terraform: two mechs +1
 * between End Turn and the enemy's spawns of turn 3; at turn 2 both were
 * full and the blocked spawns then took 1; at the player turns' starts no
 * change; Mission_Volatile: a mech that a queued attack hurt after End
 * Turn was not repaired in that enemy turn). T12d: after the Tyrant's hit
 * (logs 1790, 1791: 4 of 4; one with 1 health is destroyed, not repaired).
 * Not seen: a burning mech */
void gc_technicians(GcState *st)
{
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (p->repairs && p->health > 0 && !(p->flags & GC_PAWN_DEAD) && p->health < gc_health_cap(st, p))
            p->health = (int16_t)(p->health + 1);
    }
    gc_arrogance(st);
}

int gc_end_player_turn(GcState *st)
{
    st->last_attacker = 0;
    st->turn_ended = 1;
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].team == st->team)
            st->pawns[i].flags &= ~(uint32_t)(GC_PAWN_ACTIVE | GC_PAWN_ATTACKED);
    int fire_1hp = 0;
    for (int i = 0; i < st->pawn_count; i++)
        if ((st->pawns[i].flags & GC_PAWN_FIRE) && st->pawns[i].health == 1)
            fire_1hp = 1;
    int burn = gc_burn(st);
    /* V2: the Storm Generator, before the regeneration (T12: a Vek at 1 health
       dies, one at 2 of 6 stays at 2, a boss that dies heals nobody: 3 of 3,
       logs 0812, 0823) */
    gc_storm(st);
    int regen_unverified = regenerate(st);
    gc_arrogance(st);
    int regen_alive = 0;
    for (int i = 0; i < st->pawn_count; i++)
        regen_alive |= (st->pawns[i].flags & GC_PAWN_LEADER_REGEN) && st->pawns[i].health > 0;
    if (burn < 0)
        return burn;
    return regen_unverified || (regen_alive && fire_1hp) ? GC_FX_UNVERIFIED : burn;
}

int gc_queue_attack(GcState *st, int32_t id)
{
    GcPawn *pawn = gc_pawn_find(st, id);
    if (!pawn)
        return GC_TURN_BAD_INPUT;
    pawn->flags |= GC_PAWN_QUEUED;
    pawn->queue_seq = ++st->queue_next;
    pawn->queue_skill = 0;
    return GC_TURN_OK;
}

int gc_queue_attack_at(GcState *st, int32_t id, GcPoint target)
{
    GcPawn *pawn = gc_pawn_find(st, id);
    if (!pawn || !gc_in_board(st, target) || pawn->pos.x < 0)
        return GC_TURN_BAD_INPUT;
    pawn->flags |= GC_PAWN_QUEUED | GC_PAWN_HISTORY;
    pawn->queue_seq = ++st->queue_next;
    pawn->queue_skill = 0;
    pawn->queue_dir = (GcPoint){ (int8_t)(target.x - pawn->pos.x), (int8_t)(target.y - pawn->pos.y) };
    pawn->last_target = target;
    return GC_TURN_OK;
}

/* T6c (corpus 2026-12-23): of 1617 attacks by Vek pushed to an edge tile 1119
   went along the edge, 498 inward, none outward; 0 of 16459 aimed off the board. */
int gc_queued_aim(const GcState *st, const GcPawn *p, GcPoint *at)
{
    *at = (GcPoint){ (int8_t)(p->pos.x + p->queue_dir.x), (int8_t)(p->pos.y + p->queue_dir.y) };
    return gc_in_board(st, *at);
}

/* T6: the queued attacks run in pawn id order. A pawn that is dead or off
 * the board has no attack. */
int32_t gc_next_queued(const GcState *st)
{
    /* M1: in the order the pawns queued (queue_seq; log 0601: 157 of 157 enemy
       phases, id order 145); equal sequence numbers (states read from text
       without one): id order, as T6 */
    const GcPawn *best = NULL;
    for (int i = 0; i < st->pawn_count; i++) { /* pawns are sorted by id */
        const GcPawn *p = &st->pawns[i];
        /* M1: a frozen pawn's queued attack does not run (log 0601: 0 of 723
           recorded queued attacks came from a frozen pawn; 7 frozen queued
           pawns were passed over) */
        if ((p->flags & GC_PAWN_QUEUED) && !(p->flags & (GC_PAWN_DEAD | GC_PAWN_FROZEN)) && p->health > 0 &&
            p->pos.x >= 0 && (!best || p->queue_seq < best->queue_seq))
            best = p;
    }
    return best ? best->id : -1;
}

int gc_queued_attack(GcState *st, int32_t id, const GcDamage *rows, int count)
{
    GcPawn *pawn = gc_pawn_find(st, id);
    if (!pawn)
        return GC_TURN_BAD_INPUT;
    pawn->flags &= ~(uint32_t)GC_PAWN_QUEUED;
    st->enemy_ff_now = pawn->team == GC_TEAM_ENEMY ? st->enemy_ff : 0;
    static GcState before;
    if (st->void_shock > 0)
        before = *st;
    int r = gc_apply_effect(st, gc_boost_rows(st, id, rows, count), count);
    st->enemy_ff_now = 0;
    if (st->void_shock > 0)
        gc_void_shock(st, &before, id);
    return r;
}

int gc_web(GcState *st, GcPoint from, GcPoint to)
{
    GcPawn *by = gc_in_board(st, from) ? gc_pawn_at(st, from) : NULL;
    GcPawn *held = gc_in_board(st, to) ? gc_pawn_at(st, to) : NULL;
    if (!by || !held || by == held || by->health <= 0 || held->health <= 0)
        return 0;
    if (held->web_by1 < 0) /* GC_WEB_IMMUNE: the pilot skill Evasion */
        return 0;
    held->web_by1 = by->id + 1;
    held->web_from = by->pos;
    return 1;
}

int gc_webbed(const GcState *st, const GcPawn *p)
{
    if (!p || p->web_by1 <= 0)
        return 0;
    const GcPawn *by = gc_pawn_find((GcState *)st, p->web_by1 - 1);
    return by && by->health > 0 && !(by->flags & GC_PAWN_DEAD) && by->pos.x == p->web_from.x &&
           by->pos.y == p->web_from.y;
}

/* T5: a pawn that acted in the enemy turn is no longer active. */
int gc_pawn_done(GcState *st, int32_t id)
{
    GcPawn *pawn = gc_pawn_find(st, id);
    if (!pawn)
        return GC_TURN_BAD_INPUT;
    pawn->flags &= ~(uint32_t)GC_PAWN_ACTIVE;
    return GC_TURN_OK;
}

/* T4: at the start of a team's turn, its pawns become active, except dead
 * and neutral pawns. The queued attacks of the last enemy phase are spent.
 * An enemy turn (after turn 0) starts with the blocked spawns (T10). */
int gc_activate(GcState *st, int team)
{
    int n = 0;
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (p->team == team && can_activate(p) && !(p->flags & GC_PAWN_ACTIVE)) {
            p->flags |= GC_PAWN_ACTIVE;
            n++;
        }
    }
    return n;
}

int gc_start_turn(GcState *st, int turn, int team)
{
    st->turn = (int16_t)turn;
    st->team = (int8_t)team;
    st->turn_ended = 0;
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        p->flags &= ~(uint32_t)GC_PAWN_NEW;
        if (p->team == team && can_activate(p))
            p->flags |= GC_PAWN_ACTIVE;
        /* T4b: some neutral pawns of the player's team act in the enemy phase */
        if (team == GC_TEAM_ENEMY && (p->flags & GC_PAWN_ENEMY_ACTIVE) && !(p->flags & GC_PAWN_DEAD) && p->health > 0)
            p->flags |= GC_PAWN_ACTIVE;
        if (team == GC_TEAM_ENEMY) {
            p->flags &= ~(uint32_t)GC_PAWN_QUEUED;
            if (p->web_by1 > 0)
                p->web_by1 = 0; /* K6: the webs end; the webbers web again when they act */
        }
    }
    if (team == GC_TEAM_ENEMY && turn > 0) /* T10: blocked spawns */
        return gc_block_spawns(st);
    return GC_TURN_OK;
}

/* PV5: Psionic Receiver, "Mechs use bonuses from Vek Psion" (lab 2026-12-22:
 * health psion +1 and -1 at its death, regeneration, armor against a Vek's
 * hit, a dead mech explodes) */
int gc_psion_serves(const GcState *st, const GcPawn *psion, const GcPawn *p)
{
    if (GC_IS_MINOR(p)) /* PN4: lab 2026-12-23, Blast and Raging Psion; the log's Spiderling of P1b */
        return 0;
    return psion->team == p->team || ((st->squad & GC_SQ_PSIONS) && (p->flags & GC_PAWN_MECH) && psion->team == GC_TEAM_ENEMY);
}

/* PN1 to PN3: a live psion of kind GC_PSION_* serves P (not itself, not a Minor unit) */
int gc_psion_bonus(const GcState *st, int kind, const GcPawn *p)
{
    for (int i = 0; i < st->pawn_count && !GC_IS_MINOR(p); i++) {
        const GcPawn *e = &st->pawns[i];
        if (e->psion == kind && e->id != p->id && e->health > 0 && !(e->flags & GC_PAWN_DEAD) && gc_in_board(st, e->pos) &&
            gc_psion_serves(st, e, p))
            return 1;
    }
    return 0;
}

int gc_health_cap(const GcState *st, const GcPawn *p)
{
    int psion = gc_health_psion(st, p->team, p->id) ||
                ((st->squad & GC_SQ_PSIONS) && (p->flags & GC_PAWN_MECH) && gc_health_psion(st, GC_TEAM_ENEMY, p->id));
    return p->max_health + (psion && !p->psion_free && !GC_IS_MINOR(p) ? 1 : 0);
}

/* PL3: Adjacent_Heal: 1 health to each unit of the player beside pawn ID, not
 * to itself (the Move skill's rows in the game's weapons_base.lua) */
void gc_repair_beside(GcState *st, int32_t id)
{
    static const int8_t DX4[4] = { 0, 1, 0, -1 }, DY4[4] = { -1, 0, 1, 0 };
    const GcPawn *me = gc_pawn_find(st, id);
    GcDamage heal[4];
    int nh = 0;
    if (!me || !gc_in_board(st, me->pos))
        return;
    memset(heal, 0, sizeof heal);
    for (int k = 0; k < 4; k++) {
        GcPoint q = { (int8_t)(me->pos.x + DX4[k]), (int8_t)(me->pos.y + DY4[k]) };
        const GcPawn *o = gc_in_board(st, q) ? gc_pawn_at(st, q) : NULL;
        if (!o || o->team != GC_TEAM_PLAYER || o->id == id)
            continue;
        heal[nh].x = q.x, heal[nh].y = q.y, heal[nh].damage = -1, heal[nh].push = 4, heal[nh].terrain = 10;
        nh++;
    }
    if (nh > 0)
        gc_apply_effect(st, heal, nh);
}

/* PL1 (VM 2026-12-23, lab probe `arrogant` and log 1392): Boost at full health
 * from the battle's start, after its own attack too; hurt: none; repaired to
 * the full: again. */
void gc_arrogance(GcState *st)
{
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (p->arrogant)
            p->boosted = p->health > 0 && !(p->flags & GC_PAWN_DEAD) && p->health >= gc_health_cap(st, p);
    }
}


/* T7: a pawn that appears on a marked spawn tile clears the mark. */
int gc_health_psion(const GcState *st, int team, int32_t except)
{
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *e = &st->pawns[i];
        if (e->id != except && e->team == team && (e->flags & GC_PAWN_LEADER_HEALTH) && e->health > 0 &&
            !(e->flags & GC_PAWN_DEAD))
            return 1;
    }
    return 0;
}

/* P1d: a live health psion, not EXCEPT, that serves P. Two of them (the psion
 * boss and a Jelly_Health1) give +1 together, and the +1 stays until the last
 * one dies (lab probe two_psions 2026-12-23: 3, 4, 4, 4, 3). */
int gc_health_psion_for(const GcState *st, const GcPawn *p, int32_t except)
{
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *e = &st->pawns[i];
        if (e->id != except && e->id != p->id && (e->flags & GC_PAWN_LEADER_HEALTH) && e->health > 0 &&
            !(e->flags & GC_PAWN_DEAD) && gc_psion_serves(st, e, p))
            return 1;
    }
    return 0;
}

/* A new unit takes what its tile has: the Vek that emerge, and the rocks,
 * Blobs and eggs that a weapon makes. */
void gc_new_on_tile(GcState *st, int32_t id)
{
    GcPawn *np = gc_pawn_find(st, id);
    GcTile *t = np ? gc_tile(st, np->pos) : NULL;
    if (!t || np->health <= 0)
        return;
    /* T7b: a pawn that appears on a burning tile is on fire (log 0601: 3 of 3
       spawns; corpus 2026-12-23, made units: 39 of 39; shields: not seen) */
    if ((t->flags & GC_TILE_FIRE) && !(np->flags & (GC_PAWN_FIRE_IMMUNE | GC_PAWN_SHIELD)))
        np->flags |= GC_PAWN_FIRE;
    /* T7c: a pawn that appears on an acid tile (not water) takes the acid and
       the tile loses it (log 0702; made units: 77 of 77; as a move, A4) */
    if ((t->flags & GC_TILE_ACID) && t->terrain != 3 /* TERRAIN_WATER */ && t->terrain != 5 /* TERRAIN_ICE: it keeps it (labdiff: 6 of 6) */) {
        if (!np->no_acid) /* A10 */
            np->flags |= GC_PAWN_ACID;
        t->flags &= ~(uint32_t)GC_TILE_ACID;
    }
    if ((t->flags & GC_TILE_ACID) && t->terrain == 3 && !(np->flags & (GC_PAWN_FLYING | GC_PAWN_SHIELD)) && !np->no_acid)
        np->flags |= GC_PAWN_ACID; /* in acid water: the water keeps it (labdiff: 1 of 1; as a move, A4) */
    /* T7e: a ground unit that is made over a chasm, or a not massive one over
       water, is gone at once (lab probe `wallhole` 2026-12-23: Wall and
       Scorpion1 over a chasm, Wall over water; a Hornet1 over a chasm lives):
       the Diggers' rocks */
    if (!(np->flags & GC_PAWN_FLYING) &&
        (t->terrain == 9 /* TERRAIN_HOLE */ || (t->terrain == 3 /* TERRAIN_WATER */ && !(np->flags & GC_PAWN_MASSIVE)))) {
        np->health = 0;
        np->flags |= GC_PAWN_DEAD;
    } else if (!(np->flags & GC_PAWN_FLYING) && gc_is_lava(st, np->pos) && !(np->flags & (GC_PAWN_FIRE_IMMUNE | GC_PAWN_SHIELD)))
        np->flags |= GC_PAWN_FIRE; /* T7f: a massive one in lava burns (labdiff 2026-12-25) */
}

int gc_spawn(GcState *st, const GcPawn *pawn)
{
    /* M1: a pawn that appears on a live pawn's tile replaces it: a spider egg
       hatching (log 0601: 24 of 24 such spawns, a Spiderling on a
       SpiderlingEgg1 or WebbEgg1; the egg is gone in the next state) */
    GcPawn *old = gc_in_board(st, pawn->pos) ? gc_pawn_at(st, pawn->pos) : NULL;
    if (old && old->id != pawn->id && old->health > 0 && !(old->flags & GC_PAWN_DEAD))
        gc_pawn_remove(st, old->id);
    /* M1b: a dead pawn (not a mech) on the tile is replaced too (log 0601: 8
       Train missions, Train_Damaged appeared on the destroyed Train_Pawn's
       tile and the old train was gone) */
    else if (old && old->id != pawn->id && !(old->flags & GC_PAWN_MECH))
        gc_pawn_remove(st, old->id);
    const GcTile *mark = gc_tile(st, pawn->pos);
    int off_mark = !mark || !(mark->flags & GC_TILE_SPAWNING);
    if (!gc_pawn_add(st, pawn))
        return GC_TURN_BAD_INPUT;
    gc_pawn_find(st, pawn->id)->flags |= GC_PAWN_NEW;
    /* P1c: off a spawn mark while a health psion of its team lives */
    /* (health over the type's maximum: it came with the +1; replays can lack
       the mark, log 0707 run 046) */
    if ((off_mark || (pawn->flags & GC_PAWN_LEADER_HEALTH)) && !(pawn->max_health > 0 && pawn->health > pawn->max_health) &&
        gc_health_psion(st, pawn->team, pawn->id))
        gc_pawn_find(st, pawn->id)->psion_free = 1;
    gc_new_on_tile(st, pawn->id);
    /* P3: a health psion that appears gives every other live pawn of its
       team +1 health at once (log 0601: 9 of 11 Vek at the 9 Jelly_Health1
       spawns, e.g. a Firefly2 at 5 of 5 went to 6). Lab probe
       psion_new 2026-12-25: 6 of 6 (hurt, frozen, shielded, burning and acid
       ones too), a Minor or neutral unit none. The 2 others of the log (a
       Scarab1 and a Firefly1, both in Mission_Teleporter) kept their health;
       why is not known. Max health +1 too, so that the death
       rule P1 (-1 to both) is its mirror. */
    if ((pawn->flags & GC_PAWN_LEADER_HEALTH) && pawn->health > 0)
        for (int i = 0; i < st->pawn_count; i++) {
            GcPawn *p = &st->pawns[i];
            if (p->id == pawn->id || !gc_psion_serves(st, pawn, p) || p->health <= 0 || (p->flags & (GC_PAWN_DEAD | GC_PAWN_NEW)))
                continue;
            if (!p->psion_free && gc_health_psion_for(st, p, pawn->id))
                continue; /* P1d: it has the +1 already */
            p->health = (int16_t)(p->health + 1);
            /* the max stays the type's (the recordings' maxhp); the +1 counts
               where a cap is used (T12b) */
            p->psion_free = 0; /* it has this psion's +1 */
        }
    GcTile *t = gc_tile(st, pawn->pos);
    if (t)
        t->flags &= ~(uint32_t)GC_TILE_SPAWNING;
    return GC_TURN_OK;
}

int gc_spawn_pick(GcState *st, const GcPoint *zone, int n, GcPoint *out)
{
    GcPoint def[12], cand[GC_BOARD_MAX * GC_BOARD_MAX];
    if (n <= 0) {
        n = 0;
        for (int x = 5; x <= 7; x++)
            for (int y = 2; y <= 5; y++)
                def[n++] = (GcPoint){ (int8_t)x, (int8_t)y };
        zone = def;
    }
    int c = 0;
    for (int i = 0; i < n && c < GC_BOARD_MAX * GC_BOARD_MAX; i++) {
        const GcTile *t = gc_tile_c(st, zone[i]);
        /* terrain 0 ground, 2 rubble, 7 sand: the only terrains chosen in the logs.
           Item (mine) tiles are not chosen: 0 of 1367 new marks in the corpus
           missions with mines (0601, 0702, 0707, 0712), 7.6 expected if they were.
           A time pod's tile is not chosen while the pod is there (tester 2026-11-26;
           the bot's End Turn saves: 0 marks on a live pod in 233 saves, the 46
           marks on a pod's landing tile all after the pod was gone) */
        if (!t || (t->terrain != 0 && t->terrain != 2 && t->terrain != 7) ||
            (t->flags & (GC_TILE_SPAWNING | GC_TILE_ITEM | GC_TILE_POD)) ||
            (t->flags & GC_TILE_ACID) || /* an acid pool: 4 marks on 5675 such zone tiles, plain ground
                                            59901 on 215474 (the bot's saves, 2026-12-24) */
            gc_tele_pad(st, zone[i]) >= 0 || /* TP2: 0 of 3293 marks on a pad, about 290 by chance */
            gc_pawn_at(st, zone[i]))
            continue;
        cand[c++] = zone[i];
    }
    if (c == 0)
        return -1;
    *out = cand[gc_rng_below(&st->rng, (uint32_t)c)];
    return 0;
}

/* T10h: a new spawn mark; a forest under it becomes ground, a mountain rubble
 * (all logs, 2026-12-27: 5 of 5 and 1 of 1; sand and rubble stay, 2548 of 2548) */
static void mark_ground(GcTile *t)
{
    if (t->terrain == 6 && !(t->flags & GC_TILE_BUILDING))
        t->terrain = 0;
    else if (t->terrain == 4)
        t->terrain = 2, t->health = 0;
    t->flags |= GC_TILE_SPAWNING;
}

int gc_spawn_plan(GcState *st, GcPoint p, int32_t id, const char *type)
{
    GcTile *t = gc_tile(st, p);
    if (!t || st->spawn_count >= GC_SPAWN_MAX || !type || strlen(type) >= GC_TYPE_LEN)
        return GC_TURN_BAD_INPUT;
    int k = st->spawn_count++;
    st->spawns[k].pos = p;
    st->spawns[k].id = id;
    snprintf(st->spawns[k].type, sizeof st->spawns[k].type, "%s", type);
    st->spawns[k].blocked = 0;
    mark_ground(t);
    return GC_TURN_OK;
}

int gc_spawn_resolve(GcState *st, GcPoint *pos, int32_t *ids, char (*types)[GC_TYPE_LEN], int max)
{
    int n = 0, kept = 0;
    for (int i = 0; i < st->spawn_count; i++) {
        int on = 0;
        for (int k = 0; k < st->pawn_count && !on; k++) { /* a unit; T10g: a wreck too */
            const GcPawn *q = &st->pawns[k];
            on = gc_pawn_covers(q, st->spawns[i].pos) && ((q->health > 0 && !(q->flags & GC_PAWN_DEAD)) || (q->flags & (GC_PAWN_MECH | GC_PAWN_CORPSE)));
        }
        if (on || st->spawns[i].blocked || n >= max) {
            st->spawns[i].blocked = 0;
            st->spawns[kept++] = st->spawns[i]; /* blocked: the mark and its Vek stay for the next turn */
            continue;
        }
        GcTile *t = gc_tile(st, st->spawns[i].pos);
        if (t)
            t->flags &= (uint16_t)~GC_TILE_SPAWNING;
        pos[n] = st->spawns[i].pos;
        ids[n] = st->spawns[i].id;
        snprintf(types[n], GC_TYPE_LEN, "%s", st->spawns[i].type);
        n++;
    }
    st->spawn_count = (int8_t)kept;
    return n;
}

int gc_clear_spawns(GcState *st)
{
    for (int i = 0; i < st->width * st->height; i++)
        st->tiles[i].flags &= (uint16_t)~GC_TILE_SPAWNING;
    st->spawn_count = 0;
    return GC_TURN_OK;
}

int gc_place_pod(GcState *st, GcPoint p)
{
    GcTile *t = gc_tile(st, p);
    if (!t)
        return GC_TURN_BAD_INPUT;
    t->flags |= GC_TILE_POD;
    /* T9d: a crack goes (log 0769 Mission_Holes: 1 of 1; no tile of the corpus
       has a crack and a pod) */
    t->flags &= (uint16_t)~GC_TILE_CRACKED;
    /* T9b: a pod that lands on a forest leaves road (log 0702: 4 of 4 pods on
       forest, runs 021, 027, 042, 050), and so on sand (corpus 2026-12-22:
       forest 18 of 18, sand 22 of 22) */
    if (t->terrain == 6 /* TERRAIN_FOREST */ || t->terrain == 7 /* TERRAIN_SAND */)
        t->terrain = 0;
    return GC_TURN_OK;
}

int gc_place_secret(GcState *st, GcPoint p)
{
    GcTile *t = gc_tile(st, p);
    if (!t || (t->terrain != 4 /* TERRAIN_MOUNTAIN */ && t->terrain != 5 /* TERRAIN_ICE */))
        return GC_TURN_BAD_INPUT;
    t->flags |= GC_TILE_SECRET;
    st->secret = GC_SECRET_OBJECT;
    return GC_TURN_OK;
}

int gc_place_secret_pod(GcState *st, GcPoint p)
{
    if (st->secret != GC_SECRET_USED || gc_place_pod(st, p) != GC_TURN_OK)
        return GC_TURN_BAD_INPUT;
    st->secret = GC_SECRET_POD;
    return GC_TURN_OK;
}

int gc_mark_spawn(GcState *st, GcPoint p)
{
    GcTile *t = gc_tile(st, p);
    if (!t)
        return GC_TURN_BAD_INPUT;
    mark_ground(t);
    return GC_TURN_OK;
}

/* T11: a level-up gives the pilot's skill of that level. Health: +2 health at
 * once, in the state of the kill (logs 0060 to 0101). Move (+1 move) is not
 * part of the state. The exp count is not measured yet, so the level-up is an
 * input. */
int gc_level_up(GcState *st, int32_t id, int skill)
{
    GcPawn *pawn = gc_pawn_find(st, id);
    if (!pawn || !(pawn->flags & GC_PAWN_MECH))
        return GC_TURN_BAD_INPUT;
    if (skill == GC_SKILL_HEALTH) {
        pawn->health = (int16_t)(pawn->health + 2);
        if (pawn->max_health > 0) /* M1: the max rises with it */
            pawn->max_health = (int16_t)(pawn->max_health + 2);
    }
    return GC_TURN_OK;
}
