/* gridcore core: applying a weapon's effect (damage and push).
 *
 * Input is the numeric content of the SkillEffect that the Lua weapon builds
 * (recorder 'action' events). Evidence: docs/research/rules.md, "Damage and push".
 * Cases with no evidence are reported, not guessed.
 */
#ifndef GC_EFFECT_H
#define GC_EFFECT_H

#include "gc_state.h"

/* One SpaceDamage row, fields as the engine reports them. */
typedef struct {
    int8_t x, y;
    int16_t damage; /* iDamage */
    int8_t push;    /* iPush: direction 0 up, 1 right, 2 down, 3 left; 4 none */
    int8_t fire, smoke, acid, frozen, shield;
    int16_t terrain; /* iTerrain: 10 = no change (only value seen) */
    /* M1 (G4): a movement row (SpaceDamage:IsMovement(); recorder extra
     * 'move'): the pawn on `from` moves to `to`. 0 for other rows. */
    int8_t moves;
    GcPoint from, to;
    /* M1, G1 grid defense: a building on this row's tile resists the hit (the
     * game rolls it; replays mark it from the recorded state: 'fxx K resist') */
    int8_t resisted;
    /* M1: the row puts an item on its tile (sItem): GC_ITEM_DEATH (Item_Mine),
     * GC_ITEM_FREEZE (Freeze_Mine); 0 none */
    int8_t item;
    int8_t crack; /* iCrack (D20) */
    int8_t now;   /* D21: 1: the script has no delay between the row before and this one */
    int8_t soon;  /* D15c: 1 + the 1/100 s between the hit of the board row before and this one's; 0: not known, or 0.2 s and more */
} GcDamage;

enum {
    GC_FX_OK = 0,
    GC_FX_UNVERIFIED = 1, /* the effect met a case with no evidence yet; result may be wrong */
};

/* Apply the rows in order to the state. */
int gc_apply_effect(GcState *st, const GcDamage *rows, int count);

/* Fire damage: each burning pawn on the board loses 1 health (T9). */
int gc_burn(GcState *st);
/* PV4: Nanofilter Mending for a mech on a smoke tile (no change without it) */
/* SO: the object at P is in sight: its mountain is broken, or its ice gone */
int gc_secret_open(const GcState *st, GcPoint p);
void gc_secret_step(GcState *st, const GcPawn *p);
void gc_heal_smoke(GcState *st, GcPawn *p);
/* F8: a burning unit on a forest sets it on fire; F9: smoke puts the unit's fire out */
void gc_burn_forest(GcState *st, GcPawn *p);
/* TP1: the units in ids that came onto a teleport pad go to the matching pad;
   was: their tiles before */
void gc_warp(GcState *st, const int32_t *ids, const GcPoint *was, int n);
/* PV7: the Void Shocker after enemy id's queued attack; before: the state before it. 1: it was shocked */
int gc_void_shock(GcState *st, const GcState *before, int32_t id);
/* T13: the Psion Tyrant's hit on every unit of the player at End Turn. The
   caller checks that one lives after the fire damage. */
int gc_tyrant_hit(GcState *st);

/* N1: the Vek Mites leave a unit that burns, has acid or is frozen. */
void gc_shed_mites(GcState *st);
/* I4: the unit P on the repair platform tile T is healed; the platform is used up. */
void gc_use_platform(GcState *st, GcPawn *p, GcTile *t);
/* V2: the Storm Generator's smoke damage to the enemies (GcState.smoke_damage) */
int gc_storm(GcState *st);

/* T10: damage to pawns on marked spawn tiles at an enemy turn start. */
int gc_block_spawns(GcState *st);

#endif
