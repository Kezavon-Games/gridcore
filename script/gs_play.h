/* gridcore script layer: player actions with the game's own scripts (G7 step 5).
 *
 * Each function sets Board, Game and Pawn (the acting pawn) on the given core
 * state, runs the game's Lua and takes Board, Game and Pawn away again:
 *   move speed   the pawn type's MoveSpeed (pilot and upgrade bonuses: not
 *                included yet), path profile Pawn:GetPathProf (gs_board.c)
 *   weapons      the pawn type's SkillList
 *   target area  WEAPON:GetTargetArea(the pawn's tile)
 *   rows         WEAPON:GetSkillEffect(from, target).effect
 *   scores       ScorePositioning(p, Pawn) and WEAPON:GetTargetScore(at, target)
 *                with the pawn placed on tile at for the call (G7 step 6a)
 * Errors (a script error, a method with no measurement) return -1 and the
 * message in err.
 */
#ifndef GS_PLAY_H
#define GS_PLAY_H

#include <stddef.h>

#include "gc_ai.h"
#include "gc_effect.h"
#include "gc_state.h"
#include "gs_script.h"

#define GS_NAME_LEN 48
#define GS_WEAPONS_MAX 4

/* Load the helper functions; call once after gs_load_game. 0 on success. */
int gs_play_init(GsScript *gs, char *err, size_t cap);

int gs_pawn_move(GsScript *gs, GcState *st, int32_t id, int *speed, int *profile, char *err, size_t cap);
/* Returns the number of weapons (at most GS_WEAPONS_MAX), or -1. */
int gs_pawn_weapons(GsScript *gs, GcState *st, int32_t id, char names[GS_WEAPONS_MAX][GS_NAME_LEN], char *err,
                    size_t cap);
/* Returns the number of tiles (at most max), or -1. */
int gs_target_area(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint *out, int max, char *err,
                   size_t cap);
/* The effect rows of an attack from the pawn's tile at target. Returns the
   number of rows (at most max), or -1. */
int gs_skill_rows(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, GcDamage *rows, int max,
                  char *err, size_t cap);

/* The presentation fields of a row (G7): its SpaceDamage sAnimation, the
   builder (AddMelee 1, AddProjectile 2, AddArtillery 3; 0 other), the
   builder's image argument and start Point ((-1, -1): none), fDelay. */
typedef struct {
    char anim[40];
    int8_t kind;
    char image[48];
    GcPoint from;
    float delay;
    /* SkillEffect:AddBounce(Point, n): the tile bounces by n (0: none) */
    int8_t bounce;
    GcPoint bounce_at;
    /* SpaceDamage.sPawn: the unit the row makes on its tile ("" none) */
    char spawn[GC_TYPE_LEN];
    /* SpaceDamage.sScript ("" none); gs_row_scripts runs Pawn:FlyAway of it */
    char script[192];
    /* SpaceDamage.sSound ("" none; AddSound: a row at (-1, -1)): the sound
       the row plays (M4) */
    char sound[64];
    /* the aim's display (SpaceDamage.sImageMark "" none: a picture on the
       tile in place of the number; bHide: the aim shows nothing of the row;
       bHideIcon: no number or icon; bHidePath: no path to its tile) */
    char mark[64];
    int8_t hide, hide_icon, hide_path;
    int8_t ko; /* bKO_Effect: the hit kills and the weapon acts on it (the aim: an orange number on crossed bones) */
} GsRowFx;
/* The units that rows make (GsRowFx.spawn): each on its row's tile when the
   tile has no unit after the rows (PROVISIONAL: a taken tile is not
   measured), with the next free pawn id, as gs_make_pawn makes it. Returns
   the count. */
int gs_row_spawns(GsScript *gs, GcState *st, const GcDamage *rows, const GsRowFx *fx, int n);
/* gs_row_scripts with the rows: also the webs of "hold" grapples */
int gs_row_scripts_at(GcState *st, const GcDamage *rows, const GsRowFx *fx, int n);
/* As gs_row_spawns; a row that makes a unit on OWNER's own tile replaces
   OWNER (a spider egg hatching; -1: no owner) */
int gs_row_spawns_from(GsScript *gs, GcState *st, const GcDamage *rows, const GsRowFx *fx, int n, int32_t owner);
/* The pawns that the rows' scripts send off the board (Pawn:FlyAway; the
   satellite rocket's launch) leave the state; returns how many. */
/* The death effects of the units that died since st->death_count was set to
   0 (AcidVat: acid water on its tile; BlobBoss: smaller blobs, made when
   spawns is 1). PROVISIONAL: GetDeathEffect on the type's table with the
   tile it died on; recordings: log 0702 runs 015 and 055. */
int gs_death_effects(GsScript *gs, GcState *st, int spawns);
/* The shells of the last gs_death_effects call that put a unit on their
   tile (the Goo boss's split: AddArtillery(damage with sPawn,
   "effects/shotup_crab2.png", NO_DELAY)), for the animation only (tester
   2026-11-27: "the goo boss's split animation seems wrong"). */
typedef struct {
    GcPoint from, to;
    char image[64];
} GsDeathShell;
int gs_death_shells(GsDeathShell *out, int max);
/* Units that explode as they die (GcState.shown, blast), for the animation
   only: round number n of the states' blast_n. In the game the explosion waits
   until the effect that killed them has ended: all its strips, pushes and
   later rows (VM lab 2026-12-26, 10 cases). before: the board before the
   explosion (its shown[].blast are 0); after: when the round's damage is done;
   first to last - 1: its units in after.shown. NULL: not kept any more. */
typedef struct {
    int used, first, last;
    uint8_t n;
    GcState before, after;
} GsDeathBlast;
const GsDeathBlast *gs_death_blast(uint8_t n);
int gs_row_scripts(GcState *st, const GsRowFx *fx, int n);
/* The rows' Board:SetCustomTile calls (Mission_Terraform's attack clears
   the grass picture of each tile it turns to sand; the mission's bonus
   goal counts the grass tiles with Board:GetCustomTile; tester 2026-11-27:
   "the terraformer is still not changing the tile color"). Returns how
   many tiles changed. */
int gs_row_custom_tiles(GsScript *gs, const GsRowFx *fx, int n);
/* The engine's events for Game:GetEventCount (it returns and clears the
   count of its event): add n events of a kind; the kills and destroyed
   mountains between two states. */
void gs_add_event(GsScript *gs, int event, int n);
void gs_note_events(GsScript *gs, const GcState *before, const GcState *after);
/* T17: after an effect: a unit in smoke (not an IgnoreSmoke type) or ice loses
   its queued attack for good, also when the smoke or the ice goes later */
void gs_attacks_lost(GsScript *gs, GcState *st);
/* GS_FX_AIRSTRIKE: SkillEffect:AddAirstrike(tile, image): a plane flies over
   the tile (from: the tile; image: the plane) */
enum { GS_FX_NONE = 0, GS_FX_MELEE = 1, GS_FX_PROJECTILE = 2, GS_FX_ARTILLERY = 3, GS_FX_AIRSTRIKE = 4, GS_FX_LEAP = 5,
       GS_FX_TELEPORT = 6, /* SkillEffect:AddTeleport: the unit is gone from its tile and there on the other */
       GS_FX_CHARGE = 7, /* SkillEffect:AddCharge, AddQueuedCharge; AddMove: 0 */
       GS_FX_DROP = 8, /* SkillEffect:AddDropper: the image falls onto the tile, then the row acts */
       GS_FX_AIRSTRIKE_Y = 9 }; /* SkillEffect:AddReverseAirstrike: the plane flies along y */
/* The rows (q_effect with queued) and their presentation fields. */
int gs_rows_fx(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, int queued, GcDamage *rows,
               GsRowFx *fx, int max, char *err, size_t cap);
/* The q_effect rows of the same call (a queued attack; G7 step 6a). */
/* A two-click weapon (the Advanced Edition's TwoClick): the rows of its
   GetFinalEffect(p1, target, target2); target2 (-1, -1): GetSkillEffect. */
int gs_rows_fx2(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, GcPoint target2,
                GcDamage *rows, GsRowFx *fx, int max, char *err, size_t cap);
/* The second click's tiles after target (GetSecondTargetArea; 0 when the
   weapon is not TwoClick or its IsTwoClickException(p1, target) holds):
   count, or -1 with err. */
int gs_second_area(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, GcPoint *out, int max,
                   char *err, size_t cap);
int gs_queued_rows(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint target, GcDamage *rows, int max,
                   char *err, size_t cap);
/* The game's ScorePositioning(p, Pawn) with pawn id on tile at. 0 or -1. */
int gs_position_score(GsScript *gs, GcState *st, int32_t id, GcPoint at, GcPoint p, double *out, char *err,
                      size_t cap);
/* WEAPON:GetTargetScore(at, target) with pawn id on tile at. 0 or -1. */
int gs_target_score(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint at, GcPoint target,
                    double *out, char *err, size_t cap);

/* gs_target_area with the pawn placed on tile at. */
int gs_target_area_at(GsScript *gs, GcState *st, int32_t id, const char *weapon, GcPoint at, GcPoint *out, int max,
                      char *err, size_t cap);
/* The tiles Board:IsTargeted marks, from the core's queued attacks: the
   q_effect rows with damage or push of each queued pawn's first weapon from
   its tile at tile + queue_dir. A queued
   pawn without a known target (a replay) is left out and counted in
   *skipped. Returns the count, or -1 (a script error). */
int gs_targeted_from_queue(GsScript *gs, GcState *st, GcPoint *out, int max, int *skipped, char *err, size_t cap);
/* Edge tiles the engine leaves out (G5 result 15): GS_EDGES_ALL scores every
   reachable tile; GS_EDGES_SKIP is the game's rule: tiles by x, then y; an
   edge tile is left out once an inner tile has a total above 5. */
enum { GS_EDGES_ALL = 0, GS_EDGES_SKIP = 1 };
/* The options of enemy id: its reachable tiles and its start tile (last), each
   with its position score and its targets' scores (opts: GC_BOARD_MAX squared).
   The count, or -1. */
int gs_enemy_options(GsScript *gs, GcState *st, int32_t id, int edge_mode, GcAiOption *opts, int *skipped, char *err,
                     size_t cap);
/* The choice of enemy id with generator seed seed (core/gc_ai.h): its
   reachable tiles (the core) and its start tile, scored with the game's Lua,
   with the targeted tiles from gs_targeted_from_queue. 0 or -1. */
int gs_enemy_choose(GsScript *gs, GcState *st, int32_t id, uint32_t seed, int edge_mode, GcAiChoice *out, char *err,
                    size_t cap);

/* Called for each enemy decision (choice set) or a problem (choice NULL,
   text in what): the caller logs it. */
typedef void (*GsEnemyLog)(void *ctx, int32_t id, const GcAiChoice *choice, const char *what);
/* Called with the state before and after each queued attack that runs (with
   its rows and their presentation fields) and each enemy's turn (move and
   queue; rows NULL), for the presentation; may be NULL. */
/* 1: a live enemy of a type with Leader = LEADER_TENTACLE (the Psion Tyrant, T13) */
int gs_tyrant_alive(GsScript *gs, const GcState *st);
enum { GS_STEP_ATTACK_BEFORE = 0, GS_STEP_ATTACK_AFTER = 1, GS_STEP_ENEMY_BEFORE = 2, GS_STEP_ENEMY_AFTER = 3,
       /* the Vek of the marked tiles emerge (only when a tile is marked): the state before and after */
       GS_STEP_EMERGE_BEFORE = 4, GS_STEP_EMERGE_AFTER = 5,
       /* units lose or gain health at the turn's end with no attack; id: GS_HURT_* */
       GS_STEP_HURT_BEFORE = 6, GS_STEP_HURT_AFTER = 7,
       /* the next Vek's tiles are marked (Mission:UpdateSpawning) */
       GS_STEP_MARKS_BEFORE = 8, GS_STEP_MARKS_AFTER = 9,
       /* one call of the environment's Plan is done; n 1: it plans on (the script gave true) */
       GS_STEP_ENV_PLAN = 10,
       /* the enemy turn starts, a tile is marked: the state before the blocked Vek hit (T10) */
       GS_STEP_BLOCKS_BEFORE = 11 };
enum { GS_HURT_FIRE = 1, GS_HURT_REGEN = 2, GS_HURT_PSION = 3 /* the Psion Tyrant */, GS_HURT_STORM = 4 /* the Storm Generator */,
       GS_HURT_TEMP = 5 /* temporary units leave (T15) */ };
typedef void (*GsEnemyStep)(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows,
                            const GsRowFx *fx, int n);
/* T15: the units of the types with TempUnit = true leave the board (gs_play.c) */
void gs_temp_units_go(GsScript *gs, GcState *st);
/* 1: units of this type stay for one turn (TempUnit = true, the walking bomb) */
int gs_temp_unit(GsScript *gs, const char *type);
/* 1 when the unit type's table has FIELD = true (IgnoreSmoke, ...) */
int gs_type_flag(GsScript *gs, const char *type, const char *field);
/* The enemy phase after the player's End Turn (G7 step 6b): the player turn
   ends (core), the queued attacks run in pawn id order (rows from the stored
   target offset), the enemy turn starts, each active enemy chooses
   (gs_enemy_choose, GS_EDGES_SKIP) with the seed chain from *seed, moves,
   queues and is done; then the next player turn starts. *seed is the next
   enemy's seed after the phase. turn_limit (or 0: none): see
   gs_mission_turn_limit. PROVISIONAL: spawns, environment effects and
   mission hooks are not run. *seed after the phase is the next turn's
   aiSeed (G5 result 13: the chain runs across turns). Returns the number
   of decisions. */
int gs_enemy_phase(GsScript *gs, GcState *st, uint32_t *seed, int turn_limit, int *mission_over, GsEnemyLog log,
                   GsEnemyStep step, void *ctx, char *err, size_t cap);
/* The mission's TurnLimit field (inherited from Mission: 4), or -1. On the
   turn-limit turn the player's End Turn runs the queued attacks and the
   mission ends (gs_enemy_phase sets *mission_over; the replays: the
   MissionEnd effect follows those execs). */
int gs_mission_turn_limit(GsScript *gs, const char *mission);
/* The limit now: a mission can add turns in the battle (Mission_Final_Cave: 2
   for each new bomb). limit as it was at the start; without one (0 or less),
   or without a live mission, unchanged. */
int gs_live_turn_limit(GsScript *gs, int limit);

/* One Game:AddObjective call of the mission's UpdateObjectives: the text id,
   its string arguments ($1, $2 of the text), the first number (the status,
   OBJ_*; -1 none) and the numbers after it (reward kind and value, ...). */
#define GS_OBJ_ARGS 3
typedef struct {
    char id[48];
    char args[GS_OBJ_ARGS][48];
    int nargs, status;
    int num[3], nnum;
} GsObjective;

/* The mission's objectives (class CLS with the recorded FIELDS, a Lua table
   literal) from its own UpdateObjectives. Count, or -1 with err. */
int gs_objectives(GsScript *gs, GcState *st, const char *cls, const char *fields, GsObjective *out, int max,
                  char *err, size_t cap);
/* Tile (x, y)'s custom image as the scripts hold it now (Board:SetCustomTile,
   the map file): 1 and out filled, or 0 (none). The viewer keeps its board in
   line with it (Mission_Terraform clears its tiles in an attack). */
int gs_custom_tile(GsScript *gs, int x, int y, char *out, size_t cap);
/* The string field FIELD of the global table NAME (a weapon's Icon, ...):
   0 and out filled, or -1. */
int gs_table_string(GsScript *gs, const char *name, const char *field, char *out, size_t cap);
/* M4, sounds; table reads only (no state, no script function runs). Each
   returns 0, or -1 with out "".
   gs_unit_sound: a unit type's SoundLocation with what ("move", "hurt",
   "death") behind it (some types leave the folder's last '/' out).
   gs_unit_material: its ImpactMaterial as the constant's name ("METAL").
   gs_unit_weapon_sound: field (LaunchSound, ImpactSound) of its first weapon. */
int gs_unit_sound(GsScript *gs, const char *type, const char *what, char *out, size_t cap);
int gs_unit_material(GsScript *gs, const char *type, char *out, size_t cap);
/* The game's rumble NAME (scripts/rumble.lua, GetRumble): its strength 0 to
   1000 and its time; -1 and 0, 0: none with this name. */
int gs_rumble(GsScript *gs, const char *name, int *strength, int *ms);
/* The small icon that belongs to a unit type (its Leader and Tier fields): "hp",
   "armor_leader", "regen", "explode_leader", "tentacle", "psionboss": what a
   psion gives (combat/icons/icon_NAME_glow.png); *boss: a boss unit. NULL: none. */
const char *gs_unit_leader_icon(GsScript *gs, const char *type, int *boss);
int gs_unit_weapon_sound(GsScript *gs, const char *type, const char *field, char *out, size_t cap);

/* A particle emitter of the game's scripts (emitters.lua: Emitter and its
   subclasses), its fields as the script gives them (the units are the
   game's; present/pr_emit.c converts them). */
typedef struct {
    char image[64];
    double x, y, variance, variance_x, variance_y, max_alpha, min_alpha, angle, timer, angle_variance;
    double lifespan, birth_rate, speed, rot_speed;
    int gravity, burst_count, max_particles, image_count, random_rot, seed;
} GsEmitter;
/* The emitter table NAME (a global, e.g. "Emitter_Missile"; inherited fields
   included): 0 and out filled, or -1 (no such table or no image). */
int gs_emitter(GsScript *gs, const char *name, GsEmitter *out);

/* M1: the live mission of play mode: class CLS with its start fields (a Lua
   table constructor, the replay's 'msetup'), the island's enemy list
   ("Scorpion,Firefly,..."), the sector, the live environment class and
   fields (empty: the mission's Environment), the recorded end fields (the
   ones the start fields lack). 0, or -1 with err. */
int gs_mission_begin(GsScript *gs, GcState *st, const char *cls, const char *fields, const char *enemies, int sector,
                     const char *env_class, const char *env_fields, const char *end_fields, char *err, size_t cap);
/* As gs_mission_hook, and *result = the method's first result as a boolean. */
int gs_mission_call(GsScript *gs, GcState *st, const char *name, int *result, char *err, size_t cap);
/* Run the live mission's method NAME (UpdateSpawning, NextTurn, ...) on st:
   1 when it ran, 0 when there is no live mission or no such method, -1 on
   a script error (err). */
int gs_mission_hook(GsScript *gs, GcState *st, const char *name, char *err, size_t cap);
/* The same, with step (when not NULL) called for each Board:AddEffect the
   method makes (GS_STEP_ATTACK_BEFORE / _AFTER, id -1, rows with their
   presentation fields): the animation of a mission's own effects after a
   player action (the dam's flood). Presentation only: the state is the same */
int gs_mission_hook_steps(GsScript *gs, GcState *st, const char *name, GsEnemyStep step, void *ctx, char *err, size_t cap);
/* M1, the mission end: the live mission's MissionEnd runs on st, then its
   BaseCompletedObjectives (main and bonus objectives) fill out: the
   objective text (as the script gives it, often a text id), the reputation
   got and possible (-1: not a number). A MissionEnd error goes to end_err
   (the goals are still read). Count, or -1 with err. category: the
   objective's reward kind as the mission's script sets it (0 reputation,
   1 grid power, 2 cores; the engine's Objective default 0). */
typedef struct {
    char text[64];
    int rep, potential, category;
    char arg[48]; /* the text's $1 (param1: a text id or a word), "" without one */
} GsGoal;
/* The CEO's closing line at the mission end: the live mission's
   GetCeoClosing(ceo) (missions.lua; ceo: the corporation's ceo_personality,
   CEO_Grass ...): a dialog text id (Mission_Train_Success_CEO_Grass_1), or
   -1 when there is none. */
int gs_mission_ceo_closing(GsScript *gs, GcState *st, const char *ceo, char *out, size_t cap);
int gs_mission_goals(GsScript *gs, GcState *st, GsGoal *out, int max, char *end_err, size_t end_cap, char *err,
                     size_t cap);
/* the effect of MissionEnd in the last gs_mission_goals when it lets the
   ground fall away (Mission_Final: AddBounce of 100): its rows, else 0. They
   stay until the next gs_mission_goals. */
#define GS_BOUNCE_FALL 100
int gs_mission_end_fall(const GcDamage **rows, const GsRowFx **fx);
/* the same when the mechs leave (Mission_Final_Cave: Board:StartMechTravel):
   the rows up to that step, else 0 */
int gs_mission_end_travel(const GcDamage **rows, const GsRowFx **fx);
/* the voice line that MissionEnd asked for in the last gs_mission_goals: its
   own choice ("MissionEnd_Dead": no Vek left, "MissionEnd_Retreat": they go),
   "" when it asked for none */
void gs_mission_end_voice(GsScript *gs, char *out, size_t cap);
/* The marked spawns emerge (gc_spawn_resolve; pawns from their type tables,
   active). Returns the count. */
int gs_emerge(GsScript *gs, GcState *st);

/* What the live mission's script ordered for a pawn (the training battle's
   Pawn:SetMoveSpeed and SetPriorityTarget): the move speed, -1 its own;
   TARGET: the only tile its weapon fires at (a player's unit), or the one a
   Vek chooses while its weapon can reach it; x -1 none. */
int gs_pawn_orders(GsScript *gs, int32_t id, GcPoint *target);

/* What the mission's item tiles do (GC_ITEM_*): its MineType's Damage. */
int gs_mission_item_kind(GsScript *gs, const char *mission);
/* An environment's tile marks: the environment CLS (an Environment class of
   the scripts) with the fields FIELDS (a Lua table constructor, as the
   replay's env and after lines give them) runs its own MarkBoard on state
   st; each Board:MarkSpaceImage call is one mark: its tile, image and
   colour (has_color 0 when the colour was made before the call); each
   Board:MarkSpaceDesc call with a deadly argument a mark with the image
   "@deadly" (EFFECT_DEADLY's value is not measured: a stand-in while
   MarkBoard runs when the scripts' layer has none). Returns
   the number of marks, or -1 (err). */
typedef struct {
    int8_t x, y;
    char image[64];
    uint32_t rgba; /* 0xRRGGBBAA */
    int has_color;
} GsMark;
int gs_env_marks(GsScript *gs, GcState *st, const char *cls, const char *fields, GsMark *out, int max, char *err,
                 size_t cap);

/* What the live mission's scripts say of the tile C (Board:MarkSpaceDesc):
   text ids, or the text itself (text_tooltips.lua, GetTileTooltip). A
   description alone takes the place of the tile's own (Grassland, Conveyor
   Belt); one with a picture comes under it (Air Strike). VM survey 2026-12-25.
   Changes nothing in the state or the mission. 1: there is one, 0: none, -1:
   error. */
typedef struct {
    char title[64], text[200];                            /* in place of the tile's; "" none */
    char mark_title[64], mark_text[200], mark_image[64]; /* the environment's mark; "" none */
    uint32_t mark_rgb;                                    /* the picture's colour, 0xRRGGBB */
    char id[48], mark_id[48];                             /* their ids (texts Tile_<id>_Title, _Text, when the language has them) */
    int alone;                                            /* TITLE in place of any entry: the Super Volcano (CLOSE MODEL: surveyed on ground, not on its mountain) */
} GsTileDesc;
int gs_tile_desc(GsScript *gs, GcState *st, GcPoint c, GsTileDesc *out);


#endif
