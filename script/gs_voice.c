#include "gs_voice.h"

#include <stdio.h>
#include <string.h>

/* personalities/dialogs.lua, VE_Info: names, odds and casts */
static const GsVoiceRow ROWS[] = {
    { "VekKilled", 20, "VekKilled_Self", "VekKilled_Obs", 0 },
    { "BotKilled", 20, "BotKilled_Self", "BotKilled_Obs", 0 },
    { "VekKilled_Enemy", 50, NULL, "VekKilled_Vek", 0 },
    { "DoubleVekKill", 50, "DoubleVekKill_Self", "DoubleVekKill_Obs", 0 },
    { "DoubleVekKill_Enemy", 50, NULL, "DoubleVekKill_Vek", 0 },
    { "BldgDamaged", 75, "Bldg_Destroyed_Self", "Bldg_Destroyed_Obs", 0 },
    { "BldgDamaged_Enemy", 50, NULL, "Bldg_Destroyed_Vek", 0 },
    { "MntDestroyed", 25, "MntDestroyed_Self", "MntDestroyed_Obs", 0 },
    { "MntDestroyed_Enemy", 25, NULL, "MntDestroyed_Vek", 0 },
    { "Mech_WebBlocked", 100, "Mech_Webbed", NULL, 0 },
    { "Mech_Webbed", 50, NULL, NULL, 0 },
    { "Mech_Shielded", 20, NULL, NULL, 0 },
    { "Mech_Repaired", 75, NULL, NULL, 0 },
    { "Mech_ShieldDown", 50, NULL, NULL, 0 },
    { "Emerge_Detected", 3, NULL, NULL, 0 },
    { "Emerge_FailedMech", 20, NULL, NULL, 0 },
    { "Emerge_FailedVek", 3, NULL, NULL, 0 },
    { "Emerge_Success", 3, NULL, NULL, 0 },
    { "Vek_Drown", 50, NULL, NULL, 0 },
    { "Vek_Fall", 50, NULL, NULL, 0 },
    { "Vek_Smoke", 10, NULL, NULL, 0 },
    { "Vek_Frozen", 35, NULL, NULL, 0 },
    { "MissionEnd_Retreat", 50, NULL, NULL, 0 },
    { "MissionEnd_Dead", 75, NULL, NULL, 0 },
    { "Gamestart_Alien", 100, "Gamestart", "FTL_Start", 1 },
    { "PodDetected", 100, "PodIncoming", "PodResponse", 1 },
    { "PodDestroyed", 100, NULL, "PodDestroyed_Obs", 0 },
    { "PodCollected", 100, "PodCollected_Self", NULL, 0 },
    { "Pilot_Level", 100, "Pilot_Level_Self", "Pilot_Level_Obs", 0 },
    { "Gameover", 100, "Gameover_Start", "Gameover_Response", 1 },
    { "PilotDeath", 100, "Death_Main", "Death_Response", 0 },
    { "PilotDeath_Hospital", 100, NULL, "Death_Response_Medical", 0 },
    { "PilotDeath_AI", 100, NULL, "Death_Response_AI", 0 },
    { "Mission_Freeze_Mines_Vek", 30, NULL, NULL, 0 },
    { "Mission_Mines_Vek", 30, NULL, NULL, 0 },
    { "Mission_Satellite_Imminent", 30, NULL, NULL, 0 },
    { "Mission_Satellite_Launch", 30, NULL, NULL, 0 },
    { "Mission_Cataclysm_Falling", 30, NULL, NULL, 0 },
    { "Mission_Terraform_Attacks", 30, NULL, NULL, 0 },
    { "Mission_Airstrike_Incoming", 30, NULL, NULL, 0 },
    { "Mission_Lightning_Strike_Vek", 30, NULL, NULL, 0 },
    { "Mission_Factory_Spawning", 30, NULL, NULL, 0 },
    { "Mission_Reactivation_Thawed", 30, NULL, NULL, 0 },
    { "Mission_SnowStorm_FrozenVek", 30, NULL, NULL, 0 },
    { "Mission_SnowStorm_FrozenMech", 75, NULL, NULL, 0 },
    { "Mission_Disposal_Activated", 30, NULL, NULL, 0 },
    { "Mission_Barrels_Destroyed", 30, NULL, NULL, 0 },
    { "Mission_Teleporter_Mech", 30, NULL, NULL, 0 },
    { "Mission_Belt_Mech", 30, NULL, NULL, 0 },
    { "Mission_Wind_Mech", 30, NULL, NULL, 0 },
    { "Mission_Trapped_Triggered", 30, NULL, NULL, 0 },
    { "Mission_Civilians_OutOfGas", 50, NULL, NULL, 0 },
    { "Mission_Civilians_Drive", 50, NULL, NULL, 0 },
};

GsVoiceRow gs_voice_row(const char *id)
{
    for (size_t i = 0; i < sizeof ROWS / sizeof ROWS[0]; i++)
        if (strcmp(ROWS[i].id, id) == 0) {
            GsVoiceRow r = ROWS[i];
            if (!r.main && !r.other)
                r.main = ROWS[i].id;
            return r;
        }
    return (GsVoiceRow){ id, 100, id, NULL, 0 };
}

void gs_voice_snap(GsVoiceSnap *s, const GcState *st)
{
    memset(s, 0, sizeof *s);
    s->turn = (int16_t)st->turn;
    s->power = (int16_t)st->power;
    s->w = (int8_t)st->width;
    s->h = (int8_t)st->height;
    for (int i = 0; i < st->pawn_count && i < GS_VOICE_PAWNS; i++) {
        const GcPawn *p = &st->pawns[i];
        s->p[i].id = p->id;
        s->p[i].flags = p->flags;
        s->p[i].health = p->health;
        s->p[i].team = p->team;
        s->p[i].x = p->pos.x;
        s->p[i].y = p->pos.y;
        snprintf(s->p[i].type, sizeof s->p[i].type, "%s", p->type);
        s->n = (int16_t)(i + 1);
    }
    for (int i = 0; i < st->width * st->height; i++) {
        s->t[i].flags = st->tiles[i].flags;
        s->t[i].terrain = st->tiles[i].terrain;
        s->t[i].health = st->tiles[i].health;
        s->t[i].pad = (int8_t)(gc_tele_pad(st, (GcPoint){ (int8_t)(i % st->width), (int8_t)(i / st->width) }) + 1);
    }
}

int gs_voice_same(const GsVoiceSnap *s, const GcState *st)
{
    if (s->turn != st->turn || s->power != st->power || s->n != st->pawn_count)
        return 0;
    for (int i = 0; i < s->n; i++) {
        const GcPawn *p = &st->pawns[i];
        if (s->p[i].id != p->id || s->p[i].flags != p->flags || s->p[i].health != p->health || s->p[i].x != p->pos.x ||
            s->p[i].y != p->pos.y)
            return 0;
    }
    for (int i = 0; i < st->width * st->height; i++)
        if (s->t[i].flags != st->tiles[i].flags || s->t[i].terrain != st->tiles[i].terrain || s->t[i].health != st->tiles[i].health)
            return 0;
    return 1;
}

static int find(const GsVoiceSnap *s, int32_t id)
{
    for (int i = 0; i < s->n; i++)
        if (s->p[i].id == id)
            return i;
    return -1;
}

static int tile(const GsVoiceSnap *s, int x, int y)
{
    return x >= 0 && y >= 0 && x < s->w && y < s->h ? y * s->w + x : -1;
}

typedef struct {
    GsVoiceEv *out;
    int cap, n;
} List;

static void add(List *l, const char *id, int who)
{
    if (l->n >= l->cap)
        return;
    snprintf(l->out[l->n].id, sizeof l->out[l->n].id, "%s", id);
    l->out[l->n++].who = who;
}

enum { T_MOUNTAIN = 4, T_WATER = 3, T_HOLE = 9 };

int gs_voice_events(const GsVoiceSnap *a, const GsVoiceSnap *b, const GsVoiceCtx *cx, GsVoiceEv *out, int cap)
{
    List l = { out, cap, 0 };
    const char *mis = cx->mission ? cx->mission : "";
    int mech_attacker = cx->attacker >= 0 && cx->attacker < 3;
    if (b->turn < a->turn || a->w != b->w || a->h != b->h || b->power > a->power + 3)
        return 0;
    for (int i = 0; i < b->n; i++) { /* a mech lives again: a reset */
        int j = find(a, b->p[i].id);
        if (j >= 0 && b->p[i].id < 3 && a->p[j].health <= 0 && b->p[i].health > 0)
            return 0;
    }
    /* the grid: 170 of 202 changes from 3 or more to 2 or less */
    if (a->power > 2 && b->power <= 2 && b->power > 0)
        add(&l, "PowerCritical", -1);

    int mines = 0;
    for (int i = 0; i < a->n; i++) {
        int j = find(b, a->p[i].id), team6 = a->p[i].team == GC_TEAM_ENEMY, was = a->p[i].health > 0 && !(a->p[i].flags & GC_PAWN_DEAD);
        int lives = j >= 0 && b->p[j].health > 0 && !(b->p[j].flags & GC_PAWN_DEAD);
        if (!was)
            continue;
        if (a->p[i].id >= 0 && a->p[i].id < 3) {
            if (!lives)
                continue; /* PilotDeath: the caller knows the pilot */
            /* 378 of 636; a kill in the same attack speaks in its place */
            if (a->p[i].health > 1 && b->p[j].health == 1)
                add(&l, "Mech_LowHealth", (int)a->p[i].id);
            if ((a->p[i].flags & GC_PAWN_SHIELD) && !(b->p[j].flags & GC_PAWN_SHIELD)) /* 351 of 352 */
                add(&l, "Mech_ShieldDown", (int)a->p[i].id);
            if (!(a->p[i].flags & GC_PAWN_SHIELD) && (b->p[j].flags & GC_PAWN_SHIELD)) /* 339 of 341 */
                add(&l, "Mech_Shielded", (int)a->p[i].id);
            if (cx->env && !(a->p[i].flags & GC_PAWN_FROZEN) && (b->p[j].flags & GC_PAWN_FROZEN))
                add(&l, "Mission_SnowStorm_FrozenMech", (int)a->p[i].id);
            { /* it moved and stands on a teleporter: it came through (47 events in 400 logs) */
                int pad = tile(b, b->p[j].x, b->p[j].y);
                if (pad >= 0 && b->t[pad].pad > 0 && (a->p[i].x != b->p[j].x || a->p[i].y != b->p[j].y))
                    add(&l, "Mission_Teleporter_Mech", (int)a->p[i].id);
            }
            if (cx->env && (a->p[i].x != b->p[j].x || a->p[i].y != b->p[j].y)) {
                if (strncmp(mis, "Mission_Belt", 12) == 0)
                    add(&l, "Mission_Belt_Mech", (int)a->p[i].id);
                if (strcmp(mis, "Mission_Wind") == 0)
                    add(&l, "Mission_Wind_Mech", (int)a->p[i].id);
            }
            continue;
        }
        /* the mission's own units */
        if (strncmp(a->p[i].type, "Train_", 6) == 0) {
            int damaged = strstr(a->p[i].type, "Damaged") != NULL;
            if (!damaged && !lives) {
                int d = -1;
                for (int k = 0; k < b->n; k++)
                    if (strncmp(b->p[k].type, "Train_", 6) == 0 && strstr(b->p[k].type, "Damaged") && b->p[k].health > 0)
                        d = k;
                add(&l, d >= 0 ? "Mission_Train_TrainStopped" : "Mission_Train_TrainDestroyed", -1);
            } else if (damaged && !lives)
                add(&l, "Mission_Train_TrainDestroyed", -1);
        }
        if (!lives && j >= 0) {
            static const char *const own[][2] = { { "SatelliteRocket", "Mission_Satellite_Destroyed" }, { "Dam_Pawn", "Mission_Dam_Destroyed" } };
            for (int k = 0; k < 2; k++)
                if (strcmp(a->p[i].type, own[k][0]) == 0)
                    add(&l, own[k][1], -1);
        }
        if (j < 0 && strcmp(a->p[i].type, "SatelliteRocket") == 0)
            add(&l, "Mission_Satellite_Launch", -1);
        if (!lives && strcmp(a->p[i].type, "Terraformer") == 0)
            add(&l, "Mission_Terraform_Destroyed", -1);
        if (!lives && strcmp(a->p[i].type, "Disposal_Unit") == 0)
            add(&l, "Mission_Disposal_Destroyed", -1);
        if (!team6)
            continue;
        /* a Vek on a mine (39 of 60 freeze, 29 of 44 kill in the same state) */
        int at = j >= 0 ? tile(b, b->p[j].x, b->p[j].y) : tile(a, a->p[i].x, a->p[i].y);
        int mine = 0;
        if (at >= 0 && (a->t[at].flags & GC_TILE_ITEM) && !(b->t[at].flags & GC_TILE_ITEM))
            mine = 1;
        if (lives && !(a->p[i].flags & GC_PAWN_FROZEN) && (b->p[j].flags & GC_PAWN_FROZEN)) {
            if (mine)
                add(&l, "Mission_Freeze_Mines_Vek", -1);
            else if (cx->env && !mines++)
                add(&l, "Mission_SnowStorm_FrozenVek", -1);
        }
        if (!lives && mine)
            add(&l, "Mission_Mines_Vek", -1);
        /* smoke that comes on a Vek, or a Vek that is moved into it by an attack */
        if (lives && at >= 0 && cx->attacker >= 0 && (b->t[at].flags & GC_TILE_SMOKE)) {
            int from = tile(a, a->p[i].x, a->p[i].y);
            if (from >= 0 && !(a->t[from].flags & GC_TILE_SMOKE))
                add(&l, "Vek_Smoke", mech_attacker ? cx->attacker : -1);
        }
    }

    { /* the final bomb is lost and a new one comes (7 of 7) */
        int old = 0, fresh = 0;
        for (int i = 0; i < a->n; i++)
            old |= strcmp(a->p[i].type, "BigBomb") == 0 && a->p[i].health > 0 && find(b, a->p[i].id) < 0;
        for (int i = 0; i < b->n; i++)
            fresh |= strcmp(b->p[i].type, "BigBomb") == 0 && find(a, b->p[i].id) < 0;
        if (old && fresh)
            add(&l, "MissionFinal_BombDestroyed", GS_VOICE_CEO);
    }

    int killed = 0;
    for (int i = 0; i < a->n; i++) {
        int j = find(b, a->p[i].id);
        if (a->p[i].team == GC_TEAM_ENEMY && a->p[i].health > 0 && !(a->p[i].flags & GC_PAWN_DEAD) &&
            (j >= 0 && (b->p[j].health <= 0 || (b->p[j].flags & GC_PAWN_DEAD))))
            killed++;
    }
    if (killed && cx->env && strcmp(mis, "Mission_Lightning") == 0)
        add(&l, "Mission_Lightning_Strike_Vek", -1);
    else if (killed && cx->attacker < 0 && !cx->env) /* a Vek killed another */
        add(&l, killed > 1 ? "DoubleVekKill_Enemy" : "VekKilled_Enemy", -1);

    int bld = 0, mnt = 0, hole = 0, spawn = 0;
    for (int i = 0; i < a->w * a->h; i++) {
        if ((a->t[i].flags & GC_TILE_BUILDING) && b->t[i].health < a->t[i].health)
            bld++;
        if (a->t[i].terrain == T_MOUNTAIN && b->t[i].terrain != T_MOUNTAIN && b->t[i].terrain != T_HOLE && b->t[i].terrain != T_WATER)
            mnt++;
        if (a->t[i].terrain != T_HOLE && b->t[i].terrain == T_HOLE)
            hole++;
        if (!(a->t[i].flags & GC_TILE_SPAWNING) && (b->t[i].flags & GC_TILE_SPAWNING))
            spawn++;
    }
    if (hole && cx->attacker < 0)
        add(&l, "Mission_Cataclysm_Falling", -1);
    if (bld)
        add(&l, mech_attacker ? "BldgDamaged" : "BldgDamaged_Enemy", mech_attacker ? cx->attacker : -1);
    if (mnt && !cx->env)
        add(&l, mech_attacker ? "MntDestroyed" : "MntDestroyed_Enemy", mech_attacker ? cx->attacker : -1);
    for (int i = 0; i < b->n; i++) { /* a Vek came out of its mark: one each (4723 in 400 logs) */
        int at = tile(b, b->p[i].x, b->p[i].y);
        if (at >= 0 && b->p[i].team == GC_TEAM_ENEMY && (a->t[at].flags & GC_TILE_SPAWNING) && !(b->t[at].flags & GC_TILE_SPAWNING) &&
            find(a, b->p[i].id) < 0)
            add(&l, "Emerge_Success", -1);
    }
    for (int i = 0; i < spawn; i++)
        add(&l, "Emerge_Detected", -1);
    return l.n;
}
