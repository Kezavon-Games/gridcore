/* gridcore script layer: the game's first-time tips.
 *
 * Each tip shows once for a player: the profile keeps the list of the tips
 * seen ("tutorials"), and a switch hides them all ("hide_tutorials"). The
 * texts are the game's (Tutorial_KEY_Title, Tutorial_KEY_Text). Some tips are
 * started by the mission scripts (Game:AddTutorial), the others by the
 * engine: what starts each one was watched in the real game (VM 2026-12-24).
 *
 * Headless: which tip, and where; present/pr_tip.c draws it. No rule reads it.
 */
#ifndef GS_TIPS_H
#define GS_TIPS_H

#include <stdint.h>

#include "gs_voice.h"

/* the tips in the order of their record bits (never change the order: gs_ach_save keeps the bits) */
enum {
    /* the maps */
    GS_TIP_COMBAT,       /* the question "Combat Simulation" */
    GS_TIP_REWARDS,      /* the page "Mission Rewards" */
    GS_TIP_FINAL,        /* the page "Final Mission" */
    GS_TIP_POWERGRID,
    GS_TIP_ISLANDS,      /* IslandNewGame */
    GS_TIP_MONEY,
    GS_TIP_WEAPON,
    GS_TIP_PILOT,
    GS_TIP_CORES,
    GS_TIP_CORES2,
    GS_TIP_CORES3,
    GS_TIP_OVERPOWER,
    GS_TIP_FULLOVERPOWER,
    GS_TIP_POWEREDPILOT,
    /* a battle, the board as it is in the player's turn */
    GS_TIP_ENVIRONMENT,
    GS_TIP_SHIELD,
    GS_TIP_ARMOR,
    GS_TIP_JELLY,
    GS_TIP_ACID,
    GS_TIP_FROZEN,
    GS_TIP_FROZEN_MECH,
    GS_TIP_FIRE,
    GS_TIP_BOOSTED,
    GS_TIP_INFECTED,
    GS_TIP_WATER,
    GS_TIP_WATERUNDO,
    GS_TIP_CRACKED,
    GS_TIP_ROCK,         /* ExplosiveRock */
    GS_TIP_WEBBED,       /* the selected unit */
    GS_TIP_TWOCLICK,     /* the armed weapon */
    /* a battle, a change of the board in either turn */
    GS_TIP_SPAWNING,
    GS_TIP_POD,
    GS_TIP_PODDESTROYED,
    GS_TIP_DAMAGEDMECH,
    GS_TIP_DEADPILOT,
    GS_TIP_BUILDING,     /* BuildingDamage */
    GS_TIP_GRIDDEFENSE,
    GS_TIP_FOREST,
    GS_TIP_DROWNING,
    GS_TIP_SHATTERED,
    GS_TIP_PUSHDAMAGE,
    GS_TIP_PUSHDEATH,
    /* started by the mission scripts */
    GS_TIP_INFOBUTTON,
    GS_TIP_SHIELDMISSION,
    GS_TIP_HACKMISSION,
    GS_TIP_REPAIR,       /* RepairPlatforms */
    GS_TIP_TERRAFORM,
    GS_TIP_VOLATILEVEK,
    GS_TIP_COUNT
};

/* the key between "Tutorial_" and "_Title" */
const char *gs_tip_key(int tip);
int gs_tip_of(const char *name); /* "Tutorial_Armor" or "Armor"; -1: not a first-time tip */

/* A player's record of them: 2 words of 30 bits (gs_achieve.h keeps them). */
#define GS_TIP_WORD 30
int gs_tip_seen(const int seen[2], int tip);
/* Mark it. Water and WaterUndo, PushDamage and PushDeath are pairs: one text
   for each case, and one of them marks both (the profile after WaterUndo and
   after Water; the push pair CLOSE MODEL). */
void gs_tip_mark(int seen[2], int tip);

typedef struct {
    int tip;
    GcPoint at; /* the tile it points at */
} GsTipEv;

/* The tips not seen yet that the board starts as it stands in the player's
   turn: tile by tile, then unit by unit (VM: a shielded building, an armored
   Vek, a Psion, one after the other at a loaded battle). ENV: the first marked tile of the environment, x -1 none. */
int gs_tips_board(const GcState *st, GcPoint env, const int seen[2], GsTipEv *out, int cap);
/* The tips not seen yet that the change from A to ST starts, in either turn.
   A change that is no play (a new battle, a reset) gives none. */
int gs_tips_change(const GsVoiceSnap *a, const GcState *st, const int seen[2], GsTipEv *out, int cap);

#endif
