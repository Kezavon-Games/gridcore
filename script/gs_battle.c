/* gridcore script layer: the battle session. See gs_battle.h. */
#include "gs_battle.h"
#include "gs_engine.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gc_turn.h"
#include "gs_internal.h"
#include "lauxlib.h"

static int say(GsBattle *b, int code, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b->msg, sizeof b->msg, fmt, ap);
    va_end(ap);
    return code;
}

GcRng *gs_script_rng(GsScript *gs)
{
    return gs_rng(gs_lua(gs));
}

static void drop_snap(GsBattle *b, int *snap)
{
    if (b->gs)
        gs_snap_free(b->gs, *snap);
    *snap = GS_SNAP_NONE;
}

void gs_battle_init(GsBattle *b, GsScript *gs, const GcState *st)
{
    memset(b, 0, sizeof *b);
    b->gs = gs;
    b->turn_snap = b->undo_snap = GS_SNAP_NONE;
    b->undo_id = -1;
    b->nundo = 0;
    b->ai_seed = -1;
    gs_battle_begin_turn(b, st);
    /* A state from a recording has no generator state (all zero), and the
       generator then gives 0 for ever: every building hit was "resisted" by
       the grid defense and every spawn took the first tile (found
       2026-11-15). The caller can seed it; this is the fallback. */
    if ((b->st.rng.s[0] | b->st.rng.s[1] | b->st.rng.s[2] | b->st.rng.s[3]) == 0) {
        gc_rng_seed(&b->st.rng, 1);
        b->turn_start.rng = b->st.rng;
    }
}

void gs_battle_close(GsBattle *b)
{
    drop_snap(b, &b->turn_snap);
    drop_snap(b, &b->undo_snap);
}

/* N more move for mech ID (gc_move_bonus) */
static void add_move(GsBattle *b, int32_t id, int n)
{
    char code[140];
    snprintf(code, sizeof code, "gc_move_bonus = gc_move_bonus or {}; gc_move_bonus[%d] = (gc_move_bonus[%d] or 0) + %d", (int)id, (int)id, n);
    if (luaL_dostring(gs_lua(b->gs), code) != 0)
        lua_pop(gs_lua(b->gs), 1);
}

/* PX1 (the recorder's logs, 5782 turns with kills, 2026-12-23): a mech's
   attack gives the attacker the health cap of each enemy that dies in it, by
   a hit, a push, a fall or an explosion (health 1 to 6: the exact amount);
   Extra_XP: 2 more a kill (75 of 75). A type with Minor = true gives none (62
   of 62: AcidVat, Blob1, Blob2, WebbEgg1, Spiderling1); robots do. */
int gs_battle_kill_xp(const GsBattle *b, const GcState *st, const GcPawn *v)
{
    if (b->gs) {
        lua_State *L = gs_lua(b->gs);
        int minor = 0;
        lua_getglobal(L, v->type);
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "Minor");
            minor = lua_toboolean(L, -1);
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        if (minor)
            return 0;
    }
    int cap = v->max_health > 0 ? gc_health_cap(st, v) : v->health;
    return cap > 0 ? cap : 1;
}

/* The XP of the enemies alive in pre and dead now. by: the attacker; one of
   the three mechs takes it all. Any other death (the environment, fire, a
   Vek, an allied unit) is split over the three; the remainder goes to one or
   two of them at random in the game (312 pairs and 87 single ones, each about
   as often), here by the enemy's id. The share of a pilot at the highest level
   is lost, not given to the others (gc_campaign_pilot_xp). */
static void count_xp(GsBattle *b, const GcState *pre, int32_t by)
{
    int extra = by >= 0 && by < 3 && b->gs && gs_battle_pilot_skill_is(b, by, "Extra_XP") ? 2 : 0;
    for (int i = 0; i < pre->pawn_count; i++) {
        const GcPawn *v = &pre->pawns[i], *w = gc_pawn_find(&b->st, v->id);
        if (v->team != GC_TEAM_ENEMY || v->health <= 0 || (v->flags & GC_PAWN_DEAD) ||
            (w && w->health > 0 && !(w->flags & GC_PAWN_DEAD)))
            continue;
        int xp = gs_battle_kill_xp(b, pre, v);
        if (xp <= 0)
            continue;
        if (by >= 0 && by < 3) {
            b->xp[by] = (int16_t)(b->xp[by] + xp + extra);
            continue;
        }
        int first = (int)((uint32_t)v->id % 3u);
        for (int k = 0; k < 3; k++)
            b->xp[k] = (int16_t)(b->xp[k] + xp / 3 + ((k - first + 3) % 3 < xp % 3 ? 1 : 0));
    }
}

void gs_battle_begin_turn(GsBattle *b, const GcState *st)
{
    memcpy(b->xp_start, b->xp, sizeof b->xp);
    if (st && st != &b->st)
        b->st = *st;
    if (b->reset_bonus && b->gs) /* PL4: for one turn */
        add_move(b, b->reset_bonus - 1, -2);
    b->reset_bonus = 0;
    if (b->gs)
        gs_squad_rules(b->gs, &b->st);
    b->turn_start = b->st;
    drop_snap(b, &b->turn_snap);
    drop_snap(b, &b->undo_snap);
    if (b->gs)
        b->turn_snap = gs_snap_take(b->gs);
    b->undo_id = -1;
    b->nundo = 0;
    b->nmoved = 0;
    b->acted = 0;
    b->msg[0] = '\0';
}

void gs_battle_equip(GsBattle *b, int32_t id, const char *w1, const char *w2)
{
    int i = 0;
    while (i < b->nequip && b->equip[i].id != id)
        i++;
    if (i == GS_BATTLE_EQUIP_MAX)
        return;
    if (i == b->nequip)
        b->nequip++;
    b->equip[i].id = id;
    snprintf(b->equip[i].w[0], GS_NAME_LEN, "%s", w1);
    snprintf(b->equip[i].w[1], GS_NAME_LEN, "%s", w2);
}

int gs_battle_uses(const GsBattle *b, int32_t id, const char *weapon)
{
    return b->gs ? gs_weapon_uses(b->gs, id, weapon) : -1;
}

int gs_weapon_uses(GsScript *gs, int32_t id, const char *weapon)
{
    lua_State *L = gs_lua(gs);
    int n = -1;
    lua_getglobal(L, "gc_uses_left");
    if (lua_isfunction(L, -1)) {
        lua_pushinteger(L, id);
        lua_pushstring(L, weapon);
        if (lua_pcall(L, 2, 1, 0) == 0 && lua_isnumber(L, -1))
            n = lua_tointeger(L, -1) > 0 ? (int)lua_tointeger(L, -1) : 0;
    }
    lua_pop(L, 1);
    return n;
}

int gs_battle_weapons(GsBattle *b, int32_t id, char names[GS_WEAPONS_MAX][GS_NAME_LEN])
{
    char err[160];
    int n = 0;
    for (int i = 0; i < b->nequip; i++)
        if (b->equip[i].id == id)
            for (int k = 0; k < 2; k++)
                if (strcmp(b->equip[i].w[k], "-") != 0)
                    snprintf(names[n++], GS_NAME_LEN, "%s", b->equip[i].w[k]);
    if (n == 0) {
        n = gs_pawn_weapons(b->gs, &b->st, id, names, err, sizeof err);
        if (n < 0)
            n = 0;
    }
    /* a Limited weapon with no use left: '~' as an unpowered one (greyed, refused) */
    for (int i = 0; i < n; i++)
        if (names[i][0] != '~' && gs_battle_uses(b, id, names[i]) == 0) {
            char t[GS_NAME_LEN];
            snprintf(t, sizeof t, "~%.*s", GS_NAME_LEN - 2, names[i]);
            snprintf(names[i], GS_NAME_LEN, "%s", t);
        }
    /* every mech has the game's repair (Skill_Repair; the recorded equipment
       lists only the weapons; tester 2026-11-12: "unable to repair") */
    const GcPawn *m = gc_pawn_find(&b->st, id);
    int have = 0;
    for (int i = 0; i < n; i++)
        have |= strncmp(names[i], "Skill_Repair", 12) == 0;
    if (m && (m->flags & GC_PAWN_MECH) && !have && n < GS_WEAPONS_MAX) {
        /* the pilot skill Power_Repair repairs with Skill_Repair_Power (151 of
           151 recorded Pilot_Repairman repairs; 0 of 3405 other pilots') */
        const char *rep = "Skill_Repair";
        lua_State *L = gs_lua(b->gs);
        lua_getglobal(L, "gc_pilot_skill");
        if (lua_istable(L, -1)) {
            lua_rawgeti(L, -1, id);
            if (lua_isstring(L, -1) && strcmp(lua_tostring(L, -1), "Power_Repair") == 0)
                rep = "Skill_Repair_Power";
            /* Mantis_Skill: the melee attack in the repair's place (VM
               2026-12-22: 2 damage and a push on a neighbour, no heal) */
            if (lua_isstring(L, -1) && strcmp(lua_tostring(L, -1), "Mantis_Skill") == 0)
                rep = "Skill_Repair_Punch";
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        snprintf(names[n++], GS_NAME_LEN, "%s", rep);
    }
    return n;
}

int gs_battle_has_moved(const GsBattle *b, int32_t id)
{
    for (int i = 0; i < b->nmoved; i++)
        if (b->moved[i] == id)
            return 1;
    return 0;
}

static void set_moved(GsBattle *b, int32_t id)
{
    if (!gs_battle_has_moved(b, id) && b->nmoved < GC_PAWN_MAX)
        b->moved[b->nmoved++] = id;
}

/* the pawn when it is a live, active player unit in the player turn */
static const GcPawn *actor_iced(GsBattle *b, int32_t id)
{
    const GcPawn *m = gc_pawn_find(&b->st, id);
    if (b->over != GS_BATTLE_RUNNING) {
        say(b, GS_BATTLE_REFUSED, "THE BATTLE IS OVER");
        return NULL;
    }
    if (!m || m->team != GC_TEAM_PLAYER || m->health <= 0 || !gc_in_board(&b->st, m->pos)) {
        say(b, GS_BATTLE_REFUSED, "NO SUCH UNIT");
        return NULL;
    }
    if (!(m->flags & GC_PAWN_ACTIVE)) {
        say(b, GS_BATTLE_REFUSED, "%.40s HAS ACTED", m->type);
        return NULL;
    }
    return m;
}

/* tester 2026-11-27: a frozen mech cannot move or attack (corpus 0601-0712: 0
   of 21983 player moves and attacks came from a frozen mech; 78 frozen mech
   states). Its repair works and ends the ice: gs_battle_can_use */
static const GcPawn *actor(GsBattle *b, int32_t id)
{
    const GcPawn *m = actor_iced(b, id);
    if (m && (m->flags & GC_PAWN_FROZEN)) {
        say(b, GS_BATTLE_REFUSED, "%.40s IS FROZEN", m->type);
        return NULL;
    }
    return m;
}

/* V3: Kickoff Boosters (Passive_Boosters): +1 move, upgraded +2, for a mech
   next to another live mech in the turn's first state (logs 0702, 0707, 0712:
   adjacent 25 of 29 turn starts +1, not adjacent 220 of 234 +0; VM lab
   2026-12-26: 4 to 5, upgraded 4 to 6 and 3 to 5, the third mech alone +0;
   the bonus holds for the whole turn, also after a move, a repair, a web) */
int gs_battle_kickoff(const GsBattle *b, int32_t id)
{
    const GcPawn *m0 = b && b->gs ? gc_pawn_find((GcState *)&b->turn_start, id) : NULL;
    int boost = m0 && (m0->flags & GC_PAWN_MECH) ? gs_squad_passive(b->gs, "Passive_Boosters") : 0;
    for (int i = 0; boost > 0 && i < b->turn_start.pawn_count; i++) {
        const GcPawn *o = &b->turn_start.pawns[i];
        if (o->id != id && (o->flags & GC_PAWN_MECH) && o->health > 0 && !(o->flags & GC_PAWN_DEAD) && gc_in_board(&b->turn_start, o->pos) &&
            abs(o->pos.x - m0->pos.x) + abs(o->pos.y - m0->pos.y) == 1)
            return boost >= 2 ? 2 : 1;
    }
    return 0;
}

/* the pilot skill of mech id (the campaign's gc_pilot_skill, by mech index) */
int gs_battle_pilot_skill_is(GsBattle *b, int32_t id, const char *skill)
{
    return gs_pilot_ability(b->gs, id, skill);
}

int gs_battle_reach(GsBattle *b, int32_t id, GcPointSet *reach, int *speed, int *prof)
{
    char err[160];
    int s = 0, p = 0;
    reach->count = 0;
    /* tester K6: a webbed unit cannot move (no tiles; the caller shows none) */
    const GcPawn *rp = gc_pawn_find(&b->st, id);
    if (!gs_battle_has_moved(b, id) && !gc_webbed(&b->st, rp) && !(rp && (rp->flags & GC_PAWN_FROZEN))) {
        if (gs_pawn_move(b->gs, &b->st, id, &s, &p, err, sizeof err) != 0)
            return say(b, GS_BATTLE_ERROR, "NO MOVE: %.80s", err);
        /* the move after an attack: Sidestep 1 tile ("After attacking, gain
           1 free tile movement."), Post_Move its full move (VM 2026-12-22:
           with and without a move before the attack; a second one refused) */
        s += gs_battle_kickoff(b, id);
        if (rp && (rp->flags & GC_PAWN_ATTACKED) && !gs_battle_pilot_skill_is(b, id, "Post_Move"))
            s = 1;
        if (gc_reachable(&b->st, id, s, p, reach) < 0)
            return say(b, GS_BATTLE_ERROR, "NO REACH");
    }
    if (speed)
        *speed = s;
    if (prof)
        *prof = p;
    return GS_BATTLE_OK;
}

/* Sidestep and Post_Move after the attack: only the move is left, no second
   attack nor repair (VM lab 2026-12-26: the cards say so) */
static int bonus_move_only(const GcPawn *p)
{
    return p && (p->flags & GC_PAWN_SIDESTEP) && (p->flags & GC_PAWN_ATTACKED) && (p->flags & GC_PAWN_ACTIVE);
}

/* what the tile under unit me stops: every attack and the repair */
static int blocked_by_tile(const GsBattle *b, const GcPawn *me)
{
    const GcTile *wt = gc_tile_c(&b->st, me->pos);
    if (!wt)
        return GS_BLOCKED_NO;
    if (wt->terrain == 3 && !(me->flags & GC_PAWN_FLYING))
        return gc_is_lava(&b->st, me->pos) ? GS_BLOCKED_LAVA : GS_BLOCKED_WATER;
    if ((wt->flags & GC_TILE_SMOKE) && !gs_battle_pilot_skill_is((GsBattle *)b, me->id, "Disable_Immunity") && !gs_type_flag(b->gs, me->type, "IgnoreSmoke"))
        return GS_BLOCKED_SMOKE;
    return GS_BLOCKED_NO;
}

int gs_battle_blocked(const GsBattle *b, int32_t id)
{
    const GcPawn *me = gc_pawn_find((GcState *)&b->st, id);
    if (!me || !gc_tile_c(&b->st, me->pos))
        return GS_BLOCKED_NO;
    if (bonus_move_only(me))
        return GS_BLOCKED_BONUS;
    if (me->flags & GC_PAWN_FROZEN) /* the cards say so (VM lab 2026-12-26); a repair breaks the ice */
        return GS_BLOCKED_ICE;
    return blocked_by_tile(b, me);
}

int gs_battle_can_act(const GsBattle *b, int32_t id)
{
    const GcPawn *me = gc_pawn_find((GcState *)&b->st, id);
    if (!me || me->health <= 0 || !(me->flags & GC_PAWN_ACTIVE) || !gc_in_board(&b->st, me->pos))
        return 0;
    if (me->flags & GC_PAWN_FROZEN) /* only a mech can repair */
        return (me->flags & GC_PAWN_MECH) && !bonus_move_only(me) && blocked_by_tile(b, me) == GS_BLOCKED_NO;
    if (!gs_battle_has_moved(b, id) && !gc_webbed(&b->st, me))
        return 1;
    return !bonus_move_only(me) && blocked_by_tile(b, me) == GS_BLOCKED_NO;
}

int gs_battle_can_attack(GsBattle *b, int32_t id) { return gs_battle_can_use(b, id, NULL); }

int gs_battle_can_use(GsBattle *b, int32_t id, const char *weapon)
{
    /* the repair is the one skill that works in ice (VM lab 2026-12-26: a
       frozen Meteor Mech repaired, its ice ended, its turn was over; the
       pilot's Skill_Repair_Punch by its text, "Escape from Ice") */
    int repair = weapon && strncmp(weapon, "Skill_Repair", 12) == 0;
    /* tester K15 (2026-11-19): a mech that has acted shows no weapon or repair
       preview (the attack itself was already refused) */
    if (!(repair ? actor_iced(b, id) : actor(b, id)))
        return GS_BATTLE_REFUSED;
    if (bonus_move_only(gc_pawn_find(&b->st, id)))
        return say(b, GS_BATTLE_REFUSED, "BONUS MOVE ONLY");
    /* units in water cannot attack (the game's Tile_water_Text; 0 of 2259
       recorded mech attacks came from a water tile, 2026-11-11); flyers are
       over the water, not in it */
    const GcPawn *me = gc_pawn_find(&b->st, id);
    const GcTile *wt = me ? gc_tile_c(&b->st, me->pos) : NULL;
    if (wt && wt->terrain == 3 /* TERRAIN_WATER */ && !(me->flags & GC_PAWN_FLYING))
        return say(b, GS_BATTLE_REFUSED, gc_is_lava(&b->st, me->pos) ? "CANNOT ATTACK IN LAVA" : "CANNOT ATTACK IN WATER");
    /* tester J1 (2026-11-19): units in smoke cannot attack or repair (run 33:
       the real game refused 50 commanded mech attacks from water or smoke;
       0 of 24758 recorded mech attacks came from a smoke tile); flyers too */
    /* the pilot skill Disable_Immunity (Evasion): not stopped by smoke (VM
       2026-12-22: NanoMech fired its weapon from a smoke tile) */
    if (wt && (wt->flags & GC_TILE_SMOKE) && !gs_battle_pilot_skill_is(b, id, "Disable_Immunity") && !gs_type_flag(b->gs, me->type, "IgnoreSmoke"))
        return say(b, GS_BATTLE_REFUSED, "CANNOT ATTACK IN SMOKE");
    return GS_BATTLE_OK;
}

/* A move runs no script, except on the missions whose goal counts moves
   (Mission_Repair): a used platform, or one that an undo gives back, is an
   event for UpdateMission (EVENT_REPAIR_PICKUP 72, EVENT_REPAIR_UNDO 73). */
static void platform_event(GsBattle *b, int event, int n)
{
    char err[160];
    if (n <= 0)
        return;
    gs_add_event(b->gs, event, n);
    if (gs_mission_hook_steps(b->gs, &b->st, "BaseUpdate", b->hook_step, b->hook_ctx, err, sizeof err) < 0)
        snprintf(b->msg, sizeof b->msg, "BaseUpdate: %.80s", err);
}

static int platforms_gone(const GcState *before, const GcState *after)
{
    int n = 0;
    for (int i = 0; before->item_kind == GC_ITEM_REPAIR && i < before->width * before->height; i++)
        n += (before->tiles[i].flags & GC_TILE_ITEM) && !(after->tiles[i].flags & GC_TILE_ITEM);
    return n;
}

/* a move with what its Move skill does at the end tile (undo plays the later
   moves again with it: no script runs) */
static int do_move(GsBattle *b, GcState *st, int32_t id, GcPoint to)
{
    int rc = gc_move_end(st, id, to);
    if (rc >= 0 && gs_battle_pilot_skill_is(b, id, "Adjacent_Heal")) /* PL3 */
        gc_repair_beside(st, id);
    return rc;
}

int gs_battle_move(GsBattle *b, int32_t id, GcPoint to)
{
    static GcPointSet reach; /* scratch */
    if (!actor(b, id))
        return GS_BATTLE_REFUSED;
    if (gs_battle_has_moved(b, id))
        return say(b, GS_BATTLE_REFUSED, "ALREADY MOVED");
    if (gc_webbed(&b->st, gc_pawn_find(&b->st, id)))
        return say(b, GS_BATTLE_REFUSED, "WEBBED");
    int r = gs_battle_reach(b, id, &reach, NULL, NULL);
    if (r != GS_BATTLE_OK)
        return r;
    if (!gc_point_set_has(&reach, to))
        return say(b, GS_BATTLE_REFUSED, "NOT IN REACH");
    b->undo = b->st;
    drop_snap(b, &b->undo_snap);
    b->undo_snap = gs_snap_take(b->gs);
    gs_squad_rules(b->gs, &b->st);
    if (do_move(b, &b->st, id, to) < 0) {
        b->st = b->undo;
        return say(b, GS_BATTLE_ERROR, "THE CORE REFUSED THE MOVE");
    }
    b->undo_id = id;
    if (b->nundo < GS_BATTLE_UNDO_MAX) {
        b->umove[b->nundo].id = id;
        b->umove[b->nundo].to = to;
        b->umove[b->nundo].before = b->undo;
        b->nundo++;
    }
    set_moved(b, id);
    platform_event(b, 72, platforms_gone(&b->undo, &b->st));
    return GS_BATTLE_OK;
}

int gs_battle_second_area(GsBattle *b, int32_t id, const char *weapon, GcPoint target, GcPoint *out, int max)
{
    char err[160];
    int n = gs_second_area(b->gs, &b->st, id, weapon, target, out, max, err, sizeof err);
    if (n < 0)
        snprintf(b->msg, sizeof b->msg, "%.20s: %.70s", weapon, err);
    return n < 0 ? 0 : n;
}

int gs_battle_attack(GsBattle *b, int32_t id, const char *weapon, GcPoint target, GcDamage *rows, GsRowFx *fx, int max,
                     int *n, GcState *before)
{
    return gs_battle_attack2(b, id, weapon, target, (GcPoint){ -1, -1 }, rows, fx, max, n, before);
}

int gs_battle_attack2(GsBattle *b, int32_t id, const char *weapon, GcPoint target, GcPoint target2, GcDamage *rows,
                      GsRowFx *fx, int max, int *n, GcState *before)
{
    static GcPoint area[GC_BOARD_MAX * GC_BOARD_MAX]; /* scratch */
    static GsRowFx fx_scratch[256];
    char err[160], names[GS_WEAPONS_MAX][GS_NAME_LEN];
    *n = 0;
    if (!actor_iced(b, id))
        return GS_BATTLE_REFUSED;
    int nw = gs_battle_weapons(b, id, names), have = 0;
    for (int i = 0; i < nw; i++)
        have |= strcmp(names[i], weapon) == 0;
    if (!have)
        return say(b, GS_BATTLE_REFUSED, "NO SUCH WEAPON");
    if (weapon[0] == '~')
        return say(b, GS_BATTLE_REFUSED, gs_battle_uses(b, id, weapon + 1) == 0 ? "NO USES LEFT" : "NOT POWERED");
    int r = gs_battle_can_use(b, id, weapon);
    if (r != GS_BATTLE_OK)
        return r;
    int na = gs_target_area(b->gs, &b->st, id, weapon, area, GC_BOARD_MAX * GC_BOARD_MAX, err, sizeof err);
    if (na < 0)
        return say(b, GS_BATTLE_ERROR, "%.20s: %.70s", weapon, err);
    int in = 0;
    for (int i = 0; i < na; i++)
        in |= area[i].x == target.x && area[i].y == target.y;
    if (!in)
        return say(b, GS_BATTLE_REFUSED, "NOT A TARGET TILE");
    { /* the training battle: only the tile that the lesson orders (all of the area is marked; log 1539, VM 2026-12-24) */
        GcPoint only;
        gs_pawn_orders(b->gs, id, &only);
        if (only.x >= 0 && (only.x != target.x || only.y != target.y))
            return say(b, GS_BATTLE_REFUSED, "%s", "");
    }
    /* a two-click weapon: the second tile must be in its second area; a
       weapon with a second area needs one (the game waits for it) */
    {
        int n2 = gs_second_area(b->gs, &b->st, id, weapon, target, area, GC_BOARD_MAX * GC_BOARD_MAX, err, sizeof err);
        if (n2 < 0)
            return say(b, GS_BATTLE_ERROR, "%.20s: %.70s", weapon, err);
        int in2 = 0;
        for (int i = 0; i < n2; i++)
            in2 |= area[i].x == target2.x && area[i].y == target2.y;
        if (n2 > 0 && !in2)
            return say(b, GS_BATTLE_REFUSED, "NOT A SECOND TARGET TILE");
        if (n2 == 0)
            target2 = (GcPoint){ -1, -1 };
    }
    if (!fx) {
        fx = fx_scratch;
        if (max > 256)
            max = 256;
    }
    int nr = gs_rows_fx2(b->gs, &b->st, id, weapon, target, target2, rows, fx, max, err, sizeof err);
    if (nr < 0)
        return say(b, GS_BATTLE_ERROR, "%.90s", err);
    *n = nr;
    /* the mission's BaseUpdate before the attack too (the game runs it every
       frame; Mission_Train takes TrainLoc from the live train there) */
    {
        char berr[160];
        if (gs_mission_hook(b->gs, &b->st, "BaseUpdate", berr, sizeof berr) < 0)
            snprintf(b->msg, sizeof b->msg, "BaseUpdate: %.80s", berr);
    }
    if (before)
        *before = b->st;
    static GcState pre;
    pre = b->st;
    /* Double_Shot (Silica): two attacks when the mech has not moved. VM
       2026-12-22: after the first she is active, cannot move and attacks once
       more; after a move only one. GC_PAWN_ATTACKED marks the first one */
    int dbl = 0;
    {
        const GcPawn *dp = gc_pawn_find(&b->st, id);
        dbl = dp && !(dp->flags & (GC_PAWN_ATTACKED | GC_PAWN_SIDESTEP)) && !gs_battle_has_moved(b, id) &&
              gs_battle_pilot_skill_is(b, id, "Double_Shot");
    }
    b->st.death_count = 0;
    gs_squad_rules(b->gs, &b->st);
    if (gc_mech_attack(&b->st, id, rows, nr) < 0)
        return say(b, GS_BATTLE_ERROR, "THE CORE REFUSED THE ATTACK");
    gs_row_spawns_from(b->gs, &b->st, rows, fx, nr, id); /* units the rows make (walls, rocks, deployed tanks); an egg in its preview hatches (K20) */
    gs_row_scripts_at(&b->st, rows, fx, nr); /* Pawn:FlyAway (a satellite rocket); webs */
    gs_row_custom_tiles(b->gs, fx, nr);       /* Board:SetCustomTile (the Terraformer) */
    gs_death_effects(b->gs, &b->st, 1); /* AcidVat, BlobBoss */
    gs_attacks_lost(b->gs, &b->st);
    gs_note_events(b->gs, &pre, &b->st);
    { /* the Vek that this attack killed (the skill Adrenaline) */
        int kills = 0;
        for (int i = 0; i < pre.pawn_count; i++) {
            const GcPawn *v = &pre.pawns[i], *w = gc_pawn_find(&b->st, v->id);
            kills += v->team == GC_TEAM_ENEMY && v->health > 0 && !(v->flags & GC_PAWN_DEAD) && (!w || w->health <= 0 || (w->flags & GC_PAWN_DEAD));
        }
        gs_skill_kills(b->gs, id, kills);
        /* PL2: KO_Boost: Boost after a kill, for the next attack (lab probe
           `pilots`: the killer only) */
        GcPawn *me = gc_pawn_find(&b->st, id);
        if (kills > 0 && me && me->health > 0 && gs_battle_pilot_skill_is(b, id, "KO_Boost"))
            me->boosted = 1;
    }
    /* the mission's UpdateMission after the action (the game runs it every
       frame in BaseUpdate): Mission_Dam floods its tiles when the dam is
       destroyed, Mission_Train stops a destroyed train (tester 2026-11-16:
       "destroyed the dam and nothing happens"). A script error is not an
       attack error: the message goes to b->msg only. */
    char uerr[160];
    if (gs_mission_hook_steps(b->gs, &b->st, "BaseUpdate", b->hook_step, b->hook_ctx, uerr, sizeof uerr) < 0)
        snprintf(b->msg, sizeof b->msg, "BaseUpdate: %.80s", uerr);
    count_xp(b, &pre, id);
    b->acted = 1;
    { /* a Limited weapon: one use spent (gc_use_weapon) */
        lua_State *L = gs_lua(b->gs);
        lua_getglobal(L, "gc_use_weapon");
        if (lua_isfunction(L, -1)) {
            lua_pushinteger(L, id);
            lua_pushstring(L, weapon);
            if (lua_pcall(L, 2, 0, 0) != 0)
                lua_pop(L, 1);
        } else
            lua_pop(L, 1);
    }
    { /* no move after an attack, except Sidestep and Post_Move (the core
         keeps the mech active, GC_PAWN_ATTACKED): one more move, which ends
         its turn (rule T2) */
        GcPawn *ap = gc_pawn_find(&b->st, id);
        if (ap && !(ap->flags & GC_PAWN_SIDESTEP)) {
            if (dbl && ap->health > 0 && !(ap->flags & GC_PAWN_DEAD)) /* Double_Shot: one more attack, no move */
                ap->flags |= GC_PAWN_ACTIVE | GC_PAWN_ATTACKED;
            else
                ap->flags &= ~(uint32_t)GC_PAWN_ATTACKED;
            set_moved(b, id);
        } else if (ap && (ap->flags & GC_PAWN_ATTACKED) && (ap->flags & GC_PAWN_ACTIVE)) {
            for (int i = 0; i < b->nmoved; i++)
                if (b->moved[i] == id)
                    b->moved[i] = b->moved[--b->nmoved];
        } else
            set_moved(b, id);
    }
    b->undo_id = -1;
    b->nundo = 0;
    drop_snap(b, &b->undo_snap);
    return GS_BATTLE_OK;
}

/* The training battle's script follows the player's lesson: an undone move
   does not take the lesson back (in the game the undo changes the board
   only). PUT 0: keep its place, 1: put it back after the Lua state of
   before the move */
static void lesson_keep(GsBattle *b, int put)
{
    static const char *const f[] = { "State", "TeachingUndo", "TaughtUndo", "UndoPawn" };
    if (strncmp(b->mission, "Mission_Tutorial", 16) != 0)
        return;
    lua_State *L = gs_lua(b->gs);
    int top = lua_gettop(L);
    if (!put) {
        lua_newtable(L);
        lua_setfield(L, LUA_REGISTRYINDEX, "gc_lesson");
    }
    lua_getfield(L, LUA_REGISTRYINDEX, "gc_lesson");
    lua_getglobal(L, "gc_live_mission");
    int kept = top + 1, live = top + 2;
    for (int k = 0; k < 4 && lua_istable(L, kept) && lua_istable(L, live); k++) {
        lua_getfield(L, put ? kept : live, f[k]);
        lua_setfield(L, put ? live : kept, f[k]);
    }
    lua_settop(L, top);
}

static void lesson_restore(GsBattle *b)
{
    lesson_keep(b, 0);
    gs_snap_restore(b->gs, b->undo_snap);
    lesson_keep(b, 1);
}

int32_t gs_battle_undo_mech(GsBattle *b, int32_t id)
{
    int k = -1;
    for (int i = 0; i < b->nundo; i++)
        if (b->umove[i].id == id)
            k = i;
    if (k < 0)
        return -1;
    int last = k == b->nundo - 1;
    /* the state before its move, then the later moves of the other mechs again
       (moves run no script: the replay is exact) */
    GcState st = b->umove[k].before;
    for (int j = k + 1; j < b->nundo; j++)
        if (b->umove[j].to.x == gc_pawn_find(&st, id)->pos.x && b->umove[j].to.y == gc_pawn_find(&st, id)->pos.y)
            return gs_battle_undo_mech(b, b->umove[b->nundo - 1].id); /* another mech stands on its start: the last move first, as the game (VM lab 2026-12-26) */
    for (int j = k + 1; j < b->nundo; j++) {
        b->umove[j].before = st;
        do_move(b, &st, b->umove[j].id, b->umove[j].to);
        b->umove[j - 1] = b->umove[j];
    }
    b->nundo--;
    int back = platforms_gone(&st, &b->st);
    b->st = st;
    if (last && b->undo_snap != GS_SNAP_NONE)
        lesson_restore(b);
    else
        platform_event(b, 73, back);
    drop_snap(b, &b->undo_snap);
    for (int i = 0; i < b->nmoved; i++)
        if (b->moved[i] == id)
            b->moved[i] = b->moved[--b->nmoved];
    b->undo_id = b->nundo > 0 ? b->umove[b->nundo - 1].id : -1;
    if (b->nundo > 0)
        b->undo = b->umove[b->nundo - 1].before;
    return id;
}

int32_t gs_battle_undo(GsBattle *b)
{
    if (b->nundo > 0)
        return gs_battle_undo_mech(b, b->umove[b->nundo - 1].id);
    int32_t id = b->undo_id;
    if (id < 0)
        return -1;
    b->st = b->undo;
    lesson_restore(b);
    drop_snap(b, &b->undo_snap);
    for (int i = 0; i < b->nmoved; i++)
        if (b->moved[i] == id)
            b->moved[i] = b->moved[--b->nmoved];
    b->undo_id = -1;
    b->nundo = 0;
    return id;
}

/* Reset Turn has something to reset: an action; a move alone is Undo Move's
   (VM 2026-12-23: the game's button is grey after only a move, lit after a
   repair), except a move that has no undo any more */
int gs_battle_can_reset(const GsBattle *b)
{
    return b->acted || (b->nmoved > 0 && b->undo_id < 0);
}

int gs_battle_reset(GsBattle *b)
{
    /* the game: once per battle (Reset_TurnFinal); twice with a 'Temporal
       Reset' pilot (text_tooltips TimeTravel: "Gain 1 extra 'Reset Turn'
       every battle", Reset_TurnExtra) */
    if (b->resets_used >= (b->resets_max > 0 ? b->resets_max : 1))
        return say(b, GS_BATTLE_REFUSED, "RESET USED");
    if (!gs_battle_can_reset(b))
        return say(b, GS_BATTLE_REFUSED, "NOTHING TO RESET");
    b->resets_used++;
    memcpy(b->xp, b->xp_start, sizeof b->xp);
    b->st = b->turn_start;
    gs_snap_restore(b->gs, b->turn_snap);
    drop_snap(b, &b->undo_snap);
    b->nmoved = 0;
    b->undo_id = -1;
    b->nundo = 0;
    b->acted = 0;
    /* PL4: Reset_Bonus: a Shield and 2 more move for its mech (VM 2026-12-23:
       move 5 to 7, the other mechs unchanged; the next turn 5 again, the
       Shield stays) */
    for (int i = 0; i < b->st.pawn_count; i++) {
        GcPawn *p = &b->st.pawns[i];
        if (!(p->flags & GC_PAWN_MECH) || p->health <= 0 || !gs_battle_pilot_skill_is(b, p->id, "Reset_Bonus"))
            continue;
        p->flags |= GC_PAWN_SHIELD;
        add_move(b, p->id, 2);
        b->reset_bonus = p->id + 1;
    }
    return GS_BATTLE_OK;
}

/* SO: the strange pod of an object that a mech used comes down at the end of
   that player turn, before the enemies act (VM 2026-12-24: Secret_Arriving,
   the fall, then ENEMY TURN), on a free ground tile: (4,5) and (1,3) in two
   battles. PROVISIONAL: which free tile (even odds) */
int gs_battle_secret_land(GsBattle *b, GcPoint *at)
{
    if (b->st.secret != GC_SECRET_USED)
        return 0;
    GcPoint c[GC_BOARD_MAX * GC_BOARD_MAX];
    int n = 0;
    for (int y = 0; y < b->st.height; y++)
        for (int x = 0; x < b->st.width; x++)
            if (gs_free_ground(&b->st, (GcPoint){ (int8_t)x, (int8_t)y }))
                c[n++] = (GcPoint){ (int8_t)x, (int8_t)y };
    if (n == 0)
        return 0;
    *at = c[gc_rng_below(&b->st.rng, (uint32_t)n)];
    return gc_place_secret_pod(&b->st, *at) == GC_TURN_OK;
}

int gs_battle_end_player_turn(GsBattle *b)
{
    b->undo_id = -1;
    b->nundo = 0;
    drop_snap(b, &b->undo_snap);
    gs_squad_rules(b->gs, &b->st);
    if (gc_end_player_turn(&b->st) < 0)
        return say(b, GS_BATTLE_ERROR, "THE CORE REFUSED THE END OF THE TURN");
    GcPoint at;
    gs_battle_secret_land(b, &at);
    return GS_BATTLE_OK;
}

int gs_battle_enemy_phase(GsBattle *b, GsEnemyLog log, GsEnemyStep step, void *ctx, char *err, size_t cap)
{
    /* G5 result 13: the chain runs across turns (the last enemy's next seed is
       the next turn's aiSeed); the first turn's seed is the save's aiSeed
       (set by the caller) or, without it, ours */
    if (b->ai_seed < 0)
        b->ai_seed = (long)(gc_rng_next(&b->st.rng) & 0x7fffu);
    uint32_t seed = (uint32_t)b->ai_seed;
    int over = 0;
    /* Disable_Immunity (Evasion): no web holds the mech (its text; VM
       2026-12-22: not grappled after a Scorpion's attack on it) */
    for (int i = 0; i < b->st.pawn_count; i++)
        if ((b->st.pawns[i].flags & GC_PAWN_MECH) && gs_battle_pilot_skill_is(b, b->st.pawns[i].id, "Disable_Immunity"))
            b->st.pawns[i].web_by1 = GC_WEB_IMMUNE;
    b->undo_id = -1;
    b->nundo = 0;
    drop_snap(b, &b->undo_snap);
    GcPoint land;
    gs_battle_secret_land(b, &land); /* SO: when the caller has not done it (to show it) */
    static GcState pre;
    pre = b->st;
    /* gs_enemy_phase ends the player turn in the core itself */
    int nd = gs_enemy_phase(b->gs, &b->st, &seed, b->turn_limit, &over, log, step, ctx, err, cap);
    count_xp(b, &pre, -1);
    b->ai_seed = (long)seed;
    b->turn_limit = gs_live_turn_limit(b->gs, b->turn_limit);
    /* Zoltan_Skill: a shield at the start of each player turn (VM 2026-12-22:
       broken in turn 3, there again at turn 4) */
    for (int i = 0; i < b->st.pawn_count; i++) {
        GcPawn *zp = &b->st.pawns[i];
        if ((zp->flags & GC_PAWN_MECH) && zp->health > 0 && !(zp->flags & GC_PAWN_DEAD) &&
            gs_battle_pilot_skill_is(b, zp->id, "Zoltan_Skill"))
            zp->flags |= GC_PAWN_SHIELD;
    }
    gs_battle_begin_turn(b, NULL);
    b->limit_reached = over;
    if (b->st.power <= 0)
        b->over = GS_BATTLE_GRID_DOWN;
    else if (over)
        b->over = GS_BATTLE_MISSION_OVER;
    return nd;
}

/* ---- the civilians (CP1) ---- */

void gs_battle_people_share(GsBattle *b)
{
    enum { TILES = GC_BOARD_MAX * GC_BOARD_MAX };
    static const int k_base[4] = { 500, 1000, 1500, 2000 }; /* Easy, Normal, Hard, Unfair */
    int16_t point[TILES * 4]; /* the tile of each health point */
    int n = 0, size = b->st.width * b->st.height, d = gs_difficulty(b->gs);
    for (int i = 0; i < size; i++)
        if (b->people_hp[i])
            return;
    for (int i = 0; i < size; i++) {
        const GcTile *t = &b->st.tiles[i];
        if (!(t->flags & GC_TILE_BUILDING) || t->health <= 0)
            continue;
        int hp = t->health > 4 ? 4 : t->health;
        b->people_hp[i] = (int8_t)hp;
        for (int k = 0; k < hp; k++)
            point[n++] = (int16_t)i;
    }
    if (n == 0)
        return;
    GcRng r;
    uint32_t seed = 2166136261u ^ (uint32_t)b->ai_seed;
    for (int i = 0; i < n; i++)
        seed = (seed ^ (uint32_t)point[i]) * 16777619u;
    gc_rng_seed(&r, seed);
    for (int i = n - 1; i > 0; i--) {
        int j = (int)(gc_rng_next(&r) % (uint32_t)(i + 1));
        int16_t t = point[i];
        point[i] = point[j];
        point[j] = t;
    }
    /* each health point the same share; two and two of them, one gets 10 to 24
       people of the other; the last one gets what the division leaves */
    int base = k_base[d < 0 ? 0 : d > 3 ? 3 : d], share = base / n;
    for (int i = 0; i < n; i++)
        b->people[point[i]] = (int16_t)(b->people[point[i]] + share);
    for (int i = 0; i + 1 < n; i += 2) {
        int m = 10 + (int)(gc_rng_next(&r) % 15u);
        if (m > share)
            m = share;
        b->people[point[i]] = (int16_t)(b->people[point[i]] + m);
        b->people[point[i + 1]] = (int16_t)(b->people[point[i + 1]] - m);
    }
    b->people[point[n - 1]] = (int16_t)(b->people[point[n - 1]] + base - share * n);
}

int gs_battle_people(const GsBattle *b)
{
    int sum = 0;
    for (int i = 0; i < b->st.width * b->st.height; i++) {
        const GcTile *t = &b->st.tiles[i];
        int hp = b->people_hp[i];
        if (hp <= 0 || !(t->flags & GC_TILE_BUILDING) || t->health <= 0)
            continue;
        /* a damaged building keeps its part, rounded up (201 people, 1 of 2 health: 101) */
        sum += t->health >= hp ? b->people[i] : (b->people[i] * t->health + hp - 1) / hp;
    }
    return sum;
}

/* ---- text ---- */

long gs_battle_save(GsBattle *b, char *buf, size_t cap, int *lossy)
{
    long lua_len = gs_lua_save(b->gs, NULL, 0, lossy, NULL, 0);
    if (lua_len < 0)
        return -1;
    const GcRng *r = gs_script_rng(b->gs);
    char head[1024 + 80 + 1600], blocks[65];
    int h = snprintf(head, sizeof head,
                     "gridcore-session 1\n"
                     "mission %s\n"
                     "aiseed %ld\n"
                     "turnlimit %d\n"
                     "over %d\n"
                     "resets %d\n"
                     "xp %d %d %d\n"
                     "srng %08x %08x %08x %08x\n"
                     "core %d %d %d %d %d\n",
                     b->mission[0] ? b->mission : "-", b->ai_seed, b->turn_limit, b->over, b->resets_used, b->xp[0], b->xp[1], b->xp[2], (unsigned)r->s[0], (unsigned)r->s[1],
                     (unsigned)r->s[2], (unsigned)r->s[3], b->st.item_kind, b->st.queue_next, gc_mech_damage(&b->st),
                     b->st.grid_defense, b->st.overflow);
    if (b->st.secret) /* SO */
        h += snprintf(head + h, sizeof head - (size_t)h, "secret %d\n", b->st.secret);
    for (int i = 0; i < b->nequip && h < (int)sizeof head - 2 * GS_NAME_LEN - 32 - 80; i++)
        h += snprintf(head + h, sizeof head - (size_t)h, "equip %ld %s %s\n", (long)b->equip[i].id, b->equip[i].w[0],
                      b->equip[i].w[1]);
    for (int i = 0; i < b->nmoved && h < (int)sizeof head - 32 - 80; i++)
        h += snprintf(head + h, sizeof head - (size_t)h, "moved %ld\n", (long)b->moved[i]);
    if (b->pod_state)
        h += snprintf(head + h, sizeof head - (size_t)h, "pod %d\n", b->pod_state);
    if (b->pod_track)
        h += snprintf(head + h, sizeof head - (size_t)h, "podtrack %d\n", b->pod_track);
    for (int i = 0; i < b->st.width * b->st.height && h < (int)sizeof head - 32 - 80; i++)
        if (b->people_hp[i])
            h += snprintf(head + h, sizeof head - (size_t)h, "people %d %d %d\n", i, b->people_hp[i], b->people[i]);
    if (gs_blocks_text(b->gs, blocks) > 0) /* the tiles no Vek may be planned on (Cataclysm's columns) */
        h += snprintf(head + h, sizeof head - (size_t)h, "blocks %s\n", blocks);
    h += snprintf(head + h, sizeof head - (size_t)h, "lua %ld\n", lua_len);
    size_t state_len = gc_state_write(&b->st, NULL, 0);
    size_t need = (size_t)h + (size_t)lua_len + 1 + state_len;
    if (cap < need + 1)
        return (long)need;
    memcpy(buf, head, (size_t)h);
    gs_lua_save(b->gs, buf + h, (size_t)lua_len + 1, NULL, NULL, 0);
    buf[h + lua_len] = '\n';
    gc_state_write(&b->st, buf + h + lua_len + 1, cap - (size_t)h - (size_t)lua_len - 1);
    return (long)need;
}

int gs_battle_load(GsBattle *b, GsScript *gs, const char *text, size_t len, char *err, size_t cap)
{
    static GcState st; /* scratch */
    size_t pos = 0;
    long ai_seed = -1, lua_len = -1;
    int turn_limit = 0, over = 0, resets = 0, first = 1;
    int core[5] = { 0, 0, 0, 0, 0 }, xp[3] = { 0, 0, 0 };
    unsigned sr[4] = { 0, 0, 0, 0 };
    int have_srng = 0, secret = 0, pod = 0, track = 0;
    char mission[48] = "";
    gs_battle_close(b);
    memset(b, 0, sizeof *b);
    b->gs = gs;
    b->turn_snap = b->undo_snap = GS_SNAP_NONE;
    b->undo_id = -1;
    b->nundo = 0;
    gs_reset_board_marks(gs);
    char blocks[65];
    while (pos < len && lua_len < 0) {
        const char *eol = memchr(text + pos, '\n', len - pos);
        size_t n = eol ? (size_t)(eol - (text + pos)) : len - pos;
        char line[200];
        snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line ? n : sizeof line - 1), text + pos);
        pos += n + 1;
        long id;
        int ptile, php, pn;
        char w1[GS_NAME_LEN], w2[GS_NAME_LEN];
        if (first) {
            if (strcmp(line, "gridcore-session 1") != 0) {
                snprintf(err, cap, "not a session text");
                return -1;
            }
            first = 0;
        } else if (sscanf(line, "mission %47s", mission) == 1) {
        } else if (sscanf(line, "aiseed %ld", &ai_seed) == 1 || sscanf(line, "turnlimit %d", &turn_limit) == 1 ||
                   sscanf(line, "over %d", &over) == 1 || sscanf(line, "resets %d", &resets) == 1 ||
                   sscanf(line, "xp %d %d %d", &xp[0], &xp[1], &xp[2]) == 3 ||
                   sscanf(line, "core %d %d %d %d %d", &core[0], &core[1], &core[2], &core[3], &core[4]) >= 4 ||
                   sscanf(line, "lua %ld", &lua_len) == 1) {
        } else if (sscanf(line, "srng %x %x %x %x", &sr[0], &sr[1], &sr[2], &sr[3]) == 4) {
            have_srng = 1;
        } else if (sscanf(line, "equip %ld %47s %47s", &id, w1, w2) == 3) {
            gs_battle_equip(b, (int32_t)id, w1, w2);
        } else if (sscanf(line, "secret %d", &secret) == 1 || sscanf(line, "pod %d", &pod) == 1 || sscanf(line, "podtrack %d", &track) == 1) {
        } else if (sscanf(line, "people %d %d %d", &ptile, &php, &pn) == 3) {
            if (ptile >= 0 && ptile < GC_BOARD_MAX * GC_BOARD_MAX)
                b->people_hp[ptile] = (int8_t)php, b->people[ptile] = (int16_t)pn;
        } else if (sscanf(line, "blocks %64[012]", blocks) == 1) {
            gs_set_blocks_text(gs, blocks);
        } else if (sscanf(line, "moved %ld", &id) == 1) {
            if (b->nmoved < GC_PAWN_MAX)
                b->moved[b->nmoved++] = (int32_t)id;
        } else {
            snprintf(err, cap, "session line not read: %.60s", line);
            return -1;
        }
    }
    if (lua_len < 0 || pos + (size_t)lua_len + 1 > len) {
        snprintf(err, cap, "session text: no Lua part");
        return -1;
    }
    if (gs_lua_load(gs, text + pos, (size_t)lua_len, err, cap) != 0)
        return -1;
    pos += (size_t)lua_len + 1;
    GcParseError pe;
    if (gc_state_read(&st, text + pos, len - pos, &pe) == 0) {
        snprintf(err, cap, "session state line %d: %s", pe.line, pe.msg);
        return -1;
    }
    st.item_kind = (int8_t)core[0];
    st.queue_next = (int16_t)core[1];
    /* core[2]: the mech damage, now computed from the mechs (gc_mech_damage) */
    st.grid_defense = (int8_t)core[3];
    st.overflow = (int8_t)core[4]; /* 0 in files before 2026-12-24 */
    st.secret = (int8_t)secret;
    /* a session saved before the generator was seeded (all zero): seed it,
       or the grid defense resists every hit again after a resume */
    if ((st.rng.s[0] | st.rng.s[1] | st.rng.s[2] | st.rng.s[3]) == 0)
        gc_rng_seed(&st.rng, (uint32_t)(ai_seed > 0 ? ai_seed : 1));
    if (have_srng) {
        GcRng *r = gs_script_rng(gs);
        for (int i = 0; i < 4; i++)
            r->s[i] = sr[i];
    }
    for (int k = 0; k < 3; k++)
        b->xp[k] = (int16_t)xp[k];
    b->pod_state = (int8_t)pod;
    b->pod_track = (int8_t)(track > 0 && track <= GC_BOARD_MAX * GC_BOARD_MAX ? track : 0);
    /* begin_turn clears the moved list: keep the saved one */
    int32_t moved[GC_PAWN_MAX];
    int nmoved = b->nmoved;
    memcpy(moved, b->moved, sizeof moved);
    gs_battle_begin_turn(b, &st);
    memcpy(b->moved, moved, sizeof moved);
    b->nmoved = nmoved;
    b->acted = nmoved > 0;
    b->ai_seed = ai_seed;
    b->turn_limit = turn_limit;
    b->over = over;
    b->resets_used = resets;
    snprintf(b->mission, sizeof b->mission, "%s", strcmp(mission, "-") == 0 ? "" : mission);
    return 0;
}

int gs_battle_wiped(const GsBattle *b)
{
    int mechs = 0;
    if (b->over != GS_BATTLE_RUNNING || strncmp(b->mission, "Mission_Final", 13) != 0)
        return 0;
    for (int i = 0; i < b->st.pawn_count; i++) {
        const GcPawn *p = &b->st.pawns[i];
        if (!(p->flags & GC_PAWN_MECH) || p->team != GC_TEAM_PLAYER)
            continue;
        mechs++;
        if (p->health > 0 && !(p->flags & GC_PAWN_DEAD))
            return 0;
    }
    return mechs > 0;
}
