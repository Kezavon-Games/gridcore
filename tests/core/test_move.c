/* Tests for core/gc_move.c: unit tests per rule, then a differential test
 * against the engine's Board:GetReachable lists in fixture files.
 * Usage: test_core_move [FIXTURE...] */
#include <stdlib.h>

#include "../test.h"
#include "gc_move.h"

static GcState g_st;
static GcPointSet g_set;
static int g_unverified;

/* Known gaps: FIXTURE.reach-exceptions, lines "STATE PAWN reason". */
#define MAX_REACH_EXC 64
static long g_rexc_state[MAX_REACH_EXC], g_rexc_pawn[MAX_REACH_EXC];
static int g_rexc_n, g_rexc_hit[MAX_REACH_EXC];

static void board(int w, int h)
{
    gc_state_init(&g_st, w, h, 1);
    g_st.turn = 1;
}

static void put_pawn(int32_t id, int x, int y, int team, unsigned flags)
{
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = id;
    snprintf(p.type, sizeof p.type, "T%d", (int)id);
    p.pos.x = (int8_t)x;
    p.pos.y = (int8_t)y;
    p.health = 3;
    p.team = (int8_t)team;
    p.flags = (uint32_t)flags;
    gc_pawn_add(&g_st, &p);
}

static void terrain(int x, int y, int t)
{
    gc_tile(&g_st, (GcPoint){ (int8_t)x, (int8_t)y })->terrain = (int8_t)t;
}

static int has(int x, int y)
{
    return gc_point_set_has(&g_set, (GcPoint){ (int8_t)x, (int8_t)y });
}

TEST(speed_limits_steps)
{
    board(8, 8);
    put_pawn(1, 3, 3, 1, GC_PAWN_MECH);
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 18, &g_set), GC_REACH_OK);
    CHECK_EQ(g_set.count, 12); /* diamond of radius 2 without the centre */
    CHECK(has(3, 1) && has(5, 3) && has(2, 2));
    CHECK(!has(3, 3) && !has(3, 0) && !has(5, 4));
    CHECK_EQ(gc_reachable(&g_st, 1, 0, 18, &g_set), GC_REACH_OK);
    CHECK_EQ(g_set.count, 0);
}

TEST(mountains_and_buildings_block_ground)
{
    board(5, 1);
    put_pawn(1, 0, 0, 1, GC_PAWN_MECH);
    terrain(1, 0, 4);
    CHECK_EQ(gc_reachable(&g_st, 1, 4, 18, &g_set), GC_REACH_OK);
    CHECK_EQ(g_set.count, 0);
    terrain(1, 0, 1);
    gc_reachable(&g_st, 1, 4, 18, &g_set);
    CHECK_EQ(g_set.count, 0);
    terrain(1, 0, 6); /* forest is passable */
    gc_reachable(&g_st, 1, 4, 18, &g_set);
    CHECK_EQ(g_set.count, 4);
}

TEST(water_needs_profile_bit_2)
{
    board(3, 1);
    put_pawn(1, 0, 0, 1, GC_PAWN_MECH);
    terrain(1, 0, 3);
    gc_reachable(&g_st, 1, 3, 18, &g_set);
    CHECK(has(1, 0) && has(2, 0));
    put_pawn(2, 2, 0, 6, 0);
    gc_state_init(&g_st, 3, 1, 1);
    put_pawn(2, 0, 0, 6, 0);
    terrain(1, 0, 3);
    gc_reachable(&g_st, 2, 3, 96, &g_set);
    CHECK_EQ(g_set.count, 0);
}

TEST(enemies_block_allies_do_not)
{
    board(4, 1);
    g_st.turn = 1;
    put_pawn(1, 0, 0, 1, GC_PAWN_MECH);
    put_pawn(2, 1, 0, 1, GC_PAWN_MECH); /* ally: pass through, cannot stop */
    gc_reachable(&g_st, 1, 3, 18, &g_set);
    CHECK(!has(1, 0) && has(2, 0) && has(3, 0));
    gc_pawn_find(&g_st, 2)->team = 6; /* enemy: blocks */
    gc_reachable(&g_st, 1, 3, 18, &g_set);
    CHECK_EQ(g_set.count, 0);
    gc_pawn_find(&g_st, 2)->team = 1;
    gc_pawn_find(&g_st, 2)->flags = GC_PAWN_NONGRID; /* allied NonGrid: blocks */
    gc_reachable(&g_st, 1, 3, 18, &g_set);
    CHECK_EQ(g_set.count, 0);
}

TEST(move_path_follows_the_reach_rules)
{
    GcPoint path[16];
    board(4, 2);
    put_pawn(1, 0, 0, 1, GC_PAWN_MECH);
    put_pawn(2, 1, 0, 1, GC_PAWN_MECH); /* ally: the path passes through it (M4) */
    CHECK_EQ(gc_move_path(&g_st, 1, 3, 18, (GcPoint){ 2, 0 }, path, 16), 2);
    CHECK(path[0].x == 1 && path[0].y == 0 && path[1].x == 2 && path[1].y == 0);
    gc_pawn_find(&g_st, 2)->team = 6; /* enemy: around it by row 1 */
    CHECK_EQ(gc_move_path(&g_st, 1, 4, 18, (GcPoint){ 2, 0 }, path, 16), 4);
    CHECK(path[0].x == 0 && path[0].y == 1 && path[3].x == 2 && path[3].y == 0);
    CHECK_EQ(gc_move_path(&g_st, 1, 3, 18, (GcPoint){ 2, 0 }, path, 16), 0); /* too far */
    terrain(1, 1, 4); /* a mountain closes row 1 */
    CHECK_EQ(gc_move_path(&g_st, 1, 4, 18, (GcPoint){ 2, 0 }, path, 16), 0);
    CHECK_EQ(gc_move_path(&g_st, 1, 4, 97, (GcPoint){ 2, 0 }, path, 16), 2); /* a flyer */
    CHECK_EQ(gc_move_path(&g_st, 1, 4, 97, (GcPoint){ 0, 0 }, path, 16), 0); /* the start tile */
    gc_pawn_find(&g_st, 1)->flags |= GC_PAWN_JUMPER;
    CHECK_EQ(gc_move_path(&g_st, 1, 4, 97, (GcPoint){ 2, 0 }, path, 16), 0); /* no ground path */
}

TEST(path_ties_go_left_up_down_right) /* M15 (lab probe 2026-12-22: 42>00 LLLLUU, 42>54 DDR, 42>50 UUR) */
{
    static const struct { int x, y; const char *want; } c[] = { { 0, 0, "LLLLUU" }, { 2, 3, "LLD" }, { 5, 4, "DDR" }, { 5, 0, "UUR" } };
    board(8, 8);
    put_pawn(1, 4, 2, 6, 0);
    for (int i = 0; i < 4; i++) {
        GcPoint path[16], at = { 4, 2 };
        char got[17] = "";
        int n = gc_move_path(&g_st, 1, 16, 97, (GcPoint){ (int8_t)c[i].x, (int8_t)c[i].y }, path, 16);
        for (int k = 0; k < n; at = path[k++])
            got[k] = path[k].x < at.x ? 'L' : path[k].x > at.x ? 'R' : path[k].y < at.y ? 'U' : 'D';
        got[n] = 0;
        CHECK_STR(got, c[i].want);
    }
}

TEST(extra_spaces_are_occupied)
{
    board(3, 3);
    put_pawn(1, 0, 1, 1, GC_PAWN_MECH);
    put_pawn(2, 1, 0, 1, 0); /* covers (1,0) and (1,1) */
    GcPawn *train = gc_pawn_find(&g_st, 2);
    train->extra_count = 1;
    train->extra[0] = (GcPoint){ 0, 1 };
    gc_reachable(&g_st, 1, 2, 18, &g_set);
    CHECK(!has(1, 1) && !has(1, 0));
    CHECK(has(2, 1)); /* passable: same team */
}

TEST(sand_ice_and_terrain_2_are_passable)
{
    board(3, 1);
    put_pawn(1, 0, 0, 1, GC_PAWN_MECH);
    terrain(1, 0, 7);
    terrain(2, 0, 2);
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 18, &g_set), GC_REACH_OK);
    CHECK(has(1, 0) && has(2, 0));
    terrain(1, 0, 5); /* M9: ice */
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 18, &g_set), GC_REACH_OK);
    CHECK(has(1, 0) && has(2, 0));
}

TEST(deploying_mechs_do_not_block)
{
    board(3, 1);
    g_st.turn = 0;
    put_pawn(9, 0, 0, 6, 0);
    put_pawn(1, 1, 0, 1, GC_PAWN_MECH | GC_PAWN_ACTIVE);
    gc_reachable(&g_st, 9, 2, 96, &g_set);
    CHECK(has(2, 0) && !has(1, 0));
    gc_pawn_find(&g_st, 1)->flags = GC_PAWN_MECH; /* placed: blocks again */
    gc_reachable(&g_st, 9, 2, 96, &g_set);
    CHECK_EQ(g_set.count, 0);
}

TEST(flyers_pass_all_but_not_stop_on_buildings)
{
    board(4, 1);
    put_pawn(5, 0, 0, 6, GC_PAWN_FLYING);
    terrain(1, 0, 1);
    terrain(2, 0, 3);
    put_pawn(1, 3, 0, 1, GC_PAWN_MECH);
    CHECK_EQ(gc_reachable(&g_st, 5, 3, 97, &g_set), GC_REACH_OK);
    CHECK(!has(1, 0) && has(2, 0) && !has(3, 0));
    terrain(2, 0, 4); /* flyers do not stop on mountains either */
    CHECK_EQ(gc_reachable(&g_st, 5, 3, 97, &g_set), GC_REACH_OK);
    CHECK(!has(2, 0));
    terrain(2, 0, 14); /* lava: no evidence */
    CHECK_EQ(gc_reachable(&g_st, 5, 3, 97, &g_set), GC_REACH_UNVERIFIED);
}

TEST(chasm_blocks_ground_not_flyers) /* M8 */
{
    board(3, 1);
    put_pawn(1, 0, 0, 1, GC_PAWN_MECH);
    terrain(1, 0, 9);
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 18, &g_set), GC_REACH_OK);
    CHECK_EQ(g_set.count, 0); /* cannot stop on it or pass it */
    gc_pawn_find(&g_st, 1)->flags = GC_PAWN_FLYING;
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 97, &g_set), GC_REACH_OK);
    CHECK(has(1, 0) && has(2, 0));
}

TEST(jumpers_land_within_range_over_anything) /* M10 */
{
    board(5, 1);
    put_pawn(1, 0, 0, 6, GC_PAWN_JUMPER);
    put_pawn(2, 1, 0, 1, GC_PAWN_MECH); /* an enemy next to it: a ground pawn could not pass */
    terrain(2, 0, 4);                   /* mountain */
    CHECK_EQ(gc_reachable(&g_st, 1, 4, 102, &g_set), GC_REACH_OK);
    CHECK_EQ(g_set.count, 2);
    CHECK(has(3, 0) && has(4, 0)); /* not on the pawn or the mountain */
    terrain(3, 0, 3);              /* water */
    terrain(4, 0, 1);              /* building */
    CHECK_EQ(gc_reachable(&g_st, 1, 4, 102, &g_set), GC_REACH_OK);
    CHECK_EQ(g_set.count, 0);
    terrain(4, 0, 9); /* chasm: refused (G1) */
    CHECK_EQ(gc_reachable(&g_st, 1, 4, 102, &g_set), GC_REACH_OK);
    CHECK_EQ(g_set.count, 0);
    terrain(4, 0, 7); /* sand: allowed (G1) */
    CHECK_EQ(gc_reachable(&g_st, 1, 4, 102, &g_set), GC_REACH_OK);
    CHECK(g_set.count == 1 && has(4, 0));
    terrain(4, 0, 0);
    CHECK_EQ(gc_reachable(&g_st, 1, 4, 96, &g_set), GC_REACH_UNVERIFIED); /* jumper profile other than 102 */
}

TEST(burrowers_jump_but_not_onto_ice) /* M13 */
{
    board(5, 1);
    put_pawn(1, 0, 0, 6, 0); /* no Jumper flag: profile 103 decides */
    put_pawn(2, 1, 0, 1, GC_PAWN_MECH);
    terrain(2, 0, 4); /* mountain between */
    terrain(3, 0, 5); /* ice */
    CHECK_EQ(gc_reachable(&g_st, 1, 4, 103, &g_set), GC_REACH_OK);
    CHECK(g_set.count == 1 && has(4, 0));
    terrain(4, 0, 9); /* chasm */
    CHECK_EQ(gc_reachable(&g_st, 1, 4, 103, &g_set), GC_REACH_OK);
    CHECK_EQ(g_set.count, 0);
}

TEST(profile_20_passes_pawns_and_enters_water) /* M14 */
{
    board(4, 1);
    put_pawn(1, 0, 0, 1, GC_PAWN_MECH);
    put_pawn(2, 1, 0, 6, 0); /* an enemy */
    terrain(2, 0, 3);        /* water */
    CHECK_EQ(gc_reachable(&g_st, 1, 3, 20, &g_set), GC_REACH_OK);
    CHECK(g_set.count == 2 && has(2, 0) && has(3, 0)); /* not on the enemy's tile */
    CHECK_EQ(gc_reachable(&g_st, 1, 3, 96, &g_set), GC_REACH_OK);
    CHECK_EQ(g_set.count, 0); /* other profiles: the enemy blocks */
}

TEST(destroyed_pawn_over_chasm_does_not_block) /* M12 */
{
    board(3, 1);
    put_pawn(1, 0, 0, 6, GC_PAWN_FLYING);
    put_pawn(2, 1, 0, 1, GC_PAWN_MECH | GC_PAWN_DEAD);
    g_st.pawns[1].health = 0;
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 97, &g_set), GC_REACH_OK);
    CHECK(!has(1, 0)); /* a wreck on road blocks the tile (D12) */
    terrain(1, 0, 9);  /* the wreck is over a chasm */
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 97, &g_set), GC_REACH_OK);
    CHECK(has(1, 0));
}

TEST(unverified_cases_are_reported)
{
    board(3, 1);
    put_pawn(1, 0, 0, 1, GC_PAWN_MECH);
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 18, &g_set), GC_REACH_OK);
    terrain(1, 0, 14); /* lava */
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 18, &g_set), GC_REACH_UNVERIFIED);
    terrain(1, 0, 0);
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 5, &g_set), GC_REACH_UNVERIFIED); /* profile never seen */
    CHECK_EQ(gc_reachable(&g_st, 77, 2, 18, &g_set), GC_REACH_BAD_PAWN);
    gc_pawn_find(&g_st, 1)->pos = (GcPoint){ -1, -1 };
    CHECK_EQ(gc_reachable(&g_st, 1, 2, 18, &g_set), GC_REACH_BAD_PAWN);
}

/* ---- differential test against recorded GetReachable lists ---- */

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

/* Check one "reach ID SPEED PROF N x y ..." line against the core. */
static int check_reach_line(const char *path, int state_no, const char *line)
{
    char *p;
    long id = strtol(line + 6, &p, 10), speed = strtol(p, &p, 10), prof = strtol(p, &p, 10), n = strtol(p, &p, 10);
    GcPointSet exp = { 0 };
    for (long i = 0; i < n && i < GC_BOARD_MAX * GC_BOARD_MAX; i++) {
        exp.tiles[i].x = (int8_t)strtol(p, &p, 10);
        exp.tiles[i].y = (int8_t)strtol(p, &p, 10);
        exp.count++;
    }
    int rc = gc_reachable(&g_st, (int32_t)id, (int)speed, (int)prof, &g_set);
    if (rc == GC_REACH_UNVERIFIED)
        g_unverified++;
    int same = rc >= 0 && g_set.count == exp.count;
    for (int i = 0; same && i < exp.count; i++)
        same = gc_point_set_has(&g_set, exp.tiles[i]);
    if (!same) {
        const char *type = "?";
        for (int i = 0; i < g_st.pawn_count; i++)
            if (g_st.pawns[i].id == id)
                type = g_st.pawns[i].type;
        fprintf(stderr, "%s: state %d: pawn %ld %s speed %ld profile %ld: reach differs (rc %d)\n", path, state_no, id,
                type, speed, prof, rc);
        for (int i = 0; i < exp.count; i++)
            if (!gc_point_set_has(&g_set, exp.tiles[i]))
                fprintf(stderr, "    expected (%d,%d), core misses it\n", exp.tiles[i].x, exp.tiles[i].y);
        for (int i = 0; i < g_set.count; i++)
            if (!gc_point_set_has(&exp, g_set.tiles[i]))
                fprintf(stderr, "    core gives (%d,%d), engine does not\n", g_set.tiles[i].x, g_set.tiles[i].y);
    }
    return same;
}

static void load_reach_exceptions(const char *fixture)
{
    char path[512];
    snprintf(path, sizeof path, "%s.reach-exceptions", fixture);
    g_rexc_n = 0;
    memset(g_rexc_hit, 0, sizeof g_rexc_hit);
    size_t len;
    char *t = read_all(path, &len);
    if (!t)
        return;
    for (char *line = strtok(t, "\n"); line && g_rexc_n < MAX_REACH_EXC; line = strtok(NULL, "\n")) {
        char *end;
        if (line[0] == '#')
            continue;
        g_rexc_state[g_rexc_n] = strtol(line, &end, 10);
        g_rexc_pawn[g_rexc_n++] = strtol(end, NULL, 10);
    }
    free(t);
}

static int reach_exception(int state_no, const char *line)
{
    long id = strtol(line + 6, NULL, 10);
    for (int i = 0; i < g_rexc_n; i++)
        if (g_rexc_state[i] == state_no && g_rexc_pawn[i] == id)
            return i;
    return -1;
}

/* Evidence tiers ('# tier A|B' lines from fixture.py): A = unaltered play,
 * B = parts where the recorder acted. Listed lists are not counted. */
static int g_tier, g_tier_lines[2], g_tier_ok[2];

static void check_fixture(const char *path)
{
    size_t len = 0;
    char *text = read_all(path, &len);
    CHECK(text != NULL);
    if (!text)
        return;
    size_t pos = 0;
    int states = 0, lines = 0, ok = 0, known = 0;
    load_reach_exceptions(path);
    while (pos < len) {
        char *next = strstr(text + pos, "gridcore-state 1\n");
        if (!next)
            break;
        for (const char *c = text + pos; c < next; c++) /* '# tier A|B' before this state */
            if ((c == text || c[-1] == '\n') && strncmp(c, "# tier ", 7) == 0)
                g_tier = c[7] == 'B';
        GcParseError err;
        size_t used = gc_state_read(&g_st, next, len - (size_t)(next - text), &err);
        CHECK(used != 0);
        if (!used)
            break;
        states++;
        pos = (size_t)(next - text) + used;
        /* reach lines up to the next state */
        while (pos < len && strncmp(text + pos, "gridcore-state", 14) != 0) {
            char *eol = strchr(text + pos, '\n');
            size_t n = eol ? (size_t)(eol - (text + pos)) : len - pos;
            if (n > 7 && strncmp(text + pos, "# tier ", 7) == 0)
                g_tier = text[pos + 7] == 'B'; /* applies to the states that follow */
            if (n > 6 && strncmp(text + pos, "reach ", 6) == 0) {
                char line[2048];
                if (n >= sizeof line)
                    n = sizeof line - 1;
                memcpy(line, text + pos, n);
                line[n] = '\0';
                lines++;
                int exc = reach_exception(states, line), same = check_reach_line(path, states, line);
                if (exc >= 0) {
                    g_rexc_hit[exc] = 1;
                    known++;
                    if (same)
                        fprintf(stderr, "%s: state %d: listed reach exception matches now: remove it\n", path, states);
                    CHECK(!same);
                } else {
                    ok += same;
                    g_tier_lines[g_tier]++;
                    g_tier_ok[g_tier] += same;
                }
            }
            pos += n + 1;
        }
    }
    printf("%s: %d states, %d/%d reach lists match the engine (%d used unverified cases, %d known exceptions)\n",
           path, states, ok, lines - known, g_unverified, known);
    g_unverified = 0;
    CHECK_EQ(ok, lines - known);
    for (int i = 0; i < g_rexc_n; i++)
        if (!g_rexc_hit[i])
            fprintf(stderr, "%s: reach exception state %ld pawn %ld: no such list\n", path, g_rexc_state[i], g_rexc_pawn[i]);
    for (int i = 0; i < g_rexc_n; i++)
        CHECK(g_rexc_hit[i]);
    free(text);
}

int main(int argc, char **argv)
{
    RUN(speed_limits_steps);
    RUN(mountains_and_buildings_block_ground);
    RUN(water_needs_profile_bit_2);
    RUN(enemies_block_allies_do_not);
    RUN(move_path_follows_the_reach_rules);
    RUN(path_ties_go_left_up_down_right);
    RUN(sand_ice_and_terrain_2_are_passable);
    RUN(extra_spaces_are_occupied);
    RUN(deploying_mechs_do_not_block);
    RUN(flyers_pass_all_but_not_stop_on_buildings);
    RUN(chasm_blocks_ground_not_flyers);
    RUN(jumpers_land_within_range_over_anything);
    RUN(burrowers_jump_but_not_onto_ice);
    RUN(profile_20_passes_pawns_and_enters_water);
    RUN(destroyed_pawn_over_chasm_does_not_block);
    RUN(unverified_cases_are_reported);
    test_current = "reach_fixtures";
    for (int i = 1; i < argc; i++)
        check_fixture(argv[i]);
    printf("tier A (unaltered play): %d/%d reach lists match; tier B (recorder acted): %d/%d\n", g_tier_ok[0],
           g_tier_lines[0], g_tier_ok[1], g_tier_lines[1]);
    return test_report();
}
