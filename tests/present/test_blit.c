/* pr_blit.c: each vector loop gives the plain loop's pixels, to the bit. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pr_blit.h"

static int g_fail;
#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

static uint32_t g_r = 1;
static uint32_t rnd(void) { return g_r = g_r * 1664525u + 1013904223u, g_r >> 8; }

enum { N = 200, KEY = 0xF81F };

int main(void)
{
    /* every pixel value against every alpha, in each channel */
    for (unsigned a = 0; a < 16; a++) {
        uint16_t s[64], d[64], e[64];
        uint8_t m[32];
        memset(m, (int)(a << 4 | a), sizeof m);
        for (int i = 0; i < 64; i++)
            for (int j = 0; j < 64; j += 64) {
                for (int k = 0; k < 64; k++) {
                    s[k] = (uint16_t)((i & 31) << 11 | i << 5 | (i & 31));
                    d[k] = e[k] = (uint16_t)((k & 31) << 11 | k << 5 | (k & 31));
                }
                pr_row_mask4(d, s, m, 0, 64);
                pr_row_mask4_plain(e, s, m, 0, 64);
                CHECK(memcmp(d, e, sizeof d) == 0);
            }
    }
    /* colours against the game's End Turn pictures: white times
       (156, 77, 74) is 19, 19, 9; a black shadow of 4 bits 4 is 77 of 255; full and none change nothing */
    CHECK(pr_mul565(0xFFFFu, 0x9C4D4Au) == (19u << 11 | 19u << 5 | 9u));
    CHECK(pr_mul565(0x1234u, 0xFFFFFFu) == 0x1234u && pr_mul565(0, 0xFFFFFFu) == 0);
    CHECK(pr_alpha256(0, 4) == 77 && pr_alpha256(0x0841u, 4) == 68 && pr_alpha256(0, 15) == 256);
    for (unsigned c = 0; c < 65536; c++)
        CHECK(pr_blend256((uint16_t)c, 0x1234u, 256) == c && pr_blend256((uint16_t)(c * 7u), (uint16_t)c, 0) == c);
    for (int t = 0; t < 20000 && !g_fail; t++) {
        uint16_t src[N], d[N + 2], e[N + 2];
        uint8_t mask[N];
        int kind = (int)(rnd() % 3); /* the mask: noise, runs, mostly full or empty */
        for (int i = 0; i < N; i++) {
            src[i] = rnd() % 3 ? (uint16_t)rnd() : KEY;
            mask[i] = kind == 0 ? (uint8_t)rnd() : rnd() % 4 ? (i / 5 & 1 ? 255 : 0) : (uint8_t)rnd();
        }
        for (int i = 0; i < N + 2; i++)
            d[i] = e[i] = (uint16_t)rnd();
        int sx = (int)(rnd() % 20), n = (int)(rnd() % (N - 20)), o = (int)(rnd() % 3);
        pr_row_mask1(d + o, src, mask, sx, n);
        pr_row_mask1_plain(e + o, src, mask, sx, n);
        CHECK(memcmp(d, e, sizeof d) == 0);
        pr_row_mask4(d + o, src, mask, sx, n);
        pr_row_mask4_plain(e + o, src, mask, sx, n);
        CHECK(memcmp(d, e, sizeof d) == 0);
        uint32_t rgb = rnd() & 0xFFFFFFu;
        pr_row_mul(d + o, src + sx, n, rgb);
        pr_row_mul_plain(e + o, src + sx, n, rgb);
        CHECK(memcmp(d, e, sizeof d) == 0);
        int k = t % 5 ? (int)(rnd() % 257) : 256;
        pr_row_fade4(d + o, src, mask, sx, n, k);
        pr_row_fade4_plain(e + o, src, mask, sx, n, k);
        CHECK(memcmp(d, e, sizeof d) == 0);
        k = 1 + (int)(rnd() % 16); /* a black pixel, a clear one and each strength are in the noise */
        pr_row_faint4(d + o, src, mask, sx, n, k);
        pr_row_faint4_plain(e + o, src, mask, sx, n, k);
        CHECK(memcmp(d, e, sizeof d) == 0);
        uint16_t ink = t % 7 ? (uint16_t)rnd() : 0;
        unsigned al = t % 3 ? rnd() % 257 : 256;
        pr_row_flat4(d + o, mask, sx, n, ink, al);
        pr_row_flat4_plain(e + o, mask, sx, n, ink, al);
        CHECK(memcmp(d, e, sizeof d) == 0);
        pr_row_flat1(d + o, mask, sx, n, ink, al);
        pr_row_flat1_plain(e + o, mask, sx, n, ink, al);
        CHECK(memcmp(d, e, sizeof d) == 0);
        pr_row_key(d + o, src + sx, n, KEY);
        pr_row_key_plain(e + o, src + sx, n, KEY);
        CHECK(memcmp(d, e, sizeof d) == 0);
        uint32_t x[N + 1], y[N + 1];
        memset(x, 1, sizeof x), memset(y, 1, sizeof y);
        pr_row_xrgb_turned(x + (o & 1), src + sx, n);
        pr_row_xrgb_turned_plain(y + (o & 1), src + sx, n);
        CHECK(memcmp(x, y, sizeof x) == 0);
        pr_row_fill(d + o, n, src[0]);
        for (int i = 0; i < n; i++)
            e[o + i] = src[0];
        CHECK(memcmp(d, e, sizeof d) == 0);
        /* the first and last pixel drawn, and gone */
        uint16_t old[N], now[N];
        for (int i = 0; i < N; i++)
            old[i] = rnd() % 30 ? KEY : 5, now[i] = rnd() % 30 ? KEY : 7;
        int a = -1, b = -1, a2 = -1, b2 = -1, ga = -1, gb = -1, ga2 = -1, gb2 = -1;
        for (int i = 0; i < n; i++) {
            if (now[sx + i] != KEY)
                a2 = a2 < 0 ? i : a2, b2 = i;
            if (old[sx + i] != KEY && now[sx + i] == KEY)
                ga2 = ga2 < 0 ? i : ga2, gb2 = i;
        }
        CHECK(pr_row_ink(now + sx, n, KEY, &a, &b) == (a2 >= 0));
        CHECK(pr_row_gone(old + sx, now + sx, n, KEY, &ga, &gb) == (ga2 >= 0));
        CHECK(a == a2 && b == b2 && ga == ga2 && gb == gb2);
    }
    /* what is sent to the display makes it equal to each picture, and a small
       change sends little */
    static uint16_t pic[640 * 480], display[640 * 480];
    static PrShown shown;
    PrFrame fb = { pic, 640, 480 };
    long small = 0;
    for (int step = 0; step < 300; step++) {
        PrRect r = { (int)(rnd() % 600), (int)(rnd() % 440), 1 + (int)(rnd() % 40), 1 + (int)(rnd() % 40) }, out[PR_SHOWN_RECTS];
        PrRect whole = { 0, 0, 640, 480 };
        int kind = (int)(rnd() % 20), n;
        if (kind == 0) /* all of it */
            r = whole;
        for (int k = 0; k < (kind == 1 ? 0 : kind == 2 ? 30 : 1); k++) { /* nothing; many places (more than fit) */
            for (int y = r.y; y < r.y + r.h; y++)
                for (int x = r.x; x < r.x + r.w; x++)
                    pic[y * 640 + x] = (uint16_t)rnd();
            if (kind == 2)
                r.x = (int)(rnd() % 600), r.y = (int)(rnd() % 440);
        }
        n = pr_shown_change(&shown, &fb, kind == 3 ? &r : &whole, 1, out);
        CHECK(n <= PR_SHOWN_RECTS && (kind != 1 || step < 20 || n == 0 || n == 1));
        long sent = 0;
        for (int k = 0; k < n; k++) {
            sent += (long)out[k].w * out[k].h;
            for (int y = out[k].y; y < out[k].y + out[k].h; y++)
                memcpy(display + y * 640 + out[k].x, pic + y * 640 + out[k].x, (size_t)out[k].w * 2);
        }
        small += kind > 3 && sent <= 1600;
        CHECK(memcmp(pic, display, sizeof pic) == 0);
    }
    CHECK(small > 100);
    uint16_t w[2] = { 0xFFFF, 0xF800 };
    uint32_t v[2];
    pr_row_xrgb_turned(v, w, 2);
    CHECK(v[0] == 0xFF0000u && v[1] == 0xFFFFFFu);
    printf(g_fail ? "%d checks failed\n" : "blit: all equal\n", g_fail);
    return g_fail != 0;
}
