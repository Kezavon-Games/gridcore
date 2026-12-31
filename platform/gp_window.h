/* gridcore platform: the SDL2 window, for gp_sdl2.c and gridcore_screen. */
#ifndef GP_WINDOW_H
#define GP_WINDOW_H

#include "pr_blit.h"

int gp_window_open(void); /* 0, or -1. GRIDCORE_FULLSCREEN: the whole screen, a cursor is not shown */
void gp_window_update(const uint16_t *px, int width, const PrRect *rects, int n); /* parts of the picture, then show */
void gp_window_show(void); /* the same picture again */
void gp_window_close(void);

#endif
