/* The picture pack islands.pak (GCPK, data/gd_pack.h) from the player's own game files: the
 * pictures of all six tile sets in one file, the same pixels as tools/convert/pack.py makes
 * (tools/convert/check_packs.py). gd_pack_set_tiles gives the animations an island's own
 * pictures. One picture is in memory at a time. The tables stand at the file's end, so
 * nothing is written twice. */
#ifndef IN_PACK_H
#define IN_PACK_H

typedef struct {
    const char *game;    /* the game's folder: resources/resource.dat, scripts/ */
    const char *out;     /* the folder for islands.pak */
    const char *locs, *anims, *pawns; /* the text of gridcore_script_probe --locations, --anims, --pawns */
    int step_x, step_y;  /* the board's tile step: 32, 24 (the game's own: 28, 21) */
    void (*progress)(void *ctx, int pictures); /* may be NULL */
    void *ctx;
} InPack;

typedef struct {
    int images;
    long long bytes;
    char error[200]; /* what is wrong, in words for the page */
} InPackReport;

int in_pack_make(const InPack *job, InPackReport *rep); /* 0; else rep->error */

#endif
