/* Tests for present/pr_board.c. Input: the synthetic pack that
 * `tools/convert/pack.py synthetic` writes (made-up art, no game data). */
#include <stdint.h>
#include <stdlib.h>

#include "../test.h"
#include "gc_turn.h"
#include "pr_board.h"
#include "pr_victory.h"
#include "pr_camp.h"
#include "pr_emit.h"
#include "pr_font.h"
#include "pr_hud.h"
#include "pr_terrain.h"

static uint32_t g_words[4096];
static size_t g_size;
static GdPack g_pack;
static uint16_t g_pix_a[640 * 480], g_pix_b[640 * 480];
static GcState g_st;
static const PrFloorNames k_names = {
    .normal = { "combat/tiles_test/ground_0.png", NULL, NULL, "combat/tiles_test/water_0.png" },
    .low = { [4] = "units/test/walker.png" }, /* any image */
    .rubble = "combat/tiles_test/mountain_explode.png",
    .water = "combat/tiles_test/mountain_explode.png", /* any strip of 13 frames */
};
#define BG 0x0841u

static void board_state(void)
{
    gc_state_init(&g_st, 8, 8, 1);
}

static void add_walker(int32_t id, int x, int y, int hp)
{
    GcPawn p;
    memset(&p, 0, sizeof p);
    p.id = id;
    snprintf(p.type, sizeof p.type, "TestWalker2");
    p.pos.x = (int8_t)x;
    p.pos.y = (int8_t)y;
    p.health = (int16_t)hp;
    p.max_health = 3;
    p.team = 6;
    gc_pawn_add(&g_st, &p);
}

/* Full draw of the current state into g_pix_b with a fresh renderer. */
static void full_draw(int ox, int oy, GcPoint cursor)
{
    PrBoard b;
    PrFrame fb = { g_pix_b, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, ox, oy, BG);
    pr_board_draw(&b, &g_st, cursor, NULL, &fb, d, 4);
}

static int same_frames(void) { return memcmp(g_pix_a, g_pix_b, sizeof g_pix_a) == 0; }

/* the snow set's marks and the last cave's walls go by the tile set in use, not by the
   pictures that the pack holds (islands.pak holds those of all sets) */
TEST(tile_set_in_use)
{
    /* one picture, a cave wall of 2 x 1: header, its entry, pixels, mask, names */
    static union {
        uint32_t w[32];
        char c[128];
    } d;
    const char *wall = "combat/tiles_lava/bg_tile_1.png";
    d.w[0] = 0x4B504347u, d.w[1] = 1, d.w[2] = 1, d.w[3] = 0;
    d.w[4] = 32, d.w[5] = 64, d.w[6] = 72, d.w[7] = (uint32_t)strlen(wall) + 1; /* the tables, the names */
    d.w[8] = 0, d.w[9] = 2u | 1u << 16, d.w[12] = 64, d.w[13] = 68;
    memcpy(d.c + 72, wall, strlen(wall) + 1);
    GdPack pk;
    CHECK_EQ(gd_pack_parse(&pk, (const uint8_t *)d.c, 72 + strlen(wall) + 1), GD_PACK_OK);
    static PrBoard b;
    static PrFloorNames n;
    static PrFloorBuf buf;
    static const char *const sets[3] = { "grass", "snow", "lava" };
    for (int k = 0; k < 3; k++) {
        pr_floor_names(sets[k], &n, &buf);
        pr_board_init(&b, &pk, &n, 320, 33, BG);
        CHECK_EQ(b.snow_set, k == 1);
        CHECK_EQ(b.wall[0][0] >= 0, k == 2);
    }
}

/* a strip with a time for each picture (the Digger's rocks; walker: 3 pictures of 60 ms) */
TEST(strip_with_lengths)
{
    static PrBoard b, plain;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[16];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_init(&plain, &g_pack, &k_names, 320, 33, BG);
    CHECK_EQ(pr_board_anim_ms(&b, "Shield_Emerge"), 3 * 67); /* 60 ms: 4 screen frames */
    static const int ms[3] = { 60, 1000, 40 };
    pr_board_add_lengths(&b, "Shield_Emerge", ms, 3);
    CHECK_EQ(pr_board_anim_ms(&b, "Shield_Emerge"), 67 + 1000 + 50);
    board_state();
    static const int at[4] = { 30, 1000, 1080, 1117 }, same[4] = { 30, 100, 150, 201 }; /* pictures 0, 1, 2, none */
    CHECK_EQ(pr_board_fx_anim(&b, 3, 3, "Shield_Emerge", 0), 1117);
    CHECK_EQ(pr_board_fx_anim(&plain, 3, 3, "Shield_Emerge", 0), 201);
    for (int i = 0; i < 4; i++) {
        PrFrame fp = { g_pix_b, 640, 480 };
        pr_board_set_time(&b, (uint32_t)at[i]);
        pr_board_set_time(&plain, (uint32_t)same[i]);
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 16);
        pr_board_draw(&plain, &g_st, (GcPoint){ -1, -1 }, NULL, &fp, d, 16);
        CHECK(same_frames());
    }
}

/* a web grows, stays on its tile while the unit or the webber slides, then
   tears there; a killed unit's web tears at once (lab clips 2026-12-22) */
static void web_draw(PrBoard *b, uint32_t t)
{
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[16];
    pr_board_set_time(b, t);
    pr_board_draw(b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 16);
}

TEST(web_grows_and_tears)
{
    for (int how = 0; how < 3; how++) { /* the webber pushed, the unit pushed, the unit killed */
        static PrBoard b;
        memset(&b, 0, sizeof b);
        pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
        board_state();
        add_walker(1, 3, 3, 3);
        add_walker(2, 4, 3, 3);
        web_draw(&b, 1000);
        CHECK_EQ(b.nfxq, 0);
        CHECK_EQ(gc_web(&g_st, (GcPoint){ 4, 3 }, (GcPoint){ 3, 3 }), 1);
        web_draw(&b, 1010);
        CHECK_EQ(b.tr_web[0], 2); /* the right */
        CHECK_EQ(b.nfxq, 2);
        CHECK(strcmp(b.fxq[0].an.name, "Hold_1_Emerge") == 0);
        CHECK(strcmp(b.fxq[1].an.name, "Hold_Off") == 0 && b.fxq[1].reverse);
        CHECK_EQ(b.tr_strand_at[0], 1010 + pr_board_anim_ms(&b, "Hold_1_Emerge"));
        CHECK_EQ(b.tr_cocoon_at[0], 1010 + pr_board_anim_ms(&b, "Hold_Off"));
        web_draw(&b, 2000);
        CHECK_EQ(b.nfxq, 2); /* played, not yet cleaned up */
        b.nfxq = 0;
        GcPawn *unit = gc_pawn_find(&g_st, 1), *by = gc_pawn_find(&g_st, 2);
        PrSlide s = { .id = how == 0 ? 2 : 1, .dx = 5, .dy = 5 };
        if (how == 0)
            by->pos.x = 5;
        else if (how == 1)
            unit->pos.y = 2, unit->web_by1 = 0;
        else
            unit->health = 0;
        if (how < 2) {
            pr_board_set_slides(&b, &s, 1);
            web_draw(&b, 2010);
            CHECK_EQ(b.nfxq, 0);
            CHECK_EQ(b.tr_web[0], 2); /* still there */
            pr_board_set_slides(&b, NULL, 0);
        }
        web_draw(&b, 2300);
        CHECK_EQ(b.tr_web[0], 0);
        CHECK_EQ(b.nfxq, 2);
        CHECK(strcmp(b.fxq[0].an.name, "Hold_1") == 0 && strcmp(b.fxq[1].an.name, "Hold_Break") == 0);
        CHECK_EQ(b.fxq[1].x, 3); /* on the old tile */
        CHECK_EQ(b.fxq[1].y, 3);
    }
    /* a board drawn for the first time has the web already */
    static PrBoard c;
    pr_board_init(&c, &g_pack, &k_names, 320, 33, BG);
    board_state();
    add_walker(1, 3, 3, 3);
    add_walker(2, 3, 4, 3);
    gc_web(&g_st, (GcPoint){ 3, 4 }, (GcPoint){ 3, 3 });
    web_draw(&c, 1000);
    CHECK_EQ(c.nfxq, 0);
    CHECK_EQ(c.tr_web[0], 3);
}

TEST(init_reports_missing_names)
{
    PrBoard b;
    CHECK_EQ(pr_board_init(&b, &g_pack, &k_names, 320, 33, BG), 1); /* no water image in the test pack */
    CHECK(b.floor[0] >= 0);
    CHECK_EQ(b.floor[3], -1);
    CHECK(b.floor_low[4] >= 0);
    CHECK_EQ(b.floor_low[0], -1);
}

TEST(full_draw_places_floor_at_location)
{
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4), 1);
    CHECK_EQ(d[0].w, 640);
    CHECK_EQ(d[0].h, 480);
    /* tile (0, 0): anchor (320, 33), Location (-28, 1): image corner (292, 34) */
    CHECK_EQ(g_pix_a[34 * 640 + 292], BG);       /* image pixel (0, 0) is transparent */
    CHECK_EQ(g_pix_a[34 * 640 + 293], 5 << 11);  /* image pixel (1, 0) */
    /* tile (1, 0): anchor (348, 54) */
    CHECK_EQ(g_pix_a[55 * 640 + 321], 5 << 11);
    CHECK_EQ(g_pix_a[0], BG);
    /* a tile at health 1 with a low image draws it (terrain 4 has no normal image here) */
    gc_tile(&g_st, (GcPoint){ 0, 0 })->terrain = 4;
    gc_tile(&g_st, (GcPoint){ 0, 0 })->health = 1;
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4), 1);
    CHECK_EQ(g_pix_a[34 * 640 + 293], ((139 >> 3) << 11) | ((0 >> 2) << 5) | (99 >> 3)); /* walker (1, 0) at (-28, 1) */
    gc_tile(&g_st, (GcPoint){ 0, 0 })->health = 2; /* health 2, no mountain image: the ground block under it only */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[34 * 640 + 293], 5 << 11);
    gc_tile(&g_st, (GcPoint){ 0, 0 })->terrain = 0;
    gc_tile(&g_st, (GcPoint){ 0, 0 })->health = 0;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    /* nothing changed: no rectangle, no pixel */
    memcpy(g_pix_b, g_pix_a, sizeof g_pix_a);
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4), 0);
    CHECK(same_frames());
}

TEST(pawn_sprite_row_and_offset)
{
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    board_state();
    add_walker(5, 2, 3, 2);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    /* tile (2, 3): anchor (292, 138); PosX -7.5 -> -8, PosY 2: corner (284, 140);
       frame 0 is 2 pixels wide, row 1 of 2 = image rows 2 and 3 */
    /* test art: pixel (x, y) = RGB (40 x + 99, 50 y, 99), opaque when (x + y) % 3 != 0 */
    CHECK_EQ(g_pix_a[140 * 640 + 284], ((99 >> 3) << 11) | ((100 >> 2) << 5) | (99 >> 3));  /* image (0, 2) */
    CHECK_EQ(g_pix_a[141 * 640 + 285], ((139 >> 3) << 11) | ((150 >> 2) << 5) | (99 >> 3)); /* image (1, 3) */
    CHECK_EQ(g_pix_a[140 * 640 + 285], BG); /* image (1, 2) is transparent (the 4 x 3 test floor is not under it) */
    /* the health bar: 3 blocks of 5 + 1 gap + 2 + 2 = 21 wide, centred on
       x 292 (x 282 to 302); 8 high, its top 3 + 8 px over the sprite's first
       visible row (y 140): y 129. White frame, black line, blocks */
    CHECK_EQ(g_pix_a[129 * 640 + 282], 0xFFFF); /* the frame */
    CHECK_EQ(g_pix_a[130 * 640 + 283], 0x0000); /* the black line */
    CHECK_EQ(g_pix_a[132 * 640 + 285], 0x37E6); /* block 1: health */
    CHECK_EQ(g_pix_a[132 * 640 + 297], 0x0862); /* block 3: lost */
}

TEST(repair_bar_fills_from_the_press)
{
    /* tester 2026-11-26: the bar fills while X is pressed. Health 1 of 3,
       the attack frames still show health 1, no bars otherwise */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    add_walker(5, 2, 3, 1);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_pips(&b, NULL, 0);
    pr_board_set_time(&b, 1000);
    pr_board_set_hp_fill(&b, 5, 1, 3, 1000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    /* blocks at x 284, 290, 296 (see pawn_sprite_row_and_offset), row y 132 */
    CHECK_EQ(g_pix_a[132 * 640 + 285], 0x37E6);
    CHECK_EQ(g_pix_a[132 * 640 + 291], 0xFFE6); /* the first new pip at the press, yellow (video 1269_000) */
    CHECK_EQ(g_pix_a[132 * 640 + 297], 0x0862);
    pr_board_set_time(&b, 1000 + PR_HP_FILL_MS);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8) >= 1);
    CHECK_EQ(g_pix_a[132 * 640 + 297], 0xFFE6);
    pr_board_set_time(&b, 1000 + 768); /* the second flash: green */
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8) >= 1);
    CHECK_EQ(g_pix_a[132 * 640 + 291], 0x37E6);
    CHECK_EQ(g_pix_a[132 * 640 + 297], 0x37E6);
    /* after the hold: no bar (no pips asked) */
    pr_board_set_time(&b, 1000 + 2 * PR_HP_FILL_MS + PR_HP_FILL_HOLD_MS);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8) >= 1);
    CHECK(g_pix_a[129 * 640 + 282] != 0xFFFF);
}

TEST(glow_fills_the_healed_pip_once)
{
    /* the nanobots' heal (video 1335_002 at 150.7 s): the pip yellow for 0.45 s,
       one flash; the board does not add a repair's two flashes to it */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    add_walker(5, 2, 3, 1);
    g_st.pawns[g_st.pawn_count - 1].flags |= GC_PAWN_MECH;
    g_st.pawns[g_st.pawn_count - 1].max_health = 3;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_pips(&b, NULL, 0);
    pr_board_set_time(&b, 1000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    g_st.pawns[g_st.pawn_count - 1].health = 2;
    pr_board_set_time(&b, 1100);
    pr_board_glow(&b, 5, 0x37E6, 2, 1100);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[132 * 640 + 285], 0x37E6);
    CHECK_EQ(g_pix_a[132 * 640 + 291], 0xFFE6);
    CHECK_EQ(b.tr_heal_at[0], 1100u);
    CHECK_EQ(b.tr_glow[0], 0x37E6);
    pr_board_set_time(&b, 1600);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[132 * 640 + 291], 0x37E6);
    CHECK_EQ(b.tr_heal_at[0], 1100u); /* no new flash */
}

/* the Blood Psion's regeneration (VM recording 2026-12-30): the new pip yellow
   while the label stands, no flash, the psion's icon only while there is a bar */
TEST(a_vek_gains_health)
{
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    static const int32_t five[1] = { 5 };
    board_state();
    add_walker(5, 2, 3, 1);
    g_st.pawns[g_st.pawn_count - 1].max_health = 3;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_pips(&b, five, 1);
    pr_board_set_time(&b, 1000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    g_st.pawns[g_st.pawn_count - 1].health = 2;
    pr_board_set_time(&b, 1100);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[132 * 640 + 285], 0x37E6);
    CHECK_EQ(g_pix_a[132 * 640 + 291], 0xFFE6);
    CHECK_EQ(b.tr_heal_at[0], 0u);
    pr_board_set_time(&b, 1100 + PR_GAIN_PIP_MS);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[132 * 640 + 291], 0x37E6);
    for (int bar = 0; bar < 2; bar++) {
        pr_board_set_pips(&b, five, bar);
        pr_board_clear_unit_icons(&b);
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
        memcpy(g_pix_b, g_pix_a, sizeof g_pix_a);
        pr_board_unit_icon_bar(&b, 5, gd_pack_find_image(&g_pack, "combat/structures/str_test1_on.png", NULL));
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
        CHECK_EQ(same_frames(), !bar);
    }
}

TEST(red_flash_then_back)
{
    /* the walker's idle frames follow the board clock: all draws at 100 ms */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    board_state();
    add_walker(5, 2, 3, 2);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    int8_t fx = 2, fy = 3;
    pr_board_set_time(&b, 100);
    pr_board_set_flash(&b, &fx, &fy, 1, 0); /* solid: flat red */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[140 * 640 + 284], 0xF800);
    CHECK_EQ(g_pix_a[141 * 640 + 285], 0xF800);
    CHECK_EQ(g_pix_a[140 * 640 + 285], BG); /* transparent stays transparent */
    pr_board_set_flash(&b, &fx, &fy, 1, 5000); /* not started: own colours */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[140 * 640 + 284], ((99 >> 3) << 11) | ((100 >> 2) << 5) | (99 >> 3));
}

TEST(pawn_faces_right_mirrored)
{
    /* facing right: the image mirrored about the anchor's x 292: corner 284
       + 2 wide becomes 298 to 299, image column 0 at x 299 */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    board_state();
    add_walker(5, 2, 3, 2);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    pr_board_face(&b, 5, 1);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4) > 0); /* the turn redraws */
    CHECK_EQ(g_pix_a[140 * 640 + 299], ((99 >> 3) << 11) | ((100 >> 2) << 5) | (99 >> 3));  /* image (0, 2) */
    CHECK_EQ(g_pix_a[141 * 640 + 298], ((139 >> 3) << 11) | ((150 >> 2) << 5) | (99 >> 3)); /* image (1, 3) */
    CHECK_EQ(g_pix_a[140 * 640 + 284], BG); /* the unmirrored place is empty */
    pr_board_face(&b, 5, 0); /* 0: no change */
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4), 0);
    pr_board_face(&b, 5, -1); /* back to the left */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[140 * 640 + 284], ((99 >> 3) << 11) | ((100 >> 2) << 5) | (99 >> 3));
}

TEST(incremental_equals_full_draw)
{
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    add_walker(5, 2, 3, 3);
    add_walker(6, 6, 6, 1);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ 0, 0 }, NULL, &fb, d, 8);
    /* the pawn moves, another loses health, the cursor moves, a tile turns into water */
    gc_pawn_find(&g_st, 5)->pos = (GcPoint){ 3, 3 };
    gc_pawn_find(&g_st, 6)->health = 0;
    gc_tile(&g_st, (GcPoint){ 7, 0 })->terrain = 3;
    int n = pr_board_draw(&b, &g_st, (GcPoint){ 4, 4 }, NULL, &fb, d, 8);
    CHECK(n >= 1);
    for (int i = 0; i < n; i++)
        CHECK(d[i].w < 640 || d[i].h < 480); /* not a full redraw */
    full_draw(320, 33, (GcPoint){ 4, 4 });
    CHECK(same_frames());
    /* with one rectangle allowed, the union is redrawn */
    gc_pawn_find(&g_st, 5)->pos = (GcPoint){ 0, 7 };
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ 7, 7 }, NULL, &fb, d, 1), 1);
    full_draw(320, 33, (GcPoint){ 7, 7 });
    CHECK(same_frames());
}

/* The Unit Order overlay (Start held): every unit shows its health bar
   (measured 2026-11-13); off again, the board is as before. */
TEST(order_overlay_shows_all_bars)
{
    static uint16_t before[640 * 480];
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    add_walker(5, 2, 3, 3);
    add_walker(6, 6, 6, 2);
    gc_pawn_find(&g_st, 6)->flags |= GC_PAWN_QUEUED;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_pips(&b, NULL, 0);
    pr_board_draw(&b, &g_st, (GcPoint){ 0, 0 }, NULL, &fb, d, 8);
    memcpy(before, g_pix_a, sizeof before);
    pr_board_set_order(&b, 1);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ 0, 0 }, NULL, &fb, d, 8) >= 1);
    full_draw(320, 33, (GcPoint){ 0, 0 }); /* a fresh board: every bar */
    CHECK(same_frames());
    pr_board_set_order(&b, 0);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ 0, 0 }, NULL, &fb, d, 8) >= 1);
    CHECK(memcmp(before, g_pix_a, sizeof before) == 0);
}

TEST(redraw_area_restores_the_board)
{
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    add_walker(5, 2, 3, 3);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ 0, 0 }, NULL, &fb, d, 8);
    /* a panel covers part of the board and the background, then closes */
    PrRect panel = { 300, 60, 138, 106 };
    for (int y = panel.y; y < panel.y + panel.h; y++)
        for (int x = panel.x; x < panel.x + panel.w; x++)
            g_pix_a[y * 640 + x] = 0xF81Fu;
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ 0, 0 }, NULL, &fb, d, 8), 0);
    pr_board_redraw(&b, panel);
    int n = pr_board_draw(&b, &g_st, (GcPoint){ 0, 0 }, NULL, &fb, d, 8);
    CHECK_EQ(n, 1);
    CHECK(d[0].w == panel.w && d[0].h == panel.h); /* only the panel area, not a full redraw */
    full_draw(320, 33, (GcPoint){ 0, 0 });
    CHECK(same_frames());
    /* the area is used once */
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ 0, 0 }, NULL, &fb, d, 8), 0);
}

TEST(clipping_at_the_screen_edge)
{
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    board_state();
    add_walker(5, 0, 0, 3);
    pr_board_init(&b, &g_pack, &k_names, 20, -60, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ 0, 0 }, NULL, &fb, d, 4);
    gc_pawn_find(&g_st, 5)->pos = (GcPoint){ 0, 7 };
    pr_board_draw(&b, &g_st, (GcPoint){ 0, 7 }, NULL, &fb, d, 4);
    full_draw(20, -60, (GcPoint){ 0, 7 });
    CHECK(same_frames());
}

TEST(grass_fallback_and_acid_water)
{
    /* a tile set without the file: the grass set's file (measured); acid
       water: the acid image of terrain 3 */
    static const PrFloorNames names = {
        .normal = { "combat/tiles_test/ground_0.png", [3] = "combat/tiles_test/water_0.png" },
        .acid = { [3] = "combat/tiles_test/acid_0.png" },
    };
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    CHECK_EQ(pr_board_init(&b, &g_pack, &names, 320, 33, BG), 1); /* water_0: in neither set */
    CHECK(b.floor_acid[3] >= 0);                                     /* tiles_grass/acid_0 */
    board_state();
    gc_tile(&g_st, (GcPoint){ 0, 0 })->terrain = 3;
    gc_tile(&g_st, (GcPoint){ 0, 0 })->flags = GC_TILE_ACID;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    /* acid_0 pixel (1, 0) at (292 + 1, 34): RGB (95, 0, 55) */
    CHECK_EQ(g_pix_a[34 * 640 + 293], ((95 >> 3) << 11) | ((0 >> 2) << 5) | (55 >> 3));
    gc_tile(&g_st, (GcPoint){ 0, 0 })->flags = 0; /* plain water: no image here */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[34 * 640 + 293], BG);
}

TEST(acid_ice_is_green)
{
    /* no image for it: the ice in red x 0.69 and blue x 0.68 (still audit 2026-12-22) */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    b.floor[5] = b.floor[0]; /* any image */
    board_state();
    gc_tile(&g_st, (GcPoint){ 0, 0 })->terrain = 5;
    gc_tile(&g_st, (GcPoint){ 0, 0 })->health = 2;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[34 * 640 + 293], 5 << 11);
    gc_tile(&g_st, (GcPoint){ 0, 0 })->flags = GC_TILE_ACID;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[34 * 640 + 293], 3 << 11);
}

TEST(history_from_the_first_state)
{
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    board_state();
    gc_tile(&g_st, (GcPoint){ 1, 0 })->terrain = 1;
    gc_tile(&g_st, (GcPoint){ 1, 0 })->health = 2;
    gc_tile(&g_st, (GcPoint){ 2, 0 })->terrain = 6;
    pr_board_history(&b, &g_st);
    gc_tile(&g_st, (GcPoint){ 1, 0 })->terrain = 2; /* destroyed before the first drawn state */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(b.was_building[1], 2);
    CHECK_EQ(b.was_forest[2], 1);
    CHECK_EQ(b.was_building[3], 0);
    /* the cave's wall: each enemy turn one crack and two tentacles, none at the two top images */
    for (int ev = 1; ev <= 5; ev++) {
        int crack = 0, worm = 0;
        for (int i = 0; i < 16; i++)
            if (b.wall_turn[i / 8][i % 8] == ev) {
                crack += !b.wall_worm[i / 8][i % 8];
                worm += b.wall_worm[i / 8][i % 8] && i % 8 != 0;
            }
        CHECK_EQ(crack, 1);
        CHECK_EQ(worm, 2);
    }
    CHECK_EQ(b.wall_kind[0][7], 3);
    CHECK_EQ(b.wall_kind[1][0], 5);
}

TEST(acid_pool_over_ground)
{
    /* acid on ground: the pool image (4-bit alpha) blended over what is
       below; tile (0, 0) takes pool 0 ((0 * 7 + 0 * 13) % 4) */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    CHECK(b.acid_pool[0] >= 0);
    CHECK_EQ(b.acid_pool[1], -1);
    board_state();
    gc_tile(&g_st, (GcPoint){ 0, 0 })->terrain = 0;
    gc_tile(&g_st, (GcPoint){ 0, 0 })->flags = GC_TILE_ACID;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    /* pool pixel (0, 0) at anchor (320, 33) + Location (-1, 0), 1 px higher: RGB (30, 0, 30)
       at alpha 8 of 15 over the background */
    unsigned s = ((30u >> 3) << 11) | (30u >> 3), a = 8;
    unsigned r = ((s >> 11) * a + (BG >> 11) * (15 - a) + 7) / 15; /* to the nearest step */
    unsigned g = (((s >> 5) & 63) * a + ((BG >> 5) & 63) * (15 - a) + 7) / 15;
    unsigned bl = ((s & 31) * a + (BG & 31) * (15 - a) + 7) / 15;
    CHECK_EQ(g_pix_a[32 * 640 + 319], (uint16_t)(r << 11 | g << 5 | bl));
    gc_tile(&g_st, (GcPoint){ 0, 0 })->terrain = 1; /* a building stands in it (still audit 2026-12-27) */
    gc_tile(&g_st, (GcPoint){ 0, 0 })->health = 1;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[32 * 640 + 319], (uint16_t)(r << 11 | g << 5 | bl));
    gc_tile(&g_st, (GcPoint){ 0, 0 })->terrain = 0;
    gc_tile(&g_st, (GcPoint){ 0, 0 })->health = 0;
    gc_tile(&g_st, (GcPoint){ 0, 0 })->flags = 0; /* no acid: no pool */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[33 * 640 + 319], BG);
}

static uint16_t synth565(int x, int seed) { return (uint16_t)((((x * 40 + seed) & 255) >> 3) << 11 | (seed >> 3)); }

TEST(fire_layers)
{
    /* a tile on fire: the back layer (fire_strip4, or fire_forest_strip4 on a
       tile that was a forest) before the pawn, firefront_strip4 after it, both
       at anchor + (-31, -6), frame 0 (synthetic strips 8 x 2, frames 2 wide;
       the front's pixel (1, 0) is clear) */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    CHECK(b.fx_ok[PR_FX_FIRE_BACK] && b.fx_ok[PR_FX_FIRE_FOREST] && b.fx_ok[PR_FX_FIRE_FRONT]);
    CHECK(b.fx_ok[PR_FX_SMOKE_BACK] && !b.fx_ok[PR_FX_SMOKE_FRONT]);
    board_state();
    gc_tile(&g_st, (GcPoint){ 5, 2 })->terrain = 6; /* a forest */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    gc_tile(&g_st, (GcPoint){ 2, 2 })->flags = GC_TILE_FIRE;
    gc_tile(&g_st, (GcPoint){ 5, 2 })->terrain = 0; /* the forest burns: road on fire */
    gc_tile(&g_st, (GcPoint){ 5, 2 })->flags = GC_TILE_FIRE;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    /* tile (2, 2): anchor (320, 117) */
    CHECK_EQ(g_pix_a[111 * 640 + 290], synth565(1, 140)); /* back: fire_strip4 */
    CHECK_EQ(g_pix_a[112 * 640 + 289], (uint16_t)(synth565(0, 230) | (50 >> 2) << 5)); /* front: firefront_strip4, pixel (0, 1) */
    /* tile (5, 2): anchor (404, 180) */
    CHECK_EQ(g_pix_a[174 * 640 + 374], synth565(1, 170)); /* back: fire_forest_strip4 */
    gc_tile(&g_st, (GcPoint){ 2, 2 })->flags = 0;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK(g_pix_a[111 * 640 + 290] != synth565(1, 140)); /* the fire is gone */
}

TEST(effect_clock)
{
    /* the frame follows the clock: fire 190 ms per frame, shown for 12 screen
       frames = 200 ms (board_anim), loop of 4; only the
       tiles whose frame changed are redrawn */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    board_state();
    gc_tile(&g_st, (GcPoint){ 2, 2 })->flags = GC_TILE_FIRE;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[111 * 640 + 290], synth565(1, 140)); /* frame 0, strip pixel (1, 0) */
    pr_board_set_time(&b, 189);
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4), 0); /* same frame: no redraw */
    pr_board_set_time(&b, 200 * 5 + 1); /* frame 1 */
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4), 1);
    CHECK_EQ(g_pix_a[111 * 640 + 289], synth565(2, 230)); /* front, frame 1: strip pixel (2, 0) */
    /* smoke: SmokeBack at anchor + (-23, 0), 400 ms per frame (synthetic: a 13-frame strip) */
    gc_tile(&g_st, (GcPoint){ 2, 2 })->flags = GC_TILE_SMOKE;
    pr_board_set_time(&b, 400 * 12);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[117 * 640 + 298], synth565(25, 77)); /* frame 12, strip pixel (25, 0) */
}

TEST(fire_starts_per_tile)
{
    /* a fire's animation starts when the fire appears: a tile lit at 1001 ms
       shows frame 0 while a tile lit at 0 ms shows frame 1 */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    board_state();
    gc_tile(&g_st, (GcPoint){ 2, 2 })->flags = GC_TILE_FIRE;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    pr_board_set_time(&b, 200 * 5 + 1);
    gc_tile(&g_st, (GcPoint){ 5, 2 })->flags = GC_TILE_FIRE;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    /* front pixel (1, 1) of the frame: tile (2, 2) at (290, 112), tile (5, 2) at (374, 175) */
    CHECK_EQ(g_pix_a[112 * 640 + 290], (uint16_t)(synth565(3, 230) | (50 >> 2) << 5)); /* frame 1: strip (3, 1) */
    CHECK_EQ(g_pix_a[175 * 640 + 374], (uint16_t)(synth565(1, 230) | (50 >> 2) << 5)); /* frame 0: strip (1, 1) */
}

TEST(fires_change_together)
{
    /* three fires lit at 0, 1070 and 2130 ms: each at its own picture, but the
       screen changes once in 200 ms, not three times */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    int changes = 0;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    for (int k = 0; k < 16; k++) /* the test pack has no smoke: any picture */
        b.puff[k] = gd_pack_find_image(&g_pack, "effects/acid_pool0.png", NULL);
    CHECK(b.puff[0] >= 0);
    board_state();
    for (uint32_t t = 0; t < 4400; t += 10) {
        if (t == 0 || t == 1070 || t == 2130)
            gc_tile(&g_st, (GcPoint){ t == 0 ? 2 : t == 1070 ? 5 : 1, 2 })->flags = GC_TILE_FIRE;
        pr_board_set_time(&b, t);
        int n = pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
        changes += t >= 2400 && n > 0;
    }
    CHECK_EQ(changes, 10); /* 2 s */
    /* the smoke after a fire: what is on the screen is the whole picture of that
       moment, also between two steps (redraw sweep 2026-12-30: it lagged) */
    static PrBoard whole;
    gc_tile(&g_st, (GcPoint){ 2, 2 })->flags = 0;
    int late = 0;
    for (uint32_t t = 4410; t < 7600; t += 10) {
        PrFrame ff = { g_pix_b, 640, 480 };
        pr_board_set_time(&b, t);
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
        whole = b;
        whole.drawn = 0;
        pr_board_draw(&whole, &g_st, (GcPoint){ -1, -1 }, NULL, &ff, d, 4);
        late += memcmp(g_pix_a, g_pix_b, sizeof g_pix_a) != 0;
    }
    CHECK_EQ(late, 0);
}

TEST(water_strip)
{
    /* water: the "Water" entry's frames and time (400 ms) on the tile set's
       strip, at anchor + (-28, 1) */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    CHECK(b.fx_ok[PR_FX_WATER]);
    board_state();
    gc_tile(&g_st, (GcPoint){ 0, 0 })->terrain = 3;
    pr_board_set_time(&b, 400 * 12);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[34 * 640 + 293], synth565(25, 77)); /* frame 12: strip pixel (25, 0) at (320 - 28 + 1, 33 + 1) */
}

TEST(rubble_last_frame)
{
    /* terrain 2: the last frame (12 of 13) of mountain_explode at anchor +
       (-36, -12); synthetic strip 26 x 1, frames 2 wide */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    CHECK(b.rubble >= 0);
    board_state();
    gc_tile(&g_st, (GcPoint){ 3, 3 })->terrain = 2;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    /* tile (3, 3): anchor (320, 159); strip pixel (25, 0) at (285, 147) */
    CHECK_EQ(g_pix_a[147 * 640 + 285], synth565(25, 77));
    CHECK_EQ(g_pix_a[147 * 640 + 284], BG); /* strip pixel (24, 0): clear */
}

TEST(mission_structure)
{
    /* a structure: NAME_on at building health 1, NAME_broken at 0, at anchor +
       Location (synthetic: (-2, -1)), in place of the building pieces */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    board_state();
    CHECK_EQ(pr_board_set_structure(&b, 1, 1, 8, "str_none"), -1);
    CHECK_EQ(pr_board_set_structure(&b, 1, 1, 8, "str_test1"), 0);
    GcTile *t = gc_tile(&g_st, (GcPoint){ 1, 1 });
    t->terrain = 1;
    t->health = 1;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    /* tile (1, 1): anchor (320, 75); image pixel (1, 0) at (319, 74) */
    CHECK_EQ(g_pix_a[74 * 640 + 319], synth565(1, 90));
    t->health = 0;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[74 * 640 + 319], synth565(1, 250));
    CHECK_EQ(pr_board_set_structure(&b, 1, 1, 8, NULL), 0);
    CHECK_EQ(b.structure_on[9], -1);
}

TEST(building_pieces)
{
    /* a building: N pieces of the sheet (N = the highest health seen) at
       anchor + loc:building_N_k; piece k intact (part 0) while k < health,
       else broken (part 2); the test sheet is 6 x 2: parts 2 pixels wide */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    CHECK(b.sheet >= 0);
    CHECK(b.piece_ok[0] && b.piece_ok[1] && !b.piece_ok[2]);
    board_state();
    GcTile *t = gc_tile(&g_st, (GcPoint){ 3, 3 });
    t->terrain = 1;
    t->health = 2;
    /* tile (3, 3): anchor (320, 159); piece 0 at (-4, -2), piece 1 at (2, -1);
       sheet pixel (1, 0): part 0 RGB (160, 0, 120), part 2 RGB (64, 0, 120) */
    uint16_t intact = ((160 >> 3) << 11) | (120 >> 3), broken = ((64 >> 3) << 11) | (120 >> 3);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[157 * 640 + 317], intact);
    CHECK_EQ(g_pix_a[158 * 640 + 323], intact);
    t->health = 1; /* damaged: piece 1 broken */
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4) > 0);
    CHECK_EQ(g_pix_a[157 * 640 + 317], intact);
    CHECK_EQ(g_pix_a[158 * 640 + 323], broken);
    /* a fresh renderer that first sees health 1: one piece at (-1, -3) */
    PrBoard f;
    pr_board_init(&f, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&f, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK_EQ(g_pix_a[156 * 640 + 320], intact);
    CHECK_EQ(g_pix_a[158 * 640 + 323], BG);
}

TEST(marks_draw_and_redraw)
{
    static uint8_t marks[64];
    PrBoard b, f;
    PrFrame fa = { g_pix_a, 640, 480 }, fbb = { g_pix_b, 640, 480 };
    PrRect d[8];
    board_state();
    memset(marks, 0, sizeof marks);
    marks[2 * 8 + 2] = PR_MARK_REACH;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, marks, &fa, d, 8);
    /* tile (2, 2): anchor (320, 117); its top face spans y 118 to 159; the
       centre row: the reach green at 40 % over the floor (no pixel keeps the
       floor's colour unchanged, none is the plain green), its two ends the
       lighter edge */
    PrFrame fz = { g_pix_b, 640, 480 };
    uint8_t none[64] = { 0 };
    PrBoard z;
    pr_board_init(&z, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&z, &g_st, (GcPoint){ -1, -1 }, none, &fz, d, 8);
    int changed = 0, plain = 0;
    for (int x = 300; x < 340; x++) {
        changed += g_pix_a[138 * 640 + x] != g_pix_b[138 * 640 + x];
        plain += g_pix_a[138 * 640 + x] == 0x3505;
    }
    CHECK(changed >= 30);
    CHECK_EQ(plain, 0);
    int left = 0;
    for (int x = 280; x < 300 && !left; x++)
        if (g_pix_a[138 * 640 + x] != g_pix_b[138 * 640 + x])
            left = x;
    uint16_t e = g_pix_a[138 * 640 + left];
    CHECK((e >> 5 & 63) > (0x3505 >> 5 & 63)); /* lighter green than the mark colour */
    marks[2 * 8 + 2] = PR_MARK_NONE;
    marks[5 * 8 + 1] = PR_MARK_TARGET;
    int n = pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, marks, &fa, d, 8);
    CHECK(n >= 1);
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, marks, &fa, d, 8), 0); /* no change */
    pr_board_init(&f, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&f, &g_st, (GcPoint){ -1, -1 }, marks, &fbb, d, 8);
    CHECK(same_frames());
}

TEST(emitter_trail)
{
    /* Emitter_Missile's numbers: birth_rate 0.3 per 1/60 s = 18 a second,
       lifespan 1 s, alpha 0.5 fading to 0 */
    static PrEmit em;
    GsEmitter e;
    memset(&e, 0, sizeof e);
    snprintf(e.image, sizeof e.image, "combat/tiles_test/ground_0.png");
    e.birth_rate = 0.3;
    e.lifespan = 1;
    e.max_particles = 64;
    e.max_alpha = 0.5;
    e.timer = -1;
    pr_emit_init(&em, 7);
    int k = pr_emit_start(&em, &g_pack, &e, 2, 2, 0, -40, 1000);
    CHECK_EQ(k, 0);
    for (uint32_t t = 1000; t <= 2000; t += 50) {
        pr_emit_move(&em, k, (int)(t - 1000) / 10, -40); /* the shell moves right */
        pr_emit_step(&em, t);
    }
    CHECK(em.n >= 17 && em.n <= 18);
    PrParticle p[PR_BOARD_PARTICLES];
    int n = pr_emit_particles(&em, 2000, p, PR_BOARD_PARTICLES);
    CHECK_EQ(n, em.n); /* the first is born at 1100 (0.9 owed at 1050): all alive */
    CHECK(p[n - 1].alpha == 8);         /* the newest: 0.5 */
    CHECK(p[0].alpha < p[n - 1].alpha); /* the oldest has faded */
    CHECK(p[n - 1].dx > p[0].dx);       /* born along the path */
    CHECK_EQ(pr_emit_trail("effects/shotup_tribomb_missile.png@3") != NULL, 1);
    CHECK(pr_emit_trail("effects/shotup_ant1.png") == NULL);
    /* drawn: the board redraws where the particles are, and again when they go */
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    pr_board_set_particles(&b, p, n);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4) > 0);
    pr_emit_stop(&em, k);
    pr_emit_step(&em, 3100);
    CHECK_EQ(em.n, 0);
    CHECK_EQ(em.em[k].on, 0); /* the slot is free again */
    pr_board_set_particles(&b, p, pr_emit_particles(&em, 3100, p, PR_BOARD_PARTICLES));
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4) > 0);
}

static void fall_hidden_below_the_opening(void);
static void a_death_that_goes_with_its_unit(void);
static void new_chasms_drop_from_the_back(void);
static void a_falling_tile_takes_its_mark(void);
static void a_gain_icon_rises(void);
static void two_tiles_one_box(void);
static void an_armor_shell_comes_and_goes(void);
static void water_drains_and_snow_falls(void);
static void rain_falls_on_its_tiles(void);
static void the_kept_ground_changes_no_pixel(void);
static void ice_grows_over_a_building(void);
static void the_marker_loses_its_diamond(void);
static void the_repair_keeps_the_green_edge(void);
static void marks_lie_as_low_as_their_tile(void);
static void bounces_reuse_finished_entries(void);
static void a_bounce_goes_straight_out_and_back(void);
static void a_tile_falls_away(void);
static void the_island_after_the_fall(void);
static void one_arc_per_shell(void);
static void a_status_alone_outlines_in_grey(void);
static void a_shield_opens_on_the_moving_unit(void);
static void a_wreck_on_its_tile(void);
static void what_lies_over_what(void);
static void queued_light_red_by_team(void);
static void skull_place(void);
static void the_cursor_lies_on_the_ground(void);
static void the_selected_unit_has_its_outline(void);
static void a_pod_and_a_spawn_mark_under_the_aim(void);
/* a made-up font: every character a full block of 8 x 11 in a cell of 10 */
static PrFont *block_font(void)
{
    enum { CELL = 10, H = 13, W = CELL * PR_FONT_CHARS };
    static uint16_t px[W * (H + 1)];
    static uint8_t mask[(W + 7) / 8 * (H + 1)];
    static PrFont f;
    memset(px, 0xFF, sizeof px);
    memset(mask, 0, sizeof mask);
    for (int y = 2; y < 13; y++)
        for (int x = 0; x < W; x++)
            if (x % CELL < 8)
                mask[(y) * ((W + 7) / 8) + (x >> 3)] |= (uint8_t)(0x80 >> (x & 7));
    memset(&f, 0, sizeof f);
    f.im.width = W, f.im.height = H + 1;
    f.im.pixels = px, f.im.mask = mask;
    f.cell_w = CELL, f.height = H, f.ascent = 12, f.cap_top = 1;
    memset(f.adv, 9, sizeof f.adv);
    return &f;
}

/* the Options page's Grid Coordinates (VM picture 2026-12-22): on the two
   front sides only, and gone without a trace when switched off */
TEST(coordinates_on_the_front_sides)
{
    PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    board_state();
    full_draw(320, 33, (GcPoint){ -1, -1 });
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK(same_frames());
    pr_board_set_coords(&b, block_font());
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4) >= 1);
    int over = 0, left = 0, right = 0;
    for (int y = 0; y < 480; y++)
        for (int x = 0; x < 640; x++) {
            if (g_pix_a[y * 640 + x] == g_pix_b[y * 640 + x])
                continue;
            /* the front sides' top edges: from (320, 33 + 336) up to the corners at x 96 and 544, slope 3 / 4 */
            int edge = 370 - abs(x - 320) * 3 / 4;
            over += y < edge;
            left += x < 320;
            right += x >= 320;
        }
    CHECK_EQ(over, 0);
    CHECK(left > 8 * 80);
    CHECK_EQ(left > right - 200 && left < right + 200, 1);
    pr_board_set_coords(&b, NULL);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
    CHECK(same_frames());
}

static PrOptScreen g_opt;
static void opt_add(int kind, int group)
{
    g_opt.item[g_opt.n].kind = kind;
    g_opt.item[g_opt.n++].group = group;
}
static int opt_go(int from, int dx, int dy)
{
    g_opt.sel = from;
    return pr_opt_move(&g_opt, dx, dy);
}

/* the Options page: the D-pad's way through the columns; no rows overlap */
TEST(options_moves)
{
    memset(&g_opt, 0, sizeof g_opt);
    opt_add(PR_OPT_SLIDER, 0); /* 0 to 2: Gameplay */
    opt_add(PR_OPT_CHECK, 0);
    opt_add(PR_OPT_CHECK, 0);
    opt_add(PR_OPT_CHECK, 1); /* 3: Video */
    opt_add(PR_OPT_BUTTON, 2); /* 4: Controls, under Gameplay */
    opt_add(PR_OPT_SLIDER, 3); /* 5, 6: Sound, under Video */
    opt_add(PR_OPT_CHECK, 3);
    CHECK_EQ(opt_go(0, 0, 1), 1);
    CHECK_EQ(opt_go(2, 0, 1), 4); /* from the upper box into the lower */
    CHECK_EQ(opt_go(4, 0, 1), 3); /* on into the next column */
    CHECK_EQ(opt_go(3, 0, 1), 5);
    CHECK_EQ(opt_go(3, 0, -1), 4);
    CHECK_EQ(opt_go(4, 0, -1), 2);
    CHECK_EQ(opt_go(6, 0, 1), 0); /* round the ends */
    CHECK_EQ(opt_go(0, 0, -1), 6);
    CHECK_EQ(opt_go(0, 1, 0), 0); /* a slider: Left / Right are its own */
    CHECK_EQ(opt_go(5, -1, 0), 5);
    g_opt.item[5].dim = 1; /* greyed: they change the column */
    CHECK_EQ(opt_go(5, -1, 0), 4);
    g_opt.item[5].dim = 0;
    CHECK_EQ(opt_go(2, 1, 0), 3);
    CHECK_EQ(opt_go(3, 1, 0), 3); /* no column there */
    CHECK_EQ(opt_go(4, 1, 0), 6); /* the row at its height (the Gameplay box is higher since the language row) */
    CHECK_EQ(opt_go(6, -1, 0), 4);
    CHECK_EQ(opt_go(1, -1, 0), 1); /* no column there */
    CHECK_EQ(opt_go(6, 1, 0), 6);
    for (int i = 0; i < g_opt.n; i++)
        for (int k = 0; k < i; k++) {
            PrRect p = pr_opt_row(&g_opt, i), q = pr_opt_row(&g_opt, k);
            CHECK(p.x + p.w <= q.x || q.x + q.w <= p.x || p.y + p.h <= q.y || q.y + q.h <= p.y);
        }
    /* every kind draws inside the frame, without fonts too */
    PrFrame fb = { g_pix_a, 640, 480 };
    for (g_opt.sel = 0; g_opt.sel < g_opt.n; g_opt.sel++) {
        g_opt.item[g_opt.sel].pos = 5, g_opt.item[g_opt.sel].max = 3; /* over the end: the knob stays on the track */
        pr_opt_draw(&g_opt, NULL, NULL, NULL, NULL, NULL, &fb);
        PrRect r = pr_opt_row(&g_opt, g_opt.sel);
        CHECK(g_pix_a[(r.y + 4) * 640 + r.x + 16] != 0);
    }
    snprintf(g_opt.item[0].tip, sizeof g_opt.item[0].tip, "A b. A b.");
    g_opt.sel = 0;
    PrFont *f = block_font();
    pr_opt_draw(&g_opt, f, f, f, f, f, &fb);
    memcpy(g_pix_b, g_pix_a, sizeof g_pix_b);
    g_opt.item[0].tip[0] = '\0';
    pr_opt_draw(&g_opt, f, f, f, f, f, &fb);
    int low = 0, same = 1; /* the text stands under all the rows */
    for (int i = 0; i < g_opt.n; i++) {
        PrRect r = pr_opt_row(&g_opt, i);
        low = r.y + r.h > low ? r.y + r.h : low;
    }
    for (int i = 0; i < 640 * 480; i++)
        if (g_pix_a[i] != g_pix_b[i]) {
            same = 0;
            CHECK(i / 640 >= low);
        }
    CHECK(!same);
}

static int count_color(const uint16_t *pix, uint16_t c);

/* the mites leave a living mech: its tile once, then their burst */
TEST(mites_leave_a_mech)
{
    static PrBoard b;
    static PrEmit em;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    GcPoint at = { -1, -1 };
    board_state();
    add_walker(5, 2, 3, 3);
    gc_pawn_find(&g_st, 5)->mites = 1;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 1000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(pr_board_mites_gone(&b, &at), 0);
    pr_board_set_time(&b, 1000 + 750); /* the pulse redraws the unit */
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8) >= 1);
    gc_pawn_find(&g_st, 5)->mites = 0;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(pr_board_mites_gone(&b, &at), 1);
    CHECK(at.x == 2 && at.y == 3);
    CHECK_EQ(pr_board_mites_gone(&b, &at), 0);
    GsEmitter e;
    memset(&e, 0, sizeof e);
    snprintf(e.image, sizeof e.image, "combat/tiles_test/ground_0.png");
    e.burst_count = e.max_particles = 4;
    e.lifespan = 1, e.speed = 6, e.max_alpha = 1;
    pr_emit_init(&em, 7);
    CHECK_EQ(pr_emit_mites(&em, &g_pack, &e, 2, 3, 2000), 0);
    pr_emit_step(&em, 2100);
    PrParticle p[PR_BOARD_PARTICLES];
    CHECK_EQ(pr_emit_particles(&em, 2100, p, PR_BOARD_PARTICLES), 4);
    pr_emit_step(&em, 3200);
    CHECK_EQ(em.n, 0);
}

/* the frame of an armored unit's bar: two more borders outside, the pips in
   place; a living armor psion gives it too, acid takes it away */
static int count_px(uint16_t c)
{
    int n = 0;
    for (int i = 0; i < 640 * 480; i++)
        n += g_pix_a[i] == c;
    return n;
}

TEST(armor_has_its_own_bar)
{
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    static const int32_t five[1] = { 5 };
    board_state();
    add_walker(5, 2, 3, 3);
    add_walker(6, 6, 6, 3);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_pips(&b, five, 1);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    int light = count_px(0xBDF7), dark = count_px(0x4228);
    CHECK(!pr_armored(&g_st, gc_pawn_find(&g_st, 5)));
    gc_pawn_find(&g_st, 5)->flags |= GC_PAWN_ARMOR;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK(pr_armored(&g_st, gc_pawn_find(&g_st, 5)));
    CHECK(count_px(0xBDF7) > light + 40);
    CHECK(count_px(0x4228) > dark + 40);
    memcpy(g_pix_b, g_pix_a, sizeof g_pix_a);
    gc_pawn_find(&g_st, 5)->flags &= ~(uint32_t)GC_PAWN_ARMOR; /* the changed rectangle is redrawn */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(count_px(0xBDF7), light);
    CHECK_EQ(count_px(0x4228), dark);
    gc_pawn_find(&g_st, 6)->flags |= GC_PAWN_LEADER_ARMOR; /* the psion's armor: the same picture */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK(pr_armored(&g_st, gc_pawn_find(&g_st, 5)));
    CHECK(!pr_armored(&g_st, gc_pawn_find(&g_st, 6)));
    CHECK(same_frames());
    gc_pawn_find(&g_st, 6)->health = 0; /* the psion dies: the plain bar is back at once */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(count_px(0xBDF7), light);
    gc_pawn_find(&g_st, 5)->flags |= GC_PAWN_ARMOR | GC_PAWN_ACID;
    CHECK(!pr_armored(&g_st, gc_pawn_find(&g_st, 5)));
}

/* a burning unit with acid: both pulses multiplied; bars of 6 and more points
   (VM lab 2026-12-26) */
TEST(two_pulses_and_long_bars)
{
    CHECK_EQ(pr_board_state_tint(1, 1, 0), pr_board_state_tint(1, 0, 0)); /* orange */
    CHECK_EQ(pr_board_state_tint(1, 1, 8), pr_board_state_tint(0, 1, 8)); /* green */
    CHECK_EQ(pr_board_state_tint(1, 0, 8), 0xFFFFFF);
    CHECK_EQ(pr_board_state_tint(0, 1, 0), 0xFFFFFF);
    uint32_t half = pr_board_state_tint(1, 1, 4); /* measured about (0.65, 0.78, 0.35) */
    CHECK((half >> 16) > 145 && (half >> 16) < 175);
    CHECK((half >> 8 & 255) > 180 && (half >> 8 & 255) < 200);
    CHECK((half & 255) > 65 && (half & 255) < 95);
    CHECK_EQ(pr_board_state_tint(1, 1, 12), half);
    static const int w[] = { 2, 2, 1, 1, 1 }; /* 6 to 10 points */
    for (int k = 0; k < 5; k++)
        CHECK_EQ(pr_board_pip_width(6 + k), w[k]);
}

/* a belt's arrow is over the unit that stands on it, and only there */
TEST(belt_arrow_over_a_unit)
{
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    b.belt_icon[1] = gd_pack_find_image(&g_pack, "combat/structures/str_test1_on.png", NULL);
    CHECK(b.belt_icon[1] >= 0);
    add_walker(5, 2, 3, 3);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    memcpy(g_pix_b, g_pix_a, sizeof g_pix_a);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    b.belt_icon[1] = gd_pack_find_image(&g_pack, "combat/structures/str_test1_on.png", NULL);
    b.belt[4 * 8 + 4] = 1; /* an empty belt: no arrow */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK(same_frames());
    b.belt[3 * 8 + 2] = 1;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK(!same_frames());
    /* flames or a pool on the empty belt: the arrow too, not when it is cracked (End Turn pictures 2026-12-27) */
    static const uint16_t on[3] = { GC_TILE_FIRE, GC_TILE_ACID, GC_TILE_FIRE | GC_TILE_CRACKED };
    for (int k = 0; k < 3; k++) {
        for (int belt = 0; belt < 2; belt++) {
            board_state();
            gc_tile(&g_st, (GcPoint){ 4, 4 })->flags |= on[k];
            pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
            b.belt_icon[1] = gd_pack_find_image(&g_pack, "combat/structures/str_test1_on.png", NULL);
            b.belt[4 * 8 + 4] = belt ? 1 : -1;
            pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
            if (!belt)
                memcpy(g_pix_b, g_pix_a, sizeof g_pix_a);
        }
        CHECK(same_frames() == (k == 2));
    }
}

/* a resisted hit's flash: flat, then the colour over the art, then nothing */
TEST(a_resist_flash_fades_slowly)
{
    static PrBoard b;
    PrFrame fa = { g_pix_a, 640, 480 }, fbb = { g_pix_b, 640, 480 };
    PrRect d[8];
    const int8_t x = 2, y = 3;
    const uint16_t green = 0x37E6u;
    board_state();
    add_walker(5, 2, 3, 3);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 1000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fbb, d, 8);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    memcpy(g_pix_a, g_pix_b, sizeof g_pix_a);
    pr_board_set_flash_rgb(&b, &x, &y, 1, 1000, 0x32FF32u | PR_BOARD_FLASH_SLOW);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    int flat = count_color(g_pix_a, green), base = count_color(g_pix_b, green);
    CHECK(flat > base);
    pr_board_set_time(&b, 1000 + PR_BOARD_FLASH_SLOW_MS + PR_BOARD_FLASH_SLOW_FADE_MS / 2);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8) >= 1);
    CHECK(count_color(g_pix_a, green) < flat);
    CHECK(!same_frames());
    pr_board_set_time(&b, 1000 + PR_BOARD_FLASH_SLOW_MS + PR_BOARD_FLASH_SLOW_FADE_MS);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK_EQ(count_color(g_pix_a, green), base);
}

/* the power bar's last slots (videos 2026-12-23): at risk they pulse, lost
   they are red and fade, a resisted hit makes them green; then as before */
TEST(power_bar_risk_loss_resist)
{
    static PrHud h;
    static PrHudState hs;
    static PrHudText text;
    PrFrame a = { g_pix_a, 640, 480 }, b = { g_pix_b, 640, 480 };
    PrRect out[16], r;
    const uint16_t green = 0x47E8u, red = 0xF965u; /* (65, 255, 65), (255, 47, 45) */
    memset(&h, 0, sizeof h);
    memset(&hs, 0, sizeof hs);
    pr_hud_init(&h, &g_pack, &text);
    hs.power = 4, hs.turns_left = 4, hs.defense = -1, hs.tile.image = -1;
    memset(g_pix_a, 0, sizeof g_pix_a);
    memset(g_pix_b, 0, sizeof g_pix_b);
    pr_hud_draw(&h, &hs, &b, 1, out, 16);
    pr_hud_draw(&h, &hs, &a, 1, out, 16);
    CHECK_EQ(pr_hud_power_fx(&h, &hs, 1, &a, &r), 0); /* nothing: no drawing */
    hs.pow_kind = PR_HUD_POW_RISK, hs.pow_n = 2, hs.pow_ms = 0;
    CHECK_EQ(pr_hud_power_fx(&h, &hs, 0, &a, &r), 1);
    CHECK_EQ(pr_hud_power_fx(&h, &hs, 0, &a, &r), 0); /* the same step */
    hs.pow_ms = 250;
    CHECK_EQ(pr_hud_power_fx(&h, &hs, 0, &a, &r), 1);
    CHECK(!same_frames());
    hs.pow_kind = PR_HUD_POW_LOST, hs.pow_ms = 0;
    pr_hud_power_fx(&h, &hs, 0, &a, &r);
    int reds = count_color(g_pix_a, red);
    CHECK_EQ(reds, 2 * 7 * 15); /* two slots' fill */
    hs.pow_ms = PR_HUD_POW_RED_MS + PR_HUD_POW_FADE_MS;
    pr_hud_power_fx(&h, &hs, 0, &a, &r);
    CHECK_EQ(count_color(g_pix_a, red), 0);
    hs.pow_kind = PR_HUD_POW_RESISTED, hs.pow_n = 1, hs.pow_ms = 0;
    pr_hud_power_fx(&h, &hs, 0, &a, &r);
    CHECK_EQ(count_color(g_pix_a, green), count_color(g_pix_b, green) + 7 * 15);
    hs.pow_kind = PR_HUD_POW_NONE;
    CHECK_EQ(pr_hud_power_fx(&h, &hs, 0, &a, &r), 1);
    CHECK(same_frames());
}

/* every pixel the interface changes lies in a rectangle that it gives back
   (the caller sends only those to the screen): a walking bomb's small box
   beside each row, then selected, End Turn armed, and gone (tester
   2026-12-24: "does not show up until you switch mechs") */
TEST(hud_changes_lie_in_its_rects)
{
    static PrHud h;
    static PrHudState hs;
    static PrHudText text;
    PrFrame a = { g_pix_a, 640, 480 };
    PrRect out[PR_HUD_RECTS], area[PR_HUD_RECTS];
    memset(&h, 0, sizeof h);
    memset(&hs, 0, sizeof hs);
    pr_hud_init(&h, &g_pack, &text);
    hs.power = 4, hs.turns_left = 4, hs.defense = -1, hs.tile.image = -1, hs.player_turn = 1, hs.nmech = 3;
    for (int k = 0; k < 3; k++)
        hs.mech[k].id = k, hs.mech[k].health = hs.mech[k].max_health = 3, hs.mech[k].active = 1, hs.mech[k].portrait = hs.mech[k].icon = -1,
        hs.mech[k].level = -1;
    memset(g_pix_a, 0, sizeof g_pix_a);
    pr_hud_draw(&h, &hs, &a, 1, out, PR_HUD_RECTS);
    int na = pr_hud_rects(area, PR_HUD_RECTS), seen = 0;
    for (int step = 0; step < 12; step++) {
        int row = step / 4, kind = step % 4; /* shown, selected, armed, gone */
        memcpy(g_pix_b, g_pix_a, sizeof g_pix_b);
        hs.ntemp = kind < 3;
        hs.temp_row[0] = row;
        hs.temp[0] = (PrHudMech){ .id = 90, .health = 1, .max_health = 1, .active = 1, .portrait = -1, .icon = -1 };
        hs.temp[0].selected = kind == 1;
        hs.end_confirm = kind == 2 ? 2 : 0;
        int n = pr_hud_draw(&h, &hs, &a, 0, out, PR_HUD_RECTS), changed = 0, missed = 0, outside = 0;
        for (int y = 0; y < 480; y++)
            for (int x = 0; x < 640; x++) {
                if (g_pix_a[y * 640 + x] == g_pix_b[y * 640 + x])
                    continue;
                int in = 0, ina = 0;
                for (int k = 0; k < n; k++)
                    in |= x >= out[k].x && x < out[k].x + out[k].w && y >= out[k].y && y < out[k].y + out[k].h;
                for (int k = 0; k < na; k++)
                    ina |= x >= area[k].x && x < area[k].x + area[k].w && y >= area[k].y && y < area[k].y + area[k].h;
                changed++, missed += !in, outside += !ina;
            }
        CHECK(kind == 3 || changed > 100);
        CHECK_EQ(missed, 0);
        CHECK_EQ(outside, 0);
        seen += changed;
    }
    CHECK(seen > 0);
}

/* the battle's Game Timer UI: its box at the top, the turns box lower; off:
   the picture of before */
TEST(timer_box_moves_the_turns_down)
{
    static PrHud h;
    static PrHudState hs;
    PrFrame a = { g_pix_a, 640, 480 }, b = { g_pix_b, 640, 480 };
    PrRect out[16];
    memset(&h, 0, sizeof h);
    memset(&hs, 0, sizeof hs);
    static PrHudText text;
    pr_hud_init(&h, &g_pack, &text);
    hs.turns_left = 4, hs.defense = -1, hs.tile.image = -1;
    memset(g_pix_a, 0, sizeof g_pix_a);
    memset(g_pix_b, 0, sizeof g_pix_b);
    pr_hud_draw(&h, &hs, &b, 1, out, 16);
    snprintf(hs.timer, sizeof hs.timer, "Game Time: 0:00:01");
    CHECK(pr_hud_draw(&h, &hs, &a, 0, out, 16) >= 1); /* a new second draws */
    CHECK(!same_frames());
    memset(g_pix_a, 0, sizeof g_pix_a);
    hs.timer[0] = '\0';
    pr_hud_draw(&h, &hs, &a, 1, out, 16);
    CHECK(same_frames());
}

/* what the unit panel and the tile box show is in the check value: a change
   of one of them alone draws again (2026-12-25: the later status icons, the
   uses left and the things on a tile stayed old) */
TEST(panel_changes_draw_again)
{
    static PrHud h;
    static PrHudState hs;
    PrFrame a = { g_pix_a, 640, 480 };
    PrRect out[PR_HUD_RECTS];
    memset(&h, 0, sizeof h);
    memset(&hs, 0, sizeof hs);
    static PrHudText text;
    pr_hud_init(&h, &g_pack, &text);
    hs.turns_left = 4, hs.defense = -1, hs.tile.image = -1, hs.unit.show = 1, hs.tile.show = 1, hs.tile.big = 1, hs.tile.mark_image = -1;
    pr_hud_draw(&h, &hs, &a, 1, out, PR_HUD_RECTS);
    CHECK_EQ(pr_hud_draw(&h, &hs, &a, 0, out, PR_HUD_RECTS), 0);
    for (int k = 0; k < PR_ST_COUNT; k++) {
        hs.unit.icons ^= PR_ST(k);
        CHECK(pr_hud_draw(&h, &hs, &a, 0, out, PR_HUD_RECTS) > 0);
    }
    hs.unit.uses[1] = 2;
    CHECK(pr_hud_draw(&h, &hs, &a, 0, out, PR_HUD_RECTS) > 0);
    hs.unit.weapon_passive[0] = 1;
    CHECK(pr_hud_draw(&h, &hs, &a, 0, out, PR_HUD_RECTS) > 0);
    snprintf(hs.tile.mark_title, sizeof hs.tile.mark_title, "X");
    CHECK(pr_hud_draw(&h, &hs, &a, 0, out, PR_HUD_RECTS) > 0);
    hs.tile.nmark = 1;
    snprintf(hs.tile.mark[0], sizeof hs.tile.mark[0], "Y");
    CHECK(pr_hud_draw(&h, &hs, &a, 0, out, PR_HUD_RECTS) > 0);
    hs.tile.npiece = 1, hs.tile.piece[0].frames = 1;
    CHECK(pr_hud_draw(&h, &hs, &a, 0, out, PR_HUD_RECTS) > 0);
    hs.tile.piece[0].dx = 3;
    CHECK(pr_hud_draw(&h, &hs, &a, 0, out, PR_HUD_RECTS) > 0);
    CHECK_EQ(pr_hud_draw(&h, &hs, &a, 0, out, PR_HUD_RECTS), 0);
}

/* a custom tile (Board:SetCustomTile) is the ground block: water keeps its own
   picture */
TEST(custom_tile_is_the_ground_only)
{
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[4];
    static const int terrain[2] = { 3 /* water */, 0 /* ground */ };
    for (int i = 0; i < 2; i++) {
        board_state();
        gc_tile(&g_st, (GcPoint){ 2, 2 })->terrain = (int8_t)terrain[i];
        pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
        CHECK_EQ(pr_board_set_custom(&b, 2, 2, 8, "units/test/walker.png"), 0);
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 4);
        full_draw(320, 33, (GcPoint){ -1, -1 });
        CHECK_EQ(same_frames(), i == 0);
    }
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s SYNTHETIC.pak\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 2;
    }
    g_size = fread(g_words, 1, sizeof g_words, f);
    fclose(f);
    int rc = gd_pack_parse(&g_pack, (const uint8_t *)g_words, g_size);
    if (rc != GD_PACK_OK) {
        fprintf(stderr, "%s: %s\n", argv[1], gd_pack_error(rc));
        return 2;
    }
    RUN(init_reports_missing_names);
    RUN(tile_set_in_use);
    RUN(strip_with_lengths);
    RUN(custom_tile_is_the_ground_only);
    RUN(web_grows_and_tears);
    RUN(full_draw_places_floor_at_location);
    RUN(pawn_sprite_row_and_offset);
    RUN(red_flash_then_back);
    RUN(pawn_faces_right_mirrored);
    RUN(emitter_trail);
    RUN(mites_leave_a_mech);
    RUN(power_bar_risk_loss_resist);
    RUN(hud_changes_lie_in_its_rects);
    RUN(armor_has_its_own_bar);
    RUN(a_vek_gains_health);
    RUN(two_pulses_and_long_bars);
    RUN(belt_arrow_over_a_unit);
    RUN(a_resist_flash_fades_slowly);
    RUN(incremental_equals_full_draw);
    RUN(order_overlay_shows_all_bars);
    RUN(redraw_area_restores_the_board);
    RUN(clipping_at_the_screen_edge);
    RUN(marks_draw_and_redraw);
    RUN(grass_fallback_and_acid_water);
    RUN(acid_pool_over_ground);
    RUN(building_pieces);
    RUN(fire_layers);
    RUN(effect_clock);
    RUN(fires_change_together);
    RUN(water_strip);
    RUN(fire_starts_per_tile);
    RUN(rubble_last_frame);
    RUN(mission_structure);
    RUN(repair_bar_fills_from_the_press);
    RUN(glow_fills_the_healed_pip_once);
    RUN(fall_hidden_below_the_opening);
    RUN(new_chasms_drop_from_the_back);
    RUN(a_falling_tile_takes_its_mark);
    RUN(a_gain_icon_rises);
    RUN(two_tiles_one_box);
    RUN(an_armor_shell_comes_and_goes);
    RUN(water_drains_and_snow_falls);
    RUN(rain_falls_on_its_tiles);
    RUN(ice_grows_over_a_building);
    RUN(marks_lie_as_low_as_their_tile);
    RUN(the_repair_keeps_the_green_edge);
    RUN(the_marker_loses_its_diamond);
    RUN(bounces_reuse_finished_entries);
    RUN(a_bounce_goes_straight_out_and_back);
    RUN(a_tile_falls_away);
    RUN(the_island_after_the_fall);
    RUN(one_arc_per_shell);
    RUN(a_status_alone_outlines_in_grey);
    RUN(a_shield_opens_on_the_moving_unit);
    RUN(coordinates_on_the_front_sides);
    RUN(options_moves);
    RUN(timer_box_moves_the_turns_down);
    RUN(acid_ice_is_green);
    RUN(history_from_the_first_state);
    RUN(the_kept_ground_changes_no_pixel);
    RUN(panel_changes_draw_again);
    RUN(a_death_that_goes_with_its_unit);
    RUN(a_wreck_on_its_tile);
    RUN(what_lies_over_what);
    RUN(queued_light_red_by_team);
    RUN(skull_place);
    RUN(the_cursor_lies_on_the_ground);
    RUN(the_selected_unit_has_its_outline);
    RUN(a_pod_and_a_spawn_mark_under_the_aim);
    return test_report();
}

TEST(fall_hidden_below_the_opening)
{
    /* tester 2026-11-28: a falling Vek showed in front of the tile that hides
       it; near the end of its fall it is below the opening: not drawn */
    static PrBoard b;
    PrFrame fa = { g_pix_a, 640, 480 }, fbb = { g_pix_b, 640, 480 };
    PrRect d[8];
    uint32_t t = PR_BOARD_FALL_MS - 10;
    board_state();
    gc_tile(&g_st, (GcPoint){ 2, 2 })->terrain = 9;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, t);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    CHECK(pr_board_fx_fall(&b, 2, 2, "Walker", 0, 0) > 0);
    pr_board_set_time(&b, t);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fbb, d, 8);
    CHECK(same_frames());
    /* early in the fall it shows */
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    CHECK(pr_board_fx_fall(&b, 2, 2, "Walker", 0, 0) > 0);
    pr_board_set_time(&b, 1);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fbb, d, 8);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 1);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK(!same_frames());
}

TEST(a_death_that_goes_with_its_unit)
{
    /* VM lab 2026-12-26 (dead_water, dead_chasm, boss_water): the strip moves
       with the pushed unit; the water ends it, the chasm takes its picture */
    static PrBoard b;
    PrFrame fa = { g_pix_a, 640, 480 }, fbb = { g_pix_b, 640, 480 };
    PrRect d[8];
    PrSlide s = { .id = 77, .dx = -20, .dy = -15 };
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 1);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK(pr_board_fx_anim_hold(&b, 2, 2, "Walker", 1) >= 0);
    pr_board_fx_with(&b, 77);
    pr_board_set_slides(&b, &s, 1);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fbb, d, 8);
    CHECK(!same_frames());
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    pr_board_set_slides(&b, NULL, 0); /* it has come: on its tile */
    memcpy(g_pix_b, g_pix_a, sizeof g_pix_a);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fbb, d, 8);
    CHECK(!same_frames());
    CHECK_EQ(b.nfxq, 1);
    pr_board_fx_sink(&b, 1, 2); /* another tile */
    CHECK_EQ(b.nfxq, 1);
    CHECK(pr_board_fx_fall(&b, 2, 2, "Walker", 1, 1) > 0);
    CHECK_EQ(b.nfxq, 1); /* the strip has ended, the fall is there */
    CHECK_EQ(b.fxq[0].kind, 6);
    CHECK_EQ(b.fxq[0].ice, 1);
    pr_board_fx_sink(&b, 2, 2); /* no strip: nothing */
    CHECK_EQ(b.nfxq, 1);
}

TEST(new_chasms_drop_from_the_back)
{
    /* tester 2026-11-28: a Cataclysm column fell all at once; the game drops
       the tiles one by one from the back (video 0725_096 at 41.4 s) */
    static PrBoard b;
    PrFrame fa = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 100);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK_EQ(b.ntdrop, 0);
    gc_tile(&g_st, (GcPoint){ 3, 3 })->terrain = 9;
    gc_tile(&g_st, (GcPoint){ 1, 2 })->terrain = 9;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK_EQ(b.ntdrop, 2);
    CHECK(b.tdrop[0].x == 1 && b.tdrop[0].y == 2 && b.tdrop[0].start == 100); /* the back first */
    CHECK(b.tdrop[1].x == 3 && b.tdrop[1].y == 3 && b.tdrop[1].start == 100 + PR_BOARD_DROP_STEP_MS);
    CHECK(b.tdrop[0].terrain != 9);
}

/* the mark of a falling tile falls too and goes with it; smoke stays (VM video 1376_002) */
TEST(a_falling_tile_takes_its_mark)
{
    static PrBoard b;
    PrFrame fa = { g_pix_a, 640, 480 };
    PrRect d[8];
    static const int8_t xs[2] = { 3, 5 }, ys[2] = { 3, 5 };
    static const char *const names[2] = { "units/test/walker.png", "units/test/walker.png" };
    static const uint32_t tints[2] = { 0, 0 };
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_env_marks(&b, xs, ys, names, tints, 2);
    pr_board_set_time(&b, 100);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK_EQ(b.nenv, 2);
    gc_tile(&g_st, (GcPoint){ 3, 3 })->terrain = 9;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK(b.ntdrop == 1 && b.tdrop[0].marked);
    CHECK_EQ(b.nenv, 2); /* still there, on its way down */
    pr_board_set_time(&b, 100 + PR_BOARD_DROP_MS / 2);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8) > 0);
    CHECK_EQ(b.nenv, 2);
    pr_board_set_time(&b, 100 + PR_BOARD_DROP_MS + 1);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK(b.nenv == 1 && b.env[0].x == 5);
    full_draw(320, 33, (GcPoint){ -1, -1 }); /* no old ground left */
    pr_board_clear_env_mark(&b, 5, 5);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK(same_frames());
    /* on a mountain the mark is drawn twice: under it, and at half strength
       over it (VM video 2026-12-23 09:52:39): not as on the bare ground */
    GcTile *t = gc_tile(&g_st, (GcPoint){ 5, 5 });
    uint32_t changed[2] = { 0, 0 };
    static const uint32_t soft = 12u << 25; /* the game's marks: 3/4 */
    for (int k = 0; k < 2; k++) {
        t->terrain = k ? 4 : 0;
        t->health = k ? 2 : 0;
        full_draw(320, 33, (GcPoint){ -1, -1 });
        pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
        pr_board_set_env_marks(&b, xs + 1, ys + 1, names, &soft, 1);
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
        for (int i = 0; i < 640 * 480; i++)
            if (g_pix_a[i] != g_pix_b[i])
                changed[k] = changed[k] * 31 + g_pix_a[i];
    }
    CHECK(changed[0] && changed[1] && changed[0] != changed[1]);
}

/* a psion's icon rises over the unit that gains by it (VM video 2026-12-23 10:06:13) */
TEST(a_gain_icon_rises)
{
    static PrBoard b;
    PrFrame fa = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 100);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    memcpy(g_pix_b, g_pix_a, sizeof g_pix_b);
    CHECK_EQ(pr_board_fx_gain(&b, 3, 3, "units/test/walker.png", 100), 0);
    CHECK_EQ(pr_board_fx_gain(&b, 3, 3, "no/such.png", 100), -1);
    int top[2] = { -1, -1 };
    for (int k = 0; k < 2; k++) {
        pr_board_set_time(&b, k ? 800 : 110);
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
        for (int i = 0; i < 640 * 480 && top[k] < 0; i++)
            if (g_pix_a[i] != g_pix_b[i])
                top[k] = i / 640;
    }
    CHECK(top[0] > 0 && top[1] > 0 && top[1] < top[0]);
    CHECK(top[0] - top[1] <= 24 * 8 / 21 + 2); /* 8 px of the game's in all */
    pr_board_set_time(&b, 1200);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK(same_frames());
}

/* armor stops a hit: the shell comes and goes in 0.96 s, over the next frames too, and nothing stays (VM video 2026-12-23 05:20:58) */
TEST(an_armor_shell_comes_and_goes)
{
    static PrBoard b;
    PrFrame fa = { g_pix_a, 640, 480 };
    PrRect d[8];
    int changed[3];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 100);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    memcpy(g_pix_b, g_pix_a, sizeof g_pix_b);
    CHECK_EQ(pr_board_fx_armor(&b, 3, 3, "units/test/walker.png", 100), 0);
    CHECK_EQ(pr_board_fx_armor(&b, 3, 3, "no/such.png", 100), -1);
    static const uint32_t at[3] = { 100 + PR_ARMOR_MS / 4, 100 + PR_ARMOR_MS / 2, 100 + PR_ARMOR_MS };
    int yellow = 0;
    for (int k = 0; k < 3; k++) {
        pr_board_set_time(&b, at[k]);
        pr_board_fx_clear_images(&b); /* a new frame */
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
        changed[k] = 0;
        for (int i = 0; i < 640 * 480; i++) {
            changed[k] += g_pix_a[i] != g_pix_b[i];
            yellow += k == 1 && g_pix_a[i] == 0xFFE0u;
        }
    }
    CHECK(changed[0] > 0 && changed[0] == changed[1] && yellow > 0);
    CHECK_EQ(changed[2], 0);
}

/* the train (VM video 2026-12-23 12:10:54): one yellow box round both its
   tiles without a line between them, the light ground under both, its ride a
   green arrow; in the air of a leap the landing tile is green */
TEST(two_tiles_one_box)
{
    static PrBoard b;
    PrFrame fa = { g_pix_a, 640, 480 };
    PrRect d[8];
    uint8_t marks[GC_BOARD_MAX * GC_BOARD_MAX] = { 0 };
    board_state();
    add_walker(1, 3, 3, 3);
    GcPawn *t = gc_pawn_find(&g_st, 1);
    t->team = 1;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    int cx = 320, y3 = 33 + 21 * 6 + 21; /* the middle of (3,3); tiles of 28 x 21 here */
    static uint16_t one[2];
    for (int k = 0; k < 2; k++) {
        t->extra_count = (int8_t)k;
        t->extra[0] = (GcPoint){ 0, 1 };
        pr_board_set_time(&b, 100 + (uint32_t)k);
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
        one[k] = g_pix_a[(y3 + 21 + 12) * 640 + cx - 28]; /* low in (3,4) */
    }
    CHECK(one[0] != one[1]); /* the light ground there too */
    marks[3 * 8 + 3] = marks[4 * 8 + 3] = PR_MARK_OUTLINE;
    pr_board_set_time(&b, 200);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, marks, &fa, d, 8);
    int seam = 0, edge = 0, gaps = 0;
    for (int x = cx - 20; x < cx - 8; x++) /* the line between them: no yellow */
        seam += g_pix_a[(y3 + (x - (cx - 28)) * 21 / 28) * 640 + x] == 0xEF06u;
    for (int r = 2; r < 40; r++) { /* the upper left side, over the corner: no gap */
        int x = cx - (r * 28 + 14) / 21 + 2, hit = g_pix_a[(y3 - 20 + r) * 640 + x] == 0xEF06u;
        edge += hit;
        gaps += !hit;
    }
    CHECK_EQ(seam, 0);
    CHECK(edge == 38 && gaps == 0);
}

TEST(water_drains_and_snow_falls)
{
    /* preview recordings 2026-12-21: Support_Waterdrill (the water fades out
       over the chasm), Support_Blizzard (flakes, then they fade) */
    static PrBoard b;
    PrFrame fa = { g_pix_a, 640, 480 }, fb = { g_pix_b, 640, 480 };
    PrRect d[8];
    board_state();
    gc_tile(&g_st, (GcPoint){ 3, 3 })->terrain = 3;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 100);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    gc_tile(&g_st, (GcPoint){ 3, 3 })->terrain = 9;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK(b.ntdrop == 1 && b.tdrop[0].terrain == 3);
    pr_board_set_time(&b, 100 + PR_BOARD_DROP_MS + PR_BOARD_DRAIN_MS);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK_EQ(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8), 0); /* at rest: nothing to draw */
    memcpy(g_pix_b, g_pix_a, sizeof g_pix_b);
    pr_board_snowfall(&b, 1, 1, 3, 3, 2000);
    uint32_t t0 = 100 + PR_BOARD_DROP_MS + PR_BOARD_DRAIN_MS;
    pr_board_set_time(&b, t0 + 1500);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8) > 0);
    CHECK(memcmp(g_pix_a, g_pix_b, sizeof g_pix_b) != 0);
    pr_board_set_time(&b, t0 + 2000 + PR_BOARD_SNOW_OUT_MS);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK(memcmp(g_pix_a, fb.pixels, sizeof g_pix_b) == 0); /* all of it gone */
}

TEST(the_kept_ground_changes_no_pixel)
{
    /* a board with the ground's finished picture (pr_board_set_base) against
       one without: random terrain, fire, units, backdrops, a shake, a fall */
    static PrBoard b, plain;
    static PrBase base;
    PrFrame fa = { g_pix_a, 640, 480 }, fb = { g_pix_b, 640, 480 };
    PrRect d[8];
    static const uint8_t TER[] = { 0, 0, 0, 3, 4, 9, 1, 6 };
    uint32_t h = 12345;
    board_state();
    add_walker(1, 3, 4, 3);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_init(&plain, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_base(&b, &base);
    int bad = 0;
    for (int step = 0; step < 400 && !bad; step++) {
        h = h * 1664525u + 1013904223u;
        int x = (int)(h >> 8 & 7), y = (int)(h >> 12 & 7);
        if (step % 3 == 0)
            gc_tile(&g_st, (GcPoint){ (int8_t)x, (int8_t)y })->terrain = TER[h >> 16 & 7];
        if (step % 5 == 0)
            gc_tile(&g_st, (GcPoint){ (int8_t)y, (int8_t)x })->flags ^= GC_TILE_FIRE;
        if (step % 7 == 0)
            g_st.pawns[0].pos = (GcPoint){ (int8_t)x, (int8_t)y };
        if (step % 60 == 40) /* another backdrop, the whole board moved */
            b.background = plain.background = (uint16_t)(h >> 9), b.origin_x = plain.origin_x = 320 + (int)(h >> 20 & 3), b.drawn = plain.drawn = 0;
        if (step == 300) {
            pr_board_bounce(&b, 2, 2, PR_BOUNCE_FALL);
            pr_board_bounce(&plain, 2, 2, PR_BOUNCE_FALL);
        }
        if (step == 350) {
            pr_board_fall_clear(&b);
            pr_board_fall_clear(&plain);
        }
        pr_board_set_time(&b, 1000 + (uint32_t)step * 33);
        pr_board_set_time(&plain, 1000 + (uint32_t)step * 33);
        GcPoint cur = { (int8_t)(step / 4 % 8), 2 };
        pr_board_draw(&b, &g_st, cur, NULL, &fa, d, 8);
        pr_board_draw(&plain, &g_st, cur, NULL, &fb, d, 8);
        bad = same_frames() ? 0 : step + 1;
    }
    CHECK_EQ(bad, 0);
    CHECK(base.builds >= 5 && base.tiles >= 50); /* it was in use */
}

TEST(rain_falls_on_its_tiles)
{
    /* the lightning storm's rain (VM video 2026-12-22 21:22:19): onto 2 x 2
       tiles, until the last drop is down */
    static PrBoard b;
    PrFrame fa = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 133, BG);
    pr_board_set_time(&b, 100);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    memcpy(g_pix_b, g_pix_a, sizeof g_pix_b);
    pr_board_rain(&b, 1, 2, 2, 2, 2000);
    pr_board_set_time(&b, 1100);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8) > 0);
    int n = 0, out = 0, ax = b.origin_x - 28, ay = b.origin_y + 3 * 21; /* tile (1, 2) */
    for (int y = 0; y < 480; y++)
        for (int x = 0; x < 640; x++)
            if (g_pix_a[y * 640 + x] != g_pix_b[y * 640 + x]) {
                n++;
                out += x < ax - 56 || x >= ax + 56 || y < ay - PR_BOARD_RAIN_H - 9 || y > ay + 4 * 21;
            }
    CHECK(n > 300); /* about 80 streaks of 9 pixels, the faint ones not on each ground */
    CHECK_EQ(out, 0);
    pr_board_rain(&b, 3, 3, 2, 2, 100); /* the next step's, at the same time */
    CHECK(b.rain[0].until && b.rain[1].until);
    pr_board_set_time(&b, 2100 + PR_BOARD_RAIN_OUT_MS);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fa, d, 8);
    CHECK(memcmp(g_pix_a, g_pix_b, sizeof g_pix_b) == 0); /* all of it gone */
}

TEST(ice_grows_over_a_building)
{
    /* VM video 2026-12-22 14:10:35 (the ice storm): the strip first, then the block */
    static PrBoard b;
    board_state();
    gc_tile(&g_st, (GcPoint){ 3, 3 })->terrain = 1;
    gc_tile(&g_st, (GcPoint){ 3, 3 })->health = 2;
    memset(&b, 0, sizeof b);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    web_draw(&b, 1000);
    gc_tile(&g_st, (GcPoint){ 3, 3 })->flags |= GC_TILE_FROZEN;
    web_draw(&b, 1010);
    int ms = pr_board_anim_ms(&b, "IceBlock_Emerge");
    CHECK(ms > 0);
    CHECK_EQ(b.ice_at[3 * 8 + 3], 1010 + ms);
    CHECK(b.nfxq == 1 && strcmp(b.fxq[0].an.name, "IceBlock_Emerge") == 0);
    gc_tile(&g_st, (GcPoint){ 3, 3 })->flags &= (uint16_t)~GC_TILE_FROZEN; /* a hit: the ice breaks (20:37:31) */
    web_draw(&b, 3000);
    web_draw(&b, 3010);
    CHECK(b.nfxq >= 1 && strcmp(b.fxq[b.nfxq - 1].an.name, "IceBlock_Death") == 0);
    gc_tile(&g_st, (GcPoint){ 3, 3 })->flags |= GC_TILE_FROZEN;
    static PrBoard c; /* a board that opens with ice: no strip */
    pr_board_init(&c, &g_pack, &k_names, 320, 33, BG);
    web_draw(&c, 1000);
    CHECK(c.nfxq == 0 && c.ice_at[3 * 8 + 3] == 0);
}

TEST(bounces_reuse_finished_entries)
{
    /* G2 (gap-patterns.md): finished bounces were never freed; after 8 tiles,
       bounces at once overwrote each other (the sweep's Airstrike run) */
    static PrBoard b;
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    for (int k = 0; k < 10; k++) { /* ten tiles, one after another */
        pr_board_set_time(&b, (uint32_t)(k * (PR_BOUNCE_MS + 10)));
        pr_board_bounce(&b, k % 5, k / 5, 3);
    }
    uint32_t now = 20 * PR_BOUNCE_MS;
    pr_board_set_time(&b, now);
    pr_board_bounce(&b, 4, 4, 3); /* two at once */
    pr_board_bounce(&b, 3, 4, 3);
    int live = 0;
    for (int k = 0; k < b.nbounce; k++)
        live += b.bounce[k].start == now && ((b.bounce[k].x == 4 && b.bounce[k].y == 4) ||
                                             (b.bounce[k].x == 3 && b.bounce[k].y == 4));
    CHECK_EQ(live, 2);
}

/* the first row of column x that is not the background */
static int first_row(const uint16_t *pix, int x)
{
    int y = 0;
    while (y < 480 && pix[y * 640 + x] == BG)
        y++;
    return y;
}

TEST(a_bounce_goes_straight_out_and_back)
{
    /* preview recordings 2026-12-22 (Prime_TC_Punt, Brute_KickBack): 240 ms
       out, 240 ms back, the amount at the top */
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 1000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    int rest = first_row(g_pix_a, 293);
    pr_board_bounce(&b, 0, 0, 4);
    static const int at[6] = { 0, 120, 240, 360, 420, 480 }, dy[6] = { 0, 2, 4, 2, 1, 0 };
    for (int k = 0; k < 6; k++) {
        pr_board_set_time(&b, 1000u + (uint32_t)at[k]);
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
        CHECK_EQ(first_row(g_pix_a, 293) - rest, dy[k]);
    }
}

TEST(a_tile_falls_away)
{
    /* Mission_Final's end (VM video 2026-12-22 21:48:32): 100 px in 0.8 s, half of it at 0.4 s, gone at 0.76 s, never back */
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 1000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    int rest = first_row(g_pix_a, 293), y0 = b.origin_y;
    pr_board_bounce(&b, 0, 0, PR_BOUNCE_FALL);
    pr_board_set_time(&b, 1100);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    int early = first_row(g_pix_a, 293) - rest;
    CHECK(early >= 1 && early <= 8);
    pr_board_set_time(&b, 1000 + PR_BOARD_CRUMBLE_GONE_MS);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    int gone = first_row(g_pix_a, 293);
    pr_board_set_time(&b, 9000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(first_row(g_pix_a, 293), gone);
    CHECK(gone > rest + early);
    pr_board_slide_up(&b);
    pr_board_set_time(&b, 9000 + PR_BOARD_SLIDE_MS);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(first_row(g_pix_a, 293), 480); /* the whole board is off the screen */
    pr_board_fall_clear(&b);
    CHECK_EQ(b.origin_y, y0);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(first_row(g_pix_a, 293), rest);
}

TEST(the_island_after_the_fall)
{
    /* the victory scene (pr_victory.c): the hole's place, the front tiles, the times */
    static PrBoard b, work;
    static PrIsland is;
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 1000);
    CHECK_EQ(pr_island_make(&b, &g_st, &work, &is), 0);
    pr_board_bounce(&b, 0, 0, PR_BOUNCE_FALL);
    CHECK_EQ(pr_island_make(&b, &g_st, &work, &is), 1);
    int x, y;
    pr_board_tile_px(1, 1, 1, 1, &x, &y);
    CHECK_EQ(is.hole[0].x, 320 + x);
    CHECK_EQ(is.hole[0].y, 33 + y);
    CHECK_EQ(is.hole[0].depth, 0);
    int seen[15] = { 0 }, behind = 0;
    for (int i = 0; i < 640 * 480; i++) {
        seen[is.front[i]]++;
        behind += is.front[i] && is.pix[i] == 0x10C5; /* only drawn tiles are in front */
    }
    for (int k = 1; k < 15; k++) /* every tile but the hole is in front of it */
        CHECK(seen[k] > 0);
    CHECK_EQ(behind, 0);
    CHECK_EQ(is.front[470 * 640 + 5], 0);
    CHECK_EQ(b.fall_at[1], 0); /* the battle's board is not touched */
    CHECK_EQ(pr_blast_size(0), -1);
    CHECK_EQ(pr_blast_size(40), 0);
    CHECK_EQ(pr_blast_size(560), PR_BLAST_SIZES - 1);
    CHECK_EQ(pr_blast_size(PR_BLAST_WHITE_MS), PR_BLAST_SIZES);
    CHECK_EQ(pr_rise_px(0, 48), 0);
    CHECK_EQ(pr_rise_px(PR_RISE_EASE_MS, 48), 28);
    CHECK_EQ(pr_rise_px(10600, 48), 480);
    for (int t = 1, was = 0; t < 3000; t += 7) { /* it never goes back */
        int p = pr_rise_px(t, 48);
        CHECK(p >= was && p <= was + 1);
        was = p;
    }
    static uint16_t in[640 * 480], out[640 * 480];
    in[0] = 0x1234, in[1] = 0xFFFF;
    pr_white(in, 0, out);
    CHECK_EQ(out[0], 0x1234);
    pr_white(in, 32, out);
    CHECK_EQ(out[0], 0xFFFF);
    CHECK_EQ(out[1], 0xFFFF);
}

TEST(one_arc_per_shell)
{
    static PrBoard b;
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_add_arc(&b, 1, 1, 1, 1); /* no way to go: none */
    CHECK_EQ(b.narc2, 0);
    for (int k = 0; k < 12; k++)
        pr_board_add_arc(&b, 1, 1, 2 + k % 5, 6);
    CHECK_EQ(b.narc2, (int)(sizeof b.arc2 / sizeof b.arc2[0])); /* full: the rest is dropped */
    CHECK_EQ(b.arc2[1][2], 3);
}

static int count_color(const uint16_t *pix, uint16_t c)
{
    int n = 0;
    for (int i = 0; i < 640 * 480; i++)
        n += pix[i] == c;
    return n;
}

TEST(a_status_alone_outlines_in_grey)
{
    /* preview recordings 2026-12-21 and 22: fire, ice, smoke or a shield
       alone: a light grey outline; with damage the red one */
    static PrIcon icons[PR_TILES][PR_ICON_SLOTS];
    static uint8_t marks[64];
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    add_walker(5, 2, 3, 3);
    memset(icons, 0, sizeof icons);
    memset(marks, 0, sizeof marks);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, marks, &fb, d, 8);
    int grey = count_color(g_pix_a, 0xBDF7u), red = count_color(g_pix_a, 0xF986u);
    icons[3 * 8 + 2][0] = PR_ICON_STATUS;
    pr_board_set_icons(&b, (const PrIcon(*)[PR_ICON_SLOTS])icons);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, marks, &fb, d, 8) >= 1);
    CHECK(count_color(g_pix_a, 0xBDF7u) > grey);
    marks[3 * 8 + 2] = PR_MARK_HURT;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, marks, &fb, d, 8);
    CHECK_EQ(count_color(g_pix_a, 0xBDF7u), grey);
    CHECK(count_color(g_pix_a, 0xF986u) > red);
}

TEST(a_shield_opens_on_the_moving_unit)
{
    /* preview recording 2026-12-22, Science_MassShift_AB: the strip slides
       with its unit, it does not wait on the landing tile */
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    add_walker(5, 2, 3, 3);
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 1000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    GcPawn *w = gc_pawn_find(&g_st, 5);
    w->flags |= GC_PAWN_SHIELD;
    pr_board_set_time(&b, 1010);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(b.nfxq, 1);
    CHECK(b.fxq[0].follows == 1 && b.fxq[0].unit == 5);
    CHECK(b.fxq[0].x == 2 && b.fxq[0].y == 3);
    w->pos.x = 3; /* pushed while it opens */
    pr_board_set_time(&b, 1020);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK(b.fxq[0].x == 3 && b.fxq[0].y == 3);
}

/* a wreck keeps its light tile, a push leaves it on the old tile until the
   landing, and its bar loses the health as a living unit's (VM lab 2026-12-26) */
static uint16_t tile_left(int x, int y) { return g_pix_a[(33 + 21 * (x + y) + 21) * 640 + 320 + 28 * (x - y) - 20]; }

TEST(a_wreck_on_its_tile)
{
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 1000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    uint16_t bare = tile_left(3, 3), bare2 = tile_left(4, 3);
    add_walker(5, 3, 3, 3);
    GcPawn *w = gc_pawn_find(&g_st, 5);
    w->flags |= GC_PAWN_MECH;
    w->team = GC_TEAM_PLAYER;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    uint16_t light = tile_left(3, 3);
    CHECK(light != bare);
    w->pos.x = 4;
    w->health = 0;
    PrSlide s = { .id = 5, .dx = -10, .dy = -8, .from_x = -1 };
    pr_board_set_slides(&b, &s, 1);
    pr_board_set_time(&b, 1010);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(tile_left(3, 3), light); /* still the old tile */
    CHECK_EQ(tile_left(4, 3), bare2);
    CHECK_EQ(b.tr_lost[0], 3);
    CHECK_EQ(b.tr_lost_at[0], 1010);
    pr_board_set_slides(&b, NULL, 0);
    pr_board_set_time(&b, 1360);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(tile_left(3, 3), bare);
    CHECK(tile_left(4, 3) != bare2);
    CHECK_EQ(b.tr_lost_at[0], 1010); /* once */
    w->flags = (w->flags & ~(uint32_t)GC_PAWN_MECH) | GC_PAWN_DEAD; /* no wreck: nothing stays */
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(tile_left(4, 3), bare2);
}

/* The order of the pictures on one tile (still audit of all maps, 2026-12-27) */
TEST(what_lies_over_what)
{
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 }, fc = { g_pix_b, 640, 480 };
    PrRect d[8];
    uint16_t piece = ((160 >> 3) << 11) | (120 >> 3); /* the sheet's pixel (1, 0) */
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    GcTile *t = gc_tile(&g_st, (GcPoint){ 3, 3 }); /* anchor (320, 159) */
    /* a building stands before the far half of its smoke */
    t->flags = GC_TILE_SMOKE;
    pr_board_set_time(&b, 400 * 12);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[159 * 640 + 298], synth565(25, 77));
    t->terrain = 1;
    t->health = 1;
    b.piece_dx[0][0] = -23;
    b.piece_dy[0][0] = 0;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[159 * 640 + 298], piece);
    /* rubble lies over the back flames */
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    b.fx[PR_FX_FIRE_BACK].pos_x2 -= 10; /* its pixel (1, 0) on the rubble's (25, 0) */
    b.fx[PR_FX_FIRE_BACK].pos_y2 -= 12;
    t->terrain = 0;
    t->health = 0;
    t->flags = GC_TILE_FIRE;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[147 * 640 + 285], synth565(1, 140));
    t->terrain = 2;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[147 * 640 + 285], synth565(25, 77));
    /* sand: the terrain's icon in smoke, 30 px down; under a flyer too, 25 px under a walker */
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    b.ground_icon[1] = b.sheet; /* 6 x 2 */
    t->terrain = 7;
    t->flags = 0;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK(g_pix_a[188 * 640 + 318] != piece);
    t->flags = GC_TILE_SMOKE;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[188 * 640 + 318], piece);
    t->flags = 0;
    add_walker(5, 3, 3, 3);
    GcPawn *w = gc_pawn_find(&g_st, 5);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[183 * 640 + 318], piece);
    w->flags |= GC_PAWN_FLYING;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[188 * 640 + 318], piece);
    /* a wreck is not green */
    t->terrain = 0;
    w->flags |= GC_PAWN_MECH;
    w->health = 0;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    w->flags |= GC_PAWN_ACID;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fc, d, 8);
    CHECK(memcmp(g_pix_a, g_pix_b, 640 * 480 * 2) == 0);
    /* the water tile lies under the ice */
    w->pos.x = 5;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    b.floor[5] = -1; /* no ice picture: all gap */
    b.water[0][0] = b.sheet;
    t->terrain = 5;
    t->health = 1;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(g_pix_a[160 * 640 + 293], piece);
}

static int px_of(const uint16_t *p, uint16_t c)
{
    int n = 0;
    for (int i = 0; i < 640 * 480; i++)
        n += p[i] == c;
    return n;
}

/* A queued attack's stripes and outline: light on the player's units, dark on
   a Vek and a rock (still audit 2026-12-27: 407 of 407 units) */
TEST(queued_light_red_by_team)
{
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    static uint8_t marks[GC_BOARD_MAX * GC_BOARD_MAX], danger[GC_BOARD_MAX * GC_BOARD_MAX];
    static const uint8_t teams[3] = { GC_TEAM_PLAYER, GC_TEAM_ENEMY, 2 };
    board_state();
    add_walker(5, 3, 3, 3);
    marks[3 * g_st.width + 3] = PR_MARK_DANGER;
    danger[3 * g_st.width + 3] = PR_DANGER_HIT;
    for (int k = 0; k < 3; k++) {
        gc_pawn_find(&g_st, 5)->team = teams[k];
        pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
        pr_board_set_danger(&b, danger);
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, marks, &fb, d, 8);
        CHECK_EQ(px_of(g_pix_a, 0xF411u) > 0, k == 0);
        CHECK_EQ(px_of(g_pix_a, 0x9A69u) > 0, k != 0);
    }
}

/* a planned death's skull: 5 px lower, but not with a unit that walks there (160 End Turn pictures 2026-12-27) */
TEST(skull_place)
{
    static PrBoard b;
    static PrIcon icons[GC_BOARD_MAX * GC_BOARD_MAX][PR_ICON_SLOTS];
    PrFrame fb = { g_pix_b, 640, 480 };
    PrRect d[8];
    int top[3];
    for (int k = 0; k < 3; k++) { /* a walker, a flyer, ice */
        board_state();
        if (k < 2)
            add_walker(5, 3, 3, 3);
        if (k == 1)
            gc_pawn_find(&g_st, 5)->flags |= GC_PAWN_FLYING;
        if (k == 2)
            gc_tile(&g_st, (GcPoint){ 3, 3 })->terrain = 5;
        int cell = 3 * g_st.width + 3;
        for (int on = 0; on < 2; on++) {
            memcpy(g_pix_a, g_pix_b, sizeof g_pix_a);
            pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
            b.icon_image[PR_ICON_KILL] = gd_pack_find_image(&g_pack, "units/test/walker.png", NULL);
            memset(icons, 0, sizeof icons);
            icons[cell][0] = on ? PR_ICON_KILL : PR_ICON_NONE;
            pr_board_set_icons(&b, (const PrIcon(*)[PR_ICON_SLOTS])icons);
            pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
        }
        top[k] = -1;
        for (int i = 0; i < 640 * 480 && top[k] < 0; i++)
            if (g_pix_a[i] != g_pix_b[i])
                top[k] = i / 640;
        CHECK(top[k] > 0);
    }
    CHECK(top[1] > top[0] && top[2] >= top[0] + 5);
}

TEST(the_cursor_lies_on_the_ground) /* VM lab 2026-12-26 */
{
    uint16_t yellow = 0;
    int bare, under;
    board_state();
    full_draw(320, 60, (GcPoint){ -1, -1 });
    memcpy(g_pix_a, g_pix_b, sizeof g_pix_a);
    full_draw(320, 60, (GcPoint){ 3, 3 });
    int seen[2] = { 0, 0 };
    for (int i = 0; i < 640 * 480; i++) /* its colour: the brightest that is new */
        if (g_pix_a[i] != g_pix_b[i] && g_pix_b[i] > yellow)
            yellow = g_pix_b[i];
    bare = px_of(g_pix_b, yellow);
    CHECK(bare > 50);
    add_walker(1, 3, 3, 3);
    full_draw(320, 60, (GcPoint){ -1, -1 });
    memcpy(g_pix_a, g_pix_b, sizeof g_pix_a);
    full_draw(320, 60, (GcPoint){ 3, 3 });
    under = px_of(g_pix_b, yellow);
    CHECK(under <= bare);
    for (int i = 0; i < 640 * 480; i++)
        if (g_pix_a[i] != g_pix_b[i])
            seen[g_pix_b[i] == yellow]++;
    CHECK(seen[1] == under && seen[0] > 0); /* the rest: the dark line and what shows through the unit */
}

TEST(the_selected_unit_has_its_outline) /* VM lab 2026-12-26 */
{
    static PrBoard b;
    PrFrame fb = { g_pix_b, 640, 480 };
    PrRect d[16];
    board_state();
    add_walker(1, 3, 3, 3);
    pr_board_init(&b, &g_pack, &k_names, 320, 60, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 16);
    int before = px_of(g_pix_b, 0x76ADu);
    pr_board_set_selected(&b, 1);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 16) >= 1);
    CHECK(px_of(g_pix_b, 0x76ADu) > before + 4); /* the picture is 2 x 4 px */
    pr_board_set_selected(&b, -1);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 16) >= 1);
    CHECK_EQ(px_of(g_pix_b, 0x76ADu), before);
}

/* VM lab 2026-12-26: a pod is hidden by an aim that damages it and by a unit
   that stands there, tinted by an area, and a shot one leaves its track; a
   spawn arrow is full under the cursor and lies under a push arrow */
static int g_pic[2]; /* the pictures of the pod and of its track */
static long pod_look(int flags, int track, int mark, PrIcon icon, int unit, GcPoint cursor)
{
    static PrBoard b;
    PrFrame fb = { g_pix_b, 640, 480 };
    PrRect d[16];
    static uint8_t marks[64];
    static PrIcon icons[64][PR_ICON_SLOTS];
    board_state();
    if (unit)
        add_walker(1, 3, 3, 3);
    pr_board_init(&b, &g_pack, &k_names, 320, 60, BG);
    b.pod = g_pic[1], b.pod_empty = g_pic[1], b.emerge_icon = g_pic[0], b.spawnblock = g_pic[1];
    memset(marks, 0, sizeof marks);
    memset(icons, 0, sizeof icons);
    marks[3 * 8 + 3] = (uint8_t)mark;
    icons[3 * 8 + 3][0] = icon;
    pr_board_set_icons(&b, (const PrIcon(*)[PR_ICON_SLOTS])icons);
    pr_board_draw(&b, &g_st, cursor, marks, &fb, d, 16);
    memcpy(g_pix_a, g_pix_b, sizeof g_pix_a);
    gc_tile(&g_st, (GcPoint){ 3, 3 })->flags |= (uint32_t)flags;
    pr_board_set_pod_track(&b, track);
    pr_board_draw(&b, &g_st, cursor, marks, &fb, d, 16);
    long sum = 0; /* what the pod, the track or the arrow changes */
    for (int i = 0; i < 640 * 480; i++)
        sum += labs((long)(g_pix_a[i] >> 11) - (long)(g_pix_b[i] >> 11)) + labs((long)(g_pix_a[i] & 31) - (long)(g_pix_b[i] & 31));
    return sum;
}

TEST(a_pod_and_a_spawn_mark_under_the_aim)
{
    const GcPoint off = { -1, -1 }, on = { 3, 3 };
    const int tile = 3 * 8 + 3 + 1;
    g_pic[0] = gd_pack_find_image(&g_pack, "combat/structures/str_test1_on.png", NULL);
    g_pic[1] = gd_pack_find_image(&g_pack, "zz_test/on_the_face.png", NULL);
    CHECK(g_pic[0] >= 0 && g_pic[1] >= 0);
    long pod = pod_look(GC_TILE_POD, 0, 0, PR_ICON_NONE, 0, off);
    CHECK(pod > 0);
    long tinted = pod_look(GC_TILE_POD, 0, PR_MARK_TARGET, PR_ICON_NONE, 0, off);
    CHECK(tinted > 0 && tinted < pod);
    CHECK_EQ(pod_look(GC_TILE_POD, 0, PR_MARK_HURT, PR_ICON_DAMAGE, 0, off), 0);
    CHECK_EQ(pod_look(GC_TILE_POD, 0, 0, PR_ICON_NONE, 1, off), 0);
    CHECK(pod_look(0, tile, 0, PR_ICON_NONE, 0, off) > 0); /* the track */
    CHECK_EQ(pod_look(0, tile, 0, PR_ICON_NONE, 1, off), 0);
    long arrow = pod_look(GC_TILE_SPAWNING, 0, 0, PR_ICON_NONE, 0, off);
    CHECK(arrow > 0);
    CHECK(pod_look(GC_TILE_SPAWNING, 0, 0, PR_ICON_NONE, 0, on) > arrow);
}

/* the first row that changes when the cursor or the selection comes to (3, 3) */
static int low_row(int terrain, int sel)
{
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[16];
    static uint8_t marks[64];
    board_state();
    gc_tile(&g_st, (GcPoint){ 3, 3 })->terrain = (uint8_t)terrain;
    memset(marks, 0, sizeof marks);
    pr_board_init(&b, &g_pack, &k_names, 320, 60, BG);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, marks, &fb, d, 16);
    memcpy(g_pix_b, g_pix_a, sizeof g_pix_b);
    if (sel)
        marks[3 * 8 + 3] = PR_MARK_SELECTED;
    pr_board_draw(&b, &g_st, sel ? (GcPoint){ -1, -1 } : (GcPoint){ 3, 3 }, marks, &fb, d, 16);
    for (int i = 0; i < 640 * 480; i++)
        if (g_pix_a[i] != g_pix_b[i])
            return i / 640;
    return -1;
}

TEST(marks_lie_as_low_as_their_tile) /* VM lab 2026-12-26: water, lava and holes 7 px of the game, ice 4 */
{
    for (int sel = 0; sel < 2; sel++) {
        int ground = low_row(0, sel), water = low_row(3, sel), ice = low_row(5, sel), hole = low_row(9, sel);
        CHECK(ground > 0);
        CHECK(water >= ground + 7 && water <= ground + 8);
        CHECK_EQ(hole, water);
        CHECK(ice >= ground + 4 && ice <= ground + 5);
    }
    CHECK(low_row(0, 1) < low_row(0, 0)); /* the green edge begins outside of the tile */
}

TEST(the_repair_keeps_the_green_edge) /* VM lab 2026-12-26: over the orange target tile */
{
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[16];
    static uint8_t marks[64];
    int n[3];
    static const uint8_t mk[3] = { PR_MARK_SELECTED, PR_MARK_REPAIR, PR_MARK_HEAL };
    static uint16_t mid[3];
    board_state();
    pr_board_init(&b, &g_pack, &k_names, 320, 60, BG);
    for (int k = 0; k < 3; k++) {
        memset(marks, 0, sizeof marks);
        marks[3 * 8 + 3] = mk[k];
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, marks, &fb, d, 16);
        n[k] = 0;
        for (int i = 0; i < 640 * 480; i++)
            n[k] += ((g_pix_a[i] >> 5) & 63) > 48 && (g_pix_a[i] >> 11) < 14;
        mid[k] = g_pix_a[(60 + 21 * 6 + 21) * 640 + 320];
    }
    CHECK(n[0] > 100 && abs(n[1] - n[0]) < n[0] / 4);
    CHECK(n[2] < n[0] / 2);
    CHECK((mid[1] >> 11) > (mid[0] >> 11) + 5); /* orange inside */
}

TEST(the_marker_loses_its_diamond)
{
    /* lab picture 2026-12-22: a unit that has moved: the V alone; a boost: magenta (Passive_FireBoost) */
    static PrBoard b;
    PrFrame fb = { g_pix_a, 640, 480 };
    PrRect d[8];
    int32_t id = 5;
    board_state();
    add_walker(5, 2, 3, 3);
    GcPawn *w = gc_pawn_find(&g_st, 5);
    w->flags |= GC_PAWN_MECH | GC_PAWN_ACTIVE;
    w->team = GC_TEAM_PLAYER;
    g_st.team = GC_TEAM_PLAYER;
    g_st.turn = 1;
    pr_board_init(&b, &g_pack, &k_names, 320, 33, BG);
    pr_board_set_time(&b, 1000);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(count_color(g_pix_a, 0xCFBDu), 4 + 4 + 2);
    CHECK_EQ(count_color(g_pix_a, 0xFFE6u), 32);
    pr_board_set_moved(&b, &id, 1);
    CHECK(pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8) >= 1);
    CHECK_EQ(count_color(g_pix_a, 0xCFBDu), 0);
    CHECK_EQ(count_color(g_pix_a, 0xFFE6u), 32);
    int m0 = count_color(g_pix_a, 0xF9BFu);
    w->boosted = 1;
    pr_board_set_time(&b, 1100);
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK(count_color(g_pix_a, 0xF9BFu) > m0);
    w->boosted = 0;
    pr_board_set_moved(&b, &id, 0);
    for (int k = 0; k < 3; k++) { /* held by ice or a web, or a bonus move only (VM lab 2026-12-26) */
        w->flags = (w->flags & ~(uint32_t)(GC_PAWN_FROZEN | GC_PAWN_ATTACKED)) | (k == 0 ? GC_PAWN_FROZEN : k == 1 ? GC_PAWN_ATTACKED : 0);
        if (k == 2) {
            add_walker(6, 6, 6, 3);
            w = gc_pawn_find(&g_st, 5);
            w->web_by1 = 7;
            w->web_from = (GcPoint){ 6, 6 };
        }
        pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
        CHECK_EQ(count_color(g_pix_a, 0xCFBDu), 0);
    }
    w->web_by1 = 0;
    pr_board_draw(&b, &g_st, (GcPoint){ -1, -1 }, NULL, &fb, d, 8);
    CHECK_EQ(count_color(g_pix_a, 0xCFBDu), 4 + 4 + 2);
}
