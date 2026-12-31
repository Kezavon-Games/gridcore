/* gridcore_script_sweep [--api FILE] [--seed N] [--battles N] [--seconds N] GAME_DIR:
 * the robustness sweep. Real missions with random mechs,
 * pilot skills, level skills, passives, extra enemies of every type and random
 * tile effects. Each player turn, each mech tries weapons from a shuffled deck
 * of all of them: the target area, the second area and the rows of many
 * targets, then one real attack; then the enemy phase runs.
 *
 * It fails on
 *   - a script error (gs_errors): also one that the engine skips in play,
 *   - an enemy attack that did not run,
 *   - a state that cannot be: two units on a tile, a unit off the board, ...
 * It does not test that a result is right (the corpus replay does). All data
 * comes from the user's install at run time. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "gc_effect.h"
#include "gc_turn.h"
#include "gs_battle.h"
#include "gs_engine.h"
#include "gs_fresh.h"
#include "gs_internal.h"
#include "gs_play.h"
#include "gs_script.h"
#include "lauxlib.h"

static GcRng g_rng;
static GsScript *g_gs;
static GsBattle g_b;
static char g_ctx[400], g_what[200];
static int g_seen, g_bad, g_bad_state, g_not_run;
static long g_areas, g_rows, g_attacks, g_moves, g_enemy;

static int rnd(int n)
{
    return n > 0 ? (int)gc_rng_below(&g_rng, (uint32_t)n) : 0;
}

static const char LISTS[] =
    "sw = { mission = {}, vek = {}, unit = {}, mech = {}, weapon = {}, passive = {}, skill = {} }\n"
    "local function add(l, s) l[#l + 1] = s end\n"
    "local names = {} for k, v in pairs(_G) do if type(k) == 'string' and type(v) == 'table' then names[#names + 1] = k end end\n"
    "table.sort(names)\n"
    "local seen = {}\n"
    "for _, k in ipairs(names) do local v = _G[k]\n"
    "  if k:match('^Corp_') and type(v.Tileset) == 'string' then for f, l in pairs(v) do\n"
    "    if type(l) == 'table' and (tostring(f):match('^Missions') or tostring(f):match('Bosses')) then for _, m in ipairs(l) do\n"
    "      local id = tostring(m) .. ' ' .. v.Tileset\n"
    "      if type(m) == 'string' and type(rawget(_G, m)) == 'table' and not seen[id] then seen[id] = true; add(sw.mission, id) end end end end end\n"
    "  if type(rawget(v, 'Health')) == 'number' and type(v.SkillList) == 'table' and v.DefaultTeam == TEAM_ENEMY and rawget(v, 'Image') and k ~= 'Garden1' then\n" /* Garden1: its weapon was cut from the game */
    "    add(sw.unit, k); local b = k:match('^(%a+)1$'); if b and _G[b .. '2'] and v.DefaultFaction ~= FACTION_BOTS then add(sw.vek, b) end end\n"
    "  if k:match('Mech$') and type(v.SkillList) == 'table' and #v.SkillList > 0 and type(v.Class) == 'string' and v.Class ~= '' then add(sw.mech, k) end\n"
    "  if type(v.GetSkillEffect) == 'function' and type(v.GetTargetArea) == 'function' and not k:match('[Tt]ip') and not k:match('Tooltip') then\n"
    "    if k:match('^Passive_') then add(sw.passive, k)\n"
    "    elseif k:match('^Prime_') or k:match('^Brute_') or k:match('^Ranged_') or k:match('^Science_') or k:match('^Support_') or k:match('^Skill_Repair') then add(sw.weapon, k) end end\n"
    "  if k:match('^Pilot_') and type(v.Skill) == 'string' and v.Skill ~= '' and not seen[v.Skill] then seen[v.Skill] = true; add(sw.skill, v.Skill) end end\n"
    "table.sort(sw.mission); add(sw.mission, 'Mission_Final volcano'); add(sw.mission, 'Mission_Final_Cave volcano')\n";

static int list_len(const char *l)
{
    lua_State *L = gs_lua(g_gs);
    lua_getglobal(L, "sw");
    lua_getfield(L, -1, l);
    int n = (int)lua_objlen(L, -1);
    lua_pop(L, 2);
    return n;
}

static void list_get(const char *l, int i, char *out, size_t cap)
{
    lua_State *L = gs_lua(g_gs);
    lua_getglobal(L, "sw");
    lua_getfield(L, -1, l);
    lua_rawgeti(L, -1, i + 1);
    snprintf(out, cap, "%s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "");
    lua_pop(L, 3);
}

static void lua_do(const char *code)
{
    if (luaL_dostring(gs_lua(g_gs), code) != 0)
        lua_pop(gs_lua(g_gs), 1);
}

/* a deck: every entry comes once before one comes again */
typedef struct {
    int n, at, order[1024];
} Deck;

static int draw(Deck *d, int n)
{
    if (d->n != n || d->at >= d->n) {
        d->n = n > 1024 ? 1024 : n;
        d->at = 0;
        for (int i = 0; i < d->n; i++)
            d->order[i] = i;
        for (int i = d->n - 1; i > 0; i--) {
            int j = rnd(i + 1), t = d->order[i];
            d->order[i] = d->order[j];
            d->order[j] = t;
        }
    }
    return d->order[d->at++];
}

static void look_errors(void)
{
    const GsError *e;
    int n = gs_errors(g_gs, &e);
    for (; g_seen < n; g_seen++)
        printf("SCRIPT ERROR %s [%s]\n    first at: %s | %s\n", e[g_seen].text, e[g_seen].where, g_ctx, g_what);
}

static void state_fault(const char *fmt, const GcPawn *p, int a)
{
    if (g_bad_state++ < 12) {
        printf("STATE ");
        printf(fmt, p ? p->type : "-", p ? (int)p->id : -1, p ? p->pos.x : -1, p ? p->pos.y : -1, a);
        printf("\n    at: %s | %s\n", g_ctx, g_what);
    }
}

/* what no action may leave */
static void check_state(void)
{
    const GcState *s = &g_b.st;
    int on[GC_BOARD_MAX * GC_BOARD_MAX] = { 0 };
    for (int i = 0; i < s->pawn_count; i++) {
        const GcPawn *p = &s->pawns[i];
        if (p->max_health > 0 && p->health > gc_health_cap(s, p) && !p->psion_free)
            state_fault("%s %d at (%d,%d): health %d over its maximum", p, p->health);
        if (p->pos.x < 0)
            continue;
        if (p->pos.x >= s->width || p->pos.y >= s->height || p->pos.y < 0) {
            state_fault("%s %d at (%d,%d): off the board (%d)", p, 0);
            continue;
        }
        int at = p->pos.y * s->width + p->pos.x;
        if (p->health > 0 && !(p->flags & GC_PAWN_DEAD) && on[at]++) {
            state_fault("%s %d at (%d,%d): %d units on one tile", p, on[at]);
            for (int k = 0; k < i && g_bad_state <= 12; k++)
                if (s->pawns[k].pos.x == p->pos.x && s->pawns[k].pos.y == p->pos.y)
                    printf("    with %s %d health %d flags %x\n", s->pawns[k].type, (int)s->pawns[k].id, s->pawns[k].health, (unsigned)s->pawns[k].flags);
        }
        if (p->health <= 0 && !(p->flags & (GC_PAWN_DEAD | GC_PAWN_MECH | GC_PAWN_CORPSE)))
            state_fault("%s %d at (%d,%d): stands with health %d", p, p->health);
    }
    if (s->power < 0)
        state_fault("%s %d (%d,%d): grid power %d", NULL, s->power);
}

static void after(void)
{
    look_errors();
    check_state();
}

/* rows that the game's weapons and missions can make, on random tiles */
static void random_tiles(int n)
{
    static const int8_t ground[] = { 0, 3, 4, 5, 6, 7, 9, 14 };
    for (int i = 0; i < n; i++) {
        GcDamage r = { .x = (int8_t)rnd(8), .y = (int8_t)rnd(8), .push = 4, .terrain = 10 };
        switch (rnd(9)) {
        case 0: r.fire = 1; break;
        case 1: r.smoke = 1; break;
        case 2: r.acid = 1; break;
        case 3: r.frozen = 1; break;
        case 4: r.shield = 1; break;
        case 5: r.crack = 1; break;
        case 6: r.damage = (int16_t)(1 + rnd(4)); break;
        case 7: r.push = (int8_t)rnd(4); break;
        default:
            if (gc_tile(&g_b.st, (GcPoint){ r.x, r.y })->flags & GC_TILE_BUILDING)
                continue;
            r.terrain = ground[rnd(8)];
        }
        snprintf(g_what, sizeof g_what, "tile effect (%d,%d) damage %d push %d fire %d smoke %d acid %d ice %d shield %d crack %d ground %d",
                 r.x, r.y, r.damage, r.push, r.fire, r.smoke, r.acid, r.frozen, r.shield, r.crack, r.terrain);
        g_b.st.death_count = 0;
        gc_apply_effect(&g_b.st, &r, 1);
        gs_death_effects(g_gs, &g_b.st, 1);
        after();
    }
}

static Deck d_unit, d_weapon, d_skill, d_passive, d_mission, d_mech;

static void random_units(int n)
{
    for (int i = 0; i < n && g_b.st.pawn_count < 24; i++) {
        char type[64];
        list_get("unit", draw(&d_unit, list_len("unit")), type, sizeof type);
        GcPawn p;
        int32_t id = 500;
        while (gc_pawn_find(&g_b.st, id))
            id++;
        snprintf(g_what, sizeof g_what, "new unit %s", type);
        if (gs_make_pawn(gs_lua(g_gs), type, id, &p) != 0)
            continue;
        for (int t = 0; t < 30; t++) {
            GcPoint at = { (int8_t)rnd(8), (int8_t)rnd(8) };
            if (gc_pawn_at(&g_b.st, at) || !gs_free_ground(&g_b.st, at) || p.extra_count)
                continue;
            p.pos = at;
            p.team = GC_TEAM_ENEMY;
            gc_spawn(&g_b.st, &p);
            break;
        }
        after();
    }
}

static void mech_turn(int32_t id, int weapons)
{
    static GcDamage rows[256];
    static GsRowFx fx[256];
    char err[200], nm[80];
    GcPawn *m = gc_pawn_find(&g_b.st, id);
    if (!m || m->health <= 0 || m->pos.x < 0)
        return;
    if (rnd(2)) {
        static GcPointSet reach;
        snprintf(g_what, sizeof g_what, "move of %s", m->type);
        if (gs_battle_reach(&g_b, id, &reach, NULL, NULL) == GS_BATTLE_OK && reach.count > 0) {
            GcPoint to = reach.tiles[rnd(reach.count)];
            g_moves += gs_battle_move(&g_b, id, to) == GS_BATTLE_OK;
            if (rnd(4) == 0)
                gs_battle_undo(&g_b);
        }
        after();
    }
    int eq = -1;
    for (int i = 0; i < g_b.nequip; i++)
        if (g_b.equip[i].id == id)
            eq = i;
    for (int w = 0; w < weapons; w++) {
        m = gc_pawn_find(&g_b.st, id);
        if (!m || m->health <= 0 || m->pos.x < 0 || eq < 0)
            return;
        list_get("weapon", draw(&d_weapon, list_len("weapon")), nm, sizeof nm);
        snprintf(g_b.equip[eq].w[0], GS_NAME_LEN, "%s", nm);
        GcPoint area[64], area2[64];
        snprintf(g_what, sizeof g_what, "%s of %s at (%d,%d) flags %x: target area", nm, m->type, m->pos.x, m->pos.y, (unsigned)m->flags);
        int na = gs_target_area(g_gs, &g_b.st, id, nm, area, 64, err, sizeof err);
        g_areas++;
        look_errors();
        GcPoint t1 = { -1, -1 }, t2 = { -1, -1 };
        for (int k = 0; k < na && k < 10; k++) {
            GcPoint a = area[na <= 10 ? k : rnd(na)], a2 = { -1, -1 };
            snprintf(g_what, sizeof g_what, "%s of %s at (%d,%d) flags %x on (%d,%d)", nm, m->type, m->pos.x, m->pos.y, (unsigned)m->flags, a.x, a.y);
            int n2 = gs_second_area(g_gs, &g_b.st, id, nm, a, area2, 64, err, sizeof err);
            for (int j = 0; j < (n2 > 0 ? 3 : 1); j++) {
                if (n2 > 0)
                    a2 = area2[rnd(n2)];
                GcState tmp = g_b.st; /* the preview: the rows on a copy */
                int nr = gs_rows_fx2(g_gs, &tmp, id, nm, a, a2, rows, fx, 256, err, sizeof err);
                g_rows++;
                if (nr > 0)
                    gc_mech_attack(&tmp, id, rows, nr);
            }
            look_errors();
            if (t1.x < 0 || rnd(3) == 0) {
                t1 = a;
                t2 = a2;
            }
        }
        if (w == weapons - 1 && t1.x >= 0) {
            int nr = 0;
            snprintf(g_what, sizeof g_what, "%s of %s at (%d,%d) flags %x fires on (%d,%d) (%d,%d)", nm, m->type, m->pos.x, m->pos.y,
                     (unsigned)m->flags, t1.x, t1.y, t2.x, t2.y);
            g_attacks += gs_battle_attack2(&g_b, id, nm, t1, t2, rows, fx, 256, &nr, NULL) == GS_BATTLE_OK;
            after();
        }
    }
}

static void enemy_log(void *ctx, int32_t id, const GcAiChoice *ch, const char *text)
{
    (void)ctx;
    g_enemy += ch != NULL;
    if (!text || strstr(text, "cancelled"))
        return;
    const GcPawn *p = gc_pawn_find(&g_b.st, id);
    if (g_not_run++ < 10)
        printf("ENEMY %s: %s\n    at: %s\n", p ? p->type : "-", text, g_ctx);
}

static void enemy_step(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    (void)ctx, (void)rows, (void)fx, (void)n;
    const GcPawn *p = id >= 0 ? gc_pawn_find(st, id) : NULL;
    snprintf(g_what, sizeof g_what, "enemy phase, step %d, %s %d at (%d,%d)", (int)kind, p ? p->type : "-", (int)id, p ? p->pos.x : -1,
             p ? p->pos.y : -1);
    look_errors();
}

static void battle(unsigned seed)
{
    static char mech[3][64], ms[96], tiles[32], sk[3][48], pas[2][64], veks[200];
    char err[300] = "", code[300], v[48];
    GsFreshSetup su = { 0 };
    GsFreshInfo info;
    list_get("mission", draw(&d_mission, list_len("mission")), ms, sizeof ms);
    char *sp = strchr(ms, ' ');
    snprintf(tiles, sizeof tiles, "%s", sp + 1);
    *sp = '\0';
    veks[0] = '\0';
    for (int i = 0; i < 4; i++) {
        list_get("vek", rnd(list_len("vek")), v, sizeof v);
        snprintf(veks + strlen(veks), sizeof veks - strlen(veks), "%s%s", i ? "," : "", v);
    }
    su.mission = ms;
    su.enemies = veks;
    su.sector = 1 + rnd(4);
    su.seed = seed;
    su.tileset = tiles;
    lua_do("gc_pilot_skill = {}; gc_skills = {}; gc_move_bonus = {}; gc_ammo_bonus = nil; gc_vek_kills = {}; gc_last_turn = nil");
    for (int k = 0; k < 3; k++) {
        list_get("mech", draw(&d_mech, list_len("mech")), mech[k], sizeof mech[k]);
        su.mechs[k] = mech[k];
        list_get("skill", draw(&d_skill, list_len("skill")), sk[k], sizeof sk[k]);
        snprintf(code, sizeof code, "gc_pilot_skill[%d] = '%s'; gc_skills[%d] = { [%d] = true, [%d] = true }", k, sk[k], k, rnd(14), rnd(14));
        lua_do(code);
        /* as the viewer's campaign start */
        su.mech_flags[k] = strcmp(sk[k], "Shifty") == 0 || strcmp(sk[k], "Post_Move") == 0 ? GC_PAWN_SIDESTEP
                         : strcmp(sk[k], "Armored") == 0 ? GC_PAWN_ARMOR
                         : strcmp(sk[k], "Road_Runner") == 0 ? GC_PAWN_ROADRUNNER
                         : strcmp(sk[k], "Self_Shield") == 0 || strcmp(sk[k], "Zoltan_Skill") == 0 ? GC_PAWN_SHIELD
                         : strcmp(sk[k], "Flying") == 0 ? GC_PAWN_FLYING
                         : strcmp(sk[k], "Rock_Skill") == 0 ? GC_PAWN_FIRE_IMMUNE : 0;
        su.anywhere[k] = strcmp(sk[k], "Deploy_Anywhere") == 0;
    }
    const char *pw[2] = { pas[0], pas[1] };
    for (int k = 0; k < 2; k++)
        list_get("passive", draw(&d_passive, list_len("passive")), pas[k], sizeof pas[k]);
    gs_set_squad(g_gs, pw, 2);
    snprintf(g_ctx, sizeof g_ctx, "seed %u %s (%s) sector %d; %s/%s, %s/%s, %s/%s; %s %s; %s", seed, ms, tiles, su.sector, mech[0], sk[0],
             mech[1], sk[1], mech[2], sk[2], pas[0], pas[1], veks);
    snprintf(g_what, sizeof g_what, "mission start");
    if (gs_fresh_start(g_gs, &g_b, &su, &info, err, sizeof err) != 0) {
        printf("START %s: %s\n    %s\n", ms, err, g_ctx);
        g_bad++;
        look_errors();
        gs_battle_close(&g_b);
        return;
    }
    gs_squad_rules(g_gs, &g_b.st);
    for (int k = 0; k < 3; k++)
        gs_battle_equip(&g_b, k, "Prime_Punchmech", "");
    after();
    for (int turn = 0; turn < 6 && g_b.over == GS_BATTLE_RUNNING; turn++) {
        random_tiles(4);
        if (turn < 3)
            random_units(2);
        for (int32_t k = 0; k < 3; k++)
            mech_turn(k, 3);
        if (g_b.st.power < 3)
            g_b.st.power = 3; /* play on */
        snprintf(g_what, sizeof g_what, "end turn");
        gs_battle_end_player_turn(&g_b);
        if (gs_battle_enemy_phase(&g_b, enemy_log, enemy_step, NULL, err, sizeof err) < 0) {
            printf("ENEMY PHASE: %s\n    %s\n", err, g_ctx);
            g_bad++;
            break;
        }
        after();
    }
    GsGoal goals[8];
    char eerr[160] = "";
    snprintf(g_what, sizeof g_what, "mission goals");
    gs_mission_goals(g_gs, &g_b.st, goals, 8, eerr, sizeof eerr, err, sizeof err);
    look_errors();
    gs_battle_close(&g_b);
}

int main(int argc, char **argv)
{
    unsigned seed = 1;
    int battles = 200, seconds = 0;
    const char *api = NULL;
    while (argc > 3 && argv[1][0] == '-') {
        if (strcmp(argv[1], "--api") == 0)
            api = argv[2];
        else if (strcmp(argv[1], "--seed") == 0)
            seed = (unsigned)strtoul(argv[2], NULL, 10);
        else if (strcmp(argv[1], "--battles") == 0)
            battles = atoi(argv[2]);
        else if (strcmp(argv[1], "--seconds") == 0)
            seconds = atoi(argv[2]);
        argv += 2;
        argc -= 2;
    }
    if (argc != 2) {
        fprintf(stderr, "usage: gridcore_script_sweep [--api FILE] [--seed N] [--battles N] [--seconds N] GAME_DIR\n");
        return 2;
    }
    char err[300] = "";
    g_gs = gs_open(argv[1]);
    if (!g_gs)
        return 2;
    gs_install_engine(g_gs, &gs_engine_measured);
    if (api) {
        FILE *f = fopen(api, "rb");
        static char text[1 << 20];
        size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
        if (f)
            fclose(f);
        if (n == 0 || gs_load_api(g_gs, text, n, err, sizeof err) < 0)
            printf("api: %s\n", err);
    }
    static const char *const skip[] = { "scripts/modloader.lua" };
    gs_set_skip(g_gs, skip, 1);
    gs_load_game(g_gs, NULL, NULL);
    gs_set_content(g_gs, 15);
    if (gs_play_init(g_gs, err, sizeof err) != 0 || gs_fresh_init(g_gs, err, sizeof err) != 0) {
        printf("load error: %s\n", err);
        return 1;
    }
    gs_errors_clear(g_gs);
    lua_do(LISTS);
    look_errors();
    static const char *const names[] = { "mission", "vek", "unit", "mech", "weapon", "passive", "skill" };
    for (int i = 0; i < 7; i++)
        printf("%s %d%s", names[i], list_len(names[i]), i < 6 ? ", " : "\n");
    time_t t0 = time(NULL);
    int done = 0;
    for (; done < battles && (!seconds || time(NULL) - t0 < seconds); done++) {
        gc_rng_seed(&g_rng, seed + (unsigned)done); /* one battle can run alone: --seed S --battles 1 */
        gs_seed_random(g_gs, seed + (unsigned)done);
        if (battles == 1)
            setvbuf(stdout, NULL, _IONBF, 0);
        d_unit.at = d_weapon.at = d_skill.at = d_passive.at = d_mission.at = d_mech.at = 1 << 20;
        battle(seed + (unsigned)done);
    }
    printf("sweep: %d battles, %ld target areas, %ld effects, %ld attacks, %ld moves, %ld enemy decisions; longest call %ld instructions\n",
           done, g_areas, g_rows, g_attacks, g_moves, g_enemy, gs_steps_top(g_gs));
    int total = gs_error_total(g_gs);
    printf("sweep result: %d script errors of %d kinds, %d enemy attacks not run, %d state faults, %d starts or phases failed\n", total,
           g_seen, g_not_run, g_bad_state, g_bad);
    gs_close(g_gs);
    return total || g_not_run || g_bad_state || g_bad;
}
