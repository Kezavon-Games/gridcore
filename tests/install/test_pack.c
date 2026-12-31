/* install/ in_res, in_img, in_font, in_pack, in_lang with a made-up game: a few pictures, a
 * font of two letters, bitmap fonts of one, small scripts and texts. Then the faults that a player's copy can have. */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gd_pack.h"
#include "in_font.h"
#include "in_img.h"
#include "in_lang.h"
#include "in_pack.h"
#include "in_res.h"
#include "test.h"

static char g_dir[400];

static const char *at(const char *name)
{
    static char p[2][600];
    static int k;
    k ^= 1;
    snprintf(p[k], sizeof p[k], "%s/%s", g_dir, name);
    return p[k];
}

static void write_file(const char *name, const void *d, size_t n)
{
    FILE *f = fopen(at(name), "wb");
    CHECK(f != NULL);
    if (f) {
        fwrite(d, 1, n, f);
        fclose(f);
    }
}

/* ---- made-up files ---- */

typedef struct { unsigned char d[1 << 16]; size_t n; } Buf;

static void b16(Buf *b, int v) { b->d[b->n++] = (unsigned char)(v >> 8), b->d[b->n++] = (unsigned char)v; }
static void b32(Buf *b, uint32_t v) { b16(b, (int)(v >> 16)), b16(b, (int)(v & 0xFFFF)); }
static void l32(unsigned char *p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = (unsigned char)(v >> 8 * i);
}
static void bytes(Buf *b, const void *d, size_t n) { memcpy(b->d + b->n, d, n), b->n += n; }

/* A PNG in one stored block; the picture: colour r g b, the left pixel of each row clear */
static void png(Buf *b, int w, int h, int r, int g, int bl)
{
    size_t raw = (size_t)h * ((size_t)w * 4 + 1);
    b->n = 0;
    bytes(b, "\x89PNG\r\n\x1a\n", 8);
    b32(b, 13), bytes(b, "IHDR", 4), b32(b, (uint32_t)w), b32(b, (uint32_t)h), bytes(b, "\x08\x06\0\0\0", 5), b32(b, 0);
    b32(b, (uint32_t)raw + 11), bytes(b, "IDAT\x78\x01\x01", 7);
    unsigned char len[4] = { (unsigned char)raw, (unsigned char)(raw >> 8), (unsigned char)~raw, (unsigned char)(~raw >> 8) };
    bytes(b, len, 4);
    for (int y = 0; y < h; y++) {
        b->d[b->n++] = 0;
        for (int x = 0; x < w; x++) {
            unsigned char p[4] = { (unsigned char)r, (unsigned char)g, (unsigned char)bl, x ? 255 : 0 };
            bytes(b, p, 4);
        }
    }
    b32(b, 0), b32(b, 0), b32(b, 0), bytes(b, "IEND", 4), b32(b, 0);
}

/* 64 units; A: a square of 32 at (8, 0); B: the same one, 8 to the right and 16 up */
static void font(Buf *b)
{
    static const char *const TAG[] = { "cmap", "glyf", "head", "hhea", "hmtx", "loca" };
    Buf *t = calloc(6, sizeof *t);
    b->n = 0;
    b16(&t[0], 0), b16(&t[0], 1), b16(&t[0], 3), b16(&t[0], 1), b32(&t[0], 12);
    int seg[] = { 4, 32, 0, 4, 0, 0, 0, 'B', 0xFFFF, 0, 'A', 0xFFFF, -64, 1, 0, 0 };
    for (int i = 0; i < 16; i++)
        b16(&t[0], seg[i]);
    int sq[] = { 1, 8, 0, 40, 32, 3, 0 };
    for (int i = 0; i < 7; i++)
        b16(&t[1], sq[i]);
    bytes(&t[1], "\x01\x01\x01\x01", 4);
    int xy[] = { 8, 0, 32, 0, 0, 32, 0, -32 };
    for (int i = 0; i < 8; i++)
        b16(&t[1], xy[i]);
    int two[] = { -1, 0, 0, 0, 0, 2, 1 };
    for (int i = 0; i < 7; i++)
        b16(&t[1], two[i]);
    bytes(&t[1], "\x08\x10", 2);
    t[2].n = 54, t[2].d[19] = 64;
    t[3].n = 36, t[3].d[5] = 48, t[3].d[6] = 0xFF, t[3].d[7] = 0xF0, t[3].d[35] = 1;
    b16(&t[4], 48), b16(&t[4], 0);
    int loca[] = { 0, 0, 17, 25 };
    for (int i = 0; i < 4; i++)
        b16(&t[5], loca[i]);
    b32(b, 0x10000), b16(b, 6), b16(b, 0), b32(b, 0);
    uint32_t off = 12 + 6 * 16;
    for (int i = 0; i < 6; i++) {
        bytes(b, TAG[i], 4), b32(b, 0), b32(b, off), b32(b, (uint32_t)t[i].n);
        off += (uint32_t)t[i].n;
    }
    for (int i = 0; i < 6; i++)
        bytes(b, t[i].d, t[i].n);
    free(t);
}

/* a bitmap font with one letter, 0x65E5, 2 x 4 in a page of 8 x 4 (rows: nothing, 255 128,
   and the same two again as a copy); 3 over the baseline, 1 before it and a half after it */
static void bitmap_font(Buf *b)
{
    b->n = 0;
    bytes(b, "FONT\x01\x03", 6), b16(b, 5), b32(b, 24), b16(b, 1), b16(b, 20), b32(b, 44), b32(b, 1);
    b32(b, 0x65E5), b32(b, 0), b16(b, 1), b16(b, 0), bytes(b, "\x02\x04\x03\0", 4), b16(b, 256), b16(b, 128);
    b32(b, 56), b32(b, 32 + 4 + 21), b32(b, 0);
    bytes(b, "TEX\n\0\0\0\0", 8), b16(b, 8), b16(b, 4);
    memset(b->d + b->n, 0, 20), b->n += 20;
    bytes(b, "\x11\x20\0\0", 4);
    bytes(b, "\0\0\0\0\0\0\0\0\0", 9), bytes(b, "\0\0\xFF\x80\0\0\0\0\0", 9), bytes(b, "\x80\xF0\x0F", 3);
}

static const struct { const char *name; int w, h, r, g, b; } PIC[] = {
    { "img/combat/tiles_grass/ground_0.png", 56, 42, 0, 255, 0 }, { "img/combat/tiles_grass/water_anim.png", 28, 21, 0, 0, 255 },
    { "img/combat/tiles_grass/only.png", 28, 21, 9, 9, 9 }, { "img/combat/tiles_sand/ground_0.png", 56, 42, 255, 255, 0 },
    { "img/combat/tiles_sand/water_anim.png", 40, 21, 0, 128, 255 }, { "img/combat/tiles_snow/ground_0.png", 56, 42, 255, 255, 255 },
    { "img/combat/tiles_cave/ground_0.png", 56, 42, 1, 1, 1 },
    { "img/effects/shotup_a.png", 4, 8, 255, 0, 0 }, { "img/units/player/mech_one_a.png", 28, 21, 0x88, 0x7e, 0x44 },
    { "img/units/player/mech_one_ns.png", 20, 20, 0x88, 0x7e, 0x44 }, { "img/weapons/gun.png", 10, 10, 1, 2, 3 },
    { "img/portraits/pilots/back_1.png", 61, 61, 0, 0, 80 }, { "img/portraits/pilots/Pilot_A.png", 61, 61, 200, 100, 0 },
    { "img/strategy/islands/island_0_1.png", 20, 20, 5, 5, 5 } };
enum { PICS = sizeof PIC / sizeof PIC[0], FONTS = 6, BITMAPS = 36 };

/* resource.dat; short_by: the last bytes are missing; bad: this picture is no PNG */
static void write_game(size_t short_by, int bad)
{
    static const char *const FONT[FONTS] = { "fonts/JustinFont11Bold.ttf", "fonts/Justin15.ttf", "fonts/NunitoSans_Regular.ttf", "fonts/NunitoSans_Bold.ttf",
                                             "fonts/Roboto-Regular.ttf", "fonts/Roboto-Bold.ttf" };
    static const char *const DIR[] = { "zh-Hans/black", "zh-Hant/black", "jp/NotoSans", "ko/NotoSans", "th/NotoSerif", "ar/NotoSans" };
    static const char *const SIZE[] = { "8", "10", "13", "17", "19", "Small" };
    static unsigned char dat[1 << 18];
    Buf *b = malloc(sizeof *b);
    uint32_t n = PICS + FONTS + BITMAPS + 1, to = 4 + 4 * n;
    l32(dat, n), l32(dat + 4, 0); /* an empty place first */
    for (uint32_t i = 0; b && i + 1 < n; i++) {
        char bitmap[64];
        const int k = (int)i - PICS - FONTS;
        if (k >= 0)
            snprintf(bitmap, sizeof bitmap, "fonts/%s_%s.font", DIR[k / 6], SIZE[k % 6]);
        const char *name = i < PICS ? PIC[i].name : k < 0 ? FONT[i - PICS] : bitmap;
        if (i < PICS)
            png(b, PIC[i].w, PIC[i].h, PIC[i].r, PIC[i].g, PIC[i].b);
        else if (k < 0)
            font(b);
        else
            bitmap_font(b);
        if ((int)i == bad)
            memset(b->d, 0, 60);
        l32(dat + 8 + 4 * i, to);
        l32(dat + to, (uint32_t)b->n), l32(dat + to + 4, (uint32_t)strlen(name));
        memcpy(dat + to + 8, name, strlen(name));
        to += 8 + (uint32_t)strlen(name);
        memcpy(dat + to, b->d, b->n);
        to += (uint32_t)b->n;
    }
    free(b);
    write_file("resources/resource.dat", dat, to - short_by);
}

static void write_scripts(void)
{
    static const char COLORS[] = "-- GL_Color(9,9,9) {\n--[[ { ]] x = {\n"
        "{ GL_Color(63,75,50), GL_Color( 136, 126, 68 ), GL_Color(67,72,68), GL_Color(15,22,16), GL_Color(34,36,34), GL_Color(29,40,31), GL_Color(134,146,120), GL_Color(221,141,140) },\n"
        "{ GL_Color(1,1,1), GL_Color(240,16,32), GL_Color(3,3,3), GL_Color(4,4,4), GL_Color(5,5,5), GL_Color(6,6,6), GL_Color(7,7,7), GL_Color(8,8,8) } }\n";
    static const char ISLANDS[] = "Region_Data[\"island_0_1\"] = RegionInfo(Point(-10, 25), Point(0,0), 300)\n";
    write_file("scripts/color_map.lua", COLORS, sizeof COLORS - 1);
    write_file("scripts/islands.lua", ISLANDS, sizeof ISLANDS - 1);
}

static InPackReport g_rep;
static int g_seen;
static void seen(void *ctx, int n) { *(int *)ctx = n; }

static int make(void)
{
    InPack j = { g_dir, g_dir, "LOC combat/tiles_grass/ground_0.png -28 1\nLOC building_1_0 -1 -3\n",
                  "ANIM Water combat/tiles_grass/water_anim.png -14 7 2 -1 0.4 1\nANIM MechOne units/player/mech_one.png -10 3 1 1 0.3 1\nANIM MechOnea units/player/mech_one_a.png -10 3 1 1 0.3 1\n",
                  "PAWN OneMech MechOne 1\n", 32, 24, seen, &g_seen };
    g_seen = 0;
    return in_pack_make(&j, &g_rep);
}

static unsigned char *load(GdPack *p, const char *name)
{
    FILE *f = fopen(at(name), "rb");
    unsigned char *d = malloc(1 << 22);
    size_t n = f && d ? fread(d, 1, 1 << 22, f) : 0;
    if (f)
        fclose(f);
    CHECK_EQ(gd_pack_parse(p, d, n), GD_PACK_OK);
    return d;
}

static int color(const GdPack *p, const char *name, int x, int y) /* RGB565; -1: clear, -2: not there */
{
    GdImage i;
    if (gd_pack_find_image(p, name, &i) < 0 || x >= i.width || y >= i.height)
        return -2;
    int on = i.flags & GD_IMAGE_ALPHA4 ? i.mask[y * ((i.width + 1) / 2) + x / 2] >> (x % 2 ? 0 : 4) & 15 : i.mask[y * ((i.width + 7) / 8) + x / 8] >> (7 - x % 8) & 1;
    return on ? i.pixels[y * i.width + x] : -1;
}

/* ---- the tests ---- */

TEST(letters)
{
    Buf *b = malloc(sizeof *b);
    font(b);
    InFont f;
    CHECK_EQ(in_font_open(&f, b->d, b->n), 0);
    static const uint16_t AB[] = { 'A', 'B', 'C' };
    int w, h, asc;
    unsigned char *p = in_font_strip(&f, NULL, AB, 3, 8, -1, &w, &h, &asc);
    CHECK(p != NULL);
    CHECK_EQ(asc, 6);
    CHECK_EQ(h, 9);
    int cw = w / 3;
    CHECK_EQ(p[0], 5 << 3); /* the advance 6, less 1 */
    #define COVER(k, x, y) p[(((y) + 1) * w + (k) * cw + (x)) * 4 + 3]
    CHECK_EQ(COVER(0, 0, 4), 0);
    CHECK_EQ(COVER(0, 1, 2), 255); /* pixels 1 to 4, rows 2 to 5 */
    CHECK_EQ(COVER(0, 4, 5), 255);
    CHECK_EQ(COVER(0, 5, 5), 0);
    CHECK_EQ(COVER(0, 1, 6), 0);
    CHECK_EQ(COVER(1, 2, 0), 255); /* one to the right, two up */
    CHECK_EQ(COVER(1, 1, 0), 0);
    CHECK_EQ(COVER(1, 2, 4), 0);
    free(p);
    for (size_t n = 0; n < b->n; n += 7) /* a font cut short: never outside its bytes */
        if (in_font_open(&f, b->d, n) == 0)
            free(in_font_strip(&f, NULL, AB, 3, 8, 0, &w, &h, &asc));
    free(b);
}

TEST(pictures)
{
    InImg a = in_img_new(2, 1);
    memcpy(a.px, "\xff\0\0\xff\0\xff\0\0", 8); /* red, and a clear green */
    InImg o = in_img_resample(&a, 0.5);
    CHECK_EQ(o.w, 1);
    CHECK_EQ(o.px[0], 255); /* the clear one gives no colour */
    CHECK_EQ(o.px[1], 0);
    CHECK_EQ(o.px[3], 127);
    in_img_free(&o);
    o = in_img_outline(&a);
    CHECK_EQ(o.w * 10 + o.h, 43);
    CHECK_EQ(o.px[1 * 4 + 2], 123); /* over the red one */
    CHECK_EQ(o.px[2 * 4 + 3], 0);
    CHECK_EQ(o.px[(4 + 2) * 4 + 1], 93); /* the clear one beside it */
    in_img_free(&o);
    o = in_img_rotate(&a, 180);
    CHECK_EQ(o.w * 10 + o.h, 21);
    CHECK_EQ(o.px[4], 255);
    CHECK_EQ(o.px[3], 0);
    in_img_free(&o);
    in_img_free(&a);
    CHECK_EQ(in_img_scale_place(-7, 0.5), -4);
    CHECK_EQ(in_img_round(2.5), 2);
}

TEST(pack)
{
    write_game(0, -1);
    write_scripts();
    CHECK_EQ(make(), 0);
    CHECK_STR(g_rep.error, "");
    CHECK_EQ(g_seen, g_rep.images);
    CHECK(access(at("islands.pak.part"), F_OK) != 0);
    GdPack g;
    unsigned char *gd = load(&g, "islands.pak");
    GdImage im;
    GdAnim an;
    CHECK(gd_pack_find_image(&g, "combat/tiles_grass/ground_0.png", &im) >= 0);
    CHECK_EQ(im.width * 1000 + im.height, 64048);
    CHECK_EQ(im.loc_x, -32);
    CHECK_EQ(color(&g, "combat/tiles_grass/ground_0.png", 40, 5), 0x07E0);
    CHECK_EQ(color(&g, "combat/tiles_grass/ground_0.png", 0, 5), -1);
    /* the pictures of each tile set; the tile box has the grass's where a set has none */
    CHECK_EQ(color(&g, "combat/tiles_sand/ground_0.png", 40, 9), 0xFFE0);
    CHECK_EQ(color(&g, "combat/tiles_snow/ground_0.png", 40, 9), 0xFFFF);
    CHECK_EQ(color(&g, "combat/tiles_cave/ground_0.png", 40, 9), -2); /* no island has this set */
    CHECK(color(&g, "combat/tiles_grass/only.png", 9, 9) >= 0);
    CHECK_EQ(color(&g, "hud/combat/tiles_sand/only.png", 9, 9), color(&g, "combat/tiles_grass/only.png", 9, 9));
    /* the animation: two frames, its place at the board's scale, the picture of the set in use */
    static const char *const WATER[][2] = { { "grass", "combat/tiles_grass/water_anim.png" }, { "sand", "combat/tiles_sand/water_anim.png" },
                                            { "acid", "combat/tiles_grass/water_anim.png" }, { NULL, "combat/tiles_grass/water_anim.png" } };
    for (int k = 0; k < 4; k++) {
        CHECK_EQ(gd_pack_set_tiles(&g, WATER[k][0]), k == 1 ? 2 : 0); /* the water and meta:board_step */
        CHECK(gd_pack_find_anim(&g, "Water", &an) >= 0);
        gd_pack_image_at(&g, an.image, &im);
        CHECK_STR(im.name, WATER[k][1]);
        CHECK_EQ(an.frames * 100 + an.frame_w, 200 + (k == 1 ? 23 : 16));
        CHECK_EQ(an.pos_x2, -32);
        CHECK_EQ(an.pos_y2, 16);
        CHECK_EQ(an.time_ms, 400);
    }
    CHECK(gd_pack_find_anim(&g, "loc:building_1_0", &an) < 0); /* no building sheet in this game */
    CHECK(gd_pack_find_anim(&g, "pawn:OneMech", &an) >= 0);
    CHECK_EQ(an.row, 1);
    CHECK(gd_pack_find_anim(&g, "meta:board_step", &an) >= 0);
    CHECK_EQ(an.pos_x2 * 100 + an.pos_y2, 6448);
    CHECK(gd_pack_find_anim(&g, "font:label+", &an) >= 0);
    CHECK_EQ(an.frames, 24);
    /* the mech in its squad's colour (240, 16, 32), on the board and in the interface */
    CHECK_EQ(color(&g, "units/player/mech_one_a.png", 20, 9), 30 << 11 | 4 << 5 | 4);
    CHECK_EQ(color(&g, "src/mech/OneMech.png", 20, 9), 30 << 11 | 4 << 5 | 4);
    CHECK_EQ(color(&g, "hud/units/player/mech_one_ns.png", 0, 8), -1);
    CHECK_EQ(color(&g, "hud/units/player/mech_one_ns.png", 9, 0), 74 >> 3 << 11 | 93 >> 2 << 5 | 123 >> 3);
    CHECK_EQ(color(&g, "palette/mechs", 0, 1), 30 << 11 | 4 << 5 | 4);
    CHECK(color(&g, "effects/shotup_a.png@15", 3, 5) != -2);
    CHECK(color(&g, "reward/weapons/gun.png", 19, 19) >= 0);
    CHECK(color(&g, "row/portraits/pilots/Pilot_A.png", 20, 40) >= 0);
    CHECK(gd_pack_find_image(&g, "hud/strategy/islands/island_0_1.png", &im) >= 0);
    CHECK_EQ(im.loc_x * 100 + im.loc_y, -1300 + 33);
    free(gd);
}

/* What is wrong with the player's copy: a sentence, and nothing half made stays */
/* the letter of a face in a file of letters: its 16 bytes, or NULL */
static const unsigned char *letter(const unsigned char *d, size_t n, const char *face, uint32_t code)
{
    for (uint32_t i = 0; n > 8 && i < d[4]; i++) {
        const unsigned char *h = d + 8 + 16 * i;
        if (strcmp((const char *)h, face) != 0)
            continue;
        for (uint32_t k = 0; k < h[12]; k++) {
            const unsigned char *l = d + (h[8] | h[9] << 8) + 16 * k;
            if ((l[0] | (uint32_t)l[1] << 8) == code)
                return l;
        }
    }
    return NULL;
}

TEST(languages)
{
    mkdir(at("scripts/localization"), 0755), mkdir(at("scripts/localization/japanese"), 0755);
    static const char COMMON[] = "\xEF\xBB\xBF" "Key,English\nName,\"one, two\"\n";
    static const char OWN[] = "Key,Text\n\xE6\x97\xA5,\"A, \"\"B\"\"\"\n"; /* the letter in a text's name only */
    write_file("scripts/localization/Global.csv", COMMON, sizeof COMMON - 1);
    write_file("scripts/localization/japanese/Global.csv", OWN, sizeof OWN - 1);
    write_game(0, -1);
    InLang j = { g_dir, g_dir, "", NULL, NULL };
    InLangReport rep;
    CHECK_EQ(in_lang_make(&j, NULL, &rep), 0);
    CHECK_STR(rep.error, "");
    CHECK_EQ(rep.files, 8);
    static unsigned char d[1 << 16];
    for (int k = 0; k < 4; k++) {
        static const char *const NAME[] = { "lang/latin.glf", "lang/ru.glf", "lang/ja.glf", "lang/ja.glf" };
        if (k == 3) { /* now it is in a text */
            write_file("scripts/localization/japanese/Global.csv", "Key,\xE6\x97\xA5\n", 8);
            CHECK_EQ(in_lang_make(&j, "ja", &rep), 0);
            CHECK_EQ(rep.files, 1);
        }
        FILE *f = fopen(at(NAME[k]), "rb");
        size_t n = f ? fread(d, 1, sizeof d, f) : 0;
        if (f)
            fclose(f);
        CHECK(memcmp(d, "GLF1", 4) == 0);
        if (k == 1) { /* A from the outline font: 13 pixels a side of 64 units */
            const unsigned char *a = letter(d, n, "text", 'A');
            CHECK(a != NULL && a[8] == 10 && a[12] > 5 && letter(d, n, "label", 'A') == NULL);
        } else if (k == 2)
            CHECK(letter(d, n, "text", 0x65E5) == NULL);
        else { /* the name of the language on the page Select language; a letter of its texts */
            const unsigned char *a = letter(d, n, "text", 0x65E5), *b = letter(d, n, "textb", 0x65E5);
            CHECK(a && b);
            if (a && b) {
                static const unsigned char HEAD[] = { 4, 1, 254, 2, 3 }, BITS[] = { 0xF8, 0, 0xF8 }, BOLD[] = { 0xF8, 0x40, 0, 0, 0xF8, 0x40 };
                CHECK(memcmp(a + 8, HEAD, 5) == 0);
                CHECK(memcmp(d + (a[4] | a[5] << 8), BITS, 3) == 0);
                CHECK(b[11] == 3 && memcmp(d + (b[4] | b[5] << 8), BOLD, 6) == 0);
            }
        }
    }
    CHECK_EQ(in_lang_make(&j, "xx", &rep), -1);
    /* a wrong byte in a bitmap font: no crash; made or refused */
    static unsigned char dat[1 << 18];
    FILE *f = fopen(at("resources/resource.dat"), "rb");
    size_t n = f ? fread(dat, 1, sizeof dat, f) : 0, from = 0;
    if (f)
        fclose(f);
    while (from + 20 < n && memcmp(dat + from, "NotoSans_8.font", 15) != 0)
        from++;
    for (size_t k = from; k < from + 15 + 113 && k < n; k++) {
        dat[k] ^= 0xFF;
        write_file("resources/resource.dat", dat, n);
        int rc = in_lang_make(&j, NULL, &rep);
        CHECK(rc == 0 || rep.error[0]);
        dat[k] ^= 0xFF;
    }
    write_game(0, -1);
}

TEST(faults)
{
    remove(at("islands.pak"));
    write_game(500, -1);
    CHECK(make() != 0);
    CHECK_STR(g_rep.error, "resources/resource.dat is not complete: copy the game's folder again");
    write_game(0, 3);
    CHECK(make() != 0);
    CHECK_STR(g_rep.error, "A picture of the game cannot be read: combat/tiles_sand/ground_0.png");
    write_game(0, PICS);
    CHECK(make() != 0);
    CHECK_STR(g_rep.error, "A font of the game cannot be read: fonts/JustinFont11Bold.ttf");
    write_game(0, -1);
    write_file("scripts/color_map.lua", "x = {}", 6);
    CHECK(make() != 0);
    CHECK_STR(g_rep.error, "scripts/color_map.lua is not the file that this version knows");
    remove(at("scripts/color_map.lua"));
    CHECK(make() != 0);
    CHECK_STR(g_rep.error, "A file of the game is missing: scripts/color_map.lua");
    remove(at("resources/resource.dat"));
    CHECK(make() != 0);
    CHECK_STR(g_rep.error, "A file of the game is missing: resources/resource.dat");
    CHECK(access(at("islands.pak"), F_OK) != 0);
    CHECK(access(at("islands.pak.part"), F_OK) != 0);
}

int main(int argc, char **argv)
{
    if (argc < 2)
        return 2;
    snprintf(g_dir, sizeof g_dir, "%s", argv[1]);
    mkdir(g_dir, 0755);
    mkdir(at("resources"), 0755);
    mkdir(at("scripts"), 0755);
    RUN(letters);
    RUN(pictures);
    RUN(pack);
    RUN(languages);
    RUN(faults);
    return test_report();
}
