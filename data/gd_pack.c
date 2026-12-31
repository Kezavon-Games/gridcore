/* gridcore data: reader for the device pack (format GCPK version 1). */
#include "gd_pack.h"

#include <stdio.h>
#include <string.h>

#define HEADER_SIZE 32u
#define ENTRY_SIZE 32u

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static int16_t rds16(const uint8_t *p) { return (int16_t)rd16(p); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

const char *gd_pack_error(int code)
{
    switch (code) {
    case GD_PACK_OK: return "ok";
    case GD_PACK_ERR_SHORT: return "file too short";
    case GD_PACK_ERR_MAGIC: return "bad magic (not a GCPK pack)";
    case GD_PACK_ERR_VERSION: return "unsupported version";
    case GD_PACK_ERR_RANGE: return "data outside the file";
    case GD_PACK_ERR_IMAGE: return "bad image entry";
    case GD_PACK_ERR_ANIM: return "bad animation entry";
    case GD_PACK_ERR_NAME: return "bad or unsorted name";
    default: return "unknown error";
    }
}

/* A name: an offset in the string table with a NUL before the table end. */
static const char *name_at(const GdPack *pack, uint32_t off)
{
    if (off >= pack->strings_size)
        return NULL;
    if (!memchr(pack->strings + off, '\0', pack->strings_size - off))
        return NULL;
    return pack->strings + off;
}

static int fits(size_t size, uint32_t off, size_t len) { return off <= size && size - off >= len; }

/* The names asked for last: the pictures ask for the same few in every frame,
   and the search reads 12 places all over a file of 90 MB (2026-12-30). Only for
   the program's one thread that draws; empty again when a pack is opened. */
static struct {
    const uint8_t *table;
    int at;
    char name[72];
} g_seen[256];

int gd_pack_parse(GdPack *pack, const uint8_t *data, size_t size)
{
    const uint16_t one = 1;
    memset(pack, 0, sizeof *pack);
    memset(g_seen, 0, sizeof g_seen);
    if (size < HEADER_SIZE)
        return GD_PACK_ERR_SHORT;
    if (memcmp(data, "GCPK", 4) != 0)
        return GD_PACK_ERR_MAGIC;
    /* Pixels are used in place: the pack and the device are little-endian. */
    if (rd32(data + 4) != 1 || *(const uint8_t *)&one != 1)
        return GD_PACK_ERR_VERSION;
    uint32_t n_img = rd32(data + 8), n_anim = rd32(data + 12);
    uint32_t img_off = rd32(data + 16), anim_off = rd32(data + 20);
    uint32_t str_off = rd32(data + 24), str_size = rd32(data + 28);
    if (n_img > 65535u || n_anim > 65535u)
        return GD_PACK_ERR_RANGE;
    if (!fits(size, img_off, (size_t)n_img * ENTRY_SIZE) || !fits(size, anim_off, (size_t)n_anim * ENTRY_SIZE) ||
        !fits(size, str_off, str_size))
        return GD_PACK_ERR_SHORT;
    pack->data = data;
    pack->size = size;
    pack->image_count = (int)n_img;
    pack->anim_count = (int)n_anim;
    pack->images = data + img_off;
    pack->anims = data + anim_off;
    pack->strings = (const char *)(data + str_off);
    pack->strings_size = str_size;

    const char *prev = NULL;
    for (uint32_t i = 0; i < n_img; i++) {
        const uint8_t *e = pack->images + i * ENTRY_SIZE;
        const char *name = name_at(pack, rd32(e));
        if (!name || (prev && strcmp(prev, name) >= 0))
            goto bad_name;
        prev = name;
        size_t w = rd16(e + 4), h = rd16(e + 6);
        uint32_t pix = rd32(e + 16), mask = rd32(e + 20);
        unsigned flags = rd16(e + 12);
        if (w == 0 || h == 0 || flags > (GD_IMAGE_HAS_LOCATION | GD_IMAGE_ALPHA4))
            goto bad_image;
        if (pix % 4 || mask % 4 || ((uintptr_t)data) % 2)
            goto bad_range;
        size_t stride = flags & GD_IMAGE_ALPHA4 ? (w + 1) / 2 : (w + 7) / 8;
        if (!fits(size, pix, w * h * 2u) || !fits(size, mask, stride * h))
            goto bad_range;
    }
    prev = NULL;
    for (uint32_t i = 0; i < n_anim; i++) {
        const uint8_t *e = pack->anims + i * ENTRY_SIZE;
        const char *name = name_at(pack, rd32(e));
        if (!name || (prev && strcmp(prev, name) >= 0))
            goto bad_name;
        prev = name;
        uint32_t image = rd32(e + 4);
        unsigned frames = rd16(e + 12), frame_w = rd16(e + 14), loop = e[20];
        if (image >= n_img || (loop > 1 && loop != 0xFF))
            goto bad_anim;
        if (frame_w) {
            unsigned w = rd16(pack->images + image * ENTRY_SIZE + 4);
            if (frames == 0 || frame_w * frames > w) /* a leftover column is allowed (mech_laser_a.png: 173 for 4 frames of 43) */
                goto bad_anim;
        }
    }
    return GD_PACK_OK;

bad_name:
    memset(pack, 0, sizeof *pack);
    return GD_PACK_ERR_NAME;
bad_image:
    memset(pack, 0, sizeof *pack);
    return GD_PACK_ERR_IMAGE;
bad_range:
    memset(pack, 0, sizeof *pack);
    return GD_PACK_ERR_RANGE;
bad_anim:
    memset(pack, 0, sizeof *pack);
    return GD_PACK_ERR_ANIM;
}

void gd_pack_image_at(const GdPack *pack, int i, GdImage *out)
{
    const uint8_t *e = pack->images + (size_t)i * ENTRY_SIZE;
    out->name = pack->strings + rd32(e);
    out->width = rd16(e + 4);
    out->height = rd16(e + 6);
    out->loc_x = rds16(e + 8);
    out->loc_y = rds16(e + 10);
    out->flags = rd16(e + 12);
    out->pixels = (const uint16_t *)(const void *)(pack->data + rd32(e + 16));
    out->mask = pack->data + rd32(e + 20);
    if (pack->swap_count > 0 && i / 8 < (int)sizeof pack->swap_bits && pack->swap_bits[i / 8] >> (i % 8) & 1)
        for (int k = 0; k < pack->swap_count; k++)
            if (pack->swap[k].image == i)
                out->pixels = pack->swap[k].pixels;
}

int gd_pack_set_tiles(GdPack *pack, const char *tiles)
{
    static const char GRASS[] = "combat/tiles_grass/";
    char own[160];
    pack->tile_count = 0;
    if (!tiles || strcmp(tiles, "grass") == 0)
        return 0;
    for (int i = 0; i < pack->anim_count && pack->tile_count < GD_TILE_ANIMS_MAX; i++) {
        const uint8_t *e = pack->anims + (size_t)i * ENTRY_SIZE;
        const char *name = pack->strings + rd32(pack->images + (size_t)rd32(e + 4) * ENTRY_SIZE), *at = strstr(name, GRASS);
        if (!at || snprintf(own, sizeof own, "%.*scombat/tiles_%s/%s", (int)(at - name), name, tiles, at + sizeof GRASS - 1) >= (int)sizeof own)
            continue;
        int k = gd_pack_find_image(pack, own, NULL);
        if (k < 0)
            continue;
        pack->tile[pack->tile_count].anim = (uint16_t)i;
        pack->tile[pack->tile_count++].image = (uint16_t)k;
    }
    return pack->tile_count;
}

static int tile_image(const GdPack *pack, int anim) /* -1: the table's own */
{
    int lo = 0, hi = pack->tile_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (pack->tile[mid].anim == anim)
            return pack->tile[mid].image;
        if (pack->tile[mid].anim < anim)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

void gd_pack_anim_at(const GdPack *pack, int i, GdAnim *out)
{
    const uint8_t *e = pack->anims + (size_t)i * ENTRY_SIZE;
    out->name = pack->strings + rd32(e);
    out->image = (int)rd32(e + 4);
    out->pos_x2 = rds16(e + 8);
    out->pos_y2 = rds16(e + 10);
    out->frames = rd16(e + 12);
    out->frame_w = rd16(e + 14);
    out->time_ms = rd16(e + 16) == 0xFFFF ? -1 : rd16(e + 16);
    out->height = rds16(e + 18);
    out->loop = e[20] == 0xFF ? -1 : e[20];
    out->row = e[21];
    int own = tile_image(pack, i);
    if (own >= 0) {
        int w = rd16(pack->images + (size_t)own * ENTRY_SIZE + 4);
        out->image = own;
        out->frame_w = out->frames > 1 && w >= out->frames ? w / out->frames : 0;
    }
    /* a one-picture animation is stored "not split" (frame_w 0): its frame is
       the whole image (2026-12-19: the board skipped every such animation,
       e.g. the Electric Whip's Lightning_Hit and Lightning_Attack_N) */
    if (out->frame_w == 0 && out->frames == 1 && out->image >= 0 && out->image < pack->image_count) {
        GdImage im;
        gd_pack_image_at(pack, out->image, &im);
        out->frame_w = im.width;
    }
}

static int find_new(const uint8_t *table, int count, const char *strings, const char *name);

static int find(const uint8_t *table, int count, const char *strings, const char *name)
{
    uint32_t h = 2166136261u;
    size_t len = 0;
    for (; name[len]; len++)
        h = (h ^ (uint8_t)name[len]) * 16777619u;
    if (len >= sizeof g_seen[0].name)
        return find_new(table, count, strings, name);
    unsigned slot = (h ^ h >> 13) & 255u;
    if (g_seen[slot].table != table || memcmp(g_seen[slot].name, name, len + 1) != 0) {
        g_seen[slot].at = find_new(table, count, strings, name);
        g_seen[slot].table = table;
        memcpy(g_seen[slot].name, name, len + 1);
    }
    return g_seen[slot].at;
}

static int find_new(const uint8_t *table, int count, const char *strings, const char *name)
{
    int lo = 0, hi = count - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        int c = strcmp(strings + rd32(table + (size_t)mid * ENTRY_SIZE), name);
        if (c == 0)
            return mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

int gd_pack_find_image(const GdPack *pack, const char *name, GdImage *out)
{
    int i = find(pack->images, pack->image_count, pack->strings, name);
    if (i >= 0 && out)
        gd_pack_image_at(pack, i, out);
    return i;
}

int gd_pack_find_anim(const GdPack *pack, const char *name, GdAnim *out)
{
    int i = find(pack->anims, pack->anim_count, pack->strings, name);
    if (i >= 0 && out)
        gd_pack_anim_at(pack, i, out);
    return i;
}
