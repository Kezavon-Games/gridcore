/* A program that shows pictures through the SDL2 backend (test_screen.sh).
 * test_platform_screen show COLOR PICTURES | quit: until the window is closed |
 * check FILE COLOR PICTURES COLOR PICTURES: what gridcore_screen has shown */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gp.h"

static uint16_t px[640 * 480];

static int check(int argc, char **argv)
{
    FILE *f = fopen(argv[2], "rb");
    static uint16_t want[640 * 480];
    if (!f)
        return 1;
    for (int a = 3; a + 1 < argc; a += 2) {
        uint16_t c = (uint16_t)atoi(argv[a]);
        for (int k = 0; k < atoi(argv[a + 1]); k++) {
            if (k == 0) /* the program's first picture is whole: nothing black before it */
                for (int i = 0; i < 640 * 480; i++)
                    want[i] = c;
            else
                want[k * 641] = (uint16_t)k;
            if (fread(px, sizeof px, 1, f) != 1 || memcmp(px, want, sizeof px) != 0) {
                printf("color %d, picture %d: not as sent\n", c, k);
                return 1;
            }
        }
    }
    if (fgetc(f) != EOF) {
        printf("more pictures than sent\n");
        return 1;
    }
    fclose(f);
    return 0;
}

int main(int argc, char **argv)
{
    int code, down;
    if (argc >= 5 && strcmp(argv[1], "check") == 0)
        return check(argc, argv);
    if (gp_open() != 0)
        return 1;
    PrFrame fb = { px, 640, 480 };
    PrRect all = { 0, 0, 640, 480 };
    if (argc >= 4 && strcmp(argv[1], "show") == 0) {
        for (int i = 0; i < 640 * 480; i++)
            px[i] = (uint16_t)atoi(argv[2]);
        gp_present(&fb, &all, 1);
        for (int k = 1; k < atoi(argv[3]); k++) { /* a small part each time */
            PrRect r = { k, k, 1, 1 };
            px[k * 641] = (uint16_t)k;
            gp_present(&fb, &r, 1);
        }
    } else
        for (int i = 0; !gp_quit_requested(); i++) {
            gp_poll_key(&code, &down);
            gp_sleep_us(1000);
            if (i > 20000)
                return 2;
        }
    gp_close();
    return 0;
}
