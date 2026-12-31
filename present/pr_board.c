/* gridcore present: board renderer (G7 step 2). See pr_board.h. */
#include "pr_cap.h"
#include "pr_blit.h"
#include "pr_board.h"

#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "gc_turn.h"
#include "pr_font.h"

/* The tile step in pixels (half a tile's width and height). The game's own
   size is 28 x 21. A pack made with a larger board (pack.py --board-scale;
   tester 2026-11-14: 1.25 times, 35 x 26) names its step in the entry
   "meta:board_step"; pr_board_init reads it. The pack's art and offsets are
   already at that size; BX / BY scale the offsets that this file holds as
   numbers measured at the game's size. */
#define STEP_X0 28
#define STEP_Y0 21
static int g_step_x = STEP_X0, g_step_y = STEP_Y0;
#define STEP_X g_step_x
#define STEP_Y g_step_y
#define LABEL_GLOW 6 /* px */
#define BRACKET_GLOW 5
#define EDGE_OUT 3 /* rows that the selected tile's band goes over the tile */
#define BX(v) ((v) * g_step_x / STEP_X0)
#define BY(v) ((v) * g_step_y / STEP_Y0)
#define FLOOR_DX (-STEP_X) /* measured on ground_0 (no Location entry), 2026-11-03: -28 at the game's size */
#define FLOOR_DY 1
#define PR_BUILD_STRIP "tiles_lava_AddBuilding"
/* the game's unit health bar (128 bars of the preview recordings
   2026-12-21 and 22): a white 1-pixel frame, a black 1-pixel line inside, a
   green block per health point split by dark 1-pixel lines; 9 high, 16, 19,
   21, 23 and 23 wide for 1 to 5 points (more points: not recorded). Its top
   11 px over the tile's top corner for every unit, 5 px lower for a flying
   one (Hornets, flying mechs). */
#define PIP_H ((5 * g_step_y + STEP_Y0 / 2) / STEP_Y0)
#define PIP_GAP 1
#define PIP_DY (-(11 * g_step_y + STEP_Y0 / 2) / STEP_Y0)
static int pip_w(int max);
#define COLOR_PIP_OFF 0x0862u /* (8, 12, 16), measured 2026-12-21 */
#define ARC_DOT 5 /* an arc's dot: its half size with the edge */
#define COLOR_CURSOR 0xFFE0u
#define TERRAIN_BUILDING 1 /* engine terrain values (as in core/gc_effect.c) */
#define TERRAIN_RUBBLE 2
#define TERRAIN_WATER 3
#define TERRAIN_MOUNTAIN 4
#define TERRAIN_FOREST 6
#define TERRAIN_HOLE 9
#define PR_SKULL_DY 4 /* the skull and "!" of a marked tile, under its centre */
#define TERRAIN_ICE 5
#define TERRAIN_SAND 7

/* One thing drawn for a tile. */
typedef struct {
    int kind; /* ITEM_* */
    PrRect r; /* screen rectangle */
    int image, src_x, src_y; /* ITEM_IMAGE: source corner in the image */
    int health, max_health;  /* ITEM_PIPS; ITEM_IMAGE: health = alpha 1 to 16 (0 opaque), max_health = mirrored */
    uint32_t tint;           /* ITEM_IMAGE: 0, or 0xRRGGBB to multiply the pixels with */
} Item;

#define PIPS_ARMOR 0x10000u /* ITEM_PIPS, in tint: the armored frame; below it: the first yellow pip + 1 */
#define CHEV_GLOW 6 /* the active marker's glow, pixels */
enum { ITEM_IMAGE, ITEM_PIPS, ITEM_CURSOR, ITEM_MARK, ITEM_CHEVRON, ITEM_CURVE, ITEM_LABEL, ITEM_ARC, ITEM_SHADOW, ITEM_RHOMB, ITEM_FLAKES, ITEM_COORD, ITEM_RAIN, ITEM_HALO /* the image as one yellow shape, 1 px larger; health: how strong, 1 to 16 */,
       ITEM_PIT /* a picture that goes down into tile (health: its middle, max_health: its lowest line): the tile's two front edges cut it */ };
#define PR_HEAL_MS 768   /* a repair: the time from the first green flash to the second */
#define PR_HEAL_FULL_MS 207 /* each: flat green, then it fades */
#define PR_HEAL_END_MS 718
/* PR_MARK_DEPLOY: (222, 199, 140) over the floor at 50 %; PR_MARK_REACH: (99,
   223, 99) at 25 %; their edges the same colours, solid (a recorded deployment
   and enemy turn of 2026-12-22 21:39 on two floors, ten tiles before and
   after, and the picture of 21:43; was 40 % of colours from single pictures) */
/* the selected mech's range PR_MARK_RANGE: its outline's (49, 255, 49) at 25 %;
   the target area PR_MARK_TARGET: (224, 82, 16) at 56 %; a two-click weapon's
   second area PR_MARK_TARGET2: (99, 255, 255) at 35 % (its strength is a
   CLOSE MODEL: one floor only) and its first tile PR_MARK_FIRST: yellow at 40 %
   (the same mission's first player turn, 21:39:50 to 21:40:05) */
/* the strength of a fill, of 256; 0: none of the measured ones */
static int mark_alpha(int m)
{
    return m == PR_MARK_REACH || m == PR_MARK_RANGE ? 64 : m == PR_MARK_TARGET ? 143 : m == PR_MARK_TARGET2 ? 90
           : m == PR_MARK_DEPLOY || m == PR_MARK_DEPLOY_HOVER || m == PR_MARK_DEPLOY_REACH ? 128 : 0;
}
static const uint16_t k_mark_color[PR_MARK_COUNT] = { 0, 0x66ECu, 0xE282u, 0x37E6u /* PR_MARK_SELECTED: (49, 255, 49) */, 0xF800u, 0xFC00u, 0xDE31u, 0xCE79u,
                                                      0xF8A2u /* PR_MARK_ENEMY: red */, 0xA514u /* PR_MARK_NOEFFECT: grey */,
                                                      0x47E8u /* PR_MARK_HEAL: bright green */, 0xDE31u /* PR_MARK_DEPLOY_HOVER: the drop zone's */,
                                                      0xF800u /* PR_MARK_FLASH: red */,
                                                      0xD1A5u /* PR_MARK_STRIKE: (211, 52, 41) at 40 %: about (120, 60, 50) over grass, the game's */,
                                                      0xCE79u /* PR_MARK_ACTOR: as PR_MARK_ATTACKER */,
                                                      0xEF06u /* PR_MARK_OUTLINE: yellow (232, 226, 48), edge only */,
                                                      0xBDF3u, 0x9CB7u /* PR_MARK_UNIT_PLAYER, _ENEMY: half of it */,
                                                      0x9A69u /* PR_MARK_HURT: half of it */, 0 /* PR_MARK_PUSHED: no fill */, 0x9A69u, 0 /* PR_MARK_HURT_UNIT: no fill */, 0xF410u, 0xF410u /* PR_MARK_HURT_OWN, _SELF: half of it */,
                                                      0xCE79u /* PR_MARK_ACTING: as PR_MARK_ACTOR, its edge as PR_MARK_ENEMY */,
                                                      0xBDF3u, 0x9CB7u /* PR_MARK_BASE_PLAYER, _ENEMY: 48 % of it, see draw_item */,
                                                      0xDE31u /* PR_MARK_DEPLOY_REACH: the drop zone's */, 0x37E6u, 0x67FFu, 0xFF80u };
#define IS_ZONE(m) ((m) == PR_MARK_DEPLOY || (m) == PR_MARK_DEPLOY_HOVER || (m) == PR_MARK_DEPLOY_REACH)
/* LAYER_GROUND: icons on the floor, under the pawns (a game turn picture,
   trn_20261106_122133_800: a Scarab's antenna is drawn over a queued push arrow) */
enum { LAYER_WALL, LAYER_FLOOR, LAYER_GROUND, LAYER_SPRITE, LAYER_FX, LAYER_UI, LAYER_COUNT };
#define IS_NUMBER(ic) (((ic) >= PR_ICON_DAMAGE && (ic) < PR_ICON_MOVE_CAP) || (ic) == PR_ICON_ZERO || \
                       (ic) == PR_ICON_SHIELD || (ic) == PR_ICON_ICE)
#define ITEMS_MAX 128 /* 32 more for the smoke of a fire; 12 before the threatened outlines (4 copies per sprite); 16 more for particles */

/* An animation of the pack with the game's own speed: a picture stays for
   whole screen frames of 1/60 s (its timer starts again at each picture), so
   0.06 s are 4 frames = 67 ms (recording 2026-12-21: 9 pictures of
   explopush1 in about 640 ms at 57 frames a second; an idle unit's 0.3 s:
   18 frames) */
static int whole_frames(int ms) { return ((ms * 60 + 999) / 1000 * 1000 + 30) / 60; }

static int board_anim(const GdPack *pack, const char *name, GdAnim *out)
{
    int k = gd_pack_find_anim(pack, name, out);
    if (k >= 0 && out->time_ms > 0)
        out->time_ms = whole_frames(out->time_ms);
    return k;
}

/* A strip's list of times (Lengths in the game's table): pr_board_add_lengths.
   The strip's own time (the default 1 s) is not used then: the Digger's rocks,
   0.06 s a picture and one of 1 s (lab recording 2026-12-22). */
static int find_lengths(const PrBoard *b, const char *name)
{
    for (int i = 0; i < b->nlens; i++)
        if (strcmp(b->lens[i].name, name) == 0)
            return i;
    return -1;
}

static int strip_time(const PrBoard *b, int len, const GdAnim *an, int f)
{
    return len >= 0 && f < b->lens[len].n ? b->lens[len].ms[f] : an->time_ms;
}

/* the strip's length */
static int strip_ms(const PrBoard *b, int len, const GdAnim *an)
{
    int ms = 0;
    if (len < 0)
        return an->frames * an->time_ms;
    for (int f = 0; f < an->frames; f++)
        ms += strip_time(b, len, an, f);
    return ms;
}

/* its picture after t ms; backwards: the last one first; an->frames: the end */
static int strip_frame(const PrBoard *b, int len, const GdAnim *an, uint32_t t, int backwards)
{
    if (len < 0) {
        uint32_t f = t / (uint32_t)an->time_ms;
        return f >= (uint32_t)an->frames ? an->frames : backwards ? an->frames - 1 - (int)f : (int)f;
    }
    for (int i = 0; i < an->frames; i++) {
        int f = backwards ? an->frames - 1 - i : i;
        uint32_t ms = (uint32_t)strip_time(b, len, an, f);
        if (t < ms)
            return f;
        t -= ms;
    }
    return an->frames;
}

void pr_board_add_lengths(PrBoard *b, const char *name, const int *ms, int n)
{
    if (b->nlens >= PR_BOARD_LENGTHS || n < 1 || strlen(name) >= sizeof b->lens[0].name) {
        pr_cap_full("strip lengths");
        return;
    }
    n = n > PR_BOARD_LENGTH_N ? PR_BOARD_LENGTH_N : n;
    snprintf(b->lens[b->nlens].name, sizeof b->lens[0].name, "%s", name);
    for (int i = 0; i < n; i++)
        b->lens[b->nlens].ms[i] = (uint16_t)whole_frames(ms[i] < 1 ? 1 : ms[i] > 60000 ? 60000 : ms[i]);
    b->lens[b->nlens++].n = (uint8_t)n;
}

typedef struct {
    int n;
    Item it[ITEMS_MAX];
    int layer[ITEMS_MAX];
    uint32_t sig;
} TileDraw;

static uint32_t mix(uint32_t h, uint32_t v)
{
    h ^= v + 0x9E3779B9u + (h << 6) + (h >> 2);
    return h;
}

static int drop_dy(const PrBoard *b, int32_t id, int *u256);
/* the width of one health point's block in a bar of max points. 6 to 12
   points (VM lab 2026-12-26, 640 x 360: bars 21, 24, 19, 21, 23, 27 wide for
   6, 7, 8, 9, 10, 12): blocks of 2 and of 1 */
static int pip_w(int max)
{
    if (max > 5)
        return ((max > 7 ? 1 : 2) * g_step_x + STEP_X0 / 2) / STEP_X0;
    static const int wide[5] = { 16, 19, 21, 23, 23 }; /* the whole bar at the game's size */
    int n = max < 1 ? 1 : max, w = (wide[n > 5 ? 4 : n - 1] * g_step_x + STEP_X0 / 2) / STEP_X0;
    int pw = (2 * (w - 4 - (n - 1) * PIP_GAP) + n) / (2 * n);
    return pw < 2 ? 2 : pw;
}

int pr_board_pip_width(int max) { return pip_w(max); }

/* the colour (0xRRGGBB, multiplied) of a unit on fire and / or with acid at
   sixteenth step of the pulse; both: the product (VM lab 2026-12-26, 28
   pictures of a mech: orange, then green, never its own colours) */
uint32_t pr_board_state_tint(int fire, int acid, uint32_t step)
{
    uint32_t a = step < 8 ? step : 16 - step, f = 8 - a, r = 255, g = 255, bl = 255;
    if (fire)
        g -= 128u * f / 8u, bl -= 255u * f / 8u;
    if (acid)
        r -= 204u * a / 8u, bl = bl * (255u - 199u * a / 8u) / 255u;
    return r << 16 | g << 8 | bl;
}

/* the vertical offset of tile (x, y) from a bounce in progress, in pixels */
static int bounce_dy(const PrBoard *b, int x, int y)
{
    uint32_t fell = b->fall_at[y * GC_BOARD_MAX + x];
    if (fell) {
        uint32_t t = b->time_ms - (fell - 1);
        t = t > PR_BOARD_CRUMBLE_MS ? PR_BOARD_CRUMBLE_MS : t;
        return (int)((float)BY(PR_BOUNCE_FALL) * (1.0f - cosf(3.14159265f * (float)t / PR_BOARD_CRUMBLE_MS)) / 2.0f + 0.5f);
    }
    for (int k = 0; k < b->nbounce; k++) {
        if (b->bounce[k].x != x || b->bounce[k].y != y)
            continue;
        uint32_t t = b->time_ms - b->bounce[k].start;
        if (t >= PR_BOUNCE_MS)
            return 0;
        /* out and back in straight lines, to the nearest pixel (64 frames of 6
           bounces of 3, 4 and 5 in the previews of 2026-12-22,
           Prime_TC_Feint, Prime_TC_Punt, Brute_KickBack: 59 equal) */
        int v = BY(b->bounce[k].amount), half = PR_BOUNCE_MS / 2, u = (int)t < half ? (int)t : PR_BOUNCE_MS - (int)t;
        return (2 * abs(v) * u + half) / (2 * half) * (v < 0 ? -1 : 1);
    }
    return 0;
}

static int half_floor(int v2) { return v2 >= 0 ? v2 / 2 : -((-v2 + 1) / 2); } /* .5: not measured */

static int fx_anim(PrBoard *b, int x, int y, const char *name, uint32_t start_ms, int kind);

/* The strip that fx_anim just added (its return: ms) stays on unit id: the
   shield opens on the moving unit (preview recording 2026-12-22,
   Science_MassShift_AB). The ice block and the strips that end: assumed the
   same, CLOSE MODEL. */
static void fx_follow(PrBoard *b, int ms, int32_t id)
{
    if (ms <= 0 || b->nfxq <= 0)
        return;
    b->fxq[b->nfxq - 1].follows = 1;
    b->fxq[b->nfxq - 1].unit = id;
}

/* the pawn's slot in the change tracker (pr_board_draw), -1 none */
static int tr_find(const PrBoard *b, int32_t id)
{
    for (int k = 0; k < b->ntr; k++)
        if (b->tr_id[k] == id)
            return k;
    return -1;
}

/* The side of unit p's webber + 1 (0 up, 1 right, 2 down, 3 left); 0: no web */
static int web_side(const GcState *st, const GcPawn *p)
{
    if (!gc_webbed(st, p))
        return 0;
    int wx = p->web_from.x - p->pos.x, wy = p->web_from.y - p->pos.y;
    return wy < 0 ? 1 : wx > 0 ? 2 : wy > 0 ? 3 : 4;
}

static void web_place(PrBoard *b, const GcPawn *p, int k)
{
    b->tr_web_x[k] = p->pos.x;
    b->tr_web_y[k] = p->pos.y;
    b->tr_web_by[k] = p->web_by1 - 1;
}

/* The web of the unit in slot k begins or ends (lab clips web_push_0 to 3,
   web_kill_0 to 3, vek_ScorpionBoss, 2026-12-22): the strands grow (Hold_N_Emerge, 0.3 s), then
   the cocoon from below (Hold_Off backwards: its last picture is empty for
   that 0.3 s). At the end both tear at once (Hold_N, Hold_Break). When the
   webber or the unit is pushed, the web stays on its tile and tears there
   when the slide ends; a killed unit's web tears at once (web_self_push,
   web_self_kill). p NULL: the unit is gone. */
static void web_track(PrBoard *b, const GcState *st, const GcPawn *p, int k)
{
    int now = p ? web_side(st, p) : 0;
    if (now == b->tr_web[k])
        return;
    for (int j = 0; !now && j < b->nslide; j++)
        if (p && (b->slide[j].id == b->tr_web_by[k] || b->slide[j].id == p->id))
            return;
    char name[24];
    if (now) {
        snprintf(name, sizeof name, "Hold_%d_Emerge", now - 1);
        int ms = fx_anim(b, p->pos.x, p->pos.y, name, b->time_ms, 1);
        b->tr_strand_at[k] = b->time_ms + (uint32_t)(ms > 0 ? ms : 0);
        ms = fx_anim(b, p->pos.x, p->pos.y, "Hold_Off", b->time_ms, 1);
        b->tr_cocoon_at[k] = b->time_ms + (uint32_t)(ms > 0 ? ms : 0);
        if (ms > 0)
            b->fxq[b->nfxq - 1].reverse = 1;
        web_place(b, p, k);
    } else {
        snprintf(name, sizeof name, "Hold_%d", b->tr_web[k] - 1);
        fx_anim(b, b->tr_web_x[k], b->tr_web_y[k], name, b->time_ms, 1);
        fx_anim(b, b->tr_web_x[k], b->tr_web_y[k], "Hold_Break", b->time_ms, 1);
    }
    b->tr_web[k] = (int8_t)now;
}

static PrRect rect_union(PrRect a, PrRect b)
{
    if (a.w <= 0 || a.h <= 0)
        return b;
    if (b.w <= 0 || b.h <= 0)
        return a;
    int x0 = a.x < b.x ? a.x : b.x, y0 = a.y < b.y ? a.y : b.y;
    int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    return (PrRect){ x0, y0, x1 - x0, y1 - y0 };
}

static PrRect rect_clip(PrRect a, PrRect c)
{
    int x0 = a.x > c.x ? a.x : c.x, y0 = a.y > c.y ? a.y : c.y;
    int x1 = a.x + a.w < c.x + c.w ? a.x + a.w : c.x + c.w;
    int y1 = a.y + a.h < c.y + c.h ? a.y + a.h : c.y + c.h;
    if (x1 <= x0 || y1 <= y0)
        return (PrRect){ 0, 0, 0, 0 };
    return (PrRect){ x0, y0, x1 - x0, y1 - y0 };
}

static int rect_overlap(PrRect a, PrRect b) { return rect_clip(a, b).w > 0; }

/* An image by name, else the grass tile set's file of the same name. */
static int find_floor(const GdPack *pack, const char *name)
{
    int i = gd_pack_find_image(pack, name, NULL);
    const char *f = strstr(name, "/tiles_");
    if (i >= 0 || !f || strncmp(name, "combat/", 7) != 0)
        return i;
    const char *file = strchr(f + 7, '/');
    if (!file)
        return -1;
    char alt[128];
    snprintf(alt, sizeof alt, "combat/tiles_grass%s", file);
    return gd_pack_find_image(pack, alt, NULL);
}

/* The queued attack's light red: a building or a unit of the player's team on
   the tile; a Vek, a rock or a neutral unit keeps the dark one (still audit
   2026-12-27: 168 of 168 and 207 of 207 units). */
static int tile_ours(const GcState *st, int x, int y)
{
    const GcTile *t = gc_tile_c(st, (GcPoint){ (int8_t)x, (int8_t)y });
    const GcPawn *q = NULL;
    for (int i = 0; !q && i < st->pawn_count; i++)
        if (st->pawns[i].pos.x == x && st->pawns[i].pos.y == y)
            q = &st->pawns[i];
    return (q && q->health > 0 && q->team == GC_TEAM_PLAYER) || (t && (t->flags & GC_TILE_BUILDING) && t->health > 0);
}

/* the light red of a queued attack's arrow head and dots: not a Vek's tile; a
   rock's or a wall's too (still audit 2026-12-27: 65 rocks and walls light,
   69 Vek dark; the dots on a Vek are dark too: preview Support_Confuse_A; dots on a rock: not seen) */
static int tile_struck(const GcState *st, int x, int y)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].pos.x == x && st->pawns[i].pos.y == y && st->pawns[i].health > 0)
            return st->pawns[i].team != GC_TEAM_ENEMY;
    return tile_ours(st, x, y);
}

/* the queued attack's stripes on a tile */
static uint32_t stripe_tint(const PrBoard *b, const GcState *st, int x, int y)
{
    int kind = b->danger[y * st->width + x];
    if (kind == PR_DANGER_CHANGE)
        return b->snow_set ? PR_TINT_QUEUED_CHANGE_SNOW : PR_TINT_QUEUED_CHANGE;
    return kind != PR_DANGER_HIDDEN && tile_ours(st, x, y) ? PR_TINT_QUEUED_HIT : PR_TINT_QUEUED;
}

int pr_armored(const GcState *st, const GcPawn *p)
{
    if (p->flags & GC_PAWN_ACID)
        return 0;
    if (p->flags & GC_PAWN_ARMOR)
        return 1;
    for (int k = 0; k < st->pawn_count; k++) {
        const GcPawn *e = &st->pawns[k];
        if (e != p && (e->flags & GC_PAWN_LEADER_ARMOR) && e->health > 0 && !(e->flags & GC_PAWN_DEAD) && gc_psion_serves(st, e, p))
            return 1;
    }
    return 0;
}

static int has_icon(const PrIcon *slots, int icon)
{
    for (int j = 0; j < PR_ICON_SLOTS; j++)
        if ((slots[j] & ~PR_ICON_HIGHLIGHT) == icon)
            return 1;
    return 0;
}

/* the pictures that the player's weapon scripts give a row (sImageMark) */
static const char *const k_mark_images[PR_ICON_ZERO - PR_ICON_MARK] = {
    "advanced/combat/icons/icon_teleport_glow.png", "advanced/combat/icons/icon_x_glow.png",
    "advanced/combat/icons/icon_throwblocked_glow.png", "combat/icons/icon_mind_glow.png",
    "combat/icons/icon_mind_off_glow.png", "combat/icons/icon_guard_glow.png", "combat/icons/icon_water.png",
    "combat/icons/icon_water_off.png", "advanced/combat/throw_0.png", "advanced/combat/throw_1.png",
    "advanced/combat/throw_2.png", "advanced/combat/throw_3.png", "advanced/combat/throw_0_off.png",
    "advanced/combat/throw_1_off.png", "advanced/combat/throw_2_off.png", "advanced/combat/throw_3_off.png",
};

int pr_board_mark_icon(const char *image)
{
    for (int k = 0; image && image[0] && k < PR_ICON_ZERO - PR_ICON_MARK; k++)
        if (strcmp(image, k_mark_images[k]) == 0)
            return PR_ICON_MARK + k;
    return PR_ICON_NONE;
}

int pr_board_init(PrBoard *b, const GdPack *pack, const PrFloorNames *names, int origin_x, int origin_y,
                  uint16_t background)
{
    memset(b, 0, sizeof *b);
    b->pack = pack;
    b->origin_x = origin_x;
    b->origin_y = origin_y;
    b->background = background;
    {
        /* the pack's tile step (a pack without the entry: the game's size) */
        GdAnim step;
        g_step_x = STEP_X0;
        g_step_y = STEP_Y0;
        if (gd_pack_find_anim(pack, "meta:board_step", &step) >= 0 && step.pos_x2 >= 2 * STEP_X0 &&
            step.pos_x2 <= 4 * STEP_X0 && step.pos_y2 >= 2 * STEP_Y0 && step.pos_y2 <= 4 * STEP_Y0) {
            g_step_x = step.pos_x2 / 2;
            g_step_y = step.pos_y2 / 2;
        }
    }
    b->warning_bg = (int16_t)gd_pack_find_image(pack, "half/combat/background_warning.png", NULL);
    b->resist_bg = (int16_t)gd_pack_find_image(pack, "combat/background_resist.png", NULL);
    b->npips = -1;
    b->fill.id = -1;
    int missing = 0;
    static const char *const dirs[4] = { "up", "right", "down", "left" };
    for (int k = 0; k < PR_ICON_COUNT; k++) {
        char name[48] = "";
        if (k == PR_ICON_KILL)
            snprintf(name, sizeof name, "combat/icons/icon_kill.png");
        else if (k == PR_ICON_HEAL)
            snprintf(name, sizeof name, "combat/icons/icon_heal_glow.png");
        else if (k == PR_ICON_ARMOR || k == PR_ICON_SHIELD || k == PR_ICON_ICE || k == PR_ICON_ACID_HIT)
            snprintf(name, sizeof name, "combat/icons/damage_%s.png",
                     k == PR_ICON_ARMOR ? "armor" : k == PR_ICON_SHIELD ? "shield" : k == PR_ICON_ICE ? "ice" : "acid");
        else if (k >= PR_ICON_PUSH && k < PR_ICON_PUSH + 4)
            snprintf(name, sizeof name, "combat/arrow_%s.png", dirs[k - PR_ICON_PUSH]);
        else if (k >= PR_ICON_PUSH_HIT && k < PR_ICON_PUSH_HIT + 4)
            snprintf(name, sizeof name, "combat/arrow_hit_%s.png", dirs[k - PR_ICON_PUSH_HIT]);
        else if (k >= PR_ICON_PUSH_GUARD && k < PR_ICON_PUSH_GUARD + 4)
            snprintf(name, sizeof name, "combat/arrow_guard_%s.png", dirs[k - PR_ICON_PUSH_GUARD]);
        else if (k >= PR_ICON_HEAL_N && k < PR_ICON_HEAL_N + 10)
            snprintf(name, sizeof name, "combat/icons/damage_%d.png", k - PR_ICON_HEAL_N + 1);
        else if (k >= PR_ICON_DAMAGE && k < PR_ICON_DAMAGE + 18)
            snprintf(name, sizeof name, "combat/icons/damage_%d.png", k - PR_ICON_DAMAGE + 1);
        else if (k == PR_ICON_ZERO)
            snprintf(name, sizeof name, "combat/icons/damage_0.png");
        else if (k >= PR_ICON_PUSH_OFF && k < PR_ICON_PUSH_OFF + 4)
            snprintf(name, sizeof name, "combat/arrow_off_%s.png", dirs[k - PR_ICON_PUSH_OFF]);
        else if (k == PR_ICON_BOX || k == PR_ICON_BOX_OFF)
            snprintf(name, sizeof name, "combat/push_box.png");
        else if (k == PR_ICON_FROZEN_MISS || k == PR_ICON_SHIELD_MISS)
            snprintf(name, sizeof name, "combat/icons/icon_%s_miss.png", k == PR_ICON_FROZEN_MISS ? "frozen" : "shield");
        else if (k == PR_ICON_KO)
            snprintf(name, sizeof name, "advanced/combat/icons/damage_KO.png");
        else if (k == PR_ICON_FLIP || k == PR_ICON_FLIP_OFF)
            snprintf(name, sizeof name, "combat/icons/icon_swap_%sglow.png", k == PR_ICON_FLIP ? "" : "off_");
        else if (k == PR_ICON_CRACK || k == PR_ICON_HOLE)
            snprintf(name, sizeof name, "advanced/combat/icons/icon_%s_anim.png", k == PR_ICON_CRACK ? "crack" : "shatter");
        else if (k >= PR_ICON_POWER && k < PR_ICON_POWER + 4)
            snprintf(name, sizeof name, "combat/icons/icon_gridpower_glow.png");
        else if (k >= PR_ICON_MARK && k < PR_ICON_ZERO)
            snprintf(name, sizeof name, "%s", k_mark_images[k - PR_ICON_MARK]);
        else if (k >= PR_ICON_LEAP && k < PR_ICON_LEAP + 4)
            snprintf(name, sizeof name, "advanced/combat/throw_%d.png", k - PR_ICON_LEAP);
        else if (k >= PR_ICON_SMOKE && k <= PR_ICON_SHIELDED) {
            static const char *const st[5] = { "smoke", "fire", "acid", "frozen", "shield" };
            snprintf(name, sizeof name, "combat/icons/icon_%s_glow.png", st[k - PR_ICON_SMOKE]);
        }
        else if (k >= PR_ICON_MOVE_CAP && k < PR_ICON_MOVE_CAP + 4) /* cap_X: the start towards the opposite of X */
            snprintf(name, sizeof name, "combat/icons/movearrow_cap_%c.png", "dlur"[k - PR_ICON_MOVE_CAP]);
        else if (k >= PR_ICON_MOVE_HEAD && k < PR_ICON_MOVE_HEAD + 4)
            snprintf(name, sizeof name, "combat/icons/movearrow_%c.png", "urdl"[k - PR_ICON_MOVE_HEAD]);
        else if (k == PR_ICON_MOVE_DU || k == PR_ICON_MOVE_LR)
            snprintf(name, sizeof name, "combat/icons/movearrow_%s.png", k == PR_ICON_MOVE_DU ? "du" : "lr");
        else if (k >= PR_ICON_QPUSH && k < PR_ICON_QPUSH + 4)
            snprintf(name, sizeof name, "combat/arrow_off_%s.png", dirs[k - PR_ICON_QPUSH]);
        else if ((k >= PR_ICON_PROJ && k < PR_ICON_PROJ + 4) || (k >= PR_ICON_PROJ_NEAR && k < PR_ICON_PROJ_NEAR + 4))
            snprintf(name, sizeof name, "combat/projectile_arrow_%d.png", k >= PR_ICON_PROJ_NEAR ? k - PR_ICON_PROJ_NEAR : k - PR_ICON_PROJ);
        else if (k == PR_ICON_QDOT || (k >= PR_ICON_QDOT2 && k < PR_ICON_QDOT2 + 4) || (k >= PR_ICON_QSHOT && k < PR_ICON_QSHOT + 4))
            snprintf(name, sizeof name, "combat/projectile_arrow_dot.png");
        else if (k >= PR_ICON_QARROW && k < PR_ICON_QARROW + 4)
            snprintf(name, sizeof name, "combat/melee_%d.png", k - PR_ICON_QARROW);
        else if (k >= PR_ICON_QDIAG && k < PR_ICON_QDIAG + 4)
            snprintf(name, sizeof name, "combat/melee_%d.png", k - PR_ICON_QDIAG + 5);
        else if (k >= PR_ICON_MOVE_CORNER && k < PR_ICON_MOVE_CORNER + 4)
            snprintf(name, sizeof name, "combat/icons/movearrow_corner%d.png", k - PR_ICON_MOVE_CORNER + 1);
        b->icon_image[k] = name[0] ? (int16_t)gd_pack_find_image(pack, name, NULL) : -1;
    }
    memset(b->icons, 0, sizeof b->icons);
    b->radio_id = -1;
    b->nfxq = 0;
    for (int k = 0; k < PR_ACID_POOLS; k++) {
        char name[32];
        snprintf(name, sizeof name, "effects/acid_pool%d.png", k);
        b->acid_pool[k] = gd_pack_find_image(pack, name, NULL);
    }
    static const char *const fx_names[PR_FX_COUNT] = { "FireBack", "FireForest", "FireFront", "SmokeBack",
                                                       "SmokeFront", "Water", "QueuedShot", "Emerge", "Webland1", "Blocking",
                                                       "Shadow_Falling", "UnitFire0", "UnitFire1", "Waterfall_U", "Waterfall_R", "Waterfall_D", "Waterfall_L",
                                                       "Radio", "AcidTile", "UnitInfected0", "UnitInfected1", "SmokeBack_Electric", "SmokeFront_Electric",
                                                       "UnitAcid0", "UnitAcid1" };
    for (int k = 0; k < PR_FX_COUNT; k++)
        b->fx_ok[k] = board_anim(pack, fx_names[k], &b->fx[k]) >= 0 && b->fx[k].frames > 0 &&
                      b->fx[k].frame_w > 0;
    for (int k = 0; k < 4; k++) {
        char name[48];
        snprintf(name, sizeof name, k ? "effects/smoke/acid_smoke.png@%d" : "effects/smoke/acid_smoke.png", k * 4);
        b->acid_puff[k] = gd_pack_find_image(pack, name, NULL);
        if (b->acid_puff[k] < 0)
            b->acid_puff[k] = b->acid_puff[0];
    }
    for (int k = 0; k < 16; k++) {
        char name[48];
        snprintf(name, sizeof name, k ? "combat/pod/pod_smoke.png@%d" : "combat/pod/pod_smoke.png", k);
        b->puff[k] = gd_pack_find_image(pack, name, NULL);
        if (b->puff[k] < 0)
            b->puff[k] = b->puff[0];
    }
    b->sheet = -1;
    b->mine = gd_pack_find_image(pack, "combat/mine.png", NULL);
    b->platform_on = gd_pack_find_image(pack, "advanced/combat/healtile_on.png", NULL);
    b->platform_off = gd_pack_find_image(pack, "advanced/combat/healtile_off.png", NULL);
    b->freeze_mine = gd_pack_find_image(pack, "combat/freeze_mine.png", NULL);
    b->iceblock = gd_pack_find_image(pack, "combat/iceblock.png", NULL);
    b->groundcrack = gd_pack_find_image(pack, "advanced/combat/groundcrack.png", NULL);
    b->snow_ground = gd_pack_find_image(pack, "combat/tiles_snow/ground_0.png", NULL);
    b->lava = gd_pack_find_image(pack, "combat/tiles_grass/lava_0.png", NULL); /* L1: the cave's and the volcano's lava */
    b->boost_icon = gd_pack_find_image(pack, "advanced/combat/icons/icon_boosted_glow.png", NULL);
    b->mites_icon = gd_pack_find_image(pack, "advanced/combat/icons/icon_infected_glow.png", NULL);
    b->crack_icon = gd_pack_find_image(pack, "advanced/combat/icons/icon_crack_glow.png", NULL);
    static const char *const holds[6] = { "effects/hold_back.png", "effects/hold_front.png", "effects/hold_0.png",
                                          "effects/hold_1.png", "effects/hold_2.png", "effects/hold_3.png" };
    for (int k = 0; k < 6; k++)
        b->hold[k] = gd_pack_find_image(pack, holds[k], NULL);
    b->pod = gd_pack_find_image(pack, "combat/pod/crashed_pod.png", NULL);
    b->pod_ftl = gd_pack_find_image(pack, "combat/pod/crashed_pod_ftl.png", NULL);
    b->pod_empty = gd_pack_find_image(pack, "combat/pod/crashed_pod_empty.png", NULL);
    static const char *const secrets[4] = { "mountain", "rubble", "ice", "water" };
    for (int k = 0; k < 4; k++) {
        char sn[48];
        snprintf(sn, sizeof sn, "combat/pod/secret_%s.png", secrets[k]);
        b->secret[k] = gd_pack_find_image(pack, sn, NULL);
    }
    b->tele[0] = gd_pack_find_image(pack, "combat/tele_A.png", NULL); /* TP1: the first pair red, the second blue */
    b->tele[1] = gd_pack_find_image(pack, "combat/tele_B.png", NULL);
    b->spawnblock = gd_pack_find_image(pack, "combat/icons/icon_spawnblock.png", NULL);
    b->emerge_icon = gd_pack_find_image(pack, "combat/icons/icon_emerge.png", NULL);
    for (int i = 0; i < PR_TILES; i++)
        b->custom[i] = b->belt[i] = -1;
    for (int k = 0; k < 4; k++) {
        char name[48];
        snprintf(name, sizeof name, "combat/icons/icon_arrow_%d_glow.png", k);
        b->belt_icon[k] = gd_pack_find_image(pack, name, NULL);
    }
    static const char *const shields[4] = { "combat/shield2_back.png", "combat/shield2_front.png",
                                            "combat/shield_back.png", "combat/shield_front.png" };
    for (int k = 0; k < 4; k++)
        b->shield[k] = gd_pack_find_image(pack, shields[k], NULL);
    for (int n = 0; n < PR_BUILDING_MAX; n++) {
        b->piece_ok[n] = 1;
        for (int k = 0; k <= n; k++) {
            char name[32];
            GdAnim an;
            snprintf(name, sizeof name, "loc:building_%d_%d", n + 1, k);
            if (gd_pack_find_anim(pack, name, &an) < 0) {
                b->piece_ok[n] = 0;
                continue;
            }
            b->sheet = an.image;
            b->piece_dx[n][k] = an.pos_x2 / 2;
            b->piece_dy[n][k] = an.pos_y2 / 2;
        }
    }
    for (int t = 0; t < PR_TERRAIN_MAX; t++) {
        b->floor[t] = b->floor_low[t] = b->floor_acid[t] = -1;
        if (!names)
            continue;
        const char *const *lists[3] = { names->normal, names->low, names->acid };
        int *out[3] = { &b->floor[t], &b->floor_low[t], &b->floor_acid[t] };
        for (int k = 0; k < 3; k++)
            if (lists[k][t]) {
                *out[k] = find_floor(pack, lists[k][t]);
                missing += *out[k] < 0;
            }
    }
    { /* the tile set's images that no terrain value names */
        const char *ground = names && names->normal[0] ? names->normal[0] : "", *slash = strrchr(ground, '/');
        int dir = slash ? (int)(slash - ground + 1) : 0;
        char n[128];
        for (int k = 0; k < 4; k++) {
            snprintf(n, sizeof n, "%.*swater_%d.png", dir, ground, k);
            b->water[0][k] = dir ? find_floor(pack, n) : -1;
            snprintf(n, sizeof n, "%.*sacid_%d.png", dir, ground, k);
            b->water[1][k] = dir ? find_floor(pack, n) : -1;
        }
        for (int k = 0; k < 3; k++) {
            snprintf(n, sizeof n, "%.*sbuilding_%d_tile.png", dir, ground, k + 1);
            b->debris[k] = dir && !strstr(ground, "volcano") ? find_floor(pack, n) : -1; /* the volcano's buildings have none (58 of 58) */
        }
        /* the sand set's second ground, a patch of grass: under every building (467 of 467, no other tile) */
        snprintf(n, sizeof n, "%.*sground_1.png", dir, ground);
        int patch = dir ? find_floor(pack, n) : -1;
        if (patch >= 0)
            b->floor[TERRAIN_BUILDING] = patch;
        static const char *const fronts[3] = { "forest_0_front", "sand_0_front", "sand_1_front" };
        for (int k = 0; k < 3; k++) {
            snprintf(n, sizeof n, "%.*s%s.png", dir, ground, fronts[k]);
            b->front[k] = dir ? find_floor(pack, n) : -1;
        }
        for (int k = 0; k < 2; k++) {
            snprintf(n, sizeof n, "%.*sice_2%s.png", dir, ground, k ? "_crack" : "");
            b->ice2[k] = dir ? find_floor(pack, n) : -1;
        }
        snprintf(n, sizeof n, "%.*ssand_1.png", dir, ground);
        b->sand1 = dir ? find_floor(pack, n) : -1;
        b->ground_icon[0] = gd_pack_find_image(pack, "combat/icons/icon_forest_glow.png", NULL);
        b->ground_icon[1] = gd_pack_find_image(pack, "combat/icons/icon_sand_glow.png", NULL);
        b->shadow = gd_pack_find_image(pack, "combat/map_shadow.png", NULL);
        for (int k = 0; k < 8; k++) {
            char name[48];
            snprintf(name, sizeof name, "combat/artillery_icon_%s_%d.png", k < 4 ? "up" : "down", k & 3);
            b->lob_icon[k >> 2][k & 3] = (int16_t)gd_pack_find_image(pack, name, NULL);
        }
        /* the set in use, not what the pack holds: islands.pak holds all of them */
        b->snow_set = strstr(ground, "/tiles_snow/") != NULL;
        int cave = strstr(ground, "/tiles_lava/") != NULL;
        static const char *const wall[6] = { "1", "2", "3", "end", "top_L", "top_R" }, *const part[4] = { "", "_c", "_a", "_e" };
        for (int k = 0; k < 6; k++)
            for (int f = 0; f < 4; f++) {
                char name[48];
                snprintf(name, sizeof name, "combat/tiles_lava/bg_tile_%s%s.png", wall[k], part[f]);
                b->wall[k][f] = cave ? gd_pack_find_image(pack, name, NULL) : -1;
            }
        b->rim[0] = gd_pack_find_image(pack, "combat/square_line_l.png", NULL);
        b->rim[1] = gd_pack_find_image(pack, "combat/square_line_u.png", NULL);
    }
    for (int i = 0; i < PR_TILES; i++)
        b->structure_on[i] = b->structure_broken[i] = -1;
    b->rubble = -1;
    b->collapse = -1;
    if (names && names->rubble) {
        b->rubble = find_floor(pack, names->rubble);
        missing += b->rubble < 0;
        char cn[128];
        const char *slash = strrchr(names->rubble, '/');
        snprintf(cn, sizeof cn, "%.*sbuilding_collapse.png", slash ? (int)(slash - names->rubble + 1) : 0, names->rubble);
        b->collapse = find_floor(pack, cn);
    }
    /* water: the table entry names the grass image; the tile set's own strip replaces it */
    if (names && names->water && b->fx_ok[PR_FX_WATER]) {
        int img = find_floor(pack, names->water);
        missing += img < 0;
        if (img >= 0)
            b->fx[PR_FX_WATER].image = img;
        else
            b->fx_ok[PR_FX_WATER] = 0;
    } else
        b->fx_ok[PR_FX_WATER] = 0;
    return missing;
}

void pr_board_invalidate(PrBoard *b) { b->drawn = 0; }

void pr_board_set_hp_before(PrBoard *b, const int32_t *ids, const int16_t *before, const int16_t *after, int n)
{
    b->nhp = n < 0 ? 0 : n > 16 ? 16 : n;
    for (int k = 0; k < b->nhp; k++) {
        b->hp_ids[k] = ids[k];
        b->hp_before[k] = before[k];
        b->hp_after[k] = after ? after[k] : -1;
    }
}

void pr_board_set_hp_fill(PrBoard *b, int32_t id, int from, int to, uint32_t start_ms)
{
    b->fill.id = id;
    b->fill.from = (int16_t)from;
    b->fill.to = (int16_t)to;
    b->fill.start = start_ms;
    b->fill.gold = PR_HEAL_MS; /* the new pips yellow up to the second flash (video 1269_000 at 150.8 s) */
}

void pr_board_glow(PrBoard *b, int32_t id, uint16_t color, int health, uint32_t start_ms)
{
    int k = tr_find(b, id);
    if (k < 0)
        return;
    if (health > b->tr_hp[k]) {
        pr_board_set_hp_fill(b, id, b->tr_hp[k], health, start_ms);
        b->fill.gold = 450;
    }
    b->tr_hp[k] = (int16_t)health;
    b->tr_lost[k] = 0;
    b->tr_heal_at[k] = start_ms ? start_ms : 1;
    b->tr_glow[k] = color;
}

void pr_board_repaired(PrBoard *b, int32_t id, int from, int to, uint32_t start_ms)
{
    int k = tr_find(b, id);
    if (k < 0)
        return;
    pr_board_set_hp_fill(b, id, from, to, start_ms);
    b->tr_hp[k] = (int16_t)to;
    b->tr_lost[k] = 0;
    b->tr_heal_at[k] = start_ms ? start_ms : 1;
    b->tr_boost[k] = 0;
    b->tr_glow[k] = 0;
}

void pr_board_set_time(PrBoard *b, uint32_t ms) { b->time_ms = ms; }

void pr_board_set_label_font(PrBoard *b, const struct PrFont *f) { b->label_font = f; }
void pr_board_set_coords(PrBoard *b, const struct PrFont *f)
{
    if (b->coord_font != f) {
        b->coord_font = f;
        b->drawn = 0; /* a full draw */
    }
}


void pr_board_set_arc_tint(PrBoard *b, uint16_t rgb565)
{
    b->arc_tint = rgb565;
}

int pr_board_arc_height(int dist)
{
    (void)dist;
    return BY(66); /* the same for every distance (measured 2026-12-21: leaps of 1 to 4 tiles, a rocket, a deployment) */
}

void pr_board_clear_ghosts(PrBoard *b) { b->nghost = 0; }

void pr_board_set_selected(PrBoard *b, int32_t id)
{
    b->sel_on = id >= 0;
    b->sel_id = id;
}

void pr_board_add_ghost(PrBoard *b, const char *type, int32_t id, int x, int y, int green)
{
    if (b->nghost >= (int)(sizeof b->ghost / sizeof b->ghost[0]))
        return;
    int k = b->nghost++;
    snprintf(b->ghost[k].type, sizeof b->ghost[k].type, "%s", type);
    b->ghost[k].id = id;
    b->ghost[k].x = (int8_t)x;
    b->ghost[k].y = (int8_t)y;
    b->ghost[k].green = (int8_t)green;
}

void pr_board_set_arc(PrBoard *b, int fx, int fy, int tx, int ty, uint32_t until_ms)
{
    b->arc_tint = 0;
    b->arc_fx = fx;
    b->arc_fy = fy;
    b->arc_tx = tx;
    b->arc_ty = ty;
    b->arc_until = until_ms;
    b->narc2 = 0;
}

void pr_board_add_arc(PrBoard *b, int fx, int fy, int tx, int ty)
{
    if (b->narc2 >= (int)(sizeof b->arc2 / sizeof b->arc2[0]) || (fx == tx && fy == ty))
        return;
    int8_t *a = b->arc2[b->narc2++];
    a[0] = (int8_t)fx, a[1] = (int8_t)fy, a[2] = (int8_t)tx, a[3] = (int8_t)ty;
}

void pr_board_set_bubble(PrBoard *b, const struct PrFont *f, const char *text)
{
    b->bubble_font = f;
    b->bubble[0][0] = b->bubble[1][0] = '\0';
    if (!text || !text[0])
        return;
    size_t n = strlen(text);
    const char *sp = n > 16 ? strchr(text + n / 2, ' ') : NULL;
    if (sp) {
        snprintf(b->bubble[0], sizeof b->bubble[0], "%.*s", (int)(sp - text), text);
        snprintf(b->bubble[1], sizeof b->bubble[1], "%s", sp + 1);
    } else
        snprintf(b->bubble[0], sizeof b->bubble[0], "%s", text);
}

void pr_board_set_label_white(PrBoard *b, int white) { b->label_white = (int8_t)(white < 0 ? 0 : white > 3 ? 3 : white); }

int pr_board_alert(PrBoard *b, int x, int y, const char *text, int style, int count, uint32_t from, uint32_t ms)
{
    int cap = (int)(sizeof b->alert / sizeof b->alert[0]), k = 0;
    for (int i = 1; i < cap; i++) /* the one that ends first (or ended) */
        if ((int32_t)(b->alert[i].until - b->alert[k].until) < 0)
            k = i;
    b->alert[k].x = (int8_t)x;
    b->alert[k].y = (int8_t)y;
    b->alert[k].style = (int8_t)style;
    b->alert[k].count = (int16_t)count;
    b->alert[k].from = from;
    b->alert[k].until = from + ms;
    snprintf(b->alert[k].text, sizeof b->alert[k].text, "%s", text ? text : "");
    return k;
}

void pr_board_xp(PrBoard *b, int x, int y, const char *text, uint32_t until)
{
    int k = 0;
    for (int i = 0; i < (int)(sizeof b->xp / sizeof b->xp[0]); i++)
        if ((int32_t)(b->xp[i].until - b->xp[k].until) < 0)
            k = i;
    b->xp[k].x = (int8_t)x;
    b->xp[k].y = (int8_t)y;
    b->xp[k].until = until;
    snprintf(b->xp[k].text, sizeof b->xp[k].text, "%s", text);
}

void pr_board_alert_end(PrBoard *b, int slot, uint32_t now)
{
    if (slot >= 0 && slot < (int)(sizeof b->alert / sizeof b->alert[0]) && (int32_t)(b->alert[slot].until - now) > PR_ALERT_FADE_MS)
        b->alert[slot].until = now + PR_ALERT_FADE_MS;
}

int pr_board_alert_on(const PrBoard *b, int x, int y, uint32_t now, int skip)
{
    for (int i = 0; i < (int)(sizeof b->alert / sizeof b->alert[0]); i++)
        if (i != skip && b->alert[i].text[0] && b->alert[i].x == x && b->alert[i].y == y && (int32_t)(b->alert[i].until - now) > 0)
            return 1;
    return 0;
}

void pr_board_set_alert_people(PrBoard *b, const char *word)
{
    snprintf(b->alert_people, sizeof b->alert_people, "%s", word ? word : "");
}

void pr_board_resisted(PrBoard *b, uint32_t until_ms) { b->resist_until = until_ms; }

void pr_board_hide_chevrons(PrBoard *b, int hide) { b->no_chevrons = hide; }
void pr_board_set_boost_hit(PrBoard *b, int on) { b->boost_hit = on; }

void pr_board_set_radio(PrBoard *b, int32_t id) { b->radio_id = id; }

void pr_board_hide_pod(PrBoard *b, int on) { b->pod_hidden = (int8_t)on; }
void pr_board_set_pod_track(PrBoard *b, int tile) { b->pod_track = (int16_t)tile; }

void pr_board_clear_unit_icons(PrBoard *b) { b->nunit_icon = 0; }

void pr_board_unit_icon(PrBoard *b, int32_t id, int image)
{
    if ((image < 0 && image != PR_UNIT_ICON_GAP) || b->nunit_icon >= GC_PAWN_MAX)
        return;
    b->unit_icon[b->nunit_icon].id = id;
    b->unit_icon[b->nunit_icon].with_bar = 0;
    b->unit_icon[b->nunit_icon++].image = (int16_t)image;
}

void pr_board_unit_icon_bar(PrBoard *b, int32_t id, int image)
{
    int n = b->nunit_icon;
    pr_board_unit_icon(b, id, image);
    if (b->nunit_icon > n)
        b->unit_icon[n].with_bar = 1;
}

void pr_board_set_label(PrBoard *b, int x, int y, const char *text, uint32_t until_ms)
{
    b->label_x = x;
    b->label_y = y;
    b->label_until = until_ms;
    snprintf(b->label, sizeof b->label, "%s", text ? text : "");
}


static void add(TileDraw *td, int layer, Item it);
static void add_image(TileDraw *td, int layer, const GdPack *pk, int image, int x, int y, int src_x, int src_y,
                      int w, int h);


static void add_image_tint(TileDraw *td, int layer, int image, int x, int y, int src_x, int src_y, int w, int h,
                           uint32_t tint);

/* Image k of the board's list (-1: none) at anchor + its Location (none: not drawn). */
static void add_located(const PrBoard *b, TileDraw *td, int layer, int k, int ax, int ay)
{
    GdImage im;
    if (k < 0)
        return;
    gd_pack_image_at(b->pack, k, &im);
    if (im.flags & GD_IMAGE_HAS_LOCATION)
        add_image(td, layer, b->pack, k, ax + im.loc_x, ay + im.loc_y, 0, 0, im.width, im.height);
}

/* The box of a pushed tile, centred on it (the game's aim, measured
   2026-12-21): yellow, or grey where the push moves nothing */
static void add_push_box(const PrBoard *b, TileDraw *td, int layer, int ic, int ax, int ay)
{
    GdImage im;
    if (b->icon_image[ic] < 0)
        return;
    gd_pack_image_at(b->pack, b->icon_image[ic], &im);
    add_image_tint(td, layer, b->icon_image[ic], ax - im.width / 2, ay + STEP_Y - im.height / 2, 0, 0, im.width, im.height,
                   ic == PR_ICON_BOX ? 0xD8CC38u : 0x949088u);
    if (ic == PR_ICON_BOX_OFF && td->n > 0)
        td->it[td->n - 1].health = 11; /* the grey box: two thirds ((181, 178, 173) on white snow, measured) */
}

/* Animation k at the clock: its frame, drawn at anchor + its offset, multiplied by tint (0: none). */
static void add_fx_tint(const PrBoard *b, TileDraw *td, int layer, int k, int ax, int ay, uint32_t since, uint32_t tint)
{
    if (!b->fx_ok[k])
        return;
    const GdAnim *an = &b->fx[k];
    GdImage im;
    gd_pack_image_at(b->pack, an->image, &im);
    uint32_t step = (b->time_ms - since) / (uint32_t)(an->time_ms > 0 ? an->time_ms : 1000);
    int f = an->loop == 0 ? (step >= (uint32_t)an->frames ? an->frames - 1 : (int)step) : (int)(step % (uint32_t)an->frames);
    add_image_tint(td, layer, an->image, ax + half_floor(an->pos_x2), ay + half_floor(an->pos_y2), f * an->frame_w, 0,
                   an->frame_w, im.height, tint);
}

/* Animation k at the clock: its frame, drawn at anchor + its offset. */
static void add_fx(const PrBoard *b, TileDraw *td, int layer, int k, int ax, int ay, uint32_t since)
{
    if (!b->fx_ok[k])
        return;
    const GdAnim *an = &b->fx[k];
    GdImage im;
    gd_pack_image_at(b->pack, an->image, &im);
    uint32_t step = (b->time_ms - since) / (uint32_t)(an->time_ms > 0 ? an->time_ms : 1000);
    int f = an->loop == 0 ? (step >= (uint32_t)an->frames ? an->frames - 1 : (int)step) : (int)(step % (uint32_t)an->frames);
    add_image(td, layer, b->pack, an->image, ax + half_floor(an->pos_x2), ay + half_floor(an->pos_y2), f * an->frame_w, 0,
              an->frame_w, im.height);
}

int pr_board_mites_gone(PrBoard *b, GcPoint *at)
{
    if (b->nmites_off <= 0)
        return 0;
    *at = b->mites_off[--b->nmites_off];
    return 1;
}

int pr_board_set_custom(PrBoard *b, int x, int y, int w, const char *name)
{
    if (x < 0 || y < 0 || w <= 0 || x >= w || y * w + x >= PR_TILES)
        return -1;
    int k = name ? gd_pack_find_image(b->pack, name, NULL) : -1;
    b->custom[y * w + x] = (int16_t)k;
    b->custom_whole[y * w + x] = name && strstr(name, "supervolcano") != NULL;
    const char *belt = name ? strstr(name, "conveyor") : NULL;
    b->belt[y * w + x] = belt && belt[8] >= '0' && belt[8] <= '3' ? (int8_t)(belt[8] - '0') : -1;
    return name && k < 0 ? -1 : 0;
}

void pr_board_history(PrBoard *b, const GcState *first)
{
    b->width = first->width; /* the first draw with this size keeps the history */
    b->height = first->height;
    for (int i = 0; i < first->width * first->height; i++) {
        const GcTile *t = &first->tiles[i];
        b->was_forest[i] = t->terrain == TERRAIN_FOREST;
        b->was_building[i] = (uint8_t)(t->terrain != TERRAIN_BUILDING ? 0 : t->health > 0 ? t->health : 1);
    }
    /* the cave's wall: 16 places with an image by chance; each enemy turn one
       more place cracks and two more get a tentacle, never at the same place
       (still audit 2026-12-22: 169 pictures of 45 battles, video 1294_005) */
    uint32_t r = 0x9E3779B9u;
    for (int i = 0; i < first->pawn_count; i++)
        r = mix(r, (uint32_t)first->pawns[i].id * 31u + (uint32_t)first->pawns[i].pos.x * 8u + (uint32_t)first->pawns[i].pos.y);
    memset(b->wall_turn, 0, sizeof b->wall_turn);
    for (int i = 0; i < 16; i++) {
        r = mix(r, (uint32_t)i + 1u);
        b->wall_kind[i / 8][i % 8] = (uint8_t)(i % 8 == 7 ? 3 : i % 8 == 0 ? 4 + i / 8 : (int)(r % 3u));
    }
    /* the ten tentacles first: a crack on their 14 places could leave a turn with one */
    for (int i = 0; i < 15; i++) {
        int worm = i < 10, ev = worm ? i / 2 + 1 : i - 9;
        for (int tries = 0; tries < 200; tries++) {
            r = mix(r, (uint32_t)(tries + 77));
            int at = (int)((r >> 8) % 16u);
            if (b->wall_turn[at / 8][at % 8] || (worm && at % 8 == 0)) /* the top images have no tentacle */
                continue;
            b->wall_turn[at / 8][at % 8] = (uint8_t)ev;
            b->wall_worm[at / 8][at % 8] = (uint8_t)worm;
            break;
        }
    }
}

/* the cave's wall behind the board's two upper edges, a piece per edge tile
   (each piece's foot is behind the ground, over the lava) */
static void wall_draw(const PrBoard *b, TileDraw *td, int side, int k, int ax, int ay)
{
    int kind = b->wall_kind[side][k], ev = b->wall_turn[side][k], on = ev && b->wall_events >= ev;
    uint32_t age = on && b->wall_events == ev ? b->time_ms - b->wall_at : 1u << 20;
    GdImage im;
    static const uint8_t loop_ms[4] = { 120, 130, 90, 150 }; /* animations.lua Cave_Tentacle_* */
    for (int f = 0; f < 2; f++) {
        int k2 = f == 0 ? (on && !b->wall_worm[side][k]) : age < 100 ? -1 : age < 100 + 7 * 130 ? 3 : 2;
        if (k2 < 0 || (f == 1 && (!on || !b->wall_worm[side][k])) || b->wall[kind][k2] < 0)
            continue;
        gd_pack_image_at(b->pack, b->wall[kind][k2], &im);
        int n = k2 == 3 ? 7 : k2 == 2 ? 6 : 1, w = im.width / n;
        int at = k2 == 3 ? (int)(age - 100) / 130 : k2 == 2 ? (int)(b->time_ms / loop_ms[kind & 3] % 6u) : 0;
        Item it = { ITEM_IMAGE, { side ? ax - w : ax, ay - BY(87), w, im.height }, b->wall[kind][k2], at * w, 0, 0, side, 0 };
        add(td, LAYER_WALL, it);
        td->sig = mix(td->sig, 0xCA5Eu + (uint32_t)(kind * 64 + k2 * 16 + at));
    }
}

int pr_board_set_structure(PrBoard *b, int x, int y, int w, const char *name)
{
    if (x < 0 || y < 0 || w <= 0 || x >= w || y * w + x >= PR_TILES)
        return -1;
    int i = y * w + x;
    b->structure_on[i] = b->structure_broken[i] = -1;
    if (!name)
        return 0;
    char path[96];
    snprintf(path, sizeof path, "combat/structures/%s_on.png", name);
    int on = gd_pack_find_image(b->pack, path, NULL);
    snprintf(path, sizeof path, "combat/structures/%s_broken.png", name);
    int broken = gd_pack_find_image(b->pack, path, NULL);
    if (on < 0)
        return -1;
    b->structure_on[i] = (int16_t)on;
    b->structure_broken[i] = (int16_t)(broken >= 0 ? broken : on);
    return 0;
}

void pr_board_redraw(PrBoard *b, PrRect r)
{
    if (r.w > 0 && r.h > 0)
        b->redraw = b->redraw.w > 0 ? rect_union(b->redraw, r) : r;
}

static void add(TileDraw *td, int layer, Item it)
{
    if (td->n >= ITEMS_MAX && it.r.w > 0 && it.r.h > 0)
        pr_cap_full("tile items");
    if (td->n < ITEMS_MAX && it.r.w > 0 && it.r.h > 0) {
        td->layer[td->n] = layer;
        td->it[td->n++] = it;
    }
}

/* the coordinates of an edge tile. Places measured on the game's picture at
   its own size: a digit's box 2 right of the side's left end and 14 under the
   top edge there, a letter's 16 right and 10 under; the box 13 high with its
   edge, each column lower or higher by the side's slope */
static void add_coords(const PrBoard *b, TileDraw *td, int x, int y, const GcState *st, int ax, int ay)
{
    const PrFont *f = b->coord_font;
    for (int right = 0; f && right < 2; right++) {
        if (right ? x != st->width - 1 : y != st->height - 1)
            continue;
        char c[2] = { (char)(right ? 'A' + st->height - 1 - y : '1' + st->width - 1 - x), 0 };
        int x0, x1;
        if (pr_font_ink(f, c, &x0, &x1) != 0)
            continue;
        int w = x1 - x0 + 4, rise = w * STEP_Y / STEP_X, h = f->ascent - f->cap_top + 2 + rise;
        int px = right ? ax + BX(16) : ax - STEP_X + BX(2), top = right ? ay + 1 + 2 * STEP_Y - BY(12) : ay + 1 + STEP_Y + BY(2);
        Item it = { ITEM_COORD, { px, top + (right ? BY(10) - rise : BY(14)), w, h }, c[0], right, x0, 0, 0, 0 };
        add(td, LAYER_FLOOR, it);
        td->sig = mix(td->sig, 0xC00Du + (uint32_t)(c[0] * 2 + right));
    }
}

static void add_image(TileDraw *td, int layer, const GdPack *pk, int image, int x, int y, int src_x, int src_y,
                      int w, int h)
{
    Item it = { ITEM_IMAGE, { x, y, w, h }, image, src_x, src_y, 0, 0, 0 };
    add(td, layer, it);
    td->sig = mix(mix(mix(td->sig, (uint32_t)image), (uint32_t)(src_x * 4099 + src_y)), (uint32_t)(x * 8191 + y));
    (void)pk;
}

/* how strong an alert is now: 1 to 15 */
static int alert_strength(const PrBoard *b, int k, uint32_t ms)
{
    uint32_t in = b->time_ms - b->alert[k].from, out = b->alert[k].from + ms - b->time_ms;
    uint32_t t = in < out ? in : out;
    return t >= PR_ALERT_FADE_MS ? 15 : 1 + (int)(t * 14 / PR_ALERT_FADE_MS);
}

/* Alert k over its tile (ITEM_LABEL, image 16 + k; the casualties 32 + k; the
   bracket 48 + k): the item's fields as draw_label's: the tail's end (src_x,
   src_y), the text's left (health), the line (max_health), the bend (tint) */
static void add_alert(const PrBoard *b, TileDraw *td, int k, int ax, int ay)
{
    const PrFont *lf = (const PrFont *)b->label_font;
    int style = b->alert[k].style, tw = pr_font_width(lf, b->alert[k].text), high = style & PR_ALERT_HIGH ? 6 : 0;
    int ex = ax + BX(5) + high, ey = ay - BY(8) - high, bx = ax + BX(12) + high, ly = ay - BY(15) - high, tx = bx + 2;
    if (style & PR_ALERT_TILE) {
        ex = ax;
        ey = ay + BY(4);
        bx = ax + BX(7);
        ly = ay - BY(17);
        tx = bx + 2;
    } else if (style & PR_ALERT_BUILDING) {
        ex = bx = ax;
        ly = ay - BY(10);
        ey = ly + 7;
        tx = ax - tw / 2;
    }
    if (tx + tw + LABEL_GLOW + 1 > 640)
        tx = 640 - tw - LABEL_GLOW - 1;
    int top = ly - 3 - (lf->ascent - lf->cap_top), x0 = (tx - 1 < ex ? tx - 1 : ex) - LABEL_GLOW, x1 = tx + tw + LABEL_GLOW + 1;
    if (x1 <= bx)
        x1 = bx + 1;
    int see = alert_strength(b, k, b->alert[k].until - b->alert[k].from);
    Item it = { ITEM_LABEL, { x0, top - LABEL_GLOW, x1 - x0, ey + LABEL_GLOW + 1 - (top - LABEL_GLOW) }, 16 + k, ex - x0, 0, tx - x0, 0, (uint32_t)(bx - x0) };
    it.src_y = ey - it.r.y;
    it.max_health = ly - it.r.y;
    if (style & (PR_ALERT_TILE | PR_ALERT_BUILDING)) {
        Item br = { ITEM_LABEL, { ax - BX(22) - 1 - BRACKET_GLOW, ay + BY(4) - BRACKET_GLOW, 2 * (BX(22) + BRACKET_GLOW) + 3, BY(36) + 2 * BRACKET_GLOW }, 48 + k, 0, 0, 0, 0, 0 };
        add(td, style & PR_ALERT_BUILDING ? LAYER_GROUND : LAYER_UI, br); /* a building stands in front of it (1328_001) */
    }
    add(td, LAYER_UI, it);
    td->sig = mix(td->sig, 0xA1E7u + (uint32_t)k * 64u + (uint32_t)see * 1024u + (uint32_t)style);
    if (b->alert[k].count != 0 && b->time_ms - b->alert[k].from < PR_ALERT_PEOPLE_MS) {
        char num[12];
        snprintf(num, sizeof num, "%d", b->alert[k].count > 0 ? b->alert[k].count : 0);
        int w = pr_font_width(lf, b->alert_people), nw = pr_font_width(lf, num);
        w = (w > nw ? w : nw) + 4;
        Item pe = { ITEM_LABEL, { ax - w / 2, ay + BY(8), w, BY(38) }, 32 + k, b->alert[k].count, 0, 0, 0, 0 };
        add(td, LAYER_UI, pe);
        td->sig = mix(td->sig, 0xCA5Au + (uint32_t)alert_strength(b, k, PR_ALERT_PEOPLE_MS));
    }
}

static void add_image_tint(TileDraw *td, int layer, int image, int x, int y, int src_x, int src_y, int w, int h,
                           uint32_t tint)
{
    Item it = { ITEM_IMAGE, { x, y, w, h }, image, src_x, src_y, 0, 0, tint };
    add(td, layer, it);
    td->sig = mix(mix(mix(mix(td->sig, (uint32_t)image), (uint32_t)(src_x * 4099 + src_y)), (uint32_t)(x * 8191 + y)),
                  tint);
}

/* RGB565 pixel c multiplied by tint 0xRRGGBB (channel x tint / 255) */
/* A tint with this bit draws the image's opaque pixels in the flat RGB565
   colour of its low 16 bits (a silhouette: the threatened outline). */
#define TINT_FLAT 0x1000000u

/* this bit: the flat colour laid over the art, bits 16 to 19 how strong (0 to 15) */
#define TINT_MIX 0x2000000u

static uint16_t blend565(uint16_t s, uint16_t d, unsigned a);

static uint16_t tinted(uint16_t c, uint32_t tint)
{
    if (tint & TINT_MIX)
        return blend565((uint16_t)(tint & 0xFFFFu), c, tint >> 16 & 15u);
    return tint & TINT_FLAT ? (uint16_t)(tint & 0xFFFFu) : pr_mul565(c, tint);
}

/* a tile drop in progress at (x, y): its old terrain and how far it sank */
/* 0 to 16: how strong the shell of an armored unit shows (pr_board_fx_armor) */
static int armor_strength(const PrBoard *b, const PrBoardFx *e)
{
    uint32_t el = b->time_ms - e->start;
    if (b->time_ms < e->start || el >= PR_ARMOR_MS)
        return 0;
    return (int)((el < PR_ARMOR_MS / 2 ? el : PR_ARMOR_MS - el) * 32u / PR_ARMOR_MS);
}

static int tdrop_at(const PrBoard *b, int x, int y, int *slot, int *dy)
{
    for (int k = 0; k < b->ntdrop; k++) {
        if (b->tdrop[k].x != x || b->tdrop[k].y != y)
            continue;
        if (b->time_ms >= b->tdrop[k].start + PR_BOARD_DROP_MS || (b->tdrop[k].terrain == TERRAIN_WATER && !b->tdrop[k].marked && b->time_ms >= b->tdrop[k].start))
            return 0; /* water does not sink, it drains (tile_draw) */
        *slot = k;
        *dy = 0;
        if (b->time_ms < b->tdrop[k].start)
            return 1; /* waits */
        *dy = (int)((b->time_ms - b->tdrop[k].start) * (uint32_t)BY(PR_BOARD_DROP_H) / PR_BOARD_DROP_MS);
        return 2; /* sinks */
    }
    return 0;
}

void pr_board_tile_drop(PrBoard *b, int x, int y, int old_terrain, uint32_t start_ms)
{
    int cap = (int)(sizeof b->tdrop / sizeof b->tdrop[0]), k = 0;
    while (k < b->ntdrop && (b->tdrop[k].x != x || b->tdrop[k].y != y))
        k++;
    if (k == cap) { /* full: reuse a finished one, else the first */
        for (k = 0; k < cap && b->time_ms < b->tdrop[k].start + PR_BOARD_DROP_MS; k++)
            ;
        if (k == cap) {
            pr_cap_full("tile drops");
            k = 0;
        }
    }
    if (k == b->ntdrop)
        b->ntdrop++;
    b->tdrop[k].x = (int8_t)x;
    b->tdrop[k].y = (int8_t)y;
    b->tdrop[k].terrain = (int8_t)old_terrain;
    b->tdrop[k].health = b->terr_hp[y * GC_BOARD_MAX + x];
    b->tdrop[k].marked = 0;
    for (int i = 0; i < b->nenv; i++)
        b->tdrop[k].marked |= b->env[i].x == x && b->env[i].y == y;
    b->tdrop[k].start = start_ms;
}

/* the time of one picture of animation k: what goes with it moves with it */
static uint32_t fx_step(const PrBoard *b, int k)
{
    return b->fx_ok[k] && b->fx[k].time_ms > 0 ? (uint32_t)b->fx[k].time_ms : 200u;
}

/* The smoke over a burning tile (emitters.lua Emitter_Fire), there from the
   fire's first moment: faint grey puffs that rise 1 px a second, 6 s each,
   and fade; 3 s more after the fire. Places: preview recording 2026-12-21
   (Science_FireBeam, Prime_Flamethrower). CLOSE MODEL: a puff's place and age
   come from the tile and its number, and they move only with the fire's own
   pictures (no more redraws than the fire makes). */
static void fire_puffs(const PrBoard *b, TileDraw *td, int x, int y, int w, int fire, int ax, int ay)
{
    int i = y * w + x;
    uint32_t out = b->fire_gone[i] ? b->time_ms - b->fire_gone[i] : 0;
    if (b->puff[0] < 0 || (!fire && (!b->fire_gone[i] || out >= PR_FIRE_OUT_MS)))
        return;
    uint32_t step = fx_step(b, PR_FX_FIRE_BACK), t = (b->time_ms - b->fire_since[i]) / step * step;
    out = out / step * step; /* it gets weaker with the redraws, not between them */
    for (int k = 0; k < PR_FIRE_PUFFS; k++) {
        uint32_t r = mix((uint32_t)(i * 64 + k) * 2654435761u, 0x5170u), age0 = r % PR_FIRE_PUFF_MS;
        uint32_t gen = (t + age0) / PR_FIRE_PUFF_MS, age = (t + age0) % PR_FIRE_PUFF_MS;
        r = mix(r, gen * 40503u);
        int al = 4 - (int)(age * 4u / PR_FIRE_PUFF_MS); /* max_alpha 0.25 to 0 */
        if (!fire)
            al -= (int)(out * 4u / PR_FIRE_OUT_MS);
        if (al <= 0)
            continue;
        GdImage im;
        int img = b->puff[r % 16u];
        gd_pack_image_at(b->pack, img, &im);
        int px = ax + BX((int)(r / 16u % 29u) - 18) - im.width / 2, py = ay + BY((int)(r / 512u % 33u) - 22 - (int)(age / 1000u)) - im.height / 2;
        Item it = { ITEM_IMAGE, { px + BX(7), py + BY(3), im.width, im.height }, img, 0, 0, (uint8_t)al, 0, 0 };
        add(td, LAYER_FX, it);
    }
    for (int k = 0; !fire && k < PR_FIRE_OUT_PUFFS; k++) { /* Emitter_FireOut: a burst when the fire ends, strong for half its life
                                                              (video 1233_001 at 149.5 s: a burning forest sinks) */
        uint32_t r = mix((uint32_t)(i * 64 + k) * 2654435761u, 0xF0A7u);
        int al = out < PR_FIRE_OUT_MS / 2 ? 4 : (int)((PR_FIRE_OUT_MS - out) * 8u / PR_FIRE_OUT_MS);
        if (al <= 0)
            break;
        GdImage im;
        int img = b->puff[r % 16u];
        gd_pack_image_at(b->pack, img, &im);
        int px = ax + BX((int)(r / 16u % 29u) - 11) - im.width / 2, py = ay + BY((int)(r / 512u % 29u) - 6 - (int)(out / 1000u)) - im.height / 2;
        Item it = { ITEM_IMAGE, { px, py, im.width, im.height }, img, 0, 0, (uint8_t)al, 0, 0 };
        add(td, LAYER_FX, it);
    }
    td->sig = mix(td->sig, 0x5F0Eu + t / step + (fire ? 0u : 7u + out / step));
}

/* The green smoke over an acid pool (emitters.lua Emitter_AcidSmoke; video
   1306_000 at 136 s: one to three faint puffs at the tile's top, in and out in
   4 s). CLOSE MODEL as the fire's: the places come from the tile and the
   puff's number; the steps are the bubbles' (no more redraws than they make). */
static void acid_puffs(const PrBoard *b, TileDraw *td, int x, int y, int w, int ax, int ay)
{
    if (b->acid_puff[0] < 0)
        return;
    uint32_t step = fx_step(b, PR_FX_ACID), t = b->time_ms / step * step;
    for (int k = 0; k < PR_ACID_PUFFS; k++) { /* three puffs near one place make one cloud, four clouds in turn */
        uint32_t c = (uint32_t)k / 3u, r = mix((uint32_t)((y * w + x) * 64) + c * 2654435761u, 0xAC1Du), age0 = c * PR_ACID_PUFF_MS / 4u + r % 700u;
        uint32_t gen = (t + age0) / PR_ACID_PUFF_MS, age = (t + age0) % PR_ACID_PUFF_MS;
        r = mix(r, gen * 40503u);
        uint32_t q = mix(r, (uint32_t)k + 7u), up = age < PR_ACID_PUFF_MS / 2 ? age : PR_ACID_PUFF_MS - age;
        int al = (int)((up * 10u + PR_ACID_PUFF_MS / 2) / PR_ACID_PUFF_MS); /* about max_alpha 0.25 */
        if (al <= 0)
            continue;
        GdImage im;
        int img = b->acid_puff[q % 4u];
        gd_pack_image_at(b->pack, img, &im);
        int px = ax + BX((int)(r / 16u % 23u) - 11 + (int)(q / 16u % 7u) - 3) - im.width / 2;
        int py = ay + BY((int)(r / 512u % 20u) - 16 + (int)(q / 512u % 7u) - 3 - (int)(age / 1000u)) - im.height / 2;
        Item it = { ITEM_IMAGE, { px, py, im.width, im.height }, img, 0, 0, (uint8_t)al, 0, 0 };
        add(td, LAYER_FX, it);
    }
    td->sig = mix(td->sig, 0xAC5Eu + t / step);
}

/* Acid on ground: one of the acid pool images over the floor (measured
   2026-11-03); the game keeps one image per tile but its pick is not visible to
   us, so the image comes from the position (our choice). Also under a building
   and over rubble and a building's heaps (still audit 2026-12-27: 100 tiles). */
static void acid_pool(const PrBoard *b, TileDraw *td, int x, int y, int w, int ax, int ay)
{
    int pool = b->acid_pool[(unsigned)(x * 7 + y * 13) % PR_ACID_POOLS];
    GdImage im;
    if (pool >= 0) {
        gd_pack_image_at(b->pack, pool, &im);
        add_image(td, LAYER_FLOOR, b->pack, pool, ax + im.loc_x, ay + im.loc_y - 1, 0, 0, im.width, im.height);
    }
    add_fx(b, td, LAYER_FLOOR, PR_FX_ACID, ax, ay, 0); /* all pools in step (video 1306_000) */
    acid_puffs(b, td, x, y, w, ax, ay);
}

static int unit_on(const GcState *st, int x, int y)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].health > 0 && gc_pawn_covers(&st->pawns[i], (GcPoint){ (int8_t)x, (int8_t)y }))
            return 1;
    return 0;
}

/* The skull (or "!") of a planned death on the tile: 1; its place depends on
   the unit and the ground, it hides the terrain's icon and moves the red hand
   down (End Turn pictures, 2026-12-27) */
static int has_skull(const PrBoard *b, int i, int w)
{
    for (int k = 0; k < PR_ICON_SLOTS; k++)
        if (b->icons[i][k] == PR_ICON_KILL)
            return 1;
    for (int k = 0; k < b->nenv; k++)
        if (b->env[k].y * w + b->env[k].x == i && b->env[k].tint == 1 && b->env[k].dy == PR_SKULL_DY)
            return 1;
    return 0;
}

/* how far the skull and the "!" sit under their usual place: 5 px, but not
   with a unit that walks there (End Turn pictures 2026-12-27: 160 of 160;
   flyers, ice, burning tiles with no unit) */
static int skull_low(const GcState *st, int x, int y)
{
    if (st->tiles[y * st->width + x].terrain == TERRAIN_ICE)
        return BY(5);
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].pos.x == x && st->pawns[i].pos.y == y && st->pawns[i].health > 0 && !(st->pawns[i].flags & (GC_PAWN_FLYING | GC_PAWN_FROZEN)))
            return 0;
    return BY(5);
}

/* The far half of a tile's smoke: behind the mountain or the building on it,
   whose tops stand out of the smoke (still audit 2026-12-27: 250 tiles). */
static void smoke_back(const PrBoard *b, const GcState *st, TileDraw *td, int x, int y, int ax, int ay)
{
    int i = y * st->width + x;
    if ((st->tiles[i].flags & GC_TILE_SMOKE) && b->time_ms >= b->smoke_at[i])
        add_fx(b, td, LAYER_SPRITE, st->smoke_damage > 0 && b->fx_ok[PR_FX_STORM_BACK] ? PR_FX_STORM_BACK : PR_FX_SMOKE_BACK, ax, ay, 0);
}

/* The neighbour's ground stands over a pool: anything but water and ice; the
   board's rim counts too (still audit 2026-12-22: 1030 pools). */
static int over_water(const GcState *st, int x, int y)
{
    if (x < 0 || y < 0)
        return 1;
    int t = st->tiles[y * st->width + x].terrain;
    return t != TERRAIN_WATER && t != TERRAIN_ICE && t != TERRAIN_HOLE;
}

/* How much lower than the ground a tile's surface is, and with it all that lies
   flat on it: the marks, their edges, an attack's stripes, the cursor. The
   units, the numbers, the arrows and the bars do not follow (VM lab
   2026-12-26, tools/vm/mechlab.py: water, lava and a chasm 7, ice 4). */
static int tile_low(const GcTile *t)
{
    return t->terrain == TERRAIN_WATER || t->terrain == TERRAIN_HOLE ? BY(7) : t->terrain == TERRAIN_ICE ? BY(4) : 0;
}

/* A ground tile has a black edge toward this neighbour. */
static int rim_to(const GcState *st, int x, int y)
{
    if (x < 0 || y < 0)
        return 1;
    int t = st->tiles[y * st->width + x].terrain;
    return t == TERRAIN_MOUNTAIN || t == TERRAIN_SAND || t == TERRAIN_WATER || t == TERRAIN_ICE || t == TERRAIN_HOLE;
}

/* A building's bolts, one for each health point it had at first: at 4 a
   diamond, the lowest is lost first. lost: how many the previewed attack
   takes: these go from 19 to 78 percent of the yellow and back in 1.05 s
   (preview recording 2026-12-21, Ranged_RainingVolley); 0: the cursor is on
   the building, whatever else goes on (VM lab 2026-12-26: nothing selected, a
   mech selected, a weapon armed). The points lost before are black (the same
   lab, i1_dam and u_after). One bolt over each house: 1 and 2 points from VM
   videos of 2026-12-23 (12:38:22, 12:33:20, 12:15:35; 08:20:28, 10:29:25);
   3 points: CLOSE MODEL (none recorded) */
static void bolts_draw(const PrBoard *b, TileDraw *td, const GcState *st, int x, int y, int ax, int ay, int lost)
{
    static const int8_t place[4][4][2] = { { { -12, -1 } }, { { 10, -1 }, { -12, -3 } }, { { 0, 6 }, { 12, -2 }, { -12, -2 } },
                                           { { 0, 6 }, { 12, -2 }, { -12, -2 }, { 0, -10 } } };
    int at = y * st->width + x, hp = st->tiles[at].health, all = b->building_max[at] > hp ? b->building_max[at] : hp;
    int img = b->icon_image[PR_ICON_POWER];
    if (img < 0)
        return;
    hp = hp < 0 ? 0 : hp > 4 ? 4 : hp;
    all = all < 1 ? 1 : all > 4 ? 4 : all;
    GdImage im;
    gd_pack_image_at(b->pack, img, &im);
    int ph = (int)(b->time_ms % PR_HP_BLINK_MS) * 16 / PR_HP_BLINK_MS, up = !lost ? 0 : ph < 8 ? ph : 15 - ph; /* 0 to 7 */
    uint32_t dim = 48u + 151u * (uint32_t)up / 7u;
    int ol = gd_pack_find_image(b->pack, "combat/icons/icon_gridpower_glow_ol.png", NULL), gone = all - hp;
    for (int k = all - 1; k >= 0; k--) {
        int bx = ax + BX(place[all - 1][k][0]) - im.width / 2, by = ay + BY(place[all - 1][k][1]) - im.height / 2;
        add_image_tint(td, LAYER_UI, img, bx, by, 0, 0, im.width, im.height,
                       k < gone ? TINT_FLAT : k < gone + lost ? dim << 16 | dim << 8 | dim / 5u : 0xFFFF31u);
        if (ol >= 0)
            add_image(td, LAYER_UI, b->pack, ol, bx, by, 0, 0, im.width, im.height);
    }
    td->sig = mix(td->sig, 0x90E4u + (uint32_t)(all * 4096 + hp * 512 + lost * 8 + up));
}

/* the parts of a tile that sinks (tile_draw_all) */
enum { PART_ALL, PART_SINKS, PART_STAYS };

/* The units of each tile, a bit for each, made once for a picture (each tile
   asked all units, several times: 2026-12-30): here: that stand on it; over: that
   cover it (a dam, a train: two tiles) */
static struct {
    uint64_t here, over;
} g_units[PR_TILES];
#define UNITS(i, bits) (uint64_t m_##i = (bits); m_##i; m_##i &= m_##i - 1) for (int i = __builtin_ctzll(m_##i), once_##i = 1; once_##i; once_##i = 0)

static void units_note(const GcState *st)
{
    memset(g_units, 0, sizeof g_units);
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *p = &st->pawns[i];
        for (int k = -1; k < p->extra_count; k++) {
            int x = p->pos.x + (k < 0 ? 0 : p->extra[k].x), y = p->pos.y + (k < 0 ? 0 : p->extra[k].y);
            if (x < 0 || y < 0 || x >= st->width || y >= st->height || y * st->width + x >= PR_TILES)
                continue;
            g_units[y * st->width + x].over |= (uint64_t)1 << i;
            if (k < 0)
                g_units[y * st->width + x].here |= (uint64_t)1 << i;
        }
    }
}

/* Everything drawn for tile (x, y), and its content signature. */
static void tile_draw(const PrBoard *b, const GcState *st, int x, int y, GcPoint cursor, int mark, TileDraw *td,
                      const uint8_t *marks, int part)
{
    const GdPack *pk = b->pack;
    const GcTile *t = &st->tiles[y * st->width + x];
    const uint64_t here = g_units[y * st->width + x].here;
    int ax = b->origin_x + STEP_X * (x - y), ay = b->origin_y + STEP_Y * (x + y);
    GcTile dropped;
    int tdrop_slot = 0, tdrop_dy = 0;
    if (part != PART_STAYS && tdrop_at(b, x, y, &tdrop_slot, &tdrop_dy)) { /* still its old ground, sinking */
        dropped = *t;
        dropped.terrain = b->tdrop[tdrop_slot].terrain;
        if (dropped.terrain == TERRAIN_MOUNTAIN)
            dropped.health = b->tdrop[tdrop_slot].health;
        if (part == PART_SINKS)
            dropped.flags &= ~(uint32_t)GC_TILE_SMOKE;
        t = &dropped;
        ay += tdrop_dy;
    }
    const int low = tile_low(t), repair = mark == PR_MARK_REPAIR && !b->no_shade;
    const int healed = b->no_shade && (mark == PR_MARK_REPAIR || mark == PR_MARK_HEAL); /* a preview: only a light grey outline (preview recording Passive_MassRepair) */
    if (healed || repair)
        mark = repair ? PR_MARK_SELECTED : PR_MARK_NONE;
    int unit_bar_y = ay + PIP_DY; /* the unit's health bar top here (labels of style 3 sit on it) */
    {
        /* a bounce in progress: the whole tile moves */
        int dy = bounce_dy(b, x, y);
        ay += dy;
        if (dy)
            td->sig = mix(td->sig, 0xB0CEu + (uint32_t)(dy + 64));
    }
    td->n = 0;
    td->sig = mix(mix(2166136261u, (uint32_t)(t->terrain + 128)), (uint32_t)t->flags * 31u + (uint32_t)(t->health + 128));
    if (b->wall[0][0] >= 0 && st->width == 8 && st->height == 8 && !b->no_shade) {
        if (!y)
            wall_draw(b, td, 0, x, b->origin_x + STEP_X * x, b->origin_y + STEP_Y * x);
        if (!x)
            wall_draw(b, td, 1, y, b->origin_x - STEP_X * y, b->origin_y + STEP_Y * y);
    }
    if (tdrop_dy)
        td->sig = mix(td->sig, 0xD809u + (uint32_t)tdrop_dy);
    GdImage im;
    int fl = -1;
    if (t->terrain >= 0 && t->terrain < PR_TERRAIN_MAX)
        fl = t->health == 1 && b->floor_low[t->terrain] >= 0                    ? b->floor_low[t->terrain]
             : (t->flags & GC_TILE_ACID) && b->floor_acid[t->terrain] >= 0 ? b->floor_acid[t->terrain]
                                                                            : b->floor[t->terrain];
    /* Z10: a freeze row left snow here: the snow set's ground in place of ours */
    int ground = b->snow_ground >= 0 && (st->snow >> (y * GC_BOARD_MAX + x) & 1u) ? b->snow_ground : b->floor[0];
    if (fl == b->floor[0] || (t->terrain == TERRAIN_BUILDING && ground != b->floor[0])) /* a building's own ground (snow and desert) too */
        fl = ground;
    int lava = b->lava >= 0 && gc_is_lava(st, (GcPoint){ (int8_t)x, (int8_t)y });
    if (lava) { /* L1 (game video 1258_001, 2026-12-22) */
        fl = b->lava;
        td->sig = mix(td->sig, 0x1A7Au);
    }
    if (t->terrain == TERRAIN_SAND && ((x + y) & 1) && b->sand1 >= 0)
        fl = b->sand1;
    if (t->terrain == TERRAIN_ICE && ((x + y) & 1) && b->ice2[t->health == 1] >= 0)
        fl = b->ice2[t->health == 1];
    int iced = 0; /* a unit stands on the ice: the game leaves the ice out, the water shows (lab 2026-12-26, "V5|ice"; 1277_000) */
    for (int i = 0; t->terrain == TERRAIN_ICE && !b->no_shade && i < st->pawn_count; i++) {
        const GcPawn *q = &st->pawns[i];
        int moves = 0;
        for (int k = 0; k < b->nslide; k++)
            moves |= b->slide[k].id == q->id;
        iced |= q->health > 0 && q->pos.x == x && q->pos.y == y && !moves && !(b->no_space_color && b->no_space_color(q->type));
    }
    if ((t->terrain == TERRAIN_WATER || iced) && !lava) { /* the shade of the higher ground beside the pool */
        int k = over_water(st, x - 1, y) | over_water(st, x, y - 1) << 1, w = b->water[(t->flags & GC_TILE_ACID) != 0][k];
        if (w >= 0)
            fl = w;
        td->sig = mix(td->sig, 0x3A7Eu + (uint32_t)(k + iced * 4));
    }
    if (b->custom[y * st->width + x] >= 0) {
        /* a custom tile is the ground block: also under a mountain, a forest
           and rubble; water, ice, sand, lava and a hole show their own picture
           (lab 2026-12-27, all terrains; tester: the final stage had water and
           a mountain drawn as grass ground). The super volcano's picture takes
           the mountain's place */
        int c = b->custom[y * st->width + x];
        if (b->custom_whole[y * st->width + x] || fl == ground || t->terrain == TERRAIN_BUILDING) /* buildings: 1801_002, 1736_000 */
            fl = c;
        if (!b->custom_whole[y * st->width + x])
            ground = c;
    }
    /* a mountain image has no earth block (76 x 65; ground_0 56 x 74 has one):
       the ground block under it, as the game shows (comparison video 0518_115,
       tester: "floor blocks missing underneath certain terrain types");
       forest_0 (49 x 34) has none either: the game shows the block under
       forests on the board edge (comparison video 0581_106, 2026-11-10) */
    if ((t->terrain == TERRAIN_MOUNTAIN || t->terrain == TERRAIN_FOREST) && ground >= 0 && fl != ground) {
        gd_pack_image_at(pk, ground, &im);
        int dx = im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_x : FLOOR_DX;
        int dy = im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_y : FLOOR_DY;
        add_image(td, LAYER_FLOOR, pk, ground, ax + dx, ay + dy, 0, 0, im.width, im.height);
    }
    if (t->terrain == TERRAIN_ICE && !iced) { /* the water tile lies under the ice: in the gaps of cracked ice and as the side at the board's edge (still audit 2026-12-27: 170 tiles) */
        int w = b->water[(t->flags & GC_TILE_ACID) != 0][0]; /* without the neighbours' shade and the waves */
        if (w >= 0) {
            gd_pack_image_at(pk, w, &im);
            add_image(td, LAYER_FLOOR, pk, w, ax + (im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_x : FLOOR_DX),
                      ay + (im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_y : FLOOR_DY), 0, 0, im.width, im.height);
        }
    }
    if (fl >= 0) {
        gd_pack_image_at(pk, fl, &im);
        int dx = im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_x : FLOOR_DX;
        int dy = im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_y : FLOOR_DY;
        if (t->terrain == TERRAIN_MOUNTAIN)
            smoke_back(b, st, td, x, y, ax, ay);
        gd_pack_image_at(pk, fl, &im);
        /* a push box on a mountain lies under the mountain (preview recording
           2026-12-21, Ranged_Artillerymech) */
        for (int k = 0; k < PR_ICON_SLOTS && t->terrain == TERRAIN_MOUNTAIN; k++) {
            int ic = b->icons[y * st->width + x][k] & ~PR_ICON_HIGHLIGHT;
            if (ic == PR_ICON_BOX || ic == PR_ICON_BOX_OFF)
                add_push_box(b, td, LAYER_FLOOR, ic, ax, ay);
        }
        gd_pack_image_at(pk, fl, &im);
        /* a mountain that the aimed attack damages: its outline in red, no
           red floor (preview recording 2026-12-21, Prime_Lasermech) */
        for (int k = 0; k < 4 && t->terrain == TERRAIN_MOUNTAIN && (mark == PR_MARK_HURT || mark == PR_MARK_HURT_OWN); k++)
            add_image_tint(td, LAYER_SPRITE, fl, ax + dx + (k == 1) - (k == 0), ay + dy + (k == 3) - (k == 2), 0, 0, im.width, im.height,
                           TINT_FLAT | 0xF986u);
        /* a mountain's shadow falls on the tile in front of it, and it hides
           what stands behind it (still audit 2026-12-22) */
        add_image(td, t->terrain == TERRAIN_MOUNTAIN ? LAYER_SPRITE : LAYER_FLOOR, pk, fl, ax + dx, ay + dy, 0, 0, im.width, im.height);
        if (iced)
            td->it[td->n - 1].tint = 0x878787u; /* 0.53 of the water's colour (lab 2026-12-26) */
        if (t->terrain == TERRAIN_ICE && !iced && (t->flags & GC_TILE_ACID)) /* ice with acid: green (red x 0.69, blue x 0.68; still audit, 1066 of 1117 pixels) */
            td->it[td->n - 1].tint = 0xAFFFADu;
    }
    if (t->terrain == TERRAIN_RUBBLE && b->was_building[y * st->width + x] && ground >= 0) {
        /* a destroyed building: plain ground and each piece as its heap, the
           sheet's third part, at the piece's place (still audit 2026-12-22) */
        gd_pack_image_at(pk, ground, &im);
        add_image(td, LAYER_FLOOR, pk, ground, ax + (im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_x : FLOOR_DX),
                  ay + (im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_y : FLOOR_DY), 0, 0, im.width, im.height);
        if (t->flags & GC_TILE_FIRE) /* under the heaps and the debris (1741_001, 1617_003, 1456_001) */
            add_fx(b, td, LAYER_FLOOR, PR_FX_FIRE_BACK, ax, ay, b->fire_since[y * st->width + x]);
        int n = b->was_building[y * st->width + x];
        if (n > PR_BUILDING_MAX)
            n = PR_BUILDING_MAX;
        if (b->sheet >= 0 && b->piece_ok[n - 1]) {
            gd_pack_image_at(pk, b->sheet, &im);
            int pw = im.width / PR_SHEET_PARTS;
            for (int k = 0; k < n; k++)
                add_image(td, t->flags & GC_TILE_ACID ? LAYER_FLOOR : LAYER_SPRITE, pk, b->sheet, ax + b->piece_dx[n - 1][k], ay + b->piece_dy[n - 1][k], 2 * pw, 0, pw, im.height); /* the acid pool lies over them */
        }
    } else if (t->terrain == TERRAIN_RUBBLE && b->rubble >= 0) {
        /* the ground block under the rubble: the mountain_explode frame has
           the top face only, so a destroyed mountain on the board edge left a
           hole in the board's side (tester 2026-11-17: "tile disappeared after
           destroying a mountain") */
        if (ground >= 0) {
            gd_pack_image_at(pk, ground, &im);
            add_image(td, LAYER_FLOOR, pk, ground, ax + (im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_x : FLOOR_DX),
                      ay + (im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_y : FLOOR_DY), 0, 0, im.width, im.height);
        }
        if (t->flags & GC_TILE_FIRE) /* the stones lie over the flames (still audit 2026-12-27: 5 tiles) */
            add_fx(b, td, LAYER_FLOOR, PR_FX_FIRE_BACK, ax, ay, b->fire_since[y * st->width + x]);
        gd_pack_image_at(pk, b->rubble, &im);
        int fw = im.width / PR_RUBBLE_FRAMES;
        add_image(td, LAYER_FLOOR, pk, b->rubble, ax + BX(PR_RUBBLE_DX), ay + BY(PR_RUBBLE_DY), (PR_RUBBLE_FRAMES - 1) * fw, 0,
                  fw, im.height);
    }
    add_coords(b, td, x, y, st, ax, ay);
    /* water: the animated strip over the floor image */
    if (t->terrain == TERRAIN_HOLE) {
        static const int8_t nx[4] = { 0, 1, 0, -1 }, ny[4] = { -1, 0, 1, 0 };
        for (int k = 0; k < b->ntdrop; k++) /* the water that was here drains */
            if (b->tdrop[k].x == x && b->tdrop[k].y == y && b->tdrop[k].terrain == TERRAIN_WATER && b->floor[TERRAIN_WATER] >= 0 &&
                b->time_ms >= b->tdrop[k].start && b->time_ms < b->tdrop[k].start + PR_BOARD_DRAIN_MS) {
                int al = 15 - (int)((b->time_ms - b->tdrop[k].start) * 15u / PR_BOARD_DRAIN_MS);
                gd_pack_image_at(pk, b->floor[TERRAIN_WATER], &im);
                int dx = im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_x : FLOOR_DX, dy = im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_y : FLOOR_DY;
                Item it = { ITEM_IMAGE, { ax + dx, ay + dy, im.width, im.height }, b->floor[TERRAIN_WATER], 0, 0, al, 0, 0 };
                add(td, LAYER_FLOOR, it);
                td->sig = mix(td->sig, 0xD4A1u + (uint32_t)al);
            }
        for (int k = 0; k < 4; k++) {
            int qx = x + nx[k], qy = y + ny[k];
            if (qx >= 0 && qy >= 0 && qx < st->width && qy < st->height && st->tiles[qy * st->width + qx].terrain == TERRAIN_WATER &&
                !gc_is_lava(st, (GcPoint){ (int8_t)qx, (int8_t)qy })) /* none from lava (End Turn picture 1806_001) */
                /* A.C.I.D. water runs over the edge in green: red and blue at one fifth (3 pictures, fitted per colour, 2026-12-27) */
                add_fx_tint(b, td, LAYER_FLOOR, PR_FX_FALL_U + k, ax, ay, 0, st->tiles[qy * st->width + qx].flags & GC_TILE_ACID ? 0x33FF33u : 0);
        }
    }
    if (t->terrain == TERRAIN_WATER && !lava && !(t->flags & GC_TILE_ACID) && b->fx_ok[PR_FX_WATER])
        add_fx(b, td, LAYER_FLOOR, PR_FX_WATER, ax, ay, 0);
    if ((t->flags & GC_TILE_ACID) && t->terrain == 0)
        acid_pool(b, td, x, y, st->width, ax, ay);
    /* TP1: a teleport pad on the floor (game video 1336 at 20 s: it covers the
       tile's face; no Location in the scripts: centred on it) */
    int pad = gc_tele_pad(st, (GcPoint){ (int8_t)x, (int8_t)y });
    if (pad >= 0 && b->tele[pad / 2] >= 0) {
        gd_pack_image_at(pk, b->tele[pad / 2], &im);
        add_image(td, LAYER_FLOOR, pk, b->tele[pad / 2], ax - im.width / 2, ay + STEP_Y - im.height / 2, 0, 0, im.width, im.height);
    }
    /* a cracked tile (the flag; the next hit makes a chasm): the game's crack
       overlay at its Location (tester 2026-12-09: "examine what other tile
       effects might still be missing"; CLOSE MODEL: drawn on every cracked
       tile, the game's picture of a cracked tile not compared yet) */
    if ((t->flags & GC_TILE_CRACKED) && b->groundcrack >= 0)
        add_located(b, td, LAYER_FLOOR, b->groundcrack, ax, ay);
    if ((t->flags & GC_TILE_CRACKED) && b->crack_icon >= 0) /* a unit hides the cracks: the game's icon under it (preview recording 2026-12-21, Science_KO_Crack_A) */
        for (int i = 0; i < st->pawn_count; i++)
            if (st->pawns[i].pos.x == x && st->pawns[i].pos.y == y && st->pawns[i].health > 0 && !has_icon(b->icons[y * st->width + x], PR_ICON_HOLE)) {
                int comes = 0, sx = 0, sy = 0; /* pushed here: when it has arrived (lab 2026-12-26, "V5|crack"); in a mech's own strike it goes along (preview recording 2026-12-21, Science_KO_Crack_A) */
                for (int k = 0; k < b->nslide; k++)
                    if (b->slide[k].id == st->pawns[i].id) {
                        comes |= (b->slide[k].from_x || b->slide[k].from_y) && (b->slide[k].dx || b->slide[k].dy);
                        sx = b->slide[k].dx;
                        sy = b->slide[k].dy;
                    }
                td->sig = mix(td->sig, 0xC4A7u + (uint32_t)(comes + sx * 1024 + sy * 4));
                if (comes)
                    continue;
                gd_pack_image_at(pk, b->crack_icon, &im);
                add_image(td, LAYER_UI, pk, b->crack_icon, ax + sx - im.width / 2, ay + sy + BY(12), 0, 0, im.width, im.height); /* (335, 133) on the tile at (320, 122); was 9 lower */
            }
    /* a spawn tile: the game's Emerge loop on the floor, over the colour of an
       area; not under a unit (VM lab 2026-12-26, s_arm0, s_hov2, v_on) */
    int taken = 0; /* by a unit that has arrived */
    for UNITS(i, here) {
        int moves = 0;
        for (int k = 0; k < b->nslide; k++)
            moves |= b->slide[k].id == st->pawns[i].id && (b->slide[k].dx || b->slide[k].dy);
        taken |= st->pawns[i].pos.x == x && st->pawns[i].pos.y == y && (st->pawns[i].health > 0 || (st->pawns[i].flags & (GC_PAWN_MECH | GC_PAWN_CORPSE))) && !moves; /* a wreck too (falllab `block`) */
    }
    if ((t->flags & GC_TILE_SPAWNING) && !(t->flags & GC_TILE_FIRE) && !taken && b->fx_ok[PR_FX_EMERGE])
        if (b->time_ms >= b->spawn_loop_at[y * st->width + x]) /* after its intro (EmergeStart) */
            add_fx(b, td, LAYER_GROUND, PR_FX_EMERGE, ax, ay, 0);
    /* a pod on the tile (GC_TILE_POD): the landed pod at its Location, under
       the colour; an aim that damages it and a unit that moves there hide
       it (VM lab 2026-12-26, p_aim0, p3_move, p2_arm). A shot pod leaves its
       track (p_hit) */
    if ((t->flags & GC_TILE_POD) && !b->pod_hidden) {
        int hurt = 0;
        for (int k = 0; k < PR_ICON_SLOTS; k++) {
            int ic = b->icons[y * st->width + x][k] & ~PR_ICON_HIGHLIGHT;
            hurt |= IS_NUMBER(ic) && ic != PR_ICON_ZERO;
        }
        for (int k = 0; k < b->nghost; k++)
            hurt |= b->ghost[k].x == x && b->ghost[k].y == y;
        td->sig = mix(td->sig, 0x90D0u + (uint32_t)(hurt * 2 + taken));
        if (!hurt && !taken)
            add_located(b, td, LAYER_FLOOR, st->secret == GC_SECRET_POD && b->pod_ftl >= 0 ? b->pod_ftl : b->pod, ax, ay);
    } else if (b->pod_track == y * st->width + x + 1 && !taken && b->pod_empty >= 0)
        add_located(b, td, LAYER_FLOOR, b->pod_empty, ax, ay);
    if (t->terrain == TERRAIN_BUILDING)
        smoke_back(b, st, td, x, y, ax, ay);
    int pieces = b->building_max[y * st->width + x];
    int str = t->health > 0 ? b->structure_on[y * st->width + x] : b->structure_broken[y * st->width + x];
    uint32_t built = b->build_at[y * st->width + x];
    GdAnim rise;
    int rises = 0;
    if (built && t->terrain == TERRAIN_BUILDING && t->health > 0 && board_anim(pk, PR_BUILD_STRIP, &rise) >= 0) {
        int f = strip_frame(b, find_lengths(b, PR_BUILD_STRIP), &rise, b->time_ms - built, 0);
        if (f < rise.frames) {
            gd_pack_image_at(pk, rise.image, &im);
            add_image(td, LAYER_SPRITE, pk, rise.image, ax + half_floor(rise.pos_x2), ay + half_floor(rise.pos_y2), f * rise.frame_w, 0,
                      rise.frame_w, im.height);
            td->sig = mix(td->sig, 0xB17Du + (uint32_t)f);
            rises = 1;
        }
    }
    if (rises)
        ;
    else if (t->terrain == TERRAIN_BUILDING && str >= 0) {
        gd_pack_image_at(pk, str, &im);
        add_image(td, LAYER_SPRITE, pk, str, ax + im.loc_x, ay + im.loc_y, 0, 0, im.width, im.height);
    } else if (t->terrain == TERRAIN_BUILDING && pieces > 0 && pieces <= PR_BUILDING_MAX && b->piece_ok[pieces - 1] &&
        b->sheet >= 0) {
        gd_pack_image_at(pk, b->sheet, &im);
        int pw = im.width / PR_SHEET_PARTS;
        for (int k = 0; k < pieces; k++)
            add_image(td, LAYER_SPRITE, pk, b->sheet, ax + b->piece_dx[pieces - 1][k],
                      ay + b->piece_dy[pieces - 1][k], (k < t->health ? 0 : 2) * pw, 0, pw, im.height);
        td->sig = mix(td->sig, 0xB000u + (uint32_t)pieces);
    }
    int fire = (t->flags & GC_TILE_FIRE) != 0, smoke = (t->flags & GC_TILE_SMOKE) != 0;
    fire_puffs(b, td, x, y, st->width, fire, ax, ay);
    if (fire && t->terrain != TERRAIN_BUILDING && (t->terrain != TERRAIN_RUBBLE || (b->rubble < 0 && !b->was_building[y * st->width + x])))
        add_fx(b, td, LAYER_SPRITE,
               b->was_forest[y * st->width + x] && b->fx_ok[PR_FX_FIRE_FOREST] ? PR_FX_FIRE_FOREST : PR_FX_FIRE_BACK,
               ax, ay, b->fire_since[y * st->width + x]);
    if (fire && (t->flags & GC_TILE_SPAWNING) && !taken && b->fx_ok[PR_FX_EMERGE] && b->time_ms >= b->spawn_loop_at[y * st->width + x]) /* the crater lies over the back flames (still audit 2026-12-27: 24 tiles) */
        add_fx(b, td, LAYER_SPRITE, PR_FX_EMERGE, ax, ay, 0);
    if (fire && t->terrain == TERRAIN_MOUNTAIN && fl >= 0) { /* the mountain hides the flames behind it (preview recording
                                                                2026-12-21, Science_FireBeam) */
        gd_pack_image_at(pk, fl, &im);
        add_image(td, LAYER_SPRITE, pk, fl, ax + (im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_x : FLOOR_DX),
                  ay + (im.flags & GD_IMAGE_HAS_LOCATION ? im.loc_y : FLOOR_DY), 0, 0, im.width, im.height);
    }
    if (t->terrain != TERRAIN_BUILDING && t->terrain != TERRAIN_MOUNTAIN)
        smoke_back(b, st, td, x, y, ax, ay);
    if (smoke && t->terrain == TERRAIN_SAND && !b->no_shade && b->ground_icon[1] >= 0 && !unit_on(st, x, y)) {
        /* sand in smoke shows its icon without a unit; a forest does not (still audit 2026-12-27: 33 and 5 tiles; 5 px lower than with a unit) */
        gd_pack_image_at(pk, b->ground_icon[1], &im);
        add_image(td, LAYER_FX, pk, b->ground_icon[1], ax - im.width / 2, ay + BY(30) - im.height / 2, 0, 0, im.width, im.height);
    }
    /* an item tile: the mine of the mission's kind (items.lua: Item_Mine,
       Freeze_Mine; tester N8: a freeze mine drawn as Item_Mine looked like a
       mine that did nothing), at its Location */
    int spent = (int)((st->spent >> (y * GC_BOARD_MAX + x)) & 1u) && t->terrain == 0;
    if (((t->flags & GC_TILE_ITEM) && st->item_kind == GC_ITEM_REPAIR) || spent) { /* I4: a flat plate on the floor */
        int pk2 = t->flags & GC_TILE_ITEM ? b->platform_on : b->platform_off;
        if (pk2 >= 0)
            add_located(b, td, LAYER_GROUND, pk2, ax, ay);
    } else if (t->flags & GC_TILE_ITEM) {
        int mk = st->item_kind == GC_ITEM_FREEZE && b->freeze_mine >= 0 ? b->freeze_mine : b->mine;
        add_located(b, td, LAYER_SPRITE, mk, ax, ay);
    }
    /* SO: the Strange Object's light on a damaged mountain or ice tile, and on
       the rubble or water it leaves */
    if (t->flags & GC_TILE_SECRET) {
        static const int8_t SAT[4][2] = { { -3, 15 }, { -6, 17 }, { -8, 23 }, { -8, 23 } }; /* VM video 2026-12-24, all fitted */
        int k = t->terrain == TERRAIN_MOUNTAIN ? 0 : t->terrain == TERRAIN_ICE ? 2 : t->terrain == TERRAIN_WATER ? 3 : 1;
        if (b->secret[k] >= 0 && ((k != 0 && k != 2) || t->health == 1)) {
            uint32_t ph = b->time_ms % PR_SECRET_MS;
            int up = ph < PR_SECRET_MS / 2 ? (int)ph : (int)(PR_SECRET_MS - ph);
            int al = PR_SECRET_LOW + (16 - PR_SECRET_LOW) * up / (PR_SECRET_MS / 2), had = td->n;
            gd_pack_image_at(pk, b->secret[k], &im);
            add_image(td, LAYER_SPRITE, pk, b->secret[k], ax + BX(SAT[k][0]), ay + BY(SAT[k][1]), 0, 0, im.width, im.height);
            if (td->n > had)
                td->it[td->n - 1].health = al > 15 ? 0 : al;
            td->sig = mix(td->sig, 0x5EC0u + (uint32_t)al);
        }
    }
    /* a pawn on a spawn tile: the game's blocked-spawn hand, over the tile
       (no Location entry: centred, PROVISIONAL) */
    if ((t->flags & GC_TILE_SPAWNING) && b->spawnblock >= 0) {
        int on = 0, wreck = 0, up = 0; /* up: a walking unit's icons sit 5 px higher, each further icon 8 px lower (still audit, 93 of 93) */
        for (int i = 0; i < st->pawn_count; i++)
            if (st->pawns[i].pos.x == x && st->pawns[i].pos.y == y && st->pawns[i].health > 0) {
                on = 1;
                if (!(st->pawns[i].flags & GC_PAWN_FLYING))
                    up = BY(5) - (!(st->pawns[i].flags & GC_PAWN_FROZEN) && !(t->flags & GC_TILE_FIRE) && (t->terrain == TERRAIN_FOREST || t->terrain == TERRAIN_SAND) ? BY(8) : 0);
            }
            else if (st->pawns[i].pos.x == x && st->pawns[i].pos.y == y && (st->pawns[i].flags & (GC_PAWN_MECH | GC_PAWN_CORPSE)))
                wreck = 1; /* no icon (VM lab 2026-12-26) */
        if (on && has_skull(b, y * st->width + x, st->width)) /* under the skull; a terrain icon is not there then */
            up -= t->terrain == TERRAIN_FOREST || t->terrain == TERRAIN_SAND ? 0 : BY(8);
        if (!on && !wreck && b->emerge_icon >= 0) { /* a free spawn tile: the game's emerge arrow at its Location, 60 % (still audit: 310 of 312) */
            /* under an aim's push arrow that points here; full under the
               cursor (VM lab 2026-12-26, s_aim1, v_aim, s_hov0) */
            static const int8_t from_x[4] = { 0, -1, 0, 1 }, from_y[4] = { 1, 0, -1, 0 };
            int had = td->n, layer = LAYER_UI;
            for (int d = 0; d < 4; d++) {
                int qx = x + from_x[d], qy = y + from_y[d];
                for (int k = 0; k < PR_ICON_SLOTS && qx >= 0 && qy >= 0 && qx < st->width && qy < st->height; k++) {
                    int ic = b->icons[qy * st->width + qx][k] & ~PR_ICON_HIGHLIGHT;
                    if (ic == PR_ICON_PUSH + d || ic == PR_ICON_PUSH_HIT + d || ic == PR_ICON_PUSH_GUARD + d || ic == PR_ICON_PUSH_OFF + d)
                        layer = LAYER_SPRITE;
                }
            }
            td->sig = mix(td->sig, 0xE3E0u + (uint32_t)layer);
            add_located(b, td, layer, b->emerge_icon, ax, ay);
            if (td->n > had && !(mark == 0 && cursor.x == x && cursor.y == y))
                td->it[td->n - 1].health = 10;
        }
        if (on && b->fx_ok[PR_FX_BLOCK]) {
            /* the game's Blocking animation (animations.lua: the glow icon at
               its PosX, PosY; tester K7 and M4: "blocked enemy not shown") */
            add_fx(b, td, LAYER_UI, PR_FX_BLOCK, ax, ay - up, 0);
            td->sig = mix(td->sig, 0xB10Cu);
        } else if (on) {
            gd_pack_image_at(pk, b->spawnblock, &im);
            add_image(td, LAYER_UI, pk, b->spawnblock, ax - im.width / 2, ay - up + STEP_Y - im.height / 2, 0, 0, im.width,
                      im.height);
            td->sig = mix(td->sig, 0xB10Cu);
        }
    }
    /* a shielded tile (recorder v52, Board:IsShield): the building dome,
       its back under the building, its front over it */
    if ((t->flags & GC_TILE_SHIELD) && b->time_ms >= b->dome_at[y * st->width + x]) {
        int k = t->terrain == TERRAIN_MOUNTAIN ? 0 : 2; /* a mountain's dome is the large one (30 of 30) */
        add_located(b, td, LAYER_GROUND, b->shield[k], ax, ay);
        add_located(b, td, LAYER_FX, b->shield[k + 1], ax, ay);
    }
    /* environment marks: on the floor, at the image's Location, else centred */
    for (int k = 0; k < b->nenv && part != PART_STAYS; k++) {
        if (b->env[k].x != x || b->env[k].y != y)
            continue;
        gd_pack_image_at(pk, b->env[k].image, &im);
        int has = (im.flags & GD_IMAGE_HAS_LOCATION) != 0;
        int icon = b->env[k].tint == 1; /* pr_board_set_env_marks: an icon over the units */
        /* the mark's alpha (its GL_Color's, in 16ths at bits 25 to 29; 0:
           opaque) and its colour */
        uint32_t tint = icon ? 0 : b->env[k].tint & 0xFFFFFFu;
        int a16 = icon ? 0 : (int)((b->env[k].tint >> 25) & 31u);
        int layer = icon ? LAYER_UI : b->env[k].tint & PR_ENV_TOP ? LAYER_FX : t->terrain == TERRAIN_MOUNTAIN || (fire && t->terrain != TERRAIN_BUILDING) || smoke ? LAYER_SPRITE : LAYER_GROUND; /* over a mountain's picture (VM video 2026-12-22 21:22:54) */
        int ex = ax + (has ? im.loc_x : -im.width / 2) + (icon && (im.width & 1)) /* the skull: 1 px right */, ey = ay + b->env[k].dy + (icon && b->env[k].dy == PR_SKULL_DY ? skull_low(st, x, y) : 0) + (has ? im.loc_y : STEP_Y - im.height / 2);
        if (layer == LAYER_SPRITE) { /* on a mountain: under it, and at half strength over it (VM video 2026-12-23 09:52:35, 09:52:39) */
            Item it = { ITEM_IMAGE, { ex, ey, im.width, im.height }, b->env[k].image, 0, 0, a16 > 0 && a16 < 16 ? a16 : 0, 0, tint };
            add(td, LAYER_GROUND, it);
            it.health = a16 > 0 && a16 < 12 ? (a16 * 2 + 1) / 3 : 8; /* 8/16 for the marks' 12/16 */
            add(td, layer, it);
            td->sig = mix(mix(td->sig, (uint32_t)b->env[k].image * 31u + (uint32_t)a16), tint);
        } else if (a16 > 0 && a16 < 16) {
            Item it = { ITEM_IMAGE, { ex, ey, im.width, im.height }, b->env[k].image, 0, 0, a16, 0, tint };
            add(td, layer, it);
            td->sig = mix(mix(td->sig, (uint32_t)b->env[k].image * 31u + (uint32_t)a16), tint);
        } else
            add_image_tint(td, layer, b->env[k].image, ex, ey, 0, 0, im.width, im.height, tint);
        td->sig = mix(td->sig, 0xE000u + (uint32_t)b->env[k].image * 7u + b->env[k].tint + (uint32_t)(b->env[k].dy & 0xFF) * 131u);
    }
    if (mark != PR_MARK_DANGER && b->danger[y * st->width + x] && b->fx_ok[PR_FX_QUEUED] && mark > 0) {
        /* another mark here (move range, weapon area, preview): the queued
           attack's stripes stay over it (drawn after the mark below) */
        td->sig = mix(td->sig, 0xDA9Eu);
    }
    if ((t->terrain == TERRAIN_BUILDING && b->structure_on[y * st->width + x] < 0) || (t->terrain == TERRAIN_RUBBLE && b->was_building[y * st->width + x])) {
        int n = t->terrain == TERRAIN_RUBBLE ? b->was_building[y * st->width + x] : b->building_max[y * st->width + x];
        if (n > 0 && n <= 3 && b->debris[n - 1] >= 0) { /* one pixel over its Location (363 pictures) */
            gd_pack_image_at(pk, b->debris[n - 1], &im);
            add_image(td, LAYER_FLOOR, pk, b->debris[n - 1], ax + im.loc_x, ay + im.loc_y - 1, 0, 0, im.width, im.height);
        }
    }
    if ((t->flags & GC_TILE_ACID) && (t->terrain == TERRAIN_BUILDING || t->terrain == TERRAIN_RUBBLE))
        acid_pool(b, td, x, y, st->width, ax, ay);
    int floor_fire = t->terrain == TERRAIN_BUILDING && (t->flags & GC_TILE_FIRE); /* a burning building: the flames under the attack's stripes and behind it (still audit) */
    if (floor_fire) {
        add_fx(b, td, LAYER_FLOOR, PR_FX_FIRE_BACK, ax, ay, b->fire_since[y * st->width + x]);
        add_fx(b, td, LAYER_FLOOR, PR_FX_FIRE_FRONT, ax, ay, b->fire_since[y * st->width + x]);
    }
    if (t->terrain == 0 || t->terrain == TERRAIN_FOREST || t->terrain == TERRAIN_RUBBLE || t->terrain == TERRAIN_BUILDING)
        for (int k = 0; k < 2; k++)
            if (b->rim[k] >= 0 && rim_to(st, x - !k, y - k)) {
                gd_pack_image_at(pk, b->rim[k], &im);
                add_image_tint(td, LAYER_FLOOR, b->rim[k], ax + FLOOR_DX, ay + FLOOR_DY, 0, 0, im.width, im.height, TINT_FLAT | 0x0000u);
                td->sig = mix(td->sig, 0x71Bu + (uint32_t)k);
            }
    const uint64_t each = b->nslide || b->nghost ? ~(uint64_t)0 : g_units[y * st->width + x].over; /* a unit drawn elsewhere: ask all */
    for (int i = 0; !b->no_shade && part != PART_SINKS && i < st->pawn_count && each >> i; i++) {
        if (!(each >> i & 1u))
            continue;
        const GcPawn *q = &st->pawns[i];
        /* a wreck keeps it (VM lab 2026-12-26: Filler, Artillery Support, mech, train) */
        int gone = (q->health <= 0 || (q->flags & GC_PAWN_DEAD)) && (!(q->flags & (GC_PAWN_CORPSE | GC_PAWN_MECH)) || t->terrain == TERRAIN_HOLE);
        GcPoint own = { (int8_t)x, (int8_t)y };
        for (int k = 0; k < b->nslide; k++)
            if (b->slide[k].id == q->id) {
                own.x = (int8_t)(own.x - b->slide[k].from_x);
                own.y = (int8_t)(own.y - b->slide[k].from_y);
            }
        for (int k = 0; k < b->nghost; k++) /* a unit that an aim or a move target puts elsewhere: under its grey copy (the previews, VM lab 2026-12-26) */
            if (b->ghost[k].id == q->id && q->id >= 0) {
                own.x = (int8_t)(own.x + q->pos.x - b->ghost[k].x);
                own.y = (int8_t)(own.y + q->pos.y - b->ghost[k].y);
            }
        if (!gc_pawn_covers(q, own) || gone || (b->no_space_color && b->no_space_color(q->type)))
            continue;
        if (mark == PR_MARK_HURT || mark == PR_MARK_HURT_SELF || mark == PR_MARK_HURT_OWN || mark == PR_MARK_HURT_OWN_SELF || mark == PR_MARK_STRIKE ||
            mark == PR_MARK_ACTOR || mark == PR_MARK_ACTING || mark == PR_MARK_ATTACKER || mark == PR_MARK_FLASH)
            break; /* their own fill */
        int rides = 0;
        for (int k = 0; k < b->nslide; k++)
            rides |= b->slide[k].id == q->id && b->slide[k].air;
        if (rides)
            break;
        Item it = { ITEM_MARK, { ax - STEP_X, ay + 1 + low, 2 * STEP_X, 2 * STEP_Y }, 0, 0, 0, q->team == GC_TEAM_PLAYER ? PR_MARK_BASE_PLAYER : PR_MARK_BASE_ENEMY, 0, 0 };
        add(td, LAYER_FLOOR, it);
        td->sig = mix(td->sig, 0xBA5Eu + (uint32_t)q->team);
        break;
    }
    const GcPawn *lands = mark == PR_MARK_ACTING ? gc_pawn_at((GcState *)st, (GcPoint){ (int8_t)x, (int8_t)y }) : NULL;
    int air = 0;
    for (int k = 0; lands && k < b->nslide; k++)
        air |= b->slide[k].id == lands->id && b->slide[k].air == 1;
    if (air) { /* its landing tile: still the move range's green, the red edge over it */
        Item it = { ITEM_MARK, { ax - STEP_X, ay + 1 + low, 2 * STEP_X, 2 * STEP_Y }, 0, 0, 0, PR_MARK_REACH, 0, 0 };
        add(td, LAYER_FLOOR, it);
        it.image = 15;
        it.health = PR_MARK_ACTING;
        it.max_health = 1; /* no fill */
        add(td, LAYER_FLOOR, it);
        td->sig = mix(td->sig, 0xA17u);
    } else if (mark == PR_MARK_DANGER && b->fx_ok[PR_FX_QUEUED]) {
        /* the game's queued-attack tile: QueuedShot over the floor */
        add_fx_tint(b, td, LAYER_FLOOR, PR_FX_QUEUED, ax, ay + low, 0, stripe_tint(b, st, x, y));
    } else if (mark > 0 && mark < PR_MARK_COUNT && mark != PR_MARK_HEAL &&
               mark != PR_MARK_NOEFFECT && mark != PR_MARK_PUSHED && mark != PR_MARK_HURT_UNIT &&
               !((mark == PR_MARK_HURT || mark == PR_MARK_HURT_OWN) && t->terrain == TERRAIN_MOUNTAIN)) {
        /* the game draws no boxes (comparison video 0707_065, 2026-11-17;
           tester: "not sold on the red and yellow outlines") */
        int fill = mark;
        /* the edges to draw: only where the neighbour has another mark (the
           game outlines the whole range, not each tile; tester 2026-11-11):
           bit 1 x-1 (upper left edge), 2 y-1 (upper right), 4 x+1 (lower
           right), 8 y+1 (lower left) */
        int sides = 0;
        static const int nx[4] = { -1, 0, 1, 0 }, ny[4] = { 0, -1, 0, 1 };
        for (int k = 0; k < 4; k++) {
            int qx = x + nx[k], qy = y + ny[k];
            int nm = qx < 0 || qy < 0 || qx >= st->width || qy >= st->height || !marks ? PR_MARK_NONE : marks[qy * st->width + qx];
            /* the drop zone is one area; beside the range only its own edge shows */
            int other = IS_ZONE(mark) ? !IS_ZONE(nm) : nm != mark && !(mark == PR_MARK_REACH && (IS_ZONE(nm) || nm == PR_MARK_SELECTED)); /* the selected unit's tile has its own thick edge */
            sides |= other << k;
        }
        /* edges on the ranges, the drop zone and the target areas (video
           2026-12-22 21:39:58); the strike and the actor: fill only */
        if (fill != PR_MARK_REACH && fill != PR_MARK_RANGE && fill != PR_MARK_TARGET && fill != PR_MARK_TARGET2 && !IS_ZONE(fill) && fill != PR_MARK_ENEMY && fill != PR_MARK_OUTLINE && fill != PR_MARK_SELECTED && fill != PR_MARK_ACTING)
            sides = 0;
        Item it = { ITEM_MARK, { ax - STEP_X, ay + 1 + low, 2 * STEP_X, 2 * STEP_Y }, sides, 0, 0, fill, 0, 0 };
        if (fill != PR_MARK_SELECTED)
            add(td, LAYER_FLOOR, it);
        if (b->danger[y * st->width + x] && b->fx_ok[PR_FX_QUEUED])
            add_fx_tint(b, td, LAYER_FLOOR, PR_FX_QUEUED, ax, ay + low, 0, stripe_tint(b, st, x, y));
        if (repair) { /* its target area below the green edge */
            Item ta = it;
            ta.image = 15;
            ta.health = PR_MARK_TARGET;
            add(td, LAYER_FLOOR, ta);
            td->sig = mix(td->sig, 0x4EFAu);
        }
        if (fill == PR_MARK_SELECTED) { /* over the stripes and the tiles around */
            it.r.y -= EDGE_OUT;
            it.r.h += 2 * EDGE_OUT;
            add(td, LAYER_GROUND, it);
            it.max_health = 1; /* the lower two sides again over all that stands there and in front: ice, fire, a shield, a mountain (VM lab 2026-12-26: 0.85 to 0.95) */
            add(td, LAYER_FX, it);
        }
        td->sig = mix(td->sig, 0xA000u + (uint32_t)mark + (uint32_t)sides * 16u);
    }
    for (int k = 0; k < b->nghost; k++) { /* the aim's extra units */
        if (b->ghost[k].x != x || b->ghost[k].y != y)
            continue;
        char gn[GC_TYPE_LEN + 16];
        GdAnim ga;
        snprintf(gn, sizeof gn, "pawn:%s", b->ghost[k].type);
        if (gd_pack_find_anim(pk, gn, &ga) < 0)
            continue;
        gd_pack_image_at(pk, ga.image, &im);
        int fw = ga.frame_w > 0 ? ga.frame_w : im.width, flip = 0;
        int rows = ga.height > 0 && im.height % ga.height == 0 ? ga.height : 1, rh = im.height / rows;
        int row = ga.row < rows ? ga.row : 0;
        for (int j = 0; j < b->nseen; j++)
            if (b->seen_id[j] == b->ghost[k].id)
                flip = b->seen_flip[j];
        int gx = ax + half_floor(ga.pos_x2), gy = ay + half_floor(ga.pos_y2);
        if (flip)
            gx = 2 * ax - gx - fw;
        Item it = { ITEM_IMAGE, { gx, gy, fw, rh }, ga.image, 0, row * rh, b->ghost[k].green == 1 ? 0 : b->ghost[k].green == 2 ? 6 /* 0.35 (lab 2026-12-26, g1_xm2) */ : 8, flip, 0 };
        if (b->ghost[k].green == 1)
            it.tint = 0x40FF5Cu; /* about (16, 81, 24) from the tank's olive */
        add(td, LAYER_SPRITE, it); /* between the back and the front of fire, smoke and trees (VM lab 2026-12-26) */
        if (b->ghost[k].green == 2 && t->terrain == TERRAIN_FOREST && b->front[0] >= 0)
            add_located(b, td, LAYER_SPRITE, b->front[0], ax, ay); /* the tree before it */
        td->sig = mix(mix(mix(td->sig, (uint32_t)ga.image + 0x6057u), (uint32_t)(gx * 8191 + gy)), (uint32_t)b->ghost[k].green);
    }
    for (int i = 0; i < st->pawn_count && part != PART_SINKS; i++) {
        if (!(here >> i & 1u) && b->time_ms >= b->emerge_until)
            continue;
        uint32_t acid_tint = 0;
        PrRect acid_body = { 0, 0, 0, 0 }; /* the picture of a unit with acid (its drops, below) */
        const GcPawn *p = &st->pawns[i];
        if (p->team == GC_TEAM_ENEMY && b->time_ms < b->emerge_until) { /* its strip alone, on the shade (the final cave's opening) */
            td->sig = mix(td->sig, p->pos.x == x && p->pos.y == y ? 0xE3E6u : 0);
            continue;
        }
        /* destroyed mechs and Corpse pawns stay on the board (core D8, D12),
           except over a chasm (D12: they fell in) */
        int wreck = (p->flags & (GC_PAWN_CORPSE | GC_PAWN_MECH)) && t->terrain != TERRAIN_HOLE;
        if (p->pos.x != x || p->pos.y != y || (((p->flags & GC_PAWN_DEAD) || p->health <= 0) && !wreck))
            continue;
        {
            int du = 0;
            drop_dy(b, p->id, &du);
            if (du < 0) /* its landing has not started: not on the board yet */
                continue;
        }
        char name[GC_TYPE_LEN + 16];
        int whole = p->health > 0 && (p->flags & (GC_PAWN_UNPOWERED | GC_PAWN_MECH)) != (GC_PAWN_UNPOWERED | GC_PAWN_MECH);
        /* a destroyed pawn left on the board: its broken image when the pack has one */
        if (!whole)
            snprintf(name, sizeof name, "pawn_broken:%s", p->type);
        /* a mech whose pilot left the lost timeline has no power: the broken picture too (game video 2026-12-22) */
        if (whole || gd_pack_find_anim(pk, name, NULL) < 0)
            snprintf(name, sizeof name, "pawn:%s", p->type);
        int broken = p->health <= 0 && name[4] == '_'; /* drawn half as bright (below) */
        if (p->health <= 0 && !broken) { /* a wreck without one (the Artillery Support): its death picture, at full brightness */
            char dname[GC_TYPE_LEN + 16];
            snprintf(dname, sizeof dname, "pawn_death:%s", p->type);
            if (gd_pack_find_anim(pk, dname, NULL) >= 0)
                snprintf(name, sizeof name, "%s", dname);
        }
        if (p->health > 0 && (p->flags & GC_PAWN_UNPOWERED)) { /* the satellite rocket before its launch turn */
            char oname[GC_TYPE_LEN + 16];
            snprintf(oname, sizeof oname, "pawn_off:%s", p->type);
            if (gd_pack_find_anim(pk, oname, NULL) >= 0)
                snprintf(name, sizeof name, "%s", oname);
        }
        /* in water (not flying): the unit's water image (Image + "w": half under water). Only a Massive unit
           stands there; another one is pushed in and keeps its own picture until the splash (VM lab "fall_water";
           the pack's one water picture of a Vek is its boss's) */
        int goes = 0; /* on its way there: its own picture (VM lab 2026-12-26, boss_water, mech_water) */
        for (int k = 0; k < b->nslide; k++)
            goes |= b->slide[k].id == p->id && (b->slide[k].dx || b->slide[k].dy);
        if (p->health > 0 && t->terrain == TERRAIN_WATER && (p->flags & (GC_PAWN_FLYING | GC_PAWN_MASSIVE)) == GC_PAWN_MASSIVE && !goes) {
            char wname[GC_TYPE_LEN + 16];
            snprintf(wname, sizeof wname, "pawn_water:%s", p->type);
            if (gd_pack_find_anim(pk, wname, NULL) >= 0)
                snprintf(name, sizeof name, "%s", wname);
        }
        if (broken && t->terrain == TERRAIN_WATER && !goes) { /* a wreck in water lies in it, a flyer's too (End Turn pictures 1696_000, 1701_001, 1507_001) */
            char wname[GC_TYPE_LEN + 16];
            snprintf(wname, sizeof wname, "pawn_wbroken:%s", p->type);
            if (gd_pack_find_anim(pk, wname, NULL) >= 0)
                snprintf(name, sizeof name, "%s", wname);
        }
        int ox = 0, oy = 0, trail_x = 0, trail_y = 0, see = 0;
        int bar_y = ay + PIP_DY; /* the health bar's top: from the sprite (below) */
        for (int k = 0; k < b->nslide; k++)
            if (b->slide[k].id == p->id) {
                ox = b->slide[k].dx;
                oy = b->slide[k].dy;
                trail_x = b->slide[k].tx;
                trail_y = b->slide[k].ty;
                see = b->slide[k].alpha;
            }
        for (int k = 0; k < b->nfxq && !see; k++) /* its armor stops a hit: half seen through at the middle */
            if (b->fxq[k].armor && b->fxq[k].x == x && b->fxq[k].y == y && armor_strength(b, &b->fxq[k]) > 1)
                see = 16 - armor_strength(b, &b->fxq[k]) / 2;
        {
            int du = 0, dh = drop_dy(b, p->id, &du);
            if (dh > 0) {
                oy -= dh;
                if (b->fx_ok[PR_FX_FALL]) { /* the shadow grows as it falls: frame by the progress */
                    const GdAnim *an = &b->fx[PR_FX_FALL];
                    GdImage sim;
                    gd_pack_image_at(b->pack, an->image, &sim);
                    int f = du * an->frames / 256;
                    if (f >= an->frames)
                        f = an->frames - 1;
                    add_image(td, LAYER_GROUND, b->pack, an->image, ax - an->frame_w / 2, ay + STEP_Y - sim.height / 2,
                              f * an->frame_w, 0, an->frame_w, sim.height);
                }
                td->sig = mix(td->sig, 0xD70Bu + (uint32_t)dh * 7u);
            }
        }
        GdAnim an;
        int frame = 0;
        if (board_anim(pk, name, &an) >= 0) {
            gd_pack_image_at(pk, an.image, &im);
            int fw = an.frame_w > 0 ? an.frame_w : im.width;
            int rows = an.height > 0 && im.height % an.height == 0 ? an.height : 1;
            int rh = im.height / rows, row = an.row < rows ? an.row : 0;
            /* the idle animation (the pawn's animation entry: NumFrames, Time;
               loops unless Loop is false) */
            int nf = an.frame_w > 0 ? im.width / an.frame_w : 1;
            /* a frozen unit stands still in its ice (tester 2026-11-29: "the Vek
               idle animation still plays while encased in ice"): frame 0 */
            if (nf > 1 && an.time_ms > 0 && !((p->flags & GC_PAWN_FROZEN) && p->health > 0)) {
                uint32_t k = b->time_ms / (uint32_t)an.time_ms;
                frame = an.loop == 0 ? (k >= (uint32_t)nf ? nf - 1 : (int)k) : (int)(k % (uint32_t)nf);
            }
            int flip = 0;
            for (int k = 0; k < b->nseen; k++)
                if (b->seen_id[k] == p->id)
                    flip = b->seen_flip[k];
            int ix = ax + ox + half_floor(an.pos_x2);
            bar_y = ay + PIP_DY + (p->flags & (GC_PAWN_FLYING | GC_PAWN_FROZEN) ? BY(5) : 0); /* in ice: VM lab 2026-12-26, a mech and a Scorpion */
            unit_bar_y = bar_y + oy;
            for (int c = PR_BOARD_TRAIL; c > 0 && (trail_x || trail_y); c--) { /* the copies behind a charge */
                int cx = flip ? 2 * (ax + ox) - ix - fw : ix;
                Item it = { ITEM_IMAGE, { cx + c * trail_x, ay + oy + c * trail_y + half_floor(an.pos_y2), fw, rh }, an.image, frame * fw, row * rh, 12, flip, 0 };
                add(td, LAYER_SPRITE, it);
                td->sig = mix(td->sig, 0x7A11u + (uint32_t)(it.r.x * 131 + it.r.y));
            }
            if (flip) { /* mirrored about the tile's centre line */
                ix = 2 * (ax + ox) - ix - fw;
                Item it = { ITEM_IMAGE, { ix, ay + oy + half_floor(an.pos_y2), fw, rh }, an.image, frame * fw, row * rh, 0, 1, 0 };
                add(td, LAYER_SPRITE, it);
                td->sig = mix(mix(mix(mix(td->sig, (uint32_t)an.image), (uint32_t)(frame * fw * 4099 + row * rh)),
                                  (uint32_t)(ix * 8191 + it.r.y)), 0xF11Fu);
            } else
                add_image(td, LAYER_SPRITE, pk, an.image, ix, ay + oy + half_floor(an.pos_y2), frame * fw, row * rh, fw, rh);
            /* a burning unit: orange, green x 0.5 and blue x 0 at the pulse's top
               (preview recording 2026-12-21, Science_FireBeam); with acid too
               the green pulse is multiplied in (below; VM lab 2026-12-26) */
            if ((p->flags & GC_PAWN_FIRE) && !(p->flags & GC_PAWN_FROZEN) && p->health > 0 && td->n > 0 &&
                td->it[td->n - 1].kind == ITEM_IMAGE) {
                uint32_t step = (b->time_ms - b->pulse_base) % PR_ACID_PULSE_MS * 16u / PR_ACID_PULSE_MS;
                if (step != 8)
                    td->it[td->n - 1].tint = pr_board_state_tint(1, 0, step);
                td->sig = mix(td->sig, 0xF12Eu + (step < 8 ? 8 - step : step - 8));
            }
            if ((broken || (p->health > 0 && (p->flags & GC_PAWN_UNPOWERED) && (p->flags & GC_PAWN_MECH))) && td->n > 0 && td->it[td->n - 1].kind == ITEM_IMAGE) {
                /* half as bright (0.49: three mechs, 2026-12-22; wrecks 0.43 to 0.53: rocket, earth mover, dam, trains, lab 2026-12-26) */
                td->it[td->n - 1].tint = 0x7F7F7Fu;
                td->sig = mix(td->sig, 0x0FFu);
            }
            if (see && td->n > 0 && td->it[td->n - 1].kind == ITEM_IMAGE) {
                td->it[td->n - 1].health = see;
                td->sig = mix(td->sig, 0x5EEu + (uint32_t)see);
            }
            /* a mech gained health: flat green, faded out, twice; the tile's
               outline rises 27 px with the first and comes back with the
               second (preview recording 2026-12-22, Science_TC_SwapOther_A
               and _AB: 1.5 s, 45 frames each) */
            int hk = tr_find(b, p->id);
            uint32_t ht = hk >= 0 && b->tr_heal_at[hk] ? b->time_ms - b->tr_heal_at[hk] : 2 * PR_HEAL_MS;
            if (ht < (hk >= 0 && (b->tr_boost[hk] == 2 || b->tr_glow[hk]) ? 1u : 2u) * PR_HEAL_MS && p->health > 0 && td->n > 0 && td->it[td->n - 1].kind == ITEM_IMAGE) {
                int second = ht >= PR_HEAL_MS, u = (int)ht - (second ? PR_HEAL_MS : 0);
                int al = u < PR_HEAL_FULL_MS ? 16 : u < PR_HEAL_END_MS ? 16 * (PR_HEAL_END_MS - u) / (PR_HEAL_END_MS - PR_HEAL_FULL_MS) : 0;
                int up = second ? 27 - u * 53 / 1300 : u > 68 ? (u - 68) * 51 / 1300 : 0;
                if (al > 0) {
                    Item g = td->it[td->n - 1];
                    uint32_t hc = b->tr_boost[hk] == 2 ? 0xF9BFu : b->tr_glow[hk] ? b->tr_glow[hk] : 0x37E6u; /* a boost: magenta */
                    g.tint = TINT_FLAT | hc;
                    g.health = al < 16 ? al : 0;
                    add(td, LAYER_SPRITE, g);
                    for (int q = 0; q < 2; q++) {
                        Item o = { ITEM_RHOMB, { ax - STEP_X, ay + 1 - (q ? BY(up) : 0) - 1, 2 * STEP_X, 2 * STEP_Y + 2 }, 0, 0, 0, al, 0, hc };
                        if (!q || up > 0)
                            add(td, LAYER_FX, o);
                    }
                }
                td->sig = mix(td->sig, 0x4EA1u + (uint32_t)(al * 64 + up));
            }
            /* a boosted unit: magenta, 0 to 13 fifteenths and back in the acid's
               period; its icon for a second (preview recording 2026-12-22,
               Passive_FireBoost); its badge: pr_board_unit_icon */
            /* under a Raging Psion the Vek pulse too, without a badge (VM lab 2026-12-26) */
            if ((p->boosted || gc_psion_bonus(st, GC_PSION_BOOST, p)) && p->health > 0 && td->n > 0 && td->it[td->n - 1].kind == ITEM_IMAGE) {
                uint32_t step = (b->time_ms - b->pulse_base) % PR_ACID_PULSE_MS * 16u / PR_ACID_PULSE_MS;
                int al = (int)(step < 8 ? step : 16 - step) * 13 / 8;
                Item g = td->it[td->n - 1];
                g.tint = TINT_FLAT | 0xD81Bu;
                g.health = al;
                if (al)
                    add(td, LAYER_SPRITE, g);
                td->sig = mix(td->sig, 0xB005u + (uint32_t)al);
                if (hk >= 0 && b->tr_boost[hk] == 2 && b->time_ms - b->tr_heal_at[hk] < PR_ACID_ICON_MS && b->boost_icon >= 0) {
                    GdImage cap;
                    gd_pack_image_at(pk, b->boost_icon, &cap);
                    add_image(td, LAYER_UI, pk, b->boost_icon, ax + ox - cap.width / 2, ay + oy + STEP_Y - cap.height / 2, 0, 0, cap.width, cap.height);
                    td->sig = mix(td->sig, 0xB1C0u);
                }
            }
            /* a unit with acid: drawn green (comparison video 0712_005 at
               93.9 s: acid Hornets and a Firefly bright green; tester
               2026-11-17: "the acid pool tiles are not having any effect").
               A pulse: at its top red x 0.20, blue x 0.22 (preview recording
               2026-12-21, Science_AcidShot). A wreck is not green (14 pictures
               of 7 mechs and of the broken dam, still audit 2026-12-27) */
            if ((p->flags & GC_PAWN_ACID) && p->health > 0 && td->n > 0 && td->it[td->n - 1].kind == ITEM_IMAGE) {
                int ta = tr_find(b, p->id);
                if (p->health > 0)
                    acid_body = td->it[td->n - 1].r;
                uint32_t el = b->time_ms - (ta >= 0 ? b->tr_acid_at[ta] : 0);
                uint32_t step = (b->time_ms - b->pulse_base) % PR_ACID_PULSE_MS * 16u / PR_ACID_PULSE_MS;
                uint32_t up = step < 8 ? step : 16 - step; /* 0 to 8 */
                if (up)
                    td->it[td->n - 1].tint = acid_tint = pr_board_state_tint((p->flags & GC_PAWN_FIRE) && !(p->flags & GC_PAWN_FROZEN), 1, step);
                td->sig = mix(td->sig, 0xAC1Du + up);
                if (ta >= 0 && b->tr_acid_at[ta] && el < PR_ACID_ICON_MS && b->icon_image[PR_ICON_ACID] >= 0) {
                    GdImage cap;
                    gd_pack_image_at(pk, b->icon_image[PR_ICON_ACID], &cap);
                    add_image(td, LAYER_UI, pk, b->icon_image[PR_ICON_ACID], ax + ox - cap.width / 2, ay + oy + STEP_Y - cap.height / 2, 0, 0,
                              cap.width, cap.height);
                }
            }
        }
        /* a mech with Vek Mites (PR_MITES_TINT): the pulse and the two mites */
        if (p->mites && p->health > 0 && td->n > 0 && td->it[td->n - 1].kind == ITEM_IMAGE) {
            uint32_t step = (b->time_ms - b->pulse_base) % PR_ACID_PULSE_MS * 16u / PR_ACID_PULSE_MS;
            uint32_t up = step < 8 ? step : 16 - step, r = mix((uint32_t)p->id * 2654435761u, 0x317Eu);
            PrRect body = td->it[td->n - 1].r;
            if (up)
                td->it[td->n - 1].tint = (255u - (255u - (PR_MITES_TINT >> 16)) * up / 8u) << 16 |
                                         (255u - (255u - (PR_MITES_TINT >> 8 & 255u)) * up / 8u) << 8 | (255u - (255u - (PR_MITES_TINT & 255u)) * up / 8u);
            td->sig = mix(td->sig, 0x317E0u + up);
            for (int k = 0; k < 2; k++, r = mix(r, 0x317Fu)) {
                const GdAnim *an = &b->fx[PR_FX_MITES0 + k];
                if (!b->fx_ok[PR_FX_MITES0 + k])
                    continue;
                GdImage mi;
                gd_pack_image_at(pk, an->image, &mi);
                int f = (int)(b->time_ms / (uint32_t)(an->time_ms > 0 ? an->time_ms : 220) % (uint32_t)an->frames);
                add_image(td, LAYER_SPRITE, pk, an->image, body.x + body.w / 2 + BX((int)(r % 13u) - 6) - an->frame_w / 2,
                          body.y + body.h / 2 + BY((int)(r / 13u % 8u)) - mi.height / 2, f * an->frame_w, 0, an->frame_w, mi.height);
                td->sig = mix(td->sig, 0x317F0u + (uint32_t)(f * 2 + k));
            }
        }
        /* a frozen unit: the game's ice block over it at its Location (images.lua;
           tester N8: a frozen Firefly showed nothing, so the hit that thawed it
           looked like a hit that did no damage) */
        int tk = tr_find(b, p->id);
        if ((p->flags & GC_PAWN_FROZEN) && p->health > 0 && (tk < 0 || b->time_ms >= b->tr_ice_at[tk]))
        {
            int n0 = td->n;
            add_located(b, td, LAYER_SPRITE, b->iceblock, ax + ox, ay + oy);
            if (acid_tint && td->n > n0) /* the ice pulses green too (VM lab 2026-12-26) */
                td->it[n0].tint = acid_tint;
        }
        /* a burning unit: the game's UnitFire0 behind it and UnitFire1 in
           front (engine-played: no script names them). Both over the unit's
           body, side by side, at a place of up to 5 x 3 px beside the middle
           that a unit keeps while it burns (preview recording 2026-12-21,
           Prime_Flamethrower and _A, Science_FireBeam: 6 burns) */
        if ((p->flags & GC_PAWN_FIRE) && p->health > 0 && !(p->flags & GC_PAWN_FROZEN)) {
            uint32_t r = mix((uint32_t)p->id * 2654435761u, b->fire_since[y * st->width + x]);
            int jx = (int)(r % 11u) - 5, jy = (int)(r / 11u % 7u) - 3;
            add_fx(b, td, LAYER_SPRITE, PR_FX_UNIT_FIRE0, ax + ox + BX(jx - 9), ay + oy + BY(6 + jy), 0);
            add_fx(b, td, LAYER_FX, PR_FX_UNIT_FIRE1, ax + ox + BX(jx), ay + oy + BY(6 - jy), 0);
            td->sig = mix(td->sig, 0xF1E0u + (b->time_ms / 200u));
        }
        /* a unit with acid: two green drops run over it, each at a place that
           the unit keeps: up to 6 px beside the middle of its picture, 2 above
           to 17 below (VM lab 2026-12-26 and the preview Science_AcidShot: 5
           units; the chance places: CLOSE MODEL), none in ice; over the
           flames; they start with the acid */
        if (acid_body.w > 0 && !(p->flags & GC_PAWN_FROZEN)) {
            uint32_t since = tk >= 0 ? b->tr_acid_at[tk] : 0, r = mix(mix((uint32_t)p->id * 2654435761u, 0xD209u), since);
            for (int k = 0; k < 2; k++, r = mix(r, 0xD20Bu)) {
                const GdAnim *an = &b->fx[PR_FX_DROP0 + k];
                if (!b->fx_ok[PR_FX_DROP0 + k])
                    continue;
                GdImage di;
                gd_pack_image_at(pk, an->image, &di);
                int f = (int)((b->time_ms - since) / (uint32_t)(an->time_ms > 0 ? an->time_ms : 200) % (uint32_t)an->frames);
                add_image(td, LAYER_FX, pk, an->image, acid_body.x + acid_body.w / 2 + BX((int)(r % 13u) - 6) - an->frame_w / 2,
                          acid_body.y + acid_body.h / 2 + BY((int)(r / 13u % 20u) - 2) - di.height / 2, f * an->frame_w, 0, an->frame_w, di.height);
                td->sig = mix(td->sig, 0xD20B0u + (uint32_t)(f * 2 + k));
            }
        }
        if ((p->flags & GC_PAWN_SHIELD) && p->health > 0 && tk >= 0 && b->time_ms < b->tr_shield_at[tk]) {
            /* its turn-on strip is playing */
        } else if ((p->flags & GC_PAWN_SHIELD) && p->health > 0) { /* a shielded unit: the small dome, the large one for the scripts' LargeShield types */
            int k = b->large_shield && b->large_shield(p->type) ? 0 : 2;
            add_located(b, td, LAYER_GROUND, b->shield[k], ax + ox, ay + oy);
            add_located(b, td, LAYER_FX, b->shield[k + 1], ax + ox, ay + oy);
        }
        /* a unit in a forest or on sand: the tile's front over its feet and
           the terrain's icon (still audit 2026-12-22) */
        if (p->health > 0 && !ox && !oy && (t->terrain == TERRAIN_FOREST || t->terrain == TERRAIN_SAND)) {
            int sand = t->terrain == TERRAIN_SAND;
            add_located(b, td, LAYER_SPRITE, b->front[sand ? 1 + ((x + y) & 1) : 0], ax, ay);
            if (!b->no_shade && !(t->flags & GC_TILE_FIRE) && b->ground_icon[sand] >= 0 && !has_skull(b, y * st->width + x, st->width)) { /* 5 px lower under a flyer and a frozen unit, as the health bar (still audit 2026-12-27: 108 tiles) */
                gd_pack_image_at(pk, b->ground_icon[sand], &im);
                add_image(td, LAYER_FX, pk, b->ground_icon[sand], ax - im.width / 2,
                          ay + (p->flags & (GC_PAWN_FLYING | GC_PAWN_FROZEN) ? BY(30) : BY(25)) - im.height / 2, 0, 0, im.width, im.height);
            }
        }
        /* a mech that can still act in the player turn: the game's yellow
           chevron over it (game pictures 2026-11-11; no image in the game's
           files: our 11 x 8 drawing, ITEM_CHEVRON) */
        /* tester N7 (2026-11-26: "hard to see that the Terraformer and other
           mission units can attack"): the units the player controls get it
           too (pr_play.c controllable(): the player's team, not neutral, not
           unpowered). Ours: the game's picture for those units not checked */
        int ctl = (p->flags & GC_PAWN_MECH) ||
                  (p->team == GC_TEAM_PLAYER && !(p->flags & (GC_PAWN_NEUTRAL | GC_PAWN_UNPOWERED | GC_PAWN_ENEMY_ACTIVE)));
        if (!b->no_chevrons && ctl && (p->flags & GC_PAWN_ACTIVE) && p->health > 0 && st->team == GC_TEAM_PLAYER && st->turn > 0) {
            /* just over the health bar (tester 2026-11-28: "too high, maybe too
               thin"; VM picture 2026-11-28 23:59: the game's V sits about 2
               pixels over the bar, 13 x 9 with a 2-pixel stroke) */
            int gone = (p->flags & (GC_PAWN_FROZEN | GC_PAWN_ATTACKED)) || gc_webbed(st, p); /* held, or its bonus action: the V alone too (VM lab 2026-12-26) */
            for (int k = 0; k < b->nmoved; k++)
                gone |= b->moved_id[k] == p->id;
            Item ch = { ITEM_CHEVRON, { ax + ox - 6 - CHEV_GLOW, bar_y + oy - 9 - 2 - 2 - CHEV_GLOW, 12 + 2 * CHEV_GLOW, 11 + 2 * CHEV_GLOW }, 0, 0, 0, gone, 0, 0 };
            add(td, LAYER_UI, ch);
            td->sig = mix(td->sig, 0xC4E7u + (uint32_t)gone);
        }
        /* the most health seen for the pawn: damage leaves empty pips (tester
           2026-11-11: max_health 0 = unknown made damage remove pips) */
        int seen = 0;
        for (int k = 0; k < b->nseen; k++)
            if (b->seen_id[k] == p->id)
                seen = b->seen_hp[k];
        int max = p->max_health > p->health ? p->max_health : p->health, bar = b->npips < 0;
        if (seen > max)
            max = seen;
        for (int k = 0; k < b->npips; k++)
            bar |= b->pips[k] == p->id;
        int before = 0, lit_hp = p->health > 0 ? p->health : 0; /* the attack's blinking part: health to before */
        for (int k = 0; k < b->nhp; k++)
            if (b->hp_ids[k] == p->id) {
                if (b->hp_after[k] >= 0)
                    lit_hp = b->hp_after[k];
                if (b->hp_before[k] > lit_hp)
                    before = b->hp_before[k];
            }
        /* a repair's filling bar (pr_board_set_hp_fill) */
        int filling = 0, gold = 0; /* gold: the first yellow pip + 1 */
        if (b->fill.id == p->id && b->fill.id >= 0 && b->fill.to > b->fill.from) {
            uint32_t el = b->time_ms - b->fill.start;
            int n = b->fill.to - b->fill.from;
            if (el < (uint32_t)(n * PR_HP_FILL_MS + PR_HP_FILL_HOLD_MS)) {
                int k = 1 + (int)(el / PR_HP_FILL_MS); /* the first pip at the press */
                lit_hp = b->fill.from + (k < n ? k : n);
                before = 0;
                filling = 1;
                bar = 1;
                if (b->fill.to > max)
                    max = b->fill.to;
                gold = el < b->fill.gold ? b->fill.from + 1 : 0;
                td->sig = mix(td->sig, 0xF111u + (uint32_t)(lit_hp * 32 + gold));
            }
        }
        if (!filling && !before && tk >= 0 && b->tr_gain_at[tk] && b->time_ms - b->tr_gain_at[tk] < PR_GAIN_PIP_MS && p->health > b->tr_gain[tk]) {
            gold = b->tr_gain[tk] + 1;
            td->sig = mix(td->sig, 0xF112u + (uint32_t)gold);
        }
        if (before) {
            bar = 1;
            if (before > max)
                max = before;
        }
        /* a bar that lost health stays for 750 ms (24 hits in the preview
           recording 2026-12-21: 675 to 858 ms, mean 763) */
        for (int k = 0; k < b->ntr; k++)
            bar |= b->tr_id[k] == p->id && b->tr_lost[k] > p->health && (p->health > 0 || wreck) && (b->steady || b->time_ms - b->tr_lost_at[k] < PR_HP_SHOW_MS);
        bar |= b->order_on;
        /* the Unit Order overlay: the place of a queued attack in the attack
           order (queue_seq order, as the core runs them) */
        int order = 0;
        if (b->order_on && (p->flags & GC_PAWN_QUEUED) && p->health > 0) {
            order = b->order_on; /* the first enemy action's number (after fire, environment) */
            for (int k = 0; k < st->pawn_count; k++) {
                const GcPawn *o = &st->pawns[k];
                order += (o->flags & GC_PAWN_QUEUED) && o->health > 0 &&
                         (o->queue_seq < p->queue_seq || (o->queue_seq == p->queue_seq && o->id < p->id));
            }
        }
        if (max > 0 && bar) {
            int pw = pip_w(max);
            int w = max * (pw + PIP_GAP) - PIP_GAP + 4;
            /* the part an attack will take: 16 steps of the pulse; the part
               just lost: red (32), then darker (33 to 47) */
            int blink_on = 0;
            if (before && b->steady) {
                gold = lit_hp + 1;
                lit_hp = before;
                filling = 1;
                before = 0;
            } else if (before) {
                int t = (int)(b->time_ms % PR_HP_BLINK_MS) * 32 / PR_HP_BLINK_MS;
                blink_on = 1 + (t < 16 ? t : 31 - t);
            } else if (tk >= 0 && b->tr_lost[tk] > p->health && p->health >= 0) {
                uint32_t el = b->time_ms - b->tr_lost_at[tk];
                if (el < PR_HP_LOST_MS + PR_HP_LOST_FADE_MS) {
                    before = b->tr_lost[tk];
                    lit_hp = p->health;
                    blink_on = 32 + (el < PR_HP_LOST_MS ? 0 : (int)((el - PR_HP_LOST_MS) * 15 / PR_HP_LOST_FADE_MS));
                }
            }
            int ar = pr_armored(st, p) ? 2 : 0; /* two more borders (ITEM_PIPS) */
            Item it = { ITEM_PIPS, { ax + ox - w / 2 - ar, bar_y + oy - ar, w + 2 * ar, PIP_H + 4 + 2 * ar }, pw, before, blink_on,
                        before || filling ? lit_hp : p->health > 0 ? p->health : 0, max, (uint32_t)gold | (ar ? PIPS_ARMOR : 0) };
            add(td, LAYER_UI, it);
            td->sig = mix(td->sig, 0xB100u + (uint32_t)before * 2u + (uint32_t)blink_on);
            td->sig = mix(td->sig, it.tint); /* armor comes and goes with its psion */
            if (p->mites && p->health > 0) /* the mite's icon comes with the bar (video 2026-12-23 11:42) */
                add_located(b, td, LAYER_UI, b->mites_icon, ax + ox, ay + oy);
        }
        if (b->radio_id >= 0 && b->radio_id == p->id)
            add_fx(b, td, LAYER_UI, PR_FX_RADIO, ax + ox, ay + oy, 0);
        for (int k = 0, at = 0; k < b->nunit_icon; k++)
            if (b->unit_icon[k].id == p->id && (!b->unit_icon[k].with_bar || (max > 0 && bar))) { /* each badge 7 px right of and below the one before (VM video 2026-12-23 10:06:14) */
                if (b->unit_icon[k].image != PR_UNIT_ICON_GAP)
                    add_located(b, td, LAYER_UI, b->unit_icon[k].image, ax + ox + BX(7 * at), ay + oy + BY(7 * at) - (p->flags & GC_PAWN_FLYING ? 0 : BY(5))); /* still audit: 27 walking, 9 flying */
                at++;
            }
        if (order && b->label_font) {
            const PrFont *lf = (const PrFont *)b->label_font;
            char num[12];
            snprintf(num, sizeof num, "%d", order);
            int w = pr_font_width(lf, num) + 6, hh = lf->height + 2;
            /* tester N9 (2026-11-23): a long health bar hid the number: the
               label goes left of the bar's left edge when they would meet,
               and is drawn after the bar */
            int cx = ax + ox - 14;
            if (max > 0 && bar) {
                int pw = pip_w(max);
                int left = ax + ox - (max * (pw + PIP_GAP) - PIP_GAP + 4) / 2;
                int ly = ay - 8 - hh / 2;
                if (cx + w / 2 + 1 > left && ly < bar_y + PIP_H + 4 && ly + hh > bar_y)
                    cx = left - 1 - w / 2;
            }
            Item on = { ITEM_LABEL, { cx - w / 2, ay + oy - 8 - hh / 2, w, hh }, 2, order, 0, 0, 0, 0 };
            add(td, LAYER_UI, on);
            td->sig = mix(td->sig, 0x0D00u + (uint32_t)order);
        }
        td->sig = mix(mix(mix(mix(td->sig, (uint32_t)p->id), (uint32_t)p->health * 64u + (uint32_t)max + (uint32_t)bar * 4096u +
                                              (p->flags & GC_PAWN_SHIELD ? 8192u : 0u)),
                          (uint32_t)p->team),
                      (uint32_t)frame * 0x10000u + (uint32_t)(ox & 0xFF) * 0x100u + (uint32_t)(oy & 0xFF));
    }
    /* the aiming arc, drawn with its target tile while it lasts (game
       picture 0596_082: yellow dots from an Alpha Scarab to its target) */
    for (int k = -1; b->arc_until && b->time_ms < b->arc_until && k < b->narc2; k++) {
        int fx = k < 0 ? b->arc_fx : b->arc2[k][0], fy = k < 0 ? b->arc_fy : b->arc2[k][1];
        if ((k < 0 ? b->arc_tx : b->arc2[k][2]) != x || (k < 0 ? b->arc_ty : b->arc2[k][3]) != y)
            continue;
        int sx = b->origin_x + STEP_X * (fx - fy), sy = b->origin_y + STEP_Y * (fx + fy) + STEP_Y;
        int ex = ax, ey = ay + STEP_Y;
        int dist = abs(x - fx) + abs(y - fy), hgt = pr_board_arc_height(dist);
        int x0 = (sx < ex ? sx : ex) - ARC_DOT - 1, y0 = (sy < ey ? sy : ey) - hgt - BY(10) - ARC_DOT - 1;
        Item arc = { ITEM_ARC, { x0, y0, abs(ex - sx) + 2 * ARC_DOT + 3, (sy > ey ? sy : ey) - y0 + ARC_DOT + 1 }, hgt, sx - x0, sy - y0, ex - x0,
                     ey - y0, b->arc_tint };
        add(td, LAYER_FX, arc); /* under the health bars and numbers (preview recordings) */
        td->sig = mix(td->sig, 0xA4Cu + (uint32_t)fx * 17u + (uint32_t)fy + (uint32_t)b->arc_tint * 3u);
    }
    /* queued artillery: a pink (yellow when looked at) dotted arc ending here */
    for (int k = 0; k < b->nqarc; k++) {
        if (b->qarc[k][4] & PR_QARC_CHARGE) {
            /* the move path's pieces in the queued red at half strength, under
               the units; no piece on the attacker's tile. The places: 13
               pieces in 6 pictures; the head up: CLOSE MODEL */
            int fx = b->qarc[k][0], fy = b->qarc[k][1], tx = b->qarc[k][2], ty = b->qarc[k][3];
            int dx = (tx > fx) - (tx < fx), dy = (ty > fy) - (ty < fy);
            int on = dx ? y == fy && (x - fx) * dx > 0 && (tx - x) * dx >= 0 : x == fx && (y - fy) * dy > 0 && (ty - y) * dy >= 0;
            if (!on)
                continue;
            int d = dx > 0 ? 1 : dx < 0 ? 3 : dy > 0 ? 2 : 0, head = x == tx && y == ty;
            int im_id = b->icon_image[head ? PR_ICON_MOVE_HEAD + d : dx ? PR_ICON_MOVE_LR : PR_ICON_MOVE_DU];
            if (im_id < 0)
                continue;
            GdImage pim;
            gd_pack_image_at(pk, im_id, &pim);
            int far = dx < 0 || (dx > 0 && !head);
            /* the train's: the green move arrow, 3/4 strength, full while the
               train is shown (VM video 2026-12-23 12:10:54) */
            int own = b->qarc[k][4] & PR_QARC_OWN, hl = b->qarc[k][4] & PR_QARC_HL;
            uint32_t tint = own ? 0x32FF32u : hl ? 0xFFFF31u : b->qarc[k][4] & PR_QARC_EMPTY ? 0x7B827Bu : PR_TINT_QUEUED;
            Item it = { ITEM_IMAGE, { ax + BX(far ? -26 : -27), ay + (far ? 0 : head && dy > 0 ? -2 : -1), pim.width, pim.height }, im_id, 0, 0, !own ? 8 : hl ? 0 : 12, 0, tint };
            add(td, LAYER_GROUND, it);
            td->sig = mix(td->sig, 0xC4A0u + (uint32_t)d + (uint32_t)head * 4u + tint + (uint32_t)it.health * 64u);
            continue;
        }
        if (b->qarc[k][4] & PR_QARC_PUSH) {
            /* 3/4 strength at its Location on a unit; in the tile's middle,
               with the pale box at half strength, where nothing can move
               (3 pictures, every outline pixel; the other directions there: the same shift) */
            int d = b->qarc[k][4] >> 4 & 3, unit = b->qarc[k][4] & PR_QARC_UNIT, box = b->icon_image[PR_ICON_BOX_OFF];
            if (b->qarc[k][0] != x || b->qarc[k][1] != y || b->icon_image[PR_ICON_PUSH_OFF + d] < 0)
                continue;
            GdImage pim;
            if (box >= 0) { /* under a unit too (Bouncer, Moth: End Turn pictures 2026-12-27) */
                gd_pack_image_at(pk, box, &pim);
                Item it = { ITEM_IMAGE, { ax - pim.width / 2, ay + tile_low(t), pim.width, pim.height }, box, 0, 0, t->terrain == TERRAIN_MOUNTAIN ? 8 : 5, 0,
                            t->terrain == TERRAIN_MOUNTAIN ? 0x949088u : 0x87937Eu }; /* strength 0.3: fit over 86000 pixels, 2026-12-27 */
                int layer = t->terrain == TERRAIN_MOUNTAIN ? LAYER_FX : tile_low(t) ? LAYER_FLOOR : LAYER_GROUND; /* lower tiles: the next ones hide its sides */
                add(td, layer, it);
                if (b->danger[y * st->width + x] && b->fx_ok[PR_FX_QUEUED] && t->terrain != TERRAIN_MOUNTAIN) /* the stripes lie over the box */
                    add_fx_tint(b, td, layer, PR_FX_QUEUED, ax, ay + tile_low(t), 0, stripe_tint(b, st, x, y));
            }
            gd_pack_image_at(pk, b->icon_image[PR_ICON_PUSH_OFF + d], &pim);
            int head = 0; /* the pale arrow lies over the red heads: then drawn after them, below */
            for (int j = 0; j < PR_ICON_SLOTS; j++) {
                int ic = b->icons[y * st->width + x][j] & ~PR_ICON_HIGHLIGHT;
                head |= ic >= PR_ICON_QARROW && ic < PR_ICON_QARROW + 4;
            }
            if (head)
                continue;
            int mx = unit ? 0 : d == 0 || d == 1 ? -20 : 20, my = unit ? 0 : d == 0 || d == 3 ? 15 : -15;
            Item it = { ITEM_IMAGE, { ax + pim.loc_x + BX(mx), ay + pim.loc_y - 1 + BY(my), pim.width, pim.height }, b->icon_image[PR_ICON_PUSH_OFF + d], 0, 0, 12, 0, 0 };
            add(td, LAYER_FX, it);
            td->sig = mix(td->sig, 0x9A1Eu + (uint32_t)(uint8_t)b->qarc[k][4]);
            continue;
        }
        {
            int ddx = b->qarc[k][2] - b->qarc[k][0], ddy = b->qarc[k][3] - b->qarc[k][1], hl = b->qarc[k][4] & PR_QARC_HL;
            int d = ddx > 0 ? 1 : ddx < 0 ? 3 : ddy > 0 ? 2 : 0, end = b->qarc[k][2] == x && b->qarc[k][3] == y;
            int li = b->lob_icon[end][d];
            if (li >= 0 && (end || (b->qarc[k][0] == x && b->qarc[k][1] == y))) { /* 39 attackers, every pixel */
                GdImage pim;
                gd_pack_image_at(pk, li, &pim);
                uint32_t tint = hl && !(b->qarc[k][4] & PR_QARC_TELE) ? 0xFFFF31u : tile_struck(st, b->qarc[k][2], b->qarc[k][3]) ? PR_TINT_QUEUED_HIT : PR_TINT_QUEUED;
                add_image_tint(td, LAYER_FX, li, ax + pim.loc_x, ay + pim.loc_y - 1, 0, 0, pim.width, pim.height, tint);
            }
            if (li >= 0 && !hl)
                continue;
        }
        if (b->qarc[k][2] != x || b->qarc[k][3] != y)
            continue;
        int fx = b->qarc[k][0], fy = b->qarc[k][1];
        int sx = b->origin_x + STEP_X * (fx - fy), sy = b->origin_y + STEP_Y * (fx + fy) + STEP_Y;
        int ex = ax, ey = ay + STEP_Y;
        int dist = abs(x - fx) + abs(y - fy), hgt = pr_board_arc_height(dist);
        int x0 = (sx < ex ? sx : ex) - ARC_DOT - 1, y0 = (sy < ey ? sy : ey) - hgt - BY(10) - ARC_DOT - 1;
        Item arc = { ITEM_ARC, { x0, y0, abs(ex - sx) + 2 * ARC_DOT + 3, (sy > ey ? sy : ey) - y0 + ARC_DOT + 1 }, hgt, sx - x0, sy - y0, ex - x0,
                     ey - y0, b->qarc[k][4] & PR_QARC_HL ? 0xFFE6u : 0xF411u };
        add(td, LAYER_UI, arc);
        td->sig = mix(td->sig, 0xA4D0u + (uint32_t)fx * 17u + (uint32_t)fy + (uint32_t)b->qarc[k][4] * 7u);
    }
    /* the floating label over its tile, while it lasts */
    if (b->label_font && b->label[0] && b->label_x == x && b->label_y == y && b->time_ms < b->label_until) {
        int w = pr_font_width((const PrFont *)b->label_font, b->label) + 6, hh = ((const PrFont *)b->label_font)->height + 2;
        int by = b->label_white == 3 ? unit_bar_y : ay - 30; /* the bubble's bottom; the label above it (style 3: on the bar) */
        if (b->bubble_font && b->bubble[0][0]) {
            const PrFont *bf = (const PrFont *)b->bubble_font;
            int l2 = b->bubble[1][0] != '\0', bw = pr_font_width(bf, b->bubble[0]);
            if (l2 && pr_font_width(bf, b->bubble[1]) > bw)
                bw = pr_font_width(bf, b->bubble[1]);
            int bh = (bf->height - 2) * (1 + l2) + 4;
            Item bb = { ITEM_LABEL, { ax - (bw + 8) / 2, by - bh, bw + 8, bh }, 1, 0, 0, 0, 0, 0 };
            add(td, LAYER_UI, bb);
            by -= bh + 2;
        }
        /* the text over a line with a tail down to the unit (preview recording
           2026-12-21, Support_Confuse: from the tile's top corner the tail
           ends 5 right, 8 up, bends 12 right, 15 up; the text's feet 18 up).
           At the screen's right edge the text moves left: ours */
        Item lb = { ITEM_LABEL, { ax - w / 2, by - hh, w, hh }, 0, 0, 0, 0, 0, 0 };
        if (b->label_white != 3) {
            const PrFont *lf = (const PrFont *)b->label_font;
            int ex = ax + BX(5), ey = by + 30 - BY(8), bx2 = ax + BX(12), ly = by + 30 - BY(15), tx = bx2 + 2, tw = w - 6;
            if (tx + tw + LABEL_GLOW + 1 > 640)
                tx = 640 - tw - LABEL_GLOW - 1;
            int top = ly - 3 - (lf->ascent - lf->cap_top), x0 = (tx - 1 < ex ? tx - 1 : ex) - LABEL_GLOW, x1 = tx + tw + LABEL_GLOW + 1;
            if (x1 <= bx2)
                x1 = bx2 + 1;
            lb.r = (PrRect){ x0, top - LABEL_GLOW, x1 - x0, ey + LABEL_GLOW + 1 - (top - LABEL_GLOW) };
            lb.src_x = ex - x0;
            lb.src_y = ey - lb.r.y;
            lb.health = tx - x0;
            lb.max_health = ly - lb.r.y;
            lb.tint = (uint32_t)(bx2 - x0);
        }
        add(td, LAYER_UI, lb);
        td->sig = mix(td->sig, 0x1AB3u + (uint32_t)b->label_white);
    }
    for (int k = 0; b->label_font && k < (int)(sizeof b->alert / sizeof b->alert[0]); k++)
        if (b->alert[k].text[0] && b->alert[k].x == x && b->alert[k].y == y && b->time_ms >= b->alert[k].from && b->time_ms < b->alert[k].until)
            add_alert(b, td, k, ax, ay);
    if (b->snow_until && b->time_ms < b->snow_until + PR_BOARD_SNOW_OUT_MS && x >= b->snow_x && y >= b->snow_y &&
        x < b->snow_x + b->snow_w && y < b->snow_y + b->snow_h) {
        int age = (int)(b->time_ms - b->snow_start) / 40; /* 25 pictures a second */
        int al = b->time_ms < b->snow_until ? 4 + age * 12 / 38 : 15 - (int)((b->time_ms - b->snow_until) * 15u / PR_BOARD_SNOW_OUT_MS);
        Item it = { ITEM_FLAKES, { ax - STEP_X, ay - STEP_Y, 2 * STEP_X, STEP_Y }, y * st->width + x, age, 0, al > 15 ? 15 : al < 1 ? 1 : al, 0, 0 };
        add(td, LAYER_UI, it);
        td->sig = mix(td->sig, 0x5F0Bu + (uint32_t)age);
    }
    for (int k = 0; k < PR_BOARD_RAINS; k++)
        if (b->rain[k].until && b->time_ms < b->rain[k].until + PR_BOARD_RAIN_OUT_MS && x >= b->rain[k].x && y >= b->rain[k].y &&
            x < b->rain[k].x + b->rain[k].w && y < b->rain[k].y + b->rain[k].h) {
            int age = (int)(b->time_ms - b->rain[k].start);
            Item it = { ITEM_RAIN, { ax - STEP_X, ay - PR_BOARD_RAIN_H - 9, 2 * STEP_X, PR_BOARD_RAIN_H + 9 + 2 * STEP_Y },
                        y * st->width + x + k * GC_BOARD_MAX * GC_BOARD_MAX, age, (int)(b->rain[k].until - b->rain[k].start), 0, 0, 0 };
            add(td, LAYER_UI, it);
            td->sig = mix(td->sig, 0x5A1Fu + (uint32_t)age);
        }
    if (t->terrain != TERRAIN_BUILDING && fire)
        add_fx(b, td, LAYER_SPRITE, PR_FX_FIRE_FRONT, ax, ay, b->fire_since[y * st->width + x]);
    if (smoke && b->time_ms >= b->smoke_at[y * st->width + x])
        add_fx(b, td, LAYER_SPRITE, st->smoke_damage > 0 && b->fx_ok[PR_FX_STORM_FRONT] ? PR_FX_STORM_FRONT : PR_FX_SMOKE_FRONT, ax, ay, 0);
    /* a frozen building: the game's ice block over it, as a frozen unit's
       (tester 2026-12-03: "buildings aren't freezing"; the core froze them,
       rule D6b, but the board drew nothing) */
    /* and over a mountain (rule Z9; preview recording 2026-12-21, Science_FreezeBeam) */
    /* the ice is over the smoke in it (still audit 2026-12-22) */
    if ((t->terrain == TERRAIN_BUILDING || t->terrain == TERRAIN_MOUNTAIN) && t->health > 0 && (t->flags & GC_TILE_FROZEN) &&
        b->iceblock >= 0 && b->time_ms >= b->ice_at[y * st->width + x]) {
        add_located(b, td, LAYER_SPRITE, b->iceblock, ax, ay);
        td->sig = mix(td->sig, 0x1CEu);
    }
    /* a web on this tile: the game's own images at their Locations (the engine
       draws them, no script names them): hold_back behind the unit, hold_front
       over it, the strands hold_0..3 toward the webber. They stand when their
       strips have ended (web_track) */
    for (int k = 0; k < (b->preview ? st->pawn_count : b->ntr); k++) {
        const GcPawn *p = b->preview ? &st->pawns[k] : NULL;
        int web = p ? (p->health > 0 && p->pos.x == x && p->pos.y == y ? web_side(st, p) : 0)
                    : b->tr_web_x[k] == x && b->tr_web_y[k] == y ? b->tr_web[k] : 0;
        if (!web)
            continue;
        if (p || b->time_ms >= b->tr_strand_at[k])
            add_located(b, td, LAYER_GROUND, b->hold[1 + web], ax, ay);
        if (p || b->time_ms >= b->tr_cocoon_at[k]) {
            add_located(b, td, LAYER_GROUND, b->hold[0], ax, ay);
            add_located(b, td, LAYER_FX, b->hold[1], ax, ay);
        }
        td->sig = mix(td->sig, 0x3EBu + (uint32_t)web * 977u);
    }
    for (int k = 0; k < b->nfxq; k++) {
        const PrBoardFx *e = &b->fxq[k];
        if (e->x != x || e->y != y || (part != PART_ALL && (part == PART_SINKS) != (e->kind == 6)))
            continue;
        int ax0 = ax, ay0 = ay, sx = 0, sy = 0; /* the strip's place: on its sliding unit */
        for (int j = 0; e->follows && j < b->nslide; j++)
            if (b->slide[j].id == e->unit) {
                sx = b->slide[j].dx;
                sy = b->slide[j].dy;
            }
        if (sx || sy)
            td->sig = mix(td->sig, 0xF011u + (uint32_t)(sx * 8191 + sy));
        int ax = ax0 + sx, ay = ay0 + sy;
        if (e->kind == 4) { /* a shell's shadow: round, 6 px, on the straight ground line */
            const GdAnim *sh = &b->fx[PR_FX_FALL];
            if (e->alpha && b->fx_ok[PR_FX_FALL]) { /* a dropped object's: picture alpha - 1 of Shadow_Falling */
                gd_pack_image_at(pk, sh->image, &im);
                int f = e->alpha <= sh->frames ? e->alpha - 1 : sh->frames - 1;
                add_image(td, LAYER_GROUND, pk, sh->image, ax - sh->frame_w / 2, ay + STEP_Y - im.height / 2, f * sh->frame_w, 0, sh->frame_w, im.height);
                continue;
            }
            Item it = { ITEM_SHADOW, { ax + e->dx - 3, ay + STEP_Y + e->dy - 4, 6, 6 }, 0, 0, 0, 0, 0, 0 };
            add(td, LAYER_GROUND, it);
            td->sig = mix(td->sig, 0x5BADu + (uint32_t)(e->dx * 8191 + e->dy));
            continue;
        }
        gd_pack_image_at(pk, e->image, &im);
        if (e->kind == 6 && e->ice == 2) { /* a flyer goes up and away */
            uint32_t t = b->time_ms - e->start;
            if (part == PART_SINKS || b->time_ms < e->start || t >= PR_BOARD_UP_MS)
                continue;
            int up = (int)(t * PR_BOARD_UP_PX_S / 1000u), rows = e->an.height > 0 && im.height % e->an.height == 0 ? e->an.height : 1, rh = im.height / rows;
            int f = e->an.frames > 0 && e->an.time_ms > 0 ? (int)(t / (uint32_t)e->an.time_ms % (uint32_t)e->an.frames) : 0;
            add_image(td, LAYER_UI, pk, e->image, ax + half_floor(e->an.pos_x2), ay + half_floor(e->an.pos_y2) - up, f * e->an.frame_w,
                      (e->an.row < rows ? e->an.row : 0) * rh, e->an.frame_w, rh);
            td->sig = mix(td->sig, 0xF1E5u + (uint32_t)up);
            continue;
        }
        if (e->kind == 6) { /* a unit falling into a chasm: its first picture, faster and faster down */
            if (part == PART_SINKS) { /* it goes down with its tile */
                int rows = e->an.height > 0 && im.height % e->an.height == 0 ? e->an.height : 1, rh = im.height / rows;
                add_image(td, LAYER_SPRITE, pk, e->image, ax + half_floor(e->an.pos_x2), ay + half_floor(e->an.pos_y2), 0,
                          (e->an.row < rows ? e->an.row : 0) * rh, e->an.frame_w, rh);
                if (e->ice)
                    add_located(b, td, LAYER_SPRITE, b->iceblock, ax, ay);
                continue;
            }
            if (b->time_ms < e->start || b->time_ms >= e->start + PR_BOARD_FALL_MS)
                continue;
            int u = (int)((b->time_ms - e->start) * 256u / PR_BOARD_FALL_MS);
            int dy = BY(PR_BOARD_FALL_H) * u * u / (256 * 256);
            int rows = e->an.height > 0 && im.height % e->an.height == 0 ? e->an.height : 1;
            int rh = im.height / rows, row = e->an.row < rows ? e->an.row : 0;
            /* cut at the chasm's opening (tester 2026-11-28: "the falling
               animation in front of a part of a tile that should have been
               obscuring it"): nothing below the opening's lower corner, so the
               unit sinks behind the chasm's front rim. The rim's two edges cut
               it (VM lab 2026-12-26: ice_chasm, dead_chasm) */
            int n0 = td->n;
            add_image(td, LAYER_SPRITE, pk, e->image, ax + half_floor(e->an.pos_x2), ay + half_floor(e->an.pos_y2) + dy, e->first * e->an.frame_w, row * rh,
                      e->an.frame_w, rh);
            if (e->ice && b->iceblock >= 0) {
                GdImage ib;
                gd_pack_image_at(pk, b->iceblock, &ib);
                int has = (ib.flags & GD_IMAGE_HAS_LOCATION) != 0;
                add_image(td, LAYER_SPRITE, pk, b->iceblock, ax + (has ? ib.loc_x : -ib.width / 2), ay + (has ? ib.loc_y : STEP_Y - ib.height / 2) + dy, 0, 0,
                          ib.width, ib.height);
            }
            for (int q = n0; q < td->n; q++) {
                td->it[q].kind = ITEM_PIT;
                td->it[q].health = ax;
                td->it[q].max_health = ay + 1 + 2 * STEP_Y;
            }
            td->sig = mix(td->sig, 0xFA11u + (uint32_t)dy);
            continue;
        }
        if (e->armor) {
            int al = armor_strength(b, e);
            if (al < 1)
                continue;
            int ix = ax - im.width / 2, iy = ay + STEP_Y - BY(4) - im.height / 2;
            Item halo = { ITEM_HALO, { ix - 1, iy - 1, im.width + 2, im.height + 2 }, e->image, 0, 0, al, 0, 0 };
            add(td, LAYER_SPRITE, halo);
            Item shell = { ITEM_IMAGE, { ix, iy, im.width, im.height }, e->image, 0, 0, al > 15 ? 0 : al, 0, 0 };
            add(td, LAYER_SPRITE, shell);
            td->sig = mix(td->sig, 0xA6602u + (uint32_t)al);
            continue;
        }
        if (e->gain) {
            uint32_t el = b->time_ms - e->start;
            if (b->time_ms < e->start || el >= PR_GAIN_MS)
                continue;
            int up = BY(3) + (int)(el * (uint32_t)BY(8) / PR_GAIN_MS);
            add_image(td, LAYER_UI, pk, e->image, ax + BX(3) - im.width / 2, ay + STEP_Y - up - im.height / 2, 0, 0, im.width, im.height);
            td->sig = mix(td->sig, 0x6A17u + (uint32_t)up);
            continue;
        }
        if (e->rubble) {
            uint32_t el = b->time_ms - e->start;
            int f = (int)(el / (uint32_t)e->an.time_ms), al = 16 - (int)(el / (uint32_t)e->an.time_ms); /* gone at 1/5 */
            if (f >= e->an.frames)
                continue;
            add_image(td, LAYER_FX, pk, e->image, ax - e->an.frame_w / 2, ay + STEP_Y - im.height / 2, f * e->an.frame_w, 0, e->an.frame_w, im.height);
            if (td->n > 0)
                td->it[td->n - 1].health = al < 1 ? 1 : al > 15 ? 15 : al;
            td->sig = mix(td->sig, 0x20C4u + (uint32_t)al);
            continue;
        }
        if (e->flyaway) {
            uint32_t el = b->time_ms - e->start;
            if (b->time_ms < e->start || el >= PR_FLYAWAY_MS)
                continue;
            int up = (int)(el * (uint32_t)BY(PR_FLYAWAY_H) / PR_FLYAWAY_MS);
            int al = el < PR_FLYAWAY_FADE_MS ? 16 : (int)((PR_FLYAWAY_MS - el) * 16u / (PR_FLYAWAY_MS - PR_FLYAWAY_FADE_MS));
            add_image(td, LAYER_FX, pk, e->image, ax + half_floor(e->an.pos_x2), ay + half_floor(e->an.pos_y2) - up, 0, 0, e->an.frame_w, im.height);
            if (td->n > 0)
                td->it[td->n - 1].health = al < 1 ? 1 : al > 15 ? 0 : al;
            td->sig = mix(mix(td->sig, 0xF17Au + (uint32_t)al), (uint32_t)up);
            continue;
        }
        if (e->kind == 1 || e->kind == 3 || e->kind == 5) {
            if (b->time_ms < e->start || e->an.time_ms <= 0)
                continue;
            uint32_t strip = (uint32_t)strip_ms(b, e->len, &e->an), el = b->time_ms - e->start;
            int f = strip_frame(b, e->len, &e->an, el, e->kind == 5 || e->reverse); /* 5: a Vek's emerge strip as its burrow */
            if (f >= e->an.frames && (e->kind == 1 || e->kind == 5 || el >= strip + PR_BOARD_CORPSE_MS))
                continue;
            if (f >= e->an.frames)
                f = e->an.frames - 1; /* held: its last frame */
            /* an image with Height = N rows: the row of the entry (pawn colour variants) */
            int rows = e->an.height > 0 && im.height % e->an.height == 0 ? e->an.height : 1;
            int rh = im.height / rows, row = e->an.row < rows ? e->an.row : 0;
            /* a dying unit is where the unit was: the hit's explosion covers it
               (preview recordings 2026-12-22, Brute_KO_Combo and Ranged_KO_Combo) */
            /* the Psion Tyrant's back tentacle (its own layer in the game's list): under the unit */
            int under = e->kind == 1 && (strcmp(e->an.name, "PsionAttack_Back") == 0 || strcmp(e->an.name, "HealingTile") == 0 ||
                                         (strncmp(e->an.name, "Hold_", 5) == 0 && e->an.name[5] >= '0' && e->an.name[5] <= '3')); /* a web's strands */
            const GcPawn *on = e->kind == 3 ? gc_pawn_at((GcState *)st, (GcPoint){ (int8_t)x, (int8_t)y }) : NULL;
            if (on && on->health > 0)
                under = 1; /* the bomb that crushed it stands before it (VM video 2026-12-22 21:49:04) */
            int block = e->kind == 1 && (strcmp(e->an.name, "Tentacle_Grab") == 0 || /* a whole tile: the tiles in front hide its sides */
                                         strncmp(e->an.name, "Conveyor_", 9) == 0 || /* LAYER_FLOOR in the game's list: a unit rides on it */
                                         strcmp(e->an.name, "TileDestroyed") == 0);
            add_image(td, block ? LAYER_FLOOR : under ? LAYER_GROUND : e->kind == 3 ? LAYER_SPRITE : LAYER_FX, pk, e->image, ax + half_floor(e->an.pos_x2), ay + half_floor(e->an.pos_y2),
                      f * e->an.frame_w, row * rh, e->an.frame_w, rh);
            if (e->kind == 1 && t->terrain != TERRAIN_WATER && td->n > 0 && strcmp(e->an.name, "Splash_acid") == 0)
                td->it[td->n - 1].tint = 0xBDFF93u; /* a pool's crystals: (57, 184, 53) from (77, 187, 92) (the same lab) */
            if (e->acid && td->n > 0) { /* it stays green (lab 2026-12-26, "V3 ac") */
                td->it[td->n - 1].tint = 0x33FF38u; /* the pulse's top */
                td->sig = mix(td->sig, 0xAC1Du);
            }
            if (e->kind == 3 && el > strip && td->n > 0) { /* the corpse fades (preview recording 2026-12-22, Brute_KO_Combo: from
                                                              the strip's end, half gone after 180 ms) */
                int al = 16 - (int)((el - strip) * 16u / PR_BOARD_CORPSE_MS);
                td->it[td->n - 1].health = al < 1 ? 1 : al > 15 ? 0 : al;
                td->sig = mix(td->sig, 0xC09Eu + (uint32_t)al);
            }
            if (e->kind == 3 && e->bar_max > 0 && el < PR_HP_SHOW_MS) {
                int pw = pip_w(e->bar_max), w = e->bar_max * (pw + PIP_GAP) - PIP_GAP + 4;
                int red = el < PR_HP_LOST_MS + PR_HP_LOST_FADE_MS;
                int on = red ? 32 + (el < PR_HP_LOST_MS ? 0 : (int)((el - PR_HP_LOST_MS) * 15 / PR_HP_LOST_FADE_MS)) : 0;
                Item it = { ITEM_PIPS, { ax - w / 2, ay + PIP_DY + (e->bar_low ? BY(5) : 0), w, PIP_H + 4 }, pw, red ? e->bar_hp : 0, on, 0, e->bar_max, 0 };
                add(td, LAYER_UI, it);
                td->sig = mix(td->sig, 0xDEB1u + (uint32_t)on);
                if (e->badge)
                    add_located(b, td, LAYER_UI, e->badge - 1, ax, ay - (e->bar_low ? 0 : BY(5)));
            }
            if (e->alpha && td->n > 0) { /* a strip that fades out as it plays */
                int al = 16 - (int)(el * 16u / strip);
                td->it[td->n - 1].health = al < 1 ? 1 : al > 15 ? 0 : al;
                td->sig = mix(td->sig, 0xFA0Eu + (uint32_t)al);
            }
        } else {
            int has = (im.flags & GD_IMAGE_HAS_LOCATION) != 0;
            /* a measured location: from the tile's top corner, as every other
               image; none:
               centred on the tile's middle */
            int ix = ax + (has ? im.loc_x : -im.width / 2) + e->dx, iy = ay + (has ? im.loc_y : STEP_Y - im.height / 2) + e->dy;
            if (e->alpha) { /* a fading image (the push beam's end) */
                Item it = { ITEM_IMAGE, { ix, iy, im.width, im.height }, e->image, 0, 0, e->alpha, 0, 0 };
                add(td, LAYER_FX, it);
                td->sig = mix(mix(mix(td->sig, (uint32_t)e->image), (uint32_t)(ix * 8191 + iy)), 0xFADEu + e->alpha);
            } else
                add_image(td, e->under ? LAYER_GROUND : LAYER_FX, pk, e->image, ix, iy, 0, 0, im.width, im.height);
        }
    }
    /* over the dying unit's bar */
    for (int k = 0; b->label_font && k < (int)(sizeof b->xp / sizeof b->xp[0]); k++)
        if (b->xp[k].text[0] && b->xp[k].x == x && b->xp[k].y == y && b->time_ms < b->xp[k].until) {
            int w = pr_font_width((const PrFont *)b->label_font, b->xp[k].text) + 6, hh = ((const PrFont *)b->label_font)->height + 2;
            /* it rises at an even speed and fades (PR_XP_MS) */
            uint32_t left = b->xp[k].until - b->time_ms, el = left < PR_XP_MS ? PR_XP_MS - left : 0;
            int up = BY((int)(PR_XP_RISE * el / PR_XP_MS));
            int see = el < PR_XP_FULL_MS ? 15 : 1 + (int)(left * 14u / (PR_XP_MS - PR_XP_FULL_MS));
            Item xi = { ITEM_LABEL, { ax - w / 2, unit_bar_y + PIP_H / 2 - BY(2) - hh / 2 - up, w, hh }, 3, k, 0, see, 0, 0 };
            add(td, LAYER_UI, xi);
            td->sig = mix(mix(td->sig, 0x1AB9u + (uint32_t)k), (uint32_t)(up * 16 + see));
        }
    /* particles whose centre is over this tile (off the board: the nearest edge tile) */
    for (int k = 0; k < b->npart; k++) {
        const PrParticle *q = &b->part[k];
        int px = STEP_X * (q->x - q->y) + q->dx, py = STEP_Y * (q->x + q->y) + q->dy; /* from tile (0, 0)'s anchor, + STEP_Y */
        int u2 = px * STEP_Y + py * STEP_X, v2 = py * STEP_X - px * STEP_Y; /* 2 * STEP_X * STEP_Y * (tile x, tile y) */
        int d = 2 * STEP_X * STEP_Y;
        int qx = u2 + d / 2 >= 0 ? (u2 + d / 2) / d : -1, qy = v2 + d / 2 >= 0 ? (v2 + d / 2) / d : -1; /* nearest centre */
        qx = qx < 0 ? 0 : qx >= st->width ? st->width - 1 : qx;
        qy = qy < 0 ? 0 : qy >= st->height ? st->height - 1 : qy;
        if (qx != x || qy != y)
            continue;
        gd_pack_image_at(pk, q->image, &im);
        int ix = ax + STEP_X * ((q->x - x) - (q->y - y)) + q->dx - im.width / 2;
        int iy = ay + STEP_Y * ((q->x - x) + (q->y - y)) + STEP_Y + q->dy - im.height / 2;
        Item it = { ITEM_IMAGE, { ix, iy, im.width, im.height }, q->image, 0, 0, q->alpha >= 16 ? 0 : (q->alpha ? q->alpha : 1), 0, 0 };
        add(td, LAYER_FX, it);
        td->sig = mix(mix(mix(td->sig, (uint32_t)q->image), (uint32_t)(ix * 8191 + iy)), 0x5A00u + q->alpha);
    }
    /* a unit, flames or an A.C.I.D. pool on a conveyor belt: the belt's arrow
       over it (the mission's Board:SetTerrainIcon; 3 of 3 and 1 of 1 End Turn
       pictures), not while the unit moves (VM video 2026-12-23 10:59:57); none
       on cracked ground, in water and in a hole (the mission's script) */
    if (b->belt[y * st->width + x] >= 0 && t->terrain != TERRAIN_WATER && t->terrain != TERRAIN_HOLE && !(t->flags & GC_TILE_CRACKED)) {
        const GcPawn *on = gc_pawn_at((GcState *)st, (GcPoint){ (int8_t)x, (int8_t)y });
        int moves = 0;
        for (int k = 0; on && k < b->nslide; k++)
            moves |= b->slide[k].id == on->id && (b->slide[k].dx || b->slide[k].dy);
        if (((on && on->health > 0) || (t->flags & (GC_TILE_FIRE | GC_TILE_ACID))) && !moves)
            add_located(b, td, LAYER_UI, b->belt_icon[b->belt[y * st->width + x]], ax, ay);
    }
    for (int k = 0; k < PR_ICON_SLOTS; k++) {
        int ic = b->icons[y * st->width + x][k] & ~PR_ICON_HIGHLIGHT;
        /* the queued attack of the enemy under the cursor: yellow, not pink */
        uint32_t qtint = b->icons[y * st->width + x][k] & PR_ICON_HIGHLIGHT ? 0xFFFF31u : 0xF48088u;
        if (ic <= PR_ICON_NONE || ic >= PR_ICON_COUNT || b->icon_image[ic] < 0)
            continue;
        gd_pack_image_at(pk, b->icon_image[ic], &im);
        if (ic == PR_ICON_KILL || ic == PR_ICON_KO || ic == PR_ICON_FLIP || ic == PR_ICON_FLIP_OFF) {
            /* on the tile's middle, on top of everything (VM clip 2026-12-03
               03:13, the Terraformer's aim: every skull on its tile's middle,
               units or not, at the tile spacing; tester 2026-12-03: "the skull
               and crossbones icon is too high"; was 30 px higher) */
            int plan = b->icons[y * st->width + x][k] == PR_ICON_KILL ? PR_SKULL_DY + skull_low(st, x, y) : ic == PR_ICON_KILL ? 1 : 0; /* a planned attack's: lower */
            int side = ic != PR_ICON_KILL ? 0 : plan > 1 ? 1 : -2; /* the aim's and the looked-at enemy's: 2 px left (Support_Destruct recording, 2 pictures) */
            add_image_tint(td, LAYER_UI, b->icon_image[ic], ax - im.width / 2 + side, ay + STEP_Y - im.height / 2 + plan, 0, 0,
                           im.width, im.height, 0);
            td->sig = mix(td->sig, 0x5C11u + (uint32_t)plan);
            continue;
        }
        int beside = 0; /* a number with an icon on its tile: right of it (measured) */
        if (IS_NUMBER(ic) || ic == PR_ICON_ARMOR || ic == PR_ICON_ACID_HIT)
            for (int j = 0; j < PR_ICON_SLOTS; j++) {
                int o = b->icons[y * st->width + x][j] & ~PR_ICON_HIGHLIGHT;
                beside |= o >= PR_ICON_SMOKE && o <= PR_ICON_SHIELDED;
            }
        if (ic == PR_ICON_ARMOR || ic == PR_ICON_SHIELD || ic == PR_ICON_ICE || ic == PR_ICON_ACID_HIT) { /* its middle on the number's */
            GdImage one;
            if (b->icon_image[PR_ICON_DAMAGE] < 0)
                continue;
            gd_pack_image_at(pk, b->icon_image[PR_ICON_DAMAGE], &one);
            add_image_tint(td, LAYER_UI, b->icon_image[ic], ax + one.loc_x + (one.width - im.width) / 2 + (beside ? BX(8) : 0),
                           ay + one.loc_y + (one.height - im.height) / 2, 0, 0, im.width, im.height, 0);
            continue;
        }
        if (ic == PR_ICON_QDOT) { /* the dot at the tile's centre (the game's dotted path) */
            /* the game's dot is dark red, not the outline's pink (event clip
               2026-12-03 03:21, FireflyAtk1: fill about (150, 60, 70); tester
               2026-12-09: the dots looked different). Open: the game draws
               two dots a tile (ours one) */
            uint32_t dt = qtint == 0xFFFF31u ? qtint : 0x963C46u;
            add_image_tint(td, LAYER_UI, b->icon_image[ic], ax - im.width / 2, ay + STEP_Y - im.height / 2, 0, 0, im.width,
                           im.height, dt);
            continue;
        }
        if ((ic >= PR_ICON_QDOT2 && ic < PR_ICON_QDOT2 + 4) || (ic >= PR_ICON_QSHOT && ic < PR_ICON_QSHOT + 4)) {
            /* a queued shot's path: two dots a tile, a quarter and three
               quarters of a step before the centre, 6 px up, on the tile it
               hits too; no head there (the Shield Bash preview, recording
               2026-12-21; battle clip 2026-12-03 03:21:09: six dots of a
               Firefly's shot to a Hornet) */
            const int vx[4] = { STEP_X, STEP_X, -STEP_X, -STEP_X }, vy[4] = { -STEP_Y, STEP_Y, STEP_Y, -STEP_Y };
            int d = ic >= PR_ICON_QDOT2 && ic < PR_ICON_QDOT2 + 4 ? ic - PR_ICON_QDOT2 : ic - PR_ICON_QSHOT;
            /* bright when the shot hits something, dark when it does not:
               the line's end is the next QSHOT of its direction */
            static const int8_t ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
            int tx = x, ty = y, end = 0;
            for (; !end && tx >= 0 && ty >= 0 && tx < st->width && ty < st->height; tx += end ? 0 : ddx[d], ty += end ? 0 : ddy[d])
                for (int j = 0; j < PR_ICON_SLOTS; j++)
                    end |= (b->icons[ty * st->width + tx][j] & ~PR_ICON_HIGHLIGHT) == PR_ICON_QSHOT + d;
            uint32_t dt = qtint == 0xFFFF31u ? qtint : end && tile_struck(st, tx, ty) ? PR_TINT_QUEUED_HIT : 0x9D4D4Bu;
            /* a line over more than one tile has no first and no last dot
               (preview recordings 2026-12-21, Science_Confuse and
               Support_Confuse: 3 lines; one tile: both dots, 6 lines) */
            int px = x - ddx[d], py = y - ddy[d], last = ic >= PR_ICON_QSHOT && ic < PR_ICON_QSHOT + 4;
            int first = px < 0 || py < 0 || px >= st->width || py >= st->height || !has_icon(b->icons[py * st->width + px], PR_ICON_QDOT2 + d);
            for (int h = 1; h < 4; h += 2) {
                if (first != last && (h == 3 ? first : last))
                    continue;
                if (first && last) { /* a shot at the next tile: at a third and two thirds (101 of 106 dots, 2026-12-27) */
                    static const int8_t at[4][2][2] = { { { -8, 4 }, { -18, 12 } }, { { -9, -9 }, { -19, -17 } }, { { 10, -9 }, { 20, -17 } }, { { 9, 4 }, { 19, 12 } } };
                    add_image_tint(td, LAYER_UI, b->icon_image[ic], ax + BX(at[d][h / 2][0]) - im.width / 2,
                                   ay + STEP_Y + BY(at[d][h / 2][1]) - im.height / 2, 0, 0, im.width, im.height, dt);
                    continue;
                }
                int cx = ax - vx[d] * h / 4 - 1, cy = ay + STEP_Y - vy[d] * h / 4 - BY(6) - (d == 0 || d == 3 ? 0 : 1); /* 1300 dots, 2026-12-27 */
                add_image_tint(td, LAYER_UI, b->icon_image[ic], cx - im.width / 2, cy - im.height / 2, 0, 0, im.width, im.height, dt);
            }
            continue;
        }
        if (ic >= PR_ICON_QDIAG && ic < PR_ICON_QDIAG + 4) { /* at its Location over the attacker's tile, as the straight ones */
            static const int8_t sx[4] = { 0, -1, 0, 1 }, sy[4] = { -1, 0, 1, 0 };
            int d = ic - PR_ICON_QDIAG;
            uint32_t at = qtint == 0xFFFF31u ? qtint : tile_struck(st, x, y) ? PR_TINT_QUEUED_HIT : PR_TINT_QUEUED;
            add_image_tint(td, LAYER_UI, b->icon_image[ic], ax - 2 * STEP_X * sx[d] + im.loc_x, ay - 2 * STEP_Y * sy[d] + im.loc_y - 1, 0, 0, im.width, im.height, at);
            td->sig = mix(td->sig, at);
            continue;
        }
        if (ic >= PR_ICON_QARROW && ic < PR_ICON_QARROW + 4) {
            /* the game's queued melee attack: only the arrow's head, melee_D at
               its Location over the attacker's tile, 1 px higher, in the
               stripes' colour (still audit 2026-12-22: 191 of 202 heads) */
            const int vx[4] = { STEP_X, STEP_X, -STEP_X, -STEP_X }, vy[4] = { -STEP_Y, STEP_Y, STEP_Y, -STEP_Y };
            int d = ic - PR_ICON_QARROW;
            uint32_t at = qtint == 0xFFFF31u ? qtint : tile_struck(st, x, y) ? PR_TINT_QUEUED_HIT : PR_TINT_QUEUED;
            add_image_tint(td, LAYER_UI, b->icon_image[ic], ax - vx[d] + im.loc_x, ay - vy[d] + im.loc_y - 1, 0, 0, im.width, im.height, at);
            td->sig = mix(td->sig, at);
            int more = 0;
            for (int j = k + 1; j < PR_ICON_SLOTS; j++) {
                int o = b->icons[y * st->width + x][j] & ~PR_ICON_HIGHLIGHT;
                more |= o >= PR_ICON_QARROW && o < PR_ICON_QARROW + 4;
            }
            for (int q = 0; q < b->nqarc && !more; q++) { /* the pale arrow over the heads (Scorpion leader: 319 of 355 heads) */
                int f = (uint8_t)b->qarc[q][4], pd = f >> 4 & 3, unit = f & PR_QARC_UNIT;
                if (!(f & PR_QARC_PUSH) || b->qarc[q][0] != x || b->qarc[q][1] != y || b->icon_image[PR_ICON_PUSH_OFF + pd] < 0)
                    continue;
                GdImage pim;
                gd_pack_image_at(pk, b->icon_image[PR_ICON_PUSH_OFF + pd], &pim);
                int mx = unit ? 0 : pd == 0 || pd == 1 ? -20 : 20, my = unit ? 0 : pd == 0 || pd == 3 ? 15 : -15;
                Item it = { ITEM_IMAGE, { ax + pim.loc_x + BX(mx), ay + pim.loc_y - 1 + BY(my), pim.width, pim.height }, b->icon_image[PR_ICON_PUSH_OFF + pd], 0, 0, 12, 0, 0 };
                add(td, LAYER_UI, it);
                td->sig = mix(td->sig, 0x0E4Du + (uint32_t)f);
            }
            continue;
        }
        int leap = ic >= PR_ICON_LEAP && ic < PR_ICON_LEAP + 4;
        if (ic == PR_ICON_BOX || ic == PR_ICON_BOX_OFF || leap) {
            if (leap) /* centred on the tile (the game's aim, measured 2026-12-21) */
                add_image_tint(td, LAYER_UI, b->icon_image[ic], ax - im.width / 2, ay + STEP_Y - im.height / 2, 0, 0, im.width, im.height, 0);
            else if (t->terrain != TERRAIN_MOUNTAIN)
                add_push_box(b, td, low ? LAYER_FLOOR : LAYER_GROUND, ic, ax, ay + low); /* in water, ice and holes the next tiles hide its lower sides (VM lab 2026-12-26) */
            continue;
        }
        if (ic >= PR_ICON_MARK && ic < PR_ICON_ZERO) { /* centred, or at the picture's own Location */
            int loc = (im.flags & GD_IMAGE_HAS_LOCATION) != 0;
            add_image_tint(td, LAYER_UI, b->icon_image[ic], loc ? ax + im.loc_x : ax - im.width / 2,
                           loc ? ay + im.loc_y : ay + STEP_Y - im.height / 2, 0, 0, im.width, im.height, 0);
            continue;
        }
        if (ic == PR_ICON_CRACK || ic == PR_ICON_HOLE) {
            /* 0.15 s a picture (animations CrackingTile, ShatteringTile); its
               place measured, 10 px lower where a unit stands */
            int nf = ic == PR_ICON_CRACK ? 6 : 7, fw = im.width / nf, f = (int)(b->time_ms / 150u % (uint32_t)nf), unit = 0;
            for (int i = 0; i < st->pawn_count; i++)
                unit |= st->pawns[i].pos.x == x && st->pawns[i].pos.y == y && st->pawns[i].health > 0;
            add_image(td, LAYER_UI, pk, b->icon_image[ic], ax - fw / 2, ay + BY(unit ? 21 : 11), f * fw, 0, fw, im.height);
            td->sig = mix(td->sig, 0xC4AC4u + (uint32_t)f);
            continue;
        }
        if (ic >= PR_ICON_HEAL_N || ic == PR_ICON_HEAL) { /* HEAL: the plus and a 1; both on the tile (VM lab 2026-12-26: 8.6 left, 6.5 right of its middle) */
            int hy = ay + BY(22) + (repair ? 3 : 0), num = ic == PR_ICON_HEAL ? b->icon_image[PR_ICON_DAMAGE] : b->icon_image[ic];
            if (num >= 0)
                gd_pack_image_at(pk, num, &im);
            if (b->icon_image[PR_ICON_HEAL] >= 0) {
                GdImage pim;
                gd_pack_image_at(pk, b->icon_image[PR_ICON_HEAL], &pim);
                add_image_tint(td, LAYER_UI, b->icon_image[PR_ICON_HEAL], ax - BX(8) - pim.width / 2, hy - pim.height / 2, 0, 0,
                               pim.width, pim.height, 0);
            }
            if (num >= 0)
                add_image_tint(td, LAYER_UI, num, ax + BX(7) - im.width / 2, hy - im.height / 2, 0, 0, im.width, im.height, 0x40F040u);
            continue;
        }
        if (ic >= PR_ICON_PROJ_NEAR) {
            const int hx[4] = { STEP_X / 2, STEP_X / 2, -STEP_X / 2, -STEP_X / 2 }, hy[4] = { -STEP_Y / 2, STEP_Y / 2, STEP_Y / 2, -STEP_Y / 2 };
            int d = ic - PR_ICON_PROJ_NEAR, loc = (im.flags & GD_IMAGE_HAS_LOCATION) != 0;
            add_image_tint(td, LAYER_FX, b->icon_image[ic], ax + (loc ? im.loc_x : -im.width / 2) - hx[d],
                           ay + (loc ? im.loc_y : STEP_Y - im.height / 2) - hy[d], 0, 0, im.width, im.height, 0xFFFF30u);
            td->sig = mix(td->sig, 0x4EA2u + (uint32_t)d);
            continue;
        }
        if (ic >= PR_ICON_POWER) {
            bolts_draw(b, td, st, x, y, ax, ay, ic - PR_ICON_POWER + 1);
            continue;
        }
        if ((ic >= PR_ICON_SMOKE && ic <= PR_ICON_SHIELDED) || ic == PR_ICON_FROZEN_MISS || ic == PR_ICON_SHIELD_MISS) {
            /* left of the number; alone: on the tile's middle (preview recording
               2026-12-21, Ranged_Fireball) */
            int num = 0;
            for (int j = 0; j < PR_ICON_SLOTS; j++)
                num |= IS_NUMBER(b->icons[y * st->width + x][j] & ~PR_ICON_HIGHLIGHT);
            add_image_tint(td, LAYER_UI, b->icon_image[ic], ax - (num ? BX(7) : -BX(2)) - im.width / 2, ay + STEP_Y - im.height / 2, 0, 0,
                           im.width, im.height, 0);
            continue;
        }
        /* the move path pieces without a Location entry: the offset of their
           corner pieces (-27, 0), PROVISIONAL */
        int has = (im.flags & GD_IMAGE_HAS_LOCATION) != 0;
        if ((ic == PR_ICON_ZERO || (ic >= PR_ICON_DAMAGE && ic < PR_ICON_DAMAGE + 18)) && !has && b->icon_image[PR_ICON_DAMAGE] >= 0) { /* only 1 to 4 have a Location entry; the 6 stands in the same place (VM lab 2026-12-26) */
            GdImage one;
            gd_pack_image_at(pk, b->icon_image[PR_ICON_DAMAGE], &one);
            has = (one.flags & GD_IMAGE_HAS_LOCATION) != 0;
            im.loc_x = one.loc_x - (im.width - one.width) / 2; /* two digits: around the same middle (10 and 12: VM lab 2026-12-26) */
            im.loc_y = one.loc_y;
        }
        /* push arrows and the move path under the pawns (measured for the
           queued arrows; the others: assumed the same); damage numbers on top
           (not measured) */
        int layer = IS_NUMBER(ic) ? LAYER_UI : LAYER_GROUND, down = 0;
        /* the aim's push arrows over the units, under the numbers (preview
           recording 2026-12-21; the queued ones stay under, as measured) */
        if ((ic >= PR_ICON_PUSH && ic < PR_ICON_PUSH + 4) || (ic >= PR_ICON_PUSH_HIT && ic < PR_ICON_PUSH_HIT + 4) ||
            (ic >= PR_ICON_PUSH_GUARD && ic < PR_ICON_PUSH_GUARD + 4) || (ic >= PR_ICON_PUSH_OFF && ic < PR_ICON_PUSH_OFF + 4)) {
            layer = LAYER_FX;
            down = low; /* they lie as low as the tile (VM lab 2026-12-26, aimw) */
        }
        /* the move path's start: over the grey copy and smoke, under fire and
           trees (VM lab 2026-12-26, fire_move, smoke_move, forest_move) */
        if (ic >= PR_ICON_MOVE_CAP && ic < PR_ICON_MOVE_CORNER + 4 && !(t->flags & GC_TILE_FIRE) && t->terrain != TERRAIN_FOREST)
            for (int g = 0; g < b->nghost; g++)
                if (b->ghost[g].green == 2 && b->ghost[g].x == x && b->ghost[g].y == y)
                    layer = LAYER_SPRITE;
        /* a shot that flies over a building (the Phase Cannon): its dots over it (preview recording 2026-12-21) */
        if (ic >= PR_ICON_PROJ && ic < PR_ICON_PROJ + 4 && (st->tiles[y * st->width + x].flags & GC_TILE_BUILDING))
            layer = LAYER_UI;
        if (b->boost_hit)
            td->sig = mix(td->sig, 0xB057u);
        /* the move path in green */
        uint32_t tint = (b->icons[y * st->width + x][k] & PR_ICON_HIGHLIGHT) && IS_NUMBER(ic)
                            ? (b->boost_hit                                                ? 0xE33AEFu /* a boosted attacker's (VM lab 2026-12-26) */
                               : has_icon(b->icons[y * st->width + x], PR_ICON_ARMOR)    ? 0
                               : has_icon(b->icons[y * st->width + x], PR_ICON_ACID_HIT) ? 0x00FF00u
                               : has_icon(b->icons[y * st->width + x], PR_ICON_KO) ? 0xFF7D00u : 0xFFFF30u) /* (255, 255, 49), measured 2026-12-21 */
                        : ic >= PR_ICON_QPUSH && ic < PR_ICON_QPUSH + 4 ? PR_TINT_QUEUED
                        /* the previewed shot's path: yellow (tester 2026-11-18: "the Cannon
                           Mech's trajectory is white instead of yellow"; the game's
                           artillery dots are yellow too, video 0707_065 at 86.3 s) */
                        : ic >= PR_ICON_PROJ && ic < PR_ICON_PROJ + 4 ? 0xFFFF30u
                        : ic >= PR_ICON_MOVE_CAP && ic < PR_ICON_MOVE_CORNER + 4 ? 0x31FF31u /* (62, 248, 62) in the lab's pictures 2026-12-26; was (80, 224, 96) */
                                                                               : 0;
        add_image_tint(td, layer, b->icon_image[ic], ax + (has ? im.loc_x : BX(-27)) + (beside ? BX(8) : 0), ay + down + (has ? im.loc_y : 0), 0, 0,
                       im.width, im.height, tint);
    }
    /* threatened (a queued attack hits the tile): the game outlines the
       building or unit in (244, 128, 136) (comparison video 0518_115,
       2026-11-07): each sprite again, 1 px out each way, flat, under it */
    /* the repair preview: the unit's outline in green (game video 0697_027
       at 2:23: a green glow along the mech; tester 2026-11-16) */
    /* the selected mech in green, the preview's hit units in yellow, the
       acting enemy in red (video 0707_065 at 55.6 and 86.0 to 86.3 s) */
    if (mark == PR_MARK_DEPLOY_HOVER) {
        /* a deployment mech floats higher over its arrow or swap icon (tester
           2026-12-02, the game video 2026-12-01 22:33) */
        for (int i = 0; i < td->n; i++)
            if (td->layer[i] == LAYER_SPRITE && td->it[i].kind == ITEM_IMAGE)
                td->it[i].r.y -= STEP_Y / 3;
        td->sig = mix(td->sig, 0x11F7u);
    }
    int outlined = (mark == PR_MARK_DANGER && b->danger[y * st->width + x] <= PR_DANGER_HIT) || mark == PR_MARK_HEAL || mark == PR_MARK_DEPLOY_HOVER || mark == PR_MARK_HIT || mark == PR_MARK_FIRST ||
                   mark == PR_MARK_ACTOR || mark == PR_MARK_ACTING || mark == PR_MARK_OUTLINE || mark == PR_MARK_HURT || mark == PR_MARK_PUSHED || mark == PR_MARK_HURT_UNIT ||
                   mark == PR_MARK_HURT_OWN, grey = 0, radio = 0;
    for (int i = 0; !outlined && b->radio_id >= 0 && i < st->pawn_count; i++)
        radio |= st->pawns[i].id == b->radio_id && st->pawns[i].pos.x == x && st->pawns[i].pos.y == y;
    if (mark == PR_MARK_TARGET) /* a unit in the target area: outlined in its orange (video 2026-12-22 21:39:58, a mech and a Vek) */
        for (int i = 0; i < st->pawn_count; i++)
            outlined |= st->pawns[i].health > 0 && st->pawns[i].pos.x == x && st->pawns[i].pos.y == y;
    int chosen = 0; /* the selected mech, where it is shown */
    for (int i = 0; b->sel_on && !outlined && i < st->pawn_count; i++)
        chosen |= st->pawns[i].id == b->sel_id && st->pawns[i].health > 0 && st->pawns[i].pos.x == x && st->pawns[i].pos.y == y;
    outlined |= chosen;
    grey |= healed && !outlined;
    for (int k = 0; !outlined && k < PR_ICON_SLOTS; k++)
        grey |= b->icons[y * st->width + x][k] == PR_ICON_STATUS;
    /* a unit on two tiles (dam, train) with its other tile in the target area:
       the area's orange, also when that tile is hit (lab 2026-12-26) */
    int other = 0;
    if (!outlined) for UNITS(i, here) {
        const GcPawn *q = &st->pawns[i];
        for (int k = 0; k < q->extra_count && q->health > 0 && q->pos.x == x && q->pos.y == y; k++) {
            int ex = x + q->extra[k].x, ey = y + q->extra[k].y;
            if (ex >= 0 && ey >= 0 && ex < st->width && ey < st->height)
                other |= marks && (marks[ey * st->width + ex] == PR_MARK_TARGET || (b->no_chevrons && marks[ey * st->width + ex] == PR_MARK_HURT));
        }
    }
    outlined |= other;
    if (b->steady)
        outlined = 0;
    if (outlined || grey || radio) {
        int n = td->n;
        uint32_t oc = radio ? 0xFFE0u : grey ? 0xBDF7u /* (189, 190, 189) */
                      : chosen ? 0x76ADu /* (112, 212, 106) (lab 2026-12-26, g1_sel, g1_x2) */
                      : mark == PR_MARK_HEAL ? 0x47E8u
                      : mark == PR_MARK_TARGET || other ? 0xE282u
                      : mark == PR_MARK_DEPLOY_HOVER || mark == PR_MARK_HIT || mark == PR_MARK_FIRST || mark == PR_MARK_PUSHED ? 0xFFE0u
                      : mark == PR_MARK_HURT || mark == PR_MARK_HURT_UNIT || mark == PR_MARK_HURT_OWN ? 0xF986u /* (255, 49, 49) */
                      : mark == PR_MARK_OUTLINE ? 0xFFE6u
                      : mark == PR_MARK_ACTING ? 0xFA08u : mark == PR_MARK_ACTOR ? 0xE8A3u
                      : tile_ours(st, x, y) ? 0xF411u : 0x9A69u; /* the stripes' colour (a mountain: the dark one) */
        static const int ox[4] = { -1, 1, 0, 0 }, oy[4] = { 0, 0, -1, 1 };
        for (int i = 0; i < n; i++) {
            if (b->iceblock >= 0 && td->it[i].image == b->iceblock && td->it[i].kind == ITEM_IMAGE &&
                (mark == PR_MARK_HURT || mark == PR_MARK_PUSHED || mark == PR_MARK_HURT_UNIT || mark == PR_MARK_HURT_OWN)) /* the ice is over the unit's outline (lab 2026-12-26, "V5 fz", "M2 fz") */
                continue;
            if (td->layer[i] != LAYER_SPRITE || td->it[i].kind != ITEM_IMAGE || (mark == PR_MARK_OUTLINE && td->it[i].health > 0 && td->it[i].health < 16)) /* not the copies of a train's trail */
                continue;
            for (int k = 0; k < 4; k++) {
                Item o = td->it[i];
                o.r.x += ox[k];
                o.r.y += oy[k];
                o.tint = TINT_FLAT | oc;
                add(td, LAYER_GROUND, o);
            }
        }
        td->sig = mix(td->sig, 0x7EA7u + oc);
    }
    int arrow = 0;
    for (int k = 0; k < 4; k++)
        arrow |= has_icon(b->icons[y * st->width + x], PR_ICON_PUSH + k) || has_icon(b->icons[y * st->width + x], PR_ICON_PUSH_HIT + k);
    for (int i = 0; arrow && i < td->n; i++) /* the star of a unit that explodes: under the push arrow (VM lab 2026-12-26, bomb, boulder) */
        for (int k = 0; k < b->nunit_icon && td->layer[i] == LAYER_UI && td->it[i].kind == ITEM_IMAGE; k++)
            if (td->it[i].image == b->unit_icon[k].image)
                td->layer[i] = LAYER_FX;
    for (int f = 0; f < b->nflash; f++) {
        if (b->flash_x[f] != x || b->flash_y[f] != y || b->time_ms < b->flash_start)
            continue;
        uint32_t t = b->time_ms - b->flash_start, tint = 0, rgb = b->flash_rgb;
        if (rgb) { /* a colour flash: flat, then back to the colours (white tint) */
            uint32_t r8 = rgb >> 16 & 255, g8 = rgb >> 8 & 255, b8 = rgb & 255;
            if (rgb & PR_BOARD_FLASH_SLOW) {
                uint32_t c = ((r8 >> 3) << 11) | ((g8 >> 2) << 5) | (b8 >> 3);
                if (t < PR_BOARD_FLASH_SLOW_MS)
                    tint = TINT_FLAT | c;
                else if (t < PR_BOARD_FLASH_SLOW_MS + PR_BOARD_FLASH_SLOW_FADE_MS)
                    tint = TINT_MIX | (15u - 15u * (t - PR_BOARD_FLASH_SLOW_MS) / PR_BOARD_FLASH_SLOW_FADE_MS) << 16 | c;
            } else if (t < PR_BOARD_FLASH_SOLID_MS)
                tint = TINT_FLAT | ((r8 >> 3) << 11) | ((g8 >> 2) << 5) | (b8 >> 3);
            else if (t < PR_BOARD_FLASH_SOLID_MS + PR_BOARD_FLASH_FADE_MS) {
                uint32_t u = 256u * (t - PR_BOARD_FLASH_SOLID_MS) / PR_BOARD_FLASH_FADE_MS;
                r8 += (255u - r8) * u / 256u;
                g8 += (255u - g8) * u / 256u;
                b8 += (255u - b8) * u / 256u;
                tint = r8 << 16 | g8 << 8 | b8;
            }
        } else if (t < PR_BOARD_FLASH_SOLID_MS)
            tint = TINT_FLAT | 0xF800u;
        else if (t < PR_BOARD_FLASH_SOLID_MS + PR_BOARD_FLASH_FADE_MS) {
            uint32_t g = 40u + 215u * (t - PR_BOARD_FLASH_SOLID_MS) / PR_BOARD_FLASH_FADE_MS;
            tint = 0xFF0000u | (g << 8) | g;
        }
        if (!tint)
            break;
        for (int i = 0; i < td->n; i++)
            if (td->layer[i] == LAYER_SPRITE && td->it[i].kind == ITEM_IMAGE)
                td->it[i].tint = tint;
        if (!rgb && t < PR_BOARD_FLASH_SOLID_MS + PR_BOARD_FLASH_FADE_MS / 2) { /* the tile under it: red (the game's burst) */
            Item mk = { ITEM_MARK, { ax - STEP_X, ay + 1 + low, 2 * STEP_X, 2 * STEP_Y }, 15, 0, 0, PR_MARK_FLASH, 0, 0 };
            add(td, LAYER_FLOOR, mk);
        }
        td->sig = mix(td->sig, 0xF1A5u + tint);
        break;
    }
    if (cursor.x == x && cursor.y == y) {
        int bolts = st->tiles[y * st->width + x].terrain == TERRAIN_BUILDING && !(st->tiles[y * st->width + x].flags & GC_TILE_FROZEN);
        for (int k = 0; k < PR_ICON_SLOTS; k++) { /* the aim's own bolts */
            int ic = b->icons[y * st->width + x][k] & ~PR_ICON_HIGHLIGHT;
            bolts &= !(ic >= PR_ICON_POWER && ic < PR_ICON_POWER + 4);
        }
        if (bolts)
            bolts_draw(b, td, st, x, y, ax, ay, 0);
        /* on the ground, under what stands there and in front, and at 45 % over
           what stands on the tile itself (VM lab 2026-12-26: over a mountain,
           ice and a building 0.4 to 0.5) */
        Item it = { ITEM_CURSOR, { ax - STEP_X, ay + 1 + low, 2 * STEP_X, 2 * STEP_Y }, 0, 0, 0, 0, 0, 0 };
        add(td, LAYER_GROUND, it);
        it.health = 7; /* of 15 */
        add(td, LAYER_SPRITE, it);
        td->sig = mix(td->sig, 0xC0C0u);
    }
}

static PrRect tile_box(const TileDraw *td)
{
    PrRect r = { 0, 0, 0, 0 };
    for (int i = 0; i < td->n; i++)
        r = rect_union(r, td->it[i].r);
    return r;
}

static uint32_t part_sum(const TileDraw *td, int i)
{
    const Item *it = &td->it[i];
    uint32_t h = mix((uint32_t)it->kind * 131u + (uint32_t)td->layer[i], (uint32_t)it->image);
    h = mix(h, (uint32_t)it->r.x << 16 ^ (uint32_t)(it->r.y & 0xFFFF));
    h = mix(h, (uint32_t)it->r.w << 16 ^ (uint32_t)(it->r.h & 0xFFFF));
    h = mix(h, (uint32_t)it->src_x), h = mix(h, (uint32_t)it->src_y);
    h = mix(h, (uint32_t)it->health), h = mix(h, (uint32_t)it->max_health);
    return mix(h, it->tint);
}

/* the things of td up to the layer top; not kept: too many, or text (its
   words are not in the list) */
static void things_of(const TileDraw *td, int top, PrThings *t)
{
    t->n = 0;
    for (int k = 0; k < td->n; k++) {
        const PrRect *r = &td->it[k].r;
        if (td->layer[k] > top)
            continue;
        if (t->n >= PR_BOARD_PARTS || td->it[k].kind == ITEM_LABEL) {
            t->n = PR_BOARD_PARTS + 1;
            return;
        }
        t->sum[t->n] = part_sum(td, k);
        t->at[t->n][0] = (int16_t)r->x, t->at[t->n][1] = (int16_t)r->y;
        t->at[t->n][2] = (int16_t)r->w, t->at[t->n++][3] = (int16_t)r->h;
    }
}

/* What to draw again of a tile that changed: from the first to the last thing
   in its list that is not as before (the ones around them keep their place and
   order); all when that is not certain, or when no thing shows the change. */
static PrRect things_change(const PrThings *was, const PrThings *now, PrRect all)
{
    int from = 0, end = 0;
    PrRect r = { 0, 0, 0, 0 };
    if (was->n > PR_BOARD_PARTS || now->n > PR_BOARD_PARTS)
        return all;
    while (from < now->n && from < was->n && now->sum[from] == was->sum[from])
        from++;
    while (end < now->n - from && end < was->n - from && now->sum[now->n - 1 - end] == was->sum[was->n - 1 - end])
        end++;
    for (int k = from; k < now->n - end; k++)
        r = rect_union(r, (PrRect){ now->at[k][0], now->at[k][1], now->at[k][2], now->at[k][3] });
    for (int k = from; k < was->n - end; k++)
        r = rect_union(r, (PrRect){ was->at[k][0], was->at[k][1], was->at[k][2], was->at[k][3] });
    return r.w > 0 ? r : all;
}

static void fill(PrFrame *fb, PrRect r, uint16_t c)
{
    for (int y = r.y; y < r.y + r.h; y++)
        pr_row_fill(&fb->pixels[y * fb->width + r.x], r.w, c);
}

/* s over d with alpha a (0 to 15) per RGB565 channel. */
static uint16_t blend565(uint16_t s, uint16_t d, unsigned a)
{
    return pr_blend256(s, d, pr_alpha256(s, a));
}

/* the floating label (THREATENED red, UNIT REPAIRED green, BLOCKED ENEMY
   white): text and line with a black edge on a glow of the same colour, 3/4
   strong at the text, gone 5 px out (preview recording 2026-12-21; the green
   and the white one: assumed the same form) */
static const int8_t k_edge_x[9] = { -1, 0, 1, -1, 1, -1, 0, 1, 0 }, k_edge_y[9] = { -1, -1, -1, 0, 0, 1, 1, 1, 0 };
/* text with a black edge; at half strength or less: not drawn */
static void edged_text(PrFrame *fb, const PrFont *f, int x, int base, const char *text, uint16_t col, int see, PrRect c)
{
    for (int k = 0; k < 9 && see > 7; k++)
        pr_font_draw(fb, f, x + k_edge_x[k], base - f->ascent + k_edge_y[k], text, k < 8 ? 0 : col, c);
}

/* see: 1 to 15, how strong; mark: the building's triangle in place of the tail */
static void draw_label(const PrFont *f, const char *text, uint16_t col, int see, int mark, PrFrame *fb, const Item *it, PrRect clip)
{
    int ex = it->src_x, ey = it->src_y, tx = it->health, ly = it->max_health, bx = (int)it->tint;
    int tw = pr_font_width(f, text), x1 = tx + tw, top = ly - 3 - (f->ascent - f->cap_top), lx = tx < bx ? tx : bx;
    if (mark)
        lx = tx;
    PrRect c = rect_clip(it->r, clip);
    for (int y = c.y; y < c.y + c.h; y++)
        for (int x = c.x; x < c.x + c.w; x++) {
            if (x < 0 || y < 0 || x >= fb->width || y >= fb->height)
                continue;
            int px = x - it->r.x, py = y - it->r.y, k = py - ly; /* the tail: 1 left for 1 down, then straight down */
            int gx = px < lx ? lx - px : px > x1 ? px - x1 : 0, gy = py < top ? top - py : py > ly ? py - ly : 0, d = gx > gy ? gx : gy;
            int span = ey - ly > 0 ? ey - ly : 1, down = k < 0 ? 0 : k > span ? span : k;
            int cx = span > 2 * (bx - ex) ? (bx - down > ex ? bx - down : ex) : bx - down * (bx - ex) / span;
            int half = mark && k > 0 && k <= span ? (span - k) * 8 / span : 0; /* the triangle's half width in this row */
            int dt = abs(px - cx) - half + (k > span ? k - span : k < 0 ? -k : 0);
            if (dt < 0)
                dt = 0;
            int dg = dt < d ? dt : d;
            uint16_t *q = &fb->pixels[y * fb->width + x];
            int on_tail = k >= 0 && k <= span, line = px >= (bx < tx && !mark ? bx : tx) && px <= x1;
            if ((on_tail && dt == 0) || (k == 0 && line))
                *q = blend565(col, *q, (unsigned)see);
            else if ((on_tail && dt == 1) || (dt == 1 && k == span + 1) || ((k == 1 || k == -1) && line) || (k == 0 && (px == x1 + 1 || px == lx - 1)))
                *q = blend565(0, *q, (unsigned)see);
            else if (dg < LABEL_GLOW)
                *q = blend565(col, *q, (unsigned)((12 - dg * 12 / LABEL_GLOW) * see / 15));
        }
    edged_text(fb, f, it->r.x + tx, it->r.y + ly - 3, text, col, see, c);
}

/* the four corners round a tile: a flat top, arms along the tile's edges, 1 px
   on a black edge, with a glow like the label's (VM video 2026-12-23 12:33:23) */
static void draw_bracket(PrFrame *fb, const Item *it, uint16_t col, int see, PrRect clip)
{
    static uint8_t map[64 * 80]; /* 0: nothing, 1: the line, 2: its edge, 3 on: the glow, 2 + the distance */
    static int mw, mh;
    int w = it->r.w, h = it->r.h;
    if (w * h > (int)sizeof map)
        return;
    if (mw != w || mh != h) { /* once for a tile size */
        int cx = w / 2, cy = h / 2, rx = cx - 2 - BRACKET_GLOW, ry = cy - 2 - BRACKET_GLOW, pt[80][2], n = 0;
        for (int k = -9; k <= 9; k++) {
            int a = abs(k) <= 3 ? 0 : (abs(k) - 3) * 3 / 4;
            pt[n][0] = cx + k, pt[n++][1] = cy - ry + a;
            pt[n][0] = cx + k, pt[n++][1] = cy + ry - a;
        }
        for (int k = -7; k <= 7; k++) {
            int a = abs(k) <= 2 ? 0 : (abs(k) - 2) * 4 / 3;
            pt[n][0] = cx - rx + a, pt[n++][1] = cy + k;
            pt[n][0] = cx + rx - a, pt[n++][1] = cy + k;
        }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int best = 9999, edge = 0;
                for (int k = 0; k < n; k++) {
                    int dx = abs(x - pt[k][0]), dy = abs(y - pt[k][1]);
                    best = dx * dx + dy * dy < best ? dx * dx + dy * dy : best;
                    edge |= dx <= 1 && dy <= 1;
                }
                int d = 2;
                while (d <= BRACKET_GLOW && d * d < best)
                    d++;
                map[y * w + x] = best == 0 ? 1 : edge ? 2 : d <= BRACKET_GLOW ? (uint8_t)(2 + d) : 0;
            }
        mw = w, mh = h;
    }
    PrRect c = rect_clip(it->r, clip);
    for (int y = c.y < 0 ? 0 : c.y; y < c.y + c.h && y < fb->height; y++)
        for (int x = c.x < 0 ? 0 : c.x; x < c.x + c.w && x < fb->width; x++) {
            int m = map[(y - it->r.y) * w + x - it->r.x];
            uint16_t *q = &fb->pixels[y * fb->width + x];
            if (m == 1 || m == 2)
                *q = blend565(m == 1 ? col : 0, *q, (unsigned)see);
            else if (m)
                *q = blend565(col, *q, (unsigned)((12 - (m - 2) * 12 / (BRACKET_GLOW + 1)) * see / 15));
        }
}

/* a tile's rain (pr_board_rain). image: the tile's number, src_x: the age,
   src_y: until when new drops start (ms) */
static void draw_rain(PrFrame *fb, const Item *it, PrRect c)
{
    /* a splash's pictures: x (from the middle), y (up), strong 1 or weak 0 */
    static const struct { int8_t pic, x, y, strong; } SPLASH[] = {
        { 0, 0, 0, 1 }, { 0, 0, 1, 1 }, { 0, 0, 2, 1 }, { 0, -1, 1, 0 }, { 0, 1, 1, 0 }, { 0, 1, 2, 0 }, { 0, -1, 3, 0 },
        { 1, 0, 0, 1 }, { 1, -1, 1, 1 }, { 1, 1, 1, 1 }, { 1, -2, 2, 0 }, { 1, 2, 3, 1 }, { 1, 3, 2, 0 }, { 1, -3, 3, 0 }, { 1, 1, 3, 0 },
        { 2, -3, 2, 0 }, { 2, 3, 1, 0 }, { 2, 4, 3, 0 }, { 2, -1, 0, 0 },
    };
    int last = it->src_x / PR_BOARD_RAIN_STEP_MS;
    for (int i = (it->src_x - PR_BOARD_RAIN_OUT_MS) / PR_BOARD_RAIN_STEP_MS; i <= last; i++) {
        int t = it->src_x - i * PR_BOARD_RAIN_STEP_MS;
        if (i < 0 || i * PR_BOARD_RAIN_STEP_MS >= it->src_y || t >= PR_BOARD_RAIN_OUT_MS)
            continue;
        uint32_t h = mix((uint32_t)(it->image * 1024 + i) * 2654435761u, 0x5A19u);
        h = (h ^ h >> 15) * 2246822519u;
        h ^= h >> 13;
        /* a place on the rhombus: a point of the square, turned */
        int u = (int)(h & 255u), v = (int)(h >> 8 & 255u);
        int px = it->r.x + STEP_X + (u - v) * STEP_X / 256, py = it->r.y + PR_BOARD_RAIN_H + 9 + (u + v) * STEP_Y / 256;
        static const uint8_t AL[16] = { 1, 1, 1, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 5 }; /* 724 streaks on the dark ground */
        unsigned al = AL[h >> 16 & 15u];
        if (t < PR_BOARD_RAIN_FALL_MS) {
            int y1 = py - PR_BOARD_RAIN_H + t * PR_BOARD_RAIN_H / PR_BOARD_RAIN_FALL_MS;
            if (px < c.x || px >= c.x + c.w || px < 0 || px >= fb->width)
                continue;
            for (int y = y1 - 8; y <= y1; y++)
                if (y >= c.y && y < c.y + c.h && y >= 0 && y < fb->height) {
                    uint16_t *q = &fb->pixels[y * fb->width + px];
                    *q = blend565(0xFFFFu, *q, al);
                }
        } else if ((h >> 24 & 3u) == 0) {
            int pic = (t - PR_BOARD_RAIN_FALL_MS) / PR_BOARD_RAIN_SPLASH_MS, flip = h >> 26 & 1u ? -1 : 1;
            for (size_t k = 0; k < sizeof SPLASH / sizeof SPLASH[0]; k++) {
                int x = px + flip * SPLASH[k].x, y = py - SPLASH[k].y;
                if (SPLASH[k].pic != pic || x < c.x || x >= c.x + c.w || y < c.y || y >= c.y + c.h || x < 0 || y < 0 || x >= fb->width ||
                    y >= fb->height)
                    continue;
                uint16_t *q = &fb->pixels[y * fb->width + x];
                *q = blend565(0xFFFFu, *q, SPLASH[k].strong ? 9 : 5);
            }
        }
    }
}

#define PR_BASE_WIDTH 640
static void draw_item(const PrBoard *b, const Item *it, PrFrame *fb, PrRect clip)
{
    PrRect r = rect_clip(it->r, clip);
    if (r.w <= 0)
        return;
    if (it->kind == ITEM_PIT) {
        Item row = *it;
        row.kind = ITEM_IMAGE;
        row.health = row.max_health = 0;
        for (int y = r.y; y < r.y + r.h; y++) {
            int half = (it->max_health - y) * STEP_X / STEP_Y;
            if (half > 0)
                draw_item(b, &row, fb, rect_clip(r, (PrRect){ it->health - half, y, 2 * half, 1 }));
        }
    } else if (it->kind == ITEM_IMAGE) {
        GdImage im;
        int plain = !it->max_health && !it->tint; /* not mirrored, no tint: nearly all */
        int multiplied = !it->max_health && it->tint && !(it->tint & (TINT_FLAT | TINT_MIX)) && r.w <= PR_BASE_WIDTH;
        int faint = it->health > 0 && it->health < 16 ? it->health : 0; /* a fade: smoke, sparks, what sinks */
        int flat = !it->max_health && it->tint & TINT_FLAT && !(it->tint & TINT_MIX);
        uint16_t row[PR_BASE_WIDTH + 8];
        gd_pack_image_at(b->pack, it->image, &im);
        if (im.flags & GD_IMAGE_ALPHA4) {
            int st = (im.width + 1) / 2;
            for (int y = r.y; y < r.y + r.h; y++) {
                int sy = it->src_y + (y - it->r.y);
                const uint16_t *src = im.pixels + sy * im.width;
                const uint8_t *mask = im.mask + sy * st;
                uint16_t *dst = fb->pixels + y * fb->width;
                if (plain) {
                    if (faint)
                        pr_row_faint4(dst + r.x, src, mask, it->src_x + r.x - it->r.x, r.w, faint);
                    else
                        pr_row_mask4(dst + r.x, src, mask, it->src_x + r.x - it->r.x, r.w);
                    continue;
                }
                if (flat) {
                    pr_row_flat4(dst + r.x, mask, it->src_x + r.x - it->r.x, r.w, (uint16_t)it->tint, faint ? 16u * (unsigned)faint : 256u);
                    continue;
                }
                if (multiplied) { /* the row in its colour, then as a plain one */
                    int sx0 = it->src_x + r.x - it->r.x;
                    pr_row_mul(row + (sx0 & 1), src + sx0, r.w, it->tint);
                    if (faint)
                        pr_row_faint4(dst + r.x, row, mask + (sx0 >> 1), sx0 & 1, r.w, faint);
                    else
                        pr_row_mask4(dst + r.x, row, mask + (sx0 >> 1), sx0 & 1, r.w);
                    continue;
                }
                for (int x = r.x; x < r.x + r.w; x++) {
                    int sx = it->src_x + (it->max_health ? it->r.x + it->r.w - 1 - x : x - it->r.x);
                    unsigned a = sx & 1 ? mask[sx >> 1] & 15u : mask[sx >> 1] >> 4;
                    if (a == 0)
                        continue;
                    if (it->tint & TINT_FLAT) /* a silhouette: not the soft shadow in the art */
                        a = a >= 12 ? 15 : 0;
                    uint16_t c = it->tint ? tinted(src[sx], it->tint) : src[sx];
                    dst[x] = it->health > 0 ? pr_blend256(c, dst[x], pr_alpha256(c, a) * (unsigned)it->health >> 4) : blend565(c, dst[x], a);
                }
            }
            return;
        }
        int stride = (im.width + 7) / 8;
        for (int y = r.y; y < r.y + r.h; y++) {
            int sy = it->src_y + (y - it->r.y);
            const uint16_t *src = im.pixels + sy * im.width;
            const uint8_t *mask = im.mask + sy * stride;
            uint16_t *dst = fb->pixels + y * fb->width;
            if (plain && it->health <= 0) {
                pr_row_mask1(dst + r.x, src, mask, it->src_x + r.x - it->r.x, r.w);
                continue;
            }
            if (flat) {
                pr_row_flat1(dst + r.x, mask, it->src_x + r.x - it->r.x, r.w, (uint16_t)it->tint,
                             it->health > 0 ? pr_alpha256((uint16_t)it->tint, (unsigned)it->health * 15u / 16u) : 256u);
                continue;
            }
            if (multiplied && it->health <= 0) {
                int sx0 = it->src_x + r.x - it->r.x;
                pr_row_mul(row + (sx0 & 7), src + sx0, r.w, it->tint);
                pr_row_mask1(dst + r.x, row, mask + (sx0 >> 3), sx0 & 7, r.w);
                continue;
            }
            for (int x = r.x; x < r.x + r.w; x++) {
                int sx = it->src_x + (it->max_health ? it->r.x + it->r.w - 1 - x : x - it->r.x);
                if (mask[sx >> 3] & (0x80u >> (sx & 7))) {
                    uint16_t c = it->tint ? tinted(src[sx], it->tint) : src[sx];
                    dst[x] = it->health > 0 ? blend565(c, dst[x], (unsigned)it->health * 15u / 16u) : c;
                }
            }
        }
    } else if (it->kind == ITEM_HALO) {
        GdImage im;
        gd_pack_image_at(b->pack, it->image, &im);
        static const int hx[5] = { 0, -1, 1, 0, 0 }, hy[5] = { 0, 0, 0, -1, 1 };
        for (int y = r.y; y < r.y + r.h; y++)
            for (int x = r.x; x < r.x + r.w; x++) {
                int on = 0;
                for (int k = 0; k < 5 && !on; k++) {
                    int sx = x - it->r.x - 1 + hx[k], sy = y - it->r.y - 1 + hy[k];
                    if (sx < 0 || sy < 0 || sx >= im.width || sy >= im.height)
                        continue;
                    if (im.flags & GD_IMAGE_ALPHA4) {
                        uint8_t m = im.mask[sy * ((im.width + 1) / 2) + (sx >> 1)];
                        on = (sx & 1 ? m & 15 : m >> 4) >= 12;
                    } else
                        on = im.mask[sy * ((im.width + 7) / 8) + (sx >> 3)] >> (7 - (sx & 7)) & 1;
                }
                uint16_t *q = &fb->pixels[y * fb->width + x];
                if (on)
                    *q = blend565(0xFFE0u, *q, (unsigned)it->health * 15u / 16u);
            }
    } else if (it->kind == ITEM_PIPS) {
        int pw = it->image > 0 ? it->image : pip_w(3);
        PrRect f = it->r;
        int gold = (int)(it->tint & ~PIPS_ARMOR);
        if (it->tint & PIPS_ARMOR) { /* an armored unit: black, (189, 190, 189), then dark grey for the white (VM video 2026-12-23 05:20:57) */
            fill(fb, rect_clip(f, r), 0x0000u);
            fill(fb, rect_clip((PrRect){ f.x + 1, f.y + 1, f.w - 2, f.h - 2 }, r), 0xBDF7u);
            f = (PrRect){ f.x + 2, f.y + 2, f.w - 4, f.h - 4 };
        }
        fill(fb, rect_clip(f, r), it->tint & PIPS_ARMOR ? 0x4228u : 0xFFFFu);                          /* white frame */
        fill(fb, rect_clip((PrRect){ f.x + 1, f.y + 1, f.w - 2, f.h - 2 }, r), 0x0000u); /* black */
        for (int i = 0; i < it->max_health; i++) {
            PrRect p = { f.x + 2 + i * (pw + PIP_GAP), f.y + 2, pw, PIP_H };
            /* src_x: the health before the attack; src_y: the pulse, or the
               red just after it (the game's colours, measured 2026-12-21) */
            uint16_t c = i < it->health ? 0x37E6u /* (49, 255, 49) */ : COLOR_PIP_OFF;
            if (gold && i < it->health && i + 1 >= gold)
                c = 0xFFE6u; /* just healed: (255, 255, 49) */
            if (i >= it->health && i < it->src_x && it->src_y >= 32) {
                int f = 47 - it->src_y; /* 15 red .. 0 off */
                c = (uint16_t)((2 + 29 * f / 15) << 11 | (3 + 9 * f / 15) << 5 | (2 + 4 * f / 15));
            } else if (i >= it->health && i < it->src_x && it->src_y > 0) {
                int f = it->src_y - 1; /* (16, 65, 16) .. (41, 205, 41) */
                c = (uint16_t)((2 + 3 * f / 15) << 11 | (16 + 35 * f / 15) << 5 | (2 + 3 * f / 15));
            }
            fill(fb, rect_clip(p, r), c);
        }
    } else if (it->kind == ITEM_RHOMB) { /* a tile's outline: 3/4 of the alpha, 1/4 on the rows beside it */
        for (int x = it->r.x; x < it->r.x + it->r.w; x++) {
            int dx = x < it->r.x + STEP_X ? it->r.x + STEP_X - 1 - x : x - it->r.x - STEP_X, d = dx * STEP_Y / STEP_X;
            for (int q = 0; q < 6; q++) {
                int y = it->r.y + 1 + (q < 3 ? d : 2 * STEP_Y - 1 - d) + q % 3 - 1;
                if (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h || x < 0 || y < 0 || x >= fb->width || y >= fb->height)
                    continue;
                uint16_t *px = &fb->pixels[y * fb->width + x];
                *px = blend565((uint16_t)it->tint, *px, (unsigned)(it->health * (q % 3 == 1 ? 12 : 4) * 15 / 256));
            }
        }
    } else if (it->kind == ITEM_FLAKES) { /* image: the tile, src_x: the age in 40 ms, health: how strong */
        PrRect c = rect_clip(it->r, r);
        for (int k = 0; k < PR_BOARD_SNOW_FLAKES; k++) {
            uint32_t h = mix((uint32_t)(it->image * 32 + k) * 2654435761u, 0x50F1u);
            if (it->src_x < (int)(h >> 27)) /* they start within 1.2 s */
                continue;
            int px = it->r.x + (int)((h % 997u + (uint32_t)(it->src_x * ((int)(h >> 8 & 3) - 1) * 2 / 5 + 9970)) % (uint32_t)it->r.w);
            int py = it->r.y + (int)((h / 997u + (uint32_t)(it->src_x * 6 / 5)) % (uint32_t)it->r.h);
            for (int dy = 0; dy < 2; dy++)
                for (int dx = 0; dx < 1 + (int)(h >> 11 & 1); dx++)
                    if (px + dx >= c.x && px + dx < c.x + c.w && py + dy >= c.y && py + dy < c.y + c.h && px + dx >= 0 && py + dy >= 0 &&
                        px + dx < fb->width && py + dy < fb->height) {
                        uint16_t *q = &fb->pixels[(py + dy) * fb->width + px + dx];
                        *q = blend565((h >> 12 & 1) ? 0xFFFFu : 0xBE59u, *q, (unsigned)it->health);
                    }
        }
    } else if (it->kind == ITEM_RAIN) {
        draw_rain(fb, it, rect_clip(it->r, r));
    } else if (it->kind == ITEM_COORD) {
        /* the character upright in a small picture, then column by column
           along the side's slope (bold: drawn twice, the game's weight): a
           black edge of 1 pixel, white ink */
        enum { CW = 40, CH = 40 };
        const PrFont *f = b->coord_font;
        uint16_t px[CW * CH];
        memset(px, 0, sizeof px);
        PrFrame t = { px, CW, CH };
        char s[2] = { (char)it->image, 0 };
        pr_font_draw(&t, f, 1 - it->src_y, 1 - f->cap_top, s, 0xFFFFu, (PrRect){ 0, 0, CW, CH });
        pr_font_draw(&t, f, 2 - it->src_y, 1 - f->cap_top, s, 0xFFFFu, (PrRect){ 0, 0, CW, CH });
        int gh = f->ascent - f->cap_top + 2, rise = it->r.w * STEP_Y / STEP_X;
        for (int c2 = 0; c2 < it->r.w && c2 < CW; c2++)
            for (int q = 0; q < gh && q < CH; q++) {
                int dy = c2 * STEP_Y / STEP_X, xx = it->r.x + c2, yy = it->r.y + q + (it->src_x ? rise - dy : dy);
                unsigned ink = px[q * CW + c2] >> 5 & 63, edge = 0;
                for (int k = 0; k < 9; k++) {
                    int ex = c2 + k % 3 - 1, ey = q + k / 3 - 1;
                    if (ex >= 0 && ey >= 0 && ex < CW && ey < CH && (px[ey * CW + ex] >> 5 & 63u) > edge)
                        edge = px[ey * CW + ex] >> 5 & 63u;
                }
                if (edge < 32 || xx < r.x || xx >= r.x + r.w || yy < r.y || yy >= r.y + r.h || xx < 0 || yy < 0 || xx >= fb->width ||
                    yy >= fb->height)
                    continue;
                fb->pixels[yy * fb->width + xx] = (uint16_t)(ink >> 1 << 11 | ink << 5 | ink >> 1);
            }
    } else if (it->kind == ITEM_SHADOW) {
        /* 43 % black ((189, 203, 231) -> (107, 109, 123)), no corners */
        for (int dy = 0; dy < it->r.h; dy++)
            for (int dx = 0; dx < it->r.w; dx++) {
                int xx = it->r.x + dx, yy = it->r.y + dy;
                if (((dx == 0 || dx == it->r.w - 1) && (dy == 0 || dy == it->r.h - 1)) || xx < r.x || xx >= r.x + r.w || yy < r.y ||
                    yy >= r.y + r.h || xx < 0 || yy < 0 || xx >= fb->width || yy >= fb->height)
                    continue;
                uint16_t *q = &fb->pixels[yy * fb->width + xx];
                *q = (uint16_t)(((*q >> 11) * 9 / 16) << 11 | ((*q >> 5 & 63) * 9 / 16) << 5 | ((*q & 31) * 9 / 16));
            }
    } else if (it->kind == ITEM_ARC) {
        /* dots along a parabola from the target back to the start: the first at
           the target, then one each 16 px of its length, none on the start
           (preview recording 2026-12-21: the 9 dots of Ranged_Defensestrike,
           mean error 0.8 px, height 12 + 61 * 4t(1 - t); 7 px with a dark edge) */
        int sx = it->r.x + it->src_x, sy = it->r.y + it->src_y, ex = it->r.x + it->health, ey = it->r.y + it->max_health;
        double len = BY(16), lx = ex - 1, ly = ey - BY(12);
        for (int k = 64; k >= 3; k--) {
            double px = sx + (ex - sx) * k / 64.0 - 1;
            double py = sy + (ey - sy) * k / 64.0 - BY(12) - it->image * (61.0 / 66.0) * 4.0 * k * (64 - k) / 4096.0;
            len += sqrt((px - lx) * (px - lx) + (py - ly) * (py - ly));
            lx = px;
            ly = py;
            if (len < BY(16))
                continue;
            len -= BY(16);
            int cx = (int)(px + 0.5), cy = (int)(py + 0.5);
            for (int dy = -ARC_DOT; dy <= ARC_DOT; dy++)
                for (int dx = -ARC_DOT; dx <= ARC_DOT; dx++) {
                    int xx = cx + dx, yy = cy + dy, d2 = dx * dx + dy * dy, edge = d2 > 14;
                    if (d2 > 24 || xx < r.x || xx >= r.x + r.w || yy < r.y || yy >= r.y + r.h || xx < 0 || yy < 0 ||
                        xx >= fb->width || yy >= fb->height)
                        continue;
                    fb->pixels[yy * fb->width + xx] = edge ? 0x2100u : it->tint ? (uint16_t)it->tint : 0xFFE6u; /* (255, 255, 49); queued: pink */
                }
        }
    } else if (it->kind == ITEM_LABEL && it->image == 1) {
        /* the speech bubble: white box, black edge, black text */
        const PrFont *bf = (const PrFont *)b->bubble_font;
        fill(fb, rect_clip(it->r, r), 0x0000u);
        fill(fb, rect_clip((PrRect){ it->r.x + 1, it->r.y + 1, it->r.w - 2, it->r.h - 2 }, r), 0xFFFFu);
        for (int l = 0; l < 2 && b->bubble[l][0]; l++) {
            int lw = pr_font_width(bf, b->bubble[l]);
            pr_font_draw(fb, bf, it->r.x + (it->r.w - lw) / 2, it->r.y + 1 + l * (bf->height - 2) - bf->cap_top / 2,
                         b->bubble[l], 0x0000u, rect_clip(it->r, r));
        }
    } else if (it->kind == ITEM_LABEL && it->image == 2) {
        /* an attack order number (src_x): dark box, red edge, red digits (the
           game picture 2026-11-13: red numbers beside the Vek) */
        char num[12];
        snprintf(num, sizeof num, "%d", it->src_x > 0 ? it->src_x : 0);
        fill(fb, rect_clip(it->r, r), 0xF186u);
        fill(fb, rect_clip((PrRect){ it->r.x + 1, it->r.y + 1, it->r.w - 2, it->r.h - 2 }, r), 0x2104u);
        pr_font_draw(fb, b->label_font, it->r.x + 3, it->r.y + 1, num, 0xF9E7u, rect_clip(it->r, r));
    } else if (it->kind == ITEM_LABEL && it->image >= 16) {
        static const uint16_t col[PR_ALERT_COLORS] = { 0xFA08u, 0xEF5Du, 0x47E8u, 0xFD48u /* FIRE DAMAGE */, 0xEE7Fu /* PSION ATTACK */,
                                                       0xFF94u /* ELECTRIC DAMAGE (VM lab 2026-12-26) */ };
        const PrFont *f = (const PrFont *)b->label_font;
        int k = it->image % 16, kind = it->image / 16, see = alert_strength(b, k, kind == 2 ? PR_ALERT_PEOPLE_MS : b->alert[k].until - b->alert[k].from);
        uint16_t c = col[(b->alert[k].style & 7) % PR_ALERT_COLORS];
        if (kind == 1)
            draw_label(f, b->alert[k].text, c, see, (b->alert[k].style & PR_ALERT_BUILDING) != 0, fb, it, r);
        else if (kind == 3)
            draw_bracket(fb, it, c, see, r);
        else {
            char num[12];
            snprintf(num, sizeof num, "%d", it->src_x > 0 ? it->src_x : 0);
            int mid = it->r.x + it->r.w / 2, h = f->ascent - f->cap_top;
            edged_text(fb, f, mid - pr_font_width(f, num) / 2, it->r.y + BY(9) + h / 2, num, c, see, rect_clip(it->r, r));
            edged_text(fb, f, mid - pr_font_width(f, b->alert_people) / 2, it->r.y + BY(20) + h / 2, b->alert_people, c, see, rect_clip(it->r, r));
        }
    } else if (it->kind == ITEM_LABEL) {
        if (b->label_white == 3 || it->image == 3) {
            const char *txt = it->image == 3 ? b->xp[it->src_x].text : b->label;
            /* no box: light grey text with a dark edge, on the unit's health
               bar (game burst 033105_10: "+2 XP" over a killed Firefly) */
            static const int ex[8] = { -1, 0, 1, -1, 1, -1, 0, 1 }, ey[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
            int see = it->image == 3 && it->health > 0 && it->health < 15 ? it->health : 15;
            for (int k = 0; k < 8; k++)
                pr_font_draw_see(fb, b->label_font, it->r.x + 3 + ex[k], it->r.y + 1 + ey[k], txt, 0x18E3u, (see * see + 14) / 15, rect_clip(it->r, r));
            pr_font_draw_see(fb, b->label_font, it->r.x + 3, it->r.y + 1, txt, 0xD69Au, see, rect_clip(it->r, r));
        } else
            draw_label((const PrFont *)b->label_font, b->label, b->label_white == 1 ? 0xEF5Du : b->label_white == 2 ? 0x47E8u : 0xFA08u /* (255, 65, 66) */,
                       15, 0, fb, it, r);
    } else if (it->kind == ITEM_CURVE) {
        /* a quadratic curve, start (src_x, src_y), end (health, max_health),
           in the item's rectangle; the control point 12 px above the middle;
           3 px pink over a 5 px dark edge */
        int sx = it->r.x + it->src_x, sy = it->r.y + it->src_y, ex = it->r.x + it->health, ey = it->r.y + it->max_health;
        int cx = (sx + ex) / 2, cy = (sy + ey) / 2 - 12;
        for (int pass = 0; pass < 2; pass++) {
            int rad = pass == 0 ? 2 : 1;
            uint16_t c = pass == 0 ? 0x3082u : 0xF411u; /* dark red edge, (244, 128, 136) */
            for (int k = 0; k <= 32; k++) {
                int t = k * 8, u = 256 - t; /* t / 256 */
                int px = (u * u * sx + 2 * u * t * cx + t * t * ex) >> 16;
                int py = (u * u * sy + 2 * u * t * cy + t * t * ey) >> 16;
                for (int dy = -rad; dy <= rad; dy++)
                    for (int dx = -rad; dx <= rad; dx++) {
                        int x = px + dx, y = py + dy;
                        if (dx * dx + dy * dy <= rad * rad + rad && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h &&
                            x >= 0 && y >= 0 && x < fb->width && y < fb->height)
                            fb->pixels[y * fb->width + x] = c;
                    }
            }
        }
    } else if (it->kind == ITEM_CHEVRON) {
        /* the game's marker, 12 x 11, pixel by pixel, with its olive glow
           (preview recording 2026-12-22, Passive_Ammo, full size): the white
           diamond while the unit can still move, the V alone after its move
           (battle picture 2026-12-22, lab: Pawn:GetMoveSpeed 3 and 0) */
        static const char *const rows[11] = { "...OOOOOO...", "...OWWWWO...", "OOOOWWWWOOOO", "OYYOOWWOOYYO", "OYYO.OO.OYYO", "OYYYO..OYYYO",
                                              ".OYYYOOYYYO.", "..OYYYYYYO..", "...OYYYYO...", "....OYYO....", ".....OO....." };
        static const char *const bare[4] = { "............", "............", "OOOO....OOOO", "OYYO....OYYO" };
        for (int yy = -CHEV_GLOW; yy < 11 + CHEV_GLOW; yy++)
            for (int xx = -CHEV_GLOW; xx < 12 + CHEV_GLOW; xx++) {
                int x = it->r.x + CHEV_GLOW + xx, y = it->r.y + CHEV_GLOW + yy;
                if (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h)
                    continue;
                char k = yy < 0 || yy > 10 || xx < 0 || xx > 11 ? '.' : it->health && yy < 4 ? bare[yy][xx] : rows[yy][xx];
                if (k == '.' && it->health && yy == 4 && (xx == 5 || xx == 6))
                    k = '.';
                uint16_t *q = &fb->pixels[y * fb->width + x];
                if (k == '.') { /* the glow: strongest at the V */
                    int ddx = abs(2 * xx - 11), low = 10 - ddx / 2, dy = yy < 2 ? 2 - yy : yy > low ? yy - low : 0, ex = ddx > 11 ? (ddx - 11) / 2 : 0;
                    int d = dy > ex ? dy + ex / 2 : ex + dy / 2;
                    if (d <= CHEV_GLOW)
                        *q = blend565(0x3180u, *q, (unsigned)((CHEV_GLOW + 1 - d) * 11 / (CHEV_GLOW + 1)));
                } else
                    *q = k == 'O' ? 0x0000u : k == 'W' ? 0xCFBDu : 0xFFE6u;
            }
    } else if (it->kind == ITEM_MARK && it->health == PR_MARK_SELECTED) {
        /* the selected unit's tile: a band along its edge, from 2 rows outside
           to 4.5 rows inside (game's pixels), cut at the tile's width; (65,
           228, 65) (VM lab 2026-12-26, edge pictures with and without) */
        const int out = 2 * STEP_X * STEP_Y + STEP_X * 46 / 10, in = 2 * STEP_X * STEP_Y - STEP_X * 102 / 10;
        const int mid = it->r.y + it->r.h / 2, cx = it->r.x + STEP_X;
        for (int y = it->r.y > r.y ? it->r.y : r.y; y < it->r.y + it->r.h && y < r.y + r.h; y++) {
            if (it->max_health && y < mid - BY(4))
                continue;
            for (int x = it->r.x > r.x ? it->r.x : r.x; x < it->r.x + it->r.w && x < r.x + r.w; x++) {
                int v = abs(2 * (y - mid) + 1) * STEP_X + abs(2 * (x - cx) + 1) * STEP_Y;
                uint16_t *px = &fb->pixels[y * fb->width + x];
                if (v <= out && v > in)
                    *px = it->max_health ? blend565(0x4728u, *px, 14) : blend565(k_mark_color[PR_MARK_SELECTED], *px, 12);
            }
        }
    } else if (it->kind == ITEM_MARK) {
        /* the tile's top face (56 x 42 diamond): the colour at 40 % over the
           floor and a lighter 1-pixel edge (the game's move range, picture
           2026-11-11 01:2x: a green tint and a light green border); the
           selected tile: only its edge, in yellow (the game's selection) */
        uint16_t c = k_mark_color[it->health];
        /* the selected tile and the attack's hit tiles: only their edge (the
           game's yellow outlines; tester 2026-11-11: thick outline, no fill) */
        int sel = it->max_health || it->health == PR_MARK_ENEMY || it->health == PR_MARK_OUTLINE; /* outline only: the selected enemy's red (video 0601_083), the moving train's yellow */
        int cr = c >> 11, cg = (c >> 5) & 63, cb = c & 31;
        int al = mark_alpha(it->health);
        uint16_t edge = al ? c : (uint16_t)(((cr + (31 - cr) / 2) << 11) | ((cg + (63 - cg) / 2) << 5) | (cb + (31 - cb) / 2));
        for (int row = 0; row < 2 * STEP_Y; row++) {
            int d = row < STEP_Y ? row : 2 * STEP_Y - 1 - row;
            int hw = (d * STEP_X + STEP_X / 2) / STEP_Y;
            int y = it->r.y + row, cx = it->r.x + STEP_X;
            if (y < r.y || y >= r.y + r.h)
                continue;
            for (int x = cx - hw; x < cx + hw; x++) {
                if (x < r.x || x >= r.x + r.w)
                    continue;
                uint16_t *px = &fb->pixels[y * fb->width + x];
                /* which edge this pixel is on: left / right, upper / lower half */
                /* the yellow boxes 2 rows thick, the range edges 1 (the game: 1 px
                   at 1:1, seen at 2x in its window; tester 2026-11-11: thick) */
                int ew = it->health == PR_MARK_ACTING || it->health == PR_MARK_OUTLINE ? 6 /* video 1328_001: 6 px, (253, 66, 66) */
                         : sel ? 4 : 2;
                int upper = row < STEP_Y, left = x < cx - hw + ew, right = x >= cx + hw - ew;
                int side = left ? (upper ? 1 : 8) : right ? (upper ? 2 : 4) : 0;
                if (ew == 6 && !(it->image & side)) { /* where two marked tiles meet: each edge's band goes on to the next tile */
                    int up = (row * STEP_X + STEP_X / 2) / STEP_Y, lo = ((2 * STEP_Y - 1 - row) * STEP_X + STEP_X / 2) / STEP_Y;
                    side = it->image & ((x < cx - up + ew ? 1 : 0) | (x >= cx + up - ew ? 2 : 0) | (x >= cx + lo - ew ? 4 : 0) | (x < cx - lo + ew ? 8 : 0));
                }
                int shade = it->health == PR_MARK_UNIT_PLAYER || it->health == PR_MARK_UNIT_ENEMY || it->health == PR_MARK_HURT || it->health == PR_MARK_HURT_SELF ||
                            it->health == PR_MARK_HURT_OWN || it->health == PR_MARK_HURT_OWN_SELF;
                int is_edge = side && (it->image & side) && it->health != PR_MARK_ATTACKER && !shade;
                if (is_edge)
                    *px = it->health == PR_MARK_ACTING ? 0xFA08u : it->health == PR_MARK_ENEMY || it->health == PR_MARK_OUTLINE ? c : sel ? COLOR_CURSOR : edge;
                else if (!sel) {
                    int pr = *px >> 11, pg = (*px >> 5) & 63, pb = *px & 31;
                    if (it->health == PR_MARK_BASE_PLAYER || it->health == PR_MARK_BASE_ENEMY)
                        *px = it->health == PR_MARK_BASE_PLAYER /* 12/25 of (22.5, 47.2, 19.5) or (18.0, 37.8, 22.8), fitted over 71000 points of 946 pictures */
                                  ? (uint16_t)((pr * 13 + 276) / 25 << 11 | (pg * 13 + 570) / 25 << 5 | (pb * 13 + 240) / 25)
                                  : (uint16_t)((pr * 13 + 222) / 25 << 11 | (pg * 13 + 462) / 25 << 5 | (pb * 13 + 279) / 25);
                    else if (it->health == PR_MARK_DEPLOY_REACH && abs(x * 2 + 1 - cx * 2) * STEP_Y + abs(row * 2 + 1 - STEP_Y * 2) * STEP_X < STEP_X * STEP_Y * 96 / 100)
                        *px = (uint16_t)(((pr * 3 + 12 + 2) / 4) << 11 | ((pg * 3 + 55 + 2) / 4) << 5 | ((pb * 3 + 12 + 2) / 4));
                    else if (al) {
                        int ia = 256 - al;
                        *px = (uint16_t)(((pr * ia + cr * al + 128) >> 8) << 11 | ((pg * ia + cg * al + 128) >> 8) << 5 | ((pb * ia + cb * al + 128) >> 8));
                    }
                    else if (shade)
                        *px = (uint16_t)(((pr + cr) / 2) << 11 | ((pg + cg) / 2) << 5 | ((pb + cb) / 2));
                    else
                        *px = (uint16_t)(((pr * 3 + cr * 2) / 5) << 11 | ((pg * 3 + cg * 2) / 5) << 5 | ((pb * 3 + cb * 2) / 5));
                }
            }
        }
    } else {
        /* the game's controller cursor (game pictures with a controller,
           2026-11-11): four yellow marks at the tile's corners pointing
           outward: ^ at the top, > right, v bottom, < left; ours inside the
           56 x 42 top face, 2 px thick, a dark edge */
        int cx = it->r.x + STEP_X, top = it->r.y, bot = it->r.y + 2 * STEP_Y - 1, my = it->r.y + STEP_Y;
        int lx = it->r.x, rx = it->r.x + 2 * STEP_X - 1;
        /* 3 px thick, 6 long (tester 2026-12-09: "the yellow tile selection
           indicator is thicker in the base game"; was 2 and 5) */
        for (int pass = it->health ? 1 : 0; pass < 2; pass++) /* the half seen one: no dark line */
            for (int k = 0; k < 6; k++)
                for (int t = 0; t < 3; t++) {
                    /* (dx, dy) along each arm, t the thickness */
                    int pts[8][2] = { { cx - k, top + 3 + k / 2 + t }, { cx + k, top + 3 + k / 2 + t },
                                      { cx - k, bot - 3 - k / 2 - t }, { cx + k, bot - 3 - k / 2 - t },
                                      { lx + 4 + k + t, my - k / 2 }, { lx + 4 + k + t, my + k / 2 },
                                      { rx - 4 - k - t, my - k / 2 }, { rx - 4 - k - t, my + k / 2 } };
                    for (int q = 0; q < 8; q++)
                        for (int e = pass == 0 ? -1 : 0; e <= (pass == 0 ? 1 : 0); e++) {
                            int x = pts[q][0] + (q >= 4 ? 0 : e), y = pts[q][1] + (q >= 4 ? e : 0);
                            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h && x >= 0 && y >= 0 &&
                                x < fb->width && y < fb->height)
                                fb->pixels[y * fb->width + x] = it->health ? blend565(pass == 0 ? 0x2100u : COLOR_CURSOR, fb->pixels[y * fb->width + x], (unsigned)it->health)
                                                                           : pass == 0 ? 0x2100u : COLOR_CURSOR;
                        }
                }
    }
}

/* tile_draw, and for a tile that sinks the two parts: first what sinks, all
   on the floor's layer (the tiles in front cover it), weaker and weaker;
   then what stays in its place (smoke, a unit in the air) */
static void tile_draw_all(const PrBoard *b, const GcState *st, int x, int y, GcPoint cursor, int mark, TileDraw *td,
                          const uint8_t *marks)
{
    int slot, dy;
    if (tdrop_at(b, x, y, &slot, &dy) != 2) {
        tile_draw(b, st, x, y, cursor, mark, td, marks, PART_ALL);
        return;
    }
    TileDraw sunk;
    tile_draw(b, st, x, y, cursor, mark == PR_MARK_DANGER ? mark : 0, &sunk, marks, PART_SINKS);
    tile_draw(b, st, x, y, cursor, mark == PR_MARK_DANGER ? 0 : mark, td, marks, PART_STAYS);
    int a = 16 - (int)((b->time_ms - b->tdrop[slot].start) * 16u / PR_BOARD_DROP_MS), n = 0;
    a = a < 1 ? 1 : a;
    TileDraw all;
    all.sig = mix(mix(sunk.sig, td->sig), 0xD20Bu + (uint32_t)a);
    for (int l = 0; l < LAYER_COUNT; l++)
        for (int i = 0; i < sunk.n; i++)
            if (sunk.layer[i] == l && sunk.it[i].kind == ITEM_IMAGE) {
                all.it[n] = sunk.it[i];
                if (a < 16) {
                    int own = sunk.it[i].health > 0 ? sunk.it[i].health : 16;
                    all.it[n].health = (own * a + 15) / 16;
                }
                all.layer[n++] = LAYER_FLOOR;
            }
    for (int i = 0; i < td->n && n < ITEMS_MAX; i++) {
        all.it[n] = td->it[i];
        all.layer[n++] = td->layer[i];
    }
    all.n = n;
    *td = all;
}

int pr_board_tile_pieces(const PrBoard *b, const GcState *st, int x, int y, PrTilePiece *out, int max)
{
    static GcState bare; /* the tile without its unit */
    TileDraw td;
    int n = 0;
    if (x < 0 || y < 0 || x >= st->width || y >= st->height)
        return 0;
    bare = *st;
    bare.pawn_count = 0;
    units_note(&bare);
    tile_draw(b, &bare, x, y, (GcPoint){ -1, -1 }, PR_MARK_NONE, &td, NULL, PART_ALL);
    int ax = b->origin_x + STEP_X * (x - y), ay = b->origin_y + STEP_Y * (x + y);
    for (int l = LAYER_FLOOR; l <= LAYER_FX; l++)
        for (int i = 0; i < td.n && n < max; i++) {
            const Item *it = &td.it[i];
            if (td.layer[i] != l || it->kind != ITEM_IMAGE || it->image < 0)
                continue;
            GdImage im;
            gd_pack_image_at(b->pack, it->image, &im);
            if (strstr(im.name, "/icons/") || strstr(im.name, "tile_icon/") || strstr(im.name, "_smoke.png"))
                continue; /* icons, the environment's marks, puffs */
            out[n++] = (PrTilePiece){ it->image, it->r.x - ax, it->r.y - ay, it->r.w ? it->src_x / it->r.w : 0, it->r.w ? im.width / it->r.w : 1 };
        }
    return n;
}

/* The backdrop and the board's shadow in clip. The shadow always: a rule that
   left it out under the tiles made open pixels at tile corners flicker
   (2026-12-24). */
static void draw_back(const PrBoard *b, const GcState *st, PrFrame *fb, PrRect clip)
{
    if (b->background == PR_BACKDROP_RESIST && b->resist_bg >= 0) { /* window art: every second pixel */
        GdImage im, wb;
        int mixed = b->resist_mix > 0 && b->resist_mix < 4 && b->warning_bg >= 0;
        gd_pack_image_at(b->pack, b->resist_bg, &im);
        if (mixed)
            gd_pack_image_at(b->pack, b->warning_bg, &wb);
        for (int y = clip.y; y < clip.y + clip.h; y++)
            for (int x = clip.x; x < clip.x + clip.w; x++) {
                uint16_t g = im.pixels[(y * 2 % im.height) * im.width + x * 2 % im.width];
                fb->pixels[y * fb->width + x] = mixed ? blend565(g, wb.pixels[(y % wb.height) * wb.width + x % wb.width], b->resist_mix * 4u) : g;
            }
    } else if (b->background == PR_BACKDROP_ENEMY && b->warning_bg >= 0 && b->wall[0][0] < 0) {
        /* the enemy turn: the game's WARNING pattern, repeated (game
           picture 2026-11-11: combat/background_warning.png, halved) */
        GdImage im;
        gd_pack_image_at(b->pack, b->warning_bg, &im);
        for (int y = clip.y; y < clip.y + clip.h; y++)
            for (int x = clip.x; x < clip.x + clip.w; x++)
                fb->pixels[y * fb->width + x] = im.pixels[(y % im.height) * im.width + x % im.width];
    } else
        fill(fb, clip, b->wall[0][0] >= 0 && (b->background == PR_BACKDROP || b->background == PR_BACKDROP_ENEMY) ? PR_BACKDROP_CAVE : b->background);
    if (b->shadow >= 0 && st->width == 8 && st->height == 8) {
        GdImage im;
        gd_pack_image_at(b->pack, b->shadow, &im);
        Item it = { ITEM_IMAGE, { b->origin_x - BX(226), b->origin_y + BY(40), im.width, im.height }, b->shadow, 0, 0, 0, 0, 0 };
        draw_item(b, &it, fb, clip);
    }
}

/* The tiles' layers from .. to - 1 in clip, layer by layer, in depth order.
   box: each tile's tile_box: most tiles do not meet a small clip. */
static void draw_layers(const PrBoard *b, const GcState *st, const TileDraw *tds, const PrRect *box, PrFrame *fb, PrRect clip, int from, int to)
{
    int w = st->width, h = st->height, order[PR_TILES], n = 0;
    for (int s = 0; s <= w + h - 2; s++)
        for (int x = s < h ? 0 : s - h + 1; x < w && x <= s; x++)
            if (rect_overlap(box[(s - x) * w + x], clip))
                order[n++] = (s - x) * w + x;
    for (int layer = from; layer < to; layer++)
        for (int k = 0; k < n; k++) {
            const TileDraw *td = &tds[order[k]];
            if (b->fall_at[order[k] / w * GC_BOARD_MAX + order[k] % w]) { /* it falls behind the tiles in front of it with all that is on it */
                for (int l = 0; l < LAYER_COUNT && layer == LAYER_FLOOR; l++)
                    for (int i = 0; i < td->n; i++)
                        if (td->layer[i] == l)
                            draw_item(b, &td->it[i], fb, clip);
                continue;
            }
            for (int i = 0; i < td->n; i++)
                if (td->layer[i] == layer)
                    draw_item(b, &td->it[i], fb, clip);
        }
}

/* Rectangles that meet: one, when that draws no more pixels than the two (a
   chain of overlaps grew to the whole board, 2026-12-24); then the cheapest
   pairs until there are at most max. Each rectangle is drawn complete, so an
   overlap is only drawn twice. */
int pr_rects_join(PrRect *r, int n, int max)
{
    for (;;) {
        long best = 0;
        int ba = -1, bb = -1;
        for (int a = 0; a < n; a++)
            for (int c = a + 1; c < n; c++) {
                PrRect u = rect_union(r[a], r[c]);
                long more = (long)u.w * u.h - (long)r[a].w * r[a].h - (long)r[c].w * r[c].h;
                if (ba < 0 || more < best)
                    best = more, ba = a, bb = c;
            }
        if (ba < 0 || (best > 0 && n <= max))
            return n;
        r[ba] = rect_union(r[ba], r[bb]);
        r[bb] = r[--n];
    }
}

void pr_board_set_base(PrBoard *b, PrBase *base)
{
    b->base = base;
    if (base)
        for (int k = 0; k < PR_BASE_STEPS; k++)
            base->step[k].ok = 0, base->step[k].key = 0;
}

/* The ground's picture brought up to date; 0: not to use now (a tile falls;
   the board as a whole changed less than PR_BASE_WAIT_MS ago: a shake or a
   fading backdrop would build it anew for each picture). */
#define PR_BASE_WAIT_MS 100
static int base_update(const PrBoard *b, const GcState *st, const TileDraw *tds, const PrRect *boxes, const PrFrame *fb)
{
    int n = st->width * st->height, water = 0;
    if (!b->base || fb->width * fb->height > PR_BASE_PIXELS || n > PR_TILES)
        return 0;
    for (int i = 0; i < PR_TILES; i++)
        if (b->fall_at[i])
            return 0;
    for (int i = 0; i < n && b->fx_ok[PR_FX_WATER]; i++)
        water |= st->tiles[i].terrain == TERRAIN_WATER;
    const GdAnim *wa = &b->fx[PR_FX_WATER];
    PrBaseStep *last = &b->base->step[b->base->at];
    b->base->at = water ? (int)(b->time_ms / (uint32_t)(wa->time_ms > 0 ? wa->time_ms : 1000) % (uint32_t)(wa->frames > 0 ? wa->frames : 1)) % PR_BASE_STEPS : 0;
    PrBaseStep *c = &b->base->step[b->base->at];
    uint32_t key = 0xBA5Eu;
    const int whole[] = { fb->width, fb->height, st->width, st->height, b->origin_x, b->origin_y, b->background, b->resist_bg, b->resist_mix,
                          b->warning_bg, b->wall[0][0], b->shadow };
    for (size_t i = 0; i < sizeof whole / sizeof whole[0]; i++)
        key = mix(key, (uint32_t)whole[i]);
    if ((!c->ok || key != c->key) && last != c && last->key == key) /* the step before is right but for the water */
        *c = *last;
    if (key != c->key) {
        c->key = key;
        c->since = b->time_ms;
        c->ok = 0;
    }
    if (!c->ok && b->time_ms - c->since < PR_BASE_WAIT_MS)
        return 0;
    PrFrame bf = { c->px, fb->width, fb->height };
    PrRect screen = { 0, 0, fb->width, fb->height }, rects[PR_TILES];
    int nr = 0, all = !c->ok;
    long area = 0;
    for (int i = 0; i < n; i++) {
        uint32_t sig = 1;
        PrRect box = { 0, 0, 0, 0 };
        for (int k = 0; k < tds[i].n; k++) {
            if (tds[i].layer[k] > LAYER_FLOOR)
                continue;
            const Item *it = &tds[i].it[k];
            const int v[] = { tds[i].layer[k], it->kind, it->r.x, it->r.y, it->r.w, it->r.h, it->image, it->src_x, it->src_y, it->health, it->max_health };
            for (size_t q = 0; q < sizeof v / sizeof v[0]; q++)
                sig = mix(sig, (uint32_t)v[q]);
            sig = mix(sig, it->tint);
            box = box.w > 0 ? rect_union(box, it->r) : it->r;
        }
        if (c->ok && sig == c->sig[i])
            continue;
        PrThings now;
        things_of(&tds[i], LAYER_FLOOR, &now);
        PrRect r = all ? box : things_change(&c->things[i], &now, rect_union(c->box[i], box));
        c->things[i] = now;
        c->sig[i] = sig;
        c->box[i] = box;
        r = rect_clip(r, screen);
        if (all || r.w <= 0)
            continue;
        rects[nr++] = r;
        b->base->tiles++;
    }
    nr = pr_rects_join(rects, nr, PR_TILES); /* all water tiles at once: no longer one part as large as the board */
    for (int k = 0; k < nr; k++)
        area += (long)rects[k].w * rects[k].h;
    if (all || area > (long)fb->width * fb->height) {
        rects[0] = screen;
        nr = 1;
        b->base->builds++;
    }
    for (int k = 0; k < nr; k++) {
        draw_back(b, st, &bf, rects[k]);
        draw_layers(b, st, tds, boxes, &bf, rects[k], 0, LAYER_FLOOR + 1);
    }
    c->ok = 1;
    return 1;
}

/* Draw every tile that touches clip, layer by layer, in depth order.
   base: base_update's answer for this picture. */
static void draw_clip(const PrBoard *b, const GcState *st, const TileDraw *tds, const PrRect *boxes, int base, PrFrame *fb, PrRect clip)
{
    if (base) {
        for (int y = clip.y; y < clip.y + clip.h; y++)
            memcpy(fb->pixels + y * fb->width + clip.x, b->base->step[b->base->at].px + y * fb->width + clip.x, (size_t)clip.w * sizeof *fb->pixels);
        draw_layers(b, st, tds, boxes, fb, clip, LAYER_FLOOR + 1, LAYER_COUNT);
        return;
    }
    draw_back(b, st, fb, clip);
    draw_layers(b, st, tds, boxes, fb, clip, 0, LAYER_COUNT);
}

void pr_board_drop_after(PrBoard *b, int32_t id, int delay_ms)
{
    int cap = (int)(sizeof b->drop / sizeof b->drop[0]), k = 0;
    while (k < b->ndrop && b->drop[k].id != id)
        k++;
    if (k == cap)
        k = 0;
    if (k == b->ndrop)
        b->ndrop++;
    b->drop[k].id = id;
    b->drop[k].start = b->time_ms + (uint32_t)delay_ms;
}

void pr_board_drop(PrBoard *b, int32_t id)
{
    pr_board_drop_after(b, id, 0);
}

/* the height of pawn id over its tile (0: landed); u256: the fall's
   progress, -1 before its fall starts (not drawn) */
static int drop_dy(const PrBoard *b, int32_t id, int *u256)
{
    for (int k = 0; k < b->ndrop; k++) {
        if (b->drop[k].id != id)
            continue;
        int32_t t = (int32_t)(b->time_ms - b->drop[k].start);
        if (t < 0) {
            if (u256)
                *u256 = -1;
            return 0;
        }
        if (t >= PR_DROP_MS)
            return 0;
        int u = (int)(t * 256 / PR_DROP_MS);
        if (u256)
            *u256 = u;
        return BY(PR_DROP_H) * (256 - u) * (256 - u) / (256 * 256); /* falling faster */
    }
    return 0;
}

int pr_board_dropping(const PrBoard *b)
{
    for (int k = 0; k < b->ndrop; k++) {
        int32_t t = (int32_t)(b->time_ms - b->drop[k].start);
        if (t < PR_DROP_MS + PR_DROP_SETTLE_MS)
            return 1;
    }
    return 0;
}

void pr_board_rain(PrBoard *b, int x, int y, int w, int h, uint32_t ms)
{
    int k = 0;
    for (int i = 1; i < PR_BOARD_RAINS; i++) /* the oldest */
        if (b->rain[i].until < b->rain[k].until)
            k = i;
    b->rain[k].x = (int8_t)x;
    b->rain[k].y = (int8_t)y;
    b->rain[k].w = (int8_t)w;
    b->rain[k].h = (int8_t)h;
    b->rain[k].start = b->time_ms;
    b->rain[k].until = b->time_ms + ms;
}

void pr_board_snowfall(PrBoard *b, int x, int y, int w, int h, uint32_t ms)
{
    b->snow_x = (int8_t)x;
    b->snow_y = (int8_t)y;
    b->snow_w = (int8_t)w;
    b->snow_h = (int8_t)h;
    b->snow_start = b->time_ms;
    b->snow_until = b->time_ms + ms;
}

void pr_board_shake(PrBoard *b, uint32_t ms)
{
    if (ms == 0)
        return;
    uint32_t until = b->time_ms + ms;
    if (b->shake_until <= b->time_ms) /* none running: a new one */
        b->shake_start = b->time_ms;
    if (until > b->shake_until)
        b->shake_until = until;
}

void pr_board_shake_offset(const PrBoard *b, uint32_t t, int *dx, int *dy)
{
    *dx = *dy = 0;
    if (b->shake_until == 0 || t < b->shake_start || t >= b->shake_until)
        return;
    uint32_t step = (t - b->shake_start) / PR_BOARD_SHAKE_STEP_MS;
    uint32_t h = (step + 1u) * 2654435761u;
    h ^= h >> 15;
    /* game video 2026-11-27 21:35:50 (a Terraformer, T 1.5 s; 15 pictures
       a second, board against HUD by row and column profiles): the board
       moves -3 to +3 px both ways, a new place each picture, up to its
       last picture (no fade); the HUD stays */
    int a = PR_BOARD_SHAKE_PX;
    *dx = (int)(h % (uint32_t)(2 * a + 1)) - a;
    *dy = (int)((h >> 8) % (uint32_t)(2 * a + 1)) - a;
    if (*dx == 0 && *dy == 0) /* each step moves */
        *dx = (step & 1) ? a : -a;
}

void pr_board_fall_clear(PrBoard *b)
{
    memset(b->fall_at, 0, sizeof b->fall_at);
    b->slide_at = 0;
    b->origin_y -= b->slide_dy;
    b->slide_dy = 0;
    b->drawn = 0;
}

void pr_board_slide_up(PrBoard *b) { b->slide_at = b->time_ms + 1; }

/* how far the board has slid up t ms after its start: 1, 4, 10, 48, 62, 104, 132
   pixels at 40, 80, 112, 205, 240, 283, 318 ms in the video */
static int slide_up_dy(uint32_t t)
{
    static const int16_t at[] = { 0, 1, 4, 11, 23, 41, 64, 95, 132, 177, 231, 293, 364, 444, 520, 600, 680 }; /* each 40 ms; later than 320: the curve goes on (t to the power 2.5) */
    uint32_t k = t / 40;
    if (k >= sizeof at / sizeof at[0] - 1)
        return -BY(680);
    return -BY(at[k] + (at[k + 1] - at[k]) * (int)(t % 40) / 40);
}

void pr_board_bounce(PrBoard *b, int x, int y, int amount)
{
    if (amount >= PR_BOUNCE_FALL) {
        if (!b->fall_at[y * GC_BOARD_MAX + x])
            b->fall_at[y * GC_BOARD_MAX + x] = b->time_ms + 1;
        return;
    }
    int cap = (int)(sizeof b->bounce / sizeof b->bounce[0]), k = 0;
    while (k < b->nbounce && (b->bounce[k].x != x || b->bounce[k].y != y))
        k++;
    if (k == cap) { /* full: a finished one is reused (they were never freed:
                       after 8 tiles in a mission, bounces at once overwrote each
                       other; G2 sweep 2026-11-28), else the first */
        for (k = 0; k < cap && b->time_ms < b->bounce[k].start + PR_BOUNCE_MS; k++)
            ;
        if (k == cap) {
            pr_cap_full("tile bounces");
            k = 0;
        }
    }
    if (k == b->nbounce)
        b->nbounce++;
    b->bounce[k].x = (int8_t)x;
    b->bounce[k].y = (int8_t)y;
    b->bounce[k].amount = (int8_t)amount;
    b->bounce[k].start = b->time_ms;
}

static void note_drawn(PrBoard *b, PrRect r)
{
    int cap = (int)(sizeof b->drawn_rects / sizeof b->drawn_rects[0]);
    if (b->ndrawn < cap) {
        b->drawn_rects[b->ndrawn++] = r;
        return;
    }
    for (int k = 1; k < b->ndrawn; k++)
        b->drawn_rects[0] = rect_union(b->drawn_rects[0], b->drawn_rects[k]);
    b->drawn_rects[0] = rect_union(b->drawn_rects[0], r);
    b->ndrawn = 1;
}

int pr_board_take_drawn(PrBoard *b, PrRect *out, int max)
{
    int n = b->ndrawn;
    if (n > max && max > 0) {
        for (int k = 1; k < n; k++)
            b->drawn_rects[0] = rect_union(b->drawn_rects[0], b->drawn_rects[k]);
        n = 1;
    }
    for (int k = 0; k < n && k < max; k++)
        out[k] = b->drawn_rects[k];
    b->ndrawn = 0;
    return n < max ? n : max;
}

int pr_board_draw(PrBoard *b, const GcState *st, GcPoint cursor, const uint8_t *marks, PrFrame *fb, PrRect *dirty,
                  int max)
{
    static const PrRect none = { 0, 0, 0, 0 };
    PrRect screen = { 0, 0, fb->width, fb->height };
    TileDraw tds[PR_TILES];
    int n = st->width * st->height;
    { /* tiles that became chasms since the last draw fall away one by one
         from the back (tester 2026-11-28: "I remember them falling one by
         one"; game video 0725_096 at 41.4 s); over 16 at once: a new board */
        int idx[GC_BOARD_MAX * GC_BOARD_MAX], nn = 0;
        if (b->terr_ok == st->width * 64 + st->height)
            for (int i = 0; i < n; i++)
                if (st->tiles[i].terrain == 9 && b->terr_prev[i] != 9)
                    idx[nn++] = i;
        if (nn <= 16)
            for (int a = 1; a < nn; a++) /* the back first: smaller x + y is higher up */
                for (int k = a; k > 0; k--) {
                    int i0 = idx[k - 1], i1 = idx[k];
                    if (i0 % st->width + i0 / st->width <= i1 % st->width + i1 / st->width)
                        break;
                    idx[k - 1] = i1;
                    idx[k] = i0;
                }
        for (int k = 0; k < nn && nn <= 16; k++)
            pr_board_tile_drop(b, idx[k] % st->width, idx[k] / st->width, b->terr_prev[idx[k]],
                               b->time_ms + (uint32_t)(PR_BOARD_DROP_STEP_MS * k));
        for (int i = 0; i < n; i++) {
            b->terr_prev[i] = st->tiles[i].terrain;
            b->terr_hp[i] = st->tiles[i].health;
        }
        for (int k = 0; k < b->ntdrop; k++) /* the marks went down with their tiles */
            if (b->tdrop[k].marked && b->time_ms >= b->tdrop[k].start + PR_BOARD_DROP_MS) {
                b->tdrop[k].marked = 0;
                pr_board_clear_env_mark(b, b->tdrop[k].x, b->tdrop[k].y);
            }
        b->terr_ok = st->width * 64 + st->height;
    }
    { /* a shake: the whole board moves (a full draw at each new offset) */
        int sx, sy;
        pr_board_shake_offset(b, b->time_ms, &sx, &sy);
        if (sx != b->shake_dx || sy != b->shake_dy) {
            b->origin_x += sx - b->shake_dx;
            b->origin_y += sy - b->shake_dy;
            b->shake_dx = sx;
            b->shake_dy = sy;
            b->drawn = 0;
        }
        if (b->shake_until && b->time_ms >= b->shake_until)
            b->shake_until = 0;
        int up = b->slide_at ? slide_up_dy(b->time_ms - (b->slide_at - 1)) : 0;
        if (up != b->slide_dy) {
            b->origin_y += up - b->slide_dy;
            b->slide_dy = up;
            b->drawn = 0;
        }
    }
    if (b->width != st->width || b->height != st->height) {
        memset(b->building_max, 0, sizeof b->building_max);
        memset(b->was_forest, 0, sizeof b->was_forest);
        memset(b->was_building, 0, sizeof b->was_building);
        memset(b->fire_seen, 0, sizeof b->fire_seen);
        b->nseen = 0;
    }
    for (int i = 0; i < st->pawn_count; i++) { /* the most health seen per pawn */
        const GcPawn *q = &st->pawns[i];
        int k = 0;
        while (k < b->nseen && b->seen_id[k] != q->id)
            k++;
        if (k == b->nseen) {
            if (b->nseen == 64)
                continue;
            b->seen_id[b->nseen] = q->id;
            b->seen_flip[b->nseen] = 0;
            b->seen_hp[b->nseen++] = q->health;
        } else if (q->health > b->seen_hp[k])
            b->seen_hp[k] = q->health;
    }
    /* engine-played changes (anim_audit): the shield's and the ice block's
       turn on and off (Shield_Emerge / Shield_Death, IceBlock_Emerge /
       IceBlock_Death), a spawn mark's intro (EmergeStart). CLOSE MODEL: the
       game's triggers are the flags' changes (recorder flags; eventpic.py
       shield_on, freeze_on, emerge_on) */
    for (int i = 0; i < st->pawn_count && !b->preview; i++) {
        const GcPawn *p = &st->pawns[i];
        if (p->health <= 0 || (p->flags & GC_PAWN_DEAD) || !gc_in_board(st, p->pos)) {
            int w = p->health <= 0 && (p->flags & (GC_PAWN_CORPSE | GC_PAWN_MECH)) ? tr_find(b, p->id) : -1;
            if (w >= 0 && b->tr_hp[w] > 0) { /* a new wreck: its bar loses the health as a living unit's (VM lab 2026-12-26) */
                b->tr_lost[w] = b->tr_hp[w];
                b->tr_lost_at[w] = b->time_ms;
                b->tr_hp[w] = 0;
            }
            continue;
        }
        int k = tr_find(b, p->id);
        if (k < 0) {
            if (b->ntr >= 64)
                b->ntr = 0;
            k = b->ntr++;
            b->tr_id[k] = p->id;
            b->tr_flags[k] = p->flags;
            b->tr_shield_at[k] = b->tr_ice_at[k] = b->tr_acid_at[k] = b->tr_heal_at[k] = b->tr_gain_at[k] = 0;
            b->tr_hp[k] = p->health;
            b->tr_boost[k] = p->boosted ? 1 : 0;
            b->tr_mites[k] = p->mites != 0;
            b->tr_lost[k] = 0;
            b->tr_glow[k] = 0;
            b->tr_web[k] = (int8_t)web_side(st, p);
            web_place(b, p, k);
            b->tr_strand_at[k] = b->tr_cocoon_at[k] = 0;
            continue;
        }
        if (b->tr_ready)
            web_track(b, st, p, k);
        else {
            b->tr_web[k] = (int8_t)web_side(st, p);
            web_place(b, p, k);
            b->tr_strand_at[k] = b->tr_cocoon_at[k] = 0;
        }
        for (int j = 0; j < b->nfxq; j++)
            if (b->fxq[j].follows && b->fxq[j].unit == p->id) {
                b->fxq[j].x = p->pos.x;
                b->fxq[j].y = p->pos.y;
            }
        uint32_t ch = (p->flags ^ b->tr_flags[k]) & (uint32_t)(GC_PAWN_SHIELD | GC_PAWN_FROZEN);
        if (ch && b->tr_ready) {
            if (ch & GC_PAWN_SHIELD) {
                int on = (p->flags & GC_PAWN_SHIELD) != 0;
                int ms = fx_anim(b, p->pos.x, p->pos.y, b->large_shield && b->large_shield(p->type) ? (on ? "Shield_Emerge2" : "Shield_Death2") : on ? "Shield_Emerge" : "Shield_Death",
                                 b->time_ms, 1);
                fx_follow(b, ms, p->id);
                if (on && ms > 0)
                    b->tr_shield_at[k] = b->time_ms + (uint32_t)ms;
            }
            if (ch & GC_PAWN_FROZEN) {
                int on = (p->flags & GC_PAWN_FROZEN) != 0;
                int ms = fx_anim(b, p->pos.x, p->pos.y, on ? "IceBlock_Emerge" : "IceBlock_Death", b->time_ms, 1);
                fx_follow(b, ms, p->id);
                if (on && ms > 0)
                    b->tr_ice_at[k] = b->time_ms + (uint32_t)ms;
            }
        }
        if ((p->flags & ~b->tr_flags[k]) & GC_PAWN_ACID)
            b->tr_acid_at[k] = b->tr_ready ? b->time_ms : 0;
        b->tr_flags[k] = p->flags;
        if (p->health < b->tr_hp[k]) {
            b->tr_lost[k] = b->tr_hp[k];
            b->tr_lost_at[k] = b->time_ms;
        } else if (p->health > b->tr_hp[k]) {
            b->tr_lost[k] = 0;
            if (b->tr_ready && p->health > 0 && !(p->flags & GC_PAWN_MECH))
                b->tr_gain[k] = b->tr_hp[k], b->tr_gain_at[k] = b->time_ms ? b->time_ms : 1;
            if (b->tr_ready && p->health > 0 && (p->flags & GC_PAWN_MECH)) /* another unit's heal row: PR_ANIM_FX_HEAL */
                b->tr_heal_at[k] = b->time_ms ? b->time_ms : 1, b->tr_boost[k] = p->boosted ? 1 : 0, b->tr_glow[k] = 0;
        }
        if (!p->boosted)
            b->tr_boost[k] = 0;
        else if (!b->tr_boost[k]) { /* 2: the flash is the boost's */
            b->tr_boost[k] = b->tr_ready ? 2 : 1;
            b->tr_glow[k] = 0;
            if (b->tr_ready)
                b->tr_heal_at[k] = b->time_ms ? b->time_ms : 1;
        }
        b->tr_hp[k] = p->health;
        if (b->tr_mites[k] && !p->mites && b->tr_ready && b->nmites_off < 4)
            b->mites_off[b->nmites_off++] = p->pos;
        b->tr_mites[k] = p->mites != 0;
    }
    for (int k = 0; k < b->ntr && !b->preview; k++) { /* the webs of units that are gone */
        const GcPawn *p = b->tr_web[k] ? gc_pawn_find((GcState *)st, b->tr_id[k]) : NULL;
        if (!b->tr_web[k] || (p && p->health > 0 && !(p->flags & GC_PAWN_DEAD) && gc_in_board(st, p->pos)))
            continue;
        if (b->tr_ready)
            web_track(b, st, NULL, k);
        b->tr_web[k] = 0;
    }
    for (int i = 0; i < n; i++) {
        int sp = (st->tiles[i].flags & GC_TILE_SPAWNING) != 0;
        if (sp && !b->spawn_seen[i] && b->tr_ready) {
            int ms = fx_anim(b, i % st->width, i / st->width, "EmergeStart", b->time_ms, 1);
            b->spawn_loop_at[i] = ms > 0 ? b->time_ms + (uint32_t)ms : 0;
        }
        b->spawn_seen[i] = (uint8_t)sp;
        /* new smoke: the game's SmokeAppear strip, then the loop (preview
           recording 2026-12-21, Science_SmokeDefense) */
        int sm = (st->tiles[i].flags & GC_TILE_SMOKE) != 0;
        if (sm && !b->smoke_seen[i]) {
            int ms = b->tr_ready && !b->preview ? fx_anim(b, i % st->width, i / st->width, "SmokeAppear", b->time_ms, 1) : 0;
            b->smoke_at[i] = ms > 0 ? b->time_ms + (uint32_t)ms : 0;
        }
        b->smoke_seen[i] = (uint8_t)sm;
        /* a building's dome is the units' one, with their strips (preview
           recording 2026-12-21, Science_LocalShield) */
        int dm = (st->tiles[i].flags & GC_TILE_SHIELD) != 0;
        if (dm != b->dome_seen[i]) {
            int ms = b->tr_ready && !b->preview
                         ? fx_anim(b, i % st->width, i / st->width,
                                   st->tiles[i].terrain == TERRAIN_MOUNTAIN ? (dm ? "Shield_Emerge2" : "Shield_Death2") : dm ? "Shield_Emerge" : "Shield_Death",
                                   b->time_ms, 1) : 0;
            b->dome_at[i] = dm && ms > 0 ? b->time_ms + (uint32_t)ms : 0;
        }
        b->dome_seen[i] = (uint8_t)dm;
        /* the ice grows over a building as over a unit (VM video 2026-12-22
           14:10:35, the ice storm: from the ground up, in the same pictures
           as the unit beside it), and breaks as a unit's (VM video 2026-12-21
           20:37:31, a Scorpion at a frozen plant: IceBlock_Death, 1.17 s) */
        int ic = (st->tiles[i].flags & GC_TILE_FROZEN) != 0 && st->tiles[i].health > 0 &&
                 (st->tiles[i].terrain == TERRAIN_BUILDING || st->tiles[i].terrain == TERRAIN_MOUNTAIN);
        if (ic && !b->ice_seen[i]) {
            int ms = b->tr_ready && !b->preview ? fx_anim(b, i % st->width, i / st->width, "IceBlock_Emerge", b->time_ms, 1) : 0;
            b->ice_at[i] = ms > 0 ? b->time_ms + (uint32_t)ms : 0;
        } else if (!ic && b->ice_seen[i] && b->tr_ready && !b->preview && st->tiles[i].health > 0 &&
                   (st->tiles[i].terrain == TERRAIN_BUILDING || st->tiles[i].terrain == TERRAIN_MOUNTAIN))
            fx_anim(b, i % st->width, i / st->width, "IceBlock_Death", b->time_ms, 1);
        b->ice_seen[i] = (uint8_t)ic;
    }
    int ev = st->turn > 0 ? st->turn - (st->team == GC_TEAM_PLAYER) : 0; /* the cave's wall: enemy turns begun */
    if (ev != b->wall_events) {
        b->wall_at = b->tr_ready && ev == b->wall_events + 1 ? b->time_ms : b->time_ms - (1u << 20);
        b->wall_events = ev;
    }
    b->tr_ready = 1;
    for (int i = 0; i < n; i++) {
        const GcTile *t = &st->tiles[i];
        if (t->terrain == TERRAIN_FOREST)
            b->was_forest[i] = 1;
        if (t->terrain == TERRAIN_BUILDING)
            b->was_building[i] = (uint8_t)(b->building_max[i] > t->health ? b->building_max[i] : t->health > 0 ? t->health : 1);
        int burning = (t->flags & GC_TILE_FIRE) != 0;
        if (burning && !b->fire_seen[i])
            /* on the clock's grid of one picture: all fires change in the same
               frame, each at its own picture (2026-12-30: with a clock of its own
               for each, a board on fire was redrawn in every frame) */
            b->fire_since[i] = b->time_ms / fx_step(b, PR_FX_FIRE_BACK) * fx_step(b, PR_FX_FIRE_BACK);
        if (!burning && b->fire_seen[i])
            b->fire_gone[i] = b->time_ms;
        else if (burning)
            b->fire_gone[i] = 0;
        b->fire_seen[i] = (uint8_t)burning;
        if (t->terrain != TERRAIN_BUILDING)
            b->building_max[i] = 0, b->build_at[i] = 0;
        else if (t->health > b->building_max[i])
            b->building_max[i] = t->health;
    }
    units_note(st);
    for (int y = 0; y < st->height; y++)
        for (int x = 0; x < st->width; x++)
        {
            TileDraw *td = &tds[y * st->width + x];
            uint32_t fell = b->fall_at[y * GC_BOARD_MAX + x], ft = fell ? b->time_ms - (fell - 1) : 0;
            tile_draw_all(b, st, x, y, cursor, marks ? marks[y * st->width + x] : 0, td, marks);
            if (ft >= PR_BOARD_CRUMBLE_GONE_MS)
                td->n = 0, td->sig = 1;
            else if (ft >= PR_BOARD_CRUMBLE_FADE_MS) { /* only the pictures, weaker and weaker */
                int a = 1 + (int)((PR_BOARD_CRUMBLE_GONE_MS - ft) * 15u / (PR_BOARD_CRUMBLE_GONE_MS - PR_BOARD_CRUMBLE_FADE_MS)), n = 0;
                for (int i = 0; i < td->n; i++)
                    if (td->it[i].kind == ITEM_IMAGE) {
                        td->it[n] = td->it[i];
                        td->it[n].health = td->it[n].health > 0 ? (td->it[n].health * a + 15) / 16 : a;
                        td->layer[n++] = td->layer[i];
                    }
                td->n = n;
                td->sig = mix(td->sig, 0xFA11u + (uint32_t)a);
            }
        }

    int count = 0;
    PrRect boxes[PR_TILES];
    for (int i = 0; i < n; i++)
        boxes[i] = tile_box(&tds[i]);
    int all = !b->drawn || b->width != st->width || b->height != st->height;
    if (all) {
        draw_clip(b, st, tds, boxes, base_update(b, st, tds, boxes, fb), fb, screen);
        note_drawn(b, screen);
        if (max > 0)
            dirty[count++] = screen;
    } else {
        PrRect rects[PR_TILES + 1];
        PrThings now;
        int nr = 0;
        for (int i = 0; i < n; i++) {
            if (tds[i].sig == b->sig[i])
                continue;
            PrRect r = rect_union(b->box[i], boxes[i]);
            things_of(&tds[i], LAYER_COUNT, &now);
            if (!b->fall_at[i / st->width * GC_BOARD_MAX + i % st->width]) /* it is drawn in another order */
                r = things_change(&b->things[i], &now, r);
            b->things[i] = now;
            r = rect_clip(r, screen);
            if (r.w > 0)
                rects[nr++] = r;
        }
        PrRect extra = rect_clip(b->redraw, screen);
        if (extra.w > 0 && extra.h > 0)
            rects[nr++] = extra;
        nr = max > 0 ? pr_rects_join(rects, nr, max) : 0;
        int base = nr > 0 && base_update(b, st, tds, boxes, fb);
        for (int k = 0; k < nr; k++) {
            draw_clip(b, st, tds, boxes, base, fb, rects[k]);
            note_drawn(b, rects[k]);
            dirty[count++] = rects[k];
        }
    }
    b->drawn = 1;
    b->redraw = none;
    b->width = st->width;
    b->height = st->height;
    for (int i = 0; i < n; i++) {
        if (all)
            things_of(&tds[i], LAYER_COUNT, &b->things[i]);
        b->sig[i] = tds[i].sig;
        b->box[i] = boxes[i];
    }
    return count;
}

void pr_board_clear_env_mark(PrBoard *b, int x, int y)
{
    int n = 0;
    for (int k = 0; k < b->nenv; k++)
        if (b->env[k].x != x || b->env[k].y != y)
            b->env[n++] = b->env[k];
    b->nenv = n; /* the tile's signature changes: it is drawn again */
}

void pr_board_set_env_marks(PrBoard *b, const int8_t *xs, const int8_t *ys, const char *const *names,
                            const uint32_t *tints, int n)
{
    b->nenv = 0;
    for (int k = 0; k < n && b->nenv < PR_TILES; k++) {
        int img = gd_pack_find_image(b->pack, names[k], NULL);
        if (img < 0)
            continue;
        b->env[b->nenv].x = xs[k];
        b->env[b->nenv].y = ys[k];
        b->env[b->nenv].image = (int16_t)img;
        /* the deployment arrow's tip pointed at the tile under the landing
           tile: up by 15 px at 8/7 (0.6 of a tile step),
           to the landing tile's lowest corner */
        /* tester 2026-12-02 (the game video 2026-12-01 22:33): the arrow's
           tip stops near the tile's middle, well above its lowest corner;
           the round swap icon inside the tile's diamond */
        b->env[b->nenv].dy = (int16_t)(strstr(names[k], "deployment_arrow") ? -(STEP_Y * 5 / 4)
                                       : strstr(names[k], "deployment_swap") ? -(STEP_Y * 7 / 6)
                                       /* the red X: the tile's middle (VM video 2026-12-23 16:38:54; tester: "seems too low") */
                                       : strstr(names[k], "deployment_x") ? -(STEP_Y * 9 / 8)
                                       /* the skull and "!" of a marked tile: 3 px under its centre (VM
                                          videos 2026-12-22 21:22:54, 12-23 00:33:48, to the pixel) */
                                       : strstr(names[k], "icon_kill") || strstr(names[k], "icon_danger") ? PR_SKULL_DY
                                                                                                          : 0);
        /* an image of combat/icons/: over the units, untinted (tint 1 marks it) */
        b->env[b->nenv].tint = strstr(names[k], "/icons/") ? 1 : tints[k];
        b->nenv++;
    }
}

void pr_board_set_flash(PrBoard *b, const int8_t *xs, const int8_t *ys, int n, uint32_t start_ms)
{
    if (n > PR_SLIDES) {
        pr_cap_full("flash tiles");
        n = PR_SLIDES;
    }
    for (int i = 0; i < n; i++) {
        b->flash_x[i] = xs[i];
        b->flash_y[i] = ys[i];
    }
    b->nflash = n < 0 ? 0 : n;
    b->flash_start = start_ms;
    b->flash_rgb = 0;
}

void pr_board_set_flash_rgb(PrBoard *b, const int8_t *xs, const int8_t *ys, int n, uint32_t start_ms, uint32_t rgb)
{
    pr_board_set_flash(b, xs, ys, n, start_ms);
    b->flash_rgb = rgb;
}

void pr_board_cap_seen(PrBoard *b, int32_t id, int cap)
{
    for (int k = 0; k < b->nseen; k++)
        if (b->seen_id[k] == id && b->seen_hp[k] > cap)
            b->seen_hp[k] = (int16_t)cap;
}

void pr_board_set_moved(PrBoard *b, const int32_t *ids, int n)
{
    b->nmoved = 0;
    for (int i = 0; i < n && b->nmoved < GC_PAWN_MAX; i++)
        b->moved_id[b->nmoved++] = ids[i];
}

void pr_board_set_pips(PrBoard *b, const int32_t *ids, int n)
{
    if (n > PR_SLIDES)
        pr_cap_full("pip bars");
    b->npips = n < 0 ? -1 : n > PR_SLIDES ? PR_SLIDES : n;
    for (int k = 0; k < b->npips; k++)
        b->pips[k] = ids[k];
}

void pr_board_set_order(PrBoard *b, int first) { b->order_on = first > 0 ? first : 0; }

void pr_board_face(PrBoard *b, int32_t id, int dx)
{
    if (dx == 0)
        return;
    int k = 0;
    while (k < b->nseen && b->seen_id[k] != id)
        k++;
    if (k == b->nseen) {
        if (b->nseen == 64)
            return;
        b->seen_id[k] = id;
        b->seen_hp[k] = 0;
        b->nseen++;
    }
    b->seen_flip[k] = dx > 0;
}

void pr_board_set_particles(PrBoard *b, const PrParticle *p, int n)
{
    if (n > PR_BOARD_PARTICLES)
        n = PR_BOARD_PARTICLES;
    if (n > 0)
        memcpy(b->part, p, (size_t)n * sizeof *p);
    b->npart = n < 0 ? 0 : n;
}

void pr_board_set_slides(PrBoard *b, const PrSlide *s, int n)
{
    if (n > PR_SLIDES)
        pr_cap_full("board slides");
    b->nslide = n < 0 ? 0 : n > PR_SLIDES ? PR_SLIDES : n;
    if (b->nslide)
        memcpy(b->slide, s, (size_t)b->nslide * sizeof *s);
}

void pr_board_tile_px(int tx, int ty, int num, int den, int *px, int *py)
{
    *px = STEP_X * (tx - ty) * num / den;
    *py = STEP_Y * (tx + ty) * num / den;
}

void pr_board_set_qarcs(PrBoard *b, const int8_t (*arcs)[5], int n)
{
    b->nqarc = arcs && n > 0 ? (n > PR_QARCS ? PR_QARCS : n) : 0;
    for (int k = 0; k < b->nqarc; k++)
        memcpy(b->qarc[k], arcs[k], 5);
}

void pr_board_set_danger(PrBoard *b, const uint8_t *danger)
{
    if (danger)
        memcpy(b->danger, danger, sizeof b->danger);
    else
        memset(b->danger, 0, sizeof b->danger);
}

void pr_board_set_icons(PrBoard *b, const PrIcon icons[][PR_ICON_SLOTS])
{
    if (icons)
        memcpy(b->icons, icons, sizeof b->icons);
    else
        memset(b->icons, 0, sizeof b->icons);
}

int pr_board_anim_ms(const PrBoard *b, const char *name)
{
    if (strcmp(name, "tentacles") == 0)
        name = "Tentacle_Grab";
    GdAnim an;
    if (board_anim(b->pack, name, &an) < 0 || an.frames <= 0 || an.frame_w <= 0 || an.time_ms <= 0)
        return -1;
    return strip_ms(b, find_lengths(b, name), &an);
}

/* drop the animations that ended */
static void fx_compact(PrBoard *b)
{
    int n = 0;
    for (int k = 0; k < b->nfxq; k++) {
        const PrBoardFx *e = &b->fxq[k];
        if ((e->kind == 1 || e->kind == 5) && b->time_ms >= e->start + (uint32_t)strip_ms(b, e->len, &e->an))
            continue;
        if (e->armor && b->time_ms >= e->start + PR_ARMOR_MS)
            continue;
        if (e->kind == 6 && b->time_ms >= e->start + (e->ice == 2 ? PR_BOARD_UP_MS : PR_BOARD_DROP_MS > PR_BOARD_FALL_MS ? PR_BOARD_DROP_MS : PR_BOARD_FALL_MS))
            continue;
        if (e->kind == 3 && b->time_ms >= e->start + (uint32_t)strip_ms(b, e->len, &e->an) + PR_BOARD_CORPSE_MS)
            continue;
        b->fxq[n++] = *e;
    }
    b->nfxq = n;
}

static int fx_anim(PrBoard *b, int x, int y, const char *name, uint32_t start_ms, int kind)
{
    fx_compact(b);
    PrBoardFx e;
    memset(&e, 0, sizeof e);
    if (b->nfxq >= PR_BOARD_FX)
        pr_cap_full("board effects");
    if (b->nfxq >= PR_BOARD_FX || board_anim(b->pack, name, &e.an) < 0 || e.an.frames <= 0 ||
        e.an.frame_w <= 0 || e.an.time_ms <= 0)
        return -1;
    e.x = (int8_t)x;
    e.y = (int8_t)y;
    e.kind = (int8_t)kind;
    e.alpha = strcmp(name, "UnitRift") == 0; /* the teleport's strip fades (preview recording 2026-12-21, Science_Swap) */
    e.image = e.an.image;
    e.start = start_ms;
    e.len = (int8_t)find_lengths(b, name);
    b->fxq[b->nfxq++] = e;
    return strip_ms(b, e.len, &e.an);
}

int pr_board_dropper_height(void)
{
    return BY(PR_BOARD_DROPPER_H);
}

void pr_board_fx_drop_shadow(PrBoard *b, int x, int y, int f)
{
    int n = b->nfxq;
    pr_board_fx_shadow(b, x, y, 0, 0);
    if (b->nfxq > n)
        b->fxq[b->nfxq - 1].alpha = (uint8_t)(f + 1);
}

void pr_board_build(PrBoard *b, int x, int y)
{
    if (x >= 0 && y >= 0 && x < b->width && y < b->height)
        b->build_at[y * b->width + x] = b->time_ms ? b->time_ms : 1;
}

void pr_board_fx_flyaway(PrBoard *b, int x, int y, const char *name, uint32_t start_ms)
{
    if (fx_anim(b, x, y, name, start_ms, 1) > 0) {
        PrBoardFx *e = &b->fxq[b->nfxq - 1];
        e->flyaway = 1;
        e->len = -1;
        e->an.frames = 1;
        e->an.time_ms = PR_FLYAWAY_MS;
    }
}

void pr_board_fx_rubble(PrBoard *b, int x, int y, uint32_t start_ms)
{
    if (fx_anim(b, x, y, "rock1d", start_ms, 1) > 0) {
        PrBoardFx *e = &b->fxq[b->nfxq - 1];
        e->rubble = 1;
        e->start -= 4u * (uint32_t)e->an.time_ms; /* from the fifth picture */
    }
}

int pr_board_fx_anim(PrBoard *b, int x, int y, const char *name, uint32_t start_ms)
{
    /* a name of the engine: the block with the tile's half, the other half over
       the unit (VM video 2026-12-22 21:54:16) */
    if (strcmp(name, "tentacles") == 0) {
        fx_anim(b, x, y, "Tentacle_Grab_Front", start_ms, 1);
        name = "Tentacle_Grab";
    }
    return fx_anim(b, x, y, name, start_ms, 1);
}

int pr_board_fx_anim_hold(PrBoard *b, int x, int y, const char *name, uint32_t start_ms)
{
    return fx_anim(b, x, y, name, start_ms, 3);
}

void pr_board_fx_badge(PrBoard *b, int image)
{
    if (b->nfxq > 0 && image >= 0)
        b->fxq[b->nfxq - 1].badge = (int16_t)(image + 1);
}

void pr_board_fx_bar(PrBoard *b, int hp, int max, int look)
{
    if (b->nfxq <= 0 || b->fxq[b->nfxq - 1].kind != 3)
        return;
    PrBoardFx *e = &b->fxq[b->nfxq - 1];
    e->bar_hp = (int8_t)hp;
    e->bar_max = (int8_t)(max > hp ? max : hp);
    e->bar_low = (int8_t)(look & 1);
    e->acid = (int8_t)(look >> 1 & 1);
}

int pr_board_fx_anim_reverse(PrBoard *b, int x, int y, const char *name, uint32_t start_ms)
{
    return fx_anim(b, x, y, name, start_ms, 5);
}

/* a unit's death strip that plays on tile (x, y): its place in fxq, -1 none */
static int held_on(const PrBoard *b, int x, int y)
{
    for (int k = b->nfxq - 1; k >= 0; k--)
        if (b->fxq[k].kind == 3 && b->fxq[k].follows && b->fxq[k].x == x && b->fxq[k].y == y)
            return k;
    return -1;
}

void pr_board_fx_sink(PrBoard *b, int x, int y)
{
    int k = held_on(b, x, y);
    if (k < 0)
        return;
    memmove(&b->fxq[k], &b->fxq[k + 1], (size_t)(b->nfxq - k - 1) * sizeof b->fxq[0]);
    b->nfxq--;
}

void pr_board_fx_with(PrBoard *b, int32_t id)
{
    fx_follow(b, 1, id);
}

int pr_board_fx_fall(PrBoard *b, int x, int y, const char *name, int ice, uint32_t start_ms)
{
    int k = held_on(b, x, y), first = 0;
    if (k >= 0) { /* the picture that its death strip shows now goes down */
        const PrBoardFx *h = &b->fxq[k];
        first = strip_frame(b, h->len, &h->an, start_ms - h->start, 0);
        first = first >= h->an.frames ? h->an.frames - 1 : first;
        pr_board_fx_sink(b, x, y);
    }
    if (fx_anim(b, x, y, name, start_ms, 6) < 0)
        return -1;
    b->fxq[b->nfxq - 1].first = (int8_t)first;
    b->fxq[b->nfxq - 1].ice = (uint8_t)ice;
    return ice == 2 ? PR_BOARD_UP_MS : PR_BOARD_FALL_MS;
}

int pr_board_fx_image(PrBoard *b, int x, int y, const char *name, int dx, int dy)
{
    return pr_board_fx_image_alpha(b, x, y, name, dx, dy, 0);
}

int pr_board_fx_armor(PrBoard *b, int x, int y, const char *name, uint32_t start_ms)
{
    if (pr_board_fx_image_alpha(b, x, y, name, 0, 0, 0) != 0)
        return -1;
    b->fxq[b->nfxq - 1].armor = 1;
    b->fxq[b->nfxq - 1].start = start_ms;
    return 0;
}

int pr_board_fx_gain(PrBoard *b, int x, int y, const char *name, uint32_t start_ms)
{
    if (pr_board_fx_image_alpha(b, x, y, name, 0, 0, 0) != 0)
        return -1;
    b->fxq[b->nfxq - 1].gain = 1;
    b->fxq[b->nfxq - 1].start = start_ms;
    return 0;
}

int pr_board_fx_image_alpha(PrBoard *b, int x, int y, const char *name, int dx, int dy, int alpha)
{
    fx_compact(b);
    int img = gd_pack_find_image(b->pack, name, NULL);
    size_t n = strlen(name);
    if (img < 0 && n > 6 && (strcmp(name + n - 6, "_L.png") == 0 || strcmp(name + n - 6, "_D.png") == 0)) {
        char alt[96];
        snprintf(alt, sizeof alt, "%.*s_%c.png", (int)(n - 6), name, name[n - 5] == 'L' ? 'U' : 'R');
        img = gd_pack_find_image(b->pack, alt, NULL);
    }
    const char *at = strrchr(name, '@');
    if (img < 0 && at && at - name < 90) { /* a turned copy not in the pack: the image */
        char base[96];
        snprintf(base, sizeof base, "%.*s", (int)(at - name), name);
        img = gd_pack_find_image(b->pack, base, NULL);
    }
    if (img >= 0 && b->nfxq >= PR_BOARD_FX)
        pr_cap_full("board effects");
    if (img < 0 || b->nfxq >= PR_BOARD_FX)
        return -1;
    PrBoardFx e;
    memset(&e, 0, sizeof e);
    e.x = (int8_t)x;
    e.y = (int8_t)y;
    e.kind = 2;
    e.image = img;
    e.dx = dx;
    e.dy = dy;
    e.alpha = (uint8_t)(alpha > 0 && alpha < 16 ? alpha : 0);
    e.under = alpha == PR_FX_UNDER;
    b->fxq[b->nfxq++] = e;
    return 0;
}

void pr_board_forget_units(PrBoard *b)
{
    b->ntr = 0;
    b->nseen = 0;
    b->tr_ready = 0;
}

int pr_board_fx_shadow(PrBoard *b, int x, int y, int dx, int dy)
{
    fx_compact(b);
    if (b->nfxq >= PR_BOARD_FX)
        return -1;
    PrBoardFx e;
    memset(&e, 0, sizeof e);
    e.x = (int8_t)x;
    e.y = (int8_t)y;
    e.kind = 4;
    e.dx = dx;
    e.dy = dy;
    b->fxq[b->nfxq++] = e;
    return 0;
}

int pr_beam_is_laser(const char *image)
{
    const char *bn = strrchr(image, '/');
    return strncmp(bn ? bn + 1 : image, "laser", 5) == 0;
}

void pr_beam_piece(const char *image, int dx, int dy, int k, int len, char *out, size_t cap)
{
    const char *ax = dx != 0 ? "R" : "U";
    const char *h0 = dx > 0 ? "2" : dx < 0 ? "1" : dy > 0 ? "1" : "2"; /* the shooter's half: toward the end */
    const char *h1 = h0[0] == '1' ? "2" : "1";
    snprintf(out, cap, "%.48s_%s%s.png", image, ax, k == 0 ? h0 : k == len ? h1 : "");
}

void pr_board_beam(PrBoard *b, GcPoint s, GcPoint t, const char *image)
{
    int dx = (t.x > s.x) - (t.x < s.x), dy = (t.y > s.y) - (t.y < s.y);
    int len = abs(t.x - s.x) + abs(t.y - s.y);
    if (len == 0 || (dx != 0 && dy != 0))
        return;
    char nm[72];
    for (int k = 0; k <= len; k++) {
        pr_beam_piece(image, dx, dy, k, len, nm, sizeof nm);
        pr_board_fx_image(b, s.x + dx * k, s.y + dy * k, nm, 0, 0);
    }
    snprintf(nm, sizeof nm, "%.48s_start.png", image);
    pr_board_fx_image(b, s.x, s.y, nm, 0, 0);
    snprintf(nm, sizeof nm, "%.48s_hit.png", image);
    pr_board_fx_image(b, t.x, t.y, nm, 0, 0);
}

void pr_board_fx_clear_images(PrBoard *b)
{
    int n = 0;
    for (int k = 0; k < b->nfxq; k++)
        if ((b->fxq[k].kind != 2 && b->fxq[k].kind != 4) || b->fxq[k].armor) /* the shell goes on over the next frames */
            b->fxq[n++] = b->fxq[k];
    b->nfxq = n;
}

void pr_board_step(int *step_x, int *step_y)
{
    *step_x = g_step_x;
    *step_y = g_step_y;
}
