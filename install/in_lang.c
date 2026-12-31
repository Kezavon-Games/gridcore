/* See in_lang.h; the functions follow tools/convert/langfont.py and subfont.py.
 * A bitmap font of the game (big-endian): "FONT", version, baseline, line height, the letters
 * (code, page, place, size, rise over the baseline, the space before and after in 1/256
 * pixels) and the pages: "TEX\n", the size and an 8-bit picture packed with LZ11. */
#include "in_lang.h"

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "in_font.h"
#include "in_res.h"

enum { FACES = 12, SETS = 6, PATH = 1024, CODES = 0x110000 };

static const struct {
    const char *key, *file, *file2; /* the outline font; for Russian and for what the first one lacks */
    int size, track;
    const char *bitmap; /* the size of the bitmap font: capitals as high as ours */
    int bold;
} FACE[FACES] = {
    { "label", "JustinFont11Bold", NULL, 12, 0, "8", 0 },
    { "toast", "JustinFont11Bold", NULL, 15, 0, "10", 0 },
    { "button", "Justin15", NULL, 22, -1, "17", 0 },
    { "banner", "Justin15", NULL, 28, -1, "19", 0 },
    { "medium", "Justin15", NULL, 17, -1, "13", 0 },
    { "name", "Justin15", NULL, 14, -1, "10", 0 },
    { "small", "NunitoSans_Regular", "Roboto-Regular", 11, 0, "Small", 0 },
    { "smallb", "NunitoSans_Bold", "Roboto-Bold", 11, 0, "Small", 1 },
    { "text", "NunitoSans_Regular", "Roboto-Regular", 13, 0, "8", 0 },
    { "textb", "NunitoSans_Bold", "Roboto-Bold", 13, 0, "8", 1 },
    { "textl", "NunitoSans_Regular", "Roboto-Regular", 15, 0, "10", 0 },
    { "textlb", "NunitoSans_Bold", "Roboto-Bold", 15, 0, "10", 1 },
};
static const struct {
    const char *folder, *name, *dir, *stem;
} SET[SETS] = {
    { "chinese", "zhs", "zh-Hans", "black" }, { "chinese_traditional", "zht", "zh-Hant", "black" }, { "japanese", "ja", "jp", "NotoSans" },
    { "korean", "ko", "ko", "NotoSans" },     { "thai", "th", "th", "NotoSerif" },                  { "arabic", "ar", "ar", "NotoSans" },
};
/* the languages' own names, for the page Select language */
static const char NAMES[] = "简体中文 繁體中文 Français Deutsch Italiano Polski Português (Brasil) Русский Español (España) (Latino) 日本語 한국어 Svenska ไทย Türkçe العربيه";

typedef struct {
    uint32_t code;
    int adv, x, y, w, h;
    uint8_t *bits; /* 4 bits a pixel; its size: (w + 1) / 2 * h */
} Letter;
typedef struct {
    Letter *l;
    int count, cap;
} Face;

typedef struct {
    const InLang *in;
    InLangReport *rep;
    InRes res;
    int bad;
    Face face[FACES];
    uint8_t *page; /* one page of a bitmap font */
    size_t cappage;
} Ctx;

static void fail(Ctx *c, const char *what)
{
    if (!c->bad)
        snprintf(c->rep->error, sizeof c->rep->error, "%s", what);
    c->bad = 1;
}

/* ---- sets of characters ---- */

static uint8_t *new_set(Ctx *c)
{
    uint8_t *s = calloc(CODES / 8, 1);
    if (!s)
        fail(c, "Not enough memory");
    return s;
}
static void set_add(uint8_t *s, uint32_t code)
{
    if (code < CODES)
        s[code >> 3] |= (uint8_t)(1 << (code & 7));
}
static int set_has(const uint8_t *s, uint32_t code) { return code < CODES && s[code >> 3] >> (code & 7) & 1; }

static uint32_t next_char(const char **p) /* 0 at the end */
{
    const uint8_t *s = (const uint8_t *)*p;
    uint32_t v = s[0];
    int more = v < 0x80 ? 0 : v < 0xE0 ? 1 : v < 0xF0 ? 2 : 3, n = 1;
    if (!v)
        return 0;
    v &= more == 0 ? 0x7Fu : more == 1 ? 0x1Fu : more == 2 ? 0x0Fu : 0x07u;
    for (; n <= more && (s[n] & 0xC0) == 0x80; n++)
        v = v << 6 | (s[n] & 0x3F);
    *p += n;
    return v;
}

static void add_text(uint8_t *set, const char *t, uint32_t from, uint32_t to)
{
    for (uint32_t v; (v = next_char(&t)) != 0;)
        if (v >= from && v < to)
            set_add(set, v);
}

/* every character of the text files (all columns but the first, the texts' names) */
static void add_files(Ctx *c, uint8_t *set, const char *folder, uint32_t from)
{
    static const char *const FILES[] = { "Global", "New", "Objectives", "Pawns", "Pilots", "Weapons", "Tooltips", "Missions", "Population", "Achievements" };
    for (size_t i = 0; i < sizeof FILES / sizeof *FILES && !c->bad; i++) {
        char path[PATH];
        snprintf(path, sizeof path, "%s/scripts/localization/%s%s%s.csv", c->in->game, folder, *folder ? "/" : "", FILES[i]);
        FILE *f = fopen(path, "rb");
        if (!f)
            continue;
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        rewind(f);
        char *t = n >= 0 && n < 1 << 26 ? malloc((size_t)n + 1) : NULL;
        if (!t)
            fail(c, "Not enough memory");
        else {
            t[fread(t, 1, (size_t)n, f)] = 0;
            int quoted = 0, first = 1;
            const char *p = strncmp(t, "\xEF\xBB\xBF", 3) == 0 ? t + 3 : t;
            for (uint32_t v; (v = next_char(&p)) != 0;) {
                if (v == '"')
                    quoted = !quoted;
                else if (v == ',' && !quoted)
                    first = 0;
                else if (v == '\n' && !quoted)
                    first = 1;
                else if (!first && v >= from)
                    set_add(set, v);
            }
        }
        free(t);
        fclose(f);
    }
}

/* ---- letters ---- */

static Letter *new_letter(Ctx *c, Face *f, uint32_t code, int adv, int x, int y, int w, int h)
{
    if (adv > 127 || x < -128 || x > 127 || y < -128 || y > 127 || w > 255 || h > 255)
        return NULL; /* no letter of a text: not in this format */
    if (f->count == f->cap) {
        int cap = f->cap ? f->cap * 2 : 256;
        Letter *l = realloc(f->l, sizeof *l * (size_t)cap);
        if (!l) {
            fail(c, "Not enough memory");
            return NULL;
        }
        f->l = l, f->cap = cap;
    }
    uint8_t *bits = calloc((size_t)((w + 1) / 2 * h) + 1, 1);
    if (!bits) {
        fail(c, "Not enough memory");
        return NULL;
    }
    f->l[f->count] = (Letter){ code, adv, x, y, w, h, bits };
    return &f->l[f->count++];
}

static void put(Letter *l, int x, int y, int v) /* v: 0 to 255 */
{
    v = (v * 15 + 127) / 255;
    l->bits[y * ((l->w + 1) / 2) + x / 2] |= (uint8_t)(x & 1 ? v : v << 4);
}

/* from an outline font; 1: it has no such letter */
static int outline(Ctx *c, Face *f, const InFont *font, uint32_t code, int size, int track)
{
    InLetter g;
    int rc = in_font_letter(font, code, size, &g);
    if (rc < 0)
        fail(c, "Not enough memory");
    if (rc)
        return 1;
    int top = g.h, bottom = -1, w = 0, adv = g.adv + track > 0 ? g.adv + track : 0;
    for (int y = 0; y < g.h; y++)
        for (int x = 0; x < g.w; x++)
            if (g.share[y * g.w + x]) {
                top = y < top ? y : top;
                bottom = y;
                w = x + 1 > w ? x + 1 : w;
            }
    if (bottom < 0)
        new_letter(c, f, code, adv, 0, 0, 0, 0);
    else {
        Letter *l = new_letter(c, f, code, adv, 0, top - g.ascent, w, bottom - top + 1);
        for (int y = 0; l && y < l->h; y++)
            for (int x = 0; x < w; x++)
                put(l, x, y, (int)nearbyint(g.share[(y + top) * g.w + x] / 16.0 * 255));
    }
    free(g.share);
    return 0;
}

typedef struct {
    unsigned char *d;
    size_t n;
    uint32_t letters, size, count, pages, npages;
} Bitmap;

static uint32_t b16(const unsigned char *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t b32(const unsigned char *p) { return b16(p) << 16 | b16(p + 2); }

static int open_bitmap(Ctx *c, Bitmap *b, const char *dir, const char *stem, const char *size)
{
    char name[96];
    snprintf(name, sizeof name, "fonts/%s/%s_%s.font", dir, stem, size);
    memset(b, 0, sizeof *b);
    int k = in_res_find(&c->res, name);
    if (k < 0)
        return -1;
    b->d = in_res_read(&c->res, k), b->n = c->res.e[k].size;
    if (b->d && b->n >= 24 && memcmp(b->d, "FONT", 4) == 0) {
        b->letters = b32(b->d + 8), b->count = b16(b->d + 12), b->size = b16(b->d + 14);
        b->pages = b32(b->d + 16), b->npages = b32(b->d + 20);
        if (b->size >= 20 && b->letters <= b->n && (uint64_t)b->count * b->size <= b->n - b->letters && b->pages <= b->n &&
            (uint64_t)b->npages * 12 <= b->n - b->pages)
            return 0;
    }
    free(b->d);
    b->d = NULL;
    return -1;
}

/* page k unpacked to c->page: its width and height, or -1 */
static int load_page(Ctx *c, const Bitmap *b, uint32_t k, int *w, int *h)
{
    if (k >= b->npages)
        return -1;
    uint32_t at = b32(b->d + b->pages + 12 * k), n = b32(b->d + b->pages + 12 * k + 4);
    if (at > b->n || n > b->n - at || n < 36 || memcmp(b->d + at, "TEX\n", 4) != 0)
        return -1;
    const unsigned char *p = b->d + at + 32, *end = b->d + at + n;
    size_t size = p[1] | (size_t)p[2] << 8 | (size_t)p[3] << 16, o = 0;
    *w = (int)b16(b->d + at + 8), *h = (int)b16(b->d + at + 10);
    if (p[0] != 0x11 || size < (size_t)*w * (size_t)*h)
        return -1;
    if (size > c->cappage) {
        free(c->page);
        c->page = malloc(size);
        c->cappage = c->page ? size : 0;
        if (!c->page) {
            fail(c, "Not enough memory");
            return -1;
        }
    }
    p += 4;
    while (o < size) {
        if (p >= end)
            return -1;
        int flags = *p++;
        for (int bit = 0; bit < 8 && o < size; bit++) {
            if (!(flags & 0x80 >> bit)) {
                if (p >= end)
                    return -1;
                c->page[o++] = *p++;
                continue;
            }
            if (end - p < 2 || (p[0] >> 4 < 2 && end - p < 3 + (p[0] >> 4)))
                return -1;
            size_t len, back;
            if (p[0] >> 4 == 0)
                len = (size_t)((p[0] & 15) << 4 | p[1] >> 4) + 0x11, p += 1;
            else if (p[0] >> 4 == 1)
                len = (size_t)((p[0] & 15) << 12 | p[1] << 4 | p[2] >> 4) + 0x111, p += 2;
            else
                len = (size_t)(p[0] >> 4) + 1;
            back = (size_t)((p[0] & 15) << 8 | p[1]) + 1;
            p += 2;
            if (back > o)
                return -1;
            for (; len && o < size; len--, o++)
                c->page[o] = c->page[o - back];
        }
    }
    return 0;
}

typedef struct {
    uint32_t page;
    const unsigned char *g;
} Wanted;
static int by_page(const void *a, const void *b)
{
    const Wanted *x = a, *y = b;
    return x->page != y->page ? (x->page > y->page) - (x->page < y->page) : (x->g > y->g) - (x->g < y->g);
}

/* the letters of the set that the bitmap font has; got (may be NULL): not these, and marks them */
static void bitmaps(Ctx *c, Face *f, const Bitmap *b, const uint8_t *set, uint8_t *got, int bold)
{
    Wanted *want = malloc(sizeof *want * (b->count + 1));
    int n = 0;
    if (!want) {
        fail(c, "Not enough memory");
        return;
    }
    for (uint32_t i = 0; i < b->count; i++) {
        const unsigned char *g = b->d + b->letters + i * b->size;
        if (set_has(set, b32(g)) && !(got && set_has(got, b32(g))))
            want[n++] = (Wanted){ b32(g + 4), g };
    }
    qsort(want, (size_t)n, sizeof *want, by_page);
    int pw = 0, ph = 0, ok = 0;
    for (int i = 0; i < n && !c->bad; i++) {
        const unsigned char *g = want[i].g;
        int x = (int)b16(g + 8), y = (int)b16(g + 10), w = g[12], h = g[13], rise = (int8_t)g[14];
        double pre = (int16_t)b16(g + 16) / 256.0, post = (int16_t)b16(g + 18) / 256.0;
        if (w && h && (!i || want[i].page != want[i - 1].page || !ok))
            ok = load_page(c, b, want[i].page, &pw, &ph) == 0;
        int top = h, bottom = -1;
        if (w && h) {
            if (!ok || x + w > pw || y + h > ph) {
                fail(c, "A font of the game is damaged");
                break;
            }
            for (int r = 0; r < h; r++)
                for (int k = 0; k < w; k++)
                    if (c->page[(y + r) * pw + x + k]) {
                        top = r < top ? r : top;
                        bottom = r;
                    }
        }
        int adv = (int)nearbyint(pre + w + post);
        if (got)
            set_add(got, b32(g));
        if (bottom < 0) {
            new_letter(c, f, b32(g), adv, 0, 0, 0, 0);
            continue;
        }
        Letter *l = new_letter(c, f, b32(g), adv, (int)nearbyint(pre), top - rise, w + (bold != 0), bottom - top + 1);
        for (int r = 0; l && r < l->h; r++) {
            const uint8_t *s = c->page + (y + top + r) * pw + x;
            for (int k = 0; k < l->w; k++) { /* bold: the game's files have one weight: a second stroke, half as strong */
                int v = k < w ? s[k] : 0, m = bold && k ? s[k - 1] / 2 : 0;
                put(l, k, r, v > m ? v : m);
            }
        }
    }
    free(want);
}

/* ---- the file ---- */

static int by_code(const void *a, const void *b)
{
    uint32_t x = ((const Letter *)a)->code, y = ((const Letter *)b)->code;
    return (x > y) - (x < y);
}

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> 8 * i);
}

static size_t bits_size(const Letter *l) { return (size_t)((l->w + 1) / 2 * l->h); }

/* langfont.py write: equal pictures are there once; then the letters are freed */
static void write_file(Ctx *c, const char *name)
{
    char path[PATH], part[PATH + 8];
    int total = 0, nface = 0;
    for (int i = 0; i < FACES; i++) {
        Face *f = &c->face[i];
        if (f->count)
            qsort(f->l, (size_t)f->count, sizeof *f->l, by_code);
        total += f->count;
        nface += f->count > 0;
    }
    size_t cap = 16;
    while (cap < (size_t)total * 2)
        cap *= 2;
    typedef struct {
        const Letter *l;
        uint32_t at;
    } Seen;
    Seen *seen = calloc(cap, sizeof *seen);
    uint8_t *table = malloc(16 * (size_t)total + 1);
    snprintf(path, sizeof path, "%s/lang/%s.glf", c->in->out, name);
    snprintf(part, sizeof part, "%s.part", path);
    FILE *f = c->bad ? NULL : fopen(part, "wb");
    if (!seen || !table)
        fail(c, "Not enough memory");
    else if (!f)
        fail(c, "The memory card cannot be written");
    if (!c->bad) {
        uint8_t h[16] = "GLF1";
        put32(h + 4, (uint32_t)nface);
        fwrite(h, 1, 8, f);
        uint32_t base = 8 + 16 * (uint32_t)nface, at = base + 16 * (uint32_t)total, row = 0;
        for (int i = 0; i < FACES; i++) {
            if (!c->face[i].count)
                continue;
            memset(h, 0, sizeof h);
            memcpy(h, FACE[i].key, strlen(FACE[i].key));
            put32(h + 8, base + 16 * row), put32(h + 12, (uint32_t)c->face[i].count);
            fwrite(h, 1, 16, f);
            row += (uint32_t)c->face[i].count;
        }
        row = 0;
        for (int i = 0; i < FACES; i++)
            for (int k = 0; k < c->face[i].count; k++) {
                Letter *l = &c->face[i].l[k];
                size_t n = bits_size(l);
                uint32_t hash = 2166136261u;
                for (size_t j = 0; j < n; j++)
                    hash = (hash ^ l->bits[j]) * 16777619u;
                size_t s = hash & (cap - 1);
                while (seen[s].l && (bits_size(seen[s].l) != n || memcmp(seen[s].l->bits, l->bits, n) != 0))
                    s = (s + 1) & (cap - 1);
                if (!seen[s].l)
                    seen[s] = (Seen){ l, at }, at += (uint32_t)n;
                else
                    l->code |= 0x80000000u; /* its picture is not written again */
                uint8_t *t = table + 16 * row++;
                memset(t, 0, 16);
                put32(t, l->code & 0x7FFFFFFF), put32(t + 4, seen[s].at);
                t[8] = (uint8_t)l->adv, t[9] = (uint8_t)l->x, t[10] = (uint8_t)l->y, t[11] = (uint8_t)l->w, t[12] = (uint8_t)l->h;
            }
        fwrite(table, 16, (size_t)total, f);
        for (int i = 0; i < FACES; i++)
            for (int k = 0; k < c->face[i].count; k++)
                if (!(c->face[i].l[k].code >> 31))
                    fwrite(c->face[i].l[k].bits, 1, bits_size(&c->face[i].l[k]), f);
        c->rep->bytes += at;
        c->rep->letters += total;
        c->rep->files++;
    }
    if (f) {
        int no = ferror(f);
        if (fclose(f) != 0 || no)
            fail(c, "The memory card is full or cannot be written");
        else if (!c->bad && rename(part, path) != 0)
            fail(c, "The memory card cannot be written");
        if (c->bad)
            remove(part);
    }
    free(seen), free(table);
    for (int i = 0; i < FACES; i++) {
        for (int k = 0; k < c->face[i].count; k++)
            free(c->face[i].l[k].bits);
        c->face[i].count = 0;
    }
}

/* ---- the languages ---- */

static unsigned char *open_outline(Ctx *c, const char *file, InFont *font)
{
    char name[96];
    snprintf(name, sizeof name, "fonts/%s.ttf", file);
    int k = in_res_find(&c->res, name);
    unsigned char *d = k >= 0 ? in_res_read(&c->res, k) : NULL;
    if (d && in_font_open(font, d, c->res.e[k].size) == 0)
        return d;
    free(d);
    fail(c, "A font of the game is missing or damaged");
    return NULL;
}

/* the letters over ASCII of the 11 languages in the common files, and the languages' names */
static void latin(Ctx *c, const uint8_t *chars, const uint8_t *names, const uint8_t *forms)
{
    uint8_t *got = new_set(c);
    for (int i = 0; i < FACES && !c->bad; i++) {
        InFont a, b;
        unsigned char *da = open_outline(c, FACE[i].file, &a), *db = FACE[i].file2 ? open_outline(c, FACE[i].file2, &b) : NULL;
        memset(got, 0, CODES / 8);
        for (uint32_t v = 127; v < CODES && !c->bad; v++)
            if (set_has(chars, v) && (outline(c, &c->face[i], &a, v, FACE[i].size, FACE[i].track) == 0 ||
                                      (db && outline(c, &c->face[i], &b, v, FACE[i].size, FACE[i].track) == 0)))
                set_add(got, v);
        free(da), free(db);
        for (int s = 0; s < SETS && !c->bad; s++) { /* a name's letters from that language's font */
            Bitmap m;
            if (open_bitmap(c, &m, SET[s].dir, SET[s].stem, FACE[i].bitmap) != 0) {
                fail(c, "A font of the game is missing or damaged");
                break;
            }
            bitmaps(c, &c->face[i], &m, s == SETS - 1 ? forms : names, got, FACE[i].bold);
            free(m.d);
        }
    }
    free(got);
    write_file(c, "latin");
}

/* Russian: the text fonts whole from Roboto (the game's fonts.lua, Extended_FontStyles) */
static void russian(Ctx *c, const uint8_t *chars)
{
    for (int i = 0; i < FACES && !c->bad; i++) {
        InFont a;
        unsigned char *d = FACE[i].file2 ? open_outline(c, FACE[i].file2, &a) : NULL;
        for (uint32_t v = 32; d && v < 0x2E80 && !c->bad; v++)
            if (v < 127 || set_has(chars, v))
                outline(c, &c->face[i], &a, v, FACE[i].size, FACE[i].track);
        free(d);
    }
    write_file(c, "ru");
}

static void other(Ctx *c, int s)
{
    uint8_t *set = new_set(c);
    if (!set)
        return;
    add_files(c, set, SET[s].folder, 32);
    add_text(set, c->in->own ? c->in->own : "", 127, CODES);
    for (uint32_t v = 32; v < 127; v++)
        set_add(set, v);
    for (uint32_t v = 0xFE70; s == SETS - 1 && v < 0xFEFD; v++) /* the Arabic letters' forms */
        set_add(set, v);
    for (int i = 0; i < FACES && !c->bad; i++) {
        Bitmap m;
        if (open_bitmap(c, &m, SET[s].dir, SET[s].stem, FACE[i].bitmap) != 0) {
            fail(c, "A font of the game is missing or damaged");
            break;
        }
        bitmaps(c, &c->face[i], &m, set, NULL, FACE[i].bold);
        free(m.d);
    }
    free(set);
    write_file(c, SET[s].name);
}

int in_lang_make(const InLang *job, const char *only, InLangReport *rep)
{
    Ctx ctx = { 0 }, *c = &ctx;
    char path[PATH];
    memset(rep, 0, sizeof *rep);
    c->in = job, c->rep = rep;
    snprintf(path, sizeof path, "%s/resources/resource.dat", job->game);
    int rc = in_res_open(&c->res, path);
    if (rc)
        fail(c, rc == -1 ? "The file resources/resource.dat is missing" : "The file resources/resource.dat is damaged");
    snprintf(path, sizeof path, "%s/lang", job->out);
    if (!c->bad && mkdir(path, 0777) != 0 && errno != EEXIST)
        fail(c, "The memory card cannot be written");
    int all = only ? 1 : 2 + SETS, done = 0;
    for (int k = 0; k < 2 + SETS && !c->bad; k++) {
        const char *name = k == 0 ? "latin" : k == 1 ? "ru" : SET[k - 2].name;
        if (only && strcmp(only, name) != 0)
            continue;
        if (k < 2) {
            uint8_t *chars = new_set(c), *names = new_set(c), *forms = new_set(c);
            if (!c->bad) {
                add_files(c, chars, "", 127);
                add_text(chars, NAMES, 127, CODES);
                add_text(chars, job->own ? job->own : "", 127, 0x600);
                add_text(names, NAMES, 0x600, CODES); /* the Arabic font's part: its forms only */
                for (uint32_t v = 0xFE70; v < 0xFEFD; v++)
                    set_add(forms, v);
                add_text(forms, NAMES, 0xFE70, CODES);
                if (k)
                    russian(c, chars);
                else
                    latin(c, chars, names, forms);
            }
            free(chars), free(names), free(forms);
        } else
            other(c, k - 2);
        done++;
        if (!c->bad && job->progress)
            job->progress(job->ctx, done, all);
    }
    if (!done && !c->bad)
        fail(c, "No such language");
    for (int i = 0; i < FACES; i++) {
        for (int k = 0; k < c->face[i].count; k++)
            free(c->face[i].l[k].bits);
        free(c->face[i].l);
    }
    free(c->page);
    in_res_close(&c->res);
    return c->bad ? -1 : 0;
}
