/* The picture beside the game's name in the handheld's list of games: the scene of the
 * main menu, upright, with the words of the title one under the other. Made from the
 * player's own picture pack; the download has no picture. */
#ifndef PR_COVER_INCLUDED
#define PR_COVER_INCLUDED

#include "../data/gd_pack.h"

enum { PR_COVER_W = 240, PR_COVER_H = 360 };

/* RGB565 rows into out; 0, or -1: the pack lacks the scene or the title */
int pr_cover(const GdPack *pack, uint16_t out[PR_COVER_W * PR_COVER_H]);

#endif
