/* gridcore present: the combat interface. See pr_hud.h; the measurements
 * are in docs/research/hud.md (game picture 2026-11-11 01:25, 640 x 360). */
#include "pr_cap.h"
#include "pr_hud.h"
#include "pr_lang.h"
#include "pr_blit.h"
#include "pr_glyph.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pr_text.h"

#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))

/* the colours: read from lossless 1280 x 720 pictures of 2026-12-22
; before that from one compressed picture */
static const uint16_t BORDER = RGB(74, 93, 123);
static const uint16_t BORDER_OFF = RGB(41, 48, 66); /* round a mech that has acted */
static const uint16_t FILL_BAR = RGB(8, 12, 16);
static const uint16_t FILL_BUTTON = RGB(24, 28, 41);
static const uint16_t FILL_READY = RGB(57, 60, 57); /* End Turn when every unit has acted */
static const uint16_t POWER_ON = RGB(247, 142, 74);
static const uint16_t TEXT = RGB(253, 254, 255);
static const uint16_t TEXT_OFF = RGB(80, 88, 104); /* Undo Move without a move to undo: PROVISIONAL */

/* the boxes at the 1:1 scale (x0, y0, x1, y1 inclusive; right/bottom edge width) */
typedef struct {
    int x0, y0, x1, y1, edge;
    int left; /* from the left edge also right of the middle (the top row) */
} Box;
/* The gear box with its MENU badge is gone (tester 2026-12-26: "the menu shortcut
   isn't accurate anymore ... getting rid of it to free up space"): Menu saves and
   quits since 2026-12-08, the pause menu is on Start. The two rows start at the
   mech panel's edge, 30 farther left */
/* tester 2026-11-28 ("try the format in the base game: top row, narrower
   boxes with no space in between"): the game's order, the buttons on the
   top row (End Turn, Undo Move, Reset Turn, then ours: Attack Order, the
   battery), the power bar under them (picture 2026-11-11 01:25) */
#define BAR_Y 19 /* the power bar's contents: this many rows lower than before */
static Box BAR = { 9, 24, 191, 43, 2 }; /* the row's edge (unified, tester 2026-12-08) */
/* tester 2026-11-27 ("undo move and reset turn can take less space and be
   more uniform; the End Turn box could be narrowed"): the three buttons in
   one row of one height, as the game's row of buttons (End Turn, Undo Move,
   Reset Turn, Unit Order, Info); End Turn keeps its larger box */
/* tester 2026-11-28 ("a pretty big gap between the end turn row and the menu
   row"): the mech panel 5 rows higher */
/* the game's controller row (VM picture 2026-11-28 19:38: one line each,
   a glyph and the words; widths End Turn 52, Undo Move 61, Reset Turn 61,
   Unit Order 59 at 1:1; no gaps) */
/* END, UNDO, RESET, ORDERBTN, BAR and BATTERY: the English places; row_layout()
   widens them for longer words */
static Box END = { 9, 4, 61, 21, 2 };
static Box UNDO = { 62, 4, 123, 21, 2 }; /* 3 wider: "Undo Move" was cut */
/* the mech panel: the frame, and a 32-row box per mech at a 33-row pitch */
#define PANEL_ROW0 50 /* the first mech row's top (2026-11-28: under the power bar, now the second row) */
/* the small boxes of the temporary units beside the rows (mech_panel): up to three */
static const Box TEMPS = { 73, PANEL_ROW0, 73 + 31 * 3, PANEL_ROW0 + 33 * 3 - 2, 1 };
static const Box PANEL = { 9, PANEL_ROW0 - 2, 71, PANEL_ROW0 + 99, 1 };
/* the turn box and the objectives panel (picture 2026-11-11 01:25) */
static const Box TURNS = { 513, 5, 634, 32, 1 }; /* 8 narrower */
static const Box OBJS = { 513, 40, 634, 40 + 14 + 27 * PR_HUD_OBJS, 1 }; /* the largest panel (rects); drawn to its count */
static const uint16_t FILL_OBJ = RGB(8, 12, 16);
static const uint16_t TAB = RGB(74, 93, 123);
static const uint16_t OUTLINE = RGB(4, 8, 16);
/* the weapon panel (picture 2026-11-11 01:25, Combat Mech selected) */
static const Box PLATE = { 4, 264, 97, 275, 1 };
static const Box WFRAME = { 4, 294, 169, 346, 1 }; /* mechs' icons in a row again */
static const Box PORTRAIT = { 7, 288, 70, 351, 1 };
static const Box REPAIR = { 77, 299, 96, 341, 1 };
static const uint16_t FILL_UNIT = RGB(8, 12, 16);
static const Box TILEBOX = { 519, 305, 631, 351, 1 };
/* Reset Turn: in the game right of the power box; at 1.5 times that place
   meets the Attack Order button, so it sits right of Undo Move (our layout) */
static Box RESET = { 124, 4, 189, 21, 2 }; /* our SEL glyph; 3 wider: "Reset Turn" was cut */
static Box ORDERBTN = { 190, 4, 260, 21, 2 }; /* 12 wider: the SEL badge */ /* the Attack Order button */
#define ORDER_ROWS 7
/* the enemy turn's ENEMY ACTIVITY: one line under the objectives' tab (tester
   2026-12-23: under the pilots' panel "it clashes with the in between turn
   banner"; the game has it at the top beside the turn counter) */
#define ACT_CX 574
#define ACT_Y 59
static const Box ACTBOX = { 500, 56, 638, 84, 1 }; /* one row lower with the train's timer */
static Box ORDERBOX = { 4, 351 - 10 - 20 * ORDER_ROWS, 133, 351, 1 }; /* the largest legend (rects) */
static const Box BATTERY = { 273, 4, 295, 21, 2, 1 }; /* at the end of the top row, before the turns box */
static const Box VOICE = { 76, 80, 236, 116, 1 }; /* tester 2026-11-28: was too large */ /* the speech popup: under the button row, right of the mech panel (left half: the layout anchors it left) */
static const uint16_t TEXT_DIM = RGB(90, 96, 110);
static const uint16_t FILL_PANEL = RGB(24, 28, 41);
static const uint16_t FILL_ROW = RGB(24, 36, 49);
static const uint16_t FILL_ROW_OFF = RGB(8, 12, 16); /* a mech that has acted or is lost */
static const uint16_t FILL_SELECTED = RGB(72, 79, 47);
static const uint16_t SELECTED = RGB(240, 245, 170);
static const uint16_t FILL_SELECTED_BLINK = RGB(118, 128, 62); /* ours: the selected row in End Turn's on phase */
static const uint16_t HP_ON = RGB(0, 255, 0);
static const uint16_t HP_ACTED = RGB(0, 142, 0);
static const uint16_t HP_LAST = RGB(255, 48, 49);
static const uint16_t HP_LAST_ACTED = RGB(140, 24, 24);
static const uint16_t HP_BOX = RGB(8, 12, 16);
static const uint16_t HP_BOX_OFF = RGB(0, 4, 8);

/* the screen position of a 1:1 layout position (pr_hud.h: 1.5 times,
   from the nearest screen corner) */
int pr_hud_x(int x)
{
    return x < 320 ? (x * PR_HUD_NUM + PR_HUD_DEN / 2) / PR_HUD_DEN
                   : 640 - ((640 - x) * PR_HUD_NUM + PR_HUD_DEN / 2) / PR_HUD_DEN;
}

int pr_hud_y(int y)
{
    return y < 200 ? (y * PR_HUD_NUM + PR_HUD_DEN / 2) / PR_HUD_DEN
                   : 480 - ((360 - y) * PR_HUD_NUM + PR_HUD_DEN / 2) / PR_HUD_DEN;
}

PrRect pr_hud_rect(int x, int y, int w, int h)
{
    int x0 = pr_hud_x(x), y0 = pr_hud_y(y), x1 = pr_hud_x(x + w), y1 = pr_hud_y(y + h);
    return (PrRect){ x0, y0, x1 - x0 > 0 ? x1 - x0 : 1, y1 - y0 > 0 ? y1 - y0 : 1 };
}

#define HX pr_hud_x
#define HY pr_hud_y
#define R pr_hud_rect

static PrRect rect_of(Box b)
{
    if (b.left) {
        int x0 = (b.x0 * PR_HUD_NUM + PR_HUD_DEN / 2) / PR_HUD_DEN, x1 = ((b.x1 + 1) * PR_HUD_NUM + PR_HUD_DEN / 2) / PR_HUD_DEN;
        return (PrRect){ x0, HY(b.y0), x1 - x0, HY(b.y1 + 1) - HY(b.y0) };
    }
    return R(b.x0, b.y0, b.x1 - b.x0 + 1, b.y1 - b.y0 + 1);
}

static void row_layout(PrHud *h);
static int row_split(const PrHud *h, const char *text, char l[2][96]);
static uint8_t g_row2[4]; /* the top row's buttons with two lines (row_layout) */
static int g_bat_low; /* the battery one row lower in a battle: the button row needs the whole width (German, French; row_layout) */
static int g_pow_shift, g_def_shift; /* the power bar's cells and its percent: pixels farther right for longer words (row_layout) */
static uint16_t g_edge = RGB(74, 93, 123); /* box()'s border: BORDER, green while the grid resists (PrHudState.resist) */

/* a box: a 1-pixel border, the right and bottom edges as measured (scaled) */
static void box(PrFrame *fb, Box b, uint16_t fill)
{
    PrRect r = rect_of(b);
    int e = (b.edge * PR_HUD_NUM) / PR_HUD_DEN;
    pr_fill(fb, r, g_edge);
    pr_fill(fb, (PrRect){ r.x + 1, r.y + 1, r.w - 1 - e, r.h - 1 - e }, fill);
}

/* an empty box (nothing under the cursor): darker (picture 2026-12-22 14:53) */
static void box_empty(PrFrame *fb, Box b)
{
    PrRect r = rect_of(b);
    pr_fill(fb, r, RGB(33, 44, 57));
    pr_fill(fb, (PrRect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, RGB(0, 4, 8));
}

/* a 1-pixel frame inside a rectangle */
static void frame(PrFrame *fb, PrRect r, uint16_t c)
{
    pr_fill(fb, (PrRect){ r.x, r.y, r.w, 1 }, c);
    pr_fill(fb, (PrRect){ r.x, r.y + r.h - 1, r.w, 1 }, c);
    pr_fill(fb, (PrRect){ r.x, r.y, 1, r.h }, c);
    pr_fill(fb, (PrRect){ r.x + r.w - 1, r.y, 1, r.h }, c);
}

/* an image; with tint != 0 every visible pixel in that colour */
#define PR_HUD_GREY 1u /* image(): grey instead of a tint */
#define PR_HUD_DARK 2u /* image(): its colours at 30 % (a destroyed mech's row) */
#define PR_HUD_HALF 4u /* 50 %: the row of a mech that has acted (measured 2026-12-22: the cockpit's 64 is 33) */
#define PR_HUD_DIM 5u  /* 40 %: its unit box (portrait, wrench, weapons; 0.405 fitted on the wrench) */
static void image(PrFrame *fb, const GdPack *pk, int i, int x, int y, uint16_t tint)
{
    if (i < 0)
        return;
    GdImage im;
    gd_pack_image_at(pk, i, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0;
    int stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    for (int r = 0; r < im.height; r++)
        for (int c = 0; c < im.width; c++) {
            int sx = x + c, sy = y + r;
            if (sx < 0 || sy < 0 || sx >= fb->width || sy >= fb->height)
                continue;
            int on = a4 ? ((im.mask[r * stride + (c >> 1)] >> (c & 1 ? 0 : 4)) & 15) >= 8
                        : (im.mask[r * stride + (c >> 3)] & (0x80 >> (c & 7))) != 0;
            if (on)
            {
                uint16_t v = im.pixels[r * im.width + c];
                /* the tint on the light pixels only: the dark outline stays */
                int light = ((v >> 11) & 31) + ((v >> 6) & 31) + (v & 31) > 45;
                if (tint == PR_HUD_DARK) {
                    v = (uint16_t)(((((v >> 11) & 31) * 3 / 10) << 11) | ((((v >> 5) & 63) * 3 / 10) << 5) | ((v & 31) * 3 / 10));
                } else if (tint == PR_HUD_HALF || tint == PR_HUD_DIM) {
                    int pc = tint == PR_HUD_HALF ? 50 : 40;
                    v = (uint16_t)((((v >> 11) * pc / 100) << 11) | ((((v >> 5) & 63) * pc / 100) << 5) | ((v & 31) * pc / 100));
                } else if (tint == PR_HUD_GREY) { /* an acted mech: grey at 60 % brightness */
                    int g = (((v >> 11) & 31) * 2 + ((v >> 5) & 63) + (v & 31) * 2) * 3 / 25;
                    v = (uint16_t)((g << 11) | (g << 6) | g);
                } else if (tint && light)
                    v = tint;
                fb->pixels[sy * fb->width + sx] = v;
            }
        }
}

/* pack image i at (x, y), its colours at pct percent (the rank of a mech
   that cannot act: 19 %, measured) */
static void image_scaled(PrFrame *fb, const GdPack *pk, int i, int x, int y, int pct)
{
    if (i < 0)
        return;
    GdImage im;
    gd_pack_image_at(pk, i, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0;
    int stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    for (int r = 0; r < im.height; r++)
        for (int c = 0; c < im.width; c++) {
            int sx = x + c, sy = y + r;
            if (sx < 0 || sy < 0 || sx >= fb->width || sy >= fb->height)
                continue;
            int on = a4 ? ((im.mask[r * stride + (c >> 1)] >> (c & 1 ? 0 : 4)) & 15) >= 8
                        : (im.mask[r * stride + (c >> 3)] & (0x80 >> (c & 7))) != 0;
            if (!on)
                continue;
            uint16_t v = im.pixels[r * im.width + c];
            if (pct < 100)
                v = (uint16_t)(((((v >> 11) & 31) * pct / 100) << 11) | ((((v >> 5) & 63) * pct / 100) << 5) | ((v & 31) * pct / 100));
            fb->pixels[sy * fb->width + sx] = v;
        }
}

/* text with the top of its capitals at screen column sx, layout row y */
static void label_at(PrFrame *fb, const PrFont *f, int have, int sx, int y, const char *s, uint16_t color)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    if (have)
        pr_font_draw(fb, f, sx, HY(y) - f->cap_top, s, color, all);
    else
        pr_text(fb, sx, HY(y), s, color, all);
}

/* text with the top of its capitals at (x, y) of the 1:1 layout */
static void label(PrFrame *fb, const PrFont *f, int have, int x, int y, const char *s, uint16_t color)
{
    label_at(fb, f, have, HX(x), y, s, color);
}

static int width_of(const PrFont *f, int have, const char *s);

/* text centred on layout column cx */
static void label_c(PrFrame *fb, const PrFont *f, int have, int cx, int y, const char *s, uint16_t color)
{
    label_at(fb, f, have, HX(cx) - width_of(f, have, s) / 2, y, s, color);
}

/* the layer's empty colour (never drawn by the interface) */
#define LAYER_KEY PR_HUD_LAYER_KEY
#define HINT_PLATE RGB(16, 20, 24) /* the screen's background beside the board */

static void clear_layer(PrHud *h, int w)
{
    PrRect r[PR_HUD_RECTS];
    int n = pr_hud_rects(r, PR_HUD_RECTS);
    for (int k = 0; k < n; k++) {
        int x0 = r[k].x < 0 ? 0 : r[k].x, x1 = r[k].x + r[k].w < w ? r[k].x + r[k].w : w;
        for (int y = r[k].y < 0 ? 0 : r[k].y; y < r[k].y + r[k].h && y < PR_HUD_FB_H; y++)
            pr_row_fill(&h->layer[y * w + x0], x1 - x0, LAYER_KEY);
    }
}

int pr_hud_fade_start(PrHud *h)
{
    size_t n = (size_t)PR_HUD_FB_W * PR_HUD_FB_H * sizeof *h->fading;
    if (!h->layer || !h->layer_ok || (!h->fading && !(h->fading = malloc(n))))
        return 0;
    for (int i = 0; i < PR_HUD_FB_W * PR_HUD_FB_H; i++)
        h->fading[i] = LAYER_KEY;
    PrRect r[PR_HUD_RECTS]; /* outside the interface's rectangles the layer holds nothing of use */
    int nr = pr_hud_rects(r, PR_HUD_RECTS);
    for (int k = 0; k < nr; k++)
        for (int y = r[k].y < 0 ? 0 : r[k].y; y < r[k].y + r[k].h && y < PR_HUD_FB_H; y++)
            for (int x = r[k].x < 0 ? 0 : r[k].x; x < r[k].x + r[k].w && x < PR_HUD_FB_W; x++)
                h->fading[y * PR_HUD_FB_W + x] = h->layer[y * PR_HUD_FB_W + x];
    return 1;
}

void pr_hud_fade_draw(PrHud *h, PrFrame *fb, int a256)
{
    if (!h->fading)
        return;
    if (a256 <= 0) {
        free(h->fading);
        h->fading = NULL;
        return;
    }
    for (int i = 0; i < PR_HUD_FB_W * PR_HUD_FB_H; i++) {
        int c = h->fading[i], d = fb->pixels[i], a = a256, q = 256 - a;
        if (c != LAYER_KEY)
            fb->pixels[i] = (uint16_t)((((c >> 11) * a + (d >> 11) * q + 128) >> 8) << 11 |
                                       ((((c >> 5) & 63) * a + ((d >> 5) & 63) * q + 128) >> 8) << 5 | (((c & 31) * a + (d & 31) * q + 128) >> 8));
    }
}

/* the drawn layer pixels over the frame, in every interface rectangle; with
   clip rectangles only where a clip rectangle meets an interface rectangle */
static void blit_layer(PrHud *h, PrFrame *fb, const PrRect *clip, int nclip)
{
    PrRect r[PR_HUD_RECTS];
    int n = pr_hud_rects(r, PR_HUD_RECTS);
    for (int k = 0; k < n; k++) {
        /* the turn band blends (its fade, its soft ends) with the saved
           picture under it: always the whole band */
        int band = h->band_on && r[k].y == (PR_HUD_BANNER_RECT).y && r[k].w == 640;
        const PrRect *cl = band ? NULL : clip, in = band ? r[k] : h->ink[k];
        for (int c = 0; in.w > 0 && c < (cl ? nclip : 1); c++) {
            int x0 = in.x, y0 = in.y, x1 = in.x + in.w, y1 = in.y + in.h;
            if (cl) {
                x0 = x0 > cl[c].x ? x0 : cl[c].x;
                y0 = y0 > cl[c].y ? y0 : cl[c].y;
                x1 = x1 < cl[c].x + cl[c].w ? x1 : cl[c].x + cl[c].w;
                y1 = y1 < cl[c].y + cl[c].h ? y1 : cl[c].y + cl[c].h;
            }
            x0 = x0 < 0 ? 0 : x0;
            y0 = y0 < 0 ? 0 : y0;
            x1 = x1 > fb->width ? fb->width : x1;
            y1 = y1 > fb->height ? fb->height : y1;
            if (!band) {
                for (int y = y0; y < y1 && x0 < x1; y++)
                    pr_row_key(&fb->pixels[y * fb->width + x0], &h->layer[y * fb->width + x0], x1 - x0, LAYER_KEY);
                continue;
            }
            for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++) {
                    uint16_t v = h->layer[y * fb->width + x];
                    if (v == LAYER_KEY)
                        continue;
                    int e = x < 320 ? x : 639 - x, a = h->band_alpha;
                    if (e < 40) /* the ends: measured 2026-12-22 (0 to 40 of 640) */
                        a = a * e / 40;
                    if (a < 256) {
                        uint16_t u = h->under[(y - y0) * 640 + x];
                        int q = 256 - a;
                        v = (uint16_t)((((v >> 11) * a + (u >> 11) * q) >> 8) << 11 |
                                       ((((v >> 5) & 63) * a + ((u >> 5) & 63) * q) >> 8) << 5 | (((v & 31) * a + (u & 31) * q) >> 8));
                    }
                    fb->pixels[y * fb->width + x] = v;
                }
        }
    }
}

/* the new layer: what it draws in each interface rectangle (blit_layer reads
   only there), and what the old one drew that is empty now (h->vacated) */
static void layer_ink(PrHud *h, int w, int hh)
{
    PrRect r[PR_HUD_RECTS];
    int n = pr_hud_rects(r, PR_HUD_RECTS);
    for (int k = 0; k < n; k++) {
        int bx[2][4] = { { w, hh, -1, -1 }, { w, hh, -1, -1 } }; /* the ink, the empty: x0, y0, x1, y1 */
        int x0 = r[k].x < 0 ? 0 : r[k].x, x1 = r[k].x + r[k].w > w ? w : r[k].x + r[k].w;
        for (int y = r[k].y < 0 ? 0 : r[k].y; y < r[k].y + r[k].h && y < hh && x0 < x1; y++) {
            const uint16_t *now = &h->layer[y * w + x0], *old = &h->layer_old[y * w + x0];
            for (int i = 0; i < 2; i++) {
                int a, b;
                if (!(i ? pr_row_gone(old, now, x1 - x0, LAYER_KEY, &a, &b) : pr_row_ink(now, x1 - x0, LAYER_KEY, &a, &b)))
                    continue;
                bx[i][0] = x0 + a < bx[i][0] ? x0 + a : bx[i][0];
                bx[i][1] = y < bx[i][1] ? y : bx[i][1];
                bx[i][2] = x0 + b > bx[i][2] ? x0 + b : bx[i][2];
                bx[i][3] = y;
            }
        }
        h->ink[k] = bx[0][2] < 0 ? (PrRect){ 0, 0, 0, 0 } : (PrRect){ bx[0][0], bx[0][1], bx[0][2] - bx[0][0] + 1, bx[0][3] - bx[0][1] + 1 };
        if (bx[1][2] >= 0)
            h->vacated[h->nvacated++] = (PrRect){ bx[1][0], bx[1][1], bx[1][2] - bx[1][0] + 1, bx[1][3] - bx[1][1] + 1 };
    }
}

/* a status icon with the interface's outline (hudol/...), else the plain one */
const char *pr_hud_status_name(int k)
{
    static const char *const names[PR_ST_COUNT] = {
        [PR_ST_BOOSTED] = "boosted", [PR_ST_BOOSTED_ARI] = "boosted_ari", [PR_ST_MOVEDOWN] = "movedown", [PR_ST_OPENER] = "Pilot_Opener",
        [PR_ST_CLOSER] = "Pilot_Closer", [PR_ST_THICK] = "Pilot_Thick", [PR_ST_ADRENALINE] = "Pilot_Adrenaline", [PR_ST_PAIN] = "Pilot_Pain",
        [PR_ST_REGEN_SKILL] = "Pilot_Regen", [PR_ST_CONSERVATIVE] = "Pilot_Conservative", [PR_ST_FROZEN] = "frozen", [PR_ST_MITES] = "infected",
        [PR_ST_WEB] = "grapple", [PR_ST_NOFIRE] = "fire_immune", [PR_ST_NOSMOKE] = "smoke_immune", [PR_ST_MASSIVE] = "massive",
        [PR_ST_FLYING] = "flying", [PR_ST_ARMOR] = "armor", [PR_ST_BURROW] = "burrow", [PR_ST_EXPLODE] = "explode", [PR_ST_WATER] = "water",
        [PR_ST_ACID_WATER] = "acid_water", [PR_ST_LAVA] = "lava", [PR_ST_FIRE] = "fire", [PR_ST_ACID] = "acid", [PR_ST_SMOKE] = "smoke",
        [PR_ST_ELECTRIC_SMOKE] = "electric_smoke", [PR_ST_FOREST] = "forest", [PR_ST_SAND] = "sand", [PR_ST_CRACK] = "crack",
        [PR_ST_TELE_A] = "tele_A", [PR_ST_TELE_B] = "tele_B", [PR_ST_SHIELD] = "shield", [PR_ST_STABLE] = "guard", [PR_ST_PSION_BOSS] = "psionboss",
        [PR_ST_PSION_HEALTH] = "hp", [PR_ST_PSION_ARMOR] = "armor_leader", [PR_ST_PSION_REGEN] = "regen", [PR_ST_PSION_EXPLODE] = "explode_leader",
        [PR_ST_PSION_FIRE] = "fire_psion", [PR_ST_PSION_SPIDER] = "spider_psion", [PR_ST_TENTACLE] = "tentacle", [PR_ST_SPAWNBLOCK] = "spawnblock",
        [PR_ST_DANGER] = "danger", [PR_ST_KILL] = "kill", [PR_ST_POWEROFF] = "poweroff", [PR_ST_TEMP] = "tempunit", [PR_ST_SELF_REPAIR] = "shield_heal",
        [PR_ST_KICKOFF] = "kickoff", [PR_ST_SHIFTY] = "shifty", [PR_ST_POSTMOVE] = "postmove", [PR_ST_DOUBLESHOT] = "doubleshot",
        [PR_ST_LEADER] = "boss" };
    return k >= 0 && k < PR_ST_COUNT ? names[k] : "";
}

static int icon_ol(const GdPack *pack, const char *name)
{
    char n[240];
    snprintf(n, sizeof n, "hudol/combat/icons/icon_%s.png", name);
    int k = gd_pack_find_image(pack, n, NULL);
    return k >= 0 ? k : gd_pack_find_image(pack, n + 6, NULL);
}

void pr_hud_init(PrHud *h, const GdPack *pack, const PrHudText *text)
{
    memset(h, 0, sizeof *h);
    h->pack = pack;
    h->have_label = pr_font_load(&h->label, pack, "label") == 0;
    h->have_button = pr_font_load(&h->button, pack, "button") == 0;
    h->have_banner = pr_font_load(&h->banner, pack, "banner") == 0;
    h->band_alpha = 256;
    h->bolt = gd_pack_find_image(pack, "ui/power.png", NULL);
    h->have_small = pr_font_load(&h->small, pack, "small") == 0;
    h->have_smallb = pr_font_load(&h->smallb, pack, "smallb") == 0;
    h->have_title = pr_font_load(&h->title, pack, "textb") == 0;
    h->have_body = pr_font_load(&h->body, pack, "text") == 0;
    h->have_toast = pr_font_load(&h->toast, pack, "toast") == 0;
    h->star = gd_pack_find_image(pack, "ui/star.png", NULL);
    h->star_off = gd_pack_find_image(pack, "ui/star_off.png", NULL);
    h->power_off = gd_pack_find_image(pack, "ui/power_off.png", NULL);
    h->core = gd_pack_find_image(pack, "ui/core.png", NULL);
    h->core_off = gd_pack_find_image(pack, "ui/core_off.png", NULL);
    h->attack_order = gd_pack_find_image(pack, "ui/combat/attackorder_on.png", NULL);
    h->repair = gd_pack_find_image(pack, "ui/icon_repair.png", NULL);
    h->icon_move = icon_ol(pack, "move");
    {
        for (int k = 0; k < PR_ST_COUNT; k++) {
            h->icon_trait[k] = icon_ol(pack, pr_hud_status_name(k));
        }
        for (int k = 0; k < 4; k++) {
            char n[48];
            snprintf(n, sizeof n, "arrow_%d", k);
            h->icon_arrow[k] = icon_ol(pack, n);
        }
    }
    if (text)
        h->text = *text;
    row_layout(h);
    h->shown = 0xFFFFFFFFu;
    static uint16_t layer[2][PR_HUD_FB_W * PR_HUD_FB_H]; /* one interface per program */
    h->layer = layer[0];
    h->layer_old = layer[1];
    for (int i = 0; i < PR_HUD_FB_W * PR_HUD_FB_H; i++)
        layer[0][i] = layer[1][i] = LAYER_KEY;
    h->layer_ok = 0;
}

/* the Game Timer UI (Options; VM picture 2026-12-22, battle_coords_timer.png):
   its box over the turns box, the turns and the objectives lower */
static const Box TIMERBOX = { 513, 5, 634, 20, 1 };
#define TIMER_SHIFT 19
static int g_top_shift; /* rows of the turns box and the objectives, set by pr_hud_draw */
static Box lower(Box b)
{
    b.y0 += g_top_shift;
    b.y1 += g_top_shift;
    return b;
}

#define DEPLOY_W 402 /* the deployment's box: at most up to the battery */
PrRect pr_hud_voice_rect(void) { return rect_of(VOICE); }

PrRect pr_hud_place(int part)
{
    switch (part) {
    case PR_HUD_AT_UNDO:
        return rect_of(UNDO);
    case PR_HUD_AT_END:
        return rect_of(END);
    case PR_HUD_AT_WEAPON: /* the first weapon: right of Repair */
        return rect_of((Box){ 98, 299, 135, 341, 1 });
    case PR_HUD_AT_TURNS:
        return rect_of(lower(TURNS));
    case PR_HUD_AT_OBJS: /* one objective */
        return rect_of(lower((Box){ OBJS.x0, OBJS.y0, OBJS.x1, OBJS.y0 + 14 + 27, OBJS.edge }));
    default:
        return rect_of(BAR);
    }
}

int pr_hud_rects(PrRect *out, int max)
{
    const Box all[] = { BAR, END, UNDO, { 9, PANEL_ROW0 - 2, 71, 263, 1 }, lower(TURNS), lower(OBJS), TIMERBOX, { 4, 261, 256, 351, 1 }, { 492, 305, 631, 351, 1 }, RESET,
                        ORDERBTN, { 4, 4, 298, 62, 2 } /* the deployment's box (DEPLOY_W), Remaining Units and the confirm button */, ACTBOX /* the enemy turn's ENEMY ACTIVITY */, { 470, 262, 631, 351, 1 } /* TILEBIG */, { 470, 305, 631, 351, 1 } /* TILEWIDE */, ORDERBOX, { BATTERY.x0, BATTERY.y0, BATTERY.x1, g_bat_low ? 43 : BATTERY.y1, 2, 1 }, VOICE };
    int n = 0;
    if ((int)(sizeof all / sizeof all[0]) > max)
        pr_cap_full("interface rectangles");
    for (int i = 0; i < (int)(sizeof all / sizeof all[0]) && n < max; i++)
        out[n++] = rect_of(all[i]);
    if (n < max) /* before the turn band: the band blends over what lies under it (blit_layer) */
        out[n++] = rect_of(TEMPS);
    if (n < max)
        out[n++] = PR_HUD_END_RECT;
    if (n < max)
        out[n++] = PR_HUD_BANNER_RECT;
    if (n < max)
        out[n++] = PR_HUD_HINT_RECT;
    return n;
}

/* a health box (2136 rows of End Turn pictures 2026-12-22, docs/research/
   ui-audit.md): a 1-pixel frame, dark inside, the pips from the left with
   1-pixel gaps, the lost health dark. The pips' width goes down with the
   health, the box is as wide as its pips. One health left of two or more: red.
   The frame blue-grey, dim when the unit has acted; armor: white with a grey
   line inside, one pixel larger. (cx, y): the middle of the top edge. */
static void hp_box_px(PrFrame *fb, int cx, int y, int h, const PrHudMech *m)
{
    static const uint8_t PIP[9] = { 12, 12, 7, 5, 4, 3, 2, 2, 2 };
    int mx = m->max_health > 0 ? m->max_health : m->health;
    if (mx < 1)
        mx = 1;
    int lit = m->active && m->health > 0, pw = mx < 9 ? PIP[mx] : 1, w = mx * pw + mx - 1 + 4;
    PrRect r = { cx - w / 2, y, w, h };
    pr_fill(fb, r, lit ? HP_BOX : HP_BOX_OFF);
    if (m->armor && m->health > 0) {
        frame(fb, (PrRect){ r.x - 1, r.y - 1, r.w + 2, r.h + 2 }, lit ? RGB(189, 190, 189) : RGB(107, 105, 107));
        frame(fb, r, lit ? RGB(74, 73, 74) : RGB(41, 40, 41));
    } else
        frame(fb, r, m->health <= 0 ? RGB(24, 32, 41) : lit ? BORDER : BORDER_OFF);
    uint16_t c = m->health == 1 && mx > 1 ? (lit ? HP_LAST : HP_LAST_ACTED) : lit ? HP_ON : HP_ACTED;
    for (int i = 0; i < m->health && i < mx; i++)
        pr_fill(fb, (PrRect){ r.x + 2 + i * (pw + 1), y + 2, pw, h - 4 }, c);
}

/* the mech panel (picture 2026-11-11 01:25; docs/research/hud.md) */
static void mech_panel(PrHud *h, const PrHudState *hs, PrFrame *fb)
{
    box(fb, PANEL, FILL_PANEL);
    g_edge = BORDER; /* its rows keep theirs */
    for (int k = 0; k < hs->nmech && k < PR_HUD_MECHS; k++) {
        const PrHudMech *m = &hs->mech[k];
        int y0 = PANEL_ROW0 + 33 * k;
        Box row = { 9, y0, 69, y0 + 31, 1 };
        /* End Turn armed: the rows of mechs that can still act blink with it
; the selected row's yellow frame hid the
           blink: in the on phase
           its fill turns a lighter olive and its frame doubles */
        int armed = hs->end_confirm == 2 && hs->player_turn && m->active && m->health > 0;
        int off = m->health <= 0 || (hs->player_turn && !m->active); /* acted or lost: the row dark (2026-12-22) */
        box(fb, row, m->selected ? (armed ? FILL_SELECTED_BLINK : FILL_SELECTED) : off ? FILL_ROW_OFF : FILL_ROW);
        if (off && !m->selected)
            frame(fb, rect_of(row), BORDER_OFF);
        /* a mech that has acted in the player turn: grey portrait and icon
; the game's form is
           its own colours at half the brightness (2026-12-22) */
        uint16_t grey = hs->player_turn && !m->active && m->health > 0 ? PR_HUD_HALF : 0;
        /* a destroyed mech (tester 2026-11-28: "no change to indicate a
           deceased pilot"): game video 2026-11-28 02:14:12 (an ArtiMech
           killed, frame 3808718, tools/vm/eventpic.py): the row's portrait
           and icon dark (about 30 %), the word "Disabled" (Pilot_Disabled)
           in light grey across the row's middle */
        int dead = m->health <= 0;
        PrRect rw = rect_of(row);
        image(fb, h->pack, m->portrait, HX(14), rw.y + 1, dead ? PR_HUD_DARK : grey);
        /* the line between the portrait and the mech */
        pr_fill(fb, (PrRect){ HX(14) + 38, rw.y + 1, 1, rw.h - 2 }, off ? BORDER_OFF : BORDER);
        { /* centred in the row's right part (x 40 to 69) over the health bar */
            int iw = 0, ih = 0;
            if (m->icon >= 0) {
                GdImage im;
                gd_pack_image_at(h->pack, m->icon, &im);
                iw = im.width, ih = im.height;
            }
            int cx = HX(55), top = HY(y0 + 1), bot = HY(y0 + 22);
            image(fb, h->pack, m->icon, cx - iw / 2, top + (bot - top - ih) / 2, dead ? PR_HUD_DARK : grey);
        }
        if (dead && h->text.disabled[0])
            label_c(fb, &h->small, h->have_small, 39, y0 + 12, h->text.disabled, RGB(200, 204, 212));
        if (m->selected) /* the yellow frame inside the row */
            frame(fb, R(10, y0, 59, 32), SELECTED);
        if (armed) {
            PrRect fr = R(9, y0, 61, 32);
            frame(fb, fr, SELECTED);
            if (m->selected)
                frame(fb, (PrRect){ fr.x + 1, fr.y + 1, fr.w - 2, fr.h - 2 }, SELECTED);
        }
        if (m->level >= 0) {
            /* the pilot's XP bar and rank (tester 2026-12-03: "match the base
               game"; measured on 400 VM pictures 2026-12-03, 1280 x 720,
               here at 0.75): a track 5 px wide on the portrait's left edge
               (x 23 to 27, y 244 to 291 for a row framed at 20, 243), the
               fill 3 px wide from the bottom: XP of the level's need (25,
               50); level 2 full and green. Under it the rank, the game's
               portraits/level_pip1 (level 0), _pip2 (1), _pip3 (2, green).
               A mech that can act: fill (255, 255, 99) (green 0, 255, 0),
               track (8, 12, 16), the rank lit; else fill (140, 142, 49)
               (green 0, 142, 0), track (0, 4, 8), the rank at 0.19 */
            int rx = HX(10), ry = HY(y0);
            int lit = hs->player_turn && m->active && m->health > 0;
            int maxed = m->level >= 2;
            pr_fill(fb, (PrRect){ rx + 2, ry + 1, 4, 36 }, lit ? RGB(8, 12, 16) : RGB(0, 4, 8));
            int fh = maxed ? 36 : 36 * (m->xp256 > 256 ? 256 : m->xp256) / 256;
            uint16_t fc = maxed ? (lit ? RGB(0, 255, 0) : RGB(0, 142, 0)) : (lit ? RGB(255, 255, 99) : RGB(140, 142, 49));
            if (fh > 0)
                pr_fill(fb, (PrRect){ rx + 3, ry + 1 + 36 - fh, 2, fh }, fc);
            static int pip[3] = { -2, -2, -2 };
            if (pip[0] == -2)
                for (int k = 0; k < 3; k++) {
                    char n[120];
                    snprintf(n, sizeof n, "portraits/level_pip%d.png", k + 1);
                    pip[k] = gd_pack_find_image(h->pack, n, NULL);
                }
            int pk = pip[m->level > 2 ? 2 : m->level];
            if (pk >= 0)
                image_scaled(fb, h->pack, pk, rx, ry + 37, lit ? 100 : 19);
        }
        /* health: an 11 x 4 box at (51, y0 + 24); the pips share 9 pixels with
           1-pixel gaps (2 health: 3 px each, 3: 2 px, 5: 1 px), centred */
        hp_box_px(fb, HX(55), HY(y0 + 24), 9, m);
        /* a kill's "+N" in green: the game draws it right of the row (burst
           033032_9); ours inside the row over the icon, as the interface layer
           only covers the panel's rectangle */
        if (m->xp[0])
            label(fb, &h->label, h->have_label, 49, y0 + 11, m->xp, 0x47E8u);
    }
    /* allied units: narrow rows at the same 33-row pitch under the mechs
       (comparison 0601_082, Mission_Tanks: two tanks; x 9 to 40) */
    /* The game keeps the allies behind a small tab under the mechs (videos
       0680_079 Train and 0680_084 Tanks: the tab most of the time; the narrow
       rows only when it is open). Ours: the tab, the rows while L1 is held
. */
    /* tester 2026-11-26 ("the bonus objective units should match the game:
       icons with health under the unit rows"): comparison 0724_459
       (Mission_Artillery) at 60 s shows the Artillery Support's narrow row
       (icon, health bar) open under the mechs; ours: the rows always, the
       tab only when there is no room for them */
    /* End Turn armed: the bonus units that can still act blink too (tester
       2026-11-29: "the bonus units don't have the flashing warning") */
    /* a temporary unit's box: beside its mech's row and as high, 30 wide (VM
       video 2026-12-23 03:18:01, log 1383). Two for one mech: side by side
       (PROVISIONAL, not seen) */
    for (int k = 0; k < hs->ntemp && k < PR_HUD_MECHS; k++) {
        const PrHudMech *m = &hs->temp[k];
        int y0 = PANEL_ROW0 + 33 * hs->temp_row[k], x0 = 73, iw = 0, ih = 0;
        for (int j = 0; j < k; j++)
            x0 += hs->temp_row[j] == hs->temp_row[k] ? 31 : 0;
        Box bx = { x0, y0, x0 + 29, y0 + 31, 1 };
        int armed = hs->end_confirm == 2 && hs->player_turn && m->active && m->health > 0;
        int off = m->health <= 0 || (hs->player_turn && !m->active);
        box(fb, bx, armed ? FILL_SELECTED_BLINK : m->selected ? FILL_SELECTED : off ? FILL_ROW_OFF : FILL_ROW);
        frame(fb, rect_of(bx), armed || m->selected ? SELECTED : off ? BORDER_OFF : BORDER);
        if (m->icon >= 0) {
            GdImage im;
            gd_pack_image_at(h->pack, m->icon, &im);
            iw = im.width, ih = im.height;
        }
        int top = HY(y0 + 1), bot = HY(y0 + 22);
        image(fb, h->pack, m->icon, HX(x0 + 15) - iw / 2, top + (bot - top - ih) / 2, off ? PR_HUD_HALF : 0);
        hp_box_px(fb, HX(x0 + 15), HY(y0 + 24), 9, m);
    }
    int ally_armed = 0;
    for (int k = 0; k < hs->nally && k < PR_HUD_MECHS; k++)
        ally_armed |= hs->end_confirm == 2 && hs->player_turn && hs->ally[k].active && hs->ally[k].health > 0;
    /* the allied units' rows (tester 2026-12-13: the two Mission_Tanks tanks
       showed as one box with a tank and two health bars, the second tank
       under it outside any box): a frame under the mech panel, one row per
       unit across the panel's width, its icon left, its health right; a
       selected unit's row olive with a yellow frame, as a mech's */
    /* every row above 200 interface units: pr_hud_y places 200 and lower
       from the screen's bottom, so a box across 200 came out 1 pixel high and
       the next row's parts landed in the row above (the "one box, two bars") */
    const int ATOP = PANEL_ROW0 + 101, AH = 20, APITCH = 22;
    if (hs->nally > 0 && ATOP + 2 + APITCH * hs->nally > 199 && !hs->allies_open) {
        int y0 = ATOP;
        box(fb, (Box){ 9, y0, 33, y0 + 9, 1 }, ally_armed ? FILL_SELECTED_BLINK : FILL_ROW);
        if (ally_armed)
            frame(fb, rect_of((Box){ 9, y0, 33, y0 + 9, 1 }), SELECTED);
        for (int r = 0; r < 4; r++) /* a small white triangle pointing up */
            pr_fill(fb, R(21 - r, y0 + 3 + r, 1 + 2 * r, 1), TEXT);
        return;
    }
    for (int k = 0; k < hs->nally && k < PR_HUD_MECHS; k++) {
        const PrHudMech *m = &hs->ally[k];
        int y0 = ATOP + 2 + APITCH * k;
        Box row = { 9, y0, 69, y0 + AH, 1 };
        int armed = hs->end_confirm == 2 && hs->player_turn && m->active && m->health > 0;
        box(fb, row, m->selected ? (armed ? FILL_SELECTED_BLINK : FILL_SELECTED) : armed ? FILL_SELECTED_BLINK : FILL_ROW);
        frame(fb, rect_of(row), armed || m->selected ? SELECTED : BORDER); /* every side: the row reads as a box */
        /* a unit that has acted: its icon grey, as a mech's (tester 2026-11-27:
           "the terraformer icon does not get greyed out after it attacks";
           game video 2026-11-26 15:20:37: the row's icon darker) */
        image(fb, h->pack, m->icon, HX(14), HY(y0 + 1), hs->player_turn && !m->active && m->health > 0 ? PR_HUD_HALF : 0);
        hp_box_px(fb, HX(57), HY(y0 + 8), 8, m);
    }
}

/* text with a 1-pixel dark outline (the header tab) */
/* text with a 1-pixel dark outline at screen column sx (the header tab) */
static void outlined(PrFrame *fb, const PrFont *f, int have, int sx, int y, const char *s)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    int sy = HY(y) - (have ? f->cap_top : 0);
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if ((dx || dy) && have)
                pr_font_draw(fb, f, sx + dx, sy + dy, s, OUTLINE, all);
    label_at(fb, f, have, sx, y, s, TEXT);
}

static int width_of(const PrFont *f, int have, const char *s);

/* outlined text in a colour, centred on screen column cx */
static void outlined_c(PrFrame *fb, const PrFont *f, int have, int cx, int y, const char *s, uint16_t color)
{
    int sx = cx - width_of(f, have, s) / 2;
    outlined(fb, f, have, sx, y, s);
    label_at(fb, f, have, sx, y, s, color);
}

static int width_of(const PrFont *f, int have, const char *s)
{
    return have ? pr_font_width(f, s) : (int)strlen(s) * PR_CHAR_W;
}

/* text that must fit between layout columns x0 and x1: the given font, else
   the small one, else cut */
static void label_fit(PrFrame *fb, PrHud *h, const PrFont *f, int have, int x0, int x1, int y, const char *s,
                      uint16_t color)
{
    int room = HX(x1) - HX(x0);
    if (have && pr_font_width(f, s) > room && h->have_small) {
        f = &h->small;
        y += 1;
    }
    PrRect clip = { HX(x0), 0, room, fb->height };
    if (have || h->have_small)
        pr_font_draw(fb, f, HX(x0), HY(y) - f->cap_top, s, color, clip);
    else
        pr_text(fb, HX(x0), HY(y), s, color, clip);
}

/* tester 2026-11-26 ("the lettering is not centred"): text centred in the
   screen rectangle r, both ways. The label font on one line; when too wide,
   split at its middle space into two lines; then the small font (one line,
   then two); last, cut at r. */
static int label_box_ex(PrFrame *fb, PrHud *h, PrRect r, const char *s, uint16_t color, int draw)
{
    const PrFont *fonts[2] = { h->have_label ? &h->label : NULL, h->have_small ? &h->small : NULL };
    char a[192], b[192];
    const char *sp = NULL; /* the space nearest the middle */
    size_t n = strlen(s);
    for (const char *c = s; *c; c++)
        if (*c == ' ' && (!sp || labs((long)(c - s) - (long)n / 2) < labs((long)(sp - s) - (long)n / 2)))
            sp = c;
    snprintf(a, sizeof a, "%.*s", sp ? (int)(sp - s) : (int)n, s);
    snprintf(b, sizeof b, "%s", sp ? sp + 1 : "");
    for (int pass = 0; pass < 4; pass++) {
        const PrFont *f = fonts[pass / 2];
        if (!f)
            continue;
        int two = pass & 1, cap = f->ascent - f->cap_top, lh = cap + 3;
        if (two && !sp)
            continue;
        int w1 = pr_font_width(f, two ? a : s), w2 = two ? pr_font_width(f, b) : 0;
        int fits = (w1 > w2 ? w1 : w2) <= r.w - 2 && (two ? 2 * cap + 3 : cap) <= r.h;
        if (!fits && pass < 3)
            continue;
        int cy = r.y + r.h / 2;
        if (!draw)
            return w1 > w2 ? w1 : w2;
        if (!two) {
            pr_font_draw(fb, f, r.x + (r.w - w1) / 2, pr_text_y_centred(f, cy), s, color, r);
        } else {
            pr_font_draw(fb, f, r.x + (r.w - w1) / 2, pr_text_y_centred(f, cy - lh / 2), a, color, r);
            pr_font_draw(fb, f, r.x + (r.w - w2) / 2, pr_text_y_centred(f, cy - lh / 2 + lh), b, color, r);
        }
        return w1 > w2 ? w1 : w2;
    }
    if (draw)
        pr_text(fb, r.x + 1, r.y + (r.h - 8) / 2, s, color, r);
    return r.w;
}

static void label_box(PrFrame *fb, PrHud *h, PrRect r, const char *s, uint16_t color)
{
    label_box_ex(fb, h, r, s, color, 1);
}

/* the device button of an action, in front of its box's text (tester idea
   2026-11-11; the game's controller mode does the same: "Y End Turn", "LT
   Undo Move", "View Reset Turn"): our badge, the Miyoo button's label */
static void badge(PrFrame *fb, PrHud *h, int x, int y, int w, const char *key, uint16_t color)
{
    PrRect r = R(x, y, w, 9);
    /* tester 2026-11-26 (controller-mode look): the pad's own button, as a
       glyph (pr_glyph.h) fitted into the badge's box; greyed when the action
       is not available (color TEXT_DIM) */
    if (pr_glyph_known(key)) {
        pr_glyph_draw_in(fb, h->have_small ? &h->small : NULL, r, key, color == TEXT_DIM);
        return;
    }
    pr_fill(fb, r, color);
    pr_fill(fb, (PrRect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, OUTLINE);
    if (h->have_small) {
        int tw = pr_font_width(&h->small, key);
        pr_font_draw(fb, &h->small, r.x + (r.w - tw) / 2, r.y + (r.h - h->small.height) / 2 + 1, key, color,
                     (PrRect){ 0, 0, fb->width, fb->height });
    }
}

/* the badge in screen rectangle r (badge() in interface units) */
static void badge_at(PrFrame *fb, PrHud *h, PrRect r, const char *key, uint16_t color)
{
    if (pr_glyph_known(key)) {
        pr_glyph_draw_in(fb, h->have_small ? &h->small : NULL, r, key, color == TEXT_DIM);
        return;
    }
    pr_fill(fb, r, color);
    pr_fill(fb, (PrRect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, OUTLINE);
}

/* tester 2026-11-26 ("icons a bit off center", "the SEL icon touching the
   edge of the text box"): a button box's badge (kw interface units wide)
   and its words centred together in box b, both ways, at least PAD screen
   pixels from the box's edges; one: the words on one line in font one (End
   Turn), else label_box's fitting (one or two lines) */
#define KEY_PAD 4
#define KEY_GAP 6
static void key_label(PrFrame *fb, PrHud *h, Box b, int kw, const char *key, uint16_t kcolor, const char *text,
                      const PrFont *one, uint16_t color)
{
    PrRect r = rect_of(b);
    int e = (b.edge * PR_HUD_NUM) / PR_HUD_DEN; /* the inside of box() */
    r = (PrRect){ r.x + 1, r.y + 1, r.w - 1 - e, r.h - 1 - e };
    PrRect k = R(0, 0, kw, 9);
    int room = r.w - 2 * KEY_PAD - k.w - KEY_GAP;
    PrRect tr = { 0, r.y + 1, room, r.h - 2 };
    char l2[2][96] = { "", "" };
    int two = one && h->have_label && ((g_row2[0] && b.x0 == END.x0) || (g_row2[1] && b.x0 == UNDO.x0) || (g_row2[2] && b.x0 == RESET.x0) || (g_row2[3] && b.x0 == ORDERBTN.x0));
    int tw = two ? row_split(h, text, l2) : one ? pr_font_width(one, text) : label_box_ex(fb, h, tr, text, color, 0);
    if (tw > room)
        tw = room;
    int x0 = r.x + (r.w - (k.w + KEY_GAP + tw)) / 2;
    if (x0 < r.x + KEY_PAD)
        x0 = r.x + KEY_PAD;
    k.x = x0;
    k.y = r.y + (r.h - k.h) / 2;
    badge_at(fb, h, k, key, kcolor);
    tr.x = k.x + k.w + KEY_GAP;
    tr.w = tw;
    if (two)
        for (int k = 0; k < 2; k++)
            pr_font_draw(fb, &h->label, tr.x + (tw - pr_font_width(&h->label, l2[k])) / 2, pr_text_y_centred(&h->label, r.y + r.h / 2 + (k ? 6 : -5)), l2[k], color, r);
    else if (one)
        pr_font_draw(fb, one, tr.x, pr_text_y_centred(one, r.y + r.h / 2), text, color,
                     (PrRect){ tr.x, r.y, r.x + r.w - KEY_PAD - tr.x, r.h });
    else
        label_box(fb, h, tr, text, color);
}

/* TEXT in two lines of the label font, about equal; the width of the wider one
   (one line when it cannot break) */
static int row_split(const PrHud *h, const char *text, char l[2][96])
{
    int all = pr_font_width(&h->label, text);
    l[0][0] = l[1][0] = '\0';
    for (int w = all / 2; w < all; w += 3) {
        const char *next = text, *end;
        size_t n = pr_font_line(&h->label, text, w, &next);
        if (n == 0 || !*next || pr_font_width(&h->label, next) > w)
            continue;
        size_t m = pr_font_line(&h->label, next, w, &end);
        if (*end)
            continue;
        snprintf(l[0], 96, "%.*s", (int)n, text);
        snprintf(l[1], 96, "%.*s", (int)m, next);
        int a = pr_font_width(&h->label, l[0]), b = pr_font_width(&h->label, l[1]);
        return a > b ? a : b;
    }
    snprintf(l[0], 96, "%s", text);
    return all;
}

static const char *undo_words(const PrHud *h, char *out, size_t cap)
{
    if (h->text.row_undo[0])
        return h->text.row_undo;
    snprintf(out, cap, "%s%s%s", h->text.undo[0], h->text.undo[1][0] ? " " : "", h->text.undo[1]);
    return out;
}

static Box battery_box(const PrHudState *hs)
{
    Box b = BATTERY;
    if (g_bat_low && !hs->deploy) {
        b.y0 += BAR.y0 - END.y0;
        b.y1 += BAR.y0 - END.y0;
    }
    return b;
}

/* The top row for the words in use: each button as wide as its badge and words
   need, never narrower than the English one; the row ends before the battery.
   The power bar's columns likewise. PROVISIONAL for the languages: the game's row
   was seen in English, Russian and Thai (VM 2026-12-26), not measured */
static void row_layout(PrHud *h)
{
    static const Box EN[5] = { { 9, 4, 61, 21, 2, 0 }, { 62, 4, 123, 21, 2, 0 }, { 124, 4, 189, 21, 2, 0 }, { 190, 4, 260, 21, 2, 0 }, { 9, 24, 191, 43, 2, 0 } };
    static const int KEYW[4] = { 9, 11, 15, 15 };
    Box *b[5] = { &END, &UNDO, &RESET, &ORDERBTN, &BAR };
    const PrFont *f = h->have_smallb ? &h->smallb : h->have_small ? &h->small : NULL;
    for (int k = 0; k < 5; k++)
        *b[k] = EN[k];
    ORDERBOX.x1 = pr_lang_now() == PR_LANG_EN ? 133 : 160;
    g_pow_shift = g_def_shift = g_bat_low = 0;
    memset(g_row2, 0, sizeof g_row2);
    if (!f || !h->have_label || pr_lang_now() == PR_LANG_EN)
        return;
    char ut[144];
    const char *t[4] = { h->text.end_turn, undo_words(h, ut, sizeof ut), h->text.row_reset[0] ? h->text.row_reset : h->text.reset, h->text.row_order };
    int w[4], sum = 0;
    for (int k = 0; k < 4; k++) {
        int px = 2 * KEY_PAD + R(0, 0, KEYW[k], 9).w + KEY_GAP + pr_font_width(f, t[k]) + 4;
        w[k] = (px * PR_HUD_DEN + PR_HUD_NUM - 1) / PR_HUD_NUM;
        sum += w[k];
    }
    int room = (rect_of(BATTERY).x - 2) * PR_HUD_DEN / PR_HUD_NUM - 9;
    for (int k = 0; k < 4; k++)
        g_row2[k] = 0;
    while (sum > room) { /* too long: the button that wins most gets two lines in the small capitals (the game's own form with the mouse) */
        int bk = -1, bw = 0;
        for (int k = 0; k < 4; k++) {
            char l[2][96];
            int px = 2 * KEY_PAD + R(0, 0, KEYW[k], 9).w + KEY_GAP + row_split(h, t[k], l) + 4, n = (px * PR_HUD_DEN + PR_HUD_NUM - 1) / PR_HUD_NUM;
            if (!g_row2[k] && l[1][0] && w[k] - n > (bk < 0 ? 0 : w[bk] - bw))
                bk = k, bw = n;
        }
        if (bk < 0)
            break;
        g_row2[bk] = 1;
        sum -= w[bk] - bw;
        w[bk] = bw;
    }
    if (sum > room + 6) { /* more than the gaps can give: the whole width, up to the turns box */
        g_bat_low = 1;
        room = (HX(TURNS.x0) - 2) * PR_HUD_DEN / PR_HUD_NUM - 9;
    }
    int en = 252, extra = sum > room ? 0 : sum < en ? en - sum : 0;
    for (int k = 0, x = 9; k < 4; k++) {
        int bw = sum > room ? w[k] * room / sum : w[k] + extra / 4;
        *b[k] = (Box){ x, 4, x + bw - 1, 21, 2, 1 };
        x += bw;
    }
    int pw = 0, dw = 0;
    for (int k = 0; k < 2; k++) {
        int a = pr_font_width(&h->label, h->text.power[k]), d = pr_font_width(&h->label, h->text.defense[k]);
        pw = a > pw ? a : pw;
        dw = d > dw ? d : dw;
    }
    g_pow_shift = pw > HX(39) - HX(12) ? pw - (HX(39) - HX(12)) : 0;
    g_def_shift = dw > HX(170) - HX(131) ? dw - (HX(170) - HX(131)) : 0;
    int dx = ((g_pow_shift + g_def_shift) * PR_HUD_DEN + PR_HUD_NUM - 1) / PR_HUD_NUM;
    BAR.x1 += dx;
    BAR.left = 1;
}

void pr_hud_set_text(PrHud *h, const PrHudText *text)
{
    h->text = *text;
    row_layout(h);
    h->shown = 0xFFFFFFFFu;
}

/* the icons in a column right of the portrait, under the name plate (tester
   2026-11-28: "might look better in a vertical line to the right of the
   portrait but underneath the name box"; the game puts them in a row right
   of the name plate): the move icon with the speed on it, then the traits
   and statuses, then the belt arrow; CLOSE MODEL: the order after the
   first two, from one picture */
#define ICON_ROW_X1 255
static void plate_icons(PrHud *h, const PrHudUnit *u, int plate_x1, PrFrame *fb)
{
    GdImage im;
    /* every unit: a row after the name plate, as the game (the player's units: tester 2026-11-29; the enemies': VM survey 2026-12-25) */
    int x = HX(plate_x1 + 3), ry = HY(PLATE.y0) - 1, x1 = HX(ICON_ROW_X1);
    int mid = 21; /* the row's icons are centred on one line (VM lab 2026-12-26: the booster's 26 rows beside 21) */
    if (h->icon_move >= 0) {
        gd_pack_image_at(h->pack, h->icon_move, &im);
        mid = im.height;
    }
    if (u->move >= 0 && h->icon_move >= 0) {
        image(fb, h->pack, h->icon_move, x, ry, 0);
        char num[8];
        snprintf(num, sizeof num, "%d", u->move);
        if (h->have_small) {
            int nw = pr_font_width(&h->small, num), nx = x + (im.width - nw) / 2;
            pr_fill(fb, (PrRect){ nx - 1, ry, nw + 2, h->small.height - 3 }, OUTLINE);
            pr_font_draw(fb, &h->small, nx, ry - 1, num, TEXT, (PrRect){ 0, 0, fb->width, fb->height });
        }
        x += im.width + 2;
    }
    for (int k = 0; k < PR_ST_COUNT; k++) {
        if ((u->icons & PR_ST(k)) && h->icon_trait[k] >= 0) {
            gd_pack_image_at(h->pack, h->icon_trait[k], &im);
            if (x + im.width > x1)
                return; /* the row is full; L1's window lists them all */
            image(fb, h->pack, h->icon_trait[k], x, ry + (mid - im.height + 64) / 2 - 32, 0);
            x += im.width + 2;
        }
    }
    if (u->belt_dir >= 0 && u->belt_dir < 4 && h->icon_arrow[u->belt_dir] >= 0) {
        gd_pack_image_at(h->pack, h->icon_arrow[u->belt_dir], &im);
        if (x + im.width <= x1)
            image(fb, h->pack, h->icon_arrow[u->belt_dir], x, ry, 0);
    }
}

/* a weapon slot of the panel; GLOW: 0 to 16, the yellow pulse over the slot */
static void weapon_slot(PrHud *h, const PrHudUnit *u, int k, int glow, PrFrame *fb)
{
    const int x0 = (u->mech ? 97 : REPAIR.x0) + 70 * k; /* no repair box: the weapons start in its place (VM video 2026-12-23 03:18:01) */
    Box w = { x0, 299, x0 + 70, 341, 1 };
    PrRect wr = rect_of(w);
    box(fb, w, FILL_UNIT);
    /* not powered: the game
       shows the weapon greyed in its slot */
    image(fb, h->pack, u->weapon[k], HX(w.x0 + 7), HY(300), u->weapon_off[k] ? PR_HUD_GREY : u->done || u->blocked[0] ? PR_HUD_DIM : 0);
    if (u->blocked[0] && !u->done && !u->weapon_off[k] && !u->weapon_passive[k]) {
        char l1[96];
        const char *l2 = strchr(u->blocked, '\n');
        snprintf(l1, sizeof l1, "%.*s", (int)(l2 ? l2 - u->blocked : (long)strlen(u->blocked)), u->blocked);
        for (int n = (int)strlen(l1); n > 0 && l1[n - 1] == ' '; n--)
            l1[n - 1] = '\0';
        outlined_c(fb, &h->label, h->have_label, HX(x0 + 40), 308, l1, TEXT);
        if (l2)
            outlined_c(fb, &h->label, h->have_label, HX(x0 + 40), 318, l2 + 1, TEXT);
        if (u->blocked_icon)
            image(fb, h->pack, u->blocked_icon - 1, HX(x0 + 5), HY(328), 0);
    }
    /* the pulse: (235, 206, 134) at up to 39 % over the slot (video 2026-12-22
       21:39:56 and 21:40:05: seven points in three mechs' slots) */
    for (int y = wr.y + 1; glow > 0 && y < wr.y + wr.h - 1; y++)
        for (int x = wr.x + 1; x < wr.x + wr.w - 1; x++) {
            uint16_t *px = &fb->pixels[y * fb->width + x];
            int a = glow * 100 / 16, r = *px >> 11, g = (*px >> 5) & 63, b = *px & 31, dr = 29 - r;
            /* whole steps of red, then green and blue by the same share: rounded
               one by one the dark box went green, brown, yellow (tester
               2026-12-23: "odd yellow flashing with artifacts") */
            if (dr > 7)
                a = (dr * a + 128) / 256 * 256 / dr;
            *px = (uint16_t)((r + (dr * a + 128) / 256) << 11 | (g + ((51 - g) * a + 128) / 256) << 5 | (b + ((17 - b) * a + 128) / 256));
        }
    if (u->weapon_passive[k] && h->text.passive[0]) { /* the tab PASSIVE at the picture's top: 39 of its 60 wide, 8 high, 4 in at the foot (VM survey 2026-12-25) */
        int tx = HX(w.x0 + 7) + 17, ty = wr.y + 1, tw = 59, th = 12;
        for (int y = 0; y < th; y++) {
            int in = y / 2;
            pr_fill(fb, (PrRect){ tx + in, ty + y, tw - 2 * in, 1 }, y == th - 1 ? RGB(84, 82, 120) : RGB(38, 40, 68));
            pr_fill(fb, (PrRect){ tx + in - 1, ty + y, 1, 1 }, OUTLINE);
            pr_fill(fb, (PrRect){ tx + tw - in, ty + y, 1, 1 }, OUTLINE);
        }
        label_c(fb, &h->small, h->have_small, (tx + tw / 2) * PR_HUD_DEN / PR_HUD_NUM, w.y0 + 2, h->text.passive, u->done ? TEXT_DIM : TEXT);
    }
    if (u->uses[k] > 0) { /* a Limited weapon: "Uses: 1" at the slot's foot */
        char t[96];
        snprintf(t, sizeof t, "%s: %d", h->text.uses[0] ? h->text.uses : "Uses", u->uses[k] - 1);
        outlined_c(fb, &h->small, h->have_small, HX(w.x0 + 24), 336, t, u->done || u->blocked[0] ? TEXT_DIM : TEXT);
    }
    if (u->sel_weapon == k) { /* armed: an orange frame, two lines right and below, no badge (the same video) */
        const uint16_t c = RGB(255, 125, 0);
        frame(fb, wr, c);
        pr_fill(fb, (PrRect){ wr.x + wr.w - 2, wr.y, 1, wr.h }, c);
        pr_fill(fb, (PrRect){ wr.x, wr.y + wr.h - 2, wr.w, 1 }, c);
        return;
    }
    if (u->hover)
        return;
    /* its button, as the game's RT / RB badge at the box's lower right
       corner (tester 2026-12-13: a mech's only weapon sits right of the
       repair box, looks like a second slot, and R2 did nothing) */
    if (!u->weapon_passive[k]) /* a passive is not fired: no button */
        badge(fb, h, w.x1 - 12, w.y1 - 10, 11, k ? "R2" : "R1", u->done || u->blocked[0] ? TEXT_DIM : TEXT);
}

/* the board was painted under r in this frame, so the layer (with no pulse on
   it) was copied back over r (2026-12-24: a dark corner on a pulsing weapon
   for one frame) */
static int painted_over(const PrHud *h, PrRect r)
{
    for (int k = 0; h->clip && k < h->nclip; k++) {
        const PrRect *c = &h->clip[k];
        if (c->x < r.x + r.w && r.x < c->x + c->w && c->y < r.y + r.h && r.y < c->y + c->h)
            return 1;
    }
    return 0;
}

int pr_hud_weapon_pulse(PrHud *h, const PrHudState *hs, int force, PrFrame *fb, PrRect *out)
{
    static int was;
    const PrHudUnit *u = &hs->unit;
    int lv = 0;
    if (hs->order.show) { /* the Unit Order panel lies over the slot: the pulse went over it (redraw sweep 2026-12-24) */
        was = 0;
        return 0;
    }
    if (u->show && u->pulse_ms >= 0 && u->sel_weapon < 0 && !u->done && !u->blocked[0]) {
        int t = u->pulse_ms % 1750; /* up and down in 1.45 s, then 0.3 s still */
        lv = t < 1450 ? (int)((1.0 - cos((double)t / 1450.0 * 6.283185307)) * 8.0 + 0.5) : 0;
    }
    if (lv > 0 && !force)
        for (int k = 0; k < u->nweapon && k < 2; k++)
            force |= painted_over(h, R(97 + 70 * k, 299, 71, 43));
    if (lv == was && !(force && lv > 0))
        return 0;
    was = lv;
    if (!u->show)
        return 0;
    int n = 0;
    for (int k = 0; k < u->nweapon && k < 2; k++)
        if (!u->weapon_off[k] && !u->weapon_passive[k]) {
            PrRect r = R(97 + 70 * k, 299, 71, 43);
            weapon_slot(h, u, k, lv, fb);
            if (n++)
                out->w = r.x + r.w - out->x;
            else
                *out = r;
        }
    return n > 0;
}

static void weapon_panel(PrHud *h, const PrHudUnit *u, PrFrame *fb)
{
    int name_x = 32; /* after a wide picture (the train's, tester 2026-12-23) */
    if (u->icon >= 0) {
        GdImage pi;
        gd_pack_image_at(h->pack, u->icon, &pi);
        while (name_x < 46 && HX(name_x) < HX(8) + pi.width - 6)
            name_x++;
    }
    /* a long name: a wider plate, as the game's (Detritus Contraption, VM survey 2026-12-25) */
    Box plate = PLATE;
    if (h->have_title)
        while (plate.x1 < 140 && HX(plate.x1 - 2) - HX(name_x) < pr_font_width(&h->title, u->name))
            plate.x1++;
    box(fb, plate, FILL_UNIT);
    image(fb, h->pack, u->icon, HX(8), HY(261), 0);
    label_fit(fb, h, h->have_title ? &h->title : &h->label, h->have_title || h->have_label, name_x, plate.x1 - 2, 267, u->name, TEXT);
    if (!u->mech || u->wreck) { /* a Vek: the name plate and the portrait only (comparison 0596_082) */
        static const Box VFRAME = { 4, 294, 73, 346, 1 }; /* the frame behind it (picture 2026-12-21 22:23) */
        Box vf = VFRAME;
        int nw = u->ally ? u->nweapon < 2 ? u->nweapon : 2 : 0; /* the player's unit: its weapons too (the walking bomb, the same video) */
        if (nw > 0)
            vf.x1 = REPAIR.x0 + 70 * nw + 3;
        int none = u->portrait < 0 && nw == 0 && !u->pilot[0]; /* no portrait: the plate only (Acid Vat, Boulder; VM survey 2026-12-25) */
        if (!u->bare && !none)
            box(fb, vf, FILL_UNIT);
        for (int k = 0; k < nw; k++)
            weapon_slot(h, u, k, 0, fb);
        if (!none)
            box(fb, PORTRAIT, FILL_UNIT);
        image(fb, h->pack, u->portrait, HX(8), HY(289), u->wreck ? PR_HUD_DIM : 0);
        if (u->pilot[0]) { /* the soldier in it */
            pr_fill(fb, R(8, 342, 62, 9), OUTLINE);
            label_c(fb, &h->small, h->have_small, 39, 343, u->pilot, u->wreck ? RGB(130, 132, 134) : TEXT);
        }
        if (u->wreck && !none) {
            if (h->text.disabled[0])
                outlined_c(fb, &h->label, h->have_label, HX(39), 320, h->text.disabled, RGB(235, 86, 94));
            return; /* no icons (one without a portrait keeps them: the rocket, the dam) */
        }
        plate_icons(h, u, plate.x1, fb);
        return;
    }
    box(fb, WFRAME, FILL_UNIT);
    box(fb, PORTRAIT, FILL_UNIT);
    /* a mech that has acted: the box dark, "Turn Over" across the portrait
       (Pilot_TurnOver; End Turn picture 2026-12-22 17:21:56) */
    uint16_t dim = u->done ? PR_HUD_DIM : 0;
    image(fb, h->pack, u->portrait, HX(8), HY(289), dim);
    if (u->blocked[0] && !u->blocked_ice)
        dim = PR_HUD_DIM; /* the repair too */
    /* the pilot's name on a dark strip at the bottom of the portrait box */
    pr_fill(fb, R(8, 342, 62, 9), OUTLINE);
    label_c(fb, &h->small, h->have_small, 39, 343, u->pilot, u->done ? RGB(130, 132, 134) : TEXT);
    if (u->done && h->text.turn_over[0])
        outlined_c(fb, &h->label, h->have_label, HX(39), 320, h->text.turn_over, RGB(107, 142, 198));
    box(fb, REPAIR, FILL_UNIT);
    if (u->repair >= 0) { /* the pilot's repair skill (weapons/repair*.png), centred in the box */
        GdImage ri;
        PrRect rr = rect_of(REPAIR);
        gd_pack_image_at(h->pack, u->repair, &ri);
        image(fb, h->pack, u->repair, rr.x + (rr.w - ri.width) / 2, rr.y + (rr.h - ri.height) / 2, dim);
    } else
        image(fb, h->pack, h->repair, HX(81), HY(314), dim);
    { /* the repair button, centred in its box */
        PrRect rr = rect_of(REPAIR), k = R(0, 330, 9, 9);
        k.x = rr.x + (rr.w - k.w + 1) / 2; /* the inside is rr.x + 1 .. the 1-pixel right edge (measured: was 1.5 px left) */
        if (u->blocked_icon && !u->done && !u->blocked_ice) {
            GdImage bi;
            gd_pack_image_at(h->pack, u->blocked_icon - 1, &bi);
            image(fb, h->pack, u->blocked_icon - 1, rr.x + (rr.w - bi.width) / 2, rr.y + (rr.h - bi.height) / 2, 0);
        }
        if (!u->hover)
            badge_at(fb, h, k, "Y", u->done || (u->blocked[0] && !u->blocked_ice) ? TEXT_DIM : TEXT); /* Y Repair */
    }
    for (int k = 0; k < u->nweapon && k < 2; k++)
        weapon_slot(h, u, k, 0, fb);
    plate_icons(h, u, plate.x1, fb); /* over the frame: the column between the portrait and the repair box */
}

static const Box TILEWIDE = { 470, 305, 631, 351, 1 }; /* a long text (a time pod) */
static const Box TILEBIG = { 470, 262, 631, 351, 1 }; /* tester 2026-11-18: smaller, clear of the weapon slots, its top level with the unit panel's */

/* the tile box's tile as the game draws it (tester 2026-12-03: "a slice of
   the top of the tile"; VM picture 2026-12-03 15:13 at 1280 x 720): the top
   face whole, then each column's side fading into the box over 24 px (18
   here) below the face's lower edge, nothing under that. The face: the
   isometric diamond of the image's width from its first opaque row */
static void tile_icon_fade(PrFrame *fb, const GdPack *pk, int i, int x, int y, uint16_t bg)
{
    if (i < 0)
        return;
    GdImage im;
    gd_pack_image_at(pk, i, &im);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0;
    int stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    int top = -1;
    for (int r = 0; r < im.height && top < 0; r++)
        for (int c = 0; c < im.width; c++) {
            int on = a4 ? ((im.mask[r * stride + (c >> 1)] >> (c & 1 ? 0 : 4)) & 15) >= 8
                        : (im.mask[r * stride + (c >> 3)] & (0x80 >> (c & 7))) != 0;
            if (on) {
                top = r;
                break;
            }
        }
    if (top < 0)
        return;
    const int FADE = 18;
    int w = im.width;
    for (int c = 0; c < w; c++) {
        int d = 2 * c - w;
        if (d < 0)
            d = -d;
        int edge = top + (w * 2 - d) / 4; /* the face's lower edge in this column */
        for (int r = top; r < im.height && r < edge + FADE; r++) {
            int sx = x + c, sy = y + r;
            if (sx < 0 || sy < 0 || sx >= fb->width || sy >= fb->height)
                continue;
            int on = a4 ? ((im.mask[r * stride + (c >> 1)] >> (c & 1 ? 0 : 4)) & 15) >= 8
                        : (im.mask[r * stride + (c >> 3)] & (0x80 >> (c & 7))) != 0;
            if (!on)
                continue;
            uint16_t v = im.pixels[r * im.width + c];
            if (r >= edge) { /* the side: towards the box's fill */
                int k = (r - edge) * 16 / FADE; /* 0..15 */
                int vr = v >> 11, vg = (v >> 5) & 63, vb = v & 31, br = bg >> 11, bgg = (bg >> 5) & 63, bb = bg & 31;
                v = (uint16_t)(((vr + (br - vr) * k / 16) << 11) | ((vg + (bgg - vg) * k / 16) << 5) | (vb + (bb - vb) * k / 16));
            }
            fb->pixels[sy * fb->width + sx] = v;
        }
    }
}

/* TP1: a pad's picture at half size on the floor image's top face (game video
   1300, 2026-12-22): both start at the diamond's upper corner */
static void tile_icon_pad(PrFrame *fb, const GdPack *pk, int floor, int i, int x, int y)
{
    GdImage im, fl;
    gd_pack_image_at(pk, i, &im);
    gd_pack_image_at(pk, floor, &fl);
    int a4 = (im.flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im.width + 1) / 2 : (im.width + 7) / 8;
    x += fl.width / 2 - im.width / 4;
    for (int r = 0; r < im.height; r += 2)
        for (int c = 0; c < im.width; c += 2) {
            int sx = x + c / 2, sy = y + r / 2;
            int on = a4 ? ((im.mask[r * stride + (c >> 1)] >> 4) & 15) >= 8 : (im.mask[r * stride + (c >> 3)] & (0x80 >> (c & 7))) != 0;
            if (on && sx >= 0 && sy >= 0 && sx < fb->width && sy < fb->height)
                fb->pixels[sy * fb->width + sx] = im.pixels[r * im.width + c];
        }
}

/* part SRC of image IM at (x, y) in the colour RGB (white: as it is); half
   transparent pixels are mixed in */
static void hud_part(PrFrame *fb, const GdImage *im, PrRect src, int x, int y, PrRect clip, uint32_t rgb)
{
    int a4 = (im->flags & GD_IMAGE_ALPHA4) != 0, stride = a4 ? (im->width + 1) / 2 : (im->width + 7) / 8;
    for (int r = 0; r < src.h; r++)
        for (int c = 0; c < src.w; c++) {
            int sx = x + c, sy = y + r, ic = src.x + c, ir = src.y + r;
            if (sx < clip.x || sy < clip.y || sx >= clip.x + clip.w || sy >= clip.y + clip.h || ic >= im->width || ir >= im->height)
                continue;
            int al = a4 ? (im->mask[ir * stride + (ic >> 1)] >> (ic & 1 ? 0 : 4)) & 15 : im->mask[ir * stride + (ic >> 3)] & (0x80 >> (ic & 7)) ? 15 : 0;
            uint16_t v = im->pixels[ir * im->width + ic], *d = &fb->pixels[sy * fb->width + sx];
            int dr = *d >> 11, dg = (*d >> 5) & 63, db = *d & 31;
            unsigned m = pr_mul565((uint16_t)v, (uint32_t)rgb);
            int vr = (int)(m >> 11), vg = (int)(m >> 5 & 63), vb = (int)(m & 31);
            *d = (uint16_t)(((dr + (vr - dr) * al / 15) << 11) | ((dg + (vg - dg) * al / 15) << 5) | (db + (vb - db) * al / 15));
        }
}

/* the tile: its floor, the pad, what stands on it (VM pictures 2026-12-25:
   the floor always at the same place, the rest over it as on the board) */
static void tile_icon(PrFrame *fb, PrHud *h, const PrHudTile *t, int x, int y, PrRect clip)
{
    tile_icon_fade(fb, h->pack, t->image, x, y, FILL_OBJ);
    if (t->pad > 0 && t->image >= 0)
        tile_icon_pad(fb, h->pack, t->image, t->pad - 1, x, y);
    for (int k = 0; k < t->npiece; k++) {
        GdImage im;
        gd_pack_image_at(h->pack, t->piece[k].image, &im);
        int w = im.width / t->piece[k].frames;
        hud_part(fb, &im, (PrRect){ w * t->piece[k].frame, 0, w, im.height }, x + t->piece[k].dx, y + t->piece[k].dy, clip, 0xffffff);
    }
}

static void tile_box(PrHud *h, const PrHudTile *t, PrFrame *fb)
{
    if (t->big == 1) { /* two entries and a rule between them (the game's: VM picture 2026-12-25 14:03) */
        const PrFont *tf = h->have_title ? &h->title : &h->label;
        int ht = h->have_title || h->have_label, large = !t->fine; /* the larger font where it fits */
        const PrFont *f = large ? &h->body : &h->small;
        int have = large ? h->have_body : h->have_small, pitch = large ? 9 : 8, y = 266;
        box(fb, TILEBIG, FILL_OBJ);
        tile_icon(fb, h, t, HX(474), HY(y + 4), (PrRect){ HX(471), HY(263), HX(630) - HX(471), HY(350) - HY(263) });
        label_fit(fb, h, tf, ht, 508, 629, y + 2, t->title, TEXT);
        for (int l = 0; l < t->ntext; l++)
            label(fb, f, have, 508, y + 13 + pitch * l, t->text[l], TEXT);
        y += 13 + pitch * (t->ntext > 2 ? t->ntext : 2) + 2;
        pr_fill(fb, (PrRect){ HX(484), HY(y), HX(618) - HX(484), 1 }, BORDER);
        y += 5;
        if (t->mark_image >= 0) {
            GdImage im;
            gd_pack_image_at(h->pack, t->mark_image, &im);
            hud_part(fb, &im, (PrRect){ 0, 0, im.width, im.height }, HX(474), HY(y + 4), (PrRect){ HX(471), HY(263), HX(630) - HX(471), HY(350) - HY(263) }, t->mark_rgb);
        }
        int x = t->mark_image >= 0 ? 508 : 475; /* no picture: from the left edge */
        label_fit(fb, h, tf, ht, x, 629, y, t->mark_title, TEXT);
        for (int l = 0; l < t->nmark; l++)
            label(fb, f, have, x, y + 11 + pitch * l, t->mark[l], TEXT);
        return;
    }
    int x0 = t->big == 2 ? TILEWIDE.x0 : TILEBOX.x0;
    box(fb, t->big == 2 ? TILEWIDE : TILEBOX, FILL_OBJ);
    tile_icon(fb, h, t, HX(x0 + 6), HY(313), (PrRect){ HX(x0 + 1), HY(306), HX(630) - HX(x0 + 1), HY(350) - HY(306) });
    label_fit(fb, h, h->have_title ? &h->title : &h->label, h->have_title || h->have_label, x0 + 40, 630, 313, t->title, TEXT);
    /* 3 lines at an 8 pixel pitch; 4 at 7 from higher up (the mountain's text) */
    for (int l = 0; l < t->ntext && l < 4; l++)
        label(fb, &h->small, h->have_small, x0 + 40, t->ntext > 3 ? 322 + 7 * l : 326 + 8 * l, t->text[l], TEXT);
}

/* text in screen pixels: its top left corner */
static void text_px(PrFrame *fb, const PrFont *f, int have, int x, int y, const char *s, uint16_t color)
{
    PrRect all = { 0, 0, fb->width, fb->height };
    if (have)
        pr_font_draw(fb, f, x, y, s, color, all);
    else
        pr_text(fb, x, y, s, color, all);
}

/* The mission end panel (PR_HUD_END_RECT): the title, the objective rows
   with their stars, the CONTINUE button at its lower right. The game's
   panel is 250 x 85 layout pixels with the title and the rows centred
   (video 0601_083 at 0:03); ours has the same parts in screen pixels. */
static void turn_banner(PrHud *h, const PrHudState *hs, PrFrame *fb)
{
    PrRect r = PR_HUD_BANNER_RECT;
    /* the game's band across the whole width (tester 2026-11-28: "the
       aesthetics of these screens still need work"; game video 0725_089 at
       75 s: full width, fill about (16, 18, 24), a lighter line (40, 45, 53)
       at its edges; the game also darkens the whole screen behind it: not
       done, CLOSE MODEL). Measured 2026-12-22 (game video, 20:57:21): fill
       (15, 19, 31), edges (82, 91, 109) that come up over the first 80
       pixels, the words 163 pixels for GAME OVER; the fade: blit_layer */
    pr_fill(fb, (PrRect){ 0, r.y, 640, r.h }, RGB(15, 19, 31));
    for (int x = 0; x < 640; x++) {
        int e = x < 320 ? x : 639 - x, k = e < 80 ? e : 80;
        uint16_t c = RGB(15 + 67 * k / 80, 19 + 72 * k / 80, 31 + 78 * k / 80);
        fb->pixels[r.y * fb->width + x] = c;
        fb->pixels[(r.y + r.h - 1) * fb->width + x] = c;
    }
    const PrFont *bf = h->have_banner ? &h->banner : &h->button;
    int have = h->have_banner || h->have_button;
    int tw = width_of(bf, have, hs->banner) + 1;
    int ty = have ? pr_text_y_centred(bf, r.y + (hs->banner2[0] ? 21 : r.h / 2)) : r.y + 16;
    /* bold: drawn twice, one pixel apart */
    text_px(fb, bf, have, 320 - tw / 2, ty, hs->banner, TEXT);
    text_px(fb, bf, have, 320 - tw / 2 + 1, ty, hs->banner, TEXT);
    if (hs->banner2[0]) { /* the game's second line: small, under the title (video 0663_007 at 38.5 s) */
        int sw = width_of(&h->small, h->have_small, hs->banner2);
        text_px(fb, &h->small, h->have_small, 320 - sw / 2, r.y + 37, hs->banner2, RGB(176, 184, 202)); /* grey (the game's) */
    }
}

/* The mission end panel (tester 2026-11-27: "the region secured / continue
   screen could have better aesthetics; the continue could have the A button
   icon next to it"). The game's Region Secured panel (VM picture
   2026-11-27, snap_168243): the title, a rule under it, the objective rows
   (stars, the text; a failed row red with "(Failed)"), and under the panel
   the A button glyph with "Continue" (no button box). */
/* the lines the words t need in tw pixels (voice_popup's wrap), at most max */
static int voice_lines(const PrFont *f, const char *s, int tw, int max)
{
    int n = 0;
    for (; *s && n < max; n++)
        pr_font_line(f, s, tw, &s);
    return n ? n : 1;
}

/* the speech popup as the game's (video 2026-12-22 16:53:57): a white line
   grows to the right (0.13 s), opens up and down (0.13 s) into two black boxes
   with white edges: the portrait with the name on a strip under it, and a
   lower box with the words; it closes the same way back. Place and size ours
. voice.phase: 1 to 4 the line, 5
   to 7 opening, PR_HUD_VOICE_OPEN: all of it */
static void white_box(PrFrame *fb, PrRect b, uint16_t fill)
{
    pr_fill(fb, b, TEXT);
    if (b.w > 2 && b.h > 2)
        pr_fill(fb, (PrRect){ b.x + 1, b.y + 1, b.w - 2, b.h - 2 }, fill);
}

void pr_hud_toast_draw(PrHud *h, const char *head, const char *text, int portrait, PrRect r, PrFrame *fb)
{
    const uint16_t edge = RGB(79, 90, 110), tab = RGB(73, 92, 121), band = RGB(33, 40, 57), fill = RGB(8, 10, 15);
    const PrFont *hf = &h->toast, *tf = h->have_title ? &h->title : &h->small;
    if (!h->have_toast)
        hf = &h->label;
    int tw = pr_font_width(hf, head) + 17, top = r.y + 5, line = r.y + 25;
    pr_fill(fb, (PrRect){ r.x, top, r.w, r.h - 5 }, edge);
    pr_fill(fb, (PrRect){ r.x + 1, top + 1, r.w - 2, line - top - 1 }, band);
    pr_fill(fb, (PrRect){ r.x + 1, line, r.w - 2, r.y + r.h - 1 - line }, fill);
    pr_fill(fb, (PrRect){ r.x, line - 1, r.w, 1 }, edge);
    for (int y = r.y; y < line; y++) { /* the tab, its top right corner cut */
        int cut = 12 - (y - r.y);
        pr_fill(fb, (PrRect){ r.x, y, tw - (cut > 0 ? cut : 0), 1 }, tab);
    }
    PrRect all = { 0, 0, fb->width, fb->height };
    int hy = r.y + (25 - hf->height) / 2;
    for (int k = 0; k < 4; k++)
        pr_font_draw(fb, hf, r.x + 7 + (k == 0) - (k == 1), hy + (k == 2) - (k == 3), head, OUTLINE, all);
    pr_font_draw(fb, hf, r.x + 7, hy, head, TEXT, all);
    PrRect p = { r.x + 12, r.y + 31, 32, 32 };
    if (portrait >= 0) {
        GdImage im;
        gd_pack_image_at(h->pack, portrait, &im);
        p.w = im.width + 2, p.h = im.height + 2;
        pr_fill(fb, p, edge);
        pr_fill(fb, (PrRect){ p.x + 1, p.y + 1, im.width, im.height }, fill);
        image(fb, h->pack, portrait, p.x + 1, p.y + 1, 0);
    }
    int tx = p.x + p.w + 9, room = r.x + r.w - 4 - tx;
    if (h->have_small && pr_font_width(tf, text) > room)
        tf = &h->small;
    const char *next = NULL;
    char l1[180];
    size_t n = pr_font_width(tf, text) > room ? pr_font_line(tf, text, room, &next) : strlen(text); /* longer words: two lines */
    snprintf(l1, sizeof l1, "%.*s", (int)n, text);
    PrRect tc = { p.x, p.y - 4, r.x + r.w - 2 - p.x, p.h + 8 };
    int two = next && *next;
    pr_font_draw(fb, tf, tx, p.y + (p.h - tf->height) / 2 - (two ? tf->height / 2 : 0), l1, TEXT, tc);
    if (two)
        pr_font_draw(fb, tf, tx, p.y + (p.h - tf->height) / 2 + tf->height / 2 + 1, next, TEXT, tc);
}

void pr_hud_voice_draw(PrHud *h, const PrHudState *hs, PrRect r, PrFrame *fb)
{
    int ph = hs->voice.phase ? hs->voice.phase : PR_HUD_VOICE_OPEN, mid = r.y + r.h * 42 / 100, pw = 0;
    GdImage im;
    if (hs->voice.portrait >= 0) {
        gd_pack_image_at(h->pack, hs->voice.portrait, &im);
        pw = im.width;
    }
    if (ph <= 4) {
        pr_fill(fb, (PrRect){ r.x, mid, r.w * ph / 4, 1 }, TEXT);
        return;
    }
    const PrFont *f = h->have_label ? &h->label : &h->small;
    int pitch = f->height - 2, max_lines = (r.h - 4) / pitch; /* tight lines: 4 in the box with the larger font */
    int tx = r.x + (pw > 0 ? pw + 8 : 6), tw = r.x + r.w - 5 - tx, line = 0;
    int lines = h->have_small ? voice_lines(f, hs->voice.text, tw, max_lines) : 1;
    int th = lines * pitch + 12 > r.h ? r.h : lines * pitch + 12, tt = r.y + (r.h - th) * 1 / 3; /* the game's lower box: 0.15 to 0.70 of the portrait's */
    PrRect pbx = { r.x, r.y, pw + 2, r.h }, tb = { r.x + (pw > 0 ? pw + 1 : 0), tt, r.w - (pw > 0 ? pw + 1 : 0), th };
    if (ph < PR_HUD_VOICE_OPEN) { /* opening: black, no words yet */
        int k = ph - 4, y0 = mid - (mid - tb.y) * k / 4, y1 = mid + (tb.y + tb.h - mid) * k / 4;
        white_box(fb, (PrRect){ tb.x, y0, tb.w, y1 - y0 }, OUTLINE);
        if (pw > 0) {
            y0 = mid - (mid - r.y) * k / 4, y1 = mid + (r.y + r.h - mid) * k / 4;
            white_box(fb, (PrRect){ pbx.x, y0, pbx.w, y1 - y0 }, OUTLINE);
        }
        return;
    }
    white_box(fb, tb, FILL_OBJ);
    if (pw > 0) {
        int strip = hs->voice.name[0] && h->have_small ? h->small.height + 1 : 0;
        white_box(fb, pbx, OUTLINE);
        image(fb, h->pack, hs->voice.portrait, r.x + 1, r.y + 1, 0);
        if (hs->voice.over)
            image(fb, h->pack, hs->voice.over - 1, r.x + 1, r.y + 1, 0);
        if (strip) { /* "the names of the pilots are hard to read": white on black under a line */
            char nm[sizeof hs->voice.name];
            snprintf(nm, sizeof nm, "%s", hs->voice.name);
            if (pr_font_width(&h->small, nm) > pw) /* a CEO's full name is wider than our box: the first name, as a pilot's */
                nm[strcspn(nm, " ")] = '\0';
            int sy = r.y + r.h - 1 - strip, nw = pr_font_width(&h->small, nm);
            pr_fill(fb, (PrRect){ r.x + 1, sy, pw, strip }, OUTLINE);
            pr_fill(fb, (PrRect){ r.x + 1, sy, pw, 1 }, TEXT);
            pr_font_draw(fb, &h->small, r.x + 1 + (pw - nw) / 2, sy + 1, nm, TEXT, (PrRect){ r.x + 1, sy, pw, strip });
        } else if (r.h - 2 > im.height)
            pr_fill(fb, (PrRect){ r.x + 1, r.y + 1 + im.height, pw, r.h - 2 - im.height }, OUTLINE);
    }
    if (!h->have_small)
        return;
    /* the words in the larger font (tester 2026-11-28: "the text could be
       larger ... not make the boxes larger") */
    int ty = tb.y + (tb.h - lines * pitch) / 2 + 1;
    const char *s = hs->voice.text, *next;
    char buf[512];
    for (; *s && line < max_lines; line++, s = next) {
        snprintf(buf, sizeof buf, "%.*s", (int)pr_font_line(f, s, tw, &next), s);
        pr_font_draw(fb, f, tx + pr_font_lead(f, buf, tw), ty - 2 + line * pitch, buf, TEXT, (PrRect){ r.x, r.y, r.w, r.h });
    }
}

static void voice_popup(PrHud *h, const PrHudState *hs, PrFrame *fb)
{
    pr_hud_voice_draw(h, hs, rect_of(VOICE), fb);
}

static void end_panel(PrHud *h, const PrHudState *hs, PrFrame *fb)
{
    PrRect r = PR_HUD_END_RECT;
    int rows = hs->end.n < PR_HUD_END_ROWS ? hs->end.n : PR_HUD_END_ROWS;
    int prow = hs->end.npilot > 0 ? 80 : 0; /* the pilots' row (a 44-row portrait, two text lines) */
    int civ = hs->end.civ_title[0] ? 22 : 0; /* "Civilians Protected N" */
    int ph = 54 + rows * 24 + 6 + prow + civ;
    PrRect p = { r.x, r.y, r.w, ph };
    pr_fill(fb, p, BORDER);
    pr_fill(fb, (PrRect){ p.x + 1, p.y + 1, p.w - 2, p.h - 2 }, FILL_OBJ);
    int tw = width_of(&h->button, h->have_button, hs->end.title);
    text_px(fb, &h->button, h->have_button, p.x + (p.w - tw) / 2, p.y + 12, hs->end.title, TEXT);
    pr_fill(fb, (PrRect){ p.x + 1, p.y + 42, p.w - 2, 1 }, BORDER); /* the rule under the title */
    GdImage star;
    int sw = 12;
    if (h->star >= 0) {
        gd_pack_image_at(h->pack, h->star, &star);
        sw = star.width + 1;
    }
    for (int k = 0; k < rows && k < hs->end.shown; k++) {
        int total = hs->end.row[k].total > 3 ? 3 : hs->end.row[k].total < 1 ? 1 : hs->end.row[k].total;
        int failed = hs->end.row[k].lit <= 0;
        int textw = width_of(&h->small, h->have_small, hs->end.row[k].text);
        int x = p.x + (p.w - (total * sw + 8 + textw)) / 2, y = p.y + 54 + k * 24;
        if (x < p.x + 6)
            x = p.x + 6;
        for (int i = 0; i < total; i++) {
            int lit = i < hs->end.row[k].lit, rw = hs->end.row[k].reward;
            image(fb, h->pack, rw == 1 ? (lit ? h->bolt : h->power_off) : rw == 2 ? (lit ? h->core : h->core_off)
                                                                                  : (lit ? h->star : h->star_off),
                  x + i * sw, y - 2, 0);
        }
        text_px(fb, &h->small, h->have_small, x + total * sw + 8, y, hs->end.row[k].text,
                failed ? RGB(232, 88, 80) : TEXT);
    }
    if (prow && hs->end.shown > rows) {
        /* the pilots (the game's picture: a rule, then per pilot its
           portrait, "+N XP" and "have/need" under it, centred columns) */
        int y0 = p.y + ph - prow - civ;
        pr_fill(fb, (PrRect){ p.x + 1, y0, p.w - 2, 1 }, BORDER);
        int n = hs->end.npilot > 3 ? 3 : hs->end.npilot, cw = (p.w - 2) / n;
        for (int k = 0; k < n; k++) {
            int cx = p.x + 1 + cw * k + cw / 2;
            GdImage pi;
            int ih = 0;
            if (hs->end.pilot[k].portrait >= 0) {
                gd_pack_image_at(h->pack, hs->end.pilot[k].portrait, &pi);
                ih = pi.height;
                image(fb, h->pack, hs->end.pilot[k].portrait, cx - pi.width / 2, y0 + 5, 0);
            }
            int ty = y0 + 8 + ih;
            int gw = width_of(&h->small, h->have_small, hs->end.pilot[k].gain);
            text_px(fb, &h->small, h->have_small, cx - gw / 2, ty, hs->end.pilot[k].gain, TEXT);
            int hw = width_of(&h->small, h->have_small, hs->end.pilot[k].have);
            text_px(fb, &h->small, h->have_small, cx - hw / 2, ty + 10, hs->end.pilot[k].have, TEXT);
        }
    }
    if (civ && hs->end.shown > rows + (prow ? 1 : 0)) {
        /* the civilians: the game's own box right of the pilots; ours a row */
        int y0 = p.y + ph - civ;
        pr_fill(fb, (PrRect){ p.x + 1, y0, p.w - 2, 1 }, BORDER);
        char num[48];
        snprintf(num, sizeof num, "%d", hs->end.civ_shown);
        /* the number in the label font, both centred in the row (tester
           2026-11-28: the large number ran over the box) */
        const PrFont *nf = h->have_label ? &h->label : &h->small;
        int have_nf = h->have_label || h->have_small;
        int tw2 = width_of(&h->small, h->have_small, hs->end.civ_title);
        int nw = width_of(nf, have_nf, num);
        int x = p.x + (p.w - (tw2 + 10 + nw)) / 2, cy = y0 + 1 + (civ - 1) / 2;
        text_px(fb, &h->small, h->have_small, x, pr_text_y_centred(&h->small, cy), hs->end.civ_title, TEXT);
        text_px(fb, nf, have_nf, x + tw2 + 10, pr_text_y_centred(nf, cy), num, SELECTED);
    }
    if (hs->end.shown <= rows + (prow ? 1 : 0) + (civ ? 1 : 0))
        return;
    /* the A glyph and "Continue", centred under the panel */
    const PrFont *cf = h->have_label ? &h->label : h->have_small ? &h->small : NULL;
    int cw = cf ? pr_font_width(cf, hs->end.cont) : 0;
    PrRect k = R(0, 0, 9, 9);
    int gap = 6, x0 = p.x + (p.w - (k.w + gap + cw)) / 2, cy = p.y + ph + 16;
    k.x = x0;
    k.y = cy - k.h / 2;
    /* a dark plate under it: the board shows under the panel (the game: its
       darkened map), and the label font needs a dark ground */
    PrRect plate = { x0 - 8, cy - 11, k.w + gap + cw + 16, 22 };
    pr_fill(fb, plate, BORDER);
    pr_fill(fb, (PrRect){ plate.x + 1, plate.y + 1, plate.w - 2, plate.h - 2 }, FILL_OBJ);
    badge_at(fb, h, k, "A", TEXT);
    if (cf)
        pr_font_draw(fb, cf, x0 + k.w + gap, pr_text_y_centred(cf, cy), hs->end.cont, TEXT,
                     (PrRect){ 0, 0, fb->width, fb->height });
}

/* "Victory in N turns" and the objectives (texts from the mission's own
   BaseObjectives, script/gs_play.c gs_objectives) */
/* The Attack Order legend (controller session 2026-11-18, the game's panel
   while the overlay is held: at the top right in place of the objectives).
   Ours at the bottom left (tester K25, 2026-11-19: "the attack order box
   should not cover up any units ... maybe the bottom left"; the larger board
   reaches under the top right panel, the board's left corner leaves the
   bottom left free). Dark box, white edge; each row a large number (red when
   the step happens, grey "0" when not), the step's text (white or grey), its
   icon at the right. Up to 7 rows (the box stays in the bottom anchored part
   of the layout). */

static void order_legend(PrHud *h, const PrHudState *hs, PrFrame *fb)
{
    int n = hs->order.n < ORDER_ROWS ? hs->order.n : ORDER_ROWS;
    Box b = ORDERBOX;
    b.y0 = b.y1 - 10 - 20 * n;
    box(fb, b, FILL_OBJ);
    frame(fb, rect_of(b), RGB(235, 235, 235));
    /* the labels start after the widest number (tester 2026-12-13: "1-3" ran
       into "Enemy Actions"); a label too long for the room before the icon
       takes the small font */
    int numw = 0;
    for (int k = 0; k < n; k++) {
        int w = width_of(&h->button, h->have_button, hs->order.num[k]);
        numw = w > numw ? w : numw;
    }
    int lx = HX(b.x0 + 5) + numw + (HX(8) - HX(0)), ic = b.x1 - 18, room = HX(ic - 2) - lx;
    for (int k = 0; k < n; k++) {
        int y = b.y0 + 5 + 20 * k;
        uint16_t nc = hs->order.active[k] ? RGB(235, 50, 45) : RGB(120, 120, 125);
        uint16_t tc = hs->order.active[k] ? TEXT : RGB(140, 140, 145);
        label(fb, &h->button, h->have_button, b.x0 + 5, y - 1, hs->order.num[k], nc);
        int fits = width_of(&h->label, h->have_label, hs->order.label[k]) <= room;
        if (fits || !h->have_small)
            label_at(fb, &h->label, h->have_label, lx, y + 3, hs->order.label[k], tc);
        else
            label_at(fb, &h->small, h->have_small, lx, y + 4, hs->order.label[k], tc);
        if (hs->order.icon[k] >= 0)
            image(fb, h->pack, hs->order.icon[k], HX(ic), HY(y), 0);
    }
}

static void objectives(PrHud *h, const PrHudState *hs, PrFrame *fb)
{
    const int sh = g_top_shift;
    if (hs->timer[0]) {
        box(fb, TIMERBOX, FILL_OBJ);
        label_c(fb, &h->small, h->have_small, 574, 9, hs->timer, TEXT);
    }
    if (hs->turns_left >= 0) {
        box(fb, lower(TURNS), FILL_OBJ);
        char num[8];
        snprintf(num, sizeof num, "%d", hs->turns_left);
        const char *tw = hs->turns_left == 1 && h->text.turn1[0] ? h->text.turn1 : h->text.turns;
        int w1 = width_of(&h->small, h->have_small, h->text.victory), w2 = width_of(&h->button, h->have_button, num);
        int gap = HX(574) - HX(570); /* 4 layout pixels */
        int w3 = width_of(&h->small, h->have_small, tw), x = HX(570) - (w1 + gap + w2 + gap + w3) / 2;
        label_at(fb, &h->small, h->have_small, x, 17 + sh, h->text.victory, TEXT);
        label_at(fb, &h->button, h->have_button, x + w1 + gap, 14 + sh, num, TEXT);
        label_at(fb, &h->small, h->have_small, x + w1 + gap + w2 + gap, 17 + sh, tw, TEXT);
    }
    if (hs->nobj <= 0)
        return;
    /* rows of 27 pixels for one or two lines (the picture); 9 more per extra line */
    int rows_h = 0;
    for (int k = 0; k < hs->nobj && k < PR_HUD_OBJS; k++)
        rows_h += hs->obj[k].nline > 2 ? 27 + 9 * (hs->obj[k].nline - 2) : 27;
    const Box OB = lower(OBJS);
    Box b = OB;
    b.y1 = 40 + sh + 14 + (hs->obj_collapsed ? 0 : rows_h);
    if (b.y1 > OB.y1)
        b.y1 = OB.y1;
    box(fb, b, FILL_OBJ);
    /* the tab: layout rows 41 to 50, 1 px narrower each side per (screen)
       row; centred in the room right of the R1 badge (tester 2026-12-02: the
       badge covered the tab's left end) */
    for (int sy = HY(41 + sh), r = 0; sy < HY(51 + sh); sy++, r++)
        pr_fill(fb, (PrRect){ HX(531) + r, sy, HX(623) - HX(531) - 2 * r, 1 }, TAB);
    const char *title = hs->obj_final && h->text.bonus_final[0] ? h->text.bonus_final : hs->nobj == 1 && h->text.bonus_one[0] ? h->text.bonus_one : h->text.bonus;
    {
        const PrFont *tf = &h->label;
        int x0 = hs->obj_collapsed ? HX(531) : HX(OBJS.x0) + 4, x1 = HX(631), tw = width_of(tf, h->have_label, title), tx = HX(577) - tw / 2;
        if (tw > HX(618) - HX(536) && tw > x1 - x0 && h->have_small)
            tf = &h->small, tw = pr_font_width(tf, title), tx = HX(577) - tw / 2;
        if (tx + tw > x1)
            tx = x1 - tw;
        if (tx < x0 && tw > HX(618) - HX(536))
            tx = x0;
        outlined(fb, tf, h->have_label, tx, 43 + sh, title);
    }
    if (hs->obj_collapsed) {
        badge(fb, h, 518, 42 + sh, 11, "R1~", TEXT); /* 2 in from the edge */ /* held (filled badge, tester 2026-12-03); inside the panel; hold R1: the whole panel (ours; the game has a collapse tab) */
        return;
    }
    int y = 57 + sh; /* the row's top */
    for (int k = 0; k < hs->nobj && k < PR_HUD_OBJS; k++) {
        const PrHudObj *o = &hs->obj[k];
        if (k > 0)
            y += hs->obj[k - 1].nline > 2 ? 27 + 9 * (hs->obj[k - 1].nline - 2) : 27;
        if (y + 20 > OB.y1)
            break;
        int lit = o->status == 2;
        int icon = o->reward == 1 ? (lit ? h->bolt : h->power_off)
                   : o->reward == 2 ? (lit ? h->core : h->core_off)
                                    : (lit ? h->star : h->star_off);
        int n = o->reward == 0 ? (o->value > 0 ? o->value : 1) : 1;
        if (n > 3)
            n = 3;
        for (int i = 0; i < n && o->reward != 3 && !hs->obj_final /* the game: no star at "Survive the Fight" */; i++) /* 3: the time pod, no icon in the pack (PROVISIONAL) */
            image(fb, h->pack, icon, HX(521 + 10 * i - (n - 1) * 5 + 5), HY(y + 7), 0);
        int ty = y + 5 + (o->nline < 2 ? 4 : 0);
        for (int l = 0; l < o->nline && l < 3; l++)
            label_c(fb, &h->small, h->have_small, 580, ty + 9 * l, o->line[l],
                    o->status == 1 ? RGB(230, 90, 90) : o->status == 2 ? RGB(115, 200, 105) : TEXT); /* done: green (0596_082) */
    }
}

void pr_hud_band(PrHud *h, int on, int alpha, const PrFrame *fb, const PrRect *painted, int n)
{
    PrRect b = PR_HUD_BANNER_RECT, all = { 0, b.y, 640, b.h };
    if (fb->width != 640 || fb->height < b.y + b.h)
        on = 0;
    if (on && !h->band_on) /* it starts: what is on the screen now */
        painted = &all, n = 1;
    for (int k = 0; on && k < n; k++) {
        int x0 = painted[k].x < 0 ? 0 : painted[k].x, x1 = painted[k].x + painted[k].w > 640 ? 640 : painted[k].x + painted[k].w;
        for (int y = painted[k].y < b.y ? b.y : painted[k].y; y < b.y + b.h && y < painted[k].y + painted[k].h && x0 < x1; y++)
            memcpy(&h->under[(y - b.y) * 640 + x0], &fb->pixels[y * 640 + x0], sizeof(uint16_t) * (size_t)(x1 - x0));
    }
    h->band_on = on;
    h->band_alpha = alpha;
}

static PrRect power_rect(int k)
{
    PrRect s = R(58 + 10 * k, 8 + BAR_Y, 7, 13);
    s.x += g_pow_shift;
    s.w = 11;
    return s;
}

/* one slot: its frame and its fill (0: empty) */
static void power_slot(PrFrame *fb, int k, uint16_t edge, uint16_t fill)
{
    PrRect s = power_rect(k);
    frame(fb, s, edge);
    if (fill)
        pr_fill(fb, (PrRect){ s.x + 2, s.y + 2, s.w - 4, s.h - 4 }, fill);
}

int pr_hud_power_fx(PrHud *h, const PrHudState *hs, int force, PrFrame *fb, PrRect *out)
{
    static int was;
    int lv = 0, kind = hs->pow_n > 0 && !hs->deploy && hs->power_only != 2 ? hs->pow_kind : PR_HUD_POW_NONE, t = hs->pow_ms;
    (void)h;
    if (kind == PR_HUD_POW_RISK) { /* 0 to 15: from 22 to 80 % */
        t = t % PR_HUD_POW_RISK_MS * 30 / PR_HUD_POW_RISK_MS;
        t = (t + 22) % 30; /* half way down at its start */
        lv = t < 15 ? t : 29 - t;
    } else if (kind == PR_HUD_POW_LOST)
        lv = t < PR_HUD_POW_RED_MS ? 15 : t < PR_HUD_POW_RED_MS + PR_HUD_POW_FADE_MS ? 15 - (t - PR_HUD_POW_RED_MS) * 15 / PR_HUD_POW_FADE_MS : 0;
    if (kind && !force) {
        PrRect a = power_rect(0), z = power_rect(hs->power > 7 ? hs->power - 1 : 6);
        force = painted_over(h, (PrRect){ a.x, a.y, z.x + z.w - a.x, a.h });
    }
    int now = kind ? kind << 16 | hs->pow_n << 8 | hs->power << 4 | lv : 0;
    if (now == was && !(force && kind))
        return 0;
    was = now;
    if (!kind && (hs->deploy || hs->power_only == 2))
        return 0;
    PrRect a = power_rect(0), z = power_rect(hs->power > 7 ? hs->power - 1 : 6);
    *out = (PrRect){ a.x, a.y, z.x + z.w - a.x, a.h };
    pr_fill(fb, *out, FILL_BAR);
    for (int k = 0; k < 7 || k < hs->power; k++) {
        uint16_t edge = k == hs->power - 1 ? TEXT : BORDER, fill = k < hs->power ? POWER_ON : 0;
        if (kind == PR_HUD_POW_RISK && k < hs->power && k >= hs->power - hs->pow_n) {
            int f = 56 + 149 * lv / 15; /* of 256 */
            fill = RGB(247 * f / 256, 142 * f / 256, 74 * f / 256);
        } else if (kind == PR_HUD_POW_LOST && k >= hs->power && k < hs->power + hs->pow_n) {
            edge = RGB(225, 50, 55);
            fill = lv ? RGB(255 * lv / 15, 8 + 39 * lv / 15, 8 + 37 * lv / 15) : 0;
        } else if (kind == PR_HUD_POW_RESISTED && k < hs->power && k >= hs->power - hs->pow_n)
            edge = RGB(105, 220, 100), fill = RGB(65, 255, 65);
        power_slot(fb, k, edge, fill);
    }
    return 1;
}

/* two short lines in the middle of a column of the power bar; the same word
   twice or no second one: one line */
static void two_lines(PrFrame *fb, PrHud *h, int x, int w, char t[2][64], uint16_t color)
{
    int one = !t[1][0] || strcmp(t[0], t[1]) == 0;
    for (int k = 0; k < (one ? 1 : 2); k++)
        label_at(fb, &h->label, h->have_label, x + (w - width_of(&h->label, h->have_label, t[k])) / 2, BAR_Y + (one ? 12 : 8 + 8 * k), t[k], color);
}

/* the power bar: POWER GRID, the slots, GRID DEFENSE and its % */
static void power_bar(PrHud *h, const PrHudState *hs, PrFrame *fb)
{
    box(fb, BAR, FILL_BAR);
    uint16_t dc = hs->defense_up == 2 ? 0x47E8u /* the alerts' green */ : hs->defense_up ? RGB(255, 255, 104) : TEXT;
    int en = pr_lang_now() == PR_LANG_EN;
    if (en) {
        label(fb, &h->label, h->have_label, 12, 8 + BAR_Y, h->text.power[0], TEXT);
        label(fb, &h->label, h->have_label, 16, 16 + BAR_Y, h->text.power[1], TEXT);
        label(fb, &h->label, h->have_label, 140, 8 + BAR_Y, h->text.defense[0], dc);
        label(fb, &h->label, h->have_label, 132, 16 + BAR_Y, h->text.defense[1], dc);
    } else {
        two_lines(fb, h, HX(12), HX(39) - HX(12) + g_pow_shift, h->text.power, TEXT);
        two_lines(fb, h, HX(131) + g_pow_shift, HX(170) - HX(131) + g_def_shift, h->text.defense, dc);
    }
    image(fb, h->pack, h->bolt, HX(41) + g_pow_shift, HY(8 + BAR_Y), TEXT); /* white in the game's picture */
    /* 7 power slots at a 10 px pitch from x 58, the game's 88 (End Turn pictures
       2026-12-22): each a 1-pixel frame, a dark line, the orange fill; empty:
       the frame alone; the last filled one framed white */
    for (int k = 0; k < 7 || k < hs->power; k++)
        power_slot(fb, k, k == hs->power - 1 ? TEXT : BORDER, k < hs->power ? POWER_ON : 0);
    if (hs->defense >= 0) {
        char pct[48];
        snprintf(pct, sizeof pct, pr_lang_rtl() ? "%%%d" : "%d%%", hs->defense);
        label_at(fb, &h->label, h->have_label, HX(173) + g_pow_shift + g_def_shift, 11 + BAR_Y, pct, dc);
    }
}

int pr_hud_deploy_button(PrHud *h, const PrHudState *hs, int ms, int force, PrFrame *fb, PrRect *out)
{
    static int was = -1;
    if (hs->deploy != 2 || !h->have_label) {
        was = -1;
        return 0;
    }
    /* the fill from the box's (16, 17, 22) to (123, 117, 86) and back, 1.02 s
       (video 2026-12-22 21:39:23, two pulses); 16 levels */
    int lv = (int)((1.0 - cos((double)ms / 1020.0 * 6.283185307)) * 8.0 + 0.5);
    if (lv == was && !force && !painted_over(h, (PrRect){ 0, 0, 260, 90 }))
        return 0;
    was = lv;
    const PrFont *sf = h->have_small ? &h->small : NULL;
    PrRect box0 = rect_of((Box){ 4, 4, 232, 38, 2 });
    int kw = pr_font_width(&h->label, hs->deploy_key), gw = pr_glyph_width(sf, "X");
    PrRect kb = { box0.x + 6, box0.y + box0.h + 8, gw + kw + 22, 22 };
    pr_fill(fb, kb, RGB(16 + 107 * lv / 16, 17 + 100 * lv / 16, 22 + 64 * lv / 16));
    frame(fb, kb, BORDER);
    pr_glyph_draw(fb, sf, kb.x + 6, kb.y + kb.h / 2, "X"); /* X confirms */
    pr_font_draw(fb, &h->label, kb.x + 12 + gw, pr_text_y_centred(&h->label, kb.y + kb.h / 2), hs->deploy_key, TEXT,
                 (PrRect){ 0, 0, fb->width, fb->height });
    *out = kb;
    return 1;
}

int pr_hud_draw(PrHud *h, const PrHudState *hs, PrFrame *fb, int force, PrRect *out, int max)
{
    uint32_t sig = (uint32_t)(hs->enemy_turn != 0) << 30 | (uint32_t)(hs->power & 0xFF) | (uint32_t)((hs->defense + 1) & 0xFF) << 8 |
                   (uint32_t)(hs->player_turn != 0) << 16 | (uint32_t)(hs->can_undo != 0) << 17 |
                   (uint32_t)((hs->turns_left + 1) & 0x3F) << 18 | (uint32_t)(hs->reset & 3) << 24 | (uint32_t)(hs->defense_up & 3) << 28;
    g_top_shift = hs->timer[0] ? TIMER_SHIFT : 0;
    const PrHudUnit *u = &hs->unit;
    for (const char *c = hs->timer; *c; c++)
        sig = sig * 33u + (uint8_t)*c;
    for (const char *c = u->blocked; *c; c++)
        sig = sig * 33u + (uint8_t)*c;
    sig = sig * 31u + (uint32_t)u->done * 3u + (uint32_t)u->hover * 11u + (uint32_t)u->wreck * 13u + (uint32_t)(u->repair + 1) * 7u;
    sig = sig * 31u + (uint32_t)(u->move + 2) * 101u + (uint32_t)u->icons * 7919u + (uint32_t)(u->belt_dir + 2) * 3u;
    sig = sig * 31u + (uint32_t)u->show * 7u + (uint32_t)(u->portrait + 1) * 13u + (uint32_t)(u->sel_weapon + 2) * 17u +
          (uint32_t)(u->weapon[0] + 1) * 19u + (uint32_t)(u->weapon[1] + 1) * 23u + (uint32_t)u->nweapon +
          (uint32_t)(u->weapon_off[0] * 2 + u->weapon_off[1]) * 131u;
    sig = sig * 31u + (uint32_t)(u->icons >> 32); /* more than 32 icons since 2026-12-25: the later ones did not come or go */
    sig = sig * 31u + (uint32_t)(u->icon + 1) * 5u + (uint32_t)u->blocked_icon * 3u + (uint32_t)u->blocked_ice * 7u + (uint32_t)(u->mech != 0) * 2u + (uint32_t)(u->bare != 0) * 32771u + (uint32_t)(u->ally != 0) * 65537u;
    for (int k = 0; k < 2; k++)
        sig = sig * 31u + (uint32_t)u->uses[k] * 2u + (uint32_t)(u->weapon_passive[k] != 0);
    for (const char *c = u->name; *c; c++)
        sig = sig * 33u + (uint8_t)*c;
    sig = sig * 31u + (uint32_t)hs->tile.show * 7u + (uint32_t)(hs->tile.image + 1) * 11u + (uint32_t)hs->tile.pad * 17u + (uint32_t)hs->tile.big * 13u;
    sig = sig * 31u + (uint32_t)hs->order.show * 17u + (uint32_t)hs->order.n;
    for (int k = 0; k < hs->order.n && k < 8; k++) {
        sig = sig * 31u + (uint32_t)hs->order.active[k];
        for (const char *c = hs->order.num[k]; *c; c++)
            sig = sig * 31u + (uint8_t)*c;
    }
    for (int k = 0; k < hs->tile.npiece; k++)
        sig = ((((sig * 31u + (uint32_t)hs->tile.piece[k].image) * 31u + (uint32_t)hs->tile.piece[k].dx) * 31u + (uint32_t)hs->tile.piece[k].dy) * 31u) + (uint32_t)hs->tile.piece[k].frame + 1u;
    if (hs->tile.big == 1) {
        sig = (sig * 31u + (uint32_t)hs->tile.mark_image + 2u) * 31u + hs->tile.mark_rgb;
        for (const char *c = hs->tile.mark_title; *c; c++)
            sig = sig * 31u + (uint8_t)*c;
        for (int l = 0; l < hs->tile.nmark; l++)
            for (const char *c = hs->tile.mark[l]; *c; c++)
                sig = sig * 31u + (uint8_t)*c;
    }
    for (int l = 0; l < hs->tile.ntext && l < 8; l++)
        for (const char *c = hs->tile.text[l]; *c; c++)
            sig = sig * 31u + (uint8_t)*c;
    for (const char *c = hs->tile.title; *c; c++)
        sig = sig * 33u + (uint8_t)*c;
    for (int k = 0; k < hs->nobj && k < PR_HUD_OBJS; k++) {
        const PrHudObj *o = &hs->obj[k];
        sig = sig * 31u + (uint32_t)o->status * 7u + (uint32_t)o->reward * 3u + (uint32_t)o->value;
        for (int l = 0; l < o->nline; l++)
            for (const char *c = o->line[l]; *c; c++)
                sig = sig * 33u + (uint8_t)*c;
    }
    sig = sig * 31u + (uint32_t)hs->obj_collapsed;
    sig = sig * 31u + (uint32_t)hs->end.show * 3u + (uint32_t)hs->end.n + (uint32_t)hs->end.shown * 977u;
    sig = sig * 31u + (uint32_t)hs->end.civ_shown;
    for (const char *c = hs->hint; *c; c++)
        sig = sig * 33u + (uint8_t)*c;
    sig = sig * 31u + (uint32_t)hs->voice.show * 7u + (uint32_t)(hs->voice.portrait + 2) + (uint32_t)hs->voice.phase * 101u + (uint32_t)hs->voice.over * 7919u;
    for (const char *c = hs->voice.text; hs->voice.show && *c; c++)
        sig = sig * 33u + (uint8_t)*c;
    for (const char *c = hs->banner; *c; c++)
        sig = sig * 33u + (uint8_t)*c;
    for (const char *c = hs->banner2; *c; c++)
        sig = sig * 33u + (uint8_t)*c;
    for (int k = 0; hs->end.show && k < hs->end.n && k < PR_HUD_END_ROWS; k++) {
        sig = sig * 31u + (uint32_t)hs->end.row[k].lit * 5u + (uint32_t)hs->end.row[k].total + (uint32_t)hs->end.row[k].reward * 11u;
        for (const char *c = hs->end.row[k].text; *c; c++)
            sig = sig * 33u + (uint8_t)*c;
    }
    for (int k = 0; hs->end.show && k < hs->end.npilot && k < 3; k++) {
        sig = sig * 31u + (uint32_t)(hs->end.pilot[k].portrait + 2);
        for (const char *c = hs->end.pilot[k].gain; *c; c++)
            sig = sig * 33u + (uint8_t)*c;
        for (const char *c = hs->end.pilot[k].have; *c; c++)
            sig = sig * 33u + (uint8_t)*c;
    }
    for (int k = 0; k < hs->nally && k < PR_HUD_MECHS; k++)
        sig = sig * 31u + (uint32_t)hs->ally[k].id * 7u + (uint32_t)hs->ally[k].health * 131u + (uint32_t)(hs->ally[k].icon + 1) +
              (uint32_t)hs->ally[k].active * 65537u + (uint32_t)hs->ally[k].selected * 7919u; /* the selected ally's row redraws */
    for (int k = 0; k < hs->ntemp && k < PR_HUD_MECHS; k++)
        sig = sig * 31u + (uint32_t)hs->temp[k].id * 7u + (uint32_t)hs->temp[k].health * 131u + (uint32_t)(hs->temp[k].icon + 1) +
              (uint32_t)hs->temp[k].active * 65537u + (uint32_t)hs->temp[k].selected * 7919u + (uint32_t)(hs->temp_row[k] + 1) * 263u;
    sig = sig * 31u + (uint32_t)hs->allies_open;
    sig = sig * 31u + (uint32_t)hs->power_only;
    sig = sig * 31u + (uint32_t)hs->resist;
    sig = sig * 31u + (uint32_t)hs->end_confirm + (hs->end_off ? 64u : 0u);
    sig = sig * 31u + (uint32_t)hs->reset_confirm;
    sig = sig * 31u + (uint32_t)hs->reset_left;
    sig = sig * 31u + (uint32_t)(hs->battery_on ? hs->battery + 1 : 0);
    sig = sig * 31u + (uint32_t)hs->deploy;
    for (const char *c = hs->deploy_title; *c; c++)
        sig = sig * 33u + (uint8_t)*c;
    for (int k = 0; k < hs->nmech && k < PR_HUD_MECHS; k++) {
        const PrHudMech *m = &hs->mech[k];
        sig = sig * 31u + (uint32_t)m->id * 7u + (uint32_t)m->health * 131u + (uint32_t)m->max_health * 17u +
              (uint32_t)m->active * 3u + (uint32_t)m->selected * 5u + (uint32_t)m->armor * 41u + (uint32_t)(m->portrait + 1) * 977u +
              (uint32_t)(m->level + 1) * 7919u + (uint32_t)m->xp256 * 101u;
        for (const char *c = m->xp; *c; c++)
            sig = sig * 33u + (uint8_t)*c;
    }
    /* 2026-11-11 (device log: 21.5 ms a frame): the interface is drawn into
       its own layer only when what it shows changes; when the board only
       drew under it, the finished layer is copied over the board again */
    int changed = sig != h->shown || !h->layer_ok;
    h->nvacated = 0; /* also when nothing changed: the last list was painted again in every frame (2026-12-24: 95 % of the frames drew) */
    if (!changed && !force)
        return 0;
    if (!changed) {
        blit_layer(h, fb, h->clip, h->nclip);
        return 0;
    }
    h->shown = sig;
    h->layer_ok = h->layer != NULL;
    if (h->layer) { /* the old layer stays to compare with (layer_ink) */
        uint16_t *old = h->layer;
        h->layer = h->layer_old;
        h->layer_old = old;
        clear_layer(h, fb->width);
    }
    PrFrame lf = { h->layer, fb->width, fb->height }, *real = fb;
    if (h->layer)
        fb = &lf;
    int n = 0;
    if (hs->power_only) {
        if (hs->power_only != 2)
            power_bar(h, hs, fb);
        if (n < max)
            out[n++] = rect_of(BAR);
        if (hs->voice.show) {
            voice_popup(h, hs, fb);
            if (n < max)
                out[n++] = rect_of(VOICE);
        }
        if (hs->banner[0]) {
            turn_banner(h, hs, fb);
            if (n < max)
                out[n++] = PR_HUD_BANNER_RECT;
        }
        goto drawn;
    }
    /* the power box: not in the deployment (the game hides
       the top row and the mech rows until the mechs are down; tester
       2026-12-01, D5) */
    g_edge = RGB(74 + (105 - 74) * hs->resist / 4, 93 + (220 - 93) * hs->resist / 4, 123 + (100 - 123) * hs->resist / 4);
    if (!hs->deploy) /* the power bar: hidden in the deployment too (D5) */
        power_bar(h, hs, fb);
    uint16_t edge = g_edge;
    if (!hs->deploy)
        mech_panel(h, hs, fb);
    g_edge = edge;
    if (n < max)
        out[n++] = rect_of((Box){ 9, PANEL_ROW0 - 2, 71, 263, 1 }); /* the whole panel area of pr_hud_rects (ally rows reach lower: 2 rows of stale pixels with two allies) */
    if ((hs->ntemp > 0 || h->had_temps) && n < max) /* not in the list before: the box showed only when something else drew there */
        out[n++] = rect_of(TEMPS);
    h->had_temps = hs->ntemp > 0;
    objectives(h, hs, fb);
    g_edge = BORDER;
    if (hs->end.show) {
        end_panel(h, hs, fb);
        if (n < max)
            out[n++] = PR_HUD_END_RECT;
    }
    if (hs->voice.show) {
        voice_popup(h, hs, fb);
        if (n < max)
            out[n++] = rect_of(VOICE);
    }
    if (hs->banner[0]) {
        turn_banner(h, hs, fb);
        if (n < max)
            out[n++] = PR_HUD_BANNER_RECT;
    }
    /* Reset Turn (dim: not used yet) and the Attack Order button */
    /* the buttons stay in the enemy turn, greyed (the game's picture
       0723_271: the whole row in the enemy turn); not in the deployment */
    if (!hs->deploy) {
        /* armed (the first press): the box blinks as End Turn's (tester
           2026-12-03) */
        box(fb, RESET, hs->reset_confirm == 2 && hs->reset == 1 ? FILL_SELECTED_BLINK : hs->reset == 1 && hs->player_turn ? FILL_BUTTON : FILL_BAR);
        uint16_t rc = hs->reset == 1 && hs->player_turn ? TEXT : TEXT_DIM;
        if (hs->reset == 2 && h->text.reset_used[0]) {
            /* used: the words only, no button badge (tester 2026-12-03:
               "reset used is getting cut off"; the button does nothing now) */
            PrRect r = rect_of(RESET);
            if (h->have_small) {
                const PrFont *f = &h->small;
                int tw = pr_font_width(f, h->text.reset_used);
                pr_font_draw(fb, f, r.x + (r.w - tw) / 2, pr_text_y_centred(f, r.y + r.h / 2), h->text.reset_used,
                             RGB(232, 88, 80), (PrRect){ r.x + 2, r.y, r.w - 4, r.h }); /* red, as the game's */
            } else
                label_box(fb, h, (PrRect){ r.x + 3, r.y + 2, r.w - 6, r.h - 4 }, h->text.reset_used, RGB(232, 88, 80));
        } else {
            const char *rt = h->text.row_reset[0] ? h->text.row_reset : h->text.reset;
            /* more than one reset left (a Temporal Reset pilot): the game's
               "Reset ( x2)" in its place (VM picture 2026-12-03 18:46) */
            char rx[144];
            const char *d = strstr(h->text.reset_x, "$1");
            if (hs->reset_left >= 2 && d) {
                snprintf(rx, sizeof rx, "%.*s%d%s", (int)(d - h->text.reset_x), h->text.reset_x, hs->reset_left, d + 2);
                rt = rx;
            }
            key_label(fb, h, RESET, 15, "SEL", rc, rt, h->have_smallb ? &h->smallb : h->have_small ? &h->small : NULL, rc);
        }
    }
    /* the Attack Order button: a box of the button row with its L1 badge,
       in both turns (tester 2026-11-28: "the attack order icon might look
       better incorporated in the same style as the other button boxes";
       the game's row has its Unit Order button there too) */
    if (!hs->deploy) { /* the deployment panel takes the row's place */
        box(fb, ORDERBTN, FILL_BUTTON);
        char ot[120];
        snprintf(ot, sizeof ot, "%s%s%s", h->text.order[0], h->text.order[1][0] ? " " : "", h->text.order[1]);
        key_label(fb, h, ORDERBTN, 15, "SEL~", TEXT, h->text.row_order[0] ? h->text.row_order : ot, /* Select held: the held badge, filled */
                  h->have_smallb ? &h->smallb : h->have_small ? &h->small : NULL, TEXT);
    }
    /* the battery: a small box at the end of the top row, a
       cell with 4 bars of charge (red at 20 % and below), the percent under it */
    if (hs->battery_on) {
        uint16_t bc = hs->battery <= 20 ? RGB(230, 70, 60) : TEXT;
        Box bb = battery_box(hs);
        box(fb, bb, FILL_BUTTON);
        PrRect br = rect_of(bb);
        PrRect cell = { br.x + (br.w - 21) / 2, br.y + 4, 19, 8 }, tip = { cell.x + 19, cell.y + 2, 2, 4 };
        pr_fill(fb, cell, bc);
        pr_fill(fb, (PrRect){ cell.x + 1, cell.y + 1, cell.w - 2, cell.h - 2 }, FILL_BAR);
        pr_fill(fb, tip, bc);
        int bars = (hs->battery + 24) / 25, bw = (cell.w - 4 - 3) / 4;
        for (int k = 0; k < bars && k < 4; k++)
            pr_fill(fb, (PrRect){ cell.x + 2 + k * (bw + 1), cell.y + 2, bw, cell.h - 4 }, bc);
        char pct[8];
        snprintf(pct, sizeof pct, pr_lang_rtl() ? "%%%d" : "%d%%", hs->battery);
        const PrFont *pf = h->have_smallb ? &h->smallb : h->have_small ? &h->small : NULL;
        if (pf)
            pr_font_draw(fb, pf, br.x + (br.w - pr_font_width(pf, pct) + 1) / 2, pr_text_y_centred(pf, br.y + 18), pct, bc, br);
    }
    if (n < max)
        out[n++] = rect_of(RESET);
    if (n < max)
        out[n++] = rect_of(ORDERBTN);
    /* with nothing to show, the game keeps two empty boxes (enemy turn
       picture 2026-11-11 01:2x): the portrait box and a wider tile box. Tester
       2026-12-23 ("unnecessary large, usually blank"): ours is drawn as wide
       as a filled one; EMPTY_TILE is only the redrawn area */
    static const Box EMPTY_TILE = { 492, 305, 631, 351, 1 };
    if (hs->tile.show)
        tile_box(h, &hs->tile, fb);
    else
        box_empty(fb, TILEBOX);
    if (n < max)
        out[n++] = rect_of(hs->tile.show && hs->tile.big ? (hs->tile.big == 2 ? TILEWIDE : TILEBIG) : EMPTY_TILE);
    if (!hs->unit.show) {
        box_empty(fb, PORTRAIT);
        if (n < max)
            out[n++] = rect_of(PORTRAIT);
    }
    if (hs->unit.show) {
        weapon_panel(h, &hs->unit, fb);
        if (n < max)
            out[n++] = R(4, 261, 236, 91);
    }
    if (n < max)
        out[n++] = rect_of(lower(TURNS));
    if (n < max)
        out[n++] = rect_of(lower(OBJS));
    if (n < max && hs->timer[0])
        out[n++] = rect_of(TIMERBOX);
    if (n < max)
        out[n++] = rect_of(BAR);
    if (n < max && hs->battery_on)
        out[n++] = rect_of(battery_box(hs));
    /* End Turn and Undo Move: in the player turn only (the game's enemy
       turn pictures show neither) */
    if (hs->enemy_turn && !hs->player_turn) {
        /* the enemy turn's banner (picture 2026-11-11 01:2x): WARNING! and
           ENEMY ACTIVITY in red, centred at x 111, a red line at y 39 */
        const uint16_t red = RGB(246, 49, 45);
        /* under the power bar, right of the mech panel (the game: over the
           board's top, the buttons stay above it) */
        /* the game's form (VM video 2026-12-15 16:45:21, the enemy turn):
           "ENEMY ACTIVITY" in red letters in the top band between the
           buttons and the turn counter, no box, no WARNING! line (tester
           2026-12-15: "could be formatted better"); bold */
        /* in the large font; not over
           the open objectives (R1 held) */
        const PrFont *bf = h->have_button ? &h->button : &h->label;
        int hb = h->have_button || h->have_label;
        if (hs->nobj <= 0 || hs->obj_collapsed) {
            int aw = width_of(bf, hb, h->text.activity);
            if (aw > 200 && h->have_label)
                bf = &h->label, aw = pr_font_width(bf, h->text.activity);
            int ax = HX(ACT_CX) - aw / 2, ay = ACT_Y + g_top_shift;
            if (ax + aw > 636)
                ax = 636 - aw;
            label_at(fb, bf, hb, ax, ay, h->text.activity, red);
            label_at(fb, bf, hb, ax + 1, ay, h->text.activity, red);
        }
        if (n < max)
            out[n++] = rect_of(lower(ACTBOX));
    }
    if (hs->deploy) {
        /* the game's Deploying box (tester 2026-12-01, D2; game video
           2026-12-01 22:32): at the top left, the mech's icon, its name in
           the large font, the instruction under it; when all are placed the
           confirm key (Y) on the title row. Under it, the mechs still to
           place (D4) */
        const PrFont *tf = h->have_button ? &h->button : &h->label;
        if (h->have_label && pr_font_width(tf, hs->deploy_title) + (hs->deploy == 1 ? 46 : 8) + 12 > DEPLOY_W)
            tf = &h->label; /* too long for the box beside the battery (French, Russian) */
        int tw = pr_font_width(tf, hs->deploy_title), iw0 = h->have_small ? pr_font_width(&h->small, hs->deploy_text) : 0;
        if (iw0 > tw)
            tw = iw0;
        Box db = { 4, 4, 232, 38, 2 }; /* as wide as its words (the game's), at most up to the turns box */
        PrRect dr = rect_of(db);
        dr.w = (hs->deploy == 1 ? 46 : 8) + tw + 12;
        if (dr.w > DEPLOY_W)
            dr.w = DEPLOY_W;
        pr_fill(fb, dr, FILL_BUTTON);
        frame(fb, dr, BORDER);
        int x_left = dr.x + 8, x_right = dr.x + dr.w - 4;
        if (hs->deploy == 1 && hs->deploy_icon >= 0) { /* the mech in a 32 px place at the left */
            GdImage di;
            gd_pack_image_at(h->pack, hs->deploy_icon, &di);
            image(fb, h->pack, hs->deploy_icon, dr.x + 6 + (32 - di.width) / 2, dr.y + (dr.h - di.height) / 2, 0);
            x_left = dr.x + 46;
        }
        int th = tf->height, sh = h->have_small ? h->small.height : 0;
        int row1 = dr.y + (dr.h - th - sh - 2) / 2 + th / 2, row2 = row1 + th / 2 + 2 + sh / 2;
        if (h->have_button || h->have_label)
            pr_font_draw(fb, tf, x_left, pr_text_y_centred(tf, row1), hs->deploy_title, TEXT,
                         (PrRect){ x_left - 4, dr.y, x_right - x_left + 4, dr.h });
        if (h->have_small)
            pr_font_draw(fb, &h->small, x_left, pr_text_y_centred(&h->small, row2), hs->deploy_text, TEXT,
                         (PrRect){ x_left - 4, dr.y, dr.x + dr.w - 2 - x_left, dr.h });
        if (n < max)
            out[n++] = dr;
        if (hs->deploy == 1 && hs->ndeploy_left > 0 && h->have_small) {
            int rw = pr_font_width(&h->small, hs->deploy_remain) + 12, iw = 0;
            for (int k = 0; k < hs->ndeploy_left && k < 3; k++)
                if (hs->deploy_left[k] >= 0) {
                    GdImage li;
                    gd_pack_image_at(h->pack, hs->deploy_left[k], &li);
                    iw += li.width + 4;
                }
            PrRect rr = { dr.x + 6, dr.y + dr.h + 8, rw + iw + 6, 20 };
            pr_fill(fb, rr, FILL_BAR);
            frame(fb, rr, BORDER);
            pr_font_draw(fb, &h->small, rr.x + 6, pr_text_y_centred(&h->small, rr.y + rr.h / 2), hs->deploy_remain, TEXT,
                         (PrRect){ 0, 0, fb->width, fb->height });
            for (int k = 0, x = rr.x + rw; k < hs->ndeploy_left && k < 3; k++)
                if (hs->deploy_left[k] >= 0) {
                    GdImage li;
                    gd_pack_image_at(h->pack, hs->deploy_left[k], &li);
                    image(fb, h->pack, hs->deploy_left[k], x, rr.y + (rr.h - li.height) / 2, 0);
                    x += li.width + 4;
                }
            if (n < max)
                out[n++] = rr;
        }
    }

    if (!hs->deploy) {
        box(fb, END, !hs->player_turn || hs->end_off ? FILL_BAR : hs->end_ready && !hs->end_confirm ? FILL_READY : FILL_BUTTON);
        /* the game's controller row: its small text in one line (VM picture 2026-11-28 19:38) */
        const PrFont *bf = h->have_smallb ? &h->smallb : h->have_small ? &h->small : h->have_label ? &h->label : NULL;
        uint16_t ec = hs->player_turn && !hs->end_off ? TEXT : TEXT_DIM;
        if (hs->end_ready && !hs->end_confirm) { /* every unit has acted: lit, steady (tester 2026-12-13:
                                                      the pulse froze in its dark phase on a still screen) */
            /* the game: the lighter fill; the yellow frame is ours (2026-12-22) */
            frame(fb, rect_of(END), SELECTED);
            ec = SELECTED;
        }
        if (hs->end_confirm == 2 && hs->player_turn) {
            /* armed (the first Y while a mech can still act): the button
               blinks yellow; the text stays (tester 2026-11-17: "something
               more subtle, like End Turn flashing"; was "Y AGAIN") */
            frame(fb, rect_of(END), SELECTED);
            ec = SELECTED;
        }
        key_label(fb, h, END, 9, "X", ec, h->text.end_turn, bf, ec);
        box(fb, UNDO, hs->can_undo && hs->player_turn ? FILL_BUTTON : FILL_BAR); /* not available: dark (2026-12-22) */
        uint16_t uc = hs->can_undo && hs->player_turn ? TEXT : TEXT_OFF;
        {
            char ut[120];
            key_label(fb, h, UNDO, 11, "L2", uc, undo_words(h, ut, sizeof ut), bf, uc);
        }
        if (n < max)
            out[n++] = rect_of(END);
        if (n < max)
            out[n++] = rect_of(UNDO);
    }
    /* the hint line: the game's controller hints at the bottom centre, a
       glyph and its words (game pictures: "A Select Unit"), in the game's
       bold font; a plate in the background's colour under it: over the
       layer's see-through key the letters lose their soft edges (tester
       2026-12-23: "the font feels like part of the letters are missing") */
    if (hs->hint[0] && h->have_small) {
        PrRect hr = PR_HUD_HINT_RECT;
        const PrFont *hf[3] = { h->have_title ? &h->title : NULL, h->have_smallb ? &h->smallb : NULL, &h->small };
        const PrFont *f = NULL;
        int w = 0;
        for (int i = 0; i < 3; i++)
            if (hf[i]) {
                f = hf[i];
                w = pr_hint_line(NULL, f, 0, 0, hs->hint, 0, 0) + 8;
                if (w <= hr.w)
                    break;
            }
        pr_hint_gap = 16;
        if (w > hr.w) /* long words: closer together */
            pr_hint_gap = 7, w = pr_hint_line(NULL, f, 0, 0, hs->hint, 0, 0) + 4;
        char hint[sizeof hs->hint];
        snprintf(hint, sizeof hint, "%s", hs->hint);
        while (w > hr.w) { /* no room at all: without the last one */
            char *cut = NULL;
            for (char *p = hint; (p = strstr(p, "    ")); p += 4)
                cut = p;
            if (!cut)
                break;
            *cut = '\0';
            w = pr_hint_line(NULL, f, 0, 0, hint, 0, 0) + 4;
        }
        int cx = 320, cy = hr.y + hr.h / 2;
        if (cx + w / 2 > hr.x + hr.w) /* clear of the tile box */
            cx = hr.x + hr.w - w / 2;
        if (cx - w / 2 < hr.x) /* and of the portrait */
            cx = hr.x + w / 2;
        PrRect plate = { cx - w / 2, hr.y, w, hr.h };
        if (plate.x < hr.x)
            plate.w -= hr.x - plate.x, plate.x = hr.x;
        pr_fill(fb, plate, HINT_PLATE);
        pr_hint_line(fb, f, cx, cy, hint, TEXT, 1);
        pr_hint_gap = 16;
        if (n < max)
            out[n++] = hr;
    }
    /* the Attack Order legend over the bottom left panels (L1 held) */
    if (hs->order.show) {
        order_legend(h, hs, fb);
        if (n < max)
            out[n++] = rect_of(ORDERBOX);
    }
drawn:
    if (h->layer) {
        layer_ink(h, fb->width, fb->height);
        blit_layer(h, real, NULL, 0);
    }
    return n;
}
