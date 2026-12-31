/* Tests for platform/gp_mix.c: the low cut and the limiter on made-up tones. */
#include <math.h>
#include <stdlib.h>

#include "../test.h"
#include "gp_mix.h"

enum { RATE = 32000 };

/* the output's peak for a tone of hz at amp, after 0.25 s; *over: samples above the ceiling */
static int tone(double hz, double amp, int *over)
{
    int peak = 0;
    gp_mix_reset();
    *over = 0;
    for (int b = 0; b < 250; b++) {
        int32_t m[GP_MIX_BLOCK * 2];
        for (int i = 0; i < GP_MIX_BLOCK; i++)
            m[2 * i] = m[2 * i + 1] = (int32_t)(amp * sin(6.283185307 * hz * (b * GP_MIX_BLOCK + i) / RATE));
        gp_mix_block(m, RATE);
        for (int i = 0; i < GP_MIX_BLOCK * 2; i++) {
            *over += abs(m[i]) > GP_MIX_CEILING + 1;
            if (b >= 125 && abs(m[i]) > peak)
                peak = abs(m[i]);
        }
    }
    return peak;
}

TEST(low_cut)
{
    int over;
    gp_mix_set_low_cut(200);
    CHECK(tone(50, 10000, &over) < 100); /* two octaves lower: 48 dB */
    CHECK(tone(100, 10000, &over) < 800);
    int p = tone(1000, 10000, &over);
    CHECK(p > 9900 && p < 10100);
    gp_mix_set_low_cut(0); /* off */
    p = tone(50, 10000, &over);
    CHECK(p > 9900 && p < 10100);
    CHECK_EQ(over, 0);
}

/* a sum far above 16 bits: never above the ceiling, from the first sample on,
   and after it the quiet sound comes back to its level */
TEST(limiter)
{
    int over;
    gp_mix_set_low_cut(0);
    int p = tone(1000, 90000, &over);
    CHECK_EQ(over, 0);
    CHECK(p > GP_MIX_CEILING - 300);
    int last = 0;
    for (int b = 0; b < 600; b++) { /* 1.2 s of a quiet constant level */
        int32_t m[GP_MIX_BLOCK * 2];
        for (int i = 0; i < GP_MIX_BLOCK * 2; i++)
            m[i] = 8000;
        gp_mix_block(m, RATE);
        last = m[GP_MIX_BLOCK * 2 - 1];
    }
    CHECK(last > 7950 && last <= 8000);
    gp_mix_set_low_cut(GP_MIX_LOW_CUT);
}

/* any number of frames: the same sound as in one piece; no stream: silence */
TEST(fill_silence)
{
    int16_t out[2 * 200];
    gp_mix_reset();
    for (int i = 0; i < 400; i++)
        out[i] = 77;
    gp_mix_fill(out, 150, RATE);
    gp_mix_fill(out + 300, 50, RATE);
    for (int i = 0; i < 400; i++)
        CHECK_EQ(out[i], 0);
    for (int k = 0; k < 400; k++) { /* 2.5 s: the short way for silence takes over */
        for (int i = 0; i < 400; i++)
            out[i] = 77;
        gp_mix_fill_up(out, 200, RATE);
        for (int i = 0; i < 400; i++)
            if (out[i])
                CHECK_EQ(out[i], 0);
    }
}

/* the low cut works on both sides at once: they stay apart, and it is off
   only when it rang out */
TEST(sides_stay_apart)
{
    gp_mix_reset();
    int left = 0, right = 0;
    for (int b = 0; b < 100; b++) {
        int32_t m[GP_MIX_BLOCK * 2];
        for (int i = 0; i < GP_MIX_BLOCK; i++)
            m[2 * i] = 0, m[2 * i + 1] = (int32_t)(9000 * sin(6.283185307 * 900 * (b * GP_MIX_BLOCK + i) / RATE));
        gp_mix_block(m, RATE);
        for (int i = 0; i < GP_MIX_BLOCK; i++)
            left |= m[2 * i], right |= abs(m[2 * i + 1]) > 8800;
    }
    CHECK_EQ(left, 0);
    CHECK_EQ(right, 1);
}

static double g_hz;
static long g_at;
static void tone_src(int16_t *out, int frames, int rate)
{
    for (int i = 0; i < frames; i++, g_at++) {
        out[2 * i] = (int16_t)lrint(20000.0 * sin(6.283185307179586 * g_hz * (double)g_at / rate));
        out[2 * i + 1] = 0; /* the sides stay apart */
    }
}

/* 32000 to 48000 in odd pieces: the same tone, the rest 60 dB below it (the
   Miyoo's own conversion: 26 dB at 1 kHz, 14 dB at 4 kHz) */
TEST(up_to_48000)
{
    static const double hz[] = { 250, 1000, 4000, 10000 };
    static int16_t out[2 * 9600];
    for (int k = 0; k < 4; k++) {
        gp_mix_reset();
        g_hz = hz[k];
        g_at = 0;
        for (int at = 0, n = 1; at < 9600; at += n, n = n % 700 + 37)
            gp_mix_up(out + 2 * at, n < 9600 - at ? n : 9600 - at, tone_src, 32000);
        double w = 6.283185307179586 * hz[k] / 48000.0, xs = 0, xc = 0, p = 0, e = 0;
        int n = 4800; /* 0.1 s: whole waves of every tone */
        for (int i = 0; i < n; i++) {
            double x = out[2 * (i + 2400)];
            xs += x * sin(w * i), xc += x * cos(w * i);
        }
        double a = 2 * xs / n, b = 2 * xc / n;
        for (int i = 0; i < n; i++) {
            double y = a * sin(w * i) + b * cos(w * i), d = out[2 * (i + 2400)] - y;
            p += y * y, e += d * d;
        }
        double amp = sqrt(a * a + b * b);
        printf("  %5.0f Hz: level %.0f, rest %.0f dB below\n", hz[k], amp, 10 * log10(p / (e + 1e-9)));
        CHECK(amp > 19500 && amp < 20500);
        CHECK(p > e * 1e6);
        int right = 0;
        for (int i = 0; i < 9600; i++)
            right |= out[2 * i + 1];
        CHECK_EQ(right, 0);
    }
}

int main(void)
{
    RUN(low_cut);
    RUN(limiter);
    RUN(fill_silence);
    RUN(sides_stay_apart);
    RUN(up_to_48000);
    return test_report();
}
