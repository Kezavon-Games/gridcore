/* gridcore platform: button map, D-pad repeat, Menu on release (pure C). */
#include <stdio.h>
#include <string.h>

#include "gp.h"

static const char *const k_names[GP_BUTTON_COUNT] = { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y",
                                                      "L1", "R1", "L2", "R2", "SELECT", "START", "MENU" };

const char gp_default_keymap[] = "UP up\nDOWN down\nLEFT left\nRIGHT right\n"
                                 "A space\nB lctrl\nX lshift\nY lalt\n"
                                 "L1 e\nR1 t\nL2 tab\nR2 backspace\n"
                                 "SELECT rctrl\nSTART return\nMENU escape\n";

const char *gp_button_name(int button)
{
    return button >= 0 && button < GP_BUTTON_COUNT ? k_names[button] : "?";
}

int gp_button_from_name(const char *name)
{
    for (int i = 0; i < GP_BUTTON_COUNT; i++)
        if (strcmp(k_names[i], name) == 0)
            return i;
    return -1;
}

int gp_keymap_parse(GpKeyMap *map, const char *text)
{
    int unused = 0;
    map->n = 0;
    const char *p = text;
    while (*p) {
        const char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        char line[64], b[32], k[32];
        if (len < sizeof line) {
            memcpy(line, p, len);
            line[len] = '\0';
            char *hash = strchr(line, '#');
            if (hash)
                *hash = '\0';
            int got = sscanf(line, "%31s %31s", b, k);
            if (got == 2) {
                int button = gp_button_from_name(b), code = gp_key_code(k);
                if (button < 0 || code < 0)
                    unused++;
                else if (map->n == GP_MAP_MAX)
                    return -1;
                else {
                    map->code[map->n] = code;
                    map->button[map->n++] = button;
                }
            } else if (got == 1)
                unused++;
        } else
            unused++;
        p += len + (end ? 1 : 0);
    }
    return unused;
}

void gp_input_init(GpInput *in, const GpKeyMap *map)
{
    memset(in, 0, sizeof *in);
    in->map = map;
}

static void push(GpInput *in, int button, int down)
{
    if (in->count == GP_QUEUE_MAX)
        return; /* full: drop (the loop reads the queue every frame) */
    in->queue[(in->head + in->count++) % GP_QUEUE_MAX] = (GpEvent){ button, down };
}

static int is_dpad(int b) { return b <= GP_RIGHT; }

void gp_input_key(GpInput *in, int code, int down, uint64_t now)
{
    for (int i = 0; i < in->map->n; i++) {
        if (in->map->code[i] != code)
            continue;
        int b = in->map->button[i];
        if (down && !in->held[b]) {
            in->held[b] = 1;
            in->next_repeat[b] = now + GP_REPEAT_DELAY_US;
            if (b != GP_MENU)
                push(in, b, 1);
        } else if (!down && in->held[b]) {
            in->held[b] = 0;
            if (b == GP_MENU)
                push(in, b, 1);
            push(in, b, 0);
        }
    }
}

void gp_input_tick(GpInput *in, uint64_t now)
{
    for (int b = 0; b < GP_BUTTON_COUNT; b++)
        while (in->held[b] && is_dpad(b) && now >= in->next_repeat[b]) {
            push(in, b, 1);
            in->next_repeat[b] += GP_REPEAT_US;
        }
}

int gp_input_next(GpInput *in, GpEvent *ev)
{
    if (in->count == 0)
        return 0;
    *ev = in->queue[in->head];
    in->head = (in->head + 1) % GP_QUEUE_MAX;
    in->count--;
    return 1;
}
