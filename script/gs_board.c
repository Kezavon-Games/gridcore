/* gridcore script layer: the engine objects Board, Pawn and Game over the core
 * state (G4, docs/research/g4-plan.md).
 *
 * Step 1 has only the methods that are exact by construction: the recorder
 * builds every logged tile and pawn value from these methods
 * (tools/recorder/recorder.lua, tile_state and pawn_state), so the core state
 * holds their results. A method without a measurement raises an error that
 * names it; arguments outside the measured cases (a tile outside the board, a
 * removed pawn) raise one too.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gc_move.h"
#include "gc_turn.h"
#include "gs_internal.h"
#include "gs_play.h"
#include "lauxlib.h"

enum { T_BUILDING = 1, T_WATER = 3, T_MOUNTAIN = 4, T_ICE = 5 }; /* engine terrain values (core/gc_move.c) */

static const char STATE_KEY = 0; /* registry key of the GcState pointer */
static const char DEPLOY_KEY = 0; /* registry key: calls of Board:GetDeployLocScore since gs_take_deploy_calls */
static const char TARGET_KEY = 0; /* registry key of the targeted tiles (gs_set_targeted): a set of x * 256 + y */
static const char DANGER_KEY = 0; /* registry key of the tiles Board:SetDangerous marked: a set of x * 256 + y */
static const char BLOCK_KEY = 0;  /* M1: tiles Board:BlockSpawn took out of the spawn zone: x * 256 + y -> kind */
#define PAWN_MT "gridcore.Pawn"
#define BOARD_MT "gridcore.Board"
#define GAME_MT "gridcore.Game"

static GcState *state(lua_State *L)
{
    lua_pushlightuserdata(L, (void *)&STATE_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    GcState *st = lua_touserdata(L, -1);
    lua_pop(L, 1);
    if (!st)
        luaL_error(L, "no board state (gs_set_state)");
    return st;
}

static int not_measured(lua_State *L, const char *cls, const char *name)
{
    return luaL_error(L, "%s:%s: not measured yet (G4)", cls, name);
}

/* ---- Pawn ---- */

static void push_pawn(lua_State *L, int32_t id)
{
    int32_t *u = lua_newuserdata(L, sizeof *u);
    *u = id;
    luaL_getmetatable(L, PAWN_MT);
    lua_setmetatable(L, -2);
}

static GcPawn *self_pawn(lua_State *L)
{
    int32_t *u = luaL_checkudata(L, 1, PAWN_MT);
    GcPawn *p = gc_pawn_find(state(L), *u);
    if (!p)
        luaL_error(L, "Pawn %d: not in the state (a removed pawn is not measured)", (int)*u);
    return p;
}

static int pawn_GetId(lua_State *L)
{
    lua_pushinteger(L, self_pawn(L)->id);
    return 1;
}

static int pawn_GetType(lua_State *L)
{
    lua_pushstring(L, self_pawn(L)->type);
    return 1;
}

static int pawn_GetSpace(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    gs_push_point(L, p->pos.x, p->pos.y);
    return 1;
}

static int pawn_GetHealth(lua_State *L)
{
    lua_pushinteger(L, self_pawn(L)->health);
    return 1;
}

/* below its full health; a unit whose full health is not in the state: its type's */
static int pawn_IsDamaged(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    int max = p->max_health;
    if (max <= 0) {
        lua_getglobal(L, p->type);
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "Health");
            max = (int)lua_tointeger(L, -1);
        }
    }
    lua_pushboolean(L, p->health < max);
    return 1;
}

static int pawn_GetTeam(lua_State *L)
{
    lua_pushinteger(L, self_pawn(L)->team);
    return 1;
}

#define PAWN_FLAG(name, bit)                                                                                           \
    static int pawn_##name(lua_State *L)                                                                               \
    {                                                                                                                  \
        lua_pushboolean(L, (self_pawn(L)->flags & (bit)) != 0);                                                        \
        return 1;                                                                                                      \
    }
PAWN_FLAG(IsShield, GC_PAWN_SHIELD)
PAWN_FLAG(IsFrozen, GC_PAWN_FROZEN)
PAWN_FLAG(IsFire, GC_PAWN_FIRE)
PAWN_FLAG(IsAcid, GC_PAWN_ACID)
PAWN_FLAG(IsDead, GC_PAWN_DEAD)
PAWN_FLAG(IsActive, GC_PAWN_ACTIVE)
PAWN_FLAG(IsMech, GC_PAWN_MECH)
PAWN_FLAG(IsFlying, GC_PAWN_FLYING)
/* IsGuarding: the type's Pushable = false (recorder v29 pawn_probe, logs 0105
 * and 0106: 3 of 3 such types true, 27 of 27 pushable types false). */
PAWN_FLAG(IsGuarding, GC_PAWN_UNPUSHABLE)

/* GetPathProf: recorder v29 pawn_probe (logs 0105 and 0106, 30 types) and
 * the reach lists: a team base (1: 16, 2: 32, 6: 96) plus 4 with the pilot
 * skill Road_Runner (Pilot_Hotshot: 20), else 1 for a flyer (Hornet1 97,
 * IceMech 17), 6 for a jumper (Leaper 102), 7 for a burrower (Burrower2 103),
 * 2 for a massive pawn (mechs 18). Two at once (lab probe stops 2026-12-23):
 * the jumper first, then the burrower, the flyer, the massive one (22, 23, 17);
 * a frozen mech and a wreck keep theirs (18). Not measured: other teams;
 * Road_Runner with a jumper (as with a flyer: the type first). */
static int pawn_GetPathProf(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    int base = p->team == 1 ? 16 : p->team == 2 ? 32 : p->team == 6 ? 96 : -1;
    uint32_t f = p->flags;
    if (base < 0)
        return not_measured(L, "Pawn", "GetPathProf for this team");
    if (f & GC_PAWN_JUMPER)
        base += 6;
    else if (f & GC_PAWN_BURROWS)
        base += 7;
    else if (f & GC_PAWN_FLYING) /* with Road_Runner too: 17 (VM 2026-12-23: Pilot_Hotshot in a JetMech) */
        base += 1;
    else if (f & GC_PAWN_ROADRUNNER)
        base += 4;
    else if (f & GC_PAWN_MASSIVE)
        base += 2;
    lua_pushinteger(L, base);
    return 1;
}

/* G7 step 6a: a field of the pawn's type table (the scripts' Pawn table and
 * the type's own; type tables inherit from Pawn), pushed; nil when absent. */
static void push_type_field(lua_State *L, const GcPawn *p, const char *field)
{
    lua_getglobal(L, p->type);
    if (lua_istable(L, -1))
        lua_getfield(L, -1, field);
    else
        lua_pushnil(L);
    lua_remove(L, -2);
}

/* Pawn:IsBoosted(): the Boost of the Advanced Edition (GcPawn.boosted) */
static int pawn_IsBoosted(lua_State *L)
{
    lua_pushboolean(L, self_pawn(L)->boosted != 0 || gc_psion_bonus(state(L), GC_PSION_BOOST, self_pawn(L)));
    return 1;
}

/* Pawn:IsAbility(name): the pawn's pilot has the skill NAME (pilots.lua
 * Skill). The campaign sets gc_pilot_skill[mech id] (saved with the
 * session); a pawn with no pilot has none. The game's scripts ask it for
 * Adjacent_Heal (weapons_base.lua), Web_Vek and Zoltan_Skill. */
static int pawn_IsAbility(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    const char *name = luaL_checkstring(L, 2);
    int has = 0;
    lua_getglobal(L, "gc_pilot_skill");
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, p->id);
        has = lua_isstring(L, -1) && strcmp(lua_tostring(L, -1), name) == 0;
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    lua_pushboolean(L, has);
    return 1;
}

/* Pawn:GetDangerScore(): the type's ScoreDanger (the Pawn table sets -10; no
 * type changes it). 259 api_samples (logs 0330 to 0490, 20 enemy types): all
 * -10, the type field. */
static int pawn_GetDangerScore(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    push_type_field(L, p, "ScoreDanger");
    if (!lua_isnumber(L, -1))
        return not_measured(L, "Pawn", "GetDangerScore for a type without ScoreDanger");
    return 1;
}

/* Pawn:IsNonGridStructure(): the type's NonGrid (the Pawn table sets false; no
 * type sets it). 600 api_samples (same logs; mechs, enemies, Wall, ProtoBomb,
 * Acid_Tank): all false, the type field. */
static int pawn_IsNonGridStructure(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    push_type_field(L, p, "NonGrid");
    if (!lua_isboolean(L, -1))
        return not_measured(L, "Pawn", "IsNonGridStructure for a type without NonGrid");
    return 1;
}

/* Pawn:IsTempUnit(): the type's TempUnit (the Pawn table sets false; one
 * Advanced Edition type sets true). 600 api_samples (mechs and mission
 * units): all false, the type field. */
static int pawn_IsTempUnit(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    push_type_field(L, p, "TempUnit");
    if (!lua_isboolean(L, -1))
        return not_measured(L, "Pawn", "IsTempUnit for a type without TempUnit");
    return 1;
}

/* Pawn:GetCustomPositionScore(p): no script defines it; 600 api_samples
 * (logs 0330 to 0490, enemy turns): all 0. ScorePositioning uses it when
 * it is not 0. */
static int pawn_GetCustomPositionScore(lua_State *L)
{
    (void)self_pawn(L);
    if (!lua_isuserdata(L, 2) && !lua_istable(L, 2))
        return luaL_error(L, "Pawn:GetCustomPositionScore: no point argument");
    lua_pushinteger(L, 0);
    return 1;
}

/* Pawn:IsAvoidingMines(): 36 api_samples (logs 0513 to 0533, mission
 * Mines and others, enemy turns): all false, all enemy pawns (team 6). Other
 * teams: not measured. (2026-11-08: our enemy phase made 0 decisions on
 * Mission_Mines without it.) */
static int pawn_IsAvoidingMines(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    if (p->team != GC_TEAM_ENEMY)
        return not_measured(L, "Pawn", "IsAvoidingMines of a pawn that is not an enemy");
    lua_pushboolean(L, 0);
    return 1;
}

/* Pawn:IsRanged(): the type's Ranged field is 1 (the Pawn table sets 0;
 * pawns.lua sets 1 for some types). 586 api_samples (logs 0330 to 0490, 25
 * types): checked against the type field with test_script_samples. */
static int pawn_IsRanged(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    push_type_field(L, p, "Ranged");
    if (!lua_isnumber(L, -1))
        return not_measured(L, "Pawn", "IsRanged for a type without Ranged");
    lua_pushboolean(L, lua_tonumber(L, -1) == 1);
    return 1;
}

/* M1: flag setters the mission scripts use (Mission_Acid: SetAcid on its
 * units; Mission_Tanks: SetNeutral on the tanks). The flags are the core's;
 * what the game draws or changes besides them is not measured. */
static int set_flag(lua_State *L, uint32_t bit)
{
    GcPawn *p = (GcPawn *)self_pawn(L);
    if (lua_isnone(L, 2) || lua_toboolean(L, 2))
        p->flags |= bit;
    else
        p->flags &= ~bit;
    return 0;
}
static int pawn_SetAcid(lua_State *L) { return set_flag(L, GC_PAWN_ACID); }
/* SetBoosted(b): the game has it, but no SetFire (VM lab 2026-12-25) */
static int pawn_SetBoosted(lua_State *L)
{
    ((GcPawn *)self_pawn(L))->boosted = lua_isnoneornil(L, 2) || lua_toboolean(L, 2);
    return 0;
}
static int pawn_SetNeutral(lua_State *L) { return set_flag(L, GC_PAWN_NEUTRAL); }
/* SetActive(b): Mission_Train stops a destroyed train with SetActive(false) */
static int pawn_SetActive(lua_State *L) { return set_flag(L, GC_PAWN_ACTIVE); }
/* SetMissionCritical(b): the pawn's loss fails the mission (the mission's
   own objectives check it in Lua). No rule effect in the engine part we model. */
static int pawn_SetMissionCritical(lua_State *L)
{
    (void)L;
    return 0;
}
/* SetTeam(team): Mission_BotDefense puts its bots on the player's team */
static int pawn_SetTeam(lua_State *L)
{
    GcPawn *p = (GcPawn *)self_pawn(L);
    p->team = (int8_t)luaL_checkinteger(L, 2);
    return 0;
}
/* SetShield(b) (Mission_Shields, Mission_Hacking), SetHealth(n)
   (Mission_Repair: each mech starts at 1), SetInfected(b) (N1) */
static int pawn_SetShield(lua_State *L) { return set_flag(L, GC_PAWN_SHIELD); }
static int pawn_SetHealth(lua_State *L)
{
    ((GcPawn *)self_pawn(L))->health = (int16_t)luaL_checkinteger(L, 2);
    return 0;
}
static int pawn_SetInfected(lua_State *L)
{
    ((GcPawn *)self_pawn(L))->mites = lua_isnone(L, 2) || lua_toboolean(L, 2);
    return 0;
}
static int pawn_IsInfected(lua_State *L)
{
    lua_pushboolean(L, self_pawn(L)->mites != 0);
    return 1;
}
/* IsCorpse(): a unit whose type leaves a wreck (Corpse = true), alive too
   (askdiff 2026-12-25: 42 of 42 units, 447 others false), and a destroyed mech
   (lab probe teams 2026-12-25: 2 of 2). */
static int pawn_IsCorpse(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    lua_pushboolean(L, (p->flags & GC_PAWN_CORPSE) != 0 || (p->health <= 0 && (p->flags & GC_PAWN_MECH) != 0));
    return 1;
}
/* GetShotsRemaining(): the uses left of the unit's Limited weapons, all
   together (Mission_Missiles: ShotsUsed = 4 - it, for a unit with two
   weapons of 2 uses each). */
static int pawn_GetShotsRemaining(lua_State *L)
{
    int32_t id = self_pawn(L)->id;
    int n = 0;
    push_type_field(L, self_pawn(L), "SkillList");
    for (int i = 1; lua_istable(L, -1); i++) {
        lua_rawgeti(L, -1, i);
        if (!lua_isstring(L, -1)) {
            lua_pop(L, 1);
            break;
        }
        lua_getglobal(L, "gc_uses_left");
        lua_pushinteger(L, id);
        lua_pushvalue(L, -3);
        lua_call(L, 2, 1);
        n += (int)lua_tointeger(L, -1);
        lua_pop(L, 2);
    }
    lua_pushinteger(L, n);
    return 1;
}
/* the unit leaves the board alive: no kill, no death effect (gc_dead_counted:
   gs_note_events does not count it) */
static int leave_board(lua_State *L)
{
    GcState *st = state(L);
    int32_t id = self_pawn(L)->id;
    lua_getglobal(L, "gc_dead_counted");
    if (lua_istable(L, -1)) {
        lua_pushboolean(L, 1);
        lua_rawseti(L, -2, id);
    }
    lua_pop(L, 1);
    gc_pawn_remove(st, id);
    return 0;
}
/* Kill(b) (the mission end's debris rows): the unit dies */
static int pawn_Kill(lua_State *L)
{
    ((GcPawn *)self_pawn(L))->health = 0;
    return 0;
}
/* SetFrozen(b): the mission scripts freeze their bots at the start (Mission_Stasis) */
static int pawn_SetFrozen(lua_State *L)
{
    /* the tile goes with it (corpus: 3095 of 3095 frozen units on a frozen
       tile, 0 of 22782 others) */
    const GcPawn *p = self_pawn(L);
    if (gc_in_board(state(L), p->pos)) {
        GcTile *t = gc_tile(state(L), p->pos);
        t->flags = (uint16_t)(lua_isnone(L, 2) || lua_toboolean(L, 2) ? t->flags | GC_TILE_FROZEN : t->flags & ~GC_TILE_FROZEN);
    }
    return set_flag(L, GC_PAWN_FROZEN);
}
/* SetPowered(b): no result (api samples, log 0614: 3 of 3); unpowered: the
   core's GC_PAWN_UNPOWERED */
/* A neutral unit the script powers acts in the enemy phase from then on,
   active at once: the satellite rocket (Mission_Satellite NextTurn powers it
   at the enemy turn start; log 0729 frame 81756: the rocket's own action in
   that enemy phase, Rocket_Launch queued, fired at the next enemy phase;
   tester 2026-12-03: "satellite launches never happened") */
static int pawn_SetPowered(lua_State *L)
{
    GcPawn *p = (GcPawn *)self_pawn(L);
    if (lua_toboolean(L, 2)) {
        int was = (p->flags & GC_PAWN_UNPOWERED) != 0;
        p->flags &= ~(uint32_t)GC_PAWN_UNPOWERED;
        if (was && (p->flags & GC_PAWN_NEUTRAL) && p->team != GC_TEAM_ENEMY && p->health > 0)
            p->flags |= GC_PAWN_ENEMY_ACTIVE | GC_PAWN_ACTIVE;
    } else
        p->flags |= GC_PAWN_UNPOWERED;
    return 0;
}

/* IsPowered(): false only after SetPowered(false); an inactive, frozen or
   shielded unit is powered (lab probe powered 2026-12-22, 17 of 17). */
static int pawn_IsPowered(lua_State *L)
{
    lua_pushboolean(L, !(self_pawn(L)->flags & GC_PAWN_UNPOWERED));
    return 1;
}

/* GetBaseMove, IsJumper, IsBurrower: the type's MoveSpeed with the mech's
   move bonus (lab probe luaobj 2026-12-25: an IgniteMech, type 3, base 4),
   Jumper, Burrows; GetMoveSpeed: 0 while a web holds the unit (IsGrappled),
   else the base; ice changes nothing (lab probe 2026-12-22: 43 units of 25
   types). */
static lua_Integer base_move(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    push_type_field(L, p, "MoveSpeed");
    lua_Integer n = lua_tointeger(L, -1);
    lua_getglobal(L, "gc_move_bonus");
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, p->id);
        n += lua_tointeger(L, -1);
    }
    return n;
}

static int pawn_GetBaseMove(lua_State *L)
{
    lua_pushinteger(L, base_move(L));
    return 1;
}

static int pawn_GetMoveSpeed(lua_State *L)
{
    const GcPawn *p = self_pawn(L);
    if (gc_webbed(state(L), p)) {
        lua_pushinteger(L, 0);
        return 1;
    }
    lua_pushinteger(L, base_move(L) + gs_skill_move(gs_of_L(L), state(L), p));
    return 1;
}

static int pawn_IsJumper(lua_State *L)
{
    push_type_field(L, self_pawn(L), "Jumper");
    lua_pushboolean(L, lua_toboolean(L, -1));
    return 1;
}

static int pawn_IsBurrower(lua_State *L)
{
    push_type_field(L, self_pawn(L), "Burrows");
    lua_pushboolean(L, lua_toboolean(L, -1));
    return 1;
}

static int pawn_IsGrappled(lua_State *L)
{
    lua_pushboolean(L, gc_webbed(state(L), self_pawn(L)));
    return 1;
}

/* The training battle's own calls (Mission_Tutorial; VM 2026-12-24, log 1539):
   SetPriorityTarget(p) and SetMoveSpeed(0) stay for the whole battle (the
   Hornet at (5,4) aimed at (4,4) in 5 of 5 turns; the Firefly pushed off its
   place never moved again). They are kept in the live mission's gc_orders
   (so saves, undo and Reset Turn have them): { [id] = { move, x, y } }. */
static void push_orders(lua_State *L, int32_t id, int make)
{
    lua_pushstring(L, "gc_live_mission"); /* raw: no error without a mission */
    lua_rawget(L, LUA_GLOBALSINDEX);
    if (!lua_istable(L, -1))
        goto none;
    lua_pushstring(L, "gc_orders");
    lua_rawget(L, -2);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        if (!make)
            goto none;
        lua_newtable(L);
        lua_pushstring(L, "gc_orders");
        lua_pushvalue(L, -2);
        lua_rawset(L, -4);
    }
    lua_remove(L, -2);
    lua_rawgeti(L, -1, (int)id);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        if (!make)
            goto none;
        lua_newtable(L);
        for (int k = 1; k <= 3; k++)
            lua_pushinteger(L, -1), lua_rawseti(L, -2, k);
        lua_pushvalue(L, -1);
        lua_rawseti(L, -3, (int)id);
    }
    lua_remove(L, -2);
    return;
none:
    lua_pop(L, 1);
    lua_pushnil(L);
}

int gs_pawn_orders(GsScript *gs, int32_t id, GcPoint *target)
{
    lua_State *L = gs_lua(gs);
    int v[3] = { -1, -1, -1 };
    push_orders(L, id, 0);
    for (int k = 0; k < 3 && lua_istable(L, -1); k++) {
        lua_rawgeti(L, -1, k + 1);
        v[k] = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    *target = (GcPoint){ (int8_t)v[1], (int8_t)v[2] };
    return v[0];
}

static int pawn_SetPriorityTarget(lua_State *L)
{
    int x = -1, y = -1;
    const int32_t *u = luaL_checkudata(L, 1, PAWN_MT);
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Pawn:SetPriorityTarget: Point expected");
    if (!lua_istable(L, (push_orders(L, *u, x >= 0), lua_gettop(L))))
        return 0;
    lua_pushinteger(L, x);
    lua_rawseti(L, -2, 2);
    lua_pushinteger(L, y);
    lua_rawseti(L, -2, 3);
    return 0;
}

static int pawn_SetMoveSpeed(lua_State *L)
{
    const int32_t *u = luaL_checkudata(L, 1, PAWN_MT);
    int n = (int)luaL_checkinteger(L, 2);
    push_orders(L, *u, 1);
    if (lua_istable(L, -1)) {
        lua_pushinteger(L, n);
        lua_rawseti(L, -2, 1);
    }
    return 0;
}

/* Pawn:SetMech(): a unit of the player's squad. Its id becomes the next free
   mech's (0, 1, 2: the squad's places); the script's object follows it */
static int pawn_SetMech(lua_State *L)
{
    int32_t *u = luaL_checkudata(L, 1, PAWN_MT);
    GcState *st = state(L);
    GcPawn p = *self_pawn(L);
    int32_t id = 0;
    while (id < 3 && gc_pawn_find(st, id))
        id++;
    if (id < 3) {
        gc_pawn_remove(st, p.id);
        p.id = id;
    }
    p.flags |= GC_PAWN_MECH | GC_PAWN_ACTIVE;
    p.team = GC_TEAM_PLAYER;
    if (id < 3) {
        if (!gc_pawn_add(st, &p))
            return luaL_error(L, "too many pawns");
        *u = id;
    } else
        *self_pawn(L) = p;
    return 0;
}

/* what the player does now (GsTipDesk: play mode fills it) */
static int pawn_IsSelected(lua_State *L)
{
    lua_pushboolean(L, gs_tip_desk(gs_of_L(L))->selected == self_pawn(L)->id);
    return 1;
}
static int pawn_IsWeaponArmed(lua_State *L)
{
    lua_pushboolean(L, gs_tip_desk(gs_of_L(L))->armed == self_pawn(L)->id);
    return 1;
}
static int pawn_GetArmedWeaponId(lua_State *L)
{
    const GsTipDesk *d = gs_tip_desk(gs_of_L(L));
    lua_pushinteger(L, d->armed == self_pawn(L)->id ? d->armed_weapon : -1);
    return 1;
}
static int pawn_IsUndoPossible(lua_State *L)
{
    lua_pushboolean(L, gs_tip_desk(gs_of_L(L))->undo == self_pawn(L)->id);
    return 1;
}
static int pawn_IsBusy(lua_State *L)
{
    lua_pushboolean(L, gs_tip_desk(gs_of_L(L))->busy == self_pawn(L)->id);
    return 1;
}

static const luaL_Reg pawn_methods[] = {
    { "SetPriorityTarget", pawn_SetPriorityTarget }, { "SetMoveSpeed", pawn_SetMoveSpeed }, { "SetMech", pawn_SetMech },
    { "IsSelected", pawn_IsSelected }, { "IsWeaponArmed", pawn_IsWeaponArmed }, { "GetArmedWeaponId", pawn_GetArmedWeaponId },
    { "IsUndoPossible", pawn_IsUndoPossible }, { "IsBusy", pawn_IsBusy },
    { "SetShield", pawn_SetShield }, { "SetHealth", pawn_SetHealth }, { "SetInfected", pawn_SetInfected },
    { "IsInfected", pawn_IsInfected }, { "IsCorpse", pawn_IsCorpse }, { "GetShotsRemaining", pawn_GetShotsRemaining },
    { "Retreat", leave_board }, { "FlyAway", leave_board }, { "Kill", pawn_Kill },
    { "GetBaseMove", pawn_GetBaseMove }, { "GetMoveSpeed", pawn_GetMoveSpeed }, { "IsJumper", pawn_IsJumper },
    { "IsBurrower", pawn_IsBurrower }, { "IsGrappled", pawn_IsGrappled },
    { "SetBoosted", pawn_SetBoosted }, { "SetAcid", pawn_SetAcid }, { "SetNeutral", pawn_SetNeutral }, { "SetFrozen", pawn_SetFrozen }, { "SetActive", pawn_SetActive }, { "SetMissionCritical", pawn_SetMissionCritical }, { "SetTeam", pawn_SetTeam }, { "SetPowered", pawn_SetPowered },
    { "GetId", pawn_GetId },       { "GetType", pawn_GetType },   { "GetSpace", pawn_GetSpace },
    { "GetDangerScore", pawn_GetDangerScore }, { "IsNonGridStructure", pawn_IsNonGridStructure },
    { "IsTempUnit", pawn_IsTempUnit }, { "GetCustomPositionScore", pawn_GetCustomPositionScore },
    { "IsRanged", pawn_IsRanged }, { "IsAvoidingMines", pawn_IsAvoidingMines },
    { "GetHealth", pawn_GetHealth }, { "IsDamaged", pawn_IsDamaged }, { "GetTeam", pawn_GetTeam }, { "IsShield", pawn_IsShield },
    { "IsFrozen", pawn_IsFrozen }, { "IsFire", pawn_IsFire },     { "IsAcid", pawn_IsAcid },
    { "IsPowered", pawn_IsPowered }, { "IsDead", pawn_IsDead },     { "IsActive", pawn_IsActive }, { "IsMech", pawn_IsMech },
    { "IsFlying", pawn_IsFlying }, { "IsGuarding", pawn_IsGuarding }, { "IsAbility", pawn_IsAbility }, { "IsBoosted", pawn_IsBoosted },
    { "GetPathProf", pawn_GetPathProf }, { NULL, NULL },
};

/* ---- Board ---- */

/* A tile one step past an edge (not a corner) reads as this tile: recorder
 * v27 board_probe (log 0103, tiles (-1,3) (8,4) (3,-1) (5,8)): GetTerrain 0,
 * GetHealth 4, GetPawnTeam 2, GetPawn nil, IsTerrain(p, 0) true, every Is*
 * flag false, IsBlocked true (profiles 0, 1 and 3). Farther out and at a
 * corner the same (lab probe 2026-12-22: 9 tiles, (-100,3) to (20,20), 19
 * methods). */
static GcTile g_edge = { .terrain = 0, .health = 4 };

/* The tile of the Point argument at idx; &g_edge outside the board. */
static GcTile *arg_tile(lua_State *L, int idx, const char *name)
{
    int x, y;
    if (!gs_to_point(L, idx, &x, &y))
        luaL_error(L, "Board:%s: Point expected", name);
    GcState *st = state(L);
    if (x < 0 || y < 0 || x >= st->width || y >= st->height)
        return &g_edge;
    return gc_tile(st, (GcPoint){ (int8_t)x, (int8_t)y });
}

static int board_GetSize(lua_State *L)
{
    const GcState *st = state(L);
    gs_push_point(L, st->width, st->height);
    return 1;
}

static int board_GetTerrain(lua_State *L)
{
    lua_pushinteger(L, arg_tile(L, 2, "GetTerrain")->terrain);
    return 1;
}

/* GetHealth is logged for buildings, mountains and ice only (recorder v9). */
static int board_GetHealth(lua_State *L)
{
    const GcTile *t = arg_tile(L, 2, "GetHealth");
    if (t != &g_edge && !(t->flags & GC_TILE_BUILDING) && t->terrain != T_MOUNTAIN && t->terrain != T_ICE)
        return not_measured(L, "Board", "GetHealth on a tile that is not a building, mountain or ice");
    lua_pushinteger(L, t->health);
    return 1;
}

#define TILE_FLAG(name, bit)                                                                                           \
    static int board_##name(lua_State *L)                                                                              \
    {                                                                                                                  \
        lua_pushboolean(L, (arg_tile(L, 2, #name)->flags & (bit)) != 0);                                               \
        return 1;                                                                                                      \
    }
TILE_FLAG(IsFire, GC_TILE_FIRE)
TILE_FLAG(IsSmoke, GC_TILE_SMOKE)
TILE_FLAG(IsAcid, GC_TILE_ACID)
TILE_FLAG(IsFrozen, GC_TILE_FROZEN)
TILE_FLAG(IsCracked, GC_TILE_CRACKED)
TILE_FLAG(IsPod, GC_TILE_POD)
TILE_FLAG(IsBuilding, GC_TILE_BUILDING)
TILE_FLAG(IsItem, GC_TILE_ITEM)
TILE_FLAG(IsSpawning, GC_TILE_SPAWNING)

/* Board:GetPawn(id) (the recorder's form). The Point form is not measured. */
static const GcPawn *pawn_at(const GcState *st, GcPoint p);
static GcPoint arg_point(lua_State *L, int idx, const char *name);

/* GetPawn(id), and GetPawn(Point): the pawn on the tile (API samples, logs
 * 0095 to 0102: 27 of 27 with a pawn on the tile); nil on an empty tile
 * (recorder v30 board_probe). */
static int board_GetPawn(lua_State *L)
{
    if (lua_type(L, 2) != LUA_TNUMBER) {
        if (arg_tile(L, 2, "GetPawn") == &g_edge) {
            lua_pushnil(L);
            return 1;
        }
        const GcPawn *q = pawn_at(state(L), arg_point(L, 2, "GetPawn"));
        if (!q) {
            lua_pushnil(L); /* an empty tile: nil (recorder v30 board_probe, log 0106) */
            return 1;
        }
        push_pawn(L, q->id);
        return 1;
    }
    int32_t id = (int32_t)lua_tointeger(L, 2);
    if (!gc_pawn_find(state(L), id)) {
        /* M1: nil, as for an empty tile. Mission_Satellite counts a rocket
           that flew away by GetPawn(id) == nil; checked against the game's
           goal_result. PROVISIONAL. */
        lua_pushnil(L);
        return 1;
    }
    push_pawn(L, id);
    return 1;
}

/* ---- methods measured by the API samples (G4 step 2,
 * tools/convert/api_samples.py; counts in docs/research/g4-plan.md) ---- */

/* The pawn that stands on tile p (its own tile or an extra tile), or NULL. */
static const GcPawn *pawn_at(const GcState *st, GcPoint p)
{
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *q = &st->pawns[i];
        if (q->pos.x == p.x && q->pos.y == p.y)
            return q;
        for (int k = 0; k < q->extra_count; k++)
            if (q->pos.x + q->extra[k].x == p.x && q->pos.y + q->extra[k].y == p.y)
                return q;
    }
    return NULL;
}

static GcPoint arg_point(lua_State *L, int idx, const char *name)
{
    int x, y;
    if (!gs_to_point(L, idx, &x, &y))
        luaL_error(L, "Board:%s: Point expected", name);
    return (GcPoint){ (int8_t)x, (int8_t)y };
}

static int live(const GcPawn *q)
{
    return q->health > 0 && !(q->flags & GC_PAWN_DEAD);
}

enum { TEAM_NONE = 2 }; /* GetPawnTeam of an empty tile (samples) */

static int board_GetPawnTeam(lua_State *L)
{
    arg_tile(L, 2, "GetPawnTeam");
    const GcPawn *q = pawn_at(state(L), arg_point(L, 2, "GetPawnTeam"));
    lua_pushinteger(L, q ? q->team : TEAM_NONE);
    return 1;
}

/* any tile off the board (also further than one tile out): weapon upgrades
   with more range ask (Science_Swap_B: (3,9)). IsBlocked: true (api samples,
   logs 0601 to 0707: 2 of 2 off-board calls). IsPawnSpace: false (lab probe
   boardask 2026-12-23: 3 of 3). */
static int off_board(lua_State *L, int idx)
{
    int x, y;
    const GcState *st = state(L);
    return gs_to_point(L, idx, &x, &y) && (x < 0 || y < 0 || x >= st->width || y >= st->height);
}

static int board_IsPawnSpace(lua_State *L)
{
    if (off_board(L, 2)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const GcTile *t = arg_tile(L, 2, "IsPawnSpace");
    const GcPawn *q = pawn_at(state(L), arg_point(L, 2, "IsPawnSpace"));
    /* M12b: not for a wreck in a chasm (log 1407: a Beetle charged in, no hit row) */
    lua_pushboolean(L, q && !(t->terrain == 9 && q->health <= 0));
    return 1;
}

static int board_IsPawnTeam(lua_State *L)
{
    arg_tile(L, 2, "IsPawnTeam");
    const GcPawn *q = pawn_at(state(L), arg_point(L, 2, "IsPawnTeam"));
    int team = (int)luaL_checkinteger(L, 3);
    /* TEAM_MECH 4: a mech, destroyed too (VM 2026-12-23, `wreckask`) */
    lua_pushboolean(L, q && (team == 4 ? (q->flags & GC_PAWN_MECH) != 0 : q->team == team));
    return 1;
}

/* IsEdge(p): a tile in the outer ring of the board (API samples, logs 0110
 * to 0115: 18 of 18). Off the board: not measured. */
static int board_IsEdge(lua_State *L)
{
    const GcState *st = state(L);
    if (lua_isnoneornil(L, 2)) { /* PROVISIONAL (AE campaign, seed 1 of 10): Mission_Belt asks past the end of a short
                                    path; evidence to close: such a board in a recording */
        lua_pushboolean(L, 0);
        return 1;
    }
    GcPoint p = arg_point(L, 2, "IsEdge");
    if (!gc_in_board(st, p))
        return not_measured(L, "Board", "IsEdge off the board");
    lua_pushboolean(L, p.x == 0 || p.y == 0 || p.x == st->width - 1 || p.y == st->height - 1);
    return 1;
}

/* GetPawnSpace(id): the pawn's tile (API samples, logs 0110 to 0115: 24 of
 * 24 equal to the state); a wreck too: its tile (lab probe stops 2026-12-23).
 * An id not in the state (Mission_Shields asks for
 * its generator after a mech's landing destroyed it): (-1, -1), PROVISIONAL. */
static int board_GetPawnSpace(lua_State *L)
{
    const GcPawn *q = gc_pawn_find(state(L), (int32_t)luaL_checkinteger(L, 2));
    gs_push_point(L, q ? q->pos.x : -1, q ? q->pos.y : -1);
    return 1;
}

/* Board:IsTargeted(p): whether p is in the targeted set (gs_set_targeted).
 * G7 step 6a: the recorder's 'targeted' lists are this call's results, so the
 * set is the measurement; who makes the set in our engine is the caller's
 * part (the score check passes the logged set). */
static int board_IsTargeted(lua_State *L)
{
    GcPoint p = arg_point(L, 2, "IsTargeted");
    lua_pushlightuserdata(L, (void *)&TARGET_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (!lua_istable(L, -1))
        return not_measured(L, "Board", "IsTargeted without the targeted tiles (gs_set_targeted)");
    lua_rawgeti(L, -1, p.x * 256 + p.y);
    lua_pushboolean(L, lua_toboolean(L, -1));
    return 1;
}

/* Board:SetDangerous(p): 507 api_samples, one Point each; in the scripts only
 * the final battle's environment calls it. Board:IsDangerous(p): whether p is
 * in that set. 600 api_samples: 599 false with no SetDangerous call; 1 true
 * on a Mission_Teleporter board with no SetDangerous call (log 0339, tile
 * (5, 5)): a teleport pad is dangerous (G5 result 15: the game scores the pads
 * of the matched log 0601 battles -10).
 * The tile stays dangerous with no further call (lab probe danger 2026-12-25:
 * 6 s of one player turn). PROVISIONAL: that a new turn ends it; the set lasts
 * until gs_clear_dangerous. */
static int board_SetDangerous(lua_State *L)
{
    GcPoint p = arg_point(L, 2, "SetDangerous");
    lua_pushlightuserdata(L, (void *)&DANGER_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushlightuserdata(L, (void *)&DANGER_KEY);
        lua_pushvalue(L, -2);
        lua_rawset(L, LUA_REGISTRYINDEX);
    }
    lua_pushboolean(L, 1);
    lua_rawseti(L, -2, p.x * 256 + p.y);
    return 0;
}

static int board_IsDangerous(lua_State *L)
{
    GcPoint p = arg_point(L, 2, "IsDangerous");
    if (gc_tele_pad(state(L), p) >= 0) {
        lua_pushboolean(L, 1);
        return 1;
    }
    lua_pushlightuserdata(L, (void *)&DANGER_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (!lua_istable(L, -1)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_rawgeti(L, -1, p.x * 256 + p.y);
    lua_pushboolean(L, lua_toboolean(L, -1));
    return 1;
}

/* Board:IsDangerousItem(p): 600 api_samples (logs 0330 to 0490): true on the
 * one tile with an item (flag 128, an Item_Mine board, log 0333), false on
 * 599 tiles with no item. The Advanced Edition repair mine (Item_Repair_Mine)
 * too (lab probe platform 2026-12-23: 3 of 3). */
static int board_IsDangerousItem(lua_State *L)
{
    const GcState *st = state(L);
    GcPoint p = arg_point(L, 2, "IsDangerousItem");
    if (!gc_in_board(st, p)) { /* no item there (PROVISIONAL; the error took the enemy's whole move) */
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, (gc_tile((GcState *)st, p)->flags & GC_TILE_ITEM) != 0);
    return 1;
}

/* IsSafe(p): true only on an empty, untargeted tile of terrain 0, 2, 5, 6 or 7
 * with no tile flag or only the cracked flag. Recorder v40 'extra' safe maps
 * (logs 0116 and 0117, 118592 tiles, 90 kinds of terrain, flags, unit and
 * target, no kind mixed) and the lab probe stops (2026-12-23: 64 tiles, 31
 * kinds, buildings and rubble with smoke, fire and acid too): no exception. A
 * train also covers its extra tile. The targeted tiles: gs_set_targeted. */
static int board_IsSafe(lua_State *L)
{
    const GcState *st = state(L);
    GcPoint p = arg_point(L, 2, "IsSafe");
    if (!gc_in_board(st, p))
        return not_measured(L, "Board", "IsSafe off the board");
    const GcTile *t = gc_tile((GcState *)st, p);
    lua_pushlightuserdata(L, (void *)&TARGET_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (!lua_istable(L, -1))
        return not_measured(L, "Board", "IsSafe without the targeted tiles (gs_set_targeted)");
    lua_rawgeti(L, -1, p.x * 256 + p.y);
    int targeted = lua_toboolean(L, -1);
    lua_pop(L, 2);
    int ground = t->terrain == 0 || t->terrain == 2 || t->terrain == 5 || t->terrain == 6 || t->terrain == 7;
    lua_pushboolean(L, ground && !(t->flags & ~GC_TILE_CRACKED) && !targeted && !pawn_at(st, p));
    return 1;
}

static int board_IsTerrain(lua_State *L)
{
    int want = (int)luaL_checkinteger(L, 3), x, y;
    const GcTile *t = arg_tile(L, 2, "IsTerrain");
    if (want == 14) /* lava: GetTerrain says 3 (the cave's third event starts from it) */
        lua_pushboolean(L, gs_to_point(L, 2, &x, &y) && gc_is_lava(state(L), (GcPoint){ (int8_t)x, (int8_t)y }));
    else
        lua_pushboolean(L, t->terrain == want);
    return 1;
}

/* IsBlocked(p, profile): measured for every profile 0 to 127 in the game (VM
 * lab probe `pathprof`, 2026-12-23): only its low four bits count (the team
 * in the high ones does not); recorder path_probe and tile_probe agree.
 *   an enemy unit (team 6), a mountain: always
 *   any other unit, a building: all but 9 (PATH_PHASING); a unit also blocks 25, 41, ...
 *   water and lava: 0 (ground) and 7 (burrower)
 *   ice: 7
 *   a chasm: all but 1 (flyer), 3 (projectile), 5, 8 and 9
 *   road, sand, forest, rubble: never */
static int hole_blocks(int low) { return low != 1 && low != 3 && low != 5 && low != 8 && low != 9; }

/* IsBlocked's rules for tile at (on the board) and profile (-1: none) */
static int blocked_at(lua_State *L, GcPoint at, int profile)
{
    const GcTile *t = gc_tile(state(L), at);
    const GcPawn *q;
    int blocked;
    if (!t)
        blocked = 1;
    else if ((q = pawn_at(state(L), at)) && !(t->terrain == 9 && q->health <= 0)) {
        /* M12b: a wreck in a chasm does not block (logs 1396, 1405: a Firefly
           shot flew over it, a Beetle charged into the chasm); on ground it
           does (corpus 2026-12-23: 83 of 83 shots stop at it) */
        blocked = (q->team == 6 && !(q->flags & GC_PAWN_MECH)) || profile != 9;
    }
    else if (t->terrain == T_MOUNTAIN)
        blocked = 1;
    else if ((t->flags & GC_TILE_BUILDING) || t->terrain == T_BUILDING) /* M1: terrain 1 blocks at any health
                                                                    (v51 tileprobe: 11850 of 11850 tiles) */
        blocked = profile < 0 || (profile & 15) != 9;
    else if (t->terrain == T_WATER)
        blocked = profile >= 0 ? (profile & 15) == 0 || (profile & 15) == 7 : (not_measured(L, "Board", "IsBlocked without a profile"), 0);
    else if (t->terrain == T_ICE) /* M1, v51 tileprobe: 103 blocked 224 of 224, 96 97 98 102 free 986 of 986 */
        blocked = profile >= 0 && (profile & 15) == 7;
    else if (t->terrain == 9)
        blocked = profile >= 0 ? hole_blocks(profile & 15) : (not_measured(L, "Board", "IsBlocked without a profile"), 0);
    else if (t->terrain == 0 || t->terrain == 2 || t->terrain == 6 || t->terrain == 7)
        blocked = 0; /* terrain 2: v38 tile_probe, log 0115, 2 of 2 tiles (flags 0 and acid) */
    else /* other terrain: not probed */
        return luaL_error(L, "Board:IsBlocked on terrain %d: not measured yet (G4)", t->terrain);
    return blocked;
}

static int board_IsBlocked(lua_State *L)
{
    if (off_board(L, 2)) {
        lua_pushboolean(L, 1);
        return 1;
    }
    const GcTile *t = arg_tile(L, 2, "IsBlocked");
    int profile = (int)luaL_optinteger(L, 3, -1);
    lua_pushboolean(L, t == &g_edge ? 1 : blocked_at(L, arg_point(L, 2, "IsBlocked"), profile));
    return 1;
}

/* GetPath(p1, p2, profile): the core's shortest path (gc_shortest_path), both
 * ends included, as a PointList; empty when there is none. The team is in the
 * profile (16: 1, 32: 2, 96: 6); without one every unit blocks. */
static int board_GetPath(lua_State *L)
{
    const GcState *st = state(L);
    GcPoint s = arg_point(L, 2, "GetPath"), e = arg_point(L, 3, "GetPath"), path[GC_BOARD_MAX * GC_BOARD_MAX];
    int profile = (int)luaL_optinteger(L, 4, 0);
    GcPawn me;
    memset(&me, 0, sizeof me);
    me.team = (int8_t)(profile >= 96 ? 6 : profile >= 32 ? 2 : profile >= 16 ? 1 : -1);
    int n = gc_shortest_path(st, &me, s, e, profile, path, GC_BOARD_MAX * GC_BOARD_MAX);
    int same = s.x == e.x && s.y == e.y && gc_in_board(st, s);
    lua_getglobal(L, "PointList");
    lua_call(L, 0, 1);
    for (int i = 0; i <= n && (n > 0 || same); i++) {
        GcPoint c = i ? path[i - 1] : s;
        lua_getfield(L, -1, "push_back");
        lua_pushvalue(L, -2);
        gs_push_point(L, c.x, c.y);
        lua_call(L, 2, 0);
    }
    return 1;
}

/* GetReachable(p, distance, profile): the tiles the unit on p reaches, by x,
 * then y (lab probe 2026-12-22: 27 lists of 9 units). */
static int board_GetReachable(lua_State *L)
{
    const GcState *st = state(L);
    GcPoint p = arg_point(L, 2, "GetReachable");
    const GcPawn *q = pawn_at(st, p);
    static GcPointSet set;
    if (!q || gc_reachable(st, q->id, (int)luaL_checkinteger(L, 3), (int)luaL_checkinteger(L, 4), &set) < 0)
        return not_measured(L, "Board", "GetReachable from a tile without a unit");
    lua_getglobal(L, "PointList");
    lua_call(L, 0, 1);
    for (int x = 0; x < st->width; x++)
        for (int y = 0; y < st->height; y++) {
            if (!gc_point_set_has(&set, (GcPoint){ (int8_t)x, (int8_t)y }))
                continue;
            lua_getfield(L, -1, "push_back");
            lua_pushvalue(L, -2);
            gs_push_point(L, x, y);
            lua_call(L, 2, 0);
        }
    return 1;
}

/* IsPowered and IsDamaged: false one step past an edge (board_probe). */
static const GcTile *arg_building(lua_State *L, const char *name)
{
    const GcTile *t = arg_tile(L, 2, name);
    if (t != &g_edge && !(t->flags & GC_TILE_BUILDING)) {
        int x = 0, y = 0;
        gs_to_point(L, 2, &x, &y);
        luaL_error(L, "Board:%s on a tile that is not a building ((%d,%d) terrain %d health %d): not measured yet (G4)",
                   name, x, y, t->terrain, t->health);
    }
    return t;
}

static int board_IsPowered(lua_State *L)
{
    const GcTile *t = arg_building(L, "IsPowered");
    lua_pushboolean(L, t != &g_edge && t->health > 0);
    return 1;
}

/* IsCrackable(p): lab probe crackable 2026-12-22, a whole board of 64 tiles:
 * true on road and rubble (with a unit, acid or a crack-free floor), false on
 * water and buildings. Probe boardask 2026-12-23: true on sand, forest, ice
 * and a mountain too, false on a chasm. The four tiles of the Super Volcano:
 * false (log 1724: the Water Drill beside it left it alone). */
static int board_IsCrackable(lua_State *L)
{
    const GcTile *t = arg_tile(L, 2, "IsCrackable");
    int x = 9, y = 9, volcano = 0;
    if (t->terrain == 4 && gs_to_point(L, 2, &x, &y) && x < 2 && y < 2) {
        lua_pushstring(L, "gc_live_mission"); /* raw: no error without a mission */
        lua_rawget(L, LUA_GLOBALSINDEX);
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "ID");
            volcano = lua_isstring(L, -1) && strcmp(lua_tostring(L, -1), "Mission_Final") == 0;
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    lua_pushboolean(L, !volcano && !(t->flags & GC_TILE_BUILDING) && t->terrain != 1 && t->terrain != 3 && t->terrain != 9); /* outside the board: true */
    return 1;
}

static int board_IsDamaged(lua_State *L)
{
    /* a mountain (Mission_Final's super volcano: the script makes a damaged
       one a full mountain again): damaged below its 2 health; rubble (a
       destroyed mountain) counts as damaged. Lab probe boardask 2026-12-23:
       rubble true; a whole mountain, water, a chasm, ice, sand, forest false */
    const GcTile *mt = arg_tile(L, 2, "IsDamaged");
    if (mt != &g_edge && !(mt->flags & GC_TILE_BUILDING) && (mt->terrain == 4 || mt->terrain == 2)) {
        lua_pushboolean(L, mt->terrain == 2 || mt->health < 2);
        return 1;
    }
    if (mt == &g_edge || (!(mt->flags & GC_TILE_BUILDING) && mt->terrain != 1)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const GcTile *t = arg_building(L, "IsDamaged");
    lua_pushboolean(L, t->health <= 0);
    return 1;
}

static int board_IsPawnAlive(lua_State *L)
{
    const GcPawn *q = gc_pawn_find(state(L), (int32_t)luaL_checkinteger(L, 2));
    lua_pushboolean(L, q && live(q));
    return 1;
}

enum { TEAM_ENEMY_MAJOR = -1 };

/* as minor_type; 0 for a type that is not loaded */
int gs_minor_type(lua_State *L, const char *type)
{
    lua_getglobal(L, type);
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "Minor");
        lua_remove(L, -2);
    }
    int minor = lua_isboolean(L, -1) && lua_toboolean(L, -1);
    lua_pop(L, 1);
    return minor;
}

/* 1 when the pawn's type table (the game's scripts) has Minor = true; an
 * error when the type table is not loaded. */
static int minor_type(lua_State *L, const GcPawn *q)
{
    lua_getglobal(L, q->type);
    if (!lua_istable(L, -1))
        luaL_error(L, "Board:GetPawnCount: type %s not loaded (game scripts): not measured", q->type);
    lua_getfield(L, -1, "Minor");
    int minor = lua_toboolean(L, -1);
    lua_pop(L, 2);
    return minor;
}

/* GetPawnCount(team): live pawns of the team. TEAM_ENEMY_MAJOR (-1): live
 * Vek whose type is not Minor, less ONE when any of them is frozen, however
 * many are. Measured on the new spawn marks of 1118 enemy turns (corpus,
 * 2026-12-23; the count is asked in Mission:GetSpawnCount): no frozen unit
 * 1078 of 1078; with one or more 39 of 40 (all counted 25, no frozen one
 * counted 34; two or more frozen: 16 of 16 against 7 and 10), and in the one
 * miss the unit froze in that same enemy turn. A frozen Minor type and the
 * count of the whole team with a frozen unit are not measured. */
static int board_GetPawnCount(lua_State *L)
{
    const GcState *st = state(L);
    int team = (int)luaL_checkinteger(L, 2), n = 0, frozen = 0;
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *q = &st->pawns[i];
        if (!live(q))
            continue;
        if (team == TEAM_ENEMY_MAJOR) {
            int major = q->team == GC_TEAM_ENEMY && !minor_type(L, q);
            n += major;
            frozen |= major && (q->flags & GC_PAWN_FROZEN);
        } else {
            n += q->team == team;
        }
    }
    lua_pushinteger(L, n - frozen);
    return 1;
}

/* GetPawns(team): the ids of the team's pawns. Recorder v43 samples, log
 * 0120: 849 of 849 are the team's pawns of GetPawns(TEAM_ANY), in its order;
 * all with team 6 (TEAM_ENEMY); the board had pawns of teams 1, 2 and 6, dead
 * pawns only of teams 1 and 2. Other team arguments and a dead pawn of the
 * asked team are not measured. PROVISIONAL: the ids come in id order (the
 * core state's order); the game's order is the order in which pawns came
 * onto the board (a pawn that leaves keeps the others in place), which the
 * state does not hold: 828 of the 849 lists are in id order. */
static int board_GetPawns(lua_State *L)
{
    const GcState *st = state(L);
    int team = (int)luaL_checkinteger(L, 2), n = 0;
    /* TEAM_ENEMY 6: measured (api samples). TEAM_PLAYER 1: the team's pawns,
       mechs and mission units too; TEAM_MECH 4: the mechs; TEAM_ANY 2: every
       pawn (lab probe teams 2026-12-25) */
    if (team != GC_TEAM_ENEMY && team != 1 && team != 4 && team != 2)
        return luaL_error(L, "Board:GetPawns(%d): not measured yet (G4)", team);
    int32_t ids[GC_PAWN_MAX];
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *q = &st->pawns[i];
        int in = team == 2 || (team == 4 ? (q->flags & GC_PAWN_MECH) != 0 : q->team == team);
        if (!in)
            continue;
        /* H4: a wreck counts (VM 2026-12-23, lab probe `wreckask`: 3 of 3 with
           one mech destroyed, TEAM_PLAYER and TEAM_MECH): the Repair Field and
           the repair drop revive it */
        int wreck = (q->flags & GC_PAWN_MECH) && !live(q);
        if (team != GC_TEAM_ENEMY && ((!live(q) && !wreck) || !gc_in_board(st, q->pos)))
            continue;
        if (!live(q) && !wreck)
            return not_measured(L, "Board", "GetPawns with a dead pawn of the team");
        ids[n++] = q->id;
    }
    gs_push_pawn_list(L, ids, n);
    return 1;
}

static int manhattan(GcPoint a, int x, int y)
{
    return abs(a.x - x) + abs(a.y - y);
}

static int board_GetDistanceToBuilding(lua_State *L)
{
    const GcState *st = state(L);
    GcPoint p = arg_point(L, 2, "GetDistanceToBuilding");
    int best = -1;
    for (int y = 0; y < st->height; y++)
        for (int x = 0; x < st->width; x++) {
            const GcTile *t = &st->tiles[y * st->width + x];
            if ((t->flags & GC_TILE_BUILDING) && t->health > 0 && (best < 0 || manhattan(p, x, y) < best))
                best = manhattan(p, x, y);
        }
    /* no building (the final battle): no sample; ScorePositioning only uses it
       through min(pawn, building) and (10 - closest) / 2, so any value of 10
       or more scores the same. 99, checked against the logged position
       scores of the final battles. */
    if (best < 0)
        best = 99;
    lua_pushinteger(L, best);
    return 1;
}

static int board_GetDistanceToPawn(lua_State *L)
{
    const GcState *st = state(L);
    GcPoint p = arg_point(L, 2, "GetDistanceToPawn");
    int team = (int)luaL_checkinteger(L, 3), best = -1;
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *q = &st->pawns[i];
        if (live(q) && q->team == team && gc_in_board(st, q->pos) &&
            (best < 0 || manhattan(p, q->pos.x, q->pos.y) < best))
            best = manhattan(p, q->pos.x, q->pos.y);
    }
    if (best < 0) /* no pawn of the team: as GetDistanceToBuilding (99) */
        best = 99;
    lua_pushinteger(L, best);
    return 1;
}

static int board_IsValid(lua_State *L)
{
    GcPoint p = arg_point(L, 2, "IsValid");
    lua_pushboolean(L, gc_in_board(state(L), p));
    return 1;
}

/* GetSimplePath(p1, p2): the straight line from p1 to p2, both included, as
 * a PointList; empty when a tile strictly between them holds a live pawn, a
 * building or a mountain (the end tile does not block). Recorder v30
 * path_probe, log 0106: 175 of 175 paths (straight lines of 1 to 3 steps,
 * 23 empty). Tiles passed between: terrain 0, 3 (water), 6 and 7, no tile
 * flags; ice (5) too (v32 path_probe, log 0108); acid, cracked and item
 * tiles too (path_probe across, logs 0110 to 0113: 3, 2 and 1); terrain 2
 * and chasm (9), fire, smoke, pod and spawning tiles too (v38 tile_probe
 * across, log 0115). Other cases were not probed: a diagonal, other terrain
 * or tile flags between. Never ask the real game for a diagonal: it stopped (2026-12-23). */
static int board_GetSimplePath(lua_State *L)
{
    const GcState *st = state(L);
    GcPoint a = arg_point(L, 2, "GetSimplePath"), b = arg_point(L, 3, "GetSimplePath");
    if (!gc_in_board(st, a) || !gc_in_board(st, b) || (a.x != b.x && a.y != b.y))
        return luaL_error(L, "Board:GetSimplePath (%d,%d) to (%d,%d), other than a straight line inside the board: "
                          "not measured yet (G4)", a.x, a.y, b.x, b.y);
    if (a.x == b.x && a.y == b.y) { /* an empty PointList (recorder v31 path_probe: 15 of 15) */
        lua_getglobal(L, "PointList");
        lua_call(L, 0, 1);
        return 1;
    }
    int dx = (b.x > a.x) - (b.x < a.x), dy = (b.y > a.y) - (b.y < a.y);
    int n = abs(b.x - a.x) + abs(b.y - a.y), blocked = 0;
    for (int i = 1; i < n; i++) {
        GcPoint p = { (int8_t)(a.x + dx * i), (int8_t)(a.y + dy * i) };
        const GcTile *t = gc_tile((GcState *)st, p);
        const GcPawn *q = pawn_at(st, p);
        /* a wreck blocks as a live unit (lab probe stops 2026-12-23: 4 of 4 lines) */
        if (q || (t->flags & GC_TILE_BUILDING) || t->terrain == T_MOUNTAIN || t->terrain == T_BUILDING) {
            blocked = 1;
            break;
        }
        /* path_probe "across" (logs 0110 to 0113): acid 3, cracked 2, item 1 tile passed */
        /* a frozen tile (flag 8, Mission_FreezeBldg) and a shield on the ground
           pass, as terrain 5 does: only what stands there blocks. A row cannot
           freeze or shield empty road (lab probe pathover 2026-12-25) */
        if ((t->flags & ~(GC_TILE_FIRE | GC_TILE_SMOKE | GC_TILE_ACID | GC_TILE_CRACKED | GC_TILE_POD | GC_TILE_ITEM |
                          GC_TILE_SPAWNING | GC_TILE_FROZEN | GC_TILE_SHIELD | GC_TILE_SECRET)) ||
            (t->terrain != 0 && t->terrain != 2 && t->terrain != 3 && t->terrain != 5 && t->terrain != 6 &&
             t->terrain != 7 && t->terrain != 9))
            return luaL_error(L, "Board:GetSimplePath past terrain %d flags %d: not measured yet (G4)", t->terrain,
                              t->flags);
    }
    lua_getglobal(L, "PointList");
    lua_call(L, 0, 1);
    for (int i = 0; !blocked && i <= n; i++) {
        lua_getfield(L, -1, "push_back");
        lua_pushvalue(L, -2);
        gs_push_point(L, a.x + dx * i, a.y + dy * i);
        lua_call(L, 2, 0);
    }
    return 1;
}

/* GetSimpleReachable(p, range, flag): the tiles in the four straight lines
 * from p, in the order up, right, down, left (DIR_UP .. DIR_LEFT); each line
 * goes to the board edge and ends after the first tile with a live pawn, a
 * building or a mountain (that tile is included; the blockers of
 * GetSimplePath). Recorder api_sample, logs 0100 to 0143 (G7 step 5, the
 * Punch Mech's target area): range 1: 206 of 206 lists equal, order too
 * (the in-board neighbours); range 2147483647: 25 of 25. Ranges 1 to 3, flag
 * false and true: lab probe reach 2026-12-22, 5 places, 30 of 30 lists, order
 * too. Flag true: each tile of a line that does not end it also gives the two
 * tiles beside it (x + 1, x - 1, or y + 1, y - 1); a blocked one that is not
 * at the full range gives the next tile that way too. A dead pawn on a line ends it
 * like a live pawn, its tile included (G7 6a: the 4 api_samples of logs 0100
 * to 0493 where the two forms differ; 79 more agree with both). */
static int board_GetSimpleReachable(lua_State *L)
{
    const GcState *st = state(L);
    GcPoint a = arg_point(L, 2, "GetSimpleReachable");
    lua_Integer range = luaL_checkinteger(L, 3);
    int wide = lua_toboolean(L, 4);
    static const int dirs[4][2] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } };
    GcPoint out[GC_BOARD_MAX * 4 * 5];
    int n = 0;
    for (int d = 0; d < 4; d++)
        for (lua_Integer k = 1; k <= range; k++) {
            GcPoint p = { (int8_t)(a.x + dirs[d][0] * k), (int8_t)(a.y + dirs[d][1] * k) };
            if (!gc_in_board(st, p))
                break;
            const GcTile *t = gc_tile((GcState *)st, p);
            const GcPawn *q = pawn_at(st, p);
            out[n++] = p;
            if (q || (t->flags & GC_TILE_BUILDING) || t->terrain == T_MOUNTAIN || t->terrain == T_BUILDING)
                break;
            for (int s = 0; wide && s < 2; s++) {
                int sx = dirs[d][0] ? 0 : s ? -1 : 1, sy = dirs[d][0] ? (s ? -1 : 1) : 0;
                GcPoint e = { (int8_t)(p.x + sx), (int8_t)(p.y + sy) };
                if (!gc_in_board(st, e))
                    continue;
                const GcTile *te = gc_tile((GcState *)st, e);
                out[n++] = e;
                if (k < range && (pawn_at(st, e) || (te->flags & GC_TILE_BUILDING) || te->terrain == T_MOUNTAIN || te->terrain == T_BUILDING)) {
                    GcPoint f = { (int8_t)(e.x + sx), (int8_t)(e.y + sy) };
                    if (gc_in_board(st, f))
                        out[n++] = f;
                }
            }
        }
    lua_getglobal(L, "PointList");
    lua_call(L, 0, 1);
    for (int i = 0; i < n; i++) {
        lua_getfield(L, -1, "push_back");
        lua_pushvalue(L, -2);
        gs_push_point(L, out[i].x, out[i].y);
        lua_call(L, 2, 0);
    }
    return 1;
}

/* Key of the map's zones table in the registry (gs_set_map). */
static const char MAP_ZONES = 0;

int gs_set_map(GsScript *gs, const char *name, char *err, size_t errcap)
{
    lua_State *L = gs_lua(gs);
    lua_pushlightuserdata(L, (void *)&MAP_ZONES);
    lua_pushnil(L);
    lua_rawset(L, LUA_REGISTRYINDEX);
    if (!name)
        return 0;
    /* The map file is a Lua chunk that sets the global NAME to the map
     * table; it runs in its own environment (reads fall through to _G for
     * Point), so it does not change the game's globals. */
    char path[700];
    snprintf(path, sizeof path, "%smaps/%s.map", gs_game_dir(L), name);
    if (luaL_loadfile(L, path) != 0) {
        snprintf(err, errcap, "%s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return -1;
    }
    lua_newtable(L); /* chunk, env */
    lua_newtable(L);
    lua_pushvalue(L, LUA_GLOBALSINDEX);
    lua_setfield(L, -2, "__index");
    lua_setmetatable(L, -2);
    lua_pushvalue(L, -1);
    lua_setfenv(L, -3); /* chunk, env */
    lua_insert(L, -2);  /* env, chunk */
    if (lua_pcall(L, 0, 0, 0) != 0) {
        snprintf(err, errcap, "%s", lua_tostring(L, -1));
        lua_pop(L, 2);
        return -1;
    }
    lua_getfield(L, -1, name); /* env, map */
    if (!lua_istable(L, -1)) {
        snprintf(err, errcap, "%s does not set %s", path, name);
        lua_pop(L, 2);
        return -1;
    }
    lua_pushlightuserdata(L, (void *)&MAP_ZONES);
    lua_getfield(L, -2, "zones");
    if (!lua_istable(L, -1)) { /* a map without zones: every GetZone name is missing */
        lua_pop(L, 1);
        lua_newtable(L);
    }
    lua_rawset(L, LUA_REGISTRYINDEX);
    lua_pop(L, 2);
    return 0;
}

/* GetZone(name): the zone NAME of the map on the board, as a PointList in
 * the order of the map file (maps/NAME.map, field zones). Recorder v43 samples,
 * log 0120: 66 of 66 equal one map file's zone in file order ("grass",
 * "pylons", "satellite"); the 48 calls inside a mission equal the zone of
 * the mission's map (the map file whose terrain matches the first board,
 * tools/convert/replay.py). The other 18 came while the game set up other
 * missions of the island (their maps). A name the map does not have is not
 * measured. */
static int board_GetZone(lua_State *L)
{
    const char *name = luaL_checkstring(L, 2);
    lua_pushlightuserdata(L, (void *)&MAP_ZONES);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (!lua_istable(L, -1))
        return luaL_error(L, "Board:GetZone without the map: not measured yet (gs_set_map)");
    lua_getfield(L, -1, name); /* zones, zone */
    if (!lua_istable(L, -1))
        return luaL_error(L, "Board:GetZone(\"%s\"): the map has no such zone: not measured yet (G4)", name);
    lua_getglobal(L, "PointList");
    lua_call(L, 0, 1); /* zones, zone, list */
    for (int i = 1;; i++) {
        int x, y;
        lua_rawgeti(L, -2, i);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            break;
        }
        if (!gs_to_point(L, -1, &x, &y))
            return luaL_error(L, "Board:GetZone(\"%s\"): item %d is not a Point", name, i);
        lua_pop(L, 1);
        lua_getfield(L, -1, "push_back");
        lua_pushvalue(L, -2);
        gs_push_point(L, x, y);
        lua_call(L, 2, 0);
    }
    return 1;
}

/* Board:StartPopEvent(name): a pop-up event only; no result (logs 0110 and
 * 0112: 12 of 12 samples with a string, result empty). */
static int board_StartPopEvent(lua_State *L)
{
    luaL_checkstring(L, 2);
    return 0;
}

/* IsDeadly(damage, pawn): recorder api samples, logs 0120 to 0132 (12 of 12,
 * Mission_Final, 2026-11-03): true when the damage (doubled on an acid pawn,
 * rule A1) is at least the health of the live pawn on the damage tile; false
 * when no live pawn is there. The pawn argument changes nothing; armor takes 1
 * off, not with acid; a shield or ice is never deadly, except to DAMAGE_DEATH
 * (1000), which always is; DAMAGE_ZERO (500) and less than 1: false (lab probe
 * deadly 2026-12-22: 75 of 75 answers). */
static int32_t *pawn_id_at(lua_State *L, int at) /* a Pawn's id, NULL: not a Pawn (Lua 5.1 has no luaL_testudata) */
{
    int32_t *u = lua_touserdata(L, at);
    if (!u || !lua_getmetatable(L, at))
        return NULL;
    luaL_getmetatable(L, PAWN_MT);
    int same = lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    return same ? u : NULL;
}

static int board_IsDeadly(lua_State *L)
{
    const GcState *st = state(L);
    int x, y;
    lua_getfield(L, 2, "loc");
    if (!gs_to_point(L, -1, &x, &y))
        return not_measured(L, "Board", "IsDeadly without a SpaceDamage loc");
    lua_getfield(L, 2, "iDamage");
    if (!lua_isnumber(L, -1))
        return not_measured(L, "Board", "IsDeadly without a number iDamage");
    double dmg = lua_tonumber(L, -1);
    lua_pop(L, 2);
    const GcPawn *q = pawn_at(st, (GcPoint){ (int8_t)x, (int8_t)y });
    if (!q || !live(q)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    if (dmg >= 1000) {
        lua_pushboolean(L, 1);
        return 1;
    }
    /* a boosted attacker (argument 3): 1 more, before armor and A.C.I.D. (VM
       2026-12-25, a boosted mech: health 2 and 3, armor; tester: Kai Miller's
       Arachnoid made no spider) */
    int32_t *by = pawn_id_at(L, 3);
    const GcPawn *me = by ? gc_pawn_find(st, *by) : NULL;
    if (dmg >= 1 && dmg < 500 && me && (me->boosted || gc_psion_bonus(st, GC_PSION_BOOST, me)))
        dmg += 1;
    if (dmg < 1 || dmg == 500 || (q->flags & (GC_PAWN_SHIELD | GC_PAWN_FROZEN)))
        dmg = 0;
    else if (q->flags & GC_PAWN_ACID)
        dmg *= 2;
    else if (q->flags & GC_PAWN_ARMOR)
        dmg -= 1;
    /* a hit on cracked ground opens it: a walker falls (log 1694: 3 damage on
       a Burnbug leader with 4 health, the crack weapon took it as a kill) */
    const GcTile *under = gc_tile_c(st, (GcPoint){ (int8_t)x, (int8_t)y });
    int falls = under && (under->flags & GC_TILE_CRACKED) && !(q->flags & GC_PAWN_FLYING);
    lua_pushboolean(L, dmg > 0 && (dmg >= q->health || falls));
    return 1;
}

/* ---- new pawns (M1, docs/research/m1-spawns.md) ---- */

static int field_bool(lua_State *L, int t, const char *k)
{
    lua_getfield(L, t, k); /* the type's table, its class's defaults through __index */
    int v = lua_toboolean(L, -1);
    lua_pop(L, 1);
    return v;
}

static lua_Integer field_int(lua_State *L, int t, const char *k, lua_Integer def)
{
    lua_getfield(L, t, k);
    lua_Integer v = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : def;
    lua_pop(L, 1);
    return v;
}

/* A pawn of type TYPE from its Lua table, the core flags by the same rules
 * as tools/convert/fixture.py (Health, DefaultTeam, Flying, Massive,
 * NonGrid, Leader, Corpse, Pushable, Jumper, Burrows, Neutral, Armor,
 * ExtraSpaces). Off the board; -1 when the type has no table. */
int gs_make_pawn(lua_State *L, const char *type, int32_t id, GcPawn *out)
{
    memset(out, 0, sizeof *out);
    if (strlen(type) >= GC_TYPE_LEN)
        return -1;
    lua_getglobal(L, type);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return -1;
    }
    int t = lua_gettop(L);
    out->id = id;
    snprintf(out->type, sizeof out->type, "%s", type);
    out->pos = (GcPoint){ -1, -1 };
    out->health = (int16_t)field_int(L, t, "Health", 1);
    out->max_health = out->health;
    lua_getglobal(L, "TEAM_ENEMY");
    lua_Integer enemy = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : GC_TEAM_ENEMY;
    lua_pop(L, 1);
    lua_Integer team = field_int(L, t, "DefaultTeam", 0);
    out->team = (int8_t)(team == 0 || team == enemy ? GC_TEAM_ENEMY : team);
    uint32_t f = 0;
    f |= field_bool(L, t, "Flying") ? GC_PAWN_FLYING : 0;
    f |= field_bool(L, t, "Massive") ? GC_PAWN_MASSIVE : 0;
    f |= field_bool(L, t, "NonGrid") ? GC_PAWN_NONGRID : 0;
    f |= field_bool(L, t, "Corpse") ? GC_PAWN_CORPSE : 0;
    /* PN5: the robots too: no psion serves them (corpus 2026-12-23: with a
       live health psion 515 of 515 robots without its +1, 21 of 21 lose
       nothing when it dies; an armor psion: 4 damage took 4) */
    lua_getglobal(L, "FACTION_BOTS");
    int bots = lua_isnumber(L, -1) && lua_tointeger(L, -1) != 0 && field_int(L, t, "DefaultFaction", 0) == lua_tointeger(L, -1);
    lua_pop(L, 1);
    if (bots || field_bool(L, t, "Minor"))
        out->psion = GC_PSION_MINOR;
    /* T4e: no weapon and no movement (BonusDebris): never active */
    lua_getfield(L, t, "SkillList");
    int weapons = lua_istable(L, -1) ? (int)lua_objlen(L, -1) : 0;
    lua_pop(L, 1);
    if (out->psion == GC_PSION_MINOR && !bots && !weapons && field_int(L, t, "MoveSpeed", 0) == 0)
        out->psion = GC_PSION_INERT;
    lua_getfield(L, t, "Pushable");
    f |= lua_isboolean(L, -1) && !lua_toboolean(L, -1) ? GC_PAWN_UNPUSHABLE : 0;
    lua_pop(L, 1);
    f |= field_bool(L, t, "Jumper") ? GC_PAWN_JUMPER : 0;
    f |= field_bool(L, t, "Burrows") ? GC_PAWN_BURROWS : 0;
    f |= field_bool(L, t, "Neutral") ? GC_PAWN_NEUTRAL : 0;
    f |= field_bool(L, t, "Armor") ? GC_PAWN_ARMOR : 0;
    /* T8c: IgnoreFire (the trains, the bombs) never burns: corpus, 200 of 200
       such units on a burning tile */
    f |= field_bool(L, t, "IgnoreFire") ? GC_PAWN_FIRE_IMMUNE : 0;
    switch (field_int(L, t, "Leader", 0)) { /* LEADER_HEALTH 1, REGEN 4, ARMOR 5, EXPLODE 6, BOSS 7 */
    case 1: f |= GC_PAWN_LEADER_HEALTH; break;
    /* LEADER_BOSS (Jelly_Boss): health and regeneration psion (log 0601 run 025) */
    case 7: f |= GC_PAWN_LEADER_HEALTH | GC_PAWN_LEADER_REGEN | GC_PAWN_LEADER_EXPLODE; break; /* and "explode on death" (tooltip psionboss) */
    case 4: f |= GC_PAWN_LEADER_REGEN; break;
    case 5: f |= GC_PAWN_LEADER_ARMOR; break;
    case 6: f |= GC_PAWN_LEADER_EXPLODE; break;
    case 9: out->psion = GC_PSION_SPIDER; break; /* LEADER_SPIDER 9, FIRE 10, BOOSTED 11 (engine_api.txt) */
    case 10: out->psion = GC_PSION_FIRE; break;
    case 11: out->psion = GC_PSION_BOOST; break;
    default: break;
    }
    if (strcmp(type, "Train_Pawn") == 0 || strcmp(type, "Train_Armored") == 0 || strcmp(type, "Snowmine1") == 0 || strcmp(type, "Filler_Pawn") == 0)
        f |= GC_PAWN_ENEMY_ACTIVE; /* fixture.py ENEMY_ACTIVE_TYPES (T4b) */
    out->flags = f;
    lua_getfield(L, t, "ExtraSpaces");
    if (lua_istable(L, -1))
        for (int i = 1; out->extra_count < GC_EXTRA_MAX; i++) {
            int x, y;
            lua_rawgeti(L, -1, i);
            int ok = gs_to_point(L, -1, &x, &y);
            lua_pop(L, 1);
            if (!ok)
                break;
            out->extra[out->extra_count++] = (GcPoint){ (int8_t)x, (int8_t)y };
        }
    lua_pop(L, 2);
    return 0;
}

/* The pawn of argument idx: one of our Pawn objects (PAWN_FACTORY:CreatePawn
 * made it, off the board), or a type name (a new pawn off the board). */
static GcPawn *arg_pawn(lua_State *L, int idx)
{
    GcState *st = state(L);
    if (lua_type(L, idx) == LUA_TSTRING) {
        GcPawn p;
        if (gs_make_pawn(L, lua_tostring(L, idx), gc_pawn_next_id(st, 1000), &p) != 0)
            luaL_error(L, "no pawn type %s", lua_tostring(L, idx));
        GcPawn *q = gc_pawn_add(st, &p);
        if (!q)
            luaL_error(L, "too many pawns");
        return q;
    }
    int32_t *u = luaL_checkudata(L, idx, PAWN_MT);
    GcPawn *q = gc_pawn_find(st, *u);
    if (!q)
        luaL_error(L, "Pawn %d is not in the state", (int)*u);
    return q;
}

/* PAWN_FACTORY:CreatePawn(type): a new pawn of the type, off the board. */
static int factory_CreatePawn(lua_State *L)
{
    GcPawn *q = arg_pawn(L, 2);
    push_pawn(L, q->id);
    return 1;
}

/* Board:AddPawn(pawn or type [, tile]): the pawn on the tile now; returns the
 * tile. Without a tile: not measured (the engine's own choice). */
/* A tile a unit can be put on: ground, rubble, forest or sand with no unit,
   building, pod, item or spawn mark. PROVISIONAL (the game's rule for its
   own placements is not measured). */
static int free_ground(const GcState *st, GcPoint p)
{
    const GcTile *t = gc_tile_c(st, p);
    if (!t || pawn_at(st, p))
        return 0;
    if (t->terrain != 0 && t->terrain != 2 && t->terrain != 6 && t->terrain != 7)
        return 0;
    return !(t->flags & (GC_TILE_FIRE | GC_TILE_POD | GC_TILE_SPAWNING | GC_TILE_ITEM | GC_TILE_BUILDING));
}

int gs_free_ground(const GcState *st, GcPoint p) { return free_ground(st, p); }

/* a list the fresh start reads back: the global NAME gets { x, y, text } */
static void note(lua_State *L, const char *name, int x, int y, const char *text)
{
    lua_pushstring(L, name); /* raw: not a read of an undefined global of the scripts */
    lua_rawget(L, LUA_GLOBALSINDEX);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushstring(L, name);
        lua_pushvalue(L, -2);
        lua_rawset(L, LUA_GLOBALSINDEX);
    }
    lua_newtable(L);
    lua_pushinteger(L, x);
    lua_rawseti(L, -2, 1);
    lua_pushinteger(L, y);
    lua_rawseti(L, -2, 2);
    lua_pushstring(L, text ? text : "");
    lua_rawseti(L, -2, 3);
    lua_rawseti(L, -2, (int)lua_objlen(L, -2) + 1);
    lua_pop(L, 1);
}

/* Board:AddUniqueBuilding(image): one building becomes the mission's asset;
   returns its tile. 225 structure lines of 158 recorded missions: the asset
   is spread over the buildings with no visible order (rank among the
   buildings: every rank seen). CLOSE MODEL: a uniform draw among the
   buildings that are not yet an asset. */
static int board_AddUniqueBuilding(lua_State *L)
{
    GcState *st = state(L);
    GcPoint cand[GC_BOARD_MAX * GC_BOARD_MAX];
    int n = 0;
    for (int y = 0; y < st->height; y++)
        for (int x = 0; x < st->width; x++)
            if ((st->tiles[y * st->width + x].flags & GC_TILE_BUILDING) &&
                !(st->structures & ((uint64_t)1 << (y * GC_BOARD_MAX + x))))
                cand[n++] = (GcPoint){ (int8_t)x, (int8_t)y };
    if (n == 0)
        return luaL_error(L, "Board:AddUniqueBuilding: the board has no free building");
    GcPoint c = cand[gc_rng_below(&st->rng, (uint32_t)n)];
    st->structures |= (uint64_t)1 << (c.y * GC_BOARD_MAX + c.x);
    gc_tile(st, c)->health = 1; /* BH: 2731 of 2735 special buildings of the first boards */
    note(L, "gc_structures", c.x, c.y, lua_tostring(L, 2));
    gs_push_point(L, c.x, c.y);
    return 1;
}

/* Board:SetItem(p, item): an item (a mine) on the tile. What it does: the
   mission's MineType (GcState.item_kind). */
static int board_SetItem(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board:SetItem without a Point");
    GcTile *t = gc_tile(state(L), (GcPoint){ (int8_t)x, (int8_t)y });
    const char *name = lua_isstring(L, 3) ? lua_tostring(L, 3) : "?";
    if (t && !name[0])
        t->flags &= (uint16_t)~GC_TILE_ITEM; /* no name: no item (only our tools do this) */
    else if (t)
        t->flags |= GC_TILE_ITEM;
    return 0;
}

/* the custom tile images of the board (registry table, key x * 256 + y) */
static const char CUSTOM_KEY = 0;

void gs_set_custom_tile(lua_State *L, int x, int y, const char *image)
{
    lua_pushlightuserdata(L, (void *)&CUSTOM_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushlightuserdata(L, (void *)&CUSTOM_KEY);
        lua_pushvalue(L, -2);
        lua_rawset(L, LUA_REGISTRYINDEX);
    }
    if (image && image[0])
        lua_pushstring(L, image);
    else
        lua_pushnil(L);
    lua_rawseti(L, -2, x * 256 + y);
    lua_pop(L, 1);
}

void gs_clear_custom_tiles(lua_State *L)
{
    lua_pushlightuserdata(L, (void *)&CUSTOM_KEY);
    lua_pushnil(L);
    lua_rawset(L, LUA_REGISTRYINDEX);
}

/* Board:SetCustomTile(p, image): the tile's ground picture ("" none). No rule effect. */
void gs_board_custom_tile(lua_State *L, int x, int y, const char *image)
{
    note(L, "gc_custom_tiles", x, y, image);
    gs_set_custom_tile(L, x, y, image);
}

static int board_SetCustomTile(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board:SetCustomTile without a Point");
    note(L, "gc_custom_tiles", x, y, lua_tostring(L, 3));
    gs_set_custom_tile(L, x, y, lua_tostring(L, 3));
    return 0;
}

int gs_custom_tile(GsScript *gs, int x, int y, char *out, size_t cap)
{
    lua_State *L = gs_lua(gs);
    out[0] = '\0';
    lua_pushlightuserdata(L, (void *)&CUSTOM_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, x * 256 + y);
        if (lua_isstring(L, -1))
            snprintf(out, cap, "%s", lua_tostring(L, -1));
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return out[0] ? 1 : 0;
}

/* Board:GetCustomTile(p): the image SetCustomTile or the map file gave the
   tile, "" when none (Mission_Terraform counts its grass tiles with it). */
static int board_GetCustomTile(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board:GetCustomTile without a Point");
    lua_pushlightuserdata(L, (void *)&CUSTOM_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, x * 256 + y);
        if (lua_isstring(L, -1))
            return 1;
        lua_pop(L, 1);
    }
    lua_pushstring(L, "");
    return 1;
}

/* Board:RemovePawn(pawn | id | Point): the unit leaves the board
   (Mission_Train replaces a destroyed train with its wreck). */
static int board_RemovePawn(lua_State *L)
{
    GcState *st = state(L);
    int x, y;
    const GcPawn *q = NULL;
    if (lua_isnumber(L, 2))
        q = gc_pawn_find(st, (int32_t)lua_tointeger(L, 2));
    else if (gs_to_point(L, 2, &x, &y))
        q = gc_pawn_at(st, (GcPoint){ (int8_t)x, (int8_t)y });
    else
        q = arg_pawn(L, 2);
    if (q)
        gc_pawn_remove(st, q->id);
    return 0;
}

/* Board:SetWeather(strength, kind, point, size, seconds): a picture effect
   only; present/pr_anim.c reads it from the row's script. */
static int board_SetWeather(lua_State *L)
{
    (void)L;
    return 0;
}

/* Board:StopWeather(): a picture effect only. */
static int board_StopWeather(lua_State *L)
{
    (void)L;
    return 0;
}

/* Board:AddTeleport(a, b): a pair of teleport pads (TP1, gc_warp),
   kept in the core state. */
static int board_AddTeleport(lua_State *L)
{
    int x, y, x2, y2;
    if (gs_to_point(L, 2, &x, &y) && gs_to_point(L, 3, &x2, &y2))
        gc_tele_add(state(L), (GcPoint){ (int8_t)x, (int8_t)y }, (GcPoint){ (int8_t)x2, (int8_t)y2 });
    return 0;
}

/* Board:GetBuildings(): the building tiles as a PointList, in
   board order (x, then y), as the engine's (lab probe boardask: 7 of 7). */
static int board_GetBuildings(lua_State *L)
{
    GcState *st = state(L);
    lua_getglobal(L, "PointList");
    lua_call(L, 0, 1);
    for (int x = 0; x < st->width; x++)
        for (int y = 0; y < st->height; y++)
            if (st->tiles[y * st->width + x].flags & GC_TILE_BUILDING) {
                lua_getfield(L, -1, "push_back");
                lua_pushvalue(L, -2);
                gs_push_point(L, x, y);
                lua_call(L, 2, 0);
            }
    return 1;
}

/* Board:ClearSpace(p): the mission scripts call it before they put a unit or
   a belt on a tile. The tile becomes plain ground: no mountain, forest, fire,
   smoke or acid (lab probe boardask 2026-12-23: 7 kinds of ground); no
   building (not seen). */
static int board_ClearSpace(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board:ClearSpace without a Point");
    GcTile *t = gc_tile(state(L), (GcPoint){ (int8_t)x, (int8_t)y });
    if (t) {
        t->terrain = 0;
        t->health = 0;
        t->flags &= (uint16_t)~(GC_TILE_BUILDING | GC_TILE_FIRE | GC_TILE_SMOKE | GC_TILE_ACID | GC_TILE_FROZEN);
    }
    return 0;
}

static int tile_flag(lua_State *L, uint16_t bit, uint32_t pawn_bit)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board: a tile setter without a Point");
    GcState *st = state(L);
    GcPoint c = { (int8_t)x, (int8_t)y };
    GcTile *t = gc_tile(st, c);
    int on = lua_isnone(L, 3) || lua_toboolean(L, 3);
    if (!t)
        return 0;
    GcPawn *q = pawn_bit ? gc_pawn_at(st, c) : NULL;
    if (q && on && bit == GC_TILE_ACID && ((q->flags & GC_PAWN_SHIELD) || q->no_acid))
        q = NULL; /* a shielded unit does not: the tile keeps it (lab probe boardask 2026-12-23) */
    if (q) /* a unit on the tile takes the status */
        q->flags = on ? q->flags | pawn_bit : q->flags & ~pawn_bit;
    else
        t->flags = (uint16_t)(on ? t->flags | bit : t->flags & ~bit);
    if (!q && on && bit == GC_TILE_ACID && t->terrain == 7)
        t->terrain = 0; /* sand becomes ground (lab probe 2026-12-25: 8 of 8) */
    return 0;
}
/* Board:SetAcid(p, flag): acid on the tile, or on the unit that stands there
   (lab probe boardask 2026-12-23: a walker and a flyer took it from the tile). */
static int board_SetAcid(lua_State *L) { return tile_flag(L, GC_TILE_ACID, GC_PAWN_ACID); }
/* Board:RemoveShield(p): the shield of the tile and of the unit on it goes
   (Mission_Final keeps its super volcano unshielded; lab probe luaobj
   2026-12-25). */
static int board_RemoveShield(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board:RemoveShield without a Point");
    GcState *st = state(L);
    GcPoint c = { (int8_t)x, (int8_t)y };
    GcTile *t = gc_tile(st, c);
    if (t)
        t->flags &= (uint16_t)~GC_TILE_SHIELD;
    GcPawn *q = gc_pawn_at(st, c);
    if (q)
        q->flags &= ~(uint32_t)GC_PAWN_SHIELD;
    return 0;
}
/* Board:IsEnvironmentDanger(p): the live environment's MarkBoard puts a
   picture on the tile (MarkSpaceImage); a description alone does not count,
   nor a deadly one, nor SetDangerous (lab probe danger 2026-12-25). No live
   mission: false. */
static int board_IsEnvironmentDanger(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board:IsEnvironmentDanger without a Point");
    lua_getglobal(L, "gc_env_marks");
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushstring(L, "@live");
    lua_pushstring(L, "");
    lua_call(L, 2, 1);
    int hit = 0;
    for (int i = 1; lua_istable(L, -1) && !hit; i++) {
        lua_rawgeti(L, -1, i);
        if (!lua_istable(L, -1)) {
            lua_pop(L, 1);
            break;
        }
        lua_rawgeti(L, -1, 1);
        lua_rawgeti(L, -2, 2);
        lua_rawgeti(L, -3, 3);
        hit = lua_tointeger(L, -3) == x && lua_tointeger(L, -2) == y && strcmp(lua_isstring(L, -1) ? lua_tostring(L, -1) : "", "@deadly") != 0;
        lua_pop(L, 4);
    }
    lua_pop(L, 1);
    lua_pushboolean(L, hit);
    return 1;
}

/* Board:SetSmoke(p, on, b): Mission_Terratide smokes the last row at its
   start (true, true). The third argument changes nothing on the tile (lab probe
   pathover 2026-12-25). */
static int board_SetSmoke(lua_State *L) { return tile_flag(L, GC_TILE_SMOKE, 0); }
/* Board:GetInfectedCount(): the units with Vek Mites (N1) */
static int board_GetInfectedCount(lua_State *L)
{
    const GcState *st = state(L);
    int n = 0;
    for (int i = 0; i < st->pawn_count; i++)
        n += st->pawns[i].mites != 0 && st->pawns[i].health > 0;
    lua_pushinteger(L, n);
    return 1;
}
/* Board:AddShield(p): the shield of a building (Mission_Shields) */
static int board_AddShield(lua_State *L) { return tile_flag(L, GC_TILE_SHIELD, GC_PAWN_SHIELD); }
/* Board:SetCracked(p, flag): a cracked tile (the core's GC_TILE_CRACKED) */
static int board_SetCracked(lua_State *L) { return tile_flag(L, GC_TILE_CRACKED, 0); }
/* Board:MarkSpaceDesc(p, name): the tile's description text. No rule effect. */
static int board_MarkSpaceDesc(lua_State *L)
{
    (void)L;
    return 0;
}
/* Board:SetFrozen(p, flag): Mission_FreezeBldg freezes buildings with it. */
static int board_SetFrozen(lua_State *L) { return tile_flag(L, GC_TILE_FROZEN, GC_PAWN_FROZEN); }

static void placed_with_psion(GcState *st, GcPawn *q);
static int unblocked(lua_State *L, GcPoint *zone, int n);

/* Zone NAME of the map in out (GC_BOARD_MAX squared); the count (0: none). */
static int map_zone(lua_State *L, const char *name, GcPoint *out)
{
    int n = 0, x, y;
    lua_pushlightuserdata(L, (void *)&MAP_ZONES);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, name);
        for (int i = 1; lua_istable(L, -1) && n < GC_BOARD_MAX * GC_BOARD_MAX; i++) {
            lua_rawgeti(L, -1, i);
            int ok = gs_to_point(L, -1, &x, &y);
            lua_pop(L, 1);
            if (!ok)
                break;
            out[n++] = (GcPoint){ (int8_t)x, (int8_t)y };
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return n;
}

/* A new enemy's tile: a free tile of the map's "enemy" zone, else of x 5 to 7,
   y 2 to 5 (even: chi-square 11.0 over 12 tiles, 12368 start enemies). 1, or 0
   with no free tile on the board. */
static int enemy_spot(lua_State *L, GcState *st, GcPoint *at)
{
    GcPoint zone[GC_BOARD_MAX * GC_BOARD_MAX];
    int n = map_zone(L, "enemy", zone);
    if (n == 0) /* the default zone (gc_spawn_pick's), made here so blocked tiles can leave it */
        for (int zx = 5; zx <= 7; zx++)
            for (int zy = 2; zy <= 5; zy++)
                zone[n++] = (GcPoint){ (int8_t)zx, (int8_t)zy };
    n = unblocked(L, zone, n); /* Board:BlockSpawn tiles are not candidates */
    int found = n > 0 && gc_spawn_pick(st, zone, n, at) == 0;
    /* no free tile in the zone: a free tile, any row, of the column nearest
       to the Vek's edge that has one (42 of 42 marks outside the zone in the
       bot's 8400 saves, 2026-12-24: x 7 first, then 6, 5, 4; of the rows the
       pick looks even) */
    for (int zx = st->width - 1; zx >= 0 && !found; zx--) {
        n = 0;
        for (int zy = 0; zy < st->height; zy++)
            zone[n++] = (GcPoint){ (int8_t)zx, (int8_t)zy };
        n = unblocked(L, zone, n);
        found = n > 0 && gc_spawn_pick(st, zone, n, at) == 0;
    }
    return found;
}

static int board_AddPawn(lua_State *L)
{
    GcState *st = state(L);
    int x, y;
    if (!gs_to_point(L, 3, &x, &y)) {
        /* Board:AddPawn(pawn, "zone") and Board:AddPawn(pawn): the engine
           chooses the tile. First boards of 158 recorded missions
:
             a zone name   the pawn is on a tile of that map zone (Dam_Pawn 3
                           of 3, Filler_Pawn 2 of 2, Terraformer 2 of 2: zones
                           of one tile; Archive_Tank 6 of 6 in a larger zone)
             no location   a player-team pawn in the block x 1 to 3, y 1 to 6
                           (181 of 182: Acid_Tank, ArchiveArtillery,
                           Freeze_Tank; even, chi-square 14.2 over 18 tiles;
                           on ice too (5), not on forest (0, 10.4 by chance)
                           or an acid pool (0, 8.8)); others on a new
                           enemy's tile (all 664 bosses, robots, mines)
           A zone's tiles need not be ground (the dam stands in water); every
           recorded one has one tile (339 of 339 units on it). */
        GcPawn *q = arg_pawn(L, 2);
        GcPoint cand[GC_BOARD_MAX * GC_BOARD_MAX];
        int n = 0;
        if (lua_isstring(L, 3)) {
            int all = map_zone(L, lua_tostring(L, 3), cand);
            for (int i = 0; i < all; i++)
                if (gc_in_board(st, cand[i]) && !pawn_at(st, cand[i]))
                    cand[n++] = cand[i];
            if (n == 0)
                return luaL_error(L, "Board:AddPawn: no free tile in the map zone \"%s\"", lua_tostring(L, 3));
        } else {
            if (q->team != GC_TEAM_PLAYER)
                n = enemy_spot(L, st, &cand[0]);
            for (int cx = 1; q->team == GC_TEAM_PLAYER && cx <= 3; cx++)
                for (int cy = 1; cy <= 6 && cy < st->height; cy++) {
                    GcPoint c = { (int8_t)cx, (int8_t)cy };
                    const GcTile *ct = gc_tile_c(st, c);
                    if (ct && !pawn_at(st, c) && (ct->terrain == 0 || ct->terrain == 2 || ct->terrain == T_ICE || ct->terrain == 7) &&
                        !(ct->flags & (GC_TILE_FIRE | GC_TILE_ACID | GC_TILE_POD | GC_TILE_SPAWNING | GC_TILE_ITEM | GC_TILE_BUILDING)))
                        cand[n++] = c;
                }
            if (n == 0)
                return luaL_error(L, "Board:AddPawn: no free tile");
        }
        q->pos = cand[gc_rng_below(&st->rng, (uint32_t)n)];
        gs_push_point(L, q->pos.x, q->pos.y);
        return 1;
    }
    if (!gc_in_board(st, (GcPoint){ (int8_t)x, (int8_t)y })) {
        /* Mission_Train's StopTrain adds the wreck at TrainLoc, which is off
           the board when the train is already gone. PROVISIONAL: nothing is
           added (the engine's answer is not measured; the v54 recorder logs
           every AddPawn call). */
        gs_push_point(L, x, y);
        return 1;
    }
    GcPawn *q = arg_pawn(L, 2);
    int new_here = q->pos.x < 0;
    /* M1c: a new unit replaces a live unit on its tile, as M1 (gc_spawn: 24 of
       24 spawns). CLOSE MODEL for a script's AddPawn: in the game both units then
       stand on the tile (lab probe luaobj 2026-12-25), which our board cannot
       hold; only the random battles have it (a goo boss on the tile of the
       train that it broke) */
    GcPawn *on = new_here ? gc_pawn_at(st, (GcPoint){ (int8_t)x, (int8_t)y }) : NULL;
    if (on && on != q && on->health > 0 && !(on->flags & (GC_PAWN_DEAD | GC_PAWN_MECH))) {
        int32_t id = q->id;
        gc_pawn_remove(st, on->id);
        q = gc_pawn_find(st, id);
    }
    q->pos = (GcPoint){ (int8_t)x, (int8_t)y };
    if (new_here) {
        placed_with_psion(st, q);
        gc_new_on_tile(st, q->id); /* its fire, acid, water or chasm (labdiff 2026-12-25) */
        if (q->health <= 0 && !(q->flags & (GC_PAWN_MECH | GC_PAWN_CORPSE)))
            gc_pawn_remove(st, q->id);
    }
    gs_push_point(L, x, y);
    return 1;
}

/* P3c: a unit that a script puts on the board while a health psion lives has
 * its +1, and a health psion that a script puts there gives it (lab probe
 * two_psions 2026-12-23: AddPawn, 3 to 4 health both ways) */
static void placed_with_psion(GcState *st, GcPawn *q)
{
    if (q->health <= 0)
        return;
    if (q->flags & GC_PAWN_LEADER_HEALTH) {
        for (int i = 0; i < st->pawn_count; i++) {
            GcPawn *o = &st->pawns[i];
            if (o != q && o->health > 0 && o->pos.x >= 0 && !(o->flags & GC_PAWN_DEAD) && gc_psion_serves(st, q, o) &&
                !gc_health_psion_for(st, o, q->id))
                o->health = (int16_t)(o->health + 1);
        }
    } else if (!q->psion_free && !(q->flags & GC_PAWN_MECH) && q->health <= q->max_health && gc_health_psion_for(st, q, -1) &&
               !GC_IS_MINOR(q))
        q->health = (int16_t)(q->health + 1);
}

/* The tiles of zone[0..n) without a Board:BlockSpawn mark; returns their count. */
static int unblocked(lua_State *L, GcPoint *zone, int n)
{
    lua_pushlightuserdata(L, (void *)&BLOCK_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (lua_istable(L, -1)) {
        int k = 0;
        for (int i = 0; i < n; i++) {
            lua_rawgeti(L, -1, zone[i].x * 256 + zone[i].y);
            if (lua_isnil(L, -1))
                zone[k++] = zone[i];
            lua_pop(L, 1);
        }
        n = k;
    }
    lua_pop(L, 1);
    return n;
}

/* Board:SpawnPawn(pawn or type [, tile]): with a tile, the pawn appears
 * there now. Without one, the engine marks a tile of the map's "enemy" zone
 * (else the default zone) and the Vek emerges at the next enemy turn start
 * (gc_spawn_pick, gc_spawn_plan). Returns the pawn id (Mission_Volatile
 * keeps it and asks Board:IsPawnAlive). */
static int board_SpawnPawn(lua_State *L)
{
    GcState *st = state(L);
    GcPawn *q = arg_pawn(L, 2);
    int32_t id = q->id;
    int x, y;
    if (gs_to_point(L, 3, &x, &y)) {
        if (!gc_in_board(st, (GcPoint){ (int8_t)x, (int8_t)y }))
            return luaL_error(L, "Board:SpawnPawn: tile (%d, %d) is outside the board", x, y);
        int new_here = q->pos.x < 0;
        q->pos = (GcPoint){ (int8_t)x, (int8_t)y };
        if (new_here) {
            /* one that comes in its own team's turn acts in it (the training
               battle's Vek, log 1539: 5 of 5; its mechs) */
            if (q->team == st->team)
                q->flags |= GC_PAWN_ACTIVE;
            placed_with_psion(st, q);
        }
        lua_pushinteger(L, id);
        return 1;
    }
    /* SpawnPawn(type, "zone"): the unit stands on a free tile of that zone at
       once, with no mark (Mission_Holes, "hornets": 190 of 190 Hornets on the
       holes at the next player turn, 33 battles, 2026-12-23) */
    const char *at_once = lua_type(L, 3) == LUA_TSTRING ? lua_tostring(L, 3) : NULL;
    if (at_once) {
        GcPoint zone[GC_BOARD_MAX * GC_BOARD_MAX];
        int n = map_zone(L, at_once, zone);
        int k = 0;
        for (int i = 0; i < n; i++)
            if (gc_in_board(st, zone[i]) && !pawn_at(st, zone[i]))
                zone[k++] = zone[i];
        if (k == 0) { /* no free tile: no unit (not seen) */
            gc_pawn_remove(st, id);
            lua_pushinteger(L, -1);
            return 1;
        }
        q->pos = zone[gc_rng_below(&st->rng, (uint32_t)k)];
        lua_pushinteger(L, id);
        return 1;
    }
    GcPoint at;
    char type[GC_TYPE_LEN];
    snprintf(type, sizeof type, "%s", q->type);
    /* the planned Vek is not a pawn until it emerges */
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].id == id && st->pawns[i].pos.x < 0) {
            memmove(&st->pawns[i], &st->pawns[i + 1], (size_t)(st->pawn_count - i - 1) * sizeof st->pawns[0]);
            st->pawn_count--;
            break;
        }
    if (!enemy_spot(L, st, &at) || gc_spawn_plan(st, at, id, type) != GC_TURN_OK) {
        lua_pushinteger(L, -1);
        return 1;
    }
    lua_pushinteger(L, id);
    return 1;
}

/* Board:AddEffect(effect): the rows of the SkillEffect's effect list apply
 * now (gc_apply_effect; the mission and environment scripts, M1). The
 * game plays them over frames (fDelay); here they apply at once and the
 * viewer shows the result: PROVISIONAL presentation. */
static int board_AddEffect(lua_State *L)
{
    GcState *st = state(L);
    lua_getglobal(L, "gc_effect_rows");
    lua_pushvalue(L, 2);
    lua_pushboolean(L, 0);
    lua_call(L, 2, 2);
    static GcDamage rows[256];
    int n = gs_lua_rows(L, -2, rows, 256);
    if (n < 0)
        return luaL_error(L, "Board:AddEffect: more than 256 rows");
    /* the animation (enemy phase only): the rows with their presentation
       fields, before and after */
    int fx_idx = lua_gettop(L);
    gs_effect_notify(L, 0, st, rows, fx_idx, n);
    static GcState pre_fx;
    pre_fx = *st;
    st->death_count = 0;
    gc_mission_effect(st, rows, n);
    /* the rows' pawns (sPawn): Mission_Final_Cave's StartMission drops its
       BigBomb by an AddDropper row (corpus: the bomb in the first state of
       4 of 4 recorded caves; ours had none, tester run 2026-11-20 seed 4) */
    gs_effect_spawns_L(L, st, rows, fx_idx, n);
    gs_effect_notify(L, 1, st, rows, fx_idx, n);
    lua_pop(L, 2);
    gs_death_effects_L(L, st, 1);
    gs_attacks_lost(gs_of_L(L), st);
    gs_note_events(gs_of_L(L), &pre_fx, st); /* the environment's kills count too */
    return 0;
}

/* Board:DamageSpace(p, n) and Board:DamageSpace(SpaceDamage): the damage
 * applies now, as one row (the game's signatures: void DamageSpace(Board&,
 * Point,int) and void DamageSpace(Board&,SpaceDamage); api samples, logs
 * 0601 and 0707: 12 calls, no result; Mission_Force's StartMission hits 3
 * mountains for 1). As Board:AddEffect of that one row (a forest hit for 1 by
 * both: the same burning road; lab probe luaobj 2026-12-25). */
static int board_DamageSpace(lua_State *L)
{
    GcState *st = state(L);
    static GcDamage rows[16];
    lua_getglobal(L, "gc_damage_space_rows");
    if (!lua_isfunction(L, -1))
        return not_measured(L, "Board", "DamageSpace without gs_play_init");
    lua_pushvalue(L, 2);
    lua_pushvalue(L, 3);
    lua_call(L, 2, 2);
    int n = gs_lua_rows(L, -2, rows, 16);
    lua_pop(L, 2);
    if (n < 0)
        return luaL_error(L, "Board:DamageSpace: more than 16 rows");
    st->death_count = 0;
    gc_apply_effect(st, rows, n);
    gs_death_effects_L(L, st, 1);
    return 0;
}

/* Board:BlockSpawn(p, kind): no Vek is planned on tile p (the environments
 * mark their planned tiles at the enemy turn start, log 0591: BLOCKED_TEMP 1
 * and BLOCKED_PERM 2). Kept until gs_clear_blocks (the next enemy turn). */
static int board_BlockSpawn(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board:BlockSpawn without a Point");
    lua_pushlightuserdata(L, (void *)&BLOCK_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushlightuserdata(L, (void *)&BLOCK_KEY);
        lua_pushvalue(L, -2);
        lua_rawset(L, LUA_REGISTRYINDEX);
    }
    lua_pushinteger(L, luaL_optinteger(L, 3, 1));
    lua_rawseti(L, -2, x * 256 + y);
    lua_pop(L, 1);
    return 0;
}

/* Board:SetTerrain(p, terrain): the tile's terrain (TERRAIN_* values). */
static int board_SetTerrain(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board:SetTerrain without a Point");
    GcTile *t = gc_tile(state(L), (GcPoint){ (int8_t)x, (int8_t)y });
    if (t) { /* terrain 14 (lava) reads back as water (3) in the recordings */
        int v = (int)luaL_checkinteger(L, 3);
        t->terrain = (int8_t)(v == 14 ? 3 : v);
        if (v == 4 || v == T_ICE) /* a new mountain or new ice is whole (labdiff 2026-12-25) */
            t->health = 2;
        if (v == 1 && !(t->flags & GC_TILE_BUILDING)) { /* a new building: 4 health (lab 2026-12-25: 7 of 7 on ground) */
            t->flags |= GC_TILE_BUILDING;
            t->health = 4;
        } else if (v != 1) { /* a building or its shield does not stay under a new terrain */
            t->flags &= (uint16_t)~(GC_TILE_BUILDING | GC_TILE_SHIELD);
        }
        gc_set_lava(state(L), (GcPoint){ (int8_t)x, (int8_t)y }, v == 14);
    }
    return 0;
}

/* Board:SetHealth(p, health, max) of a building, a mountain or ice (three
   arguments in the game: lab 2026-12-25); our tile has no maximum. */
static int board_SetHealth(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board:SetHealth without a Point");
    GcTile *t = gc_tile(state(L), (GcPoint){ (int8_t)x, (int8_t)y });
    if (t)
        t->health = (int8_t)luaL_checkinteger(L, 3);
    luaL_checkinteger(L, 4);
    return 0;
}

/* Board:GetDeployLocScore(p): -10 with a unit on the tile (2855 of 2855
 * tiles, logs 0600 to 0602, tileprobe), else the game's ScorePositioning on
 * the tile for a temporary melee enemy (the engine calls ScorePositioning
 * with a new pawn per tile: g7-plan.md). Check: tests and m1-spawns.md. */
static int board_GetDeployLocScore(lua_State *L)
{
    int x, y;
    if (!gs_to_point(L, 2, &x, &y))
        return luaL_error(L, "Board:GetDeployLocScore without a Point");
    lua_pushlightuserdata(L, (void *)&DEPLOY_KEY); /* one more unit made */
    lua_pushlightuserdata(L, (void *)&DEPLOY_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    int made = (int)lua_tointeger(L, -1) + 1;
    lua_pop(L, 1);
    lua_pushinteger(L, made);
    lua_rawset(L, LUA_REGISTRYINDEX);
    if (pawn_at(state(L), (GcPoint){ (int8_t)x, (int8_t)y })) {
        lua_pushinteger(L, -10);
        return 1;
    }
    lua_getglobal(L, "gc_deploy_score");
    if (!lua_isfunction(L, -1))
        return not_measured(L, "Board", "GetDeployLocScore without gs_play_init");
    lua_pushinteger(L, x);
    lua_pushinteger(L, y);
    lua_call(L, 2, 1);
    return 1;
}

/* Board:IsBusy(): an effect still plays. Our effects apply at once: false. */
static int board_IsBusy(lua_State *L)
{
    lua_pushboolean(L, 0);
    return 1;
}

/* Board:GetMechDamage(): the health the mechs miss now (gc_mech_damage) */
static int board_GetMechDamage(lua_State *L)
{
    lua_pushinteger(L, gc_mech_damage(state(L)));
    return 1;
}

/* Board:GetEnemyCount(): the alive pawns of the enemy team, burrowed ones
   (off the board) and Minor ones included, less ONE when any of them is
   frozen, however many are (as GetPawnCount). Lab probes enemycount and
   enemyice 2026-12-25: one, two and three frozen of 13 gave 12. Corpus, the
   count at each mission end against the last state: no frozen enemy 3068 of
   3078; with one or more 65 of 76 (all counted: 5). */
static int board_GetEnemyCount(lua_State *L)
{
    const GcState *st = state(L);
    int n = 0, frozen = 0;
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *q = &st->pawns[i];
        if (q->team != GC_TEAM_ENEMY || q->health <= 0)
            continue;
        n++;
        frozen |= (q->flags & GC_PAWN_FROZEN) != 0;
    }
    lua_pushinteger(L, n - frozen);
    return 1;
}

/* Board:SpawnQueued(): the units that Board:SpawnPawn planned come up now
   (the training battle's Vek act in the turn they are made; log 1539) */
static int board_SpawnQueued(lua_State *L)
{
    gs_emerge(gs_of_L(L), state(L));
    return 0;
}

/* Board:MarkSpaceSimpleColor(p, color): a tile in one colour for this frame
   (the training battle: the tile to attack, yellow): GsTipDesk.mark */
static int board_MarkSpaceSimpleColor(lua_State *L)
{
    int x, y;
    if (gs_to_point(L, 2, &x, &y))
        gs_tip_desk(gs_of_L(L))->mark = (GcPoint){ (int8_t)x, (int8_t)y };
    return 0;
}

static const luaL_Reg board_methods[] = {
    { "SpawnQueued", board_SpawnQueued }, { "MarkSpaceSimpleColor", board_MarkSpaceSimpleColor },
    { "GetEnemyCount", board_GetEnemyCount }, { "GetMechDamage", board_GetMechDamage }, { "AddPawn", board_AddPawn }, { "SpawnPawn", board_SpawnPawn }, { "AddEffect", board_AddEffect }, { "DamageSpace", board_DamageSpace },
    { "AddUniqueBuilding", board_AddUniqueBuilding }, { "SetItem", board_SetItem }, { "SetCustomTile", board_SetCustomTile },
    { "GetCustomTile", board_GetCustomTile }, { "RemovePawn", board_RemovePawn },
    { "RemoveShield", board_RemoveShield }, { "IsEnvironmentDanger", board_IsEnvironmentDanger },
    { "SetCracked", board_SetCracked }, { "SetSmoke", board_SetSmoke }, { "GetInfectedCount", board_GetInfectedCount },
    { "AddShield", board_AddShield }, { "SetTerrainIcon", board_MarkSpaceDesc }, /* a picture only */ { "MarkSpaceDesc", board_MarkSpaceDesc },
    { "SetWeather", board_SetWeather }, { "StopWeather", board_StopWeather }, { "AddTeleport", board_AddTeleport }, { "GetBuildings", board_GetBuildings },
    { "ClearSpace", board_ClearSpace }, { "SetAcid", board_SetAcid }, { "SetFrozen", board_SetFrozen },
    { "BlockSpawn", board_BlockSpawn }, { "SetTerrain", board_SetTerrain }, { "IsBusy", board_IsBusy },
    { "GetDeployLocScore", board_GetDeployLocScore }, { "GetPath", board_GetPath }, { "GetReachable", board_GetReachable },
    { "GetPawnTeam", board_GetPawnTeam }, { "IsPawnSpace", board_IsPawnSpace }, { "IsPawnTeam", board_IsPawnTeam },
    { "IsDeadly", board_IsDeadly },     { "IsEdge", board_IsEdge },         { "IsSafe", board_IsSafe }, { "IsTargeted", board_IsTargeted },
    { "SetDangerous", board_SetDangerous }, { "IsDangerous", board_IsDangerous },
    { "IsDangerousItem", board_IsDangerousItem },           { "GetPawnSpace", board_GetPawnSpace },
    { "IsTerrain", board_IsTerrain },   { "IsBlocked", board_IsBlocked },     { "IsPowered", board_IsPowered }, { "IsCrackable", board_IsCrackable },
    { "IsDamaged", board_IsDamaged },   { "IsPawnAlive", board_IsPawnAlive }, { "GetPawnCount", board_GetPawnCount },
    { "GetDistanceToBuilding", board_GetDistanceToBuilding }, { "GetDistanceToPawn", board_GetDistanceToPawn },
    { "IsValid", board_IsValid },
    { "GetSize", board_GetSize },     { "GetTerrain", board_GetTerrain }, { "GetHealth", board_GetHealth },
    { "SetHealth", board_SetHealth },
    { "IsFire", board_IsFire },       { "IsSmoke", board_IsSmoke },       { "IsAcid", board_IsAcid },
    { "IsFrozen", board_IsFrozen },   { "IsCracked", board_IsCracked },   { "IsPod", board_IsPod },
    { "IsBuilding", board_IsBuilding }, { "IsItem", board_IsItem },     { "IsSpawning", board_IsSpawning },
    { "GetPawn", board_GetPawn },     { "GetPawns", board_GetPawns },   { "GetZone", board_GetZone },   { "GetSimplePath", board_GetSimplePath },
    { "GetSimpleReachable", board_GetSimpleReachable },
    { "StartPopEvent", board_StartPopEvent }, { NULL, NULL },
};

/* ---- Game ---- */

static int game_GetTurnCount(lua_State *L)
{
    lua_pushinteger(L, state(L)->turn);
    return 1;
}

static int game_GetTeamTurn(lua_State *L)
{
    lua_pushinteger(L, state(L)->team);
    return 1;
}

/* The tips of the scripts (GsTipDesk): no rule effect. */
static int add_tip(lua_State *L, int place, int keep, int once)
{
    GsTipDesk *d = gs_tip_desk(gs_of_L(L));
    const char *key = luaL_checkstring(L, 2);
    int x = -1, y = -1;
    gs_to_point(L, 3, &x, &y);
    if (d->n >= GS_TIPS_MAX)
        return 0;
    GsTipCall *c = &d->q[d->n++];
    snprintf(c->key, sizeof c->key, "%s", key);
    c->x = x;
    c->y = y;
    c->place = (int8_t)place;
    c->keep = (int8_t)keep;
    c->once = (int8_t)once;
    return 0;
}

/* Game:AddTutorial(name, tile): a first-time tip (three missions of the first
   game and three of the Advanced Edition call it in the first player turn). */
static int game_AddTutorial(lua_State *L)
{
    return add_tip(L, GS_TIP_AT_TILE, 0, 1);
}

/* Game:AddTip(name, tile), AddPermaTip(name, tile), AddInterfaceTip(name,
   point, permanent), AddVerticalInterfaceTip(name, point, permanent): the
   training battle's own tips; the interface ones know their place by their name. */
static int game_AddTip(lua_State *L)
{
    return add_tip(L, GS_TIP_AT_TILE, 0, 0);
}

static int game_AddPermaTip(lua_State *L)
{
    return add_tip(L, GS_TIP_AT_TILE, 1, 0);
}

static int game_AddInterfaceTip(lua_State *L)
{
    return add_tip(L, GS_TIP_AT_SIDE, lua_toboolean(L, 4), 0);
}

static int game_AddVerticalInterfaceTip(lua_State *L)
{
    return add_tip(L, GS_TIP_AT_UNDER, lua_toboolean(L, 4), 0);
}

static int game_ClearTips(lua_State *L)
{
    gs_tip_desk(gs_of_L(L))->n = 0;
    return 0;
}

static int game_IsTip(lua_State *L)
{
    lua_pushboolean(L, gs_tip_desk(gs_of_L(L))->n > 0);
    return 1;
}

/* Game:BlockNextTurn(): End Turn does nothing until the next update */
static int game_BlockNextTurn(lua_State *L)
{
    gs_tip_desk(gs_of_L(L))->block = 1;
    return 0;
}

/* Game:IsVoicePopup(): whether a speech box is open; while it is, the
   scripts drop voices of less than 100 %. PROVISIONAL: false (the session has
   no screen). Without an answer the caller's script stopped: no robots from
   Mission_Factory's buildings (2026-12-23). */
static int game_IsVoicePopup(lua_State *L)
{
    lua_pushboolean(L, 0);
    return 1;
}

/* Game:TriggerSound(name): a sound only; no result (log 0112: 6 of 6 samples
 * with a string, result empty). The caller plays it (gs_take_sounds). */
static int game_TriggerSound(lua_State *L)
{
    gs_note_sound(gs_of_L(L), luaL_checkstring(L, 2));
    return 0;
}

static int power_GetValue(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)lua_tointeger(L, lua_upvalueindex(1)));
    return 1;
}

/* Game:GetPower(): an object with GetValue() = the grid power (the recorder
 * logs the state's power as Game:GetPower():GetValue(): exact by
 * construction). Its other methods are not measured. */
static int game_GetPower(lua_State *L)
{
    lua_newtable(L);
    lua_pushinteger(L, state(L)->power);
    lua_pushcclosure(L, power_GetValue, 1);
    lua_setfield(L, -2, "GetValue");
    return 1;
}

/* Game:IsIslandUnlocked(n): the player profile's unlock (its unlocked_island,
   0 for a new profile: only the first island; VM 2026-12-24). The global
   gc_unlocked_island (gs_set_unlocked_island); not set: every island, a
   long-played profile (the enemy lists of startNewGame then hold every Vek
   kind). */
static int game_IsIslandUnlocked(lua_State *L)
{
    int n = (int)luaL_optinteger(L, 2, 0);
    lua_getglobal(L, "gc_unlocked_island");
    lua_pushboolean(L, !lua_isnumber(L, -1) || n <= lua_tointeger(L, -1));
    return 1;
}

/* Game:GetSector(): the campaign's sector (the global gc_sector that the
 * live mission sets, gs_mission_begin; default 2: PROVISIONAL). */
static int game_GetSector(lua_State *L)
{
    lua_getglobal(L, "gc_sector");
    if (!lua_isnumber(L, -1)) {
        lua_pop(L, 1);
        lua_pushinteger(L, 2);
    }
    return 1;
}

/* Game:GetRandomVoice(): a mech that speaks the voice line (api samples:
 * a mech pawn, ids 0 to 2). Which one: our generator (presentation only). */
static int game_GetRandomVoice(lua_State *L)
{
    const GcState *st = state(L);
    int32_t ids[GC_PAWN_MAX];
    int n = 0;
    for (int i = 0; i < st->pawn_count; i++)
        if ((st->pawns[i].flags & GC_PAWN_MECH) && live(&st->pawns[i]) && gc_in_board(st, st->pawns[i].pos))
            ids[n++] = st->pawns[i].id;
    if (n == 0) {
        lua_pushnil(L);
        return 1;
    }
    push_pawn(L, ids[gc_rng_below(gs_rng(L), (uint32_t)n)]);
    return 1;
}

/* Game:GetEventCount(event): the events of a kind since the last count.
   Counted (script layer, gs_add_event): blocked spawns (16), killed enemies
   (2), destroyed mountains (3). Not counted: acid deaths (18) and the
   others: 0 (see gs_note_events). */
static int game_GetEventCount(lua_State *L)
{
    /* the count since the last call of this event (gs_add_event), then 0 */
    int ev = (int)luaL_checkinteger(L, 2);
    int n = 0;
    lua_getglobal(L, "gc_event_counts");
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, ev);
        n = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
        lua_pushinteger(L, 0);
        lua_rawseti(L, -2, ev);
    }
    lua_pop(L, 1);
    lua_pushinteger(L, n);
    return 1;
}

static const luaL_Reg game_methods[] = {
    { "GetRandomVoice", game_GetRandomVoice },
    { "GetTurnCount", game_GetTurnCount }, { "GetTeamTurn", game_GetTeamTurn }, { "GetSector", game_GetSector },
    { "TriggerSound", game_TriggerSound }, { "AddTutorial", game_AddTutorial }, { "AddTip", game_AddTip },
    { "AddPermaTip", game_AddPermaTip }, { "AddInterfaceTip", game_AddInterfaceTip },
    { "AddVerticalInterfaceTip", game_AddVerticalInterfaceTip }, { "ClearTips", game_ClearTips }, { "IsTip", game_IsTip },
    { "BlockNextTurn", game_BlockNextTurn }, { "IsVoicePopup", game_IsVoicePopup }, { "GetPower", game_GetPower }, { "GetEventCount", game_GetEventCount }, { "IsIslandUnlocked", game_IsIslandUnlocked },
    { NULL, NULL },
};

/* ---- method lookup: listed methods, else an error that names the method ---- */

static int method_index(lua_State *L)
{
    const luaL_Reg *reg = lua_touserdata(L, lua_upvalueindex(1));
    const char *cls = lua_tostring(L, lua_upvalueindex(2));
    const char *k = lua_tostring(L, 2);
    for (const luaL_Reg *r = reg; k && r->name; r++)
        if (strcmp(r->name, k) == 0) {
            lua_pushcfunction(L, r->func);
            return 1;
        }
    return not_measured(L, cls, k ? k : "(a non-string key)");
}

static int pawn_eq(lua_State *L)
{
    const int32_t *a = luaL_checkudata(L, 1, PAWN_MT), *b = luaL_checkudata(L, 2, PAWN_MT);
    lua_pushboolean(L, *a == *b);
    return 1;
}

static void new_class(lua_State *L, const char *mt, const char *cls, const luaL_Reg *methods)
{
    luaL_newmetatable(L, mt);
    lua_pushlightuserdata(L, (void *)methods);
    lua_pushstring(L, cls);
    lua_pushcclosure(L, method_index, 2);
    lua_setfield(L, -2, "__index");
    if (strcmp(cls, "Pawn") == 0) {
        lua_pushcfunction(L, pawn_eq);
        lua_setfield(L, -2, "__eq");
    }
    lua_pop(L, 1);
}

static void set_global_object(lua_State *L, const char *name, const char *mt)
{
    lua_newuserdata(L, 1);
    luaL_getmetatable(L, mt);
    lua_setmetatable(L, -2);
    lua_setglobal(L, name);
}

int gs_take_deploy_calls(GsScript *gs)
{
    lua_State *L = gs_lua(gs);
    lua_pushlightuserdata(L, (void *)&DEPLOY_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    int n = (int)lua_tointeger(L, -1);
    lua_pop(L, 1);
    lua_pushlightuserdata(L, (void *)&DEPLOY_KEY);
    lua_pushnil(L);
    lua_rawset(L, LUA_REGISTRYINDEX);
    return n;
}

void gs_set_targeted(GsScript *gs, const GcPoint *pts, int n)
{
    lua_State *L = gs_lua(gs);
    lua_pushlightuserdata(L, (void *)&TARGET_KEY);
    if (pts) {
        lua_createtable(L, 0, n);
        for (int i = 0; i < n; i++) {
            lua_pushboolean(L, 1);
            lua_rawseti(L, -2, pts[i].x * 256 + pts[i].y);
        }
    } else {
        lua_pushnil(L);
    }
    lua_rawset(L, LUA_REGISTRYINDEX);
}

void gs_set_state(GsScript *gs, GcState *st)
{
    lua_State *L = gs_lua(gs);
    gs_budget_reset(gs);
    lua_pushlightuserdata(L, (void *)&STATE_KEY);
    lua_pushlightuserdata(L, st);
    lua_rawset(L, LUA_REGISTRYINDEX);
    if (!st) {
        lua_pushnil(L);
        lua_setglobal(L, "Board");
        lua_pushnil(L);
        lua_setglobal(L, "Game");
        return;
    }
    new_class(L, PAWN_MT, "Pawn", pawn_methods);
    new_class(L, BOARD_MT, "Board", board_methods);
    new_class(L, GAME_MT, "Game", game_methods);
    set_global_object(L, "Board", BOARD_MT);
    set_global_object(L, "Game", GAME_MT);
    lua_newtable(L); /* PAWN_FACTORY (engine global): CreatePawn only */
    lua_pushcfunction(L, factory_CreatePawn);
    lua_setfield(L, -2, "CreatePawn");
    lua_setglobal(L, "PAWN_FACTORY");
}

void gs_push_pawn(GsScript *gs, int32_t id)
{
    push_pawn(gs_lua(gs), id);
}

/* The temporary blocks go (BLOCKED_TEMP 1: an environment's planned tiles,
   planned again each turn); the permanent ones stay (BLOCKED_PERM 2:
   Env_Cataclysm blocks the next column to fall, Start the first; tester
   2026-12-03: "falling tiles wiped out all the Vek spawning tiles" - we
   cleared both, so Vek were planned on tiles about to fall). The values:
   the recorder's constants (log 0591) */
void gs_clear_blocks(GsScript *gs)
{
    lua_State *L = gs_lua(gs);
    lua_pushlightuserdata(L, (void *)&BLOCK_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    int t = lua_gettop(L);
    lua_newtable(L);
    int keep = lua_gettop(L), n = 0;
    lua_pushnil(L);
    while (lua_next(L, t) != 0) {
        if (lua_isnumber(L, -1) && lua_tonumber(L, -1) == 2) {
            lua_pushvalue(L, -2);
            lua_pushvalue(L, -2);
            lua_rawset(L, keep);
            n++;
        }
        lua_pop(L, 1);
    }
    lua_pushlightuserdata(L, (void *)&BLOCK_KEY);
    if (n)
        lua_pushvalue(L, keep);
    else
        lua_pushnil(L);
    lua_rawset(L, LUA_REGISTRYINDEX);
    lua_settop(L, t - 1);
}

void gs_reset_board_marks(GsScript *gs)
{
    lua_State *L = gs_lua(gs);
    lua_pushlightuserdata(L, (void *)&BLOCK_KEY);
    lua_pushnil(L);
    lua_rawset(L, LUA_REGISTRYINDEX);
    gs_clear_dangerous(gs);
}

int gs_blocks_text(GsScript *gs, char out[65])
{
    lua_State *L = gs_lua(gs);
    int n = 0;
    lua_pushlightuserdata(L, (void *)&BLOCK_KEY);
    lua_rawget(L, LUA_REGISTRYINDEX);
    for (int i = 0; i < 64; i++) {
        int k = 0;
        if (lua_istable(L, -1)) {
            lua_rawgeti(L, -1, (i & 7) * 256 + (i >> 3));
            k = (int)lua_tointeger(L, -1);
            lua_pop(L, 1);
        }
        out[i] = k == 2 ? '2' : k ? '1' : '0';
        n += k != 0;
    }
    lua_pop(L, 1);
    out[64] = '\0';
    return n;
}

void gs_set_blocks_text(GsScript *gs, const char *text)
{
    lua_State *L = gs_lua(gs);
    lua_pushlightuserdata(L, (void *)&BLOCK_KEY);
    lua_newtable(L);
    for (int i = 0; i < 64 && text[i]; i++)
        if (text[i] == '1' || text[i] == '2') {
            lua_pushinteger(L, text[i] - '0');
            lua_rawseti(L, -2, (i & 7) * 256 + (i >> 3));
        }
    lua_rawset(L, LUA_REGISTRYINDEX);
}

void gs_clear_dangerous(GsScript *gs)
{
    lua_State *L = gs_lua(gs);
    lua_pushlightuserdata(L, (void *)&DANGER_KEY);
    lua_pushnil(L);
    lua_rawset(L, LUA_REGISTRYINDEX);
}
