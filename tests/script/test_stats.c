/* Tests for script/gs_stats.c (made-up states and names; no game data). */
#include <stdio.h>
#include <string.h>

#include "../test.h"
#include "gs_stats.h"

static GcState g_a, g_b;
static GsStats g_s, g_t;
static const char *const k_pilot[3] = { "Pilot_One", "Two Names", "Pilot_Artificial" };

static void put(GcState *st, int32_t id, const char *type, int hp, int team)
{
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = id;
    snprintf(p.type, sizeof p.type, "%s", type);
    p.pos = (GcPoint){ (int8_t)(id % 8), (int8_t)(id / 8 % 8) };
    p.health = p.max_health = (int16_t)hp;
    p.team = (int8_t)team;
    p.flags = id < 3 ? GC_PAWN_MECH : 0;
    gc_pawn_add(st, &p);
}

static void board(void)
{
    gc_state_init(&g_a, 8, 8, 1);
    g_a.power = 5;
    put(&g_a, 0, "AMech", 3, GC_TEAM_PLAYER);
    put(&g_a, 1, "BMech", 3, GC_TEAM_PLAYER);
    put(&g_a, 2, "CMech", 3, GC_TEAM_PLAYER);
    put(&g_a, 10, "Vek1", 3, GC_TEAM_ENEMY);
    put(&g_a, 11, "Vek2", 3, GC_TEAM_ENEMY);
    g_b = g_a;
}

TEST(actions)
{
    gs_stats_init(&g_s);
    gs_stats_new_game(&g_s, 1);
    board();
    gc_pawn_find(&g_b, 10)->health = 0;
    gs_stats_action(&g_s, &g_a, &g_b, 0, k_pilot); /* a mech kills */
    gs_stats_action(&g_s, &g_a, &g_b, 2, k_pilot); /* an AI pilot: the squad's count only */
    CHECK_EQ(g_s.kills, 2);
    CHECK_EQ(g_s.squad[1].kills, 2);
    CHECK_EQ(g_s.pilot[gs_stats_pilot(&g_s, "Pilot_One")].kills, 1);
    CHECK_EQ(gs_stats_pilot(&g_s, "Pilot_Artificial"), -1);
    board();
    gc_pawn_find(&g_b, 1)->health = 0;
    g_b.power = 3;
    gs_stats_action(&g_s, &g_a, &g_b, 11, k_pilot); /* a Vek kills a mech and hurts the grid */
    CHECK_EQ(g_s.pilot[gs_stats_pilot(&g_s, "Two Names")].deaths, 1);
    int e = gs_stats_top(&g_s, 0);
    CHECK(e >= 0 && strcmp(g_s.enemy[e].type, "Vek2") == 0);
    CHECK_EQ(gs_stats_top(&g_s, 2), e);
    CHECK_EQ(g_s.enemy[e].damage, 2);
    e = gs_stats_top(&g_s, 1);
    CHECK(e >= 0 && strcmp(g_s.enemy[e].type, "Vek1") == 0);
    CHECK_EQ(g_s.enemy[e].deaths, 2);
}

TEST(games)
{
    GsStatsGame g;
    gs_stats_init(&g_s);
    CHECK_EQ(gs_stats_top(&g_s, 0), -1);
    gs_stats_new_game(&g_s, 0);
    gs_stats_battle(&g_s, k_pilot, 1, 1);
    gs_stats_battle(&g_s, k_pilot, 2, 0);
    CHECK_EQ(g_s.pods, 1);
    CHECK_EQ(g_s.pilot[0].battles, 2);
    memset(&g, 0, sizeof g);
    g.score = 5000, g.secs = 100, g.victory = 1, g.islands = 3;
    snprintf(g.mech[0], sizeof g.mech[0], "AMech");
    snprintf(g.weapon[0], sizeof g.weapon[0], "Weapon_One_A");
    snprintf(g.weapon[5], sizeof g.weapon[5], "Weapon_Six");
    gs_stats_game_end(&g_s, &g);
    gs_stats_game_end(&g_s, &g); /* once */
    CHECK_EQ(g_s.games, 1);
    CHECK_EQ(g_s.victories[1], 1);
    CHECK_EQ(g_s.squad[0].victories[1], 1);
    CHECK_EQ(g_s.score[0].failures, 3);
    gs_stats_new_game(&g_s, 0);
    gs_stats_new_game(&g_s, 2); /* a game left: lost, no line */
    CHECK_EQ(g_s.games, 2);
    CHECK_EQ(g_s.nscore, 1);
    for (int k = 0; k < 30; k++) {
        gs_stats_new_game(&g_s, 2);
        g.score = 1000 + 500 * k, g.victory = 0;
        gs_stats_game_end(&g_s, &g);
    }
    CHECK_EQ(g_s.nscore, GS_STATS_SCORES);
    CHECK_EQ(g_s.score[0].score, 15500);
    for (int k = 1; k < g_s.nscore; k++)
        CHECK(g_s.score[k - 1].score >= g_s.score[k].score);
    gs_stats_travel(&g_s, "Two Names");
    CHECK_EQ(g_s.travelers, 1);
    /* as text and back */
    static char t[32768], t2[32768];
    int n = gs_stats_save(&g_s, t, sizeof t);
    CHECK(n > 0);
    gs_stats_load(&g_t, t);
    CHECK_EQ(gs_stats_save(&g_t, t2, sizeof t2), n);
    CHECK(strcmp(t, t2) == 0);
    CHECK_EQ(g_t.score[0].score, 15500);
    CHECK(strcmp(g_t.score[0].weapon[0], "Weapon_One_A") == 0 && !g_t.score[0].weapon[1][0]);
    CHECK(strcmp(g_t.score[3].weapon[5], "Weapon_Six") == 0);
    gs_stats_load(&g_t, "GCSTATS1\ngame 9 1 1 0 0 1 0 1 0 A B C P - -\ngame 8 1 1 0 0 1 0 1 0 A B C P - -\narms W - - - - X\n"); /* one from before */
    CHECK_EQ(g_t.nscore, 2);
    CHECK(!g_t.score[0].weapon[0][0] && strcmp(g_t.score[1].weapon[5], "X") == 0);
    gs_stats_load(&g_t, t);
    CHECK_EQ(gs_stats_save(&g_s, t, 40), -1);
    gs_stats_load(&g_t, "rubbish\nsquad 99 1 1 1 1 1 1\ngame 1 2\n");
    CHECK_EQ(g_t.nscore, 0);
}

int main(void)
{
    RUN(actions);
    RUN(games);
    return test_report();
}
