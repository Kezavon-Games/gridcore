/* gridcore platform: key names of the SDL backends (SDL 1.2 and SDL2 share
 * the SDLK_ names; the values differ, so each backend includes this table
 * after its own SDL header). */
#ifndef GP_KEYS_SDL_H
#define GP_KEYS_SDL_H

#include <string.h>

static const struct {
    const char *name;
    int code;
} k_keys[] = {
    { "up", SDLK_UP }, { "down", SDLK_DOWN }, { "left", SDLK_LEFT }, { "right", SDLK_RIGHT },
    { "space", SDLK_SPACE }, { "lctrl", SDLK_LCTRL }, { "rctrl", SDLK_RCTRL }, { "lshift", SDLK_LSHIFT },
    { "rshift", SDLK_RSHIFT }, { "lalt", SDLK_LALT }, { "ralt", SDLK_RALT }, { "tab", SDLK_TAB },
    { "backspace", SDLK_BACKSPACE }, { "return", SDLK_RETURN }, { "escape", SDLK_ESCAPE }, { "home", SDLK_HOME },
    { "a", SDLK_a }, { "b", SDLK_b }, { "c", SDLK_c }, { "d", SDLK_d }, { "e", SDLK_e }, { "f", SDLK_f },
    { "g", SDLK_g }, { "h", SDLK_h }, { "i", SDLK_i }, { "j", SDLK_j }, { "k", SDLK_k }, { "l", SDLK_l },
    { "m", SDLK_m }, { "n", SDLK_n }, { "o", SDLK_o }, { "p", SDLK_p }, { "q", SDLK_q }, { "r", SDLK_r },
    { "s", SDLK_s }, { "t", SDLK_t }, { "u", SDLK_u }, { "v", SDLK_v }, { "w", SDLK_w }, { "x", SDLK_x },
    { "y", SDLK_y }, { "z", SDLK_z },
};

int gp_key_code(const char *name)
{
    for (size_t i = 0; i < sizeof k_keys / sizeof k_keys[0]; i++)
        if (strcmp(k_keys[i].name, name) == 0)
            return k_keys[i].code;
    return -1;
}

const char *gp_key_name(int code)
{
    for (size_t i = 0; i < sizeof k_keys / sizeof k_keys[0]; i++)
        if (k_keys[i].code == code)
            return k_keys[i].name;
    return "?";
}

#endif
