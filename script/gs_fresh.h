/* gridcore script layer: a fresh mission start, with no recording
 *.
 *
 * The scripts do most of it: CreateMission (Initialize), GetMap or
 * GetMapTag, BaseStart (the asset building, the environment, StartMission,
 * the start enemies), BaseDeployment. Engine side, each with its evidence in
 * gs_fresh.c:
 *   the map for a tag           the island's maps: measured; the draw: CLOSE MODEL
 *   the board from the map file measured (corpus 0601, 97 maps)
 *   building health 1 or 2      CLOSE MODEL
 *   the deployment zone         measured (the map's zone, else x 1-3, y 1-6)
 *   which zone tiles are free   PROVISIONAL
 *   where the mechs stand       ours (the player's choice in the game)
 *   the start enemies' tiles    the in-battle spawn rule (m1-spawns.md);
 *                               not measured for the mission start
 */
#ifndef GS_FRESH_H
#define GS_FRESH_H

#include <stddef.h>
#include <stdint.h>

#include "gs_battle.h"

#define GS_FRESH_MECHS 3
#define GS_FRESH_CUSTOM 64

typedef struct {
    const char *mission;              /* the mission class (Mission_Survive, ...) */
    const char *map;                  /* NULL or "": the mission's own choice */
    const char *enemies;              /* the island's enemy list: "Scorpion,Firefly,..." */
    int sector;                       /* 1 to 4; 0: 1 */
    int power;                        /* grid power; 0: 7 */
    uint32_t seed;
    const char *mechs[GS_FRESH_MECHS]; /* pawn types (PunchMech, ...); ids 0, 1, 2 */
    const char *tileset;              /* the island's tile set ("grass", ...): the map has its tag or "any_sector"; NULL: any map */
    const char *mission_key;          /* M2: NULL or "": a new mission of class `mission`; "MissionK": the loaded
                                         campaign's GAME.Missions[K] (class, enemies from the campaign) */
    int no_turn0; /* 1: gs_fresh_finish stops before the enemy turn 0 (the caller runs it, animated:
                     tester 2026-11-21, deploy, MISSION START, then the Vek's first moves) */
    uint32_t mech_flags[GS_FRESH_MECHS]; /* core flags each mech starts with: its pilot's skill and the
                                            squad's powered passives (the campaign sets them) */
    uint8_t anywhere[GS_FRESH_MECHS]; /* Deploy_Anywhere: the mech lands on any free tile (gs_fresh_any_ok) and
                                         hurts the tiles next to it */
} GsFreshSetup;

typedef struct {
    char mission[48], map[48];
    int turn_limit;
    int ncustom; /* the map's custom tile images */
    struct {
        GcPoint at;
        char image[48];
    } custom[GS_FRESH_CUSTOM];
    int nstructure; /* the mission's asset buildings (Board:AddUniqueBuilding) */
    struct {
        GcPoint at;
        char image[48];
    } structure[8];
    /* the mission's start drops the mechs itself (Mission_Final_Cave: its
       effect's rows "Board:GetPawn(K):SetSpace(tile)"): no deployment; nmech_at 0: the player deploys */
    int nmech_at;
    GcPoint mech_at[GS_FRESH_MECHS];
} GsFreshInfo;

/* Load the helper functions; call once after gs_play_init. 0 on success. */
int gs_fresh_init(GsScript *gs, char *err, size_t cap);
/* L1: map NAME's lava tiles into st->lava; 0, or -1 without such a map */
int gs_fresh_lava(GsScript *gs, const char *name, GcState *st);

/* Start the mission: b is the battle at the start of player turn 1 (the
   mission object is the live mission, as after gs_mission_begin). 0, or -1
   with err (a script error, an engine function with no measurement). */
int gs_fresh_start(GsScript *gs, GsBattle *b, const GsFreshSetup *setup, GsFreshInfo *info, char *err, size_t cap);

/* The same in two parts, for a deployment screen. gs_fresh_prepare: the
   board with the mission's start (buildings, start enemies), no mechs yet;
   zone: the deployment zone's tiles (up to GC_BOARD_MAX * GC_BOARD_MAX).
   gs_fresh_place: mech K (0 to 2) on tile AT of that state (-1 with err when
   the tile takes no mech). gs_fresh_finish: the mechs of mech_pos that are
   not yet in the state are placed (NULL: ours choose), then BaseDeployment
   and the enemy turn 0 run; b is the battle at player turn 1. */
int gs_fresh_prepare(GsScript *gs, const GsFreshSetup *setup, GsFreshInfo *info, GcState *out, GcPoint *zone, int *nzone,
                     char *err, size_t cap);
/* The region's time pod on the board of a fresh battle: a free ground tile in
   columns 4 and 5 (PT; gs, or NULL: the tiles' own pictures). may_secret (a mission after the first island, no Strange
   Object in this game yet): 1 in 8 becomes a Strange Object under a mountain
   or ice tile, when the board has one. 0: no free
   tile, 1: a pod at *AT, 2: the object at *AT. */
int gs_fresh_pod(GsScript *gs, GcState *st, int may_secret, GcPoint *at);
int gs_fresh_place(GsScript *gs, GcState *st, const GsFreshSetup *setup, int k, GcPoint at, char *err, size_t cap);
int gs_fresh_finish(GsScript *gs, GsBattle *b, const GsFreshSetup *setup, const GsFreshInfo *info, const GcState *start,
                    const GcPoint *zone, int nzone, const GcPoint *mech_pos, char *err, size_t cap);

/* The opening of such a mission, to be shown before the enemy turn 0: the
   rows of the effect that drops the mechs (rocks, voices, pylons, the bomb
   too), and in *before the board of FIN (the battle's start, everything
   there) without what those rows make. Returns the number of rows; 0: no
   opening. The arrays stay until the next gs_fresh_prepare. */
int gs_fresh_opening(const GsFreshInfo *info, const GcState *fin, GcState *before, const GcDamage **rows, const GsRowFx **fx);

/* M2 map check: the maps our start chooses from for the loaded campaign's
   mission MISSION_KEY on TILESET (the mission's MapList, else the maps with
   its tag and the tile set's or "any_sector"); *has: 1 when NAME is one.
   Returns the count, or -1 with err. */
int gs_fresh_map_set(GsScript *gs, const char *mission_key, const char *tileset, const char *name, int *has, char *err,
                     size_t cap);

/* 1 when a mech with Deploy_Anywhere can be placed on tile p of st: any tile
   with no unit, building or mountain, water too (VM 2026-12-22: a ground mech
   on water (4,0) and on (0,2)); not a chasm or lava tile, a pod, an item
   (CLOSE MODEL). */
int gs_fresh_any_ok(const GcState *st, GcPoint p);
/* The rows of that mech's landing on AT: 1 damage on each of the 4
   neighbours, none on buildings and the player's units (VM 2026-12-22:
   Scarab 2 to 1, Hornet 4 to 3, a forest on fire, a building and an allied
   mech unchanged). Count (at most 4). */
int gs_fresh_landing_rows(const GcState *st, GcPoint at, GcDamage *rows);

/* 1 when a mech can be placed on tile p of st (ice too: VM 2026-12-22, zone
   tiles (3,1), (3,2), (3,6)). */
int gs_fresh_deploy_ok(const GcState *st, GcPoint p);

#endif
