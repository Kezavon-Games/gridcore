/* gridcore platform: Linux time, memory and file functions (from spike 0.5). */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gp.h"

static int g_virtual;
static uint64_t g_virtual_now;

void gp_virtual_clock(int on)
{
    if (on && !g_virtual)
        g_virtual_now = 1000000u;
    g_virtual = on;
}

uint64_t gp_now_us(void)
{
    if (g_virtual)
        return g_virtual_now;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

void gp_sleep_us(uint64_t us)
{
    if (g_virtual) {
        g_virtual_now += us ? us : 1;
        return;
    }
    struct timespec ts = { (time_t)(us / 1000000u), (long)(us % 1000000u) * 1000L };
    while (nanosleep(&ts, &ts) != 0) {
    }
}

int gp_battery_percent(void)
{
    /* the first: a start script names the file of its device */
    const char *const paths[] = { getenv("GRIDCORE_BATTERY_FILE"), "/tmp/percBat", "/sys/class/power_supply/battery/capacity" };
    for (int k = 0; k < 3; k++) {
        FILE *f = paths[k] ? fopen(paths[k], "r") : NULL;
        if (!f)
            continue;
        int v = -1;
        int ok = fscanf(f, "%d", &v) == 1;
        fclose(f);
        if (ok && v >= 0 && v <= 100)
            return v;
    }
    return -1;
}

long gp_cpu_ms(void)
{
    long ms = 0;
    static const int who[] = { RUSAGE_SELF, RUSAGE_CHILDREN };
    for (int k = 0; k < 2; k++) {
        struct rusage u;
        if (getrusage(who[k], &u) != 0)
            return -1;
        ms += (long)(u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1000 + (long)(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1000;
    }
    return ms;
}

long gp_resident_kb(void)
{
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f)
        return -1;
    long total = 0, resident = 0;
    int n = fscanf(f, "%ld %ld", &total, &resident);
    fclose(f);
    if (n != 2)
        return -1;
    return resident * (sysconf(_SC_PAGESIZE) / 1024);
}

uint8_t *gp_read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    uint8_t *buf = NULL;
    long len = -1;
    if (fseek(f, 0, SEEK_END) == 0)
        len = ftell(f);
    if (len > 0 && fseek(f, 0, SEEK_SET) == 0 && (buf = malloc((size_t)len)) != NULL) {
        if (fread(buf, 1, (size_t)len, f) != (size_t)len) {
            free(buf);
            buf = NULL;
        }
    }
    fclose(f);
    if (buf)
        *size = (size_t)len;
    return buf;
}

/* the files that mmap gave (the others came from gp_read_file). A list, not the
   last one: with the sound pack mapped after the tile pack, the tile pack went
   to free() at the battle's end (abort on the device, 2026-12-21) */
#define MAPPED_MAX 8
static const uint8_t *g_mapped[MAPPED_MAX];

const uint8_t *gp_map_file(const char *path, size_t *size)
{
    int slot = 0;
    while (slot < MAPPED_MAX && g_mapped[slot])
        slot++;
    int fd = slot < MAPPED_MAX ? open(path, O_RDONLY) : -1; /* the list is full: read the file */
    if (fd >= 0) {
        struct stat st;
        if (fstat(fd, &st) == 0 && st.st_size > 0) {
            void *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
            if (p != MAP_FAILED) {
                close(fd); /* the mapping stays */
                *size = (size_t)st.st_size;
                g_mapped[slot] = p;
                return p;
            }
        }
        close(fd);
    }
    return gp_read_file(path, size);
}

void gp_unmap_file(const uint8_t *data, size_t size)
{
    if (!data)
        return;
    for (int k = 0; k < MAPPED_MAX; k++)
        if (g_mapped[k] == data) {
            munmap((void *)data, size);
            g_mapped[k] = NULL;
            return;
        }
    free((void *)data);
}
