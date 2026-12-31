/* Tests for script/gs_campaign.c: a save's campaign globals load, write back
 * in the game's form with no field lost, and give the island map's offers.
 * The save here is synthetic (no game data). */
#include <stdlib.h>
#include <string.h>

#include "../test.h"
#include "gs_battle.h"
#include "gs_campaign.h"
#include "gs_engine.h"
#include "gs_play.h"
#include "gs_internal.h"
#include "lauxlib.h"

static const char SAVE[] =
    "GameData = { [\"current\"] = { [\"score\"] = 120, [\"name\"] = \"x\" }, }\n"
    "RegionData = { [\"sector\"] = 1, [\"island\"] = 0,\n"
    "  [\"region0\"] = { [\"mission\"] = \"Mission3\", [\"state\"] = 1, [\"objectives\"] = { { [\"text\"] = \"a\", [\"value\"] = 1 } } },\n"
    "  [\"region1\"] = { [\"mission\"] = \"\", [\"state\"] = 2 },\n"
    "  [\"region2\"] = { [\"mission\"] = \"Mission1\", [\"state\"] = 0 },\n"
    "  [\"region5\"] = { [\"mission\"] = \"Mission2\", [\"state\"] = 1, [\"loc\"] = Point(3, 4) }, }\n"
    "SquadData = { [\"money\"] = 4, [\"cores\"] = 1, [\"CorpReward\"] = { CreateEffect({ weapon = \"W\", }), CreateEffect({}) }, }\n"
    "GAME = { [\"Missions\"] = { [1] = { [\"ID\"] = \"Mission_A\" }, [2] = { [\"ID\"] = \"Mission_B\" },\n"
    "  [3] = { [\"ID\"] = \"Mission_C\", [\"podReward\"] = CreateEffect({}) } }, }\n";

static GsScript *open_lua(void)
{
    GsScript *gs = gs_open(GRIDCORE_TEST_GAME "/");
    char err[200] = "";
    gs_install_engine(gs, &gs_engine_measured);
    gs_load_game(gs, NULL, NULL);
    CHECK_EQ(gs_play_init(gs, err, sizeof err), 0);
    return gs;
}

static char g_a[1 << 16], g_b[1 << 16];

TEST(load_save_offers)
{
    GsScript *gs = open_lua();
    char err[200] = "", first[120] = "";
    int lossy = -1;
    CHECK_EQ(gs_campaign_load(gs, SAVE, strlen(SAVE), err, sizeof err), 0);
    long n = gs_campaign_save(gs, g_a, sizeof g_a, &lossy, first, sizeof first);
    CHECK(n > 0 && (size_t)n < sizeof g_a);
    CHECK_EQ(lossy, 0);
    /* the game's forms */
    CHECK(strstr(g_a, "CreateEffect({[\"weapon\"]=\"W\",})") != NULL);
    CHECK(strstr(g_a, "Point(3,4)") != NULL);
    CHECK(strstr(g_a, "setmetatable") == NULL);
    /* the offers: regions at state 1, in region order */
    GsOffer o[8];
    CHECK_EQ(gs_campaign_offers(gs, o, 8), 2);
    CHECK(o[0].region == 0 && strcmp(o[0].key, "Mission3") == 0 && strcmp(o[0].mission, "Mission_C") == 0 &&
          o[0].objectives == 1);
    CHECK(o[1].region == 5 && strcmp(o[1].mission, "Mission_B") == 0);
    gs_close(gs);
    /* our text loads again in a fresh session and writes the same text */
    gs = open_lua();
    CHECK_EQ(gs_campaign_load(gs, g_a, (size_t)n, err, sizeof err), 0);
    CHECK_EQ(gs_campaign_save(gs, g_b, sizeof g_b, &lossy, first, sizeof first), n);
    CHECK(strcmp(g_a, g_b) == 0);
    CHECK_EQ(gs_campaign_offers(gs, o, 8), 2);
    /* a save without the campaign tables is refused */
    gs_close(gs);
    gs = open_lua();
    CHECK_EQ(gs_campaign_load(gs, "GAME = {}\n", 10, err, sizeof err), -1);
    CHECK(strstr(err, "GameData") != NULL);
    gs_close(gs);
}

/* the game's LoadGame gives missions an empty LiveEnvironment; the saves
   have none on missions not started, so it is taken back (gs_campaign.c) */
TEST(load_game_extras_taken_back)
{
    GsScript *gs = open_lua();
    char err[200] = "", first[120] = "";
    int lossy = -1;
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function LoadGame() for k, m in pairs(GAME.Missions) do\n"
                                       "  m.LiveEnvironment = m.LiveEnvironment or {} end; GAME.Loaded = true end"), 0);
    CHECK_EQ(gs_campaign_load(gs, SAVE, strlen(SAVE), err, sizeof err), 0);
    long n = gs_campaign_save(gs, g_a, sizeof g_a, &lossy, first, sizeof first);
    CHECK(n > 0 && lossy == 0);
    CHECK(strstr(g_a, "LiveEnvironment") == NULL);
    CHECK(strstr(g_a, "[\"Loaded\"]=true") != NULL); /* LoadGame ran */
    gs_close(gs);
}

/* M2 reward step: each objective pays in its category (0 reputation, 1 grid
   power up to networkMax, 2 cores, 3 the pod: nothing here); the region is
   done. Measured on logs 0601 to 0712 (g6-campaign.md) */
static const char PAY_SAVE[] =
    "GameData = { [\"network\"] = 6, [\"networkMax\"] = 7 }\n"
    "RegionData = { [\"sector\"] = 1, [\"island\"] = 0,\n"
    "  [\"region3\"] = { [\"mission\"] = \"Mission1\", [\"state\"] = 1, [\"objectives\"] = {\n"
    "    [0] = { [\"category\"] = 0, [\"potential\"] = 2, [\"value\"] = 0 },\n"
    "    [1] = { [\"category\"] = 1, [\"potential\"] = 2, [\"value\"] = 0 },\n"
    "    [2] = { [\"category\"] = 2, [\"potential\"] = 1, [\"value\"] = 0 },\n"
    "    [3] = { [\"category\"] = 3, [\"potential\"] = 1, [\"value\"] = 0 } } } }\n"
    "SquadData = { [\"money\"] = 4, [\"cores\"] = 1 }\n"
    "GAME = { [\"Missions\"] = { [1] = { [\"ID\"] = \"Mission_A\" } } }\n";

static int num(GsScript *gs, const char *expr)
{
    char code[600];
    snprintf(code, sizeof code, "return %s", expr);
    luaL_dostring(gs_lua(gs), code);
    int v = (int)lua_tointeger(gs_lua(gs), -1);
    lua_pop(gs_lua(gs), 1);
    return v;
}

TEST(mission_pays_by_category)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, PAY_SAVE, strlen(PAY_SAVE), err, sizeof err), 0);
    int earned[4] = { 2, 2, 1, 1 };
    CHECK_EQ(gs_campaign_pay(gs, 3, earned, 4, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.money"), 6);
    CHECK_EQ(num(gs, "GameData.network"), 7); /* 6 + 2, at most networkMax */
    CHECK_EQ(num(gs, "SquadData.cores"), 2);
    CHECK_EQ(num(gs, "RegionData.region3.state"), 2);
    CHECK_EQ(num(gs, "RegionData.region3.objectives[1].value"), 2);
    CHECK(gs_campaign_pay(gs, 6, earned, 4, err, sizeof err) != 0); /* no such region */
    /* Unfair: a gain of grid power counts twice; a loss once */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "GameData.difficulty, GameData.network, GameData.overflow = 3, 2, nil\n"
                                       "gc_add_power(GameData, 1)"), 0);
    CHECK_EQ(num(gs, "GameData.network"), 4);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_add_power(GameData, 2); gc_add_power(GameData, -1)"), 0);
    CHECK(num(gs, "GameData.network") == 6 && num(gs, "GameData.overflow") == 2);
    gs_close(gs);
}

/* a region with no stored objectives gets the mission's goals as its
   objectives and is paid by their own categories; the battle's grid power is
   the campaign's before the pay */
TEST(goals_pay_a_region_without_objectives)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, PAY_SAVE, strlen(PAY_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "RegionData.region5 = { mission = 'Mission1', state = 1 }"), 0);
    GsGoal g[3] = { { "Main_Obj", 2, 2, 0 }, { "Bonus_Simple_Asset", 1, 1, 1 }, { "Bonus_Simple_Grid", 0, 1, 0 } };
    int unmatched = -1;
    CHECK_EQ(gs_campaign_pay_goals(gs, 5, g, 3, 3, &unmatched, err, sizeof err), 0);
    CHECK_EQ(unmatched, 0);
    CHECK_EQ(num(gs, "SquadData.money"), 6);  /* 4 + 2 */
    CHECK_EQ(num(gs, "GameData.network"), 4); /* the battle's 3, + 1 */
    CHECK_EQ(num(gs, "RegionData.region5.state"), 2);
    CHECK_EQ(num(gs, "RegionData.region5.objectives[1].category"), 1);
    CHECK_EQ(num(gs, "RegionData.region5.objectives[1].value"), 1);
    /* a region with stored objectives: matched by text; the pod stays 0 */
    GsGoal h[1] = { { "x", 1, 1, 0 } };
    CHECK_EQ(gs_campaign_pay_goals(gs, 3, h, 1, 7, &unmatched, err, sizeof err), 0);
    CHECK_EQ(unmatched, 1);
    CHECK_EQ(num(gs, "SquadData.money"), 6);
    gs_close(gs);
}

/* the island map after a mission (RN): the regions next to a finished one
   are offered; after the 4th mission the boss (Mission8) is offered in a
   state-2 region and every open region closes; the boss done ends the island */
TEST(island_map_after_missions)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, PAY_SAVE, strlen(PAY_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "for i = 0, 7 do RegionData['region' .. i] = { state = 0, mission = 'Mission' .. (i + 1) } end\n"
                                       "RegionData.region7 = { state = 2 }; RegionData.gc_empty_region = 7\n" /* the empty region */
                                       "RegionData.region0.state = 2; RegionData.region1.state = 1"),
             0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "RegionData.island = 0"), 0);
    /* island 0: region 0 is next to 2 and 6, region 7 (the HQ) to 4 and 5 */
    CHECK_EQ(gs_campaign_next(gs, 0, err, sizeof err), 4);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "local s = '' for i = 0, 7 do s = s .. RegionData['region' .. i].state end\n"
                                       "assert(s == '21101112', s)\n"
                                       "for a = 0, 3 do local n = gc_region_neighbours(a)\n"
                                       "  for i = 0, 7 do assert(next(n[i])) for j in pairs(n[i]) do assert(n[j][i] and i ~= j) end end end"),
             0);
    CHECK_EQ(gs_campaign_next(gs, 0, err, sizeof err), 0); /* nothing new */
    /* 4 missions done: the boss */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "for i = 1, 4 do RegionData['region' .. i].state = 2 end"), 0);
    CHECK_EQ(gs_campaign_next(gs, 4, err, sizeof err), GS_CAMPAIGN_BOSS);
    CHECK_EQ(num(gs, "(function() local n, b = 0, 0 for i = 0, 7 do local r = RegionData['region' .. i]\n"
                     "if r.state == 1 then n = n + 1; if r.mission == 'Mission8' then b = 1 end end end return n * 10 + b end)()"),
             11);
    CHECK_EQ(num(gs, "RegionData.region5.state"), 3);
    CHECK_EQ(num(gs, "RegionData.region4.state"), 2); /* not on the region just done */
    CHECK_EQ(num(gs, "RegionData.region7.state"), 1); /* the island's empty region (66 of 66) */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "for i = 0, 7 do local r = RegionData['region' .. i] if r.gc_boss then gc_b = i; r.state = 2 end end"), 0);
    CHECK_EQ(gs_campaign_next(gs, num(gs, "gc_b"), err, sizeof err), GS_CAMPAIGN_ISLAND_DONE);
    gs_close(gs);
}

/* the island's shop and reward */
static const char SHOP_SAVE[] =
    "GameData = { network = 5, networkMax = 7 }\n"
    "RegionData = { sector = 1, island = 0 }\n"
    "SquadData = { money = 5, cores = 0, store_undo_size = 0, RewardClaimed = false,\n"
    "  CorpStore = { CreateEffect({ weapon = 'W1', money = -2 }), CreateEffect({ cores = 1, money = -3, stock = -1 }),\n"
    "    CreateEffect({ power = 1, money = -1, stock = -1 }) },\n"
    "  CorpReward = { CreateEffect({ weapon = 'W2' }), CreateEffect({ pilot = 'P', skill1 = 'Health', skill2 = 'Grid' }),\n"
    "    CreateEffect({ power = 2 }) } }\n"
    "GAME = { Missions = {} }\n";

/* the shop's Undo All: the campaign text of before, loaded again */
TEST(shop_undo_all)
{
    GsScript *gs = open_lua();
    char err[200] = "", first[120] = "";
    int lossy = -1;
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    long n0 = gs_campaign_save(gs, NULL, 0, &lossy, first, sizeof first);
    CHECK(n0 > 0 && n0 < (long)sizeof g_a);
    CHECK_EQ(gs_campaign_save(gs, g_a, sizeof g_a, &lossy, first, sizeof first), n0);
    CHECK_EQ(gs_campaign_buy(gs, 1, err, sizeof err), 0);
    CHECK_EQ(gs_campaign_buy(gs, 3, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.money"), 2);
    CHECK_EQ(gs_campaign_load(gs, g_a, (size_t)n0, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.money"), 5);
    CHECK_EQ(num(gs, "SquadData.store_undo_size"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.storage_3 == nil and rawget(SquadData.CorpStore[1], 'stock') ~= 0)"), 0);
    CHECK_EQ(gs_campaign_save(gs, g_b, sizeof g_b, &lossy, first, sizeof first), n0);
    CHECK_EQ(memcmp(g_a, g_b, (size_t)n0), 0); /* the same text */
    CHECK_EQ(gs_campaign_buy(gs, 1, err, sizeof err), 0); /* and it can be bought again */
    gs_close(gs);
}

TEST(shop_and_reward)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(gs_campaign_buy(gs, 1, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.money"), 3);
    CHECK_EQ(num(gs, "SquadData.CorpStore[1].stock"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.storage_3.weapon == 'W1' and SquadData.store_undo_0.Effect.weapon == 'W1')"), 0);
    CHECK(gs_campaign_buy(gs, 1, err, sizeof err) != 0 && strcmp(err, "sold out") == 0);
    CHECK_EQ(gs_campaign_buy(gs, 3, err, sizeof err), 0); /* power: no limit */
    CHECK_EQ(gs_campaign_buy(gs, 3, err, sizeof err), 0);
    CHECK_EQ(num(gs, "GameData.network"), 7);
    CHECK_EQ(num(gs, "SquadData.money"), 1);
    CHECK(gs_campaign_buy(gs, 2, err, sizeof err) != 0 && strcmp(err, "not enough reputation") == 0);
    CHECK_EQ(num(gs, "SquadData.store_undo_size"), 3);
    CHECK_EQ(gs_campaign_claim(gs, 2, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.storage_4.id == 'P' and SquadData.storage_4.skill1 == 0 and SquadData.RewardClaimed == true)"), 0);
    CHECK(gs_campaign_claim(gs, 3, err, sizeof err) != 0);
    /* the session writes back in the game's form */
    int lossy = -1;
    char first[120] = "";
    CHECK(gs_campaign_save(gs, g_a, sizeof g_a, &lossy, first, sizeof first) > 0 && lossy == 0);
    gs_close(gs);
}

/* the island end and the next island's start (createIncidents and the drops
   are the game's: stand-ins here) */
TEST(island_end_and_next_island)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "RegionData.island0 = { corporation = 'Corp_A', secured = false }\n"
                                       "RegionData.island1 = { corporation = 'Corp_B', secured = false }\n"
                                       "function createIncidents(c, i) GAME.Missions = {} for k = 1, 8 do GAME.Missions[k] = { ID = c .. k } end end\n"
                                       "local n = 0; function getWeaponDrop() n = n + 1; return 'W' .. n end\n"
                                       "function getPilotDrop() return 'Pilot_X' end\n"
                                       /* the squad's own weapons leave the deck before the draws */
                                       "gc_removed = {}; function removeWeapon(w) gc_removed[#gc_removed + 1] = w end\n"
                                       "SquadData.pawn0 = { mech = true, primary = 'Prime_Shift_A', secondary = '' }\n"
                                       "SquadData.storage_size = 5; SquadData.storage_4 = { weapon = 'Ranged_Ice' }"),
             0);
    CHECK_EQ(gs_campaign_island_done(gs, err, sizeof err), 0);
    CHECK_EQ(num(gs, "RegionData.island"), -1);
    CHECK_EQ(num(gs, "RegionData.sector"), 2);
    CHECK_EQ(num(gs, "RegionData.island0.secured and 1 or 0"), 1);
    CHECK(gs_campaign_start_island(gs, 0, err, sizeof err) != 0); /* secured */
    luaL_dostring(gs_lua(gs), "SquadData.money = 5");
    CHECK_EQ(gs_campaign_start_island(gs, 1, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.money"), 0); /* the reputation not spent is lost */
    CHECK_EQ(num(gs, "RegionData.island"), 1);
    /* 7 missions on 7 regions, 1 empty (the HQ); the offered regions are
       the HQ's neighbours (measured: 617 island starts; island 1: HQ 0, 1,
       2, 6 or 7 with 2 or 3 offered) */
    CHECK_EQ(num(gs, "(function() local o, z, e = 0, 0, 0 for i = 0, 7 do local r = RegionData['region' .. i]\n"
                     "if r.state == 1 then o = o + 1 elseif r.state == 0 then z = z + 1 elseif r.state == 2 and r.mission == nil then e = e + 1 end end\n"
                     "return (o + z) * 10 + e end)()"),
             71);
    CHECK_EQ(num(gs, "(function() local want = { [0] = '1 6', [1] = '0 2 3', [2] = '1 3 4', [6] = '0 5 7', [7] = '4 5 6' }\n"
                     "local hq = RegionData.gc_empty_region; local o = {}\n"
                     "for i = 0, 7 do if RegionData['region' .. i].state == 1 then o[#o + 1] = tostring(i) end end\n"
                     "return want[hq] == table.concat(o, ' ') and 1 or 0 end)()"),
             1);
    int noff = gs_campaign_offers(gs, (GsOffer[GS_REGIONS]){ 0 }, GS_REGIONS);
    CHECK(noff == 2 || noff == 3);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.CorpReward[1].weapon == 'W1' and SquadData.CorpReward[2].pilot == 'Pilot_X')\n"
                                       "assert(SquadData.CorpReward[2].skill1 ~= SquadData.CorpReward[2].skill2)\n"
                                       "assert(SquadData.CorpStore[4].weapon == 'W5' and SquadData.CorpStore[5].cores == 1)\n"
                                       "assert(SquadData.RewardClaimed == false and Game == nil)\n"
                                       "local seen = {} for _, w in ipairs(gc_removed) do seen[w] = true end\n"
                                       "assert(seen.Prime_Shift and seen.Ranged_Ice)"),
             0);
    gs_close(gs);
}

/* a new campaign (the hangar's start): the game's startNewGame (a stand-in
   here) and the measured start values */
TEST(new_game_start_values)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function startNewGame() GAME = { Missions = {}, Enemies = {} } end"), 0);
    CHECK_EQ(gs_campaign_new_game(gs, 42, err, sizeof err), 0);
    CHECK_EQ(num(gs, "GameData.network"), 5);
    CHECK_EQ(num(gs, "GameData.networkMax"), 7);
    CHECK_EQ(num(gs, "SquadData.money"), 0);
    CHECK_EQ(num(gs, "RegionData.island"), -1);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(RegionData.island2.corporation == 'Corp_Snow' and RegionData.island3.secured == false)"), 0);
    CHECK_EQ(gs_campaign_offers(gs, (GsOffer[GS_REGIONS]){ 0 }, GS_REGIONS), 0);
    gs_close(gs);
}

/* a new profile's islands: Game:IsIslandUnlocked while startNewGame builds
   the enemy lists (VM 2026-12-24) */
TEST(unlocked_island_at_the_start)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function startNewGame() gc_t = 0 for i = 0, 3 do if Game:IsIslandUnlocked(i) then gc_t = gc_t + 1 end end\n"
                                       "GAME = { Missions = {}, Enemies = {} } end"), 0);
    CHECK_EQ(gs_campaign_new_game(gs, 42, err, sizeof err), 0);
    CHECK_EQ(num(gs, "gc_t"), 4); /* no profile given: every island */
    for (int n = 0; n < 4; n++) {
        gs_set_unlocked_island(gs, n);
        CHECK_EQ(gs_campaign_new_game(gs, 42, err, sizeof err), 0);
        CHECK_EQ(num(gs, "gc_t"), n + 1);
    }
    gs_close(gs);
}

/* the Difficulty Setup's choice: GetDifficulty, kept in GameData.difficulty;
   a loaded save sets it back (2026-12-21) */
TEST(difficulty_in_the_campaign)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function startNewGame() GAME = { Missions = {}, Enemies = {} } end"), 0);
    gs_set_difficulty(gs, 3);
    CHECK_EQ(gs_campaign_new_game(gs, 42, err, sizeof err), 0);
    CHECK_EQ(num(gs, "GameData.difficulty"), 3);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(GetDifficulty() == 3)"), 0);
    gs_set_difficulty(gs, 7); /* not a difficulty: ignored */
    CHECK_EQ(gs_difficulty(gs), 3);
    gs_close(gs);
    gs = open_lua();
    CHECK_EQ(gs_difficulty(gs), 1);
    char *save = malloc(strlen(SAVE) + 64);
    snprintf(save, strlen(SAVE) + 64, "%s\nGameData.difficulty = 0\n", SAVE);
    CHECK_EQ(gs_campaign_load(gs, save, strlen(save), err, sizeof err), 0);
    CHECK_EQ(gs_difficulty(gs), 0);
    free(save);
    gs_close(gs);
}

/* the Advanced Content switches: kept in GameData under the saves' names; a
   loaded save sets them, one without them turns them off */
TEST(advanced_content_in_the_campaign)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function startNewGame() GAME = { Missions = {}, Enemies = {} } end"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(IsNewEnemies() == false and IsNewMissions() == false and IsNewEquipment() == false)"), 0);
    gs_set_content(gs, GS_CONTENT_ENEMIES | GS_CONTENT_ABILITIES);
    CHECK_EQ(gs_campaign_new_game(gs, 42, err, sizeof err), 0);
    CHECK_EQ(num(gs, "GameData.new_enemies"), 1);
    CHECK_EQ(num(gs, "GameData.new_missions"), 0);
    CHECK_EQ(num(gs, "GameData.new_equip"), 0);
    CHECK_EQ(num(gs, "GameData.new_abilities"), 1);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(IsNewEnemies() == true and IsNewMissions() == false)"), 0);
    char *save = malloc(strlen(SAVE) + 64);
    snprintf(save, strlen(SAVE) + 64, "%s\nGameData.new_missions = 1\n", SAVE);
    CHECK_EQ(gs_campaign_load(gs, save, strlen(save), err, sizeof err), 0);
    CHECK_EQ(gs_content(gs), GS_CONTENT_MISSIONS);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(IsNewEnemies() == false and IsNewMissions() == true)"), 0);
    CHECK_EQ(gs_campaign_load(gs, SAVE, strlen(SAVE), err, sizeof err), 0);
    CHECK_EQ(gs_content(gs), 0);
    free(save);
    gs_close(gs);
}

/* the squad's mechs from SquadData, their weapons with the powered upgrades
   (all slots > 0); an upgrade costs one core per empty slot */
TEST(squad_and_upgrades)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "W = {}; W_A = {}; W_AB = {}; V = {}\n"
                                       "SquadData.cores = 3\n"
                                       "SquadData.pawn0 = { type = 'M1', primary = 'W', primary_mod1 = { 0 }, primary_mod2 = { 0, 0 }, max_health = 5 }\n"
                                       "SquadData.pawn1 = { type = 'M2', primary = 'V', primary_mod1 = { 1, 0 }, secondary = 'W', pilot = { level = 2, skill1 = 3, skill2 = 1 },\n"
                                       "  secondary_mod1 = { 1 }, secondary_mod2 = { 2, 1 } }"),
             0);
    GsSquadMech m[3];
    CHECK_EQ(gs_campaign_squad(gs, m, 3), 2);
    CHECK(strcmp(m[0].type, "M1") == 0 && strcmp(m[0].weapon[0], "W") == 0 && strcmp(m[0].weapon[1], "-") == 0);
    CHECK(m[0].max_health == 5 && m[1].max_health == 0);
    CHECK(m[0].move_bonus == 0 && m[1].move_bonus == 1); /* level 2: skill2 = 1 (Move) */
    CHECK(strcmp(m[1].weapon[0], "V") == 0);     /* one slot not powered; no V_A table either */
    CHECK(strcmp(m[1].weapon[1], "W_AB") == 0);  /* both upgrades powered */
    const char *pw[6];
    CHECK_EQ(gs_campaign_powered(m, 2, pw, 6), 3); /* W, V, W_AB: the upgrade in the name, no empty slot */
    CHECK(strcmp(pw[0], "W") == 0 && strcmp(pw[1], "V") == 0 && strcmp(pw[2], "W_AB") == 0);
    snprintf(m[0].weapon[0], sizeof m[0].weapon[0], "~W"); /* not powered: left out */
    CHECK_EQ(gs_campaign_powered(m, 2, pw, 6), 2);
    CHECK_EQ(gs_campaign_upgrade(gs, 0, 1, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.cores"), 2);
    CHECK(gs_campaign_upgrade(gs, 0, 1, err, sizeof err) != 0 && strcmp(err, "already on") == 0);
    CHECK_EQ(gs_campaign_upgrade(gs, 0, 2, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.cores"), 0);
    CHECK_EQ(gs_campaign_squad(gs, m, 3), 2);
    CHECK(strcmp(m[0].weapon[0], "W_AB") == 0);
    gs_close(gs);
}

/* PV8: Networked Armor: +1 max health to every mech, +2 with its upgrade,
   nothing without its power */
TEST(networked_armor)
{
    static const char *const MODS[3] = { "secondary_power = { 0 }", "secondary_power = { 1 }",
                                         "secondary_power = { 1 }, secondary_mod1 = { 1, 1 }" };
    for (int k = 0; k < 3; k++) {
        GsScript *gs = open_lua();
        char err[200] = "", code[400];
        CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
        snprintf(code, sizeof code, "W = {}; Passive_Defenses = {}; Passive_Defenses_A = {}\n"
                 "SquadData.pawn0 = { type = 'M1', primary = 'W', max_health = 3 }\n"
                 "SquadData.pawn1 = { type = 'M2', primary = 'W', max_health = 2, secondary = 'Passive_Defenses', %s }", MODS[k]);
        CHECK_EQ(luaL_dostring(gs_lua(gs), code), 0);
        GsSquadMech m[3];
        CHECK_EQ(gs_campaign_squad(gs, m, 3), 2);
        CHECK_EQ(m[0].max_health, 3 + k);
        CHECK_EQ(m[1].max_health, 2 + k);
        gs_close(gs);
    }
}

/* the island end with no player choices: reward grid power, power to the
   maximum, cores, upgrades, the island secured, the next island started */
TEST(island_end_auto)
{
    GsScript *gs = open_lua();
    char err[200] = "", note[160] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "RegionData.island0 = { corporation = 'Corp_A', secured = false }\n"
                                       "RegionData.island1 = { corporation = 'Corp_B', secured = false }\n"
                                       "RegionData.island2 = { corporation = 'Corp_C', secured = true }\n"
                                       "RegionData.island3 = { corporation = 'Corp_D', secured = true }\n"
                                       "function createIncidents(c, i) GAME.Missions = {} for k = 1, 8 do GAME.Missions[k] = { ID = c .. k } end end\n"
                                       "function getWeaponDrop() return 'W9' end function getPilotDrop() return 'P9' end\n"
                                       "GameData.network = 3; SquadData.money = 4\n"
                                       /* the store's layout in the saves: 4 weapons, a core, grid power */
                                       "SquadData.CorpStore = { CreateEffect({ weapon = 'A', money = -2 }), CreateEffect({ weapon = 'B', money = -2 }),\n"
                                       "  CreateEffect({ weapon = 'C', money = -2 }), CreateEffect({ weapon = 'D', money = -2 }),\n"
                                       "  CreateEffect({ cores = 1, money = -3, stock = -1 }), CreateEffect({ power = 1, money = -1, stock = -1 }) }\n"
                                       "SquadData.pawn0 = { type = 'M1', primary = 'W', primary_mod1 = { 0 }, primary_mod2 = { 0, 0 } }"),
             0);
    CHECK_EQ(gs_campaign_island_end_auto(gs, note, sizeof note, err, sizeof err), 1);
    CHECK_EQ(num(gs, "GameData.network"), 7); /* 3 + 2 (reward) + 2 bought */
    CHECK_EQ(num(gs, "SquadData.money"), 0); /* the 2 not spent are lost with the island */
    CHECK_EQ(num(gs, "RegionData.island0.secured and 1 or 0"), 1);
    CHECK_EQ(num(gs, "RegionData.island"), 1);
    CHECK(strstr(note, "2 grid power") != NULL);
    gs_close(gs);
}

/* tester 2026-11-21 (no Vek after a resume): GAME's class (the game's local
   GameObject) is kept as gc_GameObject, and the battle's session text writes
   GAME with it */
TEST(session_keeps_game_class)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), "local GO = {}; GO.__index = GO; function GO:GetSpawnList() return 1 end\n"
                                       "function LoadGame() GAME = setmetatable(GAME, GO) end"),
             0);
    CHECK_EQ(gs_campaign_load(gs, SAVE, strlen(SAVE), err, sizeof err), 0);
    long n = gs_lua_save(gs, g_a, sizeof g_a, NULL, NULL, 0);
    CHECK(n > 0 && strstr(g_a, "GAME=setmetatable(") != NULL && strstr(g_a, "gc_GameObject)") != NULL);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "GAME = nil"), 0);
    CHECK_EQ(gs_lua_load(gs, g_a, (size_t)n, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(GAME:GetSpawnList() == 1)"), 0);
    gs_close(gs);
}

/* the island map screen's offers: the region's name and the mission's own
   objective list (GetObjectiveList) with reward kinds and text parameters */
TEST(offer_info_for_the_map)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SAVE, strlen(SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "RegionData.region5.name = 'Old Town'\n"
                                       "GAME.Missions[2].GetObjectiveList = function(m) local a = Objective('Main_Obj', 2)\n"
                                       "  local b = Objective('Bonus_Simple_Asset', 'Str_Power_Name', '', 1); b.category = 1; return { a, b } end"),
             0);
    GsOfferInfo o[8];
    int n = gs_campaign_offer_info(gs, 1, o, 8);
    CHECK_EQ(n, 2);
    int k = o[0].region == 5 ? 0 : 1;
    CHECK_EQ(strcmp(o[k].name, "Old Town"), 0);
    CHECK_EQ(o[k].nobj, 2);
    CHECK(strcmp(o[k].obj[1].text, "Bonus_Simple_Asset") == 0 && strcmp(o[k].obj[1].arg, "Str_Power_Name") == 0 && o[k].obj[1].category == 1);
    /* the region with stored objectives lists them */
    CHECK_EQ(o[1 - k].nobj, 1);
    gs_close(gs);
}

/* the hangar: storage, a stored weapon into a slot (the old one to storage,
   its powered slots' cores back), a pilot swap (max health by the Health
   skill), an upgrade of the second weapon */
TEST(hangar_equip_and_upgrade)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "W = { UpgradeCost = { 1, 2 } }; V = { UpgradeCost = { 2, 3 } }; W_A = {}\n"
                                       "SquadData.cores = 0\n"
                                       "SquadData.pawn0 = { type = 'M1', primary = 'W', primary_mod1 = { 1 }, primary_mod2 = { 0, 0 }, max_health = 3,\n"
                                       "  pilot = { id = 'P1', level = 1, skill1 = 0, skill2 = 1 } }\n"
                                       "SquadData.storage_3 = { weapon = 'V' }\n"
                                       "SquadData.storage_4 = { pilot = true, id = 'P2', level = 0, skill1 = 1, skill2 = 0 }"),
             0);
    GsStored st[8];
    CHECK_EQ(gs_campaign_storage(gs, st, 8), 2);
    CHECK(!st[0].pilot && strcmp(st[0].name, "V") == 0 && st[1].pilot && strcmp(st[1].name, "P2") == 0);
    CHECK_EQ(gs_campaign_equip(gs, 0, 0, 3, err, sizeof err), 0); /* V into weapon 1, W to storage */
    CHECK_EQ(num(gs, "SquadData.cores"), 0);                       /* W's powered slot: back to the mech's reactor */
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 1);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.pawn0.primary == 'V' and #SquadData.pawn0.primary_mod1 == 2 and SquadData.storage_3.weapon == 'W')"), 0);
    CHECK_EQ(gs_campaign_equip(gs, 0, 2, 4, err, sizeof err), 0); /* P2 (level 0) for P1 (level 1, Health) */
    CHECK_EQ(num(gs, "SquadData.pawn0.max_health"), 1);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.pawn0.pilot.id == 'P2' and SquadData.storage_4.id == 'P1')"), 0);
    CHECK_EQ(gs_campaign_equip(gs, 0, 1, 3, err, sizeof err), 0); /* W into weapon 2 */
    CHECK_EQ(gs_campaign_upgrade_slot(gs, 0, 1, 1, err, sizeof err), 0); /* W's A: the reactor's free core */
    CHECK_EQ(num(gs, "SquadData.cores"), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 0);
    GsSquadMech m[3];
    CHECK_EQ(gs_campaign_squad(gs, m, 3), 1);
    CHECK(strcmp(m[0].weapon[0], "V") == 0 && strcmp(m[0].weapon[1], "W_A") == 0);
    CHECK(gs_campaign_equip(gs, 0, 2, 3, err, sizeof err) != 0); /* storage_3 is not a pilot now */
    /* the page Customize: a name and colours of its own; the save keeps them */
    GsMechLook lk;
    CHECK_EQ(luaL_dostring(gs_lua(gs), "M1 = { ImageOffset = 5 }"), 0);
    CHECK_EQ(gs_campaign_look(gs, 0, &lk), 0);
    CHECK(strcmp(lk.type, "M1") == 0 && !lk.name[0] && lk.color == 5 && lk.own == 5);
    CHECK_EQ(gs_campaign_set_look(gs, 0, "Mech\xC3\xA9 \"1\"", -1), 0);
    CHECK_EQ(gs_campaign_set_look(gs, 0, NULL, 0), 0);
    CHECK_EQ(gs_campaign_look(gs, 0, &lk), 0);
    CHECK(strcmp(lk.name, "Mech\xC3\xA9 \"1\"") == 0 && lk.color == 0 && lk.own == 5);
    CHECK_EQ(gs_campaign_look(gs, 3, &lk), -1);
    CHECK_EQ(gs_campaign_look(gs, 0, &lk), 0);
    {
        static char text[60000];
        char first[80];
        int lossy = 0;
        long len = gs_campaign_save(gs, text, sizeof text, &lossy, first, sizeof first);
        CHECK(len > 0);
        CHECK_EQ(luaL_dostring(gs_lua(gs), "keep_look = SquadData.pawn0; SquadData.pawn0 = nil"), 0);
        CHECK_EQ(gs_campaign_look(gs, 0, &lk), -1);
        CHECK_EQ(gs_campaign_load(gs, text, (size_t)len, err, sizeof err), 0);
        CHECK_EQ(gs_campaign_look(gs, 0, &lk), 0);
        CHECK(strcmp(lk.name, "Mech\xC3\xA9 \"1\"") == 0 && lk.color == 0 && lk.own == 5);
    }
    /* a Vek mech of the Secret Squad keeps its pilot (Pilot_Survive_Death_Text) */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Pilot_VekT = { Skill = 'Survive_Death' }; vek_keep = SquadData.pawn0.pilot; SquadData.pawn0.pilot = { id = 'Pilot_VekT' }"), 0);
    CHECK(gs_campaign_equip(gs, 0, 2, 4, err, sizeof err) != 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.pawn0.pilot.id == 'Pilot_VekT'); SquadData.pawn0.pilot = vek_keep; Pilot_VekT = nil"), 0);
    /* the mech's own upgrades (slot 2): Health +2, Move +1, a core each */
    CHECK(gs_campaign_upgrade_slot(gs, 0, 2, 1, err, sizeof err) != 0); /* no core */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "SquadData.cores = 2"), 0);
    CHECK_EQ(gs_campaign_upgrade_slot(gs, 0, 2, 1, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.max_health"), 3);
    CHECK(gs_campaign_upgrade_slot(gs, 0, 2, 1, err, sizeof err) != 0); /* already on */
    CHECK_EQ(gs_campaign_upgrade_slot(gs, 0, 2, 2, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.cores"), 0);
    CHECK_EQ(gs_campaign_squad(gs, m, 3), 1);
    CHECK_EQ(m[0].max_health, 3);
    CHECK_EQ(m[0].move_bonus, 1);
    /* DONATE: a stored item, then an equipped weapon (its power back to
       the mech's reactor), then the pilot; 1 reputation each */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "SquadData.money = 0"), 0);
    CHECK_EQ(gs_campaign_donate(gs, 0, 0, 4, err, sizeof err), 0); /* storage_4: P1 */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.storage_4 == nil and SquadData.money == 1)"), 0);
    CHECK(gs_campaign_donate(gs, 0, 0, 4, err, sizeof err) != 0); /* gone */
    CHECK_EQ(gs_campaign_donate(gs, 0, 1, -1, err, sizeof err), 0); /* W, its A powered */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.pawn0.secondary == nil and SquadData.money == 2)"), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 1);
    CHECK(gs_campaign_donate(gs, 0, 1, -1, err, sizeof err) != 0); /* nothing there now */
    CHECK_EQ(gs_campaign_donate(gs, 0, 2, -1, err, sizeof err), 0); /* the pilot */
    /* the seat is the A.I. Unit's now; it gains no XP and is never stored */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.pawn0.pilot.id == 'Pilot_Artificial' and SquadData.money == 3)"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_campaign_pilot_xp(0, 30)"), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.pilot.exp"), 0);
    CHECK(gs_campaign_donate(gs, 0, 2, -1, err, sizeof err) != 0); /* the A.I. Unit is not donated or stored */
    for (int i = 3; i <= 6; i++) { /* no copy left in storage */
        char q[220];
        snprintf(q, sizeof q, "assert(not (SquadData.storage_%d and (SquadData.storage_%d.id == 'P2' or SquadData.storage_%d.weapon == 'W')))", i, i, i);
        CHECK_EQ(luaL_dostring(gs_lua(gs), q), 0);
    }
    gs_close(gs);
}

/* tester 2026-11-26: a weapon's own power (PowerCost), upgrades only on a
   powered weapon (the bot's saves: 0 of 289), cores taken back */
TEST(weapon_power_and_reassign)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "P = { UpgradeCost = { 1, 2 }, PowerCost = 1 }; P_A = {}; W = { UpgradeCost = { 1, 1 } }\n"
                                       "SquadData.cores = 3\n"
                                       "SquadData.pawn0 = { type = 'M1', primary = 'W', primary_mod1 = { 0 }, primary_mod2 = { 0 }, max_health = 3 }\n"
                                       "SquadData.storage_3 = { weapon = 'P' }"),
             0);
    CHECK_EQ(gs_campaign_equip(gs, 0, 1, 3, err, sizeof err), 0); /* P into weapon 2: unpowered */
    GsSquadMech m[3];
    CHECK_EQ(gs_campaign_squad(gs, m, 3), 1);
    CHECK(strcmp(m[0].weapon[1], "~P") == 0); /* unpowered: in its slot, marked, not usable */
    CHECK(gs_campaign_upgrade_slot(gs, 0, 1, 1, err, sizeof err) != 0); /* its A: power it first */
    CHECK(strstr(err, "power the weapon first") != NULL);
    CHECK_EQ(gs_campaign_upgrade_slot(gs, 0, 1, 0, err, sizeof err), 0); /* the weapon: 1 core */
    CHECK_EQ(gs_campaign_upgrade_slot(gs, 0, 1, 1, err, sizeof err), 0); /* then its A: 1 core */
    CHECK_EQ(num(gs, "SquadData.cores"), 1);
    CHECK_EQ(gs_campaign_squad(gs, m, 3), 1);
    CHECK(strcmp(m[0].weapon[1], "P_A") == 0);
    /* the weapon's cores back: its upgrade's too */
    CHECK_EQ(gs_campaign_unpower_slot(gs, 0, 1, 0, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.cores"), 1); /* the power stays in the mech's reactor */
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 2);
    CHECK(gs_campaign_unpower_slot(gs, 0, 1, 0, err, sizeof err) != 0); /* not on */
    /* an upgrade of a weapon that needs no power; then back */
    CHECK_EQ(gs_campaign_upgrade_slot(gs, 0, 0, 2, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 1); /* from the reactor, not the squad */
    CHECK_EQ(num(gs, "SquadData.cores"), 1);
    CHECK_EQ(gs_campaign_unpower_slot(gs, 0, 0, 2, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 2);
    /* Health +2 and back */
    CHECK_EQ(gs_campaign_upgrade_slot(gs, 0, 2, 1, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.max_health"), 5);
    CHECK_EQ(gs_campaign_unpower_slot(gs, 0, 2, 1, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.max_health"), 3);
    CHECK_EQ(num(gs, "SquadData.cores"), 1);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 2);
    /* INSTALL: a squad core into the reactor; UNDO: back; none left: refused */
    CHECK_EQ(gs_campaign_install_core(gs, 0, 0, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.cores"), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 3);
    CHECK(gs_campaign_install_core(gs, 0, 0, err, sizeof err) != 0);
    CHECK_EQ(gs_campaign_install_core(gs, 0, 1, err, sizeof err), 0);
    CHECK_EQ(num(gs, "SquadData.cores"), 1);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 2);
    CHECK(gs_campaign_install_core(gs, 1, 1, err, sizeof err) != 0); /* no mech 1 */
    /* the Random Squad's rolls */
    {
        static const char pool[6][48] = { "RollA", "RollB", "RollC", "RollD", "RollE", "RollF" };
        int at[3], twice = 0;
        CHECK_EQ(luaL_dostring(gs_lua(gs),
                               "RollA = {Class = 'Prime', SkillList = {'x'}} RollB = {Class = 'Prime', SkillList = {'x'}} "
                               "RollC = {Class = 'Brute', SkillList = {'x', 'y'}} RollD = {Class = 'Science', SkillList = {'x', 'y'}} "
                               "RollE = {Class = 'Ranged', SkillList = {'x'}} RollF = {Class = 'TechnoVek', SkillList = {'x'}}"), 0);
        for (uint32_t seed = 1; seed < 200; seed++) {
            CHECK_EQ(gs_campaign_roll(gs, pool, 6, 1, seed, at), 0);
            CHECK(at[0] != at[1] && at[0] != at[2] && at[1] != at[2]);
            CHECK(!((at[0] < 2) + (at[1] < 2) + (at[2] < 2) > 1));       /* one Prime at most */
            int two = (at[0] == 2 || at[0] == 3) + (at[1] == 2 || at[1] == 3) + (at[2] == 2 || at[2] == 3);
            CHECK(two < 2); /* 5 weapons */
            CHECK_EQ(gs_campaign_roll(gs, pool, 6, 0, seed, at), 0);
            twice += at[0] == at[1] || at[0] == at[2] || at[1] == at[2];
        }
        CHECK(twice > 40 && twice < 140); /* 4 in 9 expected: 88 */
        CHECK_EQ(gs_campaign_roll(gs, pool, 3, 1, 5, at), 0); /* two Primes only: three different ones */
        CHECK_EQ(at[0] + at[1] + at[2], 3);
        /* a Cyborg: every weapon of another class, the classless ones too */
        CHECK_EQ(luaL_dostring(gs_lua(gs),
                               "RollG = {Class = ''} RollH = {Class = 'TechnoVek'} assert(gc_class_penalty('RollG', 'RollF')) "
                               "assert(gc_class_penalty('RollA', 'RollF')) assert(not gc_class_penalty('RollH', 'RollF')) "
                               "assert(not gc_class_penalty('RollG', 'RollA'))"), 0);
    }
    /* the class penalty (TipText_MechClass; the bot's saves 1306 of 1306):
       a Brute weapon on a Prime mech: one more slot, _power_class true;
       a weapon of class Any or of the mech's class: none */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "M1 = { Class = 'Prime' }; B = { Class = 'Brute', PowerCost = 1 }; A = { Class = 'Any', PowerCost = 1 }\n"
                                       "PP = { Class = 'Prime' }\n"
                                       "SquadData.storage_4 = { weapon = 'B' }; SquadData.storage_5 = { weapon = 'A' }; SquadData.storage_6 = { weapon = 'PP' }"),
             0);
    CHECK_EQ(gs_campaign_equip(gs, 0, 1, 4, err, sizeof err), 0);
    CHECK_EQ(num(gs, "#SquadData.pawn0.secondary_power"), 2);
    CHECK_EQ(num(gs, "SquadData.pawn0.secondary_power_class and 1 or 0"), 1);
    CHECK_EQ(gs_campaign_equip(gs, 0, 1, 5, err, sizeof err), 0);
    CHECK_EQ(num(gs, "#SquadData.pawn0.secondary_power"), 1);
    CHECK_EQ(num(gs, "SquadData.pawn0.secondary_power_class and 1 or 0"), 0);
    CHECK_EQ(gs_campaign_equip(gs, 0, 1, 6, err, sizeof err), 0);
    CHECK_EQ(num(gs, "#SquadData.pawn0.secondary_power"), 0);
    gs_close(gs);
}

/* a weapon with Upgrades = 0 (A.C.I.D. Projector) has no upgrade slots; an old
   save's slots go and their cores come back */
TEST(weapon_without_upgrades)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "N = { Upgrades = 0, UpgradeCost = { 1, 2 } }; U = { Upgrades = 2, UpgradeCost = { 1, 2 } }\n"
                                       "SquadData.pawn0 = { type = 'M1', primary = 'N', primary_mod1 = { 1 }, primary_mod2 = { 1, 1 },\n"
                                       "  secondary = 'U', secondary_mod1 = { 1 }, secondary_mod2 = { 0, 0 }, max_health = 3 }\n"
                                       "gc_before = gc_reactor(SquadData.pawn0).iNormalPower; gc_campaign_fix_mods()"),
             0);
    CHECK_EQ(num(gs, "#SquadData.pawn0.primary_mod1 + #SquadData.pawn0.primary_mod2"), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower - gc_before"), 3);
    CHECK_EQ(num(gs, "#SquadData.pawn0.secondary_mod1 + #SquadData.pawn0.secondary_mod2"), 3); /* the other weapon: as before */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_campaign_fix_mods()"), 0); /* once only */
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower - gc_before"), 3);
    gs_close(gs);
}

/* a pilot's XP and level-ups (25, 50; the XP over kept; Health +2) */
TEST(pilot_xp_levels)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "SquadData.pawn0 = { type = 'M1', max_health = 3, pilot = { id = 'P', level = 0, exp = 20, skill1 = 0, skill2 = 1 } }\n"
                                       "gc_campaign_pilot_xp(0, 7)"),
             0);
    CHECK_EQ(num(gs, "SquadData.pawn0.pilot.level"), 1);
    CHECK_EQ(num(gs, "SquadData.pawn0.pilot.exp"), 2);
    CHECK_EQ(num(gs, "SquadData.pawn0.max_health"), 5); /* skill1 = 0: Health */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_campaign_pilot_xp(0, 60)"), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.pilot.level"), 2);
    CHECK_EQ(num(gs, "SquadData.pawn0.pilot.exp"), 12);
    CHECK_EQ(num(gs, "SquadData.pawn0.max_health"), 5); /* skill2 = 1: Move */
    gs_close(gs);
}

/* the Advanced Edition's skills in the campaign: the roll, Skilled, Popular Hero */
TEST(new_pilot_skills)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "Pilot_T = { Blacklist = { 'Health', 'Skilled' } }\n"
                           "local function roll(id) local seen = {} for i = 1, 600 do local a, b = gc_roll_skills(id)\n"
                           "  assert(a ~= b); seen[a] = true; seen[b] = true end local n, top = 0, 0\n"
                           "  for k in pairs(seen) do n = n + 1; if k > top then top = k end end return n, top, seen end\n"
                           "GameData.new_abilities = 0\n"
                           "local n, top = roll('Pilot_None'); assert(n == 4 and top == 3)\n"
                           "n, top = roll('Pilot_T'); assert(n == 3 and top == 3)\n"
                           "GameData.new_abilities = 1\n"
                           "n, top = roll('Pilot_None'); assert(n == 14 and top == 13)\n"
                           "local seen; n, top, seen = roll('Pilot_T'); assert(n == 12 and not seen[0] and not seen[8])\n"
                           "SquadData.pawn0 = { type = 'M1', max_health = 3, pilot = { id = 'P', level = 0, exp = 20, skill1 = 8, skill2 = 6 } }\n"
                           "gc_campaign_pilot_xp(0, 7); assert(SquadData.pawn0.max_health == 5 and gc_pilot_move(SquadData.pawn0.pilot) == 1)\n"
                           "assert(gc_donate_value(0, 2, -1) == 1)\n" /* level 1: Popular Hero not yet */
                           "SquadData.pawn0.pilot.level = 2; assert(gc_donate_value(0, 2, -1) == 4 and gc_donate_value(0, 0, -1) == 1)\n"
                           "gc_battle_skills(); assert(gc_skills[0][8] and gc_skills[0][6] and not gc_skills[0][0])\n"
                           "local m = SquadData.money; assert(gc_campaign_donate(0, 2, -1) == true and SquadData.money == m + 4)\n"
                           "assert(SquadData.pawn0.max_health == 3)"),
             0);
    if (lua_isstring(gs_lua(gs), -1))
        fprintf(stderr, "%s\n", lua_tostring(gs_lua(gs), -1));
    gs_close(gs);
}

/* the Reactor skill (3): +1 bonus power at its level-up (saves: 576 of
   577), used before the squad's cores, back to the bonus when unpowered,
   gone with its pilot */
/* excess power goes to GameData.overflow; grid defense = 15 + overflow + 3
   per Grid pilot (saves and HUD pictures, 2026-12-08: 216 of 221) */
TEST(overflow_raises_grid_defense)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "GameData.network = 6; GameData.networkMax = 7; GameData.overflow = 0\n"
                                       "gc_add_power(GameData, 3)"),
             0);
    CHECK_EQ(num(gs, "GameData.network"), 7);
    CHECK_EQ(num(gs, "GameData.overflow"), 4); /* 2 % a point */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_t = {} for k = 1, 22 do gc_add_power(GameData, 1) gc_t[k] = GameData.overflow end"), 0);
    int o = 4;
    for (int k = 1; k <= 22; k++) { /* 6 8 10 11 ... 25, and the core's rule says the same */
        char code[24];
        snprintf(code, sizeof code, "gc_t[%d]", k);
        o = gc_overflow_add(o, 1);
        CHECK_EQ(num(gs, code), o);
    }
    CHECK_EQ(o, 25);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "GameData.overflow = 4"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "SquadData.pawn0 = { type = 'M1', pilot = { id = 'P', level = 1, skill1 = 2, skill2 = 0 } }\n"
                                       "SquadData.pawn1 = { type = 'M2', pilot = { id = 'Q', level = 1, skill1 = 0, skill2 = 2 } }\n"
                                       "SquadData.pawn2 = nil"),
             0);
    CHECK_EQ(num(gs, "gc_grid_defense()"), 15 + 4 + 3); /* Q's Grid is skill2: only from level 2 */
    gs_close(gs);
}

/* a weapon pod pays its weapon: getWeaponDrop asks Game:IsMechClass, and the
   campaign's screens have no Game (2026-12-09: only the core was paid) */
TEST(weapon_pod_pays_its_weapon)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Game = nil; PodMech = { Class = 'Prime' }\n"
                                       "SquadData.pawn0 = { type = 'PodMech' }; SquadData.cores = 0\n"
                                       "function getWeaponDrop(pod) return Game:IsMechClass('Prime') and 'W_Own' or 'W_Other' end\n"
                                       "RegionData.podRewards = { CreateEffect({ cores = 1, weapon = 'random' }) }\n"
                                       "gc_note = gc_campaign_pod_end(0, 1)"),
             0);
    CHECK_EQ(num(gs, "SquadData.cores"), 1);
    CHECK_EQ(num(gs, "gc_note:find('W_Own') and 1 or 0"), 1);
    CHECK_EQ(num(gs, "Game == nil and 1 or 0"), 1); /* restored */
    gs_close(gs);
}

/* pilots in use leave the pilot deck before a draw (1281 of 1281 in the saves) */
TEST(pilot_deck_skips_pilots_in_use)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "GAME = GAME or {}; GAME.PilotDeck = { 'Pilot_A', 'Pilot_B', 'Pilot_C' }\n"
                                       "SquadData.pawn0 = { type = 'M', pilot = { id = 'Pilot_A' } }\n"
                                       "SquadData.storage_3 = { pilot = true, id = 'Pilot_C' }\n"
                                       "gc_prune_pilot_deck()"),
             0);
    CHECK_EQ(num(gs, "#GAME.PilotDeck"), 1);
    CHECK_EQ(num(gs, "GAME.PilotDeck[1] == 'Pilot_B' and 1 or 0"), 1);
    gs_close(gs);
}

TEST(pilot_reactor_bonus)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "SquadData.cores = 0\n"
                                       "SquadData.pawn0 = { type = 'M1', max_health = 3, healthPower = { 0 }, movePower = { 0 },\n"
                                       "  pilot = { id = 'P', level = 0, exp = 20, skill1 = 3, skill2 = 1 } }\n"
                                       "gc_campaign_pilot_xp(0, 7)"),
             0);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iBonusPower"), 1);
    CHECK_EQ(num(gs, "SquadData.pawn0.max_health"), 3);
    CHECK_EQ(num(gs, "gc_campaign_upgrade_slot(0, 2, 2) == true and 1 or 0"), 1); /* Move from the bonus */
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iBonusPower"), 0);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iUsedBonus"), 1);
    CHECK_EQ(num(gs, "gc_campaign_unpower_slot(0, 2, 2) == true and 1 or 0"), 1);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iBonusPower"), 1);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 0);
    gs_close(gs);
}

/* a pilot's ability needs its reactor power (pilots.lua PowerCost) */
TEST(pilot_ability_power)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "Pilot_T2 = { Skill = 'Double_Shot', PowerCost = 2 }; Pilot_T0 = { Skill = 'Armored', PowerCost = 0 }\n"
                                       "Pilot_Rock = { Skill = 'Rock_Skill' }; Pilot_Zoltan = { Skill = 'Zoltan_Skill' }; M1 = { Health = 3 }\n"
                                       "SquadData.cores = 0\n"
                                       "SquadData.pawn0 = { type = 'M1', max_health = 5, healthPower = { 1 }, reactor = { iNormalPower = 1 },\n"
                                       "  pilot = { id = 'Pilot_T2', level = 0, exp = 0 } }\n"
                                       "SquadData.storage_3 = { pilot = true, id = 'Pilot_T0' }"),
             0);
    CHECK_EQ(num(gs, "gc_pilot_skill_of(0) == '' and 1 or 0"), 1);
    CHECK_EQ(num(gs, "gc_campaign_upgrade_slot(0, 3, 0) == true and 1 or 0"), 0); /* 1 power, 2 needed */
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 1);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "SquadData.pawn0.reactor.iNormalPower = 3"), 0);
    CHECK_EQ(num(gs, "gc_campaign_upgrade_slot(0, 3, 0) == true and 1 or 0"), 1);
    CHECK_EQ(num(gs, "gc_pilot_skill_of(0) == 'Double_Shot' and 1 or 0"), 1);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 1);
    CHECK_EQ(num(gs, "gc_campaign_unpower_slot(0, 3, 0) == true and 1 or 0"), 1);
    CHECK_EQ(num(gs, "gc_pilot_skill_of(0) == '' and 1 or 0"), 1);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 3);
    /* the pilot leaves: its power stays in the mech */
    CHECK_EQ(num(gs, "gc_campaign_upgrade_slot(0, 3, 0) == true and 1 or 0"), 1);
    CHECK_EQ(num(gs, "gc_campaign_equip(0, 2, 3) == true and 1 or 0"), 1);
    CHECK_EQ(num(gs, "SquadData.pawn0.reactor.iNormalPower"), 3);
    CHECK_EQ(num(gs, "gc_pilot_skill_of(0) == 'Armored' and 1 or 0"), 1); /* needs none */
    /* Rock +3 health, Zoltan 1 */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "SquadData.pawn0.pilot = { id = 'Pilot_Rock', level = 0 }"), 0);
    CHECK_EQ(num(gs, "gc_campaign_squad()[1][4]"), 8);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "SquadData.pawn0.pilot = { id = 'Pilot_Zoltan', level = 0 }; SquadData.pawn0.max_health = 1"), 0);
    CHECK_EQ(num(gs, "gc_campaign_squad()[1][4]"), 1);
    CHECK_EQ(num(gs, "gc_campaign_equip(0, 2, -1) == true and 1 or 0"), 1);
    CHECK_EQ(num(gs, "gc_campaign_squad()[1][4]"), 5); /* 3 and the Health upgrade */
    gs_close(gs);
}

/* the squad choice: the game's getStartingSquad (a stand-in here) */
TEST(new_game_with_a_squad)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function startNewGame() GAME = { Missions = {}, Enemies = {} } end\n"
                                       "MA = { SkillList = { 'W1', 'W2' }, Health = 4 }; MB = { SkillList = { 'W3' } }; MC = { SkillList = { 'W4' } }\n"
                                       "function getStartingSquad(i) if i == 2 then return { 'Squad_X', nil, 'MA', nil, nil, 'MB', nil, nil, 'MC' } end\n"
                                       "  return { 'Squad_D', nil, 'PunchMech', nil, nil, 'TankMech', nil, nil, 'ArtiMech' } end"),
             0);
    GsSquadChoice q[8];
    CHECK_EQ(gs_campaign_squads(gs, q, 8), 8);
    CHECK(q[2].index == 2 && strcmp(q[2].name, "Squad_X") == 0 && strcmp(q[2].type[0], "MA") == 0);
    CHECK_EQ(gs_campaign_new_game_squad(gs, 5, 2, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.pawn0.type == 'MA' and SquadData.pawn0.secondary == 'W2' and SquadData.pawn0.max_health == 4)\n"
                                       "assert(SquadData.pawn2.type == 'MC' and SquadData.gc_squad == 'Squad_X')"),
             0);
    gs_close(gs);
}

/* time pods (PD): the island start gives getPodList's rewards (kept as a
   copy) to as many of its first four missions, never to the boss; a kept pod
   pays every part */
TEST(time_pods)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "RegionData.island0 = { corporation = 'Corp_A', secured = false }\n"
                                       "function createIncidents(c, i) GAME.Missions = {} for k = 1, 8 do GAME.Missions[k] = { ID = c .. k } end end\n"
                                       "local n = 0; function getWeaponDrop() n = n + 1; return 'W' .. n end\n"
                                       "function getPilotDrop() return 'Pilot_X' end\n"
                                       "function getPodList() pods = { CreateEffect({ cores = 1, weapon = 'random' }) }; return pods end"),
             0);
    CHECK_EQ(gs_campaign_start_island(gs, 0, err, sizeof err), 0);
    CHECK_EQ(num(gs, "#RegionData.podRewards"), 1);
    CHECK_EQ(num(gs, "rawget(_G, 'pods') == nil and 1 or 0"), 1);
    CHECK_EQ(luaL_dostring(gs_lua(gs), /* four missions in any order of regions: one has the pod; the boss none */
                                       "local n, hq = 0, RegionData.gc_empty_region\n"
                                       "local pods = 0; for k = 1, 4 do pods = pods + RegionData.gc_pod_at[k] end; assert(pods == 1)\n"
                                       "for i = 7, 0, -1 do if i ~= hq and n < 4 then\n"
                                       "  assert(gc_campaign_has_pod(i) == gc_campaign_has_pod(i))\n"
                                       "  assert(gc_campaign_has_pod(i) == (RegionData.gc_pod_at[n + 1] == 1))\n"
                                       "  if gc_campaign_has_pod(i) then gc_t_r = i end\n"
                                       "  RegionData['region' .. i].state = 2; n = n + 1 end end\n"
                                       "RegionData['region' .. hq].gc_boss = true; assert(not gc_campaign_has_pod(hq))\n"
                                       /* an older save's island, 2 missions done, 2 pods left: both of the next */
                                       "RegionData.gc_pod_at = nil; local R, P = RegionData, RegionData.podRewards\n"
                                       "RegionData.podRewards = { 1, 2 }; gc_pod_plan(2)\n"
                                       "assert(table.concat(RegionData.gc_pod_at) == '0011'); RegionData.podRewards = P\n"
                                       "SquadData.cores = 0; gc_t_note = gc_campaign_pod_end(gc_t_r, 1)"),
             0);
    CHECK_EQ(num(gs, "SquadData.cores"), 1);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(gc_t_note:find('weapon W') and #RegionData.podRewards == 0)"), 0);
    gs_close(gs);
}

/* SO: the strange pod pays one of the three alien pilots and a core; an
   object not used, or its pod lost, pays nothing; once a game */
TEST(strange_pod_pays_an_alien)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(gs_campaign_load(gs, SHOP_SAVE, strlen(SHOP_SAVE), err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs),
                           "RegionData.sector = 0; assert(not gc_campaign_secret_due())\n"
                           "RegionData.sector = 1; assert(gc_campaign_secret_due())\n"
                           "gc_live_mission = { BlockSecret = true }; assert(not gc_campaign_secret_due())\n"
                           "gc_live_mission = nil\n"
                           "RegionData.region0 = RegionData.region0 or {}\n"
                           "local function n(e) local k = 0 for i = 0, 40 do local s = SquadData['storage_' .. i]\n"
                           "  if type(s) == 'table' and type(s.id) == 'string' and (not e or s.id == e) then k = k + 1 end end return k end\n"
                           "local had, seen = n(), {}\n"
                           "SquadData.cores = 0\n"
                           "assert(gc_campaign_pod_end(0, 0, 1) == '' and SquadData.cores == 0 and n() == had)\n"
                           "assert(not gc_campaign_secret_due())\n"
                           "assert(gc_campaign_pod_end(0, 0, 3) == '' and SquadData.cores == 0 and n() == had)\n"
                           "for k = 1, 60 do SquadData.cores = 0\n"
                           "  local t = gc_campaign_pod_end(0, 1, 3); assert(SquadData.cores == 1, t)\n"
                           "  local p = t:match('pilot (Pilot_%w+)'); assert(p, t); seen[p] = (seen[p] or 0) + 1\n"
                           "  for i = 0, 40 do local s = SquadData['storage_' .. i] if type(s) == 'table' and s.id == p then SquadData['storage_' .. i] = nil end end end\n"
                           "assert(seen.Pilot_Zoltan > 5 and seen.Pilot_Mantis > 5 and seen.Pilot_Rock > 5)\n"
                           "assert(seen.Pilot_Zoltan + seen.Pilot_Mantis + seen.Pilot_Rock == 60)"),
             0);
    if (lua_gettop(gs_lua(gs)) > 0 && lua_isstring(gs_lua(gs), -1))
        fprintf(stderr, "%s\n", lua_tostring(gs_lua(gs), -1));
    gs_close(gs);
}

/* the script's draws:
   two seeds draw differently; a save and a load go on with the same draws */
TEST(campaign_draws_follow_the_save)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    static char buf[1 << 16];
    int lossy = 0;
    char first[80] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function startNewGame() GAME = { Missions = {}, Enemies = {} } end"), 0);
    CHECK_EQ(gs_campaign_new_game(gs, 11, err, sizeof err), 0);
    int a = num(gs, "random_int(1000000)");
    CHECK_EQ(gs_campaign_new_game(gs, 12, err, sizeof err), 0);
    int b = num(gs, "random_int(1000000)");
    CHECK(a != b);
    long n = gs_campaign_save(gs, buf, sizeof buf, &lossy, first, sizeof first);
    CHECK(n > 0);
    int next = num(gs, "random_int(1000000)");
    CHECK_EQ(num(gs, "random_int(1000000) >= 0 and 1 or 0"), 1); /* the generator moved on */
    CHECK_EQ(gs_campaign_load(gs, buf, (size_t)n, err, sizeof err), 0);
    CHECK_EQ(num(gs, "random_int(1000000)"), next);
    /* B in the head office: the text from before the island
       was chosen; the same island again is the same island */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function createIncidents(corp, i) gc_drawn = i * 1000000 + random_int(1000000) end"), 0);
    n = gs_campaign_save(gs, buf, sizeof buf, &lossy, first, sizeof first);
    int ok = gs_campaign_start_island(gs, 2, err, sizeof err);
    int was = num(gs, "random_int(1000000)");
    CHECK_EQ(gs_campaign_load(gs, buf, (size_t)n, err, sizeof err), 0);
    CHECK_EQ(num(gs, "RegionData.island or -1"), -1);
    gs_campaign_start_island(gs, 1, err, sizeof err);
    CHECK_EQ(gs_campaign_load(gs, buf, (size_t)n, err, sizeof err), 0);
    CHECK_EQ(gs_campaign_start_island(gs, 2, err, sizeof err), ok);
    CHECK_EQ(num(gs, "random_int(1000000)"), was);
    gs_close(gs);
}

static void new_game_first_pilot(void);
static void new_game_custom_types(void);
int main(void)
{
    RUN(load_save_offers);
    RUN(load_game_extras_taken_back);
    RUN(mission_pays_by_category);
    RUN(goals_pay_a_region_without_objectives);
    RUN(island_map_after_missions);
    RUN(shop_and_reward);
    RUN(shop_undo_all);
    RUN(island_end_and_next_island);
    RUN(new_game_start_values);
    RUN(unlocked_island_at_the_start);
    RUN(difficulty_in_the_campaign);
    RUN(advanced_content_in_the_campaign);
    RUN(squad_and_upgrades);
    RUN(networked_armor);
    RUN(island_end_auto);
    RUN(session_keeps_game_class);
    RUN(offer_info_for_the_map);
    RUN(hangar_equip_and_upgrade);
    RUN(weapon_power_and_reassign);
    RUN(weapon_without_upgrades);
    RUN(pilot_xp_levels);
    RUN(new_pilot_skills);
    RUN(pilot_reactor_bonus);
    RUN(pilot_ability_power);
    RUN(new_game_with_a_squad);
    RUN(time_pods);
    RUN(strange_pod_pays_an_alien);
    RUN(campaign_draws_follow_the_save);
    RUN(new_game_first_pilot);
    RUN(new_game_custom_types);
    RUN(overflow_raises_grid_defense);
    RUN(weapon_pod_pays_its_weapon);
    RUN(pilot_deck_skips_pilots_in_use);
    return test_report();
}

/* the squad screen's Time Traveler: gc_first_pilot is the
   first mech's pilot; unset: Pilot_Original */
TEST(new_game_first_pilot)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function startNewGame() GAME = { Missions = {}, Enemies = {} } end"), 0);
    CHECK_EQ(gs_campaign_new_game(gs, 42, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.pawn0.pilot.id == 'Pilot_Original')"), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_first_pilot = 'Pilot_Test'"), 0);
    CHECK_EQ(gs_campaign_new_game(gs, 42, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.pawn0.pilot.id == 'Pilot_Test')"), 0);
    /* in the third mech: the other two keep their order */
    CHECK_EQ(luaL_dostring(gs_lua(gs), "gc_t_a, gc_t_b = SquadData.pawn1.pilot.id, SquadData.pawn2.pilot.id; gc_first_mech = 3"), 0);
    CHECK_EQ(gs_campaign_new_game(gs, 42, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.pawn2.pilot.id == 'Pilot_Test' and SquadData.pawn0.pilot.id == gc_t_a and SquadData.pawn1.pilot.id == gc_t_b)"), 0);
    gs_close(gs);
}

/* Random / Custom Squad: gc_custom_types are the mechs */
TEST(new_game_custom_types)
{
    GsScript *gs = open_lua();
    char err[200] = "";
    CHECK_EQ(luaL_dostring(gs_lua(gs), "function startNewGame() GAME = { Missions = {}, Enemies = {} } end\n"
                                       "gc_custom_types = { 'TankMech', 'ArtiMech', 'PunchMech' }"), 0);
    CHECK_EQ(gs_campaign_new_game(gs, 42, err, sizeof err), 0);
    CHECK_EQ(luaL_dostring(gs_lua(gs), "assert(SquadData.pawn0.type == 'TankMech' and SquadData.pawn2.type == 'PunchMech' and SquadData.gc_squad == '')"), 0);
    gs_close(gs);
}
