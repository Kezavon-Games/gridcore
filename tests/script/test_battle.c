#define _POSIX_C_SOURCE 200809L /* mkdtemp */
/* Tests for script/gs_battle.c and script/gs_save.c: the battle session, its
 * undo and reset points and its text save, with synthetic scripts (no game
 * code). */
#include <stdlib.h>
#include <string.h>

#include "../test.h"
#include "gs_battle.h"
#include "gc_turn.h"
#include "gs_fresh.h"
#include "gs_engine.h"
#include "gs_internal.h"
#include "gs_player.h"
#include "lauxlib.h"

static const char TEST_LUA[] =
    "TestMech = { MoveSpeed = 3, SkillList = { 'Test_Count' }, Health = 3 }\n"
    "TestVek = { MoveSpeed = 0, SkillList = { 'Test_Queued' }, Health = 2 }\n"
    /* a Vek weapon: its hit is a queued row, as the game's Vek weapons */
    "TestEgg = { MoveSpeed = 0, SkillList = { 'Test_Hatch' }, Health = 1 }\n"
    /* the normal spider egg's way (WebeggHatch1): a queued row with sPawn on
       the egg's own tile, no removal row */
    "Test_Hatch = {}\n"
    "function Test_Hatch:GetTargetArea(p) local r = PointList(); r:push_back(p); return r end\n"
    "function Test_Hatch:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  local d = SpaceDamage(p1); d.sPawn = 'TestVek'; fx:AddQueuedDamage(d); return fx end\n"
    "Test_Queued = {}\n"
    "function Test_Queued:GetTargetArea(p) local r = PointList()\n"
    "  r:push_back(Point(p.x + 1, p.y)); return r end\n"
    "function Test_Queued:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  fx:AddQueuedDamage(SpaceDamage(p2, 1)); return fx end\n"
    /* a weapon whose effect also changes the mission's Lua state: Reset Turn
       must take that back */
    "Test_Count = {}\n"
    "function Test_Count:GetTargetArea(p) local r = PointList()\n"
    "  r:push_back(Point(p.x + 1, p.y)); return r end\n"
    "function Test_Count:GetSkillEffect(p1, p2) local fx = SkillEffect()\n"
    "  gc_live_mission.Shots = gc_live_mission.Shots + 1\n"
    "  gc_live_mission.Log[#gc_live_mission.Log + 1] = 'shot'\n"
    "  fx:AddDamage(SpaceDamage(p2, 1)); return fx end\n"
    /* a two-click weapon (the Advanced Edition's TwoClick): first x + 1, then
       a tile above or below it; the final effect hits both */
    "TestTwoMech = { MoveSpeed = 3, SkillList = { 'Test_Two' }, Health = 3 }\n"
    "Test_Two = { TwoClick = true }\n"
    "function Test_Two:GetTwoClick() return self.TwoClick end\n"
    "function Test_Two:IsTwoClickException(p1, p2) return false end\n"
    "function Test_Two:GetTargetArea(p) local r = PointList(); r:push_back(Point(p.x + 1, p.y)); return r end\n"
    "function Test_Two:GetSecondTargetArea(p1, p2) local r = PointList()\n"
    "  r:push_back(Point(p2.x, p2.y - 1)); r:push_back(Point(p2.x, p2.y + 1)); return r end\n"
    "function Test_Two:GetSkillEffect(p1, p2) local fx = SkillEffect(); fx:AddDamage(SpaceDamage(p2, 1)); return fx end\n"
    "function Test_Two:GetFinalEffect(p1, p2, p3) local fx = SkillEffect()\n"
    "  fx:AddDamage(SpaceDamage(p2, 1)); fx:AddDamage(SpaceDamage(p3, 1)); return fx end\n"
    "Test_Spawner = { Kind = 'spawner' }\n"
    "Test_Spawner.__index = Test_Spawner\n"
    "Mission_T = { TurnLimit = 3, Name = 'T' }\n"
    "function Mission_T:NextTurn() self.Turns = (self.Turns or 0) + 1 end\n"
    /* the dam's way: a terrain change when a unit is gone (UpdateMission) */
    "function Mission_T:BaseUpdate() self:UpdateMission() end\n" /* as the game's Mission:BaseUpdate */
    "function Mission_T:UpdateMission() self.Updates = (self.Updates or 0) + 1\n"
    "  if self.Watch and not Board:IsPawnAlive(self.Watch) then Board:SetTerrain(Point(0, 0), TERRAIN_WATER) end end\n";

static GsBattle g_b, g_b2;
static GcState g_st;
static char g_text[1 << 16], g_text2[1 << 16];

static GsScript *open_scripts(void)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    char err[200] = "";
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), TEST_LUA), 0);
    return gs;
}

static void start(GsScript *gs)
{
    char err[200] = "";
    gc_state_init(&g_st, 5, 5, 1);
    g_st.turn = 1;
    g_st.team = GC_TEAM_PLAYER;
    g_st.power = 5;
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 3;
    snprintf(p.type, sizeof p.type, "TestMech");
    p.pos = (GcPoint){ 1, 2 };
    p.health = 3;
    p.max_health = 3;
    p.team = GC_TEAM_PLAYER;
    p.flags = GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE;
    gc_pawn_add(&g_st, &p);
    CHECK_EQ(gs_mission_begin(gs, &g_st, "Mission_T", "{ Shots = 0, Log = {}, TestLoc = { 2, 3 } }", "", 2, "", "", "",
                              err, sizeof err),
             0);
    /* a table with a class as its metatable, as the game's spawner */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission.Spawner = setmetatable({ count = 2 }, Test_Spawner)"), 0);
    gs_battle_init(&g_b, gs, &g_st);
    g_b.turn_limit = 3;
    g_b.ai_seed = 7;
}

static double lua_num(GsScript *gs, const char *expr)
{
    lua_State *L = gs_lua(gs);
    char chunk[200];
    snprintf(chunk, sizeof chunk, "return %s", expr);
    double v = -999;
    if (luaL_dostring(L, chunk) == 0) {
        v = lua_isboolean(L, -1) ? lua_toboolean(L, -1) : lua_tonumber(L, -1);
        lua_pop(L, 1);
    } else {
        fprintf(stderr, "lua_num: %s\n", lua_tostring(L, -1));
        lua_pop(L, 1);
    }
    return v;
}

TEST(inputs_and_refusals)
{
    GsScript *gs = open_scripts();
    start(gs);
    GcDamage rows[16];
    int n = 0;
    /* not a target tile; a tile out of reach */
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 4, 4 }, rows, NULL, 16, &n, NULL), GS_BATTLE_REFUSED);
    CHECK_EQ(gs_battle_attack(&g_b, 3, "No_Weapon", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_REFUSED);
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 4, 4 }), GS_BATTLE_REFUSED);
    CHECK_EQ(g_b.acted, 0);
    /* tester 2026-11-27: a frozen mech cannot move or attack (corpus: 0 of 21983) */
    gc_pawn_find(&g_b.st, 3)->flags |= GC_PAWN_FROZEN;
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_REFUSED);
    CHECK_EQ(gs_battle_can_attack(&g_b, 3), GS_BATTLE_REFUSED);
    {
        GcPointSet reach;
        CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, NULL, NULL), GS_BATTLE_OK);
        CHECK_EQ(reach.count, 0);
    }
    CHECK_EQ(gs_battle_blocked(&g_b, 3), GS_BLOCKED_ICE);
    CHECK_EQ(gs_battle_can_use(&g_b, 3, "Test_Count"), GS_BATTLE_REFUSED);
    CHECK_EQ(gs_battle_can_use(&g_b, 3, "Skill_Repair"), GS_BATTLE_OK); /* VM lab 2026-12-26 */
    gc_pawn_find(&g_b.st, 3)->flags &= ~(uint32_t)GC_PAWN_FROZEN;
    CHECK_EQ(gs_battle_blocked(&g_b, 3), GS_BLOCKED_NO);
    /* tester 2026-11-27: an unpowered weapon ('~') stays in its slot and is refused */
    gs_battle_equip(&g_b, 3, "~Test_Count", "-");
    {
        char wn[GS_WEAPONS_MAX][GS_NAME_LEN];
        CHECK_EQ(gs_battle_weapons(&g_b, 3, wn), 2);
        CHECK_STR(wn[0], "~Test_Count");
    }
    CHECK_EQ(gs_battle_attack(&g_b, 3, "~Test_Count", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_REFUSED);
    CHECK(strstr(g_b.msg, "NOT POWERED") != NULL);
    g_b.nequip = 0;
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_OK);
    CHECK(gc_pawn_find(&g_b.st, 3)->pos.y == 3);
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 2 }), GS_BATTLE_REFUSED); /* one move per turn */
    CHECK_EQ(gs_battle_undo(&g_b), 3);
    CHECK(gc_pawn_find(&g_b.st, 3)->pos.y == 2);
    CHECK_EQ(gs_battle_undo(&g_b), -1);
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_OK);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission.Updates = 0"), 0);
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 3 }, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
    CHECK_EQ(n, 1);
    /* the mission's BaseUpdate (and so UpdateMission) ran before and after the
       attack */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(gc_live_mission.Updates == 2)"), 0);
    CHECK_EQ(gs_battle_undo(&g_b), -1); /* no undo after an attack */
    CHECK(!(gc_pawn_find(&g_b.st, 3)->flags & GC_PAWN_ACTIVE));
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 3 }, rows, NULL, 16, &n, NULL), GS_BATTLE_REFUSED);
    CHECK_EQ(gs_battle_can_attack(&g_b, 3), GS_BATTLE_REFUSED); /* K15: no preview after acting */
    gs_battle_close(&g_b);
    gs_close(gs);
}

TEST(reset_turn_restores_the_lua_state)
{
    GsScript *gs = open_scripts();
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Test_Count.Limited = 2; gc_weapon_uses = {}; gc_vek_kills = { [3] = 1 }"), 0);
    start(gs);
    GcDamage rows[16];
    int n = 0;
    CHECK_EQ(gs_battle_reset(&g_b), GS_BATTLE_REFUSED); /* nothing to reset */
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 2, 2 }), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_reset(&g_b), GS_BATTLE_REFUSED); /* a move alone: Undo Move */
    CHECK_EQ(gs_battle_undo(&g_b), 3);
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
    CHECK_EQ(lua_num(gs, "gc_live_mission.Shots"), 1);
    CHECK_EQ(lua_num(gs, "#gc_live_mission.Log"), 1);
    CHECK_EQ(lua_num(gs, "gc_uses_left(3, 'Test_Count')"), 1);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_vek_kills[3] = 5"), 0);
    CHECK_EQ(gs_battle_reset(&g_b), GS_BATTLE_OK);
    CHECK_EQ(lua_num(gs, "gc_live_mission.Shots"), 0);
    CHECK_EQ(lua_num(gs, "#gc_live_mission.Log"), 0);
    /* a Limited weapon's use comes back too, and Adrenaline's kills */
    CHECK_EQ(lua_num(gs, "gc_uses_left(3, 'Test_Count')"), 2);
    CHECK_EQ(lua_num(gs, "gc_vek_kills[3]"), 1);
    /* the copy is still a mission: the class, the Point, the spawner's class */
    CHECK_EQ(lua_num(gs, "gc_live_mission.TurnLimit"), 3);
    CHECK_EQ(lua_num(gs, "gc_live_mission.TestLoc.x * 10 + gc_live_mission.TestLoc.y"), 23);
    CHECK_EQ(lua_num(gs, "getmetatable(gc_live_mission.Spawner) == Test_Spawner"), 1);
    CHECK(gc_state_equal(&g_b.st, &g_st));
    CHECK(gc_pawn_find(&g_b.st, 3)->flags & GC_PAWN_ACTIVE);
    /* the snapshot is not used up: act, and the reset is refused (once per battle) */
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_reset(&g_b), GS_BATTLE_REFUSED);
    CHECK_EQ(lua_num(gs, "gc_live_mission.Shots"), 1);
    /* a 'Temporal Reset' pilot (TimeTravel): one more */
    g_b.resets_max = 2;
    CHECK_EQ(gs_battle_reset(&g_b), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_reset(&g_b), GS_BATTLE_REFUSED);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* a recorded state has an all-zero generator: the session seeds it (a zero
   generator gives 0 for ever: the grid defense resisted every building hit) */
TEST(zero_generator_is_seeded)
{
    GsScript *gs = open_scripts();
    start(gs);
    memset(&g_st.rng, 0, sizeof g_st.rng);
    gs_battle_close(&g_b);
    gs_battle_init(&g_b, gs, &g_st);
    CHECK((g_b.st.rng.s[0] | g_b.st.rng.s[1] | g_b.st.rng.s[2] | g_b.st.rng.s[3]) != 0);
    int low = 0;
    for (int i = 0; i < 200; i++)
        low += gc_rng_below(&g_b.st.rng, 100) < 15;
    CHECK(low > 5 && low < 70); /* about 30 of 200, not 200 */
    gs_battle_close(&g_b);
    gs_close(gs);
}

TEST(zero_generator_is_seeded_on_load)
{
    /* a session text from before the fix has an all-zero generator */
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    memset(&g_b.st.rng, 0, sizeof g_b.st.rng);
    long len = gs_battle_save(&g_b, g_text, sizeof g_text, NULL);
    CHECK(len > 0 && strstr(g_text, "rng 00000000 00000000 00000000 00000000") != NULL);
    CHECK_EQ(gs_battle_load(&g_b, gs, g_text, (size_t)len, err, sizeof err), 0);
    CHECK((g_b.st.rng.s[0] | g_b.st.rng.s[1] | g_b.st.rng.s[2] | g_b.st.rng.s[3]) != 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* a synthetic mission for the fresh start: the functions the game's base
   Mission has (CreateMission, GetMap, GetMapTag, BaseStart, BaseDeployment) */
static const char FRESH_LUA[] =
    "TEAM_PLAYER = rawget(_G, 'TEAM_PLAYER') or 1\nTEAM_ENEMY = rawget(_G, 'TEAM_ENEMY') or 6\n"
    "TestVek = { MoveSpeed = 2, SkillList = {}, Health = 2, DefaultTeam = TEAM_ENEMY }\n"
    "TestPost = { MoveSpeed = 0, SkillList = {}, Health = 1, DefaultTeam = TEAM_PLAYER }\n"
    "Mission_F = { TurnLimit = 4, MapTags = 'freshtag', MapList = {} }\n"
    "Mission_F.__index = Mission_F\n"
    "function Mission_F:new() return setmetatable({}, Mission_F) end\n"
    "function Mission_F:Initialize() self.Ready = true end\n"
    "function Mission_F:GetMapTag() return self.MapTags end\n"
    "function Mission_F:GetMap() return self.MapList[1] end\n"
    "function Mission_F:BaseStart()\n"
    "  self.Asset = Board:AddUniqueBuilding('str_test')\n"
    "  self.Post = Board:AddPawn('TestPost', 'post')\n"
    "  Board:AddPawn('TestVek', Point(6, 3)) end\n"
    "function Mission_F:BaseDeployment() self.Deployed = Board:GetPawns(TEAM_PLAYER):size() end\n"
    "Mission_G = setmetatable({ MapList = { 'fresh2' } }, Mission_F)\n"
    "Mission_G.__index = Mission_G\n"
    "function Mission_G:new() return setmetatable({}, Mission_G) end\n"
    "function Mission_G:BaseStart() end\n"
    "function CreateMission(id) local m = _G[id]:new(); m.ID = id; m:Initialize(); return m end\n";

/* MG: the ground of a new board changes with the chances of the game's
   functions: forest, sand, ice, acid pools and cracks on plain ground, never
   on a tile with its own picture, a mountain or a building; none without a
   tile set; the mission can refuse cracks and maps */
static int ground_count(int terrain, uint32_t flag)
{
    int n = 0;
    for (int i = 0; i < 64; i++)
        n += (terrain < 0 || g_b.st.tiles[i].terrain == terrain) && (!flag || (g_b.st.tiles[i].flags & flag));
    return n;
}

static void ground_start(GsScript *gs, const char *tiles, const char *chances)
{
    char err[300] = "", code[400];
    snprintf(code, sizeof code, "gc_test_ground = { %s }", chances);
    CHECK_EQ(luaL_dostring(gs_lua(gs), code), 0);
    GsFreshSetup su = { "Mission_F", NULL, "", 1, 6, 7u, { "TestMech", "TestMech", "TestMech" }, tiles, NULL, 0 };
    GsFreshInfo info;
    int r = gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err);
    if (r != 0)
        fprintf(stderr, "ground: %s\n", err);
    CHECK_EQ(r, 0);
}

TEST(map_ground_changes)
{
    GsScript *gs = open_scripts();
    char err[300] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), FRESH_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "TERRAIN_FOREST, TERRAIN_SAND, TERRAIN_ICE, TERRAIN_ACID = 6, 7, 5, 12\n"
                           "function getEnvironmentChance(set, t) assert(set == 'grass'); return gc_test_ground[t] or 0 end\n"
                           "function getCrackChance(set) return gc_test_ground.crack or 0 end\n"
                           "function Mission_F:IsCracksAllowed() return not self.BlockCracks end\n"),
             0);
    CHECK_EQ(gs_fresh_init(gs, err, sizeof err), 0);
    ground_start(gs, "grass", "[6] = 100");
    int all = ground_count(6, 0);
    CHECK(all > 40 && ground_count(4, 0) == 1);
    CHECK_EQ(gc_tile_c(&g_b.st, (GcPoint){ 5, 5 })->terrain, 0); /* its own picture */
    gs_battle_close(&g_b);
    ground_start(gs, "grass", "[7] = 100");
    CHECK_EQ(ground_count(7, 0), all);
    gs_battle_close(&g_b);
    ground_start(gs, "grass", "[5] = 100");
    CHECK(ground_count(5, 0) == 1 && ground_count(3, 0) == 0);
    gs_battle_close(&g_b);
    ground_start(gs, "grass", "[12] = 100, crack = 100"); /* a crack only where nothing else came */
    CHECK(ground_count(0, GC_TILE_ACID) > 40 && ground_count(-1, GC_TILE_CRACKED) == 0);
    gs_battle_close(&g_b);
    ground_start(gs, "grass", "crack = 100");
    CHECK(ground_count(0, GC_TILE_CRACKED) > 40);
    gs_battle_close(&g_b);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Mission_F.BlockCracks = true"), 0);
    ground_start(gs, "grass", "crack = 100");
    CHECK_EQ(ground_count(-1, GC_TILE_CRACKED), 0);
    gs_battle_close(&g_b);
    ground_start(gs, "grass", "[6] = 16"); /* some, not all */
    CHECK(ground_count(6, 0) > 0 && ground_count(6, 0) < 25);
    gs_battle_close(&g_b);
    ground_start(gs, NULL, "[6] = 100");
    CHECK_EQ(ground_count(6, 0), 0);
    gs_battle_close(&g_b);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "local l = gc_fresh_allowed({ 'a', 'b' }); assert(#l == 2)\n"
                                       "gc_live_mission.MapVetoes = { 'a' }\n"
                                       "l = gc_fresh_allowed({ 'a', 'b' }); assert(#l == 1 and l[1] == 'b')"),
             0);
    gs_close(gs);
}

/* M2: a campaign region's mission starts from the loaded campaign's own
   mission object GAME.Missions[K] (its fields kept), with the island's enemy
   list GAME.Enemies[island + 1] */
/* the simple player (gs_player.h): the mech moves next to a 1-health Vek
   and kills it with its weapon (the weapon hits the tile at x + 1) */
/* Board:AddEffect places its rows' pawns (sPawn): Mission_Final_Cave drops
   its BigBomb by an AddDropper row in StartMission (4 of 4 recorded caves) */
TEST(add_effect_places_its_pawns)
{
    GsScript *gs = open_scripts();
    start(gs);
    gs_set_state(gs, &g_b.st);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "local fx = SkillEffect(); local d = SpaceDamage(Point(3, 3)); d.sPawn = 'TestVek'\n"
                                       "fx:AddDropper(d, 'units/mission/bomb.png'); Board:AddEffect(fx)"),
             0);
    const GcPawn *v = gc_pawn_at(&g_b.st, (GcPoint){ 3, 3 });
    CHECK(v != NULL && strcmp(v->type, "TestVek") == 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* the campaign's move bonus (gc_move_bonus[id], the pilot's Move skill)
   adds to the type's MoveSpeed */
TEST(move_bonus_widens_reach)
{
    GsScript *gs = open_scripts();
    start(gs); /* TestMech: MoveSpeed 3 on a 5 x 5 board */
    static GcPointSet r0, r1;
    int s0 = 0, s1 = 0;
    CHECK_EQ(gs_battle_reach(&g_b, 3, &r0, &s0, NULL), GS_BATTLE_OK);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_move_bonus = { [3] = 1 }"), 0);
    CHECK_EQ(gs_battle_reach(&g_b, 3, &r1, &s1, NULL), GS_BATTLE_OK);
    CHECK_EQ(s0, 3);
    CHECK_EQ(s1, 4);
    CHECK(r1.count > r0.count);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* tester 2026-11-21: a mech's move can be undone after another mech moved
   (until an attack); the other mech's move stays */
TEST(undo_an_earlier_mech)
{
    GsScript *gs = open_scripts();
    start(gs); /* mech 3 at (1, 2) */
    GcPawn m2;
    memset(&m2, 0, sizeof m2);
    m2.id = 4;
    snprintf(m2.type, sizeof m2.type, "TestMech");
    m2.pos = (GcPoint){ 0, 0 };
    m2.health = m2.max_health = 3;
    m2.team = GC_TEAM_PLAYER;
    m2.flags = GC_PAWN_MECH | GC_PAWN_MASSIVE | GC_PAWN_ACTIVE;
    gc_pawn_add(&g_b.st, &m2);
    g_b.turn_start = g_b.st;
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 4 }), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_move(&g_b, 4, (GcPoint){ 0, 2 }), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_undo_mech(&g_b, 3), 3);
    const GcPawn *a = gc_pawn_find(&g_b.st, 3), *b = gc_pawn_find(&g_b.st, 4);
    CHECK(a && a->pos.x == 1 && a->pos.y == 2);
    CHECK(b && b->pos.x == 0 && b->pos.y == 2);
    CHECK(!gs_battle_has_moved(&g_b, 3) && gs_battle_has_moved(&g_b, 4));
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 2, 2 }), GS_BATTLE_OK); /* it can move again */
    /* another mech on its start tile: the last move goes back first (VM lab 2026-12-26) */
    CHECK_EQ(gs_battle_undo_mech(&g_b, 4), 4);
    CHECK_EQ(gs_battle_move(&g_b, 4, (GcPoint){ 1, 2 }), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_undo_mech(&g_b, 3), 4);
    a = gc_pawn_find(&g_b.st, 3), b = gc_pawn_find(&g_b.st, 4);
    CHECK(a && a->pos.x == 2 && a->pos.y == 2 && b && b->pos.x == 0 && b->pos.y == 0);
    CHECK(gs_battle_has_moved(&g_b, 3) && !gs_battle_has_moved(&g_b, 4));
    CHECK_EQ(gs_battle_undo_mech(&g_b, 3), 3);
    CHECK_EQ(gs_battle_move(&g_b, 4, (GcPoint){ 0, 2 }), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 2, 2 }), GS_BATTLE_OK);
    /* an attack clears the list: no undo of the moves before it */
    GcDamage rows[16];
    int n = 0;
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 3, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_undo_mech(&g_b, 4), -1);
    CHECK_EQ(gs_battle_undo(&g_b), -1);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* tester N6: the viewer reads the scripts' custom tiles (the Terraformer's
   attack clears them with Board:SetCustomTile(p, "")) */
TEST(custom_tile_read_back)
{
    GsScript *gs = open_scripts();
    start(gs);
    gs_set_state(gs, &g_b.st);
    char name[48];
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Board:SetCustomTile(Point(2, 3), 'ground_grass.png')"), 0);
    CHECK(gs_custom_tile(gs, 2, 3, name, sizeof name) == 1 && strcmp(name, "ground_grass.png") == 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Board:SetCustomTile(Point(2, 3), '')"), 0);
    CHECK_EQ(gs_custom_tile(gs, 2, 3, name, sizeof name), 0);
    CHECK_EQ(gs_custom_tile(gs, 1, 1, name, sizeof name), 0);
    /* tester 2026-11-27: the attack's rows carry the call as sScript (the
       game runs it when the row lands; ours never ran it, so the grass
       stayed and the mission's grass count did not fall) */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Board:SetCustomTile(Point(4, 5), 'ground_grass.png')"), 0);
    GsRowFx fx[2];
    memset(fx, 0, sizeof fx);
    snprintf(fx[0].script, sizeof fx[0].script, "Board:SetCustomTile(Point( 4, 5 ),\"\")");
    snprintf(fx[1].script, sizeof fx[1].script, "Board:Bounce(Point( 4, 5 ),-6)");
    CHECK_EQ(gs_row_custom_tiles(gs, fx, 2), 1);
    CHECK_EQ(gs_custom_tile(gs, 4, 5, name, sizeof name), 0);
    snprintf(fx[0].script, sizeof fx[0].script, "Board:SetCustomTile(Point( 1, 6 ),\"square_missilesilo2.png\")");
    CHECK_EQ(gs_row_custom_tiles(gs, fx, 1), 1);
    CHECK(gs_custom_tile(gs, 1, 6, name, sizeof name) == 1 && strcmp(name, "square_missilesilo2.png") == 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

TEST(player_kills_a_vek)
{
    GsScript *gs = open_scripts();
    start(gs); /* mech 3 at (1, 2), Test_Count: 1 damage at x + 1 */
    GcPawn v;
    memset(&v, 0, sizeof v);
    v.id = 9;
    snprintf(v.type, sizeof v.type, "TestVek");
    v.pos = (GcPoint){ 3, 3 };
    v.health = 1;
    v.max_health = 2;
    v.team = GC_TEAM_ENEMY;
    gc_pawn_add(&g_b.st, &v);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = { [3] = 'KO_Boost' }"), 0);
    GsPlayerLog pl;
    char err[200] = "";
    int r = gs_player_turn(&g_b, &pl, err, sizeof err);
    if (r < 0)
        fprintf(stderr, "player: %s\n", err);
    CHECK_EQ(r, 1);
    CHECK_EQ(pl.attacks, 1);
    CHECK(pl.evals > 1);
    CHECK_EQ(gc_pawn_find(&g_b.st, 3)->boosted, 1); /* PL2: Boost after a kill */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = nil"), 0);
    const GcPawn *m = gc_pawn_find(&g_b.st, 3), *k = gc_pawn_find(&g_b.st, 9);
    CHECK(m && m->pos.x == 2 && m->pos.y == 3);
    CHECK(!k || k->health <= 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* a two-click weapon: the second area, a refusal without a second tile or
   with one outside it, then both tiles hit (GetFinalEffect) */
TEST(two_click_weapon)
{
    GsScript *gs = open_scripts();
    start(gs); /* mech 3 at (1, 2) */
    snprintf(gc_pawn_find(&g_b.st, 3)->type, sizeof g_b.st.pawns[0].type, "TestTwoMech");
    GcPoint area[16];
    CHECK_EQ(gs_battle_second_area(&g_b, 3, "Test_Two", (GcPoint){ 2, 2 }, area, 16), 2);
    CHECK(area[0].x == 2 && area[0].y == 1 && area[1].x == 2 && area[1].y == 3);
    CHECK_EQ(gs_battle_second_area(&g_b, 3, "Test_Count", (GcPoint){ 2, 2 }, area, 16), 0); /* not TwoClick */
    GcDamage rows[16];
    int n = 0;
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Two", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_REFUSED);
    CHECK_EQ(gs_battle_attack2(&g_b, 3, "Test_Two", (GcPoint){ 2, 2 }, (GcPoint){ 4, 4 }, rows, NULL, 16, &n, NULL),
             GS_BATTLE_REFUSED);
    CHECK_EQ(gs_battle_attack2(&g_b, 3, "Test_Two", (GcPoint){ 2, 2 }, (GcPoint){ 2, 3 }, rows, NULL, 16, &n, NULL),
             GS_BATTLE_OK);
    CHECK_EQ(n, 2);
    CHECK(rows[0].x == 2 && rows[0].y == 2 && rows[1].x == 2 && rows[1].y == 3);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* the CEO's closing line: the live mission's GetCeoClosing(ceo) (missions.lua) */
TEST(ceo_closing_line)
{
    GsScript *gs = open_scripts();
    start(gs);
    char key[64];
    CHECK_EQ(gs_mission_ceo_closing(gs, &g_b.st, "CEO_Grass", key, sizeof key), -1); /* Mission_T has none */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function Mission_T:GetCeoClosing(ceo) return 'Mission_T_Success_' .. ceo .. '_1' end"), 0);
    CHECK_EQ(gs_mission_ceo_closing(gs, &g_b.st, "CEO_Grass", key, sizeof key), 0);
    CHECK(strcmp(key, "Mission_T_Success_CEO_Grass_1") == 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

TEST(campaign_mission_start)
{
    GsScript *gs = open_scripts();
    char err[300] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), FRESH_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "RegionData = { island = 1, sector = 1 }\n"
                                       "GAME = { Enemies = { { 'A' }, { 'TestVek', island = 2 } },\n"
                                       "  Missions = { [3] = CreateMission('Mission_F') } }\n"
                                       "GAME.Missions[3].BonusObjs = { 4 }\n"),
             0);
    CHECK_EQ(gs_fresh_init(gs, err, sizeof err), 0);
    GsFreshSetup su = { NULL, NULL, "", 2, 6, 7u, { "TestMech", "TestMech", "TestMech" }, NULL, "Mission3", 0 };
    GsFreshInfo info;
    int r = gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err);
    if (r != 0)
        fprintf(stderr, "campaign start: %s\n", err);
    CHECK_EQ(r, 0);
    CHECK_EQ(strcmp(info.mission, "Mission_F"), 0);
    CHECK_EQ(strcmp(g_b.mission, "Mission_F"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(gc_live_mission == GAME.Missions[3] and gc_live_mission.BonusObjs[1] == 4)\n"
                                       "assert(gc_fresh_enemies == 'TestVek' and gc_sector == 2)"),
             0);
    /* MT: the mission object keeps its map; another mission of the island does
       not get it, unless nothing else fits; a new island starts again */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(GAME.Missions[3].gc_map == 'fresh1')\n"
                                       "gc_live_mission = {}; GAME.Missions[4] = gc_live_mission\n"
                                       "local l = gc_fresh_allowed({ 'a', 'fresh1', 'b' })\n"
                                       "assert(#l == 2 and l[1] == 'a' and l[2] == 'b')\n"
                                       "assert(#gc_fresh_allowed({ 'fresh1' }) == 1)\n"
                                       "GAME.Missions = { gc_live_mission }\n"
                                       "assert(#gc_fresh_allowed({ 'a', 'fresh1', 'b' }) == 3)"),
             0);
    gs_battle_close(&g_b);
    su.mission_key = "Mission5"; /* no such mission: an error, not a new one */
    CHECK(gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err) != 0);
    CHECK(strstr(err, "Mission5") != NULL);
    gs_battle_close(&g_b);
    gs_close(gs);
}

TEST(fresh_mission_start)
{
    GsScript *gs = open_scripts();
    char err[300] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), FRESH_LUA), 0);
    CHECK_EQ(gs_fresh_init(gs, err, sizeof err), 0);
    GsFreshSetup su = { "Mission_F", NULL, "", 1, 6, 7u, { "TestMech", "TestMech", "TestMech" }, NULL, NULL, 0 };
    GsFreshInfo info;
    int r = gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err);
    if (r != 0)
        fprintf(stderr, "fresh: %s\n", err);
    CHECK_EQ(r, 0);
    if (r != 0) {
        gs_close(gs);
        return;
    }
    /* the only map with the mission's tag */
    CHECK_EQ(strcmp(info.map, "fresh1"), 0);
    CHECK_EQ(info.turn_limit, 4);
    CHECK(info.ncustom == 1 && info.custom[0].at.x == 5 && strcmp(info.custom[0].image, "test_tile.png") == 0);
    const GcState *st = &g_b.st;
    CHECK(st->width == 8 && st->turn == 1 && st->team == GC_TEAM_PLAYER && st->power == 6);
    CHECK(gc_tile_c(st, (GcPoint){ 0, 0 })->terrain == 4 && gc_tile_c(st, (GcPoint){ 0, 0 })->health == 2);
    CHECK(gc_tile_c(st, (GcPoint){ 4, 4 })->terrain == 3 && (gc_tile_c(st, (GcPoint){ 4, 4 })->flags & GC_TILE_ACID));
    /* 4 buildings; by x, then y, the last 2 have health 2; the asset has 1 */
    int built = 0, asset = 0;
    for (int x = 0; x < 8; x++)
        for (int y = 0; y < 8; y++) {
            const GcTile *t = gc_tile_c(st, (GcPoint){ (int8_t)x, (int8_t)y });
            if (!(t->flags & GC_TILE_BUILDING))
                continue;
            int special = (int)((st->structures >> (y * GC_BOARD_MAX + x)) & 1);
            CHECK_EQ(t->health, !special && built >= 2 ? 2 : 1);
            built++;
            asset += special;
        }
    CHECK_EQ(built, 4);
    CHECK_EQ(asset, 1);
    /* 3 mechs in the default zone (x 1 to 3, y 1 to 6) on free ground, the
       mission's own units, the mission object as the live mission */
    int mechs = 0, vek = 0, post = 0;
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *q = &st->pawns[i];
        if (q->flags & GC_PAWN_MECH) {
            mechs++;
            CHECK(q->pos.x >= 1 && q->pos.x <= 3 && q->pos.y >= 1 && q->pos.y <= 6);
            CHECK(!(gc_tile_c(st, q->pos)->flags & GC_TILE_BUILDING));
        } else if (strcmp(q->type, "TestVek") == 0)
            vek++;
        else if (strcmp(q->type, "TestPost") == 0)
            post += q->pos.x == 6 && q->pos.y == 6; /* the one tile of the map zone */
    }
    CHECK(mechs == 3 && vek == 1 && post == 1);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(gc_live_mission.Ready and gc_live_mission.Deployed == 4 and gc_live_mission.ID == 'Mission_F')"), 0);
    /* the same seed gives the same start; the battle can be saved */
    static GcState first;
    first = g_b.st;
    gs_battle_close(&g_b);
    /* also after a battle that blocked every tile for the Vek */
    gs_set_blocks_text(gs, "2222222222222222222222222222222222222222222222222222222222222222");
    CHECK_EQ(gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err), 0);
    CHECK(memcmp(&first, &g_b.st, sizeof first) == 0);
    char bl[65];
    CHECK_EQ(gs_blocks_text(gs, bl), 0); /* the blocks of the battle before are gone */
    CHECK(gs_battle_save(&g_b, g_text, sizeof g_text, NULL) > 0);
    gs_battle_close(&g_b);
    /* a mission with its own map list, a map with its own deployment zone */
    su.mission = "Mission_G";
    CHECK_EQ(gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err), 0);
    CHECK_EQ(strcmp(info.map, "fresh2"), 0);
    for (int i = 0; i < g_b.st.pawn_count; i++)
        CHECK(g_b.st.pawns[i].pos.y == 7 && g_b.st.pawns[i].pos.x <= 2);
    gs_battle_close(&g_b);
    /* SpawnPawn(type, "zone"): on the zone's free tile at once, no mark; none
       when the zone is full (Mission_Holes) */
    su.mission = "Mission_F";
    CHECK_EQ(gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err), 0);
    gc_pawn_remove(&g_b.st, gc_pawn_at(&g_b.st, (GcPoint){ 6, 6 })->id);
    gs_set_state(gs, &g_b.st);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Board:SpawnPawn('TestVek', 'post')"), 0);
    const GcPawn *nest = gc_pawn_at(&g_b.st, (GcPoint){ 6, 6 });
    CHECK(nest && strcmp(nest->type, "TestVek") == 0);
    int nest_marks = 0, nest_units = g_b.st.pawn_count;
    for (int i = 0; i < 64; i++)
        nest_marks += (g_b.st.tiles[i].flags & GC_TILE_SPAWNING) != 0;
    CHECK_EQ(nest_marks, 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Board:SpawnPawn('TestVek', 'post')"), 0);
    CHECK_EQ(g_b.st.pawn_count, nest_units);
    /* SpawnPawn(type): the zone first; full or blocked: any row of the column
       nearest to the Vek's edge with a free tile; none on the board: -1 */
    {
        GcState full = g_b.st, was = g_b.st;
        for (int i = 0; i < 64; i++)
            full.tiles[i].terrain = 3; /* water */
        full.tiles[0 * 8 + 6].terrain = full.tiles[7 * 8 + 6].terrain = full.tiles[3 * 8 + 4].terrain = full.tiles[1 * 8 + 7].terrain = 0;
        full.pawn_count = 0;
        g_b.st = full;
        gs_set_state(gs, &g_b.st);
        CHECK_EQ(luaL_dostring(gs_lua(gs),
                               "Board:BlockSpawn(Point(7, 1), 1) "
                               "gc_t = {} for i = 1, 4 do gc_t[i] = Board:SpawnPawn('TestVek') end "
                               "assert(gc_t[3] ~= -1 and gc_t[4] == -1)"), 0);
        CHECK_EQ(g_b.st.spawn_count - was.spawn_count, 3);
        int k = was.spawn_count;
        GcPoint a = g_b.st.spawns[k].pos, b = g_b.st.spawns[k + 1].pos, c = g_b.st.spawns[k + 2].pos;
        CHECK(a.x == 6 && b.x == 6 && a.y + b.y == 7);
        CHECK(c.x == 4 && c.y == 3);
        g_b.st = was;
        gs_set_state(gs, &g_b.st);
    }
    /* a final battle with no live mech is lost; the last turn's end comes first */
    {
        static GsBattle fin;
        fin = g_b;
        snprintf(fin.mission, sizeof fin.mission, "Mission_Final_Cave#7");
        fin.over = GS_BATTLE_RUNNING;
        CHECK_EQ(gs_battle_wiped(&fin), 0);
        for (int i = 0; i < fin.st.pawn_count; i++)
            if (fin.st.pawns[i].flags & GC_PAWN_MECH)
                fin.st.pawns[i].health = 0;
        CHECK_EQ(gs_battle_wiped(&fin), 1);
        fin.over = GS_BATTLE_MISSION_OVER;
        CHECK_EQ(gs_battle_wiped(&fin), 0);
        fin.over = GS_BATTLE_RUNNING;
        snprintf(fin.mission, sizeof fin.mission, "Mission_Survive");
        CHECK_EQ(gs_battle_wiped(&fin), 0);
    }
    /* the final battles' own Vek list (island 5), once the game's class is known */
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "assert(gc_get_spawn_list({}, 5) == (gc_enemy_list or gc_get_spawn_list({}, 5)))\n"
                           "gc_GameObject = { __index = { GetSpawnList = function(_, i) return { 'Final' .. i } end } }\n"
                           "assert(gc_get_spawn_list({}, 5)[1] == 'Final5' and gc_get_spawn_list({}, 1)[1] ~= 'Final1')\n"
                           "gc_GameObject = nil"),
             0);
    /* M16: path profile 4 goes through units and water */
    static GcState walls;
    walls = g_b.st;
    for (int y = 0; y < 8; y++) {
        GcTile *t = gc_tile(&walls, (GcPoint){ 3, (int8_t)y });
        t->flags = 0;
        t->terrain = y == 7 ? 3 : 4; /* a mountain wall with water at (3, 7) */
        t->health = y == 7 ? 0 : 2;
    }
    GcPawn *plug = &walls.pawns[0];
    plug->pos = (GcPoint){ 2, 7 };
    gs_set_state(gs, &walls);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(Board:GetPath(Point(1, 7), Point(4, 7), 4):size() == 4)"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(Board:GetPath(Point(1, 7), Point(4, 7), 0):size() == 0)"), 0);
    gs_battle_close(&g_b);
    /* the island's tile set: fresh1 has no "sand" tag and no "any_sector" */
    su.mission = "Mission_F";
    su.tileset = "sand";
    CHECK_EQ(gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err), -1);
    su.tileset = "grass";
    CHECK_EQ(gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err), 0);
    gs_battle_close(&g_b);
    su.tileset = NULL;
    /* the deployment in parts: the board with no mechs, the player's tiles, the finish */
    {
        static GcState pre;
        GcPoint zone[GC_BOARD_MAX * GC_BOARD_MAX];
        int nzone = 0;
        su.mech_flags[0] = GC_PAWN_SIDESTEP | GC_PAWN_SHIELD; /* a pilot's skill flags (Shifty, Self_Shield) */
        CHECK_EQ(gs_fresh_prepare(gs, &su, &info, &pre, zone, &nzone, err, sizeof err), 0);
        CHECK_EQ(nzone, 18); /* x 1 to 3, y 1 to 6 */
        for (int i = 0; i < pre.pawn_count; i++)
            CHECK(!(pre.pawns[i].flags & GC_PAWN_MECH));
        CHECK_EQ(gs_fresh_place(gs, &pre, &su, 0, (GcPoint){ 1, 1 }, err, sizeof err), -1); /* a building */
        CHECK_EQ(gs_fresh_place(gs, &pre, &su, 0, (GcPoint){ 3, 3 }, err, sizeof err), 0);
        CHECK_EQ(gs_fresh_place(gs, &pre, &su, 1, (GcPoint){ 3, 3 }, err, sizeof err), -1); /* taken */
        CHECK_EQ(gs_fresh_place(gs, &pre, &su, 1, (GcPoint){ 1, 5 }, err, sizeof err), 0);
        /* the third mech is not placed: the finish places it */
        CHECK_EQ(gs_fresh_finish(gs, &g_b, &su, &info, &pre, zone, nzone, NULL, err, sizeof err), 0);
        CHECK(gc_pawn_find(&g_b.st, 0)->pos.x == 3 && gc_pawn_find(&g_b.st, 0)->pos.y == 3);
        CHECK(gc_pawn_find(&g_b.st, 1)->pos.x == 1 && gc_pawn_find(&g_b.st, 1)->pos.y == 5);
        CHECK(gc_pawn_find(&g_b.st, 2) != NULL && g_b.st.turn == 1);
        CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(gc_live_mission.Deployed == 4)"), 0);
        /* the pilot's flags on its mech only */
        CHECK((gc_pawn_find(&g_b.st, 0)->flags & (GC_PAWN_SIDESTEP | GC_PAWN_SHIELD)) == (GC_PAWN_SIDESTEP | GC_PAWN_SHIELD));
        CHECK(!(gc_pawn_find(&g_b.st, 1)->flags & (GC_PAWN_SIDESTEP | GC_PAWN_SHIELD)));
        /* Power_Repair: the mech repairs with Skill_Repair_Power; others with Skill_Repair */
        {
            char wn[GS_WEAPONS_MAX][GS_NAME_LEN];
            CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = { [1] = 'Power_Repair' }"), 0);
            int n1 = gs_battle_weapons(&g_b, 1, wn), r1 = 0, r0 = 0;
            for (int i = 0; i < n1; i++)
                r1 |= strcmp(wn[i], "Skill_Repair_Power") == 0;
            int n0 = gs_battle_weapons(&g_b, 0, wn);
            for (int i = 0; i < n0; i++)
                r0 |= strcmp(wn[i], "Skill_Repair") == 0;
            CHECK(r1 && r0);
        }
        CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = nil"), 0);
        /* Limited = 1: one use per battle, then greyed ('~'); Passive_Ammo +1 */
        {
            char wn[GS_WEAPONS_MAX][GS_NAME_LEN];
            CHECK_EQ(luaL_dostring(gs_lua(gs), "Lim_W = { Limited = 1 }; gc_weapon_uses = {}; gc_ammo_bonus = 0"), 0);
            gs_battle_equip(&g_b, 1, "Lim_W", "-");
            int nw = gs_battle_weapons(&g_b, 1, wn), on = 0, off = 0;
            for (int i = 0; i < nw; i++)
                on |= strcmp(wn[i], "Lim_W") == 0;
            CHECK(on);
            CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_use_weapon(1, 'Lim_W')"), 0);
            nw = gs_battle_weapons(&g_b, 1, wn);
            for (int i = 0; i < nw; i++)
                off |= strcmp(wn[i], "~Lim_W") == 0;
            CHECK(off);
            CHECK_EQ(gs_battle_uses(&g_b, 1, "Lim_W"), 0);
            CHECK_EQ(gs_battle_uses(&g_b, 1, "Skill_Repair"), -1);
            CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_ammo_bonus = 1; assert(gc_uses_left(1, 'Lim_W') == 1)\n"
                                               "assert(gc_uses_left(1, 'Skill_Repair') == nil)"),
                     0);
            CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_weapon_uses = nil; gc_ammo_bonus = nil"), 0);
        }
        su.mech_flags[0] = 0;
        gs_battle_close(&g_b);
    }
    /* no map with the tag: an error, not a guess */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Mission_F.MapTags = 'nomap'"), 0);
    su.mission = "Mission_F";
    CHECK_EQ(gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err), -1);
    CHECK(strstr(err, "nomap") != NULL);
    gs_close(gs);
}

TEST(end_turn_burns_once)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    gc_pawn_find(&g_b.st, 3)->flags |= GC_PAWN_FIRE;
    int nd = gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, err, sizeof err);
    CHECK_EQ(nd, 0);
    /* fire damage is 1 per turn (T9): play mode ended the player turn twice
       before 2026-11-13 and took 2 */
    CHECK_EQ(gc_pawn_find(&g_b.st, 3)->health, 2);
    CHECK(g_b.st.turn == 2 && g_b.st.team == GC_TEAM_PLAYER);
    CHECK_EQ(g_b.over, GS_BATTLE_RUNNING);
    CHECK(g_b.ai_seed >= 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* CP1: the people of a battle: their sum is the difficulty's base; a building
   with half of its health keeps half (rounded up), a lost one nothing; the
   save keeps the shares, also those of the buildings that are gone */
TEST(civilians)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    memset(g_b.people, 0, sizeof g_b.people);
    memset(g_b.people_hp, 0, sizeof g_b.people_hp);
    int w = g_b.st.width, n = 0, at[5] = { 0, 3, 2 * w + 1, 3 * w + 2, 4 * w + 4 }, d = gs_difficulty(gs);
    for (int i = 0; i < w * g_b.st.height; i++) {
        g_b.st.tiles[i].flags &= (uint16_t)~GC_TILE_BUILDING;
        g_b.st.tiles[i].terrain = 0, g_b.st.tiles[i].health = 0;
    }
    for (int k = 0; k < 5; k++) { /* health 1, 2, 1, 2, 1: 7 points */
        GcTile *t = &g_b.st.tiles[at[k]];
        t->terrain = 1, t->flags |= GC_TILE_BUILDING, t->health = (int8_t)(1 + k % 2);
        n += t->health;
    }
    GcRng before = g_b.st.rng;
    gs_battle_people_share(&g_b);
    CHECK_EQ(memcmp(&before, &g_b.st.rng, sizeof before), 0);
    static const int base[4] = { 500, 1000, 1500, 2000 };
    CHECK_EQ(gs_battle_people(&g_b), base[d]);
    for (int k = 0; k < 5; k++) { /* 24 at most on each point, and the rest of the division */
        int hp = 1 + k % 2, off = g_b.people[at[k]] - hp * (base[d] / n);
        CHECK(off >= -24 * hp && off <= 24 * hp + n);
    }
    int two = g_b.people[at[1]], one = g_b.people[at[2]];
    g_b.st.tiles[at[1]].health = 1;
    CHECK_EQ(gs_battle_people(&g_b), base[d] - two / 2);
    g_b.st.tiles[at[2]].health = 0;
    g_b.st.tiles[at[2]].flags &= (uint16_t)~GC_TILE_BUILDING;
    CHECK_EQ(gs_battle_people(&g_b), base[d] - two / 2 - one);
    gs_battle_people_share(&g_b); /* shared already */
    CHECK_EQ(gs_battle_people(&g_b), base[d] - two / 2 - one);
    long len = gs_battle_save(&g_b, g_text, sizeof g_text, NULL);
    GsScript *gs2 = open_scripts();
    memset(&g_b2, 0, sizeof g_b2);
    g_b2.turn_snap = g_b2.undo_snap = GS_SNAP_NONE;
    CHECK_EQ(gs_battle_load(&g_b2, gs2, g_text, (size_t)len, err, sizeof err), 0);
    CHECK_EQ(memcmp(g_b.people, g_b2.people, sizeof g_b.people), 0);
    CHECK_EQ(gs_battle_people(&g_b2), gs_battle_people(&g_b));
    gs_battle_close(&g_b);
    gs_battle_close(&g_b2);
    gs_close(gs);
    gs_close(gs2);
}

/* PX1: a mech's kill pays the mech, another death is split, a Minor type pays
   nothing; Reset Turn takes the turn's XP back; the save keeps it */
TEST(pilots_xp)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestEgg = { Minor = true, Health = 1 }"), 0);
    static const struct { int id, x, y, hp, max; const char *type; } v[] = {
        { 10, 0, 0, 1, 2, "TestVek" }, { 11, 4, 0, 1, 5, "TestVek" }, { 12, 0, 4, 1, 1, "TestEgg" }, { 13, 4, 4, 3, 3, "TestVek" }
    };
    for (int i = 0; i < 4; i++) {
        GcPawn p;
        memset(&p, 0, sizeof p);
        p.id = v[i].id;
        snprintf(p.type, sizeof p.type, "%s", v[i].type);
        p.pos = (GcPoint){ (int8_t)v[i].x, (int8_t)v[i].y };
        p.health = (int16_t)v[i].hp;
        p.max_health = (int16_t)v[i].max;
        p.team = GC_TEAM_ENEMY;
        gc_pawn_add(&g_b.st, &p);
    }
    CHECK_EQ(gs_battle_kill_xp(&g_b, &g_b.st, gc_pawn_find(&g_b.st, 10)), 2);
    CHECK_EQ(gs_battle_kill_xp(&g_b, &g_b.st, gc_pawn_find(&g_b.st, 12)), 0);
    /* fire kills 10, 11 and the egg in the enemy phase: 2 and 5 are split */
    for (int id = 10; id < 13; id++)
        gc_pawn_find(&g_b.st, id)->flags |= GC_PAWN_FIRE;
    g_b.xp[0] = 4;
    CHECK(gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, err, sizeof err) >= 0);
    CHECK_EQ(g_b.xp[0] + g_b.xp[1] + g_b.xp[2], 4 + 2 + 5);
    CHECK(g_b.xp[0] >= 4 + 1 && g_b.xp[1] >= 1 && g_b.xp[2] >= 1);
    CHECK_EQ(memcmp(g_b.xp, g_b.xp_start, sizeof g_b.xp), 0);
    /* Reset Turn: this turn's XP goes */
    g_b.xp[1] = 30;
    g_b.acted = 1;
    CHECK_EQ(gs_battle_reset(&g_b), GS_BATTLE_OK);
    CHECK_EQ(g_b.xp[1], g_b.xp_start[1]);
    long len = gs_battle_save(&g_b, g_text, sizeof g_text, NULL);
    GsScript *gs2 = open_scripts();
    memset(&g_b2, 0, sizeof g_b2);
    g_b2.turn_snap = g_b2.undo_snap = GS_SNAP_NONE;
    CHECK_EQ(gs_battle_load(&g_b2, gs2, g_text, (size_t)len, err, sizeof err), 0);
    CHECK_EQ(memcmp(g_b.xp, g_b2.xp, sizeof g_b.xp), 0);
    CHECK_EQ(memcmp(g_b.xp, g_b2.xp_start, sizeof g_b.xp), 0);
    gs_battle_close(&g_b);
    gs_battle_close(&g_b2);
    gs_close(gs);
    gs_close(gs2);
}

TEST(save_and_load)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    gs_battle_equip(&g_b, 3, "Test_Count", "-");
    GcDamage rows[16];
    int n = 0, lossy = -1;
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Test_Count.Limited = 2"), 0);
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
    gs_script_rng(gs)->s[0] = 0x1234;
    g_b.st.grid_defense = 19, g_b.st.overflow = 4;
    gs_set_blocks_text(gs, "000000000000000000000000000000200000"); /* (6, 3), as Cataclysm blocks a column */
    long len = gs_battle_save(&g_b, g_text, sizeof g_text, &lossy);
    CHECK(len > 0 && (size_t)len < sizeof g_text);
    CHECK_EQ(lossy, 0);
    CHECK_EQ(strlen(g_text), (size_t)len);
    CHECK(strncmp(g_text, "gridcore-session 1\n", 19) == 0);
    CHECK(strstr(g_text, "setmetatable({") != NULL && strstr(g_text, "Point(2,3)") != NULL);
    /* too small a buffer: the needed length, nothing written past it */
    CHECK_EQ(gs_battle_save(&g_b, g_text2, 10, NULL), len);

    /* a second script state (a new program start) loads the text */
    GsScript *gs2 = open_scripts();
    memset(&g_b2, 0, sizeof g_b2);
    g_b2.turn_snap = g_b2.undo_snap = GS_SNAP_NONE;
    CHECK_EQ(gs_battle_load(&g_b2, gs2, g_text, (size_t)len, err, sizeof err), 0);
    if (err[0])
        fprintf(stderr, "load: %s\n", err);
    CHECK(gc_state_equal(&g_b.st, &g_b2.st));
    CHECK(g_b2.st.grid_defense == 19 && g_b2.st.overflow == 4);
    CHECK_EQ(g_b2.ai_seed, 7);
    CHECK_EQ(g_b2.turn_limit, 3);
    CHECK_EQ(gs_script_rng(gs2)->s[0], 0x1234);
    CHECK_EQ(gs_battle_has_moved(&g_b2, 3), 1);
    char bl[65];
    CHECK_EQ(gs_blocks_text(gs2, bl), 1);
    CHECK_EQ(bl[3 * 8 + 6], '2');
    CHECK_EQ(lua_num(gs2, "gc_live_mission.Shots"), 1);
    /* the spent uses of a weapon stay spent */
    lua_getglobal(gs_lua(gs2), "gc_weapon_uses");
    CHECK(lua_istable(gs_lua(gs2), -1));
    lua_pop(gs_lua(gs2), 1);
    CHECK_EQ(lua_num(gs2, "gc_live_mission.TurnLimit"), 3); /* the class is back */
    CHECK_EQ(lua_num(gs2, "gc_live_mission.TestLoc.y"), 3);
    CHECK_EQ(lua_num(gs2, "getmetatable(gc_live_mission.Spawner) == Test_Spawner"), 1);
    CHECK_EQ(lua_num(gs2, "GAME.GetSpawnList == gc_get_spawn_list"), 1);
    char names[GS_WEAPONS_MAX][GS_NAME_LEN];
    CHECK_EQ(gs_battle_weapons(&g_b2, 3, names), 2); /* the equipped weapon and the repair */
    /* the loaded session writes the same text */
    CHECK_EQ(gs_battle_save(&g_b2, g_text2, sizeof g_text2, &lossy), len);
    CHECK_STR(g_text, g_text2);

    /* both sessions continue the same way: the snapshot equivalence */
    int a = gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, err, sizeof err);
    int b = gs_battle_enemy_phase(&g_b2, NULL, NULL, NULL, err, sizeof err);
    CHECK_EQ(a, b);
    long l1 = gs_battle_save(&g_b, g_text, sizeof g_text, NULL), l2 = gs_battle_save(&g_b2, g_text2, sizeof g_text2, NULL);
    CHECK_EQ(l1, l2);
    CHECK_STR(g_text, g_text2);
    CHECK_EQ(lua_num(gs2, "gc_live_mission.Turns or 0"), lua_num(gs, "gc_live_mission.Turns or 0"));

    /* what the text cannot hold is counted */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_live_mission.Fn = function() end"), 0);
    char first[80] = "";
    CHECK(gs_lua_save(gs, NULL, 0, &lossy, first, sizeof first) > 0);
    CHECK_EQ(lossy, 1);
    CHECK_STR(first, "gc_live_mission.Fn");
    CHECK_EQ(gs_battle_load(&g_b2, gs2, "nonsense", 8, err, sizeof err), -1);
    gs_battle_close(&g_b);
    gs_battle_close(&g_b2);
    gs_close(gs);
    gs_close(gs2);
}

/* string.gsub's C path for literal patterns gives Lua's own results */
TEST(literal_gsub_equals_lua)
{
    GsScript *gs = open_scripts();
    static const char CHECK_LUA[] =
        "local real = gc_test_real_gsub\n"
        "local subjects = { '', 'a', 'aaa', 'abcabc', 'x\"y\"z', 'a,b,,c', 'no match here', 'ab', 'aab', 'abab', '\\226\\128\\156q\\226\\128\\157' }\n"
        "local pats = { 'a', 'ab', 'abc', '\"', ',', ',,', 'zz', '\\226\\128\\156', 'aa' }\n"
        "local reps = { '', 'X', 'ab', \"'\", '...' }\n"
        "local n = 0\n"
        "for _, s in ipairs(subjects) do for _, p in ipairs(pats) do for _, r in ipairs(reps) do\n"
        "  local a1, a2 = string.gsub(s, p, r)\n"
        "  local b1, b2 = real(s, p, r)\n"
        "  if a1 ~= b1 or a2 ~= b2 then error(string.format('gsub(%q, %q, %q): %q %s, Lua %q %s', s, p, r, a1, a2, b1, b2)) end\n"
        "  n = n + 1 end end end\n"
        /* calls the C path does not take: patterns, a count, a function, a '%' in the replacement */
        "assert(string.gsub('hello world', 'o', '0', 1) == 'hell0 world')\n"
        "assert(string.gsub('a.b', '%.', '-') == 'a-b')\n"
        "assert(string.gsub('abc', '%w', '%0%0') == 'aabbcc')\n"
        "assert(string.gsub('abc', 'b', function(c) return c:upper() end) == 'aBc')\n"
        "assert(('a-b'):gsub('-', '+') == 'a+b')\n" /* '-' is a pattern character: Lua's path */
        "assert(('x,y'):gsub(',', ';') == 'x;y')\n"
        /* string.find's fast "no match" for a lazy capture before a literal: Lua's results */
        "local rf = gc_test_real_find\n"
        "local pats2 = { '(.-)\",%s*\\n*', '(.-),', '(.-)x', '(.-)b+', '(.-)a*', '(.-)%s', 'b' }\n"
        "for _, s in ipairs({ '', 'a', 'a,b', 'say \"hi\", you', 'a\",\\n b\", c', 'xxbb', 'no' }) do\n"
        "  for _, p in ipairs(pats2) do for init = 1, #s + 2 do\n"
        "    local a = { string.find(s, p, init) }\n"
        "    local b = { rf(s, p, init) }\n"
        "    assert(#a == #b, s .. ' ' .. p)\n"
        "    for i = 1, math.max(#a, 1) do assert(a[i] == b[i], s .. ' ' .. p .. ' ' .. init) end\n"
        "  end end end\n"
        "assert(('abc'):find('b', 1, true) == 2)\n"
        "return n\n";
    lua_State *L = gs_lua(gs);
    /* Lua's own gsub: the upvalue of the installed function */
    lua_getglobal(L, "string");
    lua_getfield(L, -1, "gsub");
    CHECK(lua_getupvalue(L, -1, 1) != NULL);
    lua_setglobal(L, "gc_test_real_gsub");
    lua_getfield(L, -2, "find");
    CHECK(lua_getupvalue(L, -1, 1) != NULL);
    lua_setglobal(L, "gc_test_real_find");
    lua_pop(L, 3);
    int bad = luaL_dostring(L, CHECK_LUA);
    if (bad)
        fprintf(stderr, "%s\n", lua_tostring(L, -1));
    CHECK_EQ(bad, 0);
    if (!bad)
        CHECK_EQ(lua_tointeger(L, -1), 11 * 9 * 5);
    gs_close(gs);
}

/* the compiled-chunk cache: the same scripts load from it, and a changed or
   damaged cache file is not used */
TEST(script_cache)
{
    char dir[] = "/tmp/gridcore_cache_XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    int hits = 0, writes = 0, hits2 = 0, writes2 = 0;
    for (int pass = 0; pass < 3; pass++) {
        GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
        gs_install_engine(gs, &gs_engine_measured);
        gs_set_cache_dir(gs, dir);
        int failed = gs_load_game(gs, NULL, NULL);
        static int failed0;
        if (pass == 0)
            failed0 = failed;
        CHECK_EQ(failed, failed0); /* the same files fail (the synthetic game has a broken one) */
        gs_cache_counts(gs, pass == 0 ? &hits : &hits2, pass == 0 ? &writes : &writes2);
        if (pass == 0) {
            CHECK(writes > 0);
            CHECK_EQ(hits, 0);
        } else if (pass == 1) {
            CHECK_EQ(hits2, writes);
            CHECK_EQ(writes2, 0);
            /* damage one cache file: cut it short */
            char cmd[200];
            snprintf(cmd, sizeof cmd, "f=$(ls %s/*.gsc | head -1); head -c 40 \"$f\" > \"$f.x\" && mv \"$f.x\" \"$f\"", dir);
            CHECK_EQ(system(cmd), 0);
        } else {
            CHECK_EQ(hits2, writes - 1); /* the damaged one was compiled again */
            CHECK_EQ(writes2, 1);
        }
        gs_close(gs);
    }
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    CHECK_EQ(system(cmd), 0);
}

/* tester J1 (2026-11-19): a unit on a smoke tile cannot attack or repair, and
   a Vek on smoke loses its queued attack (run 33; replay corpus) */
static int queued_hit_after(GsScript *gs, int smoke, const char *hook)
{
    char err[200] = "";
    start(gs);
    GcPawn v;
    memset(&v, 0, sizeof v);
    v.id = 7;
    snprintf(v.type, sizeof v.type, "TestVek");
    v.pos = (GcPoint){ 0, 2 };
    v.health = 2;
    v.max_health = 2;
    v.team = GC_TEAM_ENEMY;
    v.flags = GC_PAWN_QUEUED | GC_PAWN_HISTORY;
    v.queue_dir = (GcPoint){ 1, 0 }; /* the mech at (1, 2) */
    CHECK(gc_pawn_add(&g_b.st, &v) != NULL);
    if (smoke)
        gc_tile(&g_b.st, v.pos)->flags |= GC_TILE_SMOKE;
    if (hook) {
        CHECK_EQ(luaL_dostring(gs_lua(gs), hook), 0);
        CHECK(gs_mission_hook(gs, &g_b.st, "TestSmoke", err, sizeof err) >= 0);
        const GcPawn *q = gc_pawn_find(&g_b.st, 7);
        CHECK(q && !(q->flags & GC_PAWN_FROZEN) && !(gc_tile_c(&g_b.st, q->pos)->flags & GC_TILE_SMOKE)); /* free again */
    }
    CHECK(gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, err, sizeof err) >= 0);
    int h = gc_pawn_find(&g_b.st, 3)->health;
    gs_battle_close(&g_b);
    return h;
}

static int queued_hit(GsScript *gs, int smoke) { return queued_hit_after(gs, smoke, NULL); }

/* T17: an attack lost to smoke or ice does not come back when the unit is free again */
#define HOOK(body) "function gc_live_mission:TestSmoke() local function hit(f, d) local s, fx = SpaceDamage(Point(0, 2), d or 0), SkillEffect()\n" \
                   "  for k, v in pairs(f) do s[k] = v end fx:AddDamage(s) Board:AddEffect(fx) end " body " end"
TEST(a_lost_attack_stays_lost)
{
    GsScript *gs = open_scripts();
    CHECK_EQ(queued_hit_after(gs, 0, HOOK("hit({})")), 2); /* control: a hit of nothing */
    CHECK_EQ(queued_hit_after(gs, 0, HOOK("hit({ iSmoke = 1 }) Board:SetSmoke(Point(0, 2), false, false)")), 3);
    CHECK_EQ(queued_hit_after(gs, 0, HOOK("hit({ iFrozen = 1 }) hit({}, 1)")), 3);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestVek.IgnoreSmoke = true"), 0);
    CHECK_EQ(queued_hit_after(gs, 0, HOOK("hit({ iSmoke = 1 }) Board:SetSmoke(Point(0, 2), false, false)")), 2);
    gs_close(gs);
}

/* T13: in the enemy phase a live Psion Tyrant takes 1 from the mechs; a
   burning one that dies of the fire first does not */
static int g_hurt[8]; /* the steps with no attack, by cause */
static void hurt_steps(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    (void)ctx, (void)st, (void)rows, (void)fx, (void)n;
    if (kind == GS_STEP_HURT_AFTER && id > 0 && id < 8)
        g_hurt[id]++;
}

TEST(tyrant_in_the_enemy_phase)
{
    GsScript *gs = open_scripts();
    CHECK_EQ(luaL_dostring(gs_lua(gs), "LEADER_TENTACLE = 3; TestTyrant = setmetatable({ Leader = LEADER_TENTACLE }, { __index = TestVek })"), 0);
    for (int k = 0; k < 3; k++) {
        char err[200] = "";
        start(gs);
        GcPawn v;
        memset(&v, 0, sizeof v);
        v.id = 7;
        snprintf(v.type, sizeof v.type, k == 0 ? "TestVek" : "TestTyrant");
        v.pos = (GcPoint){ 0, 2 };
        v.health = k == 2 ? 1 : 2;
        v.max_health = 2;
        v.team = GC_TEAM_ENEMY;
        v.flags = k == 2 ? GC_PAWN_FIRE : 0;
        CHECK(gc_pawn_add(&g_b.st, &v) != NULL);
        CHECK_EQ(gs_tyrant_alive(gs, &g_b.st), k > 0);
        int h = gc_pawn_find(&g_b.st, 3)->health;
        memset(g_hurt, 0, sizeof g_hurt);
        CHECK(gs_battle_enemy_phase(&g_b, NULL, hurt_steps, NULL, err, sizeof err) >= 0);
        CHECK_EQ(gc_pawn_find(&g_b.st, 3)->health, h - (k == 1));
        CHECK_EQ(g_hurt[GS_HURT_PSION], k == 1); /* only a real change is a step for the screen */
        CHECK_EQ(g_hurt[GS_HURT_FIRE], k == 2);
        CHECK_EQ(g_hurt[GS_HURT_REGEN] + g_hurt[GS_HURT_STORM], 0);
        gs_battle_close(&g_b);
    }
    gs_close(gs);
}

/* the repair is the one skill of a frozen mech: it ends the ice and the turn
   (VM lab 2026-12-26: a frozen Meteor Mech) */
TEST(a_repair_breaks_the_ice)
{
    GsScript *gs = open_scripts();
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Old_Repair = Skill_Repair; Skill_Repair = {}\n"
                                       "function Skill_Repair:GetTargetArea(p) local r = PointList() r:push_back(p) return r end\n"
                                       "function Skill_Repair:GetSkillEffect(p1, p2) local fx = SkillEffect() local d = SpaceDamage(p1, -1)\n"
                                       "  d.iFrozen = 2 fx:AddDamage(d) return fx end\n"), 0);
    start(gs);
    GcDamage rows[16];
    int n = 0;
    GcPawn *m = gc_pawn_find(&g_b.st, 3);
    m->flags |= GC_PAWN_FROZEN;
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_REFUSED);
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Skill_Repair", m->pos, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
    m = gc_pawn_find(&g_b.st, 3);
    CHECK_EQ(m->flags & (GC_PAWN_FROZEN | GC_PAWN_ACTIVE), 0);
    gs_battle_close(&g_b);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Skill_Repair = Old_Repair; Old_Repair = nil"), 0);
    gs_close(gs);
}

TEST(smoke_blocks_attacks)
{
    GsScript *gs = open_scripts();
    start(gs);
    GcDamage rows[16];
    int n = 0;
    gc_tile(&g_b.st, (GcPoint){ 1, 2 })->flags |= GC_TILE_SMOKE;
    CHECK_EQ(gs_battle_can_attack(&g_b, 3), GS_BATTLE_REFUSED);
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_REFUSED);
    gc_tile(&g_b.st, (GcPoint){ 1, 2 })->flags &= (uint16_t)~GC_TILE_SMOKE;
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
    gs_battle_close(&g_b);
    CHECK_EQ(queued_hit(gs, 0), 2); /* control: the queued hit lands */
    CHECK_EQ(queued_hit(gs, 1), 3); /* from smoke: no attack */
    gs_close(gs);
}

/* tester 2026-12-26: End Turn stays dark while a unit has an action, also the
   repair of a frozen mech; lit when nothing is possible */
TEST(a_unit_can_still_act)
{
    GsScript *gs = open_scripts();
    start(gs);
    GcPawn *m = gc_pawn_find(&g_b.st, 3);
    GcTile *t = gc_tile(&g_b.st, (GcPoint){ 1, 2 });
    const unsigned was = m->flags;
    CHECK_EQ(gs_battle_can_act(&g_b, 3), 1);
    CHECK_EQ(gs_battle_can_act(&g_b, 99), 0);
    m->flags |= GC_PAWN_FROZEN;
    CHECK_EQ(gs_battle_can_act(&g_b, 3), 1); /* the repair */
    t->flags |= GC_TILE_SMOKE;
    CHECK_EQ(gs_battle_can_act(&g_b, 3), 0); /* no repair in smoke */
    m->flags = was;
    CHECK_EQ(gs_battle_can_act(&g_b, 3), 1); /* it can walk out */
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_can_act(&g_b, 3), 1); /* the attack */
    gc_tile(&g_b.st, (GcPoint){ 1, 3 })->flags |= GC_TILE_SMOKE;
    CHECK_EQ(gs_battle_can_act(&g_b, 3), 0);
    gc_tile(&g_b.st, (GcPoint){ 1, 3 })->flags &= (uint16_t)~GC_TILE_SMOKE;
    m->flags = (was | GC_PAWN_FROZEN) & ~(unsigned)GC_PAWN_MECH; /* a tank has no repair */
    CHECK_EQ(gs_battle_can_act(&g_b, 3), 0);
    m->flags = was & ~(unsigned)GC_PAWN_ACTIVE;
    CHECK_EQ(gs_battle_can_act(&g_b, 3), 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* tester J3 (2026-11-19): the egg's hatch removes the egg (script row), then
   makes a unit on its tile; before, the spawn was skipped (tile taken) */
TEST(hatch_replaces_the_egg)
{
    GsScript *gs = open_scripts();
    start(gs);
    GcPawn e;
    memset(&e, 0, sizeof e);
    e.id = 9;
    snprintf(e.type, sizeof e.type, "TestVek");
    e.pos = (GcPoint){ 3, 3 };
    e.health = 1;
    e.max_health = 1;
    e.team = GC_TEAM_ENEMY;
    CHECK(gc_pawn_add(&g_b.st, &e) != NULL);
    static GcDamage rows[2];
    static GsRowFx fx[2];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = rows[1].x = 3;
    rows[0].y = rows[1].y = 3;
    rows[0].push = rows[1].push = 4;
    snprintf(fx[0].script, sizeof fx[0].script, "Board:RemovePawn(Point(3,3))");
    snprintf(fx[1].spawn, sizeof fx[1].spawn, "TestMech");
    CHECK_EQ(gs_row_spawns(gs, &g_b.st, rows, fx, 2), 1);
    CHECK(gc_pawn_find(&g_b.st, 9) == NULL);
    const GcPawn *n = gc_pawn_at(&g_b.st, (GcPoint){ 3, 3 });
    CHECK(n != NULL && strcmp(n->type, "TestMech") == 0 && n->id != 9);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* T7b, T7c, T7d: a unit that a row makes takes the fire or the acid of its
   tile; the emergence mark under it stays */
TEST(made_unit_takes_fire_and_acid)
{
    GsScript *gs = open_scripts();
    start(gs);
    for (int k = 0; k < 2; k++) {
        GcPoint at = { 3, (int8_t)(3 + k) };
        GcTile *t = gc_tile(&g_b.st, at);
        const GcPawn *on = gc_pawn_at(&g_b.st, at);
        if (on)
            gc_pawn_remove(&g_b.st, on->id);
        t->terrain = 0;
        t->flags = (uint16_t)(GC_TILE_SPAWNING | (k ? GC_TILE_ACID : GC_TILE_FIRE));
        static GcDamage r;
        static GsRowFx fx;
        memset(&r, 0, sizeof r);
        memset(&fx, 0, sizeof fx);
        r.x = at.x;
        r.y = at.y;
        r.push = 4;
        snprintf(fx.spawn, sizeof fx.spawn, "TestVek");
        CHECK_EQ(gs_row_spawns(gs, &g_b.st, &r, &fx, 1), 1);
        const GcPawn *n = gc_pawn_at(&g_b.st, at);
        CHECK(n != NULL);
        CHECK_EQ(n ? n->flags & (GC_PAWN_FIRE | GC_PAWN_ACID) : 0, k ? GC_PAWN_ACID : GC_PAWN_FIRE);
        CHECK_EQ(t->flags, GC_TILE_SPAWNING | (k ? 0 : GC_TILE_FIRE));
    }
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* T7e (lab probe `wallhole` 2026-12-23): a ground unit made over a chasm or
   over water is gone at once, a flyer lives (the Diggers' rocks) */
TEST(row_spawn_over_a_chasm_or_water)
{
    GsScript *gs = open_scripts();
    start(gs);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestFlyer = { MoveSpeed = 0, SkillList = {}, Health = 2, Flying = true }"), 0);
    for (int k = 0; k < 4; k++) { /* chasm, water, chasm with a flyer, road */
        GcPoint at = { 3, 3 };
        GcTile *t = gc_tile(&g_b.st, at);
        const GcPawn *on = gc_pawn_at(&g_b.st, at);
        if (on)
            gc_pawn_remove(&g_b.st, on->id);
        t->terrain = (uint8_t)(k == 1 ? 3 : k == 3 ? 0 : 9);
        t->flags = 0;
        static GcDamage r;
        static GsRowFx fx;
        memset(&r, 0, sizeof r);
        memset(&fx, 0, sizeof fx);
        r.x = at.x;
        r.y = at.y;
        r.push = 4;
        snprintf(fx.spawn, sizeof fx.spawn, k == 2 ? "TestFlyer" : "TestVek");
        CHECK_EQ(gs_row_spawns(gs, &g_b.st, &r, &fx, 1), 1);
        const GcPawn *n = NULL;
        for (int i = 0; i < g_b.st.pawn_count; i++)
            if (g_b.st.pawns[i].pos.x == at.x && g_b.st.pawns[i].pos.y == at.y)
                n = &g_b.st.pawns[i];
        CHECK_EQ(n && n->health > 0 && !(n->flags & GC_PAWN_DEAD), k >= 2);
    }
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* the M1 sweep plays on at grid power 0: the mission end by the turn limit is
   still reported (limit_reached), while over stays GRID_DOWN as in the game */
TEST(turn_limit_with_grid_down)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    g_b.st.turn = 3; /* the turn limit is 3 */
    g_b.st.power = 0;
    CHECK(gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, err, sizeof err) >= 0);
    CHECK_EQ(g_b.over, GS_BATTLE_GRID_DOWN);
    CHECK_EQ(g_b.limit_reached, 1);
    gs_battle_close(&g_b);
    start(gs); /* an earlier turn: no limit */
    g_b.st.power = 0;
    CHECK(gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, err, sizeof err) >= 0);
    CHECK_EQ(g_b.limit_reached, 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* the steps of an attack and of the effect its update hook adds come one after
   the other (the cave: a Vek destroys the bomb, then the new one falls) */
static char g_steps[200];
static void note_step(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    (void)ctx, (void)rows, (void)fx, (void)n;
    size_t len = strlen(g_steps);
    if (kind <= GS_STEP_ATTACK_AFTER)
        snprintf(g_steps + len, sizeof g_steps - len, "%c%ld:%d ", kind == GS_STEP_ATTACK_BEFORE ? 'b' : 'a', (long)id,
                 gc_pawn_at((GcState *)st, (GcPoint){ 4, 4 }) != NULL);
}

TEST(effect_after_an_attack_is_its_own_step)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    GcPawn v;
    memset(&v, 0, sizeof v);
    v.id = 7;
    snprintf(v.type, sizeof v.type, "TestVek");
    v.pos = (GcPoint){ 0, 2 };
    v.health = v.max_health = 2;
    v.team = GC_TEAM_ENEMY;
    v.flags = GC_PAWN_QUEUED | GC_PAWN_HISTORY;
    v.queue_dir = (GcPoint){ 1, 0 }; /* the mech at (1, 2): 3 to 2 health */
    CHECK(gc_pawn_add(&g_b.st, &v) != NULL);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function gc_live_mission:UpdateMission()\n"
                                       "  if self.Dropped or Board:GetPawn(3):GetHealth() ~= 2 then return end\n"
                                       "  self.Dropped = true; local fx = SkillEffect(); local d = SpaceDamage(Point(4, 4), 0)\n"
                                       "  d.sPawn = 'TestEgg'; fx:AddDropper(d, 'x.png'); Board:AddEffect(fx) end"), 0);
    g_steps[0] = 0;
    CHECK(gs_battle_enemy_phase(&g_b, NULL, note_step, NULL, err, sizeof err) >= 0);
    CHECK(strncmp(g_steps, "b7:0 a7:0 b-1:0 a-1:1 ", 22) == 0);
    if (strncmp(g_steps, "b7:0 a7:0 b-1:0 a-1:1 ", 22) != 0)
        fprintf(stderr, "steps: %s\n", g_steps);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* each call of the environment's Plan is a step, its n: it plans on */
static int g_plans[8], g_nplans;
static void plan_steps(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    (void)ctx, (void)id, (void)st, (void)rows, (void)fx;
    if (kind == GS_STEP_ENV_PLAN && g_nplans < 8)
        g_plans[g_nplans++] = n;
}

TEST(environment_plan_steps)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function gc_live_mission:PlanEnvironment() self.Plans = (self.Plans or 0) + 1\n"
                                       "  return self.Plans < 3 end"), 0);
    g_nplans = 0;
    CHECK(gs_battle_enemy_phase(&g_b, NULL, plan_steps, NULL, err, sizeof err) >= 0);
    CHECK_EQ(g_nplans, 3);
    CHECK(g_plans[0] == 1 && g_plans[1] == 1 && g_plans[2] == 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* P14: a unit a mission drops on a Vek crushes it; a mech is destroyed and the
   unit does not come; nor on a mountain */
TEST(dropped_unit_crushes_a_vek)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    GcPawn v;
    memset(&v, 0, sizeof v);
    v.id = 7;
    snprintf(v.type, sizeof v.type, "TestVek");
    v.pos = (GcPoint){ 3, 3 };
    v.health = v.max_health = 5;
    v.team = GC_TEAM_ENEMY;
    CHECK(gc_pawn_add(&g_b.st, &v) != NULL);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function gc_live_mission:TestDrop() local fx = SkillEffect()\n"
                                       "  for _, p in ipairs({ Point(3, 3), Point(1, 2), Point(4, 4) }) do local d = SpaceDamage(p, 0)\n"
                                       "    d.sPawn = 'TestEgg'; fx:AddDropper(d, 'x.png') end Board:AddEffect(fx) end"), 0);
    g_b.st.tiles[4 * g_b.st.width + 4].terrain = 4;
    CHECK(gs_mission_hook(gs, &g_b.st, "TestDrop", err, sizeof err) >= 0);
    CHECK(gc_pawn_at(&g_b.st, (GcPoint){ 4, 4 }) == NULL);
    const GcPawn *on = gc_pawn_at(&g_b.st, (GcPoint){ 3, 3 });
    CHECK(gc_pawn_find(&g_b.st, 7) == NULL);
    CHECK(on && strcmp(on->type, "TestEgg") == 0);
    on = gc_pawn_at(&g_b.st, (GcPoint){ 1, 2 });
    CHECK(on && on->id == 3 && on->health == 0 && (on->flags & GC_PAWN_DEAD)); /* its wreck */
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* a mission that adds turns in the battle (Mission_Final_Cave: a new bomb, 2
   turns): the battle goes on past the limit of its start */
TEST(mission_adds_turns)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    g_b.st.turn = 3; /* the turn limit is 3 */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "local up = gc_live_mission.UpdateMission\n"
                                       "function gc_live_mission:UpdateMission() if not self.Added then self.Added = true\n"
                                       "  self.TurnLimit = self.TurnLimit + 2 end return up(self) end"), 0);
    for (int t = 3; t <= 5; t++) {
        CHECK_EQ(g_b.over, 0);
        CHECK(gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, err, sizeof err) >= 0);
        CHECK_EQ(g_b.turn_limit, 5);
        CHECK_EQ(g_b.limit_reached, t == 5);
    }
    CHECK_EQ(g_b.over, GS_BATTLE_MISSION_OVER);
    CHECK_EQ(gs_live_turn_limit(gs, 0), 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* tester K20 (2026-11-19): the normal egg's queued hatch replaces the egg */
TEST(queued_hatch_replaces_the_egg)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    GcPawn e;
    memset(&e, 0, sizeof e);
    e.id = 8;
    snprintf(e.type, sizeof e.type, "TestEgg");
    e.pos = (GcPoint){ 3, 3 };
    e.health = 1;
    e.max_health = 1;
    e.team = GC_TEAM_ENEMY;
    e.flags = GC_PAWN_QUEUED | GC_PAWN_HISTORY;
    e.queue_dir = (GcPoint){ 0, 0 };
    CHECK(gc_pawn_add(&g_b.st, &e) != NULL);
    CHECK(gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, err, sizeof err) >= 0);
    CHECK(gc_pawn_find(&g_b.st, 8) == NULL);
    const GcPawn *n = gc_pawn_at(&g_b.st, (GcPoint){ 3, 3 });
    CHECK(n != NULL && strcmp(n->type, "TestVek") == 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* tester K11 (2026-11-19): a pawn that appears on a freeze mine is frozen and
   the mine is gone (log 0601 run 007: a Blobber's Blob2, not a spawn mark).
   A spawn mark is never picked on a mine (gc_spawn_pick); a mine can come
   under a mark only when a Snow Mine bot leaves one where it stood (not seen
   in the logs; PROVISIONAL: the emergence on it is the same item rule) */
TEST(emerge_on_a_mine)
{
    GsScript *gs = open_scripts();
    start(gs);
    g_b.st.item_kind = GC_ITEM_FREEZE;
    gc_tile(&g_b.st, (GcPoint){ 4, 4 })->flags |= GC_TILE_ITEM;
    CHECK_EQ(gc_spawn_plan(&g_b.st, (GcPoint){ 4, 4 }, 300, "TestVek"), GC_TURN_OK);
    CHECK_EQ(gs_emerge(gs, &g_b.st), 1);
    const GcPawn *v = gc_pawn_find(&g_b.st, 300);
    CHECK(v != NULL && (v->flags & GC_PAWN_FROZEN));
    CHECK_EQ(gc_tile(&g_b.st, (GcPoint){ 4, 4 })->flags & GC_TILE_ITEM, 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* T15: a unit of a TempUnit type leaves in the enemy turn (one with acid
   leaves it on its tile); the others stay */
TEST(temporary_unit_leaves)
{
    GsScript *gs = open_scripts();
    start(gs);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestBomb = { Health = 1, MoveSpeed = 3, TempUnit = true, SkillList = {} }"), 0);
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 77;
    snprintf(p.type, sizeof p.type, "TestBomb");
    p.pos = (GcPoint){ 4, 4 };
    p.health = p.max_health = 1;
    p.team = GC_TEAM_PLAYER;
    p.flags = GC_PAWN_ACID;
    gc_pawn_add(&g_b.st, &p);
    int n = g_b.st.pawn_count;
    gs_temp_units_go(gs, &g_b.st);
    CHECK_EQ(g_b.st.pawn_count, n - 1);
    CHECK(gc_pawn_find(&g_b.st, 77) == NULL && gc_pawn_find(&g_b.st, 3) != NULL);
    CHECK_EQ(gc_tile(&g_b.st, (GcPoint){ 4, 4 })->flags, GC_TILE_ACID);
    gc_tile(&g_b.st, (GcPoint){ 4, 4 })->flags = 0;
    p.flags = 0;
    gc_pawn_add(&g_b.st, &p);
    gs_temp_units_go(gs, &g_b.st);
    CHECK_EQ(gc_tile(&g_b.st, (GcPoint){ 4, 4 })->flags, 0);
    CHECK_EQ(lua_gettop(gs_lua(gs)), 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* its step comes when the new Vek have emerged (VM video 2026-12-23 03:18:10) */
static char g_order[64];
static void order_steps(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    (void)ctx, (void)st, (void)rows, (void)fx, (void)n;
    size_t len = strlen(g_order);
    if (kind == GS_STEP_EMERGE_AFTER || (kind == GS_STEP_HURT_AFTER && id == GS_HURT_TEMP))
        snprintf(g_order + len, sizeof g_order - len, "%c", kind == GS_STEP_EMERGE_AFTER ? 'e' : 't');
}

TEST(temporary_unit_leaves_after_the_vek_emerge)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    start(gs);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestBomb = { Health = 1, MoveSpeed = 3, TempUnit = true, SkillList = {} }"), 0);
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 77;
    snprintf(p.type, sizeof p.type, "TestBomb");
    p.pos = (GcPoint){ 4, 4 };
    p.health = p.max_health = 1;
    p.team = GC_TEAM_PLAYER;
    gc_pawn_add(&g_b.st, &p);
    memset(&g_b.st.spawns[0], 0, sizeof g_b.st.spawns[0]);
    g_b.st.spawns[0].pos = (GcPoint){ 0, 4 };
    snprintf(g_b.st.spawns[0].type, sizeof g_b.st.spawns[0].type, "TestVek");
    g_b.st.spawn_count = 1;
    gc_tile(&g_b.st, (GcPoint){ 0, 4 })->flags |= GC_TILE_SPAWNING;
    g_order[0] = 0;
    CHECK(gs_battle_enemy_phase(&g_b, NULL, order_steps, NULL, err, sizeof err) >= 0);
    CHECK_EQ(strcmp(g_order, "et"), 0);
    CHECK(gc_pawn_find(&g_b.st, 77) == NULL);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* T16: a unit that the player's weapon makes acts in the same turn; a neutral
   one and an enemy do not */
TEST(deployed_unit_acts_at_once)
{
    GsScript *gs = open_scripts();
    start(gs);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "TestTank = { Health = 1, MoveSpeed = 3, DefaultTeam = 1, SkillList = {} }\n"
                                       "TestTrain = { Health = 1, MoveSpeed = 0, DefaultTeam = 1, Neutral = true, SkillList = {} }"), 0);
    static const char *const type[3] = { "TestTank", "TestTrain", "TestVek" };
    for (int k = 0; k < 3; k++) {
        GcDamage r;
        static GsRowFx fx;
        memset(&r, 0, sizeof r);
        memset(&fx, 0, sizeof fx);
        r.x = 4;
        r.y = (int8_t)(2 + k);
        r.push = 4;
        snprintf(fx.spawn, sizeof fx.spawn, "%s", type[k]);
        if (gc_pawn_at(&g_b.st, (GcPoint){ 4, (int8_t)(2 + k) }))
            gc_pawn_remove(&g_b.st, gc_pawn_at(&g_b.st, (GcPoint){ 4, (int8_t)(2 + k) })->id);
        g_b.st.team = GC_TEAM_PLAYER;
        CHECK_EQ(gs_row_spawns(gs, &g_b.st, &r, &fx, 1), 1);
        const GcPawn *p = gc_pawn_at(&g_b.st, (GcPoint){ 4, (int8_t)(2 + k) });
        CHECK(p != NULL && !!(p->flags & GC_PAWN_ACTIVE) == (k == 0));
    }
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* tester K30 (2026-11-19): a mech that ends its move on a time pod recovers it
   (log 0601 run 001: the TankMech moved onto the pod at (5,1), the pod flag
   was gone in that state) */
TEST(mech_recovers_a_pod)
{
    GsScript *gs = open_scripts();
    start(gs);
    gc_tile(&g_b.st, (GcPoint){ 1, 3 })->flags |= GC_TILE_POD;
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_OK);
    CHECK_EQ(gc_tile(&g_b.st, (GcPoint){ 1, 3 })->flags & GC_TILE_POD, 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* SO: the odds of the object in place of the pod, and its places */
TEST(strange_object_odds)
{
    static GcState st;
    GcPoint at;
    int obj = 0, none = 0;
    for (int i = 0; i < 4000; i++) {
        gc_state_init(&st, 8, 8, (uint32_t)i + 1);
        st.tiles[2 * 8 + 3].terrain = 4;
        st.tiles[6 * 8 + 1].terrain = 5;
        int k = gs_fresh_pod(NULL, &st, 1, &at);
        if (k == 2) {
            obj++;
            CHECK((at.x == 3 && at.y == 2) || (at.x == 1 && at.y == 6));
            CHECK_EQ(st.secret, GC_SECRET_OBJECT);
        } else {
            CHECK_EQ(k, 1);
            CHECK_EQ(st.secret, GC_SECRET_NONE);
        }
        gc_state_init(&st, 8, 8, (uint32_t)i + 1);
        none += gs_fresh_pod(NULL, &st, 1, &at) == 2; /* no mountain, no ice */
        gc_state_init(&st, 8, 8, (uint32_t)i + 1);
        st.tiles[2 * 8 + 3].terrain = 4;
        none += gs_fresh_pod(NULL, &st, 0, &at) == 2; /* the first island */
    }
    CHECK(obj > 420 && obj < 580); /* 1 in 8: 500 */
    CHECK_EQ(none, 0);
}

/* PT: the pod's tile: columns 4 and 5, not on a tile with its own picture or
   a frozen one; none free there: column 6; none there: any free tile */
TEST(pod_tile)
{
    static GcState st;
    GcPoint at;
    GsScript *gs = open_scripts();
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function gc_t_tiles() for y = 1, 6 do Board:SetCustomTile(Point(4, y), 'belt.png') end end"), 0);
    for (int i = 0; i < 200; i++) {
        gc_state_init(&st, 8, 8, (uint32_t)i + 1);
        gs_set_state(gs, &st);
        CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_t_tiles()"), 0);
        for (int y = 1; y <= 5; y++)
            st.tiles[y * 8 + 5].flags |= GC_TILE_FROZEN;
        CHECK_EQ(gs_fresh_pod(gs, &st, 0, &at), 1);
        CHECK(at.x == 5 && at.y == 6);
        st.tiles[at.y * 8 + at.x].flags = 0;
        st.tiles[6 * 8 + 5].terrain = 3;
        CHECK_EQ(gs_fresh_pod(gs, &st, 0, &at), 1);
        CHECK(at.x == 6 && at.y >= 1 && at.y <= 6);
        st.tiles[at.y * 8 + at.x].flags = 0;
        for (int y = 1; y <= 6; y++)
            st.tiles[y * 8 + 6].terrain = 3;
        CHECK_EQ(gs_fresh_pod(gs, &st, 0, &at), 1);
        CHECK(at.x != 4 || at.y == 0 || at.y == 7);
    }
    gs_close(gs);
}

/* SO: a mech walks onto the object; the save keeps it; the pod falls at the
   end of the player turn, once; a taken or lost pod is in the save too */
TEST(strange_pod_lands)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    GcPoint at = { -1, -1 };
    start(gs); /* the mech 3 at (1, 2) */
    gc_tile(&g_b.st, (GcPoint){ 1, 3 })->terrain = 4;
    CHECK_EQ(gc_place_secret(&g_b.st, (GcPoint){ 1, 3 }), GC_TURN_OK);
    gc_tile(&g_b.st, (GcPoint){ 1, 3 })->terrain = 2; /* rubble */
    CHECK_EQ(gs_battle_secret_land(&g_b, &at), 0);
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_OK);
    CHECK_EQ(g_b.st.secret, GC_SECRET_USED);
    CHECK_EQ(gs_battle_undo(&g_b), 3); /* the undo gives the object back */
    CHECK_EQ(g_b.st.secret, GC_SECRET_OBJECT);
    CHECK(gc_secret_open(&g_b.st, (GcPoint){ 1, 3 }));
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_OK);
    g_b.pod_state = 3;
    g_b.pod_track = 26; /* the track of the shot pod */
    long len = gs_battle_save(&g_b, g_text, sizeof g_text, NULL);
    CHECK(len > 0);
    CHECK_EQ(gs_battle_load(&g_b, gs, g_text, (size_t)len, err, sizeof err), 0);
    CHECK_EQ(g_b.st.secret, GC_SECRET_USED);
    CHECK_EQ(g_b.pod_track, 26);
    CHECK_EQ(g_b.pod_state, 3);
    gs_battle_begin_turn(&g_b, NULL); /* the viewer's resume */
    CHECK_EQ(g_b.pod_track, 26);
    CHECK_EQ(g_b.pod_state, 3);
    CHECK_EQ(g_b.st.secret, GC_SECRET_USED);
    CHECK_EQ(gs_battle_secret_land(&g_b, &at), 1);
    CHECK_EQ(g_b.st.secret, GC_SECRET_POD);
    CHECK(gc_tile(&g_b.st, at)->flags & GC_TILE_POD);
    CHECK_EQ(gs_battle_secret_land(&g_b, &at), 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

/* tester K6 (2026-11-19): a "hold" grapple webs its target; the webbed mech
   cannot move while its webber stays; the web is in the state text, breaks
   when the webber moves, and ends at the next enemy turn start */
/* tester N12 (2026-11-26): a webbed mech pushed by a friendly shot is free
   and keeps its move */
TEST(push_frees_a_webbed_mech)
{
    GsScript *gs = open_scripts();
    start(gs); /* the mech 3 at (1, 2) */
    GcPawn v;
    memset(&v, 0, sizeof v);
    v.id = 7;
    snprintf(v.type, sizeof v.type, "TestVek");
    v.pos = (GcPoint){ 1, 1 };
    v.health = 2;
    v.max_health = 2;
    v.team = GC_TEAM_ENEMY;
    CHECK(gc_pawn_add(&g_b.st, &v) != NULL);
    CHECK(gc_web(&g_b.st, (GcPoint){ 1, 1 }, (GcPoint){ 1, 2 }) == 1);
    CHECK(gc_webbed(&g_b.st, gc_pawn_find(&g_b.st, 3)));
    GcDamage row;
    memset(&row, 0, sizeof row);
    row.x = 1; row.y = 2; row.push = 2; /* down: to (1, 3) */
    CHECK(gc_apply_effect(&g_b.st, &row, 1) >= 0);
    const GcPawn *m = gc_pawn_find(&g_b.st, 3);
    CHECK(m->pos.x == 1 && m->pos.y == 3);
    CHECK(!gc_webbed(&g_b.st, m));
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 4 }), GS_BATTLE_OK);
    gs_battle_close(&g_b);
    gs_close(gs);
}

TEST(web_holds_a_mech)
{
    GsScript *gs = open_scripts();
    start(gs); /* the mech 3 at (1, 2) */
    GcPawn v;
    memset(&v, 0, sizeof v);
    v.id = 7;
    snprintf(v.type, sizeof v.type, "TestVek");
    v.pos = (GcPoint){ 1, 1 };
    v.health = 2;
    v.max_health = 2;
    v.team = GC_TEAM_ENEMY;
    CHECK(gc_pawn_add(&g_b.st, &v) != NULL);
    static GcDamage rows[1];
    static GsRowFx fx[1];
    memset(rows, 0, sizeof rows);
    memset(fx, 0, sizeof fx);
    rows[0].x = 1; rows[0].y = 1; rows[0].push = 4;
    snprintf(fx[0].script, sizeof fx[0].script, "gc_web(Point(1,2))");
    gs_row_scripts_at(&g_b.st, rows, fx, 1);
    CHECK(gc_webbed(&g_b.st, gc_pawn_find(&g_b.st, 3)));
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_REFUSED);
    static GcPointSet reach;
    CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, NULL, NULL), GS_BATTLE_OK);
    CHECK_EQ(reach.count, 0);
    /* the state text keeps the web */
    static char text[1 << 15];
    static GcState back;
    CHECK(gc_state_write(&g_b.st, text, sizeof text) > 0);
    CHECK(strstr(text, "web 3 7 1 1\n") != NULL);
    CHECK(gc_state_read(&back, text, strlen(text), NULL) > 0);
    CHECK(gc_webbed(&back, gc_pawn_find(&back, 3)));
    /* the webber moves away: the web breaks */
    gc_pawn_find(&g_b.st, 7)->pos = (GcPoint){ 3, 1 };
    CHECK(!gc_webbed(&g_b.st, gc_pawn_find(&g_b.st, 3)));
    CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_OK);
    /* the next enemy turn start ends every web */
    gc_pawn_find(&g_b.st, 7)->pos = (GcPoint){ 1, 1 };
    CHECK(gc_web(&g_b.st, (GcPoint){ 1, 1 }, (GcPoint){ 1, 3 }) == 1);
    gc_start_turn(&g_b.st, 2, GC_TEAM_ENEMY);
    CHECK_EQ(gc_pawn_find(&g_b.st, 3)->web_by1, 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

static int frozen_vek_acts(GsScript *gs, int frozen);
TEST(frozen_enemy_does_not_act)
{
    GsScript *gs = open_scripts();
    CHECK_EQ(frozen_vek_acts(gs, 0), 1);
    CHECK_EQ(frozen_vek_acts(gs, 1), 0);
    gs_close(gs);
}

/* rule T2 with the pilot skills: Sidestep (1 tile) and Post_Move (its full
   move) keep the mech active after its attack; the next move
   ends its turn; without them no move after an attack */
TEST(move_after_attack_skills)
{
    GsScript *gs = open_scripts();
    static const char *const skill[3] = { "", "Shifty", "Post_Move" };
    for (int k = 0; k < 3; k++) {
        start(gs);
        GcDamage rows[16];
        int n = 0;
        GcPointSet reach;
        int speed = 0;
        char code[80];
        snprintf(code, sizeof code, "gc_pilot_skill = { [3] = '%s' }", skill[k]);
        CHECK_EQ(luaL_dostring(gs_lua(gs), code), 0);
        if (k)
            gc_pawn_find(&g_b.st, 3)->flags |= GC_PAWN_SIDESTEP;
        CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_OK);
        CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 3 }, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
        CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &speed, NULL), GS_BATTLE_OK);
        if (k == 0) {
            CHECK_EQ(reach.count, 0);
            CHECK(!(gc_pawn_find(&g_b.st, 3)->flags & GC_PAWN_ACTIVE));
        } else {
            CHECK(reach.count > 0);
            CHECK_EQ(speed, k == 1 ? 1 : speed); /* Sidestep: 1 tile */
            /* the move only: no second attack, no repair (VM lab 2026-12-26) */
            CHECK_EQ(gs_battle_blocked(&g_b, 3), GS_BLOCKED_BONUS);
            CHECK_EQ(gs_battle_can_use(&g_b, 3, "Skill_Repair"), GS_BATTLE_REFUSED);
            CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 3 }, rows, NULL, 16, &n, NULL), GS_BATTLE_REFUSED);
            if (k == 2)
                CHECK(speed > 1);
            CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 4 }), GS_BATTLE_OK);
            CHECK(!(gc_pawn_find(&g_b.st, 3)->flags & GC_PAWN_ACTIVE));
            CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &speed, NULL), GS_BATTLE_OK);
            CHECK_EQ(reach.count, 0);
        }
        gs_battle_close(&g_b);
    }
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = nil"), 0);
    gs_close(gs);
}

/* the pilot skills measured in the VM (2026-12-22) */
TEST(double_shot_two_attacks_without_a_move)
{
    GsScript *gs = open_scripts();
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = { [3] = 'Double_Shot' }"), 0);
    for (int moved = 0; moved < 2; moved++) {
        start(gs);
        GcDamage rows[16];
        GcPointSet reach;
        int n = 0;
        if (moved)
            CHECK_EQ(gs_battle_move(&g_b, 3, (GcPoint){ 1, 3 }), GS_BATTLE_OK);
        const GcPawn *m = gc_pawn_find(&g_b.st, 3);
        GcPoint t = { (int8_t)(m->pos.x + 1), m->pos.y };
        CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", t, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
        CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, NULL, NULL), GS_BATTLE_OK);
        CHECK_EQ(reach.count, 0); /* no move after an attack */
        CHECK_EQ((gc_pawn_find(&g_b.st, 3)->flags & GC_PAWN_ACTIVE) != 0, !moved);
        CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", t, rows, NULL, 16, &n, NULL), moved ? GS_BATTLE_REFUSED : GS_BATTLE_OK);
        CHECK(!(gc_pawn_find(&g_b.st, 3)->flags & (GC_PAWN_ACTIVE | GC_PAWN_ATTACKED)));
        CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", t, rows, NULL, 16, &n, NULL), GS_BATTLE_REFUSED);
        gs_battle_close(&g_b);
    }
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = nil"), 0);
    gs_close(gs);
}

/* the Advanced Edition's level skills (VM 2026-12-23, log 1387) */
TEST(pilot_level_skills)
{
    GsScript *gs = open_scripts();
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_skills = nil; gc_vek_kills = nil; gc_last_turn = nil"), 0);
    start(gs);
    int s0 = 0, s = 0;
    GcPointSet reach;
    CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &s0, NULL), GS_BATTLE_OK);
    g_b.st.turn = 1;
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_skills = { [3] = { [4] = true, [5] = true, [7] = true, [10] = true, [11] = true, [12] = true } }"), 0);
    CHECK(gs_skill(gs, 3, GS_SKILL_OPENER) && gs_skill(gs, 3, GS_SKILL_THICK) && !gs_skill(gs, 3, GS_SKILL_POPULAR) && !gs_skill(gs, 1, GS_SKILL_OPENER));
    GcPawn *m = gc_pawn_find(&g_b.st, 3);
    m->health = m->max_health;
    CHECK_EQ(gs_skill_move(gs, &g_b.st, m), 2); /* Opener, turn 1 */
    gs_skills_turn(gs, &g_b.st, 0);
    CHECK_EQ(m->boosted, 1);
    CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &s, NULL), GS_BATTLE_OK);
    CHECK_EQ(s, s0 + 2);
    m->boosted = 0;
    g_b.st.turn = 2;
    m->health = 1; /* Masochist +2 */
    m->max_health = 3;
    CHECK_EQ(gs_skill_move(gs, &g_b.st, m), 2);
    gs_skills_turn(gs, &g_b.st, 0);
    CHECK_EQ(m->health, 1); /* the Technician heals at End Turn (T12c) */
    {
        static GsBattle keep;
        char perr[300] = "";
        keep = g_b;
        g_b.st.turn = 0; /* T12e: the deployment's end is an End Turn too (log 1837) */
        CHECK(gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, perr, sizeof perr) >= 0);
        CHECK_EQ(gc_pawn_find(&g_b.st, 3)->health, 2);
        g_b = keep;
        m = gc_pawn_find(&g_b.st, 3);
    }
    CHECK_EQ(m->boosted, 0);
    m->health = 3;
    CHECK_EQ(gs_skill_move(gs, &g_b.st, m), 0);
    gs_skill_kills(gs, 3, 2); /* Adrenaline */
    CHECK_EQ(gs_skill_move(gs, &g_b.st, m), 2);
    g_b.st.turn = 4;
    gs_skills_turn(gs, &g_b.st, 1); /* Finisher, the last turn */
    CHECK_EQ(m->boosted, 1);
    CHECK_EQ(gs_skill_move(gs, &g_b.st, m), 4);
    gs_squad_rules(gs, &g_b.st); /* Thick Skin */
    CHECK(m->no_acid && (m->flags & GC_PAWN_FIRE_IMMUNE));
    CHECK(m->repairs);
    gs_battle_close(&g_b);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_skills = nil; gc_vek_kills = nil; gc_last_turn = nil"), 0);
    /* Conservative: a Limited weapon has one use more */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_t_w = { Limited = 1 }; gc_skills = { [3] = { [13] = true } }\n"
                                       "assert(gc_uses_left(3, 'gc_t_w') == 2 and gc_uses_left(1, 'gc_t_w') == 1); gc_skills = nil"), 0);
    gs_close(gs);
}

/* the new pilots (VM 2026-12-23, lab probes `pilots` and `arrogant`, log 1392) */
TEST(new_pilots_abilities)
{
    GsScript *gs = open_scripts();
    start(gs);
    GcPawn *m = gc_pawn_find(&g_b.st, 3);
    int s0 = 0, s = 0;
    GcPointSet reach;
    m->max_health = m->health = 3;
    CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &s0, NULL), GS_BATTLE_OK);
    /* Z13: Pawn:SetFrozen: the unit's tile goes with it */
    gs_set_state(gs, &g_b.st);
    /* H4: a wreck still counts as a mech of the team */
    {
        const GcPawn keep = *m;
        m->health = 0;
        m->flags |= GC_PAWN_DEAD;
        CHECK_EQ(luaL_dostring(gs_lua(gs), "local n, l = 0, Board:GetPawns(4) for i = 1, l:size() do if l:index(i) == 3 then n = n + 1 end end "
                                           "assert(n == 1) assert(Board:IsPawnTeam(Board:GetPawn(3):GetSpace(), 4))"), 0);
        *m = keep;
    }
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Board:GetPawn(3):SetFrozen(true)"), 0);
    CHECK(gc_tile(&g_b.st, m->pos)->flags & GC_TILE_FROZEN);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Board:GetPawn(3):SetFrozen(false)"), 0);
    CHECK_EQ(gc_tile(&g_b.st, m->pos)->flags & GC_TILE_FROZEN, 0);
    CHECK_EQ(m->flags & GC_PAWN_FROZEN, 0);
    gs_set_state(gs, NULL);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = { [3] = 'Arrogant_Boost' }"), 0); /* PL1 */
    gs_squad_rules(gs, &g_b.st);
    CHECK_EQ(m->boosted, 1);
    CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &s, NULL), GS_BATTLE_OK);
    CHECK_EQ(s, s0);
    GcDamage hit;
    memset(&hit, 0, sizeof hit);
    hit.x = m->pos.x, hit.y = m->pos.y, hit.damage = 1, hit.push = 4, hit.terrain = 10;
    gc_apply_effect(&g_b.st, &hit, 1);
    m = gc_pawn_find(&g_b.st, 3);
    CHECK_EQ(m->health, 2);
    CHECK_EQ(m->boosted, 0);
    CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &s, NULL), GS_BATTLE_OK);
    CHECK_EQ(s, s0 - 1);
    hit.damage = -1;
    gc_apply_effect(&g_b.st, &hit, 1);
    m = gc_pawn_find(&g_b.st, 3);
    CHECK_EQ(m->health, 3);
    CHECK_EQ(m->boosted, 1);
    /* PL3: the Caretaker repairs the units beside its end tile */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = { [3] = 'Adjacent_Heal' }"), 0);
    gs_squad_rules(gs, &g_b.st);
    CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &s, NULL), GS_BATTLE_OK);
    int done = 0;
    for (int y = 0; y < g_b.st.height && !done; y++)
        for (int x = 0; x < g_b.st.width && !done; x++) {
            GcPoint to = { (int8_t)x, (int8_t)y }, by = { (int8_t)(x + 1), (int8_t)y };
            if (!gc_point_set_has(&reach, to) || !gc_in_board(&g_b.st, by) || gc_pawn_at(&g_b.st, by) || gc_tile(&g_b.st, by)->terrain != 0)
                continue;
            GcPawn f = *m;
            f.id = 77;
            f.pos = by;
            f.health = 1;
            f.max_health = 3;
            gc_pawn_add(&g_b.st, &f);
            gc_pawn_find(&g_b.st, 3)->health = 2;
            CHECK_EQ(gs_battle_move(&g_b, 3, to), GS_BATTLE_OK);
            CHECK_EQ(gc_pawn_find(&g_b.st, 77)->health, 2);
            CHECK_EQ(gc_pawn_find(&g_b.st, 3)->health, 2);
            done = 1;
        }
    CHECK(done);
    /* PL4: Reset Turn gives its mech a Shield and 2 more move */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = { [3] = 'Reset_Bonus' }"), 0);
    g_b.acted = 1;
    CHECK_EQ(gs_battle_reset(&g_b), GS_BATTLE_OK);
    CHECK(gc_pawn_find(&g_b.st, 3)->flags & GC_PAWN_SHIELD);
    CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &s, NULL), GS_BATTLE_OK);
    CHECK_EQ(s, s0 + 2);
    gs_battle_begin_turn(&g_b, NULL); /* the next turn: the Shield stays, the move goes */
    CHECK(gc_pawn_find(&g_b.st, 3)->flags & GC_PAWN_SHIELD);
    CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &s, NULL), GS_BATTLE_OK);
    CHECK_EQ(s, s0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = nil; gc_move_bonus = nil"), 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

TEST(evasion_mantis_and_zoltan)
{
    GsScript *gs = open_scripts();
    start(gs);
    GcPawn *m = gc_pawn_find(&g_b.st, 3);
    gc_tile(&g_b.st, m->pos)->flags |= GC_TILE_SMOKE;
    CHECK_EQ(gs_battle_can_attack(&g_b, 3), GS_BATTLE_REFUSED);
    CHECK_EQ(gs_battle_blocked(&g_b, 3), GS_BLOCKED_SMOKE);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = { [3] = 'Disable_Immunity' }"), 0);
    CHECK_EQ(gs_battle_can_attack(&g_b, 3), GS_BATTLE_OK);
    CHECK_EQ(gs_battle_blocked(&g_b, 3), GS_BLOCKED_NO);
    m->web_by1 = GC_WEB_IMMUNE;
    CHECK(!gc_webbed(&g_b.st, m));
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = { [3] = 'Mantis_Skill' }"), 0);
    char names[GS_WEAPONS_MAX][GS_NAME_LEN];
    int n = gs_battle_weapons(&g_b, 3, names), punch = 0, repair = 0;
    for (int i = 0; i < n; i++)
        punch += strcmp(names[i], "Skill_Repair_Punch") == 0, repair += strcmp(names[i], "Skill_Repair") == 0;
    CHECK_EQ(punch, 1);
    CHECK_EQ(repair, 0);
    /* Zoltan: the shield comes back with the next player turn */
    char err[200];
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = { [3] = 'Zoltan_Skill' }"), 0);
    gc_pawn_find(&g_b.st, 3)->flags &= ~(uint32_t)GC_PAWN_SHIELD;
    CHECK(gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, err, sizeof err) >= 0);
    m = gc_pawn_find(&g_b.st, 3);
    CHECK(m && m->health > 0 && (m->flags & GC_PAWN_SHIELD));
    gs_battle_close(&g_b);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_pilot_skill = nil"), 0);
    gs_close(gs);
}

/* the whole start: the landing next to a Vek hurts it before the enemy turn 0 */
TEST(deploy_anywhere_start)
{
    GsScript *gs = open_scripts();
    char err[300] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), FRESH_LUA), 0);
    CHECK_EQ(gs_fresh_init(gs, err, sizeof err), 0);
    GsFreshSetup su = { "Mission_F", NULL, "", 1, 6, 7u, { "TestMech", "TestMech", "TestMech" }, NULL, NULL, 1 };
    GsFreshInfo info;
    static GcState pre;
    GcPoint zone[GC_BOARD_MAX * GC_BOARD_MAX], at = { -1, -1 };
    int nzone = 0;
    for (int any = 0; any < 2; any++) {
        su.anywhere[0] = (uint8_t)any;
        CHECK_EQ(gs_fresh_prepare(gs, &su, &info, &pre, zone, &nzone, err, sizeof err), 0);
        int32_t vek = -1;
        int before = 0;
        for (int i = 0; i < pre.pawn_count; i++)
            if (strcmp(pre.pawns[i].type, "TestVek") == 0) {
                vek = pre.pawns[i].id;
                before = pre.pawns[i].health;
                for (int d = 0; d < 4; d++) {
                    GcPoint p = { (int8_t)(pre.pawns[i].pos.x + (d == 0) - (d == 1)), (int8_t)(pre.pawns[i].pos.y + (d == 2) - (d == 3)) };
                    if (gs_fresh_any_ok(&pre, p))
                        at = p;
                }
            }
        CHECK(vek >= 0 && at.x >= 0);
        CHECK_EQ(gs_fresh_place(gs, &pre, &su, 0, at, err, sizeof err), 0);
        CHECK_EQ(gs_fresh_finish(gs, &g_b, &su, &info, &pre, zone, nzone, NULL, err, sizeof err), 0);
        const GcPawn *v = gc_pawn_find(&g_b.st, vek);
        CHECK_EQ(v ? v->health : 0, before - any);
        gs_battle_close(&g_b);
    }
    gs_close(gs);
}

/* a mission that drops the mechs itself (Mission_Final_Cave): they stand on
   its tiles, not in the zone's draw; the opening's board has none of what the
   effect makes and still the Vek under the dropped unit. The cave's pictures
   (tile set lava) go with the volcano's maps. */
TEST(scripted_opening)
{
    GsScript *gs = open_scripts();
    char err[300] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), FRESH_LUA), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "Mission_O = setmetatable({ MapTags = 'cavetag' }, Mission_F)\n"
                           "Mission_O.__index = Mission_O\n"
                           "function Mission_O:new() return setmetatable({}, Mission_O) end\n"
                           "function Mission_O:BaseStart()\n"
                           "  Board:AddPawn('TestVek', Point(6, 3))\n"
                           "  local fx = SkillEffect()\n"
                           "  for i, p in ipairs({ Point(3, 4), Point(2, 5), Point(1, 1) }) do\n"
                           "    fx:AddScript('Board:GetPawn(' .. (i - 1) .. '):SetSpace(' .. p:GetString() .. ') Board:GetPawn(' .. (i - 1) .. '):SpawnAnimation()')\n"
                           "    fx:AddDelay(0.5) end\n"
                           "  local d = SpaceDamage(Point(5, 5)); d.iTerrain = 1; fx:AddDropper(d, 'x.png')\n"
                           "  d = SpaceDamage(Point(6, 3), 1000); d.sPawn = 'TestPost'; fx:AddDropper(d, 'y.png')\n"
                           "  Board:AddEffect(fx) end\n"),
             0);
    CHECK_EQ(gs_fresh_init(gs, err, sizeof err), 0);
    GsFreshSetup su = { "Mission_O", NULL, "", 1, 6, 7u, { "TestMech", "TestMech", "TestMech" }, "lava", NULL, 1 };
    GsFreshInfo info;
    int r = gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err);
    if (r != 0)
        fprintf(stderr, "opening: %s\n", err);
    CHECK_EQ(r, 0);
    CHECK_EQ(strcmp(info.map, "freshv"), 0);
    CHECK_EQ(info.nmech_at, 3);
    static const GcPoint want[3] = { { 3, 4 }, { 2, 5 }, { 1, 1 } };
    for (int k = 0; k < 3; k++) {
        const GcPawn *m = gc_pawn_find(&g_b.st, k);
        CHECK(m && m->pos.x == want[k].x && m->pos.y == want[k].y);
    }
    const GcPawn *post = gc_pawn_at(&g_b.st, (GcPoint){ 6, 3 });
    CHECK(post && strcmp(post->type, "TestPost") == 0);
    CHECK_EQ(gc_tile_c(&g_b.st, (GcPoint){ 5, 5 })->terrain, 1);
    static GcState before;
    const GcDamage *rows;
    const GsRowFx *fx;
    CHECK_EQ(gs_fresh_opening(&info, &g_b.st, &before, &rows, &fx), 8);
    CHECK_EQ(fx[7].kind, GS_FX_DROP);
    for (int k = 0; k < 3; k++)
        CHECK(gc_pawn_find(&before, k) == NULL);
    CHECK_EQ(gc_tile_c(&before, (GcPoint){ 5, 5 })->terrain, 0);
    const GcPawn *vek = gc_pawn_at(&before, (GcPoint){ 6, 3 });
    CHECK(vek && strcmp(vek->type, "TestVek") == 0 && vek->id != post->id);
    gs_battle_close(&g_b);
    /* a mission without such an effect has no opening */
    su.mission = "Mission_F";
    CHECK_EQ(gs_fresh_start(gs, &g_b, &su, &info, err, sizeof err) == 0 ? gs_fresh_opening(&info, &g_b.st, &before, &rows, &fx) : 0, 0);
    gs_battle_close(&g_b);
    gs_close(gs);
}

TEST(deploy_anywhere_landing)
{
    static GcState st;
    gc_state_init(&st, 8, 8, 1);
    gc_tile(&st, (GcPoint){ 4, 0 })->terrain = 3;
    gc_tile(&st, (GcPoint){ 5, 5 })->terrain = 4;
    gc_tile(&st, (GcPoint){ 2, 2 })->terrain = 5;
    gc_tile(&st, (GcPoint){ 3, 4 })->flags |= GC_TILE_BUILDING;
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = 0, p.health = p.max_health = 3, p.team = GC_TEAM_PLAYER, p.flags = GC_PAWN_MECH, p.pos = (GcPoint){ 4, 5 };
    CHECK(gc_pawn_add(&st, &p) != NULL);
    p.id = 9, p.team = GC_TEAM_ENEMY, p.flags = 0, p.pos = (GcPoint){ 4, 3 };
    CHECK(gc_pawn_add(&st, &p) != NULL);
    CHECK(gs_fresh_any_ok(&st, (GcPoint){ 4, 0 }));   /* water */
    CHECK(!gs_fresh_deploy_ok(&st, (GcPoint){ 4, 0 }));
    CHECK(gs_fresh_deploy_ok(&st, (GcPoint){ 2, 2 })); /* ice, in the zone too */
    CHECK(!gs_fresh_any_ok(&st, (GcPoint){ 5, 5 }));  /* mountain */
    CHECK(!gs_fresh_any_ok(&st, (GcPoint){ 3, 4 }));  /* building */
    CHECK(!gs_fresh_any_ok(&st, (GcPoint){ 4, 3 }));  /* a unit */
    GcDamage rows[4];
    int n = gs_fresh_landing_rows(&st, (GcPoint){ 4, 4 }, rows); /* next to the mech, the building, the Vek and a free tile */
    CHECK_EQ(n, 2);
    CHECK(gc_apply_effect(&st, rows, n) >= 0);
    CHECK_EQ(gc_pawn_find(&st, 9)->health, 2);
    CHECK_EQ(gc_pawn_find(&st, 0)->health, 3);
    CHECK_EQ(gs_fresh_landing_rows(&st, (GcPoint){ 0, 0 }, rows), 2);
}

/* V3: Kickoff Boosters: +1 move for a mech next to another mech at the
   turn's start */
TEST(kickoff_boosters)
{
    GsScript *gs = open_scripts();
    for (int k = 0; k < 4; k++) {
        start(gs);
        GcPawn m2 = *gc_pawn_find(&g_b.st, 3);
        m2.id = 4;
        m2.pos = k == 2 ? (GcPoint){ 4, 4 } : (GcPoint){ 1, 1 }; /* 2: not adjacent */
        gc_pawn_add(&g_b.st, &m2);
        g_b.turn_start = g_b.st;
        const char *sq[1] = { k == 3 ? "Passive_Boosters_A" : "Passive_Boosters" };
        gs_set_squad(gs, sq, k == 0 ? 0 : 1); /* 0: no passive */
        GcPointSet reach;
        int speed = 0;
        CHECK_EQ(gs_battle_reach(&g_b, 3, &reach, &speed, NULL), GS_BATTLE_OK);
        static int base;
        if (k == 0)
            base = speed;
        CHECK_EQ(speed, k == 1 ? base + 1 : k == 3 ? base + 2 : base); /* upgraded: +2 (VM lab 2026-12-26) */
        CHECK_EQ(gs_battle_kickoff(&g_b, 3), speed - base);
        gc_pawn_find(&g_b.st, 4)->pos = (GcPoint){ 5, 5 }; /* the bonus stays for the turn */
        CHECK_EQ(gs_battle_kickoff(&g_b, 3), speed - base);
        CHECK_EQ(gs_battle_kickoff(&g_b, 99), 0);
        gs_battle_close(&g_b);
    }
    gs_set_squad(gs, NULL, 0);
    gs_close(gs);
}

/* PV1 to PV7: the powered passives' names set the core's fields; an upgrade
   counts as its passive; VoidShockImmune comes from the type */
TEST(squad_rules_from_names)
{
    GsScript *gs = open_scripts();
    static GcState st;
    static const struct { const char *w; int squad, shock; } T[] = {
        { "Passive_AutoShields", GC_SQ_AUTO_SHIELD, 0 }, { "Passive_CritDefense", GC_SQ_CRIT_SHIELD, 0 },
        { "Passive_Burrows", GC_SQ_NO_BLOCK_HIT, 0 },    { "Passive_HealingSmoke", GC_SQ_HEAL_SMOKE, 0 },
        { "Passive_Psions", GC_SQ_PSIONS, 0 },           { "Passive_PlayerTurnShield", GC_SQ_TURN_SHIELD, 0 },
        { "Passive_VoidShock", 0, 1 },                   { "Passive_VoidShock_A", 0, 2 },
        { "Prime_Punchmech", 0, 0 } };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        gs_set_squad(gs, &T[i].w, 1);
        gs_squad_rules(gs, &st);
        CHECK_EQ(st.squad, T[i].squad);
        CHECK_EQ(st.void_shock, T[i].shock);
        CHECK_EQ(st.leech_heal, 1);
    }
    CHECK_EQ(luaL_dostring(gs_lua(gs), "GcEgg = { VoidShockImmune = true }; GcVek = {}"), 0);
    CHECK(gs_void_immune(gs, "GcEgg") && !gs_void_immune(gs, "GcVek") && !gs_void_immune(gs, "GcNoType"));
    gs_set_squad(gs, NULL, 0);
    gs_close(gs);
}

/* the training battle's calls: a unit that the script
   puts down in the player's turn can act in it; an ordered speed and target
   hold for the unit's own turn and for the mech that has to punch */
TEST(lesson_orders)
{
    GsScript *gs = open_scripts();
    char err[200] = "";
    GcDamage rows[16];
    int n = 0, sp = 0, pf = 0;
    start(gs);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "TestAlly = { MoveSpeed = 1, SkillList = {}, Health = 1, DefaultTeam = 1 }\n"
                           "function Mission_T:Lesson()\n"
                           "  Board:SpawnPawn('TestAlly', Point(4, 4))\n"
                           "  local u = Board:GetPawn(3) u:SetMoveSpeed(1) u:SetPriorityTarget(Point(4, 0)) end\n"
                           "function Mission_T:Lesson2() Board:GetPawn(3):SetPriorityTarget(Point(2, 2)) end\n"),
             0);
    CHECK_EQ(gs_pawn_move(gs, &g_b.st, 3, &sp, &pf, err, sizeof err), 0);
    CHECK_EQ(sp, 3);
    CHECK(gs_mission_hook(gs, &g_b.st, "Lesson", err, sizeof err) >= 0);
    const GcPawn *u = gc_pawn_at(&g_b.st, (GcPoint){ 4, 4 });
    CHECK(u && (u->flags & GC_PAWN_ACTIVE));
    CHECK_EQ(gs_pawn_move(gs, &g_b.st, 3, &sp, &pf, err, sizeof err), 0);
    CHECK_EQ(sp, 1);
    GcPoint at;
    CHECK_EQ(gs_pawn_orders(gs, 3, &at), 1);
    CHECK_EQ(at.x, 4);
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_REFUSED);
    CHECK(gs_mission_hook(gs, &g_b.st, "Lesson2", err, sizeof err) >= 0);
    CHECK_EQ(gs_battle_attack(&g_b, 3, "Test_Count", (GcPoint){ 2, 2 }, rows, NULL, 16, &n, NULL), GS_BATTLE_OK);
    gs_battle_close(&g_b);
    gs_close(gs);
}

int main(void)
{
    RUN(lesson_orders);
    RUN(literal_gsub_equals_lua);
    RUN(script_cache);
    RUN(inputs_and_refusals);
    RUN(reset_turn_restores_the_lua_state);
    RUN(move_after_attack_skills);
    RUN(double_shot_two_attacks_without_a_move);
    RUN(pilot_level_skills);
    RUN(new_pilots_abilities);
    RUN(evasion_mantis_and_zoltan);
    RUN(deploy_anywhere_landing);
    RUN(deploy_anywhere_start);
    RUN(scripted_opening);
    RUN(kickoff_boosters);
    RUN(squad_rules_from_names);
    RUN(zero_generator_is_seeded);
    RUN(zero_generator_is_seeded_on_load);
    RUN(fresh_mission_start);
    RUN(map_ground_changes);
    RUN(campaign_mission_start);
    RUN(player_kills_a_vek);
    RUN(custom_tile_read_back);
    RUN(undo_an_earlier_mech);
    RUN(move_bonus_widens_reach);
    RUN(add_effect_places_its_pawns);
    RUN(end_turn_burns_once);
    RUN(civilians);
    RUN(pilots_xp);
    RUN(save_and_load);
    RUN(smoke_blocks_attacks);
    RUN(a_unit_can_still_act);
    RUN(a_repair_breaks_the_ice);
    RUN(a_lost_attack_stays_lost);
    RUN(tyrant_in_the_enemy_phase);
    RUN(hatch_replaces_the_egg);
    RUN(made_unit_takes_fire_and_acid);
    RUN(row_spawn_over_a_chasm_or_water);
    RUN(turn_limit_with_grid_down);
    RUN(mission_adds_turns);
    RUN(dropped_unit_crushes_a_vek);
    RUN(effect_after_an_attack_is_its_own_step);
    RUN(environment_plan_steps);
    RUN(queued_hatch_replaces_the_egg);
    RUN(emerge_on_a_mine);
    RUN(temporary_unit_leaves);
    RUN(temporary_unit_leaves_after_the_vek_emerge);
    RUN(deployed_unit_acts_at_once);
    RUN(mech_recovers_a_pod);
    RUN(strange_object_odds);
    RUN(pod_tile);
    RUN(strange_pod_lands);
    RUN(web_holds_a_mech);
    RUN(two_click_weapon);
    RUN(ceo_closing_line);
    RUN(push_frees_a_webbed_mech);
    RUN(frozen_enemy_does_not_act);
    return test_report();
}

/* F7: a frozen enemy does not act in the enemy turn: no
   move, no queued attack (corpus: 2012 frozen enemy state pairs, 0 new
   queued attacks); the control: the same Vek not frozen acts */
static int frozen_vek_acts(GsScript *gs, int frozen)
{
    char err[200] = "";
    start(gs);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "Fz_Bite = {}\n"
                           "function Fz_Bite:GetTargetArea(p) local r = PointList()\n"
                           "  for _, d in ipairs({ Point(0,-1), Point(1,0), Point(0,1), Point(-1,0) }) do\n"
                           "    if Board:IsValid(p + d) then r:push_back(p + d) end end return r end\n"
                           "function Fz_Bite:GetTargetScore(p1, p2) return Board:IsPawnTeam(p2, 1) and 5 or 0 end\n"
                           "function Fz_Bite:GetSkillEffect(p1, p2) local fx = SkillEffect(); fx:AddQueuedDamage(SpaceDamage(p2, 1)); return fx end\n"
                           "function ScorePositioning(p, pawn) return p:Manhattan(Point(1, 2)) == 1 and 5 or 0 end\n"
                           "TestVek = { Health = 2, MoveSpeed = 2, SkillList = { 'Fz_Bite' } }"), 0);
    GcPawn v;
    memset(&v, 0, sizeof v);
    v.id = 7;
    snprintf(v.type, sizeof v.type, "TestVek");
    v.pos = (GcPoint){ 0, 2 };
    v.health = 2;
    v.max_health = 2;
    v.team = GC_TEAM_ENEMY;
    v.flags = GC_PAWN_ACTIVE | (frozen ? GC_PAWN_FROZEN : 0);
    CHECK(gc_pawn_add(&g_b.st, &v) != NULL);
    CHECK(gs_battle_enemy_phase(&g_b, NULL, NULL, NULL, err, sizeof err) >= 0);
    const GcPawn *p = gc_pawn_find(&g_b.st, 7);
    int acted = p && ((p->pos.x != 0 || p->pos.y != 2) || (p->flags & GC_PAWN_QUEUED));
    gs_battle_close(&g_b);
    return acted;
}

