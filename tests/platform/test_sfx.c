/* Tests for platform/gp_sfx.c: a sound pack built here around the test's own
 * tone (tests/platform/make_tone.py and oggenc; no game data). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../test.h"
#include "gp_sfx.h"

static uint8_t g_pack[1 << 20];
static int32_t g_buf[88200 * 2];

static void put32(uint8_t *p, uint32_t v)
{
    for (int k = 0; k < 4; k++)
        p[k] = (uint8_t)(v >> (8 * k));
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/* two sounds (the same OGG twice), events "/a/one" (sound 0) and "/b/two"
   (sounds 0 and 1), as tools/convert/sound_map.py --pack writes them */
static size_t make_pack(const uint8_t *ogg, size_t n)
{
    size_t o = 0;
    memcpy(g_pack, "GCSF", 4);
    size_t data = 32 + 16, ev = data + 2 * n, lists = ev + 24, names = lists + 12;
    put32(g_pack + 4, 2);
    put32(g_pack + 8, 2);
    put32(g_pack + 12, 2);
    put32(g_pack + 16, (uint32_t)ev);
    put32(g_pack + 20, (uint32_t)lists);
    put32(g_pack + 24, (uint32_t)names);
    put32(g_pack + 28, 917); /* the music's level: -13 dB */
    put32(g_pack + 32, (uint32_t)data);
    put32(g_pack + 36, (uint32_t)n);
    put32(g_pack + 40, (uint32_t)(data + n));
    put32(g_pack + 44, (uint32_t)n);
    memcpy(g_pack + data, ogg, n);
    memcpy(g_pack + data + n, ogg, n);
    put32(g_pack + ev, 0); /* "/a/one": list 0, 1 sound */
    put32(g_pack + ev + 4, 0);
    put16(g_pack + ev + 8, 1);
    put16(g_pack + ev + 10, 0);
    put32(g_pack + ev + 12, 7); /* "/b/two": list 1, 2 sounds */
    put32(g_pack + ev + 16, 1);
    put16(g_pack + ev + 20, 2);
    put16(g_pack + ev + 22, 0);
    put16(g_pack + lists, 0);
    put16(g_pack + lists + 2, 2048); /* half as recorded (with the 6 dB: as recorded) */
    put16(g_pack + lists + 4, 0);
    put16(g_pack + lists + 6, 205); /* 26 dB lower */
    put16(g_pack + lists + 8, 1);
    put16(g_pack + lists + 10, 2048);
    memcpy(g_pack + names, "/a/one\0/b/two\0", 14);
    o = names + 14;
    return o;
}

static long loud(int from, int to)
{
    long n = 0;
    for (int i = from; i < to; i++)
        n += abs(g_buf[2 * i]) > 500;
    return n;
}

static int peak(int to)
{
    int p = 0;
    for (int i = 0; i < to; i++)
        if (abs(g_buf[2 * i]) > p)
            p = abs(g_buf[2 * i]);
    return p;
}

/* each sound plays at its own level of the pack; nothing plays before a pack
   is open (the audio thread can start first) */
static void check_levels(void)
{
    memset(g_buf, 0, sizeof g_buf);
    CHECK(gp_sfx_play(0, 0, 1000) >= 0);
    gp_sfx_mix(g_buf, 30000, 44100);
    int loud_one = peak(30000);
    memset(g_buf, 0, sizeof g_buf);
    CHECK(gp_sfx_play(1, 0, 1000) >= 0); /* the same sound in the other event: level 205, not 2048 */
    gp_sfx_mix(g_buf, 30000, 44100);
    int quiet = peak(30000);
    CHECK(loud_one > 1000);
    CHECK(quiet * 10 >= loud_one - 200 && quiet * 10 <= loud_one + 200);
    CHECK_EQ(gp_sfx_music_level(), 917);
    CHECK_EQ(gp_sfx_gain(4096, 1000), GP_SFX_MAKEUP);
    CHECK_EQ(gp_sfx_gain(4096, 0), 0);
}

TEST(pack_play_mix_end)
{
    const char *path = getenv("GP_TEST_OGG");
    CHECK(path != NULL);
    if (!path)
        return;
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL);
    if (!f)
        return;
    static uint8_t ogg[400000];
    size_t n = fread(ogg, 1, sizeof ogg, f);
    fclose(f);
    CHECK(n > 0 && n < 400000);
    gp_sfx_mix(g_buf, 1000, 44100); /* no pack open: nothing, no crash */
    CHECK_EQ(gp_sfx_music_level(), 4096);
    size_t size = make_pack(ogg, n);
    CHECK_EQ(gp_sfx_open(g_pack, 10), -1); /* too short */
    g_pack[0] = 'X';
    CHECK_EQ(gp_sfx_open(g_pack, size), -1); /* not a sound pack */
    g_pack[0] = 'G';
    CHECK_EQ(gp_sfx_open(g_pack, size), 0);
    CHECK_EQ(gp_sfx_events(), 2);
    CHECK_EQ(gp_sfx_find("/a/one"), 0);
    CHECK_EQ(gp_sfx_find("/b/two"), 1);
    CHECK_EQ(gp_sfx_find("/c/none"), -1);
    CHECK_EQ(gp_sfx_play(-1, 0, 1000), -1);
    /* decoded ahead: in the cache, nothing plays, no second decode */
    CHECK_EQ(gp_sfx_warm(-1), -1);
    CHECK_EQ(gp_sfx_warm(0), 0);
    CHECK_EQ(gp_sfx_warm(0), 0);
    CHECK_EQ(gp_sfx_decodes(), 1);
    CHECK_EQ(gp_sfx_playing(), 0);
    /* silence, then the tone (0.5 s at 48000 Hz) mixed at 44100 Hz: about
       22050 frames of tone, then silence again; mono in the cache */
    memset(g_buf, 0, sizeof g_buf);
    CHECK(gp_sfx_play(0, 0, 1000) >= 0);
    CHECK_EQ(gp_sfx_decodes(), 1);
    CHECK_EQ(gp_sfx_cache_bytes(), (size_t)24000 * 2);
    CHECK_EQ(gp_sfx_playing(), 1);
    gp_sfx_mix(g_buf, 44100, 44100);
    CHECK(loud(0, 20000) > 15000);
    CHECK_EQ(loud(23000, 44100), 0);
    CHECK_EQ(gp_sfx_playing(), 0); /* it ended */
    check_levels();
    /* the same sound again: from the cache, no new decode */
    CHECK(gp_sfx_play(1, 0, 1000) >= 0);
    CHECK_EQ(gp_sfx_decodes(), 1);
    /* the event's second sound: a new decode */
    CHECK(gp_sfx_play(1, 1, 1000) >= 0);
    CHECK_EQ(gp_sfx_decodes(), 2);
    /* at most GP_SFX_VOICES at once: the oldest makes way */
    for (int k = 0; k < GP_SFX_VOICES + 3; k++)
        CHECK(gp_sfx_play(0, 0, 500) >= 0);
    CHECK_EQ(gp_sfx_playing(), GP_SFX_VOICES);
    /* volume 0: no sound */
    gp_sfx_close();
    CHECK_EQ(gp_sfx_open(g_pack, size), 0);
    memset(g_buf, 0, sizeof g_buf);
    CHECK(gp_sfx_play(0, 0, 0) >= 0);
    gp_sfx_mix(g_buf, 10000, 44100);
    CHECK_EQ(loud(0, 10000), 0);
    gp_sfx_close();
    CHECK_EQ(gp_sfx_events(), 0);
    CHECK_EQ(gp_sfx_play(0, 0, 1000), -1); /* closed */
}

/* a sound of more than 65536 samples (2 s at 48000 Hz) ends too (2026-12-21:
   the place in it was a 32-bit 16.16 number, went back to 0 and the sound
   played again and again: 65 of the game's 649 sounds) */
TEST(long_sound_ends)
{
    const char *path = getenv("GP_TEST_OGG_LONG");
    FILE *f = path ? fopen(path, "rb") : NULL;
    CHECK(f != NULL);
    if (!f)
        return;
    static uint8_t ogg[400000];
    size_t n = fread(ogg, 1, sizeof ogg, f);
    fclose(f);
    CHECK_EQ(gp_sfx_open(g_pack, make_pack(ogg, n)), 0);
    CHECK(gp_sfx_play(0, 0, 1000) >= 0);
    CHECK_EQ(gp_sfx_cache_bytes(), (size_t)96000 * 2);
    memset(g_buf, 0, sizeof g_buf);
    gp_sfx_mix(g_buf, 80000, 44100);
    CHECK(loud(65000, 80000) > 11000); /* 1.8 s: still the tone */
    CHECK_EQ(gp_sfx_playing(), 1);
    memset(g_buf, 0, sizeof g_buf);
    gp_sfx_mix(g_buf, 40000, 44100);
    CHECK_EQ(gp_sfx_playing(), 0); /* 2.7 s: it ended */
    CHECK_EQ(loud(10000, 40000), 0);
    gp_sfx_close();
}

/* samples in place of an OGG file (the first start on the device made them: install/in_sound.c) */
TEST(samples_in_the_pack)
{
    static uint8_t raw[8 + 2 * 12000] = "GCPM";
    put32(raw + 4, 24000);
    for (int i = 0; i < 12000; i++)
        put16(raw + 8 + 2 * i, i / 50 % 2 ? 8000 : 65536 - 8000);
    CHECK_EQ(gp_sfx_open(g_pack, make_pack(raw, sizeof raw)), 0);
    CHECK(gp_sfx_play(0, 0, 1000) >= 0);
    CHECK_EQ(gp_sfx_cache_bytes(), (size_t)24000);
    memset(g_buf, 0, sizeof g_buf);
    gp_sfx_mix(g_buf, 40000, 48000);
    CHECK(loud(0, 23900) > 23000); /* half a second */
    CHECK_EQ(loud(24100, 40000), 0);
    CHECK_EQ(gp_sfx_playing(), 0);
    gp_sfx_close();
    CHECK_EQ(gp_sfx_open(g_pack, make_pack(raw, 8)), 0); /* a sound with nothing in it */
    CHECK_EQ(gp_sfx_play(0, 0, 1000), -1);
    gp_sfx_close();
}

int main(void)
{
    RUN(pack_play_mix_end);
    RUN(long_sound_ends);
    RUN(samples_in_the_pack);
    return test_report();
}
