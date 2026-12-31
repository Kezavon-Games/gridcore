#include "pr_cap.h"

#include <stdio.h>
#include <string.h>

#define CAP_NAMES 32
static struct {
    const char *name;
    long count;
} g_caps[CAP_NAMES];

void pr_cap_full(const char *name)
{
    for (int k = 0; k < CAP_NAMES; k++) {
        if (g_caps[k].name && strcmp(g_caps[k].name, name) == 0) {
            g_caps[k].count++;
            return;
        }
        if (!g_caps[k].name) {
            g_caps[k].name = name;
            g_caps[k].count = 1;
            fprintf(stderr, "capacity: %s full\n", name);
            return;
        }
    }
}

