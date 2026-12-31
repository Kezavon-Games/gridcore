/* Tests for core/gc_state.c and core/gc_text.c (state model and text format). */
#include <stdlib.h>

#include "../test.h"
#include "gc_state.h"

static GcState g_a, g_b; /* large: keep off the stack */
static char g_buf[16384];

static GcPawn make_pawn(int32_t id, const char *type, int x, int y, int hp, int team, unsigned flags)
{
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = id;
    snprintf(p.type, sizeof p.type, "%s", type);
    p.pos.x = (int8_t)x;
    p.pos.y = (int8_t)y;
    p.health = (int16_t)hp;
    p.team = (int8_t)team;
    p.flags = (uint32_t)flags;
    return p;
}

static void sample(GcState *st)
{
    gc_state_init(st, 8, 8, 1234);
    st->turn = 2;
    st->team = 1;
    st->power = 5;
    gc_tile(st, (GcPoint){ 7, 1 })->terrain = 4;
    gc_tile(st, (GcPoint){ 7, 1 })->health = 2;
    gc_tile(st, (GcPoint){ 2, 6 })->flags = GC_TILE_FIRE;
    GcPawn p = make_pawn(101, "Hornet1", 2, 7, 1, 6, GC_PAWN_FLYING);
    gc_pawn_add(st, &p);
    p = make_pawn(0, "PunchMech", -1, -1, 3, 1, GC_PAWN_MECH | GC_PAWN_ACTIVE);
    p.boosted = 1; /* state text 'boost' */
    gc_pawn_add(st, &p);
}

TEST(init_rejects_bad_size)
{
    CHECK(gc_state_init(&g_a, 0, 8, 1) != 0);
    CHECK(gc_state_init(&g_a, 9, 8, 1) != 0);
    CHECK_EQ(gc_state_init(&g_a, 8, 8, 1), 0);
}

TEST(tiles_and_bounds)
{
    gc_state_init(&g_a, 8, 6, 1);
    CHECK(gc_tile(&g_a, (GcPoint){ 7, 5 }) != NULL);
    CHECK(gc_tile(&g_a, (GcPoint){ 8, 0 }) == NULL);
    CHECK(gc_tile(&g_a, (GcPoint){ 0, 6 }) == NULL);
    CHECK(gc_tile(&g_a, (GcPoint){ -1, 0 }) == NULL);
    CHECK(gc_tile(&g_a, (GcPoint){ 3, 2 }) == &g_a.tiles[2 * 8 + 3]);
}

TEST(pawns_sorted_unique_removable)
{
    sample(&g_a);
    CHECK_EQ(g_a.pawn_count, 2);
    CHECK_EQ(g_a.pawns[0].id, 0);
    CHECK_EQ(g_a.pawns[1].id, 101);
    GcPawn dup = make_pawn(0, "X", 0, 0, 1, 1, 0);
    CHECK(gc_pawn_add(&g_a, &dup) == NULL);
    CHECK(gc_pawn_at(&g_a, (GcPoint){ 2, 7 }) == gc_pawn_find(&g_a, 101));
    CHECK_EQ(gc_pawn_remove(&g_a, 0), 0);
    CHECK_EQ(gc_pawn_remove(&g_a, 0), -1);
    CHECK_EQ(g_a.pawn_count, 1);
    CHECK_EQ(g_a.pawns[0].id, 101);
}

/* a new unit never gets the number of one that is gone (tester 2026-12-26: an
   Arachnoid had the number of the Vek that its shot killed) */
TEST(pawn_numbers_once)
{
    GcState st;
    GcPawn p;
    gc_state_init(&st, 8, 8, 1);
    CHECK_EQ(gc_pawn_next_id(&st, 1000), 1000);
    memset(&p, 0, sizeof p);
    snprintf(p.type, sizeof p.type, "A");
    p.health = 1;
    p.id = 3;
    CHECK(gc_pawn_add(&st, &p) != NULL);
    CHECK_EQ(gc_pawn_next_id(&st, 1000), 1000);
    p.id = 1007;
    CHECK(gc_pawn_add(&st, &p) != NULL);
    CHECK_EQ(gc_pawn_next_id(&st, 1000), 1008);
    CHECK_EQ(gc_pawn_remove(&st, 1007), 0);
    CHECK_EQ(gc_pawn_next_id(&st, 1000), 1008);
    st.spawn_count = 1;
    st.spawns[0].id = 1010;
    CHECK_EQ(gc_pawn_next_id(&st, 1000), 1011);
}

TEST(pawn_capacity)
{
    gc_state_init(&g_a, 8, 8, 1);
    for (int i = 0; i < GC_PAWN_MAX; i++) {
        GcPawn p = make_pawn(GC_PAWN_MAX - i, "T", 0, 0, 1, 1, 0); /* reverse order */
        CHECK(gc_pawn_add(&g_a, &p) != NULL);
    }
    GcPawn p = make_pawn(999, "T", 0, 0, 1, 1, 0);
    CHECK(gc_pawn_add(&g_a, &p) == NULL);
    for (int i = 1; i < GC_PAWN_MAX; i++)
        CHECK(g_a.pawns[i - 1].id < g_a.pawns[i].id);
}

TEST(rng_deterministic_and_bounded)
{
    GcRng a, b;
    gc_rng_seed(&a, 42);
    gc_rng_seed(&b, 42);
    for (int i = 0; i < 1000; i++)
        CHECK_EQ(gc_rng_next(&a), gc_rng_next(&b));
    gc_rng_seed(&b, 43);
    CHECK(gc_rng_next(&a) != gc_rng_next(&b));
    int seen[6] = { 0 };
    for (int i = 0; i < 6000; i++) {
        uint32_t v = gc_rng_below(&a, 6);
        CHECK(v < 6);
        seen[v]++;
    }
    for (int i = 0; i < 6; i++)
        CHECK(seen[i] > 800 && seen[i] < 1200);
    CHECK_EQ(gc_rng_below(&a, 1), 0);
}

TEST(text_round_trip)
{
    sample(&g_a);
    gc_rng_next(&g_a.rng);
    g_a.snow = (uint64_t)1 << (1 * GC_BOARD_MAX + 2) | 1u; /* Z10 */
    g_a.lava = (uint64_t)1 << (6 * GC_BOARD_MAX + 1); /* L1 */
    g_a.spent = (uint64_t)1 << (3 * GC_BOARD_MAX + 7); /* I4 */
    g_a.pawns[0].mites = 1; /* N1 */
    gc_tele_add(&g_a, (GcPoint){ 0, 1 }, (GcPoint){ 1, 0 }); /* TP1 */
    size_t n = gc_state_write(&g_a, g_buf, sizeof g_buf);
    CHECK(n > 0 && n < sizeof g_buf);
    CHECK_EQ(strlen(g_buf), n);
    GcParseError err;
    size_t used = gc_state_read(&g_b, g_buf, n, &err);
    CHECK_EQ(used, n);
    CHECK_EQ(err.line, 0);
    CHECK(gc_state_equal(&g_a, &g_b));
    CHECK_EQ(g_b.tele_count, 2);
    char again[16384];
    gc_state_write(&g_b, again, sizeof again);
    CHECK_STR(again, g_buf);
}

TEST(text_write_reports_needed_size)
{
    sample(&g_a);
    size_t full = gc_state_write(&g_a, g_buf, sizeof g_buf);
    char small[16];
    CHECK_EQ(gc_state_write(&g_a, small, sizeof small), full);
    CHECK_EQ(strlen(small), sizeof small - 1);
    CHECK_EQ(gc_state_write(&g_a, NULL, 0), full);
}

TEST(text_two_states_in_one_buffer)
{
    sample(&g_a);
    size_t n1 = gc_state_write(&g_a, g_buf, sizeof g_buf);
    g_a.turn = 3;
    gc_state_write(&g_a, g_buf + n1, sizeof g_buf - n1);
    size_t total = strlen(g_buf);
    GcParseError err;
    size_t used = gc_state_read(&g_b, g_buf, total, &err);
    CHECK_EQ(used, n1);
    CHECK_EQ(g_b.turn, 2);
    CHECK_EQ(gc_state_read(&g_b, g_buf + used, total - used, &err), total - n1);
    CHECK_EQ(g_b.turn, 3);
}

static void expect_error(const char *text, int line)
{
    GcParseError err;
    CHECK_EQ(gc_state_read(&g_b, text, strlen(text), &err), 0);
    CHECK_EQ(err.line, line);
    CHECK(err.msg[0] != '\0');
}

TEST(text_errors)
{
    expect_error("", 0);
    expect_error("gridcore-state 2\n", 1);
    expect_error("gridcore-state 1\nsize 9 8\n", 2);
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1\n", 3);
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3\n", 4);
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 1 0 0 0 0\n", 5);
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 0 0 0 0 0 7\n", 5);
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 0 0 0 0 0\n"
                 "pawn 1 Bad-Name 0 0 1 1 0\n", 6);
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 0 0 0 0 0\n"
                 "pawn 1 A 0 0 1 1 0\npawn 1 B 0 0 1 1 0\nend\n", 7);
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 0 0 0 0 0\n"
                 "pawn 1 A 9 0 1 1 0\nend\n", 6);
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 0 0 0 0 0\n", 5); /* no end */
}

TEST(text_comments_and_crlf)
{
    const char *text = "# fixture\r\ngridcore-state 1\r\nsize 1 1\r\n\r\nturn 0 6 5\r\nrng 0 0 0 1\r\n"
                       "tile 0 0 3 0 0\r\npawn 7 Hornet1 0 0 3 6 128\r\nend\r\n";
    GcParseError err;
    CHECK_EQ(gc_state_read(&g_b, text, strlen(text), &err), strlen(text));
    CHECK_EQ(g_b.tiles[0].terrain, 3);
    CHECK_EQ(g_b.pawns[0].flags, GC_PAWN_FLYING);
    CHECK_STR(g_b.pawns[0].type, "Hornet1");
}

TEST(text_extra_spaces)
{
    sample(&g_a);
    GcPawn *t = gc_pawn_find(&g_a, 101);
    t->extra_count = 1;
    t->extra[0] = (GcPoint){ 0, 1 };
    size_t n = gc_state_write(&g_a, g_buf, sizeof g_buf);
    CHECK(strstr(g_buf, "pawn 101 Hornet1 2 7 1 6 128\nextra 101 0 1\n") != NULL);
    GcParseError err;
    CHECK_EQ(gc_state_read(&g_b, g_buf, n, &err), n);
    CHECK(gc_state_equal(&g_a, &g_b));
    CHECK(gc_pawn_at(&g_b, (GcPoint){ 2, 8 }) == gc_pawn_find(&g_b, 101)); /* covers its extra tile */
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 0 0 0 0 0\nextra 9 0 1\nend\n", 6);
}

TEST(text_max_health) /* T12: 'maxhp ID N', optional */
{
    sample(&g_a);
    gc_pawn_find(&g_a, 101)->max_health = 3;
    size_t n = gc_state_write(&g_a, g_buf, sizeof g_buf);
    CHECK(strstr(g_buf, "pawn 101 Hornet1 2 7 1 6 128\nmaxhp 101 3\n") != NULL);
    GcParseError err;
    CHECK_EQ(gc_state_read(&g_b, g_buf, n, &err), n);
    CHECK(gc_state_equal(&g_a, &g_b));
    CHECK_EQ(gc_pawn_find(&g_b, 101)->max_health, 3);
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 0 0 0 0 0\nmaxhp 9 2\nend\n", 6);
}

TEST(text_queue_and_history) /* G7 step 6a: 'queue ID DX DY', 'history ID X Y', optional */
{
    sample(&g_a);
    GcPawn *h = gc_pawn_find(&g_a, 101);
    h->flags |= GC_PAWN_QUEUED | GC_PAWN_HISTORY;
    h->queue_dir = (GcPoint){ 0, -1 };
    h->last_target = (GcPoint){ 2, 6 };
    h->queue_seq = 7; /* M1: the queue order */
    g_a.queue_next = 7;
    size_t n = gc_state_write(&g_a, g_buf, sizeof g_buf);
    CHECK(strstr(g_buf, "queue 101 0 -1 7\nhistory 101 2 6\n") != NULL);
    GcParseError err;
    CHECK_EQ(gc_state_read(&g_b, g_buf, n, &err), n);
    const GcPawn *r = gc_pawn_find(&g_b, 101);
    CHECK(r->queue_dir.x == 0 && r->queue_dir.y == -1 && r->last_target.x == 2 && r->last_target.y == 6);
    CHECK((r->flags & (GC_PAWN_QUEUED | GC_PAWN_HISTORY)) == (GC_PAWN_QUEUED | GC_PAWN_HISTORY));
    h->queue_skill = 1; /* the type's second weapon (BotBoss) */
    n = gc_state_write(&g_a, g_buf, sizeof g_buf);
    CHECK(strstr(g_buf, "queue 101 0 -1 7 1\n") != NULL);
    CHECK(!gc_state_equal(&g_a, &g_b));
    CHECK_EQ(gc_state_read(&g_b, g_buf, n, &err), n);
    CHECK(gc_state_equal(&g_a, &g_b));
    /* a history tile off the board, a line without its pawn */
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 0 0 0 0 0\n"
                 "pawn 1 A 0 0 1 6 0\nhistory 1 9 0\nend\n", 7);
    expect_error("gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 0 0 0 0 0\nqueue 9 1 0\nend\n", 6);
}

TEST(text_long_line)
{
    char text[400] = "gridcore-state 1\nsize 1 1\nturn 1 1 5\nrng 1 2 3 4\ntile 0 0 0 0 0";
    size_t n = strlen(text);
    memset(text + n, ' ', 200); /* trailing spaces would be valid if the line were not too long */
    strcpy(text + n + 200, "\nend\n");
    GcParseError err;
    CHECK_EQ(gc_state_read(&g_b, text, strlen(text), &err), 0);
    CHECK_STR(err.msg, "line too long");
}

TEST(diff_first_difference)
{
    char msg[128];
    sample(&g_a);
    g_b = g_a;
    gc_rng_next(&g_b.rng); /* RNG is ignored */
    CHECK_EQ(gc_state_diff(&g_a, &g_b, msg, sizeof msg), 0);
    CHECK_STR(msg, "");
    gc_tile(&g_b, (GcPoint){ 0, 0 })->flags |= GC_TILE_SHIELD; /* recorder v52: not modelled, not compared */
    CHECK_EQ(gc_state_diff(&g_a, &g_b, msg, sizeof msg), 0);
    gc_tile(&g_b, (GcPoint){ 0, 0 })->flags &= (uint16_t)~GC_TILE_SHIELD;
    gc_pawn_find(&g_b, 101)->health = 3;
    gc_tile(&g_b, (GcPoint){ 2, 6 })->flags = 0;
    CHECK_EQ(gc_state_diff(&g_a, &g_b, msg, sizeof msg), 1);
    CHECK_STR(msg, "tile (2,6) flags: expected 1, actual 0"); /* tiles come first */
    gc_tile(&g_b, (GcPoint){ 2, 6 })->flags = GC_TILE_FIRE;
    gc_state_diff(&g_a, &g_b, msg, sizeof msg);
    CHECK_STR(msg, "pawn 101 health: expected 1, actual 3");
    gc_pawn_remove(&g_b, 0);
    gc_state_diff(&g_a, &g_b, msg, sizeof msg);
    CHECK_STR(msg, "pawn 0 PunchMech: expected at (-1,-1), actual missing");
    g_b = g_a;
    GcPawn extra = make_pawn(50, "Scorpion1", 4, 7, 2, 6, GC_PAWN_FIRE);
    gc_pawn_add(&g_b, &extra);
    gc_state_diff(&g_a, &g_b, msg, sizeof msg);
    CHECK_STR(msg, "pawn 50 Scorpion1: expected missing, actual at (4,7)");
    g_b = g_a;
    g_b.power = 4;
    gc_state_diff(&g_a, &g_b, msg, sizeof msg);
    CHECK_STR(msg, "power: expected 5, actual 4");
}

int main(void)
{
    RUN(init_rejects_bad_size);
    RUN(tiles_and_bounds);
    RUN(pawns_sorted_unique_removable);
    RUN(pawn_numbers_once);
    RUN(pawn_capacity);
    RUN(rng_deterministic_and_bounded);
    RUN(text_round_trip);
    RUN(text_write_reports_needed_size);
    RUN(text_two_states_in_one_buffer);
    RUN(text_errors);
    RUN(text_comments_and_crlf);
    RUN(text_long_line);
    RUN(text_extra_spaces);
    RUN(text_max_health);
    RUN(text_queue_and_history);
    RUN(diff_first_difference);
    return test_report();
}
