/* gridcore platform: headless backend for tests. A virtual clock that only
 * gp_sleep_us moves, and scripted keys from the file in GRIDCORE_KEYS:
 * lines "MS KEYNAME down|up" (time in ms of the virtual clock, rising).
 * gp_present counts presents, rectangles and pixels (printed at close).
 * With GRIDCORE_SHOT=FILE the last presented frame is written to FILE as a
 * binary PPM at close (for comparing the picture with game pictures).
 * With GRIDCORE_FRAMES=PREFIX each presented frame from the virtual time
 * GRIDCORE_FRAMES_FROM (ms, default 0) on is written to PREFIX_MS.ppm (at
 * most 400 frames; for looking at animations frame by frame).
 * With GRIDCORE_RAW=FILE (a file or a pipe) the screen is written at 30
 * frames per second of the virtual clock as raw RGB565 (little-endian),
 * each tick the frame presented last (the comparison videos,
 * docs/research/compare.md; ffmpeg -f rawvideo -pix_fmt rgb565le). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gp.h"
#include "gp_dim.h"
#include "pr_blit.h"
#include "gp_music.h"

#define SCRIPT_MAX 8192

static const char *const k_names[] = { "up", "down", "left", "right", "space", "lctrl", "lshift", "lalt",
                                       "e", "t", "tab", "backspace", "rctrl", "return", "escape" };
#define KEY_COUNT (int)(sizeof k_names / sizeof k_names[0])

static uint64_t g_now;
static struct {
    uint64_t at;
    int code, down;
} g_script[SCRIPT_MAX];
static int g_n, g_next;
static long g_presents, g_rects, g_pixels, g_sent; /* g_sent: pixels after pr_shown_change */
static uint32_t g_hash = 2166136261u;
static const PrFrame *g_last; /* the last presented frame (GRIDCORE_SHOT) */
static uint16_t *g_screen; /* what the display holds */
static int g_screen_w, g_screen_h;
static FILE *g_raw;           /* GRIDCORE_RAW */
static uint64_t g_raw_next;   /* the virtual time of the next raw frame (us) */

/* the raw frames of the ticks up to now (with the frame presented last) */
static void raw_ticks(void)
{
    if (!g_raw || !g_last)
        return;
    while (g_raw_next <= g_now) {
        fwrite(g_screen, 2, (size_t)g_screen_w * (size_t)g_screen_h, g_raw); /* what the display holds (a tip's box is not in the frame) */
        g_raw_next += 1000000u / 30u;
    }
}

int gp_key_code(const char *name)
{
    for (int i = 0; i < KEY_COUNT; i++)
        if (strcmp(k_names[i], name) == 0)
            return 1000 + i;
    return -1;
}

const char *gp_key_name(int code) { return code >= 1000 && code < 1000 + KEY_COUNT ? k_names[code - 1000] : "?"; }

int gp_open(void)
{
    const char *raw = getenv("GRIDCORE_RAW");
    if (raw && !(g_raw = fopen(raw, "wb"))) {
        fprintf(stderr, "cannot open %s\n", raw);
        return -1;
    }
    const char *path = getenv("GRIDCORE_KEYS");
    if (!path)
        return 0;
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", path);
        return -1;
    }
    char line[128], name[32], state[8];
    unsigned long ms;
    while (g_n < SCRIPT_MAX && fgets(line, sizeof line, f))
        if (sscanf(line, "%lu %31s %7s", &ms, name, state) == 3 && gp_key_code(name) >= 0) {
            g_script[g_n].at = (uint64_t)ms * 1000u;
            g_script[g_n].code = gp_key_code(name);
            g_script[g_n++].down = strcmp(state, "down") == 0;
        }
    fclose(f);
    return 0;
}

static void write_ppm(const char *path, const PrFrame *fb)
{
    FILE *f = path && fb ? fopen(path, "wb") : NULL;
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", fb->width, fb->height);
    for (int i = 0; i < fb->width * fb->height; i++) {
        uint16_t c = fb->pixels[i];
        unsigned char rgb[3] = { (unsigned char)(((c >> 11) & 31) * 255 / 31),
                                 (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

/* What a screen shows that gets only the presented rectangles (as the
   device's): pixels that were painted but never presented are "stale". The
   count at close must be 0 (2026-11-14: a first board draw's rectangles were
   painted and not presented). */

static long stale_pixels(void)
{
    long n = 0;
    if (!g_screen || !g_last)
        return 0;
    int x0 = g_screen_w, y0 = g_screen_h, x1 = -1, y1 = -1;
    for (int i = 0; i < g_screen_w * g_screen_h; i++)
        if (g_screen[i] != g_last->pixels[i]) {
            int x = i % g_screen_w, y = i / g_screen_w;
            n++;
            x0 = x < x0 ? x : x0;
            y0 = y < y0 ? y : y0;
            x1 = x > x1 ? x : x1;
            y1 = y > y1 ? y : y1;
        }
    if (n) /* where: to find the draw that was not presented */
        printf("headless: stale pixels in x %d to %d, y %d to %d\n", x0, x1, y0, y1);
    return n;
}

static void dim_end(void);
void gp_close(void)
{
    dim_end();
    if (g_raw)
        fclose(g_raw);
    PrFrame shown = { g_screen, g_screen_w, g_screen_h }; /* what the display holds */
    write_ppm(getenv("GRIDCORE_SHOT"), g_screen ? &shown : g_last);
    printf("headless: presents %ld, rectangles %ld, pixels %ld, hash %08x, time %lu ms, stale pixels %ld, sent %ld\n", g_presents,
           g_rects, g_pixels, (unsigned)g_hash, (unsigned long)(g_now / 1000u), stale_pixels(), g_sent);
    free(g_screen);
    g_screen = NULL;
}

/* GRIDCORE_BACKLIGHT=FILE: the brightness of a pretend screen (gp_dim.h) */
static GpDim g_dim;
void gp_dim_option(int on)
{
    if (!g_dim.path[0] && getenv("GRIDCORE_BACKLIGHT"))
        gp_dim_open(&g_dim, getenv("GRIDCORE_BACKLIGHT"), NULL);
    gp_dim_set(&g_dim, on, g_now + 1);
}
static void dim_end(void)
{
    if (g_dim.times)
        printf("headless: screen dark %ld times\n", g_dim.times);
    gp_dim_close(&g_dim, g_now + 1);
}
void gp_dim_example(void) { gp_dim_show(&g_dim, g_now + 1); }
void gp_dim_awake(void) { gp_dim_press(&g_dim, g_now + 1); }
/* GRIDCORE_RUMBLE=FILE: "ms, strength, length" of each rumble */
void gp_rumble(int strength, int ms)
{
    static FILE *f;
    if (!f && getenv("GRIDCORE_RUMBLE"))
        f = fopen(getenv("GRIDCORE_RUMBLE"), "w");
    if (f)
        fprintf(f, "%lu %d %d\n", (unsigned long)(g_now / 1000u), strength, ms);
}

int gp_poll_key(int *code, int *down)
{
    gp_dim_tick(&g_dim, g_now + 1);
    if (g_next < g_n && g_script[g_next].at <= g_now) {
        *code = g_script[g_next].code;
        *down = g_script[g_next++].down;
        gp_dim_awake();
        return 1;
    }
    return 0;
}

int gp_quit_requested(void) { return 0; }

void gp_present(const PrFrame *fb, const PrRect *rects, int n)
{
    raw_ticks(); /* the ticks before this frame show the one before */
    g_last = fb;
    g_presents++;
    static int frames_written;
    const char *prefix = getenv("GRIDCORE_FRAMES"), *from = getenv("GRIDCORE_FRAMES_FROM");
    if (prefix && frames_written < 400 && g_now / 1000u >= (uint64_t)(from ? atol(from) : 0)) {
        char path[512];
        snprintf(path, sizeof path, "%s_%06lu.ppm", prefix, (unsigned long)(g_now / 1000u));
        write_ppm(path, fb);
        frames_written++;
    }
    if (!g_screen) {
        g_screen_w = fb->width;
        g_screen_h = fb->height;
        g_screen = calloc((size_t)fb->width * (size_t)fb->height, sizeof *g_screen);
    }
    /* the display gets what the device's gets (gp_sdl12.c); the count and the
       check value below are those of the caller's rectangles */
    static PrShown shown;
    PrRect part[PR_SHOWN_RECTS];
    const PrRect *ask = rects;
    int nask = n;
    if (n <= PR_SHOWN_RECTS)
        n = pr_shown_change(&shown, fb, rects, n, part), rects = part;
    else
        shown.ok = 0;
    long sent = 0;
    for (int k = 0; k < n; k++)
        sent += (long)rects[k].w * rects[k].h;
    g_sent += sent;
    static FILE *areas; /* GRIDCORE_AREAS=FILE: "ms, pixels asked for, pixels sent, the sent parts" of each frame */
    if (!areas && g_presents == 1 && getenv("GRIDCORE_AREAS"))
        areas = fopen(getenv("GRIDCORE_AREAS"), "w");
    if (areas) {
        long asked = 0;
        for (int k = 0; k < nask; k++)
            asked += (long)ask[k].w * ask[k].h;
        fprintf(areas, "%lu %ld %ld", (unsigned long)(g_now / 1000u), asked, sent);
        for (int k = 0; k < n; k++)
            fprintf(areas, " %d,%d,%dx%d", rects[k].x, rects[k].y, rects[k].w, rects[k].h);
        fputc('\n', areas);
    }
    for (int k = 0; k < n && g_screen; k++)
        for (int y = rects[k].y < 0 ? 0 : rects[k].y; y < rects[k].y + rects[k].h && y < g_screen_h; y++)
            for (int x = rects[k].x < 0 ? 0 : rects[k].x; x < rects[k].x + rects[k].w && x < g_screen_w; x++)
                g_screen[y * g_screen_w + x] = fb->pixels[y * fb->width + x];
    rects = ask, n = nask;
    static int nohash = -1;
    if (nohash < 0)
        nohash = getenv("GRIDCORE_NO_HASH") != NULL;
    for (int k = 0; k < n; k++) {
        g_rects++;
        g_pixels += (long)rects[k].w * rects[k].h;
        if (nohash) /* a measurement of the program's own time */
            continue;
        for (int y = rects[k].y; y < rects[k].y + rects[k].h; y++)
            for (int x = rects[k].x; x < rects[k].x + rects[k].w; x++)
                g_hash = (g_hash ^ fb->pixels[y * fb->width + x]) * 16777619u;
    }
}

uint64_t gp_now_us(void) { return g_now; }
void gp_virtual_clock(int on) { (void)on; }
/* GRIDCORE_STILLS=PREFIX with GRIDCORE_STILLS_AT="MS MS ...": the picture on
   the screen at each of these times (rising), as PREFIX_MS.565 (raw RGB565).
   For the still picture audit. */
static void stills(void)
{
    static const char *at;
    static int started;
    const char *prefix = getenv("GRIDCORE_STILLS");
    if (!started) {
        started = 1;
        at = getenv("GRIDCORE_STILLS_AT");
    }
    while (prefix && at && *at && g_last) {
        char *end;
        unsigned long ms = strtoul(at, &end, 10);
        if (end == at || g_now / 1000u < ms)
            return;
        at = end;
        char path[512];
        snprintf(path, sizeof path, "%s_%07lu.565", prefix, ms);
        FILE *f = fopen(path, "wb");
        if (!f)
            return;
        fwrite(g_screen ? g_screen : g_last->pixels, 2, (size_t)g_last->width * (size_t)g_last->height, f); /* as presented */
        fclose(f);
    }
}

void gp_sleep_us(uint64_t us)
{
    g_now += us;
    stills();
    raw_ticks();
}
int gp_wait_press(uint64_t us)
{
    static int blind = -1; /* GRIDCORE_NO_WAKE: a device whose input cannot be watched */
    if (blind < 0)
        blind = getenv("GRIDCORE_NO_WAKE") != NULL;
    int came = !blind && g_next < g_n && g_script[g_next].at < g_now + us;
    if (blind && us > 33333u)
        us = 33333u;
    if (came)
        us = g_script[g_next].at > g_now ? g_script[g_next].at - g_now : 0;
    gp_sleep_us(us ? us : 1);
    return came;
}
long gp_resident_kb(void) { return -1; }
long gp_cpu_ms(void) { return -1; }
int gp_battery_percent(void)
{
    const char *e = getenv("GRIDCORE_BATTERY");
    int v = e ? atoi(e) : -1;
    return v >= 0 && v <= 100 ? v : -1;
}

uint8_t *gp_read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *d = n > 0 ? malloc((size_t)n) : NULL;
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) {
        free(d);
        d = NULL;
    }
    fclose(f);
    if (d)
        *size = (size_t)n;
    return d;
}

/* ---- audio: the stream is opened (a test of the file) and nothing plays ---- */

/* no audio thread: effects are started and counted (gp_sfx.h), not heard */
int gp_audio_sfx(int rate)
{
    (void)rate;
    return 0;
}
void gp_audio_lock(int on) { (void)on; }

int gp_audio_music(const char *path)
{
    return gp_music_open(path);
}

void gp_audio_stop(void)
{
    gp_music_close();
}

const uint8_t *gp_map_file(const char *path, size_t *size) { return gp_read_file(path, size); }
void gp_unmap_file(const uint8_t *data, size_t size)
{
    (void)size;
    free((void *)data);
}
