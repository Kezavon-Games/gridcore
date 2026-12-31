/* gridcore script layer: the battle session.
 *
 * One object owns everything a battle needs to continue: the core state, the
 * turn's bookkeeping (which mechs moved, the undo and reset points, the used
 * resets), the enemy generator's seed, the script generator and the Lua side
 * (the live mission, GAME; gs_save.c). The player's inputs and the enemy
 * phase go through it. The presentation (present/pr_play.c) holds only what
 * is selected and drawn.
 *
 * Headless: no SDL, no files. The session save is text (gs_battle_save).
 */
#ifndef GS_BATTLE_H
#define GS_BATTLE_H

#include <stddef.h>
#include <stdint.h>

#include "gc_move.h"
#include "gs_play.h"

#define GS_BATTLE_EQUIP_MAX 8
#define GS_BATTLE_UNDO_MAX 8
#define GS_SNAP_NONE (-2) /* LUA_NOREF */

enum {
    GS_BATTLE_OK = 0,
    GS_BATTLE_REFUSED = -1, /* not a legal input now (msg says why) */
    GS_BATTLE_ERROR = -2,   /* a script error or the core refused (msg) */
};
enum { GS_BATTLE_RUNNING = 0, GS_BATTLE_MISSION_OVER = 1, GS_BATTLE_GRID_DOWN = 2 };

typedef struct {
    GsScript *gs;
    GcState st; /* the state in play */
    /* the player turn */
    GcState turn_start; /* Reset Turn goes back to it */
    int turn_snap;      /* the Lua side at the turn's start (GS_SNAP_NONE: none) */
    GcState undo;       /* the state before the last move */
    int undo_snap;
    int32_t undo_id; /* the mech that can undo its move; -1 none */
    /* the moves since the last attack, oldest first: each can be undone,
       also after another mech moved (tester 2026-11-21; public guides: "Undo
       Move ... until the first Mech attacks"). The game (VM lab 2026-12-26,
       tools/vm/undolab.py): the last move first, whoever is selected; an
       attack or a repair clears the list; all comes back: fire, acid, ice, a
       used mine, a mech that died on it. Ours adds: the selected mech's */
    struct {
        int32_t id;
        GcPoint to;
        GcState before;
    } umove[GS_BATTLE_UNDO_MAX];
    int nundo;
    int32_t moved[GC_PAWN_MAX];
    int nmoved;
    int resets_used, acted;
    int32_t reset_bonus; /* PL4: 1 + the mech with 2 more move this turn; 0 none */
    int resets_max; /* Reset Turns this battle (0: 1; a 'Temporal Reset' pilot, skill TimeTravel: 2); set by the caller */
    /* PX1: the pilots' XP of this battle, by mech id (0 to 2): saved with the
       session, and Reset Turn takes back the turn's */
    int16_t xp[3], xp_start[3];
    /* CP1: the people in each building tile at the battle's start, and its
       health then (0: no building); saved. All 0: not set yet */
    int16_t people[GC_BOARD_MAX * GC_BOARD_MAX];
    int8_t people_hp[GC_BOARD_MAX * GC_BOARD_MAX];
    int8_t pod_state; /* the battle's pod for the screens and the reward: 0 none, 1 on the board, 2 taken, 3 destroyed; saved */
    int8_t pod_track; /* the tile (y * width + x + 1) with the track of a shot pod; 0: none; saved */
    /* the battle */
    long ai_seed;   /* the next enemy turn's seed (G5 result 13); -1: not set yet */
    int turn_limit; /* the mission's TurnLimit, 0 none */
    int over;       /* GS_BATTLE_RUNNING, ... */
    /* the last enemy phase ended the mission by its turn limit; set also
       when the grid went down in it (then over is GS_BATTLE_GRID_DOWN, as in
       the game): tools that play on at grid power 0 (--keep-going, the M1
       sweep) read the mission end here */
    int limit_reached;
    struct {
        int32_t id;
        char w[2][GS_NAME_LEN];
    } equip[GS_BATTLE_EQUIP_MAX]; /* the weapons a mech has equipped */
    int nequip;
    char mission[48]; /* the mission class (set by the caller; saved; a loaded text of another mission is the caller's to refuse) */
    char msg[96]; /* why the last input was refused or failed */
    /* presentation (not saved): called for each Board:AddEffect of the
       mission's BaseUpdate after an attack (gs_mission_hook_steps) */
    GsEnemyStep hook_step;
    void *hook_ctx;
} GsBattle;

/* Start a session on a copy of st; the player turn begins (gs_battle_begin_turn). */
void gs_battle_init(GsBattle *b, GsScript *gs, const GcState *st);
/* Free the Lua snapshots (the session can be used again after gs_battle_init). */
void gs_battle_close(GsBattle *b);
/* A player turn begins on st (or on the session's own state with st NULL):
   nothing moved, no undo, the reset point is this state. */
void gs_battle_begin_turn(GsBattle *b, const GcState *st);
/* The mech's equipped weapons ("-" = none); without them the type's SkillList is used. */
void gs_battle_equip(GsBattle *b, int32_t id, const char *w1, const char *w2);

/* The uses left of a Limited weapon of mech id; -1: no limit. */
int gs_battle_uses(const GsBattle *b, int32_t id, const char *weapon);
int gs_weapon_uses(GsScript *gs, int32_t id, const char *weapon); /* the same with no battle open (the deployment) */
/* The mech's weapons: the equipped ones, else its type's SkillList; every
   mech has Skill_Repair ('~' first: not powered, or no use left). Count. */
int gs_battle_weapons(GsBattle *b, int32_t id, char names[GS_WEAPONS_MAX][GS_NAME_LEN]);
int gs_battle_has_moved(const GsBattle *b, int32_t id);
/* 1 when mech ID's pilot has the working skill SKILL (gc_pilot_skill: the
   campaign leaves a skill without its reactor power out) */
int gs_battle_pilot_skill_is(GsBattle *b, int32_t id, const char *skill);
/* Kickoff Boosters: mech id's extra move this turn (0, 1, 2) */
int gs_battle_kickoff(const GsBattle *b, int32_t id);
/* The tiles mech id can move to now (empty when it has moved); its speed and
   path profile. GS_BATTLE_OK or an error. */
int gs_battle_reach(GsBattle *b, int32_t id, GcPointSet *reach, int *speed, int *prof);
/* GS_BATTLE_OK when mech id can use a weapon now (not in water, ...). */
int gs_battle_can_attack(GsBattle *b, int32_t id);
/* The same for one weapon (NULL: any): the repair works in ice too. */
int gs_battle_can_use(GsBattle *b, int32_t id, const char *weapon);
/* What stops the unit's weapons and repair where it stands (for the weapon
 * box; the refusal itself: gs_battle_can_attack). */
enum { GS_BLOCKED_NO = 0, GS_BLOCKED_SMOKE, GS_BLOCKED_WATER, GS_BLOCKED_LAVA, GS_BLOCKED_ICE, GS_BLOCKED_BONUS };
int gs_battle_blocked(const GsBattle *b, int32_t id);
/* 1 when unit id still has an action: a move, an attack or a repair (End Turn
   lights up when no unit has one; tester 2026-12-26: a frozen mech that can
   repair keeps it dark) */
int gs_battle_can_act(const GsBattle *b, int32_t id);

/* Inputs. Each returns GS_BATTLE_OK or an error with msg. */
int gs_battle_move(GsBattle *b, int32_t id, GcPoint to);
/* Mech id fires weapon at target. rows / fx (max entries; fx may be NULL)
   get the effect rows, *n their count; before (or NULL) the state before. */
int gs_battle_attack(GsBattle *b, int32_t id, const char *weapon, GcPoint target, GcDamage *rows, GsRowFx *fx, int max,
                     int *n, GcState *before);
/* A two-click weapon (TwoClick): its second tiles after target (out, max);
   0: one click is enough. gs_battle_attack2 fires with the second tile
   target2 (refused when the weapon has a second area and target2 is not in
   it); gs_battle_attack is gs_battle_attack2 with no second tile. */
int gs_battle_second_area(GsBattle *b, int32_t id, const char *weapon, GcPoint target, GcPoint *out, int max);
int gs_battle_attack2(GsBattle *b, int32_t id, const char *weapon, GcPoint target, GcPoint target2, GcDamage *rows,
                      GsRowFx *fx, int max, int *n, GcState *before);
/* Undo the last move: the mech's id, or -1 when there is none. */
int32_t gs_battle_undo(GsBattle *b);
/* Undo mech id's move (any move since the last attack; the later moves of
   the other mechs stay). Returns id, or -1 when it has no move to undo. */
int32_t gs_battle_undo_mech(GsBattle *b, int32_t id);
/* Reset Turn (once per battle, only after an action). */
int gs_battle_can_reset(const GsBattle *b); /* 1: Reset Turn has something to reset */
int gs_battle_reset(GsBattle *b);
/* PX1: the XP of a killed enemy: its health cap in st, the state before; 0 for
   a type with Minor = true (egg, Spiderling, blob, A.C.I.D. Vat) */
int gs_battle_kill_xp(const GsBattle *b, const GcState *st, const GcPawn *v);
/* The player ends the turn (core only): the enemy phase is the caller's or
   gs_battle_enemy_phase's. */
int gs_battle_end_player_turn(GsBattle *b);
/* Our enemy phase (gs_enemy_phase) with the session's seed chain, then the
   next player turn begins. Sets over. Returns the number of decisions. */
/* SO: the strange pod that is due comes down (1: at *AT); the enemy phase and
   gs_battle_end_player_turn do it too */
int gs_battle_secret_land(GsBattle *b, GcPoint *at);
int gs_battle_enemy_phase(GsBattle *b, GsEnemyLog log, GsEnemyStep step, void *ctx, char *err, size_t cap);

/* CP1, the civilians: share the people of the
   battle (500, 1000, 1500, 2000 by the difficulty) over the buildings of the
   state in play; its own generator, so no other draw moves. Nothing when they
   are shared already, or with no building. */
void gs_battle_people_share(GsBattle *b);
/* The civilians protected with the buildings as they are now. */
int gs_battle_people(const GsBattle *b);

/* The session as text: 'gridcore-session 1', the session's fields, the Lua
   side (gs_lua_save) and the core state. Returns the length the full text
   needs (like snprintf), or -1. *lossy (may be NULL): the number of Lua
   values the text cannot hold. The undo point is not saved: a loaded session
   starts with no undo. The reset point is the saved state when it is saved
   at a turn's start. */
long gs_battle_save(GsBattle *b, char *buf, size_t cap, int *lossy);
/* Read a session text into b (gs: the scripts, loaded). 0, or -1 with err. */
int gs_battle_load(GsBattle *b, GsScript *gs, const char *text, size_t len, char *err, size_t cap);

/* ---- the Lua side (gs_save.c) ---- */
/* A snapshot of the Lua side in memory (GS_SNAP_NONE on failure). */
int gs_snap_take(GsScript *gs);
int gs_snap_restore(GsScript *gs, int snap); /* 0 or -1; the snapshot stays valid */
void gs_snap_free(GsScript *gs, int snap);
/* The Lua side as Lua source text. Returns its full length or -1; *lossy
   and first (the first lossy field's path) may be NULL. */
long gs_lua_save(GsScript *gs, char *buf, size_t cap, int *lossy, char *first, size_t fcap);
/* As gs_lua_save over the named globals (NULL: the battle's own list) */
long gs_lua_save_list(GsScript *gs, const char *const *globals, int n, char *buf, size_t cap, int *lossy, char *first,
                      size_t fcap);
int gs_lua_load(GsScript *gs, const char *text, size_t len, char *err, size_t cap);
/* The script generator (random_int, random_bool) of the session. */
GcRng *gs_script_rng(GsScript *gs);

/* 1: a final battle (Mission_Final, Mission_Final_Cave) with no live mech,
   asked after an enemy phase that did not end the mission: the game is over
   there, with grid left or not (10 of 10 recorded caves, 2026-12-24; the last
   turn's end wins first: 2 caves were won and 3 first battles went on to the
   cave with all mechs lost). The first battle before its last turn was not
   seen: PROVISIONAL, the same rule. */
int gs_battle_wiped(const GsBattle *b);

#endif
