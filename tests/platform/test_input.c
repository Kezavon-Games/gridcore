/* Tests for platform/gp_input.c (key names of the headless backend). */
#include "../test.h"
#include "gp.h"
#include "gp_cursor.h"

static GpKeyMap g_map;

static int next(GpInput *in, int *button, int *down)
{
    GpEvent ev;
    if (!gp_input_next(in, &ev))
        return 0;
    *button = ev.button;
    *down = ev.down;
    return 1;
}

TEST(default_keymap_is_complete)
{
    CHECK_EQ(gp_keymap_parse(&g_map, gp_default_keymap), 0);
    CHECK_EQ(g_map.n, GP_BUTTON_COUNT);
    CHECK_EQ(gp_button_from_name("MENU"), GP_MENU);
    CHECK_STR(gp_button_name(GP_L2), "L2");
    CHECK_EQ(gp_button_from_name("POWER"), -1);
}

TEST(keymap_text_errors)
{
    GpKeyMap m;
    CHECK_EQ(gp_keymap_parse(&m, "# comment\nA space\nQ space\nB nokey\nC\n\nSTART return # end turn"), 3);
    CHECK_EQ(m.n, 2);
}

TEST(press_release_and_menu_on_release)
{
    GpInput in;
    int b, d;
    gp_keymap_parse(&g_map, gp_default_keymap);
    gp_input_init(&in, &g_map);
    gp_input_key(&in, gp_key_code("space"), 1, 0);
    CHECK(next(&in, &b, &d) && b == GP_A && d == 1);
    gp_input_key(&in, gp_key_code("space"), 1, 10); /* already down: nothing */
    CHECK(!next(&in, &b, &d));
    gp_input_key(&in, gp_key_code("space"), 0, 20);
    CHECK(next(&in, &b, &d) && b == GP_A && d == 0);
    gp_input_key(&in, gp_key_code("escape"), 1, 30);
    CHECK(!next(&in, &b, &d)); /* Menu: nothing on press */
    gp_input_key(&in, gp_key_code("escape"), 0, 40);
    CHECK(next(&in, &b, &d) && b == GP_MENU && d == 1);
    CHECK(next(&in, &b, &d) && b == GP_MENU && d == 0);
    gp_input_key(&in, 4242, 1, 50); /* a key that is not in the map */
    CHECK(!next(&in, &b, &d));
}

TEST(dpad_repeat)
{
    GpInput in;
    int b, d, presses = 0;
    gp_keymap_parse(&g_map, gp_default_keymap);
    gp_input_init(&in, &g_map);
    gp_input_key(&in, gp_key_code("up"), 1, 1000000);
    gp_input_tick(&in, 1000000 + GP_REPEAT_DELAY_US - 1);
    while (next(&in, &b, &d))
        presses++;
    CHECK_EQ(presses, 1);
    gp_input_tick(&in, 1000000 + GP_REPEAT_DELAY_US + 2 * GP_REPEAT_US);
    while (next(&in, &b, &d))
        presses += b == GP_UP && d == 1;
    CHECK_EQ(presses, 4); /* the first press and repeats at 300, 400 and 500 ms */
    /* A is not repeated */
    gp_input_key(&in, gp_key_code("space"), 1, 2000000);
    gp_input_tick(&in, 4000000);
    presses = 0;
    while (next(&in, &b, &d))
        presses += b == GP_A;
    CHECK_EQ(presses, 1);
}

static GcState g_st;

static void add(int32_t id, int x, int y, int team)
{
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = id;
    p.pos = (GcPoint){ (int8_t)x, (int8_t)y };
    p.health = 2;
    p.team = (int8_t)team;
    gc_pawn_add(&g_st, &p);
}

#define AT(p, X, Y) ((p).x == (X) && (p).y == (Y))

TEST(dpad_modes)
{
    gc_state_init(&g_st, 8, 8, 1);
    GcPoint c = { 3, 3 };
    /* Tile Select: Up = (x, y - 1) (visually up-right), Right = (x + 1, y) */
    CHECK(AT(gp_cursor_step(&g_st, c, GP_UP, GP_DPAD_TILE), 3, 2));
    CHECK(AT(gp_cursor_step(&g_st, c, GP_RIGHT, GP_DPAD_TILE), 4, 3));
    /* Inverted (default): Up = (x - 1, y) (visually up-left), Right = (x, y - 1) (up-right) */
    CHECK_EQ(GP_DPAD_DEFAULT, GP_DPAD_INVERTED);
    CHECK(AT(gp_cursor_step(&g_st, c, GP_UP, GP_DPAD_INVERTED), 2, 3));
    CHECK(AT(gp_cursor_step(&g_st, c, GP_RIGHT, GP_DPAD_INVERTED), 3, 2));
    CHECK(AT(gp_cursor_step(&g_st, c, GP_DOWN, GP_DPAD_INVERTED), 4, 3));
    CHECK(AT(gp_cursor_step(&g_st, c, GP_LEFT, GP_DPAD_INVERTED), 3, 4));
    CHECK(AT(gp_cursor_step(&g_st, (GcPoint){ 0, 0 }, GP_UP, GP_DPAD_INVERTED), 0, 0)); /* edge */
    CHECK(AT(gp_cursor_step(&g_st, c, GP_A, GP_DPAD_INVERTED), 3, 3));
    /* Quick Select: Up / Down cycle the player's units, Left / Right the enemies (id order, wrap) */
    add(1, 1, 1, GC_TEAM_PLAYER);
    add(2, 5, 6, GC_TEAM_PLAYER);
    add(10, 7, 0, GC_TEAM_ENEMY);
    add(11, 2, 2, GC_TEAM_ENEMY);
    add(20, 4, 4, 2); /* neutral: never selected */
    CHECK(AT(gp_cursor_step(&g_st, c, GP_DOWN, GP_DPAD_QUICK), 1, 1));
    CHECK(AT(gp_cursor_step(&g_st, (GcPoint){ 1, 1 }, GP_DOWN, GP_DPAD_QUICK), 5, 6));
    CHECK(AT(gp_cursor_step(&g_st, (GcPoint){ 5, 6 }, GP_DOWN, GP_DPAD_QUICK), 1, 1));
    CHECK(AT(gp_cursor_step(&g_st, (GcPoint){ 1, 1 }, GP_UP, GP_DPAD_QUICK), 5, 6));
    CHECK(AT(gp_cursor_step(&g_st, c, GP_RIGHT, GP_DPAD_QUICK), 7, 0));
    CHECK(AT(gp_cursor_step(&g_st, (GcPoint){ 7, 0 }, GP_RIGHT, GP_DPAD_QUICK), 2, 2));
    CHECK(AT(gp_cursor_step(&g_st, (GcPoint){ 7, 0 }, GP_LEFT, GP_DPAD_QUICK), 2, 2));
}

int main(void)
{
    RUN(default_keymap_is_complete);
    RUN(keymap_text_errors);
    RUN(press_release_and_menu_on_release);
    RUN(dpad_repeat);
    RUN(dpad_modes);
    return test_report();
}
