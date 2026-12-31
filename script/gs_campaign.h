/* gridcore script layer: the campaign state (M2 step 1, fable-review.md task 10).
 *
 * The game keeps the whole campaign in four Lua globals of its save file
 * (saveData.lua: GameData, RegionData, SquadData, GAME; docs/research/
 * save-oracle.md). The session holds them as the same Lua tables: a save
 * loads into the session's Lua state and writes back as Lua source in the
 * game's own form (Point(x, y), CreateEffect({...})).
 *
 * The island map: RegionData.regionN has the
 * key of its mission ("MissionK": GAME.Missions[K], whose ID is the mission
 * class) and a state: 1 the map offers it, 0 it has a mission not yet
 * offered, 2 done (258 of 258 battle saves had the battle region at state 1;
 * a state-2 region never names a mission).
 */
#ifndef GS_CAMPAIGN_H
#define GS_CAMPAIGN_H

#include <stddef.h>

#include "gs_script.h"
#include "gs_play.h"

#define GS_REGIONS 8

typedef struct {
    int region;       /* 0 to 7 */
    char key[16];     /* "MissionK" */
    char mission[48]; /* GAME.Missions[K].ID, the mission class */
    int objectives;   /* RegionData.regionN.objectives entries */
} GsOffer;

/* Run a save's text (the game's saveData.lua, or ours) in the session's Lua:
   the four globals are set. 0, or -1 with err (a script error, or a global
   missing). */
int gs_campaign_load(GsScript *gs, const char *text, size_t len, char *err, size_t cap);
/* The four globals as Lua source (the game's form). The full length (as
   snprintf: the text is cut at cap), or -1. *lossy: fields the text cannot
   hold (0 for every save so far); first: the first such field. */
long gs_campaign_save(GsScript *gs, char *buf, size_t cap, int *lossy, char *first, size_t fcap);
/* The missions the island map offers (regions at state 1), in region order.
   Count, or -1 (no campaign loaded). */
int gs_campaign_offers(GsScript *gs, GsOffer *out, int max);
/* M2 step 2: the island's mission list as the game makes it when an island
   starts: its own createIncidents(corporation, island) (islands.lua; the
   engine calls it, no script does), with the corporation of the loaded
   campaign's current island (RegionData.islandN.corporation, N =
   RegionData.island). Our random_int draws (seeded with gs_seed_random), so
   the list matches the game's in options and weights (L2), not in the draw.
   0, or -1 with err. */
int gs_campaign_new_island(GsScript *gs, char *err, size_t cap);
/* The mission classes of GAME.Missions (the ID of entries 1 to 8; "" when an
   entry has none), in key order. Count, or -1. */
int gs_campaign_missions(GsScript *gs, char (*ids)[48], int max);

/* M2 reward step: a won mission pays region `region`'s objectives. earned[i]
 * is the value earned for the region's objective i (in its order): category
 * 0 adds reputation (SquadData.money), 1 grid power (GameData.network, at most
 * networkMax), 2 cores; category 3 (the pod) pays nothing here. The region
 * becomes done (state 2). Returns 0, or -1 with err. */
int gs_campaign_pay(GsScript *gs, int region, const int *earned, int n, char *err, size_t cap);
/* The same from a mission's goals (gs_mission_goals: text id, reputation
 * got, potential, the script's category): each stored region objective takes
 * the goal with its text id (else 0); a region with no stored objectives gets
 * the goals as its objectives. The campaign's grid power becomes POWER (the
 * battle's end) before the pay. *unmatched: goals with no region objective.
 * 0, or -1 with err. */
/* The island map after the mission of DONE_REGION (paid, state 2): new
 * offers from the assigned regions, or the boss (RN, gs_campaign.c).
 * Returns the number of new offers, GS_CAMPAIGN_BOSS when the boss is now
 * offered, GS_CAMPAIGN_ISLAND_DONE when the boss mission was the one done,
 * or -1 with err. */
enum { GS_CAMPAIGN_BOSS = 100, GS_CAMPAIGN_ISLAND_DONE = 101 };
int gs_campaign_next(GsScript *gs, int done_region, char *err, size_t cap);

/* The island's shop: buy SquadData.CorpStore[ITEM] (1 to 6): its price in
 * reputation, its cores, grid power or weapon (to storage); a weapon slot is
 * then sold out (stock 0), the core and power have no limit; the buy is a
 * store_undo entry. 0, or -1 with the reason in err ("sold out", "not
 * enough reputation"). */
int gs_campaign_buy(GsScript *gs, int item, char *err, size_t cap);
/* The island's reward: SquadData.CorpReward[CHOICE] (1 weapon, 2 pilot,
 * 3 grid power), once per island (RewardClaimed). 0, or -1 with err. */
int gs_campaign_claim(GsScript *gs, int choice, char *err, size_t cap);

/* The island won: secured, RegionData.island -1, the sector counted. */
int gs_campaign_island_done(GsScript *gs, char *err, size_t cap);
/* Start island ISLAND (0 to 3, not secured): its missions (createIncidents),
 * the regions (RN), the reward and the shop from the
 * game's drop functions. 0, or -1 with err. */
int gs_campaign_start_island(GsScript *gs, int island, char *err, size_t cap);

/* A new campaign (the hangar's start): GAME from the game's startNewGame,
 * grid power 5 of 7, reputation 0, cores 0, the four islands not secured,
 * the island choice next. 0, or -1 with err. */
int gs_campaign_new_game(GsScript *gs, int seed, char *err, size_t cap);

/* The squad's mechs from SquadData.pawn0 to pawn2: the pawn type and the
 * primary and secondary weapon as the battle names them (with _A, _B or _AB
 * for the powered upgrades; "-" none). Count, or -1. */
typedef struct {
    char type[48];
    char weapon[2][48];
    int max_health; /* the save's (pilot Health skill and upgrades in it); 0: the pawn type's */
    int move_bonus; /* the pilot's Move skill: 1 (set as gc_move_bonus[id] in the battle) */
} GsSquadMech;
int gs_campaign_squad(GsScript *gs, GsSquadMech *out, int max);
/* The powered weapons of those n mechs, with their powered upgrades (_A, _B,
 * _AB), for gs_set_squad: pointers into m; at most max. Returns the number. */
int gs_campaign_powered(const GsSquadMech *m, int n, const char **out, int max);
/* Power upgrade WHICH (1 A, 2 B) of mech MECH's primary weapon: one core per
 * empty slot. 0, or -1 with the reason in err ("not enough cores"). */
int gs_campaign_upgrade(GsScript *gs, int mech, int which, char *err, size_t cap);

/* The island end with no player choices (a tool's policy until the M3
 * screens): the reward's grid power, grid power to the maximum and cores in
 * the shop, the cores into upgrades, the island secured, the next island not
 * secured (the lowest index) started. Returns that island (0 to 3), 4 when
 * all are secured (the final battle is next), or -1 with err. note: what was
 * bought. */
int gs_campaign_island_end_auto(GsScript *gs, char *note, size_t ncap, char *err, size_t cap);

/* The island map's offers for a screen: the region, its mission key and
 * class, the region's name, and its objectives (text id, argument, reward
 * kind: 0 reputation, 1 grid power, 2 cores, 3 the pod; worth: how many).
 * state: 1 the regions to choose; 0 the later ones (the map's grey regions); 2 the
 * done ones (the pod last: value 1 when it was recovered).
 * Count, or -1. */
#define GS_OFFER_OBJS 5
typedef struct {
    int region;
    char key[16], mission[48], name[48];
    int nobj;
    struct {
        char text[48], arg[48];
        int category, worth, value; /* value: the part earned (state 2) */
    } obj[GS_OFFER_OBJS];
} GsOfferInfo;
int gs_campaign_offer_info(GsScript *gs, int state, GsOfferInfo *out, int max);

/* The hangar (M3): the stored weapons and pilots (SquadData.storage_N). */
typedef struct {
    int index; /* N of storage_N */
    int pilot; /* 1 a pilot, 0 a weapon */
    char name[48];
    char skill[2][24]; /* a pilot's skills */
} GsStored;
int gs_campaign_storage(GsScript *gs, GsStored *out, int max);
/* Put stored item STORED (its index; -1: nothing) into mech MECH's SLOT (0
 * weapon 1, 1 weapon 2, 2 pilot); the old one goes to storage. A removed
 * weapon's powered slots give their power back to the mech's reactor.
 * 0, or -1 with err. */
int gs_campaign_equip(GsScript *gs, int mech, int slot, int stored, char *err, size_t cap);
/* Power upgrade WHICH (1 A, 2 B; 0 the weapon itself, when its PowerCost
 * needs cores) of the weapon in mech MECH's SLOT (0, 1; 2: the mech's Health
 * (1) or Move (2)): one core per empty slot, from the mech's reactor first. An upgrade needs its weapon
 * powered (the bot's saves). 0, or -1 with err. */
int gs_campaign_upgrade_slot(GsScript *gs, int mech, int slot, int which, char *err, size_t cap);
/* Take the cores back from that slot (WHICH 0: the weapon and its
 * upgrades) into the mech's reactor. 0, or -1 with err ("not on"). */
int gs_campaign_unpower_slot(GsScript *gs, int mech, int slot, int which, char *err, size_t cap);
/* INSTALL (BACK 0): one squad core into mech MECH's reactor (its free
 * power, SquadData.pawnN.reactor.iNormalPower). BACK 1: one free core back to
 * the squad (UNDO in the same visit). Powering a slot takes the mech's free
 * power first, then squad cores; unpowering gives it back to the mech's
 * reactor. 0, or -1 with err. */
int gs_campaign_install_core(GsScript *gs, int mech, int back, char *err, size_t cap);
/* The page Customize (video 2026-12-24): mech MECH's own name (SquadData.pawnN
 * .name; "" its type's) and its colours (.offset: a squad's ImageOffset, *own
 * its type's; a save without the field has the type's), as the game's saves
 * have them. A new game starts without either. 0, or -1 with no such mech. */
typedef struct {
    char type[48], name[64];
    int color, own;
} GsMechLook;
int gs_campaign_look(GsScript *gs, int mech, GsMechLook *out);
/* Set the name (NULL: as it is; "": the type's) or the colours (-1: as they are). */
int gs_campaign_set_look(GsScript *gs, int mech, const char *name, int color);
/* DONATE: stored item STORED (its index), or (STORED -1) mech MECH's
 * equipped SLOT (0 weapon 1, 1 weapon 2, 2 pilot), for 1 reputation
 * (PROVISIONAL value). 0, or -1 with err. */
int gs_campaign_donate(GsScript *gs, int mech, int slot, int stored, char *err, size_t cap);

/* A new campaign with the game's starting squad SQUAD (getStartingSquad:
 * 0 to 7 the base game's), each mech with its type's starting weapons. */
int gs_campaign_new_game_squad(GsScript *gs, int seed, int squad, char *err, size_t cap);

/* The base game's starting squads for the choice screen. */
typedef struct {
    int index;     /* getStartingSquad's choice */
    char name[48]; /* its text id (Squad_Archive_A, ...) */
    char type[3][48];
} GsSquadChoice;
int gs_campaign_squads(GsScript *gs, GsSquadChoice *out, int max);

int gs_campaign_pay_goals(GsScript *gs, int region, const GsGoal *goals, int n, int power, int *unmatched, char *err,
                          size_t cap);

/* The Random Squad (TipText_BalancedRoll, TipText_ChaosRoll): three mechs of
   pool[0..n) as indexes in out. Balanced: all different, no class twice, at
   most 4 weapons in all; Chaos: any three, one mech can come more than once.
   Every allowed squad is as likely as another (PROVISIONAL). When no squad
   meets the balanced rule: three different mechs. 0, or -1 (n < 1). */
int gs_campaign_roll(GsScript *gs, const char (*pool)[48], int n, int balanced, uint32_t seed, int out[3]);

#endif
