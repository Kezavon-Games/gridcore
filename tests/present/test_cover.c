/* pr_cover.c with a small pack of its own: the scene's right side at the picture's size, the
 * title's words one under the other, and no picture without the art. */
#include "../test.h"
#include "pr_cover.h"

#include <stdlib.h>

enum { RED = 0xF800, GREEN = 0x07E0, BLUE = 0x001F, WHITE = 0xFFFF, IMAGES = 5 };

static union {
    uint32_t w[1 << 19];
    uint8_t c[1 << 21];
} d;
static uint16_t g_out[PR_COVER_W * PR_COVER_H];

typedef struct {
    const char *name;
    int w, h;
} Art;

/* bg0: 960 x 720, blue, its right half red; bg1 and bg2 clear; bg3: the lower right 200 x 100,
   green, half clear; the title: words of 60, 30 and 100 columns, 10 rows, on 20 */
static uint16_t art(int k, int x, int *a)
{
    *a = k == 0 ? 15 : k == 3 ? 8 : 0;
    if (k == 4)
        *a = x < 60 || (x >= 70 && x < 100) || x >= 110 ? 15 : 0;
    return k == 0 ? (x < 480 ? BLUE : RED) : k == 3 ? GREEN : WHITE;
}

static size_t make(int images, int title_gaps)
{
    static const Art ART[IMAGES] = { { "hud/main_menus/bg0.png", 960, 720 }, { "hud/main_menus/bg1.png", 10, 10 }, { "hud/main_menus/bg2.png", 10, 10 },
                                     { "hud/main_menus/bg3.png", 200, 100 }, { "hud/main_menus/title_large.png", 210, 20 } };
    memset(&d, 0, sizeof d);
    uint32_t names = 32 + 32 * (uint32_t)images, at = names, first = at;
    for (int k = 0; k < images; k++) {
        d.w[8 + 8 * k] = at - first;
        memcpy(d.c + at, ART[k].name, strlen(ART[k].name) + 1);
        at += (uint32_t)strlen(ART[k].name) + 1;
    }
    const uint32_t head[8] = { 0x4B504347u, 1, (uint32_t)images, 0, 32, names, names, at - names };
    memcpy(d.w, head, sizeof head);
    for (int k = 0; k < images; k++) {
        const int w = ART[k].w, h = ART[k].h, row = (w + 1) / 2;
        uint32_t *e = &d.w[8 + 8 * k];
        at = (at + 3) & ~3u;
        e[1] = (uint32_t)w | (uint32_t)h << 16, e[3] = GD_IMAGE_ALPHA4, e[4] = at;
        uint16_t *px = (uint16_t *)(void *)(d.c + at);
        at += (uint32_t)(w * h * 2 + 3) & ~3u;
        e[5] = at;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int a;
                px[y * w + x] = art(k, x, &a);
                if (k == 4 && (y < 5 || y >= 15))
                    a = 0;
                else if (k == 4 && title_gaps && x % 10 < 6) /* more words than the picture has lines for */
                    a = 0;
                d.c[at + (uint32_t)(y * row + x / 2)] |= (uint8_t)(a << (x & 1 ? 0 : 4));
            }
        at += (uint32_t)(row * h);
    }
    return (at + 3) & ~3u;
}

static uint16_t at(int x, int y) { return g_out[y * PR_COVER_W + x]; }

/* the first and the last white column of row y (-1: none) */
static void white(int y, int *a, int *b)
{
    *a = *b = -1;
    for (int x = 0; x < PR_COVER_W; x++)
        if (at(x, y) == WHITE)
            *a = *a < 0 ? x : *a, *b = x;
}

TEST(the_scene_and_the_title)
{
    GdPack pk;
    int a, b;
    CHECK_EQ(gd_pack_parse(&pk, d.c, make(IMAGES, 0)), GD_PACK_OK);
    CHECK_EQ(pr_cover(&pk, g_out), 0);
    /* half the size, from the right: 480 of the 960 columns, all in the red half */
    CHECK_EQ(at(0, 0), RED);
    CHECK_EQ(at(0, 359), RED);
    CHECK_EQ(at(239, 200), RED);
    /* the front layer in the lower right corner, 100 x 50, 8 of 15 */
    CHECK_EQ(at(139, 359), RED);
    CHECK_EQ(at(140, 309), RED);
    CHECK_EQ(at(140, 310), (14 << 11 | 34 << 5));
    CHECK_EQ(at(239, 359), (14 << 11 | 34 << 5));
    /* the longest word is 200 wide: two times its size; each word in the middle */
    white(9, &a, &b);
    CHECK_EQ(a, -1);
    white(10, &a, &b);
    CHECK_EQ(a, 60);
    CHECK_EQ(b, 179);
    white(29, &a, &b);
    CHECK_EQ(a, 60);
    CHECK_EQ(b, 179);
    white(30, &a, &b);
    CHECK_EQ(a, -1);
    white(32, &a, &b);
    CHECK_EQ(a, 90);
    CHECK_EQ(b, 149);
    white(54, &a, &b);
    CHECK_EQ(a, 20);
    CHECK_EQ(b, 219);
    white(74, &a, &b);
    CHECK_EQ(a, -1);
}

TEST(a_title_with_too_many_parts_is_one_line)
{
    GdPack pk;
    int a, b, rows = 0;
    CHECK_EQ(gd_pack_parse(&pk, d.c, make(IMAGES, 1)), GD_PACK_OK);
    CHECK_EQ(pr_cover(&pk, g_out), 0);
    for (int y = 0; y < 100; y++) {
        white(y, &a, &b);
        rows += a >= 0;
    }
    CHECK(rows > 5 && rows < 12); /* 10 rows at about 200 / 204 */
}

TEST(no_art_no_picture)
{
    GdPack pk;
    for (int n = 0; n < IMAGES; n++) {
        CHECK_EQ(gd_pack_parse(&pk, d.c, make(n, 0)), GD_PACK_OK);
        CHECK_EQ(pr_cover(&pk, g_out), -1);
    }
}

int main(void)
{
    RUN(the_scene_and_the_title);
    RUN(a_title_with_too_many_parts_is_one_line);
    RUN(no_art_no_picture);
    return test_report();
}
