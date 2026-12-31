/* gridcore platform: wait for a button without looking for it all the time.
 *
 * A still board or a menu needs few pictures, but a press must be answered at
 * once. So the program sleeps on the input device itself (poll): a press ends
 * the wait. The device is only watched, SDL still reads the buttons (each
 * reader of an input device gets every event).
 *
 * Until an event has come from the device in this run it is not trusted (no
 * such device, or another program holds it alone): the wait is then one
 * picture's time at most, as before. */
#ifndef GP_WAKE_H
#define GP_WAKE_H

#include <stdint.h>

#define GP_WAKE_BLIND_US 33333u

typedef struct {
    int fd;   /* -1: none */
    int seen; /* an event has come */
} GpWake;

void gp_wake_open(GpWake *w, const char *path); /* the input device; NULL: none */
void gp_wake_close(GpWake *w);
/* Forget what has come. Call it BEFORE the buttons are read: an event after
 * this call ends the next wait, one before it is in the buttons' queue. 1:
 * something had come. */
int gp_wake_drain(GpWake *w);
/* Up to US microseconds. 1: ended by an event; 0: the time is over. */
int gp_wake_wait(GpWake *w, uint64_t us);

#endif
