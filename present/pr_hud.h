/* gridcore present: the combat interface around the board (tester,
 * 2026-11-11: "start in that order": the top bar, the mech panel, the turn
 * counter and objectives, the weapon panel, the tile box and the enemy
 * banner). Positions and colours are measured on the game's own pictures at
 * the 1:1 art scale (640 x 360; docs/research/hud.md); the 640 x 360 layout
 * sits PR_HUD_Y0 rows down on our 640 x 480 screen. Texts come from the
 * user's install (PrHudText, filled by the platform layer). */
#ifndef PR_HUD_H
#define PR_HUD_H

#include "gc_state.h"
#include "pr_font.h"

#define PR_HUD_Y0 60 /* the board's offset (the game's 640 x 360 layout centred) */

/* The interface is the game's measured 1:1 layout drawn PR_HUD_NUM /
   PR_HUD_DEN times as large (tester, 2026-11-11: "interface 1.5x, keep board
   1x"), each part from the nearest screen corner ("the UI should be in the
   corners"): layout x below 320 from the left edge, others from the right;
   layout y below 200 from the top, others from the bottom of 480. */
#define PR_HUD_FB_W 640
#define PR_HUD_FB_H 480
#define PR_HUD_ICON_COUNT 56 /* the name plate icon kinds (PR_ST_COUNT) */
#define PR_HUD_RECTS 24 /* pr_hud_rects (18 now: keep room; a list cut short drops the last rectangles, the banner's: tester 2026-11-28 artifacts) */
#define PR_HUD_END_ROWS 4
/* the mission end panel and its button, in screen pixels (centred) */
#define PR_HUD_END_RECT ((PrRect){ 150, 150, 340, 284 }) /* the panel with the pilots' row, the civilians row and the Continue plate */
/* the turn banner ("ENEMY TURN"): a dark band across the screen, light lines
   at its top and bottom (game video 0663_007 at 56.4 to 57.6 s: half-size
   rows 160 to 199 of the 360-row picture, x 32 to 584; ours centred on the
   480-row screen). Shown 1.2 s after End Turn, before the enemy actions. */
#define PR_HUD_BANNER_RECT ((PrRect){ 0, 212, 640, 56 }) /* taller */
/* measured 2026-12-22 (game video, two GAME OVER bands at 22 pictures a
   second): 1.36 s in all, up in 0.17 s, away in 0.22 s */
#define PR_HUD_BANNER_MS 1360
#define PR_HUD_VOICE_OPEN 8     /* the speech popup: 8 steps of 33 ms (video 2026-12-22) */
#define PR_HUD_VOICE_STEP_MS 33
#define PR_HUD_BANNER_IN_MS 170
#define PR_HUD_BANNER_OUT_MS 220
#define PR_HUD_NUM 3
#define PR_HUD_DEN 2
int pr_hud_x(int x);
int pr_hud_y(int y);
PrRect pr_hud_rect(int x, int y, int w, int h); /* a layout rectangle on the screen */


#define PR_HUD_LAYER_KEY 0xF81Fu /* PrHud.layer: nothing here */

#define PR_HUD_TILE_TEXT 216 /* a line of the tile box, bytes */
typedef struct {
    char power[2][64], defense[2][64];     /* Top_PowerGrid_1 and _2, Top_GridDefense_1 and _2; the same word twice (Russian): one line */
    char end_turn[96];                     /* Button_EndTurn */
    char undo[2][48];                      /* Button_Undo, split at its line break */
    char victory[72], turns[48], turn1[48]; /* Objective_EnemyRetreat, ..2 (turns), ..3 (turn) */
    char bonus_final[96]; /* Objective_Title_Final: the final battle's panel */
    char bonus[96], bonus_one[96];         /* Objective_Title, Objective_Title_One */
    char reset[72], reset_used[72];        /* Button_UndoTurn, Button_UndoTurnUsed */
    char reset_x[144];                      /* Gamepad_Reset_Turn_X "Reset ( x$1)": with more than one reset left (VM picture 2026-12-03 18:46) */
    char order[2][48];                     /* Combat_Attack_Order in capitals, two lines */
    char row_undo[72], row_reset[72], row_order[72]; /* the controller row, one line: Undo_Title, Reset_Title, Gamepad_Unit_Order ("": the above) */
    char warn[72], activity[96];           /* Enemy_Activity_1, Enemy_Activity_2 */
    char disabled[72], killed[72];         /* Pilot_Disabled, Pilot_EnemyDead */
    char turn_over[72];                    /* Pilot_TurnOver */
    char uses[72];                         /* Pawn_Box_Uses */
    char passive[72];                      /* Skill_Passive */
} PrHudText;

typedef struct {
    PrFont label, button, small; /* pack fonts font:label, font:button, font:small */
    PrFont banner;               /* font:banner, the turn band's words */
    int have_banner;
    int band_on, band_alpha;     /* the turn band shows; how strong (256: full; its fade) */
    uint16_t under[640 * 56];    /* the screen under the band (pr_hud_band) */
    PrFont toast;               /* font:toast, the message's header ("Pilot Found!") */
    int have_toast;
    PrFont smallb, title;        /* font:smallb (the button row), font:textb (unit and tile names): the game's bold */
    PrFont body; /* the tile box with two entries: the game's Nunito, 13 px */
    int have_body;
    int have_label, have_button, have_small, have_smallb, have_title;
    int bolt;             /* pack image ui/power.png; -1 = none */
    int star, star_off, power_off, core, core_off; /* reward icons */
    int attack_order, repair; /* ui/combat/attackorder_on.png, ui/icon_repair.png (halved) */
    int icon_move, icon_trait[PR_HUD_ICON_COUNT], icon_arrow[4]; /* combat/icons/icon_*.png (the name plate's icons) */
    const GdPack *pack;
    PrHudText text;
    uint32_t shown;       /* the signature of what is on the screen */
    uint16_t *layer;      /* the drawn interface, PR_HUD_FB_W x PR_HUD_FB_H (LAYER_KEY: empty) */
    int layer_ok;
    uint16_t *layer_old;  /* the layer before (a new one is drawn into this buffer) */
    PrRect ink[PR_HUD_RECTS]; /* set with the layer: what is drawn in each rectangle of pr_hud_rects (w 0: nothing) */
    uint16_t *fading;     /* pr_hud_fade_start: the interface as it was; NULL none */
    /* set by the caller before pr_hud_draw (or NULL): the rectangles the
       board drew in this frame. A forced draw with nothing changed copies
       the layer only there (2026-11-13: the copy of every interface
       rectangle was a quarter of an idle frame's time). */
    const PrRect *clip;
    int nclip;
    /* set by pr_hud_draw when it rebuilt its layer: the areas whose pixels
       were drawn before and are empty now (an element that shrank, moved or
       went). The caller redraws the board there (gap-patterns.md G1: old
       pixels stayed, e.g. a unit icon's foot under the name plate). */
    int had_temps;           /* the last layer had a temporary unit's box */
    PrRect vacated[PR_HUD_RECTS];
    int nvacated;
} PrHud;

#define PR_HUD_MECHS 3
#define PR_HUD_OBJS 4

/* one objective of the panel: its text (lines), the reward and its state */
typedef struct {
    char line[3][120];
    int nline;
    int reward, value; /* REWARD_REP 0 (stars), REWARD_POWER 1, REWARD_TECH 2; value: how many */
    int status;        /* OBJ_STANDARD 0, OBJ_FAILED 1, OBJ_COMPLETE 2 */
} PrHudObj;

/* one row of the mech panel */
typedef struct {
    int32_t id;
    int health, max_health;
    int armor;       /* the white health frame */
    int active;      /* can still act: bright pips */
    int selected;    /* the selected mech: olive row, yellow frame */
    int portrait;    /* pack image of the pilot (halved), -1 = none */
    int icon;        /* pack image hud/units/player/X_ns.png, -1 = none */
    char xp[8];      /* "+N" beside the row (a kill's XP; game burst 033032_9), "" = none */
    /* the pilot's XP bar (tester 2026-11-26; comparison 0724_459 at 60 s: a
       thin green bar on the portrait's left edge, filled from the bottom, a
       small mark at its foot): level -1 none (no campaign, the AI pilot),
       else 0 to 2 and xp256 the fill (0 to 256) */
    int level, xp256;
} PrHudMech;

/* the weapon panel of the selected mech (bottom left) */
typedef struct {
    int show, mech;   /* mech: the weapon frame and repair box too */
    char name[120], pilot[120];
    int icon, portrait;   /* hud/... _ns (halved); full/portraits/... (own size) */
    int nweapon, sel_weapon;
    int pulse_ms;         /* the selected mech has moved: ms since then, its weapons pulse (pr_hud_weapon_pulse); -1: no pulse */
    int weapon[2];        /* pack images weapons/X.png (the weapon's Icon) */
    int weapon_off[2];    /* 1: not powered (the game: greyed, not usable) */
    int uses[2];           /* a Limited weapon's uses left + 1; 0: no limit ("Uses: 1", VM survey 2026-12-25) */
    int weapon_passive[2]; /* a passive (Passive_*): no button badge (it is not fired) */
    /* the icons right of the name plate (tester 2026-11-28; game picture
       2026-11-28 15:25:19: the move icon with the move speed on it, the
       massive icon, then the tile's belt arrow): move speed (-1: no icon),
       PR_HUD_ICON_* bits, the belt's direction (-1 none) */
    int move, belt_dir;
    uint64_t icons;
    int done;   /* the mech has acted: the box dark, "Turn Over" */
    int hover;  /* only under the cursor, not selected: no button badges (game video 2026-12-26, 1739_001) */
    int wreck;  /* destroyed: the portrait dark, "Disabled" in red; no weapons, no repair box (VM lab 2026-12-26) */
    /* its weapons cannot fire where it stands: the words over each weapon (two
       lines, '\n' between; Pawn_Box_*), the picture beside them (pack image + 1,
       0: none); lab clips 2026-12-24 */
    char blocked[96];
    int blocked_icon;
    int blocked_ice; /* the ice stops the weapons only: a repair breaks it */
    int repair; /* pack image of the repair skill (hudsmall/weapons/repair*.png); -1: the small wrench */
    int bare;                  /* no portrait: the plate and the empty box */
    int ally;                  /* the player's unit that is no mech: portrait and weapons, no repair box */
} PrHudUnit;
/* a unit's statuses, in the order that the game shows them right of the name
   plate and in its UNIT STATUS window (VM survey 2026-12-25, tools/vm/infobox.py:
   Boost, Frozen, Mites before Massive; Burrower, A.C.I.D., Stable; Lava, Fire;
   the tile's and the psion's after Massive). CLOSE MODEL: the places of two that
   were not seen together. An Alpha Vek shows nothing (Status_purple is not used). Bits of PrHudUnit.icons: PR_ST(k) */
enum { PR_ST_BOOSTED, PR_ST_BOOSTED_ARI, PR_ST_MOVEDOWN,
       /* the pilot's level skills while they act (VM 2026-12-23) */
       PR_ST_OPENER, PR_ST_CLOSER, PR_ST_THICK, PR_ST_ADRENALINE, PR_ST_PAIN, PR_ST_REGEN_SKILL, PR_ST_CONSERVATIVE,
       PR_ST_FROZEN, PR_ST_MITES, PR_ST_WEB, PR_ST_SELF_REPAIR, PR_ST_NOFIRE, PR_ST_NOSMOKE /* the type's own */, PR_ST_MASSIVE, PR_ST_FLYING, PR_ST_ARMOR, PR_ST_BURROW,
       PR_ST_EXPLODE,
       /* the tile under it */
       PR_ST_WATER, PR_ST_ACID_WATER, PR_ST_LAVA, PR_ST_FIRE, PR_ST_ACID, PR_ST_SMOKE, PR_ST_ELECTRIC_SMOKE, PR_ST_FOREST, PR_ST_SAND, PR_ST_CRACK,
       PR_ST_TELE_A, PR_ST_TELE_B, PR_ST_SHIELD, PR_ST_STABLE,
       /* what a psion gives it */
       PR_ST_PSION_BOSS, PR_ST_PSION_HEALTH, PR_ST_PSION_ARMOR, PR_ST_PSION_REGEN, PR_ST_PSION_EXPLODE, PR_ST_PSION_FIRE, PR_ST_PSION_SPIDER, PR_ST_TENTACLE,
       PR_ST_SPAWNBLOCK, PR_ST_DANGER, PR_ST_KILL, PR_ST_POWEROFF, PR_ST_TEMP,
       PR_ST_KICKOFF, /* after Web, Massive, Flying (VM lab 2026-12-26) */
       PR_ST_SHIFTY, PR_ST_POSTMOVE, PR_ST_DOUBLESHOT /* the pilot's second action, while it is open */, PR_ST_LEADER, PR_ST_COUNT };
_Static_assert(PR_ST_COUNT <= PR_HUD_ICON_COUNT, "status icons");
#define PR_ST(k) ((uint64_t)1 << (k))
/* status K's name in the game's data: combat/icons/icon_NAME.png and the texts
   Status_NAME_Title / _Text (a pilot's skill, "Pilot_X": Pilot_XName / Desc) */
const char *pr_hud_status_name(int k);

#define PR_HUD_TILE_PIECES 12
/* the tile box (bottom right): the tile under the cursor */
typedef struct {
    int show;
    char title[120], text[8][PR_HUD_TILE_TEXT];
    int ntext;
    int image; /* the floor image, halved (hud/combat/tiles_SET/...); -1 none */
    struct {
        int image, dx, dy, frame, frames; /* the place from the floor image's corner, screen pixels */
    } piece[PR_HUD_TILE_PIECES]; /* what stands on the floor: the building, fire, smoke, a mine */
    int npiece;
    int pad;   /* TP1: the teleport pad's image over the floor, drawn halved; 0 none, else the pack image + 1 */
    int big;   /* 2: the wide box for a long text; 1: a tile that the environment marks: the larger box (PR_HUD_TILE_BIG), the mark's entry under the tile's */
    int plain; /* ground, a building, rubble: a mission's own text takes the entry's place */
    char mark_title[120], mark[4][PR_HUD_TILE_TEXT];
    int nmark;
    int fine; /* the texts were split for the small font */
    int mark_image; /* the mark's picture, the converter's small copy; -1 none */
    uint32_t mark_rgb; /* its colour (white: as it is) */
} PrHudTile;
/* the larger box */
#define PR_HUD_TILE_BIG pr_hud_rect(470, 262, 162, 90)

/* What the interface shows. */
typedef struct {
    int power;        /* the grid power, 0 to 8 */
    /* the power bar's last slots (pr_hud_power_fx): PR_HUD_POW_...; how many; the time in it, ms */
    int pow_kind, pow_n, pow_ms;
    int resist;       /* 0 to 4: the frames of the power bar, mech panel, turns and objectives go green (the grid resisted) */
    int defense;      /* the grid defense in %; -1 = not known (not drawn) */
    int defense_up; /* it just went up: 1 its words yellow, 2 green (at the most) */
    int battery_on, battery; /* the device battery in %; battery_on 0: not drawn */
    int player_turn;  /* the End Turn and Undo buttons show in the player turn */
    int can_undo;     /* Undo Move is lit */
    int power_only;   /* 2: the banner and the voice box alone (the final cave's opening); 1: GAME OVER: the power bar and the banner alone (clips 2026-12-20, 2026-12-21) */
    int enemy_turn;   /* the enemy turn's banner instead of the buttons */
    int end_off;      /* End Turn is dim: the training battle's lesson is not over (Game:BlockNextTurn) */
    int reset;        /* Reset Turn: 0 dim, 1 lit (a reset would change something), 2 used */
    int nmech;
    PrHudMech mech[PR_HUD_MECHS];
    int nally;                 /* allied units (the player's non-mechs): small rows under the mechs */
    /* the deployment panel (game burst 012945_3): 1 placing (title "Deploying
       MECH" and the instruction), 2 complete (title, text and the confirm key) */
    int deploy;
    char deploy_title[144], deploy_text[192], deploy_key[96];
    /* the deploying mech's icon (pack image, -1 none); the mechs still to
       place (Deploy_Remaining; tester 2026-12-01, D2 / D4) */
    int deploy_icon, ndeploy_left, deploy_left[3];
    char deploy_remain[96];
    int end_confirm;           /* End Turn armed: 1 the blink's dark phase, 2 its yellow phase (ours) */
    int end_ready;             /* every unit has acted: End Turn lit, steady */
    int reset_left;            /* Reset Turns left; 2 or more: "x2" in the box */
    int reset_confirm;         /* Reset Turn armed (first Select press): as end_confirm */
    int allies_open;           /* the ally rows show; else only the game's tab under the mechs */
    PrHudMech ally[PR_HUD_MECHS];
    int ntemp;                 /* temporary units (the walking bomb): a small box beside the row temp_row of their mech */
    PrHudMech temp[PR_HUD_MECHS];
    int temp_row[PR_HUD_MECHS];
    PrHudUnit unit;
    PrHudTile tile;
    /* the Attack Order legend (L1 held; the game's panel at the top right in
       place of the objectives, controller session 2026-11-18): a row a step,
       its number or range (red when the step happens, grey "0" when not), the
       game's Order_ text, an icon (pack image; -1 none) */
    struct {
        int show, n;
        char num[8][8], label[8][96];
        int active[8], icon[8];
    } order;
    char timer[120];   /* the Game Timer UI (Options): "Game Time: H:MM:SS" over the turns box; "" off */
    int turns_left;   /* "Victory in N turns"; -1 = no box */
    int nobj;
    int obj_final;     /* the final battle: the title "Primary Objective" (game video 2026-12-23) */
    int obj_collapsed; /* only the objectives panel's title tab (the larger board: the panel covered tiles) */
    PrHudObj obj[PR_HUD_OBJS];
    /* The mission end panel (the game's "Region Secured" panel, video
       0601_083 at 0:03: the title, one row per objective with its stars, the
       CONTINUE button). Not shown yet: the pilots' XP and "Civilians
       Protected" (campaign data, M2). */
    struct {
        int show;
        char title[144], cont[72];
        int n;
        struct {
            char text[192];
            int lit, total; /* stars: got and possible */
            int reward;     /* as PrHudObj.reward: 0 stars, 1 grid power, 2 reactor core */
        } row[PR_HUD_END_ROWS];
        /* the pilots' row (campaign; VM picture 2026-11-27, Region Secured:
           each pilot's portrait, "+N XP", "have/need"); npilot 0: none */
        int npilot;
        /* how much shows (the game's tick-in, video 2026-11-28 02:55: the
           rows one by one about 0.3 s apart, then the pilots, then
           Continue): rows first, then 1 more for the pilots, 1 for Continue */
        int shown;
        struct {
            int portrait; /* pack image (halved portrait), -1 none */
            char gain[48], have[48];
        } pilot[3];
        /* "Civilians Protected" (Victory_Civilians) and the number shown
           now (the game counts it up: 0, 143, 287, 683, 1000 in about 1.3 s,
           video 2026-11-28 02:55); civ_title "": no row */
        char civ_title[96];
        int civ_shown;
    } end;
    /* the hint line at the bottom (the game's controller hints: a glyph and
       its words, Gamepad_SelectUnit ...; no box): "" none */
    char hint[288];
    /* a speech popup (the game's voice popups, dialogs.lua AddVoicePopup:
       the speaker's portrait and the line; the CEO's at the mission end):
       show 0: none */
    struct {
        int show;
        int phase;    /* opening and closing: 1 to PR_HUD_VOICE_OPEN (0: open) */
        int portrait; /* pack image, -1 none */
        int over;     /* a pack image + 1 over the portrait (the pilot who leaves), 0 none */
        char name[120];
        char text[600];
    } voice;
    char banner[96]; /* the turn banner's text; "" none */
    char banner2[120]; /* its second line (small: "3 Turns Remaining"); "" none */
} PrHudState;

void pr_hud_init(PrHud *h, const GdPack *pack, const PrHudText *text);

/* The screen rectangles of the interface (for the board's dirty test). */
int pr_hud_rects(PrRect *out, int max);
/* the speech popup's rectangle (the board under it is drawn again when it goes) */
PrRect pr_hud_voice_rect(void);
/* where a part of the interface is, for a tip's arrow (pr_tip.h) */
enum { PR_HUD_AT_POWER, PR_HUD_AT_UNDO, PR_HUD_AT_END, PR_HUD_AT_WEAPON, PR_HUD_AT_TURNS, PR_HUD_AT_OBJS };
PrRect pr_hud_place(int part);
/* the hint line's rectangle (screen) */
#define PR_HUD_HINT_RECT ((PrRect){ 108, 461, 348, 19 }) /* between the portrait and the tile box */

/* the speech popup alone in the rectangle r (the maps) */
void pr_hud_toast_draw(PrHud *h, const char *head, const char *text, int portrait, PrRect r, PrFrame *fb); /* "Pilot Found!" */
void pr_hud_voice_draw(PrHud *h, const PrHudState *hs, PrRect r, PrFrame *fb);

/* before pr_hud_draw: the turn band shows (on) at the strength alpha (0 to
   256). painted: what the board painted in this frame */
void pr_hud_band(PrHud *h, int on, int alpha, const PrFrame *fb, const PrRect *painted, int n);

/* The interface as it is now fades away (Mission_Final's end, VM video
   2026-12-22 21:48:32: 0.6 s): kept by _start (0: nothing to keep), drawn
   a256 strong over a copy of the frame by _draw; 0 frees it. */
#define PR_HUD_FADE_MS 600
int pr_hud_fade_start(PrHud *h);
void pr_hud_fade_draw(PrHud *h, PrFrame *fb, int a256);
/* Draw the interface when hs differs from what is shown, or when force
   (the board drew under it). Returns the number of rectangles drawn into
   out (0 when nothing changed). */
int pr_hud_draw(PrHud *h, const PrHudState *hs, PrFrame *fb, int force, PrRect *out, int max);
/* The power bar's slots while something happens to them (VM video of log 1412,
   2026-12-23 11:46:31 and 11:33:01), drawn on their own as the weapon pulse:
   RISK: an aimed or a coming attack takes pow_n: they go between 22 and 80 %
   of their orange, 1 s up and down; LOST: the pow_n slots after the last one
   full red for 0.5 s, faded out 0.46 s later, their red frame until 1.48 s;
   RESISTED: the pow_n last slots green for 1.45 s. Returns 1 and the rectangle. */
enum { PR_HUD_POW_NONE, PR_HUD_POW_RISK, PR_HUD_POW_LOST, PR_HUD_POW_RESISTED };
#define PR_HUD_POW_RISK_MS 1000
#define PR_HUD_POW_RED_MS 500
#define PR_HUD_POW_FADE_MS 460
#define PR_HUD_POW_LOST_MS 1480
#define PR_HUD_POW_RESISTED_MS 1450
int pr_hud_power_fx(PrHud *h, const PrHudState *hs, int force, PrFrame *fb, PrRect *out);
/* the weapon slots of a mech that has moved, pulsing yellow (unit.pulse_ms);
   drawn when the level changed or FORCE. Returns 1 and their rectangle. */
int pr_hud_weapon_pulse(PrHud *h, const PrHudState *hs, int force, PrFrame *fb, PrRect *out);
/* "Deployment Complete": the Confirm Deployment button, its fill pulsing gold
   once in 1.02 s (MS: the time in the pulse); drawn when its level changed or
   FORCE. Returns 1 and its rectangle when drawn. After pr_hud_draw. */
int pr_hud_deploy_button(PrHud *h, const PrHudState *hs, int ms, int force, PrFrame *fb, PrRect *out);

/* other texts (a change of the language); the top row's boxes are as wide as
   their words need, as the game's (Russian: a wider End Turn, VM 2026-12-26) */
void pr_hud_set_text(PrHud *h, const PrHudText *text);

#endif
