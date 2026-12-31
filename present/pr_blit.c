/* gridcore present: the pixel loops. See pr_blit.h. */
#include "pr_blit.h"

#include <string.h>

static uint32_t xrgb(uint16_t c)
{
    uint32_t r = c >> 11, g = (c >> 5) & 63u, b = c & 31u;
    return (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}

void pr_row_mask1_plain(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n)
{
    for (int i = 0; i < n; i++, sx++)
        if (mask[sx >> 3] & (0x80u >> (sx & 7)))
            dst[i] = src[sx];
}

void pr_row_mask4_plain(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n)
{
    for (int i = 0; i < n; i++, sx++) {
        unsigned a = sx & 1 ? mask[sx >> 1] & 15u : mask[sx >> 1] >> 4;
        if (a == 15)
            dst[i] = src[sx];
        else if (a)
            dst[i] = pr_blend256(src[sx], dst[i], pr_alpha256(src[sx], a));
    }
}

void pr_row_mul_plain(uint16_t *dst, const uint16_t *src, int n, uint32_t rgb)
{
    for (int i = 0; i < n; i++)
        dst[i] = pr_mul565(src[i], rgb);
}

void pr_row_fade4_plain(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n, int k)
{
    for (int i = 0; i < n; i++, sx++) {
        unsigned a = pr_alpha256(src[sx], sx & 1 ? mask[sx >> 1] & 15u : mask[sx >> 1] >> 4);
        dst[i] = pr_blend256(src[sx], dst[i], k < 256 ? a * (unsigned)k >> 8 : a);
    }
}

void pr_row_faint4_plain(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n, int k)
{
    for (int i = 0; i < n; i++, sx++) {
        unsigned a = sx & 1 ? mask[sx >> 1] & 15u : mask[sx >> 1] >> 4;
        if (a)
            dst[i] = pr_blend256(src[sx], dst[i], pr_alpha256(src[sx], a) * (unsigned)k >> 4);
    }
}

void pr_row_flat4_plain(uint16_t *dst, const uint8_t *mask, int sx, int n, uint16_t c, unsigned a)
{
    for (int i = 0; i < n; i++, sx++)
        if ((sx & 1 ? mask[sx >> 1] & 15u : mask[sx >> 1] >> 4) >= 12)
            dst[i] = pr_blend256(c, dst[i], a);
}

void pr_row_flat1_plain(uint16_t *dst, const uint8_t *mask, int sx, int n, uint16_t c, unsigned a)
{
    for (int i = 0; i < n; i++, sx++)
        if (mask[sx >> 3] & (0x80u >> (sx & 7)))
            dst[i] = pr_blend256(c, dst[i], a);
}

void pr_row_key_plain(uint16_t *dst, const uint16_t *src, int n, uint16_t key)
{
    for (int i = 0; i < n; i++)
        if (src[i] != key)
            dst[i] = src[i];
}

void pr_row_xrgb_turned_plain(uint32_t *dst, const uint16_t *src, int n)
{
    for (int i = 0; i < n; i++)
        dst[n - 1 - i] = xrgb(src[i]);
}

#if defined(__GNUC__) && !defined(GRIDCORE_PLAIN_BLIT)
#define VEC 1
/* 8 pixels; at any pixel's address, over any type */
typedef uint16_t V8 __attribute__((vector_size(16)));
typedef uint16_t V8u __attribute__((vector_size(16), aligned(2), may_alias));
typedef uint64_t V2 __attribute__((vector_size(16)));
#define LOAD(p) ((V8)*(const V8u *)(const void *)(p))
#define STORE(p, v) (*(V8u *)(void *)(p) = (V8u)(v))
#define DUP(c) ((V8){ (c), (c), (c), (c), (c), (c), (c), (c) })

/* the 8 alphas of 4 mask bytes: the first two bytes in the low four lanes, the
   other two in the high ones, each lane shifted to its 4 bits */
static inline V8 alphas(const uint8_t *m)
{
    static const V8 down = { 4, 0, 12, 8, 4, 0, 12, 8 };
    uint64_t lo = (uint32_t)(m[0] | m[1] << 8) * 0x10001u, hi = (uint32_t)(m[2] | m[3] << 8) * 0x10001u;
    return (V8)(V2){ lo | lo << 32, hi | hi << 32 } >> down & 15;
}

/* pr_alpha256 and pr_blend256 on 8 pixels */
static inline V8 alpha256(V8 s, V8 a)
{
    return ((a * 273 + 8) >> 4) + ((V8)(s == 0) & (((V8)(a == 4) & 9) | ((V8)(a == 7) & 6)));
}

static inline V8 blend(V8 s, V8 d, V8 a)
{
    V8 q = 256 - a, up = 112 - ((V8)(s == 0) & (a * 7 >> 4));
    return ((s >> 11) * a + (d >> 11) * q + up) >> 8 << 11 | (((s >> 5) & 63) * a + ((d >> 5) & 63) * q + up) >> 8 << 5 |
           ((s & 31) * a + (d & 31) * q + up) >> 8;
}

static int any(V8 v)
{
    V2 q = (V2)v;
    return (q[0] | q[1]) != 0;
}
#endif

void pr_row_mask1(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n)
{
#ifdef VEC
    static const V8 bit = { 128, 64, 32, 16, 8, 4, 2, 1 };
    int head = -sx & 7;
    if (head > n)
        head = n;
    pr_row_mask1_plain(dst, src, mask, sx, head);
    dst += head, sx += head, n -= head;
    for (; n >= 8; n -= 8, sx += 8, dst += 8) {
        unsigned m = mask[sx >> 3];
        if (m == 0)
            continue;
        V8 s = LOAD(src + sx);
        if (m != 255) {
            V8 on = (V8)((DUP((uint16_t)m) & bit) != 0);
            s = (s & on) | (LOAD(dst) & ~on);
        }
        STORE(dst, s);
    }
#endif
    pr_row_mask1_plain(dst, src, mask, sx, n);
}

void pr_row_mask4(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n)
{
#ifdef VEC
    if ((sx & 1) && n > 0) {
        pr_row_mask4_plain(dst, src, mask, sx, 1);
        dst++, sx++, n--;
    }
    for (; n >= 8; n -= 8, sx += 8, dst += 8) {
        const uint8_t *m = mask + (sx >> 1);
        uint32_t w;
        memcpy(&w, m, 4);
        if (w == 0)
            continue;
        V8 s = LOAD(src + sx);
        if (w != 0xFFFFFFFFu) {
            s = blend(s, LOAD(dst), alpha256(s, alphas(m)));
        }
        STORE(dst, s);
    }
#endif
    pr_row_mask4_plain(dst, src, mask, sx, n);
}

void pr_row_mul(uint16_t *dst, const uint16_t *src, int n, uint32_t rgb)
{
#ifdef VEC
    V8 tr = DUP((uint16_t)(rgb >> 16 & 255)), tg = DUP((uint16_t)(rgb >> 8 & 255)), tb = DUP((uint16_t)(rgb & 255));
    for (; n >= 8; n -= 8, src += 8, dst += 8) {
        V8 s = LOAD(src), r = (s >> 11) * tr + (tr * 7 >> 4), g = ((s >> 5) & 63) * tg + (tg * 3 >> 3), b = (s & 31) * tb + (tb * 7 >> 4);
        /* x / 255 = (x + 1 + x / 256) / 256 for each x up to 65534 */
        r = (r + 1 + (r >> 8)) >> 8, g = (g + 1 + (g >> 8)) >> 8, b = (b + 1 + (b >> 8)) >> 8;
        STORE(dst, r << 11 | g << 5 | b);
    }
#endif
    pr_row_mul_plain(dst, src, n, rgb);
}

void pr_row_fade4(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n, int k)
{
#ifdef VEC
    if ((sx & 1) && n > 0) {
        pr_row_fade4_plain(dst, src, mask, sx, 1, k);
        dst++, sx++, n--;
    }
    for (; n >= 8; n -= 8, sx += 8, dst += 8) {
        const uint8_t *m = mask + (sx >> 1);
        uint32_t w;
        memcpy(&w, m, 4);
        if (w == 0)
            continue;
        V8 s = LOAD(src + sx);
        if (w != 0xFFFFFFFFu || k < 256) {
            V8 a = alpha256(s, alphas(m));
            if (k < 256)
                a = a * (uint16_t)k >> 8;
            s = blend(s, LOAD(dst), a);
        }
        STORE(dst, s);
    }
#endif
    pr_row_fade4_plain(dst, src, mask, sx, n, k);
}

void pr_row_faint4(uint16_t *dst, const uint16_t *src, const uint8_t *mask, int sx, int n, int k)
{
#ifdef VEC
    if ((sx & 1) && n > 0) {
        pr_row_faint4_plain(dst, src, mask, sx, 1, k);
        dst++, sx++, n--;
    }
    for (; n >= 8; n -= 8, sx += 8, dst += 8) {
        const uint8_t *m = mask + (sx >> 1);
        uint32_t w;
        memcpy(&w, m, 4);
        if (w == 0)
            continue;
        V8 s = LOAD(src + sx);
        STORE(dst, blend(s, LOAD(dst), alpha256(s, alphas(m)) * (uint16_t)k >> 4));
    }
#endif
    pr_row_faint4_plain(dst, src, mask, sx, n, k);
}

void pr_row_flat4(uint16_t *dst, const uint8_t *mask, int sx, int n, uint16_t c, unsigned a)
{
#ifdef VEC
    const V8 s = DUP(c), av = DUP((uint16_t)a);
    if ((sx & 1) && n > 0) {
        pr_row_flat4_plain(dst, mask, sx, 1, c, a);
        dst++, sx++, n--;
    }
    for (; n >= 8; n -= 8, sx += 8, dst += 8) {
        const uint8_t *m = mask + (sx >> 1);
        uint32_t w;
        memcpy(&w, m, 4);
        if ((w & w << 1 & 0x88888888u) == 0) /* no 4 bits of 12 or more */
            continue;
        V8 on = (V8)(alphas(m) > 11), d = LOAD(dst);
        STORE(dst, ((a < 256 ? blend(s, d, av) : s) & on) | (d & ~on));
    }
#endif
    pr_row_flat4_plain(dst, mask, sx, n, c, a);
}

void pr_row_flat1(uint16_t *dst, const uint8_t *mask, int sx, int n, uint16_t c, unsigned a)
{
#ifdef VEC
    static const V8 bit = { 128, 64, 32, 16, 8, 4, 2, 1 };
    const V8 s = DUP(c), av = DUP((uint16_t)a);
    int head = -sx & 7;
    if (head > n)
        head = n;
    pr_row_flat1_plain(dst, mask, sx, head, c, a);
    dst += head, sx += head, n -= head;
    for (; n >= 8; n -= 8, sx += 8, dst += 8) {
        unsigned m = mask[sx >> 3];
        if (m == 0)
            continue;
        V8 on = (V8)((DUP((uint16_t)m) & bit) != 0), d = LOAD(dst);
        STORE(dst, ((a < 256 ? blend(s, d, av) : s) & on) | (d & ~on));
    }
#endif
    pr_row_flat1_plain(dst, mask, sx, n, c, a);
}

void pr_row_key(uint16_t *dst, const uint16_t *src, int n, uint16_t key)
{
#ifdef VEC
    const V8 k = DUP(key);
    for (; n >= 8; n -= 8, src += 8, dst += 8) {
        V8 s = LOAD(src), on = (V8)(s != k);
        STORE(dst, (s & on) | (LOAD(dst) & ~on));
    }
#endif
    pr_row_key_plain(dst, src, n, key);
}

void pr_row_fill(uint16_t *dst, int n, uint16_t c)
{
#ifdef VEC
    const V8 v = DUP(c);
    for (; n >= 8; n -= 8, dst += 8)
        STORE(dst, v);
#endif
    for (int i = 0; i < n; i++)
        dst[i] = c;
}

void pr_row_xrgb_turned(uint32_t *dst, const uint16_t *src, int n)
{
#ifdef VEC
    for (; n >= 8; n -= 8, src += 8) {
        V8 c = LOAD(src);
        c = __builtin_shuffle(c, (V8){ 3, 2, 1, 0, 7, 6, 5, 4 }); /* two steps the CPU has */
        c = __builtin_shuffle(c, (V8){ 4, 5, 6, 7, 0, 1, 2, 3 });
        V8 hi = c >> 11, g = (c >> 5) & 63, b = c & 31;
        hi = hi << 3 | hi >> 2;
        V8 lo = (g << 2 | g >> 4) << 8 | b << 3 | b >> 2;
        STORE(dst + n - 8, __builtin_shuffle(lo, hi, (V8){ 0, 8, 1, 9, 2, 10, 3, 11 }));
        STORE(dst + n - 4, __builtin_shuffle(lo, hi, (V8){ 4, 12, 5, 13, 6, 14, 7, 15 }));
    }
#endif
    pr_row_xrgb_turned_plain(dst, src, n);
}

int pr_row_ink(const uint16_t *row, int n, uint16_t key, int *x0, int *x1)
{
    int a = 0, b = n;
#ifdef VEC
    const V8 k = DUP(key);
    while (b - a >= 8 && !any((V8)(LOAD(row + a) != k)))
        a += 8;
    while (b - a >= 8 && !any((V8)(LOAD(row + b - 8) != k)))
        b -= 8;
#endif
    while (a < b && row[a] == key)
        a++;
    if (a >= b)
        return 0;
    while (row[b - 1] == key)
        b--;
    *x0 = a, *x1 = b - 1;
    return 1;
}

int pr_row_gone(const uint16_t *old, const uint16_t *row, int n, uint16_t key, int *x0, int *x1)
{
    int a = 0, b = n;
#ifdef VEC
    const V8 k = DUP(key);
    while (b - a >= 8 && !any((V8)(LOAD(old + a) != k) & (V8)(LOAD(row + a) == k)))
        a += 8;
    while (b - a >= 8 && !any((V8)(LOAD(old + b - 8) != k) & (V8)(LOAD(row + b - 8) == k)))
        b -= 8;
#endif
    while (a < b && !(old[a] != key && row[a] == key))
        a++;
    if (a >= b)
        return 0;
    while (!(old[b - 1] != key && row[b - 1] == key))
        b--;
    *x0 = a, *x1 = b - 1;
    return 1;
}

/* the parts of fb that differ from shown, which becomes fb */
static int parts(uint16_t *shown, const PrFrame *fb, PrRect *out, int max)
{
    enum { GAP = 8 }; /* rows as before between two rectangles */
    int n = 0, w = fb->width;
    for (int y = 0; y < fb->height; y++) {
        const uint16_t *a = fb->pixels + (size_t)y * w;
        uint16_t *b = shown + (size_t)y * w;
        if (memcmp(a, b, (size_t)w * sizeof *a) == 0)
            continue;
        int from = 0, to = w;
        while (a[from] == b[from])
            from++;
        while (a[to - 1] == b[to - 1])
            to--;
        memcpy(b + from, a + from, (size_t)(to - from) * sizeof *a);
        if (n == 0 || (n < max && y - (out[n - 1].y + out[n - 1].h) >= GAP)) {
            out[n++] = (PrRect){ from, y, to - from, 1 };
            continue;
        }
        PrRect *r = &out[n - 1];
        int x1 = r->x + r->w > to ? r->x + r->w : to;
        r->x = from < r->x ? from : r->x;
        r->w = x1 - r->x;
        r->h = y + 1 - r->y;
    }
    return n;
}

int pr_shown_change(PrShown *s, const PrFrame *fb, const PrRect *rects, int n, PrRect *out)
{
    int whole = n == 1 && rects[0].x == 0 && rects[0].y == 0 && rects[0].w == fb->width && rects[0].h == fb->height;
    n = n < PR_SHOWN_RECTS ? n : PR_SHOWN_RECTS;
    memcpy(out, rects, (size_t)n * sizeof *out);
    if (!whole || fb->width != 640 || fb->height != 480 || s->wait > 0) {
        s->wait -= whole && s->wait > 0;
        s->ok = 0;
        return n;
    }
    if (!s->ok) {
        memcpy(s->px, fb->pixels, sizeof s->px);
        s->ok = 1;
        return n;
    }
    long area = 0;
    n = parts(s->px, fb, out, PR_SHOWN_RECTS);
    for (int k = 0; k < n; k++)
        area += (long)out[k].w * out[k].h;
    if (area > 640L * 480 * 3 / 4)
        s->wait = 8;
    return n;
}
