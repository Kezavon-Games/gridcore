/* gridcore platform: the picture for the Miyoo's game switcher (Menu in a
 * game; tester 2026-12-28). The switcher and its LOADING screen show
 * <romScreens>/<number>.png, the number being a hash of the path in the recent
 * games list. RetroArch's games get theirs from the system; a port must
 * write its own when it ends. */
#ifndef GP_SHOT_H
#define GP_SHOT_H

#include <stdint.h>

/* the switcher's number for a path of more than 8 characters (0 for a shorter one):
   FNV1A_Pippip_Yurii, checked with 397 pictures of the tester's card (2026-12-28) */
uint32_t gp_shot_hash(const char *path);
/* an RGB565 picture as a PNG (8-bit RGBA as the system's own, no heap); written
   beside FILE first, then renamed. 0, or -1. */
int gp_shot_png(const char *file, const uint16_t *px, int w, int h);
/* GRIDCORE_SHOT_DIR and GRIDCORE_SHOT_ROM (run.sh; paths with '|' between them): the
   picture under the number of each path. The number of files written; 0 without the variables. */
int gp_shot_write(const uint16_t *px, int w, int h);

#endif
