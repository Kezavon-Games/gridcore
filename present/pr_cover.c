#include "pr_cover.h"

enum { W = PR_COVER_W, H = PR_COVER_H, LAYERS = 4, WORDS = 4, TITLE_W = 200, TITLE_Y = 10, LINE_GAP = 2, WORD_GAP = 5 };

static int alpha(const GdImage *im, int x, int y) /* 0 to 15 */
{
    if (!im->mask)
        return 15;
    if (im->flags & GD_IMAGE_ALPHA4)
        return im->mask[y * ((im->width + 1) / 2) + x / 2] >> (x & 1 ? 0 : 4) & 15;
    return im->mask[y * ((im->width + 7) / 8) + x / 8] >> (7 - (x & 7)) & 1 ? 15 : 0;
}

/* the pixel (x, y) of im over c (red, green, blue, 0 to 1); its alpha, 0 to 1 */
static float over(const GdImage *im, int x, int y, float c[3])
{
    if (x < 0 || y < 0 || x >= im->width || y >= im->height)
        return 0;
    const float a = (float)alpha(im, x, y) / 15;
    const uint16_t p = im->pixels[y * im->width + x];
    const float in[3] = { (float)(p >> 11) / 31, (float)(p >> 5 & 63) / 63, (float)(p & 31) / 31 };
    for (int k = 0; k < 3; k++)
        c[k] += (in[k] - c[k]) * a;
    return a;
}

/* the mean of the n layers (each at the lower right corner of the first) over the square of
   side s at (x0, y0): out is what they give with nothing under them, the result their alpha */
static float mean(const GdImage *im, int n, float x0, float y0, float s, float out[3])
{
    float all = 0, cover = 0;
    out[0] = out[1] = out[2] = 0;
    for (int y = (int)y0; (float)y < y0 + s; y++)
        for (int x = (int)x0; (float)x < x0 + s; x++) {
            const float l = (float)x > x0 ? (float)x : x0, r = (float)(x + 1) < x0 + s ? (float)(x + 1) : x0 + s;
            const float t = (float)y > y0 ? (float)y : y0, b = (float)(y + 1) < y0 + s ? (float)(y + 1) : y0 + s;
            const float part = (r - l) * (b - t);
            float c[3] = { 0, 0, 0 }, clear = 1;
            for (int k = 0; k < n; k++)
                clear *= 1 - over(&im[k], x - im[0].width + im[k].width, y - im[0].height + im[k].height, c);
            for (int k = 0; k < 3; k++)
                out[k] += c[k] * part;
            cover += (1 - clear) * part, all += part;
        }
    for (int k = 0; k < 3; k++)
        out[k] /= all;
    return cover / all;
}

typedef struct {
    int x0, x1, y0, y1;
} Word;

static int column_empty(const GdImage *t, int x)
{
    for (int y = 0; y < t->height; y++)
        if (alpha(t, x, y) > 1)
            return 0;
    return 1;
}

/* the title's words: between them WORD_GAP empty columns or more. The number; more than
   WORDS: the title in one piece */
static int words(const GdImage *t, Word w[WORDS])
{
    int n = 0, end = -WORD_GAP; /* the last column with something */
    for (int x = 0; x < t->width; x++) {
        if (column_empty(t, x))
            continue;
        if (n == 0 || x - end > WORD_GAP) {
            if (n == WORDS) {
                w[0] = (Word){ w[0].x0, t->width, 0, 0 };
                n = 1;
                break;
            }
            w[n++].x0 = x;
        }
        w[n - 1].x1 = x + 1, end = x;
    }
    for (int k = 0; k < n; k++) {
        w[k].y0 = t->height, w[k].y1 = 0;
        for (int y = 0; y < t->height; y++)
            for (int x = w[k].x0; x < w[k].x1; x++)
                if (alpha(t, x, y) > 1) {
                    w[k].y0 = y < w[k].y0 ? y : w[k].y0, w[k].y1 = y + 1;
                    break;
                }
    }
    return n;
}

static uint16_t pixel(const float c[3])
{
    return (uint16_t)((int)(c[0] * 31 + 0.5f) << 11 | (int)(c[1] * 63 + 0.5f) << 5 | (int)(c[2] * 31 + 0.5f));
}

int pr_cover(const GdPack *pack, uint16_t out[W * H])
{
    static const char *const NAME[LAYERS] = { "hud/main_menus/bg0.png", "hud/main_menus/bg1.png", "hud/main_menus/bg2.png", "hud/main_menus/bg3.png" };
    GdImage bg[LAYERS], t;
    Word w[WORDS];
    for (int k = 0; k < LAYERS; k++)
        if (gd_pack_find_image(pack, NAME[k], &bg[k]) < 0)
            return -1;
    if (gd_pack_find_image(pack, "hud/main_menus/title_large.png", &t) < 0)
        return -1;
    const float s = (float)bg[0].height / H, left = (float)bg[0].width - W * s; /* its right side: the mech */
    const int n = words(&t, w);
    if (left < 0 || n == 0)
        return -1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float c[3];
            mean(bg, LAYERS, left + (float)x * s, (float)y * s, s, c);
            out[y * W + x] = pixel(c);
        }
    int most = 1;
    for (int k = 0; k < n; k++)
        most = w[k].x1 - w[k].x0 > most ? w[k].x1 - w[k].x0 : most;
    const float f = (float)most / TITLE_W;
    int top = TITLE_Y;
    for (int k = 0; k < n; k++) {
        const int ww = (int)((float)(w[k].x1 - w[k].x0) / f + 0.5f), wh = (int)((float)(w[k].y1 - w[k].y0) / f + 0.5f);
        for (int y = 0; y < wh && top + y < H; y++)
            for (int x = 0; x < ww; x++) {
                float c[3];
                const float a = mean(&t, 1, (float)w[k].x0 + (float)x * f, (float)w[k].y0 + (float)y * f, f, c);
                uint16_t *p = &out[(top + y) * W + (W - ww) / 2 + x];
                const float under[3] = { (float)(*p >> 11) / 31, (float)(*p >> 5 & 63) / 63, (float)(*p & 31) / 31 };
                for (int i = 0; i < 3; i++)
                    c[i] += under[i] * (1 - a);
                *p = pixel(c);
            }
        top += wh + LINE_GAP;
    }
    return 0;
}
