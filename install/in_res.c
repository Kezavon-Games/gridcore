#define _POSIX_C_SOURCE 200809L /* fseeko */
#define _FILE_OFFSET_BITS 64
#include "in_res.h"

#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 8192
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static uint32_t u32(const unsigned char *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int by_name(const void *a, const void *b)
{
    const InResEntry *x = a, *y = b;
    int c = strcmp(x->name, y->name);
    return c ? c : (x->at > y->at) - (x->at < y->at);
}

int in_res_open(InRes *r, const char *path)
{
    enum { MOST = 100000, LONGEST = 400 };
    unsigned char b[8], *offs = NULL;
    memset(r, 0, sizeof *r);
    r->f = fopen(path, "rb");
    if (!r->f)
        return -1;
    int rc = -2;
    fseeko(r->f, 0, SEEK_END);
    int64_t end = ftello(r->f);
    rewind(r->f);
    if (fread(b, 1, 4, r->f) != 4)
        goto bad;
    uint32_t n = u32(b);
    if (n == 0 || n > MOST || 4 + 4 * (int64_t)n > end)
        goto bad;
    size_t used = 0, cap = (size_t)n * 64;
    offs = malloc((size_t)n * 4);
    r->e = calloc(n, sizeof *r->e);
    r->names = malloc(cap);
    size_t *name_at = malloc(n * sizeof *name_at);
    if (!offs || !r->e || !r->names || !name_at) {
        free(name_at);
        rc = -3;
        goto bad;
    }
    int ok = fread(offs, 4, n, r->f) == n;
    for (uint32_t i = 0; ok && i < n; i++) {
        int64_t at = u32(offs + 4 * i);
        if (at == 0)
            continue;
        ok = at + 8 <= end && fseeko(r->f, (off_t)at, SEEK_SET) == 0 && fread(b, 1, 8, r->f) == 8;
        uint32_t size = u32(b), len = u32(b + 4);
        ok = ok && len <= LONGEST && at + 8 + len + size <= end;
        if (!ok)
            break;
        if (used + len + 1 > cap) {
            char *p = realloc(r->names, cap = cap * 2 + LONGEST);
            if (!p) {
                rc = -3, ok = 0;
                break;
            }
            r->names = p;
        }
        ok = fread(r->names + used, 1, len, r->f) == len;
        r->names[used + len] = 0;
        name_at[r->count] = used;
        r->e[r->count++] = (InResEntry){ NULL, at + 8 + len, size };
        used += len + 1;
    }
    for (int i = 0; i < r->count; i++)
        r->e[i].name = r->names + name_at[i];
    free(name_at);
    if (!ok || !r->count)
        goto bad;
    free(offs);
    qsort(r->e, (size_t)r->count, sizeof *r->e, by_name);
    int k = 0;
    for (int i = 0; i < r->count; i++) /* the same name twice: the later one */
        if (i + 1 == r->count || strcmp(r->e[i].name, r->e[i + 1].name) != 0)
            r->e[k++] = r->e[i];
    r->count = k;
    return 0;
bad:
    free(offs);
    in_res_close(r);
    return rc;
}

void in_res_close(InRes *r)
{
    if (r->f)
        fclose(r->f);
    free(r->e);
    free(r->names);
    memset(r, 0, sizeof *r);
}

int in_res_first(const InRes *r, const char *name)
{
    int a = 0, b = r->count;
    while (a < b) {
        int m = (a + b) / 2;
        if (strcmp(r->e[m].name, name) < 0)
            a = m + 1;
        else
            b = m;
    }
    return a;
}

int in_res_find(const InRes *r, const char *name)
{
    int k = in_res_first(r, name);
    return k < r->count && strcmp(r->e[k].name, name) == 0 ? k : -1;
}

unsigned char *in_res_read(const InRes *r, int k)
{
    if (k < 0 || k >= r->count)
        return NULL;
    unsigned char *p = malloc(r->e[k].size + 1u);
    if (p && (fseeko(r->f, (off_t)r->e[k].at, SEEK_SET) != 0 || fread(p, 1, r->e[k].size, r->f) != r->e[k].size)) {
        free(p);
        return NULL;
    }
    return p;
}

unsigned char *in_res_image(const InRes *r, int k, int *w, int *h)
{
    int n;
    unsigned char *d = in_res_read(r, k), *p = NULL;
    if (d && r->e[k].size < 0x7FFFFFFF)
        p = stbi_load_from_memory(d, (int)r->e[k].size, w, h, &n, 4);
    free(d);
    return p;
}
