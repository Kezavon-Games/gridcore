/* gridcore platform: OnionOS SDL 1.2 backend (the device; decision in
 * docs/research/device.md). Video setup as in spike 0.5 (OnionOS's own apps):
 * 640 x 480, 32 bpp, SDL_HWSURFACE. The panel shows this surface turned by
 * 180 degrees (measured on the device, 2026-10-22), so each changed rectangle
 * is turned and converted to 32 bpp in one pass, then updated. */
#define _GNU_SOURCE /* RTLD_NEXT */
#include <SDL/SDL.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "gp.h"
#include "gp_page.h"
#include "gp_dim.h"
#include "gp_motor.h"
#include "gp_wake.h"
#include "pr_blit.h"
#include "gp_mix.h"
#include "gp_music.h"
#include "gp_sfx.h"
#include "gp_keys_sdl.h"

static SDL_Surface *g_video;
static int g_quit;
static GpPage g_page;
static int g_fb = -1;
static GpWake g_wake = { -1, 0 };
static GpDim g_dim;
static int g_ending, g_left_out; /* mode calls left out at the end */

/* SDL's end sets the video mode that is already set and puts the console back to
   text: both show for a moment (a flash of static between two programs of
   run.sh). SDL calls ioctl through the program's own symbol, so the two are left
   out here; every other call goes on (also to libpadsp, the sound's library) */
int ioctl(int fd, unsigned long req, ...)
{
    static int (*next)(int, unsigned long, ...);
    va_list ap;
    va_start(ap, req);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    if (!next) {
        void *f = dlsym(RTLD_NEXT, "ioctl");
        memcpy(&next, &f, sizeof next);
        if (!next)
            return -1;
    }
    if (g_ending && req == FBIOPUT_VSCREENINFO && arg) {
        const struct fb_var_screeninfo *want = arg;
        struct fb_var_screeninfo now;
        if (next(fd, FBIOGET_VSCREENINFO, &now) == 0 && now.xres == want->xres && now.yres == want->yres &&
            now.xres_virtual == want->xres_virtual && now.yres_virtual == want->yres_virtual &&
            now.bits_per_pixel == want->bits_per_pixel) {
            g_left_out++;
            return 0;
        }
    }
    if (g_ending && req == KDSETMODE && (long)arg == KD_TEXT) {
        g_left_out++;
        return 0;
    }
    return next(fd, req, arg);
}

static int page_pan(void *ctx, int page)
{
    (void)ctx;
    struct fb_var_screeninfo v;
    if (ioctl(g_fb, FBIOGET_VSCREENINFO, &v) != 0)
        return -1;
    v.xoffset = 0;
    v.yoffset = (uint32_t)page * 480u;
    return ioctl(g_fb, FBIOPAN_DISPLAY, &v);
}
static void page_wait(void *ctx, uint64_t until)
{
    (void)ctx;
    uint64_t t = gp_now_us();
    if (t < until)
        gp_sleep_us(until - t);
}
static uint64_t page_now(void *ctx)
{
    (void)ctx;
    return gp_now_us();
}

/* two pages (the system sets 640 x 960 or more before a game); else one, as before */
static void pages_open(void)
{
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    const SDL_PixelFormat *pf = g_video->format;
    memset(&g_page, 0, sizeof g_page);
    g_fb = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (g_fb < 0 || ioctl(g_fb, FBIOGET_VSCREENINFO, &v) != 0 || ioctl(g_fb, FBIOGET_FSCREENINFO, &f) != 0) {
        printf("display: no /dev/fb0\n");
        return;
    }
    int fits = v.xres == 640 && v.yres == 480 && v.yres_virtual >= 960 && v.bits_per_pixel == 32 &&
               f.line_length == g_video->pitch && f.smem_len >= 2u * 480u * f.line_length &&
               (g_video->flags & SDL_HWSURFACE) /* the page itself; its lock waits for SDL's own blits: none here */ &&
               g_video->offset == 0 && pf->Rshift == 16 &&
               pf->Gshift == 8 && pf->Bshift == 0;
    printf("display: %ux%u virtual %ux%u bpp %u pitch %u (%d) offset %u memory %u flags %x: %s\n", v.xres, v.yres, v.xres_virtual,
           v.yres_virtual, v.bits_per_pixel, f.line_length, (int)g_video->pitch, v.yoffset, f.smem_len, (unsigned)g_video->flags,
           getenv("GRIDCORE_ONE_PAGE") ? "one page (asked)" : fits ? "two pages" : "one page");
    if (!fits || getenv("GRIDCORE_ONE_PAGE"))
        return;
    g_page = (GpPage){ .mem = g_video->pixels, .pitch = g_video->pitch, .on = 1,
                       .pan = page_pan, .wait = page_wait, .now = page_now };
    if (v.yoffset != 0) { /* another page is shown: page 0 gets its picture first */
        size_t size = 480u * (size_t)f.line_length, at = v.yoffset * (size_t)f.line_length;
        if (at >= size && at + size <= f.smem_len)
            memcpy(g_page.mem, g_page.mem + at, size);
        if (page_pan(NULL, 0) != 0)
            memset(&g_page, 0, sizeof g_page);
    }
}

int gp_open(void)
{
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return -1;
    }
    SDL_ShowCursor(SDL_DISABLE);
    g_video = SDL_SetVideoMode(640, 480, 32, SDL_HWSURFACE);
    if (!g_video) {
        fprintf(stderr, "SDL_SetVideoMode: %s\n", SDL_GetError());
        return -1;
    }
    g_ending = 0;
    pages_open();
    gp_wake_open(&g_wake, getenv("GRIDCORE_NO_WAKE") ? NULL : "/dev/input/event0"); /* the buttons (RedOnion's keymon reads the same) */
    /* the backlight and the motor of the Miyoo (the system's runtime.sh and rumble.h use the same files) */
    const char *light = getenv("GRIDCORE_BACKLIGHT"), *line = getenv("GRIDCORE_MOTOR");
    int dim = g_dim.on; /* the option can be read before */
    gp_dim_open(&g_dim, light ? light : "/sys/class/pwm/pwmchip0/pwm0/duty_cycle", "/tmp/gridcore_dim");
    gp_dim_option(dim);
    if (gp_motor_open(line ? line : "/sys/class/gpio/gpio48", 0) != 0)
        printf("motor: none\n");
    return 0;
}

void gp_close(void)
{
    gp_audio_stop(); /* its log line (the menus' run too) */
    if (g_page.mem)
        gp_page_end(&g_page);
    g_ending = 1;
    printf("input: %s\n", g_wake.fd < 0 ? "no device to wait on" : g_wake.seen ? "a press ends a wait" : "no event came");
    gp_wake_close(&g_wake);
    long runs, on_ms;
    gp_motor_close();
    gp_motor_stats(&runs, &on_ms);
    gp_dim_close(&g_dim, gp_now_us());
    printf("motor: %ld rumbles, on for %ld ms; screen dark %ld times, %lu s\n", runs, on_ms, g_dim.times, (unsigned long)(g_dim.dark_us / 1000000u));
    SDL_Quit();
    if (g_fb >= 0) {
        printf("display: %ld pans, %ld direct, second page %s, %d mode calls left out\n", g_page.pans, g_page.direct,
               g_page.on ? "on" : "off", g_left_out);
        close(g_fb);
        g_fb = -1;
    }
    memset(&g_page, 0, sizeof g_page);
}

int gp_wait_press(uint64_t us) { return gp_wake_wait(&g_wake, us); }
void gp_dim_option(int on) { gp_dim_set(&g_dim, on, gp_now_us()); }
void gp_dim_example(void) { gp_dim_show(&g_dim, gp_now_us()); }
void gp_dim_awake(void) { gp_dim_press(&g_dim, gp_now_us()); }
void gp_rumble(int strength, int ms) { gp_motor_run(strength, ms); }

int gp_poll_key(int *code, int *down)
{
    if (gp_wake_drain(&g_wake)) /* before SDL reads: nothing gets lost between the two */
        gp_dim_awake(); /* the volume keys and Power too */
    gp_dim_tick(&g_dim, gp_now_us());
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT)
            g_quit = 1;
        else if (ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP) {
            *code = (int)ev.key.keysym.sym;
            *down = ev.type == SDL_KEYDOWN;
            gp_dim_awake();
            return 1;
        }
    }
    return 0;
}

int gp_quit_requested(void) { return g_quit; }

void gp_present(const PrFrame *fb, const PrRect *rects, int n)
{
    static PrShown shown;
    PrRect part[PR_SHOWN_RECTS];
    if (n <= PR_SHOWN_RECTS) {
        n = pr_shown_change(&shown, fb, rects, n, part);
        rects = part;
        if (n == 0)
            return;
    } else
        shown.ok = 0;
    if (g_page.mem && fb->width == 640 && fb->height == 480) {
        gp_page_present(&g_page, fb, rects, n);
        return;
    }
    if (SDL_MUSTLOCK(g_video) && SDL_LockSurface(g_video) != 0)
        return;
    const SDL_PixelFormat *f = g_video->format;
    /* 0x00RRGGBB, the device's format: 8 pixels at once (pr_blit.c) */
    int plain = f->Rshift == 16 && f->Gshift == 8 && f->Bshift == 0 && !f->Rloss && !f->Gloss && !f->Bloss;
    SDL_Rect up[16];
    int nu = 0;
    for (int k = 0; k < n; k++) {
        const PrRect r = rects[k];
        for (int y = r.y; y < r.y + r.h; y++) {
            const uint16_t *src = fb->pixels + (size_t)y * fb->width;
            uint32_t *dst = (uint32_t *)((uint8_t *)g_video->pixels + (size_t)(fb->height - 1 - y) * g_video->pitch);
            if (plain) {
                pr_row_xrgb_turned(dst + fb->width - r.x - r.w, src + r.x, r.w);
                continue;
            }
            for (int x = r.x; x < r.x + r.w; x++) {
                uint32_t c = src[x];
                uint32_t rr = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
                rr = (rr << 3) | (rr >> 2), g = (g << 2) | (g >> 4), b = (b << 3) | (b >> 2);
                dst[fb->width - 1 - x] = (rr >> f->Rloss << f->Rshift) | (g >> f->Gloss << f->Gshift) |
                                         (b >> f->Bloss << f->Bshift);
            }
        }
        if (nu < 16)
            up[nu++] = (SDL_Rect){ (Sint16)(fb->width - r.x - r.w), (Sint16)(fb->height - r.y - r.h), (Uint16)r.w,
                                   (Uint16)r.h };
    }
    if (SDL_MUSTLOCK(g_video))
        SDL_UnlockSurface(g_video);
    if (n <= 16)
        SDL_UpdateRects(g_video, nu, up);
    else { /* many small ones (the weather's drops): the area round them, one call */
        int x0 = fb->width, y0 = fb->height, x1 = 0, y1 = 0;
        for (int k = 0; k < n; k++) {
            const PrRect r = rects[k];
            x0 = r.x < x0 ? r.x : x0, y0 = r.y < y0 ? r.y : y0;
            x1 = r.x + r.w > x1 ? r.x + r.w : x1, y1 = r.y + r.h > y1 ? r.y + r.h : y1;
        }
        if (x1 > x0 && y1 > y0)
            SDL_UpdateRect(g_video, fb->width - x1, fb->height - y1, (Uint32)(x1 - x0), (Uint32)(y1 - y0));
    }
}

/* ---- audio (G7 step 6c): music from gp_music.c in SDL's audio thread ---- */

static int g_audio_open, g_audio_rate;

/* the music (or silence), then the sound effects over it (gp_sfx.h) */
/* how fast the device takes the samples (the driver's log says 48000 whatever
   was asked): printed at the end */
static volatile uint32_t g_taken;
static uint64_t g_taken_t0;
static volatile uint32_t g_fill_sum, g_fill_max, g_fill_slow; /* the longest fill, and how many took over 15 ms (the sound can break) */
static int g_dev_rate; /* asked from the device */
static void audio_fill(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    uint64_t t = gp_now_us();
    g_taken += (uint32_t)len / 4u;
    if (g_dev_rate != g_audio_rate)
        gp_mix_fill_up((int16_t *)stream, len / 4, g_audio_rate);
    else
        gp_mix_fill((int16_t *)stream, len / 4, g_audio_rate);
    uint32_t us = (uint32_t)(gp_now_us() - t);
    g_fill_sum += us; /* over 71 minutes: from 0 again */
    if (us > g_fill_max)
        g_fill_max = us;
    g_fill_slow += us > 15000u;
}

static int open_audio(int rate)
{
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL audio: %s\n", SDL_GetError());
        return -1;
    }
    SDL_AudioSpec want;
    memset(&want, 0, sizeof want);
    /* 48000: the audio server passes it on as it is (gp_mix.h) */
    g_dev_rate = rate == 32000 ? 48000 : rate;
    want.freq = g_dev_rate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 2048;
    want.callback = audio_fill;
    g_audio_rate = rate; /* before the thread starts */
    if (SDL_OpenAudio(&want, NULL) != 0) { /* NULL: SDL converts to the device */
        fprintf(stderr, "SDL_OpenAudio: %s\n", SDL_GetError());
        return -1;
    }
    g_audio_open = 1;
    g_taken = g_fill_sum = g_fill_max = g_fill_slow = 0;
    g_taken_t0 = gp_now_us();
    SDL_PauseAudio(0);
    return 0;
}

int gp_audio_music(const char *path)
{
    gp_audio_stop();
    if (gp_music_open(path) != 0)
        return -1;
    if (open_audio(gp_music_rate()) != 0) {
        gp_music_close();
        return -1;
    }
    return 0;
}

int gp_audio_sfx(int rate)
{
    return g_audio_open ? 0 : open_audio(rate);
}

void gp_audio_lock(int on)
{
    if (!g_audio_open)
        return;
    if (on)
        SDL_LockAudio();
    else
        SDL_UnlockAudio();
}

void gp_audio_stop(void)
{
    if (g_audio_open) {
        SDL_PauseAudio(1);
        double sec = (double)(gp_now_us() - g_taken_t0) / 1e6;
        if (sec > 5.0)
            printf("audio: %u frames in %.1f s, %.0f a second (asked %d); fills %.1f %% of the time, the longest %.1f ms, %u over 15 ms\n", (unsigned)g_taken,
                   sec, g_taken / sec, g_dev_rate, (double)g_fill_sum / 1e4 / sec, (double)g_fill_max / 1000.0, (unsigned)g_fill_slow);
        SDL_CloseAudio();
        g_audio_open = 0;
    }
    gp_music_close();
}
