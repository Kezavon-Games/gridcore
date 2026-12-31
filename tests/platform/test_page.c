/* gp_page: a large change goes to the hidden page and one pan shows it; the shown
   page is never written by it; the end leaves page 0 with the picture. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gp_page.h"

static int g_bad;
#define CHECK(c) ((c) ? (void)0 : (void)(g_bad++, fprintf(stderr, "line %d: %s\n", __LINE__, #c)))

static uint32_t mem[2][480][640];
static uint16_t px[480 * 640];
static uint32_t panel[480][640]; /* the shown page at the last pan */
static int g_pan_fails, g_page_on = 0;
static uint64_t g_t = 1000, g_waited;
static int pan(void *c, int page)
{
    (void)c;
    if (g_pan_fails)
        return -1;
    g_page_on = page;
    memcpy(panel, mem[page], sizeof panel);
    return 0;
}
static void wait_until(void *c, uint64_t t)
{
    (void)c;
    g_waited += t - g_t;
    g_t = t;
}
static uint64_t now(void *c)
{
    (void)c;
    return g_t;
}
static uint32_t want(uint16_t v)
{
    uint32_t r = v >> 11, g = (v >> 5) & 63, b = v & 31;
    return (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}
static int equal(int page)
{
    for (int y = 0; y < 480; y++)
        for (int x = 0; x < 640; x++)
            if ((mem[page][479 - y][639 - x] & 0xFFFFFF) != want(px[y * 640 + x]))
                return 0;
    return 1;
}
static void noise(PrRect r)
{
    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++)
            px[y * 640 + x] = (uint16_t)rand();
}

int main(void)
{
    PrFrame fb = { px, 640, 480 };
    PrRect all = { 0, 0, 640, 480 }, small = { 100, 50, 64, 40 };
    GpPage p = { .mem = (uint8_t *)mem, .pitch = 640 * 4, .on = 1, .pan = pan, .wait = wait_until, .now = now };
    noise(all);
    memset(mem, 0x11, sizeof mem);
    static uint32_t before[480][640];
    memcpy(before, mem[0], sizeof before);
    gp_page_present(&p, &fb, &all, 1); /* the whole screen: page 1 */
    CHECK(p.shown == 1 && g_page_on == 1 && equal(1));
    CHECK(memcmp(before, mem[0], sizeof before) == 0); /* what was shown while it was drawn: not touched */
    CHECK(g_waited == 0);
    noise(small);
    gp_page_present(&p, &fb, &small, 1); /* small: the shown page, no pan */
    CHECK(p.shown == 1 && p.pans == 1 && p.direct == 1 && equal(1));
    PrRect some[2] = { { 0, 0, 320, 120 }, { 320, 200, 320, 200 } }; /* a third of the screen: a battle's many small pictures, no pan */
    noise(some[0]), noise(some[1]);
    gp_page_present(&p, &fb, some, 2);
    CHECK(p.shown == 1 && p.pans == 1 && p.direct == 2 && equal(1) && g_waited == 0);
    PrRect two[2] = { { 0, 0, 320, 250 }, { 320, 200, 320, 250 } }; /* large together; the small ones are in it too */
    noise(two[0]), noise(two[1]);
    gp_page_present(&p, &fb, two, 2);
    CHECK(p.shown == 0 && equal(0));
    CHECK(g_waited == GP_PAGE_LATCH_US); /* not before the last pan is on the panel */
    g_t += 40000;
    noise(all);
    gp_page_present(&p, &fb, &all, 1);
    CHECK(p.shown == 1 && g_waited == GP_PAGE_LATCH_US);
    gp_page_end(&p);
    CHECK(p.shown == 0 && g_page_on == 0 && equal(0) && equal(1));
    gp_page_end(&p); /* nothing more */
    CHECK(p.pans == 3);
    g_pan_fails = 1; /* the device does not pan: one page from now on, the picture is right */
    noise(all);
    gp_page_present(&p, &fb, &all, 1);
    CHECK(!p.on && p.shown == 0 && equal(0));
    noise(all);
    gp_page_present(&p, &fb, &all, 1);
    CHECK(equal(0));
    if (g_bad)
        return 1;
    printf("test_page: passed\n");
    return 0;
}
