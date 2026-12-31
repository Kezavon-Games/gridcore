/* The weather over a battle (present/pr_weather.c). */
#include "pr_weather.h"
#include "../test.h"

#include <string.h>

static uint16_t g_px[640 * 480], g_clean[640 * 480], g_screen[640 * 480], g_cover[640 * 480];
static PrWeather g_w;
static PrRect g_out[2 * PR_WEATHER_DROPS];
static PrFrame g_fb = { g_px, 640, 480 };

static void ground(void)
{
    for (int i = 0; i < 640 * 480; i++)
        g_px[i] = g_clean[i] = (uint16_t)((unsigned)i * 2654435761u >> 21);
    memcpy(g_screen, g_px, sizeof g_px);
    memset(&g_w, 0, sizeof g_w);
    g_w.step_x = 32, g_w.step_y = 24;
}

static int step(int kind, int strength, uint32_t ms)
{
    g_w.kind = kind, g_w.strength = strength;
    int n = pr_weather_draw(&g_w, &g_fb, ms, 368, 48, 8, 8, g_out, 2 * PR_WEATHER_DROPS);
    for (int k = 0; k < n; k++) { /* the display gets only these */
        const PrRect r = g_out[k];
        CHECK(r.x >= 0 && r.y >= 0 && r.w > 0 && r.h > 0 && r.x + r.w <= 640 && r.y + r.h <= 480);
        for (int y = r.y; y < r.y + r.h; y++)
            memcpy(&g_screen[y * 640 + r.x], &g_px[y * 640 + r.x], (size_t)r.w * 2);
    }
    CHECK_EQ(memcmp(g_screen, g_px, sizeof g_px), 0);
    return n;
}

TEST(display_and_clean_picture)
{
    for (int kind = PR_WEATHER_RAIN; kind <= PR_WEATHER_SNOW; kind++) {
        ground();
        for (int k = 0; k < 60; k++) {
            step(kind, kind + 2, 10000u + (uint32_t)k * 33u);
            CHECK(g_w.nrect > 40 && g_w.nrect < PR_WEATHER_DROPS && g_w.npix < PR_WEATHER_PIXELS);
            CHECK(memcmp(g_px, g_clean, sizeof g_px) != 0);
            pr_weather_undo(&g_w, &g_fb);
            CHECK_EQ(memcmp(g_px, g_clean, sizeof g_px), 0);
        }
        CHECK(step(PR_WEATHER_NONE, 0, 12345) > 0); /* it stops: the last drops go */
        CHECK_EQ(memcmp(g_screen, g_clean, sizeof g_px), 0);
        CHECK_EQ(step(PR_WEATHER_NONE, 0, 12378), 0);
    }
}

TEST(same_time_same_picture)
{
    ground();
    CHECK(step(PR_WEATHER_SNOW, 5, 66 * 200) > 0);
    static uint16_t one[640 * 480];
    memcpy(one, g_px, sizeof one);
    pr_weather_undo(&g_w, &g_fb);
    CHECK_EQ(step(PR_WEATHER_SNOW, 5, 66 * 200 + 33), 0); /* the flakes move each 66 ms */
    CHECK_EQ(memcmp(one, g_px, sizeof one), 0);
    pr_weather_undo(&g_w, &g_fb);
}

TEST(not_over_the_interface)
{
    ground();
    memset(g_cover, 0xFF, sizeof g_cover);
    for (int y = 0; y < 480; y++)
        for (int x = 0; x < 300; x++)
            g_cover[y * 640 + x] = 1;
    g_w.cover = g_cover, g_w.key = 0xFFFF;
    g_w.hole = (PrRect){ 400, 100, 100, 100 };
    for (int k = 0; k < 40; k++) {
        step(PR_WEATHER_RAIN, 3, 10000u + (uint32_t)k * 33u);
        for (int i = 0; i < g_w.npix; i++) {
            int x = g_w.under[i].at % 640, y = g_w.under[i].at / 640;
            CHECK(x >= 300 && !(x >= 400 && x < 500 && y >= 100 && y < 200));
        }
        pr_weather_undo(&g_w, &g_fb);
    }
}

int main(void)
{
    RUN(display_and_clean_picture);
    RUN(same_time_same_picture);
    RUN(not_over_the_interface);
    return test_report();
}
