/* gridcore present: the player turn (G7 step 5).
 *
 * Buttons: A select a mech / move it to a reach tile /
 * attack a tile of the target area; B back; L2 / R2 weapon 1 / 2; Select undo
 * the move; Start end the turn (press twice). The reach comes from the core
 * (gc_reachable with the type's MoveSpeed and Pawn:GetPathProf); the target
 * area and the effect rows from the weapon's own Lua (script/gs_play.c); the
 * core applies the move and the rows. L1 / R1 select the previous / next
 * mech (pr_play_cycle). Not yet: repair (R2), the enemy
 * attack order (X), pilot move bonuses.
 */
#ifndef PR_PLAY_H
#define PR_PLAY_H

#include "gc_move.h"
#include "gs_battle.h"
#include "gs_play.h"
#include "pr_anim.h"
#include "pr_board.h"


enum { PR_PLAY_NONE = 0, PR_PLAY_CHANGED = 1, PR_PLAY_END_TURN = 2 };

#define PR_PLAY_PULLED 3

typedef struct {
    /* the battle session: the state in play, the turn's bookkeeping, the
       undo and reset points, the seed chain (script/gs_battle.h). This
       struct adds only what is selected and drawn. */
    GsBattle b;
    int32_t sel;          /* selected mech; -1 none */
    int32_t last_sel;     /* the last selected mech id + 1 (0: none): L1 goes on from it after an action */
    int32_t made[4];      /* the units of the player that the last shots made (the walking bomb): L1 goes to them first */
    int nmade;
    int weapon;           /* selected weapon index; -1 none */
    GcPoint first;        /* a two-click weapon's first tile (TwoClick); x -1: none (area: the first tiles) */
    int nweapons;
    char weapons[GS_WEAPONS_MAX][GS_NAME_LEN];
    GcPointSet reach;
    int move_speed, move_prof; /* of the selected mech (gs_pawn_move) */
    GcPoint area[GC_BOARD_MAX * GC_BOARD_MAX];
    int narea;
    GcPoint area2[GC_BOARD_MAX * GC_BOARD_MAX]; /* a two-click weapon: the second tiles of the first tile under the cursor (shown before the click) */
    int narea2;
    uint8_t marks[GC_BOARD_MAX * GC_BOARD_MAX];
    uint8_t danger[GC_BOARD_MAX * GC_BOARD_MAX]; /* 1: a queued enemy attack hits the tile (shown over the other marks) */
    /* queued artillery: a pink dotted arc from the Vek to its target (controller
       session 2026-11-18; tester: "the lob arrow on the Vek ... the Alpha Crab") */
    int nqarc;
    struct { int8_t fx, fy, tx, ty, hl; } qarc[PR_QARCS];
    int confirm_end;
    int no_confirm; /* the setting: End Turn on the first press (the game's no_confirm) */
    /* The enemy under the cursor and the selected enemy (measured: game
       video 0601_083, 5:30 to 5:42, controller): the cursor on an enemy
       shows its queued attack in yellow (look_id; -1 none); A selects the
       enemy: a red outline on its tile and its move range in green
       (range_id, look_reach); B takes the selection away. */
    int32_t look_id, range_id;
    int32_t own_id; /* nothing selected, the cursor on the player's own unit that can still move: its move range in the pale green (look_reach; game video 2026-12-26, 1739_001); -1: none */
    GcPointSet look_reach;
    GcPoint look_tiles[16]; /* the tiles the looked-at enemy's queued attack hits: their units show a health bar */
    int nlook_tiles;
    /* the other units the preview moves in a line (a pull), each from its tile */
    int npulled;
    int32_t pulled_id[PR_PLAY_PULLED];
    GcPoint pulled_from[PR_PLAY_PULLED];
    GcPoint mover, landing; /* the preview moves the selected mech from mover to landing (x -1: not) */
    /* the health the previewed attack (or the looked-at enemy's queued
       attack) takes: the bar blinks from the health after to the health
       before */
    int32_t hp_ids[16];
    int16_t hp_before[16];
    int16_t hp_after[16]; /* the health after (0: killed; the preview keeps a killed unit at 1 to show it) */
    int nhp;
    GcPoint heal_mark; /* the previewed repair's unit tile, or (-1, -1) */
    int confirm_reset;
    char msg[288];
    /* the attack preview (pr_play_hover): the state after the selected
       weapon fires at preview_at */
    int preview;
    GcPoint preview_at;
    GcState view;  /* the state after the previewed attack */
    GcState shown; /* the state drawn in the preview: pawns in place with their
                      health after the attack (a pawn that dies keeps 1), the
                      tiles after it; the arrows show the pushes (as the game) */
    PrAnim *anim; /* or NULL: moves and attacks add their frames here */
    GcPoint path[GC_BOARD_MAX * GC_BOARD_MAX]; /* the move path to the cursor tile (pr_play_hover) */
    int npath;
    GcDamage prev_rows[256]; /* the previewed attack's rows */
    GsRowFx prev_fx[256];    /* and their presentation fields */
    int nprev;
    GcDamage fired_rows[256]; /* the last attack fired (for the animation and logs) */
    GsRowFx fired_fx[256];
    int nfired;
    GcPoint fired_from;
    long fire_count; /* attacks fired */
    long fired_ok;   /* attacks the session took (fired_before, fired_weapon: the last one; achievements) */
    const GcState *fired_before;
    char fired_weapon[GS_NAME_LEN];
    int32_t fired_id;
    /* the game's icons per tile (PR_ICON_*): the preview's push arrows and
       damage, and those of the queued enemy attacks */
    PrIcon icons[GC_BOARD_MAX * GC_BOARD_MAX][PR_ICON_SLOTS];
} PrPlay;

/* Start a player turn on a copy of st (the equipment list is kept). */
void pr_play_begin(PrPlay *p, GsScript *gs, const GcState *st);
/* The mech's equipped weapons ("-" = none); without them the type's SkillList is used. */
/* 1 for the repair button's skills (Skill_Repair, _Power, _Punch) */
int pr_play_is_repair(const char *weapon);
void pr_play_equip(PrPlay *p, int32_t id, const char *w1, const char *w2);
/* L1 / R1 (dir -1 / 1): select the previous / next live mech on the board
   and put the cursor on it. PR_PLAY_CHANGED, or PR_PLAY_NONE without a mech. */
int pr_play_cycle(PrPlay *p, int dir, GcPoint *cursor);
/* The cursor is at cursor: with a weapon selected and cursor in its target
   area, preview the attack (the state after it, the changed tiles marked
   PR_MARK_HIT, the effects in msg); with a mech that can move and cursor in
   its reach, the move path (icons). Returns 1 when the picture changed. */
int pr_play_hover(PrPlay *p, GcPoint cursor);
/* 1: a mech is selected and the cursor is on a tile where it can go: it is drawn there */
int pr_play_boosted(const PrPlay *p); /* 1: the aimed attack's unit is boosted */
int pr_play_going(const PrPlay *p);
/* The state to draw: the preview's (shown), or the state in play. */
const GcState *pr_play_state(const PrPlay *p);
/* The aim's extra units for the board: the ghost of a mech that will move, in
   green a unit that the attack puts down (pr_board_add_ghost). Returns the count. */
int pr_play_aim_ghosts(const PrPlay *p, PrBoard *b);
/* The marks and icons of state st as the player turn shows them with no
   mech selected: the queued enemy attacks' tiles (red stripes) and push
   arrows (the replay view, the comparison videos). */
void pr_play_view(PrPlay *p, GsScript *gs, const GcState *st);
/* The queued enemy attacks' marks (target stripes, attacker tiles) and icons
   for another state st (an animation frame): the game keeps each Vek's
   indicator from the moment it aims, through the enemy turn (tester
   2026-11-17: "the attack trajectory indicator popped up but disappeared").
   No selection, no preview. marks and icons: GC_BOARD_MAX squared entries. */
/* The PrPlay of the last pr_play_queued_view call (its queued artillery arcs,
   the units that lose health: hp_ids).
   acting: -1, or the unit whose attack is about to run, dmg the damage it does
   on each tile (y * width + x): its path, numbers, hurt tiles, bolts and health
   bars as the player's aim shows them (VM videos 2026-12-23, 08:20:28,
   10:29:25, 12:33:15, 12:38:22, 12:46:56). */
const PrPlay *pr_play_queued_arcs(void);
void pr_play_queued_view(const PrPlay *p, const GcState *st, uint8_t *marks, PrIcon (*icons)[PR_ICON_SLOTS], int32_t acting, const uint8_t *dmg);
/* One button press with the cursor at cursor: PR_PLAY_*. At PR_PLAY_END_TURN
   the caller runs the end of the turn (gs_battle_enemy_phase, or
   gs_battle_end_player_turn and its own enemy phase), then pr_play_begin. */
int pr_play_button(PrPlay *p, int button, GcPoint cursor);

#endif
