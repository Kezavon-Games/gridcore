/* gridcore present: the game's languages. See pr_lang.h. */
#include "pr_lang.h"

#include <string.h>

static const PrLang LANGS[PR_LANGS] = {
    [PR_LANG_EN] = { "English", NULL, NULL },
    [PR_LANG_ZH] = { "Chinese_Simplified", "chinese", "zhs" },
    [PR_LANG_ZHT] = { "Chinese_Traditional", "chinese_traditional", "zht" },
    [PR_LANG_FR] = { "French", NULL, NULL },
    [PR_LANG_DE] = { "German", NULL, NULL },
    [PR_LANG_IT] = { "Italian", NULL, NULL },
    [PR_LANG_PL] = { "Polish", NULL, NULL },
    [PR_LANG_PT] = { "Portuguese_Brazil", NULL, NULL },
    [PR_LANG_RU] = { "Russian", NULL, "ru" },
    [PR_LANG_ES] = { "Spanish", NULL, NULL },
    [PR_LANG_ESL] = { "Spanish_LatAm", NULL, NULL },
    [PR_LANG_JA] = { "Japanese", "japanese", "ja" },
    [PR_LANG_KO] = { "Korean", "korean", "ko" },
    [PR_LANG_SV] = { "Swedish", NULL, NULL },
    [PR_LANG_TH] = { "Thai", "thai", "th" },
    [PR_LANG_TR] = { "Turkish", NULL, NULL },
    [PR_LANG_AR] = { "Arabic", "arabic", "ar" },
};
const PrLang *pr_lang(int lang) { return &LANGS[lang > 0 && lang < PR_LANGS ? lang : 0]; }

/* a glyph file (tools/convert/langfont.py, little-endian): "GLF1", the count of
   fonts, for each its key (8 bytes), the place and the count of its glyphs; a
   glyph: code, the place of its bits, advance, x, y, w, h, 3 bytes free; sorted by code */
enum { HEAD = 8, FONT_REC = 16, GLYPH_REC = 16, SETS = 2 };
static const char KEYS[][8] = { "label", "toast", "button", "banner", "medium", "name", "small", "smallb", "text", "textb", "textl", "textlb" };
enum { NKEYS = sizeof KEYS / sizeof KEYS[0] };
static struct {
    const uint8_t *data;
    size_t len;
    struct {
        uint32_t at, n;
    } font[NKEYS];
} g_set[SETS]; /* own, common */
static int g_lang;

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void set_open(int k, const uint8_t *data, size_t len)
{
    memset(&g_set[k], 0, sizeof g_set[k]);
    if (!data || len < HEAD || memcmp(data, "GLF1", 4) != 0)
        return;
    uint32_t nf = rd32(data + 4);
    if (nf > 64 || HEAD + (size_t)nf * FONT_REC > len)
        return;
    g_set[k].data = data;
    g_set[k].len = len;
    for (uint32_t i = 0; i < nf; i++) {
        const uint8_t *r = data + HEAD + i * FONT_REC;
        uint32_t at = rd32(r + 8), n = rd32(r + 12);
        for (int f = 0; f < NKEYS; f++)
            if (strncmp((const char *)r, KEYS[f], 8) == 0 && at <= len && n <= (len - at) / GLYPH_REC) {
                g_set[k].font[f].at = at;
                g_set[k].font[f].n = n;
            }
    }
}

void pr_lang_set(int lang, const uint8_t *common, size_t common_len, const uint8_t *own, size_t own_len)
{
    g_lang = lang > 0 && lang < PR_LANGS ? lang : 0;
    set_open(0, own, own_len);
    set_open(1, common, common_len);
}
int pr_lang_now(void) { return g_lang; }
int pr_lang_rtl(void) { return g_lang == PR_LANG_AR; }

int pr_lang_font(const char *key)
{
    for (int f = 0; f < NKEYS; f++)
        if (strcmp(key, KEYS[f]) == 0)
            return f;
    return -1;
}

int pr_lang_glyph(int font, uint32_t code, int own, PrGlyph *g)
{
    int k = !own;
    if (font < 0 || font >= NKEYS || !g_set[k].data)
        return -1;
    const uint8_t *t = g_set[k].data + g_set[k].font[font].at;
    uint32_t lo = 0, n = g_set[k].font[font].n, hi = n;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (rd32(t + mid * GLYPH_REC) < code)
            lo = mid + 1;
        else
            hi = mid;
    }
    const uint8_t *r = t + lo * GLYPH_REC;
    if (lo >= n || rd32(r) != code)
        return -1;
    uint32_t at = rd32(r + 4);
    g->adv = (int8_t)r[8];
    g->x = (int8_t)r[9];
    g->y = (int8_t)r[10];
    g->w = r[11];
    g->h = r[12];
    if (at > g_set[k].len || (size_t)((g->w + 1) / 2 * g->h) > g_set[k].len - at)
        return -1;
    g->bits = g_set[k].data + at;
    return 0;
}

uint32_t pr_utf8(const char **text)
{
    const unsigned char *p = (const unsigned char *)*text;
    uint32_t c = *p;
    if (c)
        p++;
    if (c >= 0xC0) {
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
        c &= 0x3Fu >> more;
        for (; more > 0 && (*p & 0xC0) == 0x80; more--)
            c = c << 6 | (*p++ & 0x3Fu);
    }
    *text = (const char *)p;
    return c;
}

static int utf8_put(char *out, uint32_t c)
{
    if (c < 0x80)
        return out[0] = (char)c, 1;
    if (c < 0x800)
        return out[0] = (char)(0xC0 | c >> 6), out[1] = (char)(0x80 | (c & 63)), 2;
    out[0] = (char)(0xE0 | c >> 12), out[1] = (char)(0x80 | (c >> 6 & 63)), out[2] = (char)(0x80 | (c & 63));
    return 3;
}

/* --- Arabic: the joined forms (Unicode's presentation forms B, which the
   game's font has) and the direction */
enum { LINE_MAX = 512 };
/* 0x621 to 0x64A: the form alone; joins: 0 not, 1 to the letter before, 2 to both */
static const struct {
    uint16_t form;
    uint8_t joins;
} AR[42] = { { 0xFE80, 0 }, { 0xFE81, 1 }, { 0xFE83, 1 }, { 0xFE85, 1 }, { 0xFE87, 1 }, { 0xFE89, 2 }, { 0xFE8D, 1 }, { 0xFE8F, 2 }, { 0xFE93, 1 },
             { 0xFE95, 2 }, { 0xFE99, 2 }, { 0xFE9D, 2 }, { 0xFEA1, 2 }, { 0xFEA5, 2 }, { 0xFEA9, 1 }, { 0xFEAB, 1 }, { 0xFEAD, 1 }, { 0xFEAF, 1 },
             { 0xFEB1, 2 }, { 0xFEB5, 2 }, { 0xFEB9, 2 }, { 0xFEBD, 2 }, { 0xFEC1, 2 }, { 0xFEC5, 2 }, { 0xFEC9, 2 }, { 0xFECD, 2 }, { 0, 0 },
             { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0x640, 2 }, { 0xFED1, 2 }, { 0xFED5, 2 }, { 0xFED9, 2 }, { 0xFEDD, 2 }, { 0xFEE1, 2 },
             { 0xFEE5, 2 }, { 0xFEE9, 2 }, { 0xFEED, 1 }, { 0xFEEF, 1 }, { 0xFEF1, 2 } };
static int ar_joins(uint32_t c) { return c >= 0x621 && c <= 0x64A ? AR[c - 0x621].joins : 0; }
static int ar_mark(uint32_t c) { return (c >= 0x64B && c <= 0x65F) || c == 0x670; }
static int is_ar(uint32_t c) { return (c >= 0x600 && c <= 0x6FF) || (c >= 0xFB50 && c <= 0xFEFC); }

static int ar_forms(uint32_t *s, int n)
{
    int o = 0, before = 0; /* the letter before joins to the next */
    for (int i = 0; i < n; i++) {
        uint32_t c = s[i];
        if (ar_mark(c)) {
            s[o++] = c;
            continue;
        }
        int j = ar_joins(c), k = i + 1;
        while (k < n && ar_mark(s[k]))
            k++;
        if (c == 0x644 && i + 1 < n && (s[i + 1] == 0x622 || s[i + 1] == 0x623 || s[i + 1] == 0x625 || s[i + 1] == 0x627)) { /* lam and alef: one form */
            uint32_t a = s[++i];
            s[o++] = (a == 0x622 ? 0xFEF5u : a == 0x623 ? 0xFEF7u : a == 0x625 ? 0xFEF9u : 0xFEFBu) + (uint32_t)before;
            before = 0;
            continue;
        }
        if (c < 0x621 || c > 0x64A || !AR[c - 0x621].form) {
            s[o++] = c;
            before = 0;
            continue;
        }
        int next = j == 2 && k < n && ar_joins(s[k]) > 0, prev = before && j > 0;
        s[o++] = c == 0x640 ? c : AR[c - 0x621].form + (uint32_t)(next ? 2 + prev : prev);
        before = j == 2;
    }
    return o;
}

static int is_ltr(uint32_t c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xC0 && c < 0x600) || c == 1 || (c > 0x6FF && !is_ar(c)); }

const char *pr_lang_visual(const char *text)
{
    static char two[2][LINE_MAX * 3 + 1]; /* two in turn: a text can hold another one (pr_font.h PR_FONT_POWER) */
    static int turn;
    static uint32_t s[LINE_MAX];
    int n = 0, any = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p && *p != '\n' && !any; p++)
        any = (*p >= 0xD8 && *p <= 0xDB) || (*p == 0xEF && p[1] >= 0xAD && p[1] <= 0xBB);
    if (!any)
        return text;
    for (const char *p = text; *p && *p != '\n' && n < LINE_MAX;)
        s[n++] = pr_utf8(&p);
    n = ar_forms(s, n);
    turn = !turn;
    char *out = two[turn], *o = out;
    for (int e = n; e > 0;) { /* from the end: a run of Latin letters and digits keeps its order */
        int b = e - 1;
        if (is_ltr(s[b])) {
            for (int k = b; k >= 0 && !is_ar(s[k]); k--)
                if (is_ltr(s[k]))
                    b = k;
            for (int k = b; k < e; k++)
                o += utf8_put(o, s[k]);
        } else {
            uint32_t c = s[b];
            c = c == '(' ? ')' : c == ')' ? '(' : c == '[' ? ']' : c == ']' ? '[' : c == '<' ? '>' : c == '>' ? '<' : c;
            o += utf8_put(o, c);
        }
        e = b;
    }
    *o = '\0';
    return out;
}

/* --- line breaks */
static int is_cjk(uint32_t c) { return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFFEF); }
static int no_start(uint32_t c) /* not at a line's start */
{
    static const uint16_t T[] = { 0x3001, 0x3002, 0xFF0C, 0xFF0E, 0xFF01, 0xFF1F, 0xFF1A, 0xFF1B, 0xFF09, 0x300D, 0x300F, 0x3011, 0x300B, 0x3009, 0x201D,
                                  0x2019, 0x30FC, 0x30FB, 0x2026, 0x3005, 0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x30A1,
                                  0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, '%', ')', ',', '.', '!', '?', ':', ';' };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (T[i] == c)
            return 1;
    return 0;
}
static int no_end(uint32_t c) { return c == '(' || c == 0xFF08 || c == 0x300C || c == 0x300E || c == 0x3010 || c == 0x300A || c == 0x3008 || c == 0x201C || c == 0x2018; }
static int is_thai(uint32_t c) { return c >= 0xE01 && c <= 0xE5B; }
static int thai_follows(uint32_t c) { return c == 0xE30 || c == 0xE32 || c == 0xE33 || (c >= 0xE31 && c <= 0xE3A) || (c >= 0xE45 && c <= 0xE4E) || c == 0xE2F; }
static int thai_leads(uint32_t c) { return c >= 0xE40 && c <= 0xE44; }

size_t pr_lang_word(const char *text)
{
    const char *p = text;
    uint32_t c = pr_utf8(&p);
    while (*p && *p != ' ' && *p != '\n') {
        const char *q = p;
        uint32_t d = pr_utf8(&q);
        if (d >= 0x80 || c >= 0x80) {
            if ((is_cjk(c) || is_cjk(d) || (c > 0x2000 && is_cjk(c))) && !no_start(d) && !no_end(c))
                break;
            if (is_thai(c) && is_thai(d) && !thai_follows(d) && !thai_leads(c))
                break;
        }
        c = d;
        p = q;
    }
    return (size_t)(p - text);
}

/* --- letters */
static uint32_t upper(uint32_t c)
{
    if (c >= 'a' && c <= 'z')
        return c - 32;
    if (c < 0xE0)
        return c;
    if (c <= 0xFE)
        return c == 0xF7 ? c : c - 32;
    if (c == 0xFF)
        return 0x178;
    if (c == 0x131)
        return 'I';
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177))
        return c & ~1u;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E))
        return c - !(c & 1);
    if (c >= 0x430 && c <= 0x44F)
        return c - 32;
    if (c >= 0x450 && c <= 0x45F)
        return c - 80;
    return c;
}

void pr_lang_upper(char *text)
{
    char *o = text;
    for (const char *p = text; *p;) {
        const char *q = p;
        uint32_t c = pr_utf8(&q);
        if (c < 0xE000)
            o += utf8_put(o, upper(c));
        else
            while (p < q)
                *o++ = *p++;
        p = q;
    }
    *o = '\0';
}

void pr_lang_cut(char *text, size_t cap)
{
    size_t n = strlen(text);
    if (n < cap)
        return;
    n = cap - 1;
    while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80)
        n--;
    text[n] = '\0';
}

void pr_lang_first(char *name)
{
    static const char *const sep[] = { " ", "\"", "・", "·" };
    if (name[0] == '"')
        memmove(name, name + 1, strlen(name));
    char *end = NULL;
    for (int i = 0; i < 4; i++) {
        char *p = strstr(name, sep[i]);
        if (p && (!end || p < end))
            end = p;
    }
    if (end)
        *end = '\0';
}
