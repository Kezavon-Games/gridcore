/* What the picture pack needs from the game's loaded scripts, as text (one line each):
 * GS_DUMP_LOCATIONS "LOC IMAGE X Y": the image offsets, each Point in the table Location
 * GS_DUMP_ANIMS "ANIM NAME IMAGE POSX POSY FRAMES ROWS TIME LOOP": each entry of ANIMS with an
 *   Image (inherited fields included; a field that is not a number is -1)
 * GS_DUMP_PAWNS "PAWN TYPE IMAGE IMAGEOFFSET": each table with a numeric Health whose Image
 *   names an entry of ANIMS */
#ifndef GS_DUMP_H
#define GS_DUMP_H

#include "gs_script.h"

enum { GS_DUMP_LOCATIONS, GS_DUMP_ANIMS, GS_DUMP_PAWNS };

/* The lines, sorted (the caller frees); *count: how many. NULL: a script error or no memory */
char *gs_dump(GsScript *gs, int what, int *count);

#endif
