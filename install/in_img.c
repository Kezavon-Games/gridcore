#include "in_img.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { N = 4 }; /* sample points a pixel side */

InImg in_img_new(int w, int h)
{
    InImg a = { w, h, NULL };
    if (w > 0 && h > 0)
        a.px = calloc((size_t)w * (size_t)h, 4);
    return a;
}

void in_img_free(InImg *a)
{
    free(a->px);
    memset(a, 0, sizeof *a);
}

InImg in_img_cut(const InImg *a, int x, int y, int w, int h)
{
    InImg o = in_img_new(w, h);
    for (int r = 0; o.px && r < h; r++)
        memcpy(o.px + (size_t)r * (size_t)w * 4, a->px + ((size_t)(y + r) * (size_t)a->w + (size_t)x) * 4, (size_t)w * 4);
    return o;
}

int in_img_round(double v) { return (int)nearbyint(v); }

int in_img_scale_place(int v, double f)
{
    double x = v * f;
    return x >= 0 ? (int)(x + 0.5) : -(int)(-x + 0.5);
}

static int at_least_1(int v) { return v > 1 ? v : 1; }

/* The places in a row (or column) of n points that the N samples of each new pixel take */
static int *places(int count, int n, double f, int unit)
{
    int *p = malloc(sizeof *p * (size_t)count * N);
    for (int x = 0; p && x < count; x++)
        for (int i = 0; i < N; i++) {
            int s = (int)((x + (i + 0.5) / N) / f);
            p[x * N + i] = (s < n - 1 ? s : n - 1) * unit;
        }
    return p;
}

InImg in_img_resample(const InImg *a, double f)
{
    InImg o = in_img_new(at_least_1(in_img_round(a->w * f)), at_least_1(in_img_round(a->h * f)));
    int *xs = places(o.w, a->w, f, 4), *ys = places(o.h, a->h, f, a->w * 4);
    if (!o.px || !xs || !ys) {
        in_img_free(&o);
        goto out;
    }
    unsigned char *d = o.px;
    for (int y = 0; y < o.h; y++)
        for (int x = 0; x < o.w; x++, d += 4) {
            uint32_t r = 0, g = 0, b = 0, al = 0;
            for (int j = 0; j < N; j++) {
                const unsigned char *row = a->px + ys[y * N + j];
                for (int i = 0; i < N; i++) {
                    const unsigned char *s = row + xs[x * N + i];
                    uint32_t t = s[3];
                    r += s[0] * t, g += s[1] * t, b += s[2] * t, al += t;
                }
            }
            if (al)
                d[0] = (unsigned char)(r / al), d[1] = (unsigned char)(g / al), d[2] = (unsigned char)(b / al), d[3] = (unsigned char)(al / 16);
        }
out:
    free(xs);
    free(ys);
    return o;
}

InImg in_img_cells(const InImg *a, int cols, int rows, double fx, double fy)
{
    if (a->w < cols)
        cols = 1;
    if (a->h % rows)
        rows = 1;
    int cw = a->w / cols, ch = a->h / rows; /* a column left over is no part of a frame */
    int nw = at_least_1(in_img_round(cw * fx)), nh = at_least_1(in_img_round(ch * fy));
    InImg o = in_img_new(nw * cols, nh * rows);
    for (int y = 0; o.px && y < o.h; y++) {
        int sy = (int)((y % nh + 0.5) * ch / nh);
        const unsigned char *s = a->px + (size_t)(y / nh * ch + (sy < ch - 1 ? sy : ch - 1)) * (size_t)a->w * 4;
        unsigned char *d = o.px + (size_t)y * (size_t)o.w * 4;
        for (int x = 0; x < o.w; x++) {
            int sx = (int)((x % nw + 0.5) * cw / nw);
            memcpy(d + x * 4, s + (x / nw * cw + (sx < cw - 1 ? sx : cw - 1)) * 4, 4);
        }
    }
    return o;
}

InImg in_img_rotate(const InImg *a, double degrees)
{
    double t = degrees * (3.14159265358979323846 / 180.0), c = cos(t), s = sin(t);
    int w = a->w, h = a->h;
    int nw = (int)ceil(fabs(w * c) + fabs(h * s) - 1e-9), nh = (int)ceil(fabs(w * s) + fabs(h * c) - 1e-9);
    nw += abs(nw - w) % 2, nh += abs(nh - h) % 2; /* the middle stays on the same half pixel */
    InImg o = in_img_new(nw, nh);
    unsigned char *d = o.px;
    for (int y = 0; d && y < nh; y++)
        for (int x = 0; x < nw; x++, d += 4) {
            uint32_t r = 0, g = 0, b = 0, al = 0;
            for (int j = 0; j < N; j++)
                for (int i = 0; i < N; i++) {
                    double px = x + (i + 0.5) / 4 - (double)nw / 2, py = y + (j + 0.5) / 4 - (double)nh / 2;
                    int sx = (int)floor(px * c + py * s + (double)w / 2), sy = (int)floor(-px * s + py * c + (double)h / 2);
                    if (sx < 0 || sx >= w || sy < 0 || sy >= h)
                        continue;
                    const unsigned char *q = a->px + (sy * w + sx) * 4;
                    uint32_t v = q[3];
                    r += q[0] * v, g += q[1] * v, b += q[2] * v, al += v;
                }
            if (al)
                d[0] = (unsigned char)(r / al), d[1] = (unsigned char)(g / al), d[2] = (unsigned char)(b / al), d[3] = (unsigned char)(al / 16);
        }
    return o;
}

InImg in_img_mirror(const InImg *a)
{
    InImg o = in_img_new(a->w, a->h);
    for (int y = 0; o.px && y < a->h; y++)
        for (int x = 0; x < a->w; x++)
            memcpy(o.px + (y * a->w + x) * 4, a->px + (y * a->w + a->w - 1 - x) * 4, 4);
    return o;
}

InImg in_img_half(const InImg *a)
{
    InImg o = in_img_new(a->w / 2, a->h / 2);
    for (int y = 0; o.px && y < o.h; y++)
        for (int x = 0; x < o.w; x++)
            memcpy(o.px + (y * o.w + x) * 4, a->px + ((2 * y + 1) * a->w + 2 * x + 1) * 4, 4);
    return o;
}

InImg in_img_outline(const InImg *a)
{
    InImg o = in_img_new(a->w + 2, a->h + 2);
    #define ON(x, y) ((x) >= 0 && (x) < a->w && (y) >= 0 && (y) < a->h && a->px[((y) * a->w + (x)) * 4 + 3] >= 128)
    for (int y = -1; o.px && y <= a->h; y++)
        for (int x = -1; x <= a->w; x++) {
            unsigned char *d = o.px + ((y + 1) * o.w + x + 1) * 4;
            if (!ON(x, y) && (ON(x - 1, y) || ON(x + 1, y) || ON(x, y - 1) || ON(x, y + 1)))
                d[0] = 74, d[1] = 93, d[2] = 123, d[3] = 255;
            else if (x >= 0 && x < a->w && y >= 0 && y < a->h)
                memcpy(d, a->px + (y * a->w + x) * 4, 4);
        }
    #undef ON
    return o;
}

InImg in_img_blast(const InImg *a, double f, int most_w, int most_h)
{
    int cx = (a->w + 2) / 2, cy = a->h / 2, nw = (int)((a->w - cx) * f), nh = (int)((a->h - cy) * f);
    InImg o = in_img_new(nw < most_w ? nw : most_w, nh < most_h ? nh : most_h);
    for (int y = 0; o.px && y < o.h; y++)
        for (int x = 0; x < o.w; x++)
            memcpy(o.px + (y * o.w + x) * 4, a->px + ((cy + (int)((y + 0.5) / f)) * a->w + cx + (int)((x + 0.5) / f)) * 4, 4);
    return o;
}

void in_img_tint(InImg *a, int r, int g, int b)
{
    for (int i = 0; i < a->w * a->h; i++)
        a->px[i * 4] = (unsigned char)r, a->px[i * 4 + 1] = (unsigned char)g, a->px[i * 4 + 2] = (unsigned char)b;
}

void in_img_over(InImg *to, const InImg *a, int ox, int oy)
{
    for (int y = 0; y < a->h; y++)
        for (int x = 0; x < a->w; x++) {
            int tx = x + ox, ty = y + oy;
            const unsigned char *s = a->px + (y * a->w + x) * 4;
            if (tx < 0 || tx >= to->w || ty < 0 || ty >= to->h || !s[3])
                continue;
            unsigned char *d = to->px + (ty * to->w + tx) * 4;
            int al = s[3], da = d[3], oa = al + da * (255 - al) / 255;
            for (int c = 0; c < 3; c++)
                d[c] = (unsigned char)((s[c] * al + d[c] * da * (255 - al) / 255) / (oa > 1 ? oa : 1));
            d[3] = (unsigned char)oa;
        }
}
