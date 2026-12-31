/* gp_motor on a folder that stands for the GPIO line: the line starts off, a
   rumble ends by itself, a new one cuts off the old one, the end is off. */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "gp_motor.h"

static int bad;
#define CHECK(c) ((c) ? (void)0 : (void)(bad++, printf("line %d: %s\n", __LINE__, #c)))

static char value[120], direction[120];
static void put(const char *p, const char *t)
{
    FILE *f = fopen(p, "w");
    fputs(t, f);
    fclose(f);
}
static int get(void)
{
    int fd = open(value, O_RDONLY);
    char c = '?';
    if (read(fd, &c, 1) != 1)
        c = '?';
    close(fd);
    return c;
}
static void ms(int n)
{
    struct timespec t = { n / 1000, (long)(n % 1000) * 1000000L };
    nanosleep(&t, NULL);
}

int main(void)
{
    char dir[] = "/tmp/gp_motor_XXXXXX", line[80], text[8] = "";
    if (!mkdtemp(dir))
        return 1;
    snprintf(line, sizeof line, "%s/gpio48", dir);
    CHECK(gp_motor_open(line, 0) != 0); /* no line */
    gp_motor_run(1000, 100);
    mkdir(line, 0700);
    snprintf(value, sizeof value, "%s/value", line);
    snprintf(direction, sizeof direction, "%s/direction", line);
    put(value, "0\n");
    put(direction, "in\n");
    CHECK(gp_motor_open(line, 0) == 0);
    FILE *f = fopen(direction, "r");
    CHECK(fgets(text, 5, f) && strcmp(text, "high") == 0); /* never on by the change of direction */
    fclose(f);
    CHECK(get() == '1');

    CHECK(gp_motor_share(0) == 0 && gp_motor_share(1000) == 100 && gp_motor_share(1) >= GP_MOTOR_MIN_PCT);
    CHECK(gp_motor_share(350) < gp_motor_share(800));
    /* one pulse: weak and long is a tap, strong is longer, never as long as asked */
    CHECK(gp_motor_pulse(0, 100) == 0 && gp_motor_pulse(500, 0) == 0);
    CHECK(gp_motor_pulse(200, 2000) < 40 && gp_motor_pulse(150, 6000) < 40 && gp_motor_pulse(200, 2000) >= GP_MOTOR_TAP_MS);
    CHECK(gp_motor_pulse(350, 250) < gp_motor_pulse(700, 250) && gp_motor_pulse(700, 250) < gp_motor_pulse(800, 500));
    CHECK(gp_motor_pulse(1000, 900) == 380 && gp_motor_pulse(5000, 60000) == 380);

    gp_motor_run(1000, 200); /* 100 ms */
    ms(50);
    CHECK(get() == '0'); /* on */
    ms(200);
    CHECK(get() == '1'); /* off by itself */
    gp_motor_run(1000, 5000); /* 380 ms */
    ms(50);
    gp_motor_run(100, 50); /* cuts off the long one */
    ms(150);
    CHECK(get() == '1');
    gp_motor_run(1000, 5000); /* no pause in it */
    int on = 0;
    ms(30);
    for (int k = 0; k < 40; k++) {
        on += get() == '0';
        ms(3);
    }
    CHECK(on == 40);
    gp_motor_run(0, 0); /* the option off */
    ms(40);
    CHECK(get() == '1');
    gp_motor_run(1000, 5000);
    ms(50);
    gp_motor_close(); /* the end of the program in a rumble */
    CHECK(get() == '1');
    long runs, on_ms;
    gp_motor_stats(&runs, &on_ms);
    CHECK(runs == 5 && on_ms >= 150 && on_ms < 1500);
    remove(value);
    remove(direction);
    rmdir(line);
    rmdir(dir);
    printf("motor: %s\n", bad ? "FAILED" : "passed");
    return bad != 0;
}
