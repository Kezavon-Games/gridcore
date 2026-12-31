/* gridcore platform: buttons, input, display, time and files (G7 step 3).
 *
 * The only layer that knows the device. Backends:
 * gp_sdl12.c (OnionOS SDL 1.2, the device), gp_sdl2.c (desktop window),
 * gp_headless.c (scripted keys and a virtual clock, for tests).
 */
#ifndef GP_H
#define GP_H
/* Device check 2026-11-03 (key log): all 15 buttons give these keys. */

#include <stddef.h>
#include <stdint.h>

#include "pr_board.h"
#include "pr_buttons.h"


/* ---- input (gp_input.c, pure) ---- */

#define GP_MAP_MAX 32
#define GP_QUEUE_MAX 32
#define GP_REPEAT_DELAY_US 300000u /* D-pad held: first repeat (our UI choice) */
#define GP_REPEAT_US 100000u       /* then one press per 100 ms */

typedef struct {
    int button; /* GP_* */
    int down;   /* 1 press (or a D-pad repeat), 0 release */
} GpEvent;

typedef struct {
    int code[GP_MAP_MAX];   /* backend key code */
    int button[GP_MAP_MAX]; /* GP_* */
    int n;
} GpKeyMap;

typedef struct {
    const GpKeyMap *map;
    uint8_t held[GP_BUTTON_COUNT];
    uint64_t next_repeat[GP_BUTTON_COUNT];
    GpEvent queue[GP_QUEUE_MAX];
    int head, count;
} GpInput;

const char *gp_button_name(int button); /* "A", "UP", ... */
int gp_button_from_name(const char *name); /* -1 when unknown */

/* Default maps: lines "BUTTON KEYNAME". The device map is the OnionOS
   keymap (src/common/system/keymap_sw.h, read 2026-11-03); the PC uses the
   same keys, so the keyboard simulates the Miyoo buttons. */
extern const char gp_default_keymap[];

/* Build a map from "BUTTON KEYNAME" lines ('#' starts a comment), with the
   backend's gp_key_code. Returns the number of lines that were not used
   (unknown button or key name), or -1 when the map is full. */
int gp_keymap_parse(GpKeyMap *map, const char *text);

void gp_input_init(GpInput *in, const GpKeyMap *map);
/* A raw key change from the backend at time now (microseconds). */
void gp_input_key(GpInput *in, int code, int down, uint64_t now);
/* Repeats of held D-pad buttons up to time now. */
void gp_input_tick(GpInput *in, uint64_t now);
/* Next event; 0 when none. Menu gives its press and release only when the
   key is released. */
int gp_input_next(GpInput *in, GpEvent *ev);

/* ---- backend ---- */

int gp_open(void); /* 0 on success */
void gp_close(void);
/* Next raw key change; 0 when none. Sets the quit flag on a window close. */
int gp_poll_key(int *code, int *down);
int gp_quit_requested(void);
/* Backend key code for a key name ("space", "lctrl", "up", "e", ...), or -1. */
int gp_key_code(const char *name);
const char *gp_key_name(int code); /* for --keylog; "?" when unknown */
/* Show the changed rectangles of the frame (n >= 1; the caller presents
   only when something changed, so a static screen is never redrawn). */
void gp_present(const PrFrame *fb, const PrRect *rects, int n);

/* ---- audio (G7 step 6c) ---- */

/* Play the OGG Vorbis file at path as looping music (gp_music.h streams it).
   0, or -1 (no audio device, or not a readable file). The headless backend
   opens the stream and plays nothing. */
int gp_audio_music(const char *path);
void gp_audio_stop(void);
/* Open the audio device for the sound effects (gp_sfx.h) when no music has
   opened it at RATE frames a second: that of the music
   files (gp_music_file_rate). 0, or -1 (no audio device). */
#define GP_AUDIO_RATE 32000 /* the PC's converted music; the device's own files have 48000 (install/in_sound.h) */
int gp_audio_sfx(int rate);

/* ---- the darker screen and the motor ---- */

/* The option "Dim Screen" (gp_dim.h): the backend counts the time since the
   last button by itself, each time the buttons are read. */
void gp_dim_option(int on);
void gp_dim_example(void); /* the option was just switched on: dark for about a second */
/* Something plays that the player watches: the time starts again. */
void gp_dim_awake(void);
/* The motor: strength 0 to 1000 for ms; a new one cuts off the old one. No
   motor: nothing. */
void gp_rumble(int strength, int ms);

/* ---- time, memory, files (gp_linux.c; the headless backend has its own clock) ---- */

uint64_t gp_now_us(void);
void gp_sleep_us(uint64_t us);
/* Wait for a button, US microseconds at most. 1: something came. It can end
   sooner; without an input device to wait on it takes one picture's time at
   most (gp_wake.h). Read the buttons (gp_poll_key) between two waits. */
int gp_wait_press(uint64_t us);
/* on: gp_now_us counts only the gp_sleep_us time, and gp_sleep_us returns at
   once (a run with no screen that records animations faster than real time:
   --tip-board). The headless platform's clock is virtual already. */
void gp_virtual_clock(int on);
long gp_resident_kb(void); /* -1 when unknown */
long gp_cpu_ms(void); /* the program's processor time, all threads and ended children; -1 when unknown (headless) */
/* The battery's charge in %: OnionOS's battery monitor writes it
   to /tmp/percBat; else /sys/class/power_supply/battery/capacity. -1 when
   unknown (the PC). The headless backend: $GRIDCORE_BATTERY, else -1. */
int gp_battery_percent(void);
uint8_t *gp_read_file(const char *path, size_t *size); /* whole file, one read; free() it */
/* A large read-only file (the pack) mapped into memory: only the parts that
   are used are read from the card and stay in memory (2026-11-14: the whole
   pack was read at each start: 30 to 43 MB of load time and resident
   memory). When mapping is not possible: gp_read_file's result. */
const uint8_t *gp_map_file(const char *path, size_t *size);
void gp_unmap_file(const uint8_t *data, size_t size); /* at program end */

#endif
