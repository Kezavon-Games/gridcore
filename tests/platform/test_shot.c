#define _POSIX_C_SOURCE 200809L
/* gp_shot.c: the switcher's number of a path, and the PNG (check_shot.py decodes
 * the files that this program writes: test_platform_shot DIR). */
#include "../test.h"
#include "gp_shot.h"

#include <stdlib.h>
#include <string.h>

static uint16_t g_px[640 * 480];

TEST(the_switchers_number)
{
    /* the card's recent games list (2026-12-28); the hash itself: 397 of the tester's games */
    CHECK_EQ(gp_shot_hash("/mnt/SDCARD/Emu/PORTS/../../Roms/PORTS/Shortcuts/Into The Breach.port"), 515120643u);
    CHECK_EQ(gp_shot_hash("short"), 0u);
}

TEST(nothing_without_the_variables)
{
    unsetenv("GRIDCORE_SHOT_DIR");
    CHECK_EQ(gp_shot_write(g_px, 640, 480), 0);
    setenv("GRIDCORE_SHOT_DIR", "/nowhere/at/all", 1);
    setenv("GRIDCORE_SHOT_ROM", "/mnt/SDCARD/a.port", 1);
    CHECK_EQ(gp_shot_write(g_px, 640, 480), 0); /* no such folder: no crash */
}

/* flat areas, every run length, equal rows, noise */
static void picture(int kind)
{
    uint32_t s = 1;
    for (int i = 0; i < 640 * 480; i++) {
        int x = i % 640, y = i / 640;
        s = s * 1103515245u + 12345u;
        g_px[i] = kind == 0   ? 0x1234
                  : kind == 1 ? (uint16_t)(y % 7 == 0 ? s >> 16 : g_px[i - 640])
                  : kind == 2 ? (uint16_t)(x * (y + 1) / 97 * 2113)
                              : (uint16_t)(s >> 16);
    }
}

int main(int argc, char **argv)
{
    if (argc == 2) {
        for (int k = 0; k < 4; k++) {
            char f[600];
            picture(k);
            snprintf(f, sizeof f, "%s/shot_%d.png", argv[1], k);
            if (gp_shot_png(f, g_px, 640, 480) != 0)
                return 1;
            snprintf(f, sizeof f, "%s/shot_%d.raw", argv[1], k);
            FILE *r = fopen(f, "wb");
            if (!r || fwrite(g_px, 2, 640 * 480, r) != 640 * 480 || fclose(r) != 0)
                return 1;
        }
        return 0;
    }
    RUN(the_switchers_number);
    RUN(nothing_without_the_variables);
    return test_report();
}
