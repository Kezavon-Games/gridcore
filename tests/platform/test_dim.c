/* gp_dim: dark after a minute, back at a press, the system's own changes stay,
   and a killed program's dark screen is put right at the next start. */
#define _GNU_SOURCE /* mkdtemp */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "gp_dim.h"

static int bad;
#define CHECK(c) ((c) ? (void)0 : (void)(bad++, printf("line %d: %s\n", __LINE__, #c)))

static char path[80], note[80];
static void put(int v)
{
    FILE *f = fopen(path, "w");
    fprintf(f, "%d\n", v);
    fclose(f);
}
static int get(void)
{
    int v = -1;
    FILE *f = fopen(path, "r");
    if (fscanf(f, "%d", &v) != 1)
        v = -1;
    fclose(f);
    return v;
}
#define S 1000000u

int main(void)
{
    char dir[] = "/tmp/gp_dim_XXXXXX";
    if (!mkdtemp(dir))
        return 1;
    snprintf(path, sizeof path, "%s/duty", dir);
    snprintf(note, sizeof note, "%s/note", dir);
    put(100);
    GpDim d;
    uint64_t t = 5 * S;
    gp_dim_open(&d, path, note);
    gp_dim_tick(&d, t);
    gp_dim_tick(&d, t + 200 * S); /* the option is off */
    CHECK(get() == 100 && access(note, F_OK) != 0);

    t += 200 * S;
    gp_dim_set(&d, 1, t); /* the time starts here */
    gp_dim_tick(&d, t + 59 * S);
    CHECK(get() == 100);
    int last = 100;
    for (int k = 0; k <= 40; k++) { /* the fade only goes down */
        gp_dim_tick(&d, t + 60 * S + (uint64_t)k * 33333u);
        CHECK(get() <= last);
        if (k == 15)
            CHECK(get() < 90 && get() > 40);
        last = get();
    }
    CHECK(get() == 30 && access(note, F_OK) == 0);
    gp_dim_press(&d, t + 100 * S);
    CHECK(get() == 100 && access(note, F_OK) != 0 && d.times == 1);
    gp_dim_tick(&d, t + 159 * S);
    CHECK(get() == 100);

    /* dark again, then the system sets its own value: a press leaves it */
    gp_dim_tick(&d, t + 160 * S);
    gp_dim_tick(&d, t + 162 * S);
    CHECK(get() == 30);
    put(50);
    gp_dim_press(&d, t + 170 * S);
    CHECK(get() == 50 && access(note, F_OK) != 0);
    /* the same in the middle of the fade */
    gp_dim_tick(&d, t + 230 * S);
    gp_dim_tick(&d, t + 230 * S + S / 2);
    CHECK(get() < 50);
    put(70);
    gp_dim_tick(&d, t + 231 * S);
    CHECK(get() == 70);
    gp_dim_press(&d, t + 232 * S);
    CHECK(get() == 70);

    /* never under the lowest value of the system; at that value nothing happens */
    put(6);
    gp_dim_tick(&d, t + 300 * S);
    gp_dim_tick(&d, t + 302 * S);
    CHECK(get() == GP_DIM_FLOOR);
    gp_dim_set(&d, 0, t + 303 * S); /* the option off: bright at once */
    CHECK(get() == 6);
    gp_dim_set(&d, 1, t + 303 * S);
    put(3);
    gp_dim_tick(&d, t + 400 * S);
    gp_dim_tick(&d, t + 402 * S);
    CHECK(get() == 3 && access(note, F_OK) != 0);

    /* killed while dark: the next start puts it right, once */
    put(100);
    gp_dim_press(&d, t + 410 * S);
    gp_dim_tick(&d, t + 500 * S);
    gp_dim_tick(&d, t + 502 * S);
    CHECK(get() == 30 && access(note, F_OK) == 0);
    GpDim e;
    gp_dim_open(&e, path, note);
    CHECK(get() == 100 && access(note, F_OK) != 0);
    /* ... but not over a value that the system has set since */
    gp_dim_set(&e, 1, S);
    gp_dim_tick(&e, 100 * S);
    gp_dim_tick(&e, 102 * S);
    put(12);
    gp_dim_open(&d, path, note);
    CHECK(get() == 12 && access(note, F_OK) != 0);
    /* the demonstration when the option is switched on: dark for a moment by itself, the button's own press does not end it */
    put(100);
    gp_dim_set(&d, 0, 100 * S);
    gp_dim_show(&d, 100 * S); /* the option is off */
    gp_dim_tick(&d, 101 * S);
    CHECK(get() == 100);
    gp_dim_set(&d, 1, 102 * S);
    gp_dim_show(&d, 102 * S);
    gp_dim_tick(&d, 102 * S);
    gp_dim_press(&d, 102 * S + S / 10);
    gp_dim_tick(&d, 103 * S);
    CHECK(get() == 30);
    gp_dim_tick(&d, 103 * S + GP_DIM_SHOW_US);
    CHECK(get() == 100 && access(note, F_OK) != 0);
    gp_dim_tick(&d, 160 * S); /* then the minute starts again */
    CHECK(get() == 100);
    gp_dim_tick(&d, 164 * S);
    gp_dim_tick(&d, 166 * S);
    CHECK(get() == 30);
    gp_dim_press(&d, 167 * S);
    CHECK(get() == 100);
    gp_dim_show(&d, 168 * S); /* switched off in the middle */
    gp_dim_tick(&d, 168 * S);
    gp_dim_tick(&d, 169 * S);
    gp_dim_set(&d, 0, 169 * S);
    CHECK(get() == 100);
    /* the end of the program */
    put(100);
    gp_dim_open(&d, path, note);
    gp_dim_set(&d, 1, S);
    gp_dim_tick(&d, 100 * S);
    gp_dim_tick(&d, 102 * S);
    CHECK(get() == 30);
    gp_dim_close(&d, 103 * S);
    CHECK(get() == 100 && access(note, F_OK) != 0);

    /* no such file on this device: nothing, and no file is made */
    remove(path);
    gp_dim_tick(&d, 300 * S);
    gp_dim_press(&d, 301 * S);
    CHECK(access(path, F_OK) != 0 && access(note, F_OK) != 0);
    gp_dim_open(&d, NULL, NULL);
    gp_dim_set(&d, 1, S);
    gp_dim_tick(&d, 300 * S);
    gp_dim_close(&d, 301 * S);
    rmdir(dir);
    printf("dim: %s\n", bad ? "FAILED" : "passed");
    return bad != 0;
}
