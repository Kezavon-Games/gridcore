/* gridcore presentation: the campaign's screens (M3): the menu, the squad
 * choice, the island map's offers, the reward, the shop, the hangar, the
 * upgrades, the next island. One layout for all (tester 2026-11-26: "a jump
 * in the in-between mission screens"; our own drawing, in the spirit of the
 * game's controller mode):
 *   a header band: the title, the squad's resources as chips;
 *   a subtitle line;
 *   the items as cards (an accent bar, up to four lines, a tag at the right:
 *   a price, TIME POD, SOLD); the cursor's card framed and lit;
 *   when an item has a detail text: a panel at the right with the cursor's
 *   item and that text, word-wrapped;
 *   a hint band: the buttons as glyphs (pr_glyph.h), centred. */
#ifndef PR_CAMP_H
#define PR_CAMP_H

#include "gd_pack.h"
#include "pr_font.h"
#include "pr_board.h"

#define PR_CAMP_ITEMS 64 /* the achievements list: 56 */
#define PR_CAMP_LINES 4
#define PR_CAMP_CHIPS 4

/* the accent of a card or a tag */
enum { PR_CAMP_PLAIN, PR_CAMP_GOLD, PR_CAMP_TEAL, PR_CAMP_RED, PR_CAMP_GREEN };

/* one mech of a squad */
typedef struct {
    char name[120], cls[72];
    int icon, weapon;          /* pack image + 1 (icon: the HUD's small one) */
    int sprite, sx, sw, sh;    /* the unit's own picture: pack image + 1, its first frame */
    int oy;                    /* its place on its tile (the game's offset down, its own pixels) */
    int hp, move;
    char wname[120], wtext[600]; /* the first weapon's name and description (the examine tip) */
    char wid[48];               /* its id: the tip's animation */
} PrCampMech;
/* one squad of the squad screen (PR_CAMP_STYLE_SQUAD) */
typedef struct {
    char name[144];
    int locked, price;         /* a squad to buy: its price in coins */
    int ach[3];                /* pack image + 1 */
    PrCampMech mech[3];
    int medal[3];              /* the victory medals for 2, 3, 4 islands: the frame (0 grey, 1 Easy .. 4 Unfair) */
    int earned;                /* its achievements earned (0 to 3) */
    int ach_on[3];             /* each achievement earned */
    int kind;                  /* 0 a squad, 1 the game's Random Squad spot, 2 Custom Squad */
    int sq;                    /* the squad's index in the caller's list (-1 for the spots) */
    char ach_title[3][144], ach_text[3][420]; /* the achievements' texts (the examine tip) */
} PrCampSquad;
/* one pilot of the pilot screen */
typedef struct {
    char name[120];
    int portrait;              /* pack image + 1 */
    int bare;                  /* the portrait has no cockpit behind the figure (hangar/portraits) */
    int locked;                /* not unlocked yet: drawn dark, not chosen */
    int sx, sw, sh;            /* sw > 0: a part of the image (a unit's first frame: the mech picker) */
    char ability[144];          /* the pilot's ability (Pilot_<Skill>_Title); empty: none */
    char desc[780];            /* its text (Pilot_<Skill>_Text) */
    char skill[2][144];         /* the skills of its levels (the last timeline's pilot); "" none */
} PrCampPilot;
enum { PR_CAMP_STYLE_CARDS = 0, PR_CAMP_STYLE_PAUSE = 1, PR_CAMP_STYLE_MAIN = 2, PR_CAMP_STYLE_SQUAD = 3,
       PR_CAMP_STYLE_SQUADSEL = 4, PR_CAMP_STYLE_PILOTSEL = 5, PR_CAMP_STYLE_DIFFICULTY = 6,
       PR_CAMP_STYLE_CONFIRM = 7, PR_CAMP_STYLE_WORLD = 8,
       PR_CAMP_STYLE_ISLAND = 9, PR_CAMP_STYLE_PREVIEW = 10,
       PR_CAMP_STYLE_REWARD = 11, PR_CAMP_STYLE_SHOP = 12, PR_CAMP_STYLE_UPGRADE = 13,
       PR_CAMP_STYLE_SECURED = 14 };

/* PR_CAMP_STYLE_UPGRADE (the game's mech upgrade screen, VM pictures
   upg_*, tester 2026-12-01): the places the D-pad moves between */
enum { UPG_MECH = 0,            /* 0 to 2: the mechs (the header; L2 / R2, not the D-pad) */
       UPG_PILOT = 3,           /* the pilot's name: change the pilot (storage) */
       UPG_SKILL = 4,           /* 4 to 6: the pilot's ability and two skills */
       UPG_INSTALL = 7, UPG_UNDO = 8, UPG_HEALTH = 9, UPG_MOVE = 10,
       UPG_WEAPON = 11,         /* + 4 w: weapon w's card (change it), + 1 its power, + 2 / + 3 its upgrades */
       UPG_STORE = 19,          /* 19 to 21: the storage's slots */
       UPG_TEST = 22, UPG_NSPOT = 23 };
typedef struct {
    char name[144];
    int image;                 /* the weapon's picture (pack image + 1), 0: an empty slot */
    int power_size, power_on;  /* the weapon's own power: pips, lit (0 0: needs none) */
    int wrong_class;           /* +1 power: not the mech's class */
    int passive;               /* a passive (its table's Passive field): the game's PASSIVE tab under the name */
    char up[2][120];
    int up_size[2], up_on[2];  /* the upgrades: pips (0: none), lit */
    char tip[3][960];          /* power, upgrade 1, upgrade 2: title, '\n', text */
    char wid[48];              /* the weapon's id (its tip animation); "" none */
    char now[48];              /* the id with the powered upgrades (WID, _A, _B or _AB): the card's info */
} PrUpgWeapon;
typedef struct {
    int mech;                  /* the mech shown (squad[0].mech[...]) */
    char cls[144];              /* "Mech Class: Prime" */
    char pilot[144], level[144], skill[3][144];
    char skill_tip[3][960];
    int portrait;              /* pack image + 1 */
    int power, cap;            /* the reactor column: free power (green), its length */
    int used, bonus;           /* the power in use (hollow ovals at the column's bottom; the game's pictures upg_23201, upg_12801) and the free pilot bonus within power (yellow) */
    int health_on, move_on, cores;
    int pilot_size, pilot_on;  /* the pilot's ability: its power slots and those on (0: needs none) */
    char health_tip[960], move_tip[960], install_tip[960];
    PrUpgWeapon w[2];
    int store_img[3], store_pilot[3], page, pages;
    char store_name[3][144];
    int unequip_k;             /* choosing an equipped slot: the storage box (0..2) after the items, "Unequip"; -1 none */
    char store_tip[3][960];    /* L2 held on a storage slot: the name, '\n', the text */
    char store_wid[3][48];     /* a stored weapon's id (its tip animation); "" a pilot or none */
    int store_wrong[3];        /* a stored weapon of another class than the mech's (1 power more; the game's Wrong_Class) */
    char mclass[24];           /* the mech's class (Prime, Brute ...) */
    char lbl_wrong[96];        /* Wrong_Class: "Wrong Class" */
    char lbl_passive[72];      /* Skill_Passive: "PASSIVE" */
    int spot;                  /* the selected place (UPG_*) */
    int pick;                  /* choosing from storage: 0 no, 1 / 2 weapon 1 / 2, 3 a pilot */
    char msg[288];              /* a refusal ("Not enough power") */
    char lbl_pilot[72], lbl_reactor[72], lbl_stats[72], lbl_storage[72], lbl_install[72], lbl_test[192], lbl_page[72];
    char lbl_health[72], lbl_move[72];
    /* the game's controller layout */
    int info;                  /* L1 held: the selected place's tip */
    int flash;                 /* 1: the reactor flashes red (no core to install), 2: not enough power */
    int pilot_avail, weapon_avail; /* pilots / weapons in storage: "Pilot Available" in an empty slot */
    char lbl_upgrade[72], lbl_undo[72], lbl_toggle[96], lbl_info[72], lbl_close[72], lbl_wavail[96], lbl_pavail[96];
} PrCampUpg;
typedef struct {
    char title[192], header[336], hint[336];
    /* pictures: the pack, and the
       header's coin (pack image + 1; 0 none) with its count */
    const GdPack *pack;
    int coin1, coins;
    int bg1; /* the backdrop tiled from this pack image + 1 (the game's strategy/bg.png); 0: our own */
    /* PR_CAMP_STYLE_PAUSE (tester 2026-11-28: "replace the menus with the
       visuals from the game"; the game's pause menu, VM picture 2026-11-28
       23:59): the battle behind at half brightness (backdrop: a 640 x 480
       copy, NULL none), a centred panel with the title and a column of boxed
       buttons (a rule before item sep_before, -1 none), a panel at its right
       with sections (side lines; side_head[k] 1: a section title) */
    int style;
    const uint16_t *backdrop;
    int sep_before;
#define PR_CAMP_SIDE 16
    char side[PR_CAMP_SIDE][120];
    int side_head[PR_CAMP_SIDE], nside; /* side_head: 0 a value in a box, 1 a section title, 2 the icon row, 3 a dim line, 4 a bright line, 5 / 6 an island in the Island Progress box (6: secured) */
    /* the side panel's icons (the squad's achievements: pack image + 1, 0 none),
       their texts for the popup; focus_side 1: the D-pad is on them
       (icon_sel), popup 1: the selected one's popup shows */
    int icons[3], nicons, focus_side, icon_sel, popup;
    /* PR_CAMP_STYLE_MAIN (the game's main menu, VM picture act_69046): the
       art layers (pack image + 1: sky, far skyline, near skyline, the mech;
       0 none) anchored at the bottom right, the title (pack image + 1) at
       the top left, the items as dark bands at the left (the cursor's wider
       and gold) */
    int art[4], title1;
    int medal_fr[3]; /* PR_CAMP_STYLE_PAUSE: the campaign squad's medals (frames, as PrCampSquad.medal) */
    /* PR_CAMP_STYLE_SQUAD (the game's squad screen, VM picture sqd_4037): the
       hangar (art[0], art[1]) at the left, Back / Start at the top, the
       cursor's squad in a panel at the right: its name, its achievements
       (icons per squad), its three mechs; Left / Right change the squad */
#define PR_CAMP_SQUADS 16
    PrCampSquad squad[PR_CAMP_SQUADS];
    /* the squad screen's Time Traveler box (focus_side 1: it has the focus)
       and its icons: the medals (pack image + 1, 5-frame strips), HP, move */
    char pilot_name[120], pilot_text[480];
    int pilot_portrait, medal[3], icon_hp, icon_move;
    int hangar_clouds, hangar_drift; /* the clouds under the sky (+ 1) and how far they are, screen pixels */
    int hangar_l, hangar_r, hangar_mask, hangar_red, hangar_shadow; /* the start scene's pictures (+ 1; shadow: the first of 13) */
    int pilot_travels; /* that pilot comes from the last timeline */
    /* L1 held on that box (show_info): the name, the ability and the skills
       of the levels ("" none; tester 2026-12-23) */
    char pilot_skill[2][144], lbl_skills[72];
    /* the mech the Time Traveler pilots (0 to 2; Up / Down in that box,
       tester 2026-12-01) and the font between label and button (NULL: label) */
    int pilot_mech;
    /* the squad box's examine cursor (tester 2026-12-11, the game's D-pad
       "Examine"): 0 off, 1 to 3 an achievement, 4 to 6 a mech; its tip box */
    int exam;
    /* the medals' tip texts (Hangar_Island_Victory_Title, _2, _3, _4): exam 7 to 9 */
    char medal_title[192], medal_text[3][480];
    const PrFont *mid, *label, *name15, *btn; /* btn: the 22 px font */
    const PrFont *text, *textb;               /* 13 px Nunito, regular and bold (NULL: the small font) */
    const PrFont *textl, *textlb;             /* 15 px Nunito, regular and bold (NULL: the 13 px ones) */
    /* the selection screens: coins, the total earned, the page; the pilots */
    int coins_total;
    int coin_big;              /* the large coin picture (pack image + 1) */
    int coin_small_off, medal_small[3]; /* the rails' grey coin and small medals (pack image + 1) */
    /* Squad Selection's words (the install's text ids, filled by the caller) */
    char lbl_random[96], lbl_custom[96], lbl_secret[96], lbl_locked[96], lbl_total[144], lbl_viewach[144];
    /* Difficulty Setup: the row under the cursor (0 the difficulty, 1 to 4 the
       Advanced Content boxes, 5 Start); the boxes that are checked (bits) and
       that can be (bits) */
    int diff_row, checks, checks_open;
    int show_info;             /* the selected squad's info popup (Squad Selection, Y) */
    char info[960];            /* its text */
    int pilot_info;            /* PILOTSEL: two rows a page and the selected pilot's ability box */
    int lock_img; /* main_menus/lock.png (+1): a locked pilot's name and text */
    char lbl_special[72];      /* PILOTSEL: Pilot_Special ("Special") */
    char lbl_find[240];         /* PILOTSEL: Hangar_Pilot_Unlock, the line over the cards */
#define PR_CAMP_PILOTS 48 /* the Custom Squad: every squad's mechs, 42 */
    PrCampPilot pilot[PR_CAMP_PILOTS];
    char icon_title[3][192], icon_text[3][600];
    /* PR_CAMP_STYLE_WORLD (the game's island choice, VM picture act_72941):
       the sea (art[0]), the four islands (pack image + 1; their outline
       images for the selected one) at their places, isl_item: the island's
       item (-1: not to choose, a secured island); its centre for the D-pad */
#define PR_CAMP_ISLANDS 5 /* the four, then the volcano (the final battle: from two secured islands on) */
    int isl_img[PR_CAMP_ISLANDS], isl_out[PR_CAMP_ISLANDS], isl_x[PR_CAMP_ISLANDS], isl_y[PR_CAMP_ISLANDS], isl_cx[PR_CAMP_ISLANDS],
        isl_cy[PR_CAMP_ISLANDS], isl_item[PR_CAMP_ISLANDS];
    char lbl_secured[72];      /* Island_Secured_Text, on the islands with no item */
    /* an island that the player has not unlocked yet (VM 2026-12-24, a new
       profile): dark, "Unavailable" on it, a white outline under the cursor
       and the box Island Locked; it cannot be chosen */
    int isl_lock[PR_CAMP_ISLANDS];
    char lbl_unavail[72], lbl_isllock[96], isl_need[PR_CAMP_ISLANDS][192];
    /* the chosen island's panel (game video 2026-12-23 14:50:14): the
       corporation's text, its CEO, its environment, the Threat Scanner (the
       island's Vek types and its leader); the volcano: a name and one line */
    struct {
        int on;
        char text[600], ceo[120], env[120];
        int ceo_img, env_img, nvek, vek[8], psion[8], boss;
    } isl_info[PR_CAMP_ISLANDS];
    int isl_quiet; /* no panel now (the first map's speech box is there) */
    char lbl_ceo[48], lbl_env[72], lbl_scan[120], lbl_vek[48], lbl_leader[72];
    /* PR_CAMP_STYLE_ISLAND (the game's island map, VM picture act_72943): the
       sea (art[0]), the island's regions (piece and outline: pack image + 1)
       at their places, each in its state's colour (reg_state: the region
       state; reg_item >= 0: offered, that item), the name (red and green
       ones) and the reward icons (pack image + 1) at its centre */
#define PR_CAMP_REGIONS 8
    int reg_img[PR_CAMP_REGIONS], reg_ol[PR_CAMP_REGIONS], reg_x[PR_CAMP_REGIONS], reg_y[PR_CAMP_REGIONS];
    int reg_cx[PR_CAMP_REGIONS], reg_cy[PR_CAMP_REGIONS], reg_item[PR_CAMP_REGIONS], reg_state[PR_CAMP_REGIONS];
    char reg_name[PR_CAMP_REGIONS][96];
    int reg_icon[PR_CAMP_REGIONS][6], reg_nicon[PR_CAMP_REGIONS];
    char warnbox[2][480]; /* the boss on the map: "Warning: Hive Leader" and its text */
    /* PR_CAMP_STYLE_PREVIEW (the game's mission preview, VM picture
       act_72944): over the map (backdrop), the region's name (title), the
       kind (header), the bonus objectives (item[0]: line k with the icon
       obj_icon[k], pack image + 1), the environment's warning (warn) */
    char lbl_bonus[120], lbl_warning[96], warn[192];
    /* the Perfect Island screen's first step (popup 1): the CEO's line
       (ceo_line) by the CEO's portrait (art[1]), A Continue (lbl_continue);
       show_info: the selected card's name and text (L1 held, the game's LB
       Info) */
    char ceo_line[900], lbl_continue[96];
    /* PR_CAMP_STYLE_SECURED (the game's Region Secured, VM picture
       act_66193): the CEO's line (ceo_line, art[1]), the title, the
       objectives (item[0 .. n-1]: line[0] the text, dim when failed), the
       pilots (item[16 + k], k < npil: image1 the portrait, line[0] "+5 XP",
       line[1] "11 / 50", line[2] "Promoted!" or ""), Civilians Protected (lbl_bonus) and its count
       (warn), A Continue (lbl_continue) */
    int npil;
    /* the board as the battle ended (320 x 240, 0x0821 transparent;
       NULL none), each pilot's mech icon (pack image + 1, 0 none) */
    const uint16_t *endboard;
    /* the stage's loop: stage_anim 1 when endboard
       changes with time (the caller decodes the frames); the first frame's
       ink box (stage_x1 < 0: none); stage_fade 0..256, the board over its
       box (the game's 0.3 s fade-in) */
    int stage_anim, stage_fade, stage_x0, stage_y0, stage_x1, stage_y1;
    const uint16_t *pod_board; /* the pod screen while a weapon's tip has the stage: the battle's board, still, and its ink box */
    int pod_board_x0, pod_board_y0, pod_board_x1, pod_board_y1;
    /* a weapon's tip animation on the shop's, the reward's
       and the upgrade screen's info: drawn from endboard (full size, its
       first frame's box) in a box when tip_on */
    int tip_on;
    int stage_nofade;  /* the stage shows at once (Region Secured after the battle's zoom-out) */
    int faded, secpos_done; /* Region Secured: its fade-in ran, its stage place written (per screen) */
    /* POD RECOVERED in Region Secured's place (the game's images.lua
       pod_box; VM pictures act_76139, act_76140, video 2026-12-03 14:27):
       1 the closed pod (the door's outline pulses beige to white, 1.02 s),
       2 opened at pod_open_ms (the contents from 600 ms later). The stage
       stays; no CEO line. item[0..2]: the contents (image1, line[0] a label
       or ""; nline 1: a square portrait card) */
    int pod_step, npod;
    uint32_t pod_ms, pod_open_ms;
    int pod_img[3]; /* pod/closed, pod/open, pod/outline: pack index + 1 */
    int pod_up; /* the strange pod */
    char lbl_open_door[72], lbl_open_pod[96], lbl_pod_contents[120], lbl_pod_info[72], lbl_pod_continue[72];
    int tip_passive; /* 1: tip_class is a Psion's "Passive Effect": yellow (survey 2026-12-25) */
    char tip_class[48], tip_damage[72]; /* the weapon info panel (the game's, VM video 2026-12-03 01:05): "Prime Class Weapon", "Damage: " and the value ("" none) */
    char tip_dmg_val[8];
    char tip_self[72], tip_self_val[8]; /* "Self-Damage: " and its value ("" none) */
    char tip_wrong[288];  /* Skill_WrongClass when the weapon is not of the mech's class (upgrade screen); "" none */
    int pil_icon[3];
    /* PR_CAMP_STYLE_REWARD (the game's island reward, VM picture act_72926):
       over the map (backdrop), the title tab, the subheading (header), the
       corporation's office (art[0]), the items as cards (item[k].image1 the
       picture, line[0] its name, line[1] a caption under the picture) */
    /* PR_CAMP_STYLE_SHOP (the game's shop, VM picture act_72928): the
       ACQUIRE panel (title, header), items before shop_split under the
       Weapons label (lbl_bonus), the others under Supplies (lbl_warning);
       each a card: picture (image1), cost (tag), caption (line[1]), dim when
       sold or too dear; the cost's star (icon_hp: pack image + 1) */
    int shop_undo; /* the shop: something was bought or donated: R1 Undo All */
    int shop_split;
    /* DONATE: after the six
       ACQUIRE items, don_w weapons then don_p pilots (item[6...]: picture,
       cost "1" in tag, "Equipped" in line[1]); don_ref: the item's stored
       index (>= 0) or -(1 + mech * 3 + slot) when equipped; money: the
       squad's reputation (a cost over it in red) */
    int don_w, don_p, don_ref[48], money;
    char lbl_donate[96], lbl_donate_hdr[192], lbl_pilots[96];
    int obj_icon[PR_CAMP_LINES];
    int obj_worth[PR_CAMP_LINES]; /* how many of it (the icon that many times; 0 as 1) */
    int threat_icon, warn_icon;   /* pack image + 1: the signs beside the threat line; the environment's tile icon */
    /* Mission Info: info_sel 0 none, 1 the threat line,
       2 .. 1 + nobj the objectives, then the warning; tip[k] the selected
       line's title, '\n', its text (the game's TipTitle_ / TipText_) */
    int info_sel;
    char tip[PR_CAMP_LINES + 2][300];
    int n, cursor;
    int nchip;
    /* the strategy screens' top bar as the game's:
       reputation, cores, the power grid's cells, grid defense (percent);
       tb_on: set by pr_camp_chips */
    int tb_on, tb_rep, tb_cores, tb_grid, tb_gridmax, tb_def, tb_people;
    /* tb_sel: 0 none, 1 to 5 the selected part (Up, then L1 / R1; tester
       2026-12-01): its info box (tb_info) shows under the bar */
    char tb_timer[48]; /* the Game Timer UI (Options): the play time at the bar's right end; "" off */
    int tb_sel;
    int tb_flash, tb_phase;
    int tb_bonus;
    int main_out; /* PR_CAMP_STYLE_MAIN: ms since the menu began to go (the opening before the first game), 0: it stays */
    int main_ext; /* PR_CAMP_STYLE_MAIN: the cursor's band growing out, 0 to 256 */ /* mechs whose pilot's Reactor bonus power is not in use (the core icon flashes too) */ /* bit 1: the reputation star flashes, bit 2: the core; tb_phase: lit now */
    char tb_tip[5][1080]; /* each part's title, '\n', its text (the game's TipTitle_ / TipText_) */
    /* the mission preview: the CEO's line and portrait (pack image + 1) */
    char ceo_text[900];
    int ceo_img;
    struct {
        char label[72], value[72];
        int accent;
    } chip[PR_CAMP_CHIPS];
    struct {
        char line[PR_CAMP_LINES][216];
        int nline;
        int dim;          /* not available (sold out, too expensive, secured) */
        int lower;        /* PR_CAMP_STYLE_MAIN: the small group at the bottom left (profile, achievements, statistics) */
        char tag[72];     /* "" none */
        int tag_accent;   /* PR_CAMP_* */
        int accent;       /* the card's bar */
        char detail[960]; /* "" none; '\n' starts a new paragraph */
        int slider_n;     /* > 0: a slider of slider_n steps left of the tag (D-pad left / right) */
        int slider_pos;   /* the step shown, 0 to slider_n - 1 */
        int image1;       /* a picture left of the lines: pack image + 1; 0 none */
        int is_new;       /* PR_CAMP_STYLE_REWARD: an offered pilot that is not unlocked yet: the NEW tab */
        char wid[48];     /* a weapon's id: its tip animation on the info; "" none */
        int line_icon[PR_CAMP_LINES]; /* a line's reward icon (pack image + 1; the island map's L1 info) */
    } item[PR_CAMP_ITEMS];
    int step; /* set by the caller's chooser: -1 / +1 when left / right moved a slider, else 0 */
    PrCampUpg upg;
    /* the world and island maps' lower left (the game's controller layout,
       VM picture snap_181705): the squad's mechs on small platforms over
       "Y Upgrades". corner_on 0: none */
    int end_box;                  /* the island end (controls.md 2026-11-18): the hint in its own box at the bottom centre */
    int corner_on, corner_plat;   /* corner_plat: the platform, pack image + 1 */
    PrCampMech corner[3];
    int corner_tag[3];            /* the tag over that mech: 1 a pilot, 2 power, 3 both (corner_tagt[tag - 1]) */
    char corner_tagt[3][144];
    char shop_def[72];            /* the grid is full: the grid power card's strip ("+1 Def") */
    char corner_lbl[72];
} PrCampScreen;

/* the upgrade screen's place k (UPG_*) as a rectangle; 0 when it is not
   there (an upgrade the weapon lacks, an empty storage slot) */
int pr_camp_upg_spot(const PrCampScreen *s, int k, PrRect *r);
/* the shop: item i's row (0 ACQUIRE, 1 DONATE weapons, 2 DONATE pilots) and its column */
int pr_camp_shop_row(const PrCampScreen *s, int i, int *col);

/* pack image k with its soft edges, its top left at x, y */
void pr_camp_blit(const GdPack *pk, int k, int x, int y, PrFrame *fb);
/* the CONTINUE box with its slanted left end and the A button */
void pr_camp_cont_tab(PrFrame *fb, PrRect r, const PrFont *f, const char *label);
/* Draw s into fb (the whole screen). big: the title font, small: the rest
   (have_*: 0 when the pack has no such font: nothing is written). */
/* the island map's news after a battle (platform: map_news) */
void pr_camp_region_tag(const PrCampScreen *s, const PrFont *f, int i, const char *t, int red, int a256, PrFrame *fb);
void pr_camp_ring(int cx, int cy, int r, int w, int a256, PrFrame *fb);
void pr_camp_warning(const PrCampScreen *s, int a255, PrFrame *fb);
/* the hangar alone: at rest (ms < 0) or the start scene ms after Start */
#define PR_HANGAR_MS 4230 /* then the view goes down to the world map */
#define PR_HANGAR_OPEN_MS(m) (2110 + 550 * (m)) /* the floor under mech m opens; it falls PR_HANGAR_FALL_MS later */
#define PR_HANGAR_FALL_MS 145
#define PR_HANGAR_FADE_MS 800 /* the boxes over the hangar fade out */
#define PR_HANGAR_SCROLL_MS 1030
void pr_camp_hangar(const PrCampScreen *s, int ms, PrFrame *fb);
#define PR_HANGAR_DRIFT_US 62500 /* the clouds: 12.1 of the art's pixels a second (game video 2026-12-22) */
PrRect pr_camp_hangar_drift(PrCampScreen *s, int drift, PrFrame *fb);
void pr_camp_draw(const PrCampScreen *s, const PrFont *big, int have_big, const PrFont *small, int have_small, PrFrame *fb);
/* the centre of the stage picture the last preview draw placed (the battle's zoom-in starts there) */
extern int pr_camp_stage_cx, pr_camp_stage_cy;
extern int pr_camp_stage_mx, pr_camp_stage_my; /* the point of the 320 x 240 stage picture that is drawn there; mx < 0: none drawn yet */
/* the stage picture alone on bg where the last draw of s placed it (the
   program switches' masks: tester 2026-12-03) */
void pr_camp_stage_only(const PrCampScreen *s, uint16_t bg, PrFrame *fb);
/* the game's weapon info panel (name, class line, text, the tip's board
   from s->endboard when s->tip_on, Damage, the penalty line); tip:
   "name\ntext"; returns its rectangle (the battle's Select held too) */
/* the game's UNIT STATUS window (LB held; VM survey 2026-12-25): the unit's
   picture, name and move speed, then each status with its icon, title and text */
#define PR_STATUS_ROWS 12
typedef struct {
    const GdPack *pack;
    char head[120], name[144], move_label[72]; /* Unit_Status_Title; "" name: the box holds head alone ("No unit on tile.") */
    int move;                                /* -1: no line */
    int from_tooltip;                        /* 1: the panel beside it is the type's Tooltip, no weapon */
    int tight;                               /* 1: smaller gaps, for many statuses */
    int unit_img, unit_x, unit_y, unit_w, unit_h; /* the unit's picture: a part of a pack image (-1 none) */
    int move_img;
    int n;
    struct {
        int img;
        char title[168], text[780];
    } row[PR_STATUS_ROWS];
} PrUnitStatus;
/* its box, w pixels wide, at (x, y); fb NULL: the size only */
PrRect pr_camp_status_panel(const PrUnitStatus *s, PrFrame *fb, const PrFont *tf, const PrFont *bf, int x, int y, int w);
PrRect pr_camp_weapon_panel(const PrCampScreen *s, PrFrame *fb, const PrFont *tf, const PrFont *bf, int x, int y, const char *tip);

/* the achievements screen (tester 2026-12-09: "like the base game"; VM
   pictures stuck_0005 / stuck_0006): two tabs, Squads (a box per squad,
   four a row) and Global (a box per group, two a row); each icon in colour
   with a gold coin when earned, grey with a grey coin when not; a locked
   squad's box says so; the selected icon's title and text in a tip box */
#define PR_ACH_BOXES 16
#define PR_ACH_ICONS 5
typedef struct {
    const GdPack *pack;
    char title[192];
    char tab[2][72];
    char close[72];
    char locked[96];
    int tab_on;        /* 0 Squads, 1 Global */
    int per_row;       /* boxes a row */
    int nbox;
    struct {
        char name[120];
        int locked;
        int current;               /* the campaign's squad: a yellow frame */
        int n;                     /* icons */
        int icon[PR_ACH_ICONS];    /* pack image + 1 (colour when earned, grey when not) */
        int earned[PR_ACH_ICONS];
    } box[PR_ACH_BOXES];
    int sel_box, sel_icon;         /* -1: none */
    char tip_title[192], tip_text[600];
    int coin_on, coin_off;         /* pack image + 1 */
    int info_off;                  /* L1 turned the tip off */
    char hint[288];                 /* the buttons (glyph names: R1, L1, B) */
    const PrFont *name; /* the boxes' names (0: the old choice) */
} PrAchScreen;
/* title: the tab and buttons; name: the boxes' names and the tip's title
   (bold); text: the tip's text and the hint line */
/* the Statistics page, as the game's (VM pictures 2026-12-24,
   <work>/vmclips/newprof bb2, bc1, bc2, s1): three columns: the five top
   scores; a squad and a pilot; the totals and three enemies. With a top score
   chosen (game_sel) its page takes the middle, the squad and the pilot go to
   the right. Pictures: pack image + 1, 0 none */
#define PR_STAT_GAMES 5 /* cards shown */
typedef struct {
    int img, sx, sy, w, h; /* a part of a pack image */
} PrStatPic;
typedef struct {
    const GdPack *pack;
    char title[144], hint[480], filter[240], saved[72], none[96], defeated[96];
    int filter_on;
    char vic[72];           /* "Victories:" */
    int medal[3], coin_on, coin_off; /* the medals: strips of 5 frames */
    int won[3];             /* the totals: victories with 2, 3, 4 islands */
    char total[7][2][120];   /* a line: its words, its number */
    struct {
        int no, on;         /* no: its number from 1; on: there is a game */
        char squad[144], diff[72], score[72];
        PrStatPic mech[3];
        int victory, medal, frame; /* medal: 0 to 2 */
    } game[PR_STAT_GAMES];
    int game_sel;           /* the card in the gold frame, -1 none */
    char det[4][2][120];     /* the chosen game's lines */
    char result[144];
    PrStatPic det_mech[3];
    int det_weapon[6], det_pilot[3];
    char squad[144], squad_btn[120];
    PrStatPic mech[3];
    int squad_medal[3], squad_coin[3]; /* the medals' frames, -1 no rail; the coins earned */
    int squad_won[3];
    char squad_row[3][2][120];
    char pilot[192], pilot_btn[120];
    int pilot_img;
    char pilot_row[4][2][120];
    struct {
        char head[120], name[144], stat[2][120];
        PrStatPic pic;
    } enemy[3];
} PrStatScreen;
void pr_camp_stats_draw(const PrStatScreen *a, const PrFont *title, const PrFont *name, const PrFont *text, PrFrame *fb);

void pr_camp_ach_draw(const PrAchScreen *a, const PrFont *title, const PrFont *name, const PrFont *text, PrFrame *fb);

/* the chips of the squad's resources (a helper for the callers) */
void pr_camp_chips(PrCampScreen *s, int reputation, int grid, int grid_max, int cores);

/* the Options page: the game's settings and groups in the game's look (tester
   2026-12-30: the boxes in the Statistics page's style and its smooth letters
   did not "match the rest of the game"): a small file tab over each group, the
   pixel font, the checkbox left of its label; two columns, not three (tester
   2026-12-26: "could be formatted better"); the row under the cursor in gold,
   a slider's knob beige with an arrow on each side (Left / Right move it:
   tester 2026-12-22), and under the columns what that row does; greyed: no
   effect now (the volumes under Mute All Audio). The settings are the caller's */
#define PR_OPT_ITEMS 15
enum { PR_OPT_SLIDER = 0, PR_OPT_CHECK = 1, PR_OPT_BUTTON = 2 };
typedef struct {
    char title[144];
    char group[4][96]; /* the boxes: 0 over 2 at the left, 1 over 3 at the right */
    struct {
        int kind, group;
        char label[192];
        int pos, max;  /* a slider's knob: 0 to max */
        int on;        /* a checkbox */
        int dim;
        char tip[960]; /* what it does, under the columns; "" none */
    } item[PR_OPT_ITEMS];
    int n, sel;
    char hint[360];
    const uint16_t *backdrop; /* 640 x 480, already dark; NULL: black */
} PrOptScreen;
/* the menu pages' frame: the title's file tab and one panel; the panel */
PrRect pr_page_frame(PrFrame *fb, const PrFont *tf, const char *title);
/* item i's row: the olive band's rectangle (the column's inner width) */
PrRect pr_opt_row(const PrOptScreen *o, int i);
/* the item a D-pad press goes to from o->sel (dx, dy: -1, 0, 1): up / down
   through all the items in their order (column by column), round the ends;
   left / right to the nearest row of the next column with items; o->sel when
   there is none, and on a slider that is not greyed (the caller moves it) */
int pr_opt_move(const PrOptScreen *o, int dx, int dy);
/* tf: the title, bf: the tabs, xf: the settings, df: what one does, hf: the hint line */
void pr_opt_draw(const PrOptScreen *o, const PrFont *tf, const PrFont *bf, const PrFont *xf, const PrFont *df, const PrFont *hf, PrFrame *fb);

/* The page "Language" (the game's: VM pictures 2026-12-26): a button for each
   language in its own words, in the order of pr_lang.h from the top of the left
   column on; in a right-to-left language the columns go from the right */
typedef struct {
    char title[96], hint[288];
    int sel;                  /* PR_LANG_* */
    const uint16_t *backdrop; /* 640 x 480, already dark; NULL: black */
} PrLangScreen;
void pr_langs_draw(const PrLangScreen *l, const PrFont *tf, const PrFont *xf, const PrFont *hf, PrFrame *fb);
int pr_langs_move(int sel, int dx, int dy); /* the language a D-pad press goes to */

/* the Profiles page (tester 2026-12-26; our own layout, in the Options page's
   look): the profiles in a list, what the one under the cursor has beside it;
   with name_on a box to enter a name with the D-pad */
#define PR_PROF_ITEMS 7
#define PR_PROF_ROWS 7
#define PR_NAME_COLS 10
#define PR_NAME_ROWS 4
typedef struct {
    char title[96], hint[360];
    struct {
        char label[96];
        int used; /* the profile in use: a mark */
        int plus; /* the row that makes a new one: set apart */
        char note[120]; /* a small line under the name */
    } item[PR_PROF_ITEMS];
    char act[3][48]; /* what A, Y and X do with it; "" none */
    int act_dim;     /* bits: not now */
    int n, sel;
    char head[96], row[PR_PROF_ROWS][2][120]; /* the details: a name and its value */
    int nrow;
    int name_on;
    char name_title[120], name[48];
    int name_max, name_x, name_y, name_low; /* the letter under the cursor; low: small letters */
    const uint16_t *backdrop; /* 640 x 480, already dark; NULL: black */
} PrProfScreen;
/* the letter at column x, row y of the grid */
char pr_name_letter(int x, int y, int low);
void pr_prof_draw(const PrProfScreen *a, const PrFont *tf, const PrFont *bf, const PrFont *xf, const PrFont *hf, PrFrame *fb);

#endif
