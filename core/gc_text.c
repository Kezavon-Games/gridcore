/* gridcore core: text format for saves and fixtures. */
#include "gc_state.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *buf;
    size_t cap, len;
} Out;

static void put(Out *o, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    size_t room = o->len < o->cap ? o->cap - o->len : 0;
    int n = vsnprintf(room ? o->buf + o->len : NULL, room, fmt, ap);
    va_end(ap);
    if (n > 0)
        o->len += (size_t)n;
}

size_t gc_state_write(const GcState *st, char *buf, size_t cap)
{
    Out o = { buf, cap, 0 };
    if (cap > 0)
        buf[0] = '\0';
    put(&o, "gridcore-state 1\n");
    put(&o, "size %d %d\n", st->width, st->height);
    put(&o, "turn %d %d %d\n", st->turn, st->team, st->power);
    put(&o, "rng %08x %08x %08x %08x\n", (unsigned)st->rng.s[0], (unsigned)st->rng.s[1], (unsigned)st->rng.s[2],
        (unsigned)st->rng.s[3]);
    for (int y = 0; y < st->height; y++)
        for (int x = 0; x < st->width; x++) {
            const GcTile *t = &st->tiles[y * st->width + x];
            put(&o, "tile %d %d %d %d %u\n", x, y, t->terrain, t->health, (unsigned)t->flags);
        }
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *p = &st->pawns[i];
        /* GC_PAWN_NEW is turn-local (cleared at each turn start): not saved */
        put(&o, "pawn %ld %s %d %d %d %d %u\n", (long)p->id, p->type, p->pos.x, p->pos.y, p->health, p->team,
            (unsigned)(p->flags & ~GC_PAWN_NEW));
        for (int k = 0; k < p->extra_count; k++)
            put(&o, "extra %ld %d %d\n", (long)p->id, p->extra[k].x, p->extra[k].y);
        if (p->max_health > 0)
            put(&o, "maxhp %ld %d\n", (long)p->id, p->max_health);
        if ((p->flags & GC_PAWN_QUEUED) && p->queue_skill)
            put(&o, "queue %ld %d %d %d %d\n", (long)p->id, p->queue_dir.x, p->queue_dir.y, p->queue_seq, p->queue_skill);
        else if (p->flags & GC_PAWN_QUEUED)
            put(&o, "queue %ld %d %d %d\n", (long)p->id, p->queue_dir.x, p->queue_dir.y, p->queue_seq);
        if (p->flags & GC_PAWN_HISTORY)
            put(&o, "history %ld %d %d\n", (long)p->id, p->last_target.x, p->last_target.y);
        if (p->psion_free)
            put(&o, "psionfree %ld\n", (long)p->id);
        if (p->boosted)
            put(&o, "boost %ld\n", (long)p->id);
        if (p->no_acid)
            put(&o, "noacid %ld\n", (long)p->id);
        if (p->repairs)
            put(&o, "repairs %ld\n", (long)p->id);
        if (p->arrogant)
            put(&o, "arrogant %ld\n", (long)p->id);
        if (p->wreck_flies)
            put(&o, "wreck_flies %ld\n", (long)p->id);
        if (p->psion)
            put(&o, "psion %ld %d\n", (long)p->id, p->psion);
        if (p->mites)
            put(&o, "mites %ld\n", (long)p->id);
        if (p->web_by1 > 0)
            put(&o, "web %ld %ld %d %d\n", (long)p->id, (long)(p->web_by1 - 1), p->web_from.x, p->web_from.y);
    }
    for (int b = 0; b < GC_BOARD_MAX * GC_BOARD_MAX; b++)
        if ((st->structures >> b) & 1u)
            put(&o, "structure %d %d\n", b % GC_BOARD_MAX, b / GC_BOARD_MAX);
    for (int b = 0; b < GC_BOARD_MAX * GC_BOARD_MAX; b++)
        if ((st->snow >> b) & 1u)
            put(&o, "snow %d %d\n", b % GC_BOARD_MAX, b / GC_BOARD_MAX);
    for (int b = 0; b < GC_BOARD_MAX * GC_BOARD_MAX; b++) {
        if ((st->spent >> b) & 1u)
            put(&o, "spent %d %d\n", b % GC_BOARD_MAX, b / GC_BOARD_MAX);
        if ((st->lava >> b) & 1u)
            put(&o, "lava %d %d\n", b % GC_BOARD_MAX, b / GC_BOARD_MAX);
    }
    for (int i = 0; i + 1 < st->tele_count; i += 2)
        put(&o, "tele %d %d %d %d\n", st->tele[i].x, st->tele[i].y, st->tele[i + 1].x, st->tele[i + 1].y);
    for (int i = 0; i < st->spawn_count; i++)
        put(&o, "spawn %d %d %ld %s\n", st->spawns[i].pos.x, st->spawns[i].pos.y, (long)st->spawns[i].id,
            st->spawns[i].type);
    put(&o, "end\n");
    return o.len;
}

/* ---- reader ---- */

typedef struct {
    const char *p, *end;
    int line;
    int too_long;
    GcParseError *err;
} In;

static int fail(In *in, const char *msg)
{
    if (in->err) {
        in->err->line = in->line;
        snprintf(in->err->msg, sizeof in->err->msg, "%s", in->too_long ? "line too long" : msg);
    }
    return 0;
}

/* Next non-empty, non-comment line into out (terminated). 1 on success, 0 at the end. */
static int next_line(In *in, char *out, size_t cap)
{
    while (in->p < in->end) {
        const char *s = in->p;
        const char *e = memchr(s, '\n', (size_t)(in->end - s));
        if (!e)
            e = in->end;
        in->p = e < in->end ? e + 1 : e;
        in->line++;
        size_t n = (size_t)(e - s);
        if (n && s[n - 1] == '\r')
            n--;
        if (n == 0 || s[0] == '#')
            continue;
        if (n >= cap) {
            in->too_long = 1;
            return 0;
        }
        memcpy(out, s, n);
        out[n] = '\0';
        return 1;
    }
    return 0;
}

/* Parse exactly count integers after the keyword. Rejects extra text. */
static int ints(const char *line, const char *kw, long *v, int count)
{
    size_t k = strlen(kw);
    if (strncmp(line, kw, k) != 0 || line[k] != ' ')
        return 0;
    const char *s = line + k;
    for (int i = 0; i < count; i++) {
        char *e;
        v[i] = strtol(s, &e, 10);
        if (e == s)
            return 0;
        s = e;
    }
    while (*s == ' ')
        s++;
    return *s == '\0';
}

static int in_range(long v, long lo, long hi)
{
    return v >= lo && v <= hi;
}

size_t gc_state_read(GcState *st, const char *text, size_t len, GcParseError *err)
{
    In in = { text, text + len, 0, 0, err };
    char line[160];
    long v[7];
    if (err) {
        err->line = 0;
        err->msg[0] = '\0';
    }

    if (!next_line(&in, line, sizeof line) || strcmp(line, "gridcore-state 1") != 0)
        return fail(&in, "expected 'gridcore-state 1'");
    if (!next_line(&in, line, sizeof line) || !ints(line, "size", v, 2) || gc_state_init(st, (int)v[0], (int)v[1], 0))
        return fail(&in, "bad size");
    if (!next_line(&in, line, sizeof line) || !ints(line, "turn", v, 3) || !in_range(v[0], -32768, 32767) ||
        !in_range(v[1], -128, 127) || !in_range(v[2], -32768, 32767))
        return fail(&in, "bad turn line");
    st->turn = (int16_t)v[0];
    st->team = (int8_t)v[1];
    st->power = (int16_t)v[2];

    unsigned r[4];
    char tail;
    if (!next_line(&in, line, sizeof line) ||
        sscanf(line, "rng %8x %8x %8x %8x %c", &r[0], &r[1], &r[2], &r[3], &tail) != 4)
        return fail(&in, "bad rng line");
    for (int i = 0; i < 4; i++)
        st->rng.s[i] = r[i];

    for (int y = 0; y < st->height; y++)
        for (int x = 0; x < st->width; x++) {
            if (!next_line(&in, line, sizeof line) || !ints(line, "tile", v, 5))
                return fail(&in, "expected a tile line");
            if (v[0] != x || v[1] != y)
                return fail(&in, "tiles must be in row order");
            if (!in_range(v[2], -128, 127) || !in_range(v[3], -128, 127) || !in_range(v[4], 0, 65535))
                return fail(&in, "tile value out of range");
            GcTile *t = &st->tiles[y * st->width + x];
            t->terrain = (int8_t)v[2];
            t->health = (int8_t)v[3];
            t->flags = (uint16_t)v[4];
        }

    for (;;) {
        if (!next_line(&in, line, sizeof line))
            return fail(&in, "missing 'end'");
        if (strcmp(line, "end") == 0)
            return (size_t)(in.p - text);
        if (strncmp(line, "maxhp ", 6) == 0) {
            if (!ints(line, "maxhp", v, 2) || !in_range(v[1], 1, 999))
                return fail(&in, "bad maxhp line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "maxhp line without its pawn");
            owner->max_health = (int16_t)v[1];
            continue;
        }
        if (strncmp(line, "queue ", 6) == 0 || strncmp(line, "history ", 8) == 0) {
            int q = line[0] == 'q';
            long seq = 0;
            int five = q && ints(line, "queue", v, 5), skill = five ? (int)v[4] : 0; /* SKILL: only when not 0 */
            int four = five || (q && ints(line, "queue", v, 4)); /* M1: queue ID DX DY SEQ (SEQ optional) */
            if (four)
                seq = v[3];
            if (!in_range(skill, 0, 7) || (!four && !ints(line, q ? "queue" : "history", v, 3)) ||
                !in_range(v[1], q ? -GC_BOARD_MAX : 0, GC_BOARD_MAX - (q ? 0 : 1)) ||
                !in_range(v[2], q ? -GC_BOARD_MAX : 0, GC_BOARD_MAX - (q ? 0 : 1)))
                return fail(&in, q ? "bad queue line" : "bad history line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "queue or history line without its pawn");
            GcPoint pt = { (int8_t)v[1], (int8_t)v[2] };
            if (q) {
                owner->flags |= GC_PAWN_QUEUED;
                owner->queue_dir = pt;
                owner->queue_seq = (int16_t)seq;
                owner->queue_skill = (int8_t)skill;
                if (seq > st->queue_next)
                    st->queue_next = (int16_t)seq;
            } else {
                owner->flags |= GC_PAWN_HISTORY;
                owner->last_target = pt;
            }
            continue;
        }
        if (strncmp(line, "psionfree ", 10) == 0) {
            if (!ints(line, "psionfree", v, 1))
                return fail(&in, "bad psionfree line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "psionfree line without its pawn");
            owner->psion_free = 1;
            continue;
        }
        if (strncmp(line, "noacid ", 7) == 0) {
            if (!ints(line, "noacid", v, 1))
                return fail(&in, "bad noacid line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "noacid line without its pawn");
            owner->no_acid = 1;
            continue;
        }
        if (strncmp(line, "arrogant ", 9) == 0) {
            if (!ints(line, "arrogant", v, 1))
                return fail(&in, "bad arrogant line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "arrogant line without its pawn");
            owner->arrogant = 1;
            continue;
        }
        if (strncmp(line, "wreck_flies ", 12) == 0) {
            if (!ints(line, "wreck_flies", v, 1))
                return fail(&in, "bad wreck_flies line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "wreck_flies line without its pawn");
            owner->wreck_flies = 1;
            continue;
        }
        if (strncmp(line, "repairs ", 8) == 0) {
            if (!ints(line, "repairs", v, 1))
                return fail(&in, "bad repairs line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "repairs line without its pawn");
            owner->repairs = 1;
            continue;
        }
        if (strncmp(line, "psion ", 6) == 0) {
            if (!ints(line, "psion", v, 2) || !in_range(v[1], GC_PSION_INERT, GC_PSION_BOOST))
                return fail(&in, "bad psion line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "psion line without its pawn");
            owner->psion = (int8_t)v[1];
            continue;
        }
        if (strncmp(line, "mites ", 6) == 0) {
            if (!ints(line, "mites", v, 1))
                return fail(&in, "bad mites line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "mites line without its pawn");
            owner->mites = 1;
            continue;
        }
        if (strncmp(line, "boost ", 6) == 0) {
            if (!ints(line, "boost", v, 1))
                return fail(&in, "bad boost line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "boost line without its pawn");
            owner->boosted = 1;
            continue;
        }
        if (strncmp(line, "web ", 4) == 0) {
            if (!ints(line, "web", v, 4) || !in_range(v[2], 0, GC_BOARD_MAX - 1) || !in_range(v[3], 0, GC_BOARD_MAX - 1))
                return fail(&in, "bad web line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner)
                return fail(&in, "web line without its pawn");
            owner->web_by1 = (int32_t)v[1] + 1;
            owner->web_from = (GcPoint){ (int8_t)v[2], (int8_t)v[3] };
            continue;
        }
        if (strncmp(line, "structure ", 10) == 0) {
            if (!ints(line, "structure", v, 2) || !in_range(v[0], 0, GC_BOARD_MAX - 1) || !in_range(v[1], 0, GC_BOARD_MAX - 1))
                return fail(&in, "bad structure line");
            st->structures |= (uint64_t)1 << (v[1] * GC_BOARD_MAX + v[0]);
            continue;
        }
        if (strncmp(line, "snow ", 5) == 0) {
            if (!ints(line, "snow", v, 2) || !in_range(v[0], 0, GC_BOARD_MAX - 1) || !in_range(v[1], 0, GC_BOARD_MAX - 1))
                return fail(&in, "bad snow line");
            st->snow |= (uint64_t)1 << (v[1] * GC_BOARD_MAX + v[0]);
            continue;
        }
        if (strncmp(line, "tele ", 5) == 0) {
            if (!ints(line, "tele", v, 4) || !in_range(v[0], 0, GC_BOARD_MAX - 1) || !in_range(v[1], 0, GC_BOARD_MAX - 1) ||
                !in_range(v[2], 0, GC_BOARD_MAX - 1) || !in_range(v[3], 0, GC_BOARD_MAX - 1) ||
                gc_tele_add(st, (GcPoint){ (int8_t)v[0], (int8_t)v[1] }, (GcPoint){ (int8_t)v[2], (int8_t)v[3] }) != 0)
                return fail(&in, "bad tele line");
            continue;
        }
        if (strncmp(line, "spent ", 6) == 0) {
            if (!ints(line, "spent", v, 2) || !in_range(v[0], 0, GC_BOARD_MAX - 1) || !in_range(v[1], 0, GC_BOARD_MAX - 1))
                return fail(&in, "bad spent line");
            st->spent |= (uint64_t)1 << (v[1] * GC_BOARD_MAX + v[0]);
            continue;
        }
        if (strncmp(line, "lava ", 5) == 0) {
            if (!ints(line, "lava", v, 2) || !in_range(v[0], 0, GC_BOARD_MAX - 1) || !in_range(v[1], 0, GC_BOARD_MAX - 1))
                return fail(&in, "bad lava line");
            st->lava |= (uint64_t)1 << (v[1] * GC_BOARD_MAX + v[0]);
            continue;
        }
        if (strncmp(line, "spawn ", 6) == 0) {
            long sx, sy, sid;
            char stype[GC_TYPE_LEN + 1];
            if (sscanf(line, "spawn %ld %ld %ld %32s", &sx, &sy, &sid, stype) != 4 || !in_range(sx, 0, GC_BOARD_MAX - 1) ||
                !in_range(sy, 0, GC_BOARD_MAX - 1) || !in_range(sid, INT32_MIN, INT32_MAX) || strlen(stype) >= GC_TYPE_LEN ||
                st->spawn_count >= GC_SPAWN_MAX)
                return fail(&in, "bad spawn line");
            int k = st->spawn_count++;
            st->spawns[k].pos.x = (int8_t)sx;
            st->spawns[k].pos.y = (int8_t)sy;
            st->spawns[k].id = (int32_t)sid;
            memcpy(st->spawns[k].type, stype, strlen(stype) + 1);
            st->spawns[k].blocked = 0;
            continue;
        }
        if (strncmp(line, "extra ", 6) == 0) {
            if (!ints(line, "extra", v, 3) || !in_range(v[1], -GC_BOARD_MAX, GC_BOARD_MAX) ||
                !in_range(v[2], -GC_BOARD_MAX, GC_BOARD_MAX) || (v[1] == 0 && v[2] == 0))
                return fail(&in, "bad extra line");
            GcPawn *owner = gc_pawn_find(st, (int32_t)v[0]);
            if (!owner || owner->extra_count >= GC_EXTRA_MAX)
                return fail(&in, "extra line without its pawn, or too many");
            owner->extra[owner->extra_count].x = (int8_t)v[1];
            owner->extra[owner->extra_count].y = (int8_t)v[2];
            owner->extra_count++;
            continue;
        }
        GcPawn pawn;
        memset(&pawn, 0, sizeof pawn);
        long id;
        char type[GC_TYPE_LEN + 1];
        int used = 0;
        if (sscanf(line, "pawn %ld %32s %n", &id, type, &used) != 2 || used == 0 || strlen(type) >= GC_TYPE_LEN)
            return fail(&in, "bad pawn line");
        for (const char *c = type; *c; c++)
            if (!((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_'))
                return fail(&in, "pawn type must be [A-Za-z0-9_]");
        char rest[160];
        /* the flags use all 32 bits (bit 31: GC_PAWN_NEW): read them
           unsigned, apart (a 32-bit long cannot hold bit 31) */
        unsigned long fl = 0;
        {
            const char *s = line + used;
            for (int k = 0; k < 4 && *s; k++) {
                while (*s == ' ')
                    s++;
                while (*s && *s != ' ')
                    s++;
            }
            char *e;
            while (*s == ' ')
                s++;
            if (*s < '0' || *s > '9')
                return fail(&in, "bad pawn values");
            fl = strtoul(s, &e, 10);
            if (e == s || fl > 0xffffffffUL)
                return fail(&in, "bad pawn values");
            snprintf(rest, sizeof rest, "p %.*s 0%s", (int)(s - (line + used)), line + used, e);
        }
        if (!ints(rest, "p", v, 5) || !in_range(id, INT32_MIN, INT32_MAX) || !in_range(v[0], -1, GC_BOARD_MAX - 1) ||
            !in_range(v[1], -1, GC_BOARD_MAX - 1) || !in_range(v[2], -32768, 32767) || !in_range(v[3], -128, 127))
            return fail(&in, "bad pawn values");
        v[4] = 0;
        pawn.id = (int32_t)id;
        memcpy(pawn.type, type, strlen(type) + 1);
        pawn.pos.x = (int8_t)v[0];
        pawn.pos.y = (int8_t)v[1];
        pawn.health = (int16_t)v[2];
        pawn.team = (int8_t)v[3];
        pawn.flags = (uint32_t)fl;
        if (!gc_pawn_add(st, &pawn))
            return fail(&in, "duplicate pawn id or too many pawns");
    }
}
