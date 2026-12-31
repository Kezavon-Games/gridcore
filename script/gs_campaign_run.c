/* gridcore_campaign_run [--api FILE] [--seed N] GAME_DIR SAVE|new: the campaign
 * loop on PC (M2), headless. From the save's campaign: while the island map
 * offers a region, take the first offer, start its battle from the
 * campaign's own mission (gs_fresh_start with its mission key), end turns
 * with no player action until the mission is over (our enemy phase), read
 * the mission's goals (gs_mission_goals), pay them into the campaign and mark
 * the region done (gs_campaign_pay_goals). SAVE "new": a new campaign
 * (gs_campaign_new_game) from the first island. Prints one line per mission and
 * the campaign's reputation, grid power and cores after each.
 *
 * --keep-going: a grid at 0 does not end the battle (as the M1 sweep's
 * --keep-going): play on to the turn limit, and the next battle starts with
 * at least 1 grid power (marked "kept going" in the line). A test mode for
 * the loop, not the game's rule (the game is over at 0).
 *
 * --player: our simple player (gs_player.h) plays each player turn;
 * without it the player does nothing.
 *
 * --content N: the Advanced Content switches of a new campaign (15: all).
 *
 * Without --player the player does nothing (no player AI): this checks that the loop's
 * pieces run on the game's scripts, not how well it plays. The save is the
 * user's data: the tool writes nothing. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gs_battle.h"
#include "gs_campaign.h"
#include "gs_engine.h"
#include "gs_fresh.h"
#include "gs_internal.h"
#include "gs_play.h"
#include "gs_player.h"
#include "gs_script.h"
#include "lauxlib.h"
#include "lua.h"

/* a script that failed to load (the run goes on: the game also loads the rest) */
static void load_error(const char *file, const char *error, void *ctx)
{
    (void)ctx;
    if (error)
        printf("script %s: %s\n", file, error);
}

static char *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    if (b) {
        b[n] = '\0';
        *len = (size_t)n;
    }
    return b;
}

static int lua_num(GsScript *gs, const char *expr, int def)
{
    lua_State *L = gs_lua(gs);
    char code[700];
    snprintf(code, sizeof code, "return %s", expr);
    int v = def;
    if (luaL_dostring(L, code) == 0) {
        if (lua_isnumber(L, -1))
            v = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
    } else
        lua_pop(L, 1);
    return v;
}

/* the island's tile set from its corporation (gs_campaign_check.c) */
static const char *island_tiles(GsScript *gs)
{
    static const char *const corp[4][2] = { { "Corp_Grass", "grass" }, { "Corp_Desert", "sand" },
                                             { "Corp_Snow", "snow" }, { "Corp_Factory", "acid" } };
    lua_State *L = gs_lua(gs);
    const char *tiles = NULL;
    luaL_dostring(L, "local R = RegionData; local i = R and R['island' .. tostring(R.island)]; return i and i.corporation");
    const char *c = lua_tostring(L, -1);
    for (int j = 0; j < 4 && c; j++)
        if (strcmp(c, corp[j][0]) == 0)
            tiles = corp[j][1];
    lua_pop(L, 1);
    return tiles;
}

/* end turns until the mission is over (its turn limit) or the grid is down:
   0 mission over, 1 kept going at grid 0 to the turn limit, 2 grid down or
   no end, -1 an error (err) */
/* the squad's mechs (the campaign's SquadData pawns) for a battle start */
static GsSquadMech g_sq[3];
static const char *g_types[3] = { "PunchMech", "TankMech", "ArtiMech" };
static void squad_types(GsScript *gs)
{
    int n = gs_campaign_squad(gs, g_sq, 3);
    for (int k = 0; k < 3; k++)
        g_types[k] = k < n ? g_sq[k].type : (const char *[]){ "PunchMech", "TankMech", "ArtiMech" }[k];
    for (int k = n < 0 ? 0 : n; k < 3; k++)
        g_sq[k].type[0] = '\0';
}

/* the squad's weapons (upgrades included) into the battle's equipment */
static void equip_squad(GsBattle *b)
{
    { /* the squad's powered weapons for the passives' rules; GRIDCORE_PASSIVES
         ("Passive_AutoShields Passive_Psions"): more of them, for tests */
        const char *pw[16];
        static char more[400];
        int nsq = 0;
        while (nsq < 3 && g_sq[nsq].type[0])
            nsq++;
        int np = gs_campaign_powered(g_sq, nsq, pw, 6);
        snprintf(more, sizeof more, "%s", getenv("GRIDCORE_PASSIVES") ? getenv("GRIDCORE_PASSIVES") : "");
        for (char *t = strtok(more, " "); t && np < 16; t = strtok(NULL, " "))
            pw[np++] = t;
        gs_set_squad(b->gs, pw, np);
        gs_squad_rules(b->gs, &b->st);
    }
    luaL_dostring(gs_lua(b->gs), "gc_battle_skills()"); /* the pilots' level skills */
    gs_squad_rules(b->gs, &b->st);
    for (int k = 0; k < 3 && b->nequip < GS_BATTLE_EQUIP_MAX; k++) {
        if (!g_sq[k].type[0])
            continue;
        char code[96];
        snprintf(code, sizeof code, "gc_move_bonus = gc_move_bonus or {}; gc_move_bonus[%d] = %d", k, g_sq[k].move_bonus);
        luaL_dostring(gs_lua(b->gs), code);
        GcPawn *m = gc_pawn_find(&b->st, k);
        if (m && g_sq[k].max_health > 0) /* mechs start the battle repaired, at the squad's max health */
            m->health = m->max_health = (int16_t)g_sq[k].max_health;
        b->equip[b->nequip].id = k;
        snprintf(b->equip[b->nequip].w[0], GS_NAME_LEN, "%s", g_sq[k].weapon[0]);
        snprintf(b->equip[b->nequip].w[1], GS_NAME_LEN, "%s", g_sq[k].weapon[1]);
        b->nequip++;
    }
}

static int g_player; /* --player */
static long g_evals;

static int end_turns(GsBattle *b, int keep_going, int *turns, int *decisions, char *err, size_t cap)
{
    while ((b->over == GS_BATTLE_RUNNING || (keep_going && b->over == GS_BATTLE_GRID_DOWN && !b->limit_reached)) &&
           *turns < 12) {
        if (g_player && b->over == GS_BATTLE_RUNNING) {
            GsPlayerLog pl;
            if (gs_player_turn(b, &pl, err, cap) < 0)
                return -1;
            g_evals += pl.evals;
        }
        int d = gs_battle_enemy_phase(b, NULL, NULL, NULL, err, cap);
        if (d < 0)
            return -1;
        *decisions += d;
        (*turns)++;
    }
    if (keep_going && b->over == GS_BATTLE_GRID_DOWN && b->limit_reached)
        return 1;
    return b->over == GS_BATTLE_MISSION_OVER ? 0 : 2;
}

/* the final battle: Mission_Final on the volcano, then each NextPhase
   (the game's GameObject:CreateNextPhase: Mission_Final_Cave) */
static int final_battle(GsScript *gs, int keep_going, unsigned seed, char *err, size_t cap)
{
    char cls[48] = "Mission_Final";
    int kept = 0;
    for (int phase = 0; phase < 4 && cls[0]; phase++) {
        static GsBattle b;
        memset(&b, 0, sizeof b);
        int power = lua_num(gs, "GameData.network", 7);
        int sector = lua_num(gs, "RegionData.sector", 3) + 1; /* as the viewer: 3 after two islands, 4 at most */
        GsFreshSetup su = { cls, NULL, "", sector > 4 ? 4 : sector, power > 0 ? power : 1, seed + 100u + (unsigned)phase,
                            { g_types[0], g_types[1], g_types[2] }, "volcano", NULL, 0 };
        GsFreshInfo info;
        if (gs_fresh_start(gs, &b, &su, &info, err, cap) != 0)
            return -1;
        equip_squad(&b);
        if (getenv("GRIDCORE_FINAL_DEBUG")) {
            int bld = 0, bhp = 0;
            for (int i = 0; i < b.st.width * b.st.height; i++)
                if (b.st.tiles[i].flags & GC_TILE_BUILDING) {
                    bld++;
                    bhp += b.st.tiles[i].health;
                }
            printf("  %s start: grid power %d, %d buildings (%d health), %d units, turn limit %d\n", cls, b.st.power, bld, bhp,
                   b.st.pawn_count, b.turn_limit);
            for (int i = 0; i < b.st.pawn_count; i++)
                printf("    %s team %d hp %d at %d,%d\n", b.st.pawns[i].type, b.st.pawns[i].team, b.st.pawns[i].health,
                       b.st.pawns[i].pos.x, b.st.pawns[i].pos.y);
        }
        int turns = 0, decisions = 0;
        int how = end_turns(&b, keep_going, &turns, &decisions, err, cap);
        printf("final %s: map %s, %d turns, %d enemy decisions, %s\n", cls, info.map, turns, decisions,
               how == 0 ? "won" : how == 1 ? "kept going at grid 0" : how == 2 ? "GRID DOWN (game over)" : "error");
        if (how < 0 || how == 2) {
            gs_battle_close(&b);
            return how < 0 ? -1 : 1;
        }
        kept |= how == 1;
        lua_State *L = gs_lua(gs);
        luaL_dostring(L, "return type(gc_live_mission) == 'table' and gc_live_mission.NextPhase or ''");
        snprintf(cls, sizeof cls, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 1);
        gs_battle_close(&b);
    }
    return kept ? 2 : 0;
}

int main(int argc, char **argv)
{
    const char *api_path = NULL;
    unsigned seed = 1;
    int keep_going = 0, squad = 0, content = 0, islands = 4; /* --islands N: the final battle after N secured islands */
    while (argc > 2 && (strcmp(argv[1], "--keep-going") == 0 || strcmp(argv[1], "--player") == 0)) {
        if (strcmp(argv[1], "--player") == 0)
            g_player = 1;
        else
            keep_going = 1;
        argv++;
        argc--;
    }
    while (argc > 2 && (strcmp(argv[1], "--api") == 0 || strcmp(argv[1], "--seed") == 0 || strcmp(argv[1], "--squad") == 0 || strcmp(argv[1], "--content") == 0 || strcmp(argv[1], "--islands") == 0)) {
        if (strcmp(argv[1], "--islands") == 0)
            islands = atoi(argv[2]);
        else if (strcmp(argv[1], "--content") == 0) /* the Advanced Content switches, GS_CONTENT_* (15: all) */
            content = atoi(argv[2]);
        else if (strcmp(argv[1], "--api") == 0)
            api_path = argv[2];
        else if (strcmp(argv[1], "--squad") == 0)
            squad = atoi(argv[2]);
        else
            seed = (unsigned)strtoul(argv[2], NULL, 10);
        argv += 2;
        argc -= 2;
    }
    if (getenv("GRIDCORE_PLAYER_W")) { /* "60 6 8 20 5 12 0" */
        double w[7] = { 60, 6, 8, 20, 5, 12, 0 };
        sscanf(getenv("GRIDCORE_PLAYER_W"), "%lf %lf %lf %lf %lf %lf %lf", &w[0], &w[1], &w[2], &w[3], &w[4], &w[5], &w[6]);
        gs_player_set_weights(w);
    }
    if (getenv("GRIDCORE_PLAYER_DEPTH")) /* "2 4": depth, width */
    {
        int d = 1, w = 4;
        sscanf(getenv("GRIDCORE_PLAYER_DEPTH"), "%d %d", &d, &w);
        gs_player_set_depth(d, w);
    }
    if (getenv("GRIDCORE_PLAYER_THREAT"))
        gs_player_set_threat(atof(getenv("GRIDCORE_PLAYER_THREAT")));
    if (argc != 3) {
        fprintf(stderr, "usage: %s [--api FILE] [--seed N] GAME_DIR SAVE\n", argv[0]);
        return 2;
    }
    size_t alen = 0, len = 0;
    int new_game = strcmp(argv[2], "new") == 0;
    char *api = api_path ? read_all(api_path, &alen) : NULL, *text = new_game ? calloc(1, 1) : read_all(argv[2], &len);
    char err[300] = "";
    if (!text) {
        fprintf(stderr, "cannot read %s\n", argv[2]);
        return 2;
    }
    GsScript *gs = gs_open(argv[1]);
    gs_install_engine(gs, &gs_engine_measured);
    if (api && gs_load_api(gs, api, alen, err, sizeof err) < 0)
        printf("api: %s\n", err);
    static const char *const skip[] = { "scripts/modloader.lua" };
    gs_set_skip(gs, skip, 1);
    gs_load_game(gs, load_error, NULL);
    gs_seed_random(gs, seed);
    gs_set_content(gs, content);
    if (gs_play_init(gs, err, sizeof err) != 0 ||
        (new_game ? gs_campaign_new_game_squad(gs, (int)seed, squad, err, sizeof err) != 0 || gs_campaign_start_island(gs, 0, err, sizeof err) != 0
                  : gs_campaign_load(gs, text, len, err, sizeof err) != 0) ||
        gs_fresh_init(gs, err, sizeof err) != 0) {
        printf("load error: %s\n", err);
        return 1;
    }
    squad_types(gs);
    printf("squad: %s (%s), %s (%s), %s (%s)\n", g_types[0], g_sq[0].weapon[0], g_types[1], g_sq[1].weapon[0], g_types[2],
           g_sq[2].weapon[0]);
    luaL_dostring(gs_lua(gs), "local t = {} for k = 0, 2 do local p = SquadData['pawn' .. k] t[#t + 1] = p and p.pilot and p.pilot.id or '-' end print('pilots: ' .. table.concat(t, ', '))");
    printf("start: reputation %d, grid power %d, cores %d\n", lua_num(gs, "SquadData.money", -1),
           lua_num(gs, "GameData.network", -1), lua_num(gs, "SquadData.cores", -1));
    int played = 0, failed = 0;
    for (int round = 0; round < 40; round++) {
        GsOffer o[GS_REGIONS];
        int no = gs_campaign_offers(gs, o, GS_REGIONS);
        if (no <= 0)
            break;
        static GsBattle b;
        memset(&b, 0, sizeof b);
        int power = lua_num(gs, "GameData.network", 7), kept = 0;
        if (power < 1) { /* 0 would mean "7" to gs_fresh_start */
            if (!keep_going) {
                printf("grid power %d: game over\n", power);
                break;
            }
            power = 1;
            kept = 1;
        }
        GsFreshSetup su = { NULL, NULL, "", lua_num(gs, "RegionData.sector", 0) + 1, power,
                            seed + (unsigned)round, { g_types[0], g_types[1], g_types[2] }, island_tiles(gs), o[0].key, 0 };
        GsFreshInfo info;
        int started = gs_fresh_start(gs, &b, &su, &info, err, sizeof err);
        if (started == 0)
            equip_squad(&b);
        if (started != 0) {
            printf("region %d %s %s: start error: %.200s\n", o[0].region, o[0].key, o[0].mission, err);
            failed++;
            break;
        }
        char podc[64]; /* PD: the mission's time pod, as the viewer (no Strange Object here) */
        GcPoint pod_at = { -1, -1 };
        snprintf(podc, sizeof podc, "gc_campaign_has_pod(%d) and 1 or 0", o[0].region);
        int pod = lua_num(gs, podc, 0) == 1 ? gs_fresh_pod(gs, &b.st, 0, &pod_at) : 0;
        int turns = 0, decisions = 0;
        int how = end_turns(&b, keep_going, &turns, &decisions, err, sizeof err);
        if (how == 1)
            kept = 1;
        else if (how < 0) {
            printf("region %d: %.200s\n", o[0].region, err);
            failed++;
            gs_battle_close(&b);
            break;
        } else if (b.over != GS_BATTLE_MISSION_OVER) {
            printf("region %d %s %s: map %s, %d turns, %s\n", o[0].region, o[0].key, info.mission, info.map, turns,
                   b.over == GS_BATTLE_GRID_DOWN ? "GRID DOWN (game over)" : "did not end");
            failed++;
            gs_battle_close(&b);
            break;
        }
        GsGoal goals[8];
        char eerr[160] = "";
        int ng = gs_mission_goals(gs, &b.st, goals, 8, eerr, sizeof eerr, err, sizeof err);
        int rep = 0, pot = 0;
        for (int k = 0; k < ng; k++) {
            rep += goals[k].rep > 0 ? goals[k].rep : 0;
            pot += goals[k].potential > 0 ? goals[k].potential : 0;
        }
        if (getenv("GRIDCORE_GOALS_DEBUG")) {
            for (int k = 0; k < ng; k++)
                printf("  goal '%s' %d/%d category %d\n", goals[k].text, goals[k].rep, goals[k].potential, goals[k].category);
            char code[200];
            snprintf(code, sizeof code, "local o = RegionData.region%d.objectives or {}; local t = {}; for i = 0, 9 do if o[i] then "
                     "t[#t+1] = tostring(o[i].text) .. ':' .. tostring(o[i].category) end end; return table.concat(t, ' ')", o[0].region);
            luaL_dostring(gs_lua(gs), code);
            printf("  region objectives: %s\n", lua_tostring(gs_lua(gs), -1) ? lua_tostring(gs_lua(gs), -1) : "?");
            lua_pop(gs_lua(gs), 1);
        }
        int unmatched = 0;
        if (ng < 0 || gs_campaign_pay_goals(gs, o[0].region, goals, ng, b.st.power > 0 ? b.st.power : 0, &unmatched, err, sizeof err) != 0) {
            printf("region %d: pay error: %.200s\n", o[0].region, err);
            failed++;
            gs_battle_close(&b);
            break;
        }
        played++;
        printf("region %d %s %s: map %s, %d turns, %d enemy decisions%s, goals %d of %d%s%s; then reputation %d, grid power %d, "
               "cores %d\n",
               o[0].region, o[0].key, info.mission, info.map, turns, decisions, kept ? " (kept going at grid 0)" : "", rep, pot,
               unmatched ? " (goals with no region objective: " : "", unmatched ? "some)" : "", lua_num(gs, "SquadData.money", -1),
               lua_num(gs, "GameData.network", -1), lua_num(gs, "SquadData.cores", -1));
        if (eerr[0])
            printf("  MissionEnd: %.200s\n", eerr);
        char voice[48];
        gs_mission_end_voice(gs, voice, sizeof voice);
        int vek = 0;
        for (int k = 0; k < b.st.pawn_count; k++)
            vek += b.st.pawns[k].team == GC_TEAM_ENEMY && b.st.pawns[k].health > 0 && !(b.st.pawns[k].flags & GC_PAWN_DEAD);
        printf("  end voice %s with %d Vek left\n", voice[0] ? voice : "none", vek);
        if (pod) {
            snprintf(podc, sizeof podc, "return gc_campaign_pod_end(%d, %d, 0)", o[0].region, b.pod_state == 3 ? 0 : 1);
            int bad = luaL_dostring(gs_lua(gs), podc);
            const char *what = lua_tostring(gs_lua(gs), -1);
            printf("  pod at (%d,%d) %s: %.80s\n", pod_at.x, pod_at.y, b.pod_state == 3 ? "destroyed" : "kept", what ? what : "?");
            lua_pop(gs_lua(gs), 1);
            failed += bad != 0;
        }
        gs_battle_close(&b);
        int nx = gs_campaign_next(gs, o[0].region, err, sizeof err);
        if (nx < 0) {
            printf("island map error: %.200s\n", err);
            failed++;
            break;
        }
        if (nx == GS_CAMPAIGN_ISLAND_DONE) {
            int left = lua_num(gs, "#(RegionData.podRewards or {})", -1);
            if (left != 0) { /* PD: every pod comes in the first four missions */
                printf("island done with %d pods that never came\n", left);
                failed++;
            }
            /* the island end with no player choices (gs_campaign_island_end_auto) */
            char note[160] = "";
            int next = gs_campaign_island_end_auto(gs, note, sizeof note, err, sizeof err);
            if (next < 0) {
                printf("island end error: %.200s\n", err);
                failed++;
                break;
            }
            squad_types(gs);
            printf("island done: %s; reputation %d, grid power %d, cores %d, sector %d; weapons %s %s %s\n", note,
                   lua_num(gs, "SquadData.money", -1), lua_num(gs, "GameData.network", -1), lua_num(gs, "SquadData.cores", -1),
                   lua_num(gs, "RegionData.sector", -1), g_sq[0].weapon[0], g_sq[1].weapon[0], g_sq[2].weapon[0]);
            if (next >= 4 || lua_num(gs, "RegionData.sector", 0) >= islands) {
                printf("%d islands secured: the final battle\n", lua_num(gs, "RegionData.sector", 0));
                int fr = final_battle(gs, keep_going, seed, err, sizeof err);
                if (fr < 0) {
                    printf("final battle error: %.200s\n", err);
                    failed++;
                } else
                    printf("%s\n", fr == 0   ? "VICTORY: the campaign is done"
                                  : fr == 2 ? "the campaign's end reached in the test mode (kept going at grid 0: not a win)"
                                            : "game over in the final battle");
                break;
            }
            printf("island %d started (%s)\n", next, island_tiles(gs) ? island_tiles(gs) : "?");
        }
        printf("  island map: %s\n", nx == GS_CAMPAIGN_BOSS ? "the boss is offered, the other regions close" : nx == 0 ? "no new offers" : nx == 1 ? "1 new offer" : "2 new offers");
    }
    printf("played %d missions, %d failed; offers left %d\n", played, failed, gs_campaign_offers(gs, (GsOffer[GS_REGIONS]){ 0 }, GS_REGIONS));
    const GsStub *stubs; /* engine functions that the scripts called and we do not have */
    for (int i = 0, ns = gs_stubs(gs, &stubs); i < ns; i++)
        if (stubs[i].calls)
            printf("stub %s: %ld calls, first at %s\n", stubs[i].name, stubs[i].calls, stubs[i].first_where);
    const GsError *errors; /* script errors that a caller skipped, too */
    int ne = gs_errors(gs, &errors);
    for (int i = 0; i < ne; i++)
        printf("SCRIPT ERROR x%d: %s [%s]\n", errors[i].count, errors[i].text, errors[i].where);
    int script_errors = gs_error_total(gs);
    printf("script errors: %d; the longest call: %ld instructions\n", script_errors, gs_steps_top(gs));
    gs_close(gs);
    free(text);
    free(api);
    return failed || script_errors ? 1 : 0;
}
