#define _GNU_SOURCE /* pthread_condattr_setclock */
#include "gp_motor.h"

#include <fcntl.h>
#include <linux/input.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond;
static pthread_t g_thread;
static int g_fd = -1, g_on, g_started, g_stop;
static int g_seq;            /* the rumble asked for last */
static uint64_t g_until;     /* its end; 0: none */
static int g_ff, g_effect = -1; /* the motor is an input device; its effect */
static long g_runs;
static uint64_t g_on_us;

static uint64_t now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

static void put(int run)
{
    char c = (char)('0' + (run ? g_on : !g_on));
    if (g_fd >= 0 && pwrite(g_fd, &c, 1, 0) != 1) {
        close(g_fd); /* the line is gone */
        g_fd = -1;
    }
}

int gp_motor_share(int strength)
{
    if (strength <= 0)
        return 0;
    if (strength >= 1000)
        return 100;
    return GP_MOTOR_MIN_PCT + (100 - GP_MOTOR_MIN_PCT) * strength / 1000;
}

int gp_motor_pulse(int strength, int ms)
{
    if (strength <= 0 || ms <= 0)
        return 0;
    strength = strength > 1000 ? 1000 : strength;
    ms = ms > GP_MOTOR_LONG_MS ? GP_MOTOR_LONG_MS : ms;
    /* the square: 0.2 for 2 s is a tap (34 ms), a weapon's 0.35 32 ms, a mech that lands 110, the last explosion 380 */
    return GP_MOTOR_TAP_MS + (int)((long)strength * strength / 1000 * ms * 2 / 5000);
}

static void text_put(const char *path, const char *text)
{
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    if (write(fd, text, strlen(text)) < 0) {
        /* the line was asked for before, or an old kernel without "high": the value below decides */
    }
    close(fd);
}

/* the motor with a strength: one effect, changed for each rumble; the system ends it */
static void ff_run(int share, int ms)
{
    struct input_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = EV_FF;
    if (g_effect >= 0) { /* the new one cuts off the old one */
        ev.code = (__u16)g_effect;
        if (write(g_fd, &ev, sizeof ev) < 0)
            g_effect = -1;
    }
    if (!share || ms <= 0)
        return;
    struct ff_effect e;
    memset(&e, 0, sizeof e);
    e.type = FF_RUMBLE;
    e.id = (__s16)g_effect;
    e.replay.length = (__u16)(ms > 32767 ? 32767 : ms); /* the largest that the kernel takes */
    e.u.rumble.strong_magnitude = e.u.rumble.weak_magnitude = (__u16)(65535 * share / 100);
    if (ioctl(g_fd, EVIOCSFF, &e) < 0)
        return;
    g_effect = e.id;
    ev.code = (__u16)g_effect;
    ev.value = 1;
    if (write(g_fd, &ev, sizeof ev) == (ssize_t)sizeof ev) {
        g_runs++;
        g_on_us += (uint64_t)ms * 1000u;
    }
}

int gp_motor_open(const char *dir, int on)
{
    char p[256];
    if (g_fd >= 0)
        return 0;
    if (!dir || !dir[0])
        return -1;
    g_ff = strncmp(dir, "/dev/input/", 11) == 0;
    if (g_ff) {
        g_effect = -1;
        g_fd = open(dir, O_RDWR | O_CLOEXEC);
        return g_fd >= 0 ? 0 : -1;
    }
    g_on = on != 0;
    snprintf(p, sizeof p, "%.200s/value", dir);
    if (access(p, F_OK) != 0) {
        const char *n = strrchr(dir, '/'); /* ".../gpio48": 48 to the export file */
        if (n && strncmp(n, "/gpio", 5) == 0) {
            snprintf(p, sizeof p, "%.*s/export", (int)(n - dir > 200 ? 200 : n - dir), dir);
            text_put(p, n + 5);
        }
    }
    /* "high" and "low" set the direction and the level at once: "out" alone gives 0, which is on */
    snprintf(p, sizeof p, "%.200s/direction", dir);
    text_put(p, g_on ? "low" : "high");
    snprintf(p, sizeof p, "%.200s/value", dir);
    g_fd = open(p, O_WRONLY | O_CLOEXEC);
    put(0);
    g_stop = 0;
    return g_fd >= 0 ? 0 : -1;
}

/* wait until AT, or a new rumble; with the lock held */
static void wait_to(uint64_t at)
{
    struct timespec ts = { (time_t)(at / 1000000u), (long)(at % 1000000u) * 1000L };
    pthread_cond_timedwait(&g_cond, &g_lock, &ts);
}

static void *work(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&g_lock);
    while (!g_stop) {
        if (!g_until) {
            pthread_cond_wait(&g_cond, &g_lock); /* no work between two rumbles */
            continue;
        }
        int seq = g_seq;
        uint64_t t = now_us();
        put(1);
        while (!g_stop && seq == g_seq && now_us() < g_until)
            wait_to(g_until);
        g_on_us += now_us() - t;
        if (seq == g_seq)
            g_until = 0;
        if (!g_until || g_stop)
            put(0);
    }
    put(0);
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

void gp_motor_run(int strength, int ms)
{
    if (g_fd < 0)
        return;
    if (g_ff) {
        ff_run(gp_motor_share(strength), ms);
        return;
    }
    int pulse = gp_motor_pulse(strength, ms);
    pthread_mutex_lock(&g_lock);
    if (!g_started && pulse > 0) {
        pthread_condattr_t a;
        pthread_condattr_init(&a);
        pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
        pthread_cond_init(&g_cond, &a);
        pthread_condattr_destroy(&a);
        g_started = pthread_create(&g_thread, NULL, work, NULL) == 0;
    }
    if (g_started) {
        g_seq++;
        g_until = pulse > 0 ? now_us() + (uint64_t)pulse * 1000u : 0;
        g_runs += g_until != 0;
        if (!g_until)
            put(0);
        pthread_cond_signal(&g_cond);
    }
    pthread_mutex_unlock(&g_lock);
}

void gp_motor_close(void)
{
    if (g_started) {
        pthread_mutex_lock(&g_lock);
        g_stop = 1;
        pthread_cond_signal(&g_cond);
        pthread_mutex_unlock(&g_lock);
        pthread_join(g_thread, NULL);
        pthread_cond_destroy(&g_cond);
        g_started = 0;
    }
    g_until = 0;
    if (g_fd >= 0) {
        if (g_ff)
            ff_run(0, 0); /* its effect goes with the file */
        else
            put(0);
        close(g_fd);
        g_fd = -1;
    }
}

void gp_motor_stats(long *runs, long *on_ms)
{
    *runs = g_runs;
    *on_ms = (long)(g_on_us / 1000u);
}
