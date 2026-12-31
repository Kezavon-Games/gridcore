/* gridcore platform: the darker screen after some time without a button (tester
 * 2026-12-29; an option, off at first).
 *
 * The brightness is a number in a file of the system: the Miyoo's backlight PWM
 * (/sys/class/pwm/pwmchip0/pwm0/duty_cycle), or a device's
 * /sys/class/backlight/NAME/brightness. After GP_DIM_AFTER_US it goes down to
 * GP_DIM_PCT of the value it has then, in steps over GP_DIM_FADE_US; the first
 * press puts that value back. When the system has changed the value meanwhile
 * (its own brightness keys, a sleep), the system's value stays.
 *
 * While the screen is dark a note file holds "FULL NOW": the next start, or
 * run.sh, puts the brightness back if the program was killed.
 */
#ifndef GP_DIM_H
#define GP_DIM_H

#include <stdint.h>

#define GP_DIM_AFTER_US 60000000u
#define GP_DIM_FADE_US 1000000u
#define GP_DIM_PCT 30
#define GP_DIM_FLOOR 3 /* OnionOS's own lowest value; a system that is at or under it is left alone */

#define GP_DIM_SHOW_US 700000u /* the demonstration stays dark this long */
typedef struct {
    uint64_t show; /* a demonstration: its end; 0: none */
    char path[200], note[200];
    int on;          /* the option */
    int full;        /* the value before; 0: the screen is as the system set it */
    int now;         /* the value written last */
    uint64_t last;   /* the last press; 0: no time yet */
    uint64_t start;  /* the fade began */
    long times;      /* how often it went dark (the log) */
    uint64_t dark_us; /* and how long in all */
} GpDim;

/* PATH NULL: no such file here, nothing happens. NOTE: the note file. */
void gp_dim_open(GpDim *d, const char *path, const char *note);
void gp_dim_set(GpDim *d, int on, uint64_t now);
void gp_dim_show(GpDim *d, uint64_t now);  /* dark for a moment, to show what the option does; no button ends it */
void gp_dim_press(GpDim *d, uint64_t now); /* a button, or something plays that the player watches */
void gp_dim_tick(GpDim *d, uint64_t now);  /* each time the buttons are read */
void gp_dim_close(GpDim *d, uint64_t now);

#endif
