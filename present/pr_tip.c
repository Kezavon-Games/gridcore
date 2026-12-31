#include "pr_tip.h"
#include "pr_lang.h"

#include <stdio.h>
#include <string.h>

#include "pr_glyph.h"
#include "pr_text.h"

enum { FRAME = 4, PAD = 9, WRAP = 206, LINE = 17, HALF = 9 /* an empty line */, ARROW_L = 14, SHADOW = 4, RING = 10 };
enum { P_LINE = 1, P_GROW = 8, P_RING = 16, P_READY = 16 + RING, GROW_STEPS = 6 };
#define YELLOW 0xFFE6u /* #FFFF30 */
#define WHITE 0xFFFFu
#define BODY 0xEF7Du

/* the width of the first N bytes of S: words and button pictures */
static int run_width(const PrFont *f, const char *s, size_t n)
{
    char b[240];
    int w = 0;
    size_t i = 0;
    while (i < n) {
        size_t e = i + (s[i] == '\1');
        int glyph = s[i] == '\1';
        while (e < n && s[e] != '\1')
            e++;
        size_t from = i + (size_t)glyph, len = e - from;
        if (len >= sizeof b)
            len = sizeof b - 1;
        memcpy(b, s + from, len);
        b[len] = '\0';
        w += glyph ? pr_glyph_width(f, b) : pr_font_width(f, b);
        i = glyph && e < n ? e + 1 : e;
    }
    return w;
}

static void run_draw(PrFrame *fb, const PrFont *f, int x, int y, const char *s, uint16_t color)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    char b[240];
    while (*s) {
        int glyph = *s == '\1';
        s += glyph;
        size_t len = strcspn(s, "\1");
        snprintf(b, sizeof b, "%.*s", (int)len, s);
        if (glyph)
            x += pr_glyph_draw(fb, f, x, y + f->cap_top + (f->ascent - f->cap_top) / 2, b);
        else
            x += pr_font_draw(fb, f, x, y, b, color, all);
        s += len + (size_t)(glyph && s[len]);
    }
}

static void wrap(PrTip *t, const char *s)
{
    while (*s && t->n < PR_TIP_LINES) {
        size_t end = strcspn(s, "\n"), fit = 0;
        while (fit < end) {
            size_t i = fit;
            while (i < end && s[i] == ' ')
                i++;
            if (i < end)
                i += pr_lang_word(s + i);
            if (i > end)
                i = end;
            if (fit && run_width(t->font, s, i) > WRAP)
                break;
            fit = i;
        }
        size_t len = fit;
        while (len > 0 && s[len - 1] == ' ')
            len--;
        snprintf(t->line[t->n++], sizeof t->line[0], "%.*s", (int)len, s);
        s += fit;
        while (*s == ' ')
            s++;
        if (*s == '\n')
            s++;
    }
}

static int line_h(const char *l)
{
    return *l ? LINE : HALF;
}

void pr_tip_layout(PrTip *t, const PrFont *bold, const PrFont *font, const char *title, const char *text, const char *dismiss, int place, int x, int y, int keep)
{
    memset(t, 0, sizeof *t);
    t->bold = bold;
    t->font = font;
    t->keep = keep;
    snprintf(t->title, sizeof t->title, "%s", title);
    snprintf(t->dismiss, sizeof t->dismiss, "%s", dismiss);
    wrap(t, text);
    int w = pr_font_width(bold, t->title), h = (t->title[0] ? LINE + 4 : 0) + (keep ? 0 : LINE + 8);
    for (int i = 0; i < t->n; i++) {
        int lw = run_width(font, t->line[i], strlen(t->line[i]));
        w = lw > w ? lw : w;
        h += line_h(t->line[i]);
    }
    w += 2 * (PAD + FRAME);
    h += 2 * (PAD + FRAME) - 2;
    enum { SW = 640, SH = 480, EDGE = 6 };
    t->ax = x;
    t->ay = y;
    PrRect b = { 0, 0, w, h };
    if (place == PR_TIP_UNDER) {
        t->arrow = 3;
        b.x = x - w / 2;
        b.y = y + ARROW_L + 2;
    } else {
        int off = place == PR_TIP_TILE ? 14 : 2; /* from a unit's middle to the arrow's point */
        t->arrow = 1;
        b.x = x + off + ARROW_L;
        b.y = y - h / 2 + (place == PR_TIP_TILE ? 6 : 0);
        t->ax = x + off;
        if (b.x + w > SW - EDGE) { /* no room at the right: on the left */
            t->arrow = 2;
            t->ax = x - off;
            b.x = t->ax - ARROW_L - w;
        }
        if (b.x < EDGE) /* no room at all (it cannot happen with a board's tile) */
            b.x = EDGE, t->arrow = 0;
        if (place == PR_TIP_TILE && t->arrow && y - h / 2 < EDGE && y + 24 + ARROW_L + h < SH - EDGE && y < 75) { /* the top tile: under it */
            t->arrow = 3;
            t->ax = x;
            t->ay = y + 22;
            b.x = x - w / 2;
            b.y = t->ay + ARROW_L;
        }
    }
    if (b.x + w > SW - EDGE)
        b.x = SW - EDGE - w;
    if (b.x < EDGE)
        b.x = EDGE;
    if (b.y + h > SH - EDGE)
        b.y = SH - EDGE - h;
    if (b.y < EDGE)
        b.y = EDGE;
    t->box = b;
    if (t->arrow == 1 || t->arrow == 2) { /* the arrow stays on the box's side */
        int lo = b.y + 14, hi = b.y + h - 14;
        t->ay = t->ay < lo ? lo : t->ay > hi ? hi : t->ay;
    } else if (t->arrow == 3) {
        int lo = b.x + 14, hi = b.x + w - 14;
        t->ax = t->ax < lo ? lo : t->ax > hi ? hi : t->ax;
    }
    int x0 = b.x, y0 = b.y, x1 = b.x + w + SHADOW, y1 = b.y + h + SHADOW;
    if (t->arrow == 1)
        x0 = t->ax;
    if (t->arrow == 2)
        x1 = t->ax + 1 > x1 ? t->ax + 1 : x1;
    if (t->arrow == 3)
        y0 = t->ay;
    if (x1 > SW)
        x1 = SW;
    if (y1 > SH)
        y1 = SH;
    t->all = (PrRect){ x0, y0, x1 - x0, y1 - y0 };
}

int pr_tip_phase(const PrTip *t, int open, int closing)
{
    if (closing >= 0) {
        if (closing >= PR_TIP_CLOSE_MS)
            return 0;
        int left = PR_TIP_CLOSE_MS - 1 - closing, half = PR_TIP_CLOSE_MS * 6 / 10; /* the box shrinks, then the line */
        return left >= PR_TIP_CLOSE_MS - half ? P_GROW + (left - (PR_TIP_CLOSE_MS - half)) * GROW_STEPS / half
                                              : P_LINE + left * GROW_STEPS / (PR_TIP_CLOSE_MS - half);
    }
    if (open < PR_TIP_LINE_MS)
        return P_LINE + (open < 0 ? 0 : open) * GROW_STEPS / PR_TIP_LINE_MS;
    if (open < PR_TIP_OPEN_MS)
        return P_GROW + (open - PR_TIP_LINE_MS) * GROW_STEPS / (PR_TIP_OPEN_MS - PR_TIP_LINE_MS);
    if (t->keep || open >= PR_TIP_READY_MS)
        return P_READY;
    return P_RING + (open - PR_TIP_OPEN_MS) * RING / (PR_TIP_READY_MS - PR_TIP_OPEN_MS);
}

/* R darker: keep of 16 parts of the picture stay */
static void shade(PrFrame *fb, PrRect r, unsigned keep)
{
    for (int y = r.y < 0 ? 0 : r.y; y < r.y + r.h && y < fb->height; y++)
        for (int x = r.x < 0 ? 0 : r.x; x < r.x + r.w && x < fb->width; x++) {
            uint16_t *p = &fb->pixels[y * fb->width + x];
            unsigned v = *p, rb = (v & 0xF81Fu) * keep >> 4, g = (v & 0x07E0u) * keep >> 4;
            *p = (uint16_t)((rb & 0xF81Fu) | (g & 0x07E0u));
        }
}

static void arrow(const PrTip *t, PrFrame *fb)
{
    for (int i = 0; i < 7; i++) { /* the head */
        PrRect r = t->arrow == 3 ? (PrRect){ t->ax - i, t->ay + i, 2 * i + 1, 1 }
                                 : (PrRect){ t->arrow == 1 ? t->ax + i : t->ax - i, t->ay - i, 1, 2 * i + 1 };
        pr_fill(fb, r, YELLOW);
    }
    if (t->arrow == 3)
        pr_fill(fb, (PrRect){ t->ax - 2, t->ay + 7, 5, t->box.y - t->ay - 7 }, YELLOW);
    else if (t->arrow == 1)
        pr_fill(fb, (PrRect){ t->ax + 7, t->ay - 2, t->box.x - t->ax - 7, 5 }, YELLOW);
    else
        pr_fill(fb, (PrRect){ t->box.x + t->box.w, t->ay - 2, t->ax - 6 - t->box.x - t->box.w, 5 }, YELLOW);
}

void pr_tip_draw(const PrTip *t, PrFrame *fb, int phase)
{
    PrRect b = t->box;
    if (phase <= 0)
        return;
    if (phase < P_GROW) {
        int w = b.w * phase / GROW_STEPS;
        pr_fill(fb, (PrRect){ b.x + (b.w - w) / 2, b.y + b.h / 2, w, 1 }, WHITE);
        return;
    }
    if (phase < P_RING) {
        int h = b.h * (phase - P_GROW + 1) / (GROW_STEPS + 1);
        PrRect r = { b.x, b.y + (b.h - h) / 2, b.w, h < 3 ? 3 : h };
        pr_fill(fb, r, WHITE);
        pr_fill(fb, (PrRect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, 0);
        return;
    }
    shade(fb, (PrRect){ b.x + b.w, b.y + SHADOW, SHADOW, b.h }, 8);
    shade(fb, (PrRect){ b.x + SHADOW, b.y + b.h, b.w - SHADOW, SHADOW }, 8);
    shade(fb, b, 2);
    pr_fill(fb, (PrRect){ b.x, b.y, b.w, FRAME }, YELLOW);
    pr_fill(fb, (PrRect){ b.x, b.y + b.h - FRAME, b.w, FRAME }, YELLOW);
    pr_fill(fb, (PrRect){ b.x, b.y, FRAME, b.h }, YELLOW);
    pr_fill(fb, (PrRect){ b.x + b.w - FRAME, b.y, FRAME, b.h }, YELLOW);
    if (t->arrow)
        arrow(t, fb);
    PrRect all = { 0, 0, fb->width, fb->height };
    int x = b.x + FRAME + PAD, y = b.y + FRAME + PAD - 3;
    if (t->title[0]) {
        pr_font_draw(fb, t->bold, x, y, t->title, WHITE, all);
        y += LINE + 4;
    }
    for (int i = 0; i < t->n; i++) {
        run_draw(fb, t->font, x, y, t->line[i], BODY);
        y += line_h(t->line[i]);
    }
    if (t->keep)
        return;
    int cx = b.x + b.w / 2, cy = b.y + b.h - FRAME - PAD - 6;
    if (phase >= P_READY) {
        int gw = pr_glyph_width(t->font, "A"), w = gw + 6 + pr_font_width(t->font, t->dismiss);
        pr_glyph_draw(fb, t->font, cx - w / 2, cy, "A");
        pr_font_draw(fb, t->font, cx - w / 2 + gw + 6, pr_text_y_centred(t->font, cy), t->dismiss, WHITE, all);
        return;
    }
    static const int8_t dot[RING][2] = { { 0, -7 }, { 4, -6 }, { 7, -2 }, { 7, 2 }, { 4, 6 }, { 0, 7 }, { -4, 6 }, { -7, 2 }, { -7, -2 }, { -4, -6 } };
    for (int i = 0; i <= phase - P_RING && i < RING; i++)
        pr_fill(fb, (PrRect){ cx + dot[i][0] - 1, cy + dot[i][1] - 1, 2, 2 }, WHITE);
}
