/* The Statistics page's record: what the game's profile counts (stat_tracker:
 * read from the bot's profile, field for field): the totals, a line per
 * squad, per pilot, per enemy type and per finished game.
 *
 * The caller holds the record, tells it what happens and writes it as text
 * (gs_stats_save, stats.txt beside the achievements). No file, no Lua here. */
#ifndef GS_STATS_H
#define GS_STATS_H

#include <stddef.h>

#include "gc_state.h"

#define GS_STATS_SQUADS 16
#define GS_STATS_PILOTS 64
#define GS_STATS_ENEMIES 128
#define GS_STATS_SCORES 20 /* the best games */

typedef struct {
    int score; /* civilians saved */
    int secs, kills, damage, failures, difficulty, victory, islands, squad;
    char mech[3][GC_TYPE_LEN];
    char pilot[3][48];
    char weapon[6][48]; /* two for each mech, "" none (the game's record has them too) */
} GsStatsGame;

typedef struct {
    int games, travelers, kills, islands, pods, total; /* total: civilians saved */
    int victories[3];                                  /* with 2, 3 and 4 islands */
    struct {
        int victories[3], games, score, kills; /* score: the best */
    } squad[GS_STATS_SQUADS];
    int npilot;
    struct {
        char key[48]; /* the pilot's id; a recruit's name with '_' for ' ' */
        int battles, kills, deaths, travels;
    } pilot[GS_STATS_PILOTS];
    int nenemy;
    struct {
        char type[GC_TYPE_LEN];
        int kills, deaths, damage; /* mechs killed, times killed, grid damage */
    } enemy[GS_STATS_ENEMIES];
    int nscore;
    GsStatsGame score[GS_STATS_SCORES]; /* the best first */
    /* the game that is played now */
    int on, now_kills, now_damage, now_failures, now_squad;
} GsStats;

void gs_stats_init(GsStats *s);
/* A new game with the squad (its index, -1 unknown). A game that was left is lost. */
void gs_stats_new_game(GsStats *s, int squad);
/* One action: actor its unit's id in BEFORE (-1: none: fire, the
 * environment), pilot: the keys of the mechs' pilots ("" none). */
void gs_stats_action(GsStats *s, const GcState *before, const GcState *after, int32_t actor, const char *const pilot[3]);
/* A battle ends: its pilots, the objectives failed, a time pod taken. */
void gs_stats_battle(GsStats *s, const char *const pilot[3], int failures, int pod);
void gs_stats_island(GsStats *s);
/* The game ends: score and secs, islands, difficulty, mechs and pilots in G. */
void gs_stats_game_end(GsStats *s, const GsStatsGame *g);
/* A pilot goes to the next timeline. */
void gs_stats_travel(GsStats *s, const char *pilot);

/* The enemy with the most mechs killed (0), times killed (1), grid damage
 * (2): its index, -1 none yet. */
int gs_stats_top(const GsStats *s, int what);
/* The pilot's line, -1 none. */
int gs_stats_pilot(const GsStats *s, const char *key);

int gs_stats_save(const GsStats *s, char *out, size_t cap); /* the length, -1: too small */
void gs_stats_load(GsStats *s, const char *text);

#endif
