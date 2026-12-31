/* G3 replay loop, shared by test_core_replay (logged rows) and
 * test_script_replay (rows from the script layer, G4 step 5). The format and
 * the checks: tests/core/test_replay.c. */
#ifndef TEST_REPLAY_RUN_H
#define TEST_REPLAY_RUN_H

#include <stdlib.h>

#include "../test.h"
#include "gc_replay.h"
#include "gc_turn.h"
#include "../read_file.h"

static GcState g_core, g_rec;

/* One input with its rows (the lines that follow it). */
typedef struct {
    char line[GC_INPUT_LINE];
    int nrows;
    GcDamage rows[GC_INPUT_ROWS];
    GcPawn spawn;
    char env[4096]; /* 'env' line after 'in effect' or 'in plan' (recorder v34), without "env " */
    char after[4096]; /* 'after' line after 'in plan': the result and the fields after Plan */
    char mfields[4096]; /* 'mfields' line after 'in effect' (recorder v37: MissionEnd), without "mfields " */
    char mhook[4096];   /* 'mhook' line after 'in effect' (recorder v40: a mission hook), without "mhook " */
    int ntargeted; /* -1 or more: its 'targeted X Y ...' line: the tiles Board:IsTargeted marks (-1: no line) */
    GcPoint targeted[64];
    int sector, difficulty; /* its 'hooksector S D GAME' line (recorder v42); sector -1: no line */
    char game[1024];        /* GAME fields (a Lua table) */
    int nmarks; /* -1 or more: its 'spawnmarks X Y ...' line: the spawn tiles the next state marks */
    GcPoint marks[64];
    int nblocks;    /* its 'block X Y KIND' lines (recorder v35) */
    int blocks[64][3];
} Input;

/* Apply one input to the core state (core/gc_replay.c). Returns 0, or -1 for a line it cannot read. */
static int8_t g_replay_enemy_ff; /* Vek Hormones of the mission's squad (test_script_replay: set_squad) */
static int8_t g_replay_smoke;    /* Storm Generator's smoke damage (the same) */
static int8_t g_replay_leech = 1; /* the Leech heal per kill (the same) */
static uint16_t g_replay_squad;  /* GC_SQ_* (the same) */
static int8_t g_replay_void;     /* the Void Shocker (the same) */
static int apply(GcState *st, const Input *in)
{
    static GcInput g;
    st->enemy_ff = g_replay_enemy_ff;
    st->smoke_damage = g_replay_smoke;
    st->leech_heal = g_replay_leech;
    st->squad = g_replay_squad;
    st->void_shock = g_replay_void;
    memcpy(g.line, in->line, sizeof g.line);
    g.nrows = in->nrows;
    memcpy(g.rows, in->rows, sizeof g.rows);
    g.spawn = in->spawn;
    return gc_input_apply(st, &g);
}

/* A unit that a weapon or a dead Blob makes ('in spawn', as an emerging Vek)
 * keeps the emergence mark under it (2026-12-23: 35 of 35; a Vek that emerges
 * clears it, 16887 of 16887) and uses up a freeze mine. */
static int apply_input(GcState *st, const Input *in)
{
    static const char *const made[] = { "Wall", "Blob1", "Blob2", "BlobBossMed", "BlobBossSmall", "RockThrown", "Deploy", "WebbEgg", "Spiderling", "BombRock", "Totem", "BlobB" };
    int is_made = 0;
    if (strncmp(in->line, "in spawn ", 9) == 0)
        for (size_t k = 0; k < sizeof made / sizeof made[0]; k++)
            is_made |= strncmp(in->spawn.type, made[k], strlen(made[k])) == 0;
    GcTile *t = is_made ? gc_tile(st, in->spawn.pos) : NULL;
    int mark = t && (t->flags & GC_TILE_SPAWNING);
    int rc = apply(st, in);
    if (mark)
        t->flags |= GC_TILE_SPAWNING;
    if (t && rc == 0)
        gc_arrive_item(st, in->spawn.id);
    return rc;
}

/* Optional (G4 step 5, tests/script/test_script_replay.c): compute the rows
 * of an attack or exec input from another source on the core state before
 * the input; it may replace in->rows. NULL: the logged rows. */
static void (*replay_rows)(GcState *st, Input *in);
/* Optional: after an input was applied (test_script_replay: the rows' scripts). */
static void (*replay_after)(GcState *st, Input *in);
/* 1 when the weapon needs a second click for this target (the game's script); NULL: always */
static int (*replay_second)(GcState *st, int32_t id, const char *weapon, GcPoint target);
/* Optional: 1 with a live Psion Tyrant (T13; test_script_replay: gs_tyrant_alive) */
static int (*replay_tyrant)(const GcState *st);
/* the rows of a Blob's explosion (its attack has no line in the log) */
static int (*replay_blob)(GcState *st, int32_t id, GcDamage *rows, int cap);
/* The squad's powered weapons ('squad W...' line, names separated by
 * spaces; IsPassiveSkill in the script layer) and whether the mission has
 * the line. The core replay does not use them. */
static char g_squad[512];
static int g_squad_set;
/* The mission's map ('map NAME' line; "" when none): Board:GetZone in the
 * script layer. */
static char g_map[64];
/* The mission's TurnLimit ('turnlimit N' header, M1); 0 when none. */
static int g_turn_limit;
/* T9c: with this environment the log shows End Turn's fire damage late */
/* The mission's end objectives ('goal REP POTENTIAL TEXT' header lines,
   recorder v21 goal_result, M1). */
typedef struct {
    int rep, potential;
    char text[64];
} ReplayGoal;
static ReplayGoal g_goals[8];
static int g_ngoals;
/* The mission's structure tiles ('structure X Y NAME' header lines, M1). */
/* GRIDCORE_DIFF_ALL=1: every pawn and tile that differs, and the last input's rows */
static void print_all_differences(const Input *in, const GcState *rec, const GcState *our)
{
    for (int k = 0; k < in->nrows; k++) {
        const GcDamage *r = &in->rows[k];
        fprintf(stderr, "    row %d %d damage %d push %d fire %d smoke %d acid %d ice %d shield %d%s\n", r->x, r->y, r->damage,
                r->push, r->fire, r->smoke, r->acid, r->frozen, r->shield, r->moves ? " moves" : "");
    }
    for (int w = 0; w < 2; w++) {
        const GcState *a = w ? our : rec, *b = w ? rec : our;
        for (int k = 0; k < a->pawn_count; k++) {
            const GcPawn *p = &a->pawns[k], *q = gc_pawn_find(b, p->id);
            if (!q || p->pos.x != q->pos.x || p->pos.y != q->pos.y || p->health != q->health || p->flags != q->flags)
                fprintf(stderr, "    %s pawn %ld %s %d %d health %d flags %lu\n", w ? "ours    " : "recorded", (long)p->id, p->type,
                        p->pos.x, p->pos.y, p->health, (unsigned long)p->flags);
        }
        for (int k = 0; k < a->width * a->height; k++) {
            const GcTile *t = &a->tiles[k], *u = &b->tiles[k];
            if (t->terrain != u->terrain || t->health != u->health || t->flags != u->flags)
                fprintf(stderr, "    %s tile %d %d terrain %d health %d flags %d\n", w ? "ours    " : "recorded", k % a->width,
                        k / a->width, t->terrain, t->health, t->flags);
        }
    }
}

/* 1 when the recorded state already holds the next mech action: the recorder
   writes a repair or a shot one line after the state that shows its result
   (2026-12-23: 25 repairs and their moves). The action runs on a copy; all of
   the state must agree, except whose turn is over. The core goes on without it:
   the log's own line applies it next. */
static int g_late_lines;
static int next_action_matches(const char *t)
{
    static GcInput gi;
    static Input nx;
    static GcState early;
    char l[256];
    int have = 0;
    long who = -1;
    while (*t) {
        size_t n = strcspn(t, "\n");
        snprintf(l, sizeof l, "%.*s", (int)(n < sizeof l ? n : sizeof l - 1), t);
        t += n + (t[n] == '\n');
        if (strncmp(l, "in ", 3) == 0) {
            if (have || sscanf(l, "in attack %ld", &who) != 1)
                break;
            gc_input_begin(&gi, l);
            have = 1;
        } else if (strncmp(l, "gridcore-state", 14) == 0)
            break;
        else if (have)
            gc_input_add_line(&gi, l);
    }
    if (!have)
        return 0;
    memset(&nx, 0, sizeof nx);
    nx.ntargeted = nx.nmarks = nx.sector = -1;
    memcpy(nx.line, gi.line, sizeof nx.line);
    nx.nrows = gi.nrows;
    memcpy(nx.rows, gi.rows, sizeof nx.rows);
    if (nx.nrows == 0 && replay_rows)
        replay_rows(&g_core, &nx);
    early = g_core;
    if (nx.nrows == 0 || apply(&early, &nx) != 0)
        return 0;
    for (int k = 0; k < early.pawn_count; k++) {
        GcPawn *q = &early.pawns[k];
        const GcPawn *r = gc_pawn_find(&g_rec, q->id);
        q->flags &= ~(uint32_t)GC_PAWN_CORE_ONLY;
        if (r && !(r->flags & GC_PAWN_FIRE_IMMUNE))
            q->flags &= ~(uint32_t)GC_PAWN_FIRE_IMMUNE;
        if (r && !(r->flags & GC_PAWN_SIDESTEP))
            q->flags &= ~(uint32_t)GC_PAWN_SIDESTEP;
        if (r && q->team == GC_TEAM_PLAYER)
            q->flags = (q->flags & ~(uint32_t)GC_PAWN_ACTIVE) | (r->flags & GC_PAWN_ACTIVE);
    }
    char none[160];
    return gc_state_diff(&g_rec, &early, none, sizeof none) == 0;
}

static uint64_t g_structures;
/* the structures that the log does not name: a destroyed building that stays a
   building in a recorded state (D6: 190 of 190 structures, no other one) */
static uint64_t find_structures(const char *text)
{
    uint64_t m = 0;
    for (const char *s = strstr(text, " 1 0 "); s; s = strstr(s + 1, " 1 0 "))
        if (s - text > 9 && strncmp(s - 9, "\ntile ", 6) == 0 && s[-3] >= '0' && s[-3] <= '7' && s[-1] >= '0' && s[-1] <= '7')
            m |= (uint64_t)1 << ((s[-1] - '0') * GC_BOARD_MAX + (s[-3] - '0'));
    return m;
}


static int g_resync;
static int g_missions, g_exact, g_checks, g_match;
/* The mission's item kind (GC_ITEM_*), from the 'mission' line, when the test
 * has the scripts (test_script_replay sets this hook; the core test has none):
 * it is not in the state text (2026-11-17: the mine rules never ran in the
 * replays, log 0601 Mission_FreezeMines). */
static int (*g_item_kind_hook)(const char *mission);
static int g_item_kind;
static GcPawn g_gone[4]; /* T15: the units that left at this turn start: the state of that frame
                            can still have them (0809_026) or not (0796_009) */
static int g_ngone;
static int g_zoltan = -1; /* PS8: the mech that gets a shield at each player turn */
static GcState g_before_end; /* the state in the frame of End Turn, before the fire's damage (T9) */
static int g_have_before_end;
static GcState g_before_ice; /* the state before the last environment rows */
static int g_have_ice;
static int g_postmove = -1, g_lander; /* PS3, PS5: the mech with Pilot_Aquatic; bits: with Pilot_Warrior */
static GcState g_no_land; /* the state without the landing's damage */
static int g_landed;
static int g_arrogant = -1, g_ko = -1, g_carer = -1; /* PL1 to PL3: the mechs with Pilot_Arrogant, _Chemical, _Caretaker */
static int g_sidestep = -1; /* the mech with the Sidestep pilot, -1 none */
static unsigned g_pskills[3]; /* the pilots' level skills 4 to 13 ('pskills ID N..' header), bits 1 << N */
static int g_tele[8], g_ntele; /* TP1: the pads of the msetup line (GridcoreTele: x1, y1, x2, y2, a pair) */
/* The pads into the first state. A mission continued from an older save can
   carry the pads of another one: the script puts pads on free ground only, so
   a set with another tile is not used. */
static void set_tele(GcState *st)
{
    for (int i = 0; i + 1 < g_ntele; i += 2) {
        const GcTile *t = gc_tile_c(st, (GcPoint){ (int8_t)g_tele[i], (int8_t)g_tele[i + 1] });
        if (!t || t->terrain == 1 || t->terrain == 3 || t->terrain == 4 || t->terrain == 9)
            return;
    }
    for (int i = 0; i + 3 < g_ntele; i += 4)
        gc_tele_add(st, (GcPoint){ (int8_t)g_tele[i], (int8_t)g_tele[i + 1] },
                    (GcPoint){ (int8_t)g_tele[i + 2], (int8_t)g_tele[i + 3] });
}

/* the same for the lava tiles of the mission's map (L1) */
static void (*g_lava_hook)(GcState *st, const char *map);
static void (*g_type_hook)(GcState *st); /* type properties from the game's scripts */
/* what the mission's scripts and its own units do at a turn start with no input in the log */
static void (*replay_turn)(GcState *st, int turn, int team);
/* an enemy ends its move ("in done ID"): the rows that its weapon does at once */
static void (*replay_done)(GcState *st, int32_t id);

/* Checks and matches by the kind of the input before the check. */
#define KINDS 16
static char g_kind[KINDS][16];
static int g_kind_n[KINDS], g_kind_ok[KINDS];

static void count_kind(const char *input, int ok)
{
    char k[16] = "start";
    if (strncmp(input, "in ", 3) == 0)
        sscanf(input + 3, "%15s", k);
    int i = 0;
    while (i < KINDS && g_kind[i][0] && strcmp(g_kind[i], k) != 0)
        i++;
    if (i == KINDS)
        return;
    snprintf(g_kind[i], sizeof g_kind[i], "%s", k);
    g_kind_n[i]++;
    g_kind_ok[i] += ok;
}

static void replay(const char *path)
{
    size_t len = 0;
    char *text = read_all(path, &len);
    CHECK(text != NULL);
    if (!text)
        return;
    static Input in;
    static GcInput gin;
    int have_in = 0, started = 0, checks = 0, match = 0, first_diff = 0, bad = 0;
    long seq = 0;
    char mission[64] = "?", last_input[160] = "start";
    size_t pos = 0;
    while (pos < len) {
        char *eol = strchr(text + pos, '\n');
        size_t n = eol ? (size_t)(eol - (text + pos)) : len - pos;
        char line[160];
        snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line ? n : sizeof line - 1), text + pos);
        int is_row = strncmp(line, "fx", 2) == 0 || strncmp(line, "qfx", 3) == 0 || strncmp(line, "extra ", 6) == 0 ||
                     strncmp(line, "maxhp ", 6) == 0 || strncmp(line, "env ", 4) == 0 ||
                     strncmp(line, "block ", 6) == 0 || strncmp(line, "after ", 6) == 0 ||
                     strncmp(line, "mfields ", 8) == 0 || strncmp(line, "mhook ", 6) == 0 ||
                     strncmp(line, "targeted", 8) == 0 || strncmp(line, "spawnmarks", 10) == 0 ||
                     strncmp(line, "hooksector ", 11) == 0;
        if (have_in && !is_row) {
            /* T6: the core decides which queued attack runs next */
            long qid;
            int turn, team;
            char why[160] = "";
            if (sscanf(in.line, "in exec %ld", &qid) == 1 && gc_next_queued(&g_core) != qid)
                snprintf(why, sizeof why, "queue: core expects the attack of %ld, the game runs %ld",
                         (long)gc_next_queued(&g_core), qid);
            if (sscanf(in.line, "in turn %d %d", &turn, &team) == 2 && team == GC_TEAM_ENEMY &&
                gc_next_queued(&g_core) >= 0)
                snprintf(why, sizeof why, "queue: core expects the attack of %ld, the game runs none",
                         (long)gc_next_queued(&g_core));
            if (why[0]) {
                checks++;
                count_kind(in.line, 0);
                fprintf(stderr, "%s: %s: check %ld after '%s': %s\n", path, mission, seq, last_input, why);
                if (!first_diff)
                    first_diff = checks;
                if (!g_resync)
                    break;
                if (sscanf(in.line, "in exec %ld", &qid) == 1) { /* resync: the game's order */
                    GcPawn *q = gc_pawn_find(&g_core, (int32_t)qid);
                    if (q)
                        q->flags |= GC_PAWN_QUEUED;
                }
            }
            g_core.structures = g_structures;
            if (replay_rows) {
                /* M1: keep the grid-defense marks (fxx K resist) on the recomputed rows, by tile */
                GcPoint res[GC_INPUT_ROWS];
                int8_t resk[GC_INPUT_ROWS], itemk[GC_INPUT_ROWS];
                int nres = 0;
                for (int k = 0; k < in.nrows; k++)
                    if (in.rows[k].resisted || in.rows[k].item) {
                        res[nres] = (GcPoint){ in.rows[k].x, in.rows[k].y };
                        resk[nres] = in.rows[k].resisted; /* and the placed mines (M1) */
                        itemk[nres++] = in.rows[k].item;
                    }
                replay_rows(&g_core, &in);
                for (int k = 0; k < in.nrows; k++)
                    for (int r = 0; r < nres; r++)
                        if (in.rows[k].x == res[r].x && in.rows[k].y == res[r].y) {
                            in.rows[k].resisted |= resk[r];
                            if (itemk[r])
                                in.rows[k].item = itemk[r];
                        }
            }
            /* a recorded move names the tile where the unit came out: it walked
               onto the other pad (TP1) */
            long mid;
            int mx, my;
            if (sscanf(in.line, "in move %ld %d %d", &mid, &mx, &my) == 3) {
                int pad = gc_tele_pad(&g_core, (GcPoint){ (int8_t)mx, (int8_t)my });
                const GcPawn *mp = gc_pawn_find(&g_core, (int32_t)mid);
                if (pad >= 0 && mp && (mp->pos.x != mx || mp->pos.y != my))
                    snprintf(in.line, sizeof in.line, "in move %ld %d %d", mid, g_core.tele[pad ^ 1].x, g_core.tele[pad ^ 1].y);
            }
            for (int k = 0; k < 3; k++) { /* T12c: Technician */
                GcPawn *pm = g_pskills[k] & (1u << 12) ? gc_pawn_find(&g_core, k) : NULL;
                if (pm)
                    pm->repairs = 1;
            }
            if (g_arrogant >= 0 && gc_pawn_find(&g_core, g_arrogant)) {
                gc_pawn_find(&g_core, g_arrogant)->arrogant = 1;
                gc_arrogance(&g_core);
            }
            g_have_before_end = 0;
            g_have_ice = strncmp(in.line, "in effect ", 10) == 0;
            if (g_have_ice)
                g_before_ice = g_core;
            /* a short enemy turn (no state, no turn event in the log): its
               start still counts, blocked spawns hurt their blockers (T10;
               2026-12-23: 33 of 33 mechs that lost 1 stood on a mark) */
            {
                int nt = 0, nteam = 0;
                if (sscanf(in.line, "in turn %d %d", &nt, &nteam) == 2 && nteam == GC_TEAM_PLAYER && nt >= 2 && g_core.team == GC_TEAM_PLAYER &&
                    g_core.turn == nt - 1)
                    gc_start_turn(&g_core, nt - 1, GC_TEAM_ENEMY);
            }
            if (strncmp(in.line, "in end_turn", 11) == 0) { /* the units off, nothing else yet */
                g_before_end = g_core;
                g_have_before_end = 1;
                for (int k = 0; k < g_before_end.pawn_count; k++)
                    if (g_before_end.pawns[k].team == GC_TEAM_PLAYER)
                        g_before_end.pawns[k].flags &= ~(uint32_t)GC_PAWN_ACTIVE;
            }
            int foes = 0, foes_after = 0;
            for (int k = 0; k < g_core.pawn_count; k++)
                foes += g_core.pawns[k].team == GC_TEAM_ENEMY && g_core.pawns[k].health > 0;
            /* a two-click weapon without a second tile (logs before recorder
               v62): the bot clicked the first target only, so no shot came; the
               log has the preview's rows (2026-12-23: the 142 differences of
               149 Double Shots; the target lives on in the next states). Not
               for a target that needs one click (Science_TC_Gravity; a guided
               missile that stops at once: logs 1483 to 1514) */
            char w2[3][32];
            int t3 = -1;
            int cw = -1, cx = -1, cy = -1;
            if (sscanf(in.line, "in attack %d %*s %*d %d %d %31s %31s %31s %d", &cw, &cx, &cy, w2[0], w2[1], w2[2], &t3) == 6 && strstr(w2[2], "_TC_") &&
                (!replay_second || replay_second(&g_core, cw, w2[2], (GcPoint){ (int8_t)cx, (int8_t)cy })))
                ;
            else if (apply_input(&g_core, &in) != 0) {
                fprintf(stderr, "%s: %s: input not applied: %s\n", path, mission, in.line);
                bad++;
            } else if (replay_after)
                replay_after(&g_core, &in);
            for (int k = 0; k < g_core.pawn_count; k++)
                foes_after += g_core.pawns[k].team == GC_TEAM_ENEMY && g_core.pawns[k].health > 0;
            {
                long who = -1;
                GcPawn *k = g_ko >= 0 && sscanf(in.line, "in attack %ld", &who) == 1 && who == g_ko ? gc_pawn_find(&g_core, g_ko) : NULL;
                if (k && k->health > 0 && foes_after < foes)
                    k->boosted = 1;
                g_landed = 0;
                for (int lk = 0; g_lander && lk < 3 && strncmp(in.line, "in deploy_end", 13) == 0; lk++) {
                    /* PS5: 1 damage beside its landing, not on buildings and
                       the player's units */
                    static const int8_t D[4][2] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } };
                    const GcPawn *ld = g_lander & (1 << lk) ? gc_pawn_find(&g_core, lk) : NULL;
                    GcDamage lr[4];
                    int nl = 0;
                    if (!g_landed)
                        g_no_land = g_core;
                    g_landed = 1;
                    for (int d = 0; ld && d < 4; d++) {
                        GcPoint lp = { (int8_t)(ld->pos.x + D[d][0]), (int8_t)(ld->pos.y + D[d][1]) };
                        int skip = !gc_in_board(&g_core, lp) || (gc_tile(&g_core, lp)->flags & GC_TILE_BUILDING);
                        for (int k2 = 0; k2 < g_core.pawn_count; k2++)
                            skip |= g_core.pawns[k2].team == GC_TEAM_PLAYER && gc_pawn_covers(&g_core.pawns[k2], lp);
                        if (skip)
                            continue;
                        memset(&lr[nl], 0, sizeof lr[nl]);
                        lr[nl].x = lp.x, lr[nl].y = lp.y, lr[nl].damage = 1, lr[nl].push = 4, lr[nl++].terrain = 10;
                    }
                    gc_apply_effect(&g_core, lr, nl);
                }
                /* the Mosquito's smoke comes when it queues its attack, not
                   with the attack (its script: a row outside the queue) */
                int qx, qy;
                const GcPawn *mq = sscanf(in.line, "in queue %ld %d %d", &who, &qx, &qy) == 3 ? gc_pawn_find(&g_core, (int32_t)who) : NULL;
                if (mq && strncmp(mq->type, "Mosquito", 8) == 0) {
                    GcDamage sm;
                    memset(&sm, 0, sizeof sm);
                    sm.x = (int8_t)qx, sm.y = (int8_t)qy, sm.push = 4, sm.terrain = 10, sm.smoke = 1;
                    gc_apply_effect(&g_core, &sm, 1);
                }
                if (g_carer >= 0 && sscanf(in.line, "in move %ld", &who) == 1 && who == g_carer)
                    gc_repair_beside(&g_core, g_carer);
            }
            if (strncmp(in.line, "in end_turn", 11) == 0)
                if (replay_tyrant && replay_tyrant(&g_core)) /* T13 */
                    gc_tyrant_hit(&g_core);
            /* T12e: turn 0 begins as an End Turn does (log 1837, Mission_Repair: 1 of 1;
               0 of 32 mechs without the skill in 11 battles) */
            if (strncmp(in.line, "in end_turn", 11) == 0 || strncmp(in.line, "in turn 0 6", 11) == 0)
                gc_technicians(&g_core);
            /* FN1: Mission_Final's script restores the volcano's four tiles on
               every frame (the live engine runs it, Board:IsDamaged): a hit
               there does nothing (corpus 2026-12-23: 12 of 12) */
            for (int k = 0; k < 4 && strcmp(mission, "Mission_Final") == 0; k++) {
                GcTile *v = gc_tile(&g_core, (GcPoint){ (int8_t)(k & 1), (int8_t)(k >> 1) });
                if (v && (v->terrain == 4 || v->terrain == 2)) {
                    v->terrain = 4;
                    v->health = 2;
                }
            }
            if (g_type_hook && strncmp(in.line, "in spawn ", 9) == 0) {
                g_type_hook(&g_core);
                GcPawn *np = gc_pawn_find(&g_core, in.spawn.id); /* T8c: the live engine knows the type before */
                if (np && (np->flags & GC_PAWN_FIRE_IMMUNE) && !(in.spawn.flags & GC_PAWN_FIRE))
                    np->flags &= ~(uint32_t)GC_PAWN_FIRE;
            }
            long done_id;
            if (replay_done && sscanf(in.line, "in done %ld", &done_id) == 1)
                replay_done(&g_core, (int32_t)done_id);
            {
                int rt, rm;
                g_ngone = 0;
                if (replay_turn && sscanf(in.line, "in turn %d %d", &rt, &rm) == 2) {
                    static GcState was;
                    was = g_core;
                    replay_turn(&g_core, rt, rm);
                    GcPawn *zo = g_zoltan >= 0 && rm == GC_TEAM_PLAYER && rt > 1 ? gc_pawn_find(&g_core, g_zoltan) : NULL;
                    if (zo && zo->health > 0 && !(zo->flags & GC_PAWN_DEAD))
                        zo->flags |= GC_PAWN_SHIELD;
                    for (int k = 0; k < 3 && rm == GC_TEAM_PLAYER; k++) { /* Opener 4, Finisher 5: Boost */
                        GcPawn *pm = g_pskills[k] ? gc_pawn_find(&g_core, k) : NULL;
                        if (!pm || pm->health <= 0 || (pm->flags & GC_PAWN_DEAD))
                            continue;
                        if (((g_pskills[k] & (1u << 4)) && rt == 1) || ((g_pskills[k] & (1u << 5)) && g_turn_limit > 0 && rt == g_turn_limit))
                            pm->boosted = 1;
                    }
                    for (int k = 0; k < was.pawn_count; k++)
                        if (g_ngone < 4 && !gc_pawn_find(&g_core, was.pawns[k].id))
                            g_gone[g_ngone++] = was.pawns[k];
                }
            }
            /* M1: the last player turn starts without spawn marks ('turnlimit N' header) */
            int tn = 0, tt = 0;
            if (g_turn_limit > 0 && strcmp(mission, "Mission_Final_Cave") != 0 && /* its IsFinalTurn is never true */
                sscanf(in.line, "in turn %d %d", &tn, &tt) == 2 && tt == GC_TEAM_PLAYER &&
                tn >= g_turn_limit)
                gc_clear_spawns(&g_core);
            snprintf(last_input, sizeof last_input, "%s", in.line);
            have_in = 0;
        }
        if (strncmp(line, "gridcore-state 1", 16) == 0) {
            GcParseError err;
            GcState *dst = started ? &g_rec : &g_core;
            size_t used = gc_state_read(dst, text + pos, len - pos, &err);
            CHECK(used != 0);
            if (!used)
                break;
            if (g_type_hook) { /* PN3: IsBoosted that comes from a live Raging Psion is not the unit's own Boost */
                static GcState typed;
                typed = *dst;
                g_type_hook(&typed);
                for (int k = 0; k < typed.pawn_count; k++)
                    if (gc_psion_bonus(&typed, GC_PSION_BOOST, &typed.pawns[k]))
                        dst->pawns[k].boosted = 0;
            }
            if (!started) {
                g_core.item_kind = (int8_t)g_item_kind;
                set_tele(&g_core);
                GcPawn *side = g_sidestep >= 0 ? gc_pawn_find(&g_core, g_sidestep) : NULL;
                if (side)
                    side->flags |= GC_PAWN_SIDESTEP;
                if (g_type_hook)
                    g_type_hook(&g_core);
                if (g_lava_hook)
                    g_lava_hook(&g_core, g_map); /* L1: the map's lava tiles */
            }
            if (started) {
                char msg[160];
                checks++;
                /* Mission_Reactivation:NextTurn thaws two random units at each
                   enemy turn (L2): which two, from the recording */
                if (strcmp(mission, "Mission_Reactivation") == 0 && sscanf(last_input, "in turn %*d %d", &(int){ 0 }) == 1 &&
                    last_input[strlen(last_input) - 1] == '6') {
                    int nth = 0;
                    for (int k = 0; k < g_rec.pawn_count && nth < 2; k++) {
                        const GcPawn *r = &g_rec.pawns[k];
                        GcPawn *c = gc_pawn_find(&g_core, r->id);
                        if (!c || !(c->flags & GC_PAWN_FROZEN) || (r->flags & GC_PAWN_FROZEN) || r->health != c->health)
                            continue;
                        c->flags = (c->flags & ~(uint32_t)(GC_PAWN_FROZEN | GC_PAWN_ACTIVE)) | (r->flags & GC_PAWN_ACTIVE);
                        gc_tile(&g_core, c->pos)->flags &= (uint16_t)~GC_TILE_FROZEN;
                        nth++;
                    }
                }
                /* G2: a living building that a row of ice left free: resisted */
                if (strncmp(last_input, "in effect ", 10) == 0)
                    for (int k = 0; k < g_core.width * g_core.height; k++) {
                        GcTile *c = &g_core.tiles[k];
                        if ((c->flags & GC_TILE_BUILDING) && c->health > 0 && (c->flags & GC_TILE_FROZEN) && !(g_rec.tiles[k].flags & GC_TILE_FROZEN) &&
                            g_rec.tiles[k].health == c->health && g_have_ice && !(g_before_ice.tiles[k].flags & GC_TILE_FROZEN))
                            c->flags &= (uint16_t)~GC_TILE_FROZEN;
                    }
                /* a Blob explodes in its own attack, which the log does not
                   name (2026-12-23: 0 lines): when the recording has it no
                   more after an enemy attack, its attack runs here; a building
                   that the recording shows unhurt resisted (L3) */
                for (int k = 0; replay_blob && k < g_core.pawn_count; k++) {
                    const GcPawn *bl = &g_core.pawns[k];
                    static GcDamage br[64];
                    if ((strcmp(bl->type, "Blob1") && strcmp(bl->type, "Blob2")) || bl->health <= 0 || gc_pawn_find(&g_rec, bl->id) ||
                        (strncmp(last_input, "in exec", 7) && strncmp(last_input, "in end_turn", 11) && strncmp(last_input, "in effect", 9) &&
                         (strncmp(last_input, "in spawn", 8) || !strstr(last_input, " Train_Damaged "))))
                        continue;
                    int32_t bid = bl->id;
                    int nb = replay_blob(&g_core, bid, br, 64);
                    for (int r = 0; r < nb && strncmp(last_input, "in spawn", 8) == 0; r++) {
                        const GcPawn *tr = gc_pawn_at(&g_core, (GcPoint){ br[r].x, br[r].y });
                        if (tr && strcmp(tr->type, "Train_Damaged") == 0) { /* it is there because of this explosion */
                            br[r] = br[--nb];
                            r--;
                        }
                    }
                    for (int r = 0; r < nb; r++) {
                        GcPoint bp = { br[r].x, br[r].y };
                        if (gc_in_board(&g_core, bp) && (gc_tile(&g_core, bp)->flags & GC_TILE_BUILDING) &&
                            gc_tile(&g_core, bp)->health == gc_tile(&g_rec, bp)->health)
                            br[r].resisted = 1;
                    }
                    if (nb > 0)
                        gc_apply_effect(&g_core, br, nb);
                    k = -1; /* the list changed; each Blob of it is gone now */
                    if (gc_pawn_find(&g_core, bid))
                        break;
                }
                /* both abilities cost reactor power and the log does not say if
                   the player paid it: that one fact comes from the recording */
                if (g_postmove >= 0) {
                    long who = -1;
                    GcPawn *pm = gc_pawn_find(&g_core, g_postmove);
                    const GcPawn *pr = gc_pawn_find(&g_rec, g_postmove);
                    if (pm && pr && sscanf(last_input, "in attack %ld", &who) == 1 && who == g_postmove)
                        pm->flags = (pm->flags & ~(uint32_t)GC_PAWN_ACTIVE) | (pr->flags & GC_PAWN_ACTIVE);
                }
                if (g_landed) {
                    int with = 0, without = 0;
                    for (int k = 0; k < g_core.width * g_core.height; k++) {
                        with += g_core.tiles[k].terrain != g_rec.tiles[k].terrain || g_core.tiles[k].health != g_rec.tiles[k].health || g_core.tiles[k].flags != g_rec.tiles[k].flags;
                        without += g_no_land.tiles[k].terrain != g_rec.tiles[k].terrain || g_no_land.tiles[k].health != g_rec.tiles[k].health || g_no_land.tiles[k].flags != g_rec.tiles[k].flags;
                    }
                    for (int k = 0; k < g_rec.pawn_count; k++) {
                        const GcPawn *r = &g_rec.pawns[k], *a = gc_pawn_find(&g_core, r->id), *b = gc_pawn_find(&g_no_land, r->id);
                        with += !a || a->health != r->health;
                        without += !b || b->health != r->health;
                    }
                    if (without < with)
                        g_core = g_no_land;
                    g_landed = 0;
                }
                static GcState cmp; /* the core state without core-only flags */
                cmp = g_core;
                for (int k = 0; k < cmp.pawn_count; k++)
                {
                    cmp.pawns[k].flags &= ~(uint32_t)GC_PAWN_CORE_ONLY;
                    const GcPawn *r = gc_pawn_find(&g_rec, cmp.pawns[k].id);
                    if (r && !(r->flags & GC_PAWN_FIRE_IMMUNE)) /* a type property (g_type_hook) */
                        cmp.pawns[k].flags &= ~(uint32_t)GC_PAWN_FIRE_IMMUNE;
                }
                for (int k = 0; k < g_ngone; k++)
                    if (gc_pawn_find(&g_rec, g_gone[k].id) && !gc_pawn_find(&cmp, g_gone[k].id))
                        gc_pawn_add(&cmp, &g_gone[k]);
                GcPawn *cs = g_sidestep >= 0 ? gc_pawn_find(&cmp, g_sidestep) : NULL;
                const GcPawn *rs = g_sidestep >= 0 ? gc_pawn_find(&g_rec, g_sidestep) : NULL;
                if (cs && rs && !(rs->flags & GC_PAWN_SIDESTEP)) /* the header's flag, not in the recorded states */
                    cs->flags &= ~(uint32_t)GC_PAWN_SIDESTEP;
                /* the state of the last input before End Turn is recorded
                   after End Turn deactivated the player's units (2026-12-19:
                   76 of 81 'active' misses after a move were the mech's last
                   action before End Turn): their active flag is not compared */
                {
                    const char *nx = strstr(text + pos, "\nin ");
                    if (nx && strncmp(nx + 1, "in end_turn", 11) == 0)
                        for (int k = 0; k < cmp.pawn_count; k++) {
                            const GcPawn *r = gc_pawn_find(&g_rec, cmp.pawns[k].id);
                            if (r && cmp.pawns[k].team == GC_TEAM_PLAYER)
                                cmp.pawns[k].flags = (cmp.pawns[k].flags & ~(uint32_t)GC_PAWN_ACTIVE) | (r->flags & GC_PAWN_ACTIVE);
                        }
                }
                /* a frozen enemy does not act (F7), and when its active flag
                   goes says only when the state was written: the enemies before
                   the first actor have had their turn (2026-12-22): taken from
                   the recording */
                for (int k = 0; k < cmp.pawn_count; k++) {
                    const GcPawn *r = gc_pawn_find(&g_rec, cmp.pawns[k].id);
                    GcPawn *c = gc_pawn_find(&g_core, cmp.pawns[k].id);
                    if (r && c && r->team == GC_TEAM_ENEMY && (r->flags & c->flags & GC_PAWN_FROZEN)) {
                        c->flags = (c->flags & ~(uint32_t)GC_PAWN_ACTIVE) | (r->flags & GC_PAWN_ACTIVE);
                        cmp.pawns[k].flags = (cmp.pawns[k].flags & ~(uint32_t)GC_PAWN_ACTIVE) | (r->flags & GC_PAWN_ACTIVE);
                    }
                }
                /* T12c: the first state after End Turn can come just before the
                   Technician's repair (log 1391); the next state has it */
                for (int k = 0; k < cmp.pawn_count && strncmp(last_input, "in end_turn", 11) == 0; k++) {
                    const GcPawn *r = gc_pawn_find(&g_rec, cmp.pawns[k].id);
                    if (r && cmp.pawns[k].repairs && r->health == cmp.pawns[k].health - 1)
                        cmp.pawns[k].health = r->health;
                }
                int same = gc_state_diff(&g_rec, &cmp, msg, sizeof msg) == 0;
                /* the first state after End Turn can come from the same frame,
                   before the fire's damage (T9); the next state has it
                   (2026-12-23: 45 of the 90 End Turn misses). The core keeps
                   its own state, so the damage is checked there */
                if (!same && g_have_before_end && strncmp(last_input, "in end_turn", 11) == 0) {
                    char none[160];
                    for (int k = 0; k < g_before_end.pawn_count; k++) {
                        GcPawn *q = &g_before_end.pawns[k];
                        const GcPawn *r = gc_pawn_find(&g_rec, q->id);
                        q->flags &= ~(uint32_t)GC_PAWN_CORE_ONLY;
                        if (r && !(r->flags & GC_PAWN_FIRE_IMMUNE))
                            q->flags &= ~(uint32_t)GC_PAWN_FIRE_IMMUNE;
                        if (r && !(r->flags & GC_PAWN_SIDESTEP))
                            q->flags &= ~(uint32_t)GC_PAWN_SIDESTEP;
                    }
                    same = gc_state_diff(&g_rec, &g_before_end, none, sizeof none) == 0;
                }
                if (!same && next_action_matches(text + pos + used)) {
                    same = 1;
                    g_late_lines++;
                }
                count_kind(last_input, same);
                if (same) {
                    match++;
                } else {
                    fprintf(stderr, "%s: %s: check %ld after '%s': %s\n", path, mission, seq, last_input, msg);
                    if (getenv("GRIDCORE_DIFF_ALL"))
                        print_all_differences(&in, &g_rec, &cmp);
                    if (!first_diff)
                        first_diff = checks;
                    if (!g_resync)
                        break;
                    for (int k = 0; k < g_rec.pawn_count; k++) { /* keep the core-only flags */
                        const GcPawn *c = gc_pawn_find(&g_core, g_rec.pawns[k].id);
                        if (c) {
                            g_rec.pawns[k].flags |= c->flags & (GC_PAWN_CORE_ONLY | GC_PAWN_SIDESTEP);
                            g_rec.pawns[k].boosted |= c->boosted; /* logs before recorder v55 have no Boost */
                            g_rec.pawns[k].queue_dir = c->queue_dir; /* G7 6a: core only */
                            g_rec.pawns[k].queue_seq = c->queue_seq; /* M1: core only */
                            g_rec.pawns[k].last_target = c->last_target;
                            g_rec.pawns[k].psion_free = c->psion_free; /* M1 P1c: core only */
                            g_rec.pawns[k].psion = c->psion;
                            g_rec.pawns[k].flags |= c->flags & GC_PAWN_FIRE_IMMUNE;
                        }
                    }
                    g_rec.queue_next = g_core.queue_next;
                    g_rec.item_kind = g_core.item_kind; /* M1: not in the state text */
                    memcpy(g_rec.tele, g_core.tele, sizeof g_rec.tele); /* TP1 */
                    g_rec.tele_count = g_core.tele_count;
                    g_rec.lava = g_core.lava; /* L1: core only */
                    g_core = g_rec;
                }
            }
            started = 1;
            pos += used;
            continue;
        }
        if (strncmp(line, "mission ", 8) == 0) {
            snprintf(mission, sizeof mission, "%s", line + 8);
            g_item_kind = g_item_kind_hook ? g_item_kind_hook(mission) : 0;
            g_squad_set = 0;
            g_map[0] = 0;
            g_turn_limit = 0;
            g_ntele = 0;
            g_lander = 0;
            g_sidestep = g_postmove = g_zoltan = g_arrogant = g_ko = g_carer = -1;
            memset(g_pskills, 0, sizeof g_pskills);
            g_structures = find_structures(text);
            g_ngoals = 0;
        } else if (strncmp(line, "goal ", 5) == 0) {
            ReplayGoal g;
            if (g_ngoals < 8 && sscanf(line + 5, "%d %d %63s", &g.rep, &g.potential, g.text) == 3)
                g_goals[g_ngoals++] = g;
        } else if (strncmp(line, "pilot ", 6) == 0) {
            /* the first battle after a game start has no pilot flags in its
               states: the Sidestep pilot (Pilot_Leader, skill Shifty; 46 of 47
               mechs that stayed active after their attack) from the header */
            int slot;
            char who[32];
            if (sscanf(line + 6, "%d %31s", &slot, who) == 2 && slot >= 0 && slot < 3 && strcmp(who, "Pilot_Leader") == 0)
                g_sidestep = slot;
            /* PS3 Post_Move: active after its attack too, the same flag */
            if (sscanf(line + 6, "%d %31s", &slot, who) == 2 && slot >= 0 && slot < 3 && strcmp(who, "Pilot_Aquatic") == 0)
                g_postmove = slot;
            if (sscanf(line + 6, "%d %31s", &slot, who) == 2 && slot >= 0 && slot < 3 && strcmp(who, "Pilot_Warrior") == 0)
                g_lander |= 1 << slot;
            if (sscanf(line + 6, "%d %31s", &slot, who) == 2 && slot >= 0 && slot < 3 && strcmp(who, "Pilot_Zoltan") == 0)
                g_zoltan = slot;
            if (sscanf(line + 6, "%d %31s", &slot, who) == 2 && slot >= 0 && slot < 3) {
                if (strcmp(who, "Pilot_Arrogant") == 0)
                    g_arrogant = slot;
                else if (strcmp(who, "Pilot_Chemical") == 0)
                    g_ko = slot;
                else if (strcmp(who, "Pilot_Caretaker") == 0)
                    g_carer = slot;
            }
        } else if (strncmp(line, "pskills ", 8) == 0) {
            int slot, a = 0, b = 0;
            int nf = sscanf(line + 8, "%d %d %d", &slot, &a, &b);
            if (nf >= 2 && slot >= 0 && slot < 3 && a > 0 && a < 32 && b >= 0 && b < 32)
                g_pskills[slot] = (1u << a) | (nf > 2 ? 1u << b : 0);
        } else if (strncmp(line, "map ", 4) == 0) {
            snprintf(g_map, sizeof g_map, "%s", line + 4);
        } else if (strncmp(line, "msetup ", 7) == 0) {
            /* the whole line (line[] holds 160 characters; 2026-12-19: the
               Environment field is further on, so no mission had one here) */
            char whole[4096];
            snprintf(whole, sizeof whole, "%.*s", (int)(n < sizeof whole ? n : sizeof whole - 1), text + pos);
            const char *e = strstr(whole, "Environment=\"");
            char env[64] = "";
            if (e)
                sscanf(e + 13, "%63[^\"]", env);
            /* the logs of recorder 62 without the API trace have no structure
               lines; the mission's own place is in its table */
            const char *as = strstr(whole, "AssetLoc={");
            int ax, ay;
            if (as && sscanf(as + 10, "%d,%d", &ax, &ay) == 2 && ax >= 0 && ay >= 0 && ax < GC_BOARD_MAX && ay < GC_BOARD_MAX)
                g_structures |= (uint64_t)1 << (ay * GC_BOARD_MAX + ax);
            const char *tp = strstr(whole, "GridcoreTele={");
            g_ntele = tp ? sscanf(tp + 14, "%d,%d,%d,%d,%d,%d,%d,%d", &g_tele[0], &g_tele[1], &g_tele[2], &g_tele[3],
                                  &g_tele[4], &g_tele[5], &g_tele[6], &g_tele[7]) : 0;
        } else if (strncmp(line, "turnlimit ", 10) == 0) {
            g_turn_limit = atoi(line + 10);
        } else if (strncmp(line, "structure ", 10) == 0) {
            int sx, sy; /* M1: the mission's structures (header) */
            char rubble[24], asset[32];
            /* a line can be left over from an earlier map of the log (the
               converter keeps old AddUniqueBuilding calls): a structure never
               becomes rubble (2026-12-23: 190 of 190 assets), an old line's
               building does (37 of 101) */
            int ok = sscanf(line + 10, "%d %d", &sx, &sy) == 2 && sx >= 0 && sy >= 0 && sx < GC_BOARD_MAX && sy < GC_BOARD_MAX;
            if (ok) {
                snprintf(rubble, sizeof rubble, "\ntile %d %d 2 ", sx, sy);
                snprintf(asset, sizeof asset, "AssetLoc={%d,%d}", sx, sy);
            }
            if (ok && (strstr(text, asset) || !strstr(text, rubble)))
                g_structures |= (uint64_t)1 << (sy * GC_BOARD_MAX + sx);
        } else if (strncmp(line, "squad", 5) == 0 && (line[5] == ' ' || line[5] == 0)) {
            snprintf(g_squad, sizeof g_squad, "%s", line[5] ? line + 6 : "");
            g_squad_set = 1;
        } else if (strncmp(line, "check ", 6) == 0)
            seq = strtol(line + 6, NULL, 10);
        else if (strncmp(line, "in ", 3) == 0) {
            memset(&in, 0, sizeof in);
            in.ntargeted = -1;
            in.nmarks = -1;
            in.sector = -1;
            gc_input_begin(&gin, line);
            memcpy(in.line, gin.line, sizeof in.line);
            in.spawn = gin.spawn;
            have_in = 1;
        } else if (have_in && gc_input_add_line(&gin, line)) {
            /* fx, qfx, fxx, qfxx, maxhp, extra (core/gc_replay.c) */
            in.nrows = gin.nrows;
            memcpy(in.rows, gin.rows, sizeof in.rows);
            in.spawn = gin.spawn;
        } else if (have_in && strncmp(line, "env ", 4) == 0) {
            snprintf(in.env, sizeof in.env, "%.*s", (int)(n - 4), text + pos + 4); /* longer than 'line' */
        } else if (have_in && strncmp(line, "mfields ", 8) == 0) {
            snprintf(in.mfields, sizeof in.mfields, "%.*s", (int)(n - 8), text + pos + 8);
        } else if (have_in && strncmp(line, "mhook ", 6) == 0) {
            snprintf(in.mhook, sizeof in.mhook, "%.*s", (int)(n - 6), text + pos + 6);
        } else if (have_in && strncmp(line, "targeted", 8) == 0) {
            const char *c = line + 8;
            int x, y, k;
            in.ntargeted = 0;
            while (in.ntargeted < 64 && sscanf(c, "%d %d%n", &x, &y, &k) == 2) {
                in.targeted[in.ntargeted++] = (GcPoint){ (int8_t)x, (int8_t)y };
                c += k;
            }
        } else if (have_in && strncmp(line, "hooksector ", 11) == 0) {
            int used = 0;
            if (sscanf(line + 11, "%d %d %n", &in.sector, &in.difficulty, &used) != 2 || !used)
                in.sector = -1;
            else /* GAME is longer than 'line' */
                snprintf(in.game, sizeof in.game, "%.*s", (int)(n - 11 - used), text + pos + 11 + used);
        } else if (have_in && strncmp(line, "spawnmarks", 10) == 0) {
            const char *c = line + 10;
            int x, y, k;
            in.nmarks = 0;
            while (in.nmarks < 64 && sscanf(c, "%d %d%n", &x, &y, &k) == 2) {
                in.marks[in.nmarks++] = (GcPoint){ (int8_t)x, (int8_t)y };
                c += k;
            }
        } else if (have_in && strncmp(line, "after ", 6) == 0) {
            snprintf(in.after, sizeof in.after, "%.*s", (int)(n - 6), text + pos + 6);
        } else if (have_in && strncmp(line, "block ", 6) == 0 && in.nblocks < 64) {
            int *b = in.blocks[in.nblocks];
            if (sscanf(line, "block %d %d %d", &b[0], &b[1], &b[2]) == 3)
                in.nblocks++;
        }
        pos += n + 1;
    }
    if (!g_resync) /* committed replays (tests/fixtures, .replay files) must be exact */
        CHECK(!first_diff && !bad);
    g_missions++;
    g_checks += checks;
    g_match += match;
    if (!first_diff && !bad)
        g_exact++;
    if (first_diff)
        printf("%s: %s: %d checks, %d match, first difference at check %d\n", path, mission, checks, match,
               first_diff);
    else
        printf("%s: %s: %d checks, %d match, %s\n", path, mission, checks, match,
               bad ? "inputs not applied" : "exact");
    free(text);
}

#endif
