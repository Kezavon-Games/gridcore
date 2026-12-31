#include "gp_dim.h"

#include <stdio.h>
#include <string.h>

static int value_read(const char *path)
{
    int v = -1;
    FILE *f = path[0] ? fopen(path, "r") : NULL;
    if (!f)
        return -1;
    if (fscanf(f, "%d", &v) != 1)
        v = -1;
    fclose(f);
    return v;
}

static int value_write(const char *path, int v)
{
    FILE *f = fopen(path, "r+"); /* never makes a file */
    if (!f)
        return -1;
    int ok = fprintf(f, "%d\n", v) > 0;
    return fclose(f) == 0 && ok ? 0 : -1;
}

static void note_write(const GpDim *d)
{
    FILE *f = d->note[0] ? fopen(d->note, "w") : NULL;
    if (!f)
        return;
    fprintf(f, "%d %d\n", d->full, d->now);
    fclose(f);
}

void gp_dim_open(GpDim *d, const char *path, const char *note)
{
    memset(d, 0, sizeof *d);
    snprintf(d->path, sizeof d->path, "%s", path ? path : "");
    snprintf(d->note, sizeof d->note, "%s", note ? note : "");
    FILE *f = d->note[0] ? fopen(d->note, "r") : NULL;
    int full = 0, dark = 0;
    if (!f)
        return;
    if (fscanf(f, "%d %d", &full, &dark) == 2 && full > dark && dark > 0 && value_read(d->path) == dark)
        value_write(d->path, full);
    fclose(f);
    remove(d->note);
}

/* the brightness as it was, unless the system changed it */
static void bright(GpDim *d, uint64_t now)
{
    if (!d->full)
        return;
    if (value_read(d->path) == d->now)
        value_write(d->path, d->full);
    d->full = 0;
    d->dark_us += now - d->start;
    if (d->note[0])
        remove(d->note);
}

void gp_dim_set(GpDim *d, int on, uint64_t now)
{
    if (!on) {
        d->show = 0;
        bright(d, now);
    }
    if (on != d->on)
        d->last = now;
    d->on = on;
}

void gp_dim_show(GpDim *d, uint64_t now)
{
    if (d->on && !d->full)
        d->show = now + GP_DIM_FADE_US + GP_DIM_SHOW_US;
}

void gp_dim_press(GpDim *d, uint64_t now)
{
    if (d->show)
        return;
    bright(d, now);
    d->last = now;
}

void gp_dim_tick(GpDim *d, uint64_t now)
{
    if (!d->on || !d->path[0])
        return;
    if (!d->last)
        d->last = now;
    if (d->show && now >= d->show) {
        d->show = 0;
        gp_dim_press(d, now);
    }
    if (!d->show && now - d->last < GP_DIM_AFTER_US)
        return;
    if (!d->full) {
        int v = value_read(d->path);
        if (v <= GP_DIM_FLOOR) { /* none, or as dark as it gets: look again after the same time */
            d->show = 0;
            d->last = now;
            return;
        }
        d->full = d->now = v;
        d->start = now;
        d->times++;
    }
    int low = d->full * GP_DIM_PCT / 100;
    low = low < GP_DIM_FLOOR ? GP_DIM_FLOOR : low;
    if (d->now <= low)
        return;
    uint64_t t = now - d->start;
    int to = t >= GP_DIM_FADE_US ? low : d->full - (int)((uint64_t)(d->full - low) * t / GP_DIM_FADE_US);
    if (to == d->now)
        return;
    if (value_read(d->path) != d->now) { /* the system's own change: its value stays */
        d->show = 0;
        d->full = 0;
        d->last = now;
        if (d->note[0])
            remove(d->note);
        return;
    }
    d->now = to;
    note_write(d); /* before the write: a kill between the two leaves a note that does not fit, and nothing is changed */
    if (value_write(d->path, to) != 0) {
        d->full = 0;
        d->path[0] = 0; /* not ours to write */
        if (d->note[0])
            remove(d->note);
    }
}

void gp_dim_close(GpDim *d, uint64_t now) { bright(d, now); }
