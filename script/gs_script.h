/* gridcore script layer: embedded Lua 5.1 that runs the game's own scripts.
 *
 * Phase 2, step 1: load the scripts in the game's order and log every read of
 * an undefined global. Undefined globals still read as nil, so the scripts run
 * the same as without logging. Engine functions are added in later steps.
 */
#ifndef GS_SCRIPT_H
#define GS_SCRIPT_H

#include <stddef.h>
#include <stdint.h>

#include "gc_state.h"

typedef struct GsScript GsScript;

/* One undefined global that the scripts read. */
typedef struct {
    const char *name;
    long reads;
    const char *first_where; /* "file:line" of the first read */
} GsMissing;

/* Open a Lua state. game_dir is the game folder (it holds scripts/), with a
 * trailing '/'. Returns NULL when out of memory. */
GsScript *gs_open(const char *game_dir);
void gs_close(GsScript *gs);
/* The sounds the scripts asked for with Game:TriggerSound since the last
   call, oldest first (at most GS_SOUNDS_MAX are kept, later ones are
   dropped); the list is empty after it. Presentation only: not part of a
   save. Returns the count, at most max. */
#define GS_SOUNDS_MAX 8
int gs_take_sounds(GsScript *gs, char out[][64], int max);

/* The tips on the screen, in the order they show (the first one now): the
   mission scripts add to them (Game:AddTutorial, and the training battle's
   AddTip, AddPermaTip, AddInterfaceTip, AddVerticalInterfaceTip, ClearTips),
   the platform adds the first-time tips of gs_tips.h and takes the first one
   away when the player dismisses it. The scripts ask Game:IsTip. */
#define GS_TIPS_MAX 12
enum { GS_TIP_AT_TILE, GS_TIP_AT_SIDE, GS_TIP_AT_UNDER }; /* at a tile; beside a part of the interface; under one */
typedef struct {
    char key[48]; /* "Tutorial_CombatPower": the text's key without _Title and _Text */
    int x, y;     /* GS_TIP_AT_TILE: the tile */
    int8_t place; /* GS_TIP_AT_* */
    int8_t keep;  /* 1: no Dismiss, the script takes it away; it does not stop the cursor */
    int8_t once;  /* 1: Game:AddTutorial: only when the player has not seen it */
    int8_t now;   /* 1: it opens also while the Vek act (the platform's own) */
} GsTipCall;
typedef struct {
    GsTipCall q[GS_TIPS_MAX];
    int n;
    int block; /* Game:BlockNextTurn since the platform cleared it: End Turn is off */
    /* what the training battle asks of the player's hands (Pawn:IsSelected,
       IsWeaponArmed, GetArmedWeaponId, IsUndoPossible, IsBusy), set by the platform */
    int32_t selected, armed, undo, busy; /* pawn ids, -1 none */
    int armed_weapon;                    /* 0 the repair, 1 and 2 the weapons */
    GcPoint mark;                        /* Board:MarkSpaceSimpleColor, x -1 none */
} GsTipDesk;
GsTipDesk *gs_tip_desk(GsScript *gs);

/* Seed the generator behind random_int and random_bool (seed 0 at gs_open). */
void gs_seed_random(GsScript *gs, uint32_t seed);

/* Run scripts/scripts.lua, call GetScripts(), and run every listed file in
 * order. Returns the number of files that failed. on_file (optional) is
 * called for each file with NULL on success or the error text. */
int gs_load_game(GsScript *gs, void (*on_file)(const char *file, const char *error, void *ctx), void *ctx);
/* Files of GetScripts() that gs_load_game skips (paths as listed, e.g.
   "scripts/modloader.lua": the community mod loader, not game content). The
   array must stay valid; NULL / 0 removes the list. */
void gs_set_skip(GsScript *gs, const char *const *files, int n);
/* A folder for the compiled chunks of the game's scripts (NULL or "": none,
   the default). Set it before gs_load_game. The folder must exist. It holds
   data derived from the user's game: never inside the repository. */
void gs_set_cache_dir(GsScript *gs, const char *dir);
/* Scripts loaded from the cache and chunks written to it since gs_open. */
void gs_cache_counts(const GsScript *gs, int *hits, int *writes);

/* Undefined globals read so far, sorted by name. Valid until gs_close. */
int gs_missing(GsScript *gs, const GsMissing **out);

/* One engine function stub: a placeholder that logs each call and returns nothing. */
typedef struct {
    const char *name;
    long calls;
    const char *first_where; /* "file:line" of the first call, "" when never called */
} GsStub;

/* Install the engine API from text (format: tools/convert/engineapi.py):
 * "function NAME" installs a logging stub; "number NAME V" and
 * "boolean NAME 0|1" set constants; "point NAME X Y" calls the engine's
 * Point (skipped when gs_install_engine was not called). A name the scripts already define is not replaced.
 * Returns the number of names installed, or -1 on a bad line (err filled). */
int gs_load_api(GsScript *gs, const char *text, size_t len, char *err, size_t errcap);

/* All stubs, most-called first (then by name). Valid until gs_close. */
int gs_stubs(GsScript *gs, const GsStub **out);

/* G4: the engine objects Board, Pawn and Game read this state (gs_board.c).
 * The state must stay valid while scripts run; NULL removes Board and Game. */
void gs_set_state(GsScript *gs, GcState *st);
/* The tiles that Board:IsTargeted marks (enemy intents; the core state does
 * not hold them yet): n points, or pts NULL for "not known" (Board:IsSafe
 * then raises "not measured"). */
void gs_set_targeted(GsScript *gs, const GcPoint *pts, int n);
/* The calls of Board:GetDeployLocScore since the last call of this function.
   The engine makes a unit for each, and that takes 3 draws of its generator
   (G5 result 15). */
int gs_take_deploy_calls(GsScript *gs);
/* Forget the tiles Board:SetDangerous marked (at a mission start). */
void gs_clear_dangerous(GsScript *gs);
/* Push the engine Pawn object of pawn id onto the Lua stack (for tests). */
void gs_push_pawn(GsScript *gs, int32_t id);

/* The script errors since gs_open or gs_errors_clear: each protected call of
   the script layer that failed, also when its caller goes on (a skipped
   attack, a mission hook). One entry per text and place, with its count.
   A test wants 0; the viewer logs new ones. */
#define GS_ERRORS_MAX 32
typedef struct {
    char text[240];
    char where[160]; /* the Lua lines, the innermost first */
    int count;
} GsError;
int gs_errors(const GsScript *gs, const GsError **out); /* how many entries */
int gs_error_total(const GsScript *gs);
void gs_errors_clear(GsScript *gs);
/* on: the first error of each kind goes to stderr (the device's log file) */
void gs_errors_log(GsScript *gs, int on);
/* the most Lua instructions that one engine call ran (steps of 10000) */
long gs_steps_top(const GsScript *gs);

#endif
