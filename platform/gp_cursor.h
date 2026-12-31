/* gridcore platform: D-pad to board cursor.
 *
 * The three modes of the original game's options (its scripts, text.lua:
 * the DPAD tips): Tile Select (Up goes visually up-right), Tile Select
 * Inverted (Up goes visually up-left), Quick Select (Up / Down cycle the
 * player's units, Left / Right the enemies). On screen, tile (x, y) is at
 * (28 (x - y), 21 (x + y)): (x - 1, y) is up-left, (x, y - 1) is up-right.
 * Default: Inverted (tester choice on the device, 2026-11-03: "top left is the
 * top of the map, top right is its right side").
 */
#ifndef GP_CURSOR_H
#define GP_CURSOR_H

#include "gc_state.h"

enum {
    GP_DPAD_TILE = 1,     /* Up = up-right (x, y - 1), Right = down-right (x + 1, y) */
    GP_DPAD_INVERTED = 2, /* Up = up-left (x - 1, y), Right = up-right (x, y - 1) */
    GP_DPAD_QUICK = 3,    /* Up / Down: previous / next player unit; Left / Right: enemies */
    GP_DPAD_DEFAULT = GP_DPAD_INVERTED,
};

/* The cursor after one D-pad press (button GP_UP .. GP_RIGHT); other buttons
   return it unchanged. The result stays on the board. */
GcPoint gp_cursor_step(const GcState *st, GcPoint cur, int button, int mode);

#endif
