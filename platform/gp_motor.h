/* gridcore platform: a motor that is only on or off (the Miyoo's, on a GPIO
 * line), driven for the game's rumbles (scripts/rumble.lua: a strength 0 to 1
 * and a time; a new one cuts off the old one).
 *
 * One clean pulse for each rumble, its length from the strength and the time
 * (gp_motor_pulse): the motor has one strength, so a weak rumble is a short tap
 * and a strong one is long. Until 2026-12-30 the strength was a share of a 20 ms
 * cycle for the whole time: a buzz of up to 6 s (tester: "Like the rumble on the
 * GKD but less so on the miyoo"). CLOSE MODEL: the feel is the tester's test.
 * A thread ends the pulse, so a long picture never leaves the motor on.
 *
 * Other handhelds have a motor with a strength, an input device (force
 * feedback, "rumble"): the system switches it, without our thread.
 */
#ifndef GP_MOTOR_H
#define GP_MOTOR_H

#define GP_MOTOR_TAP_MS 20   /* it needs about this long to turn at all */
#define GP_MOTOR_LONG_MS 900 /* no rumble counts as longer */
#define GP_MOTOR_MIN_PCT 30  /* a motor with a strength: the weakest that is felt */

/* DIR: the line's folder ("/sys/class/gpio/gpio48"); it is asked for through
   the export file beside it when it is not there. ON: the value that turns the
   motor (the Miyoo: 0). DIR "/dev/input/...": the motor's input device, ON has
   no use. 0, or -1: no such line. */
int gp_motor_open(const char *dir, int on);
/* strength 0 to 1000; ms 0: off now. The thread starts at the first one. */
void gp_motor_run(int strength, int ms);
void gp_motor_close(void); /* off */
int gp_motor_share(int strength);         /* a motor with a strength: in % of its strongest */
int gp_motor_pulse(int strength, int ms); /* a motor that is on or off: how long it is on, ms */
void gp_motor_stats(long *runs, long *on_ms); /* for the log */

#endif
