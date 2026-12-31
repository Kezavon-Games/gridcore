/* gridcore platform: find an input device by what it can do (handhelds with a
 * normal Linux input system; the Miyoo's one device is known by its path). */
#ifndef GP_EVDEV_H
#define GP_EVDEV_H

#include <stddef.h>

#define GP_EVDEV_PAD 0   /* the buttons of a gamepad */
#define GP_EVDEV_MOTOR 1 /* a motor with a strength (force feedback "rumble") */

/* The first /dev/input/eventN that can do WHAT. 0 and its path; -1: none (or no right to read it). */
int gp_evdev_find(int what, char *path, size_t size);

#endif
