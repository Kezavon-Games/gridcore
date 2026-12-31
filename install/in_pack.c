#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#include "in_pack.h"

#include <ctype.h>
#include <math.h>
#include <regex.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "in_font.h"
#include "in_img.h"
#include "in_res.h"

enum { SETS = 6 };
static const char *const SET[SETS] = { "grass", "sand", "snow", "acid", "volcano", "lava" };
enum { LOCATED = 1, ALPHA4 = 2, NAME = 200, KEYS = 8, SQUADS = 32, STEP_X = 28, STEP_Y = 21, ROW_W = 38, ROW_H = 46 };
#define HUD 1.5 /* the interface: 1.5 times the game's 1:1 layout */
#define POD 1.2 /* the menus */

typedef struct {
    const char *name, *image[SETS]; /* the picture: the tile set's own where it has one */
    int x2, y2, frames, time_ms, height, loop, row;
} Anim;

typedef struct { const char *name; int x, y; } Place;

typedef struct {
    const char *name;
    int w, h, x, y, flags, board;
    int64_t at, mask_at; /* of the pixels and of the mask in the file */
    int next;        /* the same hash */
} Entry;

typedef struct { const char *stem; const unsigned char (*to)[3]; } Paint;

typedef struct {
    const InPack *job;
    InPackReport *rep;
    InRes res;
    Anim *a;
    int an, acap;
    Place *place;
    int places, pcap;
    Entry *e;
    int en, ecap, bucket[4096];
    FILE *f;
    int64_t at;
    char *block[256]; /* the names' memory */
    int blocks;
    size_t used;
    unsigned char squad[SQUADS][KEYS][3]; /* each squad's colours in the order of KEY */
    int squads;
    Paint paint[128];
    int paints;
    const char *turned[64]; /* pictures that turn as the shells do */
    int turns;
    double fx, fy;
    int bad;
} C;

static const unsigned char KEY[KEYS][3] = { { 0x88, 0x7e, 0x44 }, { 0x3f, 0x4b, 0x32 }, { 0x43, 0x48, 0x44 }, { 0x0f, 0x16, 0x10 },
                                            { 0x22, 0x24, 0x22 }, { 0x1d, 0x28, 0x1f }, { 0x86, 0x92, 0x78 }, { 0xdd, 0x8d, 0x8c } };

/* ---- small things ---- */

static void fail(C *c, const char *fmt, ...)
{
    if (c->bad)
        return;
    va_list v;
    va_start(v, fmt);
    vsnprintf(c->rep->error, sizeof c->rep->error, fmt, v);
    va_end(v);
    c->bad = 1;
}

static const char *keep(C *c, const char *s)
{
    enum { BLOCK = 32768 };
    size_t n = strlen(s) + 1;
    if (!c->blocks || c->used + n > BLOCK) {
        if (c->blocks == 256 || n > BLOCK || !(c->block[c->blocks] = malloc(BLOCK))) {
            fail(c, "Not enough memory");
            return "";
        }
        c->blocks++, c->used = 0;
    }
    char *p = c->block[c->blocks - 1] + c->used;
    memcpy(p, s, n);
    c->used += n;
    return p;
}

static int starts(const char *s, const char *with) { return strncmp(s, with, strlen(with)) == 0; }
static int ends(const char *s, const char *with)
{
    size_t a = strlen(s), b = strlen(with);
    return a >= b && strcmp(s + a - b, with) == 0;
}

/* s against a pattern (a constant: each is made ready once) */
static int like(const char *s, const char *pattern)
{
    static struct { const char *p; regex_t r; } have[32];
    static int n;
    int k = 0;
    while (k < n && have[k].p != pattern)
        k++;
    if (k == n) {
        if (n == 32 || regcomp(&have[n].r, pattern, REG_EXTENDED | REG_NOSUB) != 0)
            return 0;
        have[n++].p = pattern;
    }
    return regexec(&have[k].r, s, 0, NULL, 0) == 0;
}
static const char PILOT[] = "^Pilot_[A-Za-z0-9]+\\.png$", NPC[] = "^[a-z]+[0-9]+\\.png$";

static int half_down(int v) { return v >= 0 ? v / 2 : -((1 - v) / 2); }

static char *read_text(const char *folder, const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *t = n >= 0 && n < 8 << 20 ? malloc((size_t)n + 1) : NULL;
    if (t)
        t[fread(t, 1, (size_t)n, f)] = 0;
    fclose(f);
    return t;
}

/* The line's words; the next line in *text */
static int words(const char **text, char w[][NAME], int most)
{
    int n = 0;
    const char *p = *text;
    while (*p && *p != '\n') {
        while (*p == ' ' || *p == '\t' || *p == '\r')
            p++;
        int k = 0;
        for (; *p && !isspace((unsigned char)*p); p++)
            if (n < most && k < NAME - 1)
                w[n][k++] = *p;
        if (k)
            w[n][k] = 0;
        n += k > 0 || (n >= most && p[-1] != ' ');
    }
    *text = *p ? p + 1 : p;
    return n;
}

/* ---- the picture files ---- */

static int file(const C *c, const char *name)
{
    char n[NAME + 32];
    snprintf(n, sizeof n, "img/%s", name);
    return in_res_find(&c->res, n);
}
static int have_file(const C *c, const char *name) { return file(c, name) >= 0; }

static InImg raw(C *c, const char *name)
{
    InImg a = { 0, 0, NULL };
    int k = file(c, name);
    if (k >= 0 && !c->bad) {
        a.px = in_res_image(&c->res, k, &a.w, &a.h);
        if (!a.px)
            fail(c, "A picture of the game cannot be read: %s", name);
    }
    return a;
}

static void recolor(InImg *a, const unsigned char (*to)[3])
{
    for (int i = 0; i < a->w * a->h; i++)
        for (int k = 0; k < KEYS; k++)
            if (!memcmp(a->px + i * 4, KEY[k], 3)) {
                memcpy(a->px + i * 4, to[k], 3);
                break;
            }
}

/* The picture, a mech's in its squad's colours. px NULL: not there */
static InImg art(C *c, const char *name)
{
    InImg a = raw(c, name);
    if (!a.px || !(starts(name, "units/player/") || starts(name, "advanced/units/player/")))
        return a;
    const Paint *best = NULL;
    for (int i = 0; i < c->paints; i++) {
        size_t n = strlen(c->paint[i].stem);
        if (!strncmp(name, c->paint[i].stem, n) && (name[n] == '.' || name[n] == '_') && (!best || n > strlen(best->stem)))
            best = &c->paint[i];
    }
    if (best)
        recolor(&a, best->to);
    return a;
}

/* Each file below img/DIR (DIR ends with "/"): i is its number, f its name after DIR */
#define EACH(dir, i, f)                                                                                                     \
    for (int i = in_res_first(&c->res, "img/" dir); !c->bad && i < c->res.count && starts(c->res.e[i].name, "img/" dir); i++) \
        for (const char *f = c->res.e[i].name + sizeof("img/" dir) - 1; f; f = NULL)
static int here(const char *f) { return !strchr(f, '/') && ends(f, ".png"); }

/* ---- the pictures of the pack ---- */

static unsigned hash(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s)
        h = (h ^ (unsigned char)*s++) * 16777619u;
    return h % 4096;
}

static Entry *entry(const C *c, const char *name)
{
    for (int i = c->bucket[hash(name)]; i >= 0; i = c->e[i].next)
        if (!strcmp(c->e[i].name, name))
            return &c->e[i];
    return NULL;
}

/* More than 10 % of the visible pixels are partly transparent */
static int soft(const InImg *a)
{
    int all = 0, part = 0;
    for (int i = 0; i < a->w * a->h; i++) {
        int v = a->px[i * 4 + 3];
        all += v >= 16, part += v >= 16 && v < 240;
    }
    return all > 0 && part * 10 > all;
}

/* a (it is freed) as the picture of that name; a second one of a name is a fault of this file */
static void put(C *c, InImg a, const Place *at, const char *fmt, ...)
{
    char name[NAME];
    va_list v;
    va_start(v, fmt);
    vsnprintf(name, sizeof name, fmt, v);
    va_end(v);
    if (!a.px)
        fail(c, "Not enough memory for a picture (%s)", name);
    else if (entry(c, name))
        fail(c, "Two pictures of one name: %s", name);
    if (!c->bad && c->en == c->ecap) {
        Entry *e = realloc(c->e, sizeof *e * (size_t)(c->ecap = c->ecap * 2 + 1024));
        if (!e)
            fail(c, "Not enough memory");
        else
            c->e = e;
    }
    int four = !c->bad && soft(&a);
    size_t pix = (size_t)a.w * (size_t)a.h * 2, line = (size_t)(four ? (a.w + 1) / 2 : (a.w + 7) / 8);
    size_t pad = (4 - pix % 4) % 4, mask = line * (size_t)a.h, all = pix + pad + mask + (4 - mask % 4) % 4;
    unsigned char *b = c->bad ? NULL : calloc(all, 1);
    if (b) {
        for (int i = 0; i < a.w * a.h; i++) {
            const unsigned char *p = a.px + i * 4;
            unsigned t = (unsigned)(p[0] >> 3) << 11 | (unsigned)(p[1] >> 2) << 5 | p[2] >> 3;
            b[i * 2] = (unsigned char)t, b[i * 2 + 1] = (unsigned char)(t >> 8);
            unsigned char *m = b + pix + pad + (size_t)(i / a.w) * line;
            int x = i % a.w;
            if (four)
                m[x / 2] |= (unsigned char)(p[3] >> 4 << (x % 2 ? 0 : 4));
            else if (p[3] >= 128)
                m[x / 8] |= (unsigned char)(0x80 >> x % 8);
        }
        Entry *e = &c->e[c->en];
        *e = (Entry){ keep(c, name), a.w, a.h, at ? at->x : 0, at ? at->y : 0, (at ? LOCATED : 0) | (four ? ALPHA4 : 0), 0,
                      c->at, c->at + (int64_t)(pix + pad), 0 };
        unsigned h = hash(name);
        e->next = c->bucket[h], c->bucket[h] = c->en++;
        if (fwrite(b, 1, all, c->f) != all)
            fail(c, "The memory card is full");
        c->at += (int64_t)all;
        if (c->job->progress)
            c->job->progress(c->job->ctx, c->en);
    } else
        fail(c, "Not enough memory for a picture (%s)", name);
    free(b);
    in_img_free(&a);
}

static InImg done_with(InImg *a, InImg made) /* frees a */
{
    in_img_free(a);
    return made;
}
static InImg sized(InImg a, double f) { return a.px ? done_with(&a, in_img_resample(&a, f)) : a; }
static InImg lined(InImg a) { return a.px ? done_with(&a, in_img_outline(&a)) : a; }

/* src f times as large under the name out, if the game has it */
static void put_sized(C *c, const char *src, double f, const char *out)
{
    if (have_file(c, src))
        put(c, sized(art(c, src), f), NULL, "%s", out);
}

static void put_tinted(C *c, const char *src, double f, const char *out, int r, int g, int b)
{
    InImg a = art(c, src);
    if (!a.px)
        return;
    in_img_tint(&a, r, g, b);
    put(c, sized(a, f), NULL, "%s", out);
}

/* ---- animations and places ---- */

static Anim *anim(const C *c, const char *name)
{
    for (int i = 0; i < c->an; i++)
        if (!strcmp(c->a[i].name, name))
            return &c->a[i];
    return NULL;
}

static void put_anim(C *c, const char *name, const char *image, Anim v)
{
    Anim *a = anim(c, name);
    if (!a) {
        if (c->an == c->acap) {
            Anim *p = realloc(c->a, sizeof *p * (size_t)(c->acap = c->acap * 2 + 512));
            if (!p) {
                fail(c, "Not enough memory");
                return;
            }
            c->a = p;
        }
        a = &c->a[c->an++];
        v.name = keep(c, name);
    } else
        v.name = a->name;
    v.image[0] = image;
    *a = v;
}

static const Place *place(const C *c, const char *name)
{
    for (int i = 0; i < c->places; i++)
        if (!strcmp(c->place[i].name, name))
            return &c->place[i];
    return NULL;
}

static void read_places(C *c)
{
    char w[4][NAME];
    for (const char *t = c->job->locs; *t && !c->bad;) {
        if (words(&t, w, 4) != 4 || strcmp(w[0], "LOC"))
            continue;
        Place *p = (Place *)place(c, w[1]);
        if (!p) {
            if (c->places == c->pcap) {
                Place *q = realloc(c->place, sizeof *q * (size_t)(c->pcap = c->pcap * 2 + 256));
                if (!q) {
                    fail(c, "Not enough memory");
                    return;
                }
                c->place = q;
            }
            p = &c->place[c->places++];
            p->name = keep(c, w[1]);
        }
        p->x = (int)atof(w[2]), p->y = (int)atof(w[3]);
    }
}

static void read_anims(C *c)
{
    char w[9][NAME];
    for (const char *t = c->job->anims; *t && !c->bad;) {
        if (words(&t, w, 9) != 9 || strcmp(w[0], "ANIM"))
            continue;
        double time = atof(w[7]), loop = atof(w[8]);
        int frames = (int)atof(w[5]);
        Anim v = { NULL, { NULL }, (int)(atof(w[3]) * 2), (int)(atof(w[4]) * 2), frames > 0 ? frames : 0,
                   time < 0 ? 0xFFFF : in_img_round(time * 1000), (int)atof(w[6]), loop < 0 ? 0xFF : (int)loop, 0 };
        put_anim(c, w[1], keep(c, w[2]), v);
    }
}

/* "pawn:TYPE" and the like from the lines PAWN TYPE IMAGE OFFSET */
static void add_pawns(C *c)
{
    static const char *const KIND[][2] = { { "pawn_death:", "d" }, { "pawn_broken:", "_broken" }, { "pawn_wbroken:", "w_broken" },
                                           { "pawn_water:", "w" }, { "pawn_off:", "off" }, { "pawn_emerge:", "e" } };
    char w[4][NAME], n[2 * NAME];
    for (const char *t = c->job->pawns; *t && !c->bad;) {
        if (words(&t, w, 4) != 4 || strcmp(w[0], "PAWN"))
            continue;
        snprintf(n, sizeof n, "%sa", w[2]);
        const Anim *a = anim(c, n);
        a = a ? a : anim(c, w[2]);
        for (int k = -1; k < 6; k++) {
            if (k >= 0) {
                snprintf(n, sizeof n, "%s%s", w[2], KIND[k][1]);
                a = anim(c, n);
            }
            if (!a)
                continue;
            Anim v = *a;
            v.row = (int)atof(w[3]);
            snprintf(n, sizeof n, "%s%s", k < 0 ? "pawn:" : KIND[k][0], w[1]);
            put_anim(c, n, v.image[0], v);
        }
    }
}

/* The base folder's name for a picture of the Advanced Edition; each tile set's own picture */
static void find_images(C *c)
{
    char n[NAME + 16];
    for (int i = 0; i < c->an; i++) {
        Anim *a = &c->a[i];
        snprintf(n, sizeof n, "advanced/%s", a->image[0]);
        if (!have_file(c, a->image[0]) && have_file(c, n))
            a->image[0] = keep(c, n);
        const char *g = strstr(a->image[0], "combat/tiles_grass/");
        for (int s = 1; s < SETS; s++) {
            a->image[s] = a->image[0];
            if (!g)
                continue;
            snprintf(n, sizeof n, "%.*scombat/tiles_%s/%s", (int)(g - a->image[0]), a->image[0], SET[s], g + 19);
            if (have_file(c, n))
                a->image[s] = keep(c, n);
        }
    }
}

/* The frames across and the rows of colours that the animations give the picture */
static void cells(const C *c, const char *name, int set, int *cols, int *rows)
{
    *cols = *rows = 1;
    for (int i = 0; i < c->an; i++) {
        const Anim *a = &c->a[i];
        if (strcmp(a->image[set], name))
            continue;
        *cols = a->frames > *cols ? a->frames : *cols;
        *rows = a->height > *rows ? a->height : *rows;
    }
}

/* ---- the scripts' files ---- */

static int number(const char **p, int *v)
{
    char *e;
    long n = strtol(*p, &e, 10);
    if (e == *p)
        return 0;
    *p = e, *v = (int)n;
    return 1;
}
static int sign(const char **p, const char *s) /* s after spaces */
{
    while (isspace((unsigned char)**p))
        (*p)++;
    if (!starts(*p, s))
        return 0;
    *p += strlen(s);
    return 1;
}

/* The squads' colours (scripts/color_map.lua), and which mech has which */
static void read_colors(C *c)
{
    char *t = read_text(c->job->game, "scripts/color_map.lua");
    if (!t) {
        fail(c, "A file of the game is missing: scripts/color_map.lua");
        return;
    }
    for (char *p = t; (p = strstr(p, "--"));) { /* the remarks */
        char *e = starts(p, "--[[") ? strstr(p, "]]") : strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) + (starts(p, "--[[") ? 2 : 0) : strlen(p);
        memset(p, ' ', n);
    }
    unsigned char row[KEYS][3], first[KEYS][3];
    int n = 0;
    for (const char *p = t; *p; p++) {
        if (*p == '{')
            n = 0;
        else if (*p == '}') {
            if (n >= KEYS && c->squads < SQUADS) {
                if (!c->squads)
                    memcpy(first, row, sizeof row);
                memcpy(c->squad[c->squads++], row, sizeof row);
            }
            n = 0;
        } else if (starts(p, "GL_Color")) {
            const char *q = p + 8;
            int r, g, b;
            if (sign(&q, "(") && number(&q, &r) && sign(&q, ",") && number(&q, &g) && sign(&q, ",") && number(&q, &b) && n < KEYS)
                row[n][0] = (unsigned char)r, row[n][1] = (unsigned char)g, row[n][2] = (unsigned char)b;
            n++;
        }
    }
    free(t);
    int order[KEYS], ok = c->squads > 0;
    for (int k = 0; ok && k < KEYS; k++) {
        order[k] = -1;
        for (int i = 0; i < KEYS; i++)
            if (!memcmp(first[i], KEY[k], 3))
                order[k] = i;
        ok = order[k] >= 0;
    }
    if (!ok) {
        fail(c, "scripts/color_map.lua is not the file that this version knows");
        return;
    }
    for (int s = 0; s < c->squads; s++) { /* in KEY's order; no two of a squad the same on the screen */
        memcpy(row, c->squad[s], sizeof row);
        for (int k = 0; k < KEYS; k++) {
            unsigned char *q = c->squad[s][k];
            memcpy(q, row[order[k]], 3);
            for (int i = 0; i < k; i++) {
                const unsigned char *o = c->squad[s][i];
                if (o[0] >> 3 == q[0] >> 3 && o[1] >> 2 == q[1] >> 2 && o[2] >> 3 == q[2] >> 3)
                    q[1] = (unsigned char)(q[1] + 4), i = -1;
            }
        }
    }
    char w[4][NAME];
    for (const char *p = c->job->pawns; *p;) {
        if (words(&p, w, 4) != 4 || strcmp(w[0], "PAWN"))
            continue;
        const Anim *a = anim(c, w[2]);
        int s = atoi(w[3]), i = 0;
        if (!a || !strstr(a->image[0], "units/player/") || s < 0 || s >= c->squads)
            continue;
        snprintf(w[0], NAME, "%.*s", (int)strlen(a->image[0]) - 4, a->image[0]);
        while (i < c->paints && strcmp(c->paint[i].stem, w[0]))
            i++;
        if (i < c->paints && s == 0) /* two mechs of one picture: the one with a squad's colours */
            continue;
        if (i == c->paints && c->paints < (int)(sizeof c->paint / sizeof c->paint[0]))
            c->paint[c->paints++].stem = keep(c, w[0]);
        if (i < c->paints)
            c->paint[i].to = (const unsigned char(*)[3])c->squad[s];
    }
}

static void read_turned(C *c)
{
    char *t = read_text(c->job->game, "scripts/emitters.lua"), n[NAME];
    for (const char *p = t; p && (p = strstr(p, "image"));) {
        p += 5;
        const char *q = p;
        int k = 0;
        if (!sign(&q, "=") || !sign(&q, "\""))
            continue;
        while (*q && *q != '"' && k < NAME - 1)
            n[k++] = *q++;
        n[k] = 0;
        if (ends(n, ".png") && c->turns < 64)
            c->turned[c->turns++] = keep(c, n);
    }
    free(t);
}

/* ---- the parts of a pack ---- */

static void board_picture(C *c, const char *name, int set)
{
    static const char SHELL[] = "^((advanced/)?effects/(shotup|upshot)_[^/]*|effects/shot_artimech)\\.png$";
    InImg a = art(c, name);
    if (!a.px)
        return;
    int cols, rows, larger = c->job->step_x != STEP_X || c->job->step_y != STEP_Y;
    cells(c, name, set, &cols, &rows);
    const char *base = strrchr(name, '/') + 1;
    cols = starts(base, "building_sheet") ? 3 : !strcmp(base, "mountain_explode.png") ? 13 : !strcmp(base, "building_collapse.png") ? 12 : cols;
    if (larger)
        a = done_with(&a, in_img_cells(&a, cols, rows, c->fx, c->fy));
    const Place *l = place(c, name);
    Place at = { 0 };
    if (l)
        at = (Place){ NULL, larger ? in_img_scale_place(l->x, c->fx) : l->x, larger ? in_img_scale_place(l->y, c->fy) : l->y };
    int turn = like(name, SHELL);
    for (int i = 0; i < c->turns; i++)
        turn |= !strcmp(c->turned[i], name);
    for (int k = 1; turn && a.px && k < 16; k++)
        put(c, in_img_rotate(&a, k * 360.0 / 16), NULL, "%s@%d", name, k);
    if (a.px && (!strcmp(name, "combat/artillery_icon_up.png") || !strcmp(name, "combat/artillery_icon_down.png")))
        for (int d = 0; d < 4; d++) { /* a place for each direction; up and right are mirrored */
            char n[NAME];
            snprintf(n, sizeof n, "%.*s_%d", (int)strlen(name) - 4, name, d);
            const Place *q = place(c, n);
            if (!q)
                continue;
            Place t = { NULL, larger ? in_img_scale_place(q->x, c->fx) : q->x, larger ? in_img_scale_place(q->y, c->fy) : q->y };
            put(c, d < 2 ? in_img_mirror(&a) : in_img_cut(&a, 0, 0, a.w, a.h), &t, "%s.png", n);
        }
    put(c, a, l ? &at : NULL, "%s", name);
    Entry *e = c->bad ? NULL : entry(c, name);
    if (e)
        e->board = 1;
}

/* Everything on the board */
static void board(C *c)
{
    static const char *const FOLDER[] = { "combat/", "units/", "effects/", "weapons/", "advanced/units/player/", "advanced/units/mission/",
                                          "advanced/units/snowbots/", "advanced/units/aliens/", "advanced/combat/", "advanced/effects/",
                                          "advanced/weapons/" };
    for (size_t d = 0; d < sizeof FOLDER / sizeof FOLDER[0]; d++) {
        char dir[64];
        snprintf(dir, sizeof dir, "img/%s", FOLDER[d]);
        for (int i = in_res_first(&c->res, dir); !c->bad && i < c->res.count && starts(c->res.e[i].name, dir); i++) {
            const char *name = c->res.e[i].name + 4;
            int set = 0;
            if (!ends(name, ".png"))
                continue;
            if (like(name, "^combat/tiles_[a-z]+/")) {
                size_t len = strcspn(name + 13, "/");
                while (set < SETS && (strlen(SET[set]) != len || strncmp(name + 13, SET[set], len)))
                    set++;
            }
            if (set < SETS) /* the pictures of a set that no island has stay out */
                board_picture(c, name, set);
        }
    }
}

/* The size of the animation's first frame, its row's place */
static InImg first_frame(const Anim *v, const InImg *a)
{
    int frames = v->frames > 1 && a->w >= v->frames ? v->frames : 1, rows = v->height > 0 && a->h % v->height == 0 ? v->height : 1;
    int w = a->w / frames, h = a->h / rows;
    return in_img_cut(a, 0, (v->row < rows - 1 ? v->row : rows - 1) * h, w, h);
}

static void small_name(char *out, const char *image) /* NAME.png, NAME_a.png -> NAME_ns.png */
{
    size_t n = strlen(image) - 4;
    if (n > 2 && !strncmp(image + n - 2, "_a", 2))
        n -= 2;
    snprintf(out, NAME, "%.*s_ns.png", (int)n, image);
}

static void units(C *c)
{
    char ns[NAME], n[NAME + 8];
    for (int i = 0; i < c->an && !c->bad; i++) {
        const Anim v = c->a[i];
        if (!starts(v.name, "pawn:") || !have_file(c, v.image[0]))
            continue;
        const char *type = v.name + 5;
        int mech = strstr(v.image[0], "units/player/") != NULL;
        small_name(ns, v.image[0]);
        InImg a = art(c, v.image[0]);
        if (!a.px)
            return;
        InImg one = first_frame(&v, &a);
        in_img_free(&a);
        if (!one.px) {
            fail(c, "Not enough memory");
            return;
        }
        if (mech) {
            put(c, in_img_resample(&one, 1.75), NULL, "hudbig/mech/%s.png", type);
            put(c, in_img_cut(&one, 0, 0, one.w, one.h), NULL, "src/mech/%s.png", type);
            snprintf(n, sizeof n, "src/%s", ns);
            if (have_file(c, ns) && !entry(c, n))
                put(c, art(c, ns), NULL, "%s", n);
        }
        int x0 = one.w, x1 = 0, y0 = one.h, y1 = 0;
        for (int y = 0; y < one.h; y++)
            for (int x = 0; x < one.w; x++)
                if (one.px[(y * one.w + x) * 4 + 3] > 127) {
                    x0 = x < x0 ? x : x0, x1 = x + 1 > x1 ? x + 1 : x1;
                    y0 = y < y0 ? y : y0, y1 = y + 1;
                }
        if (x1 > x0 && !(mech && have_file(c, ns)) && like(type, "^[A-Za-z0-9_]+$")) { /* the name plate's picture */
            double f = 0.75, fw = 24.0 / (x1 - x0), fh = 24.0 / (y1 - y0);
            f = fw < f ? fw : f, f = fh < f ? fh : f;
            put(c, lined(sized(in_img_cut(&one, x0, y0, x1 - x0, y1 - y0), f)), NULL, "hudscan/%s.png", type);
        }
        in_img_free(&one);
    }
}

static void colors(C *c)
{
    InImg a = in_img_new(KEYS, c->squads);
    for (int s = 0; a.px && s < c->squads; s++)
        for (int k = 0; k < KEYS; k++) {
            memcpy(a.px + (s * KEYS + k) * 4, c->squad[s][k], 3);
            a.px[(s * KEYS + k) * 4 + 3] = 255;
        }
    put(c, a, NULL, "palette/mechs");
    if (!have_file(c, "units/player/color_boxes.png"))
        return;
    InImg all = { 0, 0, NULL };
    for (int s = 0; s < c->squads && !c->bad; s++) {
        InImg b = raw(c, "units/player/color_boxes.png");
        if (b.px)
            recolor(&b, (const unsigned char(*)[3])c->squad[s]);
        b = sized(b, 18.0 / (b.w ? b.w : 1));
        if (b.px && !all.px)
            all = in_img_new(b.w * c->squads, b.h);
        for (int y = 0; b.px && all.px && y < b.h; y++)
            memcpy(all.px + (y * all.w + s * b.w) * 4, b.px + y * b.w * 4, (size_t)b.w * 4);
        in_img_free(&b);
    }
    put(c, all, NULL, "hud/colors.png");
}

/* The portrait over the cockpit of the same size */
static InImg backed(C *c, const InImg *a)
{
    InImg b = art(c, "portraits/pilots/back_1.png");
    if (b.px && b.w == a->w && b.h == a->h) {
        in_img_over(&b, a, 0, 0);
        return b;
    }
    in_img_free(&b);
    return in_img_cut(a, 0, 0, a->w, a->h);
}

/* A mech row's portrait: the pilot at the foot, the cockpit behind over the whole height */
static InImg row_portrait(C *c, const InImg *a, const char *back)
{
    InImg p = in_img_resample(a, 0.62), b = sized(art(c, back), 0.75);
    if (!p.px || !b.px)
        return in_img_free(&b), p;
    InImg o = in_img_new(ROW_W, ROW_H);
    if (o.px) {
        in_img_over(&o, &b, half_down(ROW_W - b.w), ROW_H - b.h);
        in_img_over(&o, &p, half_down(ROW_W - p.w), ROW_H - p.h);
    }
    in_img_free(&p);
    in_img_free(&b);
    return o;
}

static void portraits(C *c)
{
    static const char *const ROOT[] = { "", "advanced/" }, *const SUB[] = { "pilots", "npcs", "enemy" };
    char dir[64], n[NAME], calm[NAME];
    int pod = have_file(c, "ui/combat/pod_base.png");
    for (int pass = 0; pass < 3; pass++) /* 0: the rows in red alarm; 1: all; 2: the alarm's that are still missing */
        for (int r = 0; r < 2; r++)
            for (int s = 0; s < (pass == 1 ? 3 : 2); s++) {
                snprintf(dir, sizeof dir, "img/%sportraits/%s/", ROOT[r], SUB[s]);
                for (int i = in_res_first(&c->res, dir); !c->bad && i < c->res.count && starts(c->res.e[i].name, dir); i++) {
                    const char *src = c->res.e[i].name + 4, *f = c->res.e[i].name + strlen(dir);
                    int alarm = like(f, "^(Pilot_[A-Za-z0-9]+|[a-z]+[0-9]+)_2\\.png$");
                    if (pass != 1 ? !alarm : !like(f, "^(Pilot_[A-Za-z0-9]+|[a-z]+[0-9]+|[A-Z][A-Za-z0-9_]+)\\.png$"))
                        continue;
                    snprintf(n, sizeof n, pass == 0 ? "row/portraits/%s/%s" : "full/portraits/%s/%s", SUB[s], f);
                    if (entry(c, n))
                        continue;
                    InImg a = art(c, src);
                    if (!a.px)
                        return;
                    if (pass == 0) { /* the alarm's cockpit is in the picture: cut out with the calm one's shape */
                        snprintf(calm, sizeof calm, "%.*s.png", (int)strlen(src) - 6, src);
                        InImg q = art(c, calm);
                        for (int k = 0; q.px && q.w == a.w && q.h == a.h && k < a.w * a.h; k++)
                            a.px[k * 4 + 3] = q.px[k * 4 + 3];
                        in_img_free(&q);
                        put(c, row_portrait(c, &a, "portraits/pilots/back_2.png"), NULL, "%s", n);
                    } else if (pass == 2 || s == 2)
                        put(c, in_img_resample(&a, HUD), NULL, "%s", n);
                    else {
                        put(c, sized(backed(c, &a), HUD), NULL, "%s", n);
                        if (s == 0) {
                            put(c, in_img_resample(&a, 1.8), NULL, "reward/portraits/pilots/%s", f);
                            if (like(f, PILOT)) {
                                put(c, in_img_resample(&a, HUD), NULL, "hangar/portraits/pilots/%s", f);
                                put(c, in_img_resample(&a, 0.5), NULL, "toast/portraits/pilots/%s", f);
                            }
                        }
                        snprintf(n, sizeof n, "row/portraits/%s/%s", SUB[s], f);
                        if (!entry(c, n))
                            put(c, row_portrait(c, &a, "portraits/pilots/back_1.png"), NULL, "%s", n);
                        if (pod)
                            put(c, in_img_resample(&a, POD), NULL, "pod/portraits/%s/%s", SUB[s], f);
                    }
                    in_img_free(&a);
                }
            }
}

/* A portrait at half the window's size, over the cockpit */
static void half_portrait(C *c, const char *src, const char *out)
{
    InImg a = art(c, src);
    if (a.px)
        put(c, sized(backed(c, &a), HUD / 2), NULL, "%s", out);
    in_img_free(&a);
}

static void unit_icon(C *c, const char *src, const char *out)
{
    InImg a = art(c, src);
    if (!a.px)
        return;
    put(c, lined(in_img_resample(&a, HUD / 2)), NULL, "hud/%s", out);
    put(c, lined(in_img_resample(&a, HUD / 2 * 1.2)), NULL, "row/%s", out);
    in_img_free(&a);
}

static void interface(C *c)
{
    static const char *const UI[] = { "main_menus/lock.png", "portraits/level_pip1.png", "portraits/level_pip2.png", "portraits/level_pip3.png",
                                      "ui/options.png", "ui/power.png", "ui/power_off.png", "ui/star.png", "ui/star_off.png", "ui/core.png",
                                      "ui/core_off.png", "ui/combat/attackorder_on.png", "ui/icon_repair.png" };
    char n[NAME];
    for (size_t i = 0; i < sizeof UI / sizeof UI[0]; i++)
        put_sized(c, UI[i], HUD / 2, UI[i]);
    EACH("portraits/pilots/", i, f) if (like(f, PILOT)) half_portrait(c, c->res.e[i].name + 4, c->res.e[i].name + 4);
    EACH("portraits/npcs/", i, f) if (like(f, NPC)) half_portrait(c, c->res.e[i].name + 4, c->res.e[i].name + 4);
    EACH("advanced/portraits/pilots/", i, f) {
        snprintf(n, sizeof n, "portraits/pilots/%s", f);
        if (like(f, PILOT) && !entry(c, n))
            half_portrait(c, c->res.e[i].name + 4, n);
    }
    EACH("portraits/ceo/", i, f) if (like(f, "^ceo_[a-z]+\\.png$")) {
        const char *src = c->res.e[i].name + 4;
        put_sized(c, src, HUD / 2, src);
        snprintf(n, sizeof n, "hud/ceo_big/%s", f);
        put_sized(c, src, 1.4, n);
        snprintf(n, sizeof n, "hud/ceo_xl/%s", f);
        put_sized(c, src, 1.8, n);
    }
    #define ICONS(dir) EACH(dir, i, f) if (here(f) && ends(f, "_ns.png")) unit_icon(c, c->res.e[i].name + 4, c->res.e[i].name + 4)
    ICONS("units/player/");
    ICONS("units/mission/");
    ICONS("advanced/units/player/");
    ICONS("advanced/units/mission/");
    unit_icon(c, "advanced/units/player/bombling.png", "advanced/units/player/bombling_ns.png");
}

/* One frame of a tile's part for the tile box */
static void tile_part(C *c, const char *name, int frames, int frame)
{
    char n[NAME + 8];
    snprintf(n, sizeof n, "hud/%s", name);
    if (!have_file(c, name) || entry(c, n))
        return;
    InImg a = art(c, name);
    if (a.px)
        put(c, sized(in_img_cut(&a, a.w / frames * frame, 0, a.w / frames, a.h), HUD / 2), NULL, "%s", n);
    in_img_free(&a);
}

static void tile_box(C *c)
{
    static const struct { const char *n; int frames; } PART[] = {
        { "combat/fire_strip4.png", 4 }, { "combat/firefront_strip4.png", 4 }, { "combat/fire_forest_strip4.png", 4 }, { "effects/smoke_back.png", 6 },
        { "effects/smoke_front.png", 6 }, { "combat/emerge_loop.png", 6 }, { "combat/mine.png", 1 }, { "combat/freeze_mine.png", 1 },
        { "combat/iceblock.png", 1 }, { "combat/shield2_back.png", 1 }, { "combat/shield2_front.png", 1 }, { "advanced/combat/groundcrack.png", 1 },
        { "advanced/combat/healtile_on.png", 1 }, { "advanced/combat/healtile_off.png", 1 }, { "combat/tiles_snow/ground_0.png", 1 },
        { "combat/pod/crashed_pod.png", 1 }, { "combat/pod/crashed_pod_ftl.png", 1 } };
    char n[NAME], dir[64];
    for (size_t i = 0; i < sizeof PART / sizeof PART[0]; i++)
        tile_part(c, PART[i].n, PART[i].frames, 0);
    EACH("effects/", i, f) if (like(f, "^acid_pool[0-9]\\.png$")) tile_part(c, c->res.e[i].name + 4, 1, 0);
    EACH("combat/structures/", i, f) if (here(f)) tile_part(c, c->res.e[i].name + 4, 1, 0);
    EACH("advanced/combat/structures/", i, f) if (here(f)) tile_part(c, c->res.e[i].name + 4, 1, 0);
    EACH("combat/tile_icon/", i, f) if (here(f)) tile_part(c, c->res.e[i].name + 4, 1, 0);
    EACH("advanced/combat/tile_icon/", i, f) if (here(f)) tile_part(c, c->res.e[i].name + 4, 1, 0);
    for (int s = 0; s < SETS; s++) {
        snprintf(n, sizeof n, "combat/tiles_%s/mountain_explode.png", SET[s]);
        tile_part(c, n, 13, 12);
        for (int own = 1; own >= 0; own--) { /* the floors; the grass's where the set has none */
            snprintf(dir, sizeof dir, "img/combat/tiles_%s/", SET[own ? s : 0]);
            for (int i = in_res_first(&c->res, dir); !c->bad && i < c->res.count && starts(c->res.e[i].name, dir); i++) {
                const char *f = c->res.e[i].name + strlen(dir);
                if (own && like(f, "^building_[0-9]_tile\\.png$"))
                    tile_part(c, c->res.e[i].name + 4, 1, 0);
                snprintf(n, sizeof n, "hud/combat/tiles_%s/%s", SET[s], f);
                if (like(f, "^([a-z_]+_?[0-9]?|mountain_0_broken|ice_1_crack)\\.png$") && !entry(c, n))
                    put(c, sized(art(c, c->res.e[i].name + 4), HUD / 2), NULL, "%s", n);
            }
        }
    }
}

static void icons(C *c)
{
    static const char STATUS[] = "^icon_(move|massive|flying|armor|burrow|fire|acid|frozen|shield|grapple|tempunit|fire_immune|smoke_immune|guard|"
        "explode|water|acid_water|lava|smoke|electric_smoke|forest|sand|tele_A|tele_B|psionboss|hp|armor_leader|regen|explode_leader|tentacle|"
        "spawnblock|danger|kill|poweroff|boss|shield_heal|kickoff|shifty|postmove|doubleshot|arrow_[0-3])\\.png$";
    static const char *const MORE[] = { "tempunit", "boosted", "boosted_ari", "movedown", "infected", "crack", "fire_psion", "spider_psion",
                                        "Pilot_Opener", "Pilot_Closer", "Pilot_Thick", "Pilot_Adrenaline", "Pilot_Pain", "Pilot_Regen",
                                        "Pilot_Conservative" };
    char n[NAME];
    EACH("combat/icons/", i, f) if (like(f, STATUS)) put(c, lined(art(c, c->res.e[i].name + 4)), NULL, "hudol/combat/icons/%s", f);
    for (size_t i = 0; i < sizeof MORE / sizeof MORE[0]; i++) {
        snprintf(n, sizeof n, "advanced/combat/icons/icon_%s.png", MORE[i]);
        if (have_file(c, n))
            put(c, lined(art(c, n)), NULL, "hudol/combat/icons/icon_%s.png", MORE[i]);
    }
    for (int ad = 0; ad < 2; ad++) { /* the achievements: three sizes; one grey copy has a wrong name in the game */
        const char *dir = ad ? "img/advanced/achievements/" : "img/achievements/";
        for (int i = in_res_first(&c->res, dir); !c->bad && i < c->res.count && starts(c->res.e[i].name, dir); i++) {
            const char *f = c->res.e[i].name + strlen(dir);
            if (!here(f))
                continue;
            f = !strcmp(f, "Squad_Cataclysm_Gray_2.png") ? "Squad_Cataclysm_3_Gray.png" : f;
            InImg a = art(c, c->res.e[i].name + 4);
            if (!a.px)
                return;
            put(c, in_img_resample(&a, 36.0 / 64), NULL, "ach/%s", f);
            snprintf(n, sizeof n, "%s", f);
            for (char *g = n; (g = strstr(g, "_Gray"));)
                g[1] = 'g';
            put(c, in_img_resample(&a, 0.62), NULL, "hud/ach/%s", n);
            put(c, in_img_resample(&a, 0.78), NULL, "hud/ach_big/%s", n);
            in_img_free(&a);
        }
    }
    int pod = have_file(c, "ui/combat/pod_base.png");
    for (int ad = 0; ad < 2; ad++) { /* the weapons: six sizes */
        const char *dir = ad ? "img/advanced/weapons/" : "img/weapons/";
        for (int i = in_res_first(&c->res, dir); !c->bad && i < c->res.count && starts(c->res.e[i].name, dir); i++) {
            const char *src = c->res.e[i].name + 4, *f = c->res.e[i].name + strlen(dir);
            if (!ends(f, ".png"))
                continue;
            InImg a = art(c, src);
            if (!a.px)
                return;
            put(c, in_img_resample(&a, HUD / 2), NULL, "hudsmall/%s", src);
            put(c, in_img_resample(&a, HUD), NULL, "hud/%s", src);
            put(c, in_img_resample(&a, 2.0), NULL, "reward/%s", src);
            put(c, in_img_resample(&a, 1.0), NULL, "shop/%s", src);
            const char *tail = !ad && starts(f, "passives/") ? f + 9 : f;
            if (pod && !strchr(tail, '/'))
                put(c, in_img_resample(&a, POD), NULL, "pod/%s", src);
            in_img_free(&a);
        }
    }
    for (int ad = 0; ad < 2; ad++) { /* the environments' signs on the briefing */
        const char *dir = ad ? "img/advanced/combat/tile_icon/" : "img/combat/tile_icon/";
        for (int i = in_res_first(&c->res, dir); !c->bad && i < c->res.count && starts(c->res.e[i].name, dir); i++) {
            const char *f = c->res.e[i].name + strlen(dir);
            snprintf(n, sizeof n, "brief/%s", f);
            if (starts(f, "tile_") && here(f) && !entry(c, n))
                put_tinted(c, c->res.e[i].name + 4, 0.75, n, 247, 247, 74);
        }
    }
}

/* The menus and maps: a picture, how large, under which name */
static void screens(C *c)
{
    static const struct { const char *src; double f; const char *out; } ONE[] = {
        { "strategy/corp/grass_env.png", 0.68, "hud/strategy/env_grass.png" },
        { "strategy/corp/sand_env.png", 0.68, "hud/strategy/env_sand.png" },
        { "strategy/corp/snow_env.png", 0.68, "hud/strategy/env_snow.png" },
        { "strategy/corp/acid_env.png", 0.68, "hud/strategy/env_acid.png" },
        { "advanced/units/player/random1_ns.png", 1.75, "hudbig/mech/random1.png" },
        { "advanced/units/player/random2_ns.png", 1.75, "hudbig/mech/random2.png" },
        { "advanced/units/player/random3_ns.png", 1.75, "hudbig/mech/random3.png" },
        { "advanced/units/player/custom1_ns.png", 1.75, "hudbig/mech/custom1.png" },
        { "advanced/units/player/custom2_ns.png", 1.75, "hudbig/mech/custom2.png" },
        { "advanced/units/player/custom3_ns.png", 1.75, "hudbig/mech/custom3.png" },
        { "main_menus/bg0.png", 1.32, "hud/main_menus/bg0.png" },
        { "main_menus/bg1.png", 1.32, "hud/main_menus/bg1.png" },
        { "main_menus/bg2.png", 1.32, "hud/main_menus/bg2.png" },
        { "main_menus/bg3.png", 1.32, "hud/main_menus/bg3.png" },
        { "main_menus/title_large.png", 1.32, "hud/main_menus/title_large.png" },
        { "main_menus/title_large_jp.png", 0.66, "hud/main_menus/title_large_jp.png" },
        { "main_menus/space_stars.png", 4.0 / 3, "hud/main_menus/space_stars.png" },
        { "strategy/hangar_main.png", 1.32, "hud/strategy/hangar_main.png" },
        { "strategy/hangar_platform.png", 1.32, "hud/strategy/hangar_platform.png" },
        { "strategy/hangar_platform_L.png", 1.32, "hud/strategy/hangar_platform_L.png" },
        { "strategy/hangar_platform_R.png", 1.32, "hud/strategy/hangar_platform_R.png" },
        { "strategy/hangar_platform_mask.png", 1.32, "hud/strategy/hangar_platform_mask.png" },
        { "strategy/hangar_sky_top.png", 1.32, "hud/strategy/hangar_sky_top.png" },
        { "strategy/hangar_sky_bottom.png", 1.32, "hud/strategy/hangar_sky_bottom.png" },
        { "strategy/hangar_platform.png", 0.92, "hud/strategy/hangar_platform_s.png" },
        { "ui/star_off.png", 0.75, "brief/star_off.png" },
        { "ui/power_off.png", 0.75, "brief/power_off.png" },
        { "ui/core_off.png", 0.75, "brief/core_off.png" },
        { "ui/pod_off.png", 0.75, "brief/pod_off.png" },
        { "strategy/bg.png", HUD, "hud/strategy/bg.png" },
        { "ui/corps/archive.png", 0.6, "hud/ui/corps/archive.png" },
        { "ui/corps/rust.png", 0.6, "hud/ui/corps/rust.png" },
        { "ui/corps/pinnacle.png", 0.6, "hud/ui/corps/pinnacle.png" },
        { "ui/corps/detritus.png", 0.6, "hud/ui/corps/detritus.png" },
        { "ui/corps/archive_small.png", 0.72, "hud/ui/corps/archive_small.png" },
        { "ui/corps/rust_small.png", 0.72, "hud/ui/corps/rust_small.png" },
        { "ui/corps/pinnacle_small.png", 0.72, "hud/ui/corps/pinnacle_small.png" },
        { "ui/corps/detritus_small.png", 0.72, "hud/ui/corps/detritus_small.png" },
        { "ui/power_strat.png", 1.0, "hud/ui/power_strat.png" },
        { "ui/core_strat.png", 1.0, "hud/ui/core_strat.png" },
        { "ui/star_strat.png", 1.05, "hud/ui/top/star_strat.png" },
        { "ui/core_strat.png", 1.05, "hud/ui/top/core_strat.png" },
        { "ui/power_strat.png", 1.05, "hud/ui/top/power_strat.png" },
        { "ui/strategy/people.png", 0.8, "hud/ui/top/people.png" },
        { "ui/star_strat_off.png", 0.67, "hud/ui/star_strat_off.png" },
        { "ui/power_strat_off.png", 0.67, "hud/ui/power_strat_off.png" },
        { "ui/core_strat_off.png", 0.67, "hud/ui/core_strat_off.png" },
        { "ui/pod_strat_off.png", 0.67, "hud/ui/pod_strat_off.png" },
        { "ui/star_strat.png", 0.67, "map/star_strat.png" },
        { "ui/power_strat.png", 0.67, "map/power_strat.png" },
        { "ui/core_strat.png", 0.67, "map/core_strat.png" },
        { "ui/pod_strat.png", 0.67, "map/pod_strat.png" },
        { "advanced/ui/new_enemies_off.png", 0.75, "map/new_enemies_off.png" },
        { "advanced/ui/new_enemies.png", 0.75, "map/new_enemies.png" },
        { "advanced/ui/new_missions_off.png", 0.75, "map/new_missions_off.png" },
        { "advanced/ui/new_missions.png", 0.75, "map/new_missions.png" },
        { "advanced/ui/new_equip_off.png", 0.75, "map/new_equip_off.png" },
        { "advanced/ui/new_equip.png", 0.75, "map/new_equip.png" },
        { "advanced/ui/new_abilities_off.png", 0.75, "map/new_abilities_off.png" },
        { "advanced/ui/new_abilities.png", 0.75, "map/new_abilities.png" },
        { "ui/strategy/mission_tut.png", 0.55, "map/mission_tut.png" },
        { "ui/hangar/victory_2.png", 1.28, "hud/ui/hangar/victory_2.png" },
        { "ui/hangar/victory_3.png", 1.28, "hud/ui/hangar/victory_3.png" },
        { "ui/hangar/victory_4.png", 1.28, "hud/ui/hangar/victory_4.png" },
        { "ui/hangar/victory_2.png", 0.64, "hudsmall/ui/hangar/victory_2.png" },
        { "ui/hangar/victory_3.png", 0.64, "hudsmall/ui/hangar/victory_3.png" },
        { "ui/hangar/victory_4.png", 0.64, "hudsmall/ui/hangar/victory_4.png" },
        { "ui/hangar/coin_on.png", HUD / 2, "hud/ui/hangar/coin_on.png" },
        { "ui/hangar/coin_off.png", HUD / 2, "hud/ui/hangar/coin_off.png" },
        { "ui/hangar/coin_small_on.png", HUD / 2, "hud/ui/hangar/coin_small_on.png" },
        { "ui/hangar/coin_small_off.png", HUD / 2, "hud/ui/hangar/coin_small_off.png" },
    };
    char n[NAME + 8], src[NAME];
    for (size_t i = 0; i < sizeof ONE / sizeof ONE[0]; i++)
        put_sized(c, ONE[i].src, ONE[i].f, ONE[i].out);
    put_tinted(c, "strategy/hangar_lights.png", 1.32, "hud/strategy/hangar_lights.png", 202, 146, 33);
    put_tinted(c, "strategy/hangar_lights.png", 1.32, "hud/strategy/hangar_lights_red.png", 245, 58, 58);
    put_tinted(c, "ui/warning_symbol.png", 0.75, "brief/threat_easy.png", 74, 74, 247);
    put_tinted(c, "ui/warning_symbol.png", 0.75, "brief/threat_hard.png", 247, 81, 74);
    put_tinted(c, "ui/strategy/text_shadow_left.png", 0.75, "hud/ui/strategy/text_shadow_left.png", 255, 255, 255);
    put_tinted(c, "ui/strategy/text_shadow_middle.png", 0.75, "hud/ui/strategy/text_shadow_middle.png", 255, 255, 255);
    put_tinted(c, "ui/strategy/text_shadow_right.png", 0.75, "hud/ui/strategy/text_shadow_right.png", 255, 255, 255);
    InImg a = art(c, "ui/strategy/warning.png");
    if (a.px)
        put(c, sized(a, 560.0 / a.w), NULL, "map/warning.png");
    a = art(c, "combat/background_warning.png"); /* the enemy turn's pattern at the board's scale */
    if (a.px)
        put(c, done_with(&a, in_img_half(&a)), NULL, "half/combat/background_warning.png");
    a = art(c, "strategy/hangar_platform_shadow.png"); /* 13 pictures: one a pixel of the platform's way down */
    for (int k = 0; a.px && k < 13; k++)
        put(c, sized(in_img_cut(&a, a.w / 13 * k, 0, a.w / 13, a.h), 1.32), NULL, "hud/strategy/hangar_shadow_%02d.png", k);
    in_img_free(&a);
    for (int i = 0; i < 10; i++) {
        snprintf(src, sizeof src, "strategy/island1x_%d%s.png", i / 2, i % 2 ? "_out" : "");
        snprintf(n, sizeof n, "hud/%s", src);
        put_sized(c, src, 1.2, n);
    }
    a = sized(art(c, "strategy/waterbg.png"), 0.5); /* the sea, the wave tile over it from the screen's top left */
    if (a.px) {
        InImg t = sized(art(c, "strategy/watertile.png"), 0.75);
        int y0 = half_down(a.h - 480);
        for (int y = 0; t.px && y < a.h; y++)
            for (int x = 0; x < a.w; x++) {
                const unsigned char *s = t.px + (((y - y0) % t.h + t.h) % t.h * t.w + x % t.w) * 4;
                unsigned char *d = a.px + (y * a.w + x) * 4;
                for (int k = 0; k < 3; k++)
                    d[k] = (unsigned char)((d[k] * (255 - s[3]) + s[k] * s[3]) / 255);
            }
        in_img_free(&t);
        put(c, a, NULL, "hud/strategy/waterbg.png");
    }
    char *lua = read_text(c->job->game, "scripts/islands.lua"); /* each region's piece at its place on the island */
    if (!lua)
        fail(c, "A file of the game is missing: scripts/islands.lua");
    for (const char *p = lua; p && (p = strstr(p, "Region_Data["));) {
        p += 12;
        const char *q = p;
        char piece[40];
        int k = 0, x, y;
        if (!sign(&q, "\""))
            continue;
        while (*q && *q != '"' && k < 39)
            piece[k++] = *q++;
        piece[k] = 0;
        if (!like(piece, "^island_[0-9]+_[0-9]+$") || !sign(&q, "\"") || !sign(&q, "]") || !sign(&q, "=") || !sign(&q, "RegionInfo") ||
            !sign(&q, "(") || !sign(&q, "Point") || !sign(&q, "(") || !number(&q, &x) || !sign(&q, ",") || !number(&q, &y))
            continue;
        Place at = { NULL, in_img_round(x * 1.32), in_img_round(y * 1.32) };
        for (int i = 0; i < 2; i++) {
            snprintf(src, sizeof src, "strategy/islands/%s%s.png", piece, i ? "_OL" : "");
            snprintf(n, sizeof n, "hud/%s", src);
            if (have_file(c, src) && !entry(c, n))
                put(c, sized(art(c, src), 1.32), &at, "%s", n);
        }
    }
    free(lua);
}

/* The page Pod Recovered: door, inside and outline on the base, so that the three line up */
static void pods(C *c)
{
    static const struct { const char *out, *part; int on_base; } P[] = { { "closed", "pod_door", 1 }, { "open", "pod_back", 1 }, { "outline", "pod_door_OL", 0 } };
    char n[NAME];
    for (int ftl = 0; ftl < 2; ftl++) {
        InImg base = art(c, ftl ? "ui/combat/pod_base_ftl.png" : "ui/combat/pod_base.png");
        for (int k = 0; base.px && k < 3; k++) {
            snprintf(n, sizeof n, "ui/combat/%s%s.png", P[k].part, ftl && k == 0 ? "_ftl" : "");
            InImg a = art(c, n);
            if (!a.px)
                continue;
            InImg o = P[k].on_base ? in_img_cut(&base, 0, 0, base.w, base.h) : in_img_new(base.w, base.h);
            if (o.px)
                in_img_over(&o, &a, 142, ftl ? 56 : 51);
            in_img_free(&a);
            put(c, sized(o, POD), NULL, "pod/%s%s.png", P[k].out, ftl ? "_ftl" : "");
        }
        in_img_free(&base);
    }
    for (int k = 0; k < 5 && have_file(c, "ui/combat/pod_base.png"); k++) {
        char out[40];
        snprintf(n, sizeof n, "ui/combat/pod_smoke%d.png", k);
        snprintf(out, sizeof out, "pod/smoke%d.png", k);
        put_sized(c, n, POD / 2, out);
    }
}

/* The victory scene */
static void victory(C *c)
{
    static const double SIZE[] = { 0.5, 1.15, 1.75, 2.35, 2.7, 3.25, 3.85, 4.75, 5.25, 5.7, 6.3, 6.9 };
    static const char *const SPACE[] = { "planet", "planet_glow", "glow", "explosion", "lines" };
    char n[NAME];
    InImg a = art(c, "main_menus/final_bomb_explosion.png");
    if (!a.px)
        return;
    for (int k = 0; k < 12; k++)
        put(c, in_img_blast(&a, SIZE[k] * c->job->step_x / STEP_X, 500, 440), NULL, "hud/victory/blast_%02d.png", k);
    in_img_free(&a);
    a = art(c, "main_menus/final_column_light.png");
    if (a.px)
        put(c, done_with(&a, in_img_cells(&a, 1, 1, c->fx, c->fy)), NULL, "hud/victory/column.png");
    for (int k = 0; k < 5; k++) {
        snprintf(n, sizeof n, "main_menus/space_%s.png", SPACE[k]);
        a = art(c, n);
        if (a.px)
            put(c, done_with(&a, in_img_cells(&a, 1, 1, 2, 2)), NULL, "hud/victory/%s.png", SPACE[k]);
    }
    a = art(c, "effects/timetravel_portrait.png");
    for (int k = 0; a.px && k < 10; k++) {
        InImg p = sized(in_img_cut(&a, a.w / 10 * k, 0, a.w / 10, a.h), 0.75), o = in_img_new(ROW_W, ROW_H);
        if (p.px && o.px)
            in_img_over(&o, &p, half_down(ROW_W - p.w), ROW_H + 1 - p.h);
        in_img_free(&p);
        put(c, o, NULL, "hud/victory/travel_%d.png", k);
    }
    in_img_free(&a);
}

static void fonts(C *c)
{
    static const struct { const char *key, *file; int size, track; } FONT[] = {
        { "label", "JustinFont11Bold", 12, 0 }, { "toast", "JustinFont11Bold", 15, 0 }, { "button", "Justin15", 22, -1 }, { "banner", "Justin15", 28, -1 },
        { "medium", "Justin15", 17, -1 }, { "name", "Justin15", 14, -1 }, { "small", "NunitoSans_Regular", 11, 0 }, { "smallb", "NunitoSans_Bold", 11, 0 },
        { "text", "NunitoSans_Regular", 13, 0 }, { "textb", "NunitoSans_Bold", 13, 0 }, { "textl", "NunitoSans_Regular", 15, 0 },
        { "textlb", "NunitoSans_Bold", 15, 0 } };
    /* the page Customize's keyboard, in the order of present/pr_font.c's table */
    static const uint16_t MORE[] = { 0xa1, 0xbf, 0x20ac, 0xb0, 0xaa, 0xa8, 0xb4, 0xdf, 0xe1, 0xe9, 0xed, 0xf3,
                                     0xfa, 0xff, 0xe7, 0xf1, 0xc1, 0xc9, 0xcd, 0xd3, 0xda, 0x178, 0xc7, 0xd1 };
    uint16_t ascii[95];
    for (int i = 0; i < 95; i++)
        ascii[i] = (uint16_t)(32 + i);
    int sk = in_res_find(&c->res, "fonts/NunitoSans_Regular.ttf");
    unsigned char *sd = in_res_read(&c->res, sk);
    InFont spare, f;
    int have_spare = sd && in_font_open(&spare, sd, c->res.e[sk].size) == 0;
    for (size_t i = 0; i < sizeof FONT / sizeof FONT[0] && !c->bad; i++) {
        char n[NAME];
        snprintf(n, sizeof n, "fonts/%s.ttf", FONT[i].file);
        int k = in_res_find(&c->res, n);
        unsigned char *d = in_res_read(&c->res, k);
        if (!d || in_font_open(&f, d, c->res.e[k].size) != 0)
            fail(c, "A font of the game cannot be read: %s", n);
        for (int m = 0; m < 2 && !c->bad; m++) {
            InImg a;
            int asc;
            a.px = in_font_strip(&f, m && have_spare ? &spare : NULL, m ? MORE : ascii, m ? 24 : 95, FONT[i].size, FONT[i].track, &a.w, &a.h, &asc);
            snprintf(n, sizeof n, "font/%s%s", FONT[i].key, m ? "+" : "");
            put(c, a, NULL, "%s", n);
            const char *image = keep(c, n);
            Anim v = { NULL, { image, image, image, image, image, image }, asc, 0, m ? 24 : 95, 0xFFFF, -1, 0xFF, 0 };
            n[4] = ':';
            put_anim(c, n, image, v);
        }
        free(d);
    }
    free(sd);
}

/* ---- the files ---- */

static int by_entry(const void *a, const void *b) { return strcmp((*(Entry *const *)a)->name, (*(Entry *const *)b)->name); }
static int by_anim(const void *a, const void *b) { return strcmp((*(Anim *const *)a)->name, (*(Anim *const *)b)->name); }

static void w16(unsigned char *p, int v) { p[0] = (unsigned char)v, p[1] = (unsigned char)((unsigned)v >> 8); }
static void w32(unsigned char *p, uint32_t v) { w16(p, (int)(v & 0xFFFF)), w16(p + 2, (int)(v >> 16)); }

/* The tables behind the pictures, then the header at the file's start */
static void write_tables(C *c)
{
    enum { ROW = 32 };
    Entry **e = malloc(sizeof *e * (size_t)(c->en + 1));
    Anim **a = malloc(sizeof *a * (size_t)(c->an + 1));
    unsigned char *t = NULL, head[ROW] = "GCPK";
    int n = c->en, m = 0, ok = 0;
    if (!e || !a)
        goto out;
    size_t names = 0;
    for (int i = 0; i < n; i++)
        e[i] = &c->e[i], names += strlen(c->e[i].name) + 1;
    for (int i = 0; i < c->an; i++)
        if (entry(c, c->a[i].image[0]))
            a[m++] = &c->a[i], names += strlen(c->a[i].name) + 1;
    qsort(e, (size_t)n, sizeof *e, by_entry);
    qsort(a, (size_t)m, sizeof *a, by_anim);
    size_t strings = ROW * (size_t)(n + m), all = strings + names, at = strings;
    t = calloc(all + 1, 1);
    if (!t)
        goto out;
    uint32_t to = (uint32_t)c->at;
    w32(head + 4, 1), w32(head + 8, (uint32_t)n), w32(head + 12, (uint32_t)m), w32(head + 16, to), w32(head + 20, to + (uint32_t)(ROW * n));
    w32(head + 24, to + (uint32_t)strings), w32(head + 28, (uint32_t)names);
    for (int i = 0; i < n; i++) {
        unsigned char *p = t + ROW * i;
        w32(p, (uint32_t)(at - strings));
        w16(p + 4, e[i]->w), w16(p + 6, e[i]->h), w16(p + 8, e[i]->x), w16(p + 10, e[i]->y), w16(p + 12, e[i]->flags);
        w32(p + 16, (uint32_t)e[i]->at), w32(p + 20, (uint32_t)e[i]->mask_at);
        at += (size_t)sprintf((char *)t + at, "%s", e[i]->name) + 1;
    }
    for (int i = 0; i < m; i++) {
        unsigned char *p = t + ROW * (n + i);
        Entry key = { .name = a[i]->image[0] }, *k = &key, **im = bsearch(&k, e, (size_t)n, sizeof *e, by_entry);
        int board = (*im)->board && (c->job->step_x != STEP_X || c->job->step_y != STEP_Y) && !starts(a[i]->name, "meta:");
        w32(p, (uint32_t)(at - strings)), w32(p + 4, (uint32_t)(im - e));
        w16(p + 8, board ? in_img_scale_place(a[i]->x2, c->fx) : a[i]->x2), w16(p + 10, board ? in_img_scale_place(a[i]->y2, c->fy) : a[i]->y2);
        w16(p + 12, a[i]->frames), w16(p + 14, a[i]->frames > 1 && (*im)->w >= a[i]->frames ? (*im)->w / a[i]->frames : 0);
        w16(p + 16, a[i]->time_ms), w16(p + 18, a[i]->height);
        p[20] = (unsigned char)a[i]->loop, p[21] = (unsigned char)a[i]->row;
        at += (size_t)sprintf((char *)t + at, "%s", a[i]->name) + 1;
    }
    ok = fwrite(t, 1, all, c->f) == all && fseeko(c->f, 0, SEEK_SET) == 0 && fwrite(head, 1, ROW, c->f) == ROW && fflush(c->f) == 0;
    if (!ok)
        fail(c, "The memory card is full");
    c->rep->bytes = c->at + (int64_t)all;
out:
    if (!ok)
        fail(c, "Not enough memory");
    free(t);
    free(a);
    free(e);
}

int in_pack_make(const InPack *job, InPackReport *rep)
{
    memset(rep, 0, sizeof *rep);
    C *c = calloc(1, sizeof *c);
    if (!c) {
        snprintf(rep->error, sizeof rep->error, "Not enough memory");
        return -1;
    }
    c->job = job, c->rep = rep;
    c->fx = (double)job->step_x / STEP_X, c->fy = (double)job->step_y / STEP_Y;
    memset(c->bucket, 0xFF, sizeof c->bucket);
    char path[1024], part[1040];
    snprintf(path, sizeof path, "%s/resources/resource.dat", job->game);
    int rc = in_res_open(&c->res, path);
    if (rc)
        fail(c, rc == -1 ? "A file of the game is missing: resources/resource.dat"
                         : rc == -2 ? "resources/resource.dat is not complete: copy the game's folder again" : "Not enough memory");
    snprintf(path, sizeof path, "%s/islands.pak", job->out);
    snprintf(part, sizeof part, "%s.part", path);
    c->f = c->bad ? NULL : fopen(part, "wb");
    static const char none[32];
    if (!c->f || fwrite(none, 1, c->at = 32, c->f) != 32) /* the header's place */
        fail(c, "The memory card cannot be written");
    if (!c->bad) {
        read_places(c);
        read_anims(c);
        read_colors(c);
        add_pawns(c);
        read_turned(c);
        for (int i = 0; i < c->places && !c->bad; i++) /* a place without a picture: the building's parts */
            if (!ends(c->place[i].name, ".png")) {
                char n[NAME + 8];
                snprintf(n, sizeof n, "loc:%s", c->place[i].name);
                put_anim(c, n, "combat/tiles_grass/building_sheet.png",
                         (Anim){ .x2 = 2 * c->place[i].x, .y2 = 2 * c->place[i].y, .height = -1, .time_ms = 0xFFFF, .loop = 0xFF });
            }
        find_images(c);
    }
    void (*const PART[])(C *) = { board, units, colors, interface, tile_box, icons, portraits, screens, pods, victory };
    for (size_t i = 0; i < sizeof PART / sizeof PART[0] && !c->bad; i++)
        PART[i](c);
    const char *first = NULL;
    for (int i = 0; i < c->en; i++)
        if (c->e[i].board && (!first || strcmp(c->e[i].name, first) < 0))
            first = c->e[i].name;
    if (first && !c->bad)
        put_anim(c, "meta:board_step", first, (Anim){ .image = { first, first, first, first, first, first }, .x2 = job->step_x * 2,
                 .y2 = job->step_y * 2, .height = -1, .time_ms = 0xFFFF, .loop = 0xFF });
    if (!c->bad)
        fonts(c);
    if (!c->bad)
        write_tables(c);
    rep->images = c->en;
    if (c->f) {
        if (fclose(c->f) != 0)
            fail(c, "The memory card is full");
        if (!c->bad && rename(part, path) != 0)
            fail(c, "The memory card cannot be written");
        if (c->bad)
            remove(part);
    }
    in_res_close(&c->res);
    for (int i = 0; i < c->blocks; i++)
        free(c->block[i]);
    free(c->a);
    free(c->place);
    free(c->e);
    rc = c->bad ? -1 : 0;
    free(c);
    return rc;
}
