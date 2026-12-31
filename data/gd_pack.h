/* gridcore data: reader for the device pack (format GCPK version 1).
 *
 * The format is written by tools/convert/pack.py (see its header comment).
 * The caller reads the whole file in one sequential block (design notes
 * section 3: slow random reads) and passes it here. The reader checks every
 * table entry once, then works in place: no heap, no copies, no file I/O.
 */
#ifndef GD_PACK_H
#define GD_PACK_H

#include <stddef.h>
#include <stdint.h>

enum {
    GD_PACK_OK = 0,
    GD_PACK_ERR_SHORT = -1,   /* file shorter than its header or tables */
    GD_PACK_ERR_MAGIC = -2,   /* not a GCPK pack */
    GD_PACK_ERR_VERSION = -3, /* other format version */
    GD_PACK_ERR_RANGE = -4,   /* an offset or size points outside the file */
    GD_PACK_ERR_IMAGE = -5,   /* bad image entry */
    GD_PACK_ERR_ANIM = -6,    /* bad animation entry */
    GD_PACK_ERR_NAME = -7,    /* bad or unsorted name */
};

enum { GD_IMAGE_HAS_LOCATION = 1, GD_IMAGE_ALPHA4 = 2 };
enum { GD_SWAP_MAX = 48, GD_TILE_ANIMS_MAX = 256 };

typedef struct {
    const char *name;        /* image path below img/, e.g. "units/player/mech_punch.png" */
    int width, height;
    int loc_x, loc_y;        /* the game's Location offset (valid with GD_IMAGE_HAS_LOCATION) */
    unsigned flags;
    const uint16_t *pixels;  /* RGB565, width * height, rows top to bottom */
    const uint8_t *mask;     /* 1 bit per pixel, rows padded to bytes, bit 7 = left; with
                                GD_IMAGE_ALPHA4: 4 bits of alpha per pixel (0 to 15), rows
                                padded to bytes, the high nibble = left */
} GdImage;

typedef struct {
    const char *name;        /* key in the game's ANIMS table */
    int image;               /* index for gd_pack_image_at */
    int pos_x2, pos_y2;      /* PosX, PosY in half pixels */
    int frames;              /* NumFrames; 0 = not set */
    int frame_w;             /* image width / frames (the floor); a one-picture animation: the image width */
    int time_ms;             /* per frame; -1 = not set */
    int height;              /* Height: rows of colour variants in the image; -1 = not set */
    int loop;                /* 0, 1; -1 = not set */
    int row;                 /* colour-variant row ("pawn:TYPE" entries; else 0) */
} GdAnim;

typedef struct {
    const uint8_t *data;
    size_t size;
    int image_count, anim_count;
    const uint8_t *images, *anims; /* raw tables, checked by gd_pack_parse */
    const char *strings;
    size_t strings_size;
    /* pictures shown with other pixels (gd_colors.h: a mech in another
       squad's colours): gd_pack_image_at gives these for their images */
    struct {
        int image;
        const uint16_t *pixels;
    } swap[GD_SWAP_MAX];
    int swap_count;
    void *swap_mem;
    uint8_t swap_bits[1024]; /* a bit for each image that has a swap (the first 8192 images) */
    /* the animations with a picture of the tile set in use (gd_pack_set_tiles), in the table's order */
    struct {
        uint16_t anim, image;
    } tile[GD_TILE_ANIMS_MAX];
    int tile_count;
} GdPack;

/* Check a pack held in memory. data must stay valid while pack is used and
   must be 2-byte aligned (pixels are used in place). Returns GD_PACK_OK or
   a negative GD_PACK_ERR_* code. */
int gd_pack_parse(GdPack *pack, const uint8_t *data, size_t size);
const char *gd_pack_error(int code);

/* A pack with the pictures of all tile sets (islands.pak): the game's animations name the
   grass set's pictures ("combat/tiles_grass/water_anim.png"); from now on they show the
   set's own picture of the same name, where the pack has one. In a pack of one island (the
   converter did it there) it changes nothing. After each gd_pack_parse. Returns the number
   of animations with another picture. */
int gd_pack_set_tiles(GdPack *pack, const char *tiles);

/* Entry by index (0 <= i < count). */
void gd_pack_image_at(const GdPack *pack, int i, GdImage *out);
void gd_pack_anim_at(const GdPack *pack, int i, GdAnim *out);

/* Entry by name (binary search). Returns its index, or -1 when absent. */
int gd_pack_find_image(const GdPack *pack, const char *name, GdImage *out);
int gd_pack_find_anim(const GdPack *pack, const char *name, GdAnim *out);

#endif
