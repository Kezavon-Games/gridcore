/* gp_wake: a press ends the wait, nothing is lost between the reading of the
   buttons and the wait, and a device that never sends anything is not trusted. */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "gp_wake.h"

static int bad;
#define CHECK(c) ((c) ? (void)0 : (void)(bad++, printf("line %d: %s\n", __LINE__, #c)))

static long ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

int main(void)
{
    char dir[] = "/tmp/gp_wake_XXXXXX", fifo[64];
    if (!mkdtemp(dir))
        return 1;
    snprintf(fifo, sizeof fifo, "%s/ev", dir);
    if (mkfifo(fifo, 0600) != 0)
        return 1;
    GpWake w;
    gp_wake_open(&w, fifo);
    int out = open(fifo, O_WRONLY); /* the "keyboard" */
    CHECK(w.fd >= 0 && out >= 0);

    long t = ms();
    CHECK(gp_wake_wait(&w, 400000) == 0); /* nothing seen yet: one picture's time */
    CHECK(ms() - t < 200);

    CHECK(write(out, "x", 1) == 1);
    t = ms();
    CHECK(gp_wake_wait(&w, 2000000) == 1); /* there before the wait: at once */
    CHECK(ms() - t < 500);
    gp_wake_drain(&w);
    t = ms();
    CHECK(gp_wake_wait(&w, 120000) == 0); /* read: the whole time, the device is known now */
    CHECK(ms() - t >= 115);

    gp_wake_drain(&w);
    CHECK(write(out, "y", 1) == 1); /* between the reading of the buttons and the wait */
    CHECK(gp_wake_wait(&w, 2000000) == 1);

    close(out); /* the device goes: no loop without a wait, and no crash */
    gp_wake_drain(&w);
    CHECK(w.fd < 0);
    t = ms();
    CHECK(gp_wake_wait(&w, 30000) == 0);
    CHECK(ms() - t >= 28);

    gp_wake_open(&w, "/nonexistent/event0");
    CHECK(w.fd < 0 && gp_wake_wait(&w, 1000) == 0);
    gp_wake_open(&w, NULL);
    CHECK(w.fd < 0);
    unlink(fifo);
    rmdir(dir);
    printf(bad ? "FAILED: %d\n" : "wake: ok\n", bad);
    return bad != 0;
}
