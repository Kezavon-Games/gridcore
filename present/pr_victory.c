#include "pr_victory.h"

#include "pr_blit.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int pr_blast_size(int t)
{
    static const int16_t at[PR_BLAST_SIZES] = { 40, 80, 120, 160, 200, 250, 300, 350, 400, 450, 500, 550 };
    int k = -1;
    if (t >= PR_BLAST_WHITE_MS)
        return PR_BLAST_SIZES;
    while (k + 1 < PR_BLAST_SIZES && t >= at[k + 1] - 20)
        k++;
    return k;
}

/* p over *d with alpha a of 256 */
static inline void over(uint16_t *d, uint16_t p, int a)
{
    if (a >= 256) {
        *d = p;
        return;
    }
    int u = *d, q = 256 - a;
    *d = (uint16_t)((((p >> 11) * a + (u >> 11) * q + 128) >> 8) << 11 | ((((p >> 5) & 63) * a + ((u >> 5) & 63) * q + 128) >> 8) << 5 |
                    (((p & 31) * a + (u & 31) * q + 128) >> 8));
}

static inline int alpha_at(const GdImage *im, int x, int y)
{
    if (im->flags & GD_IMAGE_ALPHA4) {
        int a = (im->mask[y * ((im->width + 1) / 2) + (x >> 1)] >> (x & 1 ? 0 : 4)) & 15;
        return (a * 273 + 8) >> 4; /* 15: 256 */
    }
    return (im->mask[y * ((im->width + 7) / 8) + (x >> 3)] & (0x80 >> (x & 7))) ? 256 : 0;
}

/* the whole picture at (x, y), its alpha times k of 256 */
static void blit(const GdImage *im, int x, int y, int k, PrFrame *fb)
{
    if (k <= 0)
        return;
    for (int r = y < 0 ? -y : 0; r < im->height && y + r < fb->height; r++) {
        uint16_t *d = &fb->pixels[(y + r) * fb->width];
        if (im->flags & GD_IMAGE_ALPHA4) {
            int c0 = x < 0 ? -x : 0, c1 = x + im->width > fb->width ? fb->width - x : im->width;
            pr_row_fade4(d + x + c0, im->pixels + r * im->width, im->mask + r * ((im->width + 1) / 2), c0, c1 - c0, k);
            continue;
        }
        if (k >= 256) {
            int c0 = x < 0 ? -x : 0, c1 = x + im->width > fb->width ? fb->width - x : im->width;
            pr_row_mask1(d + x + c0, im->pixels + r * im->width, im->mask + r * ((im->width + 7) / 8), c0, c1 - c0);
            continue;
        }
        for (int c = x < 0 ? -x : 0; c < im->width && x + c < fb->width; c++) {
            int a = alpha_at(im, c, r);
            if (a)
                over(&d[x + c], im->pixels[r * im->width + c], k >= 256 ? a : (a * k) >> 8);
        }
    }
}

int pr_blast_draw(const GdPack *pack, int size, int cx, int cy, PrFrame *fb)
{
    char n[144];
    GdImage im;
    if (size < 0)
        return 0;
    if (size >= PR_BLAST_SIZES) {
        for (int i = 0; i < fb->width * fb->height; i++)
            fb->pixels[i] = 0xFFFF;
        return 0;
    }
    snprintf(n, sizeof n, "hud/victory/blast_%02d.png", size);
    if (gd_pack_find_image(pack, n, &im) < 0)
        return -1;
    /* the largest ones are cut at the pack's size: their last column and row go on */
    int cut_w = size >= PR_BLAST_SIZES / 2 && im.width >= 500, cut_h = size >= PR_BLAST_SIZES / 2 && im.height >= 440;
    for (int y = 0; y < fb->height; y++) {
        int v = abs(y - cy);
        if (v >= im.height) {
            if (!cut_h)
                continue;
            v = im.height - 1;
        }
        for (int x = 0; x < fb->width; x++) {
            int u = x >= cx ? x - cx : cx - 1 - x;
            if (u >= im.width) {
                if (!cut_w)
                    continue;
                u = im.width - 1;
            }
            int a = alpha_at(&im, u, v);
            if (a)
                over(&fb->pixels[y * fb->width + x], im.pixels[v * im.width + u], a);
        }
    }
    return 0;
}

static void board_picture(PrBoard *w, const GcState *st, uint16_t *pix)
{
    PrFrame f = { pix, 640, 480 };
    PrRect d[8];
    pr_board_invalidate(w);
    pr_board_draw(w, st, (GcPoint){ -1, -1 }, NULL, &f, d, 8);
}

/* a copy of the board with nothing of the interface on it */
static void plain(const PrBoard *b, PrBoard *work)
{
    *work = *b;
    work->shake_until = 0;
    pr_board_set_slides(work, NULL, 0);
    pr_board_set_icons(work, NULL);
    pr_board_set_danger(work, NULL);
    pr_board_set_qarcs(work, NULL, 0);
    pr_board_set_pips(work, NULL, 0);
}

void pr_board_still(const PrBoard *b, const GcState *st, PrBoard *work, uint16_t *pix)
{
    plain(b, work);
    board_picture(work, st, pix);
}

int pr_island_make(const PrBoard *b, const GcState *st, PrBoard *work, PrIsland *out)
{
    static uint16_t was[640 * 480], now[640 * 480];
    int low = 99;
    plain(b, work);
    work->origin_x = 320; /* in the middle, as the game's: no interface beside it */
    work->origin_y -= work->slide_dy;
    work->slide_at = 0;
    work->slide_dy = 0;
    work->background = 0x10C5; /* the map's sea behind it: (16, 26, 41) */
    work->time_ms += 10000; /* every tile that falls is gone */
    out->n = 0;
    for (int y = 0; y < st->height; y++)
        for (int x = 0; x < st->width; x++) {
            if (!work->fall_at[y * GC_BOARD_MAX + x])
                continue;
            int px, py;
            pr_board_tile_px(x + 1, y + 1, 1, 1, &px, &py);
            out->hole[out->n].x = (int16_t)(work->origin_x + px);
            out->hole[out->n].y = (int16_t)(work->origin_y + py);
            out->hole[out->n++].depth = (uint8_t)(x + y);
            low = x + y < low ? x + y : low;
        }
    board_picture(work, st, out->pix);
    memset(out->front, 0, sizeof out->front);
    memcpy(was, out->pix, sizeof was);
    /* the tiles away from the front: what changes was the front tile there */
    for (int d = st->width + st->height - 2; d > low; d--) {
        int any = 0;
        for (int x = 0; x < st->width; x++) {
            int y = d - x;
            if (y < 0 || y >= st->height || work->fall_at[y * GC_BOARD_MAX + x])
                continue;
            work->fall_at[y * GC_BOARD_MAX + x] = 1;
            any = 1;
        }
        if (!any)
            continue;
        board_picture(work, st, now);
        for (int i = 0; i < 640 * 480; i++)
            if (now[i] != was[i] && !out->front[i])
                out->front[i] = (uint8_t)d;
        memcpy(was, now, sizeof was);
    }
    return out->n;
}

int pr_rise_px(int t, int px_s)
{
    if (t <= 0)
        return 0;
    if (t < PR_RISE_EASE_MS)
        return (int)((int64_t)px_s * t * t / (2000 * PR_RISE_EASE_MS));
    return px_s * (t - PR_RISE_EASE_MS / 2) / 1000;
}

void pr_island_light(const GdPack *pack, const PrIsland *is, int ms, PrFrame *fb)
{
    GdImage im;
    if (ms <= 0 || gd_pack_find_image(pack, "hud/victory/column.png", &im) < 0)
        return;
    int top = PR_LIGHT_ROWS(im.height);
    if (ms < PR_LIGHT_UP_MS)
        top = (int)((float)top * sinf(1.5707963f * (float)ms / PR_LIGHT_UP_MS));
    /* a column goes on down over the holes before its own, to the front one's lower edges */
    int16_t low[640] = { 0 };
    for (int k = 0; k < is->n; k++)
        for (int c = -im.width / 2; c <= im.width / 2; c++) {
            int x = is->hole[k].x + c, y = is->hole[k].y - abs(c) * 3 / 4;
            if (x >= 0 && x < 640 && y > low[x])
                low[x] = (int16_t)y;
        }
    for (int k = 0; k < is->n; k++) {
        int x0 = is->hole[k].x - im.width / 2, y0 = is->hole[k].y - top;
        for (int r = y0 < 0 ? -y0 : 0; r < im.height && y0 + r < fb->height; r++)
            for (int c = x0 < 0 ? -x0 : 0; c < im.width && x0 + c < fb->width; c++) {
                int i = (y0 + r) * fb->width + x0 + c, a;
                if (y0 + r >= low[x0 + c])
                    continue;
                if (is->front[i] <= is->hole[k].depth && fb->pixels[i] != 0xFFFF && (a = alpha_at(&im, c, r)) != 0)
                    over(&fb->pixels[i], im.pixels[r * im.width + c], a);
            }
    }
}

void pr_white(const uint16_t *src, int white, uint16_t *out)
{
    int q = 32 - white;
    for (int i = 0; i < 640 * 480; i++) {
        uint32_t e = ((uint32_t)src[i] | (uint32_t)src[i] << 16) & 0x07E0F81Fu;
        e = ((e * (uint32_t)q + 0x07E0F81Fu * (uint32_t)white) >> 5) & 0x07E0F81Fu;
        out[i] = (uint16_t)(e | e >> 16);
    }
}

void pr_earth_draw(const GdPack *pack, int stars, int sun, int up, PrFrame *fb)
{
    /* places at the art's size, fitted to the video: the planet (0, 0), the
       sun's group from 12, 15 further in */
    static const struct {
        const char *name;
        int x, y, moves, fades;
    } part[] = { { "glow", 22, 0, 1, 1 }, { "explosion", 154, 81, 1, 0 }, { "planet", 0, 0, 0, 0 }, { "planet_glow", 0, 0, 0, 1 },
                 { "lines", -6, -3, 1, 1 } };
    GdImage im;
    if (stars) {
        gd_pack_image_at(pack, stars - 1, &im);
        for (int i = 0; i < fb->width * fb->height; i++)
            fb->pixels[i] = 0x0861;
        blit(&im, 0, 0, 256, fb);
    }
    for (size_t k = 0; k < sizeof part / sizeof part[0]; k++) {
        char n[144];
        snprintf(n, sizeof n, "hud/victory/%s.png", part[k].name);
        if (gd_pack_find_image(pack, n, &im) < 0 || (sun == 0 && part[k].moves))
            continue;
        int dx = part[k].moves ? -24 * (256 - sun) / 256 : 0, dy = part[k].moves ? -30 * (256 - sun) / 256 : 0;
        blit(&im, 2 * part[k].x + dx, 2 * part[k].y + dy - up, part[k].fades ? sun : 256, fb);
    }
}
