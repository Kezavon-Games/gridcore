/* Phase 2 probe: load the game's scripts and report load errors, the
 * undefined globals they read, and the engine stubs they call. Reads the
 * user's install at run time; prints names and counts only (no game text).
 * Usage: gridcore_script_probe GAME_DIR [--api FILE] [--run LUAFILE] [--names] [--locations] [--anims] [--pawns] [--times] [--skip FILE]
 * --locations (G7 pack): print the game's image offsets after the scripts
 * ran: one line "IMAGE X Y" per Point in the global table Location.
 * --anims (G7 pack): one line "ANIM NAME IMAGE POSX POSY FRAMES ROWS TIME LOOP"
 * per entry of the global table ANIMS that has an Image (inherited fields
 * included; a field that is not a number prints as -1).
 * --pawns (G7 renderer): one line "PAWN TYPE IMAGE IMAGEOFFSET" per global
 * table with a numeric Health whose Image names an ANIMS entry. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>

#include "gs_dump.h"
#include "gs_fresh.h"
#include "gs_play.h"
#include "gs_engine.h"
#include "gs_internal.h"
#include "lauxlib.h"
#include "gs_script.h"

/* --times: the load time of each file (the clock since the previous file) */
static int g_times;
static const char *g_skip[8];
static int g_nskip;
static struct timespec g_last;

static void on_file(const char *file, const char *error, void *ctx)
{
    int *count = ctx;
    count[0]++;
    if (g_times) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        double ms = (now.tv_sec - g_last.tv_sec) * 1e3 + (now.tv_nsec - g_last.tv_nsec) / 1e6;
        printf("TIME %8.2f ms %s\n", ms, file);
        g_last = now;
    }
    if (error) {
        count[1]++;
        /* first line of the error only */
        const char *nl = strchr(error, '\n');
        printf("FAIL %s: %.*s\n", file, nl ? (int)(nl - error) : (int)strlen(error), error);
    }
}

static char *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    fclose(f);
    if (buf) {
        buf[n] = '\0';
        *len = (size_t)n;
    }
    return buf;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s GAME_DIR [--api FILE] [--names]\n", argv[0]);
        return 2;
    }
    const char *api = NULL, *cache_dir = NULL;
    int names = 0, locations = 0, anims = 0, pawns = 0;
    const char *run = NULL; /* --run FILE: a Lua file run after the scripts (exploration) */
    /* --fresh MISSION[,MISSION...] [--seeds N] [--map NAME] [--enemies LIST] [--state]:
       fresh mission starts (gs_fresh.h); one line each, the state text with --state */
    const char *fresh = NULL, *fresh_map = NULL, *fresh_enemies = "";
    const char *fresh_tiles = NULL; /* --tiles NAME: the island's tile set */
    const char *fresh_kill = NULL;  /* --kill TYPE (see below) */
    int seeds = 1, fresh_state = 0;
    int squads = 0; /* --squads: every base squad's weapons in a fresh mission (M1 item 3) */
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--api") == 0 && i + 1 < argc)
            api = argv[++i];
        else if (strcmp(argv[i], "--run") == 0 && i + 1 < argc)
            run = argv[++i];
        else if (strcmp(argv[i], "--names") == 0)
            names = 1;
        else if (strcmp(argv[i], "--locations") == 0)
            locations = 1;
        else if (strcmp(argv[i], "--anims") == 0)
            anims = 1;
        else if (strcmp(argv[i], "--pawns") == 0)
            pawns = 1;
        else if (strcmp(argv[i], "--times") == 0)
            g_times = 1;
        else if (strcmp(argv[i], "--cache") == 0 && i + 1 < argc)
            cache_dir = argv[++i];
        else if (strcmp(argv[i], "--fresh") == 0 && i + 1 < argc)
            fresh = argv[++i];
        else if (strcmp(argv[i], "--seeds") == 0 && i + 1 < argc)
            seeds = atoi(argv[++i]);
        else if (strcmp(argv[i], "--map") == 0 && i + 1 < argc)
            fresh_map = argv[++i];
        else if (strcmp(argv[i], "--enemies") == 0 && i + 1 < argc)
            fresh_enemies = argv[++i];
        else if (strcmp(argv[i], "--tiles") == 0 && i + 1 < argc)
            fresh_tiles = argv[++i];
        else if (strcmp(argv[i], "--kill") == 0 && i + 1 < argc)
            fresh_kill = argv[++i];
        else if (strcmp(argv[i], "--state") == 0)
            fresh_state = 1;
        else if (strcmp(argv[i], "--squads") == 0)
            squads = 1;
        else if (strcmp(argv[i], "--skip") == 0 && i + 1 < argc)
            g_skip[g_nskip < 8 ? g_nskip++ : 7] = argv[++i];
    }
    char dir[512];
    size_t n = strlen(argv[1]);
    snprintf(dir, sizeof dir, "%s%s", argv[1], n && argv[1][n - 1] == '/' ? "" : "/");
    GsScript *gs = gs_open(dir);
    if (!gs)
        return 1;
    gs_install_engine(gs, &gs_engine_measured);
    if (api) {
        size_t len;
        char *text = read_all(api, &len);
        char err[128] = "";
        int n_api = text ? gs_load_api(gs, text, len, err, sizeof err) : -1;
        free(text);
        if (n_api < 0) {
            fprintf(stderr, "%s: %s\n", api, text ? err : "cannot read");
            gs_close(gs);
            return 1;
        }
        printf("engine API: %d names installed\n", n_api);
    }
    int count[2] = { 0, 0 };
    if (cache_dir)
        gs_set_cache_dir(gs, cache_dir); /* compiled chunks and parsed CSV files (gs_script.h) */
    gs_set_skip(gs, g_skip, g_nskip);
    clock_gettime(CLOCK_MONOTONIC, &g_last);
    gs_load_game(gs, on_file, count);
    if (run && luaL_dofile(gs_lua(gs), run) != 0)
        printf("run %s: %s\n", run, lua_tostring(gs_lua(gs), -1));
    static const char *const LISTS[] = { "locations", "anims", "pawns" };
    const int want[] = { locations, anims, pawns };
    for (int k = GS_DUMP_LOCATIONS; k <= GS_DUMP_PAWNS; k++) {
        int nl = 0;
        char *t = want[k] ? gs_dump(gs, k, &nl) : NULL;
        if (t)
            printf("%s%s %d\n", t, LISTS[k], nl);
        else if (want[k])
            fprintf(stderr, "%s: not read\n", LISTS[k]);
        free(t);
    }
    if (fresh && squads) {
        /* --fresh MISSION --squads: each base squad (the game's getStartingSquad)
           in a fresh start; each mech's weapons and their upgrades (_A, _B,
           _AB) on every target tile (target area, effect rows, the attack
           itself on a copy), then one enemy phase. Script errors are listed. */
        static GsBattle battle, trial;
        char err[300] = "";
        if (gs_play_init(gs, err, sizeof err) != 0 || gs_fresh_init(gs, err, sizeof err) != 0)
            printf("fresh: %s\n", err);
        lua_State *L = gs_lua(gs);
        const char *get =
            "local names = { 'SQUAD_ARCHIVE_A', 'SQUAD_RUST_A', 'SQUAD_PINNACLE_A', 'SQUAD_DETRITUS_A', 'SQUAD_ARCHIVE_B',\n"
            "  'SQUAD_RUST_B', 'SQUAD_PINNACLE_B', 'SQUAD_DETRITUS_B', 'SQUAD_SECRET' }\n"
            "local out = {}\n"
            "for i, n in ipairs(names) do if rawget(_G, n) == nil then rawset(_G, n, 1000 + i) end end\n"
            "for i, n in ipairs(names) do local r = getStartingSquad(rawget(_G, n))\n"
            "  out[#out + 1] = { r[1], r[3], r[6], r[9] } end\n"
            "return out\n";
        static char sq[16][4][48];
        int nsq = 0;
        if (luaL_dostring(L, get) != 0) {
            printf("squads: %s\n", lua_tostring(L, -1));
            lua_pop(L, 1);
        } else {
            for (int i = 1; i <= (int)lua_objlen(L, -1) && nsq < 16; i++, nsq++) {
                lua_rawgeti(L, -1, i);
                for (int k = 0; k < 4; k++) {
                    lua_rawgeti(L, -1, k + 1);
                    snprintf(sq[nsq][k], 48, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "?");
                    lua_pop(L, 1);
                }
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
        int total_err = 0, total_calls = 0;
        for (int q = 0; q < nsq; q++) {
            GsFreshSetup su = { fresh, fresh_map, fresh_enemies, 1, 7, 1, { sq[q][1], sq[q][2], sq[q][3] }, fresh_tiles, NULL, 0 };
            GsFreshInfo info;
            memset(&battle, 0, sizeof battle);
            err[0] = 0;
            if (gs_fresh_start(gs, &battle, &su, &info, err, sizeof err) != 0) {
                printf("SQUAD %s: start FAILED: %s\n", sq[q][0], err);
                total_err++;
                continue;
            }
            int errs = 0, calls = 0;
            for (int m = 0; m < 3; m++) {
                const GcPawn *mp = gc_pawn_find(&battle.st, m);
                if (!mp)
                    continue;
                char names[GS_WEAPONS_MAX][GS_NAME_LEN];
                int nw = gs_pawn_weapons(gs, &battle.st, m, names, err, sizeof err);
                for (int w = 0; w < nw; w++) {
                    static const char *const suf[4] = { "", "_A", "_B", "_AB" };
                    for (int u = 0; u < 4; u++) {
                        char wn[GS_NAME_LEN + 4];
                        snprintf(wn, sizeof wn, "%s%s", names[w], suf[u]);
                        lua_getglobal(L, wn);
                        int have = lua_istable(L, -1);
                        lua_pop(L, 1);
                        if (!have)
                            continue;
                        static GcPoint area[GC_BOARD_MAX * GC_BOARD_MAX];
                        int na = gs_target_area(gs, &battle.st, m, wn, area, GC_BOARD_MAX * GC_BOARD_MAX, err, sizeof err);
                        calls++;
                        if (na < 0) {
                            printf("SQUAD %s %s %s: target area: %s\n", sq[q][0], sq[q][1 + m], wn, err);
                            errs++;
                            continue;
                        }
                        int bad = 0;
                        for (int a = 0; a < na && !bad; a++) {
                            static GcDamage rows[256];
                            static GsRowFx fx[256];
                            calls++;
                            if (gs_rows_fx(gs, &battle.st, m, wn, area[a], 0, rows, fx, 256, err, sizeof err) < 0) {
                                printf("SQUAD %s %s %s at (%d,%d): effect: %s\n", sq[q][0], sq[q][1 + m], wn, area[a].x, area[a].y, err);
                                errs++;
                                bad = 1;
                            }
                        }
                        /* the attack itself on a copy (the engine path: rows, spawns, scripts, deaths, BaseUpdate) */
                        if (na > 0 && !bad && u == 0) {
                            static GcDamage rows[256];
                            int nr = 0;
                            trial = battle;
                            int r = gs_battle_attack(&trial, m, wn, area[na / 2], rows, NULL, 256, &nr, NULL);
                            calls++;
                            if (r == GS_BATTLE_ERROR) {
                                printf("SQUAD %s %s %s: attack: %s\n", sq[q][0], sq[q][1 + m], wn, trial.msg);
                                errs++;
                            }
                            if (trial.msg[0] && strstr(trial.msg, "BaseUpdate"))
                                printf("SQUAD %s %s %s: %s\n", sq[q][0], sq[q][1 + m], wn, trial.msg);
                        }
                    }
                }
            }
            /* one enemy phase with this squad */
            err[0] = 0;
            int nd = gs_battle_enemy_phase(&battle, NULL, NULL, NULL, err, sizeof err);
            calls++;
            if (nd < 0) {
                printf("SQUAD %s: enemy phase: %s\n", sq[q][0], err);
                errs++;
            }
            printf("SQUAD %s (%s %s %s): %d calls, %d errors\n", sq[q][0], sq[q][1], sq[q][2], sq[q][3], calls, errs);
            total_err += errs;
            total_calls += calls;
            gs_battle_close(&battle);
        }
        printf("squads: %d, calls %d, errors %d\n", nsq, total_calls, total_err);
    } else if (fresh) {
        static GsBattle battle;
        static char text[1 << 16];
        char err[300] = "", list[2048];
        int ok = 0, bad = 0;
        if (gs_play_init(gs, err, sizeof err) != 0 || gs_fresh_init(gs, err, sizeof err) != 0)
            printf("fresh: %s\n", err);
        snprintf(list, sizeof list, "%s", fresh);
        for (char *name = strtok(list, ","); name; name = strtok(NULL, ","))
            for (int sd = 1; sd <= seeds; sd++) {
                GsFreshSetup su = { name, fresh_map, fresh_enemies, 1, 7, (uint32_t)sd, { "PunchMech", "TankMech", "ArtiMech" }, fresh_tiles, NULL, 0 };
                GsFreshInfo info;
                err[0] = '\0';
                memset(&battle, 0, sizeof battle);
                if (gs_fresh_start(gs, &battle, &su, &info, err, sizeof err) != 0) {
                    printf("FRESH %s seed %d map %s: FAILED: %s\n", name, sd, info.map[0] ? info.map : "-", err);
                    bad++;
                    continue;
                }
                int enemies = 0, mechs = 0, queued = 0, buildings = 0;
                for (int i = 0; i < battle.st.pawn_count; i++) {
                    const GcPawn *q = &battle.st.pawns[i];
                    enemies += q->team == GC_TEAM_ENEMY;
                    mechs += (q->flags & GC_PAWN_MECH) != 0;
                    queued += (q->flags & GC_PAWN_QUEUED) != 0;
                }
                for (int i = 0; i < battle.st.width * battle.st.height; i++)
                    buildings += (battle.st.tiles[i].flags & GC_TILE_BUILDING) != 0;
                printf("FRESH %s seed %d map %s: turn %d team %d, %d mechs, %d enemies (%d queued), %d spawn marks, %d buildings, "
                       "turn limit %d, %d custom tiles\n", name, sd, info.map, battle.st.turn, battle.st.team, mechs, enemies, queued,
                       battle.st.spawn_count, buildings, info.turn_limit, info.ncustom);
                if (fresh_kill) {
                    /* --kill TYPE: that unit is destroyed, then the mission's UpdateMission runs */
                    int water0 = 0, water1 = 0;
                    for (int i = 0; i < battle.st.width * battle.st.height; i++)
                        water0 += battle.st.tiles[i].terrain == 3;
                    /* a lethal hit on its tile (DAMAGE_DEATH), then its death effect */
                    int before = battle.st.pawn_count;
                    battle.st.death_count = 0;
                    for (int i = 0; i < battle.st.pawn_count; i++)
                        if (strcmp(battle.st.pawns[i].type, fresh_kill) == 0) {
                            GcDamage hit;
                            memset(&hit, 0, sizeof hit);
                            hit.x = battle.st.pawns[i].pos.x;
                            hit.y = battle.st.pawns[i].pos.y;
                            hit.damage = 1000;
                            hit.push = 4;
                            hit.terrain = 10; /* no change */
                            gc_apply_effect(&battle.st, &hit, 1);
                            break;
                        }
                    int de = gs_death_effects(gs, &battle.st, 1);
                    printf("KILL %s: %d death effects, pawns %d -> %d:", fresh_kill, de, before, battle.st.pawn_count);
                    for (int i = 0; i < battle.st.pawn_count; i++)
                        if (battle.st.pawns[i].team == GC_TEAM_ENEMY)
                            printf(" %s(%d,%d)", battle.st.pawns[i].type, battle.st.pawns[i].pos.x, battle.st.pawns[i].pos.y);
                    printf("\n");
                    int hr = gs_mission_hook(gs, &battle.st, "UpdateMission", err, sizeof err);
                    for (int i = 0; i < battle.st.width * battle.st.height; i++)
                        water1 += battle.st.tiles[i].terrain == 3;
                    printf("KILL %s: UpdateMission %d%s%s, water tiles %d -> %d\n", fresh_kill, hr, hr < 0 ? ": " : "",
                           hr < 0 ? err : "", water0, water1);
                }
                if (fresh_state && gc_state_write(&battle.st, text, sizeof text) < sizeof text)
                    fputs(text, stdout);
                ok++;
                gs_battle_close(&battle);
            }
        printf("fresh starts: %d ok, %d failed\n", ok, bad);
    }
    const GsMissing *m;
    int nm = gs_missing(gs, &m);
    long reads = 0;
    for (int i = 0; i < nm; i++)
        reads += m[i].reads;
    printf("files %d, failed %d, undefined globals read %d (%ld reads)\n", count[0], count[1], nm, reads);
    if (names)
        for (int i = 0; i < nm; i++)
            printf("  %-32s %6ld  first at %s\n", m[i].name, m[i].reads, m[i].first_where);
    const GsStub *st;
    int ns = gs_stubs(gs, &st), called = 0;
    long calls = 0;
    for (int i = 0; i < ns; i++) {
        calls += st[i].calls;
        called += st[i].calls > 0;
    }
    printf("stubs %d, called %d (%ld calls)\n", ns, called, calls);
    if (names)
        for (int i = 0; i < ns && st[i].calls > 0; i++)
            printf("  stub %-27s %6ld  first at %s\n", st[i].name, st[i].calls, st[i].first_where);
    gs_close(gs);
    return 0;
}
