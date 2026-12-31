/* The weather over a whole battle (pr_weather.h). */
#include "pr_weather.h"

#include <string.h>

static uint32_t hash(uint32_t a, uint32_t b)
{
    uint32_t h = (a + 0x9E3779B9u) * 2654435761u ^ b * 0x85EBCA6Bu;
    h = (h ^ h >> 15) * 2246822519u;
    h = (h ^ h >> 13) * 3266489917u;
    return h ^ h >> 16;
}

static uint16_t mix565(uint16_t s, uint16_t d, unsigned a) /* a: 0 to 15 */
{
    uint32_t sr = s >> 11, sg = s >> 5 & 63u, sb = s & 31u, dr = d >> 11, dg = d >> 5 & 63u, db = d & 31u;
    return (uint16_t)((sr * a + dr * (15 - a)) / 15 << 11 | (sg * a + dg * (15 - a)) / 15 << 5 | (sb * a + db * (15 - a)) / 15);
}

static void put(PrWeather *w, PrFrame *fb, int x, int y, uint16_t col, unsigned a)
{
    if (x < 0 || y < 0 || x >= fb->width || y >= fb->height || w->npix >= PR_WEATHER_PIXELS)
        return;
    int32_t at = y * fb->width + x;
    if ((w->cover && w->cover[at] != w->key) ||
        (x >= w->hole.x && x < w->hole.x + w->hole.w && y >= w->hole.y && y < w->hole.y + w->hole.h))
        return;
    w->under[w->npix].at = at;
    w->under[w->npix++].px = fb->pixels[at];
    fb->pixels[at] = mix565(col, fb->pixels[at], a);
}

/* the drop's rectangle, if it drew a pixel (NPIX: the count before it) */
static void drew(PrWeather *w, const PrFrame *fb, int npix, int x, int y, int rw, int rh)
{
    if (w->npix == npix || w->nrect >= PR_WEATHER_DROPS)
        return;
    int x1 = x + rw < fb->width ? x + rw : fb->width, y1 = y + rh < fb->height ? y + rh : fb->height;
    x = x < 0 ? 0 : x, y = y < 0 ? 0 : y;
    w->rect[w->nrect++] = (PrRect){ x, y, x1 - x, y1 - y };
}

/* one tile's rain: the drop model of draw_rain (pr_board.c), a drop each
   582 / strength ms: 0.55 of them in the air for each point of strength */
static void rain(PrWeather *w, PrFrame *fb, uint32_t ms, int tile, int ax, int ay)
{
    static const struct { int8_t pic, x, y, strong; } SPLASH[] = {
        { 0, 0, 0, 1 }, { 0, 0, 1, 1 }, { 0, 0, 2, 1 }, { 0, -1, 1, 0 }, { 0, 1, 1, 0 }, { 0, 1, 2, 0 }, { 0, -1, 3, 0 },
        { 1, 0, 0, 1 }, { 1, -1, 1, 1 }, { 1, 1, 1, 1 }, { 1, -2, 2, 0 }, { 1, 2, 3, 1 }, { 1, 3, 2, 0 }, { 1, -3, 3, 0 }, { 1, 1, 3, 0 },
        { 2, -3, 2, 0 }, { 2, 3, 1, 0 }, { 2, 4, 3, 0 }, { 2, -1, 0, 0 },
    };
    static const uint8_t AL[16] = { 1, 1, 1, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 5 };
    uint32_t step = 582u / (uint32_t)w->strength, t0 = ms + hash(w->seed, (uint32_t)tile) % step;
    for (uint32_t i = t0 / step, k = 0; k * step < PR_BOARD_RAIN_OUT_MS + step && k <= i; k++) {
        uint32_t n = i - k, h = hash(w->seed + (uint32_t)tile * 64u, n), t = t0 - n * step;
        if (t >= PR_BOARD_RAIN_OUT_MS)
            break;
        int u = (int)(h & 255u), v = (int)(h >> 8 & 255u), was = w->npix;
        int px = ax + (u - v) * w->step_x / 256, py = ay + (u + v) * w->step_y / 256;
        unsigned al = AL[h >> 16 & 15u];
        uint16_t col = 0xFFFFu;
        if (w->kind == PR_WEATHER_ACID && (h >> 28 & 3u) == 0) /* 1 in 4 is green */
            col = 0x87EFu, al++;
        if (t < PR_BOARD_RAIN_FALL_MS) {
            int up = PR_BOARD_RAIN_H * w->step_y / 21, y1 = py - up + (int)t * up / PR_BOARD_RAIN_FALL_MS;
            for (int y = y1 - 8; y <= y1; y++)
                put(w, fb, px, y, col, al);
            drew(w, fb, was, px, y1 - 8, 1, 9);
        } else if ((h >> 24 & 3u) == 0) {
            int pic = (int)(t - PR_BOARD_RAIN_FALL_MS) / PR_BOARD_RAIN_SPLASH_MS, flip = h >> 26 & 1u ? -1 : 1;
            for (size_t s = 0; s < sizeof SPLASH / sizeof SPLASH[0]; s++)
                if (SPLASH[s].pic == pic)
                    put(w, fb, px + flip * SPLASH[s].x, py - SPLASH[s].y, col, SPLASH[s].strong ? 9 : 5);
            drew(w, fb, was, px - 4, py - 3, 9, 4);
        }
    }
}

/* the heights are the game's at its size (a tile 56 x 42) and grow with ours */
/* one tile's snow (four clips, 2026-12-24): 9 flakes in the air at strength 5,
   each from 61 pixels up at 20 to 55 a second, stronger over its first 25
   pixels; 45 of 100 are 2 x 2 pixels, 32 two pixels, 23 one */
static void snow(PrWeather *w, PrFrame *fb, uint32_t ms, int tile, int ax, int ay)
{
    static const int8_t SWAY[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    int n = 4 + w->strength;
    for (int k = 0; k < n; k++) {
        uint32_t f = hash(w->seed + (uint32_t)tile * 64u, (uint32_t)k), life = PR_WEATHER_SNOW_H * 1000u / (20u + f % 36u);
        uint32_t t0 = ms + (f >> 8) % life, i = t0 / life, t = t0 % life;
        if (i == 0) /* the first ones come one after the other */
            continue;
        uint32_t h = hash(f, i), size = (h >> 22 & 1023u) * 100u >> 10;
        int u = (int)(h & 255u), v = (int)(h >> 8 & 255u), was = w->npix, up = PR_WEATHER_SNOW_H * w->step_y / 21, down = (int)(t * (uint32_t)up / life);
        int px = ax + (u - v) * w->step_x / 256 + SWAY[(t / 250u + (h >> 19)) & 7u];
        int py = ay + (u + v) * w->step_y / 256 - up + down;
        int wide = size < 45 || (size < 77 && (h & 1u)) ? 2 : 1, high = size < 45 || (size < 77 && !(h & 1u)) ? 2 : 1;
        int a = (5 + (int)((h >> 16 & 7u) * 10u / 7u)) * (down < 25 ? down : 25) / 25;
        for (int dy = 0; dy < high && a > 0; dy++)
            for (int dx = 0; dx < wide; dx++)
                put(w, fb, px + dx, py + dy, 0xFFFFu, (unsigned)a);
        drew(w, fb, was, px, py, wide, high);
    }
}

uint32_t pr_weather_time(const PrWeather *w, uint32_t ms)
{
    return w->kind == PR_WEATHER_SNOW ? ms / PR_WEATHER_SNOW_STEP_MS * PR_WEATHER_SNOW_STEP_MS : ms;
}

int pr_weather_draw(PrWeather *w, PrFrame *fb, uint32_t ms, int ox, int oy, int width, int height, PrRect *out, int cap)
{
    int on = w->kind != PR_WEATHER_NONE && w->strength > 0, n = 0;
    ms = pr_weather_time(w, ms);
    int moved = w->any != on || (on && ms != w->at);
    if (moved)
        for (int k = 0; k < w->nrect && n < cap; k++)
            out[n++] = w->rect[k];
    w->nrect = w->npix = 0;
    w->any = on;
    w->at = ms;
    for (int y = 0; on && y < height; y++)
        for (int x = 0; x < width; x++) {
            int ax = ox + w->step_x * (x - y), ay = oy + w->step_y * (x + y);
            (w->kind == PR_WEATHER_SNOW ? snow : rain)(w, fb, ms, y * GC_BOARD_MAX + x + 1, ax, ay);
        }
    if (moved)
        for (int k = 0; k < w->nrect && n < cap; k++)
            out[n++] = w->rect[k];
    return n;
}

void pr_weather_undo(PrWeather *w, PrFrame *fb)
{
    while (w->npix > 0) {
        w->npix--;
        fb->pixels[w->under[w->npix].at] = w->under[w->npix].px;
    }
}
