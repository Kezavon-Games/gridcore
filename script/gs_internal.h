/* gridcore script layer: shared between gs_script.c and gs_engine.c. */
#ifndef GS_INTERNAL_H
#define GS_INTERNAL_H

#include "gc_effect.h"
#include "gc_state.h"
#include "gs_engine.h"
#include "gs_script.h"
#include "lua.h"

lua_State *gs_lua(GsScript *gs);
const char *gs_game_dir(lua_State *L);
const GsEngineConfig *gs_config(lua_State *L);
void gs_set_config(GsScript *gs, const GsEngineConfig *cfg);

/* gs_types.c: engine value types. */
void gs_install_types(lua_State *L);
void gs_push_point(lua_State *L, int x, int y);
int gs_to_point(lua_State *L, int idx, int *x, int *y); /* 1 when idx is a Point */
void gs_push_pawn_list(lua_State *L, const int32_t *ids, int n); /* the result of Board:GetPawns */

/* A pawn of a type from its Lua table, off the board (gs_board.c; M1). */
int gs_make_pawn(lua_State *L, const char *type, int32_t id, GcPawn *out);

/* The 16-number rows of gc_effect_rows (the table at idx) as GcDamage rows: count, or -1. */
int gs_lua_rows(lua_State *L, int idx, GcDamage *rows, int max);

/* Board:AddEffect hands its rows to the enemy phase's step callback
   (gs_play.c): an environment's air strike or lightning gets its animation.
   fx_idx: the presentation table of gc_effect_rows (8 values a row). Nothing
   happens outside gs_enemy_phase. kind: GS_STEP_ATTACK_BEFORE or _AFTER. */
void gs_effect_notify(lua_State *L, int kind, const GcState *st, const GcDamage *rows, int fx_idx, int n);

/* The death effects of the pawns in st->deaths (gs_play.c): each dead
   type with IsDeathEffect gets its GetDeathEffect(tile) rows applied (and
   their units made when spawns), until no new death (4 rounds at most).
   The state must be set (gs_set_state). Returns how many ran. */
int gs_death_effects_L(lua_State *L, GcState *st, int spawns);
int gs_minor_type(lua_State *L, const char *type); /* the type's Minor = true (egg, Spiderling, blob, totem) */

/* the board's custom tile images for Board:GetCustomTile (gs_board.c) */
void gs_set_custom_tile(lua_State *L, int x, int y, const char *image);
void gs_clear_custom_tiles(lua_State *L);
/* Board:SetCustomTile from C: the tile's image and the session's note of it */
void gs_board_custom_tile(lua_State *L, int x, int y, const char *image);

/* 1 when a unit can be put on tile p (gs_board.c, PROVISIONAL). */
int gs_free_ground(const GcState *st, GcPoint p);

/* The generator behind random_int and random_bool (gs_seed_random). */
GcRng *gs_rng(lua_State *L);
/* The script object of a Lua state (Board functions that need gs_* calls). */
GsScript *gs_of_L(lua_State *L);

/* Game:TriggerSound (gs_board.c) to gs_take_sounds */
void gs_note_sound(GsScript *gs, const char *name);

/* the runaway guard's instruction budget starts again (gs_set_state) */
void gs_budget_reset(GsScript *gs);

/* The pawns (sPawn) of a Board:AddEffect's rows: fx_idx is the effect's
   presentation table (gc_effect_rows' second value); as gs_row_spawns. */
int gs_effect_spawns_L(lua_State *L, GcState *st, const GcDamage *rows, int fx_idx, int n);

/* lua_pcall that also notes each error with its Lua lines (gs_errors, gs_script.h):
   all protected calls of the script layer go through it, so an error that a
   caller skips is still seen by the tests and by the device's log. */
int gs_pcall(lua_State *L, int nargs, int nres, int errfunc);
#ifndef GS_PLAIN_PCALL
#undef lua_pcall
#define lua_pcall gs_pcall
#endif

#endif
