/* gridcore presentation: controller button glyphs (pr_glyph.h). */
#include "pr_glyph.h"
#include "pr_words.h"

int pr_hints_off;

#include <stdio.h>
#include <string.h>

#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
#define INK RGB(20, 22, 28)
#define PLATE RGB(58, 64, 78)
#define PLATE_EDGE RGB(150, 158, 176)
#define PLATE_TEXT RGB(236, 238, 244)

typedef struct {
    const char *name, *label;
    int kind; /* 0 round face button, 1 plate, 2 cross (D-pad) */
    uint16_t color;
    int arms; /* the cross: 1 up/down lit, 2 left/right lit, 3 all */
} Glyph;

static const Glyph GLYPHS[] = {
    /* the Miyoo Mini's own button colours (tester 2026-11-29: A red, B yellow,
       X blue, Y green); the black / purple model: an option later */
    { "A", "A", 0, RGB(222, 64, 56), 0 },     { "B", "B", 0, RGB(236, 192, 48), 0 },
    { "X", "X", 0, RGB(64, 140, 230), 0 },    { "Y", "Y", 0, RGB(96, 186, 72), 0 },
    { "L1", "L1", 1, 0, 0 },                  { "R1", "R1", 1, 0, 0 },
    { "L2", "L2", 1, 0, 0 },                  { "R2", "R2", 1, 0, 0 },
    { "SELECT", "SELECT", 1, 0, 0 },          { "SEL", "SELECT", 1, 0, 0 },
    { "START", "START", 1, 0, 0 },            { "MENU", "MENU", 1, 0, 0 },
    { "UP / DOWN", "", 2, 0, 1 },             { "LEFT / RIGHT", "", 2, 0, 2 },
    { "D-PAD", "", 2, 0, 3 },
};

/* a name ending in "~" is the same badge for a held button (tester
   2026-12-03: "a good way to signal the distinction between SEL and SEL
   (hold)"): drawn filled, light with dark letters */
static const Glyph *find(const char *name)
{
    size_t n = strlen(name);
    if (n > 1 && name[n - 1] == '~')
        n--;
    for (size_t i = 0; i < sizeof GLYPHS / sizeof GLYPHS[0]; i++)
        if (strlen(GLYPHS[i].name) == n && strncmp(GLYPHS[i].name, name, n) == 0)
            return &GLYPHS[i];
    return NULL;
}

static int held(const char *name)
{
    size_t n = strlen(name);
    return n > 1 && name[n - 1] == '~';
}

int pr_glyph_known(const char *name)
{
    return find(name) != NULL;
}

int pr_glyph_height(const PrFont *f)
{
    /* tester 2026-12-02: the letter touched the disc's edge (B): 6 px of
       disc on each side of the capitals; even, so the letter centres */
    int h = f ? (f->ascent - f->cap_top) + 12 : 18;
    h += h & 1;
    return h < 16 ? 16 : h;
}

int pr_text_y_centred(const PrFont *f, int cy)
{
    int cap = f->ascent - f->cap_top;
    return cy - cap / 2 - f->cap_top - (cap & 1);
}

int pr_glyph_width(const PrFont *f, const char *name)
{
    const Glyph *g = find(name);
    if (!g)
        return 0;
    int h = pr_glyph_height(f);
    if (g->kind == 0 || g->kind == 2)
        return h;
    return (f ? pr_font_width(f, g->label) : 6 * (int)strlen(g->label)) + 10;
}

/* a filled disc of diameter d at (x, y) (top left) */
static void disc(PrFrame *fb, int x, int y, int d, uint16_t c)
{
    int r2 = d * d; /* in half pixels: (2dx+1-d)^2 + (2dy+1-d)^2 <= d^2 */
    for (int dy = 0; dy < d; dy++) {
        int y2 = (2 * dy + 1 - d) * (2 * dy + 1 - d), x0 = -1, x1 = -1;
        for (int dx = 0; dx < d; dx++)
            if ((2 * dx + 1 - d) * (2 * dx + 1 - d) + y2 <= r2) {
                if (x0 < 0)
                    x0 = dx;
                x1 = dx;
            }
        if (x0 >= 0)
            pr_fill(fb, (PrRect){ x + x0, y + dy, x1 - x0 + 1, 1 }, c);
    }
}

/* the x at which text's ink is centred on the span [x, x + d) (tester
   2026-12-01: the A and B letters drifted apart between screens; the cause:
   two draw paths centred the advance width, which holds the letter's side
   spacing, and one had a + 1 fix for the B only; now both centre the ink) */
static int ink_centred_x(const PrFont *f, const char *text, int x, int d)
{
    int i0, i1;
    if (pr_font_ink(f, text, &i0, &i1) < 0)
        return x + (d - pr_font_width(f, text)) / 2;
    /* the ink's centre (i0 + i1) / 2 on the span's centre (2x + d - 1) / 2 */
    int twice = 2 * x + d - 1 - (i0 + i1);
    return twice >= 0 ? twice / 2 : -((-twice + 1) / 2);
}

/* a plate with corners cut by one pixel */
static void plate(PrFrame *fb, int x, int y, int w, int h, uint16_t fill, uint16_t edge)
{
    pr_fill(fb, (PrRect){ x + 1, y, w - 2, h }, edge);
    pr_fill(fb, (PrRect){ x, y + 1, w, h - 2 }, edge);
    pr_fill(fb, (PrRect){ x + 1, y + 1, w - 2, h - 2 }, fill);
}

int pr_glyph_draw(PrFrame *fb, const PrFont *f, int x, int cy, const char *name)
{
    const Glyph *g = find(name);
    if (g && pr_hints_off) /* a backdrop: no button shortcuts */
        return pr_glyph_width(f, name);
    if (!g)
        return 0;
    int h = pr_glyph_height(f), w = pr_glyph_width(f, name), y = cy - h / 2;
    PrRect all = { 0, 0, fb->width, fb->height };
    if (g->kind == 0) {
        disc(fb, x, y, h, RGB(12, 14, 18));
        disc(fb, x + 1, y + 1, h - 2, g->color);
        if (f) {
            pr_font_draw(fb, f, ink_centred_x(f, g->label, x, h), pr_text_y_centred(f, cy), g->label, INK, all);
        }
    } else if (g->kind == 1) {
        /* a hold ("L1~"): the plate filled light, dark letters, as the HUD's
           badges (tester 2026-12-16: "L1 (in hold style)" on the hint line) */
        int hl = held(name);
        plate(fb, x, y + 1, w, h - 2, hl ? PLATE_TEXT : PLATE, PLATE_EDGE);
        if (f)
            pr_font_draw(fb, f, x + 5, pr_text_y_centred(f, cy), g->label, hl ? INK : PLATE_TEXT, all);
    } else {
        int t = h / 3, m = x + (h - t) / 2;
        uint16_t lit = PLATE_TEXT, off = PLATE_EDGE;
        pr_fill(fb, (PrRect){ m, y, t, h }, (g->arms & 1) ? lit : off);
        pr_fill(fb, (PrRect){ x, cy - t / 2, h, t }, (g->arms & 2) ? lit : off);
        pr_fill(fb, (PrRect){ m, cy - t / 2, t, t }, PLATE);
    }
    return w;
}

void pr_glyph_draw_in(PrFrame *fb, const PrFont *f, PrRect r, const char *name, int dim)
{
    const Glyph *g = find(name);
    if (g && pr_hints_off)
        return;
    if (!g)
        return;
    PrRect all = { 0, 0, fb->width, fb->height };
    int cy = r.y + r.h / 2;
    if (g->kind == 0) {
        int d = r.h, x = r.x + (r.w - d) / 2;
        disc(fb, x, r.y, d, RGB(12, 14, 18));
        disc(fb, x + 1, r.y + 1, d - 2, dim ? RGB(90, 94, 104) : g->color);
        if (f) {
            pr_font_draw(fb, f, ink_centred_x(f, g->label, x, d), pr_text_y_centred(f, cy), g->label, INK, all);
        }
    } else if (g->kind == 1) {
        int h = held(name) && !dim; /* held: the plate light, the letters dark */
        plate(fb, r.x, r.y, r.w, r.h, dim ? RGB(40, 44, 52) : h ? PLATE_TEXT : PLATE, dim ? RGB(84, 88, 98) : PLATE_EDGE);
        if (f) {
            const char *t = r.w < pr_font_width(f, g->label) + 4 ? g->name : g->label;
            int tw = pr_font_width(f, t);
            pr_font_draw(fb, f, r.x + (r.w - tw) / 2, pr_text_y_centred(f, cy), t, dim ? RGB(120, 124, 132) : h ? PLATE : PLATE_TEXT, all);
        }
    } else { /* the D-pad */
        int h = r.h, t = h / 3, x = r.x + (r.w - h) / 2;
        uint16_t c = dim ? RGB(90, 94, 104) : PLATE_TEXT;
        pr_fill(fb, (PrRect){ x + (h - t) / 2, r.y, t, h }, c);
        pr_fill(fb, (PrRect){ x, cy - t / 2, h, t }, c);
        pr_fill(fb, (PrRect){ x + (h - t) / 2, cy - t / 2, t, t }, PLATE);
    }
}

/* the segment s (len n) as text: copy */
static void seg_copy(char *out, size_t cap, const char *s, size_t n)
{
    if (n >= cap)
        n = cap - 1;
    memcpy(out, s, n);
    out[n] = '\0';
}

/* one segment: measure or draw at x; returns its width */
static int segment(PrFrame *fb, const PrFont *f, int x, int cy, const char *seg, uint16_t color, int draw)
{
    PrRect all = { 0, 0, fb ? fb->width : 0, fb ? fb->height : 0 };
    int off = seg[0] == '!'; /* "!A: Select": a button with nothing to do here, greyed (the game's; VM 2026-12-24) */
    if (off)
        seg++, color = RGB(120, 124, 132);
    const char *colon = strstr(seg, ": ");
    char keys[192] = "";
    if (colon)
        seg_copy(keys, sizeof keys, seg, (size_t)(colon - seg));
    /* the keys: buttons joined by " OR " (all must be buttons) */
    char names[4][72];
    int nn = 0, ok = colon != NULL;
    for (char *k = keys; ok && *k && nn < 4;) {
        char *or = strstr(k, " OR ");
        size_t len = or ? (size_t)(or - k) : strlen(k);
        seg_copy(names[nn], sizeof names[nn], k, len);
        if (!pr_glyph_known(names[nn])) {
            /* "B OR CONTINUE": the button, then the words "OR CONTINUE" */
            if (nn > 0)
                break;
            ok = 0;
            break;
        }
        nn++;
        k += len;
        if (or)
            k += 4;
    }
    if (!ok || nn == 0) {
        if (draw)
            pr_font_draw(fb, f, x, pr_text_y_centred(f, cy), seg, color, all);
        return pr_font_width(f, seg);
    }
    int w = 0;
    for (int i = 0; i < nn; i++) {
        if (i > 0) {
            if (draw)
                pr_font_draw(fb, f, x + w, pr_text_y_centred(f, cy), "/", color, all);
            w += pr_font_width(f, "/") + 3;
        }
        int gw = pr_glyph_width(f, names[i]);
        if (draw && off)
            pr_glyph_draw_in(fb, f, (PrRect){ x + w, cy - pr_glyph_height(f) / 2, gw, pr_glyph_height(f) }, names[i], 1);
        else if (draw)
            pr_glyph_draw(fb, f, x + w, cy, names[i]);
        w += gw + 3;
    }
    /* the words of a key list that stopped at a non-button ("OR CONTINUE") */
    size_t used = 0;
    {
        const char *k = keys;
        for (int i = 0; i < nn; i++) {
            const char *or = strstr(k, " OR ");
            size_t len = or ? (size_t)(or - k) : strlen(k);
            k += len;
            if (or && i + 1 < nn)
                k += 4;
        }
        used = (size_t)(k - keys);
    }
    char words[288];
    if (keys[used])
        snprintf(words, sizeof words, "%s: %s", keys + used + 1, pr_word(colon + 2));
    else
        snprintf(words, sizeof words, "%s", pr_word(colon + 2)); /* our fixed hints; a text of the game is in its language already */
    w += 2;
    /* "TAP / HOLD" (tester 2026-11-28: show a button's tap and hold actions;
       "let's test it out"): the tap's words, a dim "- Hold", the hold's words */
    char *hold = strstr(words, " / ");
    if (hold) {
        *hold = '\0';
        hold += 3;
        uint16_t dim = (uint16_t)((color >> 1) & 0x7BEFu);
        int ty = pr_text_y_centred(f, cy);
        int tw = pr_font_width(f, words), hw = pr_font_width(f, " - Hold "); /* the fonts have no middle dot */
        if (draw) {
            pr_font_draw(fb, f, x + w, ty, words, color, all);
            pr_font_draw(fb, f, x + w + tw, ty, " - Hold ", dim, all);
            pr_font_draw(fb, f, x + w + tw + hw, ty, hold, color, all);
        }
        return w + tw + hw + pr_font_width(f, hold);
    }
    if (draw)
        pr_font_draw(fb, f, x + w, pr_text_y_centred(f, cy), words, color, all);
    return w + pr_font_width(f, words);
}

int pr_hint_gap = 16; /* pixels between the hints; smaller for one line of long words */
int pr_hint_line(PrFrame *fb, const PrFont *f, int cx, int cy, const char *hint, uint16_t color, int draw)
{
    if (!f || !hint || !hint[0] || pr_hints_off)
        return 0;
    const int gap = pr_hint_gap;
    char seg[480];
    int total = 0, n = 0;
    for (int pass = draw ? 0 : 1; pass < 2; pass++) {
        /* pass 0 measures (to centre), pass 1 draws (or only measures) */
        int x = cx - total / 2, w = 0;
        n = 0;
        for (const char *s = hint; *s;) {
            const char *e = strstr(s, "    ");
            size_t len = e ? (size_t)(e - s) : strlen(s);
            seg_copy(seg, sizeof seg, s, len);
            if (seg[0]) {
                if (n++)
                    w += gap;
                w += segment(fb, f, x + w, cy, seg, color, pass == 1 && draw);
            }
            s += len;
            while (*s == ' ')
                s++;
        }
        total = w;
    }
    return total;
}
