/* gridcore presentation: the Button Layout page (pr_controls.h). Our own drawing,
 * no game art. The proportions are those of a front picture of the Miyoo Mini
 * (65 x 93.5 mm): the glass over the whole width, MENU a round button in the
 * middle, SELECT and START slanted under it, the speaker at the right. Drawn once
 * when the page opens. */
#include "pr_controls.h"
#include "pr_camp.h"
#include "pr_glyph.h"
#include "pr_words.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))

static const uint16_t SHADOW = RGB(2, 3, 6);
static const uint16_t BODY = RGB(204, 206, 206), BODY_LIGHT = RGB(238, 240, 238), BODY_DARK = RGB(140, 144, 150);
static const uint16_t GLASS = RGB(10, 11, 15), GLASS_EDGE = RGB(52, 56, 66);
static const uint16_t KEY = RGB(58, 62, 70), KEY_LIGHT = RGB(98, 104, 114), KEY_DARK = RGB(28, 30, 36);
static const uint16_t LINE = RGB(108, 132, 172);
static const uint16_t TEXT = RGB(255, 255, 255), TEXT_HOLD = RGB(168, 180, 202);

/* millimetres of the device to pixels of the page */
#define SCALE 3.5f
#define DEV_X 206
#define DEV_Y 78
static float px(float mm) { return DEV_X + mm * SCALE; }
static float py(float mm) { return DEV_Y + mm * SCALE; }

/* ---- shapes with smooth edges ---- */

static void mix(PrFrame *fb, int x, int y, uint16_t c, float a)
{
    if (x < 0 || y < 0 || x >= fb->width || y >= fb->height || a <= 0)
        return;
    uint16_t *p = &fb->pixels[y * fb->width + x];
    int k = a >= 1 ? 32 : (int)(a * 32), q = 32 - k;
    int r = ((c >> 11) * k + (*p >> 11) * q) >> 5, g = (((c >> 5) & 63) * k + ((*p >> 5) & 63) * q) >> 5, b = ((c & 31) * k + (*p & 31) * q) >> 5;
    *p = (uint16_t)(r << 11 | g << 5 | b);
}

/* a box from (x0, y0) to (x1, y1) with corners of radius r */
static void box(PrFrame *fb, float x0, float y0, float x1, float y1, float r, uint16_t c)
{
    float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, hx = (x1 - x0) / 2 - r, hy = (y1 - y0) / 2 - r;
    for (int y = (int)y0 - 1; y <= (int)y1 + 1; y++)
        for (int x = (int)x0 - 1; x <= (int)x1 + 1; x++) {
            float dx = fabsf((float)x + 0.5f - cx) - hx, dy = fabsf((float)y + 0.5f - cy) - hy;
            float out = dx > 0 && dy > 0 ? sqrtf(dx * dx + dy * dy) : dx > dy ? dx : dy;
            mix(fb, x, y, c, 0.5f + r - out);
        }
}

/* a line of width 2r with round ends; both ends in one place: a disc */
static void stroke(PrFrame *fb, float x0, float y0, float x1, float y1, float r, uint16_t c)
{
    float vx = x1 - x0, vy = y1 - y0, l = vx * vx + vy * vy;
    int ax = (int)((x0 < x1 ? x0 : x1) - r) - 1, bx = (int)((x0 < x1 ? x1 : x0) + r) + 1;
    int ay = (int)((y0 < y1 ? y0 : y1) - r) - 1, by = (int)((y0 < y1 ? y1 : y0) + r) + 1;
    for (int y = ay; y <= by; y++)
        for (int x = ax; x <= bx; x++) {
            float dx = (float)x + 0.5f - x0, dy = (float)y + 0.5f - y0, t = l > 0 ? (dx * vx + dy * vy) / l : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            dx -= t * vx, dy -= t * vy;
            mix(fb, x, y, c, 0.5f + r - sqrtf(dx * dx + dy * dy));
        }
}

static void disc(PrFrame *fb, float x, float y, float r, uint16_t c) { stroke(fb, x, y, x, y, r, c); }

/* a small triangle on an arm of the D-pad, its tip to (dx, dy) */
static void arrow(PrFrame *fb, int x, int y, int dx, int dy, uint16_t c)
{
    for (int k = 0; k < 4; k++)
        pr_fill(fb, dx ? (PrRect){ x + dx * (3 - k), y - k, 1, 2 * k + 1 } : (PrRect){ x - k, y + dy * (3 - k), 2 * k + 1, 1 }, c);
}

/* ---- the device ---- */

enum { K_X, K_A, K_B, K_Y, K_N };
static const struct { const char *name; float x, y; uint16_t color, dark; } FACE[K_N] = { /* the glyphs' colours (pr_glyph.c) */
    { "X", 49.6f, 57.5f, RGB(64, 140, 230), RGB(28, 74, 140) },
    { "A", 58.2f, 66.2f, RGB(222, 64, 56), RGB(130, 28, 26) },
    { "B", 49.6f, 74.9f, RGB(236, 192, 48), RGB(146, 108, 14) },
    { "Y", 41.0f, 66.2f, RGB(96, 186, 72), RGB(44, 104, 30) },
};
#define PAD_X 15.4f
#define PAD_Y 66.2f
#define PAD_ARM 11.0f
#define PAD_HALF 3.9f
#define MENU_X 32.6f
#define MENU_Y 57.0f
#define SEL_X 23.6f
#define START_X 35.0f
#define PILL_Y 86.0f

static void display(PrFrame *fb, const uint16_t *behind, int x0, int y0, int w, int h)
{
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            if (!behind) {
                fb->pixels[(y0 + y) * fb->width + x0 + x] = RGB(20, 26, 40);
                continue;
            }
            /* the mean of the picture's points in this one */
            int sx = x * 640 / w, ex = (x + 1) * 640 / w, sy = y * 480 / h, ey = (y + 1) * 480 / h, r = 0, g = 0, b = 0, n = (ex - sx) * (ey - sy);
            for (int j = sy; j < ey; j++)
                for (int i = sx; i < ex; i++) {
                    uint16_t p = behind[j * 640 + i];
                    r += p >> 11, g += (p >> 5) & 63, b += p & 31;
                }
            fb->pixels[(y0 + y) * fb->width + x0 + x] = (uint16_t)((r / n) << 11 | (g / n) << 5 | (b / n));
        }
}

static void device(PrFrame *fb, const PrControls *c)
{
    /* the shoulder buttons behind the top edge: L2 and R2 above L1 and R1 */
    for (int side = 0; side < 2; side++) {
        float a = side ? 43.0f : 5.0f, b = side ? 60.0f : 22.0f, in = 3.0f;
        box(fb, px(a + (side ? 0 : in)), py(-5.4f), px(b - (side ? in : 0)), py(2), 4, KEY_DARK);
        box(fb, px(a + (side ? 0 : in)) + 1, py(-5.4f) + 1, px(b - (side ? in : 0)) - 1, py(2), 3, KEY);
        box(fb, px(a) - 1, py(-2.7f) - 1, px(b) + 1, py(3), 4, KEY_DARK);
        box(fb, px(a), py(-2.7f), px(b), py(3), 3, KEY_LIGHT);
    }
    box(fb, px(0) + 5, py(0) + 7, px(65) + 5, py(93.5f) + 7, 15, SHADOW);
    box(fb, px(0), py(0), px(65), py(93.5f), 14, BODY_DARK);
    box(fb, px(0) + 1, py(0) + 1, px(65) - 1, py(93.5f) - 3, 13, BODY_LIGHT);
    box(fb, px(0) + 3, py(0) + 3, px(65) - 3, py(93.5f) - 4, 11, BODY);
    /* the glass, then the display in it */
    box(fb, px(1), py(1), px(64), py(48.4f), 9, GLASS_EDGE);
    box(fb, px(1) + 1, py(1) + 1, px(64) - 1, py(48.4f) - 1, 8, GLASS);
    display(fb, c->behind, (int)px(4), (int)py(3.4f), (int)(57 * SCALE), (int)(42.75f * SCALE));
    /* the D-pad */
    for (int k = 0; k < 3; k++) { /* its hollow, the cross, its lit top */
        float g = k == 0 ? 2.5f : k == 1 ? 0 : -1.5f, up = k == 2 ? 1 : 0;
        uint16_t col = k == 0 ? BODY_DARK : k == 1 ? KEY_DARK : KEY;
        box(fb, px(PAD_X - PAD_HALF) - g, py(PAD_Y - PAD_ARM) - g - up, px(PAD_X + PAD_HALF) + g, py(PAD_Y + PAD_ARM) + g - up, 4, col);
        box(fb, px(PAD_X - PAD_ARM) - g, py(PAD_Y - PAD_HALF) - g - up, px(PAD_X + PAD_ARM) + g, py(PAD_Y + PAD_HALF) + g - up, 4, col);
    }
    int cx = (int)px(PAD_X), cy = (int)py(PAD_Y) - 1, arm = (int)(PAD_ARM * SCALE) - 11;
    disc(fb, px(PAD_X), py(PAD_Y) - 1, 7, KEY_DARK);
    disc(fb, px(PAD_X), py(PAD_Y), 6, KEY);
    arrow(fb, cx, cy - arm, 0, -1, KEY_LIGHT), arrow(fb, cx, cy + arm, 0, 1, KEY_LIGHT);
    arrow(fb, cx - arm, cy, -1, 0, KEY_LIGHT), arrow(fb, cx + arm, cy, 1, 0, KEY_LIGHT);
    /* A B X Y */
    for (int k = 0; k < K_N; k++) {
        float x = px(FACE[k].x), y = py(FACE[k].y);
        disc(fb, x, y + 1, 16.5f, BODY_DARK);
        disc(fb, x, y, 15, FACE[k].dark);
        disc(fb, x, y - 1, 13, FACE[k].color);
        const PrFont *f = c->text;
        int i0, i1;
        if (f && pr_font_ink(f, FACE[k].name, &i0, &i1) >= 0)
            pr_font_draw(fb, f, (int)x - (i0 + i1 + 1) / 2, pr_text_y_centred(f, (int)y - 1), FACE[k].name, KEY_DARK, (PrRect){ 0, 0, fb->width, fb->height });
    }
    disc(fb, px(MENU_X), py(MENU_Y) + 1, 10, BODY_DARK);
    disc(fb, px(MENU_X), py(MENU_Y), 8.5f, KEY_DARK);
    disc(fb, px(MENU_X), py(MENU_Y) - 1, 7, KEY);
    for (int k = 0; k < 2; k++) {
        float x = px(k ? START_X : SEL_X), y = py(PILL_Y), dx = 9.5f, dy = -6.5f;
        stroke(fb, x - dx, y - dy + 1, x + dx, y + dy + 1, 7, BODY_DARK);
        stroke(fb, x - dx, y - dy, x + dx, y + dy, 5.5f, KEY_DARK);
        stroke(fb, x - dx, y - dy - 1, x + dx, y + dy - 1, 4, KEY);
    }
    for (int k = 0; k < 3; k++) /* the speaker */
        stroke(fb, px(51.5f + 3.2f * (float)k), py(85.2f - 0.9f * (float)k), px(54.3f + 3.2f * (float)k), py(89.6f - 0.9f * (float)k), 1.6f, KEY_DARK);
}

/* ---- the labels ---- */

/* the button's glyph beside the device, its words on the outside */
typedef struct {
    const char *key, *what, *hold;
    int right;
    float bx, by;  /* its button on the device, mm */
    float vy;      /* where the line leaves the device, mm (at the button's height: by) */
    int y;         /* the label's centre on the page */
} Label;

#define RIM 4.3f /* the lines end at a letter's rim, not on it */
static const Label LABELS[] = {
    { "L2", "Undo move", NULL, 0, 14, -4.2f, -4.2f, 63 },
    { "L1", "Tap: next mech", "Hold: info", 0, 7, -0.9f, -0.9f, 102 },
    { "MENU", "Save and quit", NULL, 0, MENU_X, MENU_Y, 51.3f, 257 },
    { "D-PAD", "Move the cursor", NULL, 0, PAD_X - PAD_ARM + 1.5f, PAD_Y, PAD_Y, 309 },
    { "SELECT", "Tap: reset turn", "Hold: unit order", 0, SEL_X - 1, PILL_Y + 0.8f, PILL_Y + 0.8f, 381 },
    { "R2", "Weapon 2", NULL, 1, 51, -4.2f, -4.2f, 63 },
    { "R1", "Tap: weapon 1", "Hold: objectives", 1, 58, -0.9f, -0.9f, 102 },
    { "X", "End turn (twice)", NULL, 1, 49.6f, 57.5f - RIM, 51.3f, 257 },
    { "A", "Select, move, fire", NULL, 1, 58.2f + RIM, 66.2f, 66.2f, 309 },
    { "B", "Cancel, back", NULL, 1, 49.6f + RIM, 74.9f, 74.9f, 340 },
    { "Y", "Repair", NULL, 1, 41, 66.2f + RIM, 81, 371 },
    { "START", "Pause menu", NULL, 1, START_X, PILL_Y, 97, 417 },
};
#define GUTTER 24 /* between the device and a glyph */

static void leader(PrFrame *fb, const Label *l)
{
    float bx = px(l->bx), by = py(l->by), vy = py(l->vy), edge = l->right ? px(65) : px(0), dir = l->right ? 1.0f : -1.0f;
    float turn = edge + dir * 10, end = edge + dir * (GUTTER - 5), y = (float)l->y + 0.5f;
    stroke(fb, bx, by, bx, vy, 1, LINE);
    stroke(fb, bx, vy, turn, vy, 1, LINE);
    stroke(fb, turn, vy, turn, y, 1, LINE);
    stroke(fb, turn, y, end, y, 1, LINE);
    disc(fb, bx, by, 3, LINE);
    disc(fb, bx, by, 1.7f, TEXT);
}

/* x: the words' inner edge beside the glyph, room: up to the panel's edge; gx: the glyph's
   inner edge, for words that go under it */
static void words(PrFrame *fb, const PrControls *c, const Label *l, int x, int room, int gx)
{
    const char *t[2] = { pr_word(l->what), l->hold ? pr_word(l->hold) : NULL };
    const PrFont *f = c->text;
    int w = pr_font_width(f, t[0]), under = 0;
    if (t[1] && pr_font_width(f, t[1]) > w)
        w = pr_font_width(f, t[1]);
    if (w > room && l->key[1] && l->key[2] && strcmp(l->key, "D-PAD") != 0) /* a wide plate: there is a free row under it */
        under = 1, room += abs(gx - x), x = gx;
    if (w > room && c->small)
        f = c->small;
    int lh = f->height + 1, y = pr_text_y_centred(f, l->y) - (t[1] && !under ? lh / 2 : 0) + (under ? pr_glyph_height(c->text) / 2 + lh / 2 + 2 : 0);
    for (int k = 0; k < 2 && t[k]; k++, y += lh)
        pr_font_draw(fb, f, l->right ? x : x - pr_font_width(f, t[k]), y, t[k], k ? TEXT_HOLD : TEXT, (PrRect){ 0, 0, fb->width, fb->height });
}

void pr_controls_draw(PrFrame *fb, const PrControls *c)
{
    pr_fill(fb, (PrRect){ 0, 0, fb->width, fb->height }, RGB(6, 8, 12));
    PrRect p = pr_page_frame(fb, c->title, pr_word("Button Layout")); /* as its button on the Options page */
    device(fb, c);
    for (size_t k = 0; k < sizeof LABELS / sizeof LABELS[0]; k++) {
        const Label *l = &LABELS[k];
        leader(fb, l);
        if (!c->text)
            continue;
        int gw = pr_glyph_width(c->text, l->key), x = l->right ? (int)px(65) + GUTTER : (int)px(0) - GUTTER - gw;
        pr_glyph_draw(fb, c->text, x, l->y, l->key);
        words(fb, c, l, l->right ? x + gw + 7 : x - 7, l->right ? p.x + p.w - 6 - (x + gw + 7) : x - 7 - (p.x + 6), l->right ? x : x + gw);
    }
    if (c->small) {
        char h[96];
        snprintf(h, sizeof h, "B: %s", pr_word("Close"));
        pr_hint_line(fb, c->small, fb->width / 2, p.y + p.h + 13, h, TEXT, 1);
    }
}
