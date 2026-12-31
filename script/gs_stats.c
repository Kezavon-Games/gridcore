#include "gs_stats.h"

#include <stdio.h>
#include <string.h>

void gs_stats_init(GsStats *s)
{
    memset(s, 0, sizeof *s);
    s->now_squad = -1;
}

static void copy_key(char *out, size_t cap, const char *key)
{
    snprintf(out, cap, "%s", key ? key : "");
    for (char *c = out; *c; c++)
        if (*c == ' ')
            *c = '_';
}

int gs_stats_pilot(const GsStats *s, const char *key)
{
    char k[48];
    copy_key(k, sizeof k, key);
    for (int i = 0; i < s->npilot; i++)
        if (strcmp(s->pilot[i].key, k) == 0)
            return i;
    return -1;
}

static int pilot_at(GsStats *s, const char *key) /* -1: no pilot, or the list is full */
{
    if (!key || !key[0] || strcmp(key, "Pilot_Artificial") == 0)
        return -1;
    int i = gs_stats_pilot(s, key);
    if (i < 0 && s->npilot < GS_STATS_PILOTS) {
        i = s->npilot++;
        memset(&s->pilot[i], 0, sizeof s->pilot[i]);
        copy_key(s->pilot[i].key, sizeof s->pilot[i].key, key);
    }
    return i;
}

static int enemy_at(GsStats *s, const char *type)
{
    for (int i = 0; i < s->nenemy; i++)
        if (strcmp(s->enemy[i].type, type) == 0)
            return i;
    if (s->nenemy >= GS_STATS_ENEMIES || !type[0])
        return -1;
    memset(&s->enemy[s->nenemy], 0, sizeof s->enemy[0]);
    snprintf(s->enemy[s->nenemy].type, sizeof s->enemy[0].type, "%s", type);
    return s->nenemy++;
}

static void lost_or_won(GsStats *s)
{
    s->games++;
    if (s->now_squad >= 0 && s->now_squad < GS_STATS_SQUADS)
        s->squad[s->now_squad].games++;
    s->on = 0;
}

void gs_stats_new_game(GsStats *s, int squad)
{
    if (s->on)
        lost_or_won(s); /* the game before was left */
    s->on = 1;
    s->now_kills = s->now_damage = s->now_failures = 0;
    s->now_squad = squad;
}

static const GcPawn *find(const GcState *st, int32_t id)
{
    for (int i = 0; i < st->pawn_count; i++)
        if (st->pawns[i].id == id)
            return &st->pawns[i];
    return NULL;
}

static int alive(const GcPawn *p) { return p && p->health > 0 && !(p->flags & GC_PAWN_DEAD); }

void gs_stats_action(GsStats *s, const GcState *before, const GcState *after, int32_t actor, const char *const pilot[3])
{
    const GcPawn *me = actor >= 0 ? find(before, actor) : NULL;
    int by_vek = me && me->team == GC_TEAM_ENEMY, mine = me && (me->flags & GC_PAWN_MECH) && actor < 3 ? (int)actor : -1;
    for (int i = 0; i < before->pawn_count; i++) {
        const GcPawn *p = &before->pawns[i];
        if (!alive(p) || alive(find(after, p->id)))
            continue;
        if (p->team == GC_TEAM_ENEMY) {
            int e = enemy_at(s, p->type);
            if (e >= 0)
                s->enemy[e].deaths++;
            s->kills++;
            s->now_kills++;
            if (s->now_squad >= 0 && s->now_squad < GS_STATS_SQUADS)
                s->squad[s->now_squad].kills++;
            int k = mine >= 0 ? pilot_at(s, pilot[mine]) : -1;
            if (k >= 0)
                s->pilot[k].kills++;
        } else if ((p->flags & GC_PAWN_MECH) && p->id >= 0 && p->id < 3) {
            int k = pilot_at(s, pilot[p->id]), e = by_vek ? enemy_at(s, me->type) : -1;
            if (k >= 0)
                s->pilot[k].deaths++;
            if (e >= 0)
                s->enemy[e].kills++;
        }
    }
    int lost = before->power - after->power;
    if (lost > 0) {
        int e = by_vek ? enemy_at(s, me->type) : -1;
        s->now_damage += lost;
        if (e >= 0)
            s->enemy[e].damage += lost;
    }
}

void gs_stats_battle(GsStats *s, const char *const pilot[3], int failures, int pod)
{
    for (int k = 0; k < 3; k++) {
        int i = pilot_at(s, pilot[k]);
        if (i >= 0)
            s->pilot[i].battles++;
    }
    s->now_failures += failures > 0 ? failures : 0;
    s->pods += pod != 0;
}

void gs_stats_island(GsStats *s) { s->islands++; }

void gs_stats_travel(GsStats *s, const char *pilot)
{
    int i = pilot_at(s, pilot);
    s->travelers++;
    if (i >= 0)
        s->pilot[i].travels++;
}

void gs_stats_game_end(GsStats *s, const GsStatsGame *g)
{
    if (!s->on)
        return;
    GsStatsGame n = *g;
    n.kills = s->now_kills;
    n.damage = s->now_damage;
    n.failures = s->now_failures;
    n.squad = s->now_squad;
    s->total += n.score;
    int sq = s->now_squad, v = n.victory && n.islands >= 2 && n.islands <= 4 ? n.islands - 2 : -1;
    if (v >= 0)
        s->victories[v]++;
    if (sq >= 0 && sq < GS_STATS_SQUADS) {
        if (v >= 0)
            s->squad[sq].victories[v]++;
        if (n.score > s->squad[sq].score)
            s->squad[sq].score = n.score;
    }
    lost_or_won(s);
    int at = 0;
    while (at < s->nscore && s->score[at].score >= n.score)
        at++;
    if (at >= GS_STATS_SCORES)
        return;
    int last = s->nscore < GS_STATS_SCORES ? s->nscore++ : GS_STATS_SCORES - 1;
    for (int i = last; i > at; i--)
        s->score[i] = s->score[i - 1];
    s->score[at] = n;
}

int gs_stats_top(const GsStats *s, int what)
{
    int best = -1, most = 0;
    for (int i = 0; i < s->nenemy; i++) {
        int v = what == 0 ? s->enemy[i].kills : what == 1 ? s->enemy[i].deaths : s->enemy[i].damage;
        if (v > most)
            most = v, best = i;
    }
    return best;
}

#define DASH(t) ((t)[0] ? (t) : "-")

int gs_stats_save(const GsStats *s, char *out, size_t cap)
{
    size_t n = 0;
#define PUT(...)                                                  \
    do {                                                          \
        int w = snprintf(out + n, cap - n, __VA_ARGS__);          \
        if (w < 0 || (size_t)w >= cap - n)                        \
            return -1;                                            \
        n += (size_t)w;                                           \
    } while (0)
    PUT("GCSTATS1\ntotals %d %d %d %d %d %d %d %d %d\n", s->games, s->travelers, s->kills, s->islands, s->pods, s->total, s->victories[0],
        s->victories[1], s->victories[2]);
    PUT("now %d %d %d %d %d\n", s->on, s->now_kills, s->now_damage, s->now_failures, s->now_squad);
    for (int k = 0; k < GS_STATS_SQUADS; k++)
        if (s->squad[k].games || s->squad[k].kills)
            PUT("squad %d %d %d %d %d %d %d\n", k, s->squad[k].victories[0], s->squad[k].victories[1], s->squad[k].victories[2],
                s->squad[k].games, s->squad[k].score, s->squad[k].kills);
    for (int k = 0; k < s->npilot; k++)
        PUT("pilot %s %d %d %d %d\n", s->pilot[k].key, s->pilot[k].battles, s->pilot[k].kills, s->pilot[k].deaths, s->pilot[k].travels);
    for (int k = 0; k < s->nenemy; k++)
        PUT("enemy %s %d %d %d\n", s->enemy[k].type, s->enemy[k].kills, s->enemy[k].deaths, s->enemy[k].damage);
    for (int k = 0; k < s->nscore; k++) {
        const GsStatsGame *g = &s->score[k];
        PUT("game %d %d %d %d %d %d %d %d %d %s %s %s %s %s %s\n", g->score, g->secs, g->kills, g->damage, g->failures, g->difficulty,
            g->victory, g->islands, g->squad, DASH(g->mech[0]), DASH(g->mech[1]), DASH(g->mech[2]), DASH(g->pilot[0]), DASH(g->pilot[1]),
            DASH(g->pilot[2]));
        PUT("arms %s %s %s %s %s %s\n", DASH(g->weapon[0]), DASH(g->weapon[1]), DASH(g->weapon[2]), DASH(g->weapon[3]), DASH(g->weapon[4]),
            DASH(g->weapon[5])); /* of the game before it; a file from before 2026-12-24 has none */
    }
#undef PUT
    return (int)n;
}

void gs_stats_load(GsStats *s, const char *text)
{
    gs_stats_init(s);
    for (const char *t = text; t && *t; t = strchr(t, '\n') ? strchr(t, '\n') + 1 : NULL) {
        char key[48];
        int v[7];
        if (strncmp(t, "totals ", 7) == 0) {
            sscanf(t + 7, "%d %d %d %d %d %d %d %d %d", &s->games, &s->travelers, &s->kills, &s->islands, &s->pods, &s->total,
                   &s->victories[0], &s->victories[1], &s->victories[2]);
        } else if (strncmp(t, "now ", 4) == 0) {
            sscanf(t + 4, "%d %d %d %d %d", &s->on, &s->now_kills, &s->now_damage, &s->now_failures, &s->now_squad);
        } else if (sscanf(t, "squad %d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) == 7) {
            if (v[0] < 0 || v[0] >= GS_STATS_SQUADS)
                continue;
            for (int k = 0; k < 3; k++)
                s->squad[v[0]].victories[k] = v[1 + k];
            s->squad[v[0]].games = v[4], s->squad[v[0]].score = v[5], s->squad[v[0]].kills = v[6];
        } else if (sscanf(t, "pilot %47s %d %d %d %d", key, &v[0], &v[1], &v[2], &v[3]) == 5) {
            int i = pilot_at(s, key);
            if (i >= 0)
                s->pilot[i].battles = v[0], s->pilot[i].kills = v[1], s->pilot[i].deaths = v[2], s->pilot[i].travels = v[3];
        } else if (sscanf(t, "enemy %31s %d %d %d", key, &v[0], &v[1], &v[2]) == 4) {
            int i = enemy_at(s, key);
            if (i >= 0)
                s->enemy[i].kills = v[0], s->enemy[i].deaths = v[1], s->enemy[i].damage = v[2];
        } else if (strncmp(t, "game ", 5) == 0 && s->nscore < GS_STATS_SCORES) {
            GsStatsGame g;
            memset(&g, 0, sizeof g);
            if (sscanf(t + 5, "%d %d %d %d %d %d %d %d %d %31s %31s %31s %47s %47s %47s", &g.score, &g.secs, &g.kills, &g.damage, &g.failures,
                       &g.difficulty, &g.victory, &g.islands, &g.squad, g.mech[0], g.mech[1], g.mech[2], g.pilot[0], g.pilot[1],
                       g.pilot[2]) != 15)
                continue;
            for (int k = 0; k < 3; k++) {
                if (strcmp(g.mech[k], "-") == 0)
                    g.mech[k][0] = '\0';
                if (strcmp(g.pilot[k], "-") == 0)
                    g.pilot[k][0] = '\0';
            }
            s->score[s->nscore++] = g;
        } else if (strncmp(t, "arms ", 5) == 0 && s->nscore > 0) {
            GsStatsGame *g = &s->score[s->nscore - 1];
            if (sscanf(t + 5, "%47s %47s %47s %47s %47s %47s", g->weapon[0], g->weapon[1], g->weapon[2], g->weapon[3], g->weapon[4],
                       g->weapon[5]) != 6)
                memset(g->weapon, 0, sizeof g->weapon);
            for (int k = 0; k < 6; k++)
                if (strcmp(g->weapon[k], "-") == 0)
                    g->weapon[k][0] = '\0';
        }
    }
}
