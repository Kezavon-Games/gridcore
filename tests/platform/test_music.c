/* Tests for platform/gp_music.c: a short OGG made by the test itself
 * (tests/platform/make_tone.py and oggenc; no game data). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../test.h"
#include "gp_music.h"

static int16_t g_buf[48000 * 2];

TEST(stream_and_loop)
{
    const char *path = getenv("GP_TEST_OGG");
    CHECK(path != NULL);
    if (!path)
        return;
    CHECK_EQ(gp_music_fill(g_buf, 16), 0); /* no stream: silence */
    CHECK_EQ(gp_music_open("/nonexistent.ogg"), -1);
    CHECK_EQ(gp_music_open(path), 0);
    CHECK_EQ(gp_music_rate(), 48000);
    CHECK_EQ(gp_music_file_rate("/nonexistent.ogg"), 0);
    CHECK_EQ(gp_music_channels(), 2);
    /* 0.5 s of tone: one second asks for more than the track; it loops */
    CHECK_EQ(gp_music_fill(g_buf, 48000), 48000);
    long loud_first = 0, loud_second = 0;
    for (int i = 0; i < 20000; i++)
        loud_first += abs(g_buf[2 * i]) > 1000;
    for (int i = 28000; i < 48000; i++)
        loud_second += abs(g_buf[2 * i]) > 1000;
    CHECK(loud_first > 10000);  /* the tone in the first half */
    CHECK(loud_second > 10000); /* and again after the loop */
    gp_music_close();
    CHECK_EQ(gp_music_rate(), 0);
}

/* the track's level (the game's mix) and the pause menu's volume multiply */
TEST(level_and_volume)
{
    const char *path = getenv("GP_TEST_OGG");
    CHECK(path != NULL && gp_music_open(path) == 0);
    static int16_t b[2 * 4000];
    int p[3];
    for (int k = 0; k < 3; k++) {
        gp_music_close();
        CHECK_EQ(gp_music_open(path), 0);
        gp_music_set_level(k ? 2048 : 4096);
        gp_music_set_volume(k == 2 ? 500 : 1000);
        CHECK_EQ(gp_music_fill(b, 4000), 4000);
        p[k] = 0;
        for (int i = 0; i < 8000; i++)
            if (abs(b[i]) > p[k])
                p[k] = abs(b[i]);
    }
    CHECK(p[0] > 1000);
    CHECK(abs(p[1] * 2 - p[0]) <= 4);
    CHECK(abs(p[2] * 4 - p[0]) <= 8);
    gp_music_set_level(4096);
    gp_music_set_volume(1000);
    gp_music_close();
}

static GpTrack track(const char *file, const char *intro, int loop_ms, int delay_ms, int once)
{
    GpTrack t;
    memset(&t, 0, sizeof t);
    snprintf(t.file, sizeof t.file, "%s", file);
    snprintf(t.intro, sizeof t.intro, "%s", intro);
    t.level = 4096;
    t.loop_ms = loop_ms;
    t.delay_ms = delay_ms;
    t.once = once;
    return t;
}

/* the peak of the next ms milliseconds */
static int next_peak(int ms)
{
    static int16_t b[2 * 4800];
    int p = 0;
    for (; ms > 0; ms -= 100) {
        gp_music_fill(b, 4800);
        for (int i = 0; i < 9600; i++)
            if (abs(b[i]) > p)
                p = abs(b[i]);
    }
    return p;
}

/* a track's delay, end, intro and loop (tone: 0.5 s, long tone: 2 s, both at about 12000) */
TEST(track_timeline)
{
    const char *tone = getenv("GP_TEST_OGG"), *two = getenv("GP_TEST_OGG_LONG");
    CHECK(tone && two);
    if (!tone || !two)
        return;
    GpTrack t = track(tone, "", 0, 300, 1);
    CHECK_EQ(gp_music_play(&t, 0, 44100), -1); /* the device has another rate */
    CHECK_EQ(gp_music_playing(), 0);
    CHECK_EQ(gp_music_play(&t, 0, 48000), 0);
    CHECK_EQ(next_peak(300), 0); /* the delay */
    CHECK(next_peak(500) > 10000);
    next_peak(100);
    CHECK_EQ(next_peak(500), 0); /* once: it ended */
    CHECK_EQ(gp_music_playing(), 0);
    /* the intro once, then the file again and again: 0.5 + 2 + 2 s with no gap */
    t = track(two, tone, 0, 0, 0);
    CHECK_EQ(gp_music_play(&t, 0, 48000), 0);
    for (int k = 0; k < 45; k++)
        CHECK(next_peak(100) > 10000);
    /* a loop at 1.5 s of the 2 s: for 0.5 s the rest rings out over the start
       (two tones: 440 Hz, 1.5 s is 660 periods, so they add) */
    gp_music_close();
    t = track(two, "", 1500, 0, 0);
    CHECK_EQ(gp_music_play(&t, 0, 48000), 0);
    int p = next_peak(1400);
    CHECK(p > 10000 && p < 14000);
    next_peak(200);
    CHECK(next_peak(300) > 20000);
    next_peak(200);
    p = next_peak(700);
    CHECK(p > 10000 && p < 14000);
    next_peak(200);
    CHECK(next_peak(300) > 20000); /* and at the second time round */
    gp_music_close();
}

/* a loop point over 67 s: 70 s x 48000 does not fit in 32 bits (2026-12-21: the
   islands' maps, loops of 88 to 107 s, were silent on the Miyoo) */
TEST(long_loop)
{
    const char *path = getenv("GP_TEST_OGG_72");
    CHECK(path != NULL);
    if (!path)
        return;
    GpTrack t = track(path, "", 70000, 0, 0);
    CHECK_EQ(gp_music_play(&t, 0, 48000), 0);
    CHECK(next_peak(500) > 10000);
    int p = next_peak(69300);
    CHECK(p > 10000 && p < 14000);
    next_peak(300);
    CHECK(next_peak(1500) > 20000); /* the last 2 s ring out over the start */
    next_peak(1000);
    CHECK(next_peak(500) > 10000);
    CHECK_EQ(gp_music_playing(), 1);
    gp_music_close();
}

/* a new track while one plays: the old one fades out (20 dB a second) */
TEST(change_fades)
{
    const char *two = getenv("GP_TEST_OGG_LONG");
    if (!two)
        return;
    GpTrack t = track(two, "", 0, 0, 0), quiet = t;
    quiet.level = 0;
    CHECK_EQ(gp_music_play(&t, 0, 48000), 0);
    CHECK(next_peak(500) > 10000);
    CHECK_EQ(gp_music_play(&quiet, 0, 48000), 0);
    CHECK_EQ(gp_music_playing(), 2);
    int a = next_peak(100);
    next_peak(900);
    int b = next_peak(100); /* 1 s later */
    CHECK(a > 9000 && b > a / 14 && b < a / 7);
    next_peak(3000);
    CHECK_EQ(gp_music_playing(), 1);
    for (int k = 0; k < 6; k++) /* more changes than places: no leak, no crash */
        CHECK_EQ(gp_music_play(k & 1 ? &t : &quiet, 0, 48000), 0);
    CHECK(gp_music_playing() <= 3);
    CHECK_EQ(gp_music_play(NULL, 0, 48000), 0); /* silence */
    next_peak(4500);
    CHECK_EQ(gp_music_playing(), 0);
    gp_music_close();
}

/* join: the same place in the piece. The long tone ends 2 s after the FIRST
   track's start, also when the second one came at 1 s */
TEST(join_keeps_the_place)
{
    const char *two = getenv("GP_TEST_OGG_LONG");
    if (!two)
        return;
    GpTrack t = track(two, "", 0, 0, 1);
    CHECK_EQ(gp_music_play(&t, 0, 48000), 0);
    next_peak(1000);
    CHECK_EQ(gp_music_play(&t, 1, 48000), 0);
    CHECK_EQ(gp_music_playing(), 2);
    CHECK(next_peak(900) > 9000);
    next_peak(200);
    CHECK_EQ(gp_music_playing(), 0); /* both ended at 2 s */
    gp_music_close();
}

/* music volume 0: silence, nothing is decoded; the music goes on from there */
TEST(volume_zero_waits)
{
    const char *two = getenv("GP_TEST_OGG_LONG");
    if (!two)
        return;
    GpTrack t = track(two, "", 0, 0, 0);
    CHECK_EQ(gp_music_play(&t, 0, 48000), 0);
    CHECK(next_peak(300) > 10000);
    CHECK_EQ(gp_music_heard(), 1);
    gp_music_set_volume(0);
    CHECK_EQ(gp_music_heard(), 0);
    CHECK_EQ(next_peak(500), 0);
    CHECK_EQ(gp_music_playing(), 1);
    gp_music_set_volume(1000);
    CHECK(next_peak(300) > 10000);
    gp_music_close();
}

int main(void)
{
    RUN(stream_and_loop);
    RUN(level_and_volume);
    RUN(track_timeline);
    RUN(long_loop);
    RUN(change_fades);
    RUN(join_keeps_the_place);
    RUN(volume_zero_waits);
    return test_report();
}
