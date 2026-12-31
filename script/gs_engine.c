/* gridcore script layer: engine functions. */
#include "gs_engine.h"

#include <string.h>

#include "gs_internal.h"
#include "lauxlib.h"
#include "lua.h"

/* GetWorkingDir(): the game folder, with a trailing '/'. Evidence: the scripts
 * build every file path as GetWorkingDir() .. "scripts/..." (spike 0.6). In the
 * real game it gave "" (the process runs in the game folder, recorder run 1);
 * our engine runs elsewhere, so it returns the folder. */
static int l_GetWorkingDir(lua_State *L)
{
    lua_pushstring(L, gs_game_dir(L));
    return 1;
}

/* ScreenSizeX/Y(): the game window size. The probe (run 10) gave 1280 x 720
 * on the tester's PC; it depends on the display, so it is configuration. */
static int l_ScreenSizeX(lua_State *L)
{
    lua_pushinteger(L, gs_config(L)->screen_w);
    return 1;
}

static int l_ScreenSizeY(lua_State *L)
{
    lua_pushinteger(L, gs_config(L)->screen_h);
    return 1;
}

/* Settings queries. Probe values (run 10): IsRelease true, GetDifficulty 1,
 * IsLargeFont false, IsGamepad false, GetBoardScale 2, GetDefaultScale 2.
 * The values depend on the build and on the player's options, so they are
 * configuration (defaults: the measured values, see gs_engine.h). */
static int l_IsRelease(lua_State *L)
{
    lua_pushboolean(L, gs_config(L)->is_release);
    return 1;
}

static int l_GetDifficulty(lua_State *L)
{
    lua_pushinteger(L, gs_config(L)->difficulty);
    return 1;
}

/* The Advanced Content switches (GameData.new_enemies, new_missions, new_equip) */
static int l_IsNewEnemies(lua_State *L)
{
    lua_pushboolean(L, (gs_config(L)->content & GS_CONTENT_ENEMIES) != 0);
    return 1;
}

static int l_IsNewMissions(lua_State *L)
{
    lua_pushboolean(L, (gs_config(L)->content & GS_CONTENT_MISSIONS) != 0);
    return 1;
}

static int l_IsNewEquipment(lua_State *L)
{
    lua_pushboolean(L, (gs_config(L)->content & GS_CONTENT_EQUIP) != 0);
    return 1;
}

static int l_IsLargeFont(lua_State *L)
{
    lua_pushboolean(L, gs_config(L)->large_font);
    return 1;
}

static int l_IsGamepad(lua_State *L)
{
    lua_pushboolean(L, gs_config(L)->gamepad);
    return 1;
}

static int l_GetBoardScale(lua_State *L)
{
    lua_pushinteger(L, gs_config(L)->board_scale);
    return 1;
}

static int l_GetDefaultScale(lua_State *L)
{
    lua_pushinteger(L, gs_config(L)->default_scale);
    return 1;
}

/* GetDirection(v): the DIR_* number of a vector. API samples (logs 0095 to
 * 0102, 36 calls on the axes): (0,-1) (0,-2) -> 0; (1,0) to (4,0) -> 1;
 * (0,1) to (0,4) -> 2; (-1,0) -> 3. Recorder v28 probe getdirection_other
 * (log 0104): (0,0) -> 4; (1,1) (-1,1) -> 2; (1,-1) (-1,-1) -> 0; (2,1) -> 1;
 * (1,2) -> 2. So the larger component decides, a tie goes to the vertical
 * one, and the zero vector is DIR_NONE (4). Not probed: a larger horizontal
 * component to the left, as (-2,1). */
static int l_GetDirection(lua_State *L)
{
    int x, y;
    if (lua_gettop(L) != 1 || !gs_to_point(L, 1, &x, &y))
        return luaL_error(L, "GetDirection() with other than one Point: not measured yet (API samples)");
    int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (x == 0 && y == 0)
        lua_pushinteger(L, 4);
    else if (ax > ay)
        lua_pushinteger(L, x > 0 ? 1 : 3);
    else
        lua_pushinteger(L, y > 0 ? 2 : 0);
    return 1;
}

/* Key of the squad's powered weapons in the registry (gs_set_squad). */
static const char SQUAD = 0;

void gs_set_squad(GsScript *gs, const char *const *weapons, int n)
{
    lua_State *L = gs_lua(gs);
    lua_pushlightuserdata(L, (void *)&SQUAD);
    if (weapons) {
        lua_createtable(L, n, 0);
        for (int i = 0; i < n; i++) {
            lua_pushstring(L, weapons[i]);
            lua_rawseti(L, -2, i + 1);
        }
    } else {
        lua_pushnil(L);
    }
    lua_rawset(L, LUA_REGISTRYINDEX);
}

int gs_squad_passive(GsScript *gs, const char *name)
{
    lua_State *L = gs_lua(gs);
    int lv = 0;
    size_t n = strlen(name);
    lua_pushlightuserdata(L, (void *)&SQUAD);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (lua_istable(L, -1))
        for (int i = 1;; i++) {
            lua_rawgeti(L, -1, i);
            const char *w = lua_isstring(L, -1) ? lua_tostring(L, -1) : NULL;
            if (!w) {
                lua_pop(L, 1);
                break;
            }
            if (strncmp(w, name, n) == 0) {
                const char *t = w + n;
                int v = !*t ? 1 : (strcmp(t, "_A") == 0 || strcmp(t, "_B") == 0) ? 2 : strcmp(t, "_AB") == 0 ? 3 : 0;
                lv = v > lv ? v : lv;
            }
            lua_pop(L, 1);
        }
    lua_pop(L, 1);
    return lv;
}

int gs_skill(GsScript *gs, int32_t id, int skill)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L), has = 0;
    lua_getglobal(L, "gc_skills");
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, id);
        if (lua_istable(L, -1)) {
            lua_rawgeti(L, -1, skill);
            has = lua_toboolean(L, -1);
        }
    }
    lua_settop(L, top);
    return has;
}

/* a number in the global table NAME at id, 0 when there is none; add > 0: it grows */
static int per_mech(GsScript *gs, const char *name, int32_t id, int add)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    lua_getglobal(L, name);
    if (!lua_istable(L, -1)) {
        if (add == 0) {
            lua_settop(L, top);
            return 0;
        }
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, name);
    }
    lua_rawgeti(L, -1, id);
    int v = (int)lua_tointeger(L, -1) + add;
    if (add) {
        lua_pop(L, 1);
        lua_pushinteger(L, v);
        lua_rawseti(L, -2, id);
    }
    lua_settop(L, top);
    return v;
}

/* 1 when the pilot of mech ID has the ability NAME (pilots.lua Skill; gc_pilot_skill, set by the campaign) */
int gs_pilot_ability(GsScript *gs, int32_t id, const char *name)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L), yes = 0;
    lua_getglobal(L, "gc_pilot_skill");
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, (int)id);
        yes = lua_isstring(L, -1) && strcmp(lua_tostring(L, -1), name) == 0;
    }
    lua_settop(L, top);
    return yes;
}

void gs_skill_kills(GsScript *gs, int32_t id, int n)
{
    if (n > 0)
        per_mech(gs, "gc_vek_kills", id, n);
}

static int last_turn(GsScript *gs, const GcState *st)
{
    lua_State *L = gs_lua(gs);
    lua_getglobal(L, "gc_last_turn");
    int last = lua_isnumber(L, -1) && (int)lua_tointeger(L, -1) == st->turn;
    lua_pop(L, 1);
    return last;
}

unsigned gs_skills_acting(GsScript *gs, const GcState *st, const GcPawn *p)
{
    unsigned bits = 0;
    if (!(p->flags & GC_PAWN_MECH))
        return 0;
    for (int k = GS_SKILL_OPENER; k < GS_SKILL_COUNT; k++)
        if (gs_skill(gs, p->id, k))
            bits |= 1u << k;
    if (st->turn > 1) /* the deployment shows it too (log 1387) */
        bits &= ~(1u << GS_SKILL_OPENER);
    if ((bits & (1u << GS_SKILL_CLOSER)) && !last_turn(gs, st))
        bits &= ~(1u << GS_SKILL_CLOSER);
    if (p->health >= gc_health_cap(st, p))
        bits &= ~(1u << GS_SKILL_PAIN);
    if ((bits & (1u << GS_SKILL_ADRENALINE)) && per_mech(gs, "gc_vek_kills", p->id, 0) == 0)
        bits &= ~(1u << GS_SKILL_ADRENALINE);
    return bits;
}

int gs_skill_move(GsScript *gs, const GcState *st, const GcPawn *p)
{
    unsigned a = gs_skills_acting(gs, st, p);
    /* PL1: Arrogant_Boost hurt: 1 less (lab probe: 5 to 4) */
    int hurt = (p->flags & GC_PAWN_MECH) && p->health < gc_health_cap(st, p) && gs_pilot_ability(gs, p->id, "Arrogant_Boost");
    return (hurt ? -1 : 0) + (a & (1u << GS_SKILL_OPENER) ? 2 : 0) + (a & (1u << GS_SKILL_CLOSER) ? 2 : 0) + (a & (1u << GS_SKILL_PAIN) ? 2 : 0) +
           (a & (1u << GS_SKILL_ADRENALINE) ? per_mech(gs, "gc_vek_kills", p->id, 0) : 0);
}

void gs_skills_turn(GsScript *gs, GcState *st, int last)
{
    lua_State *L = gs_lua(gs);
    if (last)
        lua_pushinteger(L, st->turn);
    else
        lua_pushnil(L);
    lua_setglobal(L, "gc_last_turn");
    for (int i = 0; i < st->pawn_count; i++) {
        GcPawn *p = &st->pawns[i];
        if (!(p->flags & GC_PAWN_MECH) || p->health <= 0 || (p->flags & GC_PAWN_DEAD))
            continue;
        if ((st->turn == 1 && gs_skill(gs, p->id, GS_SKILL_OPENER)) || (last && gs_skill(gs, p->id, GS_SKILL_CLOSER)))
            p->boosted = 1;
    }
}

void gs_squad_rules(GsScript *gs, GcState *st)
{
    for (int i = 0; i < st->pawn_count; i++)
        if ((st->pawns[i].flags & GC_PAWN_MECH) && gs_skill(gs, st->pawns[i].id, GS_SKILL_THICK)) {
            st->pawns[i].no_acid = 1;
            st->pawns[i].flags |= GC_PAWN_FIRE_IMMUNE;
        }
    for (int i = 0; i < st->pawn_count; i++) /* T12c */
        st->pawns[i].repairs = (st->pawns[i].flags & GC_PAWN_MECH) && gs_skill(gs, st->pawns[i].id, GS_SKILL_REGEN);
    for (int i = 0; i < st->pawn_count; i++) /* PL1 */
        st->pawns[i].arrogant = (st->pawns[i].flags & GC_PAWN_MECH) && gs_pilot_ability(gs, st->pawns[i].id, "Arrogant_Boost");
    gc_arrogance(st);
    static const struct { const char *w; uint16_t f; } R[] = {
        { "Passive_AutoShields", GC_SQ_AUTO_SHIELD }, { "Passive_CritDefense", GC_SQ_CRIT_SHIELD },
        { "Passive_Burrows", GC_SQ_NO_BLOCK_HIT },    { "Passive_HealingSmoke", GC_SQ_HEAL_SMOKE },
        { "Passive_Psions", GC_SQ_PSIONS },           { "Passive_PlayerTurnShield", GC_SQ_TURN_SHIELD } };
    st->squad = 0;
    for (size_t i = 0; i < sizeof R / sizeof R[0]; i++)
        if (gs_squad_passive(gs, R[i].w))
            st->squad |= R[i].f;
    st->enemy_ff = (int8_t)gs_squad_enemy_ff(gs);
    int e = gs_squad_passive(gs, "Passive_Electric"); /* Storm Generator (V2): 1, its upgrade +1 */
    st->smoke_damage = (int8_t)(e == 0 ? 0 : e == 1 ? 1 : 2);
    st->leech_heal = (int8_t)(gs_squad_passive(gs, "Passive_Leech") >= 2 ? 2 : 1); /* L1e */
    st->void_shock = (int8_t)gs_squad_passive(gs, "Passive_VoidShock"); /* PV7; gs_void_immune */
}

int gs_void_immune(GsScript *gs, const char *type)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L), im = 0;
    lua_getglobal(L, type);
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "VoidShockImmune");
        im = lua_toboolean(L, -1);
    }
    lua_settop(L, top);
    return im;
}

int gs_squad_enemy_ff(GsScript *gs)
{
    lua_State *L = gs_lua(gs);
    int ff = 0;
    lua_pushlightuserdata(L, (void *)&SQUAD);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (lua_istable(L, -1))
        for (int i = 1;; i++) {
            lua_rawgeti(L, -1, i);
            const char *w = lua_isstring(L, -1) ? lua_tostring(L, -1) : NULL;
            if (!w) {
                lua_pop(L, 1);
                break;
            }
            if (strcmp(w, "Passive_FriendlyFire") == 0)
                ff = 1;
            else if (strcmp(w, "Passive_FriendlyFire_A") == 0 || strcmp(w, "Passive_FriendlyFire_B") == 0)
                ff = 2;
            else if (strcmp(w, "Passive_FriendlyFire_AB") == 0)
                ff = 3;
            lua_pop(L, 1);
        }
    lua_pop(L, 1);
    return ff;
}

/* IsPassiveSkill(name): true when a powered weapon of the squad has the
 * field Passive = name (weapons_passive.lua). API samples (logs 0097 to
 * 0106): 44 of 44 false, no Passive_MassRepair in the squad; the weapon rows
 * of a repair in log 0098 (Passive_MassRepair powered) show the Mass_Repair
 * rows. Not measured without a squad (gs_set_squad).
 * An upgraded passive (_A, _B, _AB) answers to its base name too: the game's
 * own script (ae_weapons.lua, the Vek Hormones question) asks for the base
 * name and, inside that, for the upgrades. */
static int l_IsPassiveSkill(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    lua_pushlightuserdata(L, (void *)&SQUAD);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (!lua_istable(L, -1))
        return luaL_error(L, "IsPassiveSkill without the squad's weapons: not measured yet (gs_set_squad)");
    int found = 0;
    for (int i = 1; !found; i++) {
        lua_rawgeti(L, -1, i);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            break;
        }
        lua_gettable(L, LUA_GLOBALSINDEX); /* the weapon's table */
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "Passive");
            const char *is = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
            size_t n = strlen(name);
            found = strncmp(is, name, n) == 0 && (!is[n] || strcmp(is + n, "_A") == 0 || strcmp(is + n, "_B") == 0 || strcmp(is + n, "_AB") == 0);
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    lua_pushboolean(L, found);
    return 1;
}

const GsEngineConfig gs_engine_measured = { 1280, 720, 1, 1, 0, 0, 2, 2, 0 };

void gs_install_engine(GsScript *gs, const GsEngineConfig *cfg)
{
    lua_State *L = gs_lua(gs);
    gs_set_config(gs, cfg);
    gs_install_types(L);
    lua_register(L, "GetWorkingDir", l_GetWorkingDir);
    lua_register(L, "ScreenSizeX", l_ScreenSizeX);
    lua_register(L, "ScreenSizeY", l_ScreenSizeY);
    lua_register(L, "IsRelease", l_IsRelease);
    lua_register(L, "GetDifficulty", l_GetDifficulty);
    lua_register(L, "IsNewEnemies", l_IsNewEnemies);
    lua_register(L, "IsNewMissions", l_IsNewMissions);
    lua_register(L, "IsNewEquipment", l_IsNewEquipment);
    lua_register(L, "IsLargeFont", l_IsLargeFont);
    lua_register(L, "IsGamepad", l_IsGamepad);
    lua_register(L, "GetBoardScale", l_GetBoardScale);
    lua_register(L, "GetDefaultScale", l_GetDefaultScale);
    lua_register(L, "GetDirection", l_GetDirection);
    lua_register(L, "IsPassiveSkill", l_IsPassiveSkill);
}
