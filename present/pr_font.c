/* gridcore present: converted bitmap fonts. See pr_font.h. */
#include "pr_font.h"
#include "pr_lang.h"
#include "pr_text.h"

#include <stdio.h>
#include <string.h>

/* the characters of the pack's strip font/KEY+ (tools/convert/pack.py
   FONT_MORE, the same order): the letters of the page Customize */
static const uint16_t MORE[PR_FONT_MORE] = { 0xA1, 0xBF, 0x20AC, 0xB0, 0xAA, 0xA8, 0xB4, 0xDF, 0xE1, 0xE9, 0xED, 0xF3,
                                             0xFA, 0xFF, 0xE7, 0xF1, 0xC1, 0xC9, 0xCD, 0xD3, 0xDA, 0x178, 0xC7, 0xD1 };

/* the alpha (0 to 15) of glyph row r (0 = the first glyph row), column ix */
static int alpha_at(const GdImage *im, int r, int ix)
{
    if (im->flags & GD_IMAGE_ALPHA4) {
        int stride = (im->width + 1) / 2;
        uint8_t b = im->mask[(size_t)(r + 1) * (size_t)stride + (size_t)(ix >> 1)];
        return ix & 1 ? b & 15 : b >> 4;
    }
    int stride = (im->width + 7) / 8;
    return im->mask[(size_t)(r + 1) * (size_t)stride + (size_t)(ix >> 3)] & (0x80 >> (ix & 7)) ? 15 : 0;
}

/* the next character of a UTF-8 text: its place in the font (from
   PR_FONT_CHARS on: in the second strip), or -1 and its glyph G from the
   language files; '?' for one that no file has */
static int next_char(const PrFont *f, const char **text, PrGlyph *g)
{
    uint32_t c = pr_utf8(text);
    if (pr_lang_glyph(f->lang, c, 1, g) == 0)
        return -1;
    if (c >= 32 && c <= 126)
        return (int)c - 32;
    if (c == 0xA0) /* a space where no line ends */
        return 0;
    for (int k = 0; k < PR_FONT_MORE && f->more_w > 0; k++)
        if (MORE[k] == c)
            return PR_FONT_CHARS + k;
    return pr_lang_glyph(f->lang, c, 0, g) == 0 ? -1 : '?' - 32;
}

int pr_font_load(PrFont *f, const GdPack *pack, const char *key)
{
    char name[48];
    GdAnim an;
    memset(f, 0, sizeof *f);
    snprintf(name, sizeof name, "font:%s", key);
    if (gd_pack_find_anim(pack, name, &an) < 0 || an.frame_w <= 0)
        return -1;
    gd_pack_image_at(pack, an.image, &f->im);
    if (f->im.height < 2 || f->im.width < an.frame_w * PR_FONT_CHARS)
        return -1;
    f->cell_w = an.frame_w;
    f->height = f->im.height - 1;
    f->ascent = an.pos_x2;
    f->lang = pr_lang_font(key);
    for (int k = 0; k < PR_FONT_CHARS; k++)
        f->adv[k] = (uint8_t)(f->im.pixels[k * f->cell_w] >> 11);
    int e = 'E' - 32;
    f->cap_top = -1;
    for (int r = 0; r < f->height && f->cap_top < 0; r++)
        for (int c = 0; c < f->cell_w; c++) {
            int ix = e * f->cell_w + c;
            if (alpha_at(&f->im, r, ix) >= 8) {
                f->cap_top = r;
                break;
            }
        }
    if (f->cap_top < 0)
        f->cap_top = 0;
    snprintf(name, sizeof name, "font:%s+", key); /* an older pack has none */
    if (gd_pack_find_anim(pack, name, &an) >= 0 && an.frame_w > 0) {
        gd_pack_image_at(pack, an.image, &f->more);
        if (f->more.height == f->im.height && f->more.width >= an.frame_w * PR_FONT_MORE) {
            f->more_w = an.frame_w;
            for (int k = 0; k < PR_FONT_MORE; k++)
                f->adv[PR_FONT_CHARS + k] = (uint8_t)(f->more.pixels[k * f->more_w] >> 11);
        }
    }
    return 0;
}

static char g_power_label[24] = "REACTOR";
void pr_font_power_label(const char *label) { snprintf(g_power_label, sizeof g_power_label, "%s", label); }

enum { SLOT_W = 16, SLOT_H = 7, SLOT_GAP = 3, POWER_PAD = 5 };
static int power_slots(const char *p) { return p[0] == PR_FONT_POWER && p[1] >= '1' && p[1] <= '9' ? p[1] - '0' : 0; }
static int power_width(const PrFont *f, int n) { return POWER_PAD + pr_font_width(f, g_power_label) + 6 + n * (SLOT_W + SLOT_GAP) - SLOT_GAP + POWER_PAD; }
static void fill_in(PrFrame *fb, int x, int y, int w, int h, uint16_t c, PrRect clip)
{
    int x1 = x + w < clip.x + clip.w ? x + w : clip.x + clip.w, y1 = y + h < clip.y + clip.h ? y + h : clip.y + clip.h;
    x = x > clip.x ? x : clip.x, y = y > clip.y ? y : clip.y;
    if (x < x1 && y < y1)
        pr_fill(fb, (PrRect){ x, y, x1 - x, y1 - y }, c);
}
static void slot_draw(PrFrame *fb, int x, int y, int w, PrRect clip) /* a flat oval, as upg_ovals (pr_camp.c) */
{
    fill_in(fb, x + 2, y, w - 4, SLOT_H, 0x8E1C, clip);
    fill_in(fb, x, y + 2, w, SLOT_H - 4, 0x8E1C, clip);
    fill_in(fb, x + 1, y + 1, w - 2, SLOT_H - 2, 0x8E1C, clip);
    fill_in(fb, x + 2, y + 1, w - 4, SLOT_H - 2, 0x0861, clip);
    fill_in(fb, x + 1, y + 2, w - 2, SLOT_H - 4, 0x0861, clip);
}
static void power_draw(PrFrame *fb, const PrFont *f, int x, int y, int n, PrRect clip)
{
    const uint16_t edge = 0x4B31, in = 0x10A4; /* the Upgrades page's box edge and an empty slot */
    int w = power_width(f, n), h = f->ascent - f->cap_top + 8, ty = y;
    y += (f->cap_top + f->ascent) / 2 - h / 2; /* round the capitals, the same space over and under them */
    fill_in(fb, x, y, w, h, edge, clip);
    fill_in(fb, x + 1, y + 1, w - 2, h - 2, in, clip);
    pr_font_draw(fb, f, x + POWER_PAD, ty, g_power_label, 0xC618, clip);
    x += w - POWER_PAD - n * (SLOT_W + SLOT_GAP) + SLOT_GAP;
    y += (h - SLOT_H) / 2;
    for (int i = 0; i < n; i++, x += SLOT_W + SLOT_GAP)
        slot_draw(fb, x, y, SLOT_W, clip);
}

void pr_font_power_strip(PrFrame *fb, const PrFont *f, PrRect r, const char *text)
{
    int n = power_slots(text), w = SLOT_W, room = r.w - 4 - pr_font_width(f, g_power_label) - 4 - 4;
    if (!n)
        return;
    if (n * (w + SLOT_GAP) - SLOT_GAP > room)
        w = (room + SLOT_GAP) / n - SLOT_GAP;
    w = w < 6 ? 6 : w;
    pr_fill(fb, r, 0x10A4);
    pr_fill(fb, (PrRect){ r.x, r.y, r.w, 1 }, 0x4B31);
    int cy = r.y + 1 + (r.h - 1) / 2;
    pr_font_draw(fb, f, r.x + 4, cy - (f->cap_top + f->ascent) / 2, g_power_label, 0xC618, r);
    for (int i = 0; i < n; i++)
        slot_draw(fb, r.x + r.w - 4 - (n - i) * (w + SLOT_GAP) + SLOT_GAP, cy - SLOT_H / 2, w, r);
}

static void (*g_watch)(const char *text, int cut);
void pr_font_watch(void (*fn)(const char *text, int cut)) { g_watch = fn; }

int pr_font_width(const PrFont *f, const char *text)
{
    int w = 0;
    PrGlyph g;
    for (const char *p = pr_lang_visual(text); *p && *p != '\n';) {
        int n = power_slots(p);
        if (n)
            w += power_width(f, n), p += 2;
        else {
            int k = next_char(f, &p, &g);
            w += k < 0 ? g.adv : f->adv[k];
        }
    }
    return w;
}

size_t pr_font_line(const PrFont *f, const char *text, int w, const char **next)
{
    char buf[512];
    size_t fit = 0, at = 0;
    while (text[at] && text[at] != '\n') {
        size_t end = at;
        while (text[end] == ' ')
            end++;
        if (!text[end] || text[end] == '\n') { /* only spaces are left */
            at = end;
            break;
        }
        end += pr_lang_word(text + end);
        if (end >= sizeof buf)
            break;
        memcpy(buf, text, end);
        buf[end] = '\0';
        if (fit && pr_font_width(f, buf) > w)
            break;
        fit = at = end;
    }
    if (!fit && !at && text[0] && text[0] != '\n') /* a word longer than the buffer */
        fit = at = pr_lang_word(text);
    const char *p = text + (at > fit ? at : fit);
    while (*p == ' ')
        p++;
    if (*p == '\n')
        p++;
    *next = p;
    return fit;
}

int pr_font_lead(const PrFont *f, const char *line, int w) { return pr_lang_rtl() ? w - pr_font_width(f, line) : 0; }

int pr_font_ink(const PrFont *f, const char *text, int *x0, int *x1)
{
    int x = 0, lo = -1, hi = -1;
    PrGlyph g;
    for (const char *p = pr_lang_visual(text); *p && *p != '\n';) {
        int k = next_char(f, &p, &g), more = k >= PR_FONT_CHARS, cell = k < 0 ? g.w : more ? f->more_w : f->cell_w;
        for (int c = 0; c < cell; c++)
            for (int r = 0; r < (k < 0 ? g.h : f->height); r++)
                if ((k < 0 ? g.bits[r * ((g.w + 1) / 2) + c / 2] >> (c & 1 ? 0 : 4) & 15
                           : alpha_at(more ? &f->more : &f->im, r, (more ? k - PR_FONT_CHARS : k) * cell + c)) >= 8) {
                    int at = x + c + (k < 0 ? g.x : 0);
                    if (lo < 0 || at < lo)
                        lo = at;
                    if (at > hi)
                        hi = at;
                    break;
                }
        x += k < 0 ? g.adv : f->adv[k];
    }
    if (lo < 0)
        return -1;
    *x0 = lo;
    *x1 = hi;
    return 0;
}

int pr_font_draw(PrFrame *fb, const PrFont *f, int x, int y, const char *text, uint16_t color, PrRect clip)
{
    return pr_font_draw_see(fb, f, x, y, text, color, 15, clip);
}

/* a pixel of COLOR with the alpha A (1 to 15) */
static inline void blend(uint16_t *d, uint16_t color, int a)
{
    if (a >= 15) {
        *d = color;
        return;
    }
    /* over the interface layer's see-through key (magenta,
       pr_hud.c LAYER_KEY) a blend makes magenta edges (tester
       2026-11-27: the ATTACK ORDER words): no blend there */
    if (*d == 0xF81Fu) {
        if (a >= 8)
            *d = color;
        return;
    }
    /* blend each RGB565 channel by a / 15 */
    int dr = *d >> 11, dg = (*d >> 5) & 63, db = *d & 31;
    int cr = color >> 11, cg = (color >> 5) & 63, cb = color & 31;
    *d = (uint16_t)(((dr + (cr - dr) * a / 15) << 11) | ((dg + (cg - dg) * a / 15) << 5) |
                    (db + (cb - db) * a / 15));
}

int pr_font_draw_see(PrFrame *fb, const PrFont *f, int x, int y, const char *text, uint16_t color, int see, PrRect clip)
{
    int x0 = x;
    int cx0 = clip.x > 0 ? clip.x : 0, cy0 = clip.y > 0 ? clip.y : 0;
    int cx1 = clip.x + clip.w < fb->width ? clip.x + clip.w : fb->width;
    int cy1 = clip.y + clip.h < fb->height ? clip.y + clip.h : fb->height;
    PrGlyph g;
    if (g_watch) {
        int over = x + pr_font_width(f, text) - cx1, under = cx0 - x;
        g_watch(text, (over > 0 ? over : 0) + (under > 0 ? under : 0));
    }
    for (const char *p = pr_lang_visual(text); *p && *p != '\n';) {
        int slots = power_slots(p);
        if (slots) {
            power_draw(fb, f, x, y, slots, (PrRect){ cx0, cy0, cx1 - cx0, cy1 - cy0 });
            x += power_width(f, slots);
            p += 2;
            continue;
        }
        int ch = next_char(f, &p, &g);
        if (ch < 0) { /* a glyph of the language files */
            int gx = x + g.x, gy = y + f->ascent + g.y, stride = (g.w + 1) / 2;
            for (int r = cy0 > gy ? cy0 - gy : 0; r < g.h && gy + r < cy1; r++)
                for (int c = cx0 > gx ? cx0 - gx : 0; c < g.w && gx + c < cx1; c++) {
                    int a = (g.bits[r * stride + c / 2] >> (c & 1 ? 0 : 4) & 15) * see / 15;
                    if (a)
                        blend(&fb->pixels[(gy + r) * fb->width + gx + c], color, a);
                }
            x += g.adv;
            continue;
        }
        int more = ch >= PR_FONT_CHARS, k = more ? ch - PR_FONT_CHARS : ch;
        const GdImage *im = more ? &f->more : &f->im;
        int cell = more ? f->more_w : f->cell_w, a4 = (im->flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im->width + 1) / 2 : (im->width + 7) / 8;
        int c0 = cx0 > x ? cx0 - x : 0, c1 = cx1 - x < cell ? cx1 - x : cell;
        for (int r = cy0 > y ? cy0 - y : 0; c0 < c1 && r < f->height && y + r < cy1; r++) {
            const uint8_t *row = im->mask + (size_t)(r + 1) * (size_t)stride;
            for (int c = c0; c < c1; c++) {
                int ix = k * cell + c, a;
                if (a4) {
                    uint8_t two = row[ix >> 1];
                    if (two == 0) { /* most of a glyph's cell: two pixels at once */
                        c += !(ix & 1);
                        continue;
                    }
                    a = ix & 1 ? two & 15 : two >> 4;
                } else
                    a = row[ix >> 3] & (0x80 >> (ix & 7)) ? 15 : 0;
                if (see < 15)
                    a = a * see / 15;
                if (a)
                    blend(&fb->pixels[(y + r) * fb->width + x + c], color, a);
            }
        }
        x += f->adv[ch];
    }
    return x - x0;
}
