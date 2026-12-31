/* Tests for core/gc_ai.c. The numbers of the first test are a measured enemy
 * choice (clean board g5f_2, log 0334, decision 2: docs/research/g5-enemy-choice.md). */
#include <string.h>

#include "../test.h"
#include "gc_ai.h"

static GcAiOption opt(int x, int y, double pos, int tx, int ty, double score)
{
    GcAiOption o;
    memset(&o, 0, sizeof o);
    o.tile = (GcPoint){ (int8_t)x, (int8_t)y };
    o.pos = pos;
    if (tx >= 0) {
        o.ntargets = 1;
        o.targets[0] = (GcPoint){ (int8_t)tx, (int8_t)ty };
        o.scores[0] = score;
    }
    return o;
}

static int build(GcAiOption *o)
{
    int n = 0;
    /* given out of order: the function sorts (x, then y, the start tile last) */
    o[n++] = opt(6, 2, 5, 5, 2, 5); /* the start tile, best target (5, 2) */
    o[n++] = opt(6, 3, 5, 5, 3, 5);
    o[n++] = opt(4, 2, 5, 3, 2, 5);
    o[n++] = opt(5, 1, 5, 4, 1, 5);
    o[n++] = opt(5, 3, 5, 4, 3, 5);
    o[n++] = opt(6, 1, 5, 5, 1, 5);
    o[n++] = opt(5, 2, 5, 4, 2, 5);
    o[n++] = opt(6, 4, 5, 6, 5, 0); /* total 5: not tied, best target 0: not counted in P */
    return n;
}

TEST(measured_choice_with_the_start_tile_rule)
{
    GcAiOption o[16];
    int n = build(o);
    GcPoint hist = { 5, 2 };
    GcAiChoice c;
    CHECK_EQ(gc_ai_choose(o, n, (GcPoint){ 6, 2 }, &hist, 8, 8, 15215, &c), 0);
    CHECK_EQ(c.draws, 7);
    CHECK_EQ(c.ties, 6); /* not the start tile: its target is the last one */
    CHECK(c.tile.x == 6 && c.tile.y == 1); /* the game's end tile */
    CHECK_EQ((int)c.next_seed, 2040);      /* the next enemy's measured seed */
    CHECK(c.target.x == 5 && c.target.y == 1);
    CHECK_EQ(c.flags, 0);
}

TEST(no_history_keeps_the_start_tile)
{
    GcAiOption o[16];
    int n = build(o);
    GcAiChoice c;
    CHECK_EQ(gc_ai_choose(o, n, (GcPoint){ 6, 2 }, NULL, 8, 8, 15215, &c), 0);
    CHECK_EQ(c.ties, 7);
    CHECK(c.tile.x == 5 && c.tile.y == 2); /* 25510 % 7 = 2 */
}

TEST(draws)
{
    CHECK_EQ(gc_ai_draw(7, 0), 61);
    CHECK_EQ(gc_ai_draw(15215, 7), 25510);
}

TEST(flags)
{
    GcAiOption o[4];
    GcAiChoice c;
    /* no option has a target: the first draw picks, the second is the next seed */
    o[0] = opt(1, 1, 4, -1, 0, 0);
    o[1] = opt(2, 1, 4, -1, 0, 0);
    CHECK_EQ(gc_ai_choose(o, 2, (GcPoint){ 1, 1 }, NULL, 8, 8, 7, &c), 0);
    CHECK(c.flags & GC_AI_NO_WEAPON);
    CHECK_EQ(c.draws, 0);
    CHECK_EQ((int)c.next_seed, gc_ai_draw(7, 1));
    CHECK(c.tile.x == (61 % 2 == 0 ? 2 : 1)); /* order: (2, 1), then the start (1, 1) */
    /* two best targets: the tile's own draw takes one (61 % 2 = 1: the second), flagged */
    o[0] = opt(3, 3, 5, 3, 2, 5);
    o[0].ntargets = 2;
    o[0].targets[1] = (GcPoint){ 2, 3 };
    o[0].scores[1] = 5;
    CHECK_EQ(gc_ai_choose(o, 1, (GcPoint){ 4, 4 }, NULL, 8, 8, 7, &c), 0);
    CHECK(c.flags & GC_AI_TARGET_TIE);
    CHECK(c.target.x == 2 && c.target.y == 3);
    /* an edge tile (x = max) at the top total */
    o[0] = opt(7, 3, 5, 6, 3, 5);
    CHECK_EQ(gc_ai_choose(o, 1, (GcPoint){ 6, 3 }, NULL, 8, 8, 7, &c), 0);
    CHECK(c.flags & GC_AI_EDGE_TOP);
    CHECK_EQ(gc_ai_choose(o, 0, (GcPoint){ 6, 3 }, NULL, 8, 8, 7, &c), -1);
    /* the last target scores 1 less, from every tile */
    GcPoint hist = { 2, 3 };
    o[0] = opt(2, 2, 5, 2, 3, 5); /* the start tile: 9, still the best: it stays */
    o[1] = opt(3, 2, 2, 3, 3, 1);
    CHECK_EQ(gc_ai_choose(o, 2, (GcPoint){ 2, 2 }, &hist, 8, 8, 7, &c), 0);
    CHECK(c.tile.x == 2 && c.target.x == 2 && c.target.y == 3);
    o[0] = opt(2, 2, 5, 2, 3, 5); /* with a second best target it takes that one */
    o[0].ntargets = 2;
    o[0].targets[1] = (GcPoint){ 1, 2 };
    o[0].scores[1] = 5;
    for (uint32_t seed = 0; seed < 50; seed++) {
        CHECK_EQ(gc_ai_choose(o, 1, (GcPoint){ 2, 2 }, &hist, 8, 8, seed, &c), 0);
        CHECK(c.target.x == 1 && c.target.y == 2);
    }
    for (uint32_t seed = 0; seed < 50; seed++) {
        o[0] = opt(3, 2, 5, 3, 3, 5);
        o[1] = opt(4, 4, 5, 2, 3, 5); /* another tile with the last target loses its tie */
        CHECK_EQ(gc_ai_choose(o, 2, (GcPoint){ 6, 6 }, &hist, 8, 8, seed, &c), 0);
        CHECK(c.tile.x == 3 && c.ties == 1);
    }
}

/* G5 result 14, board g5b_1, decision 4 (a Hornet2 on (2, 6)): measured
   end tiles and next seeds. Totals 10 (four tiles), 9.5 (= 9) and then 15. */
static int second_board(GcAiOption *o)
{
    int n = 0;
    o[n++] = opt(0, 3, 0, 0, 2, 0);
    o[n++] = opt(1, 2, 5, 1, 1, -2);
    o[n++] = opt(1, 3, 5, 2, 3, 3);
    o[n++] = opt(1, 6, 4, 2, 6, 5);
    o[n++] = opt(2, 1, 5, 2, 0, 5);
    o[n++] = opt(2, 2, 4.5, 2, 1, 5);
    o[n++] = opt(2, 4, 5, 3, 4, 5);
    o[n++] = opt(4, 3, 5, 5, 3, 5);
    o[n++] = opt(4, 4, 5, 5, 4, 5);
    o[n++] = opt(5, 5, 5, 5, 4, 10);
    o[n++] = opt(5, 6, 4, 5, 5, 5);
    o[n++] = opt(2, 6, 5, 3, 6, 3);
    return n;
}

TEST(the_second_list_is_taken_on_a_multiple_of_4)
{
    GcAiOption o[16];
    GcAiChoice c;
    int hits = 0;
    for (uint32_t seed = 0; seed < 4000; seed++) {
        int n = second_board(o);
        CHECK_EQ(gc_ai_choose(o, n, (GcPoint){ 2, 6 }, NULL, 8, 8, seed, &c), 0);
        CHECK_EQ(c.draws, 10); /* the tiles with a positive target */
        CHECK_EQ(c.ties, 1);
        if (gc_ai_draw(seed, 11) % 4) {
            CHECK(c.tile.x == 5 && c.tile.y == 5 && !(c.flags & GC_AI_SECOND));
            CHECK_EQ((int)c.next_seed, gc_ai_draw(seed, 12));
            continue;
        }
        /* 4.5 + 5 is 9, not 10: four tiles */
        static const GcPoint t[4] = { { 2, 1 }, { 2, 4 }, { 4, 3 }, { 4, 4 } };
        GcPoint w = t[gc_ai_draw(seed, 12) % 4];
        CHECK(c.tile.x == w.x && c.tile.y == w.y && (c.flags & GC_AI_SECOND));
        CHECK_EQ((int)c.next_seed, gc_ai_draw(seed, 13));
        hits++;
    }
    CHECK(hits > 850 && hits < 1150);
}

TEST(a_second_list_of_5_or_less_is_refused)
{
    GcAiOption o[4];
    GcAiChoice c;
    for (uint32_t seed = 0; seed < 400; seed++) {
        o[0] = opt(1, 3, 5, 1, 2, 0);
        o[1] = opt(1, 5, 5, 1, 4, 0);
        o[2] = opt(4, 4, 5, 4, 3, 5);
        CHECK_EQ(gc_ai_choose(o, 3, (GcPoint){ 2, 7 }, NULL, 8, 8, seed, &c), 0);
        CHECK(c.tile.x == 4 && c.tile.y == 4);
        /* 1 target draw, the pick, the coin, and on a hit one draw per refused tile */
        CHECK_EQ((int)c.next_seed, gc_ai_draw(seed, gc_ai_draw(seed, 2) % 4 == 0 ? 5 : 3));
        o[0] = opt(0, 3, 10, 1, 2, 0); /* on the x = 0 edge: no second list, no coin */
        o[1] = opt(4, 4, 10, 4, 3, 5);
        CHECK_EQ(gc_ai_choose(o, 2, (GcPoint){ 2, 7 }, NULL, 8, 8, seed, &c), 0);
        CHECK(c.tile.x == 4 && (int)c.next_seed == gc_ai_draw(seed, 2));
        static const GcPoint edge[3] = { { 1, 0 }, { 1, 7 }, { 0, 5 } };
        for (int k = 0; k < 3; k++) { /* nor any other edge (G5 result 15) */
            o[0] = opt(edge[k].x, edge[k].y, 9, 1, 2, 0);
            o[1] = opt(4, 4, 10, 4, 3, 5);
            CHECK_EQ(gc_ai_choose(o, 2, (GcPoint){ 2, 7 }, NULL, 8, 8, seed, &c), 0);
            CHECK(c.tile.x == 4 && (int)c.next_seed == gc_ai_draw(seed, 2));
        }
    }
}

/* G5 result 15: a weapon that tests a unit on each target (GetDeployLocScore)
   uses draws before the tile's own draw */
TEST(draws_of_tested_units_come_first)
{
    GcAiOption o[4];
    GcAiChoice c;
    for (uint32_t seed = 0; seed < 200; seed++) {
        for (int i = 0; i < 2; i++) {
            o[i] = opt(3 + i, 3, 5, 3, 2, 5);
            o[i].ntargets = 2;
            o[i].targets[1] = (GcPoint){ 2, 3 };
            o[i].scores[1] = 5;
            o[i].pre = 6;
        }
        CHECK_EQ(gc_ai_choose(o, 2, (GcPoint){ 6, 6 }, NULL, 8, 8, seed, &c), 0);
        int k = gc_ai_draw(seed, 14) % 2; /* 6 + 1 + 6 + 1 draws, then the pick */
        CHECK_EQ(c.tile.x, 3 + k);
        CHECK_EQ(c.target.x, gc_ai_draw(seed, k ? 13 : 6) % 2 ? 2 : 3);
        CHECK_EQ((int)c.next_seed, gc_ai_draw(seed, 15));
    }
}

int main(void)
{
    RUN(measured_choice_with_the_start_tile_rule);
    RUN(no_history_keeps_the_start_tile);
    RUN(draws);
    RUN(flags);
    RUN(the_second_list_is_taken_on_a_multiple_of_4);
    RUN(a_second_list_of_5_or_less_is_refused);
    RUN(draws_of_tested_units_come_first);
    return test_report();
}
