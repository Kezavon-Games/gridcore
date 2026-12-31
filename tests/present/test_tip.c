/* Tests for present/pr_tip.c and pr_page.c: the box opens, waits, closes; it
 * stays on the screen; a page's pictures go where the page has them. */
#include <stdio.h>
#include <string.h>

#include "../test.h"
#include "pr_page.h"
#include "pr_tip.h"

TEST(box_opens_and_closes)
{
    PrTip t;
    memset(&t, 0, sizeof t);
    int last = 0;
    for (int ms = 0; ms <= PR_TIP_READY_MS; ms += 5) { /* never back */
        int p = pr_tip_phase(&t, ms, -1);
        CHECK(p > 0 && p >= last);
        last = p;
    }
    CHECK_EQ(pr_tip_phase(&t, PR_TIP_READY_MS + 5000, -1), last); /* then nothing to redraw */
    CHECK(pr_tip_phase(&t, 5000, 0) > 0);
    CHECK_EQ(pr_tip_phase(&t, 5000, PR_TIP_CLOSE_MS), 0);
    t.keep = 1; /* an order of the lesson: no ring, no button */
    CHECK_EQ(pr_tip_phase(&t, PR_TIP_OPEN_MS, -1), last);
}

TEST(page_pictures)
{
    static uint16_t px[640 * 480], pic[320 * 240];
    PrFrame fb = { px, 640, 480 };
    static PrPage p;
    memset(&p, 0, sizeof p);
    p.kind = PR_PAGE_WEAPONS;
    p.pw = 106, p.ph = 134, p.stride = 320;
    PrRect none = pr_page_pics(&p, &fb);
    CHECK_EQ(none.w, 0); /* a card without the file */
    for (int i = 0; i < 320 * 240; i++)
        pic[i] = (uint16_t)(i % 320 / 106 + 1);
    pic[0] = PR_PAGE_PIC_KEY;
    for (int k = 0; k < 3; k++)
        p.pic[k] = pic + 106 * k;
    PrRect u = pr_page_pics(&p, &fb), r = pr_page_panel(&p);
    CHECK(u.x >= r.x && u.y >= r.y && u.x + u.w <= r.x + r.w && u.y + u.h <= r.y + r.h);
    CHECK_EQ(px[(u.y + 5) * 640 + u.x + 5], 1);
    CHECK_EQ(px[(u.y + 5) * 640 + u.x + u.w / 2], 2);
    CHECK_EQ(px[(u.y + 5) * 640 + u.x + u.w - 1], 3);
    CHECK(px[u.y * 640 + u.x] != PR_PAGE_PIC_KEY); /* the key: the panel's colour */
    p.kind = PR_PAGE_ART;
    p.pw = 182, p.ph = 153;
    u = pr_page_pics(&p, &fb), r = pr_page_panel(&p);
    CHECK_EQ(u.x + u.w / 2, r.x + r.w / 2);
}

int main(void)
{
    RUN(box_opens_and_closes);
    RUN(page_pictures);
    return test_report();
}
