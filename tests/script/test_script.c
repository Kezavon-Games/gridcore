/* Tests for script/gs_script.c with synthetic scripts (tests/script/game). */
#include "../test.h"
#include "gs_engine.h"
#include "gs_internal.h"
#include "gs_play.h"
#include "gs_script.h"
#include "lauxlib.h"
#include "lua.h"

static int g_files, g_failed;
static char g_order[256];

static void on_file(const char *file, const char *error, void *ctx)
{
    (void)ctx;
    g_files++;
    if (error)
        g_failed++;
    strncat(g_order, error ? "!" : "+", sizeof g_order - strlen(g_order) - 1);
    strncat(g_order, strrchr(file, '/') ? strrchr(file, '/') + 1 : file, sizeof g_order - strlen(g_order) - 1);
}

TEST(load_order_errors_and_missing_globals)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    CHECK(gs != NULL);
    if (!gs)
        return;
    CHECK_EQ(gs_load_game(gs, on_file, NULL), 1);
    CHECK_STR(g_order, "+scripts.lua+a.lua+b.lua!broken.lua+c.lua");
    CHECK_EQ(g_files, 5);
    CHECK_EQ(g_failed, 1);
    const GsMissing *m;
    int n = gs_missing(gs, &m);
    CHECK_EQ(n, 3);
    if (n == 3) {
        CHECK_STR(m[0].name, "EngineThing");
        CHECK_EQ(m[0].reads, 2);
        CHECK(strstr(m[0].first_where, "a.lua:2") != NULL);
        CHECK_STR(m[1].name, "MissingFunction");
        CHECK_STR(m[2].name, "OtherEngineName");
    }
    gs_close(gs);
}

TEST(undefined_reads_are_nil)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_load_game(gs, NULL, NULL);
    const GsMissing *m;
    CHECK_EQ(gs_missing(gs, &m), 3); /* a.lua took the nil branch: seen_nil is set, so it is not missing */
    gs_close(gs);
}

#define CHECK_POINT(L, name, ex, ey)                                                       \
    do {                                                                                   \
        int px_, py_;                                                                      \
        lua_getglobal(L, name);                                                            \
        CHECK(gs_to_point(L, -1, &px_, &py_));                                             \
        CHECK_EQ(px_, ex);                                                                 \
        CHECK_EQ(py_, ey);                                                                 \
        lua_pop(L, 1);                                                                     \
    } while (0)

#define CHECK_GLOBAL_BOOL(L, name, want)                                                   \
    do {                                                                                   \
        lua_getglobal(L, name);                                                            \
        CHECK(lua_isboolean(L, -1) && lua_toboolean(L, -1) == (want));                     \
        lua_pop(L, 1);                                                                     \
    } while (0)

#define CHECK_GLOBAL_INT(L, name, want)                                                    \
    do {                                                                                   \
        lua_getglobal(L, name);                                                            \
        CHECK(lua_isnumber(L, -1));                                                        \
        CHECK_EQ(lua_tointeger(L, -1), want);                                              \
        lua_pop(L, 1);                                                                     \
    } while (0)

#define CHECK_GLOBAL_STR(L, name, want)                                                    \
    do {                                                                                   \
        lua_getglobal(L, name);                                                            \
        CHECK(lua_type(L, -1) == LUA_TSTRING);                                             \
        CHECK_STR(lua_tostring(L, -1) ? lua_tostring(L, -1) : "", want);                   \
        lua_pop(L, 1);                                                                     \
    } while (0)

#define CHECK_GLOBAL_NIL(L, name)                                                          \
    do {                                                                                   \
        lua_getglobal(L, name);                                                            \
        CHECK(lua_isnil(L, -1));                                                           \
        lua_pop(L, 1);                                                                     \
    } while (0)

/* ok_name is false and err_name contains text. */
#define CHECK_GLOBAL_ERR(L, ok_name, err_name, text)                                       \
    do {                                                                                   \
        CHECK_GLOBAL_BOOL(L, ok_name, 0);                                                  \
        lua_getglobal(L, err_name);                                                        \
        CHECK(lua_tostring(L, -1) && strstr(lua_tostring(L, -1), text) != NULL);           \
        lua_pop(L, 1);                                                                     \
    } while (0)

#define CHECK_GLOBAL_INTS(L, name, want, n)                                                \
    do {                                                                                   \
        lua_getglobal(L, name);                                                            \
        for (int i_ = 0; i_ < (n); i_++) {                                                 \
            lua_rawgeti(L, -1, i_ + 1);                                                    \
            CHECK_EQ(lua_tointeger(L, -1), (want)[i_]);                                    \
            lua_pop(L, 1);                                                                 \
        }                                                                                  \
        lua_pop(L, 1);                                                                     \
    } while (0)

/* A script state with the engine functions and a small API text. */
static GsScript *open_with_engine(void)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    GsEngineConfig cfg = gs_engine_measured;
    cfg.screen_w = 640;
    cfg.screen_h = 480;
    gs_install_engine(gs, &cfg);
    const char *api = "# test api\nfunction StubbedEngineCall\nfunction Point\nnumber TEAM_TEST 6\n"
                      "boolean FLAG_TEST 1\npoint VEC_TEST 0 -1\n";
    char err[64];
    CHECK_EQ(gs_load_api(gs, api, strlen(api), err, sizeof err), 4); /* Point is an engine function already */
    return gs;
}

TEST(engine_functions_and_stubs)
{
    GsScript *gs = open_with_engine();
    lua_State *L = gs_lua(gs);
    CHECK_EQ(luaL_dofile(L, GRIDCORE_TEST_GAME "/scripts/engine.lua"), 0);
    lua_getglobal(L, "px");
    CHECK_EQ(lua_tonumber(L, -1), 3);
    lua_getglobal(L, "py");
    CHECK_EQ(lua_tonumber(L, -1), -1);
    lua_getglobal(L, "dir");
    CHECK_STR(lua_tostring(L, -1), GRIDCORE_TEST_GAME "/");
    lua_getglobal(L, "sx");
    CHECK_EQ(lua_tonumber(L, -1), 640);
    /* Point: values from the recorder probes (runs 10 and 11) */
    CHECK_POINT(L, "add", 4, 7);
    CHECK_POINT(L, "sub", 4, 3);
    CHECK_POINT(L, "mul", 3, 6);
    CHECK_POINT(L, "mul_float", 2, 4);
    CHECK_POINT(L, "default", -2147483647, -2147483647);
    CHECK_POINT(L, "rounded", 2, 2);
    CHECK_POINT(L, "round_a", 2, -2);
    CHECK_POINT(L, "round_b", 0, -1);
    CHECK_POINT(L, "round_c", -2, 2);
    CHECK_POINT(L, "round_d", 0, 0);
    CHECK_POINT(L, "copy", 1, 2);
    CHECK_POINT(L, "written", 7, 2);
    CHECK_POINT(L, "written_float", 2, 2);
    CHECK_POINT(L, "VEC_TEST", 0, -1);
    CHECK_GLOBAL_INT(L, "other_z", 4);
    CHECK_GLOBAL_NIL(L, "fresh_z");  /* fields are per Point */
    CHECK_GLOBAL_NIL(L, "global_z"); /* and not globals */
    CHECK_GLOBAL_BOOL(L, "eq", 1);
    CHECK_GLOBAL_BOOL(L, "ne", 0);
    CHECK_GLOBAL_STR(L, "str", "Point( 1, 2 )");
    CHECK_GLOBAL_STR(L, "ptype", "userdata");
    CHECK_GLOBAL_STR(L, "method_type", "function");
    CHECK_GLOBAL_ERR(L, "ok_neg", "err_neg", "No such operator defined");
    CHECK_GLOBAL_ERR(L, "ok_div", "err_div", "No such operator defined");
    CHECK_GLOBAL_ERR(L, "ok_lt", "err_lt", "No such operator defined");
    CHECK_GLOBAL_ERR(L, "ok_ts", "err_ts", "No such operator defined");
    CHECK_GLOBAL_ERR(L, "ok_pmul", "err_pmul", "No matching overload found");
    CHECK_GLOBAL_BOOL(L, "ok_nmul", 0);
    CHECK_GLOBAL_ERR(L, "ok_one", "err_one", "No matching overload found");
    CHECK_GLOBAL_STR(L, "lua_str", "Point( 1, 2 )");
    CHECK_GLOBAL_INT(L, "manhattan", 7);
    CHECK_GLOBAL_ERR(L, "ok_le", "err_le", "No such operator defined");
    /* SpaceDamage */
    static const int want[] = { 1, 2, 3, 4, 0, 0, 10, 0, 0, 0, 0, 0 };
    CHECK_GLOBAL_INTS(L, "d_fields", want, 12);
    lua_getglobal(L, "d_flags");
    lua_rawgeti(L, -1, 1);
    CHECK(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
    lua_rawgeti(L, -2, 3);
    CHECK_STR(lua_tostring(L, -1), "");
    lua_rawgeti(L, -3, 4);
    CHECK(lua_isnumber(L, -1) && lua_tonumber(L, -1) == 0);
    lua_settop(L, 0);
    CHECK_GLOBAL_STR(L, "dtype", "userdata");
    CHECK_GLOBAL_INT(L, "d_dir", 1);
    CHECK_GLOBAL_STR(L, "d_anim", "test");
    CHECK_GLOBAL_INT(L, "d_written", 2);
    CHECK_GLOBAL_INT(L, "d_other", 1);
    CHECK_GLOBAL_NIL(L, "d_unknown");
    CHECK_POINT(L, "d_loc_ref", 5, 2);
    lua_getglobal(L, "d_arg");
    lua_getfield(L, -1, "loc");
    {
        int x, y;
        CHECK(gs_to_point(L, -1, &x, &y) && x == 1 && y == 2); /* the argument was copied */
    }
    lua_settop(L, 0);
    CHECK_POINT(L, "d0_loc", -1, -1);
    CHECK_GLOBAL_INT(L, "d0_damage", 0);
    CHECK_POINT(L, "dn_loc", -1, -1);
    CHECK_GLOBAL_INT(L, "dn_damage", 5);
    CHECK_GLOBAL_INT(L, "dp_damage", 0);
    CHECK_GLOBAL_INT(L, "df_damage", 2);
    CHECK_GLOBAL_BOOL(L, "d0_hide", 0); /* every form has all defaults (run 12) */
    CHECK_GLOBAL_INT(L, "d0_push", 4);
    CHECK_POINT(L, "dp_loc", 3, 4);
    CHECK_GLOBAL_BOOL(L, "ok_dbad", 0);
    CHECK_GLOBAL_ERR(L, "ok_move", "err_move", "not a movement"); /* probe v27: an error in the game */
    /* SkillEffect, Objective, Rect2D and the other types (fields scan, run 11) */
    CHECK_GLOBAL_INT(L, "e_owner", -1);
    CHECK_GLOBAL_STR(L, "e_sound", "");
    CHECK_POINT(L, "e_origin", -2147483647, -2147483647);
    static const int want_e0[] = { 0, 0 };
    CHECK_GLOBAL_INTS(L, "e_sizes", want_e0, 2);
    static const int want_e[] = { 1, 1, 3, 1, 1, 6 }; /* a copy: iDamage stays 3 */
    CHECK_GLOBAL_INTS(L, "e_after", want_e, 6);
    CHECK_GLOBAL_ERR(L, "ok_idx0", "err_idx0", "outside 1 .. size()");
    /* G4 weapon rows: melee, projectile and artillery add one copy each;
     * AddAnimation adds SpaceDamage(Point) with the animation */
    static const int want_copies[] = { 3, 1, 2, 4, 5, 7, 0, 4 };
    CHECK_GLOBAL_INTS(L, "copies", want_copies, 8);
    CHECK_GLOBAL_STR(L, "anim_name", "anim");
    CHECK_GLOBAL_ERR(L, "ok_melee", "err_melee", "not measured yet"); /* no SpaceDamage */
    CHECK_GLOBAL_ERR(L, "ok_air", "err_air", "AddAirstrike() form other than (Point, string)");
    static const int want_air[] = { 2, 0, 3, -2, 0, -1, -1, 7, 1 }; /* the last delay x 8: 0.375 + 0.125 x 4 */
    CHECK_GLOBAL_INTS(L, "airstrike", want_air, 9);
    CHECK_GLOBAL_INT(L, "e_owner_set", -10); /* recorder v33: 301 environment effects read back -10 */
    CHECK_GLOBAL_ERR(L, "ok_owner_frac", "err_owner_frac", "other than an integer iOwner");
    CHECK_GLOBAL_ERR(L, "ok_sound_set", "err_sound_set", "other than an integer iOwner");
    CHECK_GLOBAL_ERR(L, "ok_origin_read", "err_origin_read", "piOrigin: default not measured");
    CHECK_GLOBAL_ERR(L, "ok_origin_num", "err_origin_num", "a Point piOrigin or");
    CHECK_GLOBAL_ERR(L, "ok_sound_read", "err_sound_read", "impact_sound: default not measured");
    CHECK_GLOBAL_ERR(L, "ok_sound_num", "err_sound_num", "or a string impact_sound");
    static const int want_se[] = { 4, 1, 0, 4 }; /* SoundEffect: API samples */
    CHECK_GLOBAL_INTS(L, "sound_effect", want_se, 4);
    CHECK_GLOBAL_STR(L, "sound_name", "sound");
    /* builders measured by recorder probes build_* (v27, log 0103) */
    lua_getglobal(L, "built_text");
    static const char *const want_text[] = {
        "Board:Bounce(Point( 5, 4 ),2)", "Board:StartShake(1.500000)", "Board:AddBurst(Point( 5, 2 ),\"burst\",4)",
        "PrepareVoiceEvent(\"voice\",-1)", "add_emitter_wind", "advanced/combat/icons/icon_teleport_glow.png",
        "advanced/combat/throw_2.png",
    };
    for (int i = 0; i < 7; i++) {
        lua_rawgeti(L, -1, i + 1);
        CHECK_STR(lua_tostring(L, -1), want_text[i]);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    /* size 12; bounce loc -1; delay 1.5 hidden; charge 1,1 -> 1,3 delay -1;
     * teleport 2,2 -> 2,1 delay 0; leap mark at 1,1, then its move */
    static const int want_built[] = { 12, -1, 15, 1, -1, 1, 3, 1, 0, 1, 3 };
    CHECK_GLOBAL_INTS(L, "built_nums", want_built, 11);
    CHECK_GLOBAL_BOOL(L, "built_move", 1);
    CHECK_GLOBAL_INT(L, "empty_charge_rows", 0);
    lua_getglobal(L, "pl_before");
    lua_rawgeti(L, -1, 1);
    CHECK_EQ(lua_tointeger(L, -1), 0);
    lua_rawgeti(L, -2, 2);
    CHECK(lua_toboolean(L, -1));
    lua_settop(L, 0);
    lua_getglobal(L, "pl_after");
    static const int want_pl[] = { 2, 0, 1, 3, 3 };
    for (int i = 0; i < 5; i++) {
        lua_rawgeti(L, -1, i + 1);
        CHECK_EQ(i == 1 ? lua_toboolean(L, -1) : (int)lua_tointeger(L, -1), want_pl[i]);
        lua_pop(L, 1);
    }
    lua_settop(L, 0);
    /* erase(1) then erase(2) on (0,0) (0,1) (1,1) (0,2): (0,1) (0,2) remain; no return value */
    static const int want_pe[] = { 2, 1, 2, 0 };
    CHECK_GLOBAL_INTS(L, "pe_erased", want_pe, 4);
    CHECK_GLOBAL_BOOL(L, "ok_erase_out", 0);
    static const int want_o[] = { 1, 1, 0, 2 };
    CHECK_GLOBAL_INTS(L, "o_fields", want_o, 4);
    CHECK_GLOBAL_STR(L, "o_text", "t");
    CHECK_GLOBAL_INT(L, "o5_potential", 3); /* potential = rep */
    static const int want_ow[] = { 2, 1 };
    CHECK_GLOBAL_INTS(L, "o_written", want_ow, 2);
    CHECK_GLOBAL_STR(L, "o_wtext", "w");
    CHECK_GLOBAL_NIL(L, "o_unknown");
    static const int want_r[] = { 1, 2, 3, 4, 1, 2, 3, 4, 2, 2, 0, 178, -1, -1, 0, 0, 1, 2, 3, 4 };
    CHECK_GLOBAL_INTS(L, "r_fields", want_r, 20);
    CHECK_GLOBAL_STR(L, "color_type", "userdata");
    CHECK_GLOBAL_BOOL(L, "ok_color", 0);
    CHECK_GLOBAL_STR(L, "region_type", "userdata");
    int rs, rms;
    CHECK(gs_rumble(gs, "strong", &rs, &rms) == 0 && rs == 350 && rms == 250);
    CHECK(gs_rumble(gs, "over", &rs, &rms) == 0 && rs == 1000 && rms == 10000);
    CHECK(gs_rumble(gs, "not there", &rs, &rms) == -1 && rs == 0 && rms == 0);
    CHECK_EQ(lua_gettop(L), 0);
    lua_getglobal(L, "ok_rumble"); /* a form that is not measured */
    CHECK(!lua_toboolean(L, -1));
    lua_settop(L, 0);
    CHECK_GLOBAL_STR(L, "skill_name", "a");
    CHECK_GLOBAL_STR(L, "tip_value", "b");
    CHECK_GLOBAL_STR(L, "list_type", "userdata");
    static const int want_b[] = { 1180, 882, 1180, 882, 200, 40 };
    CHECK_GLOBAL_INTS(L, "b_fields", want_b, 6);
    CHECK_GLOBAL_STR(L, "b_label", "Label_Test");
    CHECK_GLOBAL_STR(L, "b_image", "");
    static const int want_bi[] = { 1810, 285, -1, -1, 0, 0 };
    CHECK_GLOBAL_INTS(L, "bi_fields", want_bi, 6);
    CHECK_GLOBAL_STR(L, "bi_label", "");
    CHECK_GLOBAL_STR(L, "bi_image", "ui/x");
    CHECK_GLOBAL_INT(L, "bi2_x", 3);
    static const int want_br2[] = { 5, 130, 55 };
    CHECK_GLOBAL_INTS(L, "br2_fields", want_br2, 3);
    static const int want_b0[] = { 0, 0, -1, -1 };
    CHECK_GLOBAL_INTS(L, "b0_fields", want_b0, 4);
    CHECK_GLOBAL_STR(L, "b0_text", "|");
    CHECK_GLOBAL_BOOL(L, "ok_b0w", 0);
    static const int want_rr[] = { 1, 2, 3, 4 };
    CHECK_GLOBAL_INTS(L, "rr_fields", want_rr, 4);
    static const int want_tx[] = { 64, 20, 12, 2147483647 };
    CHECK_GLOBAL_INTS(L, "tx_fields", want_tx, 4);
    CHECK_GLOBAL_STR(L, "tx_text", "Ach_Test");
    CHECK_GLOBAL_INT(L, "tx_width", 340);
    CHECK_GLOBAL_BOOL(L, "ok_txw", 0);
    CHECK_GLOBAL_BOOL(L, "ok_txs", 0);
    CHECK_GLOBAL_BOOL(L, "ok_tx1", 0);
    /* random_int, random_bool: measured ranges; the seeded generator is ours */
    lua_getglobal(L, "ri");
    static const char *const keys[] = { "lo3", "hi3", "lo25", "hi25", "zero", "one" };
    static const int want_ri[] = { 0, 2, 2, 4, 0, 0 };
    for (int i = 0; i < 6; i++) {
        lua_getfield(L, -1, keys[i]);
        CHECK_EQ(lua_tointeger(L, -1), want_ri[i]);
        lua_pop(L, 1);
    }
    lua_getfield(L, -1, "yes");
    CHECK(lua_tointeger(L, -1) > 60 && lua_tointeger(L, -1) < 140);
    lua_getfield(L, -2, "yes8");
    CHECK(lua_tointeger(L, -1) > 5 && lua_tointeger(L, -1) < 50);
    lua_getfield(L, -3, "no1");
    CHECK(lua_isnil(L, -1)); /* random_bool(1) is always true */
    lua_settop(L, 0);
    CHECK_GLOBAL_BOOL(L, "ok_rb0", 0);
    CHECK_GLOBAL_BOOL(L, "release", 1);
    lua_getglobal(L, "difficulty");
    CHECK_EQ(lua_tointeger(L, -1), 1);
    lua_getglobal(L, "TEAM_TEST");
    CHECK_EQ(lua_tonumber(L, -1), 6);
    lua_getglobal(L, "FLAG_TEST");
    CHECK(lua_isboolean(L, -1) && lua_toboolean(L, -1));
    lua_settop(L, 0);
    const GsStub *st;
    CHECK_EQ(gs_stubs(gs, &st), 1);
    CHECK_STR(st[0].name, "StubbedEngineCall");
    CHECK_EQ(st[0].calls, 2);
    CHECK(strstr(st[0].first_where, "engine.lua:2") != NULL);
    char err[64];
    CHECK_EQ(gs_load_api(gs, "bogus X\n", 8, err, sizeof err), -1);
    CHECK_STR(err, "line 1: unknown kind");
    gs_close(gs);
}

/* Run Lua text; returns the error text or "" (static buffer). */
static const char *run_lua(lua_State *L, const char *code)
{
    static char err[256];
    err[0] = '\0';
    if (luaL_loadstring(L, code) || lua_pcall(L, 0, 0, 0)) {
        snprintf(err, sizeof err, "%s", lua_tostring(L, -1));
        lua_pop(L, 1);
    }
    return err;
}

/* The runaway guard (2026-11-13): a script that allocates without end fails
   with a memory error, one that loops without end with the instruction
   limit; the state is usable afterwards. */
TEST(runaway_guard)
{
    GsScript *gs = open_with_engine();
    lua_State *L = gs_lua(gs);
    CHECK(strstr(run_lua(L, "local t = {} while true do t[#t + 1] = {} end"), "not enough memory") != NULL);
    lua_gc(L, LUA_GCCOLLECT, 0);
    gs_set_state(gs, NULL); /* a new engine call: a new instruction budget */
    CHECK(strstr(run_lua(L, "while true do end"), "runaway guard") != NULL);
    /* the protected calls of the script layer note their errors, with a count */
    lua_State *L2 = gs_lua(gs);
    gs_errors_clear(gs);
    for (int i = 0; i < 2; i++) {
        CHECK(luaL_loadstring(L2, "error('made for the test')") == 0);
        CHECK(gs_pcall(L2, 0, 0, 0) != 0);
        lua_pop(L2, 1);
    }
    const GsError *noted;
    CHECK_EQ(gs_errors(gs, &noted), 1);
    CHECK_EQ(noted[0].count, 2);
    CHECK_EQ(gs_error_total(gs), 2);
    CHECK(strstr(noted[0].text, "made for the test") != NULL);
    gs_errors_clear(gs);
    CHECK_EQ(gs_errors(gs, NULL), 0);
    gs_set_state(gs, NULL);
    CHECK_STR(run_lua(L, "ok_after = 1 + 1"), "");
    CHECK_GLOBAL_INT(L, "ok_after", 2);
    gs_close(gs);
}

/* Garbage near the limit: the next engine call collects it first, so a normal
   call does not fail (2026-12-22: random failures in the corpus runs). */
TEST(garbage_near_the_limit)
{
    GsScript *gs = open_with_engine();
    lua_State *L = gs_lua(gs);
    lua_gc(L, LUA_GCSTOP, 0); /* as a high threshold after a call with much live data */
    CHECK_STR(run_lua(L, "for i = 1, 20 do local s = string.rep('x', 1048576 + i) end"), "");
    CHECK(lua_gc(L, LUA_GCCOUNT, 0) > 20 * 1024);
    lua_gc(L, LUA_GCSTOP, 0);
    gs_set_state(gs, NULL); /* a new engine call */
    CHECK(lua_gc(L, LUA_GCCOUNT, 0) < 2 * 1024);
    CHECK_STR(run_lua(L, "for i = 1, 10 do local s = string.rep('y', 1048576 + i) end"), "");
    gs_close(gs);
}

/* M1: Objective's long form (text, param1, param2, rep[, potential]) and
   Failed() (goal_result evidence, script/gs_types.c) */
TEST(objective_long_form_and_failed)
{
    GsScript *gs = open_with_engine();
    lua_State *L = gs_lua(gs);
    CHECK_EQ(luaL_dostring(L, "local o = Objective('t', '5', '', 1); o_r, o_p = o.rep, o.potential\n"
                              "local q = Objective('t', 'p', '', 2, 3); q_r, q_p = q.rep, q.potential\n"
                              "local f = Objective('t', 1, 2); local g = f:Failed()\n"
                              "f_r, g_r, g_p, g_t = f.rep, g.rep, g.potential, g.text\n"
                              "ok_str = pcall(Objective, 't', 'p', '', 'Passive_X')"),
             0);
    CHECK_GLOBAL_INT(L, "o_r", 1);
    CHECK_GLOBAL_INT(L, "o_p", 1);
    CHECK_GLOBAL_INT(L, "q_r", 2);
    CHECK_GLOBAL_INT(L, "q_p", 3);
    CHECK_GLOBAL_INT(L, "f_r", 1); /* the objective itself is not changed */
    CHECK_GLOBAL_INT(L, "g_r", 0);
    CHECK_GLOBAL_INT(L, "g_p", 2);
    CHECK_GLOBAL_STR(L, "g_t", "t");
    CHECK_GLOBAL_BOOL(L, "ok_str", 0); /* a string reward (AssetPassive): not measured */
    gs_close(gs);
}

/* G4 step 4: engine functions and builders measured for the weapon rows. */
TEST(weapon_engine_calls)
{
    GsScript *gs = open_with_engine();
    lua_State *L = gs_lua(gs);
    CHECK_EQ(luaL_dostring(L, "d_up = GetDirection(Point(0,-2)) d_right = GetDirection(Point(4,0))\n"
                              "d_down = GetDirection(Point(0,1)) d_left = GetDirection(Point(-1,0))\n"
                              "d_zero, d_tie = GetDirection(Point(0,0)), GetDirection(Point(-1,-1))\n"
                              "d_wide, d_tall = GetDirection(Point(2,1)), GetDirection(Point(1,2))"),
             0);
    CHECK_GLOBAL_INT(L, "d_up", 0);
    CHECK_GLOBAL_INT(L, "d_right", 1);
    CHECK_GLOBAL_INT(L, "d_down", 2);
    CHECK_GLOBAL_INT(L, "d_left", 3);
    CHECK_GLOBAL_INT(L, "d_zero", 4); /* probe v28 */
    CHECK_GLOBAL_INT(L, "d_tie", 0);
    CHECK_GLOBAL_INT(L, "d_wide", 1);
    CHECK_GLOBAL_INT(L, "d_tall", 2);
    /* IsPassiveSkill: a powered squad weapon with Passive = name */
    CHECK_EQ(luaL_dostring(L, "ok_nosquad = pcall(IsPassiveSkill, 'Mass_Repair')"), 0);
    CHECK_GLOBAL_BOOL(L, "ok_nosquad", 0);
    static const char *const squad[] = { "Prime_Test", "Passive_Test" };
    gs_set_squad(gs, squad, 2);
    CHECK_EQ(luaL_dostring(L, "Passive_Test = { Passive = 'Mass_Repair' }; Prime_Test = {}\n"
                              "p_yes, p_no = IsPassiveSkill('Mass_Repair'), IsPassiveSkill('Auto_Shield')"),
             0);
    CHECK_GLOBAL_BOOL(L, "p_yes", 1);
    CHECK_GLOBAL_BOOL(L, "p_no", 0);
    /* an upgraded passive answers to its base name and its own, not to another upgrade */
    CHECK_EQ(luaL_dostring(L, "Passive_Test = { Passive = 'P_FF_A' }\n"
                              "p_base, p_a, p_b = IsPassiveSkill('P_FF'), IsPassiveSkill('P_FF_A'), IsPassiveSkill('P_FF_B')\n"
                              "p_part = IsPassiveSkill('P_F')"),
             0);
    CHECK_GLOBAL_BOOL(L, "p_base", 1);
    CHECK_GLOBAL_BOOL(L, "p_a", 1);
    CHECK_GLOBAL_BOOL(L, "p_b", 0);
    CHECK_GLOBAL_BOOL(L, "p_part", 0);
    gs_close(gs);
}

TEST(board_and_pawn_over_the_core_state) /* G4 step 1 */
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    lua_State *L = gs_lua(gs);
    static GcState st;
    gc_state_init(&st, 3, 2, 1);
    st.power = 5;
    st.turn = 2;
    st.team = 6;
    gc_tile(&st, (GcPoint){ 1, 0 })->terrain = 4; /* mountain */
    gc_tile(&st, (GcPoint){ 1, 0 })->health = 2;
    gc_tile(&st, (GcPoint){ 2, 1 })->flags = GC_TILE_FIRE | GC_TILE_SPAWNING;
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 7;
    snprintf(p.type, sizeof p.type, "TestMech");
    p.pos = (GcPoint){ 2, 1 };
    p.health = 3;
    p.team = 1;
    p.flags = GC_PAWN_MECH | GC_PAWN_FIRE;
    gc_pawn_add(&st, &p);
    GcPawn v = p; /* an enemy for Pawn:IsAvoidingMines */
    v.id = 9;
    v.pos = (GcPoint){ 0, 0 };
    v.team = 6;
    v.flags = 0;
    gc_pawn_add(&st, &v);
    CHECK(strstr(run_lua(L, "return Board:GetSize()"), "attempt to index global 'Board' (a nil value)") != NULL);
    gs_set_state(gs, &st);
    /* M1: GetEnemyCount counts alive enemies, burrowed (off the board) too;
       GetMechDamage: the health the mechs miss */
    {
        GcPawn b = v, d = v;
        b.id = 10;
        b.pos = (GcPoint){ -1, -1 };
        d.id = 11;
        d.health = 0;
        gc_pawn_add(&st, &b);
        gc_pawn_add(&st, &d);
        for (int k = 0; k < st.pawn_count; k++)
            if (st.pawns[k].flags & GC_PAWN_MECH)
                st.pawns[k].max_health = (int16_t)(st.pawns[k].health + 3);
        CHECK_STR(run_lua(L, "ec = Board:GetEnemyCount() * 10 + Board:GetMechDamage()"), "");
        CHECK_GLOBAL_INT(L, "ec", 23);
        /* one or more frozen enemies: one less */
        gc_pawn_find(&st, 9)->flags |= GC_PAWN_FROZEN;
        CHECK_STR(run_lua(L, "ec = Board:GetEnemyCount()"), "");
        CHECK_GLOBAL_INT(L, "ec", 1);
        gc_pawn_find(&st, 10)->flags |= GC_PAWN_FROZEN;
        CHECK_STR(run_lua(L, "ec = Board:GetEnemyCount()"), "");
        CHECK_GLOBAL_INT(L, "ec", 1);
        gc_pawn_find(&st, 9)->flags &= ~(uint32_t)GC_PAWN_FROZEN;
        gc_pawn_remove(&st, 10);
        gc_pawn_remove(&st, 11);
        for (int k = 0; k < st.pawn_count; k++)
            st.pawns[k].max_health = 0;
    }
    { /* the calls of the Advanced Edition's scripts, on a copy */
        static GcState keep;
        keep = st;
        CHECK_STR(run_lua(L, "local q = Board:GetPawn(7)\n"
                             "q:SetInfected(true); assert(q:IsInfected() and Board:GetInfectedCount() == 1)\n"
                             "q:SetInfected(false); assert(not q:IsInfected() and Board:GetInfectedCount() == 0)\n"
                             "q:SetShield(true); assert(q:IsShield()); q:SetShield(false); assert(not q:IsShield())\n"
                             "q:SetHealth(1); assert(q:GetHealth() == 1)\n"
                             "Board:SetSmoke(Point(0, 0), true, true); assert(Board:IsSmoke(Point(0, 0)))\n"
                             "assert(Board:IsEdge(nil) == false)"),
                  "");
        st = keep;
    }
    CHECK_STR(run_lua(L, "local s = Board:GetSize(); r1 = s.x * 10 + s.y\n"
                         "r2 = Board:GetTerrain(Point(1, 0)) * 10 + Board:GetHealth(Point(1, 0))\n"
                         "r3 = Board:IsFire(Point(2, 1)) and Board:IsSpawning(Point(2, 1)) and not Board:IsFire(Point(0, 0))\n"
                         "local q = Board:GetPawn(7); r4 = q:GetId() + q:GetHealth() * 100 + q:GetTeam() * 1000\n"
                         "r5 = q:GetType() .. ':' .. q:GetSpace().x .. q:GetSpace().y\n"
                         "r6 = q:IsMech() and q:IsFire() and not q:IsShield() and q == Board:GetPawn(7)\n"
                         "r7 = Game:GetTurnCount() * 10 + Game:GetTeamTurn()"),
              "");
    /* GetPath: start and end included; round the mountain (1, 0), through the own mech (2, 1) */
    CHECK_STR(run_lua(L, "local a = Board:GetPath(Point(0, 1), Point(1, 1), 18)\n"
                         "assert(a:size() == 2 and a:index(1) == Point(0, 1) and a:index(2) == Point(1, 1))\n"
                         "local c = a:index(1); c.x = 5; assert(a:index(1).x == 0)\n" /* a copy; a SpaceDamage is the item */
                         "local fx = SkillEffect(); fx:AddDamage(SpaceDamage(Point(1, 1), 1)); fx.effect:index(1).iDamage = 9; assert(fx.effect:index(1).iDamage == 9)\n"
                         "assert(Board:GetPath(Point(0, 1), Point(2, 0), 18):size() == 4)\n"
                         "assert(Board:GetPath(Point(0, 1), Point(2, 0), 96):size() == 0)"),
              "");
    lua_getglobal(L, "r1");
    CHECK_EQ(lua_tointeger(L, -1), 32);
    lua_getglobal(L, "r2");
    CHECK_EQ(lua_tointeger(L, -1), 42);
    lua_getglobal(L, "r3");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "r4");
    CHECK_EQ(lua_tointeger(L, -1), 1307);
    lua_getglobal(L, "r5");
    CHECK_STR(lua_tostring(L, -1), "TestMech:21");
    lua_getglobal(L, "r6");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "r7");
    CHECK_EQ(lua_tointeger(L, -1), 26);
    lua_settop(L, 0);
    /* not measured: errors that name the method */
    CHECK(strstr(run_lua(L, "Board:GetLuaString(Point(0, 0))"), "Board:GetLuaString: not measured yet") != NULL);
    CHECK_EQ(strcmp(run_lua(L, "assert(Board:GetCustomTile(Point(0, 0)) == '')"), ""), 0); /* no custom tile: "" */
    /* outside the board every tile reads as road with 4 health, however far (lab probe 2026-12-22) */
    CHECK_STR(run_lua(L, "for _, p in ipairs({ Point(-1, 0), Point(5, 0), Point(-1, -1), Point(90, 90) }) do\n"
                         "assert(Board:GetTerrain(p) == 0 and Board:GetHealth(p) == 4 and not Board:IsBuilding(p) and Board:IsCrackable(p)) end"),
              "");
    { /* IsCrackable of every ground, SetAcid under a unit (lab probe boardask 2026-12-23) */
        GcTile *g = gc_tile(&st, (GcPoint){ 0, 0 }), was = *g;
        static const int8_t yes[10] = { 1, 0, 1, 0, 1, 1, 1, 1, 0, 0 };
        for (int k = 2; k < 10; k++) {
            if (k == 8)
                continue;
            *g = (GcTile){ .terrain = (int8_t)k, .health = 2 };
            CHECK_STR(run_lua(L, yes[k] ? "assert(Board:IsCrackable(Point(0, 0)))" : "assert(not Board:IsCrackable(Point(0, 0)))"), "");
        }
        *g = (GcTile){ .terrain = 4, .health = 2 }; /* the Super Volcano (log 1724) */
        CHECK_STR(run_lua(L, "gc_live_mission = { ID = 'Mission_Final' }; assert(not Board:IsCrackable(Point(0, 0))); gc_live_mission = nil"), "");
        *g = was;
        GcPawn *q = gc_pawn_find(&st, 7);
        GcPawn old = *q;
        GcTile *u = gc_tile(&st, q->pos), wasu = *u;
        q->flags |= GC_PAWN_SHIELD;
        CHECK_STR(run_lua(L, "Board:SetAcid(Point(2, 1), true)"), "");
        CHECK_EQ(q->flags & GC_PAWN_ACID, 0);
        CHECK(u->flags & GC_TILE_ACID);
        *q = old;
        *u = wasu;
    }
    CHECK(strstr(run_lua(L, "Board:GetHealth(Point(0, 0))"), "not measured") != NULL);
    CHECK_STR(run_lua(L, "assert(Board:GetPawn(Point(2, 1)):GetId() == 7)"), "");
    CHECK_STR(run_lua(L, "assert(Board:GetPawn(7):IsGuarding() == false)"), ""); /* pushable: v29 probe */
    CHECK_STR(run_lua(L, "assert(Board:GetPawn(7):GetPathProf() == 16)"), ""); /* team 1, not massive */
    {
        GcPawn *q = gc_pawn_find(&st, 7);
        uint32_t f = q->flags;
        q->flags |= GC_PAWN_ROADRUNNER;
        CHECK_STR(run_lua(L, "assert(Board:GetPawn(7):GetPathProf() == 20)"), "");
        q->flags |= GC_PAWN_FLYING; /* flying wins (VM 2026-12-23) */
        CHECK_STR(run_lua(L, "assert(Board:GetPawn(7):GetPathProf() == 17)"), "");
        q->flags = f;
    }
    /* Pawn:IsAbility: the pilot's skill from gc_pilot_skill (the campaign sets it) */
    CHECK_STR(run_lua(L, "assert(Board:GetPawn(7):IsAbility('Adjacent_Heal') == false)"), "");
    CHECK_STR(run_lua(L, "gc_pilot_skill = { [7] = 'Adjacent_Heal' }"), "");
    CHECK_STR(run_lua(L, "assert(Board:GetPawn(7):IsAbility('Adjacent_Heal') == true)"), "");
    CHECK_STR(run_lua(L, "assert(Board:GetPawn(7):IsAbility('Flying') == false)"), "");
    CHECK_STR(run_lua(L, "gc_pilot_skill = nil"), "");
    CHECK_STR(run_lua(L, "assert(Board:GetPawn(9):IsAvoidingMines() == false)"), ""); /* enemies: 36 of 36 samples */
    CHECK(strstr(run_lua(L, "Board:GetPawn(7):IsAvoidingMines()"), "not measured") != NULL);
    CHECK_STR(run_lua(L, "assert(Board:GetPawn(Point(0, 1)) == nil)"), ""); /* an empty tile: nil (probe v30) */
    { /* a neutral unit the script powers acts in the enemy phase (the satellite rocket, log 0729) */
        GcPawn *q = gc_pawn_find(&st, 7);
        uint32_t keep = q->flags;
        q->flags |= GC_PAWN_NEUTRAL | GC_PAWN_UNPOWERED;
        q->flags &= ~(uint32_t)(GC_PAWN_ENEMY_ACTIVE | GC_PAWN_ACTIVE);
        CHECK_STR(run_lua(L, "Board:GetPawn(7):SetPowered(true)"), "");
        CHECK(q->flags & GC_PAWN_ENEMY_ACTIVE);
        CHECK(q->flags & GC_PAWN_ACTIVE);
        CHECK(!(q->flags & GC_PAWN_UNPOWERED));
        q->flags = keep;
    }
    CHECK_STR(run_lua(L, "assert(select('#', Game:TriggerSound('/test/sound')) == 0)"), ""); /* no result */
    CHECK(strstr(run_lua(L, "Game:TriggerSound()"), "string expected") != NULL);
    { /* M4: the caller takes the sounds, once each */
        GsScript *g = gs_of_L(L);
        char s[GS_SOUNDS_MAX][64];
        CHECK_EQ(gs_take_sounds(g, s, GS_SOUNDS_MAX), 1);
        CHECK_STR(s[0], "/test/sound");
        CHECK_EQ(gs_take_sounds(g, s, GS_SOUNDS_MAX), 0);
        CHECK_STR(run_lua(L, "for i = 1, 20 do Game:TriggerSound('/test/' .. i) end"), ""); /* never past the list */
        CHECK_EQ(gs_take_sounds(g, s, GS_SOUNDS_MAX), GS_SOUNDS_MAX);
        CHECK_STR(s[0], "/test/1");
    }
    CHECK_STR(run_lua(L, "assert(select('#', Board:StartPopEvent('Closing')) == 0)"), ""); /* no result */
    CHECK_STR(run_lua(L, "assert(Game:GetPower():GetValue() == 5)"), "");
    CHECK_STR(run_lua(L, "assert(Board:GetPawn(8) == nil)"), ""); /* M1: an id not in the state (Satellite goals) */
    CHECK_STR(run_lua(L, "Board:GetPawn(7):SetPowered(false)"), "");
    CHECK(gc_pawn_find(&st, 7)->flags & GC_PAWN_UNPOWERED);
    CHECK_STR(run_lua(L, "Board:GetPawn(7):SetPowered(true)"), "");
    CHECK(!(gc_pawn_find(&st, 7)->flags & GC_PAWN_UNPOWERED));
    st.pawn_count = 0; /* a pawn object whose pawn left the state */
    gs_push_pawn(gs, 7);
    lua_setglobal(L, "gone");
    CHECK(strstr(run_lua(L, "gone:GetId()"), "not in the state") != NULL);
    /* step 2 methods (measured by the API samples) */
    st.pawn_count = 0;
    gc_pawn_add(&st, &p);
    p.id = 8;
    snprintf(p.type, sizeof p.type, "MinorVek");
    p.pos = (GcPoint){ 0, 0 };
    p.team = 6;
    p.flags = 0;
    gc_pawn_add(&st, &p);
    p.id = 9;
    snprintf(p.type, sizeof p.type, "BigVek");
    p.pos = (GcPoint){ 0, 1 };
    gc_pawn_add(&st, &p);
    gc_tile(&st, (GcPoint){ 2, 0 })->flags = GC_TILE_BUILDING;
    gc_tile(&st, (GcPoint){ 2, 0 })->terrain = 1;
    gc_tile(&st, (GcPoint){ 2, 0 })->health = 0;
    CHECK_STR(run_lua(L, "MinorVek = { Minor = true }; BigVek = {}\n"
                         "r9 = Board:GetPawnTeam(Point(2, 1)) * 10 + Board:GetPawnTeam(Point(1, 1))\n"
                         "r10 = Board:IsPawnSpace(Point(0, 0)) and not Board:IsPawnSpace(Point(1, 1))"
                         " and Board:IsPawnTeam(Point(0, 0), 6) and not Board:IsPawnTeam(Point(0, 0), 1)\n"
                         "r11 = Board:IsBlocked(Point(1, 0), 0) and Board:IsBlocked(Point(2, 0), 3)"
                         " and Board:IsBlocked(Point(0, 1), 0) and not Board:IsBlocked(Point(1, 1), 0)\n"
                         "r12 = Board:IsDamaged(Point(2, 0)) and not Board:IsPowered(Point(2, 0))"
                         " and Board:IsTerrain(Point(1, 0), 4) and Board:IsValid(Point(2, 1)) and not Board:IsValid(Point(3, 0))\n"
                         "r13 = Board:GetPawnCount(6) * 100 + Board:GetPawnCount(-1) * 10 + Board:GetPawnCount(1)\n"
                         "r14 = Board:GetDistanceToPawn(Point(0, 0), 1) * 10 + (Board:IsPawnAlive(9) and 1 or 0)"),
              "");
    lua_getglobal(L, "r9");
    CHECK_EQ(lua_tointeger(L, -1), 12); /* team 1 on (2,1); none (2) on (1,1) */
    lua_getglobal(L, "r10");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "r11");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "r12");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "r13");
    CHECK_EQ(lua_tointeger(L, -1), 211); /* the Minor Vek is not major */
    { /* frozen major units: one less in the major count, not one each */
        GcPawn w = *gc_pawn_find(&st, 9);
        w.id = 12;
        w.pos = (GcPoint){ 0, 2 };
        gc_pawn_add(&st, &w);
        w.id = 13;
        w.pos = (GcPoint){ 1, 2 };
        gc_pawn_add(&st, &w);
        CHECK_STR(run_lua(L, "assert(Board:GetPawnCount(-1) == 3)"), "");
        gc_pawn_find(&st, 9)->flags |= GC_PAWN_FROZEN;
        CHECK_STR(run_lua(L, "assert(Board:GetPawnCount(-1) == 2 and Board:GetPawnCount(6) == 4)"), "");
        gc_pawn_find(&st, 12)->flags |= GC_PAWN_FROZEN;
        CHECK_STR(run_lua(L, "assert(Board:GetPawnCount(-1) == 2)"), "");
        gc_pawn_find(&st, 9)->flags &= ~GC_PAWN_FROZEN;
        gc_pawn_remove(&st, 12);
        gc_pawn_remove(&st, 13);
    }
    /* answers without which the caller's script stopped */
    CHECK_STR(run_lua(L, "assert(Game:IsVoicePopup() == false); Game:AddTutorial('Tutorial_X', Point(0, 0))\n"
                         "assert(Board:IsDangerousItem(Point(-1, 9)) == false)"),
              "");
    { /* M12b: a wreck in a chasm is no pawn space, on ground it is */
        GcPawn *w = gc_pawn_find(&st, 9);
        GcTile *at = gc_tile(&st, (GcPoint){ 0, 1 });
        int hp = w->health, terrain = at->terrain;
        w->health = 0;
        CHECK_STR(run_lua(L, "s1 = Board:IsPawnSpace(Point(0, 1))"), "");
        at->terrain = 9;
        CHECK_STR(run_lua(L, "s2 = Board:IsPawnSpace(Point(0, 1))"), "");
        w->health = (int16_t)hp;
        at->terrain = (int8_t)terrain;
        lua_getglobal(L, "s1");
        CHECK(lua_toboolean(L, -1));
        lua_getglobal(L, "s2");
        CHECK(!lua_toboolean(L, -1));
        lua_pop(L, 2);
    }
    lua_getglobal(L, "r14");
    CHECK_EQ(lua_tointeger(L, -1), 31);
    /* IsBlocked on a chasm (path_probe, 4 tiles) by profile; terrain 2 (v38 tile_probe): never */
    gc_tile(&st, (GcPoint){ 1, 1 })->terrain = 9;
    CHECK_STR(run_lua(L, "assert(Board:IsBlocked(Point(1, 1), 0) and Board:IsBlocked(Point(1, 1), 103)"
                         " and not Board:IsBlocked(Point(1, 1), 1) and not Board:IsBlocked(Point(1, 1), 97))"),
              "");
    CHECK_STR(run_lua(L, "assert(Board:IsBlocked(Point(1, 1), 20) and not Board:IsBlocked(Point(1, 1), 5))"), "");
    /* pawns (v39 tile_probe): an enemy blocks profile 9, a player mech does not */
    CHECK_STR(run_lua(L, "assert(Board:IsBlocked(Point(0, 1), 9))"), ""); /* BigVek, team 6 */
    CHECK_STR(run_lua(L, "assert(not Board:IsBlocked(Point(2, 1), 9) and Board:IsBlocked(Point(2, 1), 1))"), "");
    /* every profile answers (lab probe `pathprof`): 20 is a mech with Road_Runner (tester 2026-12-23: Hydraulic
       Legs had no target beside a unit); water blocks the low bits 0 and 7, ice only 7 */
    CHECK_STR(run_lua(L, "for p = 0, 127 do assert(Board:IsBlocked(Point(0, 1), p) and Board:IsBlocked(Point(2, 1), p) == (p ~= 9)) end"), "");
    int was = gc_tile(&st, (GcPoint){ 1, 1 })->terrain;
    gc_tile(&st, (GcPoint){ 1, 1 })->terrain = 3;
    CHECK_STR(run_lua(L, "for p = 0, 127 do assert(Board:IsBlocked(Point(1, 1), p) == (p % 16 == 0 or p % 16 == 7)) end"), "");
    gc_tile(&st, (GcPoint){ 1, 1 })->terrain = 5;
    CHECK_STR(run_lua(L, "for p = 0, 127 do assert(Board:IsBlocked(Point(1, 1), p) == (p % 16 == 7)) end"), "");
    gc_tile(&st, (GcPoint){ 1, 1 })->terrain = (int8_t)was;
    gc_pawn_find(&st, 9)->team = 2; /* a team 2 pawn (v39 tile_probe): like a player pawn */
    CHECK_STR(run_lua(L, "assert(not Board:IsBlocked(Point(0, 1), 9) and Board:IsBlocked(Point(0, 1), 1))"), "");
    gc_pawn_find(&st, 9)->team = 6;
    gc_tile(&st, (GcPoint){ 2, 1 })->terrain = 9; /* a player mech on a chasm: the pawn result */
    CHECK_STR(run_lua(L, "assert(Board:IsBlocked(Point(2, 1), 1) and not Board:IsBlocked(Point(2, 1), 9))"), "");
    gc_tile(&st, (GcPoint){ 2, 1 })->terrain = 0;
    gc_tile(&st, (GcPoint){ 1, 1 })->terrain = 2;
    CHECK_STR(run_lua(L, "assert(not Board:IsBlocked(Point(1, 1), 0) and not Board:IsBlocked(Point(1, 1), 103))"), "");
    gc_tile(&st, (GcPoint){ 1, 1 })->terrain = 14;
    CHECK(strstr(run_lua(L, "Board:IsBlocked(Point(1, 1), 0)"), "on terrain 14: not measured") != NULL);
    gc_tile(&st, (GcPoint){ 1, 1 })->terrain = 0;
    /* GetSimplePath (recorder v30 path_probe): a straight line; empty past a
     * pawn, building or mountain; the end tile does not block */
    CHECK_STR(run_lua(L, "local a = Board:GetSimplePath(Point(0, 1), Point(2, 1))\n"
                         "local b = Board:GetSimplePath(Point(0, 0), Point(2, 0))\n"
                         "local c = Board:GetSimplePath(Point(2, 1), Point(1, 1))\n"
                         "r15 = a:size() * 100 + b:size() * 10 + c:size()\n"
                         "r16 = a:index(2).x * 10 + a:index(3).x"),
              "");
    lua_getglobal(L, "r15");
    CHECK_EQ(lua_tointeger(L, -1), 302);
    lua_getglobal(L, "r16");
    CHECK_EQ(lua_tointeger(L, -1), 12);
    CHECK(strstr(run_lua(L, "Board:GetSimplePath(Point(0, 0), Point(1, 1))"), "not measured") != NULL);
    /* across acid, fire and spawning tiles and a chasm: passes (path_probe,
     * tile_probe); across a frozen tile: not measured */
    gc_tile(&st, (GcPoint){ 1, 1 })->flags = GC_TILE_ACID;
    CHECK_STR(run_lua(L, "assert(Board:GetSimplePath(Point(0, 1), Point(2, 1)):size() == 3)"), "");
    gc_tile(&st, (GcPoint){ 1, 1 })->flags = GC_TILE_FIRE | GC_TILE_SPAWNING;
    gc_tile(&st, (GcPoint){ 1, 1 })->terrain = 9;
    CHECK_STR(run_lua(L, "assert(Board:GetSimplePath(Point(0, 1), Point(2, 1)):size() == 3)"), "");
    gc_tile(&st, (GcPoint){ 1, 1 })->terrain = 0;
    gc_tile(&st, (GcPoint){ 1, 1 })->flags = GC_TILE_FROZEN; /* PROVISIONAL: passes as ice (2026-11-17) */
    CHECK_STR(run_lua(L, "assert(Board:GetSimplePath(Point(0, 1), Point(2, 1)):size() == 3)"), "");
    gc_tile(&st, (GcPoint){ 1, 1 })->flags = GC_TILE_SHIELD; /* PROVISIONAL: passes (2026-12-23) */
    CHECK_STR(run_lua(L, "assert(Board:GetSimplePath(Point(0, 1), Point(2, 1)):size() == 3)"), "");
    gc_tile(&st, (GcPoint){ 1, 1 })->flags = 0;
    /* IsEdge (API samples): the outer ring; GetPawnSpace: the pawn's tile */
    CHECK_STR(run_lua(L, "assert(Board:IsEdge(Point(0, 1)) and Board:IsEdge(Point(2, 0)))\n"
                         "local p = Board:GetPawnSpace(7); assert(p.x == 2 and p.y == 1)"),
              "");
    CHECK(strstr(run_lua(L, "Board:IsEdge(Point(5, 5))"), "not measured") != NULL);
    CHECK_STR(run_lua(L, "assert(Board:GetPawnSpace(99).x == -1)"), ""); /* PROVISIONAL: no such unit */
    /* IsDeadly (api samples 12 of 12): damage >= health of the pawn on the
     * tile, doubled on acid; an empty tile is false; a shield is not measured */
    CHECK_STR(run_lua(L, "local q = Board:GetPawn(7)\n"
                         "assert(Board:IsDeadly(SpaceDamage(Point(2, 1), 3), q))\n"
                         "assert(not Board:IsDeadly(SpaceDamage(Point(2, 1), 2), q))\n"
                         "assert(not Board:IsDeadly(SpaceDamage(Point(1, 1), 5), q))"),
              "");
    { /* on cracked ground a walker falls (log 1694), a flyer does not; no damage opens nothing */
        GcTile *u = gc_tile(&st, (GcPoint){ 2, 1 });
        uint16_t wasf = u->flags;
        u->flags |= GC_TILE_CRACKED;
        CHECK_STR(run_lua(L, "local q = Board:GetPawn(7)\n"
                             "assert(Board:IsDeadly(SpaceDamage(Point(2, 1), 1), q))\n"
                             "assert(not Board:IsDeadly(SpaceDamage(Point(2, 1), 0), q))"), "");
        gc_pawn_at(&st, (GcPoint){ 2, 1 })->flags ^= GC_PAWN_FLYING;
        CHECK_STR(run_lua(L, "assert(not Board:IsDeadly(SpaceDamage(Point(2, 1), 1), Board:GetPawn(7)))"), "");
        gc_pawn_at(&st, (GcPoint){ 2, 1 })->flags ^= GC_PAWN_FLYING;
        u->flags = wasf;
    }
    gc_pawn_find(&st, 7)->boosted = 1; /* a boosted attacker: 1 more (VM 2026-12-25) */
    CHECK_STR(run_lua(L, "local q = Board:GetPawn(7)\n"
                         "assert(Board:IsDeadly(SpaceDamage(Point(2, 1), 2), q))\n"
                         "assert(not Board:IsDeadly(SpaceDamage(Point(2, 1), 1), q))\n"
                         "assert(not Board:IsDeadly(SpaceDamage(Point(2, 1), 0), q))\n"
                         "assert(not Board:IsDeadly(SpaceDamage(Point(2, 1), 2), nil))"),
              "");
    gc_pawn_find(&st, 7)->boosted = 0;
    gc_pawn_find(&st, 7)->flags |= GC_PAWN_ACID;
    CHECK_STR(run_lua(L, "assert(Board:IsDeadly(SpaceDamage(Point(2, 1), 2), Board:GetPawn(7)))"), "");
    gc_pawn_find(&st, 7)->flags |= GC_PAWN_SHIELD;
    /* a shield: only DAMAGE_DEATH; armor takes 1 off; DAMAGE_ZERO and -1: false (lab probe deadly) */
    CHECK_STR(run_lua(L, "local q = Board:GetPawn(7)\n"
                         "assert(not Board:IsDeadly(SpaceDamage(Point(2, 1), 8), q))\n"
                         "assert(Board:IsDeadly(SpaceDamage(Point(2, 1), 1000), q))"),
              "");
    gc_pawn_find(&st, 7)->flags &= ~(uint32_t)(GC_PAWN_ACID | GC_PAWN_SHIELD);
    gc_pawn_find(&st, 7)->flags |= GC_PAWN_ARMOR;
    CHECK_STR(run_lua(L, "local q = Board:GetPawn(7)\n"
                         "assert(not Board:IsDeadly(SpaceDamage(Point(2, 1), 3), q))\n"
                         "assert(Board:IsDeadly(SpaceDamage(Point(2, 1), 4), nil))\n"
                         "assert(not Board:IsDeadly(SpaceDamage(Point(2, 1), 500), q))\n"
                         "assert(not Board:IsDeadly(SpaceDamage(Point(2, 1), -1), q))\n"
                         "assert(q:IsPowered()) q:SetPowered(false) assert(not q:IsPowered()) q:SetPowered(true)\n"
                         "_G[q:GetType()] = { MoveSpeed = 3, Jumper = true }\n"
                         "assert(q:GetBaseMove() == 3 and q:GetMoveSpeed() == 3 and not q:IsGrappled())\n"
                         "assert(q:IsJumper() and not q:IsBurrower())\n"
                         "_G[q:GetType()] = nil\n"
                         "assert(Board:IsCrackable(Point(2, 1)))"),
              "");
    gc_pawn_find(&st, 7)->flags &= ~(uint32_t)GC_PAWN_ARMOR;
    gc_pawn_find(&st, 7)->flags &= ~(uint32_t)(GC_PAWN_ACID | GC_PAWN_SHIELD);
    /* IsSafe (v40 safe maps): needs the targeted tiles; an empty untargeted
     * road tile is safe, a pawn, a targeted tile or a building is not */
    CHECK(strstr(run_lua(L, "Board:IsSafe(Point(1, 1))"), "gs_set_targeted") != NULL);
    {
        GcPoint tg = { 0, 0 };
        gs_set_targeted(gs, &tg, 1);
    }
    CHECK_STR(run_lua(L, "assert(Board:IsSafe(Point(1, 1)) and not Board:IsSafe(Point(0, 1)))\n"
                         "assert(not Board:IsSafe(Point(2, 0)))"),
              "");
    {
        GcPoint tg = { 1, 1 };
        gs_set_targeted(gs, &tg, 1);
    }
    CHECK_STR(run_lua(L, "assert(not Board:IsSafe(Point(1, 1)))"), "");
    gc_tile(&st, (GcPoint){ 1, 1 })->flags = GC_TILE_SMOKE; /* v40 maps, logs 0116 and 0117 */
    CHECK_STR(run_lua(L, "assert(not Board:IsSafe(Point(1, 1)))"), "");
    gc_tile(&st, (GcPoint){ 1, 1 })->flags = GC_TILE_SMOKE | GC_TILE_ACID; /* a kind not in the logs: the rule */
    CHECK_STR(run_lua(L, "assert(not Board:IsSafe(Point(1, 1)))"), "");
    gs_set_targeted(gs, NULL, 0);
    gs_set_targeted(gs, &(GcPoint){ 0, 0 }, 1);
    gc_tile(&st, (GcPoint){ 1, 1 })->flags = GC_TILE_CRACKED; /* untargeted cracked road: safe */
    CHECK_STR(run_lua(L, "assert(Board:IsSafe(Point(1, 1)))"), "");
    gc_tile(&st, (GcPoint){ 1, 1 })->flags = 0;
    gs_set_targeted(gs, NULL, 0);
    /* GetPawns (recorder v43 samples): the team's pawns; only team 6 measured */
    CHECK_STR(run_lua(L, "local l = Board:GetPawns(6)\n"
                         "assert(l:size() == 2 and l:index(1) == 8 and l:index(2) == 9)"),
              "");
    /* DamageList:back() is the last row itself, Pawn:IsBoosted reads the core (2026-12-22) */
    CHECK_STR(run_lua(L, "local fx = SkillEffect() fx:AddDamage(SpaceDamage(Point(1, 0), 1)) fx:AddDamage(SpaceDamage(Point(0, 1), 2))\n"
                         "fx.effect:back().bHide = true\n"
                         "assert(fx.effect:index(2).bHide == true and fx.effect:index(1).bHide == false and fx.effect:back().iDamage == 2)"),
              "");
    /* M1, provisional: team 1, TEAM_MECH 4 and TEAM_ANY 2 list live pawns on the board; other values fail */
    CHECK_STR(run_lua(L, "local l = Board:GetPawns(2); assert(l:size() >= 2)"), "");
    CHECK(strstr(run_lua(L, "Board:GetPawns(3)"), "not measured yet") != NULL);
    gc_pawn_find(&st, 9)->flags |= GC_PAWN_DEAD;
    CHECK(strstr(run_lua(L, "Board:GetPawns(6)"), "dead pawn of the team") != NULL);
    gc_pawn_find(&st, 9)->flags &= ~(uint32_t)GC_PAWN_DEAD;
    /* GetZone (recorder v43 samples): the zone of the map file, in file order */
    CHECK(strstr(run_lua(L, "Board:GetZone('pylons')"), "gs_set_map") != NULL);
    {
        char err[300];
        CHECK_EQ(gs_set_map(gs, "missing", err, sizeof err), -1);
        CHECK_EQ(gs_set_map(gs, "test0", err, sizeof err), 0);
    }
    CHECK_STR(run_lua(L, "local z = Board:GetZone('pylons')\n"
                         "assert(z:size() == 2 and z:index(1) == Point(1, 0) and z:index(2) == Point(0, 1))\n"
                         "assert(Board:GetZone('empty'):size() == 0 and test0 == nil)"),
              "");
    CHECK(strstr(run_lua(L, "Board:GetZone('grass')"), "no such zone") != NULL);
    gs_set_map(gs, NULL, NULL, 0);
    CHECK(strstr(run_lua(L, "Board:GetZone('pylons')"), "gs_set_map") != NULL);
    lua_settop(L, 0);
    /* M1: no building: 99 (any value of 10 or more scores the same in ScorePositioning) */
    CHECK_STR(run_lua(L, "r9 = Board:GetDistanceToBuilding(Point(0, 0))"), "");
    lua_getglobal(L, "r9");
    CHECK_EQ((int)lua_tointeger(L, -1), 99);
    lua_pop(L, 1);
    CHECK(strstr(run_lua(L, "Board:IsPowered(Point(0, 0))"), "not a building") != NULL);
    gs_set_state(gs, NULL);
    CHECK_STR(run_lua(L, "r8 = Board == nil and Game == nil"), "");
    lua_getglobal(L, "r8");
    CHECK(lua_toboolean(L, -1));
    gs_close(gs);
}

TEST(board_get_simple_reachable) /* G7 step 5: api samples, logs 0100 to 0143 */
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    gs_install_engine(gs, &gs_engine_measured);
    lua_State *L = gs_lua(gs);
    static GcState st;
    gc_state_init(&st, 5, 5, 1);
    gc_tile(&st, (GcPoint){ 2, 0 })->terrain = 4; /* mountain above, 2 up */
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 4;
    snprintf(p.type, sizeof p.type, "Scorpion1");
    p.pos = (GcPoint){ 4, 2 }; /* a pawn at the right edge */
    p.health = 2;
    p.team = 6;
    gc_pawn_add(&st, &p);
    gs_set_state(gs, &st);
    /* range 1 from (2, 2): up, right, down, left */
    CHECK_STR(run_lua(L, "local l = Board:GetSimpleReachable(Point(2, 2), 1, false)\n"
                         "local t = {} for i = 1, l:size() do t[#t + 1] = l:index(i).x .. l:index(i).y end\n"
                         "r1 = table.concat(t, ' ')"),
              "");
    lua_getglobal(L, "r1");
    CHECK_STR(lua_tostring(L, -1), "21 32 23 12");
    lua_pop(L, 1);
    /* the whole lines: up stops after the mountain, right after the pawn, the others at the edge */
    CHECK_STR(run_lua(L, "local l = Board:GetSimpleReachable(Point(2, 2), 2147483647, false)\n"
                         "local t = {} for i = 1, l:size() do t[#t + 1] = l:index(i).x .. l:index(i).y end\n"
                         "r2 = table.concat(t, ' ')"),
              "");
    lua_getglobal(L, "r2");
    CHECK_STR(lua_tostring(L, -1), "21 20 32 42 23 24 12 02");
    lua_pop(L, 1);
    /* at the corner: only the board tiles */
    CHECK_STR(run_lua(L, "assert(Board:GetSimpleReachable(Point(0, 0), 1, false):size() == 2)"), "");
    /* flag true: the tiles beside each open line tile too (lab probe reach) */
    CHECK_STR(run_lua(L, "local l = Board:GetSimpleReachable(Point(2, 2), 1, true)\n"
                         "local t = {} for i = 1, l:size() do t[#t + 1] = l:index(i).x .. l:index(i).y end\n"
                         "r4 = table.concat(t, ' ')"),
              "");
    lua_getglobal(L, "r4");
    CHECK_STR(lua_tostring(L, -1), "21 31 11 32 33 31 23 33 13 12 13 11");
    lua_pop(L, 1);
    /* G7 6a: a dead pawn ends the line like a live one (4 api samples) */
    p.id = 5;
    p.pos = (GcPoint){ 2, 3 };
    p.health = 0;
    p.flags = GC_PAWN_DEAD;
    gc_pawn_add(&st, &p);
    CHECK_STR(run_lua(L, "local l = Board:GetSimpleReachable(Point(2, 2), 2147483647, false)\n"
                         "local t = {} for i = 1, l:size() do t[#t + 1] = l:index(i).x .. l:index(i).y end\n"
                         "r3 = table.concat(t, ' ')"),
              "");
    lua_getglobal(L, "r3");
    CHECK_STR(lua_tostring(L, -1), "21 20 32 42 23 12 02");
    lua_pop(L, 1);
    gs_set_state(gs, NULL);
    gs_close(gs);
}

int main(void)
{
    RUN(load_order_errors_and_missing_globals);
    RUN(undefined_reads_are_nil);
    RUN(engine_functions_and_stubs);
    RUN(objective_long_form_and_failed);
    RUN(runaway_guard);
    RUN(garbage_near_the_limit);
    RUN(weapon_engine_calls);
    RUN(board_and_pawn_over_the_core_state);
    RUN(board_get_simple_reachable);
    return test_report();
}
