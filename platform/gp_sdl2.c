#include <string.h>
/* gridcore platform: SDL2 backend: a window on the PC, the whole screen on
 * 64-bit handhelds (session 89; the Miyoo keeps SDL 1.2, spike 0.5).
 *
 * The start script of a handheld sets GRIDCORE_FULLSCREEN=1 and names the files
 * of its device: GRIDCORE_BACKLIGHT, GRIDCORE_MOTOR ("auto": look for it),
 * GRIDCORE_BATTERY_FILE. A gamepad gives the keys of the default key map. The
 * window is gridcore_screen's when that runs (gp_share.h), else our own. */
#include <SDL.h>

#include "gp.h"
#include "gp_dim.h"
#include "gp_evdev.h"
#include "gp_mix.h"
#include "gp_motor.h"
#include "gp_music.h"
#include "gp_sfx.h"
#include "gp_share.h"
#include "gp_wake.h"
#include "gp_window.h"
#include "pr_blit.h"
#include "gp_keys_sdl.h"

static GpShare g_share; /* the window of gridcore_screen */
static int g_quit;
static GpDim g_dim;
static GpWake g_wake = { -1, 0 };
static PrShown g_shown;

/* ---- the gamepad ---- */

/* its button to the key of the same button in gp_default_keymap: A, B, X and Y
   by the letters, as the system's button table names them */
static const struct {
    int pad, key;
} k_pad[] = {
    { SDL_CONTROLLER_BUTTON_A, SDLK_SPACE }, { SDL_CONTROLLER_BUTTON_B, SDLK_LCTRL },
    { SDL_CONTROLLER_BUTTON_X, SDLK_LSHIFT }, { SDL_CONTROLLER_BUTTON_Y, SDLK_LALT },
    { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDLK_e }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDLK_t },
    { SDL_CONTROLLER_BUTTON_BACK, SDLK_RCTRL }, { SDL_CONTROLLER_BUTTON_START, SDLK_RETURN },
    { SDL_CONTROLLER_BUTTON_GUIDE, SDLK_ESCAPE },
    { SDL_CONTROLLER_BUTTON_DPAD_UP, SDLK_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDLK_DOWN },
    { SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDLK_LEFT }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDLK_RIGHT },
};
/* L2, R2 and the left stick are axes: each side is a key */
static const struct {
    int axis, side, key;
} k_axis[] = {
    { SDL_CONTROLLER_AXIS_TRIGGERLEFT, 1, SDLK_TAB }, { SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 1, SDLK_BACKSPACE },
    { SDL_CONTROLLER_AXIS_LEFTX, -1, SDLK_LEFT }, { SDL_CONTROLLER_AXIS_LEFTX, 1, SDLK_RIGHT },
    { SDL_CONTROLLER_AXIS_LEFTY, -1, SDLK_UP }, { SDL_CONTROLLER_AXIS_LEFTY, 1, SDLK_DOWN },
};
#define AXIS_KEYS ((int)(sizeof k_axis / sizeof k_axis[0]))
#define AXIS_ON 18000 /* over the half: a trigger that reports its middle at first is not held */
#define AXIS_OFF 11000 /* lower than on: no flicker between the two */

static uint8_t g_axis_held[AXIS_KEYS];
static int g_guide; /* the Menu button is held */
static int g_axis_value[SDL_CONTROLLER_AXIS_MAX];

static int pad_key(const SDL_Event *ev, int *code, int *down)
{
    if (ev->type == SDL_CONTROLLERDEVICEADDED) {
        SDL_GameController *c = SDL_GameControllerOpen(ev->cdevice.which);
        SDL_Log("gamepad: %s", c ? SDL_GameControllerName(c) : SDL_GetError());
        return 0;
    }
    if (ev->type == SDL_CONTROLLERAXISMOTION && ev->caxis.axis < SDL_CONTROLLER_AXIS_MAX)
        g_axis_value[ev->caxis.axis] = ev->caxis.value;
    if (ev->type != SDL_CONTROLLERBUTTONDOWN && ev->type != SDL_CONTROLLERBUTTONUP)
        return 0;
    for (size_t i = 0; i < sizeof k_pad / sizeof k_pad[0]; i++)
        if (k_pad[i].pad == ev->cbutton.button) {
            *code = k_pad[i].key;
            *down = ev->type == SDL_CONTROLLERBUTTONDOWN;
            if (ev->cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE)
                g_guide = *down;
            return 1;
        }
    return 0;
}

/* one change of an axis' key; a stick can go from one side to the other: two calls */
static int axis_key(int *code, int *down)
{
    for (int i = 0; i < AXIS_KEYS; i++) {
        int v = g_axis_value[k_axis[i].axis] * k_axis[i].side;
        int on = v > (g_axis_held[i] ? AXIS_OFF : AXIS_ON);
        if (on != g_axis_held[i]) {
            g_axis_held[i] = (uint8_t)on;
            *code = k_axis[i].key;
            *down = on;
            return 1;
        }
    }
    return 0;
}

int gp_open(void)
{
    int full = SDL_getenv("GRIDCORE_FULLSCREEN") != NULL;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); /* also before the window has the focus */
    if (gp_share_join(&g_share, SDL_getenv(GP_SHARE_ENV)) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_EVENTS) != 0)
            SDL_Log("SDL_Init: %s", SDL_GetError());
    } else if (gp_window_open() != 0)
        return -1;
    memset(&g_shown, 0, sizeof g_shown);
    memset(g_axis_held, 0, sizeof g_axis_held);
    memset(g_axis_value, 0, sizeof g_axis_value);
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) /* the keyboard stays */
        SDL_Log("gamepad: %s", SDL_GetError());
    char pad[40], line[40];
    int found = full && !SDL_getenv("GRIDCORE_NO_WAKE") && gp_evdev_find(GP_EVDEV_PAD, pad, sizeof pad) == 0;
    gp_wake_open(&g_wake, found ? pad : NULL);
    /* the files of a device, from its start script; a PC has none */
    const char *motor = SDL_getenv("GRIDCORE_MOTOR");
    if (motor && strcmp(motor, "auto") == 0)
        motor = gp_evdev_find(GP_EVDEV_MOTOR, line, sizeof line) == 0 ? line : NULL;
    int dim = g_dim.on;
    gp_dim_open(&g_dim, SDL_getenv("GRIDCORE_BACKLIGHT"), "/tmp/gridcore_dim");
    gp_dim_option(dim);
    int m = gp_motor_open(motor, 1);
    if (full)
        SDL_Log("motor: %s, buttons: %s", m == 0 ? motor : "none", found ? pad : "none");
    return 0;
}

void gp_close(void)
{
    long runs, on_ms;
    gp_motor_close();
    gp_motor_stats(&runs, &on_ms);
    gp_dim_close(&g_dim, gp_now_us());
    if (SDL_getenv("GRIDCORE_FULLSCREEN"))
        SDL_Log("input: %s; motor: %ld rumbles, %ld ms; screen dark %ld times, %lu s",
                g_wake.fd < 0 ? "no device to wait on" : g_wake.seen ? "a press ends a wait" : "no event came", runs, on_ms,
                g_dim.times, (unsigned long)(g_dim.dark_us / 1000000u));
    gp_wake_close(&g_wake);
    gp_share_close(&g_share);
    gp_window_close();
    SDL_Quit();
}

int gp_wait_press(uint64_t us)
{
    if (g_guide && us > GP_WAKE_BLIND_US) /* SDL gives the Menu button's release 250 ms after its press at the earliest, by itself */
        us = GP_WAKE_BLIND_US;
    return gp_wake_wait(&g_wake, us);
}

void gp_dim_option(int on) { gp_dim_set(&g_dim, on, gp_now_us()); }
void gp_dim_example(void) { gp_dim_show(&g_dim, gp_now_us()); }
void gp_dim_awake(void) { gp_dim_press(&g_dim, gp_now_us()); }
void gp_rumble(int strength, int ms) { gp_motor_run(strength, ms); }

int gp_poll_key(int *code, int *down)
{
    if (gp_wake_drain(&g_wake)) /* before SDL reads (gp_wake.h) */
        gp_dim_awake();
    gp_dim_tick(&g_dim, gp_now_us());
    if (axis_key(code, down)) { /* what the last event left */
        gp_dim_awake();
        return 1;
    }
    if (g_share.mem) {
        if (gp_share_key(&g_share, code, down)) { /* a keyboard */
            gp_dim_awake();
            return 1;
        }
        g_quit |= gp_share_quit(&g_share);
    }
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT)
            g_quit = 1;
        else if ((ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP) && !ev.key.repeat) {
            *code = (int)ev.key.keysym.sym;
            *down = ev.type == SDL_KEYDOWN;
            gp_dim_awake();
            return 1;
        } else if (pad_key(&ev, code, down) || axis_key(code, down)) {
            gp_dim_awake();
            return 1;
        } else if (ev.type == SDL_WINDOWEVENT &&
                   (ev.window.event == SDL_WINDOWEVENT_EXPOSED || ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED))
            gp_window_show(); /* the system wants the picture again; a still screen draws nothing by itself */
    }
    return 0;
}

int gp_quit_requested(void) { return g_quit; }

void gp_present(const PrFrame *fb, const PrRect *rects, int n)
{
    PrRect part[PR_SHOWN_RECTS];
    if (n <= PR_SHOWN_RECTS) { /* only what differs from the picture on the screen */
        n = pr_shown_change(&g_shown, fb, rects, n, part);
        rects = part;
        if (n == 0)
            return;
    } else
        g_shown.ok = 0;
    if (g_share.mem)
        gp_share_put(&g_share, fb, rects, n);
    else
        gp_window_update(fb->pixels, fb->width, rects, n);
}

/* ---- audio (G7 step 6c): music from gp_music.c in SDL's audio thread ---- */

static SDL_AudioDeviceID g_dev;
static int g_audio_rate;

/* the music (or silence), then the sound effects over it (gp_sfx.h) */
static void audio_fill(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    gp_mix_fill((int16_t *)stream, len / 4, g_audio_rate);
}

static int open_audio(int rate)
{
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        SDL_Log("SDL audio: %s", SDL_GetError());
        return -1;
    }
    SDL_AudioSpec want;
    SDL_zero(want);
    want.freq = rate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 2048;
    want.callback = audio_fill;
    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0); /* SDL converts to the device */
    if (!g_dev) {
        SDL_Log("SDL_OpenAudioDevice: %s", SDL_GetError());
        return -1;
    }
    g_audio_rate = rate;
    SDL_PauseAudioDevice(g_dev, 0);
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
    return g_dev ? 0 : open_audio(rate);
}

void gp_audio_lock(int on)
{
    if (!g_dev)
        return;
    if (on)
        SDL_LockAudioDevice(g_dev);
    else
        SDL_UnlockAudioDevice(g_dev);
}

void gp_audio_stop(void)
{
    if (g_dev) {
        SDL_CloseAudioDevice(g_dev);
        g_dev = 0;
    }
    gp_music_close();
}
