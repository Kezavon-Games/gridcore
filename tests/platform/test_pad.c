/* The SDL2 backend with SDL's own pretend gamepad and no window: each button
 * gives the key of the same button in the default key map. */
#include <SDL.h>
#include <stdio.h>
#include <string.h>

#include "gp.h"

static int g_bad;

static void want(const GpKeyMap *map, const char *name, int down)
{
    int code, d, button = -1;
    int got = 0;
    for (int i = 0; i < 400 && !got; i++) { /* SDL holds the Menu button's release back for 250 ms */
        got = gp_poll_key(&code, &d);
        if (!got)
            SDL_Delay(1);
    }
    if (got)
        for (int i = 0; i < map->n; i++)
            if (map->code[i] == code)
                button = map->button[i];
    if (button != gp_button_from_name(name) || (button >= 0 && d != down)) {
        printf("%s %d: got %s\n", name, down, button < 0 ? "nothing" : gp_button_name(button));
        g_bad = 1;
    }
}

int main(void)
{
    static const struct { int b; const char *name; } k[] = {
        { SDL_CONTROLLER_BUTTON_A, "A" }, { SDL_CONTROLLER_BUTTON_B, "B" }, { SDL_CONTROLLER_BUTTON_X, "X" },
        { SDL_CONTROLLER_BUTTON_Y, "Y" }, { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, "L1" },
        { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, "R1" }, { SDL_CONTROLLER_BUTTON_BACK, "SELECT" },
        { SDL_CONTROLLER_BUTTON_START, "START" }, { SDL_CONTROLLER_BUTTON_GUIDE, "MENU" },
        { SDL_CONTROLLER_BUTTON_DPAD_UP, "UP" }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, "DOWN" },
        { SDL_CONTROLLER_BUTTON_DPAD_LEFT, "LEFT" }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, "RIGHT" },
    };
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_setenv("SDL_RENDER_DRIVER", "software", 1);
    SDL_setenv("GRIDCORE_FULLSCREEN", "1", 1);
    SDL_setenv("GRIDCORE_NO_WAKE", "1", 1);
    if (gp_open() != 0)
        return 1;
    GpKeyMap map;
    gp_keymap_parse(&map, gp_default_keymap);
    int code, d, id = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 15, 0);
    for (int i = 0; i < 10; i++)
        gp_poll_key(&code, &d);
    SDL_Joystick *j = id < 0 ? NULL : SDL_JoystickOpen(id);
    if (!j) {
        printf("no pretend gamepad: %s\n", SDL_GetError());
        return 77; /* skipped */
    }
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768);
    for (int i = 0; i < 20; i++, SDL_Delay(1))
        gp_poll_key(&code, &d);
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        SDL_JoystickSetVirtualButton(j, k[i].b, 1);
        want(&map, k[i].name, 1);
        SDL_JoystickSetVirtualButton(j, k[i].b, 0);
        want(&map, k[i].name, 0);
    }
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 32767);
    want(&map, "L2", 1);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
    want(&map, "L2", 0);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 32767);
    want(&map, "R2", 1);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768);
    want(&map, "R2", 0);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_LEFTX, -30000);
    want(&map, "LEFT", 1);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_LEFTX, 30000); /* from one side to the other: two keys */
    want(&map, "LEFT", 0);
    want(&map, "RIGHT", 1);
    SDL_JoystickSetVirtualAxis(j, SDL_CONTROLLER_AXIS_LEFTX, 0);
    want(&map, "RIGHT", 0);
    if (gp_poll_key(&code, &d))
        printf("a key too much\n"), g_bad = 1;
    static uint16_t px[640 * 480];
    PrFrame fb = { .width = 640, .height = 480, .pixels = px };
    PrRect all = { 0, 0, 640, 480 };
    gp_present(&fb, &all, 1);
    px[5] = 0xffff;
    gp_present(&fb, &all, 1);
    gp_present(&fb, &all, 1);
    SDL_JoystickClose(j);
    gp_close();
    printf(g_bad ? "pad: FAILED\n" : "pad: passed\n");
    return g_bad;
}
