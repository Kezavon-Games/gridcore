/* gridcore present: the timeline's end screens and the pilots' news boxes
 * (pr_story.h). Sizes: the game's 1280 x 720 pictures at 2/3 (the full
 * height on our 480 rows); the portraits and the news boxes at 3/4. */
#include "pr_story.h"

#include <stdio.h>
#include <string.h>

#include "pr_camp.h"
#include "pr_glyph.h"

#define RGB(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
#define FILL RGB(8, 12, 16)     /* measured: all five pictures */
#define EDGE RGB(74, 93, 123)
#define CHOSEN RGB(222, 235, 206)
#define WHITE RGB(255, 255, 255)

/* a over b, a of 256 parts */
static uint16_t mix(uint16_t a, uint16_t b, int k)
{
    int q = 256 - k;
    return (uint16_t)((((a >> 11) * k + (b >> 11) * q) >> 8) << 11 | ((((a >> 5) & 63) * k + ((b >> 5) & 63) * q) >> 8) << 5 |
                      (((a & 31) * k + (b & 31) * q) >> 8));
}

static void frame1(PrFrame *fb, PrRect r, uint16_t c)
{
    pr_fill(fb, (PrRect){ r.x, r.y, r.w, 1 }, c);
    pr_fill(fb, (PrRect){ r.x, r.y + r.h - 1, r.w, 1 }, c);
    pr_fill(fb, (PrRect){ r.x, r.y, 1, r.h }, c);
    pr_fill(fb, (PrRect){ r.x + r.w - 1, r.y, 1, r.h }, c);
}

static void centred(PrFrame *fb, const PrFont *f, int cx, int cy, const char *t, uint16_t c)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    pr_font_draw(fb, f, cx - pr_font_width(f, t) / 2, pr_text_y_centred(f, cy), t, c, all);
}

/* the game's titles and names: the pixel font, bold */
static void centred_bold(PrFrame *fb, const PrFont *f, int cx, int cy, const char *t, uint16_t c)
{
    centred(fb, f, cx, cy, t, c);
    centred(fb, f, cx + 1, cy, t, c);
}

int pr_story_wrap(PrFrame *fb, const PrFont *f, int cx, int y, int w, int lh, const char *text, uint16_t color)
{
    char line[512];
    int n = 0;
    for (; *text; n++) {
        const char *next;
        while (*text == ' ')
            text++;
        snprintf(line, sizeof line, "%.*s", (int)pr_font_line(f, text, w, &next), text);
        if (fb)
            centred(fb, f, cx, y + n * lh, line, color);
        text = next;
    }
    return n;
}

/* a portrait in its double edge; the box is 4 pixels larger each way */
static void portrait(const GdPack *pack, int image, int x, int y, int w, int h, uint16_t edge, PrFrame *fb)
{
    pr_fill(fb, (PrRect){ x - 4, y - 4, w + 8, h + 8 }, FILL);
    frame1(fb, (PrRect){ x - 4, y - 4, w + 8, h + 8 }, edge);
    frame1(fb, (PrRect){ x - 2, y - 2, w + 4, h + 4 }, edge);
    if (pack && image)
        pr_camp_blit(pack, image - 1, x, y, fb);
}

enum { BOX_W = 230 };
int pr_story_pilot_box(const PrStoryPilot *p, const char *special, const char *skills, const PrFont *text, const PrFont *mid, int x, int y,
                       PrFrame *fb)
{
    int w = BOX_W, lh = text->height + 2;
    int lines = pr_story_wrap(NULL, text, 0, 0, w - 20, lh, p->special_text, 0);
    int ns = (p->skill[0][0] != '\0') + (p->skill[1][0] != '\0');
    int pw = strchr(p->special_text, PR_FONT_POWER) ? 8 : 0; /* the reactor box, the last line: room round it */
    int h = 16 + 20 + 20 + lines * lh + pw + (ns ? 22 + ns * lh : 0) + 8;
    if (!fb)
        return h;
    pr_fill(fb, (PrRect){ x, y, w, h }, FILL);
    frame1(fb, (PrRect){ x, y, w, h }, RGB(222, 199, 140));
    frame1(fb, (PrRect){ x + 1, y + 1, w - 2, h - 2 }, RGB(222, 199, 140));
    int cx = x + w / 2, cy = y + 16;
    centred(fb, mid, cx, cy, p->name, WHITE);
    cy += 22;
    const char *lb[2] = { special, skills };
    for (int k = 0; k < 2; k++) {
        if (k && !ns)
            break;
        int tw = pr_font_width(text, lb[k]);
        pr_fill(fb, (PrRect){ cx - tw / 2 - 40, cy, 30, 2 }, EDGE);
        pr_fill(fb, (PrRect){ cx + tw / 2 + 10, cy, 30, 2 }, EDGE);
        centred(fb, text, cx, cy, lb[k], EDGE);
        cy += lh + 2;
        if (!k)
        {
            char tx[sizeof p->special_text];
            snprintf(tx, sizeof tx, "%s", p->special_text);
            char *slots = strchr(tx, PR_FONT_POWER), box[8] = "";
            if (slots) {
                snprintf(box, sizeof box, "%.2s", slots);
                *slots = '\0';
                if (slots > tx && slots[-1] == '\n')
                    slots[-1] = '\0';
            }
            cy += pr_story_wrap(fb, text, cx, cy, w - 20, lh, tx, WHITE) * lh + 2;
            if (box[0]) {
                centred(fb, text, cx, cy + 4, box, WHITE);
                cy += lh + pw;
            }
        }
        else
            for (int j = 0; j < 2; j++)
                if (p->skill[j][0]) {
                    centred(fb, text, cx, cy, p->skill[j], WHITE);
                    cy += lh;
                }
    }
    return h;
}

/* the chosen pilot's box beside the portrait at px, py */
static void info_box(const PrStoryEnd *e, const PrStoryFonts *f, int px, int py, PrFrame *fb)
{
    const PrStoryPilot *p = &e->p[e->sel];
    int h = pr_story_pilot_box(p, e->lbl_special, e->lbl_skills, f->text, f->mid, 0, 0, NULL), x = px + 8;
    if (x + BOX_W > fb->width - 6)
        x = px - 110 - BOX_W;
    if (x < 6)
        x = 6;
    pr_story_pilot_box(p, e->lbl_special, e->lbl_skills, f->text, f->mid, x, py + h > fb->height - 6 ? fb->height - 6 - h : py, fb);
}

void pr_story_end_draw(const PrStoryEnd *e, const PrStoryFonts *f, int progress, PrFrame *fb)
{
    int W = fb->width, H = fb->height, y0 = e->n ? 100 : 107, y1 = e->n ? 412 : 373;
    int bg = 256 - progress * 3 / 4; /* to a quarter (31.4 to 8.0, 30.5 to 7.6) */
    for (int i = 0; i < W * H; i++)
        fb->pixels[i] = e->back ? e->keep_back ? e->back[i] : mix(e->back[i], 0, bg) : 0;
    /* the panel comes in from the left, its right end with an edge */
    int x = W * progress / 256;
    pr_fill(fb, (PrRect){ 0, y0, x, y1 - y0 }, FILL);
    pr_fill(fb, (PrRect){ 0, y0, x, 1 }, EDGE);
    pr_fill(fb, (PrRect){ 0, y1 - 1, x, 1 }, EDGE);
    if (x < W && x > 0)
        pr_fill(fb, (PrRect){ x - 1, y0, 1, y1 - y0 }, EDGE);
    static uint16_t under[640 * 480];
    int part = progress < 256 && W * H <= 640 * 480;
    if (part)
        memcpy(under, fb->pixels, sizeof(uint16_t) * (size_t)(W * H));
    /* the words and portraits stay in place and fade in */
    int cx = W / 2, y = y0 + 27;
    centred_bold(fb, f->title, cx, y, e->title, WHITE);
    if (e->n) {
        GdImage im = { 0 };
        for (int k = 0; k < e->n && !im.width; k++)
            if (e->p[k].image && e->pack)
                gd_pack_image_at(e->pack, e->p[k].image - 1, &im);
        int pw = im.width ? im.width : 92, ph = im.height ? im.height : 92, step = pw + 14;
        if (e->n * step > W - 16) /* many: closer, as the game's six; more: they overlap */
            step = (W - 16 - pw) / (e->n > 1 ? e->n - 1 : 1);
        if (step > pw + 14)
            step = pw + 14;
        int x0 = cx - ((e->n - 1) * step + pw) / 2, py = y0 + 51;
        for (int k = 0; k <= e->n; k++) { /* the chosen one last: its edge whole */
            int i = k < e->n ? k : e->sel;
            if (k < e->n && i == e->sel)
                continue;
            portrait(e->pack, e->p[i].image, x0 + i * step, py, pw, ph, i == e->sel ? CHOSEN : EDGE, fb);
        }
        y = py + ph + 22;
        centred(fb, f->text, cx, y, e->ask, WHITE);
        pr_hint_line(fb, f->small, cx, y + 26, e->hint, WHITE, 1);
        y += 48;
    } else {
        centred(fb, f->text, cx, y0 + 84, e->none, WHITE);
        pr_hint_line(fb, f->small, cx, y0 + 112, e->hint, WHITE, 1);
        y = y0 + 175;
    }
    pr_fill(fb, (PrRect){ cx - 50, y, 100, 1 }, EDGE);
    centred_bold(fb, f->title, cx, y + 21, e->civ, WHITE);
    centred(fb, f->text, cx, y + 47, e->time, WHITE);
    centred(fb, f->text, cx, y + 64, e->islands, WHITE);
    if (part)
        for (int i = 0; i < W * H; i++)
            if (fb->pixels[i] != under[i])
                fb->pixels[i] = mix(fb->pixels[i], under[i], progress);
    if (e->info && e->n && !part)
        info_box(e, f, cx + 60, y0 + 40, fb);
}

void pr_story_credits_draw(const GdPack *pack, int stars, const PrStoryLine *l, int n, int scroll, const PrStoryFonts *f,
                           const char *hint, int hint_y, int hint_corner, PrFrame *fb)
{
    if (stars >= 0) /* -1: the picture stays under the lines */
        pr_fill(fb, (PrRect){ 0, 0, fb->width, fb->height }, RGB(8, 12, 8));
    if (pack && stars > 0)
        pr_camp_blit(pack, stars - 1, 0, 0, fb);
    for (int i = 0; i < n; i++) {
        int y = l[i].y - scroll;
        if (y < -20 || y > fb->height + 20)
            continue;
        if (l[i].kind == PR_STORY_LABEL || l[i].kind == PR_STORY_SMALL)
            centred(fb, l[i].kind == PR_STORY_LABEL ? f->text : f->small, fb->width / 2, y, l[i].text, WHITE);
        else
            centred_bold(fb, f->title, fb->width / 2, y, l[i].text, WHITE);
    }
    if (hint && hint[0]) {
        int w = pr_hint_line(fb, f->small, 0, 0, hint, WHITE, 0);
        pr_hint_line(fb, f->small, hint_corner ? fb->width - 14 - w / 2 : fb->width / 2, hint_y, hint, WHITE, 1);
    }
}

void pr_story_news_draw(const GdPack *pack, const PrStoryNews *w, const PrStoryFonts *f, PrFrame *fb)
{
    int W = fb->width, lh = f->text->height + 2;
    /* the game's box: 478 of 1280 wide; ours a little wider for the larger words */
    int bw = 380, x = (W - bw) / 2, y, h;
    uint16_t tc = w->good ? RGB(107, 239, 90) : RGB(247, 81, 74);
    if (w->skill[0]) {
        int lines = pr_story_wrap(NULL, f->text, 0, 0, bw - 40, lh, w->text, 0);
        h = 176 + lines * lh + 26;
        y = (fb->height - h) / 2;
        pr_fill(fb, (PrRect){ x, y, bw, h }, FILL);
        frame1(fb, (PrRect){ x, y, bw, h }, EDGE);
        centred_bold(fb, f->title, x + bw / 2, y + 26, w->title, tc);
        pr_fill(fb, (PrRect){ x + 49, y + 43, 94, 94 }, FILL);
        frame1(fb, (PrRect){ x + 49, y + 43, 94, 94 }, EDGE);
        if (w->image)
            pr_camp_blit(pack, w->image - 1, x + 50, y + 44, fb);
        int cx = x + bw * 68 / 100;
        centred(fb, f->text, cx, y + 70, w->sub, WHITE);
        int sw = pr_font_width(f->mid, w->skill) + 20;
        PrRect sb = { cx - sw / 2, y + 86, sw, 36 };
        pr_fill(fb, sb, RGB(33, 40, 57));
        frame1(fb, sb, EDGE);
        centred(fb, f->mid, cx, sb.y + sb.h / 2, w->skill, WHITE);
        pr_story_wrap(fb, f->text, x + bw / 2, y + 156, bw - 40, lh, w->text, WHITE);
        pr_hint_line(fb, f->small, x + bw / 2, y + h - 20, w->hint, WHITE, 1);
        return;
    }
    int cx = x + 116 + (bw - 116) / 2, lines = pr_story_wrap(NULL, f->text, 0, 0, bw - 140, lh, w->text, 0);
    h = 60 + lines * lh + 48;
    if (h < 168)
        h = 168;
    y = 177;
    pr_fill(fb, (PrRect){ x, y, bw, h }, FILL);
    frame1(fb, (PrRect){ x, y, bw, h }, EDGE);
    centred_bold(fb, f->title, x + bw / 2, y + 24, w->title, tc);
    pr_fill(fb, (PrRect){ x + 17, y + 29, 94, 94 }, FILL);
    frame1(fb, (PrRect){ x + 17, y + 29, 94, 94 }, EDGE);
    if (w->image)
        pr_camp_blit(pack, w->image - 1, x + 18, y + 30, fb);
    pr_story_wrap(fb, f->text, cx, y + 54, bw - 140, lh, w->text, WHITE);
    pr_hint_line(fb, f->small, cx, y + h - 26, w->hint, WHITE, 1);
}

/* the words from x to the right, wrapped at w pixels; fb NULL: measure */
static int wrap_left(PrFrame *fb, const PrFont *f, int x, int y, int w, int lh, const char *text, uint16_t color)
{
    char line[512], all_of_it[1600];
    int n = 0;
    PrRect all = { 0, 0, 640, 480 };
    snprintf(all_of_it, sizeof all_of_it, "%s", text);
    for (char *c = all_of_it; *c; c++)
        if (*c == '\n')
            *c = ' ';
    for (const char *s = all_of_it, *next; *s; s = next) {
        while (*s == ' ')
            s++;
        snprintf(line, sizeof line, "%.*s", (int)pr_font_line(f, s, w, &next), s);
        if (fb && line[0])
            pr_font_draw(fb, f, x + pr_font_lead(f, line, w), y + n * lh, line, color, all);
        n += line[0] != '\0';
    }
    return n;
}

void pr_story_office_draw(const GdPack *pack, int office, int ceo, const char *title, const char *line, const char *cont, const char *back,
                          const PrStoryFonts *f, PrFrame *fb)
{
    GdImage im, ci = { 0 };
    gd_pack_image_at(pack, office - 1, &im);
    /* the game's 1008 x 528 picture at 0.6; the place: 97 of 720 rows */
    PrRect p = { (fb->width - im.width) / 2, 74, im.width, im.height };
    frame1(fb, (PrRect){ p.x - 2, p.y - 2, p.w + 4, p.h + 4 }, EDGE);
    frame1(fb, (PrRect){ p.x - 1, p.y - 1, p.w + 2, p.h + 2 }, EDGE);
    pr_camp_blit(pack, office - 1, p.x, p.y, fb);
    /* the title's band: rows 131 to 177, dark (nine tenths), its ends fade out over 60 px */
    PrRect b = { p.x, p.y + 21, p.w, 29 };
    for (int y = b.y; y < b.y + b.h; y++)
        for (int x = b.x; x < b.x + b.w; x++) {
            int e = x - b.x < b.x + b.w - 1 - x ? x - b.x : b.x + b.w - 1 - x;
            int k = (e >= 60 ? 60 : e) * 230 / 60;
            uint16_t *d = &fb->pixels[y * fb->width + x];
            *d = mix(y == b.y || y == b.y + b.h - 1 ? EDGE : RGB(8, 16, 24), *d, k);
        }
    centred_bold(fb, f->title, fb->width / 2, b.y + b.h / 2, title, WHITE);
    /* the CEO's portrait at the lower left, the words' box beside it */
    if (ceo)
        gd_pack_image_at(pack, ceo - 1, &ci);
    int px = p.x + 16, py = p.y + p.h - 18 - ci.height, tx = px + ci.width + 2, tw = p.x + p.w - 14 - tx;
    int lh = f->text->height + 3, n = wrap_left(NULL, f->text, 0, 0, tw - 24, lh, line, 0), h = n * lh + 18;
    PrRect t = { tx, py + ci.height / 2 - h / 2, tw, h };
    pr_fill(fb, t, FILL);
    frame1(fb, t, EDGE);
    frame1(fb, (PrRect){ t.x + 1, t.y + 1, t.w - 2, t.h - 2 }, EDGE);
    wrap_left(fb, f->text, t.x + 12, t.y + 9, tw - 24, lh, line, WHITE);
    if (ceo) {
        pr_fill(fb, (PrRect){ px - 2, py - 2, ci.width + 4, ci.height + 4 }, EDGE);
        pr_camp_blit(pack, ceo - 1, px, py, fb);
    }
    int cw = pr_font_width(f->title, cont) + 74, ch = f->title->height + 10;
    pr_camp_cont_tab(fb, (PrRect){ p.x + p.w + 2 - cw, p.y + p.h + 2, cw, ch }, f->title, cont);
    if (back && back[0]) { /* ours: the way back, at the left under the picture */
        char h[144];
        snprintf(h, sizeof h, "B: %s", back);
        pr_hint_line(fb, f->text, p.x + 50, p.y + p.h + 2 + ch / 2, h, WHITE, 1);
    }
}
