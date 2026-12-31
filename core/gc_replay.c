/* gridcore core: replay script inputs. See gc_replay.h. */
#include "gc_replay.h"

#include <stdio.h>
#include <string.h>

#include "gc_turn.h"

static int parse_row(const char *line, const char *tag, GcDamage *d)
{
    int v[10];
    char fmt[64];
    snprintf(fmt, sizeof fmt, "%s %%d %%d %%d %%d %%d %%d %%d %%d %%d %%d", tag);
    if (sscanf(line, fmt, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9]) != 10)
        return 0;
    GcDamage r = { (int8_t)v[0], (int8_t)v[1], (int16_t)v[2], (int8_t)v[3], (int8_t)v[4],
                   (int8_t)v[5], (int8_t)v[6], (int8_t)v[7], (int8_t)v[8], (int16_t)v[9], 0, { 0, 0 }, { 0, 0 }, 0, 0, 0 };
    *d = r;
    return 1;
}

void gc_input_begin(GcInput *in, const char *line)
{
    memset(in, 0, sizeof *in);
    snprintf(in->line, sizeof in->line, "%s", line);
    long id;
    int x, y, hp, team;
    unsigned long flags;
    char type[GC_TYPE_LEN];
    if (sscanf(line, "in spawn %ld %31s %d %d %d %d %lu", &id, type, &x, &y, &hp, &team, &flags) == 7) {
        in->spawn.id = (int32_t)id;
        snprintf(in->spawn.type, sizeof in->spawn.type, "%s", type);
        in->spawn.pos = (GcPoint){ (int8_t)x, (int8_t)y };
        in->spawn.health = (int16_t)hp;
        in->spawn.team = (int8_t)team;
        in->spawn.flags = (uint32_t)flags;
    }
}

int gc_input_add_line(GcInput *in, const char *line)
{
    if (strncmp(line, "fxx ", 4) == 0 || strncmp(line, "qfxx ", 5) == 0) {
        /* M1: a movement row (the recorder's 'move' extra) */
        int idx, x1, y1, x2, y2;
        const char *e = line + (line[0] == 'q' ? 5 : 4);
        char word[16];
        if (sscanf(e, "%d %15s", &idx, word) == 2 && strcmp(word, "resist") == 0 && idx >= 0 && idx < in->nrows)
            in->rows[idx].resisted = 1; /* G1 grid defense */
        char item[40];
        if (sscanf(e, "%d sItem %39s", &idx, item) == 2 && idx >= 0 && idx < in->nrows) /* M1: a placed mine */
            in->rows[idx].item = strcmp(item, "Freeze_Mine") == 0 ? GC_ITEM_FREEZE
                                 : strcmp(item, "Item_Mine") == 0  ? GC_ITEM_DEATH
                                                                   : 0;
        int crack;
        if (sscanf(e, "%d iCrack %d", &idx, &crack) == 2 && idx >= 0 && idx < in->nrows) /* D20 */
            in->rows[idx].crack = (int8_t)crack;
        if (sscanf(e, "%d move %d %d %d %d", &idx, &x1, &y1, &x2, &y2) == 5 && idx >= 0 && idx < in->nrows) {
            in->rows[idx].moves = 1;
            in->rows[idx].from = (GcPoint){ (int8_t)x1, (int8_t)y1 };
            in->rows[idx].to = (GcPoint){ (int8_t)x2, (int8_t)y2 };
        }
        return 1;
    }
    if (strncmp(line, "fx ", 3) == 0 || strncmp(line, "qfx ", 4) == 0) {
        if (in->nrows < GC_INPUT_ROWS &&
            (parse_row(line, "fx", &in->rows[in->nrows]) || parse_row(line, "qfx", &in->rows[in->nrows])))
            in->nrows++;
        return 1;
    }
    if (strncmp(line, "maxhp ", 6) == 0) {
        long id;
        int mh;
        if (sscanf(line, "maxhp %ld %d", &id, &mh) == 2 && id == in->spawn.id)
            in->spawn.max_health = (int16_t)mh;
        return 1;
    }
    if (strncmp(line, "extra ", 6) == 0) {
        long id;
        int dx, dy;
        if (in->spawn.extra_count < GC_EXTRA_MAX && sscanf(line, "extra %ld %d %d", &id, &dx, &dy) == 3) {
            in->spawn.extra[in->spawn.extra_count].x = (int8_t)dx;
            in->spawn.extra[in->spawn.extra_count].y = (int8_t)dy;
            in->spawn.extra_count++;
        }
        return 1;
    }
    return 0;
}

int gc_input_apply(GcState *st, const GcInput *in)
{
    long id;
    int x, y, a, b;
    char word[64];
    if (strncmp(in->line, "in ", 3) != 0)
        return -1;
    const char *s = in->line + 3;
    if (sscanf(s, "deploy %ld %d %d", &id, &x, &y) == 3)
        return gc_deploy(st, (int32_t)id, (GcPoint){ (int8_t)x, (int8_t)y }) < 0 ? -1 : 0;
    if (strncmp(s, "deploy_end", 10) == 0)
        return gc_end_deployment(st) < 0 ? -1 : 0;
    if (sscanf(s, "move %ld %d %d", &id, &x, &y) == 3)
        return gc_move_end(st, (int32_t)id, (GcPoint){ (int8_t)x, (int8_t)y }) < 0 ? -1 : 0;
    if (sscanf(s, "attack %ld %63s %d", &id, word, &a) == 3)
        return gc_mech_attack(st, (int32_t)id, in->rows, in->nrows) < 0 ? -1 : 0;
    if (strncmp(s, "end_turn", 8) == 0)
        return gc_end_player_turn(st) < 0 ? -1 : 0;
    if (sscanf(s, "exec %ld %63s %d", &id, word, &a) == 3)
        return gc_queued_attack(st, (int32_t)id, in->rows, in->nrows) < 0 ? -1 : 0;
    if (sscanf(s, "effect %d", &a) == 1) /* recorder v33: Board:AddEffect rows */
        return gc_mission_effect(st, in->rows, in->nrows) < 0 ? -1 : 0;
    if (strcmp(s, "plan") == 0) /* the environment's Plan: no change to the core state */
        return 0;
    /* 'in queue ID X Y' (G7 step 6a): with the queued target tile */
    if (sscanf(s, "queue %ld %d %d", &id, &x, &y) == 3)
        return gc_queue_attack_at(st, (int32_t)id, (GcPoint){ (int8_t)x, (int8_t)y }) < 0 ? -1 : 0;
    if (sscanf(s, "queue %ld", &id) == 1)
        return gc_queue_attack(st, (int32_t)id) < 0 ? -1 : 0;
    if (sscanf(s, "done %ld", &id) == 1)
        return gc_pawn_done(st, (int32_t)id) < 0 ? -1 : 0;
    if (sscanf(s, "turn %d %d", &a, &b) == 2)
        return gc_start_turn(st, a, b) < 0 ? -1 : 0;
    if (strncmp(s, "spawn ", 6) == 0)
        return gc_spawn(st, &in->spawn) < 0 ? -1 : 0;
    if (sscanf(s, "levelup %ld %d", &id, &a) == 2)
        return gc_level_up(st, (int32_t)id, a) < 0 ? -1 : 0;
    if (sscanf(s, "pod %d %d", &x, &y) == 2)
        return gc_place_pod(st, (GcPoint){ (int8_t)x, (int8_t)y }) < 0 ? -1 : 0;
    if (sscanf(s, "mark %d %d", &x, &y) == 2)
        return gc_mark_spawn(st, (GcPoint){ (int8_t)x, (int8_t)y }) < 0 ? -1 : 0;
    return -1;
}
