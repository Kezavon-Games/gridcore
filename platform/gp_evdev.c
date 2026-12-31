#define _GNU_SOURCE
#include "gp_evdev.h"

#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int gp_evdev_find(int what, char *path, size_t size)
{
    unsigned type = what == GP_EVDEV_MOTOR ? EV_FF : EV_KEY, code = what == GP_EVDEV_MOTOR ? FF_RUMBLE : BTN_GAMEPAD;
    for (int i = 0; i < 32; i++) {
        unsigned char bits[KEY_CNT / 8 + 1];
        char p[40];
        snprintf(p, sizeof p, "/dev/input/event%d", i);
        int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        memset(bits, 0, sizeof bits);
        int r = ioctl(fd, EVIOCGBIT(type, sizeof bits), bits);
        close(fd);
        if (r >= 0 && (bits[code / 8] >> (code % 8) & 1)) {
            snprintf(path, size, "%s", p);
            return 0;
        }
    }
    return -1;
}
