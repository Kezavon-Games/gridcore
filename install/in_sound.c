/* See in_sound.h. A bank is a RIFF file: lists of chunks; each object's chunks stand in a list
 * of their own and most bodies begin with the object's GUID (16 bytes). The layout is described
 * in tools/convert/sound_map.py; the names of the functions here follow that file. */
#define _POSIX_C_SOURCE 200809L /* fseeko */
#define _FILE_OFFSET_BITS 64
#include "in_sound.h"

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "in_fsb.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

enum { BANKS = 4, MUSIC = 2, SHARED_MAX = 100, DEPTH = 24, PATH = 1024 };
static const char *const BANK[BANKS] = { "sfx.bank", "ambience.bank", "music.bank", "Master Bank.bank" };

typedef unsigned char Guid[16];

typedef struct {
    char kind[4];      /* the list that holds it */
    char id[4];
    int64_t at, group; /* its body's and its list's place in the file */
    const uint8_t *d;
    uint32_t n;
} Chunk;

typedef struct {
    Chunk *c;
    int count, cap;
    int *by; /* the chunks' numbers, those of one list together, as in the file */
} Bank;

typedef struct { /* a GUID and a number, sorted by the GUID */
    Guid g;
    int v;
} Key;
typedef struct {
    Key *k;
    int count, cap;
} Map;

typedef struct {
    int bank, sub; /* 0-based */
    double db;
} Level;

typedef struct {
    Guid g;
    int bank;
    char *name; /* without "event:" */
    int *sub;   /* the bank's sounds it plays, rising */
    int nsub;
    Level *lv;
    int nlv;
} Event;

typedef struct {
    const InSound *in;
    InSoundReport *rep;
    int bad;
    void **mem; /* all that lives until the end */
    int nmem, capmem;
    Bank bank[BANKS];
    Event *ev;
    int nev, capev;
} Ctx;

static void fail(Ctx *c, const char *what)
{
    if (!c->bad)
        snprintf(c->rep->error, sizeof c->rep->error, "%s", what);
    c->bad = 1;
}

static void *keep(Ctx *c, size_t n)
{
    if (c->nmem == c->capmem) {
        int cap = c->capmem ? c->capmem * 2 : 256;
        void **m = realloc(c->mem, sizeof *m * (size_t)cap);
        if (!m) {
            fail(c, "Not enough memory");
            return NULL;
        }
        c->mem = m, c->capmem = cap;
    }
    void *p = calloc(1, n ? n : 1);
    if (!p)
        fail(c, "Not enough memory");
    else
        c->mem[c->nmem++] = p;
    return p;
}

/* room for one more element of a growing array */
static int grow(Ctx *c, void *arr, int count, int *cap, size_t size)
{
    void **a = arr;
    if (count < *cap)
        return 1;
    int n = *cap ? *cap * 2 : 64;
    void *p = realloc(*a, size * (size_t)n);
    if (!p) {
        fail(c, "Not enough memory");
        return 0;
    }
    *a = p, *cap = n;
    return 1;
}

static uint32_t u16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t u24(const uint8_t *p) { return u16(p) | (uint32_t)p[2] << 16; }
static uint32_t u32(const uint8_t *p) { return u16(p) | u16(p + 2) << 16; }
static float f32(const uint8_t *p)
{
    uint32_t v = u32(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}
static int is(const char *id, const char *name) { return memcmp(id, name, 4) == 0; }

static int key_order(const void *a, const void *b) { return memcmp(((const Key *)a)->g, ((const Key *)b)->g, 16); }
static int key_order2(const void *a, const void *b)
{
    int d = key_order(a, b), x = ((const Key *)a)->v, y = ((const Key *)b)->v;
    return d ? d : (x > y) - (x < y);
}

static void map_add(Ctx *c, Map *m, const uint8_t *g, int v)
{
    if (!grow(c, &m->k, m->count, &m->cap, sizeof *m->k))
        return;
    memcpy(m->k[m->count].g, g, 16);
    m->k[m->count++].v = v;
}

/* sort; of equal GUIDs the last one stays (the first one: first) */
static void map_done(Map *m, int first)
{
    if (!m->count)
        return;
    qsort(m->k, (size_t)m->count, sizeof *m->k, key_order2);
    int n = 0;
    for (int i = 0; i < m->count; i++) {
        if (n && memcmp(m->k[n - 1].g, m->k[i].g, 16) == 0) {
            if (!first)
                m->k[n - 1] = m->k[i];
        } else
            m->k[n++] = m->k[i];
    }
    m->count = n;
}

static int map_get(const Map *m, const uint8_t *g)
{
    int lo = 0, hi = m->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, d = memcmp(m->k[mid].g, g, 16);
        if (d == 0)
            return m->k[mid].v;
        if (d < 0)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

/* ---- a bank's chunks, without the sounds ---- */

static void read_list(Ctx *c, Bank *b, FILE *f, int64_t off, int64_t end, const char *kind, int64_t group, int depth)
{
    uint8_t h[12];
    while (off + 8 <= end && !c->bad) {
        if (fseeko(f, (off_t)off, SEEK_SET) != 0 || fread(h, 1, 8, f) != 8) {
            fail(c, "A sound bank of the game is cut short");
            return;
        }
        uint32_t n = u32(h + 4);
        if (n > end - off - 8)
            n = (uint32_t)(end - off - 8);
        if (is((char *)h, "RIFF") || is((char *)h, "LIST")) {
            if (n < 4 || depth >= DEPTH || fread(h + 8, 1, 4, f) != 4) {
                fail(c, "A sound bank of the game is damaged");
                return;
            }
            read_list(c, b, f, off + 12, off + 8 + n, (char *)h + 8, off, depth + 1);
        } else if (!is((char *)h, "SND ") && !is((char *)h, "SNDH") && !is((char *)h, "STBL") && !is((char *)h, "HASH")) {
            uint8_t *d = n < 1u << 24 ? keep(c, n) : NULL;
            if (!d || fread(d, 1, n, f) != n || !grow(c, &b->c, b->count, &b->cap, sizeof *b->c)) {
                fail(c, "A sound bank of the game is damaged");
                return;
            }
            Chunk *k = &b->c[b->count++];
            memcpy(k->kind, kind, 4);
            memcpy(k->id, h, 4);
            k->at = off + 8, k->group = group, k->d = d, k->n = n;
        }
        off += 8 + (int64_t)n + (n & 1);
    }
}

typedef struct {
    int64_t group;
    int i;
} Place;
static int place_order(const void *a, const void *b)
{
    const Place *x = a, *y = b;
    return x->group != y->group ? (x->group > y->group) - (x->group < y->group) : x->i - y->i;
}

static int read_bank(Ctx *c, const char *name, Bank *b)
{
    char path[PATH];
    snprintf(path, sizeof path, "%s/resources/%s", c->in->game, name);
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    fseeko(f, 0, SEEK_END);
    int64_t end = ftello(f);
    read_list(c, b, f, 0, end, "    ", -1, 0);
    fclose(f);
    Place *p = malloc(sizeof *p * (size_t)(b->count + 1));
    b->by = keep(c, sizeof *b->by * (size_t)(b->count + 1));
    if (!p || !b->by)
        fail(c, "Not enough memory");
    else {
        for (int i = 0; i < b->count; i++)
            p[i] = (Place){ b->c[i].group, i };
        qsort(p, (size_t)b->count, sizeof *p, place_order);
        for (int i = 0; i < b->count; i++)
            b->by[i] = p[i].i;
    }
    free(p);
    return 0;
}

/* ---- the names: a tree of the ends of paths ---- */

typedef struct {
    const uint8_t *d;
    uint32_t n, o;
    int bad;
} In;

static const uint8_t *take(In *r, uint64_t n)
{
    static const uint8_t none[16];
    if (r->bad || n > r->n - r->o) {
        r->bad = 1;
        return none;
    }
    r->o += (uint32_t)n;
    return r->d + r->o - n;
}

static uint32_t x16(In *r)
{
    uint32_t v = u16(take(r, 2));
    return v & 0x8000 ? (v & 0x7FFF) | u16(take(r, 2)) << 15 : v;
}

/* the GUIDs with a path "event:..." */
static void string_table(Ctx *c, const Bank *b, Map *ids, char ***names, int *count)
{
    In r = { NULL, 0, 0, 1 };
    for (int i = 0; i < b->count && r.bad; i++)
        if (is(b->c[i].id, "STDT"))
            r = (In){ b->c[i].d, b->c[i].n, 0, 0 };
    if (r.bad || u32(take(&r, 4)) != 1) {
        fail(c, "Master Bank.strings.bank is not of the kind that we know");
        return;
    }
    uint32_t n = x16(&r) >> 1, es = u16(take(&r, 2));
    const uint8_t *keys = take(&r, (uint64_t)n * es);
    uint32_t ng = x16(&r) >> 1, gs = u16(take(&r, 2));
    const uint8_t *guids = take(&r, (uint64_t)ng * gs);
    uint32_t nb = x16(&r);
    const uint8_t *blob = take(&r, nb);
    uint32_t nl = x16(&r);
    const uint8_t *leaves = take(&r, 3ull * nl);
    uint32_t np = x16(&r);
    const uint8_t *parents = take(&r, 3ull * np);
    if (r.bad || es < 4 || gs < 16) {
        fail(c, "Master Bank.strings.bank is damaged");
        return;
    }
    *names = keep(c, sizeof **names * (ng ? ng : 1));
    for (uint32_t i = 0; i < ng && i < nl && !c->bad; i++) {
        char path[512];
        size_t at = sizeof path - 1;
        path[at] = 0;
        uint32_t node = u24(leaves + 3 * i);
        for (int guard = 0; node < n && guard < 512; guard++) {
            uint32_t k = u24(keys + (size_t)node * es);
            const uint8_t *z = k < nb ? memchr(blob + k, 0, nb - k) : NULL;
            size_t len = z ? (size_t)(z - (blob + k)) : 0;
            if (len > at) {
                at = sizeof path - 1; /* too long for a name of ours */
                break;
            }
            at -= len;
            memcpy(path + at, blob + (len ? k : 0), len);
            node = node < np ? u24(parents + 3 * node) : 0xFFFFFF;
        }
        if (strncmp(path + at, "event:", 6) != 0)
            continue;
        char *s = keep(c, strlen(path + at) - 5);
        if (!s)
            return;
        strcpy(s, path + at + 6);
        (*names)[*count] = s;
        map_add(c, ids, guids + (size_t)i * gs, (*count)++);
    }
    map_done(ids, 0);
}

/* ---- which sounds an event can reach ---- */

typedef struct {
    int first, count; /* in the list of links */
    int eviti;        /* an instrument that plays another event */
} Node;

static int shared(const char *kind)
{
    static const char *const K[] = { "IBUS", "GBUS", "MBUS", "RBUS", "BEFF", "PEFF", "SEFF", "VCA ", "SNAP" };
    for (size_t i = 0; i < sizeof K / sizeof *K; i++)
        if (is(kind, K[i]))
            return 1;
    return 0;
}

static int num_order(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static void bank_events(Ctx *c, int bi, const Map *names, char **name)
{
    const Bank *b = &c->bank[bi];
    int n = b->count, *node_of = keep(c, sizeof(int) * (size_t)(n + 1)), nnode = 0;
    Map waves = { 0 }, events = { 0 };
    int *order = NULL, norder = 0, caporder = 0; /* the events' chunks as they come */
    if (!node_of)
        return;
    /* a node: an object's list with its chunks; a collection's list (WAVS, CTRS ...) does not
       join what it holds. The mixer's objects are shared by many events: no way to a sound */
    int64_t open = -1;
    for (int j = 0; j < n; j++) {
        const Chunk *k = &b->c[b->by[j]];
        node_of[b->by[j]] = -1;
        if (k->n < 16 || is(k->id, "STDT") || shared(k->kind))
            continue;
        int joins = k->group >= 0 && k->kind[3] != 'S';
        if (!joins || k->group != open)
            nnode++;
        open = joins ? k->group : -1;
        node_of[b->by[j]] = nnode - 1;
    }
    for (int i = 0; i < n; i++) {
        const Chunk *k = &b->c[i];
        if (node_of[i] < 0)
            continue;
        if (is(k->id, "EVTB")) {
            map_add(c, &events, k->d, i);
            if (grow(c, &order, norder, &caporder, sizeof *order))
                order[norder++] = i;
        } else if (is(k->id, "WAV ") && k->n >= 26)
            map_add(c, &waves, k->d, (int)u32(k->d + 22));
    }
    /* the known GUIDs; a GUID's node is that of the first chunk with it */
    Map first = { 0 };
    for (int i = 0; i < n; i++)
        if (node_of[i] >= 0)
            map_add(c, &first, b->c[i].d, i);
    map_done(&first, 1);
    map_done(&events, 0);
    map_done(&waves, 0);
    Node *node = keep(c, sizeof *node * (size_t)(nnode + 1));
    int *link = NULL, nlink = 0, caplink = 0, *mark = keep(c, sizeof(int) * (size_t)(first.count + 1));
    int *todo = keep(c, sizeof(int) * (size_t)(first.count + 1)), *seen = keep(c, sizeof(int) * (size_t)(first.count + 1));
    int *reach = keep(c, sizeof(int) * (size_t)(nnode + 1)), *last = keep(c, sizeof(int) * (size_t)(nnode + 1));
    if (c->bad)
        goto done;
    /* the GUIDs (their places in first) in each node's chunks, joined, after the first 16 bytes */
    int *head = keep(c, sizeof(int) * (size_t)(nnode + 1)), *next = keep(c, sizeof(int) * (size_t)(n + 1));
    if (c->bad)
        goto done;
    for (int m = 0; m < nnode; m++)
        head[m] = -1;
    for (int i = n - 1; i >= 0; i--)
        if (node_of[i] >= 0)
            next[i] = head[node_of[i]], head[node_of[i]] = i;
    /* most places in a body are no GUID: a table of the first two bytes sorts them out */
    static uint8_t start[8192];
    memset(start, 0, sizeof start);
    for (int i = 0; i < first.count; i++)
        start[u16(first.k[i].g) >> 3] |= (uint8_t)(1 << (first.k[i].g[0] & 7));
    uint8_t *body = NULL;
    size_t capbody = 0;
    for (int m = 0; m < nnode && !c->bad; m++) {
        size_t len = 0;
        for (int i = head[m]; i >= 0; i = next[i]) {
            if (len + b->c[i].n > capbody) {
                capbody = (len + b->c[i].n) * 2;
                uint8_t *p = realloc(body, capbody);
                if (!p) {
                    fail(c, "Not enough memory");
                    break;
                }
                body = p;
            }
            memcpy(body + len, b->c[i].d, b->c[i].n);
            len += b->c[i].n;
            node[m].eviti = is(b->c[i].kind, "EVIT"); /* as the list's last chunk says */
        }
        node[m].first = nlink;
        for (size_t k = 16; !c->bad && k + 16 <= len; k++) {
            if (!(start[u16(body + k) >> 3] & 1 << (body[k] & 7)))
                continue;
            int lo = 0, hi = first.count - 1, at = -1;
            while (lo <= hi && at < 0) {
                int mid = (lo + hi) / 2, d = memcmp(first.k[mid].g, body + k, 16);
                if (d == 0)
                    at = mid;
                else if (d < 0)
                    lo = mid + 1;
                else
                    hi = mid - 1;
            }
            if (at < 0 || (!node[m].eviti && map_get(&events, body + k) >= 0))
                continue;
            if (grow(c, &link, nlink, &caplink, sizeof *link))
                link[nlink++] = at;
        }
        node[m].count = nlink - node[m].first;
    }
    free(body);
    /* two passes: objects that many events reach are no way to an event's own sounds */
    for (int pass = 0, stamp = 0; pass < 2 && !c->bad; pass++)
        for (int e = 0; e < norder && !c->bad; e++) {
            const uint8_t *g = b->c[order[e]].d;
            int lo = 0, hi = first.count - 1, self = -1;
            while (lo <= hi && self < 0) {
                int mid = (lo + hi) / 2, d = memcmp(first.k[mid].g, g, 16);
                if (d == 0)
                    self = mid;
                else if (d < 0)
                    lo = mid + 1;
                else
                    hi = mid - 1;
            }
            int nt = 0, ns = 0, *sub = NULL, nsub = 0, capsub = 0;
            mark[self] = ++stamp;
            todo[nt++] = self;
            while (nt) {
                int at = todo[--nt], w = map_get(&waves, first.k[at].g);
                if (at != self)
                    seen[ns++] = at;
                if (w >= 0) {
                    if (pass && grow(c, &sub, nsub, &capsub, sizeof *sub))
                        sub[nsub++] = w;
                    continue;
                }
                const Node *m = &node[node_of[first.k[at].v]];
                for (int k = 0; k < m->count; k++) {
                    int to = link[m->first + k];
                    if (mark[to] == stamp || (pass && reach[node_of[first.k[to].v]] > SHARED_MAX))
                        continue;
                    mark[to] = stamp;
                    todo[nt++] = to;
                }
            }
            if (!pass) {
                for (int k = 0; k < ns; k++) {
                    int m = node_of[first.k[seen[k]].v];
                    if (last[m] != e + 1)
                        last[m] = e + 1, reach[m]++;
                }
                continue;
            }
            int who = map_get(names, g);
            if (who >= 0 && grow(c, &c->ev, c->nev, &c->capev, sizeof *c->ev)) {
                if (nsub)
                    qsort(sub, (size_t)nsub, sizeof *sub, num_order);
                Event *x = &c->ev[c->nev++];
                memset(x, 0, sizeof *x);
                memcpy(x->g, g, 16);
                x->bank = bi, x->name = name[who];
                x->sub = keep(c, sizeof *sub * (size_t)(nsub + 1));
                for (int k = 0; x->sub && k < nsub; k++)
                    if (!k || sub[k] != sub[k - 1])
                        x->sub[x->nsub++] = sub[k];
            }
            free(sub);
        }
done:
    free(link), free(order), free(first.k), free(events.k), free(waves.k);
}

/* ---- the levels: the volumes on the way from a sound to the mixer's end ---- */

typedef struct {
    Guid to;
    double db;
} Bus;
typedef struct {
    int kind; /* 'W' a sound, 'M' a playlist, 'E' another event */
    const uint8_t *target, *out;
    double db;
    const uint8_t *list;
    uint32_t nlist;
    int count; /* 0: plays once */
} Inst;
typedef struct {
    Map buses, insts, waves, events, holders;
    Bus *bus;
    Inst *inst;
    const Chunk **body; /* the events' and the holders' chunks */
    int nbus, capbus, ninst, capinst, nbody, capbody;
    Level *out;
    int nout, capout;
} Mix;

static int guid_list(const uint8_t *d, uint32_t n, uint32_t o) /* the place after it, or -1 */
{
    if (o + 2 > n)
        return -1;
    uint32_t count = u16(d + o) >> 1;
    if (!count)
        return (int)(o + 2);
    if (o + 4 > n || (uint64_t)o + 4 + (uint64_t)count * u16(d + o + 2) > n)
        return -1;
    return (int)(o + 4 + count * u16(d + o + 2));
}

static void mix_read(Ctx *c, Mix *m, const Bank *b, int bi)
{
    for (int i = 0; i < b->count; i++) {
        const Chunk *k = &b->c[i];
        if (is(k->id, "WAV ") && k->n >= 26)
            map_add(c, &m->waves, k->d, bi << 24 | (int)(u32(k->d + 22) & 0xFFFFFF));
        else if ((is(k->id, "EVTB") && k->n >= 80) || ((is(k->id, "TLNB") || is(k->id, "PMLB")) && k->n >= 16))
            if (grow(c, &m->body, m->nbody, &m->capbody, sizeof *m->body)) {
                map_add(c, is(k->id, "EVTB") ? &m->events : &m->holders, k->d, m->nbody);
                m->body[m->nbody++] = k;
            }
    }
    for (int j = 0, end; j < b->count; j = end) { /* the objects: the first chunk of each kind in a list */
        const Chunk *head = NULL, *bus = NULL, *inst = NULL, *list = NULL;
        int kind = 0;
        for (end = j; end < b->count && b->c[b->by[end]].group == b->c[b->by[j]].group; end++) {
            const Chunk *x = &b->c[b->by[end]];
            if (is(x->id, "BUS ") && !bus)
                bus = x;
            else if (is(x->id, "INST") && !inst)
                inst = x;
            else if (is(x->id, "PLST") && !list)
                list = x;
            else if (!head && (is(x->id, "IBSB") || is(x->id, "GBSB") || is(x->id, "MBSB") || is(x->id, "RBSB")))
                head = x, kind = 'B';
            else if (!head && (is(x->id, "WAIB") || is(x->id, "MUIB") || is(x->id, "EVIB")))
                head = x, kind = x->id[0];
        }
        if (kind == 'B' && bus && head->n >= 34) {
            int at = guid_list(bus->d, bus->n, 5);
            at = at < 0 ? at : guid_list(bus->d, bus->n, (uint32_t)at);
            if (at < 0 || (uint32_t)at + 6 > bus->n || !grow(c, &m->bus, m->nbus, &m->capbus, sizeof *m->bus))
                continue;
            memcpy(m->bus[m->nbus].to, head->d + 18, 16);
            m->bus[m->nbus].db = (double)f32(bus->d + at + 2);
            map_add(c, &m->buses, head->d, m->nbus++);
        } else if (kind && kind != 'B' && inst && inst->n >= 99 && head->n >= (kind == 'M' ? 16 : 32)) { /* a playlist has no target */
            if (!grow(c, &m->inst, m->ninst, &m->capinst, sizeof *m->inst))
                continue;
            m->inst[m->ninst] = (Inst){ kind, kind == 'M' ? head->d : head->d + 16, inst->d + 83, (double)f32(inst->d + 16), list ? list->d : NULL, list ? list->n : 0,
                                        (int)u32(inst->d + 24) };
            map_add(c, &m->insts, head->d, m->ninst++);
        }
    }
}

static void mix_done(Mix *m)
{
    map_done(&m->buses, 0), map_done(&m->insts, 0), map_done(&m->waves, 0), map_done(&m->events, 0), map_done(&m->holders, 0);
}

static void mix_free(Mix *m)
{
    free(m->buses.k), free(m->insts.k), free(m->waves.k), free(m->events.k), free(m->holders.k);
    free(m->bus), free(m->inst), free(m->body), free(m->out);
}

static double route(const Mix *m, const uint8_t *g)
{
    double db = 0;
    for (int k = 0; k < 32; k++) {
        int i = map_get(&m->buses, g);
        if (i < 0)
            break;
        db += m->bus[i].db;
        g = m->bus[i].to;
    }
    return db;
}

static void inside(Ctx *c, Mix *m, const Chunk *ev, int depth, double db);

static void inst_levels(Ctx *c, Mix *m, int i, int depth, double db)
{
    Inst t = m->inst[i];
    db += t.db + route(m, t.out);
    if (t.kind == 'W') {
        int w = map_get(&m->waves, t.target);
        if (w >= 0 && grow(c, &m->out, m->nout, &m->capout, sizeof *m->out))
            m->out[m->nout++] = (Level){ w >> 24, w & 0xFFFFFF, db };
    } else if (t.kind == 'E') {
        int e = map_get(&m->events, t.target);
        if (e >= 0 && depth < 4)
            inside(c, m, m->body[e], depth + 1, db);
    } else if (depth < 8)
        for (uint32_t k = 0; k + 16 <= t.nlist;) {
            int x = map_get(&m->insts, t.list + k);
            if (x >= 0)
                inst_levels(c, m, x, depth + 1, db);
            k += x >= 0 ? 16 : 1;
        }
}

static void holder_levels(Ctx *c, Mix *m, const uint8_t *g, int depth, double db)
{
    int h = map_get(&m->holders, g);
    if (h < 0)
        return;
    const Chunk *b = m->body[h];
    for (uint32_t k = 16; k + 16 <= b->n;) {
        int x = map_get(&m->insts, b->d + k);
        if (x >= 0)
            inst_levels(c, m, x, depth, db);
        k += x >= 0 ? 16 : 1;
    }
}

static void inside(Ctx *c, Mix *m, const Chunk *ev, int depth, double db)
{
    holder_levels(c, m, ev->d + 32, depth, db);
    for (uint32_t k = 80; k + 16 <= ev->n;) {
        int h = map_get(&m->holders, ev->d + k);
        if (h >= 0)
            holder_levels(c, m, ev->d + k, depth, db);
        k += h >= 0 ? 16 : 1;
    }
}

static void bank_levels(Ctx *c)
{
    Mix m = { 0 };
    for (int i = 0; i < BANKS; i++)
        mix_read(c, &m, &c->bank[i], i);
    mix_done(&m);
    for (int e = 0; e < c->nev && !c->bad; e++) {
        Event *x = &c->ev[e];
        int b = map_get(&m.events, x->g);
        if (b < 0)
            continue;
        m.nout = 0;
        inside(c, &m, m.body[b], 0, 0);
        double mixer = route(&m, m.body[b]->d + 48);
        x->lv = keep(c, sizeof *x->lv * (size_t)(m.nout + 1));
        for (int k = 0; x->lv && k < m.nout; k++) { /* the loudest place counts */
            Level l = m.out[k];
            l.db += mixer;
            int j = 0;
            while (j < x->nlv && (x->lv[j].bank != l.bank || x->lv[j].sub != l.sub))
                j++;
            if (j == x->nlv)
                x->lv[x->nlv++] = l;
            else if (l.db > x->lv[j].db)
                x->lv[j].db = l.db;
        }
    }
    mix_free(&m);
}

static const Level *level_of(const Event *e, int bank, int sub)
{
    for (int k = 0; k < e->nlv; k++)
        if (e->lv[k].bank == bank && e->lv[k].sub == sub)
            return &e->lv[k];
    return NULL;
}

static int level(double db) /* the factor x 4096 */
{
    double v = nearbyint(4096.0 * pow(10.0, db / 20.0));
    return v < 0 ? 0 : v > 65535 ? 65535 : (int)v;
}

/* what the game plays louder than the bank says: "NAME DB" lines, "*" for all others */
static double measured(const char *t, const char *name)
{
    double all = 0;
    size_t n = strlen(name);
    while (t && *t) {
        size_t line = strcspn(t, "\n"), w = strcspn(t, " \t\r\n#");
        if (w && t[w] != '#') {
            char *end;
            double v = strtod(t + w, &end);
            if (end > t + w && end <= t + line) {
                if (w == n && memcmp(t, name, n) == 0)
                    return v;
                if (w == 1 && *t == '*')
                    all = v;
            }
        }
        t += line + (t[line] == '\n');
    }
    return all;
}

/* ---- the files ---- */

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> 8 * i);
}

static FILE *begin(Ctx *c, const char *name, char *part)
{
    snprintf(part, PATH, "%s/%s.part", c->in->out, name);
    FILE *f = c->bad ? NULL : fopen(part, "wb");
    if (!f)
        fail(c, "The memory card cannot be written");
    return f;
}

static void finish(Ctx *c, FILE *f, const char *name, const char *part)
{
    char path[PATH];
    if (!f)
        return;
    int no = ferror(f);
    if (fclose(f) != 0 || no)
        fail(c, "The memory card is full or cannot be written");
    snprintf(path, sizeof path, "%s/%s", c->in->out, name);
    if (!c->bad && rename(part, path) != 0)
        fail(c, "The memory card cannot be written");
    if (c->bad)
        remove(part);
}

/* half of the rate: a low pass of 63 places, every second of them 0 but the middle one */
enum { TAPS = 16 };
int in_sound_halve(short *s, int n)
{
    static float h[TAPS];
    if (h[0] == 0)
        for (int k = 0; k < TAPS; k++) {
            double x = 2 * k + 1, w = 0.42 + 0.5 * cos(3.14159265358979 * x / 32) + 0.08 * cos(2 * 3.14159265358979 * x / 32);
            h[k] = (float)(sin(3.14159265358979 * x / 2) / (3.14159265358979 * x) * w);
        }
    enum { PAD = 2 * TAPS };
    int m = (n + 1) / 2;
    short back[PAD]; /* what stood before i: it is written over */
    memset(back, 0, sizeof back);
    for (int i = 0; i < m; i++) {
        int at = 2 * i;
        float v = 0.5f * s[at];
        for (int k = 0; k < TAPS; k++) {
            int l = at - (2 * k + 1), r = at + 2 * k + 1;
            v += h[k] * (float)((l < 0 ? 0 : back[l & (PAD - 1)]) + (r < n ? s[r] : 0));
        }
        back[at & (PAD - 1)] = s[at];
        if (at + 1 < n)
            back[(at + 1) & (PAD - 1)] = s[at + 1];
        s[i] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : lrintf(v));
    }
    return m;
}

/* one sound: "GCPM", its rate, samples of 16 bits, one channel */
static uint32_t write_sound(Ctx *c, InFsb *b, int sub, FILE *f)
{
    unsigned char *ogg;
    size_t size;
    if (in_fsb_ogg(b, sub, &ogg, &size) != 0) {
        fail(c, "A sound of the game cannot be read");
        return 0;
    }
    int ch = 0, rate = 0;
    short *s = NULL;
    int n = stb_vorbis_decode_memory(ogg, (int)size, &ch, &rate, &s);
    free(ogg);
    if (n < 0 || !s || ch < 1) {
        free(s);
        fail(c, "A sound of the game cannot be read");
        return 0;
    }
    if (ch > 1)
        for (int i = 0; i < n; i++) {
            int sum = 0;
            for (int k = 0; k < ch; k++)
                sum += s[i * ch + k];
            s[i] = (short)(sum / ch);
        }
    if (rate >= 40000) {
        n = in_sound_halve(s, n);
        rate /= 2;
    }
    uint8_t h[8] = "GCPM";
    put32(h + 4, (uint32_t)rate);
    fwrite(h, 1, 8, f);
    fwrite(s, 2, (size_t)n, f); /* little-endian processors only, as all of ours */
    free(s);
    return 8 + 2 * (uint32_t)n;
}

static int event_order(const void *a, const void *b)
{
    const Event *x = a, *y = b;
    return x->bank != y->bank ? x->bank - y->bank : strcmp(x->name, y->name);
}

typedef struct {
    const char *name;
    int first, count;
} Row;
static int row_order(const void *a, const void *b) { return strcmp(((const Row *)a)->name, ((const Row *)b)->name); }

static void step(Ctx *c, int *done, int all)
{
    ++*done;
    if (c->in->progress)
        c->in->progress(c->in->ctx, *done, all);
}

/* tools/convert/sound_map.py write_pack */
static void write_pack(Ctx *c, InFsb *fsb, int *done, int all)
{
    int nlist = 0, nrow = 0, nsound = 0;
    int *index[2], *who = keep(c, sizeof(int) * (size_t)(fsb[0].count + fsb[1].count + 1));
    for (int b = 0; b < 2; b++) {
        index[b] = keep(c, sizeof(int) * (size_t)(fsb[b].count + 1));
        for (int k = 0; index[b] && k < fsb[b].count; k++)
            index[b][k] = -1;
    }
    for (int e = 0; e < c->nev; e++)
        nlist += c->ev[e].nsub;
    Row *row = keep(c, sizeof *row * (size_t)(c->nev + 1));
    uint8_t *list = keep(c, 4 * (size_t)(nlist + 1));
    if (c->bad)
        return;
    nlist = 0;
    double song = -1e9;
    for (int e = 0; e < c->nev; e++) {
        const Event *x = &c->ev[e];
        const Level *l = level_of(x, MUSIC, 0);
        if (l && l->db > song)
            song = l->db;
        if (x->bank >= MUSIC)
            continue;
        double loudest = x->nlv ? -1e9 : -10.0, more = measured(c->in->measured, x->name);
        for (int k = 0; k < x->nlv; k++)
            if (x->lv[k].db > loudest)
                loudest = x->lv[k].db;
        Row *r = &row[nrow];
        *r = (Row){ x->name, nlist, 0 };
        for (int k = 0; k < x->nsub; k++) {
            int s = x->sub[k];
            if (s >= fsb[x->bank].count)
                continue;
            if (index[x->bank][s] < 0) {
                index[x->bank][s] = nsound;
                who[nsound++] = x->bank << 24 | s;
            }
            l = level_of(x, x->bank, s);
            int v = level((l ? l->db : loudest) + more), i = index[x->bank][s];
            uint8_t *p = list + 4 * nlist++;
            p[0] = (uint8_t)i, p[1] = (uint8_t)(i >> 8), p[2] = (uint8_t)v, p[3] = (uint8_t)(v >> 8);
            r->count++;
        }
        nrow += r->count > 0;
    }
    if (!nrow || nsound > 65535) {
        fail(c, "The game's sound banks have no sounds that we know");
        return;
    }
    char part[PATH];
    uint8_t *table = keep(c, 8 * (size_t)nsound), h[32] = "GCSF";
    FILE *f = begin(c, "sfx.pak", part);
    if (!f)
        return;
    fwrite(h, 1, 32, f);
    if (table)
        fwrite(table, 8, (size_t)nsound, f);
    uint64_t at = 32 + 8 * (uint64_t)nsound;
    for (int k = 0; k < nsound && !c->bad; k++) {
        uint32_t n = write_sound(c, &fsb[who[k] >> 24], who[k] & 0xFFFFFF, f);
        put32(table + 8 * k, (uint32_t)at), put32(table + 8 * k + 4, n);
        at += n;
        if (ferror(f) || at > 0x7FFFFFFF)
            fail(c, "The memory card is full or cannot be written");
        step(c, done, all);
    }
    if (!c->bad) {
        qsort(row, (size_t)nrow, sizeof *row, row_order);
        uint32_t name = 0;
        put32(h + 4, 2), put32(h + 8, (uint32_t)nsound), put32(h + 12, (uint32_t)nrow), put32(h + 16, (uint32_t)at);
        put32(h + 20, (uint32_t)at + 12 * (uint32_t)nrow), put32(h + 24, (uint32_t)at + 12 * (uint32_t)nrow + 4 * (uint32_t)nlist);
        put32(h + 28, (uint32_t)level(song > -1e8 ? song : -13.0));
        for (int k = 0; k < nrow; k++) {
            uint8_t r[12] = { 0 };
            put32(r, name), put32(r + 4, (uint32_t)row[k].first), put32(r + 8, (uint32_t)row[k].count);
            fwrite(r, 1, 12, f);
            name += (uint32_t)strlen(row[k].name) + 1;
        }
        fwrite(list, 4, (size_t)nlist, f);
        for (int k = 0; k < nrow; k++)
            fwrite(row[k].name, 1, strlen(row[k].name) + 1, f);
        c->rep->bytes += (double)ftello(f);
        fseeko(f, 0, SEEK_SET);
        fwrite(h, 1, 32, f);
        fwrite(table, 8, (size_t)nsound, f);
    }
    finish(c, f, "sfx.pak", part);
    c->rep->sounds = nsound, c->rep->events = nrow;
}

/* ---- the music: how a track's timeline plays ---- */

typedef struct {
    int sub, intro, once; /* intro: -1 none */
    double delay, loop;   /* loop 0: at the sound's end */
    int ok;
} Track;

typedef struct {
    double length, start;
    int sub, count;
} Part;

static int part_less(const Part *a, const Part *b) /* a before b: shorter; later; sound; count */
{
    if (a->length != b->length)
        return a->length < b->length;
    if (a->start != b->start)
        return a->start > b->start;
    return a->sub != b->sub ? a->sub < b->sub : a->count < b->count;
}

/* the volume that a parameter's curve gives at param */
static double curve_at(const Chunk *k, double param)
{
    if (!k || k->n < 36)
        return 0;
    uint32_t n = u16(k->d + 32) >> 1, size = u16(k->d + 34);
    if (!n || size < 8 || 36 + (uint64_t)n * size > k->n)
        return 0;
    for (uint32_t i = 0; i + 1 < n; i++) {
        const uint8_t *p = k->d + 36 + i * size, *q = p + size;
        double x0 = (double)f32(p), x1 = (double)f32(q);
        if (x0 <= param && param <= x1 && x1 > x0)
            return (double)f32(p + 4) + ((double)f32(q + 4) - (double)f32(p + 4)) * (param - x0) / (x1 - x0);
    }
    return (double)f32(k->d + 36 + (n - 1) * size + 4);
}

static Track music_track(Ctx *c, const Mix *m, const Bank *b, const Chunk *ev, double param)
{
    static const double TICK = 48000.0;
    Track t = { 0, -1, 0, 0, 0, 0 };
    const Chunk *tl = NULL;
    for (int i = 0; i < b->count; i++)
        if (is(b->c[i].id, "TLNB") && b->c[i].n >= 34 && memcmp(b->c[i].d, ev->d + 32, 16) == 0)
            tl = &b->c[i];
    if (!tl)
        return t;
    int o[5] = { 32 };
    for (int k = 0; k < 4; k++)
        if ((o[k + 1] = guid_list(tl->d, tl->n, (uint32_t)o[k])) < 0)
            return t;
    Part *part = NULL;
    int np = 0, cap = 0;
    for (int l = 0; l < 2; l++) {
        uint32_t n = u16(tl->d + o[l]) >> 1, size = n ? u16(tl->d + o[l] + 2) : 0;
        for (uint32_t i = 0; i < n && size >= 24; i++) {
            const uint8_t *x = tl->d + o[l] + 4 + i * size;
            int k = map_get(&m->insts, x);
            if (k < 0 || m->inst[k].kind == 'E')
                continue;
            const Inst *in = &m->inst[k];
            const uint8_t *target = in->target;
            if (in->kind == 'M') /* a playlist: its first sound */
                for (uint32_t j = 0; j + 16 <= in->nlist; j++) {
                    int y = map_get(&m->insts, in->list + j);
                    if (y >= 0 && m->inst[y].kind != 'E') {
                        target = m->inst[y].target;
                        break;
                    }
                }
            int w = map_get(&m->waves, target), quiet = 0;
            const Chunk *curve = NULL;
            for (int j = 0; j < b->count; j++) /* a parameter moves the volume of the bus it goes to */
                if (is(b->c[j].id, "CTRL") && b->c[j].n >= 52 && u32(b->c[j].d + 48) == 0 && memcmp(b->c[j].d + 16, in->out, 16) == 0) {
                    curve = NULL;
                    for (int q = 0; q < b->count; q++)
                        if (is(b->c[q].id, "CURV") && b->c[q].n >= 36 && memcmp(b->c[q].d, b->c[j].d + 32, 16) == 0)
                            curve = &b->c[q];
                }
            quiet = curve_at(curve, param) < -30.0;
            if (w < 0 || quiet || !grow(c, &part, np, &cap, sizeof *part))
                continue;
            part[np++] = (Part){ u32(x + 20) / TICK, u32(x + 16) / TICK, w & 0xFFFFFF, in->count };
        }
    }
    if (np) {
        Part best = part[0];
        for (int i = 1; i < np; i++)
            if (part_less(&best, &part[i]))
                best = part[i];
        t = (Track){ best.sub, -1, best.count == 0, best.start, 0, 1 };
        for (int i = 0; i < np && t.intro < 0; i++)
            if (fabs(part[i].start + part[i].length - best.start) < 0.02)
                t.intro = part[i].sub, t.delay = part[i].start;
        /* a loop region: a transition to itself, from its end back to the marker with its GUID */
        uint32_t n = u16(tl->d + o[3]) >> 1, size = n ? u16(tl->d + o[3] + 2) : 0;
        for (uint32_t i = 0; i < n && size >= 20; i++) {
            const uint8_t *x = tl->d + o[3] + 4 + i * size;
            for (int j = 0; j < b->count; j++) {
                const Chunk *k = &b->c[j];
                if (!is(k->id, "TRNB") || k->n < 40 || memcmp(k->d, k->d + 16, 16) != 0 || memcmp(k->d, x, 16) != 0)
                    continue;
                double from = u32(x + 16) / TICK, end = u32(k->d + 36) / TICK;
                if (fabs(from - best.start) < 0.05 && end > best.start)
                    t.loop = end - best.start, t.once = 0;
            }
        }
    }
    free(part);
    return t;
}

static int line_order(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void write_track(Ctx *c, InFsb *b, int k, const char *name)
{
    unsigned char *ogg;
    size_t n;
    char part[PATH];
    if (in_fsb_ogg(b, k, &ogg, &n) != 0) {
        fail(c, "A music track of the game cannot be read");
        return;
    }
    FILE *f = begin(c, name, part);
    if (f)
        fwrite(ogg, 1, n, f);
    finish(c, f, name, part);
    free(ogg);
    c->rep->bytes += (double)n;
}

/* which tracks: the lines of index.txt; use[k]: the file of sound k is needed */
static int music_index(Ctx *c, const InFsb *fsb, uint8_t *use, char **line)
{
    Mix m = { 0 };
    const Bank *b = &c->bank[MUSIC];
    int nline = 0;
    mix_read(c, &m, b, MUSIC);
    mix_done(&m);
    for (int e = 0; e < c->nev && !c->bad; e++) {
        const Event *x = &c->ev[e];
        int k = x->bank == MUSIC ? map_get(&m.events, x->g) : -1;
        if (k < 0)
            continue;
        Track t[2]; /* the parameter at 0 and at 1 (the main menu's other layer) */
        for (int p = 0; p < 2; p++) {
            t[p] = music_track(c, &m, b, m.body[k], p);
            const Track *q = &t[p];
            if (!q->ok || (p && t[0].ok && q->sub == t[0].sub && q->intro == t[0].intro && q->once == t[0].once && q->delay == t[0].delay && q->loop == t[0].loop))
                continue;
            const Level *l = level_of(x, MUSIC, q->sub);
            if (!l || q->sub >= fsb->count || q->intro >= fsb->count)
                continue;
            use[q->sub] = 1;
            char intro[16] = "-";
            if (q->intro >= 0) {
                use[q->intro] = 1;
                snprintf(intro, sizeof intro, "%03d.ogg", q->intro + 1);
            }
            size_t n = strlen(x->name) + 96;
            if ((line[nline] = keep(c, n)))
                snprintf(line[nline++], n, "%s%s %03d.ogg %s %d %d %d %d\n", x->name, p ? "@1" : "", q->sub + 1, intro, level(l->db),
                         (int)nearbyint(1000 * q->loop), (int)nearbyint(1000 * q->delay), q->once);
        }
    }
    mix_free(&m);
    if (nline)
        qsort(line, (size_t)nline, sizeof *line, line_order);
    return nline;
}

int in_sound_make(const InSound *job, InSoundReport *rep)
{
    Ctx ctx = { job, rep, 0, NULL, 0, 0, { { 0 } }, NULL, 0, 0 }, *c = &ctx;
    Bank strings = { 0 };
    Map ids = { 0 };
    InFsb fsb[3] = { { 0 } };
    char **name = NULL, path[PATH];
    int names = 0, done = 0, all = 1;
    memset(rep, 0, sizeof *rep);
    if (read_bank(c, "Master Bank.strings.bank", &strings) != 0)
        fail(c, "The file resources/Master Bank.strings.bank is missing");
    for (int b = 0; b < BANKS && !c->bad; b++)
        if (read_bank(c, BANK[b], &c->bank[b]) != 0 && (b == 0 || b == MUSIC))
            fail(c, b ? "The file resources/music.bank is missing" : "The file resources/sfx.bank is missing");
    if (!c->bad)
        string_table(c, &strings, &ids, &name, &names);
    for (int b = 0; b < BANKS && !c->bad; b++)
        bank_events(c, b, &ids, name);
    if (!c->bad)
        bank_levels(c);
    if (!c->bad && c->nev)
        qsort(c->ev, (size_t)c->nev, sizeof *c->ev, event_order);
    for (int b = 0; b < 3 && !c->bad; b++) {
        snprintf(path, sizeof path, "%s/resources/%s", job->game, BANK[b]);
        if (in_fsb_open(&fsb[b], path) != 0 && b != 1)
            fail(c, "A sound bank of the game is damaged");
    }
    uint8_t *use = keep(c, (size_t)fsb[MUSIC].count + 1);
    char **line = keep(c, sizeof *line * (size_t)(2 * c->nev + 1));
    if (!c->bad) {
        int n = music_index(c, &fsb[MUSIC], use, line);
        for (int k = 0; k < fsb[MUSIC].count; k++)
            rep->files += use[k];
        all = rep->files + 1;
        uint8_t *hit = keep(c, 1 << 17); /* sounds of the pack: for the progress */
        for (int e = 0; hit && e < c->nev; e++)
            for (int k = 0; c->ev[e].bank < MUSIC && k < c->ev[e].nsub; k++) {
                int s = c->ev[e].sub[k];
                if (s < fsb[c->ev[e].bank].count && s < 65536 && !hit[c->ev[e].bank * 65536 + s])
                    hit[c->ev[e].bank * 65536 + s] = 1, all++;
            }
        if (!c->bad)
            write_pack(c, fsb, &done, all);
        snprintf(path, sizeof path, "%s/music", job->out);
        if (!c->bad && mkdir(path, 0777) != 0 && errno != EEXIST)
            fail(c, "The memory card cannot be written");
        for (int k = 0; k < fsb[MUSIC].count && !c->bad; k++)
            if (use[k]) {
                snprintf(path, sizeof path, "music/%03d.ogg", k + 1);
                write_track(c, &fsb[MUSIC], k, path);
                step(c, &done, all);
            }
        if (!c->bad)
            write_track(c, &fsb[MUSIC], 0, "music.ogg");
        step(c, &done, all);
        if (!c->bad) { /* the list last: with it the music is complete */
            FILE *f = begin(c, "music/index.txt", path);
            for (int k = 0; f && k < n; k++)
                fputs(line[k], f);
            finish(c, f, "music/index.txt", path);
        }
        rep->tracks = n;
    }
    for (int b = 0; b < 3; b++)
        in_fsb_close(&fsb[b]);
    for (int b = 0; b < BANKS; b++)
        free(c->bank[b].c);
    free(strings.c), free(ids.k), free(c->ev);
    for (int i = 0; i < c->nmem; i++)
        free(c->mem[i]);
    free(c->mem);
    return c->bad ? -1 : 0;
}
