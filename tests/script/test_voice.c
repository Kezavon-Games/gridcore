/* Tests for script/gs_voice.c: the events between two boards (made-up states;
 * no game data). The rules are measured: docs/research/gap-audit.md, row 5. */
#include <stdio.h>
#include <string.h>

#include "../test.h"
#include "gs_voice.h"

static GcState g_a, g_b;
static GsVoiceSnap s_a, s_b;
static GsVoiceEv g_ev[16];

static GcPawn *put(GcState *st, int32_t id, const char *type, int x, int y, int hp, int team)
{
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = id;
    snprintf(p.type, sizeof p.type, "%s", type);
    p.pos = (GcPoint){ (int8_t)x, (int8_t)y };
    p.health = p.max_health = (int16_t)hp;
    p.team = (int8_t)team;
    p.flags = id < 3 ? GC_PAWN_MECH : 0;
    gc_pawn_add(st, &p);
    return gc_pawn_find(st, id);
}

static void board(void)
{
    gc_state_init(&g_a, 8, 8, 1);
    g_a.turn = 1;
    g_a.power = 5;
    put(&g_a, 0, "PunchMech", 1, 1, 3, GC_TEAM_PLAYER);
    put(&g_a, 1, "TankMech", 2, 1, 2, GC_TEAM_PLAYER);
    put(&g_a, 50, "Vek1", 4, 4, 3, GC_TEAM_ENEMY);
    put(&g_a, 51, "Vek1", 5, 4, 3, GC_TEAM_ENEMY);
    g_b = g_a;
}

static int run(int attacker, const char *mission, int env)
{
    GsVoiceCtx cx = { attacker, mission, env };
    gs_voice_snap(&s_a, &g_a);
    gs_voice_snap(&s_b, &g_b);
    return gs_voice_events(&s_a, &s_b, &cx, g_ev, 16);
}

static const GsVoiceEv *has(int n, const char *id)
{
    for (int i = 0; i < n; i++)
        if (strcmp(g_ev[i].id, id) == 0)
            return &g_ev[i];
    return NULL;
}

TEST(no_change_no_event)
{
    board();
    CHECK_EQ(run(0, "", 0), 0);
    gs_voice_snap(&s_a, &g_a);
    CHECK(gs_voice_same(&s_a, &g_b));
    g_b.power--;
    CHECK(!gs_voice_same(&s_a, &g_b));
}

TEST(the_mechs_and_the_grid)
{
    board();
    gc_pawn_find(&g_b, 0)->health = 1;
    gc_pawn_find(&g_b, 1)->flags |= GC_PAWN_SHIELD;
    int n = run(-1, "", 0);
    CHECK_EQ(n, 2);
    CHECK(has(n, "Mech_LowHealth") && has(n, "Mech_LowHealth")->who == 0);
    CHECK(has(n, "Mech_Shielded") && has(n, "Mech_Shielded")->who == 1);
    g_a = g_b;
    gc_pawn_find(&g_b, 1)->flags &= ~(uint32_t)GC_PAWN_SHIELD;
    g_b.power = 2;
    n = run(-1, "", 0);
    CHECK_EQ(n, 2);
    CHECK(has(n, "Mech_ShieldDown") && has(n, "PowerCritical"));
    g_a = g_b;
    g_b.power = 1; /* it was critical before */
    CHECK_EQ(run(-1, "", 0), 0);
}

TEST(a_reset_is_no_event)
{
    board();
    gc_pawn_find(&g_a, 0)->health = 0;
    gc_pawn_find(&g_b, 1)->flags |= GC_PAWN_SHIELD;
    CHECK_EQ(run(0, "", 0), 0);
    board();
    g_b.turn = 0;
    g_b.power = 2;
    CHECK_EQ(run(0, "", 0), 0);
}

TEST(buildings_and_mountains_by_the_actor)
{
    board();
    g_a.tiles[10].flags |= GC_TILE_BUILDING;
    g_a.tiles[10].health = 1;
    g_a.tiles[20].terrain = 4;
    g_b = g_a;
    g_b.tiles[10].health = 0;
    g_b.tiles[20].terrain = 2;
    int n = run(1, "", 0);
    CHECK(has(n, "BldgDamaged") && has(n, "BldgDamaged")->who == 1);
    CHECK(has(n, "MntDestroyed"));
    n = run(-1, "", 0);
    CHECK(has(n, "BldgDamaged_Enemy") && has(n, "MntDestroyed_Enemy") && !has(n, "BldgDamaged"));
}

TEST(the_vek)
{
    board();
    gc_pawn_find(&g_b, 50)->health = 0;
    int n = run(-1, "", 0);
    CHECK_EQ(n, 1);
    CHECK(has(n, "VekKilled_Enemy"));
    CHECK_EQ(run(0, "", 0), 0); /* a mech's kill: the caller says it with the attack */
    gc_pawn_find(&g_b, 51)->health = 0;
    CHECK(has(run(-1, "", 0), "DoubleVekKill_Enemy"));
    n = run(-1, "Mission_Lightning", 1);
    CHECK_EQ(n, 1);
    CHECK(has(n, "Mission_Lightning_Strike_Vek"));
    board(); /* a mine */
    g_a.tiles[4 * 8 + 4].flags |= GC_TILE_ITEM;
    gc_pawn_find(&g_b, 50)->flags |= GC_PAWN_FROZEN;
    CHECK(has(run(-1, "", 0), "Mission_Freeze_Mines_Vek"));
    board();
    g_b.tiles[4 * 8 + 4].flags |= GC_TILE_SMOKE;
    n = run(1, "", 0);
    CHECK(has(n, "Vek_Smoke") && has(n, "Vek_Smoke")->who == 1);
    board();
    g_b.tiles[3].flags |= GC_TILE_SPAWNING;
    g_b.tiles[5].flags |= GC_TILE_SPAWNING;
    CHECK_EQ(run(-1, "", 0), 2);
}

TEST(the_missions_units)
{
    board();
    put(&g_a, 60, "Train_Pawn", 6, 6, 1, GC_TEAM_PLAYER);
    put(&g_b, 61, "Train_Damaged", 6, 6, 1, GC_TEAM_PLAYER);
    int n = run(-1, "Mission_Train", 0);
    CHECK_EQ(n, 1);
    CHECK(has(n, "Mission_Train_TrainStopped"));
    g_a = g_b;
    gc_pawn_find(&g_b, 61)->health = 0;
    CHECK(has(run(-1, "Mission_Train", 0), "Mission_Train_TrainDestroyed"));
    board();
    gc_pawn_find(&g_b, 0)->pos.x++;
    CHECK_EQ(run(-1, "Mission_Belt", 0), 0); /* its own move */
    CHECK(has(run(-1, "Mission_BeltRandom", 1), "Mission_Belt_Mech"));
    board();
    put(&g_a, 70, "BigBomb", 6, 6, 4, GC_TEAM_PLAYER);
    put(&g_b, 71, "BigBomb", 6, 5, 4, GC_TEAM_PLAYER);
    n = run(-1, "Mission_Final_Cave", 0);
    CHECK(has(n, "MissionFinal_BombDestroyed") && has(n, "MissionFinal_BombDestroyed")->who == GS_VOICE_CEO);
}

TEST(marks_and_teleporters)
{
    board();
    g_a.tiles[7 * g_a.width + 7].flags |= GC_TILE_SPAWNING;
    g_b = g_a;
    g_b.tiles[7 * g_b.width + 7].flags &= (uint16_t)~GC_TILE_SPAWNING;
    put(&g_b, 77, "Hornet1", 7, 7, 2, GC_TEAM_ENEMY);
    CHECK(has(run(-1, "", 0), "Emerge_Success"));
    CHECK(!has(run(-1, "", 0), "Mission_Teleporter_Mech"));
    board();
    CHECK(gc_tele_add(&g_a, (GcPoint){ 7, 0 }, (GcPoint){ 7, 6 }) >= 0);
    g_b = g_a;
    CHECK(!has(run(0, "Mission_Teleporter", 0), "Mission_Teleporter_Mech"));
    gc_pawn_find(&g_b, 0)->pos = (GcPoint){ 7, 6 };
    int n = run(0, "Mission_Teleporter", 0);
    CHECK(has(n, "Mission_Teleporter_Mech") && has(n, "Mission_Teleporter_Mech")->who == 0);
}

TEST(the_rows)
{
    CHECK_EQ(gs_voice_row("VekKilled").odds, 20);
    CHECK(strcmp(gs_voice_row("Mech_Webbed").main, "Mech_Webbed") == 0);
    CHECK(gs_voice_row("PilotDeath_AI").main == NULL);
    CHECK(gs_voice_row("PodDetected").dialog);
    CHECK_EQ(gs_voice_row("MissionStart").odds, 100); /* not in the game's list */
}

int main(void)
{
    RUN(no_change_no_event);
    RUN(the_mechs_and_the_grid);
    RUN(a_reset_is_no_event);
    RUN(buildings_and_mountains_by_the_actor);
    RUN(the_vek);
    RUN(the_missions_units);
    RUN(marks_and_teleporters);
    RUN(the_rows);
    return test_report();
}
