/* gridcore presentation: the campaign's screens (pr_camp.h). */
#include "pr_blit.h"
#include "pr_lang.h"
#include "pr_words.h"
#include "pr_camp.h"

#include <math.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pr_glyph.h"
#include "pr_story.h"
#include "pr_text.h"


/* pack image k at (x, y) over fb (1-bit or 4-bit alpha masks: half or more
   opaque drawn) */
static int split_lines(const PrFont *f, const char *text, int w, char out[][480], int max);
static void blit(const GdPack *pk, int k, int x, int y, PrFrame *fb)
{
    GdImage im;
    if (!pk || k < 0)
        return;
    gd_pack_image_at(pk, k, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    int c0 = x < 0 ? -x : 0, c1 = x + im.width > fb->width ? fb->width - x : im.width;
    for (int r = y < 0 ? -y : 0; r < im.height && y + r < fb->height && c0 < c1; r++)
        /* soft edges and glows blend (2026-12-22; were cut at half) */
        (a4 ? pr_row_mask4 : pr_row_mask1)(&fb->pixels[(y + r) * fb->width + x + c0], im.pixels + r * im.width, im.mask + r * stride, c0, c1 - c0);
}

void pr_camp_blit(const GdPack *pk, int k, int x, int y, PrFrame *fb)
{
    blit(pk, k, x, y, fb);
}


/* a part of pack image k (sx, sy, sw, sh) at (x, y) */
static void blit_part(const GdPack *pk, int k, int x, int y, int sx, int sy, int sw, int sh, PrFrame *fb)
{
    GdImage im;
    if (!pk || k < 0)
        return;
    gd_pack_image_at(pk, k, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    for (int r = 0; r < sh && sy + r < im.height; r++)
        for (int c = 0; c < sw && sx + c < im.width; c++) {
            int ix = sx + c, iy = sy + r, px = x + c, py = y + r;
            if (px < 0 || py < 0 || px >= fb->width || py >= fb->height || ix < 0 || iy < 0)
                continue;
            int on = a4 ? ((im.mask[iy * stride + (ix >> 1)] >> (ix & 1 ? 0 : 4)) & 15) >= 8
                        : (im.mask[iy * stride + (ix >> 3)] & (0x80 >> (ix & 7))) != 0;
            if (on)
                fb->pixels[py * fb->width + px] = im.pixels[iy * im.width + ix];
        }
}


/* blit_part clipped to clip */
static void blit_part_clip(const GdPack *pk, int k, int x, int y, int sx, int sy, int sw, int sh, PrRect clip, PrFrame *fb)
{
    GdImage im;
    if (!pk || k < 0)
        return;
    gd_pack_image_at(pk, k, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    for (int r = 0; r < sh && sy + r < im.height; r++)
        for (int c = 0; c < sw && sx + c < im.width; c++) {
            int ix = sx + c, iy = sy + r, px = x + c, py = y + r;
            if (px < clip.x || py < clip.y || px >= clip.x + clip.w || py >= clip.y + clip.h || px < 0 || py < 0 ||
                px >= fb->width || py >= fb->height)
                continue;
            int on = a4 ? ((im.mask[iy * stride + (ix >> 1)] >> (ix & 1 ? 0 : 4)) & 15) >= 8
                        : (im.mask[iy * stride + (ix >> 3)] & (0x80 >> (ix & 7))) != 0;
            if (on)
                fb->pixels[py * fb->width + px] = im.pixels[iy * im.width + ix];
        }
}

/* the image's shape in one colour (a locked squad's black mechs), clipped */
static void blit_flat(const GdPack *pk, int k, int x, int y, int sx, int sy, int sw, int sh, uint16_t col, PrRect clip,
                      PrFrame *fb)
{
    GdImage im;
    if (!pk || k < 0)
        return;
    gd_pack_image_at(pk, k, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    for (int r = 0; r < sh && sy + r < im.height; r++)
        for (int c = 0; c < sw && sx + c < im.width; c++) {
            int ix = sx + c, iy = sy + r, px = x + c, py = y + r;
            if (px < clip.x || py < clip.y || px >= clip.x + clip.w || py >= clip.y + clip.h || px < 0 || py < 0 ||
                px >= fb->width || py >= fb->height)
                continue;
            int on = a4 ? ((im.mask[iy * stride + (ix >> 1)] >> (ix & 1 ? 0 : 4)) & 15) >= 8
                        : (im.mask[iy * stride + (ix >> 3)] & (0x80 >> (ix & 7))) != 0;
            if (on)
                fb->pixels[py * fb->width + px] = col;
        }
}

#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))

/* pack image k at k256 of 256 of its brightness (a locked island: 0.48,
   measured on 6500 pixels of two islands, VM 2026-12-24) */
static void blit_dark(const GdPack *pk, int k, int x, int y, int k256, PrFrame *fb)
{
    GdImage im;
    if (!pk || k < 0)
        return;
    gd_pack_image_at(pk, k, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    for (int r = 0; r < im.height; r++)
        for (int c = 0; c < im.width; c++) {
            int sx = x + c, sy = y + r;
            if (sx < 0 || sy < 0 || sx >= fb->width || sy >= fb->height)
                continue;
            int on = a4 ? ((im.mask[r * stride + (c >> 1)] >> (c & 1 ? 0 : 4)) & 15) >= 8
                        : (im.mask[r * stride + (c >> 3)] & (0x80 >> (c & 7))) != 0;
            if (!on)
                continue;
            unsigned p = im.pixels[r * im.width + c];
            fb->pixels[sy * fb->width + sx] = (uint16_t)((((p >> 11) * (unsigned)k256 >> 8) << 11) | ((((p >> 5) & 63u) * (unsigned)k256 >> 8) << 5) |
                                                         ((p & 31u) * (unsigned)k256 >> 8));
        }
}

/* pack image k in one tint (r, g, b) by its brightness: the dark outline
   stays dark, the lighter parts take the tint (tester 2026-12-01: the core and
   power icons white, a selected part yellow) */
static void blit_tint(const GdPack *pk, int k, int x, int y, int tr, int tg, int tb, PrFrame *fb)
{
    GdImage im;
    if (!pk || k < 0)
        return;
    gd_pack_image_at(pk, k, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    for (int r = 0; r < im.height; r++)
        for (int c = 0; c < im.width; c++) {
            int sx = x + c, sy = y + r;
            if (sx < 0 || sy < 0 || sx >= fb->width || sy >= fb->height)
                continue;
            int on = a4 ? ((im.mask[r * stride + (c >> 1)] >> (c & 1 ? 0 : 4)) & 15) >= 8
                        : (im.mask[r * stride + (c >> 3)] & (0x80 >> (c & 7))) != 0;
            if (!on)
                continue;
            uint16_t p = im.pixels[r * im.width + c];
            int pr = (p >> 11) << 3, pg = ((p >> 5) & 63) << 2, pb = (p & 31) << 3;
            int l = (pr * 3 + pg * 6 + pb) / 10, m = pr > pg ? (pr > pb ? pr : pb) : (pg > pb ? pg : pb);
            int v = (l + m) / 2 * 2; /* 0..510: half and more bright: the full tint */
            if (v > 255)
                v = 255;
            fb->pixels[sy * fb->width + sx] = RGB(tr * v / 255, tg * v / 255, tb * v / 255);
        }
}
#define BACK RGB(14, 18, 26)
#define BACK_LINE RGB(22, 28, 38)
#define BAND RGB(8, 10, 16)
#define BAND_LINE RGB(70, 150, 200)
#define BOX RGB(30, 38, 52)
#define BOX_ON RGB(46, 62, 86)
#define EDGE RGB(60, 72, 92)
#define CURSOR RGB(250, 206, 72)
#define TEXT RGB(236, 238, 244)
#define TEXT_DIM RGB(112, 118, 130)
#define TEXT_HEAD RGB(150, 200, 255)
#define TEXT_BODY RGB(200, 208, 222)

#define W_MARGIN 20
#define BAND_H 52
#define HINT_H 38

/* the fonts of the screen from large to small (pr_camp_draw), for words that are
   longer in another language */
static const PrFont *g_fit[5];
static const PrFont *fit(const PrFont *f, const char *t, int w)
{
    if (!f || pr_lang_now() == PR_LANG_EN || pr_font_width(f, t) <= w) /* the English places are the game's */
        return f;
    const PrFont *best = f;
    for (int i = 0; i < 5; i++)
        if (g_fit[i] && pr_font_width(g_fit[i], t) < pr_font_width(best, t)) {
            best = g_fit[i];
            if (pr_font_width(best, t) <= w)
                break;
        }
    return best;
}
static void fit_fonts(const PrCampScreen *s, const PrFont *small, int have_small)
{
    g_fit[0] = s->mid, g_fit[1] = s->textlb, g_fit[2] = s->textl, g_fit[3] = s->text, g_fit[4] = have_small ? small : NULL;
}

static uint16_t accent_color(int a)
{
    switch (a) {
    case PR_CAMP_GOLD: return RGB(232, 184, 64);
    case PR_CAMP_TEAL: return RGB(64, 196, 200);
    case PR_CAMP_RED: return RGB(214, 76, 68);
    case PR_CAMP_GREEN: return RGB(108, 196, 92);
    default: return RGB(96, 120, 160);
    }
}

static void frame_rect(PrFrame *fb, PrRect r, int t, uint16_t c)
{
    pr_fill(fb, (PrRect){ r.x, r.y, r.w, t }, c);
    pr_fill(fb, (PrRect){ r.x, r.y + r.h - t, r.w, t }, c);
    pr_fill(fb, (PrRect){ r.x, r.y, t, r.h }, c);
    pr_fill(fb, (PrRect){ r.x + r.w - t, r.y, t, r.h }, c);
}

/* a pill with text, right edge at x1, centred on cy; returns its width */
/* bold text (drawn twice, one pixel apart) with a black edge round it */
static void text_bold_edged(PrFrame *fb, const PrFont *f, int x, int y, const char *s, uint16_t col, int edge)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    for (int dy = -edge; dy <= edge; dy++)
        for (int dx = -edge; dx <= edge + 1; dx++)
            if (dx < 0 || dx > 1 || dy)
                pr_font_draw(fb, f, x + dx, y + dy, s, 0, all);
    pr_font_draw(fb, f, x, y, s, col, all);
    pr_font_draw(fb, f, x + 1, y, s, col, all);
}

/* bold text without an edge */
static void text_bold(PrFrame *fb, const PrFont *f, int x, int y, const char *s, uint16_t col)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    pr_font_draw(fb, f, x, y, s, col, all);
    pr_font_draw(fb, f, x + 1, y, s, col, all);
}

static int pill(PrFrame *fb, const PrFont *f, int x1, int cy, const char *t, uint16_t c, int filled)
{
    int w = pr_font_width(f, t) + 12, h = f->ascent - f->cap_top + 8, x = x1 - w, y = cy - h / 2;
    PrRect all = { 0, 0, fb->width, fb->height };
    pr_fill(fb, (PrRect){ x + 1, y, w - 2, h }, c);
    pr_fill(fb, (PrRect){ x, y + 1, w, h - 2 }, c);
    if (!filled)
        pr_fill(fb, (PrRect){ x + 1, y + 1, w - 2, h - 2 }, BOX);
    pr_font_draw(fb, f, x + 6, pr_text_y_centred(f, cy), t, filled ? RGB(16, 18, 24) : c, all);
    return w;
}

/* the text t wrapped into the box r (words; '\n' a new paragraph); returns
   the y after the last line */
static int wrap(PrFrame *fb, const PrFont *f, PrRect r, int y, const char *t, uint16_t c, int lh)
{
    char line[512];
    PrRect all = { 0, 0, fb ? fb->width : 0, fb ? fb->height : 0 }; /* fb NULL: measure only */
    while (*t && y + lh <= r.y + r.h) {
        const char *next;
        while (*t == ' ')
            t++;
        size_t n = pr_font_line(f, t, r.w, &next);
        if (n) {
            snprintf(line, sizeof line, "%.*s", (int)n, t);
            if (fb)
                pr_font_draw(fb, f, r.x + pr_font_lead(f, line, r.w), y, line, c, all);
            y += lh;
        }
        if (next > t && next[-1] == '\n')
            y += lh / 2;
        t = next;
    }
    return y;
}

void pr_camp_chips(PrCampScreen *s, int reputation, int grid, int grid_max, int cores)
{
    s->nchip = 3;
    snprintf(s->chip[0].label, sizeof s->chip[0].label, "REPUTATION");
    snprintf(s->chip[0].value, sizeof s->chip[0].value, "%d", reputation);
    s->chip[0].accent = PR_CAMP_GOLD;
    snprintf(s->chip[1].label, sizeof s->chip[1].label, "%s", pr_word("GRID"));
    snprintf(s->chip[1].value, sizeof s->chip[1].value, "%d/%d", grid, grid_max);
    s->chip[1].accent = PR_CAMP_TEAL;
    snprintf(s->chip[2].label, sizeof s->chip[2].label, "CORES");
    snprintf(s->chip[2].value, sizeof s->chip[2].value, "%d", cores);
    s->chip[2].accent = PR_CAMP_GREEN;
    s->tb_on = 1;
    s->tb_rep = reputation;
    s->tb_cores = cores;
    s->tb_grid = grid;
    s->tb_gridmax = grid_max;
    s->tb_def = 15; /* the game's base grid defense (G1, measured 15.4 %); upgrades: not in ours yet */
}


/* the game's pause menu layout (PR_CAMP_STYLE_PAUSE; VM picture 2026-11-28
   23:59, 640 x 360: the menu panel x 160 to 330, y 55 to 305; the side panel
   x 342 to 472; buttons 92 x 22 at a 32 pitch, the cursor's dark gold with a
   yellow edge). Ours on 640 x 480: the same x, the rows 4 / 3 apart.
   CLOSE MODEL: colours read from the picture, our fonts. */
/* the game's pause menu (vmclips/menus/pause.png, 2026-12-22) */
#define P_FILL RGB(8, 12, 16)
#define P_EDGE RGB(82, 93, 107)
#define P_BTN_EDGE RGB(74, 93, 123)
#define P_BTN RGB(24, 28, 41)
#define P_BTN_ON RGB(107, 97, 66) /* act_105950 */
#define P_BTN_ON_EDGE RGB(222, 199, 140)
#define P_HEAD RGB(94, 99, 115)
static void pause_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                       PrFrame *fb)
{
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    if (s->backdrop)
        memcpy(fb->pixels, s->backdrop, sizeof(uint16_t) * (size_t)(W * H));
    else
        pr_fill(fb, all, BACK);
    /* larger than the game's proportions */
    /* tester 2026-12-01: larger, bolder words, thicker frames; the side
       panel wider for the medals and the larger achievement boxes */
    const PrFont *bf = s->label ? s->label : small; /* the bold font */
    /* tester 2026-12-02: the menu box wider, the side box narrower, more room between */
    PrRect lp = { 60, 40, 264, 380 }, rp = { 346, 40, 234, 380 };
    pr_fill(fb, lp, P_FILL);
    frame_rect(fb, lp, 2, P_EDGE);
    int ty = lp.y + 14;
    if (have_big) { /* MENU in the 22 px font */
        const PrFont *mt = s->btn ? s->btn : big;
        int tw = pr_font_width(mt, s->title) + 1;
        text_bold(fb, mt, lp.x + (lp.w - tw) / 2, ty, s->title, TEXT);
        ty += mt->height + 8;
    }
    pr_fill(fb, (PrRect){ lp.x + 30, ty, lp.w - 60, 2 }, P_EDGE);
    int bw = 168, bh = 34, pitch = 48, by = ty + 18;
    for (int i = 0; i < s->n; i++) {
        if (i == s->sep_before) { /* a rule, then the item at the panel's foot (the game's Abandon Timeline) */
            int fy = lp.y + lp.h - bh - 22;
            pr_fill(fb, (PrRect){ lp.x + 30, fy - 16, lp.w - 60, 2 }, P_EDGE);
            by = fy;
        }
        PrRect br = { lp.x + (lp.w - bw) / 2, by, bw, bh };
        int on = i == s->cursor && !s->focus_side;
        pr_fill(fb, br, on ? P_BTN_ON : P_BTN);
        frame_rect(fb, br, on ? 3 : 2, on ? P_BTN_ON_EDGE : P_BTN_EDGE);
        if (have_small) {
            const char *t = s->item[i].line[0];
            int tw = pr_font_width(bf, t) + 1;
            text_bold(fb, bf, br.x + (br.w - tw) / 2, pr_text_y_centred(bf, br.y + br.h / 2), t, s->item[i].dim ? TEXT_DIM : TEXT);
        }
        by += pitch;
    }
    PrRect pop_at = { 0, 0, 0, 0 };
    if (s->nside > 0) {
        pr_fill(fb, rp, P_FILL);
        frame_rect(fb, rp, 2, P_EDGE);
        int y = rp.y + 14;
        const PrFont *small_ = small;
        small = bf; /* the side panel's words: the bold font */
        for (int k = 0; k < s->nside && have_small; k++) {
            int tw = pr_font_width(small, s->side[k]);
            int kind = s->side_head[k];
            if (kind == 1) { /* a section title between two short rules */
                if (k > 0)
                    y += 10;
                int cx = rp.x + (rp.w - tw) / 2;
                pr_fill(fb, (PrRect){ rp.x + 10, y + small->height / 2, cx - rp.x - 16, 2 }, P_EDGE);
                pr_fill(fb, (PrRect){ cx + tw + 6, y + small->height / 2, rp.x + rp.w - 10 - (cx + tw + 6), 2 }, P_EDGE);
                text_bold(fb, small, cx, y, s->side[k], P_HEAD);
                y += small->height + 8;
            } else if (kind == 2 && s->pack) {
                /* the squad's achievements: the pictures side by side in
                   one frame, the victory medals under them on a band (the
                   game's pause menu, VM 2026-12-01 21:52; tester 2026-12-02:
                   "on top of each other") */
                int iw = 50, gap = 2, n = s->nicons, mh = 0, nm = 0, mwid = 0;
                for (int i = 0; i < 3; i++)
                    if (s->medal[i]) {
                        GdImage mi;
                        gd_pack_image_at(s->pack, s->medal[i] - 1, &mi);
                        mh = mi.height > mh ? mi.height : mh;
                        mwid = mi.width / 5;
                        nm++;
                    }
                int tot = n * iw + (n - 1) * gap, x = rp.x + (rp.w - tot) / 2;
                if (n > 0)
                    frame_rect(fb, (PrRect){ x - 3, y - 3, tot + 6, iw + 6 }, 2, P_EDGE);
                for (int i = 0; i < n; i++) {
                    PrRect ib = { x + i * (iw + gap), y, iw, iw };
                    pr_fill(fb, ib, P_BTN);
                    if (s->icons[i]) {
                        GdImage ai;
                        gd_pack_image_at(s->pack, s->icons[i] - 1, &ai);
                        blit(s->pack, s->icons[i] - 1, ib.x + (iw - ai.width) / 2, ib.y + (iw - ai.height) / 2, fb);
                    }
                    int on = s->focus_side && i == s->icon_sel;
                    frame_rect(fb, ib, on ? 3 : 2, on ? P_BTN_ON_EDGE : P_EDGE);
                    if (on)
                        pop_at = ib;
                }
                y += (n > 0 ? iw + 10 : 0);
                if (nm > 0) { /* the medals, one under each picture, on a band */
                    int bandw = tot > 0 ? tot : nm * (iw + gap);
                    int bx = rp.x + (rp.w - bandw) / 2;
                    pr_fill(fb, (PrRect){ bx, y + mh / 2 - 6, bandw, 12 }, P_BTN);
                    frame_rect(fb, (PrRect){ bx, y + mh / 2 - 6, bandw, 12 }, 1, P_EDGE);
                    for (int i = 0, j = 0; i < 3; i++)
                        if (s->medal[i]) {
                            GdImage mi;
                            gd_pack_image_at(s->pack, s->medal[i] - 1, &mi);
                            int cx = bx + (j * 2 + 1) * bandw / (nm * 2);
                            blit_part(s->pack, s->medal[i] - 1, cx - mwid / 2, y, s->medal_fr[i] * mwid, 0, mwid, mi.height, fb);
                            j++;
                        }
                    y += mh + 8;
                }
            } else if (kind == 5 || kind == 6) {
                /* Island Progress as the game's box (VM picture 2026-12-01
                   21:51): the islands' names in two columns of two, in one
                   frame; a secured island green */
                int n = 0;
                while (k + n < s->nside && n < 4 && (s->side_head[k + n] == 5 || s->side_head[k + n] == 6))
                    n++;
                int rows = (n + 1) / 2, lh = small->height + 4, gw = 184; /* narrower */
                PrRect gb = { rp.x + (rp.w - gw) / 2, y - 3, gw, rows * lh + 8 };
                frame_rect(fb, gb, 2, P_EDGE);
                for (int i = 0; i < n; i++) {
                    const char *nm = s->side[k + i];
                    int col = i / 2, row = i % 2, cw = gb.w / 2;
                    int nw = pr_font_width(small, nm);
                    pr_font_draw(fb, small, gb.x + col * cw + (cw - nw) / 2, gb.y + 5 + row * lh, nm,
                                 s->side_head[k + i] == 6 ? RGB(49, 255, 49) : TEXT, all);
                }
                y += gb.h + 6;
                k += n - 1;
            } else if (kind == 3 || kind == 4) { /* a line: dim or bright */
                pr_font_draw(fb, small, rp.x + (rp.w - tw) / 2, y, s->side[k], kind == 3 ? TEXT_DIM : TEXT, all);
                y += small->height + 4;
            } else { /* a value in a box: the 22 px font */
                const PrFont *vf = s->btn ? s->btn : small;
                int vw = pr_font_width(vf, s->side[k]) + 1, gw = 184;
                PrRect vb = { rp.x + (rp.w - gw) / 2, y - 3, gw, vf->height + 10 };
                int sub = k + 1 < s->nside && s->side_head[k + 1] == 7; /* a small dim line in the same box */
                vb.h += sub ? small_->height : 0;
                frame_rect(fb, vb, 2, P_EDGE);
                text_bold(fb, vf, rp.x + (rp.w - vw) / 2, y + 2, s->side[k], TEXT);
                y += vf->height + 14;
                if (sub) {
                    k++;
                    pr_font_draw(fb, small_, rp.x + (rp.w - pr_font_width(small_, s->side[k])) / 2, y - 13, s->side[k], RGB(132, 134, 136), all);
                    y += small_->height;
                }
            }
        }
        small = small_;
    }
    if (have_small && s->hint[0])
        pr_hint_line(fb, small, W / 2, lp.y + lp.h + 22, s->hint, TEXT, 1);
    if (s->focus_side && pop_at.w > 0 && have_small) {
        /* the selected achievement's popup: shown while it is selected, white
           frame and words, the title bold, the 13 px text, a narrower box
 */
        const PrFont *tf13 = s->textb ? s->textb : bf;
        small = s->text ? s->text : small;
        const char *t1 = s->icon_title[s->icon_sel], *t2 = s->icon_text[s->icon_sel];
        PrRect pb = { rp.x + (rp.w - 210) / 2, pop_at.y + pop_at.h + 8, 210, 0 };
        /* the text wrapped to the box */
        char lines[6][192];
        int nl = 0, maxw = pb.w - 20;
        const char *w = t2;
        while (*w && nl < 6) {
            int len = 0, last_space = -1;
            char buf[192];
            while (w[len] && len < 63) {
                buf[len] = w[len];
                buf[len + 1] = '\0';
                if (pr_font_width(small, buf) > maxw)
                    break;
                if (w[len] == ' ')
                    last_space = len;
                len++;
            }
            if (w[len] && last_space > 0)
                len = last_space;
            snprintf(lines[nl++], sizeof lines[0], "%.*s", len, w);
            w += len;
            while (*w == ' ')
                w++;
        }
        int lh = small->height + 3;
        pb.h = 12 + (tf13->height + 6) + nl * lh + 8;
        pr_fill(fb, pb, P_FILL);
        frame_rect(fb, pb, 2, RGB(255, 255, 255));
        text_bold(fb, tf13, pb.x + 10, pb.y + 8, t1, RGB(255, 255, 255));
        for (int l = 0; l < nl; l++)
            pr_font_draw(fb, small, pb.x + 10, pb.y + 8 + tf13->height + 6 + l * lh, lines[l], RGB(255, 255, 255), all);
    }
}


/* the game's main menu (PR_CAMP_STYLE_MAIN; VM picture act_69046, 960 x 540
   view: the bands x 0 to 258, rows from y 158 at a 39 pitch, about 32 high,
   the cursor's band to x 370 in a pale gold; ours at 0.889). CLOSE MODEL:
   positions and colours read from one picture; our label font. */
/* menu_new_game_0: a band is the panel colour at 0.75 over the picture; the
   chosen one gold with a faint edge over and under it */
#define M_BAND RGB(8, 12, 16)
#define M_BAND_ON RGB(173, 158, 115)
static void text_edged(PrFrame *fb, const PrFont *f, int x, int y, const char *t, uint16_t c);
static void blend_rect(PrFrame *fb, PrRect r, uint16_t c, int a)
{
    int q = 256 - a, cr = (c >> 11) * a, cg = ((c >> 5) & 63) * a, cb = (c & 31) * a;
    for (int y = r.y < 0 ? 0 : r.y; y < r.y + r.h && y < fb->height; y++)
        for (int x = r.x < 0 ? 0 : r.x; x < r.x + r.w && x < fb->width; x++) {
            uint16_t *d = &fb->pixels[y * fb->width + x];
            *d = (uint16_t)(((cr + (*d >> 11) * q) >> 8) << 11 | ((cg + ((*d >> 5) & 63) * q) >> 8) << 5 | ((cb + (*d & 31) * q) >> 8));
        }
}
/* what was drawn in r since it was kept in OLD, at a256 of 256 */
static void fade_keep(const PrFrame *fb, PrRect r, uint16_t *old)
{
    for (int y = 0; y < r.h; y++)
        memcpy(old + y * r.w, &fb->pixels[(r.y + y) * fb->width + r.x], sizeof *old * (size_t)r.w);
}
static void fade_mix(PrFrame *fb, PrRect r, const uint16_t *old, int a256)
{
    unsigned a = (unsigned)a256 >> 3;
    for (int y = 0; y < r.h; y++)
        for (int x = 0; x < r.w; x++) {
            uint16_t *d = &fb->pixels[(r.y + y) * fb->width + r.x + x];
            uint32_t p = old[y * r.w + x], q = *d;
            if (p == q)
                continue;
            p = (p | p << 16) & 0x07E0F81Fu, q = (q | q << 16) & 0x07E0F81Fu;
            p = (p + (((q - p) * a) >> 5)) & 0x07E0F81Fu;
            *d = (uint16_t)(p | p >> 16);
        }
}

/* main_out (the game's, clip 2026-12-24 16:23:43, frame by frame): the title
   fades in 490 ms; the bars go out to the left one after the other, 43 ms
   apart, 320 ms each, their words fading */
static void main_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                      PrFrame *fb)
{
    static uint16_t kept[560 * 120];
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    pr_fill(fb, all, RGB(40, 34, 56));
    for (int k = 0; k < 4 && s->pack; k++) /* the layers, bottom right */
        if (s->art[k]) {
            GdImage im;
            gd_pack_image_at(s->pack, s->art[k] - 1, &im);
            blit(s->pack, s->art[k] - 1, W - im.width, H - im.height, fb);
        }
    if (s->title1 && s->pack && s->main_out < 490) {
        PrRect tr = { 20, 18, 0, 0 };
        GdImage im;
        gd_pack_image_at(s->pack, s->title1 - 1, &im);
        tr.w = im.width > 560 ? 560 : im.width, tr.h = im.height > 120 ? 120 : im.height;
        if (s->main_out)
            fade_keep(fb, tr, kept);
        blit(s->pack, s->title1 - 1, 20, 18, fb);
        if (s->main_out)
            fade_mix(fb, tr, kept, 256 - s->main_out * 256 / 490);
    }
    /* two groups (tester 2026-12-16: the spacing and the text; the game's
       menu as the model): the main items in narrow bands under the title,
       the medium font; the lower items (profile, achievements, statistics)
       smaller at the bottom left */
    /* tester 2026-12-16: the main group lower, both groups' words larger and
       bold; the cursor's band grows out (main_ext) */
    const PrFont *mf = have_big ? big : s->mid ? s->mid : small;
    const PrFont *lf2 = s->mid ? s->mid : have_small ? small : mf;
    int nlow = 0;
    for (int i = 0; i < s->n; i++)
        nlow += s->item[i].lower != 0;
    int y = 128, ly = H - 30 - nlow * 25;
    for (int i = 0; i < s->n; i++) {
        int on = i == s->cursor, low = s->item[i].lower != 0;
        int bh = low ? 21 : 30, bw = low ? 170 : 200;
        int *py = low ? &ly : &y;
        int ext = on ? (low ? 40 : 70) * (s->main_ext > 256 ? 256 : s->main_ext) / 256 : 0;
        int out = s->main_out ? (s->main_out - 43 * i) * 256 / 320 : 0; /* how far it is gone */
        out = out < 0 ? 0 : out;
        if (out >= 256) {
            *py += low ? 25 : 36;
            continue;
        }
        PrRect row = { 0, *py, 400, bh };
        bw = bw * (256 - out) / 256, ext = ext * (256 - out) / 256;
        blend_rect(fb, (PrRect){ 0, *py, bw + ext, bh }, on ? M_BAND_ON : M_BAND, on ? 256 : 192);
        if (out)
            fade_keep(fb, row, kept);
        if (on) {
            blend_rect(fb, (PrRect){ 0, *py - 3, bw + ext, 3 }, M_BAND_ON, 72);
            blend_rect(fb, (PrRect){ 0, *py + bh, bw + ext, 3 }, M_BAND_ON, 72);
        }
        const PrFont *f = low ? lf2 : mf;
        if (f)
            text_bold(fb, f, low ? 26 : 32, pr_text_y_centred(f, *py + bh / 2), s->item[i].line[0],
                      s->item[i].dim ? TEXT_DIM : on ? RGB(255, 255, 255) : TEXT);
        if (out)
            fade_mix(fb, row, kept, 256 - out);
        *py += low ? 25 : 36;
    }
    if (have_small && nlow && !s->hint[0]) { /* the game's copyright line */
        const char *c = "(c) 2018 Subset Games";
        text_edged(fb, small, (W - pr_font_width(small, c)) / 2, H - 6 - small->height, c, TEXT);
    }
    if (have_small && s->header[0] && !nlow) /* a line at the bottom left */
        pr_font_draw(fb, small, 40, H - 40, s->header, TEXT_DIM, all);
    if (have_small && s->hint[0])
        pr_hint_line(fb, small, W / 2, H - 14, s->hint, TEXT, 1);
}


/* the game's squad screen (PR_CAMP_STYLE_SQUAD; VM picture sqd_4037, 960 x
   540: the hangar at the left, Back / Start at the top centre, the squad
   panel x 518 to 832, y 140 to 485 with its name tab, its achievements and
   three mech rows). Ours: the panel at the right of the 4:3 screen.
   CLOSE MODEL: positions and colours read from one picture. */
static void text_edged(PrFrame *fb, const PrFont *f, int x, int y, const char *s, uint16_t col);
#define S_PANEL RGB(8, 12, 16)
#define S_EDGE RGB(222, 199, 140)
#define S_ROW RGB(24, 28, 41)
#define S_ROW_EDGE RGB(74, 93, 123)
/* the game's "file" boxes (VM picture act_73118, measured 2026-12-01): a
   tab in the edge colour with the title, a band to its right, the body; the
   selected box beige (222, 199, 140) with an olive band (107, 97, 66), the
   other steel blue (74, 93, 123) with a dark band (33, 40, 57) */
#define F_SEL_EDGE RGB(222, 199, 140)
#define F_SEL_BAND RGB(107, 97, 66)
#define F_OFF_EDGE RGB(74, 93, 123)
#define F_OFF_BAND RGB(33, 40, 57)

/* the file style's title tab (VM picture act_73118, tester 2026-12-01): its
   top 5 px over the band's top (band_y); its right side cuts down at 45
   degrees for the upper half of its height, then goes straight down to the
   band's foot (band_y + bh); the title bold, white. maxw: the widest tab.
   bw: the band's width: in Arabic the tab is at its right end, its left side
   cut (VM 2026-12-26, all pages) */
static int file_tab(PrFrame *fb, int x, int bw, int band_y, int bh, const PrFont *tf, const char *title, uint16_t edge, int maxw)
{
    int rise = 5, th = bh + rise, cut = th / 2;
    const PrFont *big = tf;
    if (tf)
        tf = fit(tf, title, maxw - cut - 14);
    int tw = tf ? pr_font_width(tf, title) + 22 : 80;
    if (tw > maxw - cut)
        tw = maxw - cut;
    const int rtl = pr_lang_rtl();
    for (int y = 0; y < th; y++) {
        int w = tw + (y < cut ? y : cut);
        pr_fill(fb, (PrRect){ rtl ? x + bw - w : x, band_y - rise + y, w, 1 }, edge);
    }
    if (tf)
        /* the title near the tab's foot (tester 2026-12-02: "a bit lower,
           aligned near the bottom of the text box", all file boxes) */
        text_bold_edged(fb, tf, rtl ? x + bw - 11 - pr_font_width(tf, title) : x + 10, band_y + bh - big->height - 2 + (big->height - tf->height) / 2, title, RGB(255, 255, 255), 1);
    return tw + cut; /* the tab's width at its foot */
}

/* a file box: r is the whole box (band and body); returns the body's top.
   The tab (VM picture act_73118, tester 2026-12-01): its top 5 px over the
   box's top edge; its right side cuts down at 45 degrees for the upper half
   of its height, then goes straight down to the band's foot. */
static int file_box(PrFrame *fb, PrRect r, const PrFont *tf, const char *title, int sel)
{
    uint16_t edge = sel ? F_SEL_EDGE : F_OFF_EDGE, band = sel ? F_SEL_BAND : F_OFF_BAND;
    int bh = tf ? tf->height + 8 : 24, rise = 5;
    pr_fill(fb, r, S_PANEL);
    pr_fill(fb, (PrRect){ r.x, r.y, r.w, bh }, band);
    frame_rect(fb, r, 2, edge);
    pr_fill(fb, (PrRect){ r.x, r.y + bh, r.w, 2 }, edge);
    file_tab(fb, r.x, r.w, r.y, bh, tf, title, edge, r.w - 12);
    (void)rise;
    return r.y + bh + 2;
}

/* a double edge: a 1 px line,
   a 1 px gap, a 1 px line */
static void double_edge(PrFrame *fb, PrRect r, uint16_t c)
{
    frame_rect(fb, r, 1, c);
    frame_rect(fb, (PrRect){ r.x + 2, r.y + 2, r.w - 4, r.h - 4 }, 1, c);
}

/* the CONTINUE tab hanging under a panel's lower right corner (VM pictures
   act_66193, Perfect Island 2026-12-02 10:29): cb its box; the left side
   slants in toward the bottom at 45 degrees ("\"), a double edge (tester
   2026-12-02: "angled in the wrong direction"; "a 2nd outline"); the words
   with the A glyph centred in the part right of the slant */
static void cont_tab(PrFrame *fb, PrRect cb, const PrFont *f, const char *label)
{
    const uint16_t fill = RGB(30, 38, 56), e = F_OFF_EDGE;
    for (int y = 0; y < cb.h; y++) {
        int cut = y;
        pr_fill(fb, (PrRect){ cb.x + cut, cb.y + y, cb.w - cut, 1 }, fill);
        pr_fill(fb, (PrRect){ cb.x + cut, cb.y + y, 1, 1 }, e); /* the outer slant */
        if (y >= 2 && y < cb.h - 2)
            pr_fill(fb, (PrRect){ cb.x + cut + 3, cb.y + y, 1, 1 }, e); /* the inner slant */
    }
    pr_fill(fb, (PrRect){ cb.x, cb.y, cb.w, 1 }, e);
    pr_fill(fb, (PrRect){ cb.x + cb.h - 1, cb.y + cb.h - 1, cb.w - cb.h + 1, 1 }, e);
    pr_fill(fb, (PrRect){ cb.x + cb.w - 1, cb.y, 1, cb.h }, e);
    pr_fill(fb, (PrRect){ cb.x + 5, cb.y + 2, cb.w - 7, 1 }, e);
    pr_fill(fb, (PrRect){ cb.x + cb.h - 1, cb.y + cb.h - 3, cb.w - cb.h - 1, 1 }, e);
    pr_fill(fb, (PrRect){ cb.x + cb.w - 3, cb.y + 2, 1, cb.h - 4 }, e);
    char t[144];
    snprintf(t, sizeof t, "A: %s", label);
    int x0 = cb.x + cb.h / 2;
    pr_hint_line(fb, f, x0 + (cb.x + cb.w - x0) / 2, cb.y + cb.h / 2, t, RGB(255, 255, 255), 1);
}

void pr_camp_cont_tab(PrFrame *fb, PrRect r, const PrFont *f, const char *label)
{
    cont_tab(fb, r, f, label);
}

/* a centred text's line: a word needs the space after it too, but not the last one */
static size_t centred_line(const PrFont *f, const char *t, int w, const char **next)
{
    if (!strchr(t, '\n') && pr_font_width(f, t) <= w) {
        *next = t + strlen(t);
        return strlen(t);
    }
    return pr_font_line(f, t, w - pr_font_width(f, " "), next);
}

/* centred wrapped text in r from y; returns the y under it */
static int wrap_centred(PrFrame *fb, const PrFont *f, int cx, int maxw, int y, int lines, const char *w, uint16_t col, int bold)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    char buf[512];
    for (int l = 0; l < lines && *w; l++) {
        const char *next;
        snprintf(buf, sizeof buf, "%.*s", (int)centred_line(f, w, maxw - bold, &next), w);
        int x = cx - (pr_font_width(f, buf) + bold) / 2;
        if (bold)
            text_bold(fb, f, x, y, buf, col);
        else
            pr_font_draw(fb, f, x, y, buf, col, all);
        y += f->height + 5; /* tester 2026-12-02: the warning's text was cramped */
        w = next;
    }
    return y;
}

/* the lines wrap_centred makes of w at maxw */
static int count_lines(const PrFont *f, const char *w, int maxw)
{
    int n = 0;
    for (; *w && n < 64; n++)
        centred_line(f, w, maxw, &w);
    return n;
}

/* a health bar as the game's hangar (VM picture act_73118): a steel frame,
   a dark inset, one green cell per point; the number over its top. Returns
   the width. */
static int stat_health(PrFrame *fb, const PrFont *nf, int x, int y, int hp)
{
    int cells = hp < 1 ? 1 : hp > 8 ? 8 : hp, cw = 4;
    PrRect hb = { x, y, cells * (cw + 1) + 3, 10 };
    pr_fill(fb, hb, F_OFF_EDGE);
    pr_fill(fb, (PrRect){ hb.x + 1, hb.y + 1, hb.w - 2, hb.h - 2 }, S_PANEL);
    for (int c = 0; c < cells; c++)
        pr_fill(fb, (PrRect){ hb.x + 2 + c * (cw + 1), hb.y + 2, cw, hb.h - 4 }, RGB(49, 255, 49));
    if (nf) { /* the number: its foot over the bar's top edge by two pixels */
        char num[8];
        snprintf(num, sizeof num, "%d", hp);
        int cap = nf->ascent - nf->cap_top;
        text_bold_edged(fb, nf, x + (hb.w - pr_font_width(nf, num) - 1) / 2, y + 2 - cap - nf->cap_top, num,
                        RGB(255, 255, 255), 1);
    }
    return hb.w;
}

/* the move icon with the number in its middle (VM picture act_73118) */
static int stat_move(const PrCampScreen *s, PrFrame *fb, const PrFont *nf, int x, int y, int mv)
{
    if (!s->icon_move || !s->pack)
        return 0;
    GdImage ii;
    gd_pack_image_at(s->pack, s->icon_move - 1, &ii);
    PrRect all = { 0, 0, fb->width, fb->height };
    for (int d = 0; d < 4; d++) /* the steel outline (the game's) */
        blit_flat(s->pack, s->icon_move - 1, x + (d == 0) - (d == 1), y + (d == 2) - (d == 3), 0, 0, ii.width, ii.height, F_OFF_EDGE,
                  all, fb);
    blit(s->pack, s->icon_move - 1, x, y, fb);
    if (nf) {
        char num[8];
        snprintf(num, sizeof num, "%d", mv);
        int cap = nf->ascent - nf->cap_top;
        text_bold_edged(fb, nf, x + (ii.width - pr_font_width(nf, num) - 1) / 2, y + ii.height / 2 - cap / 2 - nf->cap_top - 2,
                        num, RGB(255, 255, 255), 1);
    }
    return ii.width;
}

/* the ink columns (alpha >= 8 of 15, the drawn pixels) of a part of a pack image: *x0 the first, *x1
   the last, relative to sx; 0, or -1 with no ink */
static int g_ink_y0, g_ink_y1; /* img_ink_x's rows of ink (the last call) */

static int img_ink_x(const GdPack *pk, int k, int sx, int sw, int sh, int *x0, int *x1)
{
    GdImage im;
    gd_pack_image_at(pk, k, &im);
    if (!im.mask)
        return -1;
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    *x0 = sw;
    *x1 = -1;
    g_ink_y0 = sh;
    g_ink_y1 = -1;
    for (int y = 0; y < sh && y < im.height; y++)
        for (int x = 0; x < sw && sx + x < im.width; x++) {
            int X = sx + x, on;
            if (a4)
                on = ((im.mask[y * stride + X / 2] >> (X & 1 ? 0 : 4)) & 15) >= 8; /* as blit draws (faint shadow pixels are not drawn) */
            else
                on = (im.mask[y * stride + X / 8] >> (7 - (X & 7))) & 1;
            if (on) {
                if (x < *x0)
                    *x0 = x;
                if (x > *x1)
                    *x1 = x;
                if (y < g_ink_y0)
                    g_ink_y0 = y;
                g_ink_y1 = y;
            }
        }
    return *x1 < 0 ? -1 : 0;
}

/* a mech's picture centred on its ink in box b (tester 2026-12-01: the
   pilot's mech was left of the middle); dx moves it */
static void mech_centred(const PrCampScreen *s, const PrCampMech *mc, PrRect b, int dx, PrFrame *fb)
{
    if (mc->sprite) {
        int sw = mc->sw, sh = mc->sh, x0 = 0, x1 = sw - 1, y0 = 0, y1 = sh - 1;
        if (img_ink_x(s->pack, mc->sprite - 1, mc->sx, sw, sh, &x0, &x1) < 0) {
            x0 = 0;
            x1 = sw - 1;
        } else
            y0 = g_ink_y0, y1 = g_ink_y1; /* centred on the ink both ways */
        int iw = x1 - x0 + 1, ih = y1 - y0 + 1;
        int cw = iw > b.w - 2 ? b.w - 2 : iw, ch = ih > b.h - 2 ? b.h - 2 : ih;
        blit_part(s->pack, mc->sprite - 1, b.x + (b.w - cw) / 2 + dx, b.y + (b.h - ch) / 2, mc->sx + x0 + (iw - cw) / 2,
                  y0 + (ih - ch) / 2, cw, ch, fb);
    } else if (mc->icon) {
        GdImage mi;
        gd_pack_image_at(s->pack, mc->icon - 1, &mi);
        blit(s->pack, mc->icon - 1, b.x + (b.w - mi.width) / 2 + dx, b.y + (b.h - mi.height) / 2, fb);
    }
}

static void stage_picture_clip(const PrCampScreen *s, int cx, int cy, PrRect clip, PrFrame *fb);

/* pack image k with its strength k255, only where mask (at mx, my) is set
   (mask < 0: everywhere) */
static void blit_masked(const GdPack *pk, int k, int x, int y, int k255, int mask, int mx, int my, PrFrame *fb)
{
    GdImage im, mk;
    if (!pk || k < 0)
        return;
    gd_pack_image_at(pk, k, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8, m4 = 0, ms = 0;
    if (mask >= 0) {
        gd_pack_image_at(pk, mask, &mk);
        m4 = (mk.flags & GD_IMAGE_ALPHA4) != 0;
        ms = m4 ? (mk.width + 1) / 2 : (mk.width + 7) / 8;
    }
    for (int r = 0; r < im.height; r++)
        for (int c = 0; c < im.width; c++) {
            int sx = x + c, sy = y + r;
            if (sx < 0 || sy < 0 || sx >= fb->width || sy >= fb->height)
                continue;
            int a = a4 ? ((im.mask[r * stride + (c >> 1)] >> (c & 1 ? 0 : 4)) & 15) * 17
                       : (im.mask[r * stride + (c >> 3)] & (0x80 >> (c & 7))) != 0 ? 255 : 0;
            if (a && mask >= 0) {
                int u = sx - mx, v = sy - my;
                if (u < 0 || u >= mk.width || v >= mk.height)
                    continue;
                if (v >= 0 && !(m4 ? ((mk.mask[v * ms + (u >> 1)] >> (u & 1 ? 0 : 4)) & 15) >= 8 : (mk.mask[v * ms + (u >> 3)] & (0x80 >> (u & 7))) != 0))
                    continue;
            }
            a = a * k255 / 255;
            if (!a)
                continue;
            uint16_t p = im.pixels[r * im.width + c], *d = &fb->pixels[sy * fb->width + sx];
            int o = *d, w = 255 - a;
            *d = (uint16_t)((((p >> 11) * a + (o >> 11) * w + 127) / 255) << 11 | ((((p >> 5) & 63) * a + ((o >> 5) & 63) * w + 127) / 255) << 5 |
                            ((p & 31) * a + (o & 31) * w + 127) / 255);
        }
}

/* The hangar with the squad on its three pads. ms < 0: at rest; else the
   start of a campaign, ms after Start (game video 2026-12-22 16:53:52,
   22 pictures a second, the art's places matched to a pixel): the platforms
   go down 13 pixels in 1.18 s with their shadow, the lights turn red and
   beat; from 2.11 s the pads open one after the other (0.55 s), each
   platform's halves slide apart (186 pixels a second) and the mech falls
   145 ms later (155 pixels a second). Places in the art's pixels (370 x 344,
   packed at 1.32). */
void pr_camp_hangar(const PrCampScreen *s, int ms, PrFrame *fb)
{
    static const int pad[3][2] = { { 184, 122 }, { 139, 156 }, { 94, 190 } };
    static const uint8_t beat[12] = { 0, 42, 107, 220, 244, 255, 242, 244, 125, 25, 0, 0 }; /* 40 ms each */
    const int AX = -28, AY = -78;
#define HX(v) (AX + (v) * 132 / 100)
#define HY(v) (AY + (v) * 132 / 100)
    pr_fill(fb, (PrRect){ 0, 0, fb->width, fb->height }, RGB(9, 7, 8));
    if (!s->pack)
        return;
    const GdPack *pk = s->pack;
    const PrCampSquad *q = s->cursor >= 0 && s->cursor < s->n && s->cursor < PR_CAMP_SQUADS ? &s->squad[s->cursor] : NULL;
    if (s->art[0])
        blit(pk, s->art[0] - 1, HX(33), HY(34), fb);
    if (s->hangar_clouds) { /* repeated, drifting to the right */
        GdImage im;
        gd_pack_image_at(pk, s->hangar_clouds - 1, &im);
        for (int x = s->hangar_drift % im.width - im.width; x < HX(369); x += im.width)
            blit_part_clip(pk, s->hangar_clouds - 1, x, HY(113), 0, 0, im.width, im.height, (PrRect){ 0, 0, HX(369), fb->height }, fb);
    }
    int drop = ms < 0 ? 0 : ms / 91 < 13 ? ms / 91 : 13;
    int open[3];
    for (int m = 0; m < 3; m++) {
        open[m] = ms < 0 ? -1 : ms - PR_HANGAR_OPEN_MS(m);
        int dx = open[m] * 186 / 1000;
        if (open[m] >= 0 && dx < 30 && s->hangar_l && s->hangar_r) { /* the halves: under the floor, seen through the hole */
            blit(pk, s->hangar_l - 1, HX(pad[m][0] - dx), HY(pad[m][1] + 13), fb);
            blit(pk, s->hangar_r - 1, HX(pad[m][0] + dx), HY(pad[m][1] + 13), fb);
        }
    }
    if (s->art[1])
        blit(pk, s->art[1] - 1, AX, AY, fb);
    if (!q)
        return;
    for (int m = 0; m < 3; m++) {
        int px = pad[m][0], py = pad[m][1], mask = s->hangar_mask - 1, mx = HX(px + 1), my = HY(py - 3);
        if (drop < 13 && s->hangar_shadow)
            blit(pk, s->hangar_shadow - 1 + drop, HX(px + 29), HY(py + 41), fb);
        if (s->art[2] && open[m] < 0)
            blit_masked(pk, s->art[2] - 1, HX(px), HY(py + drop), 255, drop ? mask : -1, mx, my, fb);
        int red = ms >= 0 && s->hangar_red, lv = red ? open[m] >= 0 ? 255 : 90 + 165 * beat[(ms + 440) / 40 % 12] / 255 : 255;
        if (red || s->art[3])
            blit_masked(pk, (red ? s->hangar_red : s->art[3]) - 1, HX(px - 12), HY(py + 9), lv, -1, 0, 0, fb);
        const PrCampMech *mc = &q->mech[m];
        int fall = open[m] > PR_HANGAR_FALL_MS ? (open[m] - PR_HANGAR_FALL_MS) * 155 / 1000 : 0;
        if (!mc->sprite || fall > 60)
            continue;
        /* the unit's place on its tile (the game's offset), the tile's centre at (29, 14) of the platform's picture */
        int x0 = 0, x1 = mc->sw - 1;
        if (img_ink_x(pk, mc->sprite - 1, mc->sx, mc->sw, mc->sh, &x0, &x1) < 0)
            x0 = 0, x1 = mc->sw - 1;
        int x = HX(px + 29) - (x0 + x1) / 2, y = HY(py + 14 + mc->oy + drop + fall) + mc->sh * 132 / 175 - mc->sh; /* their feet: the pictures are packed at 1.75 */
        if (ms >= 0 && mc->sx == 0)
            blit_masked(pk, mc->sprite - 1, x, y, 255, mask, mx, my, fb);
        else
            blit_part(pk, mc->sprite - 1, x, y, mc->sx, 0, mc->sw, mc->sh, fb);
    }
#undef HX
#undef HY
}

/* the clouds at rest one step on: only their pixels on the screen that still
   show the old place (the boxes and the hangar in front stay). Returns the
   changed rectangle */
PrRect pr_camp_hangar_drift(PrCampScreen *s, int drift, PrFrame *fb)
{
    PrRect r = { 0, -78 + 113 * 132 / 100, 220, 0 }; /* the bay: the pads cover their holes */
    if (!s->pack || !s->hangar_clouds)
        return r;
    GdImage im;
    gd_pack_image_at(s->pack, s->hangar_clouds - 1, &im);
    r.h = im.height;
    int w = im.width, o0 = s->hangar_drift % w, o1 = drift % w;
    for (int y = 0; y < r.h && r.y + y < fb->height; y++) {
        const uint16_t *row = &im.pixels[y * w];
        uint16_t *d = &fb->pixels[(r.y + y) * fb->width];
        for (int x = r.w - 1; x >= 0; x--)
            if (d[x] == row[(x + w - o0) % w])
                d[x] = row[(x + w - o1) % w];
    }
    s->hangar_drift = drift;
    return r;
}

/* the game's squad screen (hangar; VM picture act_73118): the Time Traveler
   box at the lower left, the squad box at the right, the file style. */
static void squad_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                       PrFrame *fb)
{
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    (void)all;
    const PrCampSquad *q = s->cursor >= 0 && s->cursor < s->n && s->cursor < PR_CAMP_SQUADS ? &s->squad[s->cursor] : NULL;
    pr_camp_hangar(s, -1, fb);
    const PrFont *tf = have_big ? big : small; /* the larger words */
    const PrFont *mf = s->mid ? s->mid : tf;          /* the mech and pilot names */
    /* Back | Start at the top */
    PrRect bar = { 186, 6, 268, 30 };
    pr_fill(fb, bar, S_PANEL);
    frame_rect(fb, bar, 2, S_ROW_EDGE);
    pr_fill(fb, (PrRect){ bar.x + bar.w / 2, bar.y + 4, 2, bar.h - 8 }, S_ROW_EDGE);
    if (have_big || have_small) {
        const PrFont *bf = mf;
        for (int i = 0; i < 5 && pr_hint_line(NULL, bf, 0, 0, "START: Start", TEXT, 0) > bar.w / 2 - 8; i++)
            bf = g_fit[i] ? g_fit[i] : bf;
        pr_hint_line(fb, bf, bar.x + bar.w / 4, bar.y + bar.h / 2, "B: Back", TEXT, 1);
        pr_hint_line(fb, bf, bar.x + 3 * bar.w / 4, bar.y + bar.h / 2, "START: Start", TEXT, 1);
    }
    if (!q)
        return;
    const PrFont *lf = s->label ? s->label : small;    /* bold: the classes, the ability, the numbers */
    const PrFont *tfn = have_big || have_small ? tf : NULL;
    /* the Time Traveler box (lower left): the pilot's mech (Up / Down), the
       portrait (a yellow frame when the box is selected), the name, the
       ability */
    PrRect pb = { 8, 318, 338, 136 }; /* lower: the pads above it */
    int by = file_box(fb, pb, tfn, s->header, s->focus_side);
    int bh = pb.y + pb.h - 2 - by;
    PrRect mb = { pb.x + 10, by + 12, 78, bh - 24 };
    pr_fill(fb, mb, S_ROW);
    frame_rect(fb, mb, 1, S_ROW_EDGE);
    if (s->pilot_mech >= 0 && s->pilot_mech < 3 && s->pack) /* centred on its ink */
        mech_centred(s, &q->mech[s->pilot_mech], mb, 0, fb);
    if (s->focus_side) { /* Up / Down arrows: the mech can change */
        int ax = mb.x + mb.w / 2;
        for (int k = 0; k < 5; k++) {
            pr_fill(fb, (PrRect){ ax - k, mb.y - 10 + k, 2 * k + 1, 1 }, RGB(255, 255, 255));
            pr_fill(fb, (PrRect){ ax - k, mb.y + mb.h + 9 - k, 2 * k + 1, 1 }, RGB(255, 255, 255));
        }
    }
    int px = mb.x + mb.w + 8;
    if (s->pilot_portrait && s->pack) {
        GdImage pi;
        gd_pack_image_at(s->pack, s->pilot_portrait - 1, &pi);
        int py = by + (bh - pi.height) / 2;
        frame_rect(fb, (PrRect){ px - 2, py - 2, pi.width + 4, pi.height + 4 }, 2, s->focus_side ? F_SEL_EDGE : S_ROW_EDGE);
        blit(s->pack, s->pilot_portrait - 1, px, py, fb);
        if (s->pilot_travels) { /* Pilot_TimeTravel, its first picture: purple light at both sides (4 of 61 pixels wide) */
            static const struct { uint8_t r, g, b, a; } lit[4] = { { 215, 76, 230, 204 }, { 255, 76, 244, 92 }, { 255, 76, 244, 69 }, { 255, 76, 244, 23 } };
            for (int x = 0; x < pi.width; x++) {
                int k = (x < pi.width / 2 ? x : pi.width - 1 - x) * 61 / pi.width;
                for (int y = 0; k < 4 && y < pi.height; y++) {
                    uint16_t *d = &fb->pixels[(py + y) * fb->width + px + x];
                    int a = lit[k].a, r = (*d >> 11) << 3, g = ((*d >> 5) & 63) << 2, b = (*d & 31) << 3;
                    *d = RGB(r + (lit[k].r - r) * a / 255, g + (lit[k].g - g) * a / 255, b + (lit[k].b - b) * a / 255);
                }
            }
        }
        px += pi.width + 8;
    } else
        px += 100;
    if (have_big || have_small) {
        /* the reactor slots of the ability: on the portrait's lower edge, not
           in the text */
        char ptext[sizeof s->pilot_text];
        snprintf(ptext, sizeof ptext, "%s", s->pilot_text);
        char *slots = strchr(ptext, PR_FONT_POWER);
        if (slots) { /* a strip inside the portrait's frame */
            int pw = px - 8 - (mb.x + mb.w + 8), ph = lf->ascent - lf->cap_top + 9, bot = by + bh - 4;
            if (s->pilot_portrait && s->pack) {
                GdImage pi;
                gd_pack_image_at(s->pack, s->pilot_portrait - 1, &pi);
                bot = by + (bh - pi.height) / 2 + pi.height;
            }
            pr_font_power_strip(fb, lf, (PrRect){ px - 8 - pw, bot - ph, pw, ph }, slots);
            *slots = '\0';
            if (slots > ptext && slots[-1] == '\n')
                slots[-1] = '\0';
        }
        int cw = pb.x + pb.w - 6 - px, cx = px + cw / 2;
        const PrFont *ef = fit(mf, s->pilot_name, cw - 1);
        int nw = pr_font_width(ef, s->pilot_name) + 1;
        text_bold_edged(fb, ef, cx - nw / 2, by + 8 + (mf->height - ef->height) / 2, s->pilot_name, RGB(255, 255, 255), 1);
        pr_fill(fb, (PrRect){ px, by + 13 + mf->height, cw, 1 }, S_ROW_EDGE);
        /* the ability under the name */
        /* the 13 px Nunito when it takes at most four lines (tester 2026-12-02:
           the smallest texts more readable; was the 12 px pixel font) */
        /* the largest font whose lines fit the box's height (tester 2026-12-09:
           "some pilot skill descriptions are still too large for the pilot
           hangar box"; the line count alone let four 13 px lines overflow) */
        int ty = by + 18 + mf->height, avail = by + bh - 3 - ty;
        const PrFont *cand[3] = { s->textl, s->text, lf }, *af = NULL;
        int gapl = 5;
        /* the earned level skills in yellow under it, as in the game (videos
           2026-12-23 15:35:58, 17:53:11: one skill). CLOSE MODEL: two skills
           on one line, or on two when they do not fit */
        char ys[2][480] = { "", "" };
        const PrFont *yf = s->text ? s->text : lf;
        const char *k0 = s->pilot_skill[0], *k1 = s->pilot_skill[1];
        snprintf(ys[0], sizeof ys[0], "%s%s%s", k0, k0[0] && k1[0] ? ", " : "", k1);
        if (k0[0] && k1[0] && pr_font_width(yf, ys[0]) > cw - 2) {
            snprintf(ys[0], sizeof ys[0], "%s", k0);
            snprintf(ys[1], sizeof ys[1], "%s", k1);
        }
        int ny = (ys[0][0] != 0) + (ys[1][0] != 0);
        if (ny) { /* no room beside the text's tightest form: only in L1's info */
            const PrFont *sm = s->text ? s->text : lf;
            int need = ny * (yf->height + 1) + 1;
            if (count_lines(sm, ptext, cw - 2) * (sm->height + 1) - 1 + need > avail)
                ny = 0;
            else
                avail -= need;
        }
        for (int pass = 0; pass < 2 && !af; pass++) { /* the normal line gap, then a tight one */
            gapl = pass == 0 ? 5 : 1;
            for (int i = 0; i < 3 && !af; i++)
                if (cand[i] && count_lines(cand[i], ptext, cw - 2) * (cand[i]->height + gapl) - gapl <= avail)
                    af = cand[i];
        }
        if (!af) /* nothing fits: the smallest of them, tight */
            af = s->text ? s->text : lf, gapl = 1;
        char pl[6][480];
        int npl = split_lines(af, ptext, cw - 2, pl, 6);
        PrRect pall = { 0, 0, fb->width, fb->height };
        for (int i = 0; i < npl; i++) {
            int lw = pr_font_width(af, pl[i]);
            pr_font_draw(fb, af, cx - lw / 2, ty + i * (af->height + gapl), pl[i], TEXT, pall);
        }
        int yy = ty + npl * (af->height + gapl) - gapl + 5, ylast = by + bh - 3 - ny * (yf->height + 1) + 1;
        if (yy > ylast)
            yy = ylast;
        for (int i = 0; i < ny; i++)
            pr_font_draw(fb, yf, cx - pr_font_width(yf, ys[i]) / 2, yy + i * (yf->height + 1), ys[i], RGB(255, 255, 49), pall);
    }
    /* the squad box (right) */
    PrRect p = { 352, 62, 282, 362 };
    int sy = file_box(fb, p, tfn, q->name, !s->focus_side);
    /* the victory medals and the achievements */
    int ay = sy + 6;
    for (int i = 0; i < 3 && s->pack; i++)
        if (s->medal[i]) { /* the best difficulty's frame, 0 grey */
            GdImage mi;
            gd_pack_image_at(s->pack, s->medal[i] - 1, &mi);
            int fw = mi.width / 5, fr = q->medal[i];
            blit_part(s->pack, s->medal[i] - 1, p.x + 12 + i * (fw + 4), ay, fr * fw, 0, fw, mi.height, fb);
            if (s->exam == 7 + i && !s->focus_side)
                frame_rect(fb, (PrRect){ p.x + 10 + i * (fw + 4), ay - 2, fw + 4, mi.height + 4 }, 2, RGB(255, 255, 49));
        }
    for (int i = 0; i < 3 && s->pack; i++) {
        PrRect ib = { p.x + p.w - 10 - (3 - i) * 46, ay + 2, 40, 40 };
        pr_fill(fb, ib, S_ROW);
        if (q->ach[i])
            blit(s->pack, q->ach[i] - 1, ib.x + 2, ib.y + 2, fb);
        frame_rect(fb, ib, 1, S_ROW_EDGE);
        int badge = q->ach_on[i] ? s->coin1 : s->coin_small_off; /* its coin at the lower right corner */
        if (q->ach[i] && badge) {
            GdImage ci;
            gd_pack_image_at(s->pack, badge - 1, &ci);
            blit(s->pack, badge - 1, ib.x + ib.w - ci.width + 4, ib.y + ib.h - ci.height + 3, fb);
        }
        if (s->exam == 1 + i && !s->focus_side)
            frame_rect(fb, (PrRect){ ib.x - 2, ib.y - 2, ib.w + 4, ib.h + 4 }, 2, RGB(255, 255, 49));
    }
    /* the mech rows: the unit's own picture, its name, the small weapon, the
       health bar and the move icon with white numbers, the class in yellow */
    for (int m = 0; m < 3; m++) {
        PrRect r = { p.x + 8, ay + 50 + m * 88, p.w - 16, 84 };
        pr_fill(fb, r, S_ROW);
        frame_rect(fb, r, 2, S_ROW_EDGE);
        int tx = r.x + 88;
        if (s->pack) /* centred on its ink, a little right */
            mech_centred(s, &q->mech[m], (PrRect){ r.x + 2, r.y + 2, 84, r.h - 4 }, 3, fb);
        if (have_big || have_small) {
            const PrFont *ef = fit(mf, q->mech[m].name, r.x + r.w - 6 - tx);
            text_bold(fb, ef, tx, r.y + 5 + (mf->height - ef->height) / 2, q->mech[m].name, TEXT);
            pr_fill(fb, (PrRect){ tx, r.y + 8 + mf->height, r.x + r.w - 8 - tx, 1 }, S_ROW_EDGE);
        }
        int wy = r.y + 14 + mf->height, wx = tx;
        if (q->mech[m].weapon && s->pack) {
            GdImage wi;
            gd_pack_image_at(s->pack, q->mech[m].weapon - 1, &wi);
            PrRect wb = { tx, wy, wi.width + 4, wi.height + 4 };
            pr_fill(fb, wb, RGB(30, 40, 58));
            frame_rect(fb, wb, 1, S_ROW_EDGE);
            blit(s->pack, q->mech[m].weapon - 1, wb.x + 2, wb.y + 2, fb);
            wx = wb.x + wb.w + 8;
        }
        const PrFont *nfnt = s->mid ? s->mid : have_small || s->label ? lf : NULL; /* bolder, larger */
        int ix = wx + stat_health(fb, nfnt, wx, wy + 14, q->mech[m].hp) + 5;
        stat_move(s, fb, nfnt, ix, wy + 4, q->mech[m].move);
        if (have_small || s->label)
            text_bold(fb, lf, wx, wy + 27, pr_class_word(q->mech[m].cls), RGB(255, 255, 49)); /* the game's yellow (act_73118) */
        if (s->exam == 4 + m && !s->focus_side)
            frame_rect(fb, r, 2, RGB(255, 255, 49));
    }
    /* the examine tip: a box left of the squad box, level with the item */
    if (s->exam && !s->focus_side) {
        const char *tt = "", *tx = "";
        char t2[144] = "";
        int iy;
        if (s->exam >= 7) {
            tt = s->medal_title, tx = s->medal_text[s->exam - 7];
            iy = ay;
        } else if (s->exam <= 3) {
            tt = q->ach_title[s->exam - 1], tx = q->ach_text[s->exam - 1];
            iy = ay;
        } else {
            const PrCampMech *mm = &q->mech[s->exam - 4];
            tt = mm->wname[0] ? mm->wname : mm->name, tx = mm->wtext;
            snprintf(t2, sizeof t2, "%s", mm->name);
            iy = ay + 50 + (s->exam - 4) * 88;
        }
        const PrFont *tf = s->btn ? s->btn : mf, *bf = s->textl ? s->textl : s->text ? s->text : lf;
        if (tf && bf && (tt[0] || tx[0])) {
            int mech = s->exam >= 4 && s->exam <= 6;
            int stage = mech && s->tip_on && s->endboard; /* the weapon's tip animation under the text */
            int bw = stage ? 330 : 300, lh = bf->height + 3;
            int th = wrap(NULL, bf, (PrRect){ 0, 0, bw - 20, 400 }, 0, tx, TEXT, lh);
            int bh = 10 + tf->height + 8 + (t2[0] && mech ? lh : 0) + th + 10 + (stage ? 200 : 0);
            int by = iy;
            if (by + bh > H - 30)
                by = H - 30 - bh;
            PrRect b = { p.x - bw - 8, by, bw, bh };
            pr_fill(fb, b, RGB(10, 14, 20));
            frame_rect(fb, b, 2, RGB(255, 255, 49));
            int y = b.y + 10;
            text_bold(fb, tf, b.x + 10, y, tt, TEXT);
            y += tf->height + 8;
            if (t2[0] && mech) {
                pr_font_draw(fb, bf, b.x + 10, y, t2, RGB(255, 255, 49), (PrRect){ 0, 0, W, H });
                y += lh;
            }
            int ty = wrap(fb, bf, (PrRect){ b.x + 10, y, bw - 20, b.y + b.h - y }, y, tx, TEXT, lh);
            if (stage) {
                PrRect sr = { b.x + 4, ty + 4, b.w - 8, b.y + b.h - ty - 8 };
                stage_picture_clip(s, sr.x + sr.w / 2, sr.y + sr.h / 2, sr, fb);
            }
        }
    }
    if (s->show_info && s->focus_side && (have_big || have_small)) { /* L1 held: the pilot's box over the hangar, on its own box */
        PrStoryPilot sp = { 0 };
        const PrFont *xf = s->textl ? s->textl : s->text ? s->text : lf;
        snprintf(sp.name, sizeof sp.name, "%s", s->pilot_name);
        snprintf(sp.special_text, sizeof sp.special_text, "%s", s->pilot_text);
        for (int k = 0; k < 2; k++)
            snprintf(sp.skill[k], sizeof sp.skill[k], "%s", s->pilot_skill[k]);
        const char *l1 = s->lbl_special[0] ? s->lbl_special : "Special", *l2 = s->lbl_skills[0] ? s->lbl_skills : "Skills";
        int h = pr_story_pilot_box(&sp, l1, l2, xf, mf, 0, 0, NULL);
        pr_story_pilot_box(&sp, l1, l2, xf, mf, pb.x + (pb.w - 230) / 2, pb.y - 4 - h, fb);
    }
    if (have_small) /* larger, then a little smaller (2026-12-02): the 14 px font */
        pr_hint_line(fb, s->name15 ? s->name15 : mf, W / 2, H - 13,
                     s->focus_side ? "A: Change Time Traveler    UP / DOWN: Mech    L1: Info"
                     : s->exam ? "D-PAD: Examine    B: Done" : "A: Change Squad    UP / DOWN: Examine",
                     TEXT, 1);
}


/* the game's Squad Selection (PR_CAMP_STYLE_SQUADSEL; VM pictures sqd_0100,
   sqd_1000: two columns of four squads a page, each its three mech icons, its
   name and its achievement pips; the coins at the top right, the total earned
   and the page at the bottom). CLOSE MODEL: positions from the pictures. */
/* a tab: a filled box whose right (or left) edge slants by sl pixels */
static void slant_tab(PrFrame *fb, PrRect r, int sl, int right, uint16_t fill)
{
    for (int y = 0; y < r.h; y++) {
        int cut = sl * (r.h - 1 - y) / (r.h > 1 ? r.h - 1 : 1); /* wider at the bottom */
        if (right)
            pr_fill(fb, (PrRect){ r.x, r.y + y, r.w - cut, 1 }, fill);
        else
            pr_fill(fb, (PrRect){ r.x + cut, r.y + y, r.w - cut, 1 }, fill);
    }
}

static void squadsel_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                          PrFrame *fb)
{
    /* the game's Squad Selection, measured on the VM pictures sqd_0100 (a
       960 x 540 view) and sqd_2000; ours at 0.82 of that view: x' = (x - 115)
       * 0.82 + 20, y' = (y - 45) * 0.82 + 46. The selected squad: its bar's
       edge and its name lit (tester 2026-11-29; no game picture shows the
       cursor: CLOSE MODEL) */
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    pr_fill(fb, all, RGB(0, 0, 0));
    const PrFont *tf = have_big ? big : small;
    /* larger words: the title, the coins, the total and
       the page in the 17 px font; the squad names in the largest font in
       which the longest name of the list fits its bar (S1) */
    const PrFont *lg = s->mid ? s->mid : tf;
    const PrFont *nf = tf;
    for (int f = 0; f < 2 && (have_big || have_small); f++) {
        const PrFont *cand = f == 0 ? s->mid : s->name15;
        if (!cand)
            continue;
        int wmax = 0;
        for (int i = 0; i < s->n && i < PR_CAMP_SQUADS; i++) {
            const PrCampSquad *q = &s->squad[i];
            const char *nm = q->kind == 1 ? s->lbl_random : q->kind == 2 ? s->lbl_custom : q->name;
            int w = pr_font_width(cand, nm);
            wmax = w > wmax ? w : wmax;
        }
        if (wmax <= 294 - 150 - 4) {
            nf = cand;
            break;
        }
    }
    /* the file style of the hangar */
    const uint16_t c_panel = S_PANEL, c_edge = F_OFF_EDGE, c_bar = S_ROW, c_tab = F_OFF_EDGE;
    PrRect p = { 14, 34, 612, 364 };
    file_box(fb, p, have_big || have_small ? lg : NULL, s->title, 0);
    if (have_big || have_small) { /* the coin tab (slanted left) */
        char cn[48];
        snprintf(cn, sizeof cn, "%d", s->coins);
        GdImage ci = { 0 };
        if (s->coin_big && s->pack)
            gd_pack_image_at(s->pack, s->coin_big - 1, &ci);
        int cw = pr_font_width(lg, cn);
        int th = lg->height + 8;
        PrRect cb = { p.x + p.w - cw - ci.width - 40, p.y - 8, cw + ci.width + 40, th + 8 };
        const int rtl = pr_lang_rtl();
        if (rtl) /* Arabic: at the left; the title has the right side (the game's coins hide it there) */
            cb.x = p.x;
        slant_tab(fb, cb, 12, rtl, c_tab);
        text_bold_edged(fb, lg, cb.x + 20, pr_text_y_centred(lg, cb.y + cb.h / 2), cn, RGB(255, 255, 255), 1);
        if (s->coin_big && s->pack)
            blit(s->pack, s->coin_big - 1, cb.x + 28 + cw, cb.y + (cb.h - ci.height) / 2, fb);
    }
    int page = s->cursor / 8, first = page * 8;
    for (int k = 0; k < 8 && first + k < s->n && first + k < PR_CAMP_SQUADS; k++) {
        const PrCampSquad *q = &s->squad[first + k];
        int col = k % 2, row = k / 2, on = first + k == s->cursor;
        PrRect bar = { col ? 326 : 22, 96 + row * 76, 294, 30 };
        /* the selected squad: the file style's olive fill and beige edge, the mechs outlined in beige */
        pr_fill(fb, bar, on ? F_SEL_BAND : c_bar);
        frame_rect(fb, bar, 2, on ? F_SEL_EDGE : c_edge);
        int secret = q->kind == 0 && q->locked && q->price >= 25;
        /* the mechs stand over the bar's left part (none for the Secret Squad) */
        PrRect mclip = { bar.x - 4, bar.y - 30, 168, bar.h + 58 };
        for (int m = 0; m < 3 && s->pack && !secret; m++)
            if (q->mech[m].sprite) {
                int sw = q->mech[m].sw, sh = q->mech[m].sh;
                int mx = bar.x + 4 + m * 46 - (sw - 52) / 2, my = bar.y + bar.h / 2 - sh / 2;
                /* the outline: the shape one pixel out each way, under the
                   mech: the box edge's blue, beige on the selected squad */
                for (int d = 0; d < 4; d++)
                    blit_flat(s->pack, q->mech[m].sprite - 1, mx + (d == 0) - (d == 1), my + (d == 2) - (d == 3),
                              q->mech[m].sx, 0, sw, sh, on ? F_SEL_EDGE : c_edge, mclip, fb);
                if (q->locked)
                    blit_flat(s->pack, q->mech[m].sprite - 1, mx, my, q->mech[m].sx, 0, sw, sh, RGB(8, 4, 4), mclip, fb);
                else
                    blit_part_clip(s->pack, q->mech[m].sprite - 1, mx, my, q->mech[m].sx, 0, sw, sh, mclip, fb);
            }
        if (have_big || have_small) {
            const char *nm = q->kind == 1 ? s->lbl_random : q->kind == 2 ? s->lbl_custom
                           : secret ? s->lbl_secret : q->locked ? s->lbl_locked : q->name;
            uint16_t ct = TEXT;
            const PrFont *bf = nf;
            int nx = secret ? bar.x + (bar.w - pr_font_width(bf, nm)) / 2 - 20 : bar.x + 150;
            (void)ct;
            text_bold_edged(fb, bf, nx, pr_text_y_centred(bf, bar.y + bar.h / 2), nm, RGB(255, 255, 255), 1); /* as the hangar's names */
            if (q->locked && s->coin1 && s->pack) { /* the price, large, at the bar's right */
                char pr[48];
                snprintf(pr, sizeof pr, "%d", q->price);
                int pw = pr_font_width(lg, pr);
                text_bold_edged(fb, lg, bar.x + bar.w - pw - 9, pr_text_y_centred(lg, bar.y + bar.h / 2), pr, RGB(255, 255, 255), 1);
                blit(s->pack, s->coin1 - 1, bar.x + bar.w - pw - 34, bar.y + 4, fb);
            }
        }
        if (q->locked)
            continue; /* the game: no rail under a locked squad */
        /* the medals (the hangar's size) and three coins over a narrow
           strip under the bar, as the game */
        int ry = bar.y + bar.h + 3, rx = bar.x + 150, x = rx, mh = 0;
        int xs[6], ws[6], imgs[6], frs[6], n6 = 0;
        for (int i = 0; i < 3 && s->pack; i++)
            if (s->medal[i]) {
                GdImage mi;
                gd_pack_image_at(s->pack, s->medal[i] - 1, &mi);
                int fw = mi.width / 5;
                xs[n6] = x, ws[n6] = fw, imgs[n6] = s->medal[i], frs[n6++] = q->medal[i];
                mh = mi.height > mh ? mi.height : mh;
                x += fw + 3;
            }
        x += 4;
        for (int i = 0; i < 3; i++) {
            int img = q->ach_on[i] ? s->coin1 : s->coin_small_off;
            if (img && s->pack) {
                GdImage ci2;
                gd_pack_image_at(s->pack, img - 1, &ci2);
                xs[n6] = x, ws[n6] = ci2.width, imgs[n6] = img, frs[n6++] = -1;
                x += ci2.width + 5;
            } else
                x += 18;
        }
        int shift = bar.x + bar.w - 8 - (x - 5); /* right-aligned under the bar */
        for (int i = 0; i < n6; i++)
            xs[i] += shift;
        rx += shift, x += shift;
        int scy = ry + (mh > 0 ? mh : 24) / 2;
        PrRect rb = { rx - 6, scy - 4, x - rx + 8, 8 };
        pr_fill(fb, rb, c_edge);
        pr_fill(fb, (PrRect){ rb.x + 1, rb.y + 1, rb.w - 2, rb.h - 2 }, c_bar);
        for (int i = 0; i < n6; i++) {
            GdImage ii;
            gd_pack_image_at(s->pack, imgs[i] - 1, &ii);
            if (frs[i] >= 0)
                blit_part(s->pack, imgs[i] - 1, xs[i], scy - ii.height / 2, frs[i] * ws[i], 0, ws[i], ii.height, fb);
            else
                blit(s->pack, imgs[i] - 1, xs[i], scy - ii.height / 2, fb);
        }
    }
    /* under the panel (tester 2026-11-29: lower, no achievements box, L1 / R1
       beside the arrows): the coin total at the left, the pages at the right */
    if (have_big || have_small) {
        char t[96];
        int cy = p.y + p.h + 22;
        GdImage ci = { 0 };
        int x = p.x + 6;
        if (s->coin_big && s->pack) {
            gd_pack_image_at(s->pack, s->coin_big - 1, &ci);
            blit(s->pack, s->coin_big - 1, x, cy - ci.height / 2, fb);
            x += ci.width + 8;
        }
        snprintf(t, sizeof t, "%d/%d", s->coins_total, 70);
        pr_font_draw(fb, lg, x, pr_text_y_centred(lg, cy), t, TEXT, all);
        x += pr_font_width(lg, t) + 10;
        pr_font_draw(fb, tf, x, pr_text_y_centred(tf, cy), s->lbl_total, TEXT, all); /* larger */
        int pages = (s->n + 7) / 8;
        snprintf(t, sizeof t, "%d / %d", page + 1, pages);
        int tw = pr_font_width(lg, t), mid = 520;
        pr_font_draw(fb, lg, mid - tw / 2, pr_text_y_centred(lg, cy), t, TEXT, all);
        for (int side = 0; side < 2; side++) { /* the outlined arrows, L1 / R1 beside them */
            int ax = side ? mid + 64 : mid - 42;
            for (int k = 0; k <= 16; k++) {
                int hh = side ? 16 - k : k, xx = ax - 16 + k;
                pr_fill(fb, (PrRect){ xx, cy - hh, 1, 2 * hh + 1 }, k == 0 || k == 16 ? c_edge : c_bar);
                pr_fill(fb, (PrRect){ xx, cy - hh, 1, 1 }, c_edge);
                pr_fill(fb, (PrRect){ xx, cy + hh, 1, 1 }, c_edge);
            }
            if (have_small)
                pr_glyph_draw(fb, small, side ? ax + 8 : ax - 44, cy, side ? "R1" : "L1");
        }
    }
    if (have_small) /* our button hints, one row */
        pr_hint_line(fb, tf, W / 2, H - 14, "A: Select    B: Back    X: Achievements    Y: Info", TEXT, 1); /* white, the bolder font */
    if (s->show_info && have_small && s->info[0]) { /* the selected squad's info */
        PrRect ib = { 60, 120, 520, 220 };
        pr_fill(fb, ib, c_panel);
        frame_rect(fb, ib, 2, c_edge);
        int y = ib.y + 12;
        const char *w = s->info;
        /* the squad's name in the large font, the lines in the bold one */
        for (int line = 0; *w && y < ib.y + ib.h - small->height; line++) {
            const char *nl = strchr(w, '\n');
            int len = nl ? (int)(nl - w) : (int)strlen(w);
            char buf[480];
            snprintf(buf, sizeof buf, "%.*s", len < 159 ? len : 159, w);
            const PrFont *lf2 = line == 0 ? lg : tf;
            if (line == 0)
                text_edged(fb, lf2, ib.x + 14, y, buf, RGB(255, 255, 255));
            else
                pr_font_draw(fb, lf2, ib.x + 14, y, buf, TEXT, ib);
            y += lf2->height + (line == 0 ? 12 : 8);
            w += len + (nl ? 1 : 0);
        }
    }
}

/* the pilot choice (PR_CAMP_STYLE_PILOTSEL): a grid of portraits and names.
   With pilot_info (tester 2026-12-02: "a window with a description that
   changes as you select the different pilots"; "2 pages with the top two
   rows as is and the bottom row with a description box"; "increase the size
   of the Pilot Selection text and box"): two rows a page, the selected
   pilot's name, ability and its text in a box under them, the title in the
   22 px font. CLOSE MODEL: no game picture of this screen yet */
static void pilotsel_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                          PrFrame *fb)
{
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    pr_fill(fb, all, RGB(10, 12, 18));
    const PrFont *tf = have_big ? big : small;
    int info = s->pilot_info;
    const PrFont *ttf = info && s->btn ? s->btn : tf; /* the title */
    int rows = info ? 2 : 3, per = rows * 6;
    int find = info && s->lbl_find[0] && have_small ? 16 : 0; /* the game's line over the cards (VM 2026-12-24) */
    PrRect p = info ? (PrRect){ 20, 52 - find / 2, 600, 392 + find } : (PrRect){ 20, 40, 600, 380 };
    pr_fill(fb, p, S_PANEL);
    frame_rect(fb, p, 1, S_ROW_EDGE);
    if (have_big || have_small) {
        /* the file style's tab */
        file_tab(fb, p.x, p.w, p.y - ttf->height - 8, ttf->height + 8, ttf, s->title, S_ROW_EDGE, p.w);
    }
    if (find)
        pr_font_draw(fb, small, p.x + (p.w - pr_font_width(small, s->lbl_find)) / 2, p.y + 8, s->lbl_find, TEXT, all);
    int cols = 6, cw = 96, ch = 118, page = s->cursor / per, first = page * per;
    const PrFont *nf = info && s->textb ? s->textb : small;
    for (int k = 0; k < per && first + k < s->n && first + k < PR_CAMP_PILOTS; k++) {
        const PrCampPilot *pl = &s->pilot[first + k];
        PrRect cell = { p.x + 10 + (k % cols) * 97, p.y + 10 + find + (k / cols) * 122, cw, ch };
        int on = first + k == s->cursor;
        pr_fill(fb, cell, pl->bare ? on ? RGB(107, 95, 69) : RGB(23, 27, 38) : on ? RGB(40, 52, 74) : S_ROW); /* bare: the game's cards */
        frame_rect(fb, cell, on ? 2 : 1, on ? S_EDGE : S_ROW_EDGE);
        if (pl->portrait && s->pack) {
            GdImage pi;
            gd_pack_image_at(s->pack, pl->portrait - 1, &pi);
            if (pl->sw > 0) /* a unit's first frame, centred */
                blit_part_clip(s->pack, pl->portrait - 1, cell.x + (cw - pl->sw) / 2, cell.y + (ch - 20 - pl->sh) / 2, pl->sx, 0,
                               pl->sw, pl->sh, cell, fb);
            else if (pl->locked && pl->bare) /* not unlocked: the figure in black on its card (the game's, VM 2026-12-24) */
                blit_flat(s->pack, pl->portrait - 1, cell.x + (cw - pi.width) / 2, cell.y + 6, 0, 0, pi.width, pi.height, 0, (PrRect){ cell.x + 2, cell.y + 2, cw - 4, ch - 4 }, fb);
            else if (pl->locked) /* a pack with the cockpit in it: its shape says nothing */
                blit_flat(s->pack, pl->portrait - 1, cell.x + (cw - pi.width) / 2, cell.y + 6, 0, 0, pi.width, pi.height, RGB(30, 36, 48), cell, fb);
            else
                blit_part_clip(s->pack, pl->portrait - 1, cell.x + (cw - pi.width) / 2, cell.y + 6, 0, 0, pi.width, pi.height,
                               (PrRect){ cell.x + 2, cell.y + 2, cw - 4, ch - 4 }, fb);
        }
        if (pl->locked && s->lock_img && s->pack) { /* the game's lock in the name's place */
            GdImage li;
            gd_pack_image_at(s->pack, s->lock_img - 1, &li);
            blit(s->pack, s->lock_img - 1, cell.x + (cw - li.width) / 2, pl->bare ? cell.y + 6 + (92 - li.height) / 2 : cell.y + ch - li.height - 3, fb);
        } else if (have_small) {
            const char *nm = pl->locked ? "Locked" : pl->name;
            const PrFont *ef = fit(nf, nm, cw - 4);
            char one[sizeof pl->name];
            if (pr_lang_now() != PR_LANG_EN && pr_font_width(ef, nm) > cw) { /* too long in the smallest font: the first name */
                snprintf(one, sizeof one, "%s", nm);
                pr_lang_first(one);
                nm = one;
            }
            int tw = pr_font_width(ef, nm);
            pr_font_draw(fb, ef, cell.x + (cw - tw) / 2, cell.y + ch - ef->height - 4, nm, pl->locked ? TEXT_DIM : TEXT, cell);
        }
    }
    if (info && s->cursor >= 0 && s->cursor < s->n && (have_big || have_small)) {
        /* the description box: the name (22 px), the ability (17 px, yellow), its text (13 px) */
        const PrCampPilot *pl = &s->pilot[s->cursor];
        PrRect db = { p.x + 10, p.y + 10 + find + 2 * 122 + 4, p.w - 20, p.h - (10 + find + 2 * 122 + 4) - 10 };
        if (pl->locked) { /* nothing to tell: a faint empty frame */
            frame_rect(fb, db, 1, RGB(36, 45, 60));
            goto pilot_info_done;
        }
        pr_fill(fb, db, RGB(18, 24, 36));
        double_edge(fb, db, S_ROW_EDGE);
        const PrFont *hf = s->btn ? s->btn : tf, *af = s->mid ? s->mid : tf, *xf = s->text ? s->text : small;
        int y = db.y + 10;
        text_bold_edged(fb, hf, db.x + 14, y, pl->name, RGB(255, 255, 255), 1);
        y += hf->height + 8;
        /* as the game's: "Special" in grey, no ability
           name; larger text */
        pr_font_draw(fb, af, db.x + 14, y, s->lbl_special[0] ? s->lbl_special : "Special", TEXT_DIM, all);
        /* the ability's reactor slots: always at the right end of this row
 */
        char desc[sizeof pl->desc];
        snprintf(desc, sizeof desc, "%s", pl->desc);
        char *slots = strchr(desc, PR_FONT_POWER);
        if (slots) {
            pr_font_draw(fb, af, db.x + db.w - 14 - pr_font_width(af, slots), y, slots, TEXT, all);
            *slots = '\0';
            if (slots > desc && slots[-1] == '\n')
                slots[-1] = '\0';
        }
        y += af->height + 8;
        const PrFont *df = s->mid ? s->mid : s->textl ? s->textl : xf; /* larger */
        /* a text that does not fit (Zoltan's three lines; tester 2026-12-08:
           "pilot ability in the pilot selection does not fit in the box"):
           the next smaller font, then the smallest, with tighter lines */
        const PrFont *opt[3] = { df, s->textl ? s->textl : xf, xf };
        int bottom = db.y + db.h - 4, lh = df->height + 5;
        if (pl->skill[0][0] || pl->skill[1][0]) { /* the levels' skills in the last row */
            char sl[480];
            snprintf(sl, sizeof sl, "%s: %s%s%s", s->lbl_skills[0] ? s->lbl_skills : "Skills", pl->skill[0],
                     pl->skill[0][0] && pl->skill[1][0] ? ",  " : "", pl->skill[1]);
            const PrFont *kf = s->textl ? s->textl : xf;
            bottom -= kf->height + 6;
            pr_font_draw(fb, kf, db.x + 14, bottom + 2, sl, RGB(255, 255, 49), all);
        }
        for (int i = 0; i < 3 && desc[0]; i++) {
            df = opt[i];
            lh = df->height + (i < 2 ? 5 : 3);
            if (wrap(NULL, df, (PrRect){ db.x + 14, y, db.w - 28, 10000 }, y, desc, TEXT, lh) <= bottom)
                break;
        }
        if (desc[0])
            wrap(fb, df, (PrRect){ db.x + 14, y, db.w - 28, bottom - y }, y, desc, TEXT, lh);
    pilot_info_done:;
    }
    if (info && (have_big || have_small)) { /* the page under the panel, L1 / R1 */
        int pages = (s->n + per - 1) / per;
        char t[96];
        snprintf(t, sizeof t, "%d / %d", page + 1, pages);
        const PrFont *pf = s->mid ? s->mid : tf;
        int tw = pr_font_width(pf, t), cy = p.y - 12 - pf->height / 2 + 4;
        int x = pr_lang_rtl() ? p.x + 50 : p.x + p.w - tw - 60; /* beside the title tab */
        pr_font_draw(fb, pf, x, pr_text_y_centred(pf, cy), t, TEXT, all);
        if (have_small) {
            pr_glyph_draw(fb, small, x - 34, cy, "L1");
            pr_glyph_draw(fb, small, x + tw + 10, cy, "R1");
        }
    }
    if (have_small)
        pr_hint_line(fb, info && s->textb ? s->textb : small, W / 2, H - (find ? 14 : 16),
                     s->cursor >= 0 && s->cursor < s->n && s->pilot[s->cursor].locked ? "!A: Select    B: Back" : "A: Select    B: Back", TEXT, 1);
}


/* the Difficulty Setup (PR_CAMP_STYLE_DIFFICULTY; VM picture stuck_0559: a
   panel over the dimmed hangar, the difficulty between LT and RT, the
   Advanced Content options, Start). Easy, Normal, Hard, Unfair (2026-12-21);
   Advanced Content: its four rows as the game's (act_105950; the cursor's
   band and a checked box: stuck_0560, the cube in its colours) */
static void difficulty_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                            PrFrame *fb)
{
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    if (s->backdrop)
        memcpy(fb->pixels, s->backdrop, sizeof(uint16_t) * (size_t)(W * H));
    else
        pr_fill(fb, all, BACK);
    const PrFont *tf = have_big ? big : small;
    PrRect p = { 346, 46, 264, 390 };
    pr_fill(fb, p, S_PANEL);
    frame_rect(fb, p, 1, S_ROW_EDGE);
    if (have_big || have_small) {
        /* the file style's tab */
        file_tab(fb, p.x, p.w, p.y - tf->height - 8, tf->height + 8, tf, s->title, S_ROW_EDGE, p.w);
        PrRect db = { p.x + 38, p.y + 16, p.w - 76, 48 };
        pr_fill(fb, db, RGB(24, 28, 41));
        frame_rect(fb, db, 2, S_ROW_EDGE);
        int dw = pr_font_width(tf, s->header);
        pr_font_draw(fb, tf, db.x + (db.w - dw) / 2, db.y + (db.h - tf->height) / 2, s->header, TEXT, all);
        for (int k = 0; k < 14; k++) { /* left / right arrows: grey at the ends of the list (14 x 27; tester 2026-12-26: "a bit
                                          bigger", they were 6 x 11) */
            pr_fill(fb, (PrRect){ db.x - 26 + k, db.y + db.h / 2 - k, 1, 2 * k + 1 }, s->cursor > 0 ? TEXT : TEXT_DIM);
            pr_fill(fb, (PrRect){ db.x + db.w + 25 - k, db.y + db.h / 2 - k, 1, 2 * k + 1 },
                    s->cursor < s->n - 1 ? TEXT : TEXT_DIM);
        }
        const PrFont *rf = s->label ? s->label : have_small ? small : tf;
        pr_font_draw(fb, rf, db.x, db.y + db.h + 18, s->warn, TEXT, all);
        static const char *const cube[2][4] = {
            { "map/new_enemies_off.png", "map/new_missions_off.png", "map/new_equip_off.png", "map/new_abilities_off.png" },
            { "map/new_enemies.png", "map/new_missions.png", "map/new_equip.png", "map/new_abilities.png" } };
        if (s->diff_row >= 1 && s->diff_row <= 4) /* the cursor's band: 29 of 720 rows */
            pr_fill(fb, (PrRect){ p.x + 1, p.y + 140 + 47 * (s->diff_row - 1) - 9, p.w - 2, 20 }, RGB(107, 97, 66));
        for (int k = 0; k < 4; k++) {
            int cy = p.y + 140 + 47 * k, on = (s->checks >> k) & 1, open = (s->checks_open >> k) & 1;
            uint16_t bc = open ? RGB(255, 255, 255) : TEXT_DIM;
            GdImage im;
            int q = s->pack ? gd_pack_find_image(s->pack, cube[on][k], &im) : -1;
            if (q < 0 && s->pack)
                q = gd_pack_find_image(s->pack, cube[0][k], &im);
            if (q >= 0)
                blit(s->pack, q, db.x + 21 - im.width / 2, cy + 30 - im.height, fb);
            const int rtl = pr_lang_rtl(); /* Arabic: the box at the right, its label before it (VM 2026-12-26) */
            PrRect cb = { rtl ? db.x + db.w - 18 : db.x + 56, cy - 8, 18, 18 };
            frame_rect(fb, cb, 2, bc);
            if (on)
                pr_fill(fb, (PrRect){ cb.x + 3, cb.y + 3, cb.w - 6, cb.h - 6 }, bc);
            pr_font_draw(fb, rf, rtl ? cb.x - 7 - pr_font_width(rf, s->item[k].line[0]) : cb.x + 25, cy + 1 - rf->height / 2, s->item[k].line[0], bc, all);
        }
        PrRect sb = { db.x, p.y + p.h - 64, db.w, 48 };
        int on_start = s->diff_row == 5; /* 107/97/66 under the cursor (controls.md) */
        pr_fill(fb, sb, on_start ? RGB(107, 97, 66) : RGB(24, 28, 41));
        frame_rect(fb, sb, 2, on_start ? P_BTN_ON_EDGE : S_ROW_EDGE);
        const char *st = pr_word("Start");
        const PrFont *ef = fit(tf, st, sb.w - 8);
        int sw = pr_font_width(ef, st);
        pr_font_draw(fb, ef, sb.x + (sb.w - sw) / 2, sb.y + (sb.h - ef->height) / 2, st, TEXT, all);
    }
    if (have_small) { /* the backdrop's own hint line covered first */
        pr_fill(fb, (PrRect){ 0, H - 26, W, 26 }, RGB(6, 8, 12));
        pr_hint_line(fb, small, W / 2, H - 13, s->diff_row >= 1 && s->diff_row <= 4 ? "A: Toggle    START: Start    B: Back"
                                                                      : "L1 OR R1: Difficulty    START: Start    B: Back", TEXT, 1);
    }
}


#define SHOP_CW 72 /* tester 2026-12-03: "everything in the shop window slightly bigger" (was 58 x 62, gap 14) */
#define SHOP_CH 70
#define SHOP_G 12
static void shop_card(const PrCampScreen *s, PrFrame *fb, PrRect b, int i, int on, const PrFont *nf, const PrFont *sf,
                      const PrFont *hf);

/* a confirm popup over the screen it was opened on (PR_CAMP_STYLE_CONFIRM;
   tester 2026-11-29: "a popup should appear over the existing screen"): the
   screen behind at half brightness (backdrop), a panel with the title and the
   text (header, wrapped), the items as buttons side by side, the selected one
   in the selection's yellow */
static void confirm_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                         PrFrame *fb)
{
    /* the game's warning in the file style: the title in
       the tab, the text, the question (Confirm_Question) under it, the
       buttons with their button icons (B No, A Yes) */
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    if (s->backdrop)
        memcpy(fb->pixels, s->backdrop, sizeof(uint16_t) * (size_t)(W * H));
    else
        pr_fill(fb, all, BACK);
    if (!have_big && !have_small)
        return;
    if (s->n == 1) { /* a message with CONTINUE (Island Unlocked!, VM 2026-12-24): a line, a name, a second text */
        const PrFont *nf = s->mid ? s->mid : big, *xf = s->text ? s->text : small, *hf = s->btn ? s->btn : nf;
        PrRect p = { 160, 144, 320, 186 };
        int y = file_box(fb, p, hf, s->title, 0) + 14;
        y = wrap_centred(fb, xf, p.x + p.w / 2, p.w - 32, y, 2, s->header, RGB(255, 255, 255), 0) + 10;
        text_bold(fb, nf, p.x + (p.w - pr_font_width(nf, s->item[0].line[0]) - 1) / 2, y, s->item[0].line[0], RGB(255, 255, 255));
        wrap_centred(fb, xf, p.x + p.w / 2, p.w - 32, y + nf->height + 20, 3, s->item[0].detail, RGB(255, 255, 255), 0);
        int cw = pr_font_width(nf, s->lbl_continue) + 74, ch = nf->height + 12;
        cont_tab(fb, (PrRect){ p.x + p.w - cw, p.y + p.h, cw, ch }, nf, s->lbl_continue);
        return;
    }
    const PrFont *tf = have_big ? big : small;
    const PrFont *mf = s->mid ? s->mid : tf, *bf = s->name15 ? s->name15 : s->label ? s->label : tf;
    /* tester 2026-12-02 (Leave Island: "less cluttered, more readable"): the
       title in the 22 px font, the text in the 17 px font when it takes at
       most three lines, narrower lines with more space between them, the
       text block centred in the space over the buttons */
    const PrFont *ttf = s->btn ? s->btn : mf;
    if (s->mid && count_lines(s->mid, s->header, 400) <= 3)
        bf = s->mid;
    PrRect p = { 70, 130, 500, 220 };
    int by = file_box(fb, p, ttf, s->title, 1);
    int tw = 400, tx = p.x + p.w / 2;
    int lh = bf->height + 5, nl = count_lines(bf, s->header, s->item[2].image1 ? 300 : tw);
    nl = nl < 4 ? nl : 4;
    int room = p.y + p.h - 58 - by, blk = nl * lh + (s->warn[0] ? mf->height + 12 : 0);
    int y = by + (room - blk) / 2;
    if (s->item[2].tag[0]) { /* the store: a purchase shows its card with the price, left of the text (VM 2026-12-25) */
        shop_card(s, fb, (PrRect){ p.x + 44, by + (room - SHOP_CH) / 2, SHOP_CW, SHOP_CH }, 2, 0, s->label ? s->label : have_small ? small : big,
                  have_small ? small : big, mf);
        tw = 300, tx = p.x + 310;
    } else if (s->item[2].image1 && s->pack) { /* a donation: only the picture */
        GdImage im;
        gd_pack_image_at(s->pack, s->item[2].image1 - 1, &im);
        int px = p.x + 80 - im.width / 2, py = by + (room - im.height) / 2;
        blit_part_clip(s->pack, s->item[2].image1 - 1, px, py, 0, 0, im.width, im.height, all, fb);
        frame_rect(fb, (PrRect){ px - 2, py - 2, im.width + 4, im.height + 4 }, 2, S_ROW_EDGE);
        tw = 300, tx = p.x + 310;
    }
    y = wrap_centred(fb, bf, tx, tw, y, 4, s->header, RGB(255, 255, 255), 0);
    if (s->warn[0]) { /* the question */
        int qw = pr_font_width(mf, s->warn) + 1;
        text_bold(fb, mf, p.x + (p.w - qw) / 2, y + 7, s->warn, RGB(255, 255, 255));
    }
    int bw = s->item[0].tag[0] ? 180 : 150, gap = 24, x0 = p.x + (p.w - (2 * bw + gap)) / 2;
    for (int i = 0; i < 2 && i < s->n; i++) {
        PrRect b = { x0 + i * (bw + gap), p.y + p.h - 48, bw, 34 };
        pr_fill(fb, b, S_ROW);
        frame_rect(fb, b, 2, S_ROW_EDGE);
        char t[192];
        snprintf(t, sizeof t, "%s: %s", i == 0 ? (s->item[0].tag[0] ? s->item[0].tag : "B") : "A", s->item[i].line[0]);
        pr_hint_line(fb, mf, b.x + b.w / 2, b.y + b.h / 2, t, TEXT, 1);
    }
}

/* text in white with a black edge (one pixel each way) */
static void text_edged(PrFrame *fb, const PrFont *f, int x, int y, const char *s, uint16_t col)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (dx || dy)
                pr_font_draw(fb, f, x + dx, y + dy, s, 0, all);
    pr_font_draw(fb, f, x, y, s, col, all);
}

/* the maps' lower left: the squad on small platforms (first at the back),
   "Y Upgrades" under them (the game's controller layout, VM picture
   snap_181705; Y: tester 2026-12-02 A3) */
/* a flat diamond plate (the game's corner, snap_181705): a dark outline,
   a grey rim, a darker inner diamond; centre cx, cy, half sizes hw, hh */
static void corner_plate(PrFrame *fb, int cx, int cy, int hw, int hh)
{
    for (int pass = 0; pass < 4; pass++) {
        /* 0: the shadow under it, 1: the outline, 2: the rim, 3: the inner */
        int in = pass == 0 ? 0 : pass == 1 ? 0 : pass == 2 ? 1 : 6, oy = pass == 0 ? 4 : 0;
        uint16_t c = pass == 0 ? RGB(8, 12, 22) : pass == 1 ? RGB(24, 26, 32) : pass == 2 ? RGB(78, 81, 88) : RGB(50, 53, 60);
        int h = hh - in / 2, w = hw - in;
        for (int dy = -h; dy < h; dy++) {
            int d = dy < 0 ? -dy - 1 : dy, half = w * (h - d) / h;
            if (half > 0)
                pr_fill(fb, (PrRect){ cx - half, cy + dy + oy, 2 * half, 1 }, c);
        }
    }
}

/* a pack image's shape in one colour, with its own soft edges */
static void blit_glow(const GdPack *pk, int k, int x, int y, uint16_t col, PrFrame *fb)
{
    GdImage im;
    gd_pack_image_at(pk, k, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    for (int r = 0; r < im.height; r++)
        for (int c = 0; c < im.width; c++) {
            int sx = x + c, sy = y + r;
            if (sx < 0 || sy < 0 || sx >= fb->width || sy >= fb->height)
                continue;
            int a = a4 ? (im.mask[r * stride + (c >> 1)] >> (c & 1 ? 0 : 4)) & 15 : (im.mask[r * stride + (c >> 3)] & (0x80 >> (c & 7))) != 0 ? 15 : 0, q = 15 - a;
            uint16_t *d = &fb->pixels[sy * fb->width + sx];
            int u = *d;
            if (a)
                *d = (uint16_t)((((col >> 11) * a + (u >> 11) * q + 7) / 15) << 11 | ((((col >> 5) & 63) * a + ((u >> 5) & 63) * q + 7) / 15) << 5 |
                                ((col & 31) * a + (u & 31) * q + 7) / 15);
        }
}

/* a tag of the maps: the words with a black edge in a haze, a line under them
   with a bent end that points at (tx, ty). glow 0: the haze's own pale colour */
static void tag_draw(const PrCampScreen *s, const PrFont *lf, int tx, int ty, const char *tt, uint16_t col, uint16_t glow, PrFrame *fb)
{
    int w = pr_font_width(lf, tt), x = tx + 13, y = ty - 10;
    if (x + w + 14 > fb->width) /* inside the screen */
        tx -= x + w + 14 - fb->width, x = tx + 13;
    static const char *const hz[3] = { "hud/ui/strategy/text_shadow_left.png", "hud/ui/strategy/text_shadow_middle.png",
                                       "hud/ui/strategy/text_shadow_right.png" };
    int h[3];
    GdImage hi[3];
    memset(hi, 0, sizeof hi);
    for (int k = 0; k < 3; k++) {
        h[k] = gd_pack_find_image(s->pack, hz[k], NULL);
        if (h[k] >= 0)
            gd_pack_image_at(s->pack, h[k], &hi[k]);
    }
    if (h[0] >= 0 && h[1] >= 0 && h[2] >= 0) {
        int hy = y - lf->height / 2 - hi[0].height / 2, xe = x + w - hi[2].width + 12, hx = x - 12;
        for (int k = 0; hx < xe || k == 0; k = 1) {
            glow ? blit_glow(s->pack, h[k], hx, hy, glow, fb) : blit(s->pack, h[k], hx, hy, fb);
            hx += hi[k].width;
        }
        glow ? blit_glow(s->pack, h[2], hx, hy, glow, fb) : blit(s->pack, h[2], hx, hy, fb);
    }
    for (int e = 0; e < 2; e++) { /* the black edge, then the line */
        int o = e ? 0 : 1;
        uint16_t c = e ? col : 0;
        for (int k = 0; k <= 10; k++)
            pr_fill(fb, (PrRect){ tx + k - o, ty - k - o, 2 + 2 * o, 1 + 2 * o }, c);
        pr_fill(fb, (PrRect){ tx + 10 - o, y - o, w + 6 + 2 * o, 2 + 2 * o }, c);
    }
    text_edged(fb, lf, x, y - lf->height - 1, tt, col);
}

/* REGION SECURED (green) and REGION LOST (red) beside region i (game video
   2026-12-22 21:19:24 and 20:52:40), a256 of 256 strong */
void pr_camp_region_tag(const PrCampScreen *s, const PrFont *f, int i, const char *t, int red, int a256, PrFrame *fb)
{
    int tx = s->reg_cx[i] + 27, ty = s->reg_cy[i] - 4;
    static uint16_t keep[320 * 44];
    PrRect r = { tx - 24, ty - 36, 320, 44 };
    if (r.x + r.w > fb->width)
        r.x = fb->width - r.w;
    if (a256 < 256)
        for (int y = 0; y < r.h; y++)
            for (int x = 0; x < r.w; x++)
                if (r.x + x >= 0 && r.y + y >= 0 && r.y + y < fb->height)
                    keep[y * r.w + x] = fb->pixels[(r.y + y) * fb->width + r.x + x];
    tag_draw(s, f, tx, ty, t, red ? RGB(255, 66, 66) : RGB(66, 255, 66), red ? RGB(70, 0, 0) : RGB(0, 70, 0), fb);
    if (a256 < 256)
        for (int y = 0; y < r.h; y++)
            for (int x = 0; x < r.w; x++)
                if (r.x + x >= 0 && r.y + y >= 0 && r.y + y < fb->height) {
                    uint16_t *d = &fb->pixels[(r.y + y) * fb->width + r.x + x], u = keep[y * r.w + x];
                    int a = a256, q = 256 - a;
                    *d = (uint16_t)((((*d >> 11) * a + (u >> 11) * q) >> 8) << 11 | ((((*d >> 5) & 63) * a + ((u >> 5) & 63) * q) >> 8) << 5 |
                                    (((*d & 31) * a + (u & 31) * q) >> 8));
                }
}

/* a white ring round (cx, cy), radius r, w wide, a256 of 256 strong */
void pr_camp_ring(int cx, int cy, int r, int w, int a256, PrFrame *fb)
{
    int r0 = r - w > 0 ? (r - w) * (r - w) : 0, r1 = r * r;
    for (int y = cy - r < 0 ? 0 : cy - r; y <= cy + r && y < fb->height; y++)
        for (int x = cx - r < 0 ? 0 : cx - r; x <= cx + r && x < fb->width; x++) {
            int d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            if (d < r0 && x < cx) { /* the inside: on to the other side */
                x = 2 * cx - x - 1;
                continue;
            }
            if (d < r0 || d > r1)
                continue;
            uint16_t *p = &fb->pixels[y * fb->width + x];
            int R = *p >> 11, G = (*p >> 5) & 63, B = *p & 31;
            *p = (uint16_t)((R + (((31 - R) * a256) >> 8)) << 11 | (G + (((63 - G) * a256) >> 8)) << 5 | (B + (((31 - B) * a256) >> 8)));
        }
}

/* the band WARNING: SEISMIC ACTIVITY (its picture), a255 strong */
void pr_camp_warning(const PrCampScreen *s, int a255, PrFrame *fb)
{
    GdImage im;
    int k = s->pack ? gd_pack_find_image(s->pack, "map/warning.png", &im) : -1;
    if (k >= 0)
        blit_masked(s->pack, k, 320 - im.width / 2, 398 - im.height / 2, a255, -1, 0, 0, fb);
}

static void map_corner(const PrCampScreen *s, const PrFont *f, PrFrame *fb)
{
    if (!s->corner_on || !s->pack || pr_hints_off)
        return;
    /* three plates that touch (top, lower left, lower right; tester
       2026-12-02: "the tiles are adjacent and have a different pattern",
       the mechs centred on them) */
    enum { HW = 32, HH = 16 };
    static const int pad[3][2] = { { 82, 398 }, { 82 - HW, 398 + HH }, { 82 + HW, 398 + HH } }; /* lower: right above the Y line */
    for (int m = 0; m < 3; m++)
        corner_plate(fb, pad[m][0], pad[m][1], HW, HH);
    for (int m = 0; m < 3; m++) {
        int cx = pad[m][0], cy = pad[m][1];
        const PrCampMech *mc = &s->corner[m];
        if (mc->sprite) {
            int x0 = 0, x1 = mc->sw - 1, y1 = mc->sh - 1;
            if (img_ink_x(s->pack, mc->sprite - 1, mc->sx, mc->sw, mc->sh, &x0, &x1) < 0)
                x0 = 0, x1 = mc->sw - 1;
            else
                y1 = g_ink_y1;
            /* the ink's middle on the plate's centre, its feet a little below it */
            blit_part(s->pack, mc->sprite - 1, cx - (x0 + x1 + 1) / 2, cy + 5 - y1, mc->sx, 0, mc->sw, mc->sh, fb);
        }
    }
    /* the tags (island_spend, 2026-12-22): over a mech without a pilot while
       the storage holds one: white words with a black edge in a pale haze,
       a white line with a bent end that points at the mech */
    for (int m = 0; m < 3; m++) {
        if (s->corner_tag[m] < 1 || s->corner_tag[m] > 3 || !s->corner_tagt[s->corner_tag[m] - 1][0])
            continue;
        static const int tip[3][2] = { { 6, -52 }, { 7, -44 }, { 7, -44 } }; /* from the plate's centre */
        tag_draw(s, s->label ? s->label : f, pad[m][0] + tip[m][0], pad[m][1] + tip[m][1], s->corner_tagt[s->corner_tag[m] - 1], RGB(255, 255, 255), 0, fb);
    }
    char t[120];
    snprintf(t, sizeof t, "Y: %s", s->corner_lbl);
    pr_hint_line(fb, f, 82, 446, t, RGB(226, 230, 238), 1);
}


/* the game's island choice (PR_CAMP_STYLE_WORLD; VM picture act_72941): the
   dark sea, the four islands (the install's strategy/island1x_N at the
   places of its islands.lua), a white ring cursor, "A Select" at the bottom.
   CLOSE MODEL (no picture of a hovered island): the selected island in its
   outline image with its corporation's name under it. A secured island: its
   outline and the word "Secured" in green (VM video 2026-12-23 16:38:46; the
   tester's build had it dark). */
/* the chosen island's panel beside it (the game's place: on the side with
   room); the sizes are the game's at our width, CLOSE MODEL */
static void island_panel(const PrCampScreen *s, int sel, const PrFont *tf, const PrFont *small, PrFrame *fb)
{
    const PrFont *bf = s->text ? s->text : small, *nf = s->textb ? s->textb : bf, *lf = s->label ? s->label : small;
    const char *title = s->item[s->isl_item[sel]].line[0];
    PrRect all = { 0, 0, fb->width, fb->height };
    GdImage im;
    gd_pack_image_at(s->pack, s->isl_img[sel] - 1, &im);
    if (s->isl_lock[sel]) { /* Island Locked: the tab and one line */
        int w = 288, bh = tf->height + 10 + 50, x = s->isl_x[sel] + im.width + 10;
        if (x + w > fb->width - 4)
            x = s->isl_x[sel] - 10 - w;
        x = x < 4 ? 4 : x;
        int y = s->isl_cy[sel] - bh / 2, by = file_box(fb, (PrRect){ x, y, w, bh }, tf, s->lbl_isllock, 0);
        pr_font_draw(fb, nf, x + (w - pr_font_width(nf, s->isl_need[sel])) / 2, by + (y + bh - by - nf->height) / 2, s->isl_need[sel], RGB(255, 255, 255), all);
        return;
    }
    int full = s->isl_info[sel].ceo[0] != 0, w = full ? 278 : 196;
    char ln[6][480];
    int n = split_lines(bf, s->isl_info[sel].text, w - 24, ln, 6), lh = bf->height + 3;
    int head = tf->height + 10, h1 = full ? head + 10 + n * lh + 8 + nf->height + 8 + 86 + 6 + nf->height + 8 : 20 + tf->height + 10 + n * lh + 10;
    int h = h1 + (full ? 52 : 0);
    int x = s->isl_x[sel] + im.width + 10;
    if (x + w > fb->width - 4)
        x = s->isl_x[sel] - 10 - w;
    x = x < 4 ? 4 : x;
    int y = s->isl_cy[sel] - h / 2;
    y = y + h > fb->height - 36 ? fb->height - 36 - h : y;
    y = y < 38 ? 38 : y;
    if (!full) { /* the volcano */
        PrRect r = { x, y, w, h };
        pr_fill(fb, r, S_PANEL);
        frame_rect(fb, r, 1, F_OFF_EDGE);
        text_edged(fb, tf, x + (w - pr_font_width(tf, title)) / 2, y + 14, title, RGB(239, 82, 74));
        for (int i = 0; i < n; i++)
            pr_font_draw(fb, bf, x + (w - pr_font_width(bf, ln[i])) / 2, y + 14 + tf->height + 12 + i * lh, ln[i], TEXT, all);
        return;
    }
    int ty = file_box(fb, (PrRect){ x, y, w, h1 }, tf, title, 0) + 6, cx[2] = { x + w / 4, x + w * 3 / 4 };
    for (int i = 0; i < n; i++)
        pr_font_draw(fb, bf, x + (w - pr_font_width(bf, ln[i])) / 2, ty + i * lh, ln[i], TEXT, all);
    ty += n * lh + 3;
    pr_fill(fb, (PrRect){ x + 24, ty, w - 48, 1 }, F_OFF_EDGE);
    pr_fill(fb, (PrRect){ x + w / 2, ty, 1, y + h1 - 12 - ty }, F_OFF_EDGE);
    ty += 5;
    const char *hd[2] = { s->lbl_ceo, s->lbl_env }, *nm[2] = { s->isl_info[sel].ceo, s->isl_info[sel].env };
    int pic[2] = { s->isl_info[sel].ceo_img, s->isl_info[sel].env_img };
    for (int k = 0; k < 2; k++) {
        pr_font_draw(fb, nf, cx[k] - pr_font_width(nf, hd[k]) / 2, ty, hd[k], TEXT, all);
        if (pic[k]) {
            gd_pack_image_at(s->pack, pic[k] - 1, &im);
            blit(s->pack, pic[k] - 1, cx[k] - im.width / 2, ty + nf->height + 5 + (86 - im.height) / 2, fb);
        }
        pr_font_draw(fb, nf, cx[k] - pr_font_width(nf, nm[k]) / 2, ty + nf->height + 5 + 86 + 5, nm[k], TEXT, all);
    }
    /* the Threat Scanner */
    PrRect r = { x, y + h1 + 5, w, 47 };
    pr_fill(fb, r, S_PANEL);
    frame_rect(fb, r, 1, F_OFF_EDGE);
    int tw = pr_font_width(lf, s->lbl_scan) + 28, th = lf->height + 5;
    for (int i = 0; i < th; i++)
        pr_fill(fb, (PrRect){ x + (w - tw) / 2 + i / 2, r.y + 1 + i, tw - i / 2 * 2, 1 }, F_OFF_EDGE);
    pr_font_draw(fb, lf, x + (w - pr_font_width(lf, s->lbl_scan)) / 2, r.y + 3, s->lbl_scan, RGB(255, 255, 255), all);
    int my = r.y + 31, vx = x + 7;
    pr_font_draw(fb, lf, vx, my - lf->height / 2, s->lbl_vek, TEXT, all);
    vx += pr_font_width(lf, s->lbl_vek) + 4;
    int bx = x + w - 6 - 27, lx = bx - 3 - pr_font_width(lf, s->lbl_leader);
    int nv = s->isl_info[sel].nvek, slot = nv > 0 ? (lx - 4 - vx) / nv : 0;
    slot = slot > 27 ? 27 : slot;
    for (int k = 0; k < nv; k++) {
        if (s->isl_info[sel].vek[k]) {
            gd_pack_image_at(s->pack, s->isl_info[sel].vek[k] - 1, &im);
            blit(s->pack, s->isl_info[sel].vek[k] - 1, vx + k * slot + (slot - im.width) / 2, my - im.height / 2, fb);
        }
        if (s->isl_info[sel].psion[k]) {
            gd_pack_image_at(s->pack, s->isl_info[sel].psion[k] - 1, &im);
            blit(s->pack, s->isl_info[sel].psion[k] - 1, vx + (k + 1) * slot - im.width + 3, my + 14 - im.height, fb);
        }
    }
    pr_font_draw(fb, lf, lx, my - lf->height / 2, s->lbl_leader, TEXT, all);
    if (s->isl_info[sel].boss) {
        gd_pack_image_at(s->pack, s->isl_info[sel].boss - 1, &im);
        blit(s->pack, s->isl_info[sel].boss - 1, bx + (27 - im.width) / 2, my - im.height / 2, fb);
    }
}

static void world_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                       PrFrame *fb)
{
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    pr_fill(fb, all, RGB(14, 30, 52));
    if (s->art[0] && s->pack) {
        GdImage im;
        gd_pack_image_at(s->pack, s->art[0] - 1, &im);
        blit(s->pack, s->art[0] - 1, (W - im.width) / 2, (H - im.height) / 2, fb);
    }
    int sel = -1;
    for (int i = 0; i < PR_CAMP_ISLANDS; i++)
        if (s->isl_img[i] && s->isl_item[i] >= 0 && s->isl_item[i] == s->cursor)
            sel = i;
    for (int i = 0; i < PR_CAMP_ISLANDS; i++) {
        if (!s->isl_img[i])
            continue;
        if (s->isl_lock[i])
            blit_dark(s->pack, s->isl_img[i] - 1, s->isl_x[i], s->isl_y[i], 123, fb);
        else
            blit(s->pack, s->isl_img[i] - 1, s->isl_x[i], s->isl_y[i], fb);
        if (s->isl_lock[i]) {
            const PrFont *sf = s->textb ? s->textb : have_small ? small : big;
            if (i == sel && s->isl_out[i])
                blit_flat(s->pack, s->isl_out[i] - 1, s->isl_x[i], s->isl_y[i], 0, 0, 4096, 4096, RGB(255, 255, 255), all, fb);
            if (have_small || have_big)
                text_bold_edged(fb, sf, s->isl_cx[i] - pr_font_width(sf, s->lbl_unavail) / 2, s->isl_cy[i] - sf->height / 2, s->lbl_unavail, RGB(206, 206, 206), 1);
            continue;
        }
        if (s->isl_item[i] < 0) { /* secured */
            const PrFont *sf = s->textb ? s->textb : have_small ? small : big;
            if (s->isl_out[i])
                blit_flat(s->pack, s->isl_out[i] - 1, s->isl_x[i], s->isl_y[i], 0, 0, 4096, 4096, RGB(99, 223, 74), all, fb);
            if ((have_small || have_big) && s->lbl_secured[0])
                text_bold_edged(fb, sf, s->isl_cx[i] - pr_font_width(sf, s->lbl_secured) / 2, s->isl_cy[i] - sf->height / 2, s->lbl_secured, RGB(99, 255, 74), 1);
        }
        if (i == sel && s->isl_out[i])
            blit_flat(s->pack, s->isl_out[i] - 1, s->isl_x[i], s->isl_y[i], 0, 0, 4096, 4096, RGB(248, 222, 96), all, fb); /* yellow */
    }
    const PrFont *tf = have_big ? big : small;
    if (sel >= 0) {
        /* no ring */
        const char *nm = s->item[s->isl_item[sel]].line[0];
        int panel = (s->isl_info[sel].on || s->isl_lock[sel]) && have_small && !s->isl_quiet;
        if ((have_big || have_small) && nm[0] && !panel && !s->isl_lock[sel]) {
            GdImage im;
            gd_pack_image_at(s->pack, s->isl_img[sel] - 1, &im);
            int tw = pr_font_width(tf, nm), x = s->isl_cx[sel] - tw / 2;
            int y = s->isl_y[sel] + im.height + 4;
            if (y + tf->height > H - 34)
                y = s->isl_y[sel] - tf->height - 4;
            x = x < 4 ? 4 : x + tw > W - 4 ? W - 4 - tw : x;
            text_edged(fb, tf, x, y, nm, RGB(255, 255, 255));
        }
        if (panel)
            island_panel(s, sel, s->mid ? s->mid : small, small, fb);
    }
    if (have_small || have_big) /* the hint: A Select (larger and brighter: tester 2026-12-01) */
        pr_hint_line(fb, have_big ? big : small, W / 2, H - 18, sel >= 0 && s->isl_lock[sel] ? "!A: Select" : s->hint, RGB(226, 230, 238), 1);
    if (have_small || have_big)
        map_corner(s, have_big ? big : small, fb);
}

/* the strategy screens' top bar (tester 2026-12-01, P7: the game's on every
   strategy screen; VM picture act_72944, 960 x 540: a dark bar at the top
   centre with the reputation star, the cores, POWER GRID with its cells,
   GRID DEFENSE and its percent). CLOSE MODEL: our fonts, the icons flat white */
/* tint: 0 the icon's own colours, 1 white, 2 the game's yellow (selected) */
static void tb_icon(const PrCampScreen *s, const char *name, int x, int cy, PrFrame *fb, int *w, int tint)
{
    *w = 0;
    int k = s->pack ? gd_pack_find_image(s->pack, name, NULL) : -1;
    if (k < 0)
        return;
    GdImage im;
    gd_pack_image_at(s->pack, k, &im);
    if (tint == 1)
        blit_tint(s->pack, k, x, cy - im.height / 2, 255, 255, 255, fb);
    else if (tint == 2)
        blit_tint(s->pack, k, x, cy - im.height / 2, 255, 255, 49, fb);
    else
        blit(s->pack, k, x, cy - im.height / 2, fb); /* the game's own icon */
    *w = im.width;
}

/* the strategy top bar's parts, left to right (Up, then L1 / R1 selects
   one; tester 2026-12-01 I7): 0 reputation, 1 cores, 2 power grid, 3 grid
   defense, 4 people */
/* two short lines, centred on each other (the same word twice: one line); the width */
static int tb_words(PrFrame *fb, const PrFont *f, int x, int cy, const char *a, const char *b, uint16_t c)
{
    const PrRect all = { 0, 0, fb->width, fb->height };
    int wa = pr_font_width(f, a), wb = pr_font_width(f, b), w = wa > wb ? wa : wb, one = !b[0] || strcmp(a, b) == 0;
    pr_font_draw(fb, f, x + (w - wa) / 2, one ? pr_text_y_centred(f, cy) : cy - f->height + 1, a, c, all);
    if (!one)
        pr_font_draw(fb, f, x + (w - wb) / 2, cy, b, c, all);
    return w;
}
static void top_bar(const PrCampScreen *s, const PrFont *f, PrFrame *fb)
{
    if (!s->tb_on)
        return;
    const PrFont *sf = s->label ? s->label : f;
    const PrFont *nf = s->mid ? s->mid : f;
    PrRect bar = { 62, 0, 516, 32 };
    if (s->tb_timer[0]) /* the Game Timer UI: the bar wider, the time at its right end (VM picture 2026-12-22, secured_timer.png) */
        bar = (PrRect){ 12, 0, 616, 32 };
    const uint16_t ln = RGB(74, 93, 123), yel = RGB(255, 255, 49);
    int on = s->tb_sel; /* the selected part turns yellow, no frame */
#define TBC(i) (on == (i) + 1 ? yel : TEXT)
    pr_fill(fb, bar, RGB(8, 12, 16));
    frame_rect(fb, (PrRect){ bar.x, bar.y - 2, bar.w, bar.h + 2 }, 2, ln);
    int cy = bar.y + bar.h / 2, x = bar.x + 14, w;
    int px[6];
    char t[48];
    /* reputation */
    px[0] = x - 6;
    tb_icon(s, "hud/ui/top/star_strat.png", x, cy, fb, &w, on == 1 || ((s->tb_flash & 1) && s->tb_phase) ? 2 : 0);
    x += w + 5;
    snprintf(t, sizeof t, "%d", s->tb_rep);
    text_bold(fb, nf, x, pr_text_y_centred(nf, cy), t, TBC(0));
    x += pr_font_width(nf, t) + 13;
    pr_fill(fb, (PrRect){ x, cy - 8, 2, 16 }, ln);
    x += 12;
    /* cores */
    px[1] = x - 6;
    tb_icon(s, "hud/ui/top/core_strat.png", x, cy, fb, &w, on == 2 || ((s->tb_flash & 2) && s->tb_phase) ? 2 : 1); /* white */
    x += w + 5;
    snprintf(t, sizeof t, "%d", s->tb_cores);
    text_bold(fb, nf, x, pr_text_y_centred(nf, cy), t, TBC(1));
    x += pr_font_width(nf, t) + 13;
    pr_fill(fb, (PrRect){ x, cy - 8, 2, 16 }, ln);
    x += 12;
    /* POWER GRID: two short lines, the bolt, then a cell per grid point (lit: orange) */
    px[2] = x - 6;
    int lw = tb_words(fb, sf, x, cy, pr_text_or("Top_PowerGrid_1", "POWER"), pr_text_or("Top_PowerGrid_2", "GRID"), TBC(2));
    x += lw + 6;
    tb_icon(s, "hud/ui/top/power_strat.png", x, cy, fb, &w, on == 3 ? 2 : 1); /* white */
    x += w + 6;
    int nmax = s->tb_gridmax < 1 ? 7 : s->tb_gridmax > 9 ? 9 : s->tb_gridmax;
    for (int i = 0; i < nmax; i++) {
        /* every slot in the edge's blue, the last filled one in white (the
           battle's power bar; snap_245967) */
        PrRect c = { x + i * 11, cy - 9, 10, 18 };
        if (i < s->tb_grid)
            pr_fill(fb, (PrRect){ c.x + 1, c.y + 1, c.w - 2, c.h - 2 }, RGB(247, 142, 74));
        frame_rect(fb, c, 1, i == s->tb_grid - 1 ? RGB(255, 255, 255) : ln);
    }
    x += nmax * 11 + 12;
    /* GRID DEFENSE and its percent */
    px[3] = x - 6;
    lw = tb_words(fb, sf, x, cy, pr_text_or("Top_GridDefense_1", "GRID"), pr_text_or("Top_GridDefense_2", "DEFENSE"), TBC(3));
    x += lw + 8;
    snprintf(t, sizeof t, pr_lang_rtl() ? "%%%d" : "%d%%", s->tb_def); /* Arabic: "%26" (VM 2026-12-26) */
    text_bold(fb, nf, x, pr_text_y_centred(nf, cy), t, TBC(3));
    x += pr_font_width(nf, t) + 13;
    pr_fill(fb, (PrRect){ x, cy - 8, 2, 16 }, ln);
    x += 12;
    /* people: the campaign's score (the game's GameData current.score) */
    px[4] = x - 6;
    tb_icon(s, "hud/ui/top/people.png", x, cy, fb, &w, on == 5 ? 2 : 0);
    x += w + 5;
    snprintf(t, sizeof t, "%d", s->tb_people);
    text_bold(fb, nf, x, pr_text_y_centred(nf, cy), t, TBC(4));
#undef TBC
    x += pr_font_width(nf, t) + 10;
    px[5] = x;
    if (s->tb_timer[0]) {
        int tx = bar.x + bar.w - 14 - pr_font_width(nf, s->tb_timer);
        pr_fill(fb, (PrRect){ tx - 14, cy - 8, 2, 16 }, ln);
        text_bold(fb, nf, tx, pr_text_y_centred(nf, cy), s->tb_timer, TEXT);
    }
    if (s->tb_sel >= 1 && s->tb_sel <= 5) { /* the selected part (yellow, above) and its tip */
        int i = s->tb_sel - 1;
        /* its tip under the bar: white frame and words (as the Mission Info popup) */
        const char *tip = s->tb_tip[i], *nl = strchr(tip, '\n');
        if (tip[0]) {
            char title[288];
            snprintf(title, sizeof title, "%.*s", nl ? (int)(nl - tip) : (int)strlen(tip), tip);
            PrRect r = { px[i] - 10, bar.y + bar.h + 6, 300, 400 };
            if (r.x + r.w > fb->width - 8)
                r.x = fb->width - 8 - r.w;
            if (r.x < 8)
                r.x = 8;
            /* measure, then draw */
            int lh = sf->height + 3;
            int hgt = wrap(NULL, sf, (PrRect){ r.x + 12, 0, r.w - 24, 4000 }, 0, nl ? nl + 1 : "", 0, lh);
            r.h = 14 + nf->height + 8 + hgt + 10;
            pr_fill(fb, r, RGB(8, 12, 16));
            frame_rect(fb, r, 2, RGB(255, 255, 255));
            text_bold(fb, nf, r.x + 12, r.y + 10, title, RGB(255, 255, 255));
            wrap(fb, sf, (PrRect){ r.x + 12, r.y + 14 + nf->height + 6, r.w - 24, r.h }, r.y + 14 + nf->height + 6, nl ? nl + 1 : "",
                 RGB(255, 255, 255), lh);
        }
    }
}

/* is the rectangle's border inside the image's shape (the regions have no
   holes: the border is enough) */
static int rect_in_mask(const GdImage *im, int x0, int y0, int w, int h)
{
    if (x0 < 0 || y0 < 0 || x0 + w > im->width || y0 + h > im->height)
        return 0;
    int a4 = (im->flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im->width + 1) / 2 : (im->width + 7) / 8;
#define ONM(cc, rr)                                                                                                   \
    (a4 ? ((im->mask[(rr) * stride + ((cc) >> 1)] >> ((cc) & 1 ? 0 : 4)) & 15) >= 8                                  \
        : (im->mask[(rr) * stride + ((cc) >> 3)] & (0x80 >> ((cc) & 7))) != 0)
    for (int c = x0; c < x0 + w; c++)
        if (!ONM(c, y0) || !ONM(c, y0 + h - 1))
            return 0;
    for (int r = y0; r < y0 + h; r++)
        if (!ONM(x0, r) || !ONM(x0 + w - 1, r))
            return 0;
#undef ONM
    return 1;
}

/* the region's name lines, font and centre: the largest font (big, the
   17 px, the bold, the small) and the fewest lines whose block (with the
   icons under it and a margin) fits inside the shape, nearest the centre.
   Cached: the search runs once per region and name. */
static void region_label_fit(const PrCampScreen *s, int i, const PrFont *big, const PrFont *small, int iw, int ih, char *l1,
                             char *l2, int *nl, const PrFont **uf, int *bx, int *by)
{
    static struct {
        int img, cx, cy, iw;
        char name[96];
        const PrFont *f;
        int nl, bx, by;
        char l1[96], l2[96];
    } cache[PR_CAMP_REGIONS];
    if (cache[i].img == s->reg_img[i] && cache[i].cx == s->reg_cx[i] && cache[i].cy == s->reg_cy[i] && cache[i].iw == iw &&
        strcmp(cache[i].name, s->reg_name[i]) == 0) {
        strcpy(l1, cache[i].l1), strcpy(l2, cache[i].l2);
        *nl = cache[i].nl, *uf = cache[i].f, *bx = cache[i].bx, *by = cache[i].by;
        return;
    }
    GdImage im;
    gd_pack_image_at(s->pack, s->reg_img[i] - 1, &im);
    const PrFont *fonts[4] = { big, s->mid, s->label, small };
    int found = 0;
    for (int fi = 0; fi < 4 && !found; fi++) {
        const PrFont *f = fonts[fi];
        if (!f)
            continue;
        for (int lines = 1; lines <= 2 && !found; lines++) {
            char a[96], b[96] = "";
            snprintf(a, sizeof a, "%s", s->reg_name[i]);
            if (lines == 2) { /* split at the space nearest the middle */
                char *sp = strchr(a, ' '), *best = sp;
                if (!sp)
                    continue;
                int mid = (int)strlen(a) / 2;
                for (char *q = sp; q; q = strchr(q + 1, ' '))
                    if (abs((int)(q - a) - mid) < abs((int)(best - a) - mid))
                        best = q;
                snprintf(b, sizeof b, "%s", best + 1);
                *best = 0;
            }
            int tw = pr_font_width(f, a), tw2 = pr_font_width(f, b);
            tw = tw2 > tw ? tw2 : tw;
            tw = iw > tw ? iw : tw;
            int th = lines * (f->height + 1) + (ih ? ih + 2 : 0);
            int w = tw + 18, h = th + 10, bestd = -1, bxx = 0, byy = 0; /* a margin past the outline (4 px) */
            int cx = s->reg_cx[i] - s->reg_x[i], cy = s->reg_cy[i] - s->reg_y[i];
            for (int dy = -66; dy <= 66; dy += 3)
                for (int dx = -66; dx <= 66; dx += 3) {
                    int d = dx * dx + dy * dy;
                    if (bestd >= 0 && d >= bestd)
                        continue;
                    if (rect_in_mask(&im, cx + dx - w / 2, cy + dy - h / 2, w, h))
                        bestd = d, bxx = dx, byy = dy;
                }
            if (bestd >= 0) {
                found = 1;
                strcpy(l1, a), strcpy(l2, b);
                *nl = lines, *uf = f, *bx = s->reg_cx[i] + bxx, *by = s->reg_cy[i] + byy;
            }
        }
    }
    if (!found) { /* nothing fits: the smallest font, two lines, at the centre */
        snprintf(l1, 96, "%s", s->reg_name[i]);
        l2[0] = 0;
        char *sp = pr_font_width(small, l1) > 80 ? strchr(l1, ' ') : NULL;
        if (sp)
            *sp = 0, snprintf(l2, 96, "%s", sp + 1);
        *nl = sp ? 2 : 1, *uf = small, *bx = s->reg_cx[i], *by = s->reg_cy[i];
    }
    cache[i].img = s->reg_img[i], cache[i].cx = s->reg_cx[i], cache[i].cy = s->reg_cy[i], cache[i].iw = iw;
    snprintf(cache[i].name, sizeof cache[i].name, "%s", s->reg_name[i]);
    strcpy(cache[i].l1, l1), strcpy(cache[i].l2, l2);
    cache[i].nl = *nl, cache[i].f = *uf, cache[i].bx = *bx, cache[i].by = *by;
}

/* the game's island map (PR_CAMP_STYLE_ISLAND; VM picture act_72943, colours
   measured there): the sea, the island's regions as flat shapes: offered red
   with a bright red edge, done or the corporation's own green, the others
   dark grey with a black line; names on the red and green ones, the reward
   icons under them; the top bar; "A Select". CLOSE MODEL (no picture of the
   cursor on a region): the selected region lighter, a white ring at its
   centre */
static void rule_label(PrFrame *fb, const PrFont *f, int x, int y, int w, const char *label, uint16_t col);
static int split_lines(const PrFont *f, const char *text, int w, char out[][480], int max);
static void island_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                        PrFrame *fb)
{
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    pr_fill(fb, all, RGB(16, 28, 49));
    if (s->art[0] && s->pack) {
        GdImage im;
        gd_pack_image_at(s->pack, s->art[0] - 1, &im);
        blit(s->pack, s->art[0] - 1, (W - im.width) / 2, (H - im.height) / 2, fb);
    }
    int sel = -1;
    for (int i = 0; i < PR_CAMP_REGIONS; i++)
        if (s->reg_item[i] >= 0 && s->reg_item[i] == s->cursor)
            sel = i;
    for (int pass = 0; pass < 2; pass++) /* the fills, then the edges over them */
        for (int i = 0; i < PR_CAMP_REGIONS; i++) {
            if (!s->reg_img[i])
                continue;
            int red = s->reg_item[i] >= 0, green = !red && s->reg_state[i] == 2, lost = !red && s->reg_state[i] == 3; /* given up: purple */
            if (pass == 0) {
                uint16_t fill = i == sel ? RGB(186, 88, 84) : red ? RGB(148, 69, 66) : green ? RGB(66, 93, 57) : lost ? RGB(74, 81, 123) : RGB(49, 52, 49);
                blit_flat(s->pack, s->reg_img[i] - 1, s->reg_x[i], s->reg_y[i], 0, 0, 4096, 4096, fill, all, fb);
            } else if ((red || green || lost) && s->reg_ol[i]) {
                uint16_t edge = i == sel ? RGB(255, 236, 228) : red ? RGB(222, 77, 74) : lost ? RGB(99, 93, 165) : RGB(82, 117, 66);
                blit_flat(s->pack, s->reg_ol[i] - 1, s->reg_x[i], s->reg_y[i], 0, 0, 4096, 4096, edge, all, fb);
            } else if (!red && !green && !lost) { /* grey: a thin dark line at the shape's own edge */
                GdImage im;
                gd_pack_image_at(s->pack, s->reg_img[i] - 1, &im);
                int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
#define ON(cc, rr)                                                                                                         \
    ((cc) >= 0 && (rr) >= 0 && (cc) < im.width && (rr) < im.height &&                                                        \
     (a4 ? ((im.mask[(rr) * stride + ((cc) >> 1)] >> ((cc) & 1 ? 0 : 4)) & 15) >= 8                                        \
         : (im.mask[(rr) * stride + ((cc) >> 3)] & (0x80 >> ((cc) & 7))) != 0))
                for (int r = 0; r < im.height; r++)
                    for (int c2 = 0; c2 < im.width; c2++) {
                        if (!ON(c2, r) || (ON(c2 - 1, r) && ON(c2 + 1, r) && ON(c2, r - 1) && ON(c2, r + 1)))
                            continue;
                        int px = s->reg_x[i] + c2, py = s->reg_y[i] + r;
                        if (px >= 0 && py >= 0 && px < W && py < H)
                            fb->pixels[py * W + px] = RGB(14, 16, 14);
                    }
#undef ON
            }
        }
    const PrFont *nf = have_small ? small : big;
    const PrFont *rf = have_big ? big : small; /* region names larger */
    for (int i = 0; i < PR_CAMP_REGIONS; i++) {
        if (!s->reg_img[i])
            continue;
        int named = s->reg_item[i] >= 0 || s->reg_state[i] == 2 || s->reg_state[i] == 3;
        int iw = 0, ih = 0;
        for (int k = 0; k < s->reg_nicon[i]; k++) {
            GdImage im;
            gd_pack_image_at(s->pack, s->reg_icon[i][k] - 1, &im);
            iw += im.width + 1;
            ih = im.height > ih ? im.height : ih;
        }
        /* the name and the icons inside the region's edges (tester
           2026-12-01, M2): the largest font, one line or two, placed nearest
           the region's centre where the whole block is inside the shape */
        char l1[96] = "", l2[96] = "";
        int nl = 0, bx = s->reg_cx[i], by = s->reg_cy[i];
        const PrFont *uf = rf;
        if (named && (have_big || have_small) && s->reg_name[i][0])
            region_label_fit(s, i, rf, have_small ? small : rf, iw, ih, l1, l2, &nl, &uf, &bx, &by);
        int bh = nl * (uf->height + 1) + (ih ? ih + 2 : 0);
        int y = by - bh / 2;
        for (int k = 0; k < nl; k++) {
            const char *ln = k ? l2 : l1;
            int tw = pr_font_width(uf, ln);
            text_edged(fb, uf, bx - tw / 2, y, ln, RGB(255, 255, 255));
            y += uf->height + 1;
        }
        y += nl ? 2 : 0;
        int x = bx - iw / 2;
        for (int k = 0; k < s->reg_nicon[i]; k++) {
            GdImage im;
            gd_pack_image_at(s->pack, s->reg_icon[i][k] - 1, &im);
            blit(s->pack, s->reg_icon[i][k] - 1, x, y, fb);
            x += im.width + 1;
        }
    }
    /* Warning: Hive Leader (the game's box at the top right while the boss
       waits in the Corporate HQ, video 2026-12-22 20:52:43) */
    if (s->warnbox[0][0] && (have_small || have_big)) {
        /* one step larger than the game's */
        const PrFont *xf = s->textl ? s->textl : have_small ? small : big, *hf = s->mid ? s->mid : s->label ? s->label : xf;
        static char wl[4][480];
        int nl = split_lines(xf, s->warnbox[1], 292 - 20, wl, 4), hy = 8, ty = hy + hf->height + 6;
        PrRect b = { W - 8 - 292, 38, 292, ty + nl * (xf->height + 1) + 8 };
        int over[2] = { 0, 0 }; /* not on the name of a region that can be chosen: then at the lower right */
        for (int i = 0; i < PR_CAMP_REGIONS; i++)
            for (int k = 0; k < 2; k++)
                over[k] += s->reg_item[i] >= 0 && s->reg_cx[i] + 48 > b.x && s->reg_cy[i] + 20 > (k ? H - 44 - b.h : b.y) &&
                           s->reg_cy[i] - 20 < (k ? H - 44 : b.y + b.h);
        if (over[0] > over[1])
            b.y = H - 44 - b.h;
        pr_fill(fb, b, RGB(8, 11, 18));
        frame_rect(fb, b, 2, S_ROW_EDGE);
        pr_font_draw(fb, hf, b.x + (b.w - pr_font_width(hf, s->warnbox[0])) / 2, b.y + hy, s->warnbox[0], RGB(255, 66, 66), b);
        for (int k = 0; k < nl; k++)
            pr_font_draw(fb, xf, b.x + (b.w - pr_font_width(xf, wl[k])) / 2, b.y + ty + k * (xf->height + 1), wl[k], RGB(255, 255, 255), b);
    }
    /* L1 held: the selected region's info, in the briefing's panel style
       (tester 2026-12-03: "when you select a region the level info pops up.
       I would like to implement using L1"; the game's panel beside the map,
       VM video 2026-12-03 14:27: the name, the threat, BONUS OBJECTIVES) */
    if (s->show_info && s->cursor >= 0 && s->cursor < s->n && (have_small || have_big)) {
        const __typeof__(s->item[0]) *it = &s->item[s->cursor];
        const PrFont *tf = s->btn ? s->btn : have_big ? big : small, *xf = s->name15 ? s->name15 : tf;
        const PrFont *lf = s->label ? s->label : xf, *rlf = s->textb ? s->textb : lf;
        /* every line wrapped to the panel (tester 2026-12-08: "the info box
           on the region screen ... text is being cut off"); the panel's
           height from the lines */
        enum { PW = 260, LM = 4 };
        static char tl[2][480], dl[3][480], ol[PR_CAMP_LINES * LM][480];
        int ntl = split_lines(tf, it->line[0], PW - 28, tl, 2);
        int ndl = it->detail[0] ? split_lines(xf, it->detail, PW - 28, dl, 3) : 0;
        int nol = 0, ogap[PR_CAMP_LINES * LM], oicon[PR_CAMP_LINES * LM];
        for (int k = 1; k < it->nline && nol < PR_CAMP_LINES * LM - LM; k++) {
            const char *src = it->line[k];
            if (src[0] == '-' && src[1] == ' ')
                src += 2;
            int ic = it->line_icon[k], iw = 0;
            if (ic && s->pack) {
                GdImage gi;
                gd_pack_image_at(s->pack, ic - 1, &gi);
                iw = gi.width + 6;
            }
            int m = split_lines(lf, src, PW - 28 - iw, ol + nol, LM);
            for (int j = 0; j < m; j++) {
                ogap[nol + j] = j == m - 1 ? 8 : 2; /* an objective's own lines close, a gap after it */
                oicon[nol + j] = j == 0 ? ic : 0;
            }
            nol += m;
        }
        int ph = 14 + ntl * (tf->height + 2) + 6 + ndl * (xf->height + 2) + 12 + rlf->height + 10 + 12;
        for (int j = 0; j < nol; j++)
            ph += lf->height + ogap[j];
        PrRect p = { W - PW - 12, 60, PW, ph };
        pr_fill(fb, p, RGB(8, 12, 16));
        frame_rect(fb, p, 2, RGB(74, 93, 123));
        int y = p.y + 14;
        for (int j = 0; j < ntl; j++) {
            int tw = pr_font_width(tf, tl[j]);
            text_bold(fb, tf, p.x + (p.w - tw) / 2, y, tl[j], RGB(232, 84, 72));
            y += tf->height + 2;
        }
        y += 6;
        for (int j = 0; j < ndl; j++) {
            int tw = pr_font_width(xf, dl[j]);
            pr_font_draw(fb, xf, p.x + (p.w - tw) / 2, y, dl[j], RGB(235, 238, 245), all);
            y += xf->height + 2;
        }
        y += 12;
        rule_label(fb, rlf, p.x + 14, y, p.w - 28, s->lbl_bonus[0] ? s->lbl_bonus : "BONUS OBJECTIVES", RGB(74, 93, 123));
        y += rlf->height + 10;
        for (int j = 0; j < nol; j++) {
            int lw = pr_font_width(lf, ol[j]), iw = 0;
            GdImage gi;
            if (oicon[j] && s->pack) {
                gd_pack_image_at(s->pack, oicon[j] - 1, &gi);
                iw = gi.width + 6;
            }
            int x = p.x + (p.w - lw - iw) / 2;
            if (iw) /* the reward's symbol before its objective */
                blit(s->pack, oicon[j] - 1, x, y + (lf->height - gi.height) / 2, fb);
            pr_font_draw(fb, lf, x + iw, y, ol[j], RGB(235, 238, 245), all);
            y += lf->height + ogap[j];
        }
    }
    /* no ring: the selected region is lighter */
    if (have_small || have_big) {
        top_bar(s, nf, fb);
        if (s->end_box && s->hint[0] && !pr_hints_off) { /* not behind a popup */
            /* the island end's prompt box ("Y Spend Reputation | B Leave
               Island" in the game; X by place here) */
            int hw = pr_hint_line(fb, rf, W / 2, H - 22, s->hint, 0, 0) + 32, hh = rf->height + 16;
            PrRect eb = { (W - hw) / 2, H - 22 - hh / 2, hw, hh };
            pr_fill(fb, eb, RGB(12, 16, 26));
            double_edge(fb, eb, F_OFF_EDGE);
            pr_hint_line(fb, rf, W / 2, H - 22, s->hint, RGB(255, 255, 255), 1);
        } else
            pr_hint_line(fb, rf, W / 2, H - 18, s->hint, RGB(226, 230, 238), 1);
    map_corner(s, rf, fb);
    }
}

/* a section rule with its label in the middle (the preview's "BONUS
   OBJECTIVES", "WARNING!") */
static void rule_label(PrFrame *fb, const PrFont *f, int x, int y, int w, const char *label, uint16_t col)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    int tw = pr_font_width(f, label), cy = y + f->height / 2;
    int a = x + (w - tw) / 2 - 8, b = x + (w + tw) / 2 + 8;
    pr_fill(fb, (PrRect){ x, cy, a - x, 1 }, RGB(74, 93, 123));
    pr_fill(fb, (PrRect){ b, cy, x + w - b, 1 }, RGB(74, 93, 123));
    pr_font_draw(fb, f, x + (w - tw) / 2, y, label, col, all);
}

/* the game's mission preview (PR_CAMP_STYLE_PREVIEW; VM picture act_72944):
   the map behind, darker; a panel with the region's name in red, the
   mission's kind, the bonus objectives with their reward icons, the
   environment's warning in yellow; "A Start Mission  B Cancel" under it.
   Open: the corporation's line with its CEO, the board's preview (at the
   panel's right in the game) */
/* a tip popup (tester 2026-12-01: all white frame and words, small, the
   words large): the title bold in the 17 px font, the text in the bold one,
   at (x, y) w wide (moved up to stay on the screen) */
static PrRect tip_popup(PrFrame *fb, const PrFont *tf, const PrFont *bf, int x, int y, int w, const char *tip)
{
    char buf[900];
    snprintf(buf, sizeof buf, "%s", tip);
    for (char *c = buf; (c = strstr(c, "\\n")) != NULL;) { /* the texts' \n: a new line */
        *c = '\n';
        memmove(c + 1, c + 2, strlen(c + 2) + 1);
    }
    char *nl = strchr(buf, '\n');
    const char *text = nl ? nl + 1 : "";
    if (nl)
        *nl = 0;
    int lh = bf->height + 3;
    int th = wrap(NULL, bf, (PrRect){ 0, 0, w - 24, 4000 }, 0, text, 0, lh);
    PrRect r = { x, y, w, 12 + tf->height + 8 + th + 8 };
    if (r.y + r.h > fb->height - 30)
        r.y = fb->height - 30 - r.h;
    pr_fill(fb, r, RGB(8, 12, 16));
    frame_rect(fb, r, 2, RGB(255, 255, 255));
    text_bold(fb, tf, r.x + 12, r.y + 10, buf, RGB(255, 255, 255));
    wrap(fb, bf, (PrRect){ r.x + 12, r.y, w - 24, r.h }, r.y + 12 + tf->height + 6, text, RGB(255, 255, 255), lh);
    return r;
}

int pr_camp_stage_cx = 448, pr_camp_stage_cy = 300, pr_camp_stage_mx = -1, pr_camp_stage_my = -1;
static void stage_picture_clip(const PrCampScreen *s, int cx, int cy, PrRect clip, PrFrame *fb);

/* the weapon info panel as the game's (VM video 2026-12-03 01:05, Titan
   Fist, LB held; tester 2026-12-03 Q3): a tall panel with a beige edge: the
   name, a rule, "<Class> Class Weapon" in green, the text, the tip's board
   in a box with its top right corner cut, "Damage: N" (N yellow). x, y: its
   top left (moved to stay on the screen); tip: "name\ntext" */
static PrRect weapon_panel(const PrCampScreen *s, PrFrame *fb, const PrFont *tf, const PrFont *bf, int x, int y, const char *tip)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    char buf[900];
    snprintf(buf, sizeof buf, "%s", tip);
    for (char *c = buf; (c = strstr(c, "\\n")) != NULL;) {
        *c = '\n';
        memmove(c + 1, c + 2, strlen(c + 2) + 1);
    }
    char *nl = strchr(buf, '\n');
    const char *text = nl ? nl + 1 : "", *boxed = NULL;
    if (nl)
        *nl = 0;
    if (text[0] == '\x02') { /* an upgrade: its name in a box under the title (VM 2026-12-25) */
        boxed = text + 1;
        if ((nl = strchr(nl + 1, '\n')) != NULL)
            *nl = 0;
        text = nl ? nl + 1 : "";
    }
    const int w = s->pod_step ? 216 : 236, bh = 150; /* the pod screen's: narrower, clear of the Pod Contents box */
    int lh = bf->height + 3;
    int th = wrap(NULL, bf, (PrRect){ 0, 0, w - 24, 4000 }, 0, text, 0, lh);
    int h = 10 + tf->height + 8 + 2 + (s->tip_class[0] ? bf->height + 6 : 0) + (boxed ? bf->height + 18 : 0) + th + 8 + (s->tip_on ? bh + 8 : 0) +
            (s->tip_wrong[0] ? 2 * (bf->height + 5) + 4 : 0) +
            (s->tip_damage[0] ? bf->height + 8 : 0) + (s->tip_self[0] ? bf->height + 4 : 0) + 6;
    PrRect r = { x, y, w, h };
    if (r.x + r.w > fb->width - 4)
        r.x = fb->width - 4 - r.w;
    if (r.x < 4)
        r.x = 4;
    if (r.y + r.h > fb->height - 30)
        r.y = fb->height - 30 - r.h;
    if (r.y < 4)
        r.y = 4;
    pr_fill(fb, r, RGB(8, 12, 16));
    frame_rect(fb, r, 2, F_SEL_EDGE);
    int cy = r.y + 10;
    int tw = pr_font_width(tf, buf) + 1;
    text_bold(fb, tf, r.x + (r.w - tw) / 2, cy, buf, RGB(255, 255, 255));
    cy += tf->height + 6;
    pr_fill(fb, (PrRect){ r.x + 30, cy, r.w - 60, 1 }, F_OFF_EDGE);
    cy += 6;
    if (s->tip_class[0]) {
        int cw = pr_font_width(bf, s->tip_class);
        pr_font_draw(fb, bf, r.x + (r.w - cw) / 2, cy, s->tip_class, s->tip_passive ? RGB(255, 255, 49) : RGB(73, 214, 73), all);
        cy += bf->height + 6;
    }
    if (boxed) {
        int bw = pr_font_width(bf, boxed);
        frame_rect(fb, (PrRect){ r.x + (r.w - bw) / 2 - 10, cy, bw + 20, bf->height + 10 }, 1, F_SEL_EDGE);
        pr_font_draw(fb, bf, r.x + (r.w - bw) / 2, cy + 5, boxed, RGB(255, 255, 49), all);
        cy += bf->height + 18;
    }
    cy = wrap_centred(fb, bf, r.x + r.w / 2, w - 24, cy, 6, text, RGB(255, 255, 255), 0) + 4;
    if (s->tip_on && s->endboard) {
        PrRect b = { r.x + 12, cy, r.w - 24, bh };
        pr_fill(fb, b, RGB(20, 24, 30));
        PrRect in = { b.x + 1, b.y + 1, b.w - 2, b.h - 2 };
        stage_picture_clip(s, in.x + in.w / 2, in.y + in.h / 2, in, fb);
        frame_rect(fb, b, 1, F_OFF_EDGE);
        for (int k = 0; k < 14; k++) /* the cut top right corner */
            pr_fill(fb, (PrRect){ b.x + b.w - 14 + k, b.y + k, 14 - k, 1 }, RGB(8, 12, 16));
        for (int k = 0; k < 14; k++)
            pr_fill(fb, (PrRect){ b.x + b.w - 14 + k, b.y + k, 1, 1 }, F_OFF_EDGE);
        cy += bh + 8;
    }
    if (s->tip_wrong[0]) /* the game's power penalty line, red */
        cy = wrap_centred(fb, bf, r.x + r.w / 2, w - 24, cy, 3, s->tip_wrong, RGB(232, 84, 72), 0) + 4;
    if (s->tip_damage[0]) {
        int dw = pr_font_width(bf, s->tip_damage), vw = pr_font_width(bf, s->tip_dmg_val);
        int dx = r.x + (r.w - dw - vw - 4) / 2;
        pr_font_draw(fb, bf, dx, cy, s->tip_damage, RGB(255, 255, 255), all);
        text_bold(fb, bf, dx + dw + 4, cy, s->tip_dmg_val, RGB(255, 255, 49));
        cy += bf->height + 4;
    }
    if (s->tip_self[0]) {
        int dw = pr_font_width(bf, s->tip_self), vw = pr_font_width(bf, s->tip_self_val);
        int dx = r.x + (r.w - dw - vw - 4) / 2;
        pr_font_draw(fb, bf, dx, cy, s->tip_self, RGB(255, 255, 255), all);
        text_bold(fb, bf, dx + dw + 4, cy, s->tip_self_val, RGB(255, 255, 49));
    }
    return r;
}

PrRect pr_camp_weapon_panel(const PrCampScreen *s, PrFrame *fb, const PrFont *tf, const PrFont *bf, int x, int y, const char *tip)
{
    return weapon_panel(s, fb, tf, bf, x, y, tip);
}

PrRect pr_camp_status_panel(const PrUnitStatus *s, PrFrame *fb, const PrFont *tf, const PrFont *bf, int x, int y, int w)
{
    if (!s->name[0]) { /* one line in a small box */
        PrRect r = { x, y, pr_font_width(bf, s->head) + 24, bf->height + 16 };
        if (fb) {
            pr_fill(fb, r, S_PANEL);
            frame_rect(fb, r, 2, F_SEL_EDGE);
            pr_font_draw(fb, bf, r.x + 12, r.y + 8, s->head, RGB(255, 255, 255), r);
        }
        return r;
    }
    /* the window is drawn smaller than the game's 720 rows allow: the gaps shrink, then nothing else */
    const int rise = 5, band = tf->height + 8 + 2, lh = bf->height + (s->tight ? 1 : 2), gap = s->tight ? 3 : 6, th = s->tight ? 22 : 28;
    char ln[6][480];
    int top = split_lines(tf, s->name, w - 100, ln, 2) > 1 ? 72 : 58;
    int h = band + top;
    for (int k = 0; k < s->n; k++)
        h += gap + (s->row[k].title[0] ? th : 0) + split_lines(bf, s->row[k].text, w - 24, ln, 6) * lh + gap;
    h += gap;
    PrRect r = { x, y, w, h };
    if (!fb)
        return (PrRect){ r.x, r.y - rise, r.w, r.h + rise };
    PrRect all = { 0, 0, fb->width, fb->height };
    int cy = file_box(fb, r, tf, s->head, 1), iw = 0, ih = 0;
    GdImage im;
    if (s->unit_img >= 0) {
        iw = s->unit_w < 80 ? s->unit_w : 80, ih = s->unit_h < top - 4 ? s->unit_h : top - 4;
        blit_part(s->pack, s->unit_img, r.x + 48 - iw / 2, cy + (top - ih) / 2, s->unit_x + (s->unit_w - iw) / 2, s->unit_y + (s->unit_h - ih) / 2, iw, ih, fb);
    }
    { /* the name, at most two lines, and the move speed under it */
        int cx = r.x + 88 + (w - 96) / 2, nl = split_lines(tf, s->name, w - 100, ln, 2), ny = cy + (nl > 1 ? 2 : 10);
        for (int l = 0; l < nl; l++, ny += tf->height)
            text_bold(fb, tf, cx - pr_font_width(tf, ln[l]) / 2, ny, ln[l], RGB(255, 255, 255));
        if (s->move >= 0) {
            char num[8];
            snprintf(num, sizeof num, "%d", s->move);
            int lw = pr_font_width(bf, s->move_label), mw = 0, mh = bf->height;
            if (s->move_img >= 0) {
                gd_pack_image_at(s->pack, s->move_img, &im);
                mw = im.width, mh = im.height;
            }
            int nw = pr_font_width(bf, num), mx = cx - (lw + 5 + (mw > nw ? mw : nw)) / 2;
            pr_font_draw(fb, bf, mx, ny + 3, s->move_label, RGB(255, 255, 255), all);
            if (s->move_img >= 0)
                blit(s->pack, s->move_img, mx + lw + 5, ny + 3 + (bf->height - mh) / 2, fb);
            text_bold(fb, bf, mx + lw + 5 + (mw > nw ? (mw - nw) / 2 : 0), ny + (mw ? 1 : 3), num, RGB(255, 255, 255));
        }
    }
    cy += top - 2;
    for (int k = 0; k < s->n; k++) {
        pr_fill(fb, (PrRect){ r.x + 40, cy, w - 80, 1 }, F_OFF_EDGE);
        cy += gap;
        iw = ih = 0;
        if (s->row[k].img >= 0) {
            gd_pack_image_at(s->pack, s->row[k].img, &im);
            iw = im.width, ih = im.height;
        }
        int rh = s->row[k].title[0] ? th : 0; /* a line with no title: Status_Full */
        int tw = pr_font_width(tf, s->row[k].title) + 1, sx = r.x + (w - iw - 8 - tw) / 2;
        blit(s->pack, s->row[k].img, sx, cy + (th - 2 - ih) / 2, fb);
        text_bold(fb, tf, sx + iw + 8, cy + (th - 2 - tf->height) / 2, s->row[k].title, RGB(255, 255, 255));
        cy += rh;
        int nl = split_lines(bf, s->row[k].text, w - 24, ln, 6);
        for (int l = 0; l < nl; l++, cy += lh)
            pr_font_draw(fb, bf, r.x + (w - pr_font_width(bf, ln[l])) / 2, cy, ln[l], RGB(222, 228, 238), all);
        cy += gap;
    }
    return (PrRect){ r.x, r.y - rise, r.w, r.h + rise };
}

/* the stage picture (s->endboard: 320 x 240, 0x0821 transparent; the
   board before the battle in the preview, as it ended at Region Secured)
   with its drawn part's middle at (cx, cy) */
static void stage_picture(const PrCampScreen *s, int cx, int cy, PrFrame *fb)
{
    stage_picture_clip(s, cx, cy, (PrRect){ 0, 0, fb->width, fb->height }, fb);
}

static void stage_picture_clip(const PrCampScreen *s, int cx, int cy, PrRect clip, PrFrame *fb)
{
    if (!s->endboard)
        return;
    enum { EW = 320, EH = 240 };
    int W = fb->width, H = fb->height;
    int x0 = EW, x1 = -1, y0 = EH, y1 = -1;
    if (s->stage_x1 > 0) /* the loop: the first frame's box, so the board does not move */
        x0 = s->stage_x0, x1 = s->stage_x1, y0 = s->stage_y0, y1 = s->stage_y1;
    else
        for (int y = 0; y < EH; y++)
            for (int x = 0; x < EW; x++)
                if (s->endboard[y * EW + x] != 0x0821u) {
                    x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1;
                    y0 = y < y0 ? y : y0, y1 = y;
                }
    if (x1 < 0)
        return;
    int ox = cx - (x0 + x1) / 2, oy = cy - (y0 + y1) / 2;
    int fade = s->stage_anim ? s->stage_fade : 256;
    /* the frames may reach out of the first frame's box (a unit's idle
       frames): the whole picture, placed by that box */
    for (int y = 0; y < EH; y++)
        for (int x = 0; x < EW; x++) {
            uint16_t c = s->endboard[y * EW + x];
            int X = ox + x, Y = oy + y;
            if (c == 0x0821u || X < clip.x || Y < clip.y || X >= clip.x + clip.w || Y >= clip.y + clip.h || X >= W || Y >= H)
                continue;
            if (fade < 256) { /* the fade-in over what is under it */
                uint16_t u = fb->pixels[Y * W + X];
                int r = ((c >> 11) * fade + (u >> 11) * (256 - fade)) >> 8;
                int g = (((c >> 5) & 63) * fade + ((u >> 5) & 63) * (256 - fade)) >> 8;
                int bl = ((c & 31) * fade + (u & 31) * (256 - fade)) >> 8;
                c = (uint16_t)((r << 11) | (g << 5) | bl);
            }
            fb->pixels[Y * W + X] = c;
        }
}

void pr_camp_stage_only(const PrCampScreen *s, uint16_t bg, PrFrame *fb)
{
    for (int i = 0; i < fb->width * fb->height; i++)
        fb->pixels[i] = bg;
    PrCampScreen t = *s;
    t.stage_fade = 256;
    stage_picture(&t, pr_camp_stage_cx, pr_camp_stage_cy, fb);
    if (t.stage_x1 > 0)
        pr_camp_stage_mx = (t.stage_x0 + t.stage_x1) / 2, pr_camp_stage_my = (t.stage_y0 + t.stage_y1) / 2;
}

/* text split at spaces into lines of at most w pixels (up to max); the
   line count. out: max lines of 160 bytes */
static int split_lines(const PrFont *f, const char *text, int w, char out[][480], int max)
{
    int n = 0;
    while (*text && n < max) {
        const char *next;
        while (*text == ' ')
            text++;
        snprintf(out[n], 480, "%.*s", (int)pr_font_line(f, text, w, &next), text);
        pr_lang_cut(out[n++], 480);
        text = next;
    }
    return n;
}

static void preview_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                         PrFrame *fb)
{
    /* the game's layout (VM picture act_72944; tester 2026-12-01 notes on
       30D4CC72): the top bar; the CEO's portrait (larger) with the text box
       centred on it at its left (larger words); the mission's panel lower,
       near the middle (name in red, the threat line, BONUS OBJECTIVES,
       WARNING!), its frame open to the stage at the right; the hints at the
       screen's bottom. Mission Info: the selected line yellow, its tip in a
       small white popup over the stage. The stage picture: the board before
       the battle (the battle's own map and units; --preview-board) */
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    if (s->backdrop)
        memcpy(fb->pixels, s->backdrop, sizeof(uint16_t) * (size_t)(W * H));
    else
        pr_fill(fb, all, BACK);
    if (!have_big && !have_small)
        return;
    const PrFont *tf = have_big ? big : small, *sf = have_small ? small : big;
    const PrFont *lf = s->label ? s->label : tf; /* the bold font */
    const PrFont *mf = s->mid ? s->mid : tf;
    /* the CEO's words and the panel's lines one size up */
    const PrFont *xf = s->name15 ? s->name15 : lf;
    const uint16_t c_fill = RGB(8, 12, 16), c_edge = RGB(74, 93, 123), yel = RGB(255, 255, 49);
    top_bar(s, sf, fb);
    /* the CEO: the portrait at the right, the text box centred on it */
    int y0 = 44;
    if (s->ceo_text[0]) {
        GdImage pi = { 0 };
        if (s->ceo_img && s->pack)
            gd_pack_image_at(s->pack, s->ceo_img - 1, &pi);
        PrRect pf = { 0, y0, 0, 0 };
        if (pi.width) {
            pf = (PrRect){ 604 - pi.width - 4, y0, pi.width + 4, pi.height + 4 };
        }
        int lh = xf->height + 6; /* tester 2026-12-02: cramped */
        PrRect cb = { 36, 0, (pi.width ? pf.x : 604) - 36, 0 };
        int th = wrap(NULL, xf, (PrRect){ 0, 0, cb.w - 24, 4000 }, 0, s->ceo_text, 0, lh);
        cb.h = th + 18;
        int cy = pi.width ? pf.y + pf.h / 2 : y0 + cb.h / 2;
        cb.y = cy - cb.h / 2;
        pr_fill(fb, cb, c_fill);
        frame_rect(fb, cb, 2, c_edge);
        wrap(fb, xf, (PrRect){ cb.x + 12, cb.y, cb.w - 24, cb.h }, cb.y + 9, s->ceo_text, TEXT, lh);
        if (pi.width) {
            pr_fill(fb, pf, c_fill);
            frame_rect(fb, pf, 2, c_edge);
            blit(s->pack, s->ceo_img - 1, pf.x + 2, pf.y + 2, fb);
        }
        int b1 = pf.y + pf.h, b2 = cb.y + cb.h;
        y0 = b1 > b2 ? b1 : b2;
    }
    /* the mission's panel: lower, near the middle */
    int nobj = s->item[0].nline;
    /* the rules' labels in the 13 px bold */
    const PrFont *rlf = s->textb ? s->textb : sf;
    /* the objectives and the warning: one font each on every stage, a
       step smaller than before, wrapped, every line counted in the height
       (tester 2026-12-03: "bonus objectives text are being cut off ... a
       combination of reformatting within the text box making the text
       slightly smaller") */
    const PrFont *objf = lf;
    int obj_lines = 0;
    for (int k = 0; k < nobj; k++) {
        char tmp[3][480];
        int iw = 0;
        if (s->obj_icon[k] && s->pack) {
            GdImage oi;
            gd_pack_image_at(s->pack, s->obj_icon[k] - 1, &oi);
            iw = oi.width * (s->obj_worth[k] > 1 ? s->obj_worth[k] : 1) + 8;
        }
        obj_lines += split_lines(objf, s->item[0].line[k], 250 - 16 - iw, tmp, 3);
    }
    char wtmp[3][480];
    GdImage wi = { 0 }; /* the environment's icon at the left of its name */
    if (s->warn_icon && s->pack)
        gd_pack_image_at(s->pack, s->warn_icon - 1, &wi);
    int wiw = wi.width ? wi.width + 7 : 0;
    int warn_lines = s->warn[0] ? split_lines(mf, s->warn, 250 - 16 - wiw, wtmp, 3) : 0;
    int wih = wi.height > warn_lines * (mf->height + 3) ? wi.height : warn_lines * (mf->height + 3);
    int plain = !nobj && !s->warn[0]; /* the final battle: the name and its line, no more (VM video 2026-12-23 16:38:52) */
    int ph = plain ? 100 : 16 + mf->height + 10 + xf->height + 16 + rlf->height + 10 + obj_lines * (objf->height + 3) + nobj * 7 +
             (s->warn[0] ? 8 + rlf->height + 8 + wih : 0) + 16;
    int top = y0 + 16, bottom = H - 34;
    PrRect p = { 44, top + (bottom - top - ph) / 2, 250, ph };
    if (p.y < top)
        p.y = top;
    /* the stage's frame at the right: from the panel's right edge, narrower */
    PrRect st = { p.x + p.w - 2, p.y + 26, 596 - (p.x + p.w), p.h - 52 };
    if (st.h < 60) {
        st.y = p.y;
        st.h = p.h;
    }
    pr_fill(fb, st, c_fill);
    frame_rect(fb, st, 2, c_edge);
    pr_fill(fb, p, c_fill);
    frame_rect(fb, p, 2, c_edge);
    pr_fill(fb, (PrRect){ st.x, st.y + 2, 2, st.h - 4 }, c_fill); /* one shape: the panel open to the stage */
    stage_picture(s, st.x + st.w / 2 + 6, st.y + st.h / 2, fb); /* the board before the battle (VM picture act_72944) */
    pr_camp_stage_cx = st.x + st.w / 2 + 6, pr_camp_stage_cy = st.y + st.h / 2;
    int line_y[PR_CAMP_LINES + 2] = { 0 };
    int y = p.y + (plain ? (p.h - mf->height - 10 - xf->height) / 2 : 16);
    int tw = pr_font_width(mf, s->title) + 1;
    text_bold(fb, mf, p.x + (p.w - tw) / 2, y, s->title, RGB(232, 84, 72));
    y += mf->height + 10;
    const PrFont *hf = pr_font_width(xf, s->header) <= p.w - 16 ? xf : lf;
    tw = pr_font_width(hf, s->header);
    line_y[0] = y;
    pr_font_draw(fb, hf, p.x + (p.w - tw) / 2, y, s->header, s->info_sel == 1 ? yel : TEXT, all);
    if (s->threat_icon && s->pack) { /* blue for Defensive Shields, red for High Threat (14 game briefings) */
        GdImage ti;
        gd_pack_image_at(s->pack, s->threat_icon - 1, &ti);
        int ty = y + (hf->height - ti.height) / 2, gap = p.w - tw >= 2 * (ti.width + 7) + 8 ? 7 : 3;
        blit(s->pack, s->threat_icon - 1, p.x + (p.w - tw) / 2 - gap - ti.width, ty, fb);
        blit(s->pack, s->threat_icon - 1, p.x + (p.w + tw) / 2 + gap, ty, fb);
    }
    y += xf->height + 16;
    if (!plain)
        rule_label(fb, rlf, p.x + 14, y, p.w - 28, s->lbl_bonus, c_edge);
    y += rlf->height + 10;
    for (int k = 0; k < nobj; k++) {
        const char *ln = s->item[0].line[k];
        int iw = 0;
        GdImage im;
        if (s->obj_icon[k] && s->pack) {
            gd_pack_image_at(s->pack, s->obj_icon[k] - 1, &im);
            iw = im.width * (s->obj_worth[k] > 1 ? s->obj_worth[k] : 1) + 8;
        }
        /* one size on every stage, wrapped (see the height above) */
        const PrFont *of = objf;
        char ls[3][480];
        int nl = split_lines(of, ln, p.w - 16 - iw, ls, 3);
        int lw = pr_font_width(of, ls[0]), x = p.x + (p.w - lw - iw) / 2;
        for (int w = 0; iw && w < (s->obj_worth[k] > 1 ? s->obj_worth[k] : 1); w++) /* two stars: worth 2 */
            blit(s->pack, s->obj_icon[k] - 1, x + w * im.width, y + (of->height - im.height) / 2, fb);
        line_y[1 + k] = y;
        pr_font_draw(fb, of, x + iw, y, ls[0], s->info_sel == 2 + k ? yel : TEXT, p);
        for (int l = 1; l < nl; l++) {
            y += of->height + 3;
            int lw2 = pr_font_width(of, ls[l]);
            pr_font_draw(fb, of, p.x + (p.w - lw2) / 2, y, ls[l], s->info_sel == 2 + k ? yel : TEXT, p);
        }
        y += of->height + 10;
    }
    if (s->warn[0]) {
        y += 8;
        rule_label(fb, rlf, p.x + 14, y, p.w - 28, s->lbl_warning, c_edge);
        y += rlf->height + 10;
        /* one size on every stage, wrapped (see the height above) */
        const PrFont *wf = mf;
        y -= 2;
        line_y[1 + nobj] = y;
        uint16_t wc = s->info_sel == 2 + nobj ? RGB(255, 255, 255) : RGB(247, 247, 74);
        int wmax = 0;
        for (int l = 0; l < warn_lines; l++) {
            int twl = pr_font_width(wf, wtmp[l]);
            wmax = twl > wmax ? twl : wmax;
        }
        int wx = p.x + (p.w - wmax - wiw) / 2;
        if (wiw)
            blit(s->pack, s->warn_icon - 1, wx, y + (wih - wi.height) / 2, fb);
        int wy = y + (wih - warn_lines * (wf->height + 3) + 3) / 2;
        for (int l = 0; l < warn_lines; l++)
            pr_font_draw(fb, wf, wx + wiw + (wmax - pr_font_width(wf, wtmp[l])) / 2, wy + l * (wf->height + 3), wtmp[l], wc, all);
    }
    /* the hints at the screen's bottom */
    pr_hint_line(fb, tf, W / 2, H - 16, s->hint, TEXT, 1);
    /* Mission Info: the selected line's tip, beside it over the stage */
    if (s->info_sel >= 1 && s->info_sel <= 2 + nobj && s->tip[s->info_sel - 1][0])
        tip_popup(fb, mf, lf, p.x + p.w + 10, line_y[s->info_sel - 1] - 12, 250, s->tip[s->info_sel - 1]);
}

/* the game's island reward (PR_CAMP_STYLE_REWARD; VM picture act_72926):
   the map behind, darker; a panel with the title in a slanted tab and the
   subheading at its right, the corporation's office, the three rewards as
   cards (the selected one's edge gold); the selected one's name under the
   cards (CLOSE MODEL: the game shows it on Info), the hint under the panel */
static void reward_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                        PrFrame *fb)
{
    /* the game's Perfect Island (VM pictures act_73336, act_73337; tester
       2026-12-02: "the file style", more readable text): the title in the
       22 px font on the steel tab, the subheading in the 13 px font, the
       office; first the CEO's line with its portrait and A Continue, then
       the three cards (white "+2" and bolt), "A Select Reward  L1 Info" */
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    if (s->backdrop)
        memcpy(fb->pixels, s->backdrop, sizeof(uint16_t) * (size_t)(W * H));
    else
        pr_fill(fb, all, BACK);
    int ow = 416, oh = 150;
    GdImage office = { 0 };
    if (s->art[0] && s->pack) {
        gd_pack_image_at(s->pack, s->art[0] - 1, &office);
        ow = office.width;
        oh = office.height < 190 ? office.height : 190; /* tester 2026-12-02: bigger (the converter's 0.72) */
    }
    else
        oh = 0; /* no office (the pod screen): the title band, then the cards */
    const PrFont *tf = have_big ? big : small, *sf = have_small ? small : big;
    const PrFont *hf = s->btn ? s->btn : tf, *xf = s->text ? s->text : sf, *mf = s->mid ? s->mid : tf;
    int n = s->n < 3 ? s->n : 3;
    /* the cards:
       each its picture's shape with a double edge (the weapon wide, the
       pilot's portrait square); the grid power in a card of the weapon's
       shape, thinner than square */
    PrRect card[3];
    int gw = 0, gh = 0, cmax = 0;
    for (int i = 0; i < n; i++) {
        card[i] = (PrRect){ 0, 0, 0, 0 };
        if (s->item[i].line[1][0] || !s->item[i].image1 || !s->pack)
            continue;
        GdImage im;
        gd_pack_image_at(s->pack, s->item[i].image1 - 1, &im);
        int iw = im.width < 136 ? im.width : 136, ih = im.height < 120 ? im.height : 120; /* the converter's reward/ copies */
        card[i].w = iw + 20, card[i].h = ih + 20; /* tester 2026-12-02: bigger cards (was + 8) */
        if (iw > ih + 8 && !gw)
            gw = card[i].w, gh = card[i].h;
    }
    if (!gw)
        gw = 124, gh = 84;
    for (int i = 0; i < n; i++) {
        if (!card[i].w)
            card[i].w = gw, card[i].h = gh;
        cmax = card[i].h > cmax ? card[i].h : cmax;
    }
    int th = hf->height + 10;
    int popup = s->popup && s->ceo_line[0];
    /* the CEO step's lower part: thin, its middle on the portrait's middle */
    GdImage ci = { 0 };
    if (s->art[1] && s->pack)
        gd_pack_image_at(s->pack, s->art[1] - 1, &ci);
    /* the words: the text font when they fit two lines, else the label
       font (the part stays thinner than the portrait, as the game's) */
    int text_w = ow + 8 - (ci.width ? ci.width - 30 + 15 : 0) - 24;
    /* tester 2026-12-02 ("everything besides the A continue box bigger"):
       the 17 px font when the line fits three lines, else the 14 px, else the text font */
    const PrFont *cf = xf;
    if (s->mid && wrap(NULL, s->mid, (PrRect){ 0, 0, text_w, 4000 }, 0, s->ceo_line, 0, s->mid->height + 5) <= 3 * (s->mid->height + 5))
        cf = s->mid;
    else if (s->name15 && wrap(NULL, s->name15, (PrRect){ 0, 0, text_w, 4000 }, 0, s->ceo_line, 0, s->name15->height + 5) <= 3 * (s->name15->height + 5))
        cf = s->name15;
    int ceo_lh = cf->height + 5; /* as wrap_centred */
    int ceo_h = wrap(NULL, cf, (PrRect){ 0, 0, text_w, 4000 }, 0, s->ceo_line, 0, ceo_lh) + 14;
    if (ceo_h < 64)
        ceo_h = 64;
    int cards_h = cmax + 28;
    int low = popup ? ceo_h : cards_h;
    /* the panel lower and centred: placed by the cards
       step's height (the larger), the same top for both steps */
    int ph_cards = th + oh + 2 + cards_h + 2, below = 40;
    int top = 40 + (H - 40 - ph_cards - below) / 2 + 12;
    PrRect p = { (W - ow - 8) / 2, top, ow + 8, th + oh + 2 + low + 2 };
    pr_fill(fb, p, RGB(12, 16, 26));
    frame_rect(fb, p, 2, F_OFF_EDGE);
    /* the band behind the title, the file style's tab rising over it */
    pr_fill(fb, (PrRect){ p.x + 2, p.y + 2, p.w - 4, th - 2 }, RGB(30, 38, 56));
    if (have_big || have_small) {
        int tw = file_tab(fb, p.x, p.w, p.y, th, hf, s->title, F_OFF_EDGE, p.w / 2);
        const PrFont *sf2 = s->mid && pr_font_width(s->mid, s->header) < p.w - tw - 16 ? s->mid : xf; /* bigger */
        int hw = pr_font_width(sf2, s->header);
        int hx = p.x + (pr_lang_rtl() ? 0 : tw) + (p.w - tw - hw) / 2;
        pr_font_draw(fb, sf2, hx, pr_text_y_centred(sf2, p.y + th / 2 + 3), s->header, RGB(235, 238, 245), all);
    }
    int oy = p.y + th;
    if (s->art[0])
        blit_part(s->pack, s->art[0] - 1, p.x + 4, oy, 0, (office.height - oh) / 2, ow, oh, fb);
    pr_fill(fb, (PrRect){ p.x + 2, oy + oh, p.w - 4, 2 }, F_OFF_EDGE);
    int ly = oy + oh + 2; /* the lower part's top */
    if (popup) {
        /* the portrait over the panel's left edge, its middle on the lower
           part's middle; the words beside it; CONTINUE hanging under the
           panel's right end */
        int px = p.x - 30, pw = 0, mid = ly + low / 2;
        if (ci.width) {
            int py = mid - ci.height / 2;
            pr_fill(fb, (PrRect){ px - 3, py - 3, ci.width + 6, ci.height + 6 }, RGB(12, 16, 26));
            double_edge(fb, (PrRect){ px - 3, py - 3, ci.width + 6, ci.height + 6 }, F_OFF_EDGE);
            blit(s->pack, s->art[1] - 1, px, py, fb);
            pw = ci.width + 3;
        }
        int tx = px + pw + 12, tw2 = p.x + p.w - 12 - tx;
        int tl = wrap(NULL, cf, (PrRect){ 0, 0, tw2, 4000 }, 0, s->ceo_line, 0, ceo_lh);
        wrap_centred(fb, cf, tx + tw2 / 2, tw2, mid - tl / 2, 4, s->ceo_line, RGB(255, 255, 255), 0);
        int cw = pr_font_width(mf, s->lbl_continue) + 74, chh = mf->height + 12;
        cont_tab(fb, (PrRect){ p.x + p.w - cw, p.y + p.h, cw, chh }, mf, s->lbl_continue);
        return;
    }
    int gap = 22, sum = 0;
    for (int i = 0; i < n; i++)
        sum += card[i].w;
    int x = p.x + (p.w - sum - (n - 1) * gap) / 2;
    PrRect sel = { 0, 0, 0, 0 };
    for (int i = 0; i < n; i++) {
        PrRect b = { x, ly + (low - card[i].h) / 2, card[i].w, card[i].h };
        x += card[i].w + gap;
        int on = i == s->cursor;
        pr_fill(fb, b, on ? RGB(33, 28, 16) : RGB(8, 12, 16));
        if (on)
            sel = b;
        if (s->item[i].line[1][0]) { /* grid power: "+2" and the bolt, white */
            const PrFont *vf = hf;
            int vw = pr_font_width(vf, s->item[i].line[1]), bw2 = 0;
            GdImage im;
            if (s->item[i].image1 && s->pack) {
                gd_pack_image_at(s->pack, s->item[i].image1 - 1, &im);
                bw2 = im.width + 4;
            }
            int vx = b.x + (b.w - vw - bw2) / 2;
            text_bold(fb, vf, vx, pr_text_y_centred(vf, b.y + b.h / 2), s->item[i].line[1], RGB(255, 255, 255));
            if (bw2)
                blit_tint(s->pack, s->item[i].image1 - 1, vx + vw + 4, b.y + (b.h - im.height) / 2, 255, 255, 255, fb);
        } else if (s->item[i].image1 && s->pack) {
            GdImage im;
            gd_pack_image_at(s->pack, s->item[i].image1 - 1, &im);
            int iw = im.width < b.w - 8 ? im.width : b.w - 8, ih = im.height < b.h - 8 ? im.height : b.h - 8;
            blit_part_clip(s->pack, s->item[i].image1 - 1, b.x + (b.w - iw) / 2, b.y + (b.h - ih) / 2, (im.width - iw) / 2,
                           (im.height - ih) / 2, iw, ih, b, fb);
        }
        if (s->item[i].is_new && (have_big || have_small)) { /* a pilot that the hangar does not have yet: a tab in the card's corner */
            int nw = pr_font_width(xf, pr_word("NEW")) + 10, nh = xf->height + 4;
            for (int r = 0; r < nh; r++) /* its right side slants, as the file tabs */
                pr_fill(fb, (PrRect){ b.x + 3, b.y + 3 + r, nw + 5 - r * 6 / nh, 1 }, RGB(74, 93, 123));
            text_bold(fb, xf, b.x + 8, b.y + 5, pr_word("NEW"), RGB(255, 214, 82));
        }
        double_edge(fb, b, on ? F_SEL_EDGE : F_OFF_EDGE);
    }
    if (have_big || have_small)
        pr_hint_line(fb, mf, W / 2, p.y + p.h + 22, s->hint, RGB(255, 255, 255), 1);
    if (s->show_info && sel.w > 0 && s->cursor >= 0 && s->cursor < n) { /* L1 held: the card's name and text */
        char tip[900];
        snprintf(tip, sizeof tip, "%s\n%s", s->item[s->cursor].line[0], s->item[s->cursor].detail);
        int tw2 = 240, tx = sel.x + sel.w + 10;
        if (tx + tw2 > W - 6)
            tx = sel.x - 10 - tw2;
        if (s->item[s->cursor].wid[0]) /* a weapon: the game's panel */
            weapon_panel(s, fb, mf, xf, sel.x + sel.w + 10 + 236 > W - 6 ? sel.x - 10 - 236 : sel.x + sel.w + 10, sel.y - 60, tip);
        else
            tip_popup(fb, mf, xf, tx, sel.y - 40, tw2, tip);
    }
}

/* the game's shop (PR_CAMP_STYLE_SHOP; VM picture act_72928): over the
   darker map, the ACQUIRE panel: a slanted title tab and the line at its
   right, the Weapons and Supplies sections, each item a card with its cost
   (a red star and the number) at the top; the selected card's edge gold;
   its name and text under the panel. Open: the DONATE panel (no selling in
   our rules yet) */
/* a shop panel in the file style: the title in the 22 px font on a steel
   tab, the line at its right in the 13 px font (white star after it) */
static int shop_panel(const PrCampScreen *s, PrFrame *fb, PrRect p, const PrFont *hf, const PrFont *xf, const char *title,
                      const char *line)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    int th = hf->height + 8;
    pr_fill(fb, p, RGB(12, 16, 26));
    frame_rect(fb, p, 2, F_OFF_EDGE);
    pr_fill(fb, (PrRect){ p.x + 2, p.y + 2, p.w - 4, th - 2 }, RGB(30, 38, 56));
    /* the file style's tab */
    int tab = file_tab(fb, p.x, p.w, p.y, th, hf, title, F_OFF_EDGE, p.w / 2);
    int lx = pr_lang_rtl() ? p.x + p.w - tab - 10 - (s->icon_hp ? 24 : 0) - pr_font_width(xf, line) : p.x + tab + 10;
    pr_font_draw(fb, xf, lx, pr_text_y_centred(xf, p.y + th / 2 + 3), line, RGB(235, 238, 245), all);
    if (s->icon_hp && s->pack) {
        GdImage st;
        gd_pack_image_at(s->pack, s->icon_hp - 1, &st);
        blit_flat(s->pack, s->icon_hp - 1, lx + pr_font_width(xf, line) + 6, p.y + (th - st.height) / 2, 0, 0, 64, 64,
                  RGB(255, 255, 255), all, fb);
    }
    pr_fill(fb, (PrRect){ p.x + 2, p.y + th, p.w - 4, 1 }, F_OFF_EDGE);
    return p.y + th;
}

/* a section's label: a small tab hanging from the line at y, centred on cx */
static void shop_label(PrFrame *fb, const PrFont *f, int cx, int y, const char *t)
{
    int w = pr_font_width(f, t) + 24, h = f->height + 4;
    for (int r = 0; r < h; r++) { /* both sides slant inwards downwards */
        int in = r * 6 / h;
        pr_fill(fb, (PrRect){ cx - w / 2 + in, y + r, w - 2 * in, 1 }, RGB(74, 93, 123));
    }
    text_bold(fb, f, cx - pr_font_width(f, t) / 2, y + 2, t, RGB(255, 255, 255));
}

/* one shop card: the cost row (a star, white or red when too dear), the
   picture or a "+1" with the white bolt, a yellow caption */
static void shop_card(const PrCampScreen *s, PrFrame *fb, PrRect b, int i, int on, const PrFont *nf, const PrFont *sf,
                      const PrFont *hf)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    int empty = !s->item[i].tag[0];
    pr_fill(fb, b, on ? RGB(33, 28, 16) : RGB(8, 12, 16));
    frame_rect(fb, b, 2, on ? F_SEL_EDGE : empty ? RGB(40, 50, 68) : F_OFF_EDGE);
    int rh = nf->height + 4;
    if (!empty) /* the cost's strip: gold on the selected card (shp_9863) */
        pr_fill(fb, (PrRect){ b.x + 2, b.y + 2, b.w - 4, rh }, on ? RGB(107, 97, 66) : RGB(24, 28, 41));
    pr_fill(fb, (PrRect){ b.x + 2, b.y + rh + 2, b.w - 4, 1 }, empty ? RGB(40, 50, 68) : F_OFF_EDGE);
    if (empty)
        return;
    /* DONATE's cards pay reputation: never too dear */
    int cost = atoi(s->item[i].tag), dear = i < 6 && (s->item[i].dim || cost > s->money);
    uint16_t cc = dear ? RGB(232, 72, 64) : RGB(255, 255, 255);
    int cw = pr_font_width(nf, s->item[i].tag), sw = 0;
    GdImage st;
    if (s->icon_hp && s->pack) {
        gd_pack_image_at(s->pack, s->icon_hp - 1, &st);
        sw = st.width + 3;
    }
    int cx = b.x + (b.w - cw - sw) / 2;
    if (sw)
        blit_flat(s->pack, s->icon_hp - 1, cx, b.y + 2 + (rh - st.height) / 2, 0, 0, 64, 64, cc, all, fb);
    text_bold(fb, nf, cx + sw, pr_text_y_centred(nf, b.y + 2 + rh / 2), s->item[i].tag, cc);
    PrRect pic = { b.x + 2, b.y + rh + 3, b.w - 4, b.h - rh - 5 };
    const char *cap = s->item[i].line[1];
    int yellow = cap[0] && cap[0] != '+';
    if (cap[0] == '+') { /* grid power: "+1" and the bolt, white */
        int vw = pr_font_width(hf, cap), bw2 = 0;
        GdImage im;
        if (s->item[i].image1 && s->pack) {
            gd_pack_image_at(s->pack, s->item[i].image1 - 1, &im);
            bw2 = im.width + 3;
        }
        int vx = pic.x + (pic.w - vw - bw2) / 2;
        if (s->shop_def[0]) { /* a full grid: it raises the defense instead (shop_continue: a yellow line at the foot) */
            int lw = pr_font_width(sf, s->shop_def);
            pr_fill(fb, (PrRect){ b.x + 2, b.y + b.h - sf->height - 4, b.w - 4, sf->height + 2 }, RGB(20, 26, 40));
            pr_font_draw(fb, sf, b.x + (b.w - lw) / 2, b.y + b.h - sf->height - 3, s->shop_def, RGB(255, 255, 49), b);
            pic.h -= sf->height + 2;
        }
        text_bold(fb, hf, vx, pr_text_y_centred(hf, pic.y + pic.h / 2), cap, RGB(255, 255, 255));
        if (bw2)
            blit_tint(s->pack, s->item[i].image1 - 1, vx + vw + 3, pic.y + (pic.h - im.height) / 2, 255, 255, 255, fb);
        return;
    }
    int capt = yellow ? sf->height + 1 : 0;
    if (s->item[i].image1 && s->pack) {
        GdImage im;
        gd_pack_image_at(s->pack, s->item[i].image1 - 1, &im);
        int iw = im.width < pic.w ? im.width : pic.w, ih = im.height < pic.h - capt ? im.height : pic.h - capt;
        blit_part_clip(s->pack, s->item[i].image1 - 1, pic.x + (pic.w - iw) / 2, pic.y + (pic.h - capt - ih) / 2,
                       (im.width - iw) / 2, (im.height - ih) / 2, iw, ih, b, fb);
    }
    if (yellow) { /* "Equipped" */
        int lw = pr_font_width(sf, cap);
        pr_fill(fb, (PrRect){ b.x + 2, b.y + b.h - capt - 3, b.w - 4, capt + 1 }, RGB(20, 26, 40));
        pr_font_draw(fb, sf, b.x + (b.w - lw) / 2, b.y + b.h - capt - 2, cap, RGB(255, 255, 49), b);
    }
}

/* the shop's card k of a row of n starting at x0 (cards cw wide, gap g) */

int pr_camp_shop_row(const PrCampScreen *s, int i, int *col)
{
    if (i < 6) {
        *col = i;
        return 0;
    }
    if (i < 6 + s->don_w) {
        *col = i - 6;
        return 1;
    }
    *col = i - 6 - s->don_w;
    return 2;
}

static void shop_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                      PrFrame *fb)
{
    /* the game's shop (VM picture act_73706; tester 2026-12-02): ACQUIRE
       (Weapons, Supplies) over DONATE (Weapons, Pilots), both in the file
       style; square cards; the costs' stars white (red when too dear, as
       the game's); the core's picture; "+1" and the bolt white; L1 held:
       the card's popup; larger text */
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    if (s->backdrop)
        memcpy(fb->pixels, s->backdrop, sizeof(uint16_t) * (size_t)(W * H));
    else
        pr_fill(fb, all, BACK);
    if (!have_big && !have_small)
        return;
    const PrFont *tf = have_big ? big : small, *sf = have_small ? small : big;
    const PrFont *hf = s->btn ? s->btn : tf, *xf = s->text ? s->text : sf, *lf = s->label ? s->label : sf;
    const PrFont *mf = s->mid ? s->mid : tf;
    PrRect sel = { 0, 0, 0, 0 };
    /* ACQUIRE */
    PrRect p = { 22, 40, 596, 0 }; /* wider */
    int th = hf->height + 8;
    p.h = th + lf->height + 4 + 10 + SHOP_CH + 12;
    const PrFont *xlf = s->textl ? s->textl : xf; /* the lines by the tabs one step larger */
    int y = shop_panel(s, fb, p, hf, xlf, s->title, s->header);
    int split = s->shop_split > 0 && s->shop_split < 6 ? s->shop_split : 4;
    int wsec = split * SHOP_CW + (split - 1) * SHOP_G + 40, ssec = (6 - split) * SHOP_CW + (6 - split - 1) * SHOP_G + 40;
    int divx = p.x + p.w * wsec / (wsec + ssec);
    pr_fill(fb, (PrRect){ divx, y + 1, 2, p.y + p.h - y - 3 }, F_OFF_EDGE);
    shop_label(fb, lf, (p.x + divx) / 2, y + 1, s->lbl_bonus);
    shop_label(fb, lf, (divx + p.x + p.w) / 2, y + 1, s->lbl_warning);
    int cy = y + lf->height + 4 + 10;
    for (int i = 0; i < 6 && i < s->n; i++) {
        int sec = i >= split, k = sec ? i - split : i, cnt = sec ? 6 - split : split;
        int x0 = sec ? divx : p.x, w = sec ? p.x + p.w - divx : divx - p.x;
        int x = x0 + (w - (cnt * SHOP_CW + (cnt - 1) * SHOP_G)) / 2 + k * (SHOP_CW + SHOP_G);
        PrRect b = { x, cy, SHOP_CW, SHOP_CH };
        int on = i == s->cursor;
        shop_card(s, fb, b, i, on, lf, sf, mf);
        if (on)
            sel = b;
    }
    /* DONATE: two rows of six, arrows when there are more */
    if (s->lbl_donate[0]) {
        PrRect d = { p.x, p.y + p.h + 12, p.w, 0 };
        int rowh = lf->height + 4 + 8 + SHOP_CH + 10;
        d.h = th + 2 * rowh + 4;
        int dy = shop_panel(s, fb, d, hf, xlf, s->lbl_donate, s->lbl_donate_hdr);
        for (int r = 0; r < 2; r++) {
            int ry = dy + r * rowh;
            if (r)
                pr_fill(fb, (PrRect){ d.x + 2, ry, d.w - 4, 1 }, F_OFF_EDGE);
            shop_label(fb, lf, d.x + d.w / 2, ry + 1, r ? s->lbl_pilots : s->lbl_bonus);
            int base = 6 + (r ? s->don_w : 0), cnt = r ? s->don_p : s->don_w;
            int ccol = -1;
            if (s->cursor >= base && s->cursor < base + cnt)
                ccol = s->cursor - base;
            int first = ccol >= 0 ? ccol / 6 * 6 : 0;
            int x0 = d.x + (d.w - (6 * SHOP_CW + 5 * SHOP_G)) / 2, by = ry + lf->height + 4 + 8;
            for (int c = 0; c < 6; c++) {
                PrRect b = { x0 + c * (SHOP_CW + SHOP_G), by, SHOP_CW, SHOP_CH };
                int i = base + first + c;
                if (first + c < cnt) {
                    shop_card(s, fb, b, i, i == s->cursor, lf, sf, mf);
                    if (i == s->cursor)
                        sel = b;
                } else { /* an empty place */
                    pr_fill(fb, b, RGB(8, 12, 16));
                    frame_rect(fb, b, 2, RGB(40, 50, 68));
                }
            }
            for (int side = 0; side < 2; side++) { /* the arrows: lit when there is more that way */
                int more = side ? first + 6 < cnt : first > 0;
                int ax = side ? x0 + 6 * SHOP_CW + 5 * SHOP_G + 14 : x0 - 14, ay = by + SHOP_CH / 2;
                for (int r = -11; r <= 11; r++) { /* a triangle, its point outwards: filled when there is more, else its edge only (shp_9863) */
                    int span = 12 - (r < 0 ? -r : r);
                    pr_fill(fb, (PrRect){ side ? ax : ax - span, ay + r, span, 1 }, more ? RGB(107, 134, 173) : F_OFF_EDGE);
                    if (!more && span > 3 && r > -10 && r < 10)
                        pr_fill(fb, (PrRect){ side ? ax + 1 : ax - span + 2, ay + r, span - 3, 1 }, RGB(8, 12, 16));
                }
            }
        }
    }
    pr_hint_line(fb, lf, W / 2, H - 16, s->cursor >= 6 && s->warn[0] ? s->warn : s->hint, RGB(255, 255, 255), 1); /* smaller */
    if (s->show_info && sel.w > 0 && s->cursor >= 0 && s->cursor < s->n && s->item[s->cursor].tag[0]) {
        char tip[900];
        snprintf(tip, sizeof tip, "%s\n%s", s->item[s->cursor].line[0], s->item[s->cursor].detail);
        int tw2 = 250, tx = sel.x + sel.w + 10;
        if (tx + tw2 > W - 6)
            tx = sel.x - 10 - tw2;
        if (s->item[s->cursor].wid[0]) /* a weapon: the game's panel */
            weapon_panel(s, fb, mf, xf, sel.x + sel.w + 10 + 236 > W - 6 ? sel.x - 10 - 236 : sel.x + sel.w + 10, sel.y - 60, tip);
        else
            tip_popup(fb, mf, xf, tx, sel.y - 20, tw2, tip);
    }
}

/* ---- the mech upgrade screen (PR_CAMP_STYLE_UPGRADE). The game's
   controller layout (tester 2026-12-02; VM picture upg_37147, the bot's
   controller mode) moved to 640 x 480: the header (L2 and the previous
   mech, the shown mech over its name, the next mech and R2), then REACTOR
   (Y Upgrade, R1 Undo under it), PILOT, STATS over the two weapons (the
   class at the weapons' top right); STORAGE only while choosing; Close at
   the right; the hints under the file. Colours measured in the picture:
   a box: fill (8,12,16), a double edge (74,93,123); the selected box:
   fill (33,28,16), a beige edge; the reactor column (24,28,41). */
#define UPG_X0 24   /* the file: 24 to 520 */
#define UPG_X1 520
#define UPG_TOP 94  /* the columns' top (the tabs) */
#define UPG_BOT 413
#define UPG_RX 24   /* REACTOR 24 to 120 */
#define UPG_PX 130  /* PILOT 130 to 266 */
#define UPG_SX 266  /* STATS (94 to 190) and the weapons (190 to 413): 266 to 520 */
#define UPG_WY 190
#define UPG_FILL RGB(8, 12, 16)
#define UPG_SEL_FILL RGB(33, 28, 16)
#define UPG_COL RGB(24, 28, 41)
#define UPG_DIM RGB(123, 125, 123)

static PrRect upg_mech_box(int sel, int m)
{
    int prev = (sel + 2) % 3;
    if (m == sel)
        return (PrRect){ UPG_X0 + 70, 42, 58, 54 };
    return m == prev ? (PrRect){ UPG_X0, 56, 62, 34 } : (PrRect){ UPG_X1 - 62, 56, 62, 34 };
}

int pr_camp_upg_spot(const PrCampScreen *s, int k, PrRect *r)
{
    const PrCampUpg *u = &s->upg;
    if (k >= UPG_MECH && k < UPG_MECH + 3) { /* L2 / R2, not the D-pad */
        *r = upg_mech_box(u->mech, k - UPG_MECH);
        return 0;
    }
    if (k == UPG_PILOT) { /* the portrait's box: change the pilot */
        *r = (PrRect){ UPG_PX + 22, UPG_TOP + 40, 92, 104 };
        return 1;
    }
    if (k >= UPG_SKILL && k < UPG_SKILL + 3) {
        *r = (PrRect){ UPG_PX + 10, UPG_TOP + 186 + (k - UPG_SKILL) * 36, 116, 26 };
        return u->pilot[0] != 0 && u->portrait != 0 && (k > UPG_SKILL || u->skill[0][0]);
    }
    if (k == UPG_INSTALL) { /* Y; not a D-pad place */
        *r = (PrRect){ UPG_RX + 2, UPG_BOT - 64, 94, 31 };
        return 0;
    }
    if (k == UPG_UNDO) { /* R1 */
        *r = (PrRect){ UPG_RX + 2, UPG_BOT - 32, 94, 31 };
        return 0;
    }
    if (k == UPG_HEALTH || k == UPG_MOVE) {
        *r = (PrRect){ UPG_SX + (k == UPG_HEALTH ? 16 : 143), UPG_TOP + 46, 96, 24 };
        return 1;
    }
    if (k >= UPG_WEAPON && k < UPG_WEAPON + 8) {
        int w = (k - UPG_WEAPON) / 4, part = (k - UPG_WEAPON) % 4, x = UPG_SX + 16 + w * 127;
        const PrUpgWeapon *pw = &u->w[w];
        if (part == 0) {
            *r = (PrRect){ x, UPG_WY + 24, 96, 96 };
            return 1;
        }
        if (part == 1) {
            *r = (PrRect){ x + 18, UPG_WY + 124, 60, 12 };
            return pw->image && pw->power_size > 0;
        }
        *r = (PrRect){ x, UPG_WY + 142 + (part - 2) * 38, 96, 24 };
        return pw->image && pw->up_size[part - 2] > 0;
    }
    if (k >= UPG_STORE && k < UPG_STORE + 3) { /* only while choosing */
        *r = (PrRect){ 547, UPG_TOP + 46 + (k - UPG_STORE) * 76, 72, 64 };
        return u->pick && (u->store_img[k - UPG_STORE] != 0 || u->store_name[k - UPG_STORE][0] != 0);
    }
    return 0; /* UPG_TEST: the Virtual Simulator is left out */
}

/* a section's tab: the word on a steel tab whose right side slants */
static void upg_tab(PrFrame *fb, const PrFont *f, int x, int bw, int y, const char *word, int sel) /* bw: its box's width (Arabic: at the right end) */
{
    int h = f->height + 4, w = pr_font_width(f, word) + 14, rtl = pr_lang_rtl();
    for (int r = 0; r < h; r++)
        pr_fill(fb, (PrRect){ rtl ? x + bw - w - (h - r) * 8 / h : x, y + r, w + (h - r) * 8 / h, 1 }, sel ? F_SEL_EDGE : F_OFF_EDGE);
    text_bold_edged(fb, f, rtl ? x + bw - w + 8 : x + 6, y + 2, word, RGB(255, 255, 255), 1);
}

/* the reactor slots: n flat ovals joined by a short bar, centred on cx,
   their middle on y; the first on lit (green) */
static void upg_ovals(PrFrame *fb, int cx, int y, int n, int on, int sel)
{
    int ow = 20, oh = 8, gap = 4, x = cx - (n * ow + (n - 1) * gap) / 2;
    uint16_t edge = sel ? F_SEL_EDGE : F_OFF_EDGE;
    for (int i = 0; i < n; i++) {
        int ox = x + i * (ow + gap), oy = y - oh / 2;
        uint16_t in = i < on ? RGB(49, 255, 49) : (sel ? UPG_SEL_FILL : UPG_FILL);
        /* a flat oval: rows inset at the ends */
        pr_fill(fb, (PrRect){ ox + 3, oy, ow - 6, 1 }, edge);
        pr_fill(fb, (PrRect){ ox + 1, oy + 1, 2, 1 }, edge);
        pr_fill(fb, (PrRect){ ox + ow - 3, oy + 1, 2, 1 }, edge);
        pr_fill(fb, (PrRect){ ox, oy + 2, 1, oh - 4 }, edge);
        pr_fill(fb, (PrRect){ ox + ow - 1, oy + 2, 1, oh - 4 }, edge);
        pr_fill(fb, (PrRect){ ox + 1, oy + oh - 2, 2, 1 }, edge);
        pr_fill(fb, (PrRect){ ox + ow - 3, oy + oh - 2, 2, 1 }, edge);
        pr_fill(fb, (PrRect){ ox + 3, oy + oh - 1, ow - 6, 1 }, edge);
        pr_fill(fb, (PrRect){ ox + 3, oy + 1, ow - 6, oh - 2 }, in);
        pr_fill(fb, (PrRect){ ox + 1, oy + 2, ow - 2, oh - 4 }, in);
        if (i + 1 < n) {
            pr_fill(fb, (PrRect){ ox + ow, y - 2, gap, 1 }, edge);
            pr_fill(fb, (PrRect){ ox + ow, y + 1, gap, 1 }, edge);
        }
    }
}

/* a box with the game's double edge (the selected one: tinted, beige) */
static void upg_frame(PrFrame *fb, PrRect r, int sel, uint16_t fill)
{
    pr_fill(fb, r, sel ? UPG_SEL_FILL : fill);
    if (sel) {
        frame_rect(fb, (PrRect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, 2, F_SEL_EDGE);
        return;
    }
    frame_rect(fb, r, 1, F_OFF_EDGE);
    frame_rect(fb, (PrRect){ r.x + 2, r.y + 2, r.w - 4, r.h - 4 }, 1, F_OFF_EDGE);
}

/* an upgrade's box: its name in the double-edged box, its ovals on the
   box's bottom edge */
/* the larger font when the text fits w, else the smaller one */
static const PrFont *fit_font(const PrFont *big, const PrFont *small, const char *t, int w)
{
    return small && pr_font_width(big, t) > w ? small : big;
}

static const PrFont *g_upg_small; /* upg_box's fallback (upg_draw sets it) */

static void upg_box(PrFrame *fb, const PrFont *f, PrRect r, const char *name, int size, int on, int sel)
{
    upg_frame(fb, r, sel, UPG_FILL);
    f = fit_font(f, g_upg_small, name, r.w - 8);
    int tw = pr_font_width(f, name);
    pr_font_draw(fb, f, r.x + (r.w - tw) / 2, pr_text_y_centred(f, r.y + r.h / 2 - (size > 0 ? 2 : 0)), name,
                 on >= size && size > 0 ? RGB(255, 255, 255) : sel ? RGB(200, 190, 150) : F_OFF_EDGE, r);
    if (size > 0)
        upg_ovals(fb, r.x + r.w / 2, r.y + r.h, size, on, sel);
}

static void upg_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small, PrFrame *fb)
{
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    const PrCampUpg *u = &s->upg;
    if (s->backdrop) { /* the map behind, darker (the game's) */
        for (int i = 0; i < W * H; i++) {
            uint16_t p = s->backdrop[i];
            fb->pixels[i] = (uint16_t)((p >> 2) & 0x39E7);
        }
    } else
        pr_fill(fb, all, RGB(10, 12, 18));
    if (!have_big && !have_small)
        return;
    const PrFont *tf = have_big ? big : small, *sf = have_small ? small : big;
    const PrFont *lf = s->label ? s->label : sf, *mf = s->mid ? s->mid : tf;
    const PrFont *nf15 = s->name15 ? s->name15 : lf;
    const PrFont *rf = s->text ? s->text : sf; /* the texts: 13 px */
    g_upg_small = sf;
    top_bar(s, sf, fb);
    const PrCampSquad *q = &s->squad[0];
    PrRect r;
    int mm = u->mech >= 0 && u->mech < 3 ? u->mech : 0;
    /* the header: the name's band (a slanted end), the previous / next
       mech in a box with L2 / R2, the shown mech over the band's start */
    {
        PrRect hb = { UPG_X0 + 66, 56, UPG_X1 - 66 - (UPG_X0 + 66) - 4, 34 };
        pr_fill(fb, hb, UPG_COL);
        frame_rect(fb, hb, 1, F_OFF_EDGE);
        const PrFont *hf = s->btn ? s->btn : tf; /* the 22 px font, as the game's large name */
        int nw = pr_font_width(hf, q->mech[mm].name), bx = hb.x + 66, bw = nw + 24;
        const int rtl = pr_lang_rtl(); /* Arabic: at the header's right end, its left end slants */
        for (int y = 0; y < hb.h; y++) { /* the name's band: lighter, its right end slants */
            int w = bw + (hb.h - y) * 2 / 3;
            pr_fill(fb, (PrRect){ rtl ? hb.x + hb.w - w : bx, hb.y + y, w, 1 }, F_OFF_EDGE);
        }
        text_bold_edged(fb, hf, rtl ? hb.x + hb.w - 12 - nw : bx + 12, pr_text_y_centred(hf, hb.y + hb.h / 2), q->mech[mm].name, RGB(255, 255, 255), 1);
        for (int side = 0; side < 2; side++) {
            int m = side ? (mm + 1) % 3 : (mm + 2) % 3;
            PrRect b = upg_mech_box(mm, m);
            pr_fill(fb, b, UPG_COL);
            frame_rect(fb, b, 1, F_OFF_EDGE);
            const char *g = side ? "R2" : "L2"; /* the mech change */
            int gw = pr_glyph_width(sf, g);
            pr_glyph_draw(fb, sf, side ? b.x + b.w - gw - 4 : b.x + 4, b.y + b.h / 2, g);
            if (s->pack)
                mech_centred(s, &q->mech[m], (PrRect){ side ? b.x + 2 : b.x + gw + 6, b.y + 1, b.w - gw - 8, b.h - 2 }, 0, fb);
        }
        if (s->pack)
            mech_centred(s, &q->mech[mm], upg_mech_box(mm, mm), 0, fb);
    }
    /* the columns */
    PrRect rc = { UPG_RX, UPG_TOP, 96, UPG_BOT - UPG_TOP };
    pr_fill(fb, rc, UPG_COL);
    frame_rect(fb, rc, 1, F_OFF_EDGE);
    PrRect pc = { UPG_PX, UPG_TOP, UPG_SX - UPG_PX, UPG_BOT - UPG_TOP };
    pr_fill(fb, pc, UPG_FILL);
    frame_rect(fb, pc, 1, F_OFF_EDGE);
    int stats_sel = u->spot == UPG_HEALTH || u->spot == UPG_MOVE;
    PrRect stc = { UPG_SX, UPG_TOP, UPG_X1 - UPG_SX, UPG_WY - UPG_TOP };
    PrRect wc = { UPG_SX, UPG_WY, UPG_X1 - UPG_SX, UPG_BOT - UPG_WY };
    pr_fill(fb, stc, UPG_FILL);
    pr_fill(fb, wc, UPG_FILL);
    frame_rect(fb, wc, 1, F_OFF_EDGE);
    frame_rect(fb, stc, stats_sel ? 2 : 1, stats_sel ? F_SEL_EDGE : F_OFF_EDGE);
    upg_tab(fb, lf, rc.x + 1, rc.w - 2, rc.y + 1, u->lbl_reactor, 0);
    upg_tab(fb, lf, pc.x + 1, pc.w - 2, pc.y + 1, u->lbl_pilot, 0);
    upg_tab(fb, lf, stc.x + 1, stc.w - 2, stc.y + 1, u->lbl_stats, stats_sel);
    /* REACTOR: a column of dashes, the free power lit from the bottom (a
       green pill); it flashes red when Y has no core to install or a slot
       needs more power than it holds (the game: no text) */
    {
        int cap = u->cap < 1 ? 1 : u->cap > 12 ? 12 : u->cap, cx = rc.x + rc.w / 2;
        int y0 = rc.y + lf->height + 18, y1 = UPG_BOT - 76, step = (y1 - y0) / (cap > 1 ? cap - 1 : 1);
        if (u->flash)
            frame_rect(fb, (PrRect){ rc.x + 1, rc.y + 1, rc.w - 2, UPG_BOT - 66 - rc.y }, 2, RGB(255, 60, 60));
        /* from the bottom: the power in use as hollow ovals (the game's
           pictures upg_23201, upg_12801), then the free power as green pills
           (the pilot's bonus yellow, as the game's bonus-powered pips: CLOSE
           MODEL), then dashes */
        int used = u->used < 0 ? 0 : u->used;
        if (used + u->power > cap)
            cap = used + u->power > 16 ? 16 : used + u->power, step = (y1 - y0) / (cap > 1 ? cap - 1 : 1);
        for (int i = 0; i < cap; i++) {
            int y = y1 - i * step;
            if (i < used) {
                frame_rect(fb, (PrRect){ cx - 10, y - 3, 20, 7 }, 1, F_OFF_EDGE);
                pr_fill(fb, (PrRect){ cx - 10, y - 3, 1, 1 }, UPG_COL);
                pr_fill(fb, (PrRect){ cx + 9, y - 3, 1, 1 }, UPG_COL);
                pr_fill(fb, (PrRect){ cx - 10, y + 3, 1, 1 }, UPG_COL);
                pr_fill(fb, (PrRect){ cx + 9, y + 3, 1, 1 }, UPG_COL);
            } else if (i < used + u->power) {
                int bonus = i >= used + u->power - u->bonus;
                pr_fill(fb, (PrRect){ cx - 10, y - 3, 20, 7 }, bonus ? RGB(255, 222, 33) : RGB(49, 255, 49));
                pr_fill(fb, (PrRect){ cx - 10, y - 3, 1, 1 }, UPG_COL);
                pr_fill(fb, (PrRect){ cx + 9, y - 3, 1, 1 }, UPG_COL);
                pr_fill(fb, (PrRect){ cx - 10, y + 3, 1, 1 }, UPG_COL);
                pr_fill(fb, (PrRect){ cx + 9, y + 3, 1, 1 }, UPG_COL);
            } else
                pr_fill(fb, (PrRect){ cx - 6, y - 1, 12, 2 }, F_OFF_EDGE);
        }
        /* X Upgrade, R2 Undo: rows under the dashes */
        for (int k = 0; k < 2; k++) {
            pr_camp_upg_spot(s, k ? UPG_UNDO : UPG_INSTALL, &r);
            pr_fill(fb, (PrRect){ rc.x, r.y - 1, rc.w, 1 }, F_OFF_EDGE);
            int ok = k ? 1 : u->cores > 0;
            const char *g = k ? "R1" : "X"; /* X: the game's Y Upgrade by place; R1 Undo (2026-12-03) */
            int gw = pr_glyph_width(sf, g);
            pr_glyph_draw(fb, sf, r.x + 6, r.y + r.h / 2, g);
            const char *bw = k ? u->lbl_undo : u->lbl_upgrade;
            const PrFont *ef = fit(lf, bw, rc.x + rc.w - 3 - (r.x + gw + 12));
            pr_font_draw(fb, ef, r.x + gw + 12, pr_text_y_centred(ef, r.y + r.h / 2), bw,
                         ok ? RGB(255, 255, 255) : UPG_DIM, all);
        }
    }
    /* PILOT: the name, the portrait (A: change the pilot), the level, the
       skills ("??" not learned yet). No pilot: "No Pilot", and "Pilot
       Available" in the portrait's box when storage holds one */
    {
        int cx = pc.x + pc.w / 2;
        const char *pn = u->pilot[0] ? u->pilot : pr_word("No Pilot");
        int nw = pr_font_width(nf15, pn) + 1;
        text_bold(fb, nf15, cx - nw / 2, UPG_TOP + 22, pn, RGB(255, 255, 255));
        pr_camp_upg_spot(s, UPG_PILOT, &r);
        int sel = u->spot == UPG_PILOT || u->pick == 3;
        if (u->portrait && s->pack) {
            GdImage pi;
            gd_pack_image_at(s->pack, u->portrait - 1, &pi);
            int pw = pi.width > r.w - 4 ? r.w - 4 : pi.width, ph = pi.height > r.h - 4 ? r.h - 4 : pi.height;
            pr_fill(fb, r, UPG_FILL);
            blit_part(s->pack, u->portrait - 1, r.x + (r.w - pw) / 2, r.y + (r.h - ph) / 2, (pi.width - pw) / 2, 0, pw, ph, fb);
            frame_rect(fb, r, sel ? 2 : 1, sel ? F_SEL_EDGE : F_OFF_EDGE);
        } else {
            pr_fill(fb, r, sel ? UPG_SEL_FILL : RGB(33, 32, 41));
            frame_rect(fb, r, sel ? 2 : 1, sel ? F_SEL_EDGE : F_OFF_EDGE);
            if (u->pilot_avail)
                wrap_centred(fb, lf, r.x + r.w / 2, r.w - 8, r.y + r.h / 2 - lf->height - 1, 2, u->lbl_pavail, RGB(255, 255, 49), 1);
        }
        if (u->portrait) {
            int lw = pr_font_width(rf, u->level);
            pr_font_draw(fb, rf, cx - lw / 2, r.y + r.h + 8, u->level, TEXT, all);
        }
        for (int k = 0; k < 3; k++)
            if (pr_camp_upg_spot(s, UPG_SKILL + k, &r) && (k > 0 || u->skill[0][0])) { /* a recruit has no ability: no box */
                int on = u->spot == UPG_SKILL + k, unknown = strcmp(u->skill[k], "??") == 0;
                if (k == 0 || unknown)
                    upg_frame(fb, r, on, UPG_FILL);
                else { /* a learned skill: the lighter plate */
                    pr_fill(fb, r, on ? UPG_SEL_FILL : F_OFF_BAND);
                    frame_rect(fb, r, on ? 2 : 1, on ? F_SEL_EDGE : F_OFF_BAND);
                }
                const PrFont *kf = fit_font(rf, sf, u->skill[k], r.w - 6);
                int tw = pr_font_width(kf, u->skill[k]);
                int dim = k == 0 && u->pilot_size > u->pilot_on; /* not powered: grey, as the upgrades */
                pr_font_draw(fb, kf, r.x + (r.w - tw) / 2, pr_text_y_centred(kf, r.y + r.h / 2 - (k == 0 && u->pilot_size ? 2 : 0)), u->skill[k],
                             dim ? UPG_DIM : RGB(255, 255, 255), r);
                if (k == 0 && u->pilot_size > 0) /* its power on the box's lower edge (VM picture upg_51649) */
                    upg_ovals(fb, r.x + r.w / 2, r.y + r.h, u->pilot_size, u->pilot_on, on);
            }
    }
    /* STATS: Health and Move with their upgrades */
    {
        char t[96];
        int y = UPG_TOP + 30;
        for (int k = 0; k < 2; k++) {
            int x0 = UPG_SX + (k ? 127 : 0), cw = 127;
            snprintf(t, sizeof t, "%s", pr_word(k ? "Move:" : "Health:"));
            const PrFont *ef = fit(rf, t, cw - 44);
            int tw = pr_font_width(ef, t), iw = 18;
            int tx = x0 + (cw - tw - 6 - iw) / 2;
            pr_font_draw(fb, ef, tx, pr_text_y_centred(ef, y + 6), t, TEXT, all);
            if (k)
                stat_move(s, fb, mf, tx + tw + 6, y - 6, q->mech[mm].move);
            else
                stat_health(fb, mf, tx + tw + 6, y + 2, q->mech[mm].hp);
        }
        pr_fill(fb, (PrRect){ UPG_SX + 127, UPG_TOP + 14, 1, UPG_WY - UPG_TOP - 24 }, F_OFF_EDGE);
    }
    pr_camp_upg_spot(s, UPG_HEALTH, &r);
    upg_box(fb, rf, r, u->lbl_health, 1, u->health_on, u->spot == UPG_HEALTH);
    pr_camp_upg_spot(s, UPG_MOVE, &r);
    upg_box(fb, rf, r, u->lbl_move, 1, u->move_on, u->spot == UPG_MOVE);
    /* the weapons: the class at the top right, a card each (name, picture;
       the selected card tinted), its power, its upgrades; an empty slot
       says "Weapon Available" when storage holds one */
    {
        int cw = pr_font_width(rf, u->cls);
        pr_font_draw(fb, rf, UPG_X1 - 8 - cw, pr_text_y_centred(rf, UPG_WY + 12), u->cls, TEXT, all);
    }
    pr_fill(fb, (PrRect){ UPG_SX + 127, UPG_WY + 24, 1, UPG_BOT - UPG_WY - 34 }, F_OFF_EDGE);
    for (int w = 0; w < 2; w++) {
        const PrUpgWeapon *pw = &u->w[w];
        pr_camp_upg_spot(s, UPG_WEAPON + 4 * w, &r);
        int sel = u->spot == UPG_WEAPON + 4 * w || u->pick == 1 + w;
        if (!pw->image) {
            pr_fill(fb, r, sel ? UPG_SEL_FILL : RGB(33, 32, 41));
            frame_rect(fb, r, sel ? 2 : 1, sel ? F_SEL_EDGE : F_OFF_EDGE);
            if (u->weapon_avail)
                wrap_centred(fb, lf, r.x + r.w / 2, r.w - 8, r.y + r.h / 2 - lf->height - 1, 2, u->lbl_wavail, RGB(255, 255, 49), 1);
            continue;
        }
        pr_fill(fb, r, sel ? UPG_SEL_FILL : UPG_FILL);
        PrRect nb = { r.x, r.y, r.w, rf->height + 8 };
        pr_fill(fb, nb, sel ? F_SEL_BAND : F_OFF_BAND);
        pr_fill(fb, (PrRect){ r.x, nb.y + nb.h, r.w, 1 }, sel ? F_SEL_EDGE : F_OFF_EDGE);
        const PrFont *nf = fit_font(rf, sf, pw->name, r.w - 6);
        int tw = pr_font_width(nf, pw->name);
        pr_font_draw(fb, nf, r.x + (r.w - tw) / 2, pr_text_y_centred(nf, nb.y + nb.h / 2), pw->name, TEXT, r);
        if (s->pack) {
            GdImage wi;
            gd_pack_image_at(s->pack, pw->image - 1, &wi);
            int iy = nb.y + nb.h + 1, ih = r.y + r.h - iy;
            int cw = wi.width > r.w - 4 ? r.w - 4 : wi.width, ch = wi.height > ih - 2 ? ih - 2 : wi.height;
            blit_part(s->pack, pw->image - 1, r.x + (r.w - cw) / 2, iy + (ih - ch) / 2, (wi.width - cw) / 2, (wi.height - ch) / 2, cw, ch,
                      fb);
        }
        frame_rect(fb, r, sel ? 2 : 1, sel ? F_SEL_EDGE : F_OFF_EDGE);
        if (pw->passive && u->lbl_passive[0]) { /* the game's PASSIVE tab under the name (VM picture upg_42630) */
            int pw2 = pr_font_width(sf, u->lbl_passive) + 12, ph = sf->height + 3;
            PrRect pt = { r.x + (r.w - pw2) / 2, nb.y + nb.h + 1, pw2, ph };
            pr_fill(fb, pt, RGB(28, 32, 40));
            frame_rect(fb, pt, 1, F_OFF_EDGE);
            int lw = pr_font_width(sf, u->lbl_passive);
            pr_font_draw(fb, sf, pt.x + (pt.w - lw) / 2, pt.y + 2, u->lbl_passive, RGB(220, 224, 232), all);
        }
        if (pw->wrong_class && u->lbl_wrong[0]) { /* the game's Wrong Class (1 power more). CLOSE MODEL: its place */
            int ww = pr_font_width(lf, u->lbl_wrong) + 1;
            text_bold(fb, lf, r.x + (r.w - ww) / 2, r.y + r.h - lf->height - 4, u->lbl_wrong, RGB(232, 84, 72));
        }
        if (pr_camp_upg_spot(s, UPG_WEAPON + 4 * w + 1, &r)) { /* its own power */
            int ps = u->spot == UPG_WEAPON + 4 * w + 1;
            upg_ovals(fb, r.x + r.w / 2, r.y + r.h / 2, pw->power_size, pw->power_on, ps);
        }
        for (int k = 0; k < 2; k++)
            if (pr_camp_upg_spot(s, UPG_WEAPON + 4 * w + 2 + k, &r))
                upg_box(fb, rf, r, pw->up[k], pw->up_size[k], pw->up_on[k], u->spot == UPG_WEAPON + 4 * w + 2 + k);
    }
    /* the right side: STORAGE while choosing (its tab, the arrows, three
       slots, the page), else Close */
    if (u->pick) {
        PrRect sb = { 538, UPG_TOP, 90, UPG_BOT - UPG_TOP };
        pr_fill(fb, sb, UPG_FILL);
        frame_rect(fb, sb, 2, F_SEL_EDGE);
        upg_tab(fb, fit(lf, u->lbl_storage, sb.w - 28), sb.x + 2, sb.w - 4, sb.y + 2, u->lbl_storage, 1);
        int ax = sb.x + sb.w / 2;
        for (int k = 0; k < 7; k++) {
            pr_fill(fb, (PrRect){ ax - k, UPG_TOP + 30 + k, 2 * k + 1, 1 }, u->page > 0 ? RGB(200, 206, 220) : F_OFF_EDGE);
            pr_fill(fb, (PrRect){ ax - k, UPG_TOP + 284 - k, 2 * k + 1, 1 }, u->page + 1 < u->pages ? RGB(200, 206, 220) : F_OFF_EDGE);
        }
        for (int k = 0; k < 3; k++) {
            PrRect b = { 547, UPG_TOP + 46 + k * 76, 72, 64 };
            int sel = u->spot == UPG_STORE + k;
            upg_frame(fb, b, sel, RGB(33, 32, 41));
            if (u->store_img[k] && s->pack) {
                GdImage si;
                gd_pack_image_at(s->pack, u->store_img[k] - 1, &si);
                int cw = si.width > b.w - 6 ? b.w - 6 : si.width, ch = si.height > b.h - 6 ? b.h - 6 : si.height;
                blit_part(s->pack, u->store_img[k] - 1, b.x + (b.w - cw) / 2, b.y + (b.h - ch) / 2, (si.width - cw) / 2, 0, cw, ch, fb);
                if (u->store_wrong[k] && u->lbl_wrong[0] && !u->store_pilot[k]) { /* not the mech's class */
                    int ww = pr_font_width(sf, u->lbl_wrong);
                    pr_fill(fb, (PrRect){ b.x + 2, b.y + b.h - sf->height - 4, b.w - 4, sf->height + 2 }, RGB(20, 12, 14));
                    pr_font_draw(fb, sf, b.x + (b.w - ww) / 2, b.y + b.h - sf->height - 3, u->lbl_wrong, RGB(232, 84, 72), all);
                }
            } else if (k == u->unequip_k) { /* the game's Unequip box: the word in its middle */
                const PrFont *ef = fit(rf, u->store_name[k], b.w - 6);
                int ww = pr_font_width(ef, u->store_name[k]);
                pr_font_draw(fb, ef, b.x + (b.w - ww) / 2, pr_text_y_centred(ef, b.y + b.h / 2), u->store_name[k],
                             sel ? RGB(255, 255, 255) : TEXT, all);
            } else if (u->store_name[k][0])
                wrap(fb, rf, (PrRect){ b.x + 4, b.y, b.w - 8, b.h }, b.y + 6, u->store_name[k], TEXT, rf->height + 1);
        }
        int pw = pr_font_width(rf, u->lbl_page);
        pr_font_draw(fb, rf, sb.x + (sb.w - pw) / 2, UPG_TOP + 296, u->lbl_page, TEXT, all);
    } else {
        int gw = pr_glyph_width(lf, "B");
        pr_glyph_draw(fb, lf, 536, UPG_BOT - 12, "B");
        text_bold(fb, lf, 536 + gw + 6, pr_text_y_centred(lf, UPG_BOT - 12), u->lbl_close, RGB(255, 255, 255));
    }
    /* the hints under the file, a refusal, the selected place's tip (L1 held) */
    pr_hint_line(fb, lf, W / 2, H - 16, s->hint, TEXT, 1); /* smaller, at the screen's bottom middle */
    if (u->msg[0]) {
        int mw = pr_font_width(lf, u->msg) + 1;
        text_bold_edged(fb, lf, (W - mw) / 2, UPG_BOT + 40, u->msg, RGB(255, 120, 100), 1);
    }
    const char *tip = NULL;
    if (u->spot >= UPG_SKILL && u->spot < UPG_SKILL + 3)
        tip = u->skill_tip[u->spot - UPG_SKILL];
    else if (u->spot == UPG_HEALTH)
        tip = u->health_tip;
    else if (u->spot == UPG_MOVE)
        tip = u->move_tip;
    else if (u->spot >= UPG_WEAPON && u->spot < UPG_WEAPON + 8)
        tip = u->w[(u->spot - UPG_WEAPON) / 4].tip[(u->spot - UPG_WEAPON) % 4 == 0 ? 0 : (u->spot - UPG_WEAPON) % 4 - 1];
    else if (u->pick && u->spot >= UPG_STORE && u->spot < UPG_STORE + 3)
        tip = u->store_tip[u->spot - UPG_STORE]; /* tester 2026-12-02: Info on the storage too */
    if (u->info && tip && tip[0] && pr_camp_upg_spot(s, u->spot, &r)) {
        int tx = r.x + r.w + 10, tw2 = 220;
        if (tx + tw2 > W - 6)
            tx = r.x - 10 - tw2;
        int wpn = (u->spot == UPG_WEAPON && u->w[0].wid[0]) || (u->spot == UPG_WEAPON + 4 && u->w[1].wid[0]) ||
                  (u->pick && u->spot >= UPG_STORE && u->spot < UPG_STORE + 3 && u->store_wid[u->spot - UPG_STORE][0]) ||
                  /* an upgrade with its own tip loaded: the panel with the upgraded
                     weapon's animation */
                  (u->spot >= UPG_WEAPON && u->spot < UPG_WEAPON + 8 && (u->spot - UPG_WEAPON) % 4 >= 2 && s->tip_on);
        if (wpn) /* a weapon: the game's panel */
            weapon_panel(s, fb, lf, rf, r.x + r.w + 10 + 236 > W - 6 ? r.x - 10 - 236 : r.x + r.w + 10, r.y - 40, tip);
        else
            tip_popup(fb, lf, rf, tx, r.y - 6, tw2, tip);
    }
}

/* the game's Region Secured (VM picture act_66193; tester 2026-12-02): over
   the darker map, the CEO's line at the top with the portrait; the panel at
   the right: the title, the objectives (a white star met, a dim one not,
   "(Failed)" in red), the pilots' XP (the mech's icon, Promoted!), Civilians
   Protected, A Continue; the board as the battle ended at the left */
/* POD RECOVERED (see pod_step): the game's 1:1 layout (images.lua: pod_box,
   its title, line, pod_image, pod_rewards, pod_reward / pod_reward2; the
   smoke Emitter_Pod_Crashed at pod_image + its x, y) at the menus' 1.2. p:
   the panel's place (left edge at the stage) */
#define POD_S(v) ((v) * 6 / 5)
/* the smoke behind the pod (Emitter_Pod_Crashed), from 24 tracks in 8 video
   clips of 2026-12-22: the five shapes, opaque,
   from (295, 85) +- 15 of the picture, 28.6 px a second at 1280 wide, a
   direction from 225 to 255 degrees; a plume is there at the start. The rate,
   0.85 a second, is from the covered area (CLOSE MODEL). Each puff comes from
   its number alone: no state */
static void pod_smoke(const PrCampScreen *s, int bx, int by, PrRect in, PrFrame *fb)
{
    long now = (long)s->pod_ms + 30000;
    for (long k = (now - 15000) * 85 / 100000 + 1; k * 100000 / 85 <= now; k++) {
        uint32_t r = (uint32_t)k * 2654435761u;
        r ^= r >> 15, r *= 2246822519u, r ^= r >> 13, r *= 3266489917u, r ^= r >> 16;
        double age = (double)(now - k * 100000 / 85) / 1000.0, a = (225.0 + (double)(r % 31u)) * 3.14159265 / 180.0;
        int x0 = 295 - 15 + (int)((r >> 8) % 31u), y0 = 85 - 15 + (int)((r >> 16) % 31u);
        char nm[72];
        snprintf(nm, sizeof nm, "pod/smoke%u.png", (unsigned)((r >> 24) % 5u));
        GdImage im;
        int q = s->pack ? gd_pack_find_image(s->pack, nm, &im) : -1;
        if (q >= 0)
            blit_part_clip(s->pack, q, bx + (int)((x0 + 28.6 * age * cos(a)) * 0.6) - im.width / 2,
                           by + (int)((y0 + 28.6 * age * sin(a)) * 0.6) - im.height / 2, 0, 0, im.width, im.height, in, fb);
    }
}
static void pod_draw(const PrCampScreen *s, PrRect p, const PrFont *hf, const PrFont *lf, const PrFont *sf, PrFrame *fb)
{
    const uint16_t c_fill = RGB(8, 12, 16), c_edge = F_OFF_EDGE;
    PrRect all = { 0, 0, fb->width, fb->height };
    pr_fill(fb, p, c_fill);
    frame_rect(fb, p, 2, c_edge);
    PrRect in = { p.x + 2, p.y + 2, p.w - 4, p.h - 4 };
    /* the pod picture (closed or open), its smoke, the door's outline */
    int bx = p.x + POD_S(25) / 2, by = p.y + POD_S(85) / 2;
    int open = s->pod_step >= 2;
    pod_smoke(s, bx, by, in, fb);
    if (s->pod_up) /* the strange pod's picture is 5 px higher (its Location) */
        by -= POD_S(10) / 2;
    if (s->pod_img[0] && s->pod_img[1] && s->pack) {
        GdImage im;
        gd_pack_image_at(s->pack, s->pod_img[1] - 1, &im);
        blit_part_clip(s->pack, s->pod_img[open ? 1 : 0] - 1, bx, by, 0, 0, im.width, im.height, in, fb);
        int up = (int)(s->pod_ms - s->pod_open_ms) * 52 / 500;
        if (open && up < 52) { /* the door goes up along its slanted rails, 0.5 s (video 2026-12-22 21:38:57) */
            GdImage cl;
            gd_pack_image_at(s->pack, s->pod_img[0] - 1, &cl);
            for (int y = 0; y + up < cl.height && y < im.height; y++)
                for (int x = 0; x < cl.width; x++) {
                    int a = y * cl.width + x, sx = x - up * 13 / 100, b2 = (y + up) * cl.width + sx;
                    int px = bx + x, py = by + y;
                    if (sx < 0 || cl.pixels[a] == im.pixels[a] || cl.pixels[b2] == im.pixels[b2] || px < in.x || py < in.y ||
                        px >= in.x + in.w || py >= in.y + in.h)
                        continue; /* only where the door is */
                    fb->pixels[py * fb->width + px] = cl.pixels[b2];
                }
        }
    }
    if (!open && s->pod_img[2] && s->pack) {
        /* the outline: beige (205, 197, 135) to white and back in 1.02 s
           (the video: the door's mean colour, dimmest at 0.1, 1.1, 2.1 s) */
        double ph = (1.0 - cos((double)(s->pod_ms % 1020u) / 1020.0 * 6.283185307)) / 2.0;
        uint16_t col = RGB(205 + (int)(50 * ph), 197 + (int)(58 * ph), 135 + (int)(120 * ph));
        GdImage im;
        gd_pack_image_at(s->pack, s->pod_img[2] - 1, &im);
        blit_flat(s->pack, s->pod_img[2] - 1, bx, by, 0, 0, im.width, im.height, col, in, fb);
        /* OPEN DOOR (Alert_Open) with its leader line to the door (the
           picture: the words over a line from the door's top right) */
        tag_draw(s, lf, p.x + POD_S(347) / 2 - 9, p.y + POD_S(139) / 2 + lf->height + 12, s->lbl_open_door, RGB(255, 255, 255), 0, fb);
    }
    /* the title and its line */
    int tw = pr_font_width(hf, s->title) + 1;
    text_bold(fb, hf, p.x + (p.w - tw) / 2, p.y + POD_S(25) / 2 - hf->height / 2 + 4, s->title, RGB(255, 255, 255));
    pr_fill(fb, (PrRect){ p.x + POD_S(150) / 2, p.y + POD_S(65) / 2, POD_S(200) / 2, 1 }, c_edge);
    /* the contents, 600 ms after the door opened (the video: 0.63 s) */
    int shown = open && s->pod_ms >= s->pod_open_ms + 600;
    if (shown) {
        /* 24 game pictures (pod_door, to 2026-12-22): the box 163 high with one
           card, 273 with two; the cards' centres 90 and 211 under its top; a
           weapon's card has no name, the Reactor Core's has; a soft shadow */
        PrRect cb = { p.x + POD_S(25) / 2, p.y + POD_S(88) / 2, POD_S(180) / 2, s->npod > 1 ? POD_S(275) / 2 : POD_S(163) / 2 };
        pr_fill(fb, cb, RGB(33, 40, 57));
        frame_rect(fb, cb, 1, c_edge);
        int cw = pr_font_width(sf, s->lbl_pod_contents);
        pr_font_draw(fb, sf, cw > cb.w ? cb.x + 3 : cb.x + (cb.w - cw) / 2, cb.y + POD_S(18) / 2 - sf->height / 2, s->lbl_pod_contents, RGB(235, 238, 245), all);
        for (int i = 0; i < s->npod && i < 3; i++) {
            const __typeof__(s->item[0]) *it = &s->item[i];
            int square = it->nline == 1;
            PrRect cr = { p.x + POD_S(49) / 2, 0, POD_S(130) / 2, square ? POD_S(130) / 2 : POD_S(90) / 2 };
            cr.y = cb.y + POD_S(90 + 121 * i + (square ? 3 : 0)) / 2 - cr.h / 2;
            blend_rect(fb, (PrRect){ cr.x + 3, cr.y + 3, cr.w + 2, cr.h + 2 }, 0, 110);
            blend_rect(fb, (PrRect){ cr.x + 4, cr.y + 4, cr.w - 1, cr.h - 1 }, 0, 110);
            pr_fill(fb, cr, RGB(13, 17, 26));
            frame_rect(fb, cr, 1, c_edge);
            frame_rect(fb, (PrRect){ cr.x + 2, cr.y + 2, cr.w - 4, cr.h - 4 }, 1, c_edge);
            PrRect ci = { cr.x + 3, cr.y + 3, cr.w - 6, cr.h - 6 };
            /* the picture from the card's top, centred, the name over it
               (act_76140: the core's glow 21.5 px under the card's top at
               1:1, the picture's own glow at 19: the picture at the top) */
            if (it->image1 && s->pack) {
                GdImage im;
                gd_pack_image_at(s->pack, it->image1 - 1, &im);
                int ix = ci.x + (ci.w - im.width) / 2, iy = square ? ci.y + (ci.h - im.height) / 2 : ci.y;
                blit_part_clip(s->pack, it->image1 - 1, ix, iy, 0, 0, im.width, im.height, ci, fb);
            }
            if (it->line[0][0] && !it->wid[0]) { /* the core's name */
                const PrFont *cf = s->label && pr_font_width(s->label, it->line[0]) <= ci.w - 2 ? s->label : sf;
                text_edged(fb, cf, ci.x + (ci.w - pr_font_width(cf, it->line[0])) / 2, ci.y + 1, it->line[0], RGB(255, 255, 255));
            }
        }
    }
    /* the buttons under the panel (the game: "A Open Pod"; then "LB Info
       A Continue", ours L1) */
    char t1[144], t2[144];
    /* (the game's LB Info: not built yet, so not shown) */
    const char *g1 = "A", *g2 = NULL;
    snprintf(t1, sizeof t1, "%s", shown ? s->lbl_pod_continue : s->lbl_open_pod);
    snprintf(t2, sizeof t2, "%s", "");
    if (!open || shown) {
        const PrFont *bf = lf;
        int gap = 8, w1 = pr_glyph_width(bf, g1) + 5 + pr_font_width(bf, t1), w2 = g2 ? pr_glyph_width(bf, g2) + 5 + pr_font_width(bf, t2) : 0;
        int total = w1 + (g2 ? gap * 2 + w2 : 0), x = p.x + (p.w - total) / 2;
        int cy = p.y + (shown ? POD_S(399) : POD_S(434)) / 2;
        x += pr_glyph_draw(fb, bf, x, cy, g1) + 5;
        pr_font_draw(fb, bf, x, pr_text_y_centred(bf, cy), t1, RGB(255, 255, 255), all);
        x += pr_font_width(bf, t1) + gap * 2;
        if (g2) {
            x += pr_glyph_draw(fb, bf, x, cy, g2) + 5;
            pr_font_draw(fb, bf, x, pr_text_y_centred(bf, cy), t2, RGB(255, 255, 255), all);
        }
    }
}

static void secured_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small,
                         PrFrame *fb)
{
    int W = fb->width, H = fb->height;
    PrRect all = { 0, 0, W, H };
    if (s->backdrop)
        memcpy(fb->pixels, s->backdrop, sizeof(uint16_t) * (size_t)(W * H));
    else
        pr_fill(fb, all, BACK);
    if (!have_big && !have_small)
        return;
    const PrFont *tf = have_big ? big : small, *sf = have_small ? small : big;
    const PrFont *hf = s->btn ? s->btn : tf, *xf = s->text ? s->text : sf, *mf = s->mid ? s->mid : tf;
    const PrFont *lf = s->label ? s->label : sf;
    /* the smallest texts one step larger (tester 2026-12-02: "make the
       smallest text on region secured larger and more readable without
       altering the overall layout much"): the 15 px Nunito for the CEO's
       line, the rows and the pilots' lines (the 13 px when a row is too wide) */
    const PrFont *lx = s->textl ? s->textl : xf, *lxb = s->textlb ? s->textlb : lx;
    /* the mission preview mirrored (tester 2026-12-02: "very similar but
       mirrored"; VM video 2026-12-02 11:51): the top bar; the CEO's portrait
       at the left, the text box at its right centred on it; the panel at the
       right, its frame open to the stage at the left (a box behind the
       board); the board as the battle ended in that box; CONTINUE hanging
       under the panel's right end */
    const uint16_t c_fill = RGB(8, 12, 16), c_edge = F_OFF_EDGE;
    top_bar(s, sf, fb);
    int y0 = 56; /* tester 2026-12-02: the CEO's portrait and box a bit lower */
    if (s->ceo_line[0] && !s->pod_step) {
        GdImage pi = { 0 };
        if (s->art[1] && s->pack)
            gd_pack_image_at(s->pack, s->art[1] - 1, &pi);
        PrRect pf = { 36, y0, pi.width ? pi.width + 4 : 0, pi.width ? pi.height + 4 : 0 };
        int lh = lx->height + 3;
        PrRect cb = { pf.x + pf.w, 0, 604 - (pf.x + pf.w), 0 };
        int th = wrap(NULL, lx, (PrRect){ 0, 0, cb.w - 24, 4000 }, 0, s->ceo_line, 0, lh);
        cb.h = th + 16;
        cb.y = pi.width ? pf.y + pf.h / 2 - cb.h / 2 : y0;
        pr_fill(fb, cb, c_fill);
        frame_rect(fb, cb, 2, c_edge);
        wrap(fb, lx, (PrRect){ cb.x + 12, cb.y, cb.w - 24, cb.h }, cb.y + 8, s->ceo_line, RGB(255, 255, 255), lh);
        if (pi.width) {
            pr_fill(fb, pf, c_fill);
            frame_rect(fb, pf, 2, c_edge);
            blit(s->pack, s->art[1] - 1, pf.x + 2, pf.y + 2, fb);
        }
        /* the panel's place from the portrait only (tester 2026-12-03: the
           battle's zoom out landed "all over the place": a longer CEO line
           moved the stage); a box up to 5 lines fits in the margin */
        int b1 = pf.y + pf.h, b2 = cb.y + cb.h;
        y0 = pi.width ? b1 + 10 : b2;
        (void)b2;
    }
    /* the panel's height */
    int nrow = s->n;
    /* tester 2026-12-02: the panel a bit taller, more space under the title,
       between the rows and over the portraits; CONTINUE smaller */
    int th = hf->height + 26, rowh = lx->height + 11;
    int line_h = lxb->height + 1;
    int pilots_h = 18 + 44 + 6 + 2 * line_h + 12;
    int ph = th + nrow * rowh + 12 + pilots_h;
    const PrFont *kf = lf; /* the CONTINUE tab's font */
    int chh = kf->height + 10;
    int top = y0 + 16, bottom = H - 8 - chh;
    PrRect p = { 296, top + (bottom - top - ph) / 2, 300, ph };
    if (p.y < top)
        p.y = top;
    /* the stage's box at the left: from the panel's left edge, narrower;
       its middle at one height for any panel (tester 2026-12-03: the zoom
       out missed the stage "on certain stages": a taller panel, pushed down
       by its top limit, moved the stage) */
    int scy = 310; /* one height whatever the CEO's box */
    (void)bottom;
    PrRect st = { 44, 0, p.x + 2 - 44, p.h - 52 };
    if (st.h < 60)
        st.h = p.h;
    if (st.h > 2 * (scy - p.y) - 4)
        st.h = 2 * (scy - p.y) - 4;
    if (st.h > 2 * (p.y + p.h - scy) - 4)
        st.h = 2 * (p.y + p.h - scy) - 4;
    st.y = scy - st.h / 2;
    pr_fill(fb, st, c_fill);
    frame_rect(fb, st, 2, c_edge);
    if (!(s->pod_step && s->tip_on)) /* the pod's weapon info has the stage now: its board only in the panel */
        stage_picture(s, st.x + st.w / 2 - 4, st.y + st.h / 2, fb); /* the board as the battle ended */
    else if (s->pod_board) { /* and the battle's board, still, in the box */
        static PrCampScreen still;
        still = *s;
        still.endboard = s->pod_board, still.stage_fade = 256;
        still.stage_x0 = s->pod_board_x0, still.stage_y0 = s->pod_board_y0, still.stage_x1 = s->pod_board_x1, still.stage_y1 = s->pod_board_y1;
        stage_picture(&still, st.x + st.w / 2 - 4, st.y + st.h / 2, fb);
    }
    pr_camp_stage_cx = st.x + st.w / 2 - 4, pr_camp_stage_cy = st.y + st.h / 2; /* the next battle's zoom-out ends there */
    if (s->pod_step) {
        /* the pod panel at the panel's left edge; its top 127 px over the
           stage's middle (the game: 106 px at 1:1, picture act_76139) */
        PrRect pp = { p.x, scy - POD_S(212) / 2, POD_S(500) / 2, POD_S(376) / 2 };
        pod_draw(s, pp, hf, lf, xf, fb);
        if (st.h < pp.h && st.y > pp.y)
            pr_fill(fb, (PrRect){ pp.x, st.y + 2, 2, st.h - 4 }, c_fill);
        if (s->show_info && s->pod_step >= 2) { /* L1 held: the contents' info */
            int ix = pp.x + pp.w + 10, iy = pp.y;
            for (int k = 0; k < s->npod; k++) {
                char tip[900];
                if (s->item[k].wid[0]) { /* the weapon: the game's panel */
                    snprintf(tip, sizeof tip, "%s\n%s", s->item[k].line[0], s->item[k].detail);
                    PrRect wr = weapon_panel(s, fb, lf, xf, ix, iy, tip) /* to the screen's right edge */;
                    iy = wr.y + wr.h + 8;
                } else if (!strcmp(s->item[k].tag, "pilot") && s->item[k].detail[0]) /* the pilot: left of the pod's panel */
                    tip_popup(fb, lf, xf, pp.x - 10 - 230 >= 6 ? pp.x - 10 - 230 : 6, pp.y, 230, s->item[k].detail);
            }
        }
        return;
    }
    pr_fill(fb, p, c_fill);
    frame_rect(fb, p, 2, c_edge);
    if (st.h < p.h)
        pr_fill(fb, (PrRect){ p.x, st.y + 2, 2, st.h - 4 }, c_fill); /* one shape: the panel open to the stage */
    int tw = pr_font_width(hf, s->title) + 1;
    text_bold(fb, hf, p.x + (p.w - tw) / 2, p.y + 13, s->title, RGB(255, 255, 255));
    int y = p.y + th;
    for (int k = 0; k < nrow; k++) {
        const char *t = s->item[k].line[0];
        int failed = s->item[k].dim;
        int sw = 0;
        GdImage sti;
        if (s->icon_hp && s->pack) {
            gd_pack_image_at(s->pack, s->icon_hp - 1, &sti);
            sw = sti.width + 8;
        }
        const PrFont *of = pr_font_width(lx, t) + sw <= p.w - 20 ? lx : pr_font_width(xf, t) + sw <= p.w - 20 ? xf : sf;
        int lw = pr_font_width(of, t), x = p.x + (p.w - lw - sw) / 2;
        if (sw)
            blit_flat(s->pack, s->icon_hp - 1, x, y + (of->height - sti.height) / 2, 0, 0, 64, 64,
                      failed ? RGB(70, 84, 110) : RGB(255, 255, 255), all, fb);
        pr_font_draw(fb, of, x + sw, y, t, failed ? RGB(232, 84, 72) : RGB(235, 238, 245), all);
        y += rowh;
    }
    y += 4;
    pr_fill(fb, (PrRect){ p.x + 2, y, p.w - 4, 2 }, c_edge);
    int civw = 100, divx = p.x + p.w - civw;
    pr_fill(fb, (PrRect){ divx, y, 2, p.y + p.h - y }, c_edge);
    /* the pilots: the portrait with the mech's icon, "+5 XP", the level's
       XP or "Promoted!" in yellow in its place (VM video 2026-12-02 11:51) */
    int cell = (divx - p.x) / (s->npil > 0 ? s->npil : 1);
    for (int k = 0; k < s->npil && k < 3; k++) {
        const __typeof__(s->item[0]) *it = &s->item[16 + k];
        int cx = p.x + cell * k + cell / 2, iy = y + 18;
        PrRect pb = { cx - 22, iy, 44, 44 };
        pr_fill(fb, pb, RGB(20, 26, 40));
        if (it->image1 && s->pack) {
            GdImage im;
            gd_pack_image_at(s->pack, it->image1 - 1, &im);
            int iw = im.width < 42 ? im.width : 42, ih = im.height < 42 ? im.height : 42;
            blit_part_clip(s->pack, it->image1 - 1, pb.x + 1 + (42 - iw) / 2, pb.y + 1 + (42 - ih) / 2, (im.width - iw) / 2, 0, iw, ih,
                           pb, fb);
        }
        frame_rect(fb, pb, 1, c_edge);
        if (s->pil_icon[k] && s->pack) { /* the mech's icon at the portrait's lower left */
            GdImage mi;
            gd_pack_image_at(s->pack, s->pil_icon[k] - 1, &mi);
            blit(s->pack, s->pil_icon[k] - 1, pb.x - mi.width / 2 + 2, pb.y + pb.h - mi.height + 4, fb);
        }
        int ly = iy + 44 + 6;
        if (it->dim) { /* killed in action: three red lines (region_wait_2) */
            const PrFont *kf = s->text ? s->text : lxb;
            for (int q = 0; q < 3; q++)
                pr_font_draw(fb, kf, cx - pr_font_width(kf, it->line[q]) / 2, ly - 4 + q * (kf->height - 2), it->line[q], RGB(222, 60, 60), all);
            continue;
        }
        int lw = pr_font_width(lxb, it->line[0]);
        const PrFont *gf = lw > cell - 6 && s->text ? s->text : lxb; /* Max Level: inside its cell */
        lw = pr_font_width(gf, it->line[0]);
        pr_font_draw(fb, gf, cx - lw / 2, ly + (lxb->height - gf->height) / 2, it->line[0], RGB(235, 238, 245), all);
        const char *second = it->line[2][0] ? it->line[2] : it->line[1];
        /* "Promoted!": one size smaller */
        const PrFont *sf = it->line[2][0] && s->text ? s->text : lxb;
        lw = pr_font_width(sf, second);
        pr_font_draw(fb, sf, cx - lw / 2, ly + line_h + (lxb->height - sf->height) / 2, second,
                     it->line[2][0] ? RGB(255, 255, 49) : RGB(235, 238, 245), all);
    }
    /* Civilians Protected: the title, the people icon and the count */
    {
        /* the 14 px font in up to two lines, else
           the label font in one */
        const PrFont *cf = s->name15 && count_lines(s->name15, s->lbl_bonus, civw - 10) <= 2 ? s->name15
                           : pr_font_width(lf, s->lbl_bonus) <= civw - 8 ? lf : sf;
        int nl = count_lines(cf, s->lbl_bonus, civw - 10);
        /* the block centred in its part */
        int blk = nl * (cf->height + 5) - 5 + 12 + mf->height;
        int cx = divx + 1 + (civw - 1) / 2, cy = y + 2 + (p.y + p.h - y - 2 - blk) / 2;
        wrap_centred(fb, cf, cx, civw - 10, cy, 2, s->lbl_bonus, RGB(255, 255, 255), 1);
        cy += (nl - 1) * (cf->height + 5);
        if (s->warn[0]) {
            int k = s->pack ? gd_pack_find_image(s->pack, "hud/ui/top/people.png", NULL) : -1;
            GdImage im = { 0 };
            if (k >= 0)
                gd_pack_image_at(s->pack, k, &im);
            int vw = pr_font_width(mf, s->warn) + 1, iw = im.width ? im.width + 6 : 0;
            int vx = cx - (vw + iw) / 2, vy = cy + cf->height + 12;
            if (iw)
                blit_tint(s->pack, k, vx, vy + mf->height / 2 - im.height / 2, 255, 255, 255, fb);
            text_bold(fb, mf, vx + iw, vy, s->warn, RGB(255, 255, 255));
        }
    }
    int cw = pr_font_width(kf, s->lbl_continue) + 60;
    cont_tab(fb, (PrRect){ p.x + p.w - cw, p.y + p.h, cw, chh }, kf, s->lbl_continue);
}

void pr_camp_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small, PrFrame *fb)
{
    fit_fonts(s, small, have_small);
    if (s->style == PR_CAMP_STYLE_PAUSE) {
        pause_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_UPGRADE) {
        upg_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_SECURED) {
        secured_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_MAIN) {
        main_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_SQUAD) {
        squad_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_SQUADSEL) {
        squadsel_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_PILOTSEL) {
        pilotsel_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_DIFFICULTY) {
        difficulty_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_CONFIRM) {
        confirm_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_SHOP) {
        shop_draw(s, big, have_big, small, have_small, fb);
        if (have_big || have_small) /* one top bar on every strategy screen */
            top_bar(s, have_small ? small : big, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_REWARD) {
        reward_draw(s, big, have_big, small, have_small, fb);
        if (have_big || have_small) /* one top bar on every strategy screen */
            top_bar(s, have_small ? small : big, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_PREVIEW) {
        preview_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_ISLAND) {
        island_draw(s, big, have_big, small, have_small, fb);
        return;
    }
    if (s->style == PR_CAMP_STYLE_WORLD) {
        world_draw(s, big, have_big, small, have_small, fb);
        if (have_big || have_small) /* one top bar on every strategy screen */
            top_bar(s, have_small ? small : big, fb);
        return;
    }
    PrRect all = { 0, 0, fb->width, fb->height };
    int W = fb->width, H = fb->height;
    /* the backdrop: a dark field with a faint diagonal grid */
    pr_fill(fb, all, BACK);
    if (s->bg1 && s->pack) { /* the game's backdrop of its strategy screens, tiled */
        GdImage im;
        gd_pack_image_at(s->pack, s->bg1 - 1, &im);
        for (int ty = 0; ty < H && im.width > 0 && im.height > 0; ty += im.height)
            for (int tx = 0; tx < W; tx += im.width)
                blit(s->pack, s->bg1 - 1, tx, ty, fb);
    } else
    for (int x = -H; x < W; x += 32)
        for (int y = BAND_H; y < H - HINT_H; y += 2) {
            int px = x + (y - BAND_H) / 2;
            if (px >= 0 && px < W)
                pr_fill(fb, (PrRect){ px, y, 1, 1 }, BACK_LINE);
        }
    /* the header band */
    pr_fill(fb, (PrRect){ 0, 0, W, BAND_H }, BAND);
    pr_fill(fb, (PrRect){ 0, BAND_H - 2, W, 2 }, BAND_LINE);
    pr_fill(fb, (PrRect){ 0, BAND_H - 2, 120, 2 }, CURSOR);
    int cy = (BAND_H - 2) / 2;
    if (have_big && s->title[0])
        pr_font_draw(fb, big, W_MARGIN, pr_text_y_centred(big, cy), s->title, TEXT, all);
    else if (have_small && s->title[0])
        pr_font_draw(fb, small, W_MARGIN, pr_text_y_centred(small, cy), s->title, TEXT, all);
    /* the chips, right to left */
    if (have_small) {
        int x1 = W - W_MARGIN;
        for (int i = s->nchip - 1; i >= 0; i--) {
            uint16_t c = accent_color(s->chip[i].accent);
            int vw = pr_font_width(small, s->chip[i].value), lw = pr_font_width(small, s->chip[i].label);
            int w = lw + vw + 22, h = 24, x = x1 - w, y = cy - h / 2;
            pr_fill(fb, (PrRect){ x, y, w, h }, RGB(24, 30, 42));
            pr_fill(fb, (PrRect){ x, y, 3, h }, c);
            pr_font_draw(fb, small, x + 9, pr_text_y_centred(small, cy), s->chip[i].label, TEXT_DIM, all);
            pr_font_draw(fb, small, x + 9 + lw + 7, pr_text_y_centred(small, cy), s->chip[i].value, c, all);
            x1 = x - 8;
        }
    }
    int lh = have_small ? small->height + 3 : 12;
    int y = BAND_H + 10;
    if (have_small && s->header[0]) {
        int hx = W_MARGIN;
        if (s->coin1 && s->pack) { /* the hangar's coin and the count, before the header */
            GdImage im;
            gd_pack_image_at(s->pack, s->coin1 - 1, &im);
            blit(s->pack, s->coin1 - 1, hx, y + (lh - 3 - im.height) / 2, fb);
            char cn[48];
            snprintf(cn, sizeof cn, "%d", s->coins);
            pr_font_draw(fb, small, hx + im.width + 4, y, cn, TEXT, all);
            hx += im.width + 4 + pr_font_width(small, cn) + 14;
        }
        pr_font_draw(fb, small, hx, y, s->header, TEXT_HEAD, all);
        y += lh + 6;
    }
    /* the list, and the detail panel when an item has a detail text */
    int has_detail = 0;
    for (int i = 0; i < s->n; i++)
        has_detail |= s->item[i].detail[0] != '\0';
    int lx = W_MARGIN, lw = W - 2 * W_MARGIN;
    if (has_detail)
        lw = (W - 2 * W_MARGIN) * 54 / 100;
    int top = y, bottom = H - HINT_H - 8;
    int first = 0;
    for (;;) { /* scrolled so that the cursor's card stays on the screen */
        int yy = y, fits = 1;
        for (int i = first; i <= s->cursor && i < s->n; i++) {
            yy += 12 + s->item[i].nline * lh + 6;
            if (yy > bottom)
                fits = 0;
        }
        if (fits || first >= s->cursor)
            break;
        first++;
    }
    int last = first - 1;
    for (int i = first; i < s->n; i++) {
        int h = 12 + s->item[i].nline * lh - 3;
        if (y + h > bottom)
            break;
        last = i;
        PrRect r = { lx, y, lw, h };
        int on = i == s->cursor, dim = s->item[i].dim;
        uint16_t ac = dim ? EDGE : accent_color(s->item[i].accent);
        pr_fill(fb, r, on ? BOX_ON : BOX);
        if (on)
            frame_rect(fb, r, 2, CURSOR);
        else
            frame_rect(fb, r, 1, EDGE);
        pr_fill(fb, (PrRect){ r.x, r.y, on ? 5 : 3, r.h }, on ? CURSOR : ac);
        /* the cursor's marker: a small arrow left of the card */
        if (on)
            for (int k = 0; k < 5; k++)
                pr_fill(fb, (PrRect){ r.x - 9 + k, r.y + r.h / 2 - 4 + k, 1, 9 - 2 * k }, CURSOR);
        int tag_w = 0;
        if (have_small && s->item[i].tag[0]) {
            uint16_t tc = dim ? TEXT_DIM : accent_color(s->item[i].tag_accent);
            tag_w = pill(fb, small, r.x + r.w - 8, r.y + 6 + (lh - 3) / 2, s->item[i].tag, tc, on && !dim) + 8;
        }
        if (s->item[i].slider_n > 0) {
            /* tester 2026-11-27 ("I would prefer a slider that you adjust
               using the d pad"): the steps as segments, lit up to the
               setting; arrows on the cursor's card */
            int n = s->item[i].slider_n, sw = n > 6 ? 10 : 18, gap = 3, cy = r.y + 6 + (lh - 3) / 2;
            int total = n * sw + (n - 1) * gap, x0 = r.x + r.w - 8 - tag_w - 10 - total;
            uint16_t lit = dim ? TEXT_DIM : accent_color(s->item[i].tag_accent);
            for (int k = 0; k < n; k++) {
                PrRect seg = { x0 + k * (sw + gap), cy - 3, sw, 7 };
                pr_fill(fb, seg, k <= s->item[i].slider_pos ? lit : EDGE);
            }
            if (on)
                for (int k = 0; k < 4; k++) {
                    pr_fill(fb, (PrRect){ x0 - 9 + k, cy - k, 1, 2 * k + 1 }, CURSOR);
                    pr_fill(fb, (PrRect){ x0 + total + 8 - k, cy - k, 1, 2 * k + 1 }, CURSOR);
                }
            tag_w += total + 22;
        }
        int tx = r.x + 14;
        if (s->item[i].image1 && s->pack) { /* the picture left of the lines, centred on the card */
            GdImage im;
            gd_pack_image_at(s->pack, s->item[i].image1 - 1, &im);
            blit(s->pack, s->item[i].image1 - 1, r.x + 10, r.y + (r.h - im.height) / 2, fb);
            tx = r.x + 10 + im.width + 8;
        }
        for (int l = 0; l < s->item[i].nline && have_small; l++) {
            uint16_t c = dim ? TEXT_DIM : l == 0 ? TEXT : TEXT_HEAD;
            PrRect clip = { r.x, r.y, r.w - 8 - (l == 0 ? tag_w : 0), r.h };
            pr_font_draw(fb, small, tx, r.y + 6 + l * lh, s->item[i].line[l], c, clip);
        }
        y += h + 6;
    }
    /* more items above or below: small arrows at the list's edge */
    uint16_t mc = TEXT_HEAD;
    if (first > 0)
        for (int k = 0; k < 4; k++)
            pr_fill(fb, (PrRect){ lx + lw / 2 - k, top - 6 + k, 2 * k + 1, 1 }, mc);
    if (last < s->n - 1)
        for (int k = 0; k < 4; k++)
            pr_fill(fb, (PrRect){ lx + lw / 2 - k, bottom + 4 - k, 2 * k + 1, 1 }, mc);
    /* the detail panel */
    if (has_detail && have_small && s->cursor >= 0 && s->cursor < s->n) {
        int px = lx + lw + 14;
        PrRect p = { px, top, W - W_MARGIN - px, bottom - top };
        pr_fill(fb, p, RGB(20, 26, 36));
        frame_rect(fb, p, 1, EDGE);
        pr_fill(fb, (PrRect){ p.x, p.y, p.w, 3 }, accent_color(s->item[s->cursor].accent));
        PrRect in = { p.x + 12, p.y + 12, p.w - 24, p.h - 20 };
        int yy = wrap(fb, small, in, in.y, s->item[s->cursor].line[0], TEXT, lh);
        pr_fill(fb, (PrRect){ in.x, yy + 2, in.w, 1 }, EDGE);
        yy += 10;
        for (int l = 1; l < s->item[s->cursor].nline; l++)
            yy = wrap(fb, small, (PrRect){ in.x, in.y, in.w, in.h }, yy, s->item[s->cursor].line[l], TEXT_HEAD, lh);
        if (s->item[s->cursor].nline > 1)
            yy += lh / 2;
        wrap(fb, small, in, yy, s->item[s->cursor].detail, TEXT_BODY, lh);
    }
    /* the hint band */
    pr_fill(fb, (PrRect){ 0, H - HINT_H, W, HINT_H }, BAND);
    pr_fill(fb, (PrRect){ 0, H - HINT_H, W, 1 }, EDGE);
    if (have_small)
        pr_hint_line(fb, small, W / 2, H - HINT_H / 2, s->hint, TEXT, 1);
}

/* the achievements screen (pr_camp.h PrAchScreen): sized from its icons
   (tester 2026-12-09: "bigger/bolder font", "much larger" on Global, "as big
   as possible" on Squads) */
void pr_camp_ach_draw(const PrAchScreen *a, const PrFont *tf, const PrFont *lf, const PrFont *xf, PrFrame *fb)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    const uint16_t edge = RGB(74, 93, 123), panel = RGB(8, 12, 16), boxc = RGB(24, 28, 41), dim = RGB(130, 140, 160); /* achievements_1.png */
    int th = tf ? tf->height : 16, nh = lf ? lf->height : 12;
    PrRect tab = { 8, 6, (tf ? pr_font_width(tf, a->title) : 100) + 28, th + 12 };
    int bhh = th + 12;
    PrRect p = { 8, tab.y + tab.h, fb->width - 16, fb->height - (tab.y + tab.h) - bhh - 12 };
    /* the file style: a strip with the slanted tab, as Options */
    PrRect strip = { p.x, tab.y + 5, p.w, tab.h - 7 };
    pr_fill(fb, strip, RGB(33, 40, 57));
    frame_rect(fb, strip, 1, edge);
    file_tab(fb, strip.x, strip.w, strip.y, strip.h, tf, a->title, edge, p.w);
    pr_fill(fb, p, panel);
    frame_rect(fb, p, 2, edge);
    /* the icon size: the pack's (two sizes per page) */
    int isz = 38;
    for (int b = 0; b < a->nbox && isz == 38; b++)
        for (int k = 0; k < a->box[b].n; k++)
            if (a->box[b].icon[k] && a->pack) {
                GdImage im;
                gd_pack_image_at(a->pack, a->box[b].icon[k] - 1, &im);
                isz = im.width + 2;
                break;
            }
    const int gap = 4;
    int maxn = 0;
    for (int b = 0; b < a->nbox; b++)
        if (a->box[b].n > maxn)
            maxn = a->box[b].n;
    int per = a->per_row > 0 ? a->per_row : 4, rows = (a->nbox + per - 1) / per;
    int hgap = 6, vgap = 8;
    int bw = maxn * (isz + gap) - gap + 12;
    int fitw = (p.w - 12 - (per - 1) * hgap) / per; /* boxes as wide as the panel allows */
    if (fitw > bw)
        bw = fitw;
    int bh = nh + isz + 18;
    int top = p.y + (p.h - rows * bh - (rows - 1) * vgap) / 2;
    PrRect sel_r = { 0, 0, 0, 0 };
    for (int b = 0; b < a->nbox; b++) {
        int row = b / per, col = b % per, in_row = row == rows - 1 ? a->nbox - row * per : per;
        int rw = in_row * bw + (in_row - 1) * hgap;
        PrRect r = { p.x + (p.w - rw) / 2 + col * (bw + hgap), top + row * (bh + vgap), bw, bh };
        pr_fill(fb, r, boxc);
        frame_rect(fb, r, a->box[b].current ? 2 : 1, a->box[b].current ? RGB(255, 255, 49) : edge);
        if (lf) { /* every name in one small font, as the game's */
            const PrFont *f = a->name ? a->name : pr_font_width(lf, a->box[b].name) > r.w - 10 && xf ? xf : lf;
            int nw = pr_font_width(f, a->box[b].name);
            text_bold(fb, f, r.x + (r.w - nw) / 2, r.y + 5 + (lf->height - f->height) / 2, a->box[b].name, RGB(240, 242, 248));
        }
        int iy = r.y + nh + 11;
        if (a->box[b].locked) {
            const PrFont *f = xf ? xf : lf;
            if (f) {
                int lw = pr_font_width(f, a->locked);
                pr_font_draw(fb, f, r.x + (r.w - lw) / 2, iy + (isz - f->height) / 2, a->locked, dim, all);
            }
            continue;
        }
        int rowx = r.x + (r.w - (a->box[b].n * (isz + gap) - gap)) / 2;
        for (int k = 0; k < a->box[b].n; k++) {
            PrRect ir = { rowx + k * (isz + gap), iy, isz, isz };
            pr_fill(fb, ir, RGB(8, 10, 16));
            if (a->box[b].icon[k] && a->pack) {
                GdImage im;
                gd_pack_image_at(a->pack, a->box[b].icon[k] - 1, &im);
                blit(a->pack, a->box[b].icon[k] - 1, ir.x + (isz - im.width) / 2, ir.y + (isz - im.height) / 2, fb);
            }
            int coin = a->box[b].earned[k] ? a->coin_on : a->coin_off;
            if (coin && a->pack) {
                GdImage cm;
                gd_pack_image_at(a->pack, coin - 1, &cm);
                blit(a->pack, coin - 1, ir.x + ir.w - cm.width + 2, ir.y + ir.h - cm.height + 2, fb);
            }
            pr_fill(fb, (PrRect){ ir.x, ir.y + ir.h - 1, ir.w, 1 }, a->box[b].earned[k] ? RGB(222, 199, 140) : RGB(60, 68, 84)); /* a line under the picture */
            if (b == a->sel_box && k == a->sel_icon)
                sel_r = ir;
        }
    }
    /* the selected icon: a yellow frame; its tip unless L1 turned it off */
    if (sel_r.w) {
        frame_rect(fb, (PrRect){ sel_r.x - 2, sel_r.y - 2, sel_r.w + 4, sel_r.h + 4 }, 2, RGB(255, 226, 80));
        if (!a->info_off && lf && xf && a->tip_title[0]) {
            /* the text in the title's font, not bold */
            const PrFont *df = lf;
            int ww = 300;
            char lines[5][480];
            int nl = split_lines(df, a->tip_text, ww - 20, lines, 5);
            int tth = 10 + lf->height + 6 + nl * (df->height + 3) + 10;
            int tx = sel_r.x + sel_r.w + 8, ty = sel_r.y;
            if (tx + ww > fb->width - 4)
                tx = sel_r.x - 8 - ww;
            if (ty + tth > fb->height - 4)
                ty = fb->height - 4 - tth;
            PrRect tb = { tx, ty, ww, tth };
            pr_fill(fb, tb, RGB(8, 10, 16));
            frame_rect(fb, tb, 2, RGB(235, 238, 245));
            text_bold(fb, lf, tb.x + 10, tb.y + 10, a->tip_title, RGB(255, 255, 255));
            for (int i = 0; i < nl; i++)
                pr_font_draw(fb, df, tb.x + 10, tb.y + 16 + lf->height + i * (df->height + 3), lines[i], RGB(214, 218, 226), all);
        }
    }
    /* the tabs (left), the buttons' hint (middle), Close (right); the strip
       behind them cleared (the calling screen's hints showed through) */
    int by = p.y + p.h + 6;
    pr_fill(fb, (PrRect){ 0, p.y + p.h, fb->width, fb->height - (p.y + p.h) }, RGB(6, 8, 12));
    int x = p.x;
    for (int t = 0; t < 2; t++) {
        int w = (tf ? pr_font_width(tf, a->tab[t]) : 40) + 28;
        PrRect r = { x, by, w, bhh };
        pr_fill(fb, r, RGB(20, 26, 40));
        frame_rect(fb, r, t == a->tab_on ? 2 : 1, t == a->tab_on ? RGB(200, 230, 200) : edge);
        if (tf)
            text_bold(fb, tf, r.x + 14, r.y + 6, a->tab[t], RGB(255, 255, 255));
        x += w + 4;
    }
    int cw = (tf ? pr_font_width(tf, a->close) : 40) + 28;
    PrRect cr = { p.x + p.w - cw, by, cw, bhh };
    pr_fill(fb, cr, RGB(20, 26, 40));
    frame_rect(fb, cr, 1, edge);
    if (tf)
        text_bold(fb, tf, cr.x + 14, cr.y + 6, a->close, RGB(255, 255, 255));
    if (a->hint[0] && xf)
        pr_hint_line(fb, xf, (x + cr.x) / 2, by + bhh / 2, a->hint, RGB(226, 230, 238), 1);
}

/* a line of the Statistics page: the words end at x, the number follows */
static void stat_line(PrFrame *fb, const PrFont *f, int x, int y, char t[2][120])
{
    const PrRect all = { 0, 0, fb->width, fb->height };
    pr_font_draw(fb, f, x - pr_font_width(f, t[0]), y, t[0], RGB(222, 226, 234), all);
    pr_font_draw(fb, f, x + 7, y, t[1], RGB(255, 255, 255), all);
}

static void stat_pic(const PrStatScreen *a, const PrStatPic *p, int cx, int bottom, PrFrame *fb)
{
    if (p->img && a->pack)
        blit_part(a->pack, p->img - 1, cx - p->w / 2, bottom - p->h, p->sx, p->sy, p->w, p->h, fb);
}

/* one medal of its strip, its middle at (cx, cy); returns its width */
static int stat_medal(const PrStatScreen *a, int k, int frame, int cx, int cy, PrFrame *fb)
{
    GdImage im;
    if (!a->medal[k] || !a->pack)
        return 0;
    gd_pack_image_at(a->pack, a->medal[k] - 1, &im);
    int w = im.width / 5;
    blit_part(a->pack, a->medal[k] - 1, cx - w / 2, cy - im.height / 2, frame * w, 0, w, im.height, fb);
    return w;
}

/* "Victories:" and the three medals with their numbers, in the middle of r */
static void stat_wins(const PrStatScreen *a, const PrFont *f, PrRect r, int cy, const int won[3], PrFrame *fb)
{
    const PrRect all = { 0, 0, fb->width, fb->height };
    char n[3][48];
    int w = pr_font_width(f, a->vic) + 4;
    for (int k = 0; k < 3; k++) {
        snprintf(n[k], sizeof n[k], "%d", won[k]);
        w += 18 + pr_font_width(f, n[k]) + (k < 2 ? 8 : 0);
    }
    int x = r.x + (r.w - w) / 2, y = pr_text_y_centred(f, cy);
    pr_font_draw(fb, f, x, y, a->vic, RGB(222, 226, 234), all);
    x += pr_font_width(f, a->vic) + 4;
    for (int k = 0; k < 3; k++) {
        stat_medal(a, k, 3, x + 8, cy, fb); /* the game's: the orange ones */
        pr_font_draw(fb, f, x + 18, y, n[k], RGB(255, 255, 255), all);
        x += 18 + pr_font_width(f, n[k]) + 8;
    }
}

/* a column's box with its button on the upper edge; returns the button's lower edge */
static int stat_box(PrFrame *fb, const PrFont *f, PrRect r, const char *btn, uint16_t edge)
{
    const uint16_t boxc = RGB(24, 28, 41);
    pr_fill(fb, r, boxc);
    frame_rect(fb, r, 1, edge);
    if (!btn)
        return r.y;
    PrRect b = { r.x + 28, r.y - 11, r.w - 56, 23 };
    pr_fill(fb, b, boxc);
    frame_rect(fb, b, 1, edge);
    pr_hint_line(fb, f, b.x + b.w / 2, b.y + b.h / 2, btn, RGB(255, 255, 255), 1);
    return b.y + b.h;
}

static void stat_centred(PrFrame *fb, const PrFont *f, PrRect r, int y, const char *t, uint16_t c)
{
    const PrFont *g = fit(f, t, r.w - 4);
    pr_font_draw(fb, g, r.x + (r.w - pr_font_width(g, t)) / 2, y + (f->height - g->height) / 2, t, c, r);
}

/* the column between the words and the values of N rows in R: X, farther right
   for longer words */
static int stat_x(const PrFont *f, PrRect r, int x, char (*t)[2][120], int n)
{
    int lw = 0, vw = 0;
    for (int k = 0; k < n; k++) {
        int a = pr_font_width(f, t[k][0]), b = pr_font_width(f, t[k][1]);
        lw = a > lw ? a : lw;
        vw = b > vw ? b : vw;
    }
    if (r.x + 5 + lw > x)
        x = r.x + 5 + lw;
    return x + 7 + vw > r.x + r.w - 3 && x > r.x + r.w * 66 / 100 ? r.x + r.w - 3 - 7 - vw : x; /* the values stay in the box */
}

/* the squad's box and the pilot's */
static void stat_squad_pilot(const PrStatScreen *a, const PrFont *lf, const PrFont *xf, PrRect c, PrFrame *fb)
{
    const uint16_t edge = RGB(74, 93, 123), white = RGB(255, 255, 255);
    const int lh = xf->height + 1, ph = 24 + 50 + 4 * lh;
    PrRect q = { c.x, c.y + 11, c.w, c.h - 11 - ph - 18 }, p = { c.x, c.y + c.h - ph, c.w, ph };
    stat_box(fb, xf, q, a->squad_btn, edge);
    int y = q.y + 64;
    for (int m = 0; m < 3; m++)
        stat_pic(a, &a->mech[m], q.x + q.w / 2 + (m - 1) * 54, y, fb);
    y += 3;
    stat_centred(fb, lf, q, y, a->squad, white);
    y += lf->height + 13;
    if (a->squad_medal[0] >= 0) { /* the rail: the medals and the coins */
        PrRect rail = { q.x + q.w / 2 - 68, y - 4, 136, 8 };
        pr_fill(fb, rail, RGB(16, 20, 30));
        frame_rect(fb, rail, 1, edge);
        for (int k = 0; k < 3; k++) {
            int ci = a->squad_coin[k] ? a->coin_on : a->coin_off;
            GdImage im;
            stat_medal(a, k, a->squad_medal[k], q.x + q.w / 2 - 54 + k * 20, y, fb);
            if (!ci || !a->pack)
                continue;
            gd_pack_image_at(a->pack, ci - 1, &im);
            blit(a->pack, ci - 1, q.x + q.w / 2 + 11 + k * 21 - im.width / 2, y - im.height / 2, fb);
        }
    }
    y += 25;
    stat_wins(a, xf, q, y, a->squad_won, fb);
    y += 13;
    int sx = stat_x(xf, q, q.x + q.w * 58 / 100, (char (*)[2][120])a->squad_row, 3);
    for (int k = 0; k < 3; k++)
        stat_line(fb, xf, sx, y + k * lh, (char (*)[120])a->squad_row[k]);
    /* the pilot */
    stat_box(fb, xf, p, a->pilot_btn, edge);
    PrRect por = { p.x + 14, p.y + 18, 48, 48 };
    pr_fill(fb, por, RGB(74, 77, 84));
    if (a->pilot_img && a->pack) {
        GdImage im;
        gd_pack_image_at(a->pack, a->pilot_img - 1, &im);
        blit_part_clip(a->pack, a->pilot_img - 1, por.x + (por.w - im.width) / 2, por.y + por.h - 1 - im.height, 0, 0, im.width, im.height,
                       (PrRect){ por.x + 1, por.y + 1, por.w - 2, por.h - 2 }, fb);
    }
    frame_rect(fb, por, 1, edge);
    PrRect nr = { por.x + por.w + 4, por.y, p.x + p.w - 4 - (por.x + por.w + 4), por.h };
    const PrFont *nf = pr_font_width(lf, a->pilot) <= nr.w ? lf : xf;
    stat_centred(fb, nf, nr, pr_text_y_centred(nf, por.y + por.h / 2), a->pilot, white);
    sx = stat_x(xf, p, p.x + p.w * 58 / 100, (char (*)[2][120])a->pilot_row, 4);
    for (int k = 0; k < 4; k++)
        stat_line(fb, xf, sx, p.y + 70 + k * lh, (char (*)[120])a->pilot_row[k]);
}

void pr_camp_stats_draw(const PrStatScreen *a, const PrFont *tf, const PrFont *lf, const PrFont *xf, PrFrame *fb)
{
    const uint16_t edge = RGB(74, 93, 123), boxc = RGB(24, 28, 41), gold = F_SEL_EDGE, white = RGB(255, 255, 255);
    const uint16_t dark = RGB(16, 20, 24), grey = RGB(189, 190, 189), red = RGB(214, 16, 24), dim = RGB(66, 77, 99);
    if (!tf || !lf || !xf)
        return;
    g_fit[0] = lf, g_fit[1] = g_fit[2] = g_fit[3] = NULL, g_fit[4] = xf;
    PrRect tab = { 8, 4, pr_font_width(tf, a->title) + 28, tf->height + 12 };
    PrRect p = { 8, tab.y + tab.h, fb->width - 16, fb->height - (tab.y + tab.h) - 26 };
    PrRect strip = { p.x, tab.y + 5, p.w, tab.h - 7 }; /* the file style of the achievements page */
    pr_fill(fb, strip, RGB(33, 40, 57));
    frame_rect(fb, strip, 1, edge);
    file_tab(fb, strip.x, strip.w, strip.y, strip.h, tf, a->title, edge, p.w);
    pr_fill(fb, p, RGB(8, 12, 16));
    frame_rect(fb, p, 2, edge);
    const int gap = 8, cw = (p.w - 4 * gap) / 3, y0 = p.y + gap, hfull = p.h - 2 * gap, lh = xf->height + 1;
    PrRect col[3];
    for (int k = 0; k < 3; k++)
        col[k] = (PrRect){ p.x + gap + k * (cw + gap), y0, cw, hfull };

    /* the top scores */
    stat_box(fb, xf, col[0], NULL, edge);
    int ch = (hfull - 34) / PR_STAT_GAMES;
    for (int k = 0; k < PR_STAT_GAMES; k++) {
        PrRect r = { col[0].x + 29, col[0].y + 6 + k * ch, cw - 36, ch - 5 };
        int on = k == a->game_sel, lost = a->game[k].on && !a->game[k].victory, cx = r.x + r.w / 2;
        char t[180];
        snprintf(t, sizeof t, "#%d", a->game[k].no);
        pr_font_draw(fb, xf, col[0].x + 5, pr_text_y_centred(xf, r.y + r.h / 2), t, white, col[0]);
        pr_fill(fb, r, on ? RGB(82, 73, 49) : a->game[k].on && !lost ? boxc : dark);
        frame_rect(fb, r, on ? 2 : 1, on ? gold : a->game[k].on ? edge : dim);
        if (!a->game[k].on) {
            stat_centred(fb, xf, r, pr_text_y_centred(xf, r.y + r.h / 2), a->none, dim);
            continue;
        }
        uint16_t c = lost ? grey : white;
        stat_centred(fb, xf, r, r.y + 2, a->game[k].squad, c);
        for (int m = 0; m < 3; m++)
            stat_pic(a, &a->game[k].mech[m], cx + (m - 1) * 34, r.y + r.h - xf->height - 1, fb);
        if (lost) { /* the pictures darker, the word over them */
            PrRect d = { cx - 52, r.y + 3 + xf->height, 104, r.h - 2 * xf->height - 4 };
            for (int y = d.y; y < d.y + d.h; y++)
                for (int x = d.x; x < d.x + d.w; x++) {
                    uint16_t *q = &fb->pixels[y * fb->width + x];
                    uint16_t back = on ? RGB(82, 73, 49) : dark;
                    *q = *q == back ? back : (uint16_t)((*q >> 1) & 0x7BEF);
                }
            stat_centred(fb, xf, r, pr_text_y_centred(xf, d.y + d.h / 2), a->defeated, red);
        } else {
            stat_medal(a, a->game[k].medal, a->game[k].frame, r.x + 15, r.y + r.h / 2, fb);
            stat_medal(a, a->game[k].medal, a->game[k].frame, r.x + r.w - 15, r.y + r.h / 2, fb);
        }
        int y = r.y + r.h - xf->height - 1;
        pr_font_draw(fb, xf, r.x + 5, y, a->game[k].diff, c, r);
        snprintf(t, sizeof t, "%s %s", a->saved, a->game[k].score);
        pr_font_draw(fb, xf, r.x + r.w - 5 - pr_font_width(xf, t), y, t, c, r);
    }
    pr_hint_line(fb, xf, col[0].x + cw / 2, col[0].y + hfull - 14, a->filter, a->filter_on ? gold : white, 1);

    if (a->game_sel >= 0) { /* the chosen game */
        PrRect r = col[1];
        stat_box(fb, xf, r, NULL, gold);
        stat_centred(fb, lf, r, r.y + 6, a->game[a->game_sel].squad, white);
        int y = r.y + lf->height + 12;
        for (int m = 0; m < 3; m++, y += 54) {
            PrRect b = { r.x + 8, y + 18, r.w - 16, 16 };
            pr_fill(fb, b, RGB(8, 12, 16));
            frame_rect(fb, b, 1, edge);
            stat_pic(a, &a->det_mech[m], r.x + 34, y + 48, fb);
            for (int w = 0; w < 2; w++) {
                PrRect f = { r.x + 64 + w * 66, y + 5, 62, 42 };
                GdImage im;
                if (!a->det_weapon[2 * m + w] || !a->pack)
                    continue;
                gd_pack_image_at(a->pack, a->det_weapon[2 * m + w] - 1, &im);
                pr_fill(fb, f, RGB(33, 32, 41));
                blit(a->pack, a->det_weapon[2 * m + w] - 1, f.x + (f.w - im.width) / 2, f.y + (f.h - im.height) / 2, fb);
                frame_rect(fb, f, 1, edge);
            }
        }
        PrRect b = { r.x + 8, y + 18, r.w - 16, 16 };
        pr_fill(fb, b, RGB(8, 12, 16));
        frame_rect(fb, b, 1, edge);
        for (int m = 0; m < 3; m++) {
            PrRect f = { r.x + r.w / 2 - 24 + (m - 1) * 58, y + 2, 48, 48 };
            GdImage im;
            if (!a->det_pilot[m] || !a->pack)
                continue;
            pr_fill(fb, f, RGB(16, 20, 24));
            gd_pack_image_at(a->pack, a->det_pilot[m] - 1, &im);
            blit_part_clip(a->pack, a->det_pilot[m] - 1, f.x + (f.w - im.width) / 2, f.y + f.h - 1 - im.height, 0, 0, im.width, im.height,
                           (PrRect){ f.x + 1, f.y + 1, f.w - 2, f.h - 2 }, fb);
            frame_rect(fb, f, 1, edge);
        }
        y += 60;
        stat_centred(fb, lf, r, y, a->result, a->game[a->game_sel].victory ? white : red);
        y += lf->height + 5;
        int dx = stat_x(xf, r, r.x + r.w * 62 / 100, (char (*)[2][120])a->det, 4);
        for (int k = 0; k < 4; k++)
            stat_line(fb, xf, dx, y + k * lh, (char (*)[120])a->det[k]);
        stat_squad_pilot(a, lf, xf, col[2], fb);
    } else {
        stat_squad_pilot(a, lf, xf, col[1], fb);
        PrRect r = col[2];
        stat_box(fb, xf, r, NULL, edge);
        int y = r.y + 16, lx = stat_x(xf, r, r.x + r.w * 66 / 100, (char (*)[2][120])a->total, 7);
        stat_wins(a, xf, r, y, a->won, fb);
        y += 12;
        for (int k = 0; k < 7; k++) {
            if (k == 2) {
                pr_fill(fb, (PrRect){ r.x + 12, y + 5, r.w - 24, 1 }, edge);
                y += 11;
            }
            stat_line(fb, xf, lx, y, (char (*)[120])a->total[k]);
            y += lh;
        }
        pr_fill(fb, (PrRect){ r.x + 12, y + 5, r.w - 24, 1 }, edge);
        y += 11;
        int eh = (r.y + r.h - y - 2) / 3;
        for (int k = 0; k < 3; k++, y += eh) {
            PrRect w = { r.x + 4, y, r.w - 60, eh };
            char v[252];
            snprintf(v, sizeof v, "%s %s", a->enemy[k].stat[0], a->enemy[k].stat[1]);
            int ty = y + (eh - 3 * lh) / 2;
            stat_centred(fb, xf, w, ty, a->enemy[k].head, RGB(222, 226, 234));
            stat_centred(fb, xf, w, ty + lh, a->enemy[k].name, white);
            stat_centred(fb, xf, w, ty + 2 * lh, v, RGB(222, 226, 234));
            stat_pic(a, &a->enemy[k].pic, r.x + r.w - 32, y + (eh + a->enemy[k].pic.h) / 2, fb);
        }
    }
    pr_fill(fb, (PrRect){ 0, p.y + p.h, fb->width, fb->height - (p.y + p.h) }, RGB(6, 8, 12));
    pr_hint_line(fb, xf, fb->width / 2, p.y + p.h + 13, a->hint, white, 1);
}

/* The frame of the menu's pages as the Statistics page has it (tester
   2026-12-26: the Options and the Profiles "could be formatted better"): the
   title's file tab, one panel over the whole width; the panel */
PrRect pr_page_frame(PrFrame *fb, const PrFont *tf, const char *title)
{
    int h = tf ? tf->height : 16;
    PrRect p = { 8, 16 + h, fb->width - 16, fb->height - (16 + h) - 26 };
    PrRect strip = { p.x, 9, p.w, h + 5 };
    pr_fill(fb, strip, F_OFF_BAND);
    frame_rect(fb, strip, 1, F_OFF_EDGE);
    file_tab(fb, strip.x, strip.w, strip.y, strip.h, tf, title, F_OFF_EDGE, p.w);
    pr_fill(fb, p, S_PANEL);
    frame_rect(fb, p, 2, F_OFF_EDGE);
    pr_fill(fb, (PrRect){ 0, p.y + p.h, fb->width, fb->height - p.y - p.h }, RGB(6, 8, 12));
    return p;
}

/* a part of it as the game's Options page has them (VM picture 2026-12-22,
   vmclips/menus/options.png): a rule over it with a small file tab at its left,
   the name in the pixel font; the first y under it */
#define PART_H 22
static int page_part(PrFrame *fb, const PrFont *f, PrRect r, const char *name)
{
    PrRect band = { r.x, r.y, r.w, PART_H - 4 };
    pr_fill(fb, band, F_OFF_BAND);
    pr_fill(fb, (PrRect){ r.x, r.y + band.h, r.w, 1 }, F_OFF_EDGE);
    if (f && name[0])
        file_tab(fb, r.x, r.w, r.y, band.h, f, name, F_OFF_EDGE, r.w - 12);
    return r.y + PART_H;
}

/* ---- the Options page (pr_camp.h PrOptScreen) ----
   The game's look on a smaller screen: one panel with its title's file tab, two
   columns with a rule between them, a small file tab over each group, the labels
   in the pixel font, the checkbox left of its label, the row under the cursor a
   gold band. Under them, for the row under the cursor, what it does (the game
   shows that beside the mouse) */
#define OPT_X 10
#define OPT_Y 42
#define OPT_W 310 /* a column */
#define OPT_ROW 29
#define OPT_PITCH 32
#define OPT_TRACK 88 /* a slider */
#define OPT_ROWS0 6 /* the left column: six rows over two; the right: four over three */
#define OPT_H(g) (PART_H + 6 + OPT_PITCH * ((g) == 0 ? OPT_ROWS0 : (g) == 1 ? 5 : (g) == 2 ? 2 : 3) + 4)
#define OPT_TEXT_Y (OPT_Y + OPT_H(0) + OPT_H(2) + 2)

static int opt_col(int group) { return group & 1; } /* 0 Gameplay, 2 Controls; 1 Video, 3 Sound */
static PrRect opt_box(int g)
{
    return (PrRect){ OPT_X + opt_col(g) * OPT_W, /* the same places in Arabic (VM 2026-12-26) */
                     OPT_Y + (g > 1 ? OPT_H(g - 2) : 0), OPT_W, OPT_H(g) };
}

PrRect pr_opt_row(const PrOptScreen *o, int i)
{
    PrRect b = opt_box(o->item[i].group);
    int y = b.y + PART_H + 5;
    for (int k = 0; k < i; k++)
        y += o->item[k].group == o->item[i].group ? OPT_PITCH : 0;
    return (PrRect){ b.x + 5, y, b.w - 10, OPT_ROW };
}

int pr_opt_move(const PrOptScreen *o, int dx, int dy)
{
    if (o->sel < 0 || o->sel >= o->n)
        return o->sel;
    int c = opt_col(o->item[o->sel].group), y = pr_opt_row(o, o->sel).y, best = -1, bd = 0;
    if (dy) { /* column by column, each from the top; round the ends */
        int key = c * 1000 + y, next = -1, end = -1, bk = 0, ek = 0;
        for (int i = 0; i < o->n; i++) {
            int k = opt_col(o->item[i].group) * 1000 + pr_opt_row(o, i).y;
            if ((k - key) * dy > 0 && (next < 0 || (k - bk) * dy < 0))
                next = i, bk = k;
            if (end < 0 || (k - ek) * dy < 0)
                end = i, ek = k;
        }
        return next >= 0 ? next : end;
    }
    if (o->item[o->sel].kind == PR_OPT_SLIDER && !o->item[o->sel].dim)
        return o->sel;
    for (c += dx; dx && c >= 0 && c < 2 && best < 0; c += dx)
        for (int i = 0; i < o->n; i++) {
            int d = abs(pr_opt_row(o, i).y - y);
            if (opt_col(o->item[i].group) == c && (best < 0 || d < bd))
                best = i, bd = d;
        }
    return best >= 0 ? best : o->sel;
}

void pr_opt_draw(const PrOptScreen *o, const PrFont *tf, const PrFont *bf, const PrFont *xf, const PrFont *df, const PrFont *hf, PrFrame *fb)
{
    const PrRect all = { 0, 0, fb->width, fb->height };
    const uint16_t white = RGB(255, 255, 255), grey = RGB(123, 126, 129);
    if (o->backdrop)
        memcpy(fb->pixels, o->backdrop, sizeof(uint16_t) * (size_t)(fb->width * fb->height));
    else
        pr_fill(fb, all, 0);
    const int rtl = pr_lang_rtl();
    g_fit[0] = df, g_fit[1] = hf, g_fit[2] = g_fit[3] = g_fit[4] = NULL; /* a long label: the smooth font */
    PrRect p = pr_page_frame(fb, tf, o->title);
    for (int g = 0; g < 4; g++)
        page_part(fb, bf, opt_box(g), o->group[g]);
    pr_fill(fb, (PrRect){ OPT_X + OPT_W - 1, OPT_Y, 1, OPT_TEXT_Y - OPT_Y }, F_OFF_EDGE);
    pr_fill(fb, (PrRect){ OPT_X, OPT_TEXT_Y - 1, 2 * OPT_W, 1 }, F_OFF_EDGE);
    for (int i = 0; i < o->n; i++) {
        PrRect r = pr_opt_row(o, i);
        int on = i == o->sel, kind = o->item[i].kind, cy = r.y + r.h / 2;
        uint16_t c = !o->item[i].dim ? white : on ? RGB(170, 170, 165) : grey;
        if (kind == PR_OPT_BUTTON) { /* a button: a box of its own */
            PrRect b = { r.x + 34, r.y, r.w - 68, r.h };
            pr_fill(fb, b, on ? F_SEL_BAND : RGB(24, 28, 41));
            frame_rect(fb, b, 2, on ? F_SEL_EDGE : F_OFF_EDGE);
            if (xf)
                pr_font_draw(fb, xf, b.x + (b.w - pr_font_width(xf, o->item[i].label)) / 2, pr_text_y_centred(xf, cy), o->item[i].label, c, b);
            continue;
        }
        if (on) {
            pr_fill(fb, r, F_SEL_BAND);
            frame_rect(fb, r, 2, F_SEL_EDGE);
        }
        int lx = r.x + (kind == PR_OPT_CHECK ? 38 : 12); /* from the row's own side */
        const PrFont *lf = fit(xf, o->item[i].label, kind == PR_OPT_CHECK ? r.w - 38 - 6 : r.w - 12 - OPT_TRACK - 18 - 8);
        if (lf)
            pr_font_draw(fb, lf, rtl ? 2 * r.x + r.w - lx - pr_font_width(lf, o->item[i].label) : lx, pr_text_y_centred(lf, cy), o->item[i].label, c, r);
        if (kind == PR_OPT_CHECK) {
            PrRect b = { rtl ? r.x + r.w - 12 - 18 : r.x + 12, cy - 9, 18, 18 };
            pr_fill(fb, b, S_PANEL);
            frame_rect(fb, b, 2, c);
            if (o->item[i].on)
                pr_fill(fb, (PrRect){ b.x + 4, b.y + 4, b.w - 8, b.h - 8 }, c);
            continue;
        }
        PrRect t = { rtl ? r.x + 18 : r.x + r.w - 18 - OPT_TRACK, cy - 6, OPT_TRACK, 12 };
        pr_fill(fb, t, 0);
        frame_rect(fb, t, 2, c);
        int mx = o->item[i].max > 0 ? o->item[i].max : 1, pos = o->item[i].pos < 0 ? 0 : o->item[i].pos > mx ? mx : o->item[i].pos;
        int kx = t.x + 3 + (t.w - 6 - 9) * pos / mx;
        pr_fill(fb, (PrRect){ kx, t.y - 4, 9, t.h + 8 }, on ? F_SEL_EDGE : c);
        for (int side = 0; on && !o->item[i].dim && side < 2; side++) /* Left / Right: an arrow while there is more that way */
            for (int q = -6; q <= 6 && (side ? pos < mx : pos > 0); q++) {
                int span = 7 - (q < 0 ? -q : q);
                pr_fill(fb, (PrRect){ side ? t.x + t.w + 5 : t.x - 5 - span, cy + q, span, 1 }, F_SEL_EDGE);
            }
    }
    const char *tip = o->sel >= 0 && o->sel < o->n ? o->item[o->sel].tip : "";
    if (df && tip[0]) { /* what it does, in the middle of its place */
        int h = p.y + p.h - 2 - OPT_TEXT_Y, w = 2 * OPT_W - 44, n = count_lines(df, tip, w), lh = n > 0 && n * (df->height + 3) > h ? h / n : df->height + 3;
        for (int k = 0, y = OPT_TEXT_Y + (h - n * lh) / 2 + (lh - df->height) / 2; k < n; k++, y += lh) {
            char line[512];
            const char *next;
            snprintf(line, sizeof line, "%.*s", (int)centred_line(df, tip, w, &next), tip);
            pr_font_draw(fb, df, (fb->width - pr_font_width(df, line)) / 2, y, line, RGB(222, 226, 234), all);
            tip = next;
        }
    }
    if (hf)
        pr_hint_line(fb, hf, fb->width / 2, p.y + p.h + 13, o->hint, white, 1);
}

#define LANG_ROWS 6
int pr_langs_move(int sel, int dx, int dy)
{
    int c = sel / LANG_ROWS, r = sel % LANG_ROWS;
    if (pr_lang_rtl())
        dx = -dx;
    int to = (c + dx) * LANG_ROWS + r + dy;
    if (c + dx < 0 || c + dx > 2 || r + dy < 0 || r + dy >= LANG_ROWS)
        return sel;
    return to < PR_LANGS ? to : dx ? PR_LANGS - 1 : sel;
}

void pr_langs_draw(const PrLangScreen *l, const PrFont *tf, const PrFont *xf, const PrFont *hf, PrFrame *fb)
{
    /* the languages' own words: the game's page */
    static const char *const names[PR_LANGS] = { "English", "简体中文", "繁體中文", "Français", "Deutsch", "Italiano", "Polski", "Português (Brasil)",
                                                 "Русский", "Español (España)", "Español (Latino)", "日本語", "한국어", "Svenska", "ไทย", "Türkçe", "العربيه" };
    enum { BW = 142, BH = 30, PX = 154, PY = 36 };
    const uint16_t white = RGB(255, 255, 255);
    if (l->backdrop)
        memcpy(fb->pixels, l->backdrop, sizeof(uint16_t) * (size_t)(fb->width * fb->height));
    else
        pr_fill(fb, (PrRect){ 0, 0, fb->width, fb->height }, 0);
    PrRect p = { (fb->width - 3 * PX - 12) / 2, 124, 3 * PX + 12, LANG_ROWS * PY + 18 };
    int th = tf->height + 5;
    PrRect strip = { p.x, p.y - th - 2, p.w, th };
    pr_fill(fb, strip, F_OFF_BAND);
    frame_rect(fb, strip, 1, F_OFF_EDGE);
    file_tab(fb, strip.x, strip.w, strip.y, strip.h, tf, l->title, F_OFF_EDGE, p.w);
    pr_fill(fb, p, S_PANEL);
    frame_rect(fb, p, 2, F_OFF_EDGE);
    for (int i = 0; i < PR_LANGS; i++) {
        int c = i / LANG_ROWS, on = i == l->sel;
        PrRect r = { p.x + 12 + (pr_lang_rtl() ? 2 - c : c) * PX, p.y + 12 + i % LANG_ROWS * PY, BW, BH };
        pr_fill(fb, r, on ? F_SEL_BAND : RGB(20, 26, 40));
        frame_rect(fb, r, 2, on ? F_SEL_EDGE : F_OFF_EDGE);
        pr_font_draw(fb, xf, r.x + (r.w - pr_font_width(xf, names[i])) / 2, pr_text_y_centred(xf, r.y + r.h / 2), names[i], white, r);
    }
    pr_hint_line(fb, hf, fb->width / 2, p.y + p.h + 18, l->hint, white, 1);
}

/* ---- the Profiles page (pr_camp.h PrProfScreen) ---- */

char pr_name_letter(int x, int y, int low)
{
    static const char *const k_grid[PR_NAME_ROWS] = { "ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ .-'", "0123456789" };
    if (x < 0 || x >= PR_NAME_COLS || y < 0 || y >= PR_NAME_ROWS)
        return ' ';
    char c = k_grid[y][x];
    return low && c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static void prof_name_box(const PrProfScreen *a, const PrFont *tf, const PrFont *bf, const PrFont *xf, PrFrame *fb)
{
    const PrRect all = { 0, 0, fb->width, fb->height }, p = { 120, 116, 400, 246 };
    const uint16_t white = RGB(255, 255, 255);
    int top = file_box(fb, p, bf, a->name_title, 0);
    PrRect f = { p.x + 20, top + 14, p.w - 40, 34 };
    pr_fill(fb, f, 0);
    frame_rect(fb, f, 2, F_SEL_EDGE);
    const PrFont *nf = tf ? tf : xf;
    if (nf) {
        pr_font_draw(fb, nf, f.x + 10, pr_text_y_centred(nf, f.y + f.h / 2), a->name, white, all);
        if ((int)strlen(a->name) < a->name_max) /* where the next letter goes */
            pr_fill(fb, (PrRect){ f.x + 11 + pr_font_width(nf, a->name), f.y + f.h - 9, 10, 2 }, F_SEL_EDGE);
    }
    const int cw = 36, ch = 34, gx = p.x + (p.w - PR_NAME_COLS * cw) / 2, gy = f.y + f.h + 12;
    for (int y = 0; y < PR_NAME_ROWS; y++)
        for (int x = 0; x < PR_NAME_COLS; x++) {
            PrRect r = { gx + x * cw + 2, gy + y * ch + 2, cw - 4, ch - 4 };
            int on = x == a->name_x && y == a->name_y;
            char t[2] = { pr_name_letter(x, y, a->name_low), 0 };
            pr_fill(fb, r, on ? F_SEL_BAND : RGB(20, 26, 40));
            frame_rect(fb, r, on ? 2 : 1, on ? F_SEL_EDGE : F_OFF_EDGE);
            if (t[0] == ' ') /* the space: a low bar */
                pr_fill(fb, (PrRect){ r.x + 8, r.y + r.h - 10, r.w - 16, 2 }, white);
            else if (bf)
                pr_font_draw(fb, bf, r.x + (r.w - pr_font_width(bf, t)) / 2, pr_text_y_centred(bf, r.y + r.h / 2), t, white, all);
        }
}

/* one of the page's buttons: its glyph and its word in a frame, dim: no use now */
static void prof_button(PrFrame *fb, const PrFont *f, PrRect r, const char *key, const char *word, int dim)
{
    pr_fill(fb, r, RGB(24, 28, 41));
    frame_rect(fb, r, 1, dim ? RGB(41, 52, 74) : F_OFF_EDGE);
    if (!f)
        return;
    int gw = 18, w = gw + 6 + pr_font_width(f, word), x = r.x + (r.w - w) / 2, cy = r.y + r.h / 2;
    pr_glyph_draw_in(fb, f, (PrRect){ x, cy - 9, 18, 18 }, key, dim);
    pr_font_draw(fb, f, x + gw + 6, pr_text_y_centred(f, cy), word, dim ? RGB(82, 90, 107) : RGB(255, 255, 255), r);
}

void pr_prof_draw(const PrProfScreen *a, const PrFont *tf, const PrFont *bf, const PrFont *xf, const PrFont *hf, PrFrame *fb)
{
    const PrRect all = { 0, 0, fb->width, fb->height }, l = { 18, 50, 248, 394 }, d = { 274, 50, 348, 394 };
    const uint16_t white = RGB(255, 255, 255), grey = RGB(170, 176, 184);
    if (a->backdrop)
        memcpy(fb->pixels, a->backdrop, sizeof(uint16_t) * (size_t)(fb->width * fb->height));
    else
        pr_fill(fb, all, 0);
    PrRect p = pr_page_frame(fb, tf, a->title);
    pr_fill(fb, (PrRect){ 266, p.y + 2, 1, p.h - 4 }, F_OFF_EDGE); /* the list, a rule, the one under the cursor */
    for (int i = 0; i < a->n; i++) { /* six places */
        PrRect r = { l.x + 10, l.y + 10 + i * 61, l.w - 20, 54 };
        int on = i == a->sel, cy = r.y + r.h / 2, two = a->item[i].note[0] && hf && xf;
        pr_fill(fb, r, on ? F_SEL_BAND : RGB(20, 26, 40));
        frame_rect(fb, r, on ? 2 : 1, on ? F_SEL_EDGE : F_OFF_EDGE);
        PrRect m = { r.x + 12, cy - 9, 18, 18 };
        if (a->item[i].plus) {
            pr_fill(fb, (PrRect){ m.x, cy - 1, 18, 3 }, white);
            pr_fill(fb, (PrRect){ m.x + 8, cy - 8, 3, 17 }, white);
        } else { /* a filled square: in use */
            pr_fill(fb, m, S_PANEL);
            frame_rect(fb, m, 2, white);
            if (a->item[i].used)
                pr_fill(fb, (PrRect){ m.x + 4, cy - 5, 10, 10 }, white);
        }
        if (bf)
            text_bold_edged(fb, bf, r.x + 42, pr_text_y_centred(bf, two ? r.y + 17 : cy), a->item[i].label, white, 0);
        if (two)
            pr_font_draw(fb, hf, r.x + 42, pr_text_y_centred(hf, r.y + 36), a->item[i].note, on ? white : grey, all);
    }
    const PrFont *nf = tf ? tf : bf;
    if (nf) /* the name, large, as the squad's on the Statistics page */
        pr_font_draw(fb, nf, d.x + (d.w - pr_font_width(nf, a->head)) / 2, pr_text_y_centred(nf, d.y + 30), a->head, white, all);
    pr_fill(fb, (PrRect){ d.x + 20, d.y + 54, d.w - 40, 1 }, F_OFF_EDGE);
    for (int i = 0; i < a->nrow && xf; i++) {
        int y = d.y + 70 + i * 30;
        if (!a->row[i][1][0]) { /* a line of text */
            pr_font_draw(fb, xf, d.x + (d.w - pr_font_width(xf, a->row[i][0])) / 2, y, a->row[i][0], grey, all);
            continue;
        }
        pr_font_draw(fb, xf, d.x + 28, y, a->row[i][0], grey, all);
        pr_font_draw(fb, xf, d.x + d.w - 28 - pr_font_width(xf, a->row[i][1]), y, a->row[i][1], white, all);
    }
    if (a->act[0][0]) { /* the buttons */
        static const char *const key[3] = { "A", "Y", "X" };
        int n = 0, w;
        for (int k = 0; k < 3; k++)
            n += a->act[k][0] != '\0';
        w = (d.w - 20 - (n - 1) * 8) / n;
        for (int k = 0, x = d.x + 10; k < 3; k++)
            if (a->act[k][0]) {
                prof_button(fb, xf ? hf ? hf : xf : NULL, (PrRect){ x, d.y + d.h - 46, w, 36 }, key[k], a->act[k], a->act_dim >> k & 1);
                x += w + 8;
            }
    }
    if (a->name_on)
        prof_name_box(a, tf, bf, xf, fb);
    if (hf)
        pr_hint_line(fb, hf, fb->width / 2, p.y + p.h + 13, a->hint, white, 1);
}
