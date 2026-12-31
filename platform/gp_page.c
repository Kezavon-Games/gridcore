#include "gp_page.h"

#include <string.h>

static void draw(const GpPage *p, int page, const PrFrame *fb, PrRect r)
{
    uint8_t *base = p->mem + (size_t)page * (size_t)p->pitch * 480u;
    for (int y = r.y; y < r.y + r.h; y++)
        pr_row_xrgb_turned((uint32_t *)(void *)(base + (size_t)(479 - y) * (size_t)p->pitch) + 640 - r.x - r.w,
                           fb->pixels + (size_t)y * 640u + r.x, r.w);
}

static void settle(GpPage *p)
{
    if (p->pan_at && p->now(p->ctx) < p->pan_at + GP_PAGE_LATCH_US)
        p->wait(p->ctx, p->pan_at + GP_PAGE_LATCH_US);
}

void gp_page_present(GpPage *p, const PrFrame *fb, const PrRect *rects, int n)
{
    long area = 0;
    for (int k = 0; k < n; k++)
        area += (long)rects[k].w * rects[k].h;
    if (p->on && area >= GP_PAGE_LARGE) {
        settle(p); /* the hidden page was the shown one a moment ago */
        draw(p, !p->shown, fb, (PrRect){ 0, 0, 640, 480 });
        if (p->pan(p->ctx, !p->shown) == 0) {
            p->shown = !p->shown;
            p->pan_at = p->now(p->ctx);
            p->pans++;
            return;
        }
        p->on = 0; /* the shown page stays; all goes there from now on */
    }
    for (int k = 0; k < n; k++)
        draw(p, p->shown, fb, rects[k]);
    p->direct++;
}

void gp_page_end(GpPage *p)
{
    if (!p->mem || p->shown == 0)
        return;
    settle(p);
    size_t size = (size_t)p->pitch * 480u;
    memcpy(p->mem, p->mem + size, size);
    if (p->pan(p->ctx, 0) == 0)
        p->shown = 0;
}
