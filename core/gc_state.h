/* gridcore core: game state model (Phase 1, step 1).
 *
 * Pure C11. No heap, no file I/O, no global mutable state. Fixed capacity.
 * The fields mirror what the recorder measures in the real game
 *; this file holds no game rules.
 */
#ifndef GC_STATE_H
#define GC_STATE_H

#include <stddef.h>
#include <stdint.h>

#define GC_BOARD_MAX 8   /* recorded boards are 8 x 8 */
#define GC_PAWN_MAX 64
#define GC_SPAWN_MAX 8 /* marked spawn tiles at a time (MaxEnemy is 6 or less in the scripts) */
#define GC_TELE_MAX 4 /* 2 pairs in Mission_Teleporter */
#define GC_TYPE_LEN 32   /* pawn type id incl. terminator, e.g. "PunchMech" */
#define GC_EXTRA_MAX 3   /* extra tiles of a multi-tile pawn (type field ExtraSpaces) */

/* Tile flags: same bits as the recorder (tools/recorder/recorder.lua). */
enum {
    GC_TILE_FIRE = 1 << 0,
    GC_TILE_SMOKE = 1 << 1,
    GC_TILE_ACID = 1 << 2,
    GC_TILE_FROZEN = 1 << 3,
    GC_TILE_CRACKED = 1 << 4,
    GC_TILE_POD = 1 << 5,
    GC_TILE_BUILDING = 1 << 6,
    GC_TILE_ITEM = 1 << 7,
    GC_TILE_SPAWNING = 1 << 8, /* Board:IsSpawning: a Vek emerges here (recorder v22) */
    /* Board:IsShield (recorder v52): a shielded tile (building shield domes).
     * The core does not model shields yet: gc_state_diff leaves it out. */
    GC_TILE_SHIELD = 1 << 9,
    /* SO: the Strange Object under a mountain or
     * ice tile. Ours: the recorder has no bit for them. */
    GC_TILE_SECRET = 1 << 10,
};

/* GcState.secret: the battle's Strange Object */
enum {
    GC_SECRET_NONE = 0,
    GC_SECRET_OBJECT = 1, /* on the board (GC_TILE_SECRET), not used */
    GC_SECRET_USED = 2,   /* a mech was on it: the strange pod comes at the end of the player turn */
    GC_SECRET_POD = 3,    /* the strange pod came down (GC_TILE_POD) */
};

/* Pawn flags: same bits as the recorder. */
enum {
    GC_PAWN_SHIELD = 1 << 0,
    GC_PAWN_FROZEN = 1 << 1,
    GC_PAWN_FIRE = 1 << 2,
    GC_PAWN_ACID = 1 << 3,
    GC_PAWN_DEAD = 1 << 4,
    GC_PAWN_ACTIVE = 1 << 5,
    GC_PAWN_MECH = 1 << 6,
    GC_PAWN_FLYING = 1 << 7,
    /* Pawn type properties (from the type's Lua table, not from the board):
     * NonGrid = true. Not a recorder flag bit; fixtures set it from the
     * recorder 'types' event or an explicit --pawn-flag. */
    GC_PAWN_NONGRID = 1 << 8,
    /* The pawn's type can be in water: Massive = true in the recorder 'types'
     * event, else (older logs) its recorded path profile has bit 2 (mechs,
     * FireflyBoss, Dam_Pawn). Set by the fixture tool. */
    GC_PAWN_MASSIVE = 1 << 9,
    /* The pawn's type has Leader = LEADER_HEALTH (1): a psion that gives the
     * other pawns of its team +1 health. */
    GC_PAWN_LEADER_HEALTH = 1 << 10,
    /* Leader = LEADER_EXPLODE (6): a psion that makes the other pawns of its
     * team explode when they die (1 damage to the adjacent tiles). */
    GC_PAWN_LEADER_EXPLODE = 1 << 11,
    /* Corpse = true: the pawn stays on the board at 0 health (Dam_Pawn). */
    GC_PAWN_CORPSE = 1 << 12,
    /* Pushable = false: pushes do not move the pawn. */
    GC_PAWN_UNPUSHABLE = 1 << 13,
    /* Jumper = true: the pawn leaps; its path does not matter (M10, Leaper1). */
    GC_PAWN_JUMPER = 1 << 14,
    /* Leader = LEADER_ARMOR (5): a psion that reduces weapon damage to the
     * other pawns of its team by 1 (P3, Jelly_Armor1). */
    GC_PAWN_LEADER_ARMOR = 1 << 15,
    /* Burrows = true: a hit that leaves the pawn alive takes it off the board
     * (B1, G1: Burrower1 and Burrower2, 84 of 85 hits in logs 0052 to 0087). */
    GC_PAWN_BURROWS = 1 << 16,
    /* The mech's pilot has the skill Shifty ("Sidestep"): it stays active after
     * its attack, and its next move ends its turn (G3, rule T2). Set by the
     * tools from the pilot (recorder 'economy' event). */
    GC_PAWN_SIDESTEP = 1 << 17,
    /* Core only (the game does not show it): the pawn attacked in this turn
     * and is still active (GC_PAWN_SIDESTEP). Tests that compare with recorded
     * states ignore it (GC_PAWN_CORE_ONLY). */
    GC_PAWN_ATTACKED = 1 << 18,
    /* Core only: the pawn has a queued attack (the game shows only the marked
     * tiles). */
    GC_PAWN_QUEUED = 1 << 19,
    /* Neutral = true: the pawn does not become active at its team's turn
     * start (T4). Mission Lua can change it per pawn (SetNeutral); the core
     * sees only the type value. */
    GC_PAWN_NEUTRAL = 1 << 20,
    /* The squad has the powered passive Passive_FlameImmune: the mech does not
     * catch fire (G3, rule T8). Set by the tools from the recorder 'economy'
     * event. */
    GC_PAWN_FIRE_IMMUNE = 1 << 21,
    /* Armor = true in the type's Lua table (JudoMech, WallMech), or the pilot
     * skill Armored: weapon damage to the pawn is 1 less (G3, rule P4). Set
     * by the tools from the game's scripts. */
    GC_PAWN_ARMOR = 1 << 22,
    /* The pawn's type has Leader = LEADER_REGEN (4): the regeneration psion
     * (Jelly_Regen1, rule T12). */
    GC_PAWN_LEADER_REGEN = 1 << 23,
    /* The mech's pilot has the skill Road_Runner (Pilot_Hotshot): path
     * profile 20 = 16 + PATH_ROADRUNNER 4 (reach lists, logs 0101 and 0102:
     * 897 of 897 Hotshot lists with a position; rule M14). */
    GC_PAWN_ROADRUNNER = 1 << 24,
    /* A neutral pawn that still becomes active when the enemy turn starts
     * (rule T4b: logs 0119 to 0128, 73 of 73 enemy turn starts for the types
     * the tools mark). Set by the tools from a measured type list. */
    GC_PAWN_ENEMY_ACTIVE = 1 << 25,
    /* Core only: last_target holds the pawn's last queued target (the save's
     * targetHistory; G5 result 12, docs/research/g5-enemy-choice.md). */
    GC_PAWN_HISTORY = 1 << 26,
    /* The squad has the powered passive Passive_Leech: a mech whose attack
     * kills an enemy heals 1 up to its max health (rule L1, M1: log 0601,
     * damaged attackers: a kill +1 6 of 6, no kill +0 12 of 12; two kills in
     * one attack not seen). Set by the tools from the recorder 'economy' event. */
    GC_PAWN_LEECH = 1 << 27,
    /* M1: Pawn:SetPowered(false) (mission scripts: Mission_Tanks, Satellite
     * rockets, the factory mission): the pawn does not become active at its
     * team's turn start (T4). Evidence: log 0601 Mission_Tanks, the tanks
     * are never active in player turns 1 and 2 and active from turn 3, when
     * the script powers them (also SetNeutral(false) there). Core only. */
    GC_PAWN_UNPOWERED = 1 << 28,
    /* The squad has the powered passive Passive_FireBoost: a mech that moves
     * onto a burning tile puts the tile out and does not catch fire (rule M4,
     * log 0601 runs 043, 044, 045, 067, 068, 096: 6 of 6; base squads without
     * it: the fire stays, 14 of 14). Set by the tools from the recorder
     * 'economy' event, as GC_PAWN_LEECH. */
    GC_PAWN_FIRE_ABSORB = 1 << 29,
    /* The squad has the powered passive Passive_ForceAmp: a Vek takes 1 more
     * damage from a bump (rule D16, log 0601 runs 080, 081, 083, 084, 085: 5
     * bumps, game = ours + 1). Set on the mechs by the tools, as
     * GC_PAWN_LEECH; core looks for any live pawn with it. */
    GC_PAWN_FORCE_AMP = 1 << 30,
};
/* Core only: the pawn appeared (gc_spawn) after its team's last turn start;
 * cleared at each turn start. A health psion that appears gives the others +1
 * (P3), not these (log 0601 runs 022, 023, 057, 086: the Vek of the same spawn
 * batch kept their health). */
#define GC_PAWN_NEW (1u << 31)
#define GC_WEB_IMMUNE (-1)
#define GC_PAWN_CORE_ONLY (GC_PAWN_ATTACKED | GC_PAWN_QUEUED | GC_PAWN_HISTORY | GC_PAWN_UNPOWERED | GC_PAWN_NEW)

/* Team values of the engine (TEAM_PLAYER, TEAM_ENEMY; recorder states). */
enum {
    GC_TEAM_PLAYER = 1,
    GC_TEAM_ENEMY = 6,
};

typedef struct {
    int8_t x, y;
} GcPoint;

typedef struct {
    int8_t terrain; /* engine terrain value (TERRAIN_* constants); -1 unknown */
    int8_t health;  /* buildings and mountains; 0 otherwise */
    uint16_t flags; /* GC_TILE_* */
} GcTile;

typedef struct {
    int32_t id;
    char type[GC_TYPE_LEN];
    GcPoint pos; /* (-1, -1) when not on the board (before deployment) */
    int16_t health;
    int8_t team;
    uint32_t flags; /* GC_PAWN_* (32 bits since G1: GC_PAWN_BURROWS) */
    int16_t max_health; /* 0 = not known (state text 'maxhp'; the type's Health for non-mechs) */
    int8_t extra_count;             /* tiles it also covers, as offsets from pos */
    GcPoint extra[GC_EXTRA_MAX];    /* (type field ExtraSpaces, e.g. Train_Pawn (0, 1)) */
    /* G7 step 6a, core only: with GC_PAWN_QUEUED, the queued target as an
     * offset from the pawn's tile when it queued; with GC_PAWN_HISTORY, that
     * target as a tile (the enemy choice's start-tile rule). */
    GcPoint queue_dir;
    GcPoint last_target;
    /* M1, core only: with GC_PAWN_QUEUED, when it queued (GcState.queue_next);
     * queued attacks run in this order (log 0601: 157 of 157 enemy phases) */
    int16_t queue_seq;
    int8_t queue_skill; /* with GC_PAWN_QUEUED: the weapon that queued, its place in the type's SkillList from 0 (BotBoss: 1 is its self repair) */
    /* M1 P1c, core only (state text 'psionfree ID'): 1 when the pawn appeared
     * off a spawn mark (a weapon made it: Blob, Spiderling, egg, wall) while
     * a health psion of its team lived. It never got the psion's +1 and does
     * not lose 1 when the psion dies (corpus: 11 of 11 such spawns kept the
     * type's health; 4 Blobs at 1 health lived on after the psion's death,
     * logs 0707 runs 032, 033, 035, 036). */
    int8_t psion_free;
    /* tester K6 (2026-11-19), state text 'web ID BY X Y': the pawn is webbed by
     * pawn web_by1 - 1 (0: not webbed), which stood on web_from when it webbed
     * (a "hold" grapple: ScorpionAtk1, SpiderAtk1). gc_webbed says whether
     * the web holds. */
    int32_t web_by1; /* GC_WEB_IMMUNE: no web holds it (not written in the text; the session sets it) */
    GcPoint web_from;
    /* The Advanced Edition's Boost ("+1 Damage to next weapon effect",
     * ae_text.lua 'boosted'; the engine applies it, the scripts only read
     * Pawn:IsBoosted), state text 'boost ID': a mech with Passive_FireBoost
     * ("Standing on Fire removes Fire and gives the Mech Boost") gets it from
     * fire on its tile (M4, M4b); its next attack's damage rows get +1, then
     * it goes (gc_mech_attack). The recorder logs it from v55 (pawn flag
     * 256). CLOSE MODEL (held-out logs 0723 to 0725: the Flame squad's
     * attacks did 1 more than their rows; which rows get the +1 and whether
     * it ends with the turn: not measured). */
    int8_t boosted;
    /* N1: Vek Mites (Pawn:SetInfected, the bonus objective BONUS_SELFDAMAGE):
     * a mark on a mech. The game's text (Status_infected_Text): "Damage, fire,
     * A.C.I.D., freezing, or repairing will remove them." State text 'mites ID'. */
    int8_t mites;
    /* A10: no A.C.I.D. on it (the pilot skill Thick Skin). State text 'noacid ID'. */
    int8_t no_acid;
    /* T12c: repairs 1 health at each End Turn (the pilot skill Technician). State text 'repairs ID'. */
    int8_t repairs;
    /* PL1: the pilot ability Arrogant_Boost: boosted while at full health,
     * never when hurt (gc_arrogance keeps `boosted` so). State text 'arrogant ID'. */
    int8_t arrogant;
    /* H4: a wreck of a flying mech: it flies again when a healing row revives it. State text 'wreck_flies ID'. */
    int8_t hit_dead; /* D15b, inside one effect: the hit itself killed this unit (not a bump); it does not block a push */
    int16_t hit_at;  /* D15c, inside one effect: the time of that hit on st->fx_at's clock (1/100 s) */
    int8_t wreck_flies;
    /* PN1 to PN3: what the type does with the new psions' bonus (its Lua table:
       Leader, Minor): GC_PSION_*. A type property, not compared. State text
       'psion ID N'. */
    int8_t psion;
} GcPawn;

enum { GC_PSION_FIRE = 1, GC_PSION_SPIDER = 2, GC_PSION_BOOST = 3,
       GC_PSION_MINOR = -1 /* Minor = true (egg, Spiderling, blob) or a robot: no bonus for it (lab, corpus 2026-12-23) */,
       GC_PSION_INERT = -2 /* minor, no weapon, no movement (BonusDebris): never active (T4e: 1638 of 1638 recorded states) */ };
#define GC_IS_MINOR(p) ((p)->psion < 0)

/* xoshiro128** state. The engine RNG is not visible (Phase 0), so this RNG is
 * ours; it is part of the state so that runs are deterministic. */
typedef struct {
    uint32_t s[4];
} GcRng;

/* GcState.squad: the squad's powered passives with a rule in core */
enum {
    GC_SQ_AUTO_SHIELD = 1 << 0, /* PV1 Passive_AutoShields */
    GC_SQ_CRIT_SHIELD = 1 << 1, /* PV2 Passive_CritDefense */
    GC_SQ_NO_BLOCK_HIT = 1 << 2, /* PV3 Passive_Burrows (Stabilizers) */
    GC_SQ_HEAL_SMOKE = 1 << 3,  /* PV4 Passive_HealingSmoke */
    GC_SQ_PSIONS = 1 << 5,      /* PV5 Passive_Psions */
    GC_SQ_TURN_SHIELD = 1 << 6, /* PV6 Passive_PlayerTurnShield */
};

typedef struct {
    int8_t width, height;
    int16_t turn;
    int8_t team;
    int16_t power;
    GcTile tiles[GC_BOARD_MAX * GC_BOARD_MAX]; /* row-major, index y * width + x */
    int16_t pawn_count;
    GcPawn pawns[GC_PAWN_MAX]; /* sorted by id */
    GcRng rng;
    /* what the item tiles (GC_TILE_ITEM) do: the mission's MineType, set by
     * the script layer (gs_mission_item_kind); not in the state text and not
     * compared. GC_ITEM_UNKNOWN: no item rule (as before 2026-11-11). */
    int8_t item_kind;
    int16_t queue_next; /* M1: the next GcPawn.queue_seq (core only, not compared) */
    /* M1, G1: the grid defense in percent: each hit on a building is resisted
     * with this chance (the state's generator). 0 in replays (they mark the
     * resisted rows); play mode sets it (log 0601: 14 of 91 hits, 15.4 %; the
     * game shows 15 % without upgrades). Not in the state text. */
    int8_t grid_defense;
    /* G1: the part of grid_defense that power past a full grid gave, in
     * percent (GameData.overflow; gc_overflow_add). Not in the state text. */
    int8_t overflow;
    /* the highest unit number given so far (gc_pawn_add), also of units that
     * are gone: a new unit never gets a dead one's number (gc_pawn_next_id).
     * Not in the state text and not compared. */
    int32_t last_id;
    int8_t secret; /* GC_SECRET_*; not in the state text (the session's "secret" line) */
    /* M1: tiles of mission structures (bit y * GC_BOARD_MAX + x; replay header
     * 'structure X Y NAME', state text 'structure X Y'): a destroyed structure
     * stays terrain 1 with its building flag (log 0601: 11 of 11), an
     * ordinary building becomes rubble (45 of 46). Not compared. */
    uint64_t structures;
    /* Z10: tiles whose ground a freeze row turned to snow, until fire (lab
     * probe 2026-12-22: road, acid, cracks, rubble; damage leaves it). A look
     * only, no rule reads it; same bits as structures, state text 'snow X Y'.
     * The recorded states do not carry it: not compared by gc_state_diff. */
    uint64_t snow;
    /* L1 (corpus 2026-12-22): lava tiles (TERRAIN_LAVA, 14). GetTerrain reads
     * them as water (3), so the recorded states cannot tell them apart; same
     * bits as structures, state text 'lava X Y'. From the map ("lava") and the
     * rows with iTerrain 14. Rules: gc_is_lava. Not compared by gc_state_diff. */
    uint64_t lava;
    /* I4: repair platforms that are used up (a picture on the ground, no rule);
     * same bits as structures, state text 'spent X Y'. Not compared by gc_state_diff. */
    uint64_t spent;
    /* TP (Mission_Teleporter, Board:AddTeleport): teleport pads, pad i and pad
     * i ^ 1 are a pair (0 and 1 the first color). Rules: gc_warp (gc_effect.c).
     * State text 'tele X Y X2 Y2' for each pair. The recorded states do not
     * carry them: not compared by gc_state_diff. */
    GcPoint tele[GC_TELE_MAX];
    int8_t tele_count;
    /* the warps of the last move or effect (for the picture; not saved) */
    struct {
        int32_t id;
        GcPoint from, to;
    } warp[GC_TELE_MAX];
    int16_t fx_at; /* D15c, inside one effect: a clock in 1/100 s; 20 more for each gap that is not known or long */
    int8_t nwarp;
    /* the buildings that the grid defense saved in the last action (as nwarp: a
       log for the screen, not part of a save) */
    GcPoint resist[8];
    int8_t nresist;
    int8_t leeched; /* the health that the last attack's kills gave to its mech (L1), for the screen */
    int32_t last_attacker; /* L1g: 1 + the id of the mech whose attack was the last input, else 0 (not part of a save) */
    /* M1: the Vek waiting under the marked spawn tiles (play mode; the
     * recorded states do not carry them, so gc_state_diff leaves them out).
     * The tile has GC_TILE_SPAWNING while its entry is here. */
    /* M1, core only (not saved, not compared): the pawns that died in the
     * effects since the script layer last set death_count to 0, with the
     * tile they died on (a pushed pawn dies where it lands, D7). The script
     * layer runs their types' death effects (AcidVat, BlobBoss). */
    /* P2b: 1 while the rows of a death explosion run (the caller sets it): no
       weapon damage, so armor and acid do not change it. Not saved. */
    int8_t blast;
    /* L1d, core only (not saved): the pawns the health psion's death took
       below 1 (P1) since gc_mech_attack set it to 0: not the attacker's kills */
    int8_t psion_kills;
    /* V1, core only (set by the script layer from the squad's powered
       weapons, gs_squad_enemy_ff; not saved): Passive_FriendlyFire, "Enemies
       do +1 Damage against other enemies" (_A, _B: +1 each). An enemy's queued
       attack (gc_queued_attack) does this much more weapon damage to a pawn
       of the enemy team. Corpus, 144 battles with the base passive: 22 of 22
       health misses on a Vek hit by a Vek were 1 (2026-12-18). */
    int8_t enemy_ff;
    int8_t enemy_ff_now; /* core only: in gc_queued_attack of an enemy */
    int8_t env_now;      /* core only: in gc_mission_effect (the grid defense resists only its ice, G2) */
    /* V2, core only (set by the script layer, gs_squad_passive; not saved):
       Passive_Electric (Storm Generator), "All Smoke deals damage to enemy
       units every turn" (_A: +1). gc_storm: each live enemy on a smoke tile
       takes this much at End Turn, after the fire and before the regeneration. Corpus, 97 battles with the base
       passive: 29 of 29 health misses of a Vek on smoke at End Turn or at the
       late burn were 1 (2026-12-18). */
    int8_t smoke_damage;
    /* L1e, core only (set by the script layer; not saved): the Leech heal per
       kill, 1, or 2 with Passive_Leech_A ("Increase healing to 2", Heal = 2
       in weapons_passive.lua); 0 counts as 1 */
    int8_t leech_heal;
    /* PV1 to PV7 (VM lab 2026-12-22, docs/research/rules.md), core only (set
       by the script layer, gs_squad_rules; not saved): the squad's other
       powered passives (GC_SQ_*), and the Void Shocker's damage to an enemy
       whose queued attack hurt no unit and no building (0: off, or the
       attacker's type is VoidShockImmune) */
    uint16_t squad;
    int8_t void_shock;
    /* core only, the battle's counts for two achievements (not saved, not
       compared): the weapon damage that the mechs' own armor took away
       (Archive_B_1), the Electric Smoke's damage to the enemies (Rust_A_2) */
    int16_t armor_took, smoke_hurt;
    int8_t turn_ended; /* core only: from gc_end_player_turn to the next gc_start_turn (PV6) */
    int8_t death_count;
    struct {
        int32_t id;
        char type[GC_TYPE_LEN];
        GcPoint pos;
        int8_t psion; /* 1: a Smoldering Psion served it (PN1), 2: an Arachnid Psion (PN2) */
    } deaths[8];
    /* presentation only (not saved, not compared): the deaths of the last
       action as the script layer's death step found them (gs_death_effects
       empties deaths[]; the animation then put deaths on the start tile,
       tester 2026-12-19) */
    int8_t shown_count;
    struct {
        int32_t id;
        GcPoint pos;
        int8_t blast; /* it exploded: Explodes = true, or a Blast Psion served it (P2) */
    } shown[8];
    /* presentation only (not saved, not compared): the repairs by smoke (PV4)
       and the Void Shocker's hits (PV7), the rounds of explosions
       (gs_death_blast). The numbers only count up (they wrap): the new ones of
       an action are the difference of two states */
    uint8_t mend_n, shock_n, blast_n;
    struct {
        int32_t id;
        int8_t gain;   /* the health it got */
        uint32_t lost; /* the flags that went: GC_PAWN_FIRE, GC_PAWN_ACID */
    } mend[4];         /* number k is at k % 4 */
    int32_t shocked;   /* the last one */
    int8_t spawn_count;
    struct {
        GcPoint pos;
        int32_t id;               /* the pawn id it will have */
        char type[GC_TYPE_LEN];
        /* core only, within one enemy turn: a pawn on the tile took the
           blocked Vek's hit (T10), so it does not emerge even when that pawn
           died of it (T10c) */
        int8_t blocked;
    } spawns[GC_SPAWN_MAX];
} GcState;

enum { GC_ITEM_UNKNOWN = 0, GC_ITEM_DEATH = 1, GC_ITEM_FREEZE = 2, GC_ITEM_REPAIR = 3 /* I4: Item_Repair_Mine */ };

/* Clear the state and set the board size (1..GC_BOARD_MAX). Returns 0 on success. */
int gc_state_init(GcState *st, int width, int height, uint32_t seed);

int gc_in_board(const GcState *st, GcPoint p);
GcTile *gc_tile(GcState *st, GcPoint p);             /* NULL when outside the board */
const GcTile *gc_tile_c(const GcState *st, GcPoint p);

GcPawn *gc_pawn_find(GcState *st, int32_t id);       /* NULL when not found */
/* the health that the mechs miss now, wrecks included: the count of
   BONUS_MECHS (Board:GetMechDamage). A repair lowers it; a shield, ice and hits
   on a wreck change nothing (lab probe mechdmg 2026-12-25: 14 of 14 steps) */
int gc_mech_damage(const GcState *st);
GcPawn *gc_pawn_at(GcState *st, GcPoint p);          /* first pawn on the tile (extra tiles included), or NULL */
/* 1 when pawn covers tile p (its own tile or one of its extra tiles). */
int gc_pawn_covers(const GcPawn *pawn, GcPoint p);
/* Add a pawn (kept sorted by id). Returns NULL when full or the id exists. */
GcPawn *gc_pawn_add(GcState *st, const GcPawn *pawn);
/* PV5: 1 when psion's bonuses count for pawn p: its own team, and the mechs
   with the squad passive Psionic Receiver. */
int gc_psion_serves(const GcState *st, const GcPawn *psion, const GcPawn *p);
/* PN1 to PN3: 1 when a live psion of KIND (GC_PSION_*) serves pawn P. */
int gc_psion_bonus(const GcState *st, int kind, const GcPawn *p);
/* p's health limit: its max, and 1 more while a health psion serves it */
int gc_health_cap(const GcState *st, const GcPawn *p);
/* P1d: 1 when a live health psion other than pawn EXCEPT serves P */
int gc_health_psion_for(const GcState *st, const GcPawn *p, int32_t except);
/* PL1: sets `boosted` of each pawn with `arrogant` from its health; after each change of health */
void gc_arrogance(GcState *st);
/* 1 when a live health psion (GC_PAWN_LEADER_HEALTH) of team other than pawn id is on the board. */
int gc_health_psion(const GcState *st, int team, int32_t except);
int gc_tele_pad(const GcState *st, GcPoint p); /* the index of the pad on p, -1 for none */
int gc_tele_add(GcState *st, GcPoint a, GcPoint b); /* a pair of pads; -1: not on the board, taken or full */
int gc_is_lava(const GcState *st, GcPoint p); /* 1 for a lava tile that is not frozen over */
void gc_set_lava(GcState *st, GcPoint p, int on);
int gc_pawn_remove(GcState *st, int32_t id);         /* 0 on success */

/* 1 when both states are equal in every saved field (RNG included). */
int gc_state_equal(const GcState *a, const GcState *b);

/* Compare expected and actual state, ignoring the RNG. Writes the first
 * difference as one line into buf (for differential tests), for example
 * "pawn 101 health: expected 1, actual 3". Returns 0 when equal, 1 otherwise. */
/* G1: the extra grid defense (percent) after N more points of power past a
 * full grid: 2 a point while it is under 10, then 1, at most 25 (8579 End
 * Turn saves and a lab run, 2026-12-24: 15 17 19 21 23 25 26 ... 40 %). */
#define GC_OVERFLOW_MAX 25
int gc_overflow_add(int have, int points);

int gc_state_diff(const GcState *expected, const GcState *actual, char *buf, size_t cap);

/* The number for a new unit: above every unit's, planned spawn's and dead
 * unit's number of this battle; FIRST at least. */
int32_t gc_pawn_next_id(const GcState *st, int32_t first);
void gc_rng_seed(GcRng *rng, uint32_t seed);
uint32_t gc_rng_next(GcRng *rng);
/* Uniform integer in [0, n), n > 0, without modulo bias. */
uint32_t gc_rng_below(GcRng *rng, uint32_t n);

/* ---- text format (saves and test fixtures; docs/research/state-format.md) ---- */

/* Write the state as text into buf (always terminated when cap > 0).
 * Returns the length the full text needs, like snprintf. */
size_t gc_state_write(const GcState *st, char *buf, size_t cap);

typedef struct {
    int line;      /* 1-based line of the error, 0 when none */
    char msg[64];
} GcParseError;

/* Read one state from text (len bytes, need not be terminated).
 * Returns the number of bytes used (up to and including the "end" line),
 * or 0 on error (err filled). */
size_t gc_state_read(GcState *st, const char *text, size_t len, GcParseError *err);

#endif
