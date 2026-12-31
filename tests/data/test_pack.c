/* Tests for data/gd_pack.c. Input: the synthetic pack that
 * `tools/convert/pack.py synthetic` writes (made-up art, no game data). */
#define _GNU_SOURCE /* memmem */
#include <stdint.h>
#include <stdlib.h>

#include "../test.h"
#include "gd_pack.h"

static uint32_t g_words[4096]; /* 4-byte aligned copy of the pack */
static uint8_t *g_data = (uint8_t *)g_words;
static size_t g_size;
static uint32_t g_work[4096];
static uint8_t *g_bad = (uint8_t *)g_work;

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

TEST(names_are_remembered)
{
    /* asked twice: the same answer, found or not; another pack at the same
       address: its own names; two tables: an image is no animation */
    GdPack pk;
    GdImage im;
    CHECK_EQ(gd_pack_parse(&pk, g_data, g_size), GD_PACK_OK);
    for (int k = 0; k < 2; k++) {
        CHECK_EQ(gd_pack_find_image(&pk, "units/test/walker.png", &im), 11);
        CHECK_EQ(im.name[0], 'u');
        CHECK_EQ(gd_pack_find_image(&pk, "units/test/none.png", NULL), -1);
        CHECK_EQ(gd_pack_find_anim(&pk, "units/test/walker.png", NULL), -1);
        CHECK_EQ(gd_pack_find_anim(&pk, "Walker", NULL), 12);
        CHECK_EQ(gd_pack_find_image(&pk, "Walker", NULL), -1);
    }
    uint8_t *q = memmem(g_data, g_size, "units/test/walker.png", 21);
    CHECK(q != NULL);
    if (!q)
        return;
    q[16] = 's'; /* walkes */
    CHECK_EQ(gd_pack_parse(&pk, g_data, g_size), GD_PACK_OK);
    CHECK_EQ(gd_pack_find_image(&pk, "units/test/walker.png", NULL), -1);
    CHECK_EQ(gd_pack_find_image(&pk, "units/test/walkes.png", NULL), 11);
    q[16] = 'r';
    char longer[120];
    memset(longer, 'x', sizeof longer);
    longer[119] = '\0';
    CHECK_EQ(gd_pack_parse(&pk, g_data, g_size), GD_PACK_OK);
    CHECK_EQ(gd_pack_find_image(&pk, longer, NULL), -1);
}

TEST(synthetic_pack_reads)
{
    GdPack pk;
    CHECK_EQ(gd_pack_parse(&pk, g_data, g_size), GD_PACK_OK);
    CHECK_EQ(pk.image_count, 13);
    CHECK_EQ(pk.anim_count, 18); /* a shield strip; "Missing" names an image outside the pack; 3 loc: entries; 5 tile effects */

    GdImage im;
    CHECK_EQ(gd_pack_find_image(&pk, "combat/tiles_test/ground_0.png", &im), 7);
    CHECK_EQ(im.width, 4);
    CHECK_EQ(im.height, 3);
    CHECK_EQ(im.flags, GD_IMAGE_HAS_LOCATION);
    CHECK_EQ(im.loc_x, -28);
    CHECK_EQ(im.loc_y, 1);
    /* pixel (0, 0): RGBA (7, 0, 7, 0); pixel (1, 0): (47, 0, 7, 255) */
    CHECK_EQ(im.pixels[0], 0);
    CHECK_EQ(im.pixels[1], 5 << 11);
    CHECK_EQ(im.mask[0], 0x60); /* row 0: x 1 and 2 opaque ((x + y) % 3 != 0) */
    CHECK_EQ(im.mask[1], 0xD0); /* row 1: x 0, 1, 3 */

    CHECK_EQ(gd_pack_find_image(&pk, "effects/acid_pool0.png", &im), 9);
    CHECK_EQ(im.flags, GD_IMAGE_HAS_LOCATION | GD_IMAGE_ALPHA4);
    CHECK_EQ(im.mask[0], 0x88); /* alpha 0x80 >> 4 for x 0 and 1 */
    CHECK_EQ(im.mask[1], 0x80); /* x 2; the low nibble pads the row */

    CHECK_EQ(gd_pack_find_image(&pk, "units/test/walker.png", &im), 11);
    CHECK_EQ(im.flags, 0);
    CHECK_EQ(gd_pack_find_image(&pk, "units/test/none.png", &im), -1);
    CHECK_EQ(gd_pack_find_image(&pk, "", NULL), -1);

    GdAnim an;
    CHECK_EQ(gd_pack_find_anim(&pk, "Walker", &an), 12);
    CHECK_EQ(an.image, 11);
    CHECK_EQ(an.pos_x2, -15);
    CHECK_EQ(an.pos_y2, 4);
    CHECK_EQ(an.frames, 3);
    CHECK_EQ(an.frame_w, 2);
    CHECK_EQ(an.time_ms, 300);
    CHECK_EQ(an.height, 2);
    CHECK_EQ(an.loop, 1);
    CHECK_EQ(an.row, 0);
    CHECK_EQ(gd_pack_find_anim(&pk, "pawn:TestWalker2", &an), 17);
    CHECK_EQ(an.image, 11);
    CHECK_EQ(an.frames, 3);
    CHECK_EQ(an.row, 1);
    CHECK_EQ(gd_pack_find_anim(&pk, "Boom", &an), 0);
    CHECK_EQ(an.frames, 2);
    CHECK_EQ(an.frame_w, 4); /* width 9 for 2 frames: the floor (the game: mech_laser_a.png 173 for 4 frames of 43) */
    CHECK_EQ(an.time_ms, -1);
    CHECK_EQ(an.height, -1);
    CHECK_EQ(an.loop, -1);
    CHECK_EQ(gd_pack_find_anim(&pk, "Missing", NULL), -1);
    CHECK_EQ(gd_pack_find_anim(&pk, "loc:x.png", NULL), -1); /* image names stay image offsets */
    GdAnim loc;
    CHECK_EQ(gd_pack_find_anim(&pk, "loc:building_2_1", &loc), 16);
    CHECK_EQ(loc.image, 6); /* the building sheet */
    CHECK_EQ(loc.pos_x2, 4);
    CHECK_EQ(loc.pos_y2, -2);
    CHECK(loc.frames != 1 ? loc.frame_w == 0 : loc.frame_w > 0); /* a one-picture entry gets the image width; others stay unsplit */
    gd_pack_image_at(&pk, an.image, &im);
    CHECK_STR(im.name, "effects/test/boom.png");
    CHECK_EQ(gd_pack_set_tiles(&pk, "test"), 0); /* no animation with a picture of the grass set */
}

static int parse_changed(size_t at, uint32_t value, size_t size)
{
    GdPack pk;
    memcpy(g_bad, g_data, g_size);
    if (at + 4 <= g_size)
        wr32(g_bad + at, value);
    return gd_pack_parse(&pk, g_bad, size);
}

TEST(bad_packs_are_refused)
{
    uint32_t img = 32, anim = 32 + 13 * 32; /* 13 images */
    CHECK_EQ(parse_changed(g_size, 0, 31), GD_PACK_ERR_SHORT);
    CHECK_EQ(parse_changed(0, 0x4B504347u + 1, g_size), GD_PACK_ERR_MAGIC);
    CHECK_EQ(parse_changed(4, 2, g_size), GD_PACK_ERR_VERSION);
    CHECK_EQ(parse_changed(8, 70000, g_size), GD_PACK_ERR_RANGE);
    CHECK_EQ(parse_changed(g_size, 0, g_size - 3), GD_PACK_ERR_RANGE); /* last mask (2 bytes + 2 padding) past the end */
    CHECK_EQ(parse_changed(28, 0x7FFFFFFF, g_size), GD_PACK_ERR_SHORT);
    CHECK_EQ(parse_changed(img + 16, 2, g_size), GD_PACK_ERR_RANGE);           /* unaligned pixels */
    CHECK_EQ(parse_changed(img + 16, (uint32_t)g_size, g_size), GD_PACK_ERR_RANGE);
    CHECK_EQ(parse_changed(img + 4, 0, g_size), GD_PACK_ERR_IMAGE);            /* width 0 */
    CHECK_EQ(parse_changed(img + 12, 4, g_size), GD_PACK_ERR_IMAGE);           /* unknown flag */
    CHECK_EQ(parse_changed(img + 32, 0, g_size), GD_PACK_ERR_NAME);            /* second name = first: unsorted */
    CHECK_EQ(parse_changed(img, 0x7FFFFFFF, g_size), GD_PACK_ERR_NAME);
    CHECK_EQ(parse_changed(anim + 4, 13, g_size), GD_PACK_ERR_ANIM);            /* image index past the table */
    CHECK_EQ(parse_changed(anim + 6 * 32 + 12, 0x00020004, g_size), GD_PACK_ERR_ANIM); /* 4 frames of 2 != width 6 */
    CHECK_EQ(parse_changed(anim + 32 + 20, 7, g_size), GD_PACK_ERR_ANIM);      /* loop 7 */
    CHECK_EQ(parse_changed(g_size, 0, g_size), GD_PACK_OK);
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
    g_size = fread(g_data, 1, sizeof g_words, f);
    fclose(f);
    RUN(names_are_remembered);
    RUN(synthetic_pack_reads);
    RUN(bad_packs_are_refused);
    return test_report();
}
