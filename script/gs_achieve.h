/* Achievements.
 *
 * The game's engine grants its achievements; its scripts hold only their
 * texts (Achievements.csv, text_achievements.lua: Ach_<key>_Title,
 * Ach_<key>_Text). Ours: the conditions as those texts state them, checked
 * on the battle states and the campaign's results. A squad's achievements
 * (Ach_Archive_A_1 ...) count only with that squad (Squad_Archive_A ...),
 * as the game's hangar lists them per squad.
 *
 * Headless and pure: no Lua, no files. The platform keeps the text
 * (gs_ach_save / gs_ach_load) beside its settings. Not part of a battle
 * save: a profile's record, as the game's profile.
 */
#ifndef GS_ACHIEVE_H
#define GS_ACHIEVE_H

#include <stddef.h>
#include <stdint.h>

#include "gc_state.h"

/* the achievements this build checks, in the game's list order (index = bit) */
enum {
    GS_ACH_VICTORY_ANY,       /* beat the game */
    GS_ACH_META_BLOCK,        /* block 100 Vek across all games */
    GS_ACH_ISLAND_PERFECT,    /* no objective failed on one island */
    GS_ACH_ISLAND_BUILDING,   /* an island without building damage */
    GS_ACH_ISLAND_MECHS,      /* an island without mech damage */
    GS_ACH_ISLAND_POWER,      /* 10 grid power earned on one island */
    GS_ACH_ISLAND_REP,        /* 9 reputation from missions on one island */
    GS_ACH_PILOT_MAX,         /* a pilot at the maximum level */
    GS_ACH_PILOT_THREE,       /* 3 pilots at the maximum level at once */
    GS_ACH_RANDOM_1,          /* 5 time pods opened in one game */
    GS_ACH_RANDOM_3,          /* grid defense 30 % or more */
    GS_ACH_ARCHIVE_A_1,       /* drown 3 enemies in one battle */
    GS_ACH_ARCHIVE_A_2,       /* a Dash Punch kill 5 or more tiles away */
    GS_ACH_ARCHIVE_A_3,       /* complete the first island */
    GS_ACH_ARCHIVE_B_2,       /* 4 enemies die from enemy fire in one battle */
    GS_ACH_ARCHIVE_B_3,       /* push 3 enemies with one attack */
    GS_ACH_RUST_A_3,          /* no mech or building damage in one battle */
    GS_ACH_RUST_B_1,          /* teleport a unit 4 tiles away */
    GS_ACH_RUST_B_2,          /* end a battle with 12 tiles on fire */
    GS_ACH_RUST_B_3,          /* 5 enemies on fire at once */
    GS_ACH_PINNACLE_A_1,      /* kill an enemy by pulling it into yourself */
    GS_ACH_PINNACLE_A_2,      /* hit 4 enemies with one laser */
    GS_ACH_PINNACLE_A_3,      /* a shield blocks damage 4 times in one battle */
    GS_ACH_PINNACLE_B_1,      /* the Cryo-Launcher 4 times in one battle */
    GS_ACH_PINNACLE_B_2,      /* 3 kills with one Janus Cannon shot */
    GS_ACH_PINNACLE_B_3,      /* fewer than 3 kills in one battle */
    GS_ACH_DETRITUS_A_1,      /* the Electric Whip through 10 tiles */
    GS_ACH_DETRITUS_A_3,      /* block 4 emerging Vek in one turn */
    GS_ACH_DETRITUS_B_1,      /* heal 10 mech health in one battle */
    GS_ACH_DETRITUS_B_2,      /* 4 islands without a mech destroyed at a battle's end */
    GS_ACH_DETRITUS_B_3,      /* 8 damage to a unit with one attack */
    /* added 2026-11-27 (after the seventeenth list) */
    GS_ACH_VICTORY_ISLANDS,   /* beat the game with 2, 3 and 4 islands secured */
    GS_ACH_VICTORY_FOUR,      /* beat the game with 4 different squads */
    GS_ACH_VICTORY_COMPLETE,  /* beat the game with 10 primary squads */
    GS_ACH_META_REPUTATION,   /* spend 50 reputation across all games */
    GS_ACH_META_PERFECT,      /* 10 perfect islands across all games */
    GS_ACH_CHALLENGE_POWER,   /* 3 islands without grid power below 4 */
    GS_ACH_CHALLENGE_PERFECT, /* 3 islands without a failed objective */
    GS_ACH_RANDOM_2,          /* beat the game without spending reputation */
    GS_ACH_CUSTOM_1,          /* beat the game with 3 of the same mech */
    GS_ACH_CUSTOM_2,          /* 3 different mechs of the same class */
    GS_ACH_CUSTOM_3,          /* 3 flying mechs */
    GS_ACH_BOMBER_1,          /* block 30 emerging Vek by the end of island 2 */
    GS_ACH_BOMBER_2,          /* 7 units die in one turn */
    GS_ACH_BOMBER_3,          /* the AP Cannon through a Walking Bomb kills an enemy */
    GS_ACH_SPIDERS_1,         /* 15 Arachnoids made on one island */
    GS_ACH_SPIDERS_2,         /* Area Shift moves 4 units at once */
    GS_ACH_SPIDERS_3,         /* 3 kills with one Ricochet Rocket */
    GS_ACH_MIST_1,            /* heal 12 on one island */
    GS_ACH_MIST_2,            /* Control Shot moves enemies 120 tiles in one game */
    GS_ACH_MIST_3,            /* 4 damage with the Reverse Thrusters */
    GS_ACH_HEAT_2,            /* 3 enemies set on fire by one attack */
    GS_ACH_HEAT_3,            /* 8 damage with one Quick-Fire Rockets shot */
    GS_ACH_CATACLYSM_1,       /* crack 10 tiles in one mission */
    GS_ACH_CATACLYSM_2,       /* 10 enemies into chasms on one island */
    GS_ACH_CATACLYSM_3,       /* destroy 20 mountains in one game */
    GS_ACH_META_UNLOCK,       /* unlock a squad (the first purchase: docs/research/unlocks.md) */
    GS_ACH_DETRITUS_A_2,      /* the first 2 islands in under 30 minutes of play time */
    GS_ACH_RUST_A_1,          /* 2 grid power earned or bought with the grid full, in one game */
    GS_ACH_HEAT_1,            /* 8 mechs boosted in one mission */
    GS_ACH_VICTORY_HARD,      /* beat the game on Hard (Unfair too: CLOSE MODEL) */
    GS_ACH_CHALLENGE_MODS,    /* 3 islands without a powered weapon upgrade */
    GS_ACH_CHALLENGE_PODS,    /* 3 islands without a time pod kept */
    /* added 2026-12-24: from here on the bit is in earned_hi (GS_ACH_HI) */
    GS_ACH_ARCHIVE_B_1,       /* mech armor takes 5 damage away in one battle */
    GS_ACH_RUST_A_2,          /* 12 damage with Electric Smoke in one battle */
    GS_ACH_META_RESCUE,       /* 100,000 civilians saved across all games */
    GS_ACH_PILOT_UNLOCKED,    /* 6 more pilots unlocked */
    GS_ACH_PILOT_FINAL,       /* one pilot in the final battle 3 times, across games */
    GS_ACH_PILOT_FACE,        /* a familiar face: an alien pilot of the Strange Object found */
    GS_ACH_CHALLENGE_NEW,     /* 3 islands without a new pilot or weapon equipped */
    GS_ACH_COUNT
};

/* the game's id of achievement i ("Ach_Archive_A_1"); its texts are id
   "_Title" and id "_Text" */
const char *gs_ach_id(int i);

/* The achievements of one call: a set of bits. The first 63 are bits 0 to 62;
   the later ones only say "one of them" there (GS_ACH_HI) and are in
   GsAch.fresh_hi until the caller takes them (gs_ach_take). */
#define GS_ACH_LOW 63
#define GS_ACH_HI ((uint64_t)1 << 63)
#define GS_ACH_BIT(i) ((i) < GS_ACH_LOW ? (uint64_t)1 << (i) : GS_ACH_HI)

typedef struct {
    uint64_t earned;   /* bit i: achievement i below GS_ACH_LOW (gs_ach_has asks for any) */
    uint32_t earned_hi, fresh_hi; /* bit k: achievement GS_ACH_LOW + k; fresh: not taken yet */
    char squad[24];    /* the squad's key ("Archive_A"; from Squad_Archive_A); "" unknown */
    /* the battle's counts (gs_ach_battle_start clears them) */
    int boosts; /* mechs that got Boost */
    int drowned, enemy_kills, kills, healed, hurt_mech, hurt_bld, shield_blocks, cryo_shots, cracked;
    int turn_seen, turn_deaths; /* the deaths of the turn turn_seen (any team) */
    /* the island's (saved; gs_ach_island_end clears them) */
    int isl_failed, isl_rep, isl_power, isl_hurt_mech, isl_hurt_bld, isl_mech_lost;
    int isl_healed, isl_pits, isl_spiders;
    /* the game's (saved; gs_ach_new_game clears them) */
    int pods, islands_no_loss;
    /* Challenge_New: the pilots and weapons that the game began with (hashes;
       0: no such seat), game_known: they are known; game_new: a new one came */
    int game_known, game_new, kit_pilot[3], kit_weapon[6];
    int game_mods; /* 1: a battle with a powered weapon upgrade */
    int game_islands, game_blocked, game_low_power, game_failed, game_spent, game_moved, game_mountains;
    /* across all games (saved) */
    int blocked_total, spent_total, perfect_total;
    int rescued_total;
    int won_lengths; /* bit n: beaten with n islands secured */
    int won_squads;  /* bit k: beaten with primary squad k */
    /* the victory medals: bit k of medal[n][d]: beaten with the game's squad
       index k, 2 + n islands secured, at difficulty d (0 Easy .. 3 Unfair) */
    int medal[3][4];
    /* the squads bought (saved): bit k = getStartingSquad index k (0 Rift
       Walkers .. 7, 8 and 9 Random and Custom, 10 the Secret Squad, 11 to 15
       the Advanced Edition's); gs_ach_init: Rift Walkers only */
    int squads;
    /* the profile's unlocked_island (saved): the islands 0 to it can be chosen.
       A new profile 0; a record from before this field: all (3) */
    int unlocked_island;
    int opening; /* the profile's opening (saved): 1 the scene before the first game has run; old record: 1 */
    int tips[2]; /* the first-time tips seen (saved; gs_tips.h, GS_TIP_WORD bits each): the profile's "tutorials" */
    int tips_hide; /* the profile's hide_tutorials (saved): 1 no tip at all */
} GsAch;

/* 1: achievement i is earned. */
int gs_ach_has(const GsAch *a, int i);
/* The next achievement of a call's result GOT (its bit is cleared), -1: none. */
int gs_ach_take(GsAch *a, uint64_t *got);

#define GS_ACH_SQUADS 16 /* the game's squad indexes 0 to 15 */
/* A squad's price in coins (getStartingSquad index; the game's squad screen,
   docs/research/unlocks.md: page 1 2, 2, 3, 3, 3; page 2 3, 4, the AE
   squads 4 each, the Secret Squad 25); -1 unknown. */
int gs_ach_squad_price(int index);
/* The coins in hand: 1 per earned achievement, less the prices of the
   bought squads. */
int gs_ach_coins(const GsAch *a);
/* Buy squad index: 0 bought (its bit set; the first purchase earns
   Global_Meta_Unlock: *got), -1 not enough coins or bought already. */
int gs_ach_buy_squad(GsAch *a, int index, uint64_t *got);

void gs_ach_init(GsAch *a);

/* The player is on the island choice with SECURED islands in this timeline:
   the island that this unlocks (1 to 3; the record has it now), 0: none. The
   game's: N islands completed unlock island N, for later games too (VM
   2026-12-24, a new profile: two secured, unlocked_island 0 -> 2). */
int gs_ach_unlock_island(GsAch *a, int secured);

/* The game's index of a squad (its text id Squad_X or key X), -1 unknown. */
int gs_ach_squad_index(const char *squad);

/* The squad (its text id Squad_X or its key X). */
void gs_ach_set_squad(GsAch *a, const char *squad);

/* A new campaign starts. */
void gs_ach_new_game(GsAch *a);

/* A battle starts. */
void gs_ach_battle_start(GsAch *a);

/* One action from before to after: actor_team the acting unit's team
   (GC_TEAM_PLAYER or GC_TEAM_ENEMY; 0 not a unit: the environment, fire),
   weapon its weapon ("" none). Returns the bits newly earned. */
uint64_t gs_ach_action(GsAch *a, const GcState *before, const GcState *after, int actor_team, const char *weapon);

/* A player attack: shooter's unit id, its weapon, the effect's row count
   (gs_ach_action and the weapon's own achievements). */
uint64_t gs_ach_attack(GsAch *a, const GcState *before, const GcState *after, int32_t shooter, const char *weapon,
                       int nrows);

/* The emerge step of an enemy turn: n spawns blocked by a unit. */
uint64_t gs_ach_blocked(GsAch *a, int n);

/* The battle ends (won: the mission is not lost), with its last state. */
uint64_t gs_ach_battle_end(GsAch *a, const GcState *end, int won);

/* A campaign battle is paid: reputation and grid power earned from its
   objectives, failed: an objective not met, pod: a time pod collected. */
uint64_t gs_ach_region_end(GsAch *a, int rep, int power, int failed, int pod);

/* A Corporate Island ends secured (n: not used; the module counts them). */
uint64_t gs_ach_island_end(GsAch *a, int n);
/* The timeline's play time in seconds, after gs_ach_island_end. */
uint64_t gs_ach_play_time(GsAch *a, long secs);
/* A battle starts with these powered weapons of a mech (ids; an upgraded one
   ends with _A, _B or _AB). */
void gs_ach_weapon(GsAch *a, const char *weapon);
/* The grid power over the maximum that this game has earned or bought
   (GameData.overflow). */
uint64_t gs_ach_overflow(GsAch *a, int percent); /* GameData.overflow */

/* The pilots' levels at a battle start (n of them; the game's maximum: 2). */
uint64_t gs_ach_pilots(GsAch *a, const int *level, int n);

/* The final battle is won at difficulty (0 Easy .. 3 Unfair); the mechs'
   types, classes ("Prime" ...) and flying (1) (NULL: not known). */
uint64_t gs_ach_victory(GsAch *a, int difficulty, const char *const type[3], const char *const cls[3], const int flying[3]);
/* The squad's (its text id Squad_X or key X) victory medal for 2 + n islands:
   0 none, else 1 + the best difficulty (the frame of the game's
   victory_N.png; the bot's profile: 7 of 7 records with the squad screen). */
int gs_ach_medal(const GsAch *a, const char *squad, int n);

/* Civilians saved in a battle (its part of the score). */
uint64_t gs_ach_rescue(GsAch *a, int people);
/* The number of pilots unlocked beside the first one. */
uint64_t gs_ach_unlocked(GsAch *a, int pilots);
/* The final battles that one pilot has fought (the largest of the squad). */
uint64_t gs_ach_final(GsAch *a, int times);
/* An alien pilot came from a strange pod. */
uint64_t gs_ach_face(GsAch *a);
/* A battle starts with these pilots and weapons (ids; "" none; an AI pilot
   is no new pilot). The first call of a game takes them as the beginning's. */
void gs_ach_kit(GsAch *a, const char *const pilot[3], const char *const weapon[6]);

/* Reputation spent (the shop). */
uint64_t gs_ach_spend(GsAch *a, int rep);

/* The grid defense now (percent). */
uint64_t gs_ach_defense(GsAch *a, int percent);

/* The record as text ("Ach_X 1" lines and the saved counts as "key N");
   returns the length, -1 when cap is too small. gs_ach_load reads it back
   (unknown lines are skipped). */
int gs_ach_save(const GsAch *a, char *out, size_t cap);
void gs_ach_load(GsAch *a, const char *text);

#endif
