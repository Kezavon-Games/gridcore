#include "pr_page.h"
#include "pr_lang.h"

#include <stdio.h>
#include <string.h>

#include "pr_camp.h"
#include "pr_glyph.h"
#include "pr_text.h"

#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
#define EDGE RGB(74, 97, 140)
#define TAB RGB(66, 85, 123)
#define FILL RGB(8, 10, 16)
#define WHITE 0xFFFFu
#define BODY RGB(222, 226, 230)

static void frame1(PrFrame *fb, PrRect r, uint16_t c)
{
    pr_fill(fb, (PrRect){ r.x, r.y, r.w, 1 }, c);
    pr_fill(fb, (PrRect){ r.x, r.y + r.h - 1, r.w, 1 }, c);
    pr_fill(fb, (PrRect){ r.x, r.y, 1, r.h }, c);
    pr_fill(fb, (PrRect){ r.x + r.w - 1, r.y, 1, r.h }, c);
}

/* TEXT wrapped at w pixels from (x, y); CENTRE: each line centred on x.
   fb NULL: only counts. Returns the lines */
static int wrap(PrFrame *fb, const PrFont *f, int x, int y, int w, int lh, const char *text, uint16_t color, int centre)
{
    PrRect all = { 0, 0, 640, 480 };
    char line[512];
    int n = 0;
    for (; *text; n++) {
        const char *next;
        snprintf(line, sizeof line, "%.*s", (int)pr_font_line(f, text, w, &next), text);
        if (fb && line[0])
            pr_font_draw(fb, f, centre ? x - pr_font_width(f, line) / 2 : x + pr_font_lead(f, line, w), y + n * lh, line, color, all);
        for (text = next; *text == ' ';)
            text++;
    }
    return n;
}

static void centred(PrFrame *fb, const PrFont *f, int cx, int cy, const char *t, uint16_t c, int bold)
{
    PrRect all = { 0, 0, 640, 480 };
    int x = cx - pr_font_width(f, t) / 2, y = pr_text_y_centred(f, cy);
    pr_font_draw(fb, f, x, y, t, c, all);
    if (bold)
        pr_font_draw(fb, f, x + 1, y, t, c, all);
}

/* image K (+ 1) centred on (cx, cy); its width, 0: none */
static int icon(const GdPack *pack, int k, int cx, int cy, PrFrame *fb)
{
    GdImage im;
    if (!k || !pack)
        return 0;
    gd_pack_image_at(pack, k - 1, &im);
    pr_camp_blit(pack, k - 1, cx - im.width / 2, cy - im.height / 2, fb);
    return im.width;
}

PrRect pr_page_panel(const PrPage *p)
{
    if (p->kind == PR_PAGE_ASK)
        return pr_lang_now() == PR_LANG_EN ? (PrRect){ 105, 132, 430, 206 } : (PrRect){ 75, 132, 490, 206 }; /* longer words */
    int w = p->kind == PR_PAGE_FINAL ? 540 : p->kind == PR_PAGE_ART ? 420 : 560;
    int h = p->kind == PR_PAGE_REWARDS ? 296 : p->kind == PR_PAGE_FINAL ? 286 : p->kind == PR_PAGE_WEAPONS ? 312 : 324;
    return (PrRect){ (640 - w) / 2, 232 - h / 2, w, h };
}

static PrRect pic_at(const PrPage *p, int k)
{
    PrRect r = pr_page_panel(p);
    if (p->kind == PR_PAGE_ART)
        return (PrRect){ r.x + (r.w - p->pw) / 2, r.y + 82, p->pw, p->ph };
    return (PrRect){ r.x + r.w * (2 * k + 1) / 6 - p->pw / 2, r.y + 84, p->pw, p->ph };
}

PrRect pr_page_pics(const PrPage *p, PrFrame *fb)
{
    int n = p->kind == PR_PAGE_ART ? 1 : p->kind == PR_PAGE_WEAPONS ? 3 : 0;
    PrRect u = { 0, 0, 0, 0 };
    for (int k = 0; k < n; k++) {
        PrRect r = pic_at(p, k);
        if (!p->pic[k])
            continue;
        for (int y = 0; y < r.h; y++) {
            const uint16_t *s = p->pic[k] + (size_t)y * (size_t)p->stride;
            uint16_t *d = &fb->pixels[(r.y + y) * fb->width + r.x];
            for (int x = 0; x < r.w; x++)
                d[x] = s[x] == PR_PAGE_PIC_KEY ? FILL : s[x];
        }
        int x1 = u.x + u.w > r.x + r.w ? u.x + u.w : r.x + r.w;
        if (!u.w)
            u = r;
        else
            u.w = x1 - u.x;
    }
    return u;
}

void pr_page_draw(const GdPack *pack, const PrPage *p, const PrStoryFonts *f, PrFrame *fb)
{
    PrRect r = pr_page_panel(p);
    int cx = r.x + r.w / 2, lh = 18; /* as the tips' (pr_tip.c) */
    pr_fill(fb, r, FILL);
    frame1(fb, r, EDGE);
    if (p->kind == PR_PAGE_ASK) { /* no tab: the title in the reading font, the choices one under the other */
        centred(fb, f->small, cx, r.y + 18, p->title, WHITE, 0);
        PrRect all = { 0, 0, 640, 480 };
        int y = r.y + 34, x = r.x + 16;
        for (const char *s = p->text[0]; *s;) { /* its empty line stays */
            char part[720];
            size_t n = strcspn(s, "\n");
            memcpy(part, s, n < sizeof part ? n : sizeof part - 1);
            part[n < sizeof part ? n : sizeof part - 1] = '\0';
            y += n ? lh * wrap(fb, f->text, x, y, r.w - 32, lh, part, BODY, 0) : lh * 2 / 3;
            s += n + (s[n] == '\n');
        }
        y = r.y + r.h - 3 * 27 - 2;
        for (int k = 1; k <= 3; k++, y += 27) {
            char b[8];
            const char *c = strstr(p->text[k], ": ");
            int gw;
            if (!c || c - p->text[k] >= (int)sizeof b)
                continue;
            memcpy(b, p->text[k], (size_t)(c - p->text[k]));
            b[c - p->text[k]] = '\0';
            gw = pr_glyph_draw(fb, f->text, x, y + 10, b);
            const PrFont *cf = pr_font_width(f->text, c + 2) > r.w - 30 - gw ? f->small : f->text;
            pr_font_draw(fb, cf, x + gw + 7, pr_text_y_centred(cf, y + 10), c + 2, WHITE, all);
        }
        return;
    }
    /* the title on a tab that hangs from the top edge: its sides slant */
    int tw = pr_font_width(f->title, p->title) + 28, th = f->title->height + 6;
    for (int y = 0; y < th; y++)
        pr_fill(fb, (PrRect){ cx - tw / 2 - (th - y), r.y + y, tw + 2 * (th - y), 1 }, TAB);
    centred(fb, f->title, cx, r.y + th / 2, p->title, WHITE, 1);
    int y = r.y + th + 14;
    if (p->kind == PR_PAGE_REWARDS) {
        wrap(fb, f->text, cx, y, r.w - 40, lh, p->text[0], BODY, 1);
        int mx = r.x + 108, my = r.y + 166;
        icon(pack, p->img[0], mx, my, fb);
        centred(fb, f->small, mx + 6, my - 2, p->text[5], WHITE, 0);
        int ty = r.y + 112;
        for (int k = 0; k < 3; k++) {
            icon(pack, p->img[1 + k], r.x + 210, ty + lh / 2, fb);
            ty += lh * wrap(fb, f->text, r.x + 230, ty, r.w - 246, lh, p->text[1 + k], BODY, 0) + 10;
        }
        int ww = pr_font_width(f->text, p->text[4]), wy = r.y + r.h - 24;
        if (ww > r.w - 80) { /* two lines */
            wrap(fb, f->text, cx, wy - lh, r.w - 110, lh, p->text[4], BODY, 1);
            ww = r.w - 130;
        } else
            centred(fb, f->text, cx, wy, p->text[4], BODY, 0);
        icon(pack, p->img[4], cx - ww / 2 - 16, wy, fb);
        icon(pack, p->img[4], cx + ww / 2 + 16, wy, fb);
    } else if (p->kind == PR_PAGE_FINAL) {
        y += lh * wrap(fb, f->text, cx, y, r.w - 40, lh, p->text[0], BODY, 1) + 12;
        icon(pack, p->img[0], r.x + 92, r.y + 150, fb);
        int x = r.x + 176, w = r.w - 192, mid = x + w / 2;
        for (int k = 0; k < 2; k++) {
            int hw = pr_font_width(f->small, p->text[1 + 2 * k]) / 2;
            centred(fb, f->small, mid, y + 6, p->text[1 + 2 * k], WHITE, 1);
            icon(pack, p->img[1 + k], mid - hw - 18, y + 6, fb);
            icon(pack, p->img[1 + k], mid + hw + 18, y + 6, fb);
            y += 20;
            y += lh * wrap(fb, f->text, x, y, w, lh, p->text[2 + 2 * k], BODY, 0) + 12;
        }
    } else if (p->kind == PR_PAGE_WEAPONS) {
        wrap(fb, f->text, cx, y, r.w - 40, lh, p->text[0], BODY, 1);
        for (int k = 0; k < 3; k++) {
            int x = r.x + r.w * (2 * k + 1) / 6;
            centred(fb, f->mid, x, r.y + 98 + p->ph, p->text[1 + 2 * k], WHITE, 0);
            wrap(fb, f->text, x, r.y + 112 + p->ph, r.w / 3 - 20, lh, p->text[2 + 2 * k], BODY, 1);
            if (k)
                pr_fill(fb, (PrRect){ r.x + r.w * k / 3, r.y + 92, 1, r.h - 128 }, EDGE);
        }
    } else {
        wrap(fb, f->text, cx, y - 4, r.w - 36, lh, p->text[0], BODY, 1);
        wrap(fb, f->text, cx, r.y + 94 + p->ph, r.w - 36, lh, p->text[1], BODY, 1);
    }
    pr_page_pics(p, fb);
    int cw = pr_font_width(f->title, p->cont) + 74, ch = f->title->height + 10;
    pr_camp_cont_tab(fb, (PrRect){ r.x + r.w - cw, r.y + r.h - 1, cw, ch }, f->title, p->cont);
}
