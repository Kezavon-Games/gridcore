#define _DEFAULT_SOURCE /* getrusage */
/* gridcore_pack_make GAME_DIR OUT_DIR LOCATIONS ANIMS PAWNS [STEP_X STEP_Y]: in_pack.h on the command line */
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <time.h>

#include "in_pack.h"

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static double g_last; /* when the last picture was ready: then the tables are written */
static void seen(void *ctx, int n)
{
    (void)ctx, (void)n;
    g_last = now();
}

static char *text(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    size_t n = 0, cap = 1 << 20;
    char *t = malloc(cap + 1);
    if (t)
        n = fread(t, 1, cap, f);
    fclose(f);
    if (t)
        t[n] = 0;
    return t;
}

int main(int argc, char **argv)
{
    if (argc != 6 && argc != 8) {
        fprintf(stderr, "usage: gridcore_pack_make GAME_DIR OUT_DIR LOCATIONS ANIMS PAWNS [STEP_X STEP_Y]\n");
        return 2;
    }
    char *t[3];
    for (int i = 0; i < 3; i++)
        if (!(t[i] = text(argv[3 + i]))) {
            fprintf(stderr, "no file %s\n", argv[3 + i]);
            return 1;
        }
    InPack job = { argv[1], argv[2], t[0], t[1], t[2], argc == 8 ? atoi(argv[6]) : 32, argc == 8 ? atoi(argv[7]) : 24, seen, NULL };
    InPackReport rep;
    double start = now();
    int rc = in_pack_make(&job, &rep);
    printf("%s: %d pictures, %.1f MB\n", rc ? rep.error : "ok", rep.images, (double)rep.bytes / 1e6);
    struct rusage u;
    if (getrusage(RUSAGE_SELF, &u) == 0)
        printf("pictures %.1f s, tables %.1f s; processor %.1f + %.1f s; memory %.1f MB\n", g_last - start, now() - g_last,
               (double)u.ru_utime.tv_sec + (double)u.ru_utime.tv_usec / 1e6, (double)u.ru_stime.tv_sec + (double)u.ru_stime.tv_usec / 1e6,
               (double)u.ru_maxrss / 1024);
    for (int i = 0; i < 3; i++)
        free(t[i]);
    return rc ? 1 : 0;
}
