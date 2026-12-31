/* gridcore data: a squad mech in another squad's colours (the game's page
 * "Customize", 2026-12-24).
 *
 * The converter paints each mech in its own squad's colours. The pack's image
 * "palette/mechs" holds the squads' colours: a row for each squad colour (the
 * game's ImageOffset, 0 to 13), eight colours in a row. gd_colors_apply makes
 * repainted copies of a mech's pictures and puts them in the place of the
 * pack's (the same image numbers and sizes; the pack's own data stays as it
 * is). The pictures at the board's scale have the exact colours: a colour for
 * a colour. The interface's pictures are averages: they are made again from
 * "src/...", the mech at the game's own size, as tools/convert/pack.py does.
 *
 * It allocates once for each call: at a screen change, never in a turn.
 */
#ifndef GD_COLORS_H
#define GD_COLORS_H

#include "gd_pack.h"

enum { GD_COLORS_KEYS = 8 };

typedef struct {
    const char *type; /* the pawn type ("PunchMech"): its entry "pawn:TYPE" gives the pictures */
    int from, to;     /* its own squad's colours, and the ones to show */
} GdColorUse;

/* The number of squad colours in the pack; 0: an older pack. */
int gd_colors_count(const GdPack *pack);

/* Shows the n mechs in their colours, and every other picture as the pack has
 * it (n 0: all as the pack has them). Returns the bytes that the copies need,
 * -1 without memory or without the pack's table (the pack is as it was made).
 * Call it again after each new gd_pack_parse of the pack. */
long gd_colors_apply(GdPack *pack, const GdColorUse *use, int n);

#endif
