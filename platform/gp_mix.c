/* gridcore platform: low cut and limiter over the mixed sound. See gp_mix.h. */
#include "gp_mix.h"

#include <math.h>
#include <string.h>

#include "gp_music.h"
#include "gp_sfx.h"

static volatile int g_low_cut = GP_MIX_LOW_CUT;

/* four numbers at once: NEON on the Miyoo, SSE on the PC (2026-12-24: the
   sound was the largest part of a waiting player's processor time). CMake
   gives this file -ffast-math: without it GCC does not use NEON for floats. */
typedef float V4 __attribute__((vector_size(16)));
typedef float V4u __attribute__((vector_size(16), aligned(4), may_alias));
#define LOAD4(p) ((V4)*(const V4u *)(const void *)(p))
#define ALL4(x) ((V4){ (x), (x), (x), (x) })

/* to the nearest whole number, for -32768 to 32767 */
static inline int near16(float x) { return (int)(x + 32768.5f) - 32768; }

/* two high-pass sections in a row (Butterworth, 4th order) */
static struct {
    float b0, b1, b2, a1, a2;
} g_q[2];
static V4 g_z1, g_z2, g_y; /* the states and the last output: section 1 left, right, section 2 left, right */
static int g_still;        /* frames of pure silence so far */
static int g_rate, g_hz;   /* what g_q is for */

static float g_held[GP_MIX_BLOCK * 2]; /* the block before (the limiter looks one block ahead) */
static float g_held_need = 1.0f, g_gain = 1.0f;

/* 2 frames in, 3 out: a windowed sinc in 3 phases */
#define UP_TAPS 16
static float g_up_h[3][UP_TAPS * 2]; /* each number twice: left, right */
static int g_up_ready;
static float g_up_in[(UP_TAPS + GP_MIX_BLOCK) * 2]; /* the last UP_TAPS - 1 frames, then the new ones */
static int g_up_n;    /* frames in g_up_in */
static int g_up_at;   /* the first tap's frame for the next output */
static int g_up_phase; /* thirds of a frame */

#define STILL 16384 /* 0.5 s: longer than the filter and the limiter ring */
static int16_t g_out[GP_MIX_BLOCK * 2];
static int g_left; /* frames of g_out not given yet */

void gp_mix_set_low_cut(int hz)
{
    g_low_cut = hz < 0 ? 0 : hz > 1000 ? 1000 : hz;
}

void gp_mix_reset(void)
{
    g_z1 = g_z2 = g_y = ALL4(0.0f);
    g_still = 0;
    memset(g_held, 0, sizeof g_held);
    g_held_need = g_gain = 1.0f;
    g_left = 0;
    memset(g_up_in, 0, sizeof g_up_in);
    g_up_n = UP_TAPS - 1;
    g_up_at = g_up_phase = 0;
}

static void low_cut(float *x, int rate)
{
    int hz = g_low_cut;
    if (hz <= 0 || rate <= 0)
        return;
    if (hz != g_hz || rate != g_rate) {
        static const float q[2] = { 0.54119610f, 1.30656296f };
        float w = 6.28318531f * (float)hz / (float)rate, c = cosf(w), s = sinf(w);
        for (int k = 0; k < 2; k++) {
            float al = s / (2.0f * q[k]), a0 = 1.0f + al;
            g_q[k].b0 = g_q[k].b2 = (1.0f + c) / 2.0f / a0;
            g_q[k].b1 = -(1.0f + c) / a0;
            g_q[k].a1 = -2.0f * c / a0;
            g_q[k].a2 = (1.0f - al) / a0;
        }
        g_hz = hz;
        g_rate = rate;
    }
    /* both sections and both sides in one step: section 2 takes what section 1
       gave one frame before, so the sound is one frame (0.03 ms) later */
    const V4 b0 = { g_q[0].b0, g_q[0].b0, g_q[1].b0, g_q[1].b0 }, b1 = { g_q[0].b1, g_q[0].b1, g_q[1].b1, g_q[1].b1 },
             b2 = { g_q[0].b2, g_q[0].b2, g_q[1].b2, g_q[1].b2 }, a1 = { g_q[0].a1, g_q[0].a1, g_q[1].a1, g_q[1].a1 },
             a2 = { g_q[0].a2, g_q[0].a2, g_q[1].a2, g_q[1].a2 };
    V4 z1 = g_z1, z2 = g_z2, y = g_y;
    for (int i = 0; i < GP_MIX_BLOCK * 2; i += 2) {
        V4 in = { x[i], x[i + 1], y[0], y[1] };
        y = b0 * in + z1;
        z1 = b1 * in - a1 * y + z2;
        z2 = b2 * in - a2 * y;
        x[i] = y[2];
        x[i + 1] = y[3];
    }
    /* silence: no endless tail of very small numbers (slow to compute) */
    for (int k = 0; k < 4; k++) {
        if (fabsf(z1[k]) < 1e-6f)
            z1[k] = 0.0f;
        if (fabsf(z2[k]) < 1e-6f)
            z2[k] = 0.0f;
    }
    g_z1 = z1, g_z2 = z2, g_y = y;
}

void gp_mix_block(int32_t *mix, int rate)
{
    float x[GP_MIX_BLOCK * 2], peak = 0.0f;
    for (int i = 0; i < GP_MIX_BLOCK * 2; i++)
        x[i] = (float)mix[i];
    low_cut(x, rate);
    for (int i = 0; i < GP_MIX_BLOCK * 2; i++)
        if (fabsf(x[i]) > peak)
            peak = fabsf(x[i]);
    float need = peak > (float)GP_MIX_CEILING ? (float)GP_MIX_CEILING / peak : 1.0f;
    /* the held block goes out: from the gain now to one that is low enough for
       it and for the next block, so no sample passes the ceiling; back up slowly
       (about 0.15 s) */
    float to = g_gain + (1.0f - g_gain) * (float)GP_MIX_BLOCK / (0.15f * (float)(rate > 0 ? rate : 44100));
    if (to > g_held_need)
        to = g_held_need;
    if (to > need)
        to = need;
    float step = (to - g_gain) / GP_MIX_BLOCK;
    for (int i = 0; i < GP_MIX_BLOCK; i++) {
        float g = g_gain + step * (float)(i + 1);
        for (int c = 0; c < 2; c++) {
            float v = g_held[2 * i + c] * g;
            mix[2 * i + c] = near16(v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v);
        }
    }
    g_gain = to;
    g_held_need = need;
    memcpy(g_held, x, sizeof g_held);
}

void gp_mix_fill(int16_t *out, int frames, int rate)
{
    while (frames > 0) {
        if (g_left == 0) {
            int32_t mix[GP_MIX_BLOCK * 2];
            if (gp_music_fill(g_out, GP_MIX_BLOCK) > 0 || gp_sfx_playing() > 0) /* silence with no stream */
                g_still = 0;
            else if (g_still < STILL)
                g_still += GP_MIX_BLOCK;
            if (g_still >= STILL) { /* nothing plays and the last sound has rung out: g_out is silent */
                g_left = GP_MIX_BLOCK;
                continue;
            }
            for (int i = 0; i < GP_MIX_BLOCK * 2; i++)
                mix[i] = g_out[i];
            gp_sfx_mix(mix, GP_MIX_BLOCK, rate);
            gp_mix_block(mix, rate);
            for (int i = 0; i < GP_MIX_BLOCK * 2; i++)
                g_out[i] = (int16_t)mix[i];
            g_left = GP_MIX_BLOCK;
        }
        int n = frames < g_left ? frames : g_left;
        memcpy(out, g_out + 2 * (GP_MIX_BLOCK - g_left), (size_t)n * 2 * sizeof *out);
        out += 2 * n;
        frames -= n;
        g_left -= n;
    }
}

static void up_init(void)
{
    /* pass to 0.45 of the input rate (14.4 kHz of 32); each phase sums to 1 */
    const float pi = 3.14159265f, cut = 0.90f;
    for (int p = 0; p < 3; p++) {
        float sum = 0.0f;
        for (int t = 0; t < UP_TAPS; t++) {
            float x = (float)(t - (UP_TAPS / 2 - 1)) - (float)p / 3.0f; /* frames from the output's place */
            float s = fabsf(x) < 1e-5f ? cut : sinf(pi * cut * x) / (pi * x);
            float w = x / (float)(UP_TAPS / 2);
            w = fabsf(w) >= 1.0f ? 0.0f : 0.42f + 0.5f * cosf(pi * w) + 0.08f * cosf(2.0f * pi * w);
            g_up_h[p][2 * t] = s * w;
            sum += s * w;
        }
        for (int t = 0; t < UP_TAPS; t++)
            g_up_h[p][2 * t] = g_up_h[p][2 * t + 1] = g_up_h[p][2 * t] / sum;
    }
    if (g_up_n < UP_TAPS - 1)
        g_up_n = UP_TAPS - 1;
    g_up_ready = 1;
}

void gp_mix_up(int16_t *out, int frames, void (*src)(int16_t *out, int frames, int rate), int rate)
{
    if (!g_up_ready)
        up_init();
    for (int i = 0; i < frames; i++) {
        if (g_up_at + UP_TAPS > g_up_n) { /* more input: the frames still needed go to the front */
            int keep = g_up_n - g_up_at;
            memmove(g_up_in, g_up_in + 2 * g_up_at, (size_t)keep * 2 * sizeof *g_up_in);
            int16_t in[GP_MIX_BLOCK * 2];
            src(in, GP_MIX_BLOCK, rate);
            for (int k = 0; k < GP_MIX_BLOCK * 2; k++)
                g_up_in[2 * keep + k] = (float)in[k];
            g_up_n = keep + GP_MIX_BLOCK;
            g_up_at = 0;
        }
        const float *h = g_up_h[g_up_phase];
        const float *x = g_up_in + 2 * g_up_at;
        V4 sum = ALL4(0.0f); /* left, right, left, right */
        for (int t = 0; t < UP_TAPS * 2; t += 4)
            sum += LOAD4(h + t) * LOAD4(x + t);
        float l = sum[0] + sum[2], r = sum[1] + sum[3];
        out[2 * i] = (int16_t)near16(l > 32767.0f ? 32767.0f : l < -32768.0f ? -32768.0f : l);
        out[2 * i + 1] = (int16_t)near16(r > 32767.0f ? 32767.0f : r < -32768.0f ? -32768.0f : r);
        g_up_phase += 2; /* two thirds of an input frame */
        if (g_up_phase >= 3) {
            g_up_phase -= 3;
            g_up_at++;
        }
    }
}

void gp_mix_fill_up(int16_t *out, int frames, int rate)
{
    if (g_still >= STILL && gp_sfx_playing() == 0 && !gp_music_heard()) /* all states are at zero */
        memset(out, 0, (size_t)frames * 2 * sizeof *out);
    else
        gp_mix_up(out, frames, gp_mix_fill, rate);
}
