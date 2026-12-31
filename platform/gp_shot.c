#include "gp_shot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t gp_shot_hash(const char *path)
{
    size_t n = strlen(path);
    uint64_t h = 14695981039346656037ull;
    if (n <= 8)
        return 0;
    size_t cycles = ((n - 1) >> 4) + 1, second = n - (cycles << 3);
    for (; cycles--; path += 8) {
        uint64_t a, b; /* little-endian words, as on the device */
        memcpy(&a, path, 8);
        memcpy(&b, path + second, 8);
        h = (h ^ a) * 591798841u;
        h = (h ^ b) * 591798841u;
    }
    uint32_t v = (uint32_t)(h ^ (h >> 32));
    return v ^ (v >> 16);
}

/* ---- PNG: one IDAT with one block of fixed codes (RFC 1951, 3.2.6). A pixel
   repeats the one before it or the one above it, or is written out. ---- */

typedef struct {
    FILE *f;
    uint32_t crc, adler_a, adler_b, bits;
    int nbits;
    uint32_t len;
} Out;

static uint32_t g_crc[256];

static void put_byte(Out *o, unsigned c)
{
    c &= 255u;
    fputc((int)c, o->f);
    o->crc = g_crc[(o->crc ^ c) & 255u] ^ (o->crc >> 8);
    o->len++;
}

static void put_be32(Out *o, uint32_t v)
{
    for (int s = 24; s >= 0; s -= 8)
        put_byte(o, v >> s);
}

/* a chunk's length is written with the end */
static long chunk_begin(Out *o, const char *type)
{
    long at = ftell(o->f);
    put_be32(o, 0);
    o->crc = 0xFFFFFFFFu;
    for (int i = 0; i < 4; i++)
        put_byte(o, (unsigned char)type[i]);
    o->len = 0;
    return at;
}

static void chunk_end(Out *o, long at)
{
    uint32_t len = o->len, crc = ~o->crc;
    put_be32(o, crc);
    long end = ftell(o->f);
    fseek(o->f, at, SEEK_SET);
    put_be32(o, len);
    fseek(o->f, end, SEEK_SET);
}

static void put_bits(Out *o, uint32_t v, int n)
{
    o->bits |= v << o->nbits;
    for (o->nbits += n; o->nbits >= 8; o->nbits -= 8, o->bits >>= 8)
        put_byte(o, o->bits);
}

/* a Huffman code: its first bit is its highest */
static void put_code(Out *o, uint32_t code, int n)
{
    uint32_t r = 0;
    for (int i = 0; i < n; i++)
        r |= ((code >> i) & 1u) << (n - 1 - i);
    put_bits(o, r, n);
}

static void put_symbol(Out *o, int s)
{
    if (s < 144)
        put_code(o, 0x30u + (uint32_t)s, 8);
    else if (s < 256)
        put_code(o, 0x190u + (uint32_t)(s - 144), 9);
    else if (s < 280)
        put_code(o, (uint32_t)(s - 256), 7);
    else
        put_code(o, 0xC0u + (uint32_t)(s - 280), 8);
}

/* LEN 4 to 256, DIST 4 (the pixel before) or one row's bytes */
static void put_match(Out *o, int len, int dist)
{
    int e = 0, base = 3, code = 257; /* codes 257 to 264: no extra bits; then 4 codes for each more */
    if (len <= 10)
        code += len - 3, base = len;
    else {
        for (e = 1, base = 11, code = 265; len >= base + (4 << e); e++)
            base += 4 << e, code += 4;
        code += (len - base) >> e;
        base += ((len - base) >> e) << e;
    }
    put_symbol(o, code);
    put_bits(o, (uint32_t)(len - base), e);
    int d = dist - 1, de = 0;
    while ((d >> de) > 3)
        de++;
    put_code(o, (uint32_t)(de == 0 ? d : 2 * de + (d >> de)), 5);
    put_bits(o, (uint32_t)(d & ((1 << de) - 1)), de);
}

static void rgba(uint16_t c, uint8_t out[4])
{
    unsigned r = c >> 11, g = (c >> 5) & 63u, b = c & 31u;
    out[0] = (uint8_t)(r << 3 | r >> 2), out[1] = (uint8_t)(g << 2 | g >> 4), out[2] = (uint8_t)(b << 3 | b >> 2), out[3] = 255;
}

static void sum(Out *o, unsigned c)
{
    o->adler_a = (o->adler_a + c) % 65521u;
    o->adler_b = (o->adler_b + o->adler_a) % 65521u;
}

static void put_picture(Out *o, const uint16_t *px, int w, int h)
{
    put_byte(o, 0x78);
    put_byte(o, 0x01);
    o->adler_a = 1, o->adler_b = 0, o->bits = 0, o->nbits = 0;
    put_bits(o, 1, 1); /* the last block, fixed codes */
    put_bits(o, 1, 2);
    for (int y = 0; y < h; y++) {
        const uint16_t *r = px + (size_t)y * (size_t)w;
        put_symbol(o, 0); /* the row's filter: none */
        sum(o, 0);
        for (int x = 0; x < w;) {
            int same = 0, up = 0, most = w - x < 64 ? w - x : 64;
            while (x > 0 && same < most && r[x + same] == r[x - 1])
                same++;
            while (y > 0 && up < most && r[x + up] == r[x + up - w])
                up++;
            int n = same >= up ? same : up;
            uint8_t c[4];
            if (n > 0)
                put_match(o, n * 4, same >= up ? 4 : w * 4 + 1);
            else {
                n = 1;
                rgba(r[x], c);
                for (int k = 0; k < 4; k++)
                    put_symbol(o, c[k]);
            }
            for (; n > 0; n--, x++) {
                rgba(r[x], c);
                for (int k = 0; k < 4; k++)
                    sum(o, c[k]);
            }
        }
    }
    put_symbol(o, 256);
    if (o->nbits > 0)
        put_bits(o, 0, 8 - o->nbits);
    put_be32(o, o->adler_b << 16 | o->adler_a);
}

int gp_shot_png(const char *file, const uint16_t *px, int w, int h)
{
    char tmp[600];
    if (w <= 0 || h <= 0 || w > 4096 || snprintf(tmp, sizeof tmp, "%s.tmp", file) >= (int)sizeof tmp)
        return -1;
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return -1;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = c & 1u ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        g_crc[i] = c;
    }
    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    fwrite(sig, 1, sizeof sig, f);
    Out o;
    memset(&o, 0, sizeof o);
    o.f = f;
    long at = chunk_begin(&o, "IHDR");
    put_be32(&o, (uint32_t)w);
    put_be32(&o, (uint32_t)h);
    put_byte(&o, 8); /* bits */
    put_byte(&o, 6); /* RGBA */
    put_byte(&o, 0);
    put_byte(&o, 0);
    put_byte(&o, 0);
    chunk_end(&o, at);
    at = chunk_begin(&o, "IDAT");
    put_picture(&o, px, w, h);
    chunk_end(&o, at);
    at = chunk_begin(&o, "IEND");
    chunk_end(&o, at);
    int ok = !ferror(f);
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(tmp, file) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

int gp_shot_write(const uint16_t *px, int w, int h)
{
    const char *dir = getenv("GRIDCORE_SHOT_DIR"), *rom = getenv("GRIDCORE_SHOT_ROM");
    int n = 0;
    if (!dir || !dir[0])
        return 0;
    while (rom && rom[0]) {
        char path[512], file[560];
        size_t len = strcspn(rom, "|");
        if (len > 8 && len < sizeof path) {
            memcpy(path, rom, len);
            path[len] = '\0';
            if (snprintf(file, sizeof file, "%s/%lu.png", dir, (unsigned long)gp_shot_hash(path)) < (int)sizeof file)
                n += gp_shot_png(file, px, w, h) == 0;
        }
        rom += len + (rom[len] == '|');
    }
    return n;
}
