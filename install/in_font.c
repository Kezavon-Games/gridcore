#include "in_font.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { SS = 4, STEPS = 8 }; /* samples a pixel side; points of a curve */

static uint32_t u16(const InFont *f, size_t at) { return at + 2 <= f->n ? (uint32_t)(f->d[at] << 8 | f->d[at + 1]) : 0; }
static int s16(const InFont *f, size_t at) { return (int16_t)u16(f, at); }
static uint32_t u32(const InFont *f, size_t at) { return u16(f, at) << 16 | u16(f, at + 2); }
static int whole(double v) { return (int)nearbyint(v); } /* halves to the even number */

int in_font_open(InFont *f, const unsigned char *data, size_t n)
{
    memset(f, 0, sizeof *f);
    f->d = data, f->n = n;
    int tables = (int)u16(f, 4);
    for (int i = 0; i < tables && 28 + 16 * (size_t)i <= n; i++) {
        const unsigned char *t = data + 12 + 16 * i;
        uint32_t at = u32(f, 20 + 16 * (size_t)i);
        if (at >= n)
            continue;
        if (!memcmp(t, "head", 4)) f->head = at;
        if (!memcmp(t, "hhea", 4)) f->hhea = at;
        if (!memcmp(t, "cmap", 4)) f->cmap = at;
        if (!memcmp(t, "hmtx", 4)) f->hmtx = at;
        if (!memcmp(t, "loca", 4)) f->loca = at;
        if (!memcmp(t, "glyf", 4)) f->glyf = at;
    }
    if (!f->head || !f->hhea || !f->cmap || !f->hmtx || !f->loca || !f->glyf)
        return -1;
    f->upem = (int)u16(f, f->head + 18);
    f->long_loca = s16(f, f->head + 50) == 1;
    f->ascent = s16(f, f->hhea + 4), f->descent = s16(f, f->hhea + 6);
    f->nhm = (int)u16(f, f->hhea + 34);
    int subs = (int)u16(f, f->cmap + 2);
    for (int i = 0; i < subs && !f->sub; i++) {
        uint32_t at = f->cmap + u32(f, f->cmap + 8 + 8 * (size_t)i);
        if (at < n && u16(f, at) == 4)
            f->sub = at;
    }
    return f->upem > 0 && f->nhm > 0 && f->sub ? 0 : -1;
}

static int glyph_of(const InFont *f, int c) /* -1: the font has no such character */
{
    uint32_t seg2 = u16(f, f->sub + 6);
    for (uint32_t k = 0; k < seg2; k += 2) {
        size_t end = f->sub + 14 + k, start = f->sub + 16 + seg2 + k, delta = start + seg2, ro = delta + seg2;
        if (c > (int)u16(f, end) || c < (int)u16(f, start))
            continue;
        uint32_t r = u16(f, ro);
        if (!r)
            return (int)((uint32_t)(c + (int)u16(f, delta)) & 0xFFFF);
        uint32_t g = u16(f, ro + r + 2 * (size_t)(c - (int)u16(f, start)));
        return g ? (int)((g + u16(f, delta)) & 0xFFFF) : 0;
    }
    return -1;
}

typedef struct { double x, y; } Pt;
typedef struct { Pt *p; int n, cap, *end, ends, endcap, fail; } Poly; /* closed lines; end[k]: past the last point of the k-th */

static void point(Poly *o, double x, double y)
{
    if (o->n == o->cap) {
        Pt *p = realloc(o->p, sizeof *p * (size_t)(o->cap = o->cap * 2 + 64));
        if (!p) {
            o->fail = 1, o->cap = o->n;
            return;
        }
        o->p = p;
    }
    o->p[o->n++] = (Pt){ x, y };
}

static void close_line(Poly *o)
{
    if (o->ends == o->endcap) {
        int *e = realloc(o->end, sizeof *e * (size_t)(o->endcap = o->endcap * 2 + 16));
        if (!e) {
            o->fail = 1, o->endcap = o->ends;
            return;
        }
        o->end = e;
    }
    o->end[o->ends++] = o->n;
}

typedef struct { double x, y; int on; } Node;

static void flatten(Poly *o, Node *q, int n) /* q: room for one more */
{
    if (n == 0)
        return;
    int s = 0;
    while (s < n && !q[s].on)
        s++;
    if (s == n) { /* no point on the line: start between the first two */
        Node a = q[0], b = q[1 % n];
        memmove(q + 1, q + 1, sizeof *q * (size_t)(n - 1));
        q[n] = a;
        q[0] = (Node){ (a.x + b.x) / 2, (a.y + b.y) / 2, 1 };
        n++, s = 0;
    }
    #define Q(i) q[(s + (i)) % n]
    Node cur = Q(0);
    point(o, cur.x, cur.y);
    for (int i = 1; i <= n;) {
        Node p = Q(i % n);
        if (p.on) {
            point(o, p.x, p.y);
            cur = p, i++;
            continue;
        }
        Node nx = Q((i + 1) % n), e = nx.on ? nx : (Node){ (p.x + nx.x) / 2, (p.y + nx.y) / 2, 1 };
        for (int k = 1; k <= STEPS; k++) {
            double t = (double)k / STEPS, u = 1 - t;
            point(o, u * u * cur.x + 2 * u * t * p.x + t * t * e.x, u * u * cur.y + 2 * u * t * p.y + t * t * e.y);
        }
        cur = e;
        i += nx.on ? 2 : 1;
    }
    #undef Q
    close_line(o);
}

static void outline(const InFont *f, int g, int dx, int dy, int depth, Poly *o)
{
    uint32_t a = f->long_loca ? u32(f, f->loca + 4 * (size_t)g) : 2 * u16(f, f->loca + 2 * (size_t)g);
    uint32_t b = f->long_loca ? u32(f, f->loca + 4 * (size_t)g + 4) : 2 * u16(f, f->loca + 2 * (size_t)g + 2);
    size_t p = (size_t)f->glyf + a;
    if (a == b || p + 10 > f->n || depth > 6)
        return;
    int nc = s16(f, p);
    if (nc < 0) {
        size_t q = p + 10;
        for (uint32_t fl = 0x20; fl & 0x20 && q + 4 <= f->n;) {
            fl = u16(f, q);
            int gi = (int)u16(f, q + 2), x, y;
            q += 4;
            if (fl & 1)
                x = s16(f, q), y = s16(f, q + 2), q += 4;
            else
                x = (int8_t)(u16(f, q) >> 8), y = (int8_t)(u16(f, q) & 255), q += 2;
            q += fl & 8 ? 2 : fl & 0x40 ? 4 : fl & 0x80 ? 8 : 0;
            outline(f, gi, dx + x, dy + y, depth + 1, o);
        }
        return;
    }
    if (nc == 0)
        return;
    int n = (int)u16(f, p + 10 + 2 * (size_t)(nc - 1)) + 1;
    size_t q = p + 10 + 2 * (size_t)nc;
    q += 2 + u16(f, q);
    unsigned char *fl = malloc((size_t)n);
    Node *v = malloc(sizeof *v * ((size_t)n + 1)), *one = malloc(sizeof *v * ((size_t)n + 2));
    if (!fl || !v || !one) {
        o->fail = 1;
        goto out;
    }
    for (int i = 0; i < n;) {
        if (q >= f->n)
            goto out;
        unsigned char c = f->d[q++];
        fl[i++] = c;
        if (c & 8 && q < f->n)
            for (int r = f->d[q++]; r > 0 && i < n; r--)
                fl[i++] = c;
    }
    for (int axis = 0; axis < 2; axis++) {
        int s = 0, small = axis ? 4 : 2, same = axis ? 32 : 16;
        for (int i = 0; i < n; i++) {
            if (fl[i] & small) {
                int d = q < f->n ? f->d[q] : 0;
                q++, s += fl[i] & same ? d : -d;
            } else if (!(fl[i] & same))
                s += s16(f, q), q += 2;
            if (axis)
                v[i].y = s + dy;
            else
                v[i].x = s + dx, v[i].on = fl[i] & 1;
        }
    }
    for (int k = 0, s = 0; k < nc; k++) {
        int e = (int)u16(f, p + 10 + 2 * (size_t)k);
        if (e >= n || e < s)
            break;
        memcpy(one, v + s, sizeof *v * (size_t)(e - s + 1));
        flatten(o, one, e - s + 1);
        s = e + 1;
    }
out:
    free(fl);
    free(v);
    free(one);
}

typedef struct { double x; int up; } Cross;

static int by_x(const void *a, const void *b)
{
    const Cross *p = a, *q = b;
    return p->x != q->x ? (p->x < q->x ? -1 : 1) : p->up - q->up;
}

/* The covered share of each pixel in SS x SS parts, rows from the ascent line down */
typedef struct { int adv, w, h; unsigned char *share; } Glyph;

static int draw(const InFont *f, int g, int size, Glyph *out)
{
    int big = size * SS;
    double sc = (double)big / f->upem;
    int k = g < f->nhm - 1 ? g : f->nhm - 1, adv = whole(u16(f, f->hmtx + 4 * (size_t)k) * sc);
    Poly o = { 0 };
    outline(f, g, 0, 0, 0, &o);
    int asc = whole(f->ascent * sc), h = asc + whole(-f->descent * sc), w = adv > 1 ? adv : 1;
    if (o.n) {
        double most = o.p[0].x;
        for (int i = 1; i < o.n; i++)
            most = o.p[i].x > most ? o.p[i].x : most;
        int r = (int)(most * sc) + 2;
        w = r > w ? r : w;
    }
    out->adv = whole((double)adv / SS);
    out->w = (w + SS - 1) / SS, out->h = (h + SS - 1) / SS;
    out->share = calloc((size_t)out->w * (size_t)out->h + 1, 1);
    Cross *xs = malloc(sizeof *xs * ((size_t)o.n + 1));
    int ok = !o.fail && out->share && xs;
    for (int r = 0; ok && r < h; r++) {
        double y = (asc - r - 0.5) / sc;
        int n = 0;
        for (int c = 0, s = 0; c < o.ends; s = o.end[c++])
            for (int i = s; i < o.end[c]; i++) {
                Pt a = o.p[i], b = o.p[i + 1 < o.end[c] ? i + 1 : s];
                if ((a.y <= y && y < b.y) || (b.y <= y && y < a.y))
                    xs[n++] = (Cross){ a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y), b.y > a.y ? 1 : -1 };
            }
        qsort(xs, (size_t)n, sizeof *xs, by_x);
        static unsigned char on[4096];
        int m = w < 4096 ? w : 4096;
        memset(on, 0, (size_t)m);
        for (int i = 0, wind = 0; i + 1 < n; i++) {
            wind += xs[i].up;
            double a = xs[i].x * sc, b = xs[i + 1].x * sc;
            for (int c = a - 1 > 0 ? (int)(a - 1) : 0; wind && c < m && c + 0.5 < b; c++)
                on[c] |= a <= c + 0.5;
        }
        for (int c = 0; c < m; c++)
            out->share[r / SS * out->w + c / SS] += on[c];
    }
    free(xs);
    free(o.p);
    free(o.end);
    return ok ? 0 : -1;
}

unsigned char *in_font_strip(const InFont *f, const InFont *spare, const uint16_t *chars, int count, int size, int tracking,
                             int *w, int *h, int *ascent)
{
    Glyph *g = calloc((size_t)count + 1, sizeof *g);
    unsigned char *out = NULL;
    int cw = 1, lh = 0, ok = g != NULL;
    int asc = whole((double)(f->ascent * size) / f->upem);
    for (int k = 0; ok && k < count; k++) {
        int gi = glyph_of(f, chars[k]);
        if (gi >= 0 || !spare)
            ok = draw(f, gi < 0 ? 0 : gi, size, &g[k]) == 0;
        else {
            gi = glyph_of(spare, chars[k]);
            Glyph s = { 0 };
            ok = draw(spare, gi < 0 ? 0 : gi, size, &s) == 0 && draw(f, glyph_of(f, 'E') < 0 ? 0 : glyph_of(f, 'E'), size, &g[count]) == 0;
            int up = whole((double)(spare->ascent * size) / spare->upem) - asc, rows = g[count].h;
            free(g[count].share), g[count].share = NULL;
            g[k] = (Glyph){ s.adv, s.w, s.h - up < rows ? s.h - up : rows, ok ? calloc((size_t)s.w * (size_t)rows + 1, 1) : NULL };
            ok = ok && g[k].share;
            for (int y = 0; ok && y < g[k].h; y++)
                if (y + up >= 0)
                    memcpy(g[k].share + y * s.w, s.share + (y + up) * s.w, (size_t)s.w);
            free(s.share);
        }
        g[k].adv = g[k].adv + tracking > 0 ? g[k].adv + tracking : 0;
        cw = g[k].w > cw ? g[k].w : cw;
        cw = g[k].adv > cw ? g[k].adv : cw;
        lh = g[k].h > lh ? g[k].h : lh;
    }
    *w = count * cw, *h = lh + 1, *ascent = asc;
    if (ok)
        out = calloc((size_t)*w * (size_t)*h, 4);
    for (int k = 0; out && k < count; k++) {
        out[k * cw * 4] = (unsigned char)((g[k].adv < 31 ? g[k].adv : 31) << 3);
        for (int y = 0; y < g[k].h; y++)
            for (int x = 0; x < g[k].w; x++) {
                int v = g[k].share[y * g[k].w + x];
                unsigned char *p = out + ((y + 1) * *w + k * cw + x) * 4;
                if (v)
                    p[0] = p[1] = p[2] = 255, p[3] = (unsigned char)whole((double)v / (SS * SS) * 255);
            }
    }
    for (int k = 0; g && k < count; k++)
        free(g[k].share);
    free(g);
    return out;
}

int in_font_letter(const InFont *f, uint32_t c, int size, InLetter *out)
{
    memset(out, 0, sizeof *out);
    int g = c <= 0x20CF ? glyph_of(f, (int)c) : -1; /* as ttf.py: above are signs that we take from other fonts */
    if (g < 0)
        return 1;
    Glyph l = { 0 };
    if (draw(f, g, size, &l) != 0) {
        free(l.share);
        return -1;
    }
    *out = (InLetter){ l.adv, l.w, l.h, whole((double)(f->ascent * size) / f->upem), l.share };
    return 0;
}
