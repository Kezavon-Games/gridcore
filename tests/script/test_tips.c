/* Tests for script/gs_tips.c: which first-time tip a board or a change starts,
 * once a player (made-up states; docs/research/tips.md). */
#include <stdio.h>
#include <string.h>

#include "../test.h"
#include "gs_tips.h"

static GcState g_st;
static GsVoiceSnap g_was;

static GcPawn *put(GcState *st, int32_t id, const char *type, int x, int y, int hp, int team, uint32_t flags)
{
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = id;
    snprintf(p.type, sizeof p.type, "%s", type);
    p.pos = (GcPoint){ (int8_t)x, (int8_t)y };
    p.health = p.max_health = (int16_t)hp;
    p.team = (int8_t)team;
    p.flags = flags;
    gc_pawn_add(st, &p);
    return gc_pawn_find(st, id);
}

static int has(const GsTipEv *e, int n, int tip, int x, int y)
{
    for (int i = 0; i < n; i++)
        if (e[i].tip == tip)
            return e[i].at.x == x && e[i].at.y == y;
    return 0;
}

TEST(keys_and_record)
{
    int seen[2] = { 0, 0 };
    for (int i = 0; i < GS_TIP_COUNT; i++) {
        CHECK_EQ(gs_tip_of(gs_tip_key(i)), i);
        CHECK(!gs_tip_seen(seen, i));
    }
    CHECK_EQ(gs_tip_of("Tutorial_Armor"), GS_TIP_ARMOR);
    CHECK_EQ(gs_tip_of("Tutorial_CombatMove"), -1); /* a step of the training battle: not once a player */
    CHECK_EQ(GS_TIP_COUNT <= 2 * GS_TIP_WORD, 1);
    gs_tip_mark(seen, GS_TIP_SPAWNING); /* the second word */
    CHECK(gs_tip_seen(seen, GS_TIP_SPAWNING));
    CHECK_EQ(seen[0], 0);
    gs_tip_mark(seen, GS_TIP_WATERUNDO); /* one of a pair marks both */
    CHECK(gs_tip_seen(seen, GS_TIP_WATER));
    CHECK(!gs_tip_seen(seen, GS_TIP_PUSHDAMAGE));
    gs_tip_mark(seen, GS_TIP_PUSHDAMAGE);
    CHECK(gs_tip_seen(seen, GS_TIP_PUSHDEATH));
}

TEST(board_as_it_stands)
{
    int seen[2] = { 0, 0 };
    GsTipEv e[16];
    GcPoint none = { -1, -1 };
    gc_state_init(&g_st, 6, 6, 1);
    put(&g_st, 0, "PunchMech", 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    CHECK_EQ(gs_tips_board(&g_st, none, seen, e, 16), 0);
    gc_tile(&g_st, (GcPoint){ 2, 3 })->flags |= GC_TILE_BUILDING | GC_TILE_SHIELD;
    put(&g_st, 10, "Beetle", 4, 1, 3, GC_TEAM_ENEMY, GC_PAWN_ARMOR | GC_PAWN_ACID);
    put(&g_st, 11, "Beetle", 4, 2, 3, GC_TEAM_ENEMY, GC_PAWN_ARMOR);
    int n = gs_tips_board(&g_st, (GcPoint){ 5, 5 }, seen, e, 16);
    CHECK_EQ(n, 4); /* each kind once: the first unit's */
    CHECK_EQ(e[0].tip, GS_TIP_ENVIRONMENT);
    CHECK(has(e, n, GS_TIP_SHIELD, 2, 3));
    CHECK(has(e, n, GS_TIP_ARMOR, 4, 1));
    CHECK(has(e, n, GS_TIP_ACID, 4, 1));
    for (int i = 0; i < n; i++)
        gs_tip_mark(seen, e[i].tip);
    CHECK_EQ(gs_tips_board(&g_st, (GcPoint){ 5, 5 }, seen, e, 16), 0);
    /* a frozen mech has its own words; a mech with armor starts nothing */
    gc_pawn_find(&g_st, 0)->flags |= GC_PAWN_FROZEN | GC_PAWN_ARMOR;
    n = gs_tips_board(&g_st, none, seen, e, 16);
    CHECK_EQ(n, 1);
    CHECK_EQ(e[0].tip, GS_TIP_FROZEN_MECH);
}

TEST(change_of_the_board)
{
    int seen[2] = { 0, 0 };
    GsTipEv e[16];
    gc_state_init(&g_st, 6, 6, 1);
    g_st.turn = 2;
    g_st.power = 5;
    put(&g_st, 0, "PunchMech", 0, 0, 3, GC_TEAM_PLAYER, GC_PAWN_MECH);
    GcTile *b = gc_tile(&g_st, (GcPoint){ 2, 3 });
    b->flags |= GC_TILE_BUILDING;
    b->health = 2;
    gs_voice_snap(&g_was, &g_st);
    CHECK_EQ(gs_tips_change(&g_was, &g_st, seen, e, 16), 0);
    b->health = 1;
    gc_pawn_find(&g_st, 0)->health = 1;
    gc_tile(&g_st, (GcPoint){ 5, 5 })->flags |= GC_TILE_SPAWNING;
    int n = gs_tips_change(&g_was, &g_st, seen, e, 16);
    CHECK_EQ(n, 3);
    CHECK(has(e, n, GS_TIP_DAMAGEDMECH, 0, 0));
    CHECK(has(e, n, GS_TIP_BUILDING, 2, 3));
    CHECK(has(e, n, GS_TIP_SPAWNING, 5, 5));
    g_st.turn = 1; /* a reset to an earlier turn is no play */
    CHECK_EQ(gs_tips_change(&g_was, &g_st, seen, e, 16), 0);
}

int main(void)
{
    RUN(keys_and_record);
    RUN(board_as_it_stands);
    RUN(change_of_the_board);
    return test_report();
}
