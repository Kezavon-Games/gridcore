/* gridcore presentation: the page "Customize". See pr_custom.h. */
#include "pr_custom.h"

#include <string.h>

#include "pr_glyph.h"
#include "pr_text.h"

#define RGB(r, g, b) ((uint16_t)(((r) >> 3) << 11 | ((g) >> 2) << 5 | (b) >> 3))
#define FILL RGB(8, 12, 16)
#define KEY_FILL RGB(16, 20, 33)
#define KEY_ON RGB(33, 40, 57)
#define BAR RGB(24, 32, 49)
#define EDGE RGB(74, 93, 123)
#define GOLD RGB(222, 199, 140)
#define LIT RGB(165, 154, 107) /* Shift or Alt is on (the picture: 165, 154, 107) */
#define WHITE RGB(255, 255, 255)

enum { ROWS = 5, COLS = 10, KX = 80, KY = 170, KW = 48, KH = 48 };
enum { PX = 80, PY = 58, PW = 366, BARH = 28, PH = 98 };

const PrRect pr_custom_name_rect = { PX + 1, PY + BARH + 1, PW - 2, 34 };

static const char *const LOWER[4][COLS] = { { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0" },
                                            { "q", "w", "e", "r", "t", "y", "u", "i", "o", "p" },
                                            { "a", "s", "d", "f", "g", "h", "j", "k", "l", "" },
                                            { "", "", "z", "x", "c", "v", "b", "n", "m", "" } };
static const char *const UPPER[4][COLS] = { { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0" },
                                            { "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P" },
                                            { "A", "S", "D", "F", "G", "H", "J", "K", "L", "" },
                                            { "", "", "Z", "X", "C", "V", "B", "N", "M", "" } };
static const char *const SIGNS[4][COLS] = { { "'", "!", "\xC2\xA1", "\xC2\xBF", "?", "&", "/", "(", ")", "=" },
                                            { "|", "@", "#", "~", "$", "\xE2\x82\xAC", "\xC2\xB0", "\xC2\xAA", "%", "^" },
                                            { "\"", "[", "]", "+", "\xC2\xA8", "-", "_", "<", ">", "" },
                                            { "", "", "`", "\xC2\xB4", "\xC3\xA7", ",", ";", ".", ":", "" } };
static const struct {
    char letter;
    const char *lower, *upper;
} ACCENTS[] = { { 'e', "\xC3\xA9", "\xC3\x89" }, { 'y', "\xC3\xBF", "\xC5\xB8" }, { 'u', "\xC3\xBA", "\xC3\x9A" },
                { 'i', "\xC3\xAD", "\xC3\x8D" }, { 'o', "\xC3\xB3", "\xC3\x93" }, { 'a', "\xC3\xA1", "\xC3\x81" },
                { 's', "\xC3\x9F", "\xC3\x9F" }, { 'c', "\xC3\xA7", "\xC3\x87" }, { 'n', "\xC3\xB1", "\xC3\x91" } };

int pr_custom_key(int row, int col)
{
    if (row == 4)
        return col < 2 ? PR_KEY_ALT : col < 6 ? PR_KEY_SPACE : PR_KEY_ACCEPT;
    if (row >= 2 && col == 9)
        return PR_KEY_DEL;
    return row == 3 && col < 2 ? PR_KEY_SHIFT : PR_KEY_CHAR;
}

/* the first column and the width of the key at a place */
static int key_span(int row, int col, int *w)
{
    switch (pr_custom_key(row, col)) {
    case PR_KEY_SHIFT:
    case PR_KEY_ALT:
        *w = 2;
        return 0;
    case PR_KEY_SPACE:
        *w = 4;
        return 2;
    case PR_KEY_ACCEPT:
        *w = 4;
        return 6;
    default:
        *w = 1;
        return col;
    }
}

const char *pr_custom_char(int row, int col, int shift, int alt, int held)
{
    if (row < 0 || row > 3 || col < 0 || col >= COLS || pr_custom_key(row, col) != PR_KEY_CHAR)
        return "";
    if (!held)
        return (alt ? SIGNS : shift ? UPPER : LOWER)[row][col];
    if (!alt)
        for (size_t k = 0; k < sizeof ACCENTS / sizeof ACCENTS[0]; k++)
            if (LOWER[row][col][0] == ACCENTS[k].letter)
                return shift ? ACCENTS[k].upper : ACCENTS[k].lower;
    return "";
}

void pr_custom_move(int *row, int *col, int dx, int dy)
{
    int w, x = key_span(*row, *col, &w);
    if (dx) {
        x = dx > 0 ? x + w : x - 1;
        *col = key_span(*row, (x + COLS) % COLS, &w);
        return;
    }
    int r = *row + dy;
    if (pr_custom_key(*row, *col) == PR_KEY_DEL) /* two rows high */
        r = dy > 0 ? 4 : 1;
    if (r < 0 || r >= ROWS)
        return;
    *row = r;
    *col = key_span(r, x, &w);
}

int pr_custom_length(const char *text)
{
    int n = 0;
    for (; *text; text++)
        n += ((unsigned char)*text & 0xC0) != 0x80;
    return n;
}

void pr_custom_back(char *text)
{
    size_t l = strlen(text);
    while (l > 0 && ((unsigned char)text[l - 1] & 0xC0) == 0x80)
        l--;
    text[l > 0 ? l - 1 : 0] = '\0';
}

static void frame(PrFrame *fb, PrRect r, uint16_t c)
{
    pr_fill(fb, (PrRect){ r.x, r.y, r.w, 1 }, c);
    pr_fill(fb, (PrRect){ r.x, r.y + r.h - 1, r.w, 1 }, c);
    pr_fill(fb, (PrRect){ r.x, r.y, 1, r.h }, c);
    pr_fill(fb, (PrRect){ r.x + r.w - 1, r.y, 1, r.h }, c);
}

static void words_at(PrFrame *fb, const PrFont *f, int cx, int cy, const char *t, uint16_t c)
{
    pr_font_draw(fb, f, cx - pr_font_width(f, t) / 2, pr_text_y_centred(f, cy), t, c, (PrRect){ 0, 0, fb->width, fb->height });
}

/* a part of a pack image */
static void part(const GdPack *pk, int k, int sx, int sw, int x, int y, PrFrame *fb)
{
    GdImage im;
    gd_pack_image_at(pk, k, &im);
    for (int r = 0; r < im.height; r++)
        for (int c = 0; c < sw && sx + c < im.width; c++) {
            int ix = sx + c, on;
            if (im.flags & GD_IMAGE_ALPHA4) {
                uint8_t b = im.mask[(size_t)r * (size_t)((im.width + 1) / 2) + (size_t)(ix / 2)];
                on = (ix & 1 ? b & 15 : b >> 4) >= 8;
            } else
                on = im.mask[(size_t)r * (size_t)((im.width + 7) / 8) + (size_t)(ix / 8)] & (0x80 >> (ix % 8));
            if (on && x + c >= 0 && x + c < fb->width && y + r >= 0 && y + r < fb->height)
                fb->pixels[(y + r) * fb->width + x + c] = im.pixels[r * im.width + ix];
        }
}

/* the box beside the name: the colour in the frame is locked */
static void locked_box(const PrCustom *c, PrFrame *fb)
{
    PrRect r = { PX + PW + 6, PY + BARH, 640 - (PX + PW + 6) - 6, 80 }, all = { 0, 0, 640, 480 };
    pr_fill(fb, r, FILL);
    frame(fb, r, WHITE);
    frame(fb, (PrRect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, WHITE);
    int y = r.y + 7;
    pr_font_draw(fb, c->bold, r.x + 9, y, c->tip[0], WHITE, all);
    y += c->bold->height + 3;
    const char *p = c->tip[1];
    for (int l = 0; l < 4 && *p; l++) {
        char line[240];
        size_t n = 0, last = 0;
        while (p[n] && n + 1 < sizeof line) {
            memcpy(line, p, n + 1);
            line[n + 1] = '\0';
            if (pr_font_width(c->text, line) > r.w - 18)
                break;
            n++;
            if (!p[n] || p[n] == ' ')
                last = n;
        }
        if (last == 0)
            last = n ? n : 1;
        memcpy(line, p, last);
        line[last] = '\0';
        pr_font_draw(fb, c->text, r.x + 9, y, line, RGB(222, 223, 222), all);
        y += c->text->height;
        p += last;
        while (*p == ' ')
            p++;
    }
}

void pr_custom_draw(const PrCustom *c, PrFrame *fb)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    memcpy(fb->pixels, c->back, (size_t)fb->width * (size_t)fb->height * sizeof *fb->pixels);
    /* the panel: the title over a lighter band with a slanted end */
    pr_fill(fb, (PrRect){ PX, PY, PW, PH }, FILL);
    pr_fill(fb, (PrRect){ PX, PY, PW, BARH }, BAR);
    int bx = PX + 48, bw = pr_font_width(c->title, c->words[6]) + 24;
    for (int y = 0; y < BARH; y++)
        pr_fill(fb, (PrRect){ bx, PY + y, bw + y * 2 / 3, 1 }, EDGE);
    frame(fb, (PrRect){ PX, PY, PW, BARH }, EDGE);
    frame(fb, (PrRect){ PX, PY, PW, PH }, EDGE);
    pr_font_draw(fb, c->title, bx + 12, pr_text_y_centred(c->title, PY + BARH / 2), c->words[6], WHITE, all);
    if (c->mech) {
        GdImage im;
        gd_pack_image_at(c->pack, c->mech - 1, &im);
        part(c->pack, c->mech - 1, 0, im.width, PX + 25 - im.width / 2, PY + 12 - im.height / 2, fb);
    }
    /* the name with its caret */
    int nw = pr_font_width(c->name, c->name_text), cx = PX + PW / 2, ny = PY + BARH + 18;
    words_at(fb, c->name, cx, ny, c->name_text, WHITE);
    if (c->caret)
        pr_fill(fb, (PrRect){ cx - nw / 2 + nw + 1, ny - 9, 1, 18 }, GOLD);
    if (pr_custom_length(c->name_text) >= PR_CUSTOM_MAX) {
        int mw = pr_font_width(c->accent, c->words[7]);
        pr_font_draw(fb, c->accent, PX + PW - 8 - mw, pr_text_y_centred(c->accent, ny), c->words[7], RGB(255, 93, 82), all);
    }
    /* the squads' colours, L1 and R1 at the ends */
    int boxes = gd_pack_find_image(c->pack, "hud/colors.png", NULL), lock = gd_pack_find_image(c->pack, "main_menus/lock.png", NULL);
    if (c->colors > 0 && boxes >= 0) {
        GdImage im;
        gd_pack_image_at(c->pack, boxes, &im);
        int cell = im.width / c->colors, step = cell + 3, x0 = cx - (c->colors * step - 3) / 2, y0 = PY + PH - 10 - im.height;
        int gw = pr_glyph_width(c->text, "L1");
        pr_glyph_draw(fb, c->text, x0 - gw - 5, y0 + im.height / 2, "L1");
        pr_glyph_draw(fb, c->text, x0 + c->colors * step + 2, y0 + im.height / 2, "R1");
        for (int k = 0; k < c->colors; k++) {
            int x = x0 + k * step;
            part(c->pack, boxes, k * cell, cell, x, y0, fb);
            if (!(c->open >> k & 1)) { /* the lock over a dark box */
                pr_fill(fb, (PrRect){ x + 1, y0 + 1, cell - 2, im.height - 2 }, RGB(24, 28, 24));
                if (lock >= 0) {
                    GdImage li;
                    gd_pack_image_at(c->pack, lock, &li);
                    part(c->pack, lock, 0, li.width, x + (cell - li.width) / 2, y0 + (im.height - li.height) / 2, fb);
                }
            }
            frame(fb, (PrRect){ x - 1, y0 - 1, cell + 2, im.height + 2 }, k == c->color ? GOLD : EDGE);
        }
        if (!(c->open >> c->color & 1))
            locked_box(c, fb);
    }
    /* the keyboard */
    frame(fb, (PrRect){ KX - 3, KY - 3, COLS * KW + 7, ROWS * KH + 7 }, EDGE);
    for (int r = 0; r < ROWS; r++)
        for (int q = 0; q < COLS; q++) {
            int w, x = key_span(r, q, &w), key = pr_custom_key(r, q);
            if (x != q || (key == PR_KEY_DEL && r == 3))
                continue;
            PrRect b = { KX + q * KW, KY + r * KH, w * KW + 1, (key == PR_KEY_DEL ? 2 : 1) * KH + 1 };
            int here = pr_custom_key(c->row, c->col) == key && (key != PR_KEY_CHAR || (c->row == r && c->col == q));
            int lit = (key == PR_KEY_SHIFT && c->shift) || (key == PR_KEY_ALT && c->alt);
            pr_fill(fb, b, lit ? LIT : here ? KEY_ON : KEY_FILL);
            frame(fb, b, EDGE);
            int mx = b.x + b.w / 2, my = b.y + b.h / 2;
            if (key == PR_KEY_CHAR) {
                words_at(fb, c->key, mx, my, pr_custom_char(r, q, c->shift, c->alt, 0), WHITE);
                const char *a = pr_custom_char(r, q, c->shift, c->alt, 1);
                if (*a)
                    pr_font_draw(fb, c->accent, b.x + b.w - 5 - pr_font_width(c->accent, a), b.y + 2, a, EDGE, all);
            } else if (key == PR_KEY_DEL) {
                pr_glyph_draw(fb, c->bold, mx - pr_glyph_width(c->bold, c->button[key]) / 2, my - 11, c->button[key]);
                words_at(fb, c->key, mx, my + 13, c->words[key], WHITE);
            } else {
                int g = pr_glyph_width(c->bold, c->button[key]), t = pr_font_width(c->key, c->words[key]), x1 = mx - (g + 7 + t) / 2;
                pr_glyph_draw(fb, c->bold, x1, my, c->button[key]);
                pr_font_draw(fb, c->key, x1 + g + 7, pr_text_y_centred(c->key, my), c->words[key], WHITE, all);
            }
        }
    /* the cursor's frame over its neighbours' */
    int w, x = key_span(c->row, c->col, &w), del = pr_custom_key(c->row, c->col) == PR_KEY_DEL;
    frame(fb, (PrRect){ KX + x * KW, KY + (del ? 2 : c->row) * KH, w * KW + 1, (del ? 2 : 1) * KH + 1 }, GOLD);
    pr_hint_line(fb, c->bold, 320, KY + ROWS * KH + 26, c->hint, WHITE, 1);
}
