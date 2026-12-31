/* gridcore script layer: the engine value types (Point, SpaceDamage, SkillEffect,
 * Objective, ...) and the engine random functions.
 *
 * Evidence: recorder 'probe' events, v4 (run 10), v5 (run 11) and v6 (run 12),
 * including the 'fields' scan.
 * Anything not measured raises an error that names the missing measurement,
 * so a script never runs on a guessed behaviour.
 */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "gc_state.h"
#include "gs_internal.h"
#include "lauxlib.h"
#include <stdlib.h>

#include "lua.h"

#define POINT_MT "gridcore.Point"
#define NOENV "gridcore.noenv" /* shared empty environment: a Point without own fields */

/* Lua 5.1 has no luaL_testudata: the userdata at idx when its metatable is tname, else NULL. */
static void *test_udata(lua_State *L, int idx, const char *tname)
{
    void *u = lua_touserdata(L, idx);
    if (!u || !lua_getmetatable(L, idx))
        return NULL;
    luaL_getmetatable(L, tname);
    int same = lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    return same ? u : NULL;
}

static int not_measured(lua_State *L, const char *what)
{
    return luaL_error(L, "%s: not measured yet (recorder probe)", what);
}

/* Engine number-to-integer conversion: round half to even. Probes: 1.5 -> 2,
 * 2.5 -> 2, 0.5 -> 0, -0.5 -> 0, -1.5 -> -2, -2.5 -> -2, 0.4 -> 0, -0.6 -> -1,
 * 1.6 -> 2 (Point arguments, Point field writes, Point * 1.5, SpaceDamage
 * damage 1.5 and iDamage = 1.5). */
static int to_int(lua_State *L, int idx, int32_t *out)
{
    if (!lua_isnumber(L, idx))
        return 0;
    double v = lua_tonumber(L, idx), r = floor(v), diff = v - r;
    if (diff > 0.5 || (diff == 0.5 && fmod(r, 2.0) != 0.0))
        r += 1.0;
    if (!(r >= INT32_MIN && r <= INT32_MAX))
        return not_measured(L, "number outside the 32-bit range");
    *out = (int32_t)r;
    return 1;
}

static int32_t check_int(lua_State *L, int idx)
{
    int32_t v;
    if (!to_int(L, idx, &v))
        luaL_typerror(L, idx, "number");
    return v;
}

/* Probe point_mul_point, point_num_mul, point_one_arg: the engine's own error. */
static int no_overload(lua_State *L)
{
    return luaL_error(L, "No matching overload found");
}

/* Probes point_neg, point_div, point_lt, point_le, point_concat, point_tostring. */
static int no_operator(lua_State *L)
{
    return luaL_error(L, "No such operator defined");
}

/* A method the engine has (fields scan) whose behaviour is not measured. */
static int unmeasured_method(lua_State *L)
{
    return not_measured(L, lua_tostring(L, lua_upvalueindex(1)));
}

static void push_unmeasured_method(lua_State *L, const char *type, const char *name)
{
    lua_pushfstring(L, "%s:%s()", type, name);
    lua_pushcclosure(L, unmeasured_method, 1);
}

static int in_list(const char *const *list, const char *k)
{
    for (; list && *list; list++)
        if (strcmp(*list, k) == 0)
            return 1;
    return 0;
}

/* ---- Point ---- */

/* Engine Points are userdata (probe type_Point_value). The game's copy helper
 * in global.lua treats userdata differently from tables, so ours is userdata too. */
typedef struct {
    int32_t x, y;
} Point;

static const char *const point_methods[] = { "GetString", "GetLuaString", "Manhattan", NULL }; /* fields scan */

void gs_push_point(lua_State *L, int x, int y)
{
    Point *p = lua_newuserdata(L, sizeof *p);
    p->x = x;
    p->y = y;
    luaL_getmetatable(L, POINT_MT);
    lua_setmetatable(L, -2);
    lua_getfield(L, LUA_REGISTRYINDEX, NOENV);
    lua_setfenv(L, -2);
}

int gs_to_point(lua_State *L, int idx, int *x, int *y)
{
    Point *p = test_udata(L, idx, POINT_MT);
    if (!p)
        return 0;
    *x = p->x;
    *y = p->y;
    return 1;
}

static Point *check_point(lua_State *L, int idx)
{
    return luaL_checkudata(L, idx, POINT_MT);
}

static void push_point_checked(lua_State *L, int64_t x, int64_t y)
{
    if (x < INT32_MIN || x > INT32_MAX || y < INT32_MIN || y > INT32_MAX)
        not_measured(L, "Point arithmetic outside the 32-bit range");
    gs_push_point(L, (int)x, (int)y);
}

static int l_Point(lua_State *L)
{
    int n = lua_gettop(L), x, y;
    if (n == 0) {
        gs_push_point(L, -2147483647, -2147483647); /* probe point_default */
        return 1;
    }
    if (n == 1) {
        if (!gs_to_point(L, 1, &x, &y)) /* probe point_one_arg: Point(5) fails */
            return no_overload(L);
        gs_push_point(L, x, y); /* probe point_copy: Point(Point(1, 2)) */
        return 1;
    }
    if (n != 2)
        return not_measured(L, "Point() with more than two arguments");
    gs_push_point(L, check_int(L, 1), check_int(L, 2)); /* probes point_xy, point_float, point_round_* */
    return 1;
}

static int point_index(lua_State *L)
{
    Point *p = check_point(L, 1);
    const char *k = lua_tostring(L, 2);
    if (k && strcmp(k, "x") == 0) {
        lua_pushinteger(L, p->x);
        return 1;
    }
    if (k && strcmp(k, "y") == 0) {
        lua_pushinteger(L, p->y);
        return 1;
    }
    /* own fields (probe point_write_other: p.z = 1 reads back 1), then methods */
    lua_getfenv(L, 1);
    lua_pushvalue(L, 2);
    lua_rawget(L, -2);
    if (!lua_isnil(L, -1))
        return 1;
    /* Other keys give nil. PROVISIONAL: only method names are measured (global.lua
     * reads v.GetLuaString on every userdata, so a read must not fail). */
    luaL_getmetatable(L, POINT_MT);
    lua_getfield(L, -1, "methods");
    lua_pushvalue(L, 2);
    lua_rawget(L, -2);
    return 1;
}

static int point_newindex(lua_State *L)
{
    Point *p = check_point(L, 1);
    const char *k = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : NULL;
    if (k && strcmp(k, "x") == 0) /* probes point_field_write, point_write_float */
        p->x = check_int(L, 3);
    else if (k && strcmp(k, "y") == 0)
        p->y = check_int(L, 3);
    else if (!k || in_list(point_methods, k))
        return not_measured(L, "Point: write to a non-string key or a method name");
    else {
        /* probe point_write_other: any other name is stored on this Point */
        lua_getfenv(L, 1);
        lua_getfield(L, LUA_REGISTRYINDEX, NOENV);
        if (lua_rawequal(L, -1, -2)) {
            lua_pop(L, 2);
            lua_newtable(L);
            lua_pushvalue(L, -1);
            lua_setfenv(L, 1);
        } else
            lua_pop(L, 1);
        lua_pushvalue(L, 2);
        lua_pushvalue(L, 3);
        lua_rawset(L, -3);
    }
    return 0;
}

static int point_add(lua_State *L) /* probe point_add: (1,2) + (3,5) = (4,7) */
{
    Point *a = test_udata(L, 1, POINT_MT), *b = test_udata(L, 2, POINT_MT);
    if (!a || !b)
        return not_measured(L, "Point + other than Point + Point");
    push_point_checked(L, (int64_t)a->x + b->x, (int64_t)a->y + b->y);
    return 1;
}

static int point_sub(lua_State *L) /* probe point_sub: (5,5) - (1,2) = (4,3) */
{
    Point *a = test_udata(L, 1, POINT_MT), *b = test_udata(L, 2, POINT_MT);
    if (!a || !b)
        return not_measured(L, "Point - other than Point - Point");
    push_point_checked(L, (int64_t)a->x - b->x, (int64_t)a->y - b->y);
    return 1;
}

/* Probes point_mul (1,2) * 3 = (3,6); point_mul_float (1,2) * 1.5 = (2,4): the
 * factor is converted to an integer first. number * Point and Point * Point fail. */
static int point_mul(lua_State *L)
{
    Point *a = test_udata(L, 1, POINT_MT);
    int32_t f;
    if (!a || test_udata(L, 2, POINT_MT) || !to_int(L, 2, &f))
        return no_overload(L);
    push_point_checked(L, (int64_t)a->x * f, (int64_t)a->y * f);
    return 1;
}

static int point_eq(lua_State *L) /* probes point_eq, point_ne */
{
    Point *a = check_point(L, 1), *b = check_point(L, 2);
    lua_pushboolean(L, a->x == b->x && a->y == b->y);
    return 1;
}

/* Probe point_manhattan: Point(1,2):Manhattan(Point(4,6)) = 7. */
static int point_Manhattan(lua_State *L)
{
    Point *a = check_point(L, 1), *b = check_point(L, 2);
    int64_t dx = (int64_t)a->x - b->x, dy = (int64_t)a->y - b->y;
    lua_pushnumber(L, (lua_Number)((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy)));
    return 1;
}

static int point_GetString(lua_State *L) /* probe point_getstring: "Point( 1, 2 )" */
{
    Point *p = check_point(L, 1);
    lua_pushfstring(L, "Point( %d, %d )", (int)p->x, (int)p->y);
    return 1;
}

static void point_class(lua_State *L)
{
    static const luaL_Reg ops[] = {
        { "__index", point_index }, { "__newindex", point_newindex }, { "__add", point_add },
        { "__sub", point_sub },     { "__mul", point_mul },           { "__eq", point_eq },
        { "__unm", no_operator },   { "__div", no_operator },         { "__lt", no_operator },
        { "__le", no_operator },       { "__concat", no_operator },      { "__tostring", no_operator },
        { NULL, NULL },
    };
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, NOENV);
    luaL_newmetatable(L, POINT_MT);
    luaL_register(L, NULL, ops);
    lua_newtable(L);
    lua_pushcfunction(L, point_GetString);
    lua_setfield(L, -2, "GetString");
    lua_pushcfunction(L, point_GetString); /* probe point_getluastring: the same text */
    lua_setfield(L, -2, "GetLuaString");
    lua_pushcfunction(L, point_Manhattan);
    lua_setfield(L, -2, "Manhattan");
    lua_setfield(L, -2, "methods");
    lua_pop(L, 1);
}

/* ---- objects with fields: SpaceDamage, SkillEffect, Objective, ... ---- */

/* An engine object is an empty userdata; its field values live in its
 * environment table. The class lists the field names and methods that the
 * v5 fields scan found. Reading a listed field that has no value (its default
 * is not measured for this constructor form) raises an error. */
typedef struct {
    const char *name;            /* Lua type name, also the metatable name suffix */
    const char *const *fields;   /* readable fields (fields scan) */
    const char *const *methods;  /* methods (fields scan); calls are not measured ... */
    const luaL_Reg *impl;        /* ... except these (measured results) */
    int open;                    /* other names: read nil, write stored (SpaceDamage, Objective probes) */
} ObjClass;

/* Key of the item table in the field table of a list object (not reachable from Lua). */
static const char ITEMS = 0;

static const char *const damage_fields[] = {
    "loc",      "iDamage", "iPush",  "iFire",       "iSmoke",     "iAcid",     "iFrozen",   "iShield",
    "iTerrain", "iCrack",  "iInjure", "bEvacuate",  "bHide",      "bHideIcon", "bHidePath", "bKO_Effect",
    "fDelay",   "sAnimation", "sImageMark", "sItem", "sPawn",     "sScript",   "sSound",    NULL,
};
static const char *const damage_methods[] = { "IsMovement", "MoveStart", "MoveEnd", NULL };
static const char *const effect_fields[] = { "effect", "q_effect", "iOwner", "impact_sound", "piOrigin", NULL };
static const char *const effect_methods[] = {
    "AddAirstrike", "AddAnimation", "AddArtillery", "AddBoardShake", "AddBounce", "AddBurrow",
    "AddBurst", "AddCharge", "AddDamage", "AddDelay", "AddDropper", "AddEmitter",
    "AddGrapple", "AddLeap", "AddMelee", "AddMove", "AddProjectile", "AddQueuedArtillery",
    "AddQueuedCharge", "AddQueuedDamage", "AddQueuedMelee", "AddQueuedMove", "AddQueuedProjectile",
    "AddQueuedScript", "AddQueuedVoice", "AddReverseAirstrike", "AddScript", "AddSound",
    "AddTeleport", "AddVoice", "GetDamage", NULL,
};
static const char *const list_methods[] = { "back", "empty", "index", "push_back", "size", NULL }; /* fields scan */
static const char *const pointlist_methods[] = { "back", "empty", "erase", "index", "push_back", "size", NULL };
static const char *const objective_fields[] = { "text", "rep", "potential", "category", "param1", "param2", NULL };
static const char *const objective_methods[] = { "Failed", "GetLuaString", NULL };
static const char *const rect_fields[] = { "x", "y", "w", "h", NULL };
static const char *const pilotskill_fields[] = { "name", NULL };
static const char *const tipdata_fields[] = { "value", NULL };
static const char *const tipdata_methods[] = { "IsValid", NULL };
static const char *const button_fields[] = { "pos", "label", "image", "hitstats", NULL };
static const char *const text_fields[] = { "text", "pos", "size", "width", NULL };

static int effect_AddDamage(lua_State *L);
static int effect_AddQueuedDamage(lua_State *L);
static int effect_AddMelee(lua_State *L);
static int effect_AddQueuedMelee(lua_State *L);
static int effect_AddProjectile(lua_State *L);
static int effect_AddQueuedProjectile(lua_State *L);
static int effect_AddArtillery(lua_State *L);
static int effect_AddQueuedArtillery(lua_State *L);
static int effect_AddDropper(lua_State *L);
static int effect_AddAnimation(lua_State *L);
static int effect_AddEmitter(lua_State *L);
static int effect_AddBounce(lua_State *L);
static int effect_AddDelay(lua_State *L);
static int effect_AddSound(lua_State *L);
static int effect_AddScript(lua_State *L);
static int effect_AddBoardShake(lua_State *L);
static int effect_AddBurst(lua_State *L);
static int effect_AddVoice(lua_State *L);
static int effect_AddCharge(lua_State *L);
static int effect_AddMove(lua_State *L);
static int effect_AddQueuedCharge(lua_State *L);
static int effect_AddQueuedMove(lua_State *L);
static int effect_AddLeap(lua_State *L);
static int effect_AddTeleport(lua_State *L);
static int effect_AddGrapple(lua_State *L);
static int effect_AddAirstrike(lua_State *L);
static int effect_AddReverseAirstrike(lua_State *L);
static int effect_AddQueuedScript(lua_State *L);
static int effect_AddQueuedVoice(lua_State *L);
static int damage_IsMovement(lua_State *L);
static int damage_MoveStart(lua_State *L);
static int damage_MoveEnd(lua_State *L);
static void push_damage(lua_State *L, int x, int y, int32_t damage, int32_t push);
static int list_size(lua_State *L);
static int list_index(lua_State *L);
/* G7 step 6a: key of a SpaceDamage read from a SkillEffect list with index() */
static const char FROM_LIST = 0;
static int list_empty(lua_State *L);
static int list_back(lua_State *L);
static int damagelist_back(lua_State *L);
static int pointlist_push_back(lua_State *L);
static int pointlist_erase(lua_State *L);

static const luaL_Reg effect_impl[] = {
    { "AddDamage", effect_AddDamage },
    { "AddQueuedDamage", effect_AddQueuedDamage },
    { "AddMelee", effect_AddMelee },
    { "AddQueuedMelee", effect_AddQueuedMelee },
    { "AddProjectile", effect_AddProjectile },
    { "AddQueuedProjectile", effect_AddQueuedProjectile },
    { "AddArtillery", effect_AddArtillery },
    { "AddQueuedArtillery", effect_AddQueuedArtillery },
    { "AddDropper", effect_AddDropper },
    { "AddAnimation", effect_AddAnimation },
    { "AddEmitter", effect_AddEmitter },
    { "AddBounce", effect_AddBounce },
    { "AddDelay", effect_AddDelay },
    { "AddSound", effect_AddSound },
    { "AddScript", effect_AddScript },
    { "AddBoardShake", effect_AddBoardShake },
    { "AddBurst", effect_AddBurst },
    { "AddVoice", effect_AddVoice },
    { "AddCharge", effect_AddCharge },
    { "AddMove", effect_AddMove },
    { "AddQueuedCharge", effect_AddQueuedCharge },
    { "AddQueuedMove", effect_AddQueuedMove },
    { "AddLeap", effect_AddLeap },
    { "AddTeleport", effect_AddTeleport },
    { "AddGrapple", effect_AddGrapple },
    { "AddAirstrike", effect_AddAirstrike },
    { "AddReverseAirstrike", effect_AddReverseAirstrike },
    { "AddBurrow", effect_AddMove }, /* the same row as AddMove (lab probe stops 2026-12-23) */
    { "AddQueuedScript", effect_AddQueuedScript },
    { "AddQueuedVoice", effect_AddQueuedVoice },
    { NULL, NULL },
};
static const luaL_Reg damage_impl[] = {
    { "IsMovement", damage_IsMovement }, { "MoveStart", damage_MoveStart }, { "MoveEnd", damage_MoveEnd }, { NULL, NULL },
};
/* empty() on a DamageList (G7 step 6a): as on a PointList (size() == 0).
 * Evidence: Skill:GetTargetScore takes the instant score when q_effect:empty();
 * the enemy target scores of our script layer equal the logged ones
 * (gridcore_score_check, docs/research/g7-plan.md). */
static const luaL_Reg damagelist_impl[] = { { "size", list_size }, { "index", list_index }, { "empty", list_empty },
                                            { "back", damagelist_back }, { NULL, NULL } };
static const luaL_Reg pointlist_impl[] = {
    { "size", list_size }, { "index", list_index }, { "empty", list_empty },
    { "back", list_back }, { "push_back", pointlist_push_back },
    { "erase", pointlist_erase }, { NULL, NULL },
};

static const ObjClass SPACE_DAMAGE = { "SpaceDamage", damage_fields, damage_methods, damage_impl, 1 };
static const ObjClass SKILL_EFFECT = { "SkillEffect", effect_fields, effect_methods, effect_impl, 0 };
static const ObjClass DAMAGE_LIST = { "DamageList", NULL, list_methods, damagelist_impl, 0 };
static const ObjClass POINT_LIST = { "PointList", NULL, pointlist_methods, pointlist_impl, 0 };
/* The result of Board:GetPawns: pawn ids. Recorder v43 samples (log 0120)
 * read it with size() and index(i) (numbers); its class name and other
 * methods are not measured ("PawnList" is our name). */
static const luaL_Reg pawnlist_impl[] = { { "size", list_size }, { "index", list_index }, { NULL, NULL } };
static const ObjClass PAWN_LIST = { "PawnList", NULL, NULL, pawnlist_impl, 0 };
static int objective_Failed(lua_State *L);
static const luaL_Reg objective_impl[] = { { "Failed", objective_Failed }, { NULL, NULL } };
static const ObjClass OBJECTIVE = { "Objective", objective_fields, objective_methods, objective_impl, 1 };
static const ObjClass RECT2D = { "Rect2D", rect_fields, NULL, NULL, 0 };
static const ObjClass GL_COLOR = { "GL_Color", NULL, NULL, NULL, 0 };
static const ObjClass REGION_INFO = { "RegionInfo", NULL, NULL, NULL, 0 };
static const ObjClass JOY_RUMBLE = { "JoyRumble", NULL, NULL, NULL, 0 };
static const ObjClass PILOT_SKILL = { "PilotSkill", pilotskill_fields, NULL, NULL, 0 };
static const ObjClass TIP_DATA = { "TipData", tipdata_fields, tipdata_methods, NULL, 0 };
static const ObjClass BUTTON = { "Button", button_fields, NULL, NULL, 0 };
static const ObjClass TEXT = { "Text", text_fields, NULL, NULL, 0 };

static const ObjClass *const obj_classes[] = {
    &SPACE_DAMAGE, &SKILL_EFFECT, &DAMAGE_LIST, &POINT_LIST, &PAWN_LIST, &OBJECTIVE,
    &RECT2D,       &GL_COLOR,     &REGION_INFO, &JOY_RUMBLE, &PILOT_SKILL, &TIP_DATA, &BUTTON, &TEXT,
};

static void push_class_mt(lua_State *L, const ObjClass *c)
{
    lua_pushfstring(L, "gridcore.%s", c->name);
    lua_rawget(L, LUA_REGISTRYINDEX);
}

/* Push a new object of class c; its field table is on top of it (stack: obj, fields). */
static void obj_new(lua_State *L, const ObjClass *c)
{
    lua_newuserdata(L, 1);
    push_class_mt(L, c);
    lua_setmetatable(L, -2);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setfenv(L, -3);
    if (c == &DAMAGE_LIST || c == &POINT_LIST || c == &PAWN_LIST) {
        lua_pushlightuserdata(L, (void *)&ITEMS);
        lua_newtable(L);
        lua_rawset(L, -3);
    }
}

/* 1 when the value at idx is an object of class c. */
static int is_obj(lua_State *L, int idx, const ObjClass *c)
{
    int same = 0;
    if (lua_touserdata(L, idx) && lua_getmetatable(L, idx)) {
        push_class_mt(L, c);
        same = lua_rawequal(L, -1, -2);
        lua_pop(L, 2);
    }
    return same;
}

static void check_obj(lua_State *L, int idx, const ObjClass *c)
{
    if (!is_obj(L, idx, c))
        luaL_error(L, "bad argument #%d (%s expected)", idx, c->name);
}

static void set_int(lua_State *L, const char *k, lua_Integer v)
{
    lua_pushinteger(L, v);
    lua_setfield(L, -2, k);
}

static void set_str(lua_State *L, const char *k, const char *v)
{
    lua_pushstring(L, v);
    lua_setfield(L, -2, k);
}

static void set_bool(lua_State *L, const char *k, int v)
{
    lua_pushboolean(L, v);
    lua_setfield(L, -2, k);
}

static void set_point(lua_State *L, const char *k, int x, int y)
{
    gs_push_point(L, x, y);
    lua_setfield(L, -2, k);
}

static int obj_index(lua_State *L)
{
    const ObjClass *c = lua_touserdata(L, lua_upvalueindex(1));
    lua_getfenv(L, 1);
    lua_pushvalue(L, 2);
    lua_rawget(L, -2);
    if (!lua_isnil(L, -1))
        return 1;
    const char *k = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : NULL;
    for (const luaL_Reg *r = c->impl; k && r && r->name; r++)
        if (strcmp(r->name, k) == 0) {
            lua_pushcfunction(L, r->func);
            return 1;
        }
    if (k && in_list(c->methods, k)) {
        push_unmeasured_method(L, c->name, k);
        return 1;
    }
    if (k && in_list(c->fields, k))
        return luaL_error(L, "%s field %s: default not measured yet (recorder probe)", c->name, k);
    if (c->open) {
        lua_pushnil(L); /* probe spacedamage_read_other */
        return 1;
    }
    return luaL_error(L, "%s: read of %s: not measured yet (recorder probe)", c->name, k ? k : "a non-string key");
}

/* SpaceDamage field writes. Probe spacedamage_write_float: iDamage = 1.5 reads
 * back 2, so integer fields convert numbers like the constructor. PROVISIONAL:
 * the other field types (b: boolean, f: number, s: string) come from the
 * default values in the fields scan; writes of other types are not measured. */
static int damage_store(lua_State *L, const char *k)
{
    int32_t v;
    if (strcmp(k, "loc") == 0) {
        int x, y;
        if (!gs_to_point(L, 3, &x, &y))
            return not_measured(L, "SpaceDamage.loc = non-Point");
        gs_push_point(L, x, y); /* a copy (probes spacedamage_arg_ref, luaobj) */
        return 1;
    }
    switch (k[0]) {
    case 'i':
        if (!to_int(L, 3, &v))
            return not_measured(L, "SpaceDamage integer field = non-number");
        lua_pushinteger(L, v);
        return 1;
    case 'b':
        if (!lua_isboolean(L, 3))
            return not_measured(L, "SpaceDamage boolean field = non-boolean");
        break;
    case 'f':
        if (!lua_isnumber(L, 3))
            return not_measured(L, "SpaceDamage number field = non-number");
        break;
    default:
        if (lua_type(L, 3) != LUA_TSTRING)
            return not_measured(L, "SpaceDamage string field = non-string");
        break;
    }
    lua_pushvalue(L, 3);
    return 1;
}

/* Objective field writes (probe objective_write: category 2, text "gc3", rep 3,
 * potential 4 all read back). PROVISIONAL: fractions and other types are not measured. */
static int objective_store(lua_State *L, const char *k)
{
    if (strcmp(k, "text") == 0 ? lua_type(L, 3) != LUA_TSTRING
                               : !lua_isnumber(L, 3) || lua_tonumber(L, 3) != floor(lua_tonumber(L, 3)))
        return not_measured(L, "Objective field write with a fraction or another type");
    lua_pushvalue(L, 3);
    return 1;
}

/* Text.width: the game's confirm_text read back 340 after the script wrote an
 * integer (run 15 UI probe). Other Text writes are not measured. */
static int text_store(lua_State *L, const char *k)
{
    if (strcmp(k, "width") != 0 || !lua_isnumber(L, 3) || lua_tonumber(L, 3) != floor(lua_tonumber(L, 3)))
        return not_measured(L, "Text field write other than an integer width");
    lua_pushvalue(L, 3);
    return 1;
}

/* SkillEffect.iOwner: the environments write ENV_EFFECT (-10); recorder v33
 * read -10 back from 301 of 301 such Board:AddEffect effects (log 0110).
 * Other fields and non-integer values are not measured. */
static int effect_store(lua_State *L, const char *k)
{
    /* piOrigin = Point (Env_Volcano) and impact_sound = string
     * (Mission:FlyingSpawns): accepted and kept out of reach, so a read stays
     * "not measured" (the v35 read-back probe crashed the game). Whether they
     * change the rows is measured by the replay's row checks. */
    int x, y;
    if ((strcmp(k, "piOrigin") == 0 && gs_to_point(L, 3, &x, &y)) ||
        (strcmp(k, "impact_sound") == 0 && lua_type(L, 3) == LUA_TSTRING)) {
        lua_pushnil(L); /* stack: object, key, value, fenv, key; drop the constructor's value */
        lua_rawset(L, 4);
        lua_pushfstring(L, "\1%s", k);
        lua_pushvalue(L, 3);
        return 1;
    }
    if (strcmp(k, "iOwner") != 0 || !lua_isnumber(L, 3) || lua_tonumber(L, 3) != floor(lua_tonumber(L, 3)))
        return not_measured(L, "SkillEffect field write other than an integer iOwner, a Point piOrigin or a string "
                               "impact_sound");
    lua_pushvalue(L, 3);
    return 1;
}

static int obj_newindex(lua_State *L)
{
    const ObjClass *c = lua_touserdata(L, lua_upvalueindex(1));
    const char *k = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : NULL;
    if (!k || in_list(c->methods, k))
        return luaL_error(L, "%s: write to a non-string key or a method: not measured yet (recorder probe)", c->name);
    int known = in_list(c->fields, k);
    if (!known && !c->open)
        return luaL_error(L, "%s: write to %s: not measured yet (recorder probe)", c->name, k);
    lua_getfenv(L, 1);
    lua_pushvalue(L, 2);
    if (known && c == &SPACE_DAMAGE)
        damage_store(L, k);
    else if (known && c == &OBJECTIVE)
        objective_store(L, k);
    else if (known && c == &TEXT)
        text_store(L, k);
    else if (known && c == &SKILL_EFFECT)
        effect_store(L, k);
    else if (known)
        return luaL_error(L, "%s: write to %s: not measured yet (recorder probe)", c->name, k);
    else
        lua_pushvalue(L, 3); /* probes spacedamage_write_other, objective_write_other: stored as given */
    lua_rawset(L, -3);
    return 0;
}

static void obj_class(lua_State *L, const ObjClass *c)
{
    lua_pushfstring(L, "gridcore.%s", c->name);
    lua_newtable(L);
    lua_pushlightuserdata(L, (void *)c);
    lua_pushcclosure(L, obj_index, 1);
    lua_setfield(L, -2, "__index");
    lua_pushlightuserdata(L, (void *)c);
    lua_pushcclosure(L, obj_newindex, 1);
    lua_setfield(L, -2, "__newindex");
    lua_rawset(L, LUA_REGISTRYINDEX);
}

/* SpaceDamage forms (probes and fields scan, runs 11 and 12):
 *   ()              loc (-1,-1), iDamage 0
 *   (number)        loc (-1,-1), iDamage = number
 *   (Point)         loc = Point, iDamage 0
 *   (Point, n)      loc = Point, iDamage = n
 *   (Point, n, dir) the same, iPush = dir
 * Every form has the same other defaults (fields scan of all five forms).
 * The loc argument is copied (spacedamage_arg_ref); d.loc is a reference
 * (spacedamage_loc_ref: d.loc.x = 5 changes d.loc). */
static void push_damage(lua_State *L, int x, int y, int32_t damage, int32_t push)
{
    obj_new(L, &SPACE_DAMAGE);
    set_point(L, "loc", x, y);
    set_int(L, "iDamage", damage);
    set_int(L, "iPush", push); /* 4 = DIR_NONE */
    static const char *const zero[] = { "iFire", "iSmoke", "iAcid", "iFrozen", "iShield", "iCrack", "iInjure", NULL };
    for (const char *const *f = zero; *f; f++)
        set_int(L, *f, 0);
    set_int(L, "iTerrain", 10); /* TERRAIN_NO_CHANGE */
    static const char *const no[] = { "bEvacuate", "bHide", "bHideIcon", "bHidePath", "bKO_Effect", NULL };
    for (const char *const *f = no; *f; f++)
        set_bool(L, *f, 0);
    lua_pushnumber(L, 0);
    lua_setfield(L, -2, "fDelay");
    static const char *const empty[] = { "sAnimation", "sImageMark", "sItem", "sPawn", "sScript", "sSound", NULL };
    for (const char *const *f = empty; *f; f++)
        set_str(L, *f, "");
    lua_pop(L, 1);
}

static int l_SpaceDamage(lua_State *L)
{
    int n = lua_gettop(L), x = -1, y = -1, is_point = n >= 1 && gs_to_point(L, 1, &x, &y);
    if (n == 0 || (n == 1 && !is_point)) {
        push_damage(L, -1, -1, n == 1 ? check_int(L, 1) : 0, 4);
        return 1;
    }
    if (n == 1) {
        push_damage(L, x, y, 0, 4);
        return 1;
    }
    if ((n != 2 && n != 3) || !is_point || !lua_isnumber(L, 2) || (n == 3 && !lua_isnumber(L, 3)))
        return luaL_error(L, "SpaceDamage(%s, %s%s): form other than (), (number), (Point), (Point, number[, number]): "
                             "not measured yet (recorder probe)",
                          luaL_typename(L, 1), n >= 2 ? luaL_typename(L, 2) : "-", n >= 3 ? ", ..." : "");
    push_damage(L, x, y, check_int(L, 2), n == 3 ? check_int(L, 3) : 4);
    return 1;
}

/* ---- list and SkillEffect methods (probes skilleffect_*, pointlist, run 12) ---- */

/* The class of the list object at index 1 (a Lua error for other values). */
static const ObjClass *list_class(lua_State *L)
{
    if (is_obj(L, 1, &POINT_LIST))
        return &POINT_LIST;
    if (is_obj(L, 1, &PAWN_LIST))
        return &PAWN_LIST;
    check_obj(L, 1, &DAMAGE_LIST);
    return &DAMAGE_LIST;
}

/* Push the item table of the list object at idx. */
static void push_items(lua_State *L, int idx)
{
    lua_getfenv(L, idx);
    lua_pushlightuserdata(L, (void *)&ITEMS);
    lua_rawget(L, -2);
    lua_remove(L, -2);
}

static int list_size(lua_State *L) /* 0 when new; 1 after one AddDamage; 2 after two push_back */
{
    list_class(L);
    push_items(L, 1);
    lua_pushinteger(L, (lua_Integer)lua_objlen(L, -1));
    return 1;
}

/* index(i): items are numbered from 1 (probes skilleffect_add, pointlist). An
 * index outside 1 .. size() read invalid memory in the game (run 4).
 * A SpaceDamage is the list's own item, a Point a copy (lab probe luaobj
 * 2026-12-25: a write to the item changed the list's damage, not its point). */
static int list_index(lua_State *L)
{
    const ObjClass *c = list_class(L);
    lua_Integer i = luaL_checkinteger(L, 2);
    push_items(L, 1);
    if (i < 1 || (size_t)i > lua_objlen(L, -1))
        return luaL_error(L, "%s:index(%d): outside 1 .. size() (invalid in the engine)", c->name, (int)i);
    lua_rawgeti(L, -1, (int)i);
    int px, py;
    if (!is_obj(L, -1, &SPACE_DAMAGE) && gs_to_point(L, -1, &px, &py)) {
        gs_push_point(L, px, py);
        return 1;
    }
    if (is_obj(L, -1, &SPACE_DAMAGE)) { /* mark it for SpaceDamage:IsMovement() */
        lua_getfenv(L, -1);
        lua_pushlightuserdata(L, (void *)&FROM_LIST);
        lua_pushboolean(L, 1);
        lua_rawset(L, -3);
        lua_pop(L, 1);
    }
    return 1;
}

/* DamageList:back(): the last row itself, not a copy (ae_weapons.lua hides a
   move with fx.effect:back().bHide = true; preview recording 2026-12-22,
   Passive_FireBoost: no line and no ghost) */
static int damagelist_back(lua_State *L)
{
    lua_settop(L, 1);
    push_items(L, 1);
    lua_Integer n = (lua_Integer)lua_objlen(L, -1);
    lua_settop(L, 1);
    lua_pushinteger(L, n);
    return list_index(L);
}

static int list_empty(lua_State *L) /* probe pointlist: true when new, false after push_back */
{
    list_class(L);
    push_items(L, 1);
    lua_pushboolean(L, lua_objlen(L, -1) == 0);
    return 1;
}

static int list_back(lua_State *L) /* probe pointlist: the last item */
{
    const ObjClass *c = list_class(L);
    push_items(L, 1);
    int n = (int)lua_objlen(L, -1);
    if (n == 0)
        return luaL_error(L, "%s:back() on an empty list: not measured yet (recorder probe)", c->name);
    lua_rawgeti(L, -1, n);
    return 1;
}

/* Stores a copy of the Point (lab probe luaobj 2026-12-25). */
static int pointlist_push_back(lua_State *L)
{
    int x, y;
    check_obj(L, 1, &POINT_LIST);
    if (lua_gettop(L) != 2 || !gs_to_point(L, 2, &x, &y))
        return not_measured(L, "PointList:push_back() with other than one Point");
    push_items(L, 1);
    gs_push_point(L, x, y);
    lua_rawseti(L, -2, (int)lua_objlen(L, -2) + 1);
    return 0;
}

/* erase(i): removes item i (numbered from 1); later items move down by one and
 * keep their order; no return value (log 0117: 6 of 6 samples, i = 1 .. 3 on
 * lists of 11 to 16 points). An index outside 1 .. size() is not measured. */
static int pointlist_erase(lua_State *L)
{
    check_obj(L, 1, &POINT_LIST);
    if (lua_gettop(L) != 2 || !lua_isnumber(L, 2))
        return not_measured(L, "PointList:erase() with other than one integer");
    lua_Integer i = lua_tointeger(L, 2);
    push_items(L, 1);
    int n = (int)lua_objlen(L, -1);
    if (i < 1 || i > n)
        return not_measured(L, "PointList:erase() outside 1 .. size()");
    for (int k = (int)i; k < n; k++) {
        lua_rawgeti(L, -1, k + 1);
        lua_rawseti(L, -2, k);
    }
    lua_pushnil(L);
    lua_rawseti(L, -2, n);
    return 0;
}

/* Append a copy of the SpaceDamage at index didx to the list field `list` of
 * the SkillEffect at index 1. Probe skilleffect_add_copy: a change to the
 * SpaceDamage after AddDamage does not change the list item. PROVISIONAL: only
 * the fields of the fields scan are copied (other names set by a script are not). */
static void add_copy(lua_State *L, const char *list, int didx)
{
    lua_getfenv(L, 1);
    lua_getfield(L, -1, list);
    push_items(L, lua_gettop(L)); /* stack: fields, list, items */
    obj_new(L, &SPACE_DAMAGE);    /* ..., items, copy, copy fields */
    lua_getfenv(L, didx);
    for (const char *const *f = damage_fields; *f; f++) {
        int x, y;
        lua_getfield(L, -1, *f);
        if (gs_to_point(L, -1, &x, &y)) {
            lua_pop(L, 1);
            gs_push_point(L, x, y);
        }
        lua_setfield(L, -3, *f);
    }
    lua_pop(L, 2);
    lua_rawseti(L, -2, (int)lua_objlen(L, -2) + 1);
    lua_pop(L, 3);
}

static int add_damage_to(lua_State *L, const char *list)
{
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 2 || !is_obj(L, 2, &SPACE_DAMAGE))
        return not_measured(L, "SkillEffect:Add(Queued)Damage() with other than one SpaceDamage");
    add_copy(L, list, 2);
    return 0;
}

static int effect_AddDamage(lua_State *L) /* probe skilleffect_add: the item goes to effect */
{
    return add_damage_to(L, "effect");
}

static int effect_AddQueuedDamage(lua_State *L) /* probe skilleffect_queued: the item goes to q_effect */
{
    return add_damage_to(L, "q_effect");
}

/* ---- SkillEffect builders: recorder v27 probes build_* (log 0103), each
 * builder once with argument forms from the API samples; every field of the
 * rows was logged. Checked against the logged weapon rows by
 * test_script_weapons. ---- */

/* Hidden keys of a movement row's tiles (not reachable from Lua). */
static const char MOVE_FROM = 0, MOVE_TO = 0;
/* Hidden keys for the presentation (G7): the builder of a row (1 melee,
 * 2 projectile, 3 artillery, 7 a charge's move), its image argument and its start Point. Read
 * by gc_row_shot (our helper), not by the game's scripts. */
static const char SHOT_KIND = 0, SHOT_IMAGE = 0, SHOT_FROM = 0;

static void row_hidden(lua_State *L, int row, const char *key)
{
    lua_getfenv(L, row);
    lua_pushlightuserdata(L, (void *)key);
    lua_pushvalue(L, -3);
    lua_rawset(L, -3);
    lua_pop(L, 2);
}

/* Append a new row, SpaceDamage at (x, y) with the defaults, to the list
 * `list` of the SkillEffect at index 1. Pushes the row; returns its index. */
static int new_row(lua_State *L, const char *list, int x, int y)
{
    push_damage(L, x, y, 0, 4);
    int row = lua_gettop(L);
    lua_getfenv(L, 1);
    lua_getfield(L, -1, list);
    push_items(L, lua_gettop(L));
    lua_pushvalue(L, row);
    lua_rawseti(L, -2, (int)lua_objlen(L, -2) + 1);
    lua_pop(L, 3);
    return row;
}

/* Push the last row of the list `list` of the SkillEffect at index 1. */
static int last_row(lua_State *L, const char *list)
{
    lua_getfenv(L, 1);
    lua_getfield(L, -1, list);
    push_items(L, lua_gettop(L));
    lua_rawgeti(L, -1, (int)lua_objlen(L, -1));
    lua_replace(L, -4);
    lua_pop(L, 2);
    return lua_gettop(L);
}

/* Set field k of the row at index row to the value on top (popped). */
static void row_set(lua_State *L, int row, const char *k)
{
    lua_getfenv(L, row);
    lua_insert(L, -2);
    lua_setfield(L, -2, k);
    lua_pop(L, 1);
}

static void row_num(lua_State *L, int row, const char *k, lua_Number v)
{
    lua_pushnumber(L, v);
    row_set(L, row, k);
}

static void row_str(lua_State *L, int row, const char *k, const char *v)
{
    lua_pushstring(L, v);
    row_set(L, row, k);
}

/* A movement row (loc -1,-1): MoveStart a, MoveEnd b, fDelay delay. */
static void move_row(lua_State *L, const char *list, int ax, int ay, int bx, int by, lua_Number delay, int charge)
{
    int row = new_row(L, list, -1, -1);
    lua_getfenv(L, row);
    lua_pushlightuserdata(L, (void *)&MOVE_FROM);
    gs_push_point(L, ax, ay);
    lua_rawset(L, -3);
    lua_pushlightuserdata(L, (void *)&MOVE_TO);
    gs_push_point(L, bx, by);
    lua_rawset(L, -3);
    lua_pop(L, 1);
    row_num(L, row, "fDelay", delay);
    if (charge) {
        lua_pushinteger(L, 7); /* GS_FX_CHARGE */
        row_hidden(L, row, &SHOT_KIND);
    }
    lua_pop(L, 1);
}

/* The first and last Point of the PointList at idx; 0 when it is empty. */
static int path_ends(lua_State *L, int idx, int *ax, int *ay, int *bx, int *by)
{
    if (!is_obj(L, idx, &POINT_LIST))
        return 0;
    push_items(L, idx);
    int n = (int)lua_objlen(L, -1), ok = n > 0;
    if (ok) {
        lua_rawgeti(L, -1, 1);
        gs_to_point(L, -1, ax, ay);
        lua_rawgeti(L, -2, n);
        gs_to_point(L, -1, bx, by);
        lua_pop(L, 2);
    }
    lua_pop(L, 1);
    return ok;
}

/* AddMelee(Point, SpaceDamage[, delay]): a copy of the SpaceDamage, fDelay
 * the delay or -1 (probe build_melee). */
static int add_melee_to(lua_State *L, const char *list)
{
    int x, y, n = lua_gettop(L);
    check_obj(L, 1, &SKILL_EFFECT);
    if ((n != 3 && n != 4) || !gs_to_point(L, 2, &x, &y) || !is_obj(L, 3, &SPACE_DAMAGE) ||
        (n == 4 && !lua_isnumber(L, 4)))
        return not_measured(L, "SkillEffect:Add(Queued)Melee() form other than (Point, SpaceDamage[, number])");
    add_copy(L, list, 3);
    int row = last_row(L, list);
    row_num(L, row, "fDelay", n == 4 ? lua_tonumber(L, 4) : -1);
    lua_pushinteger(L, 1);
    row_hidden(L, row, &SHOT_KIND);
    gs_push_point(L, x, y);
    row_hidden(L, row, &SHOT_FROM);
    return 0;
}

/* AddProjectile and AddArtillery([start Point,] SpaceDamage, image[, delay]):
 * a copy of the SpaceDamage, fDelay the delay or -2 (probes
 * build_projectile, build_artillery, build_queued). The forms with a start
 * Point (LaserDefault, Science_Shield: API samples) and AddArtillery with a
 * delay were not probed: PROVISIONAL, the same row. */
static int add_shot_to(lua_State *L, const char *list, int kind)
{
    int x = -1, y = -1, n = lua_gettop(L), d = gs_to_point(L, 2, &x, &y) ? 3 : 2;
    check_obj(L, 1, &SKILL_EFFECT);
    if (n < d + 1 || n > d + 2 || !is_obj(L, d, &SPACE_DAMAGE) || lua_type(L, d + 1) != LUA_TSTRING ||
        (n == d + 2 && !lua_isnumber(L, d + 2)))
        return not_measured(L, "SkillEffect projectile or artillery form other than ([Point,] SpaceDamage, string[, number])");
    add_copy(L, list, d);
    int row = last_row(L, list);
    row_num(L, row, "fDelay", n == d + 2 ? lua_tonumber(L, d + 2) : -2);
    lua_pushinteger(L, kind);
    row_hidden(L, row, &SHOT_KIND);
    lua_pushvalue(L, d + 1);
    row_hidden(L, row, &SHOT_IMAGE);
    if (d == 3) {
        gs_push_point(L, x, y);
        row_hidden(L, row, &SHOT_FROM);
    } else { /* the effect's own origin (Env_Volcano: Point(0, 0), the volcano; VM video 2026-12-23 18:37:15: the fireball flies from there) */
        lua_getfenv(L, 1);
        lua_pushliteral(L, "\1piOrigin");
        lua_rawget(L, -2);
        if (gs_to_point(L, -1, &x, &y) && x >= 0 && y >= 0)
            row_hidden(L, row, &SHOT_FROM);
        else
            lua_pop(L, 1);
        lua_pop(L, 1);
    }
    return 0;
}

/* gc_row_shot(row): our helper for the presentation: the row's builder kind
 * (0 none, 1 melee, 2 projectile, 3 artillery, the others: GS_FX_*), image ("" none) and start
 * Point x, y (-1, -1 when not given). */
static int l_gc_row_shot(lua_State *L)
{
    int x = -1, y = -1;
    check_obj(L, 1, &SPACE_DAMAGE);
    lua_getfenv(L, 1);
    lua_pushlightuserdata(L, (void *)&SHOT_KIND);
    lua_rawget(L, -2);
    int kind = (int)lua_tointeger(L, -1);
    lua_pushlightuserdata(L, (void *)&SHOT_IMAGE);
    lua_rawget(L, -3);
    const char *img = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
    lua_pushlightuserdata(L, (void *)&SHOT_FROM);
    lua_rawget(L, -4);
    gs_to_point(L, -1, &x, &y);
    lua_pushinteger(L, kind);
    lua_pushstring(L, img);
    lua_pushinteger(L, x);
    lua_pushinteger(L, y);
    return 4;
}

static int effect_AddMelee(lua_State *L)
{
    return add_melee_to(L, "effect");
}

static int effect_AddQueuedMelee(lua_State *L)
{
    return add_melee_to(L, "q_effect");
}

static int effect_AddProjectile(lua_State *L)
{
    return add_shot_to(L, "effect", 2);
}

static int effect_AddQueuedProjectile(lua_State *L)
{
    return add_shot_to(L, "q_effect", 2);
}

static int effect_AddArtillery(lua_State *L)
{
    return add_shot_to(L, "effect", 3);
}

static int effect_AddQueuedArtillery(lua_State *L)
{
    return add_shot_to(L, "q_effect", 3);
}

/* AddDropper(SpaceDamage, image): a copy (probe build_other, one call); the
 * image is kept for the presentation (GS_FX_DROP). */
static int effect_AddDropper(lua_State *L)
{
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 3 || !is_obj(L, 2, &SPACE_DAMAGE) || lua_type(L, 3) != LUA_TSTRING)
        return not_measured(L, "SkillEffect:AddDropper() form other than (SpaceDamage, string)");
    add_copy(L, "effect", 2);
    int row = last_row(L, "effect");
    lua_pushinteger(L, 8);
    row_hidden(L, row, &SHOT_KIND);
    lua_pushvalue(L, 3);
    row_hidden(L, row, &SHOT_IMAGE);
    return 0;
}

/* AddAnimation(Point, name[, mode]): a row at the Point with sAnimation = name
 * (probe build_other; weapon rows of Prime_Lightning). The mode (a number:
 * ANIM_NO_DELAY, ...) changes no row field (lab probe 2026-12-22). */
static int effect_AddAnimation(lua_State *L)
{
    int x, y;
    check_obj(L, 1, &SKILL_EFFECT);
    int n = lua_gettop(L);
    if ((n != 3 && n != 4) || !gs_to_point(L, 2, &x, &y) || lua_type(L, 3) != LUA_TSTRING || (n == 4 && lua_type(L, 4) != LUA_TNUMBER))
        return not_measured(L, "SkillEffect:AddAnimation() form other than (Point, string[, number])");
    row_str(L, new_row(L, "effect", x, y), "sAnimation", lua_tostring(L, 3));
    return 0;
}

/* AddEmitter(Point, name): a row at the Point, sAnimation "add_emitter_" .. name. */
static int effect_AddEmitter(lua_State *L)
{
    int x, y;
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 3 || !gs_to_point(L, 2, &x, &y) || lua_type(L, 3) != LUA_TSTRING)
        return not_measured(L, "SkillEffect:AddEmitter() form other than (Point, string)");
    int row = new_row(L, "effect", x, y);
    lua_pushfstring(L, "add_emitter_%s", lua_tostring(L, 3));
    row_set(L, row, "sAnimation");
    return 0;
}

/* AddBounce(Point, n): a row at (-1,-1) with the script
 * Board:Bounce(Point( X, Y ),N); N is the engine integer of n (2.5 gave 2). */
static int effect_AddBounce(lua_State *L)
{
    int x, y;
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 3 || !gs_to_point(L, 2, &x, &y) || !lua_isnumber(L, 3))
        return not_measured(L, "SkillEffect:AddBounce() form other than (Point, number)");
    int row = new_row(L, "effect", -1, -1);
    lua_pushfstring(L, "Board:Bounce(Point( %d, %d ),%d)", x, y, (int)check_int(L, 3));
    row_set(L, row, "sScript");
    return 0;
}

/* AddDelay(t): a hidden row at (-1,-1) with fDelay t. */
static int effect_AddDelay(lua_State *L)
{
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 2 || !lua_isnumber(L, 2))
        return not_measured(L, "SkillEffect:AddDelay() form other than (number)");
    int row = new_row(L, "effect", -1, -1);
    row_num(L, row, "fDelay", lua_tonumber(L, 2));
    lua_pushboolean(L, 1);
    row_set(L, row, "bHide");
    return 0;
}

/* AddAirstrike(Point, image): a row at (0, y) with fDelay -2, then a hidden
 * row at (-1,-1) with fDelay 0.375 + 0.125 x (lab probe airstrike 2026-12-22:
 * x 0 to 7 on two rows, 16 of 16; Env_Airstrike rows of log 0110: 23 of 23
 * calls have the row at (0, y)). The image is in no row field the recorder
 * reads. AddReverseAirstrike: the plane flies along y: a row at (x, 0), then
 * 0.375 + 0.125 y (lab probe stops 2026-12-23: (3,0) and (5,4)). */
static int add_airstrike(lua_State *L, int along_y)
{
    int x, y;
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 3 || !gs_to_point(L, 2, &x, &y) || lua_type(L, 3) != LUA_TSTRING)
        return not_measured(L, "SkillEffect:AddAirstrike() form other than (Point, string)");
    int first = along_y ? new_row(L, "effect", x, 0) : new_row(L, "effect", 0, y);
    row_num(L, first, "fDelay", -2);
    /* the presentation (ours): GS_FX_AIRSTRIKE or _Y, the plane's image, its target tile */
    lua_pushinteger(L, along_y ? 9 : 4);
    row_hidden(L, first, &SHOT_KIND);
    lua_pushvalue(L, 3);
    row_hidden(L, first, &SHOT_IMAGE);
    gs_push_point(L, x, y);
    row_hidden(L, first, &SHOT_FROM);
    lua_pop(L, 1);
    int row = new_row(L, "effect", -1, -1);
    row_num(L, row, "fDelay", 0.375 + 0.125 * (along_y ? y : x));
    lua_pushboolean(L, 1);
    row_set(L, row, "bHide");
    return 0;
}

static int effect_AddAirstrike(lua_State *L)
{
    return add_airstrike(L, 0);
}

static int effect_AddReverseAirstrike(lua_State *L)
{
    return add_airstrike(L, 1);
}

/* AddSound(name): a row at (-1,-1) with sSound; AddScript(text): with sScript. */
static int add_text_row(lua_State *L, const char *list, const char *field)
{
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 2 || lua_type(L, 2) != LUA_TSTRING)
        return not_measured(L, "SkillEffect:AddSound()/AddScript() form other than (string)");
    row_str(L, new_row(L, list, -1, -1), field, lua_tostring(L, 2));
    return 0;
}

static int effect_AddSound(lua_State *L)
{
    return add_text_row(L, "effect", "sSound");
}

static int effect_AddScript(lua_State *L)
{
    return add_text_row(L, "effect", "sScript");
}

static int effect_AddQueuedScript(lua_State *L)
{
    return add_text_row(L, "q_effect", "sScript");
}

/* AddBoardShake(t): a row with the script Board:StartShake(T), T as C's %f. */
static int effect_AddBoardShake(lua_State *L)
{
    char text[64];
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 2 || !lua_isnumber(L, 2))
        return not_measured(L, "SkillEffect:AddBoardShake() form other than (number)");
    snprintf(text, sizeof text, "Board:StartShake(%f)", (double)lua_tonumber(L, 2));
    row_str(L, new_row(L, "effect", -1, -1), "sScript", text);
    return 0;
}

/* AddBurst(Point, name, dir): a row with the script Board:AddBurst(Point( X, Y ),"name",DIR). */
static int effect_AddBurst(lua_State *L)
{
    int x, y;
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 4 || !gs_to_point(L, 2, &x, &y) || lua_type(L, 3) != LUA_TSTRING || !lua_isnumber(L, 4))
        return not_measured(L, "SkillEffect:AddBurst() form other than (Point, string, number)");
    int row = new_row(L, "effect", -1, -1);
    lua_pushfstring(L, "Board:AddBurst(Point( %d, %d ),\"%s\",%d)", x, y, lua_tostring(L, 3), (int)check_int(L, 4));
    row_set(L, row, "sScript");
    return 0;
}

/* AddVoice(name, n): a row with the script PrepareVoiceEvent("name",N). */
static int effect_AddVoice(lua_State *L)
{
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 3 || lua_type(L, 2) != LUA_TSTRING || !lua_isnumber(L, 3))
        return not_measured(L, "SkillEffect:AddVoice() form other than (string, number)");
    int row = new_row(L, "effect", -1, -1);
    lua_pushvalue(L, 2); /* the last one asked for (gs_mission_end_voice) */
    lua_setfield(L, LUA_REGISTRYINDEX, "gc.voice");
    lua_pushfstring(L, "PrepareVoiceEvent(\"%s\",%d)", lua_tostring(L, 2), (int)check_int(L, 3));
    row_set(L, row, "sScript");
    return 0;
}

static int effect_AddQueuedVoice(lua_State *L)
{
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 3 || lua_type(L, 2) != LUA_TSTRING || !lua_isnumber(L, 3))
        return not_measured(L, "SkillEffect:AddQueuedVoice() form other than (string, number)");
    int row = new_row(L, "q_effect", -1, -1);
    lua_pushfstring(L, "PrepareVoiceEvent(\"%s\",%d)", lua_tostring(L, 2), (int)check_int(L, 3));
    row_set(L, row, "sScript");
    return 0;
}

/* AddCharge, AddMove, AddBurrow and their queued forms (PointList, delay): one
 * movement row from the first to the last Point, fDelay the delay (-1 and 0).
 * A list of fewer than 2 Points: no row (lab probe stops 2026-12-23: AddMove
 * with 0 and 1, AddQueuedMove with 0; the Leaper boss with a unit in its way:
 * its other rows still act). */
static int add_path_move(lua_State *L, const char *list, const char *name, int charge)
{
    int ax, ay, bx, by;
    check_obj(L, 1, &SKILL_EFFECT);
    /* also recorder v32 probe build_charge_empty, log 0108: AddCharge and
     * AddQueuedCharge with an empty list */
    if (lua_gettop(L) == 3 && lua_isnumber(L, 3) && is_obj(L, 2, &POINT_LIST)) {
        push_items(L, 2);
        int empty = lua_objlen(L, -1) < 2;
        lua_pop(L, 1);
        if (empty)
            return 0;
    }
    if (lua_gettop(L) != 3 || !lua_isnumber(L, 3) || !path_ends(L, 2, &ax, &ay, &bx, &by))
        return luaL_error(L, "SkillEffect:%s() form other than (PointList, number): not measured yet (recorder probe)",
                          name);
    move_row(L, list, ax, ay, bx, by, lua_tonumber(L, 3), charge);
    return 0;
}

static int effect_AddCharge(lua_State *L)
{
    return add_path_move(L, "effect", "AddCharge", 1);
}

static int effect_AddMove(lua_State *L)
{
    return add_path_move(L, "effect", "AddMove", 0);
}

static int effect_AddQueuedCharge(lua_State *L)
{
    return add_path_move(L, "q_effect", "AddQueuedCharge", 1);
}

static int effect_AddQueuedMove(lua_State *L)
{
    return add_path_move(L, "q_effect", "AddQueuedMove", 0);
}

/* AddLeap(PointList, delay): a row at the first Point with sImageMark
 * advanced/combat/throw_D.png, D the leap's direction as GetDirection, then
 * the movement row. One Point: throw_4 and no movement (lab probe stops
 * 2026-12-23). An empty list stops the real game; ours: no row. */
static int effect_AddLeap(lua_State *L)
{
    int ax, ay, bx, by;
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 3 || !lua_isnumber(L, 3) || !is_obj(L, 2, &POINT_LIST))
        return not_measured(L, "SkillEffect:AddLeap() form other than (PointList, number)");
    if (!path_ends(L, 2, &ax, &ay, &bx, &by))
        return 0;
    int dx = bx - ax, dy = by - ay;
    char mark[40];
    snprintf(mark, sizeof mark, "advanced/combat/throw_%d.png", !dx && !dy ? 4 : abs(dx) > abs(dy) ? (dx > 0 ? 1 : 3) : dy > 0 ? 2 : 0);
    row_str(L, new_row(L, "effect", ax, ay), "sImageMark", mark);
    lua_pop(L, 1);
    if (!dx && !dy)
        return 0;
    move_row(L, "effect", ax, ay, bx, by, lua_tonumber(L, 3), 0);
    return 0;
}

/* AddTeleport(a, b, delay): the movement row a -> b (fDelay the delay), then
 * rows at a and b with sImageMark advanced/combat/icons/icon_teleport_glow.png. */
static int effect_AddTeleport(lua_State *L)
{
    int ax, ay, bx, by;
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 4 || !gs_to_point(L, 2, &ax, &ay) || !gs_to_point(L, 3, &bx, &by) || !lua_isnumber(L, 4))
        return not_measured(L, "SkillEffect:AddTeleport() form other than (Point, Point, number)");
    move_row(L, "effect", ax, ay, bx, by, lua_tonumber(L, 4), 0);
    static const char glow[] = "advanced/combat/icons/icon_teleport_glow.png";
    row_str(L, new_row(L, "effect", ax, ay), "sImageMark", glow);
    row_str(L, new_row(L, "effect", bx, by), "sImageMark", glow);
    return 0;
}

/* AddGrapple(a, b, anim): one row at a with sAnimation "dummy". PROVISIONAL:
 * one probe call, (3,4) (3,3) "hold". */
static int effect_AddGrapple(lua_State *L)
{
    int ax, ay, bx, by;
    check_obj(L, 1, &SKILL_EFFECT);
    if (lua_gettop(L) != 4 || !gs_to_point(L, 2, &ax, &ay) || !gs_to_point(L, 3, &bx, &by) ||
        lua_type(L, 4) != LUA_TSTRING)
        return not_measured(L, "SkillEffect:AddGrapple() form other than (Point, Point, string)");
    int row = new_row(L, "effect", ax, ay);
    row_str(L, row, "sAnimation", "dummy");
    /* tester K6 (2026-11-19): a "hold" grapple webs the pawn on b (its script
       text carries the web for gs_row_scripts; our marker, not game code) */
    if (strcmp(lua_tostring(L, 4), "hold") == 0) {
        char web[48];
        snprintf(web, sizeof web, "gc_web(Point(%d,%d))", bx, by);
        row_str(L, row, "sScript", web);
    }
    return 0;
}

/* SpaceDamage:IsMovement(): true on a movement row. On any other row read
 * from a SkillEffect list with index(): false (12 api_samples in enemy turns,
 * logs 0333 and 0483, all false: the rows that Skill:ScoreList reads). On a
 * row not read from a list the game raised an error (probes build_*: every
 * row that is not a movement). MoveStart and MoveEnd: the movement row's tiles. */
static int damage_IsMovement(lua_State *L)
{
    check_obj(L, 1, &SPACE_DAMAGE);
    lua_getfenv(L, 1);
    lua_pushlightuserdata(L, (void *)&MOVE_FROM);
    lua_rawget(L, -2);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_pushlightuserdata(L, (void *)&FROM_LIST);
        lua_rawget(L, -2);
        if (lua_toboolean(L, -1)) {
            lua_pushboolean(L, 0);
            return 1;
        }
        return luaL_error(L, "SpaceDamage:IsMovement() on a row that is not a movement (an error in the game)");
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int move_end(lua_State *L, const char *key, const char *name)
{
    int x, y;
    check_obj(L, 1, &SPACE_DAMAGE);
    lua_getfenv(L, 1);
    lua_pushlightuserdata(L, (void *)key);
    lua_rawget(L, -2);
    if (!gs_to_point(L, -1, &x, &y))
        return luaL_error(L, "SpaceDamage:%s() on a row that is not a movement: not measured yet (recorder probe)", name);
    gs_push_point(L, x, y);
    return 1;
}

static int damage_MoveStart(lua_State *L)
{
    return move_end(L, &MOVE_FROM, "MoveStart");
}

static int damage_MoveEnd(lua_State *L)
{
    return move_end(L, &MOVE_TO, "MoveEnd");
}

/* SkillEffect(): fields scan values iOwner -1, impact_sound "", piOrigin the
 * default Point; effect and q_effect are empty lists (probe skilleffect_empty). */
static int l_SkillEffect(lua_State *L)
{
    if (lua_gettop(L) != 0)
        return not_measured(L, "SkillEffect() with arguments");
    obj_new(L, &SKILL_EFFECT);
    set_int(L, "iOwner", -1);
    set_str(L, "impact_sound", "");
    set_point(L, "piOrigin", -2147483647, -2147483647);
    obj_new(L, &DAMAGE_LIST);
    lua_pop(L, 1);
    lua_setfield(L, -2, "effect");
    obj_new(L, &DAMAGE_LIST);
    lua_pop(L, 1);
    lua_setfield(L, -2, "q_effect");
    lua_pop(L, 1);
    return 1;
}

/* SoundEffect(Point, sound): SpaceDamage at the Point, damage 0, push 4 (API
 * samples, logs 0101 and 0102), sSound = sound, fDelay 0, no animation
 * (recorder v28 probe soundeffect, log 0104). */
static int l_SoundEffect(lua_State *L)
{
    int x, y;
    if (lua_gettop(L) != 2 || !gs_to_point(L, 1, &x, &y) || lua_type(L, 2) != LUA_TSTRING)
        return not_measured(L, "SoundEffect() form other than (Point, string)");
    push_damage(L, x, y, 0, 4);
    lua_getfenv(L, -1);
    lua_pushvalue(L, 2);
    lua_setfield(L, -2, "sSound");
    lua_pop(L, 1);
    return 1;
}

static int l_PointList(lua_State *L)
{
    if (lua_gettop(L) != 0)
        return not_measured(L, "PointList() with arguments");
    obj_new(L, &POINT_LIST);
    lua_pop(L, 1);
    return 1;
}

/* Objective(text, rep[, potential]): fields scan ("gc", 1) gave rep 1,
 * potential 1, category 0; ("gc", 1, 2) gave potential 2; ("gc", 3) gave
 * potential 3: without a third argument, potential = rep.
 * M1 (2026-11-13): also (text, param1, param2, rep[, potential]), the form of
 * the bonus objectives Kill_Five, Pacifist and Asset (missions.lua). The
 * text parameters are not kept (no field of theirs is measured); rep and
 * potential as in the short form. Evidence: the game's goal_result (recorder
 * v21) lists these objectives with the text id and rep/potential 1/1 and
 * 0/1 (log 0601: Bonus_Simple_Asset 73, Bonus_Simple_Kill_Five 8);
 * test_script_replay compares ours with them. PROVISIONAL until a probe. */
static int l_Objective(lua_State *L)
{
    int n = lua_gettop(L), a = 2;
    if (n >= 4 && lua_type(L, 2) == LUA_TSTRING && lua_type(L, 3) == LUA_TSTRING && lua_type(L, 4) == LUA_TNUMBER) {
        a = 4; /* (text, param1, param2, rep[, potential]) */
        n -= 2;
    }
    if ((n != 2 && n != 3) || lua_type(L, 1) != LUA_TSTRING || lua_type(L, a) != LUA_TNUMBER ||
        (n == 3 && lua_type(L, a + 1) != LUA_TNUMBER))
        return not_measured(L, "Objective() form other than (string, [string, string,] number[, number])");
    int32_t rep = check_int(L, a);
    obj_new(L, &OBJECTIVE);
    lua_pushvalue(L, 1);
    lua_setfield(L, -2, "text");
    /* the text parameters as param1 / param2 (the saves' region objectives
       have these fields, e.g. Bonus_Simple_Asset with Str_Battery_Name) */
    lua_pushstring(L, a == 4 ? lua_tostring(L, 2) : "");
    lua_setfield(L, -2, "param1");
    lua_pushstring(L, a == 4 ? lua_tostring(L, 3) : "");
    lua_setfield(L, -2, "param2");
    set_int(L, "rep", rep);
    set_int(L, "potential", n == 3 ? check_int(L, a + 1) : rep);
    set_int(L, "category", 0);
    lua_pop(L, 1);
    return 1;
}

/* Objective:Failed(): the objective with rep 0, potential and the other
 * fields kept. Evidence: the game's goal_result lists failed objectives
 * as 0/N (log 0601: Bonus_Simple_Mechs 0/1; mission objectives such as
 * Mission_Filler_Obj return self.Objectives:Failed() when lost). Whether
 * it changes the objective itself or returns a new one is not measured:
 * ours returns a new one. PROVISIONAL. */
static int objective_Failed(lua_State *L)
{
    check_obj(L, 1, &OBJECTIVE);
    lua_getfenv(L, 1);
    int src = lua_gettop(L);
    obj_new(L, &OBJECTIVE);
    lua_pushnil(L);
    while (lua_next(L, src) != 0) {
        lua_pushvalue(L, -2);
        lua_insert(L, -2);
        lua_rawset(L, -4);
    }
    set_int(L, "rep", 0);
    lua_pop(L, 1);
    return 1;
}

/* Rect2D(x, y, w, h) and Rect2D(Point(x, y), Point(w, h)): fields scan.
 * Probe rect_float: Rect2D(1.5, 2.5, -0.5, 177.5) gave 2, 2, 0, 178 (round half to even).
 * Probe rect_default (run 13): Rect2D() gave x -1, y -1, w 0, h 0.
 * Probe rect_point_wh (run 14): Rect2D(Point(1, 2), 3, 4) gave 1, 2, 3, 4. */
static int l_Rect2D(lua_State *L)
{
    int n = lua_gettop(L), v[4] = { -1, -1, 0, 0 };
    int points = n == 0 || (n == 2 && gs_to_point(L, 1, &v[0], &v[1]) && gs_to_point(L, 2, &v[2], &v[3]));
    if (!points && n == 3 && gs_to_point(L, 1, &v[0], &v[1])) {
        v[2] = check_int(L, 2);
        v[3] = check_int(L, 3);
        points = 1;
    }
    if (!points && n == 1 && is_obj(L, 1, &RECT2D)) {
        /* Rect2D(Rect2D): the same x, y, w, h (probe Rect2D_rect, run 16) */
        static const char *const k[] = { "x", "y", "w", "h" };
        for (int i = 0; i < 4; i++) {
            lua_getfield(L, 1, k[i]);
            v[i] = (int)lua_tointeger(L, -1);
            lua_pop(L, 1);
        }
        points = 1;
    }
    if (!points && n == 4) {
        for (int i = 0; i < 4; i++)
            v[i] = check_int(L, i + 1);
    } else if (!points)
        return not_measured(L, "Rect2D() form other than (), (x, y, w, h), (Point, w, h), (Point, Point) or (Rect2D)");
    obj_new(L, &RECT2D);
    set_int(L, "x", v[0]);
    set_int(L, "y", v[1]);
    set_int(L, "w", v[2]);
    set_int(L, "h", v[3]);
    lua_pop(L, 1);
    return 1;
}

/* GL_Color(r, g, b[, a]): a userdata with no readable field (fields scan). */
static int l_GL_Color(lua_State *L)
{
    int n = lua_gettop(L);
    if (n != 3 && n != 4)
        return not_measured(L, "GL_Color() form other than 3 or 4 numbers");
    for (int i = 1; i <= n; i++)
        luaL_checknumber(L, i);
    obj_new(L, &GL_COLOR);
    lua_pop(L, 1);
    return 1;
}

/* RegionInfo(Point, Point, number): a userdata with no readable field (fields scan). */
static int l_RegionInfo(lua_State *L)
{
    int x, y;
    if (lua_gettop(L) != 3 || !gs_to_point(L, 1, &x, &y) || !gs_to_point(L, 2, &x, &y) || !lua_isnumber(L, 3))
        return not_measured(L, "RegionInfo() form other than (Point, Point, number)");
    obj_new(L, &REGION_INFO);
    lua_pop(L, 1);
    return 1;
}

/* JoyRumble(magnitude 0 to 1, length in ms): a userdata with no readable field
   (fields scan); rumble.lua's own comment names the two. Kept for gs_rumble. */
static int l_JoyRumble(lua_State *L)
{
    if (lua_gettop(L) != 2 || !lua_isnumber(L, 1) || !lua_isnumber(L, 2))
        return not_measured(L, "JoyRumble() form other than (number, number)");
    obj_new(L, &JOY_RUMBLE);
    lua_pushvalue(L, 1);
    lua_setfield(L, -2, "magnitude");
    lua_pushvalue(L, 2);
    lua_setfield(L, -2, "length");
    lua_pop(L, 1);
    return 1;
}

int gs_rumble(GsScript *gs, const char *name, int *strength, int *ms)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L), r = -1;
    *strength = *ms = 0;
    lua_getglobal(L, "GetRumble");
    if (lua_isfunction(L, -1)) {
        lua_pushstring(L, name);
        if (lua_pcall(L, 1, 1, 0) == 0 && is_obj(L, -1, &JOY_RUMBLE)) {
            lua_getfenv(L, -1);
            lua_getfield(L, -1, "magnitude");
            lua_getfield(L, -2, "length");
            double m = lua_tonumber(L, -2), l = lua_tonumber(L, -1);
            *strength = m <= 0 ? 0 : m >= 1 ? 1000 : (int)(m * 1000 + 0.5);
            *ms = l <= 0 ? 0 : l >= 10000 ? 10000 : (int)l;
            r = *strength && *ms ? 0 : -1;
        }
    }
    lua_settop(L, top);
    return r;
}

/* PilotSkill(a, b): name = a (fields scan). */
static int l_PilotSkill(lua_State *L)
{
    if (lua_gettop(L) != 2 || lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING)
        return not_measured(L, "PilotSkill() form other than (string, string)");
    obj_new(L, &PILOT_SKILL);
    lua_pushvalue(L, 1);
    lua_setfield(L, -2, "name");
    lua_pop(L, 1);
    return 1;
}

/* TipData(a, b): value = b (fields scan). */
static int l_TipData(lua_State *L)
{
    if (lua_gettop(L) != 2 || lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING)
        return not_measured(L, "TipData() form other than (string, string)");
    obj_new(L, &TIP_DATA);
    lua_pushvalue(L, 2);
    lua_setfield(L, -2, "value");
    lua_pop(L, 1);
    return 1;
}

/* Button. Two forms, measured from the game's own Buttons table (run 13 fields
 * scan; run 15 UI probe of all 114 entries):
 * - Button(Rect2D, text[, number]): pos (rect x, y), hitstats = the rect
 *   (Arabic: Rect2D(1180, 882, 200, 40) gives hitstats 1180, 882, 200, 40),
 *   label = text, image "". The number has no readable field. Without the
 *   number (pawn_box_skill, text ""): the same fields.
 * - Button(image, Point[, boolean]): pos = the point, hitstats (-1, -1, 0, 0),
 *   label "", image = the path (combat_order, hangar_left). The boolean has no
 *   readable field.
 * - Button() (probe Button_0, run 16): pos (0, 0), label "", image "",
 *   hitstats x, y (-1, -1); its w and h are not measured.
 * Not measured: Button(button). */
static int l_Button(lua_State *L)
{
    int x, y, w = 0, h = 0, n = lua_gettop(L);
    if (n == 0) {
        obj_new(L, &BUTTON);
        set_point(L, "pos", 0, 0);
        set_str(L, "label", "");
        set_str(L, "image", "");
        obj_new(L, &RECT2D);
        set_int(L, "x", -1);
        set_int(L, "y", -1);
        lua_pop(L, 1);
        lua_setfield(L, -2, "hitstats");
        lua_pop(L, 1);
        return 1;
    }
    int image = (n == 2 || (n == 3 && lua_type(L, 3) == LUA_TBOOLEAN)) && lua_type(L, 1) == LUA_TSTRING &&
                gs_to_point(L, 2, &x, &y);
    if (!image) {
        if ((n != 2 && n != 3) || !is_obj(L, 1, &RECT2D) || lua_type(L, 2) != LUA_TSTRING ||
            (n == 3 && !lua_isnumber(L, 3)))
            return not_measured(L, "Button() form other than (), (Rect2D, string[, number]) or (string, Point[, boolean])");
        lua_getfield(L, 1, "x");
        lua_getfield(L, 1, "y");
        lua_getfield(L, 1, "w");
        lua_getfield(L, 1, "h");
        x = (int)lua_tointeger(L, -4);
        y = (int)lua_tointeger(L, -3);
        w = (int)lua_tointeger(L, -2);
        h = (int)lua_tointeger(L, -1);
        lua_pop(L, 4);
    }
    obj_new(L, &BUTTON);
    set_point(L, "pos", x, y);
    if (image) {
        set_str(L, "label", "");
        lua_pushvalue(L, 1);
        lua_setfield(L, -2, "image");
    } else {
        lua_pushvalue(L, 2);
        lua_setfield(L, -2, "label");
        set_str(L, "image", "");
    }
    obj_new(L, &RECT2D);
    set_int(L, "x", image ? -1 : x);
    set_int(L, "y", image ? -1 : y);
    set_int(L, "w", w);
    set_int(L, "h", h);
    lua_pop(L, 1);
    lua_setfield(L, -2, "hitstats");
    lua_pop(L, 1);
    return 1;
}

/* Text(text, Point, size, align): run 15 UI probe of the game's 43 Texts
 * entries. text = the string as given (not translated), pos = the point (not
 * moved by the align value: pawn_box_water, inventory_new), size = the number,
 * width 2147483647 until the script sets it. The align value has no readable
 * field. Not measured: the other forms (Text(id), Text(id, language), ...)
 * and a fractional size. */
static int l_Text(lua_State *L)
{
    int x, y;
    if (lua_gettop(L) != 4 || lua_type(L, 1) != LUA_TSTRING || !gs_to_point(L, 2, &x, &y) || !lua_isnumber(L, 3) ||
        lua_tonumber(L, 3) != floor(lua_tonumber(L, 3)) || !lua_isnumber(L, 4))
        return not_measured(L, "Text() form other than (string, Point, integer, number)");
    obj_new(L, &TEXT);
    lua_pushvalue(L, 1);
    lua_setfield(L, -2, "text");
    set_point(L, "pos", x, y);
    set_int(L, "size", (int)lua_tointeger(L, 3));
    set_int(L, "width", INT32_MAX);
    lua_pop(L, 1);
    return 1;
}

/* ---- random numbers ---- */

/* random_int(n): 0 .. n-1 (probe random_int_3: 200 calls gave 0 to 2);
 * random_int(1) and random_int(0) give 0 (probes). random_int(a, b): a .. b-1
 * (probe random_int_2_5: 2 to 4). PROVISIONAL: the distribution and the
 * engine's generator are not measurable; ours is uniform from the seeded
 * generator of the script state (gs_seed_random). */
static int l_random_int(lua_State *L)
{
    int n = lua_gettop(L);
    int32_t a = 0, b;
    if (n == 1)
        b = check_int(L, 1);
    else if (n == 2) {
        a = check_int(L, 1);
        b = check_int(L, 2);
    } else
        return not_measured(L, "random_int() with other than 1 or 2 arguments");
    if (n == 1 && b <= 1 && b >= 0) {
        lua_pushinteger(L, 0);
        return 1;
    }
    if (b - (int64_t)a < 2)
        return not_measured(L, n == 1 ? "random_int(n) with n < 0" : "random_int(a, b) with b - a < 2");
    lua_pushinteger(L, a + (lua_Integer)gc_rng_below(gs_rng(L), (uint32_t)(b - (int64_t)a)));
    return 1;
}

/* random_bool(n): true with a chance of 1 in n. Probes (200 calls each):
 * n = 1: 200 true; 2: 97; 4: 48; 8: 26. PROVISIONAL: like random_int, the
 * generator is ours; n < 1 is not measured. */
static int l_random_bool(lua_State *L)
{
    int32_t n;
    if (lua_gettop(L) != 1 || !to_int(L, 1, &n) || n < 1)
        return not_measured(L, "random_bool() with an argument other than n >= 1");
    lua_pushboolean(L, gc_rng_below(gs_rng(L), (uint32_t)n) == 0);
    return 1;
}

void gs_push_pawn_list(lua_State *L, const int32_t *ids, int n)
{
    obj_new(L, &PAWN_LIST); /* stack: list, fields */
    push_items(L, -2);
    for (int i = 0; i < n; i++) {
        lua_pushinteger(L, ids[i]);
        lua_rawseti(L, -2, i + 1);
    }
    lua_pop(L, 2);
}

void gs_install_types(lua_State *L)
{
    point_class(L);
    for (size_t i = 0; i < sizeof obj_classes / sizeof obj_classes[0]; i++)
        obj_class(L, obj_classes[i]);
    static const luaL_Reg ctors[] = {
        { "Point", l_Point },         { "SpaceDamage", l_SpaceDamage }, { "SkillEffect", l_SkillEffect }, { "SoundEffect", l_SoundEffect },
        { "PointList", l_PointList }, { "Objective", l_Objective },     { "Rect2D", l_Rect2D },
        { "GL_Color", l_GL_Color },   { "RegionInfo", l_RegionInfo },   { "JoyRumble", l_JoyRumble },   { "PilotSkill", l_PilotSkill },
        { "TipData", l_TipData },     { "Button", l_Button },     { "Text", l_Text },     { "random_int", l_random_int },   { "random_bool", l_random_bool },
        { "gc_row_shot", l_gc_row_shot }, /* ours (G7 presentation), not an engine function */
        { NULL, NULL },
    };
    for (const luaL_Reg *r = ctors; r->name; r++)
        lua_register(L, r->name, r->func);
}
