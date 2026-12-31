/* gridcore platform: the device's screen without tears (tester 2026-12-28: "the
 * static/screen tear effect ... when using the menu button to quit and
 * continuing after ... between stages ... between some other screens").
 *
 * Measured in the device's SDL 1.2 (RedOnion 4.6.1): its surface is the page of
 * /dev/fb0 that the panel shows, so a full redraw is seen half done; and at its
 * end it sets the same video mode once more, which the driver does with a flash.
 * Here: a large change goes to the page that is not shown, and one pan shows it;
 * a small one goes to the shown page as before. gp_page_same_mode tells the
 * backend which mode calls it can leave out.
 *
 * No system calls here: the backend gives the memory and the pan (tests). */
#ifndef GP_PAGE_H
#define GP_PAGE_H

#include <stdint.h>

#include "pr_blit.h"

/* Pixels: from here on the hidden page. Another screen changes more than half
 * of the pixels; in a battle many small changes at once (smoke, acid, fire) came
 * to 1/8 and more in one frame of four, and each cost a whole screen (device log
 * 2026-12-28: 95 ms a second for the display, 11 before; session 87). */
#define GP_PAGE_LARGE (640L * 480 / 2)
#define GP_PAGE_LATCH_US 17000u        /* one refresh: the old page can still be on the panel until then */

typedef struct {
    uint8_t *mem;    /* page 0; page 1 follows */
    int pitch;       /* bytes in a row */
    int on;          /* 0: one page only (no second page, or a pan failed) */
    int shown;       /* 0 or 1 */
    uint64_t pan_at; /* us; 0: none yet */
    int (*pan)(void *ctx, int page);         /* 0: done */
    void (*wait)(void *ctx, uint64_t until); /* until this time (us) */
    uint64_t (*now)(void *ctx);
    void *ctx;
    long pans, direct;
} GpPage;

/* The changed parts of FB (640 x 480, RGB565) to the panel (XRGB8888, turned by
 * 180 degrees). FB must be the whole picture, also outside the parts. */
void gp_page_present(GpPage *p, const PrFrame *fb, const PrRect *rects, int n);

/* The program ends: page 0 gets the shown picture and is shown, as SDL and the
 * system expect it. */
void gp_page_end(GpPage *p);

#endif
