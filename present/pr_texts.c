#include "pr_texts.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SLOTS 32768u /* a power of 2; the game has about 9600 texts */

static char *g_text; /* KEY \0 TEXT \0 ... */
static size_t g_len, g_cap;
static uint32_t *g_slot; /* the key's place in g_text + 1; 0: free */
static unsigned g_count;

void pr_texts_clear(void)
{
    free(g_text);
    free(g_slot);
    g_text = NULL;
    g_slot = NULL;
    g_len = g_cap = 0;
    g_count = 0;
}

size_t pr_texts_bytes(void) { return g_cap + (g_slot ? SLOTS * sizeof *g_slot : 0); }

static uint32_t *slot_of(const char *key)
{
    uint32_t h = 2166136261u;
    for (const char *c = key; *c; c++)
        h = (h ^ (uint8_t)*c) * 16777619u;
    h ^= h >> 15;
    while (g_slot[h % SLOTS] && strcmp(g_text + g_slot[h % SLOTS] - 1, key) != 0)
        h++;
    return &g_slot[h % SLOTS];
}

const char *pr_texts_get(const char *key)
{
    if (!g_slot || !key)
        return NULL;
    uint32_t at = *slot_of(key);
    if (!at)
        return NULL;
    const char *k = g_text + at - 1;
    return k + strlen(k) + 1;
}

/* One field from *POS on, to OUT (NULL: skipped); 1: its line ends after it.
   A quoted field can hold commas, line ends and "" for a quote. A text that is
   all in quotation marks loses them (Arabic names; the game shows none, VM 2026-12-26). */
static int field(const char *csv, size_t len, size_t *pos, char *out)
{
    size_t p = *pos, o = 0;
    int quoted = p < len && csv[p] == '"', end = 1;
    p += (size_t)quoted;
    for (; p < len; p++) {
        char c = csv[p];
        if (quoted) {
            if (c == '"' && p + 1 < len && csv[p + 1] == '"')
                p++;
            else if (c == '"') {
                quoted = 0;
                continue;
            }
        } else if (c == ',' || c == '\n') {
            end = c == '\n';
            p++;
            break;
        }
        if (c != '\r' && out)
            out[o++] = c;
    }
    if (out) {
        if (o > 2 && out[0] == '"' && memchr(out + 1, '"', o - 1) == out + o - 1) {
            o -= 2;
            memmove(out, out + 1, o);
        }
        out[o] = '\0';
    }
    *pos = p;
    return end || p >= len;
}

int pr_texts_add(const char *csv, size_t len, const char *column)
{
    if (!csv)
        return -1;
    if (!g_slot && !(g_slot = calloc(SLOTS, sizeof *g_slot)))
        return -1;
    size_t pos = len >= 3 && memcmp(csv, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
    int want = column ? -1 : 1, added = 0;
    char *tmp = malloc(len + 2); /* a key and a text of one record: never longer than the file */
    if (!tmp)
        return -1;
    for (int k = 0, end = 0; !end; k++) {
        end = field(csv, len, &pos, tmp);
        if (column && k > 0 && want < 0 && strcmp(tmp, column) == 0)
            want = k;
    }
    while (want > 0 && pos < len) {
        size_t kl = 0, tl = 0;
        int got = 0;
        for (int k = 0, end = 0; !end; k++) {
            end = field(csv, len, &pos, k == 0 ? tmp : k == want ? tmp + kl + 1 : NULL);
            if (k == 0)
                kl = strlen(tmp);
            else if (k == want)
                tl = strlen(tmp + kl + 1), got = 1;
        }
        if (!kl || !got || !tl || g_count >= SLOTS / 2)
            continue;
        uint32_t *s = slot_of(tmp);
        if (*s)
            continue;
        size_t need = kl + tl + 2;
        if (g_len + need > g_cap) {
            size_t cap = g_cap + need + (size_t)256 * 1024;
            char *t = realloc(g_text, cap);
            if (!t) {
                added = -1;
                break;
            }
            g_text = t;
            g_cap = cap;
        }
        memcpy(g_text + g_len, tmp, need);
        *s = (uint32_t)g_len + 1;
        g_len += need;
        g_count++;
        added++;
    }
    free(tmp);
    return want > 0 ? added : -1;
}
