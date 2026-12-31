/* gridcore script layer: engine functions that the game's scripts call.
 *
 * Each function names its evidence. Behaviour not yet measured is left out
 * (a logging stub, or an error that names the missing measurement).
 */
#ifndef GS_ENGINE_H
#define GS_ENGINE_H

#include <stddef.h>

#include "gc_state.h"

typedef struct GsScript GsScript;

/* Values of the engine's settings queries (gs_engine.c). */
typedef struct {
    int screen_w, screen_h; /* ScreenSizeX/Y */
    int is_release;         /* IsRelease */
    int difficulty;         /* GetDifficulty (DIFF_* constant) */
    int large_font;         /* IsLargeFont */
    int gamepad;            /* IsGamepad */
    int board_scale;        /* GetBoardScale */
    int default_scale;      /* GetDefaultScale */
    int content;            /* the Advanced Content switches (GS_CONTENT_*) */
} GsEngineConfig;

/* The values measured in the real game (recorder probe, run 10). */
extern const GsEngineConfig gs_engine_measured;

/* GetDifficulty's value (DIFF_EASY 0 .. DIFF_UNFAIR 3; other values are
   ignored). A new campaign stores it in GameData.difficulty; a loaded
   campaign sets it from there. */
void gs_set_difficulty(GsScript *gs, int difficulty);
/* Game:IsIslandUnlocked: the islands 0 to n (the profile's unlocked_island).
   Not called: all of them. Before gs_campaign_new_game*: its enemy lists ask. */
void gs_set_unlocked_island(GsScript *gs, int n);
int gs_difficulty(const GsScript *gs);

/* The Advanced Content switches of a campaign (the game's saves: GameData
   new_enemies, new_missions, new_equip, new_abilities, 0 or 1): what
   IsNewEnemies, IsNewMissions and IsNewEquipment answer. new_abilities (the
   pilots' new skills) has no script function: the engine's own pilot roll.
   Kept in the campaign as the difficulty is. */
enum { GS_CONTENT_ENEMIES = 1, GS_CONTENT_MISSIONS = 2, GS_CONTENT_EQUIP = 4, GS_CONTENT_ABILITIES = 8, GS_CONTENT_ALL = 15 };
void gs_set_content(GsScript *gs, int content);
int gs_content(const GsScript *gs);

/* The squad's powered weapons (ids, upgrade suffix included), for
 * IsPassiveSkill; NULL removes them. */
void gs_set_squad(GsScript *gs, const char *const *weapons, int n);
/* Vek Hormones (Passive_FriendlyFire): the bonus damage of an enemy's attack
   on an enemy from the squad's powered weapons (gs_set_squad): 1, +1 for _A,
   +1 for _B; 0 without it (GcState.enemy_ff). */
int gs_squad_enemy_ff(GsScript *gs);
/* the state's fields for the squad's powered passives (GcState.squad,
   void_shock, enemy_ff, smoke_damage, leech_heal), from gs_set_squad */
void gs_squad_rules(GsScript *gs, GcState *st);
/* The pilots' level skills by their numbers in the save (measured in the VM
   2026-12-23, the pilots' tips and the game's own texts, Pilot_<Name>Desc). The
   global gc_skills[id][number] = true holds those that a mech's pilot has
   (gc_battle_skills, script/gs_campaign.c). */
enum {
    GS_SKILL_HEALTH = 0, GS_SKILL_MOVE = 1, GS_SKILL_GRID = 2, GS_SKILL_REACTOR = 3,
    GS_SKILL_OPENER = 4,        /* Boost and +2 move on the first turn */
    GS_SKILL_CLOSER = 5,        /* "Finisher": the same on the last turn */
    GS_SKILL_POPULAR = 6,       /* sells for 4 reputation */
    GS_SKILL_THICK = 7,         /* immune to A.C.I.D. and fire */
    GS_SKILL_SKILLED = 8,       /* +1 move, +2 health */
    GS_SKILL_INVULNERABLE = 9,  /* lives when its mech is destroyed */
    GS_SKILL_ADRENALINE = 10,   /* +1 move for each Vek killed in the battle */
    GS_SKILL_PAIN = 11,         /* "Masochist": +2 move when not at full health */
    GS_SKILL_REGEN = 12,        /* "Technician": repairs 1 at each End Turn (T12c) */
    GS_SKILL_CONSERVATIVE = 13, /* limited weapons: +1 use */
    GS_SKILL_COUNT = 14
};
int gs_skill(GsScript *gs, int32_t id, int skill);
/* The moves that the mech's skills add now (Opener, Finisher, Adrenaline, Masochist). */
int gs_skill_move(GsScript *gs, const GcState *st, const GcPawn *p);
/* The skills that act now (bits 1 << GS_SKILL_*): the icons beside the mech's name. */
unsigned gs_skills_acting(GsScript *gs, const GcState *st, const GcPawn *p);
/* The start of the player turn st->turn; last: the mission's last one. */
void gs_skills_turn(GsScript *gs, GcState *st, int last);
/* n more Vek killed by mech id (Adrenaline). */
int gs_pilot_ability(GsScript *gs, int32_t id, const char *name);
void gs_skill_kills(GsScript *gs, int32_t id, int n);
/* the type's VoidShockImmune: its attacks give no Void Shocker damage */
int gs_void_immune(GsScript *gs, const char *type);
/* a passive's level in the squad's powered weapons: 0 none, 1 NAME, 2 NAME_A
   or NAME_B, 3 NAME_AB */
int gs_squad_passive(GsScript *gs, const char *name);

/* The mission's map: loads maps/NAME.map from the game folder (Board:GetZone
 * reads its zones); NULL removes it. Returns 0, or -1 when the file does not
 * load (err filled). */
int gs_set_map(GsScript *gs, const char *name, char *err, size_t errcap);
/* M1: forget the Board:BlockSpawn tiles (each enemy turn start). */
void gs_clear_blocks(GsScript *gs);
/* a new or a loaded battle: no blocked and no dangerous tile stays from the
   battle before it (2026-12-23: the columns that a Cataclysm had blocked for
   good took the Vek of every later battle of the session) */
void gs_reset_board_marks(GsScript *gs);
/* the blocked tiles as 64 digits (0 none, 1 this turn, 2 for good; y * 8 + x)
   for the session's save; the first returns how many are blocked */
int gs_blocks_text(GsScript *gs, char out[65]);
void gs_set_blocks_text(GsScript *gs, const char *text);

/* Install the engine functions into the script state. Call before gs_load_api. */
void gs_install_engine(GsScript *gs, const GsEngineConfig *cfg);

#endif
