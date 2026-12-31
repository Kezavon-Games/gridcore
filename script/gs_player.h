/* gridcore script layer: a simple player for the battles (M2: the campaign
 * loop on PC needs battles that are fought, not only ended).
 *
 * Greedy, one ply: for each mech that can still act, every reachable tile
 * (and staying), every equipped weapon and every tile of its target area
 * (and moving only) is tried on a copy of the core state: the attack's rows
 * (the weapon's own GetSkillEffect), then every queued enemy attack in its
 * order (as gs_enemy_phase runs them). The copy is scored (grid power,
 * buildings, the player's units, the enemies); the best action of all mechs
 * is played through the session (gs_battle_move, gs_battle_attack), then the
 * next. Not the game's rule and not a measured player: a tool for the loop.
 * Spawns, the environment and pushes into the queued attacks' later Vek are
 * scored only as the core's effects show them. */
#ifndef GS_PLAYER_H
#define GS_PLAYER_H

#include <stddef.h>

#include "gs_battle.h"

typedef struct {
    long evals; /* states scored */
    int moves, attacks;
} GsPlayerLog;

/* Play the player turn of b (the turn is not ended). Returns the number of
   mechs that acted, or -1 with err. */
int gs_player_turn(GsBattle *b, GsPlayerLog *log, char *err, size_t cap);
/* The score's weights: grid power, building health, player unit health,
   player unit alive, enemy health, enemy alive, player unit on a spawn mark
   (default 60 6 8 20 5 12 0). A tool's setting (one player per program). */
void gs_player_set_weights(const double w[7]);
/* A live Vek within 4 tiles of a building costs W in the score (0: off). */
void gs_player_set_threat(double w);
/* depth 1: greedy one ply; 2 (default): plans from the WIDTH (4) best first
   actions, each judged after our enemy phase on a copy. */
void gs_player_set_depth(int depth, int width);

#endif
