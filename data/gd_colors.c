/* gridcore data: a squad mech in another squad's colours. See gd_colors.h. */
#include "gd_colors.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int row_of(const GdPack *pack, int k, uint16_t out[GD_COLORS_KEYS])
{
    GdImage im;
    if (gd_pack_find_image(pack, "palette/mechs", &im) < 0 || im.width != GD_COLORS_KEYS || k < 0 || k >= im.height)
        return -1;
    memcpy(out, im.pixels + k * GD_COLORS_KEYS, GD_COLORS_KEYS * sizeof *out);
    return 0;
}

int gd_colors_count(const GdPack *pack)
{
    GdImage im;
    return pack && gd_pack_find_image(pack, "palette/mechs", &im) >= 0 && im.width == GD_COLORS_KEYS ? im.height : 0;
}

static int visible(const GdImage *im, int x, int y, int least) /* alpha (0 to 15) of a pixel at least this */
{
    if (im->flags & GD_IMAGE_ALPHA4) {
        uint8_t b = im->mask[(size_t)y * (size_t)((im->width + 1) / 2) + (size_t)(x / 2)];
        return (x & 1 ? b & 15 : b >> 4) >= least;
    }
    return (im->mask[(size_t)y * (size_t)((im->width + 7) / 8) + (size_t)(x / 8)] & (0x80 >> (x % 8))) != 0;
}

static void repaint(const GdImage *im, const uint16_t *from, const uint16_t *to, uint16_t *out)
{
    size_t n = (size_t)im->width * (size_t)im->height;
    for (size_t i = 0; i < n; i++) {
        uint16_t p = im->pixels[i];
        for (int k = 0; k < GD_COLORS_KEYS; k++)
            if (p == from[k]) {
                p = to[k];
                break;
            }
        out[i] = p;
    }
}

/* im made again from src (the game's own size): each pixel the average of
   4 x 4 sample points (pack.py resample). edge 1: im has the interface's
   outline round it (pack.py outlined): those pixels stay. */
static void average(const GdImage *im, const GdImage *src, int edge, const uint16_t *from, const uint16_t *to, uint16_t *out)
{
    int w = im->width - 2 * edge, h = im->height - 2 * edge;
    double f = (double)w / src->width;
    /* the converter's factor, not the rounded size's: hud 0.75, row 0.9, hudbig 1.75 */
    static const double FACTORS[] = { 0.75, 0.9, 1.75 };
    for (size_t k = 0; k < sizeof FACTORS / sizeof FACTORS[0]; k++)
        if (f - FACTORS[k] < 0.6 / src->width && FACTORS[k] - f < 0.6 / src->width)
            f = FACTORS[k];
    memcpy(out, im->pixels, (size_t)im->width * (size_t)im->height * sizeof *out);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            if (!visible(im, x + edge, y + edge, edge ? 8 : 1))
                continue;
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) {
                    int sx = (int)((x + (i + 0.5) / 4) / f), sy = (int)((y + (j + 0.5) / 4) / f);
                    sx = sx < src->width ? sx : src->width - 1;
                    sy = sy < src->height ? sy : src->height - 1;
                    if (!visible(src, sx, sy, 8))
                        continue;
                    uint16_t p = src->pixels[sy * src->width + sx];
                    for (int k = 0; k < GD_COLORS_KEYS; k++)
                        if (p == from[k]) {
                            p = to[k];
                            break;
                        }
                    unsigned pr = p >> 11, pg = (p >> 5) & 63, pb = p & 31;
                    r += pr << 3 | pr >> 2, g += pg << 2 | pg >> 4, b += pb << 3 | pb >> 2, n++;
                }
            if (n == 0 || (edge && n < 9)) /* 255 n / 16 below 128: an outline pixel is here */
                continue;
            r /= n, g /= n, b /= n;
            out[(y + edge) * im->width + x + edge] = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
        }
}

typedef struct {
    int image, src; /* the pack's image; its source, -1: a colour for a colour */
    int edge, use;
} Item;

static int add(Item *it, int n, int image, int src, int edge, int use)
{
    if (image < 0 || n >= GD_SWAP_MAX)
        return n;
    for (int k = 0; k < n; k++)
        if (it[k].image == image)
            return n;
    it[n] = (Item){ image, src, edge, use };
    return n + 1;
}

long gd_colors_apply(GdPack *pack, const GdColorUse *use, int n)
{
    Item it[GD_SWAP_MAX];
    int count = 0;
    pack->swap_count = 0;
    free(pack->swap_mem);
    pack->swap_mem = NULL;
    memset(pack->swap_bits, 0, sizeof pack->swap_bits);
    if (n > 0 && gd_colors_count(pack) == 0)
        return -1;
    for (int u = 0; u < n; u++) {
        char name[128], stem[96], base[96];
        GdAnim an;
        GdImage im;
        if (use[u].from == use[u].to)
            continue;
        snprintf(name, sizeof name, "pawn:%.60s", use[u].type);
        if (gd_pack_find_anim(pack, name, &an) < 0)
            continue;
        gd_pack_image_at(pack, an.image, &im);
        if (!strstr(im.name, "units/player/"))
            continue;
        snprintf(stem, sizeof stem, "%s", im.name);
        size_t l = strlen(stem);
        if (l > 6 && strcmp(stem + l - 6, "_a.png") == 0)
            stem[l - 6] = '\0';
        else if (l > 4)
            stem[l - 4] = '\0';
        l = strlen(stem);
        /* the mech's pictures on the board: STEM.png, STEM_a.png ... (the names are sorted) */
        int lo = 0, hi = pack->image_count;
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            gd_pack_image_at(pack, mid, &im);
            if (strcmp(im.name, stem) < 0)
                lo = mid + 1;
            else
                hi = mid;
        }
        for (int k = lo; k < pack->image_count; k++) {
            gd_pack_image_at(pack, k, &im);
            if (strncmp(im.name, stem, l) != 0)
                break;
            if (im.name[l] == '.' || im.name[l] == '_')
                count = add(it, count, k, -1, 0, u);
        }
        snprintf(base, sizeof base, "%.88s_ns.png", stem);
        snprintf(name, sizeof name, "src/%s", base);
        int src = gd_pack_find_image(pack, name, NULL);
        for (int k = 0; k < 2 && src >= 0; k++) {
            snprintf(name, sizeof name, "%s/%s", k ? "row" : "hud", base);
            count = add(it, count, gd_pack_find_image(pack, name, NULL), src, 1, u);
        }
        snprintf(name, sizeof name, "src/mech/%.60s.png", use[u].type);
        src = gd_pack_find_image(pack, name, NULL);
        snprintf(name, sizeof name, "hudbig/mech/%.60s.png", use[u].type);
        if (src >= 0)
            count = add(it, count, gd_pack_find_image(pack, name, NULL), src, 0, u);
    }
    if (count == 0)
        return 0;
    size_t px = 0;
    for (int k = 0; k < count; k++) {
        GdImage im;
        gd_pack_image_at(pack, it[k].image, &im);
        px += (size_t)im.width * (size_t)im.height;
    }
    uint16_t *mem = malloc(px * sizeof *mem), *at = mem;
    if (!mem)
        return -1;
    int done = 0;
    for (int k = 0; k < count; k++) {
        uint16_t from[GD_COLORS_KEYS], to[GD_COLORS_KEYS];
        GdImage im, src;
        if (it[k].image / 8 >= (int)sizeof pack->swap_bits || row_of(pack, use[it[k].use].from, from) != 0 ||
            row_of(pack, use[it[k].use].to, to) != 0)
            continue;
        gd_pack_image_at(pack, it[k].image, &im);
        if (it[k].src < 0)
            repaint(&im, from, to, at);
        else {
            gd_pack_image_at(pack, it[k].src, &src);
            average(&im, &src, it[k].edge, from, to, at);
        }
        pack->swap[done].image = it[k].image;
        pack->swap[done++].pixels = at;
        at += (size_t)im.width * (size_t)im.height;
    }
    /* from here gd_pack_image_at gives the copies */
    for (int k = 0; k < done; k++)
        pack->swap_bits[pack->swap[k].image / 8] |= (uint8_t)(1u << (pack->swap[k].image % 8));
    pack->swap_mem = mem;
    pack->swap_count = done;
    return (long)(px * sizeof *mem);
}
