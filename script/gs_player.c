/* gridcore script layer: a simple player for the battles (gs_player.h). */
#include <stdio.h>
#include <string.h>
#include "gs_engine.h"

#include "gc_effect.h"
#include "gc_turn.h"
#include "gs_player.h"

/* the queued enemy attacks on st, in their order (as gs_enemy_phase runs
   them: a Vek in smoke loses its attack; the target moves with the Vek) */
static void run_queued(GsScript *gs, GcState *st)
{
    char names[GS_WEAPONS_MAX][GS_NAME_LEN], err[160];
    for (int round = 0; round < GC_PAWN_MAX; round++) {
        int best = -1;
        for (int i = 0; i < st->pawn_count; i++) {
            const GcPawn *p = &st->pawns[i];
            if ((p->flags & GC_PAWN_QUEUED) && (p->flags & GC_PAWN_HISTORY) && p->health > 0 && !(p->flags & GC_PAWN_DEAD) &&
                (best < 0 || p->queue_seq < st->pawns[best].queue_seq))
                best = i;
        }
        if (best < 0)
            return;
        GcPawn *p = &st->pawns[best];
        p->flags &= ~(uint32_t)GC_PAWN_QUEUED;
        const GcTile *t = gc_tile_c(st, p->pos);
        if (!t || (t->flags & GC_TILE_SMOKE))
            continue;
        if (gs_pawn_weapons(gs, st, p->id, names, err, sizeof err) < 1)
            continue;
        GcPoint at;
        if (!gc_queued_aim(st, p, &at)) /* T6c */
            continue;
        static GcDamage rows[64];
        int nr = gs_queued_rows(gs, st, p->id, names[0], at, rows, 64, err, sizeof err);
        if (nr > 0) {
            gs_squad_rules(gs, st);
            if (gs_void_immune(gs, p->type))
                st->void_shock = 0;
            gc_queued_attack(st, p->id, rows, nr);
        }
    }
}

/* the score's weights (gs_player_set_weights): grid power, building health,
   player unit health, player unit alive, enemy health, enemy alive, a player
   unit on a spawn mark (tried 10: worse, 18 campaigns 0.61 islands against
   1.00) */
static double g_w[7] = { 60.0, 6.0, 8.0, 20.0, 5.0, 12.0, 0.0 };
/* a live Vek within 4 tiles (Manhattan) of a building: a threat next turn
   (GRIDCORE_PLAYER_THREAT in the run tool; 0: off) */
static double g_threat = 0.0;
void gs_player_set_threat(double w) { g_threat = w; }
#define g_spawn_w g_w[6]

void gs_player_set_weights(const double w[7]) { memcpy(g_w, w, sizeof g_w); }

/* how good st is for the player: grid power first, then buildings, the
   player's units, then the enemies' health and number */
static double score(const GcState *st)
{
    double s = g_w[0] * st->power;
    for (int i = 0; i < st->width * st->height; i++)
        if (st->tiles[i].flags & GC_TILE_BUILDING)
            s += g_w[1] * st->tiles[i].health;
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *p = &st->pawns[i];
        int alive = p->health > 0 && !(p->flags & GC_PAWN_DEAD) && gc_in_board(st, p->pos);
        if (p->team == GC_TEAM_PLAYER)
            s += alive ? g_w[2] * p->health + g_w[3] : 0.0;
        else if (p->team == GC_TEAM_ENEMY && alive)
            s -= g_w[4] * p->health + g_w[5];
        if (g_threat > 0 && p->team == GC_TEAM_ENEMY && alive) {
            int near = 0;
            for (int j = 0; j < st->width * st->height && !near; j++)
                if (st->tiles[j].flags & GC_TILE_BUILDING) {
                    int dx = j % st->width - p->pos.x, dy = j / st->width - p->pos.y;
                    near = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) <= 4;
                }
            s -= near ? g_threat : 0.0;
        }
        /* a unit on a spawn mark stops that Vek this turn (rule T10) */
        if (alive && p->team == GC_TEAM_PLAYER) {
            const GcTile *t = gc_tile_c(st, p->pos);
            if (t && (t->flags & GC_TILE_SPAWNING))
                s += g_spawn_w;
        }
    }
    return s;
}

typedef struct {
    double score;
    int32_t id;
    GcPoint to, target;
    int weapon; /* -1: move only */
    GcPoint target2; /* a two-click weapon's second tile; x -1: none */
} Choice;

/* put c into top (k entries, best first) when it is good enough */
static void keep(Choice *top, int k, Choice c)
{
    if (c.score <= top[k - 1].score)
        return;
    int i = k - 1;
    while (i > 0 && top[i - 1].score < c.score) {
        top[i] = top[i - 1];
        i--;
    }
    top[i] = c;
}

/* the best k actions of mech id on b (one ply with the queued attacks) into best */
static void best_for(GsBattle *b, int32_t id, Choice *best, int k_top, long *evals)
{
    static GcPointSet reach;
    char names[GS_WEAPONS_MAX][GS_NAME_LEN], err[160];
    if (gs_battle_reach(b, id, &reach, NULL, NULL) != GS_BATTLE_OK)
        reach.count = 0;
    const GcPawn *me = gc_pawn_find(&b->st, id);
    if (!me)
        return;
    /* staying is a move too */
    GcPoint tiles[GC_BOARD_MAX * GC_BOARD_MAX + 1];
    int nt = 0;
    tiles[nt++] = me->pos;
    for (int i = 0; i < reach.count && nt < (int)(sizeof tiles / sizeof tiles[0]); i++)
        if (reach.tiles[i].x != me->pos.x || reach.tiles[i].y != me->pos.y)
            tiles[nt++] = reach.tiles[i];
    int nw = gs_battle_weapons(b, id, names);
    int can[GS_WEAPONS_MAX], any = 0;
    for (int w = 0; w < nw; w++)
        any |= can[w] = gs_battle_can_use(b, id, names[w]) == GS_BATTLE_OK; /* in ice only the repair */
    static GcState tmp, after;
    for (int k = 0; k < nt; k++) {
        tmp = b->st;
        if (k > 0 && gc_move_end(&tmp, id, tiles[k]) < 0)
            continue;
        if (!gc_pawn_find(&tmp, id))
            continue;
        /* move only */
        after = tmp;
        run_queued(b->gs, &after);
        double s = score(&after);
        (*evals)++;
        keep(best, k_top, (Choice){ s, id, tiles[k], { -1, -1 }, -1, { -1, -1 } });
        const GcTile *wt = gc_tile_c(&tmp, gc_pawn_find(&tmp, id)->pos); /* TP1: a pad takes it elsewhere */
        if (!any || !wt || wt->terrain == 3 /* water */ || (wt->flags & GC_TILE_SMOKE))
            continue;
        for (int w = 0; w < nw; w++) {
            static GcPoint area[GC_BOARD_MAX * GC_BOARD_MAX];
            if (names[w][0] == '~' || !can[w]) /* not powered */
                continue;
            int na = gs_target_area(b->gs, &tmp, id, names[w], area, GC_BOARD_MAX * GC_BOARD_MAX, err, sizeof err);
            for (int a = 0; a < na; a++) {
                static GcDamage rows[64];
                /* a two-click weapon: each of its second tiles (TwoClick) */
                static GcPoint area2[GC_BOARD_MAX * GC_BOARD_MAX];
                int n2 = gs_second_area(b->gs, &tmp, id, names[w], area[a], area2, GC_BOARD_MAX * GC_BOARD_MAX, err, sizeof err);
                for (int a2 = 0; a2 < (n2 > 0 ? n2 : 1); a2++) {
                    GcPoint t2 = n2 > 0 ? area2[a2] : (GcPoint){ -1, -1 };
                    after = tmp;
                    int nr = gs_rows_fx2(b->gs, &after, id, names[w], area[a], t2, rows, NULL, 64, err, sizeof err);
                    if (nr < 0)
                        continue;
                    if (gc_apply_effect(&after, rows, nr) < 0)
                        continue;
                    run_queued(b->gs, &after);
                    s = score(&after);
                    (*evals)++;
                    keep(best, k_top, (Choice){ s, id, tiles[k], area[a], w, t2 });
                }
            }
        }
    }
}

static int g_depth = 2, g_width = 4; /* two ply: 6 campaigns 1.83 islands against 1.00 (one ply) */
void gs_player_set_depth(int depth, int width)
{
    g_depth = depth;
    g_width = width > 0 && width <= 8 ? width : 4;
}

static int eligible(const GcPawn *p, const int32_t *done, int ndone)
{
    for (int j = 0; j < ndone; j++)
        if (done[j] == p->id)
            return 0;
    return (p->flags & GC_PAWN_MECH) && p->team == GC_TEAM_PLAYER && p->health > 0 && (p->flags & GC_PAWN_ACTIVE);
}

/* the best k actions of all mechs not done on b */
static void top_actions(GsBattle *b, const int32_t *done, int ndone, Choice *top, int k, long *evals)
{
    for (int i = 0; i < k; i++)
        top[i] = (Choice){ -1e18, -1, { -1, -1 }, { -1, -1 }, -1, { -1, -1 } };
    for (int i = 0; i < b->st.pawn_count; i++)
        if (eligible(&b->st.pawns[i], done, ndone))
            best_for(b, b->st.pawns[i].id, top, k, evals);
}

/* the action on the core state of b only (planning) */
static int apply_core(GsBattle *b, const Choice *c)
{
    const GcPawn *me = gc_pawn_find(&b->st, c->id);
    if (!me)
        return -1;
    if ((me->pos.x != c->to.x || me->pos.y != c->to.y) && gc_move_end(&b->st, c->id, c->to) < 0)
        return -1;
    if (c->weapon < 0)
        return 0;
    char names[GS_WEAPONS_MAX][GS_NAME_LEN], err[160];
    gs_battle_weapons(b, c->id, names);
    static GcDamage rows[64];
    int nr = gs_rows_fx2(b->gs, &b->st, c->id, names[c->weapon], c->target, c->target2, rows, NULL, 64, err, sizeof err);
    return nr < 0 ? -1 : gc_apply_effect(&b->st, rows, nr) < 0 ? -1 : 0;
}

/* the action through the session (the real turn) */
static int play(GsBattle *b, const Choice *c, GsPlayerLog *log, char *err, size_t cap)
{
    const GcPawn *me = gc_pawn_find(&b->st, c->id);
    if (me && (me->pos.x != c->to.x || me->pos.y != c->to.y) && gs_battle_move(b, c->id, c->to) != GS_BATTLE_OK) {
        snprintf(err, cap, "move of %d refused: %s", (int)c->id, b->msg);
        return -1;
    }
    if (c->weapon >= 0) {
        char names[GS_WEAPONS_MAX][GS_NAME_LEN];
        gs_battle_weapons(b, c->id, names);
        static GcDamage rows[64];
        int n = 0;
        if (gs_battle_attack2(b, c->id, names[c->weapon], c->target, c->target2, rows, NULL, 64, &n, NULL) != GS_BATTLE_OK) {
            snprintf(err, cap, "attack of %d refused: %s", (int)c->id, b->msg);
            return -1;
        }
        if (log)
            log->attacks++;
    }
    if (log)
        log->moves++;
    return 0;
}

/* two ply: plans from the best first actions, each finished greedily; each
   plan's state through our enemy phase (gs_enemy_phase on a copy; the Lua
   side back from a snapshot), then the Vek's new queued attacks; the best
   plan is played */
static int turn_two_ply(GsBattle *b, GsPlayerLog *log, char *err, size_t cap)
{
    static GsBattle tb;
    static Choice plans[8][GC_PAWN_MAX];
    int nplan[8] = { 0 };
    double value[8];
    Choice first[8];
    long evals = 0;
    tb = *b;
    top_actions(&tb, NULL, 0, first, g_width, &evals);
    int np = 0;
    for (int f = 0; f < g_width && first[f].id >= 0; f++, np++) {
        tb = *b;
        int32_t done[GC_PAWN_MAX];
        int nd = 0;
        Choice c = first[f];
        while (c.id >= 0 && nd < GC_PAWN_MAX) {
            if (apply_core(&tb, &c) < 0)
                break;
            plans[np][nplan[np]++] = c;
            done[nd++] = c.id;
            Choice next[1];
            top_actions(&tb, done, nd, next, 1, &evals);
            c = next[0];
        }
        /* the next turn: our enemy phase on the plan's state */
        int snap = gs_snap_take(b->gs);
        static GcState st;
        st = tb.st;
        uint32_t seed = (uint32_t)(b->ai_seed >= 0 ? b->ai_seed : 1);
        int over = 0;
        char e2[160];
        if (snap != GS_SNAP_NONE && gs_enemy_phase(b->gs, &st, &seed, b->turn_limit, &over, NULL, NULL, NULL, e2, sizeof e2) >= 0) {
            run_queued(b->gs, &st);
            value[np] = score(&st);
        } else {
            st = tb.st;
            run_queued(b->gs, &st);
            value[np] = score(&st);
        }
        if (snap != GS_SNAP_NONE) {
            gs_snap_restore(b->gs, snap);
            gs_snap_free(b->gs, snap);
        }
    }
    if (log)
        log->evals += evals;
    int best = -1;
    for (int i = 0; i < np; i++)
        if (best < 0 || value[i] > value[best])
            best = i;
    if (best < 0)
        return 0;
    /* a step the session refuses (the plan's copy differed: a pull, a web)
       is skipped; the plan goes on */
    int played = 0;
    for (int i = 0; i < nplan[best]; i++)
        if (play(b, &plans[best][i], log, err, cap) == 0)
            played++;
    return played;
}

int gs_player_turn(GsBattle *b, GsPlayerLog *log, char *err, size_t cap)
{
    if (log)
        memset(log, 0, sizeof *log);
    if (g_depth >= 2)
        return turn_two_ply(b, log, err, cap);
    int32_t done[GC_PAWN_MAX];
    int ndone = 0, acted = 0;
    for (int round = 0; round < 8; round++) {
        Choice best[1];
        long evals = 0;
        top_actions(b, done, ndone, best, 1, &evals);
        if (log)
            log->evals += evals;
        if (best[0].id < 0)
            break;
        done[ndone++] = best[0].id;
        if (play(b, &best[0], log, err, cap) < 0)
            return -1;
        acted++;
    }
    return acted;
}
