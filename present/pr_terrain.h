/* gridcore present: floor image per terrain value and tile set (G7 step 2). */
#ifndef PR_TERRAIN_H
#define PR_TERRAIN_H

#include "pr_board.h"

#define PR_NAME_LEN 64

/* The floor names of a tile set (e.g. "acid"); buf holds the strings. */
typedef struct {
    char s[3][PR_TERRAIN_MAX][PR_NAME_LEN];
    char rubble[PR_NAME_LEN];
    char water[PR_NAME_LEN];
} PrFloorBuf;
void pr_floor_names(const char *tileset, PrFloorNames *names, PrFloorBuf *buf);

#endif
