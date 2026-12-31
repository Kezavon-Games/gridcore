/* A mech in another squad's colours (data/gd_colors.c): the copies are the
   pictures that the converter makes for those colours. The pack: pack.py
   synthetic --mech. */
#include "gd_colors.h"
#include "../test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *g_data;
static size_t g_size;

static int alpha(const GdImage *im, int x, int y)
{
    if (im->flags & GD_IMAGE_ALPHA4) {
        uint8_t b = im->mask[y * ((im->width + 1) / 2) + x / 2];
        return x & 1 ? b & 15 : b >> 4;
    }
    return im->mask[y * ((im->width + 7) / 8) + x / 8] & (0x80 >> (x % 8)) ? 15 : 0;
}

/* the largest channel difference (RGB565 steps) of two pictures' visible pixels */
static int differs(const GdPack *pk, const char *a, const char *b)
{
    GdImage p, q;
    int most = 0;
    if (gd_pack_find_image(pk, a, &p) < 0 || gd_pack_find_image(pk, b, &q) < 0 || p.width != q.width || p.height != q.height)
        return 99;
    for (int y = 0; y < p.height; y++)
        for (int x = 0; x < p.width; x++) {
            if (alpha(&p, x, y) < 8)
                continue;
            uint16_t u = p.pixels[y * p.width + x], v = q.pixels[y * p.width + x];
            int d[3] = { abs((u >> 11) - (v >> 11)), abs((u >> 5 & 63) - (v >> 5 & 63)), abs((u & 31) - (v & 31)) };
            for (int k = 0; k < 3; k++)
                most = d[k] > most ? d[k] : most;
        }
    return most;
}

static const char *const EXACT[] = { "units/player/mech_t.png", "units/player/mech_t_a.png", "units/player/mech_t_ns.png" };
static const char *const MADE[] = { "hud/units/player/mech_t_ns.png", "row/units/player/mech_t_ns.png", "hudbig/mech/TMech.png" };

TEST(as_the_converter)
{
    static GdPack pk;
    char want[96];
    CHECK_EQ(gd_pack_parse(&pk, g_data, g_size), GD_PACK_OK);
    CHECK_EQ(gd_colors_count(&pk), 3);
    GdImage two, was;
    gd_pack_find_image(&pk, "units/player/mech_two.png", &two);
    gd_pack_find_image(&pk, EXACT[0], &was);
    for (int k = 0; k < 3; k++) {
        snprintf(want, sizeof want, "want/%s", EXACT[k]);
        CHECK(differs(&pk, EXACT[k], want) > 1); /* squad 1's now */
    }
    GdColorUse use = { "TMech", 1, 0 };
    CHECK(gd_colors_apply(&pk, &use, 1) > 0);
    CHECK_EQ(pk.swap_count, 6);
    for (int k = 0; k < 3; k++) {
        snprintf(want, sizeof want, "want/%s", EXACT[k]);
        CHECK_EQ(differs(&pk, EXACT[k], want), 0);
        snprintf(want, sizeof want, "want/%s", MADE[k]);
        CHECK(differs(&pk, MADE[k], want) <= 1);
        if (differs(&pk, MADE[k], want) > 1)
            printf("%s: %d\n", MADE[k], differs(&pk, MADE[k], want));
    }
    GdImage im;
    GdAnim an;
    gd_pack_find_image(&pk, "units/player/mech_two.png", &im);
    CHECK(im.pixels == two.pixels); /* another mech */
    CHECK(gd_pack_find_anim(&pk, "pawn:TMech", &an) >= 0);
    gd_pack_image_at(&pk, an.image, &im);
    CHECK(strcmp(im.name, EXACT[1]) == 0 && im.pixels != (const uint16_t *)(const void *)pk.data);
    /* its own colours again: the pack's pictures; an unknown type changes nothing */
    use.to = 1;
    CHECK_EQ(gd_colors_apply(&pk, &use, 1), 0);
    gd_pack_find_image(&pk, EXACT[0], &im);
    CHECK(im.pixels == was.pixels);
    use = (GdColorUse){ "NoMech", 1, 0 };
    CHECK_EQ(gd_colors_apply(&pk, &use, 1), 0);
    use = (GdColorUse){ "TMech", 1, 9 }; /* no such colours */
    gd_colors_apply(&pk, &use, 1);
    CHECK_EQ(pk.swap_count, 0);
    CHECK_EQ(gd_colors_apply(&pk, NULL, 0), 0);
}

int main(int argc, char **argv)
{
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!f)
        return 2;
    g_data = malloc(1 << 20);
    g_size = fread(g_data, 1, 1 << 20, f);
    fclose(f);
    RUN(as_the_converter);
    free(g_data);
    return test_report();
}
