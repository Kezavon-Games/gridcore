/* gridcore core: the inputs of a mission and the rules between actions (G3).
 *
 * Each function applies one input and the rules
 * that the game applies with it. Evidence: docs/research/rules.md, "Turns".
 */
#ifndef GC_TURN_H
#define GC_TURN_H

#include "gc_effect.h"

enum {
    GC_TURN_OK = 0,
    GC_TURN_BAD_INPUT = -1, /* no such pawn, or a tile outside the board */
};

void gc_repair_beside(GcState *st, int32_t id); /* PL3 */

/* Place mech id on tile p (deployment). */
int gc_deploy(GcState *st, int32_t id, GcPoint p);
/* The player confirms the deployment. */
int gc_end_deployment(GcState *st);
/* Pawn id ends a move on tile p. */
int gc_move_end(GcState *st, int32_t id, GcPoint p);
/* Mech id attacks: the rows of its weapon's SkillEffect.effect. */
int gc_mech_attack(GcState *st, int32_t id, const GcDamage *rows, int count);
/* The player ends the turn. */
int gc_end_player_turn(GcState *st);
void gc_technicians(GcState *st); /* T12c: after it and the Tyrant's hit */
/* Pawn id queues an attack (in its action in the enemy turn). */
int gc_queue_attack(GcState *st, int32_t id);
/* The same with its target tile: keeps the offset from the pawn's tile and
   the target as its last target (G7 step 6a). */
int gc_queue_attack_at(GcState *st, int32_t id, GcPoint target);
/* The pawn whose queued attack runs next, or -1 when none is left. */
int32_t gc_next_queued(const GcState *st);
/* The tile a queued attack aims at now: the unit's tile plus the stored
   offset. 0: the aim points off the board, where no attack runs (rule T6c). */
int gc_queued_aim(const GcState *st, const GcPawn *p, GcPoint *at);
/* The queued attack of pawn id runs: the rows of its SkillEffect.q_effect. */
int gc_queued_attack(GcState *st, int32_t id, const GcDamage *rows, int count);
/* Pawn id ends its action in the enemy turn. */
int gc_pawn_done(GcState *st, int32_t id);
/* Tester K6 (2026-11-19): a "hold" grapple from the pawn on FROM webs the pawn
   on TO (0: no pawn there); gc_webbed: 1 while the web holds a pawn: its
   webber lives on the tile it webbed from (corpus: 413 webbed mechs stayed,
   45 moved after the Scorpion moved away, 16 moved with it in place; logs
   0601, 0702, 0707, 0712). Webs end when the next enemy turn starts. */
int gc_web(GcState *st, GcPoint from, GcPoint to);
int gc_webbed(const GcState *st, const GcPawn *p);
/* Turn number turn of team starts. */
/* The team's pawns that can act now and are not active become active (after a
 * mission's turn hook turned units on: Mission_Tanks' NextTurn at the player
 * turn 3, SetNeutral(false) and SetPowered(true); corpus: the tank active at
 * the player turns 3 and 4, 10 of 10 in 5 missions). Returns how many. */
int gc_activate(GcState *st, int team);
/* A pawn that arrives on an item tile without a move (a unit a weapon made:
 * a Blob, a spider egg) sets it off as a move would (rules I1, I3; Mission_Mines,
 * log 0702: a Spider1's egg and Blobber blobs on mines, the mine gone).
 * PROVISIONAL (the replays have no input for it). Returns 1 when it did. */
int gc_arrive_item(GcState *st, int32_t id);
/* The rows of Board:AddEffect (a mission's or an environment's effect):
 * gc_apply_effect, and L1g: the flood of a broken dam heals the leech mech
 * that broke it. */
int gc_mission_effect(GcState *st, const GcDamage *rows, int count);
/* A new unit takes the fire and the acid of its tile (T7b, T7c). */
void gc_new_on_tile(GcState *st, int32_t id);
int gc_start_turn(GcState *st, int turn, int team);
/* A new pawn appears. */
int gc_spawn(GcState *st, const GcPawn *pawn);
/* A time pod lands on tile p. */
int gc_place_pod(GcState *st, GcPoint p);
/* SO: the Strange Object goes under a mountain or ice tile (-1: another
   terrain); the strange pod of a used object lands on P (-1: none is due). */
int gc_place_secret(GcState *st, GcPoint p);
int gc_place_secret_pod(GcState *st, GcPoint p);
/* Tile p is marked as a spawn tile. */
int gc_mark_spawn(GcState *st, GcPoint p);

/* M1: the tile the engine marks for a new Vek
 * (Board:SpawnPawn without a tile): uniform, with the state's generator,
 * among the tiles of zone (n tiles; n 0: the default zone x 5 to 7, y 2 to
 * 5) that have ground, sand or rubble, no unit and no mark (2633 of 2678
 * in-battle spawns, logs 0580 to 0619). 0 and *out, or -1 when no tile is
 * left. */
int gc_spawn_pick(GcState *st, const GcPoint *zone, int n, GcPoint *out);
/* A Vek of type with pawn id id will emerge on tile p: the tile is marked. */
int gc_spawn_plan(GcState *st, GcPoint p, int32_t id, const char *type);
/* The marked spawns at the start of an enemy turn, after the blocked-spawn
 * damage (gc_start_turn): a tile with a live unit on it keeps its mark and
 * its Vek for the next enemy turn (logs 0590 to 0597: 239 of 243 blocked
 * marks still marked at the next player turn and their Vek emerged there in
 * the next enemy turn); the others are returned (at most max) for the caller
 * to add (gc_spawn) and their marks are cleared. Returns the count. */
int gc_spawn_resolve(GcState *st, GcPoint *pos, int32_t *ids, char (*types)[GC_TYPE_LEN], int max);
/* All spawn marks and planned Vek go: the start of the mission's last player
 * turn (turn == TurnLimit; logs 0590 to 0597: 45 of 47 blocked marks gone at
 * player turn 4 with the default limit 4, kept before: 241 of 245). */
int gc_clear_spawns(GcState *st);

/* Pilot skill numbers (skill1 / skill2 in the save; measured G3). */
enum { GC_SKILL_HEALTH = 0, GC_SKILL_MOVE = 1 };
/* T11: the pilot of mech id reaches its next level and gets skill. */
int gc_level_up(GcState *st, int32_t id, int skill);

#endif
