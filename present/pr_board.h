/* gridcore present: board renderer (G7 step 2).
 *
 * Draws a GcState into an RGB565 framebuffer with the art of a device pack.
 * The renderer reads the state and never changes it. It keeps what it drew
 * per tile, and after the first frame it redraws only the rectangles whose
 * content changed. No heap, no file I/O.
 *
 * Placement (measured on a game picture, 2026-11-03, docs/research/g7-plan.md):
 * tile (x, y) has the anchor (origin_x + 28 (x - y), origin_y + 21 (x + y)).
 * A floor or terrain image is drawn at anchor + its Location offset (images
 * without one: the floor default (-28, 1), measured on ground_0). A pawn is
 * drawn at anchor + (PosX, PosY) of its idle animation, frame 0, in the row
 * of its type. Acid on ground: an acid pool image (4-bit alpha, blended) over
 * the floor at anchor + its Location. A chasm draws no floor: the backdrop
 * shows (PR_BACKDROP). A building is N pieces of the building sheet (N = its
 * highest health seen since the board was set up) at anchor + the offsets
 * "loc:building_N_k"; piece k shows the intact part while k < health, else the
 * broken part (measured 2026-11-03, docs/research/g7-plan.md). A tile on fire:
 * a back layer before its pawn and firefront_strip4 after it, both at anchor
 * + (PR_FIRE_DX, PR_FIRE_DY); the back layer is fire_forest_strip4 on a tile
 * that was a forest since the board was set up, else fire_strip4 (measured
 * 2026-11-04 on 68 fire tiles, docs/research/g7-plan.md). Fire and smoke come
 * from the game's animation table in the pack (FireBack, FireForest, FireFront,
 * SmokeBack, SmokeFront: image, offset, frames, time per frame, loop; the
 * table's fire offset equals the measured one); the frame follows the clock
 * of pr_board_set_time: water and smoke on one clock for the board (water:
 * one frame on all tiles in 82 of 87 pictures), fire per tile from the time
 * its fire appeared (11 of 16 pictures show mixed fire frames; the start time
 * itself is not visible: our choice). Water (terrain 3, no acid): the floor image, then the
 * tile set's water_anim over it with the frames and time of the table's
 * "Water" entry (measured 2026-11-04: its opaque pixels median 0.75 to 1.00
 * per tile set; render check of water tiles 0.62 to 0.67 - 0.70). Rubble (terrain 2): the last frame of
 * the tile set's mountain_explode at anchor + (PR_RUBBLE_DX, PR_RUBBLE_DY)
 * (measured 2026-11-04 on 53 tiles). A mission structure (Board:AddUniqueBuilding
 * NAME) draws combat/structures/NAME_on at building health 1 and NAME_broken
 * at health 0, at anchor + Location, in place of the building pieces
 * (measured 2026-11-04: 43 of 52 and 6 of 6 tiles).
 */
#ifndef PR_BOARD_H
#define PR_BOARD_H

#include <stdint.h>

#include "gc_state.h"
#include "gd_pack.h"

#define PR_TERRAIN_MAX 16
#define PR_TILES (GC_BOARD_MAX * GC_BOARD_MAX)
#define PR_BOARD_PARTS 16 /* a tile with more: drawn as a whole */

/* the things drawn on a tile at the last draw: check values and places */
typedef struct {
    int n; /* PR_BOARD_PARTS + 1: not kept */
    uint32_t sum[PR_BOARD_PARTS];
    int16_t at[PR_BOARD_PARTS][4];
} PrThings;

/* Tile icons: the game's combat UI images, each drawn at the tile anchor
   plus its Location offset, over the pawns (pr_board_set_icons). PUSH* + d
   for push direction d (0 up, 1 right, 2 down, 3 left: the engine's DIR_*). */
enum {
    PR_ICON_NONE = 0,
    PR_ICON_PUSH = 1,        /* combat/arrow_DIR.png: the pawn is pushed */
    PR_ICON_PUSH_HIT = 5,    /* combat/arrow_hit_DIR.png: the push is blocked (a bump) */
    PR_ICON_PUSH_GUARD = 9,  /* combat/arrow_guard_DIR.png: the pawn does not move */
    PR_ICON_DAMAGE = 13,     /* + n - 1: combat/icons/damage_N.png, N 1 to 18 */
    /* the move path (combat/icons/movearrow_*.png; which piece is which:
       from the images, PROVISIONAL): */
    PR_ICON_MOVE_CAP = 31,   /* + d: the start tile, the path leaves towards d */
    PR_ICON_MOVE_HEAD = 35,  /* + d: the end tile, the path arrives moving towards d */
    PR_ICON_MOVE_DU = 39,    /* straight through, up and down */
    PR_ICON_MOVE_LR = 40,    /* straight through, left and right */
    PR_ICON_MOVE_CORNER = 41, /* + k: corner1..4, the sides {down, right}, {up, left}, {up, right}, {left, down} */
    PR_ICON_QPUSH = 45,      /* + d: a queued enemy attack pushes: combat/arrow_off_DIR x PR_TINT_QUEUED */
    PR_ICON_QARROW = 49,     /* + d: a queued enemy attack enters this tile moving towards d:
                                combat/melee_D in pink */
    PR_ICON_QDOT = 53,       /* a queued ranged attack passes this tile: combat/projectile_arrow_dot in pink */
    PR_ICON_PROJ = 54,       /* + d: the previewed shot passes this tile moving towards d: combat/projectile_arrow_D */
    PR_ICON_KILL = 58,       /* combat/icons/icon_kill.png: the attack shown will destroy the unit on this tile */
    PR_ICON_HEAL = 59,       /* combat/icons/icon_heal_glow.png and a green "1": the previewed repair */
    PR_ICON_QSHOT = 60,      /* + d: as PR_ICON_QARROW, with no curved body: a queued shot's head at the tile it hits */
    /* badges behind the number, centred on it, the number being the damage
       that lands (VM videos 2026-12-23): */
    PR_ICON_ARMOR = 64,      /* combat/icons/damage_armor.png: armor takes 1 of this hit (own armor or a Shell
                                psion): the number is white (05:20:56, a 0) */
    PR_ICON_SHIELD = 65,     /* combat/icons/damage_shield.png: a shield takes this hit; its 0 is in the picture (10:20:09) */
    PR_ICON_QDOT2 = 66,      /* + d (the path's direction): two dots a tile, the centre and half a step back
                                (the game's path: two dots a tile, event clip 2026-12-03 03:21) */
    /* the game's aim (its weapon previews and battle clips, measured
       2026-12-21; docs/research/weapon-previews.md) */
    PR_ICON_PUSH_OFF = 70,   /* + d: combat/arrow_off_DIR: the row pushes and nothing moves (no unit there, the board's edge) */
    PR_ICON_BOX = 74,        /* combat/push_box.png in yellow: a pushed unit's tile */
    PR_ICON_BOX_OFF = 75,    /* the same in grey: a push with no unit */
    PR_ICON_LEAP = 76,       /* + d: advanced/combat/throw_D.png: the leaping unit's start */
    PR_ICON_SMOKE = 80, PR_ICON_FIRE = 81, PR_ICON_ACID = 82, PR_ICON_FROZEN = 83, PR_ICON_SHIELDED = 84, /* combat/icons/icon_X_glow.png: the row does it */
    PR_ICON_MARK = 85,       /* + k: a row's own picture (sImageMark; pr_board_mark_icon) */
    PR_ICON_ZERO = 101,      /* the number 0: a row with DAMAGE_ZERO (500), an immune building in a chain (preview recording 2026-12-21) */
    PR_ICON_FROZEN_MISS = 102, PR_ICON_SHIELD_MISS = 103, /* the grey icons: ice or a shield on a tile with nothing to take it */
    PR_ICON_POWER = 104,     /* + lost - 1 (1 to 4): a building the attack damages: a bolt per health point, the lost ones pulse */
    PR_ICON_STATUS = 108,    /* no picture: the unit there only gets a status (fire, ice, smoke, a shield): its outline in light grey (preview recordings 2026-12-21 and 22, 8 weapons) */
    PR_ICON_PROJ_NEAR = 109, /* + d: a shot at the next tile: the two dots on the edge before its target (preview recordings, Brute_Mirrorshot, Prime_WayTooBig) */
    PR_ICON_HEAL_N = 113,    /* + n - 1, n 1 to 10: a weapon heals n: the green plus and the green number on the tile's middle (preview recording 2026-12-22, Science_TC_SwapOther_A) */
    PR_ICON_CRACK = 123,     /* the row cracks the ground, a moving strip (preview recordings, Prime_KO_Crack) */
    PR_ICON_HOLE = 124,      /* the row makes a chasm, a moving strip (Support_Waterdrill) */
    PR_ICON_KO = 125,        /* crossed bones under the number: a kill the weapon acts on (Prime_KO_Crack) */
    PR_ICON_FLIP = 126, PR_ICON_FLIP_OFF = 127, /* the attack turns the unit's attack round; grey: no unit there (Support_Confuse) */
    PR_ICON_ICE = 128,       /* combat/icons/damage_ice.png: the hit breaks the ice; its 0 is in the picture (10:20:06) */
    PR_ICON_ACID_HIT = 129,  /* combat/icons/damage_acid.png: acid doubles the hit: a green number (03:38:25, 06:44:25) */
    PR_ICON_QDIAG = 130,     /* + k: a planned attack from its own tile reaches this diagonal tile: combat/melee_5 to 8 (up,
                                left, down, right on the screen; the Starfish, End Turn pictures 2026-12-27) */
    PR_ICON_COUNT = 134
};
typedef uint16_t PrIcon; /* a PR_ICON_*, with PR_ICON_HIGHLIGHT */
#define PR_ICON_SLOTS 6
/* The queued attacks' own drawings (pr_board_set_qarcs): 0 an artillery shot
   (the arrow up at the attacker, down at its target; the arc of dots only
   while the attacker is looked at: CLOSE MODEL), CHARGE the move path's
   pieces, PUSH the pale arrow (direction in bits 4 and 5). Still audit 2026-12-22 */
#define PR_QARCS 32
enum { PR_QARC_HL = 1, PR_QARC_CHARGE = 2, PR_QARC_PUSH = 4, PR_QARC_UNIT = 8,
       PR_QARC_TELE = 16,
       PR_QARC_OWN = 32, /* with PR_QARC_CHARGE: the train's ride, the green move arrow */
       PR_QARC_EMPTY = 64 /* with PR_QARC_CHARGE: nobody stands at its start (the Burnbug's shot that hits nothing): grey */ }; /* PR_QARC_TELE: an arc with PR_QARC_HL: its two arrows stay red (the telegraph) */
/* a unit with acid pulses between its colours and green, up and down in a
   straight line; the capsule icon shows over it for the first second (preview
   recording 2026-12-21, Science_AcidShot, 2 rounds) */
#define PR_ACID_PULSE_MS 1500 /* a burning unit too: orange at the clock's 0, where the acid's green starts (fits of 6 burns,
                                 correlation 0.95 to 0.99; the clock is one for all units) */
/* a mech with Vek Mites: violet at the pulse's top, on the acid's clock; the
   two UnitInfected strips over it, each at its own chance place up to 6 px
   beside the middle of its picture and 0 to 7 px below (video of log 1412,
   2026-12-23 11:42, three mechs; the chance places: CLOSE MODEL) */
#define PR_MITES_TINT 0x8A54B8u
uint32_t pr_board_state_tint(int fire, int acid, uint32_t step); /* step: 0 to 15, sixteenths of PR_ACID_PULSE_MS */
int pr_board_pip_width(int max);                                 /* one block of a health bar of max points */
#define PR_FIRE_PUFFS 16      /* the smoke over a burning tile (emitters.lua Emitter_Fire: max_particles) */
#define PR_ACID_PUFFS 12      /* the green smoke over an acid pool (video 1306_000 at 136 s) */
#define PR_ACID_PUFF_MS 4000  /* Emitter_AcidSmoke: lifespan */
#define PR_FIRE_PUFF_MS 6000  /* a puff's life (lifespan) */
#define PR_FIRE_OUT_PUFFS 30  /* Emitter_FireOut: burst_count */
#define PR_FIRE_OUT_MS 3000   /* the smoke after the fire (Emitter_FireOut) */
#define PR_ACID_ICON_MS 1000

/* Effects over the board (G7 attack animations): pack animations that run
   from a start time to their end, and images shown until cleared. */
#define PR_BOARD_FX 48
#define PR_BOARD_RAINS 3 /* pr_board_rain at once: the next lightning step starts before the last drops are down */
#define PR_BOARD_PARTICLES 320 /* PR_EMIT_PARTICLES */
/* A pawn drawn off its tile by (dx, dy) pixels (a move or push between two
   tiles; pr_board_set_slides). */
#define PR_SLIDES 8
/* a charging unit's trail: copies where it was in the last frames (recording
   2026-12-21, Ramming Engines: 3 to 4 copies, a fifth of a tile apart) */
#define PR_BOARD_TRAIL 3
#define PR_BOARD_LENGTHS 24  /* strips with a list of times: 13 in the game's table */
#define PR_BOARD_LENGTH_N 20 /* pictures of one: Tentacle_Grab */
typedef struct {
    int32_t id;
    int16_t dx, dy;
    int16_t tx, ty; /* a charge: the pixels from one copy of its trail to the next; 0, 0: no trail */
    uint8_t alpha; /* 1 to 15 of 16: see-through (a teleport); 0: opaque */
    uint8_t air;   /* 1: a leap: its landing tile stays green until it lands (VM video 2026-12-23 12:35:18);
                      2: a charge. Both: no light tile under it until it is there */
    int8_t from_x, from_y; /* a push: its old tile from its new one; the light tile stays there until it lands (VM lab 2026-12-26, m_push) */
} PrSlide;
/* One particle (pr_emit.c): the image (a pack index), its centre as an
   offset from the anchor of tile (x, y) (as pr_board_fx_image), alpha 0 to 16. */
typedef struct {
    int8_t x, y;
    int16_t dx, dy;
    int image;
    uint8_t alpha;
} PrParticle;
typedef struct {
    int8_t x, y;
    int8_t kind; /* 1 animation, 2 image, 3 animation that holds its last frame, 4 a shell's shadow */
    int image;   /* image index */
    GdAnim an;   /* kind 1 */
    uint32_t start;
    int dx, dy;  /* kind 2: offset from the tile anchor plus the Location */
    uint8_t alpha; /* kind 2: 0 opaque, 1 to 15 sixteenths (a fade) */
    uint8_t under;   /* 1: a shell behind the mountain it comes from (the volcano) */
    uint8_t flyaway; /* 1: a unit that leaves the board upward (pr_board_fx_flyaway) */
    uint8_t armor;   /* 1: the shell of an armor that stops a hit (pr_board_fx_armor) */
    uint8_t gain;    /* 1: a psion's icon that rises over the unit that gains by it (pr_board_fx_gain) */
    uint8_t rubble;  /* 1: a dropped object's landing (pr_board_fx_rubble) */
    uint8_t reverse; /* 1: the strip plays from its last picture to its first (a web's cocoon grows) */
    uint8_t follows; /* 1: the strip stays on unit `unit` while it slides (a shield's or an ice block's turn on and off) */
    int32_t unit;
    uint8_t ice; /* kind 6: 1: it falls in its ice block */
    int8_t first; /* kind 6: the picture of the strip that falls */
    int8_t len; /* kinds 1, 3, 5: its list of times (PrBoard.lens), -1: none */
    int8_t acid; /* kind 3: it had acid, its strip is green */
    int16_t badge;                   /* kind 3: the image beside its bar, + 1 (pr_board_fx_badge); 0: none */
    int8_t bar_hp, bar_max, bar_low; /* kind 3: the dying unit's health bar, its lost health red (bar_max 0: none); bar_low 1: a flyer's place */
} PrBoardFx;
#define PR_ACID_POOLS 4
#define PR_BUILDING_MAX 4 /* layouts building_1 .. building_4 */
#define PR_SHEET_PARTS 3  /* the building sheet: 3 pieces side by side (measured: part 0 intact, 2 broken) */
/* tile effects drawn from the pack's animation table */
enum { PR_FX_FIRE_BACK, PR_FX_FIRE_FOREST, PR_FX_FIRE_FRONT, PR_FX_SMOKE_BACK, PR_FX_SMOKE_FRONT, PR_FX_WATER,
       PR_FX_QUEUED, /* QueuedShot (combat/warningstripes): a tile a queued enemy attack hits */
       PR_FX_EMERGE, /* Emerge (combat/emerge_loop): a spawn tile (tile flag GC_TILE_SPAWNING) */
       PR_FX_WEB,    /* Webland1 (effects/web_land1): under a webbed unit */
       PR_FX_BLOCK,  /* Blocking (icon_spawnblock_glow): a spawn tile with a unit on it */
       PR_FX_FALL,   /* Shadow_Falling (combat/fall_shadow): under a mech that lands */
       PR_FX_UNIT_FIRE0, /* UnitFire0 / UnitFire1 (effects/fire_unit_1, _2): a burning unit (engine-played, anim_audit) */
       PR_FX_UNIT_FIRE1,
       PR_FX_FALL_U, PR_FX_FALL_R, PR_FX_FALL_D, PR_FX_FALL_L, /* Waterfall_X: water beside a chasm runs over its edge */
       PR_FX_RADIO, /* Radio (combat/icons/radio_animate): over the unit whose pilot speaks */
       PR_FX_ACID,  /* AcidTile: the bubbles on an acid pool */
       PR_FX_MITES0, /* UnitInfected0 / UnitInfected1 (advanced/effects/infected_unit_1, _2): a mech with Vek Mites */
       PR_FX_MITES1,
       PR_FX_STORM_BACK, /* SmokeBack_Electric / SmokeFront_Electric: smoke with a Storm Generator (GcState.smoke_damage; VM lab 2026-12-26) */
       PR_FX_STORM_FRONT,
       PR_FX_DROP0, /* UnitAcid0 / UnitAcid1 (effects/acid_unit_1, _2): a unit with A.C.I.D. (VM lab 2026-12-26) */
       PR_FX_DROP1, PR_FX_COUNT };

/* The colour the game multiplies its queued-attack images with (the
   QueuedShot stripes and the queued push arrows): measured on turn picture
   trn_20261106_122133_800 (stripes (156, 77, 74) from a white image; the
   arrow_off body (148, 141, 131) became (90, 44, 41) = body x this / 255). */
#define PR_TINT_QUEUED 0x9C4D4Au
/* the same for an attack that hits a unit or a building (preview recording 2026-12-21, Science_Confuse) */
#define PR_TINT_QUEUED_HIT 0xF78684u
/* a tile the attack changes without damage: grey, darker on snow (37 of 40 pictures) */
#define PR_TINT_QUEUED_CHANGE 0xBDBEBDu
#define PR_TINT_QUEUED_CHANGE_SNOW 0x7B7D7Bu
/* the kinds of pr_board_set_danger, the strongest first */
enum { PR_DANGER_HIT = 1, PR_DANGER_HIDDEN, PR_DANGER_CHANGE, PR_DANGER_PUSH /* only pushes: no stripes */ };

/* SO: the Strange Object's light: its place from the
   tile anchor at the game's size, fitted on full pictures of 2026-12-24 (no
   Location entries), and its pulse: a straight line from 0.4 to 1 and back in
   3.0 s (136 video pictures) */
#define PR_SECRET_MS 3000
#define PR_SECRET_LOW 6 /* of 16 */
#define PR_RUBBLE_FRAMES 13 /* mountain_explode: 13 frames; the last one stays as rubble (measured) */
#define PR_RUBBLE_DX (-36)  /* its offset from the tile anchor (measured; no Location entry) */
#define PR_RUBBLE_DY (-12)

/* The colour behind the board: 0x10A3 at the top of 20 of 21 turn pictures
   (2026-11-03); other pictures show other colours there (the acid checkpoint
   picture: 0x1882, 0x30A3; probably the island map behind the board: open). */
#define PR_BACKDROP 0x10A3u
#define PR_BACKDROP_CAVE 0x0861u /* the final cave, also in the enemy turn: no WARNING pattern there (video 1294_005) */
/* In the enemy turn ("ENEMY ACTIVITY") the game's background turns red: mean
   colour (33, 18, 21) of two pictures of the comparison video 0512 (2026-11-06;
   the game draws a pattern there, this is its mean). */
#define PR_BACKDROP_ENEMY 0x2083u
/* the green pattern comes in 0.28 s, stays to 1.08 s and goes in 0.28 s (VM
   video 2026-12-23 11:33:01, 31 pictures); four steps each */
#define PR_RESIST_MS 1360
#define PR_RESIST_FADE_MS 280
#define PR_BACKDROP_RESIST 0x18E4u /* the grid defense saved a building in the enemy turn (pr_board_resisted) */

typedef struct {
    int x, y, w, h;
} PrRect;

typedef struct {
    uint16_t *pixels; /* RGB565, width * height, rows top to bottom */
    int width, height;
} PrFrame;

typedef struct {
    const GdPack *pack;
    int floor[PR_TERRAIN_MAX]; /* image index per terrain value; -1 = none */
    int floor_low[PR_TERRAIN_MAX]; /* image at tile health 1 (a damaged mountain); -1 = use floor */
    int floor_acid[PR_TERRAIN_MAX]; /* image with the acid tile flag (acid water); -1 = use floor */
    /* the still audit of 2026-12-22 */
    int water[2][4];  /* [acid][k]: water_k / acid_k: bit 0 the upper left neighbour is higher, bit 1 the upper right one */
    int rim[2];       /* square_line_l, square_line_u: a ground tile's black edge toward a mountain, sand, water, ice, a chasm or the rim */
    int debris[3];    /* building_N_tile: the ground of a building with N pieces */
    /* the final cave's wall (tiles_lava/bg_tile_*; -1: no cave): 1 to 3, end, top_L, top_R; plain, cracked, the tentacle (6 frames), its coming out (7 frames) */
    int wall[6][4];
    uint8_t wall_kind[2][8];  /* the image of each place: right side (tile (k, 0)), left side (tile (0, k)) */
    uint8_t wall_turn[2][8];  /* the enemy turn that changes the place (0: none) */
    uint8_t wall_worm[2][8];  /* 1: a tentacle comes out, 0: a crack */
    int wall_events;          /* enemy turns begun */
    uint32_t wall_at;         /* when the last one began */
    int shadow;       /* combat/map_shadow.png: the board's shadow on the backdrop, at (-226, 40) from tile (0, 0)'s anchor (fit of 4 pictures) */
    int sand1;        /* sand_1.png: the sand tiles with odd x + y (168 of 168); -1 = none */
    int ice2[2];      /* ice_2.png, ice_2_crack.png: the ice tiles with odd x + y (316 of 316; even: ice_1, 276 of 276) */
    int front[3];     /* forest_0_front, sand_0_front, sand_1_front: over the feet of a unit there */
    int ground_icon[2]; /* icon_forest_glow, icon_sand_glow: on every walking unit on such a tile (77 of 77; flying ones: none) */
    int16_t lob_icon[2][4]; /* combat/artillery_icon_up, _down by direction; -1: not in the pack */
    int snow_set; /* the pack is the snow island's */
    int (*no_space_color)(const char *type); /* the type's SpaceColor is false (the scripts): no shade under it; NULL: none */
    int (*large_shield)(const char *type); /* the type's LargeShield (the scripts): the large dome; NULL: none */
    uint32_t emerge_until; /* until then the start Vek emerge: their strips are drawn, the units not */
    int no_shade;     /* the caller marks the units' tiles itself (the weapon previews) */
    int steady;       /* a picture of the page Weapon Effects: no outlines, the health to lose stands yellow, the bar stays */
    int acid_pool[PR_ACID_POOLS]; /* effects/acid_poolN, drawn over acid ground; -1 = absent */
    int sheet;                     /* the building sheet image (from the loc: entries); -1 = none */
    int piece_ok[PR_BUILDING_MAX];                  /* layout N + 1 has all its offsets */
    int piece_dx[PR_BUILDING_MAX][PR_BUILDING_MAX]; /* offset of piece k in layout N + 1 */
    int piece_dy[PR_BUILDING_MAX][PR_BUILDING_MAX];
    uint32_t build_at[PR_TILES]; /* a dropped pylon rises from then (pr_board_build); 0: none */
    int8_t building_max[PR_TILES]; /* highest building health seen on the tile (the piece count) */
    GdAnim fx[PR_FX_COUNT];        /* tile effect animations */
    int fx_ok[PR_FX_COUNT];        /* the pack has the entry and its image splits into frames */
    uint32_t time_ms;              /* animation clock (pr_board_set_time) */
    const struct PrFont *label_font;
    const struct PrFont *coord_font; /* pr_board_set_coords; NULL: off */
    int label_x, label_y;
    uint32_t label_until;
    char label[96];
    int8_t label_white; /* label style: 0 red (THREATENED), 1 white box (BLOCKED ENEMY), 2 green (UNIT REPAIRED), 3 no box on the unit's bar (+N XP) */
    struct {
        int8_t x, y, style, high;
        int16_t count; /* the casualties under it, 0 none; -1 shows "0" */
        uint32_t from, until;
        char text[96];
    } alert[8]; /* pr_board_alert */
    char alert_people[72];
    struct {
        int8_t x, y;
        uint32_t until;
        char text[48];
    } xp[6]; /* pr_board_xp */
    uint32_t resist_until; /* pr_board_resisted */
    uint8_t resist_mix;    /* 1 to 4: how much of the green pattern (PR_BACKDROP_RESIST) */
    int16_t resist_bg;
    struct {
        int32_t id;
        int16_t image;
        int8_t with_bar;
    } unit_icon[GC_PAWN_MAX]; /* pr_board_unit_icon */
    int nunit_icon;
    int32_t radio_id; /* pr_board_set_radio; -1 none */
    int no_chevrons;  /* pr_board_hide_chevrons */
    int boost_hit;    /* pr_board_set_boost_hit */
    int8_t pod_hidden; /* pr_board_hide_pod */
    int16_t pod_track; /* pr_board_set_pod_track */
    const struct PrFont *bubble_font;
    char bubble[2][48];
    int arc_fx, arc_fy, arc_tx, arc_ty;
    uint16_t arc_tint; /* 0: yellow (artillery); a leap's green (pr_board_set_arc_tint) */
    int narc2; /* the aim's further arcs (pr_board_add_arc), as long as the first */
    int8_t arc2[8][4];
    int nqarc; /* queued artillery arcs (pr_board_set_qarcs) */
    int8_t qarc[PR_QARCS][5]; /* from x, y, to x, y, PR_QARC_* */
    uint32_t arc_until;
    uint32_t fire_since[PR_TILES]; /* clock when the tile's fire appeared (its animation starts there) */
    uint8_t fire_seen[PR_TILES];   /* the tile was on fire at the last draw */
    /* engine-played changes (tester 2026-12-02: "various animations like the
       dust landing"; tools/convert/anim_audit.py): a spawn mark's intro
       (EmergeStart), a shield's or an ice block's turn on and off. Nothing
       plays at the first draw (a loaded board, a preview) */
    uint8_t spawn_seen[PR_TILES];
    uint32_t spawn_loop_at[PR_TILES]; /* the Emerge loop starts after the intro */
    uint32_t fire_gone[PR_TILES];     /* when the tile's fire ended, 0 never */
    int acid_puff[4];                 /* effects/smoke/acid_smoke.png and three turned copies */
    int puff[16];                     /* combat/pod/pod_smoke.png and its turned copies */
    uint32_t pulse_base;              /* the zero of the units' colour pulse */
    uint32_t smoke_at[PR_TILES];      /* the smoke loop starts after its SmokeAppear strip */
    uint8_t smoke_seen[PR_TILES];
    uint32_t dome_at[PR_TILES];       /* a building's dome stands after its turn-on strip */
    uint8_t dome_seen[PR_TILES];
    uint32_t ice_at[PR_TILES];        /* a building's or mountain's ice block stands after its strip */
    uint8_t ice_seen[PR_TILES];
    int32_t tr_id[64];
    uint32_t tr_acid_at[64]; /* when the unit got its acid: the start of its pulse */
    uint32_t tr_flags[64], tr_shield_at[64], tr_ice_at[64]; /* the static picture waits until then */
    int ntr, tr_ready;
    int16_t tr_hp[64], tr_lost[64]; /* the health at the last draw; before the last loss */
    uint32_t tr_lost_at[64];
    int8_t tr_mites[64];       /* the unit had Vek Mites at the last draw */
    GcPoint mites_off[4];      /* where mites left a living mech (pr_board_mites_gone) */
    int nmites_off;
    int8_t tr_web[64];         /* the web on the unit: its webber's side + 1 (0 up, 1 right, 2 down, 3 left), 0 none */
    int8_t tr_web_x[64], tr_web_y[64]; /* the web's tile: it stays there while the unit slides off */
    int32_t tr_web_by[64];     /* the webber: the web tears when its slide ends */
    uint32_t tr_strand_at[64], tr_cocoon_at[64]; /* the standing pictures wait until their strips end */
    /* the aim's extra units (pr_board_set_ghosts) */
    struct { char type[GC_TYPE_LEN]; int32_t id; int8_t x, y, green; } ghost[4];
    int nghost;
    int8_t sel_on; /* a mech is selected: sel_id has the green outline (pr_board_set_selected) */
    int32_t sel_id;
    int rubble;                    /* the tile set's mountain_explode strip (terrain 2); -1 = none */
    int mine;                      /* combat/mine.png: an item tile (the base game's only item, Item_Mine); -1 = none */
    int platform_on, platform_off; /* I4: advanced/combat/healtile_on.png, _off.png (a used one); -1 = none */
    int freeze_mine;               /* combat/freeze_mine.png: an item tile of a freeze mission (Freeze_Mine); -1 = none */
    int iceblock;                  /* combat/iceblock.png: over a frozen unit; -1 = none */
    int belt_icon[4]; /* the arrow over a unit on a conveyor belt */
    int8_t belt[PR_TILES]; /* the custom tile is a belt in this direction; -1 = none */
    int groundcrack, crack_icon, snow_ground, lava, boost_icon, mites_icon, tele[2];               /* advanced/combat/groundcrack.png: a cracked tile (its Location in ae_images.lua); -1 = none */
    int hold[6];                   /* the web ("hold" grapple): effects/hold_back, hold_front, hold_0..3; -1 = none */
    int pod;                       /* combat/pod/crashed_pod.png: a pod tile (GC_TILE_POD); -1 = none */
    int pod_ftl;                   /* combat/pod/crashed_pod_ftl.png: the strange pod; -1 = none */
    int pod_empty;                 /* combat/pod/crashed_pod_empty.png: the track of a shot pod; -1 = none */
    int secret[4];                 /* combat/pod/secret_mountain, _rubble, _ice, _water: the Strange Object's light; -1 = none */
    int spawnblock;                /* combat/icons/icon_spawnblock.png: a pawn on a spawn tile; -1 = none */
    int emerge_icon;               /* combat/icons/icon_emerge.png: a free spawn tile; -1 = none */
    int shield[4];                 /* combat/shield2_back, shield2_front (tiles), shield_back, shield_front (pawns); -1 = none */
    uint8_t was_forest[PR_TILES];  /* the tile was a forest since the board was set up */
    uint8_t was_building[PR_TILES]; /* the tile was a building (its pieces): its rubble is the building's debris */
    int32_t seen_id[64];           /* the most health seen per pawn (health bars) */
    int16_t seen_hp[64];
    uint8_t seen_flip[64];         /* the pawn faces right (its image mirrored; pr_board_face) */
    int nseen;
    int collapse;                  /* tiles_SET/building_collapse.png (12 frames of 30 x 40); -1 none */
    int16_t structure_on[PR_TILES];     /* mission structure images (pr_board_set_structure); -1 = none */
    int16_t custom[PR_TILES];           /* Board:SetCustomTile images (pr_board_set_custom); -1 = none */
    uint8_t custom_whole[PR_TILES];     /* 1: the custom image takes the whole tile, also a mountain (the super volcano) */
    int16_t icon_image[PR_ICON_COUNT];  /* image per PR_ICON_*; -1 = not in the pack */
    PrIcon icons[PR_TILES][PR_ICON_SLOTS]; /* PR_ICON_* per tile (pr_board_set_icons) */
    uint8_t danger[PR_TILES]; /* the queued attacks' red stripes over any mark (pr_board_set_danger) */
    PrBoardFx fxq[PR_BOARD_FX];
    PrParticle part[PR_BOARD_PARTICLES];
    int npart;
    int nfxq;
    struct { /* strips with a time for each picture (pr_board_add_lengths) */
        char name[28];
        uint8_t n;
        uint16_t ms[PR_BOARD_LENGTH_N];
    } lens[PR_BOARD_LENGTHS];
    int nlens;
    struct {
        int8_t x, y;
        int16_t image;
        int16_t dy;    /* moved up or down (the deployment arrow: its tip on the landing tile) */
        uint32_t tint; /* 0xRRGGBB, 0: none */
    } env[PR_TILES];   /* environment tile marks (pr_board_set_env_marks) */
    int preview; /* the drawn state is an aiming preview: no shield / ice strips from it */
    int nenv;
    /* red flashes (pr_board_set_flash): the units on these tiles */
    int8_t flash_x[PR_SLIDES], flash_y[PR_SLIDES];
    int nflash;
    uint32_t flash_start;
    uint32_t flash_rgb; /* 0: red (the default) */
    PrSlide slide[PR_SLIDES];
    int nslide;
    int32_t pips[PR_SLIDES]; /* the pawns with a health bar (pr_board_set_pips) */
    /* every rectangle that pr_board_draw painted since pr_board_take_drawn
       (the interface is copied back over them) */
    /* tile bounces (pr_board_bounce): the tile and what stands on it are
       drawn lower (amount > 0) or higher by a few pixels, back in place
       after PR_BOUNCE_MS */
    struct {
        int8_t x, y, amount;
        uint32_t start;
    } bounce[GC_BOARD_MAX * GC_BOARD_MAX]; /* one a tile: a flood bounces them all (16 was full: sweep 2026-12-24, Mission_Tides) */
    int nbounce;
    /* a bounce of PR_BOUNCE_FALL and more: the tile falls away with all that
       is on it and does not come back (pr_board_fall_clear); start + 1, 0 none */
    uint32_t fall_at[GC_BOARD_MAX * GC_BOARD_MAX];
    uint32_t slide_at; /* pr_board_slide_up: start + 1, 0 none */
    int slide_dy;
    /* tiles falling away (pr_board_tile_drop): drawn as their old terrain
       until start, then sinking out of sight in PR_BOARD_DROP_MS */
    struct {
        int8_t x, y, terrain, health;
        int8_t marked; /* it had an environment mark: the mark falls too, and goes with the tile */
        uint32_t start;
    } tdrop[16];
    int ntdrop;
    int8_t terr_prev[GC_BOARD_MAX * GC_BOARD_MAX]; /* the terrain last drawn (new chasms drop) */
    int8_t terr_hp[GC_BOARD_MAX * GC_BOARD_MAX];   /* its health then */
    int terr_ok;
    /* landing mechs (pr_board_drop) */
    struct {
        int32_t id;
        uint32_t start;
    } drop[4];
    int ndrop;
    PrRect drawn_rects[16];
    int ndrawn;
    int npips;               /* -1: all pawns */
    int32_t moved_id[GC_PAWN_MAX]; /* pr_board_set_moved */
    int nmoved;
    int32_t hp_ids[16];      /* pr_board_set_hp_before */
    int16_t hp_before[16];
    int16_t hp_after[16];
    int nhp;
    int8_t tr_boost[64]; /* 1: boosted, 2: the last flash is its boost's */
    uint16_t tr_glow[64]; /* pr_board_glow's colour; 0: a repair's two green flashes */
    int16_t tr_gain[64];     /* another unit gained health: what it had, */
    uint32_t tr_gain_at[64]; /* and when (0 never): its new pips are yellow (VM recording 2026-12-30: PSION REGENERATION) */
    uint32_t tr_heal_at[64]; /* a mech gained health: when (0 never): the green flashes */
    struct { int32_t id; int16_t from, to; uint32_t start, gold; } fill; /* pr_board_set_hp_fill; id -1 none */
    int order_on;            /* the Unit Order overlay: 0 off, else the first enemy action's number (pr_board_set_order) */
    int16_t structure_broken[PR_TILES];
    int origin_x, origin_y;    /* anchor of tile (0, 0) */
    int8_t snow_x, snow_y, snow_w, snow_h; /* pr_board_snowfall */
    uint32_t snow_start, snow_until;      /* until 0: none */
    struct { int8_t x, y, w, h; uint32_t start, until; } rain[PR_BOARD_RAINS]; /* pr_board_rain; until 0: none */
    uint32_t shake_start, shake_until; /* pr_board_shake; until 0: none */
    int shake_dx, shake_dy;    /* the shake's offset in origin_x, origin_y now */
    uint16_t background;
    struct PrBase *base; /* the ground kept ready (pr_board_set_base); NULL: drawn each time */
    int16_t warning_bg; /* the enemy turn's backdrop pattern (pack half/combat/background_warning.png); -1 none */
    int drawn;                 /* 0: the next draw is a full draw */
    PrRect redraw;             /* an area the next draw redraws (w 0: none), pr_board_redraw */
    int width, height;         /* board size of the last draw */
    uint32_t sig[PR_TILES];    /* content of each tile at the last draw */
    PrRect box[PR_TILES];      /* screen area drawn for each tile at the last draw */
    /* the things drawn on each tile at the last draw (their check values and
       places): when only a unit moves, only its place is drawn again */
    PrThings things[PR_TILES];
} PrBoard;

/* Pack image names per terrain value (NULL: none): the floor, the image at
   tile health 1, the image with the acid tile flag. */
typedef struct {
    const char *normal[PR_TERRAIN_MAX];
    const char *low[PR_TERRAIN_MAX];
    const char *acid[PR_TERRAIN_MAX];
    const char *rubble; /* terrain 2: the last frame of this strip; NULL = none */
    const char *water;  /* terrain 3 without acid: this strip over the floor, with the "Water" entry's frames and time */
} PrFloorNames;

/* names may be NULL. A name of the form "combat/tiles_SET/FILE" that is not in
   the pack is looked up as "combat/tiles_grass/FILE" (the game's fallback,
   measured 2026-11-03). Returns the number of names found in neither form. */
int pr_board_init(PrBoard *b, const GdPack *pack, const PrFloorNames *names, int origin_x, int origin_y,
                  uint16_t background);

/* The next pr_board_draw redraws the whole frame. */
void pr_board_invalidate(PrBoard *b);

/* The next pr_board_draw also redraws area r (for example after a panel over
   the board is closed); the areas of several calls are joined. */
void pr_board_redraw(PrBoard *b, PrRect r);

/* The animation clock in ms (any start). Animated tiles whose frame changes
   are redrawn by the next pr_board_draw; the others are not. */
void pr_board_set_time(PrBoard *b, uint32_t ms);
/* Pawns whose health bar blinks from their health to before[k] (the health
   an attack will take; the bar shows for them). n 0: none. The part pulses
   between dark and middle green once a second (measured 2026-12-21). */
#define PR_HP_BLINK_MS 1000
/* After a hit the lost part is red, then fades to the empty colour (measured
   2026-12-21: 230 ms, then 240 ms). */
#define PR_HP_LOST_MS 230
#define PR_HP_LOST_FADE_MS 240
#define PR_GAIN_PIP_MS 900 /* the new pips of a unit that is no mech: yellow while its label stands */
#define PR_HP_SHOW_MS 750
void pr_board_set_hp_before(PrBoard *b, const int32_t *ids, const int16_t *before, const int16_t *after, int n);
/* A repair's bar (tester 2026-11-26: "the health bar filling simultaneously
   with pressing X"): pawn id's bar shows and its lit part grows from `from`
   to `to`, one pip each PR_HP_FILL_MS from start_ms, then stays
   PR_HP_FILL_HOLD_MS. The state's health is not used while it runs (the
   attack's frames show the health of before). id -1: none. Timing: ours. */
#define PR_HP_FILL_MS 150
#define PR_HP_FILL_HOLD_MS 1000
void pr_board_set_hp_fill(PrBoard *b, int32_t id, int from, int to, uint32_t start_ms);
/* One flash of the unit in a colour (565) with the tile's outline that rises:
   the nanobots' heal (green) and LEVEL UP! (white; video 1335_002 at 150.7 s).
   health: what the unit has now (no second flash for the same heal). */
void pr_board_glow(PrBoard *b, int32_t id, uint16_t color, int health, uint32_t start_ms);
/* unit id, not a mech, repaired itself: the two green flashes and the new pips
   (the robot leader, comparison video 0832_004 at 132.6 s) */
void pr_board_repaired(PrBoard *b, int32_t id, int from, int to, uint32_t start_ms);
/* after[k]: the health after the attack (0 for a kill: the whole bar blinks; the
   shown state may keep a killed unit at 1 health to show it). NULL: the state's health. */

/* A floating label over tile (x, y) until the board time reaches until_ms
   (the game's "THREATENED" over a building or mech that a Vek targets):
   text in the font, red on a dark red box. NULL font: no labels. */
struct PrFont;
void pr_board_set_label_font(PrBoard *b, const struct PrFont *f);
/* the game's Grid Coordinates (Options; VM picture 2026-12-22,
   battle_coords_timer.png): 1 to 8 on the board's lower left side from the
   bottom corner to the left one, A to H on the lower right side, white with a
   black edge, slanted along the side. f NULL: off */
void pr_board_set_coords(PrBoard *b, const struct PrFont *f);
void pr_board_set_label(PrBoard *b, int x, int y, const char *text, uint32_t until_ms);
/* The next labels: red (0, THREATENED), white (1, BLOCKED ENEMY) or green (2, UNIT REPAIRED). */
void pr_board_set_label_white(PrBoard *b, int white);
/* The game's floating alerts, up to eight at once, each for PR_ALERT_MS from
   the board time from (they fade in and out; videos 1280_001, 1328_001,
   1333_001, 1338_001, 1340_002). A unit's: a line with a tail down to it. A
   building's (PR_ALERT_BUILDING): the line centred over it with a triangle. A
   tile's (PR_ALERT_TILE): a long tail down to a bracket round the tile.
   count > 0: that number on the tile and the word of
   pr_board_set_alert_people under it, for PR_ALERT_PEOPLE_MS. */
#define PR_ALERT_MS 2000
#define PR_ALERT_PEOPLE_MS 1100
#define PR_ALERT_FADE_MS 130
enum { PR_ALERT_RED = 0, PR_ALERT_WHITE = 1, PR_ALERT_GREEN = 2, PR_ALERT_ORANGE = 3, PR_ALERT_PURPLE = 4, PR_ALERT_YELLOW = 5, PR_ALERT_COLORS = 6,
       PR_ALERT_BUILDING = 8, PR_ALERT_TILE = 16,
       PR_ALERT_HIGH = 32 /* PSION REGENERATION: 6 px right and up of the others (1257_002) */ };
/* returns the slot, for pr_board_alert_end: it fades out from now (-1: nothing) */
int pr_board_alert(PrBoard *b, int x, int y, const char *text, int style, int count, uint32_t from, uint32_t ms);
/* "+N XP" on the health bar of the unit on (x, y): one for each unit killed
   (video 1339_000 at 200.9 s: two kills, two labels at once) */
void pr_board_xp(PrBoard *b, int x, int y, const char *text, uint32_t until);
/* it rises and fades (VM lab 2026-12-26, 12 scenes: 21 px at an even speed,
   full for 0.27 s, gone after 0.52 to 0.56 s) */
#define PR_XP_MS 550u
#define PR_XP_FULL_MS 270u
#define PR_XP_RISE 21u
void pr_board_alert_end(PrBoard *b, int slot, uint32_t now);
/* an alert stands on (x, y) at now, not counting slot skip (-1: count all) */
int pr_board_alert_on(const PrBoard *b, int x, int y, uint32_t now, int skip);
void pr_board_set_alert_people(PrBoard *b, const char *word);
/* the enemy turn's backdrop shows the game's green RESISTED pattern until then */
void pr_board_resisted(PrBoard *b, uint32_t until_ms);
/* The small icons beside units (combat/icons/icon_X_glow.png at their own
   Location): the boss's skull, always; a psion's gift with the health bar.
   clear, then one call a unit. image: the pack's image index. */
/* the unit whose pilot speaks: the Radio picture over it and a yellow outline; -1 none */
void pr_board_set_radio(PrBoard *b, int32_t id);
/* 1: no chevron over the units that can act (the game while a weapon is armed: video 2026-12-22 21:39:58) */
void pr_board_hide_chevrons(PrBoard *b, int hide);
/* 1: the aimed attack's unit is boosted: its numbers are magenta */
void pr_board_set_boost_hit(PrBoard *b, int on);
/* 1: a time pod's tile looks empty (it has not landed yet) */
void pr_board_hide_pod(PrBoard *b, int on);
/* the tile (y * width + x + 1) that keeps the track of a shot pod; 0: none */
void pr_board_set_pod_track(PrBoard *b, int tile);
void pr_board_clear_unit_icons(PrBoard *b);
#define PR_UNIT_ICON_GAP (-2) /* an empty place in the row */
void pr_board_unit_icon(PrBoard *b, int32_t id, int image);
/* the same, only while the unit's health bar is there: a psion's gift after a
   hit or a heal (VM recordings 2026-12-30, tools/vm/vekrec.py) */
void pr_board_unit_icon_bar(PrBoard *b, int32_t id, int image);
/* A speech bubble under the label (same tile and time; "" none): black text
   on white, in font f, up to two lines split at the first space past half. */
void pr_board_set_bubble(PrBoard *b, const struct PrFont *f, const char *text);
/* The yellow dotted aiming arc of an artillery Vek from tile (fx, fy) to
   (tx, ty) until the board time reaches until_ms (0: none). */
void pr_board_set_arc(PrBoard *b, int fx, int fy, int tx, int ty, uint32_t until_ms);
/* one more arc of the same aim (a weapon with several shells), until the
   next pr_board_set_arc */
void pr_board_add_arc(PrBoard *b, int fx, int fy, int tx, int ty);
/* the preview arc's dot colour (RGB565) until the next pr_board_set_arc: a
   leap's green (VM clip 2026-12-19 09:56:02, the Vice Fist: dots about
   (45, 250, 48); the Jet Mech's leap clip: green too) */
void pr_board_set_arc_tint(PrBoard *b, uint16_t rgb565);
/* the dotted arc's height over a distance of dist tiles (ours: 20 + 8 a tile) */
int pr_board_arc_height(int dist);

/* The battle's first state: where a forest or a building stands before the
   first drawn state. A resumed battle and a replay need it: a destroyed
   building's heap and a burning forest look different from a destroyed
   mountain and burning ground. */
void pr_board_history(PrBoard *b, const GcState *first);

/* Tile (x, y) of a board of width w holds the mission structure NAME (as the
   script passed it to Board:AddUniqueBuilding, e.g. "str_power1"); NULL
   clears it. Returns 0, or -1 when the pack has no NAME_on image. */
int pr_board_set_structure(PrBoard *b, int x, int y, int w, const char *name);

/* Vek Mites left a mech since the last call: 1 and its tile (the caller plays
   the game's Emitter_Infected there), else 0. */
int pr_board_mites_gone(PrBoard *b, GcPoint *at);
/* Tile (x, y) of a board of width w shows pack image NAME instead of its
   floor (Board:SetCustomTile: conveyor belts, rails, silos); NULL: none.
   Returns 0, or -1 when the pack has no such image. */
int pr_board_set_custom(PrBoard *b, int x, int y, int w, const char *name);
/* Environment marks (an environment's Board:MarkSpaceImage calls): image
   NAMES[k] on tile (XS[k], YS[k]), multiplied by TINTS[k] (0xRRGGBB, 0: none);
   n 0: none. Images not in the pack are left out. TINT | PR_ENV_TOP: over a
   mountain too (the deployment's red X). */
#define PR_ENV_TOP 0x40000000u
void pr_board_set_env_marks(PrBoard *b, const int8_t *xs, const int8_t *ys, const char *const *names,
                            const uint32_t *tints, int n);
/* The pawns that show a health bar (n at most PR_SLIDES; n -1: all pawns,
   the default). The game shows it only on the hovered or selected unit and
   on units that are hit (comparison videos, 2026-11-06). */
/* The units on these n tiles flash red from start_ms (board time): flat red
   PR_BOARD_FLASH_SOLID_MS, then back to their colours over
   PR_BOARD_FLASH_FADE_MS (game burst 033032_9, 2026-11-17: each Vek at the
   mission end before the retreat). n 0: none. */
#define PR_BOARD_FLASH_SOLID_MS 290
#define PR_BOARD_FLASH_FADE_MS 220
/* pr_board_set_flash_rgb's colour with this bit: a resisted hit's flash on the
   building: flat 0.19 s, then the colour over the art, even less in 0.58 s (VM
   video 2026-12-23 10:29:25, 22 pictures) */
#define PR_BOARD_FLASH_SLOW 0x1000000u
#define PR_BOARD_FLASH_SLOW_MS 190
#define PR_BOARD_FLASH_SLOW_FADE_MS 580
void pr_board_set_flash(PrBoard *b, const int8_t *xs, const int8_t *ys, int n, uint32_t start_ms);
/* The same in colour rgb (0xRRGGBB) instead of red. */
/* The board shakes for ms (the game's Board:StartShake(T), T seconds; rows
   of SkillEffect:AddBoardShake). The whole board moves by a few pixels each
   frame (full redraws) and is back at its place at the end. Measured (game
   video 2026-11-27 21:35:50, a Terraformer: tools/vm/eventpic.py shake):
   -3 to +3 px on both axes, a new place each game picture (about 45 ms),
   no fade, the HUD still. The game's own random pattern is not known. */
#define PR_BOARD_SHAKE_PX 3
#define PR_BOARD_SHAKE_STEP_MS 40
void pr_board_shake(PrBoard *b, uint32_t ms);
/* The environment marks of tile (x, y) go (tester 2026-11-29: the mark should
   go once the effect has played there). */
void pr_board_clear_env_mark(PrBoard *b, int x, int y);
/* Tile (x, y) has become a chasm: draw it as old_terrain until start_ms,
   then let it sink. Measured on 6 tiles of three Cataclysm columns (VM
   videos 1376_002, 1309_002; 30 pictures a second): 25 pixels in 0.46 s in
   a straight line, evenly fading to nothing; with it go the environment's
   mark and sign, the queued stripes and the unit that dies there; smoke and
   units in the air stay. Water sinks too in an environment (marked); under
   a weapon it drains in place. */
void pr_board_tile_drop(PrBoard *b, int x, int y, int old_terrain, uint32_t start_ms);
#define PR_BOARD_DROP_MS 460
#define PR_BOARD_DROP_H 25
#define PR_BOARD_DRAIN_MS 450 /* water fades out over a new chasm (preview recording 2026-12-21, Support_Waterdrill) */
#define PR_BOARD_DROP_STEP_MS 140
/* snow falls over w x h tiles from (x, y) for ms (preview recordings
   2026-12-21, Support_Blizzard: 30 px/s, the air 1.5 tiles above the ground, all there after
   1 s). CLOSE MODEL: the places. The end: 1 s of
   fading (VM video 2026-12-22 14:10:31, the ice storm) */
void pr_board_snowfall(PrBoard *b, int x, int y, int w, int h, uint32_t ms);
/* rain falls onto w x h tiles from (x, y) for ms: the lightning storm (VM
   video 2026-12-22 21:22:19, 0.6 to 9.4 s, 24 pictures a second): streaks of
   1 x 9 pixels, 5 pixels a game frame (300 a second) straight down, grey
   white, 6 to 36 % strong; they start about 96 pixels over their place;
   about 62 a second onto each tile, from the start to the last one 2.0 s
   later. CLOSE MODEL: the places; one drop of four splashes, 3 pictures of
   45 ms (seen: 6 to 8 at a time, shapes read off by eye) */
void pr_board_rain(PrBoard *b, int x, int y, int w, int h, uint32_t ms);
#define PR_BOARD_RAIN_H 96       /* pixels it falls */
#define PR_BOARD_RAIN_FALL_MS 320 /* at 300 pixels a second */
#define PR_BOARD_RAIN_STEP_MS 16 /* a tile's next drop */
#define PR_BOARD_RAIN_SPLASH_MS 45 /* a picture of the splash, 3 of them */
#define PR_BOARD_RAIN_OUT_MS (PR_BOARD_RAIN_FALL_MS + 3 * PR_BOARD_RAIN_SPLASH_MS) /* the last drop is gone */
#define PR_BOARD_SNOW_OUT_MS 1000
#define PR_BOARD_SNOW_FLAKES 26 /* a tile */
/* the board's shake offset at time t (dx, dy; 0, 0 when none) */
void pr_board_shake_offset(const PrBoard *b, uint32_t t, int *dx, int *dy);
void pr_board_set_flash_rgb(PrBoard *b, const int8_t *xs, const int8_t *ys, int n, uint32_t start_ms, uint32_t rgb);
/* the units that have moved this turn: their active marker has no diamond */
void pr_board_set_moved(PrBoard *b, const int32_t *ids, int n);
void pr_board_set_pips(PrBoard *b, const int32_t *ids, int n);
/* lowers the most health seen for the pawn to cap (a bonus that went: the
   health psion's death; tester 2026-12-09: "it's supposed to reduce the MAX
   health", not leave an empty pip) */
void pr_board_cap_seen(PrBoard *b, int32_t id, int cap);
/* The game's Unit Order overlay, shown while its button is held (measured
   2026-11-13, Xbox right-stick click held 4.4 s in the bot VM): every unit
   shows its health bar, each enemy with a queued attack its place in the
   attack order (1, 2, ...). A short press shows nothing. The number's look
   (box, place, the legend panel, emerge numbers) is PROVISIONAL. */
void pr_board_set_order(PrBoard *b, int on);
/* Pawn ID turns toward a screen direction: dx > 0 faces right (the image
   mirrored; the game's unit images face left), dx < 0 left, 0 no change
. */
void pr_board_face(PrBoard *b, int32_t id, int dx);
/* Particles to draw (pr_emit.c); n 0: none. Each is drawn with the board
   tile under its centre. */
void pr_board_set_particles(PrBoard *b, const PrParticle *p, int n);
/* Pawns drawn off their tiles (n at most PR_SLIDES; n 0: none). */
void pr_board_set_slides(PrBoard *b, const PrSlide *s, int n);
/* The height a dropped object starts at (PR_ANIM_DROPPER_MS); its shadow
   (picture F of Shadow_Falling) for this draw; its landing: the rock's death
   strip (rock1d) in the tile's middle from its fifth picture, 77 % opaque,
   fading as it plays (lab clips bomb_drop, rock_and_pylon 2026-12-22, fitted) */
#define PR_BOARD_DROPPER_H 300
int pr_board_dropper_height(void);
void pr_board_fx_drop_shadow(PrBoard *b, int x, int y, int f);
/* A dropped pylon stands on tile (x, y) and rises: the game's strip
   tiles_lava_AddBuilding (the volcano's is the same) in the building's place:
   1.5 s closed, then 9 pictures of 0.1 s (final cave, VM video 2026-12-22
   21:48:52: landed at 10.7 s, rising from 12.3 to 13.1 s) */
void pr_board_build(PrBoard *b, int x, int y);
/* A unit that flies off (Pawn:FlyAway, the satellite rocket): the one-picture
   strip NAME climbs evenly from its place on the tile, opaque for the first
   PR_FLYAWAY_FADE_MS, then fades evenly to nothing (lab clip satellite
   2026-12-22, nine pictures fitted: 0.242 pixels a ms) */
#define PR_FLYAWAY_MS 343
#define PR_FLYAWAY_FADE_MS 191
#define PR_FLYAWAY_H 83
void pr_board_fx_flyaway(PrBoard *b, int x, int y, const char *name, uint32_t start_ms);
void pr_board_fx_rubble(PrBoard *b, int x, int y, uint32_t start_ms);
/* The screen offset in pixels of a tile offset (tx, ty), times num / den. */
void pr_board_tile_px(int tx, int ty, int num, int den, int *px, int *py);

/* The icons of each tile (index y * width + x, PR_ICON_SLOTS each,
   PR_ICON_NONE = empty), or NULL for none. The next draw shows them. */
/* armor takes 1 of each hit on p: its own or a living psion's; acid cancels it (core rules P3, P4, A4) */
int pr_armored(const GcState *st, const GcPawn *p);
void pr_board_set_icons(PrBoard *b, const PrIcon icons[][PR_ICON_SLOTS]);

/* The backdrop, the board's shadow and the ground (LAYER_WALL, LAYER_FLOOR)
   kept as one finished picture of the screen: a redraw copies its part, a
   tile whose ground changes is drawn new in it. The screen is the same with
   and without it (tests/test_board.c); on the device the shadow and the
   ground were more than half of a redraw's pixels (2026-12-23). The caller
   owns it (zeroed, 640 x 480 at most), copies of the board may share it. */
#define PR_BASE_PIXELS (640 * 480)
#define PR_BASE_STEPS 5 /* one picture for each step of the water: moving water costs a copy (2026-12-24) */
typedef struct {
    int ok;
    uint32_t key, since; /* what the whole picture depends on, seen first at (time_ms) */
    uint32_t sig[PR_TILES];
    PrRect box[PR_TILES];
    PrThings things[PR_TILES];
    uint16_t px[PR_BASE_PIXELS];
} PrBaseStep;
typedef struct PrBase {
    int at; /* the step in use; a board with no water uses the first one only (the others' memory is never touched) */
    long builds, tiles; /* whole pictures, tile parts drawn (tests, --perf) */
    PrBaseStep step[PR_BASE_STEPS];
} PrBase;
void pr_board_set_base(PrBoard *b, PrBase *base);
/* The aim's extra units, drawn until the next call (measured 2026-12-21):
   green 0: a unit that will move away, half through at its start tile (the
   unit itself is drawn at its landing tile); green 1: a unit that the attack
   puts down, in green. id: whose side it faces (-1 none). At most 4. */
/* The selected mech: its own outline in green (also where a move preview puts it); id -1: none */
void pr_board_set_selected(PrBoard *b, int32_t id);
void pr_board_clear_ghosts(PrBoard *b);
/* The icon of a row's own aim picture (SpaceDamage.sImageMark), or PR_ICON_NONE */
int pr_board_mark_icon(const char *image);
void pr_board_add_ghost(PrBoard *b, const char *type, int32_t id, int x, int y, int green);
/* The tiles a queued enemy attack hits: their red stripes stay over the other
   marks (move range, weapon area, preview; tester 2026-11-18: "in the base game
   it stays up"). NULL: none. */
void pr_board_set_danger(PrBoard *b, const uint8_t *danger);
/* Queued artillery arcs: n entries of (from x, from y, to x, to y, highlighted). */
void pr_board_set_qarcs(PrBoard *b, const int8_t (*arcs)[5], int n);

/* Start animation NAME of the pack on tile (x, y) at time start_ms (the
   board clock of pr_board_set_time); it is drawn until its last frame ends.
   Returns its length in ms, or -1 when the pack has no such animation with
   frames (or the list is full). */
int pr_board_fx_anim(PrBoard *b, int x, int y, const char *name, uint32_t start_ms);
/* A held strip's last frame stays this long after the strip, then the strip
   goes (a death: the corpse time, PROVISIONAL as PR_ANIM_CORPSE_MS). */
#define PR_BOARD_CORPSE_MS 500
/* The same, but its last frame stays until pr_board_fx_clear_held (a death
   strip: the corpse). */
int pr_board_fx_anim_hold(PrBoard *b, int x, int y, const char *name, uint32_t start_ms);
/* The health bar over the death strip added last: hp of max red, then black,
   for PR_HP_SHOW_MS (preview recordings 2026-12-22, Brute_KO_Combo,
   Ranged_KO_Combo, Support_Destruct: 11 dead units, each with the bar). */
void pr_board_fx_bar(PrBoard *b, int hp, int max, int look); /* look: 1 flying, + 2 with acid (green) */
void pr_board_fx_badge(PrBoard *b, int image); /* a psion's gift beside that bar; -1: none */
/* As pr_board_fx_anim, the frames backwards (a Vek's emerge strip as its burrow). */
int pr_board_fx_anim_reverse(PrBoard *b, int x, int y, const char *name, uint32_t start_ms);
/* the first picture of animation name (a unit's pawn:TYPE) falls from tile
   (x, y) out of sight in PR_BOARD_FALL_MS (a unit in a chasm) */
/* VM clip 2026-12-07 18:40:41 (vek_fall, a Crab pushed into the chasm): out
   of sight 4 pictures (24 a second) after it reaches the chasm; with this
   curve (gone at 0.7 of the time) 250 ms; was 500 (ours) */
#define PR_BOARD_FALL_MS 250
#define PR_BOARD_FALL_H 72
/* A death strip that goes with its unit (pr_board_fx_with) and plays on the
   tile ends, and the picture it shows now falls. ice: 1 in its ice block; 2: it
   flies up out of the picture instead (a flyer's retreat over water or a chasm:
   straight up, 225 of the game's pixels a second, two Hornets, VM lab 2026-12-26) */
#define PR_BOARD_UP_MS 1800
#define PR_BOARD_UP_PX_S 257
int pr_board_fx_fall(PrBoard *b, int x, int y, const char *name, int ice, uint32_t start_ms);
/* The strip added last stays on unit id while that one slides (pr_board_set_slides). */
void pr_board_fx_with(PrBoard *b, int32_t id);
/* The death strip of pr_board_fx_with on tile (x, y) ends (the water takes the unit). */
void pr_board_fx_sink(PrBoard *b, int x, int y);
/* Show image NAME on tile (x, y), offset (dx, dy), until
   pr_board_fx_clear_images. A NAME ending in _L.png or _D.png that is not in
   the pack is drawn as the _U.png or _R.png image. 0, or -1 (not found). */
/* a psion's icon over a unit that gains by it: 3 px right of the tile's
   middle, from 3 to 11 px above it in a straight line, 0.87 s (VM video
   2026-12-23 10:06:13, 20 pictures) */
#define PR_GAIN_MS 870
/* Armor stops a hit (VM video 2026-12-23 05:20:58, a Hornet on the Judo Mech):
   the shell NAME comes up on the unit in 480 ms and goes in 480 ms, evenly,
   with a yellow silhouette 1 px larger under it; the unit is half seen
   through at the middle. Its middle: 4 px over the tile's. */
#define PR_ARMOR_MS 960
int pr_board_fx_armor(PrBoard *b, int x, int y, const char *name, uint32_t start_ms);
int pr_board_fx_gain(PrBoard *b, int x, int y, const char *name, uint32_t start_ms);
int pr_board_fx_image(PrBoard *b, int x, int y, const char *name, int dx, int dy);
/* The same with alpha 0 (opaque) or 1 to 15 sixteenths. */
enum { PR_FX_UNDER = 16 }; /* the alpha for an opaque picture behind its tile's mountain */
int pr_board_fx_image_alpha(PrBoard *b, int x, int y, const char *name, int dx, int dy, int alpha);
void pr_board_fx_clear_images(PrBoard *b);
/* Forget the units' last health and flags (another board: no lost health, no
   shield or ice change is shown for it) */
void pr_board_forget_units(PrBoard *b);
/* A shell's round shadow on the ground, 6 px, at the offset (dx, dy) from the
   anchor of tile (x, y), under the units; gone with pr_board_fx_clear_images
   (preview recording 2026-12-21, Ranged_BackShot) */
int pr_board_fx_shadow(PrBoard *b, int x, int y, int dx, int dy);
/* A laser beam (the game's LaserArt, effects/laser*: tile pieces IMAGE_R /
   _U a whole tile step centred on its tile, R along x and U along y; _R1 /
   _R2 the half toward -x / +x, _U1 / _U2 toward +y / -y; _start, _hit):
   pr_beam_piece names the piece of tile k (0: the shooter's, len: the
   end's) of a beam of len tiles in direction (dx, dy); pr_board_beam shows
   the whole beam from s to t as images (pr_board_fx_image). */
void pr_beam_piece(const char *image, int dx, int dy, int k, int len, char *out, size_t cap);
int pr_beam_is_laser(const char *image);
void pr_board_beam(PrBoard *b, GcPoint s, GcPoint t, const char *image);
/* The length in ms of animation NAME (frames x frame time), or -1. */
int pr_board_anim_ms(const PrBoard *b, const char *name);
/* The strip `name` shows its picture i for ms[i] (Lengths in the game's
   animation table; the pack has one time a strip). After pr_board_init. */
void pr_board_add_lengths(PrBoard *b, const char *name, const int *ms, int n);

/* Tile marks (our UI, not game art): a dotted top face over the floor. */
enum { PR_MARK_NONE = 0, PR_MARK_REACH = 1, PR_MARK_TARGET = 2, PR_MARK_SELECTED = 3, /* the selected mech: its tile outlined in green, while it aims too (battle clips 2026-12-19 20:56 and 23:09) */
       PR_MARK_DANGER = 4, /* a queued enemy attack will hit the tile (G7 6b) */
       PR_MARK_HIT = 5,    /* the previewed attack changes the tile or its pawn: the target area's orange, the unit outlined in yellow (video 0707_065 at 86.3 s) */
       PR_MARK_DEPLOY = 6, /* a free tile of the drop zone during the deployment */
       PR_MARK_ATTACKER = 7, /* the tile of a Vek with a queued attack (light grey, no edge) */
       PR_MARK_ENEMY = 8,    /* the selected enemy's tile: a red outline (game video 0601_083 at 5:35) */
       PR_MARK_NOEFFECT = 9, /* a tile of the previewed attack where nothing changes: nothing drawn (the game; was a grey box, tester 2026-11-16, withdrawn 2026-11-17) */
       PR_MARK_HEAL = 10,    /* the previewed repair's unit: its outline in green (game video 0697_027) */
       PR_MARK_DEPLOY_HOVER = 11, /* the deployment: the drop zone's colour and the mech there outlined in yellow (game video 0639_005) */
       PR_MARK_FLASH = 12, /* the mission end's red flash: the tile filled red (game burst 033032_9) */
       PR_MARK_STRIKE = 13, /* a queued enemy attack about to run hits this tile: a dark red fill (comparison video 0707_065 at 55.6 s) */
       PR_MARK_ACTOR = 14,  /* the enemy that acts now: its tile light grey, its sprite outlined in red (same video) */
       PR_MARK_OUTLINE = 15, /* a unit's tiles outlined in yellow, no fill (the moving train: game video 0725_089) */
       PR_MARK_UNIT_PLAYER = 16, PR_MARK_UNIT_ENEMY = 17, /* the shade under a unit (the game's tips and battles, measured 2026-12-21: half (189, 190, 157) for the player's, (157, 151, 189) for the enemy's); the weapon tips use it */
       PR_MARK_HURT = 18,   /* the aim: the tile takes damage: half (157, 77, 75), its unit outlined in red */
       PR_MARK_PUSHED = 19, /* the aim: a push without damage: no fill, its unit outlined in yellow */
       PR_MARK_HURT_SELF = 20, /* as PR_MARK_HURT, no outline: the attacker's own damage at its landing tile */
       PR_MARK_HURT_UNIT = 21, /* the aim: a unit hurt on the tile it leaves: outlined in red where it lands, no fill */
       PR_MARK_HURT_OWN = 22, PR_MARK_HURT_OWN_SELF = 23, /* as PR_MARK_HURT and PR_MARK_HURT_SELF where the player's unit or
          a building stands: half (240, 130, 133), a pink (preview recordings 2026-12-22: Prime_WayTooBig, Ranged_DeployBomb_A, Ranged_RainingVolley) */
       PR_MARK_ACTING = 24, /* the acting enemy in its turn and its attack: as PR_MARK_ACTOR on a thick red tile edge (videos 1287_001, 1328_001) */
       PR_MARK_BASE_PLAYER = 25, PR_MARK_BASE_ENEMY = 26, /* the shade under every unit in a battle: the colours of PR_MARK_UNIT_PLAYER and _ENEMY at 48 % (fitted 2026-12-27) */
       PR_MARK_DEPLOY_REACH = 27, /* "Deployment Complete": a drop zone tile in the range of the mech under the cursor: the zone's fill round a small green diamond */
       PR_MARK_RANGE = 28,   /* the selected mech's move range (PR_MARK_REACH: a unit's under the cursor, the acting enemy's) */
       PR_MARK_TARGET2 = 29, /* a two-click weapon: the area of the second click */
       PR_MARK_FIRST = 30,   /* its first tile: a yellow fill, its unit outlined in yellow */
       PR_MARK_REPAIR = 31,  /* the selected mech's own repair: PR_MARK_SELECTED on the orange target tile (VM lab 2026-12-26); in a weapon preview only a grey outline */
       PR_MARK_COUNT };
/* An icon value with this bit: drawn in the highlight yellow (the queued
   attack of the enemy under the cursor: its dots and arrow; same video). */
#define PR_ICON_HIGHLIGHT 0x8000

/* Draw the state; cursor (-1, -1) = no cursor; marks: one PR_MARK_* per tile
   (index y * width + x), or NULL. Writes the changed rectangles (at most
   max) and returns their count: 0 = nothing changed. When more rectangles
   would be needed, one rectangle covers them all. */
int pr_board_draw(PrBoard *b, const GcState *st, GcPoint cursor, const uint8_t *marks, PrFrame *fb, PrRect *dirty,
                  int max);

/* A weapon's AddBounce(Point, amount) (the scripts name it: 104 call sites):
   the tile at (x, y) jumps by amount pixels at the game's size and comes
   back: down for a positive amount, 240 ms out and 240 ms back (measured on
   the previews of 2026-12-22, see bounce_dy). */
#define PR_BOUNCE_MS 480
void pr_board_bounce(PrBoard *b, int x, int y, int amount);
/* The end of Mission_Final (VM video 2026-12-22 21:48:32, two tiles measured
   picture by picture): a tile falls 100 pixels in 0.8 s, slow - fast - slow
   (half a cosine), and fades from 0.56 to 0.76 s; then the board leaves over
   the screen's top, faster and faster. */
#define PR_BOUNCE_FALL 100
#define PR_BOARD_CRUMBLE_MS 800
#define PR_BOARD_CRUMBLE_FADE_MS 560
#define PR_BOARD_CRUMBLE_GONE_MS 760
#define PR_BOARD_SLIDE_MS 620
void pr_board_slide_up(PrBoard *b);
void pr_board_fall_clear(PrBoard *b); /* a new battle: every tile there, the board in its place */
/* Pawn id lands on its tile (tester K4, 2026-11-19 and 2026-11-27: "the
   mechs drop after you confirm the deployment"): not drawn for delay ms,
   then drawn PR_DROP_H pixels higher, falling faster to its tile in
   PR_DROP_MS, the game's Shadow_Falling growing under it, and a dust puff
   when it lands. Game video 2026-11-27 01:29:40 (deployment confirmed): the
   first mech shows 0.2 to 0.3 s after the confirm, each next one about
   0.35 s later, each falls about 0.3 s. */
#define PR_DROP_MS 300
#define PR_DROP_H 150
#define PR_DROP_FIRST_MS 200
#define PR_DROP_STEP_MS 350
#define PR_DROP_SETTLE_MS 500 /* the last dust before MISSION START (game: about 2 s after the confirm with 3 mechs) */
void pr_board_drop_after(PrBoard *b, int32_t id, int delay_ms);
void pr_board_drop(PrBoard *b, int32_t id);
/* 1 while a landing runs (the caller keeps drawing) */
int pr_board_dropping(const PrBoard *b);

/* The rectangles that pr_board_draw painted since the last call (all draws
   of the frame, not only the last one's list); at most max, merged into one
   when there are more. Returns the count and forgets them. */
int pr_board_take_drawn(PrBoard *b, PrRect *out, int max);
/* Fewer rectangles for the same area: a pair becomes one when that covers no
   more pixels than the two, and the cheapest pairs until at most max are left.
   The new count. */
int pr_rects_join(PrRect *r, int n, int max);

/* The tile step of the pack given to the last pr_board_init (half a tile in
   pixels: 28 x 21 at the game's size; a larger board: pack.py --board-scale). */
void pr_board_step(int *step_x, int *step_y);
/* The pictures that tile (x, y) shows now, without a unit, marks and icons,
   from the ground up: the pack's image, its place from the tile's anchor in
   board pixels, the frame of its strip and their number. The count. */
typedef struct {
    int image, dx, dy, frame, frames;
} PrTilePiece;
int pr_board_tile_pieces(const PrBoard *b, const GcState *st, int x, int y, PrTilePiece *out, int max);

#endif
