#define _GNU_SOURCE /* ppoll */
#include "gp_wake.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>

void gp_wake_open(GpWake *w, const char *path)
{
    w->seen = 0;
    w->fd = path ? open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
}

void gp_wake_close(GpWake *w)
{
    if (w->fd >= 0)
        close(w->fd);
    w->fd = -1;
}

int gp_wake_drain(GpWake *w)
{
    char buf[512];
    ssize_t n;
    int any = 0;
    while (w->fd >= 0 && (n = read(w->fd, buf, sizeof buf)) != 0) {
        if (n > 0) {
            w->seen = any = 1;
            continue;
        }
        if (errno == EINTR)
            continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            gp_wake_close(w); /* the device is gone */
        return any;
    }
    if (w->fd >= 0) /* the end of a file or a pipe: poll would return at once for ever */
        gp_wake_close(w);
    return any;
}

int gp_wake_wait(GpWake *w, uint64_t us)
{
    if ((w->fd < 0 || !w->seen) && us > GP_WAKE_BLIND_US)
        us = GP_WAKE_BLIND_US;
    struct timespec ts = { (time_t)(us / 1000000u), (long)(us % 1000000u) * 1000L };
    if (w->fd < 0) {
        nanosleep(&ts, NULL);
        return 0;
    }
    struct pollfd p = { w->fd, POLLIN, 0 };
    int r = ppoll(&p, 1, &ts, NULL);
    if (r > 0 && !(p.revents & POLLIN)) { /* an error on the device: no loop without a wait */
        gp_wake_close(w);
        nanosleep(&ts, NULL);
        return 0;
    }
    if (r > 0)
        w->seen = 1;
    return r > 0;
}
