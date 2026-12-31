/* See in_fsb.h. The FSB5 header: count, sizes and, for each sound, 64 bits (rate, channels,
 * place, length) with extra chunks; the kind 11 chunk begins with the setup header's CRC-32.
 * A sound's data: packets, each after its length in 16 bits; length 0 or 0xFFFF ends it. */
#define _POSIX_C_SOURCE 200809L /* fseeko */
#define _FILE_OFFSET_BITS 64
#include "in_fsb.h"

#include <stdlib.h>
#include <string.h>

static uint32_t u32(const unsigned char *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int64_t find_fsb5(FILE *f, int64_t from, int64_t end)
{
    static unsigned char buf[65536];
    int64_t at = from;
    while (at + 4 <= end) {
        if (fseeko(f, (off_t)at, SEEK_SET) != 0)
            return -1;
        size_t n = fread(buf, 1, sizeof buf, f);
        if (n < 4)
            return -1;
        for (size_t i = 0; i + 4 <= n; i++)
            if (buf[i] == 'F' && memcmp(buf + i, "FSB5", 4) == 0)
                return at + (int64_t)i;
        at += (int64_t)n - 3;
    }
    return -1;
}

int in_fsb_open(InFsb *b, const char *path)
{
    static const int rates[11] = { 4000, 8000, 11000, 11025, 16000, 22050, 24000, 32000, 44100, 48000, 96000 };
    static const int chans[4] = { 1, 2, 6, 8 };
    unsigned char h[60];
    memset(b, 0, sizeof *b);
    b->f = fopen(path, "rb");
    if (!b->f)
        return -1;
    int rc = -2;
    unsigned char *head = NULL;
    fseeko(b->f, 0, SEEK_END);
    int64_t end = ftello(b->f), at = 0;
    while ((at = find_fsb5(b->f, at, end)) >= 0) {
        if (fseeko(b->f, (off_t)at, SEEK_SET) != 0 || fread(h, 1, sizeof h, b->f) != sizeof h)
            break;
        uint32_t version = u32(h + 4), count = u32(h + 8), heads = u32(h + 12), names = u32(h + 16), data = u32(h + 20);
        if (version != 1 || u32(h + 24) != 15 || count == 0 || count > 65536 || (int64_t)sizeof h + heads + names + data > end - at) {
            at += 4; /* the letters by chance */
            continue;
        }
        InFsbSound *s = realloc(b->sound, sizeof *s * ((size_t)b->count + count));
        free(head);
        head = malloc(heads ? heads : 1);
        if (s)
            b->sound = s;
        if (!s || !head) {
            rc = -3;
            goto bad;
        }
        if (fread(head, 1, heads, b->f) != heads)
            goto bad;
        s += b->count;
        int64_t base = at + (int64_t)sizeof h + heads + names;
        uint32_t p = 0;
        for (uint32_t i = 0; i < count; i++) {
            if (heads < 8 || p > heads - 8)
                goto bad;
            uint64_t v = u32(head + p) | (uint64_t)u32(head + p + 4) << 32;
            int more = (int)(v & 1), rate = (int)(v >> 1 & 15);
            p += 8;
            s[i] = (InFsbSound){ base + (int64_t)((v >> 7 & 0x7FFFFFF) * 32), 0, 0, (uint32_t)(v >> 34), rate < 11 ? rates[rate] : 0, chans[v >> 5 & 3] };
            while (more) {
                if (heads < 4 || p > heads - 4)
                    goto bad;
                uint32_t c = u32(head + p), n = c >> 1 & 0xFFFFFF, kind = c >> 25;
                p += 4;
                if (n > heads - p)
                    goto bad;
                if (kind == 11 && n >= 4)
                    s[i].setup = u32(head + p);
                else if (kind == 2 && n >= 4)
                    s[i].rate = (int)u32(head + p);
                else if (kind == 1 && n >= 1)
                    s[i].channels = head[p];
                p += n;
                more = (int)(c & 1);
            }
        }
        for (uint32_t i = 0; i < count; i++) {
            int64_t next = i + 1 < count ? s[i + 1].at : base + data;
            if (next < s[i].at || next > base + data)
                goto bad;
            s[i].size = (uint32_t)(next - s[i].at);
        }
        b->count += (int)count;
        at = base + data;
    }
    free(head);
    if (b->count)
        return 0;
    in_fsb_close(b);
    return rc;
bad:
    free(head);
    in_fsb_close(b);
    return rc;
}

void in_fsb_close(InFsb *b)
{
    if (b->f)
        fclose(b->f);
    free(b->sound);
    memset(b, 0, sizeof *b);
}

typedef struct {
    unsigned char *out;
    size_t n, cap;
    unsigned char lace[255], body[255 * 255];
    int laces, last_end; /* last_end: a packet ends on this page */
    size_t len;
    uint32_t page;
    int64_t granule;
    int fail, start;
} Ogg;

static uint32_t g_crc[256];

static void page_out(Ogg *o, int last)
{
    size_t need = 27 + (size_t)o->laces + o->len;
    if (o->n + need > o->cap) {
        size_t cap = (o->n + need) * 2;
        unsigned char *p = realloc(o->out, cap);
        if (!p) {
            o->fail = 1;
            return;
        }
        o->out = p, o->cap = cap;
    }
    unsigned char *h = o->out + o->n;
    memset(h, 0, 27);
    memcpy(h, "OggS", 4);
    h[5] = (unsigned char)((o->start ? 1 : 0) | (o->page == 0 ? 2 : 0) | (last ? 4 : 0));
    int64_t g = o->last_end ? o->granule : -1;
    for (int i = 0; i < 8; i++)
        h[6 + i] = (unsigned char)((uint64_t)g >> 8 * i);
    h[14] = 1; /* the stream's number */
    for (int i = 0; i < 4; i++)
        h[18 + i] = (unsigned char)(o->page >> 8 * i);
    h[26] = (unsigned char)o->laces;
    memcpy(h + 27, o->lace, (size_t)o->laces);
    memcpy(h + 27 + o->laces, o->body, o->len);
    uint32_t c = 0;
    for (size_t i = 0; i < need; i++)
        c = c << 8 ^ g_crc[(c >> 24 ^ h[i]) & 255];
    for (int i = 0; i < 4; i++)
        h[22 + i] = (unsigned char)(c >> 8 * i);
    o->n += need;
    o->page++;
    o->laces = 0, o->len = 0, o->last_end = 0, o->start = 0;
}

static void packet_out(Ogg *o, const unsigned char *p, size_t n, int64_t granule)
{
    for (;;) {
        if (o->laces == 255) {
            page_out(o, 0);
            o->start = 1; /* it goes on in the next page */
        }
        size_t k = n < 255 ? n : 255;
        memcpy(o->body + o->len, p, k);
        o->len += k, p += k, n -= k;
        o->lace[o->laces++] = (unsigned char)k;
        if (k < 255)
            break;
    }
    o->granule = granule, o->last_end = 1;
}

/* The block kinds of a setup header's modes, read back from its end: each mode is 41 bits
 * (kind 1, window 16, transform 16, mapping 8), 6 bits with their number less one before them */
static int modes(const unsigned char *setup, size_t n, unsigned char *big)
{
    #define BIT(k) (setup[(k) >> 3] >> ((k) & 7) & 1)
    long end = (long)n * 8 - 1;
    while (end > 0 && !BIT(end))
        end--; /* the framing bit */
    int found = 0;
    for (int m = 1; m <= 64; m++) {
        long at = end - 41L * m;
        if (at < 6)
            break;
        int zero = 1, number = 0;
        for (int k = 1; k <= 32; k++)
            zero &= !BIT(at + k);
        if (!zero)
            break;
        for (int k = 0; k < 6; k++)
            number |= BIT(at - 6 + k) << k;
        if (number + 1 == m)
            found = m;
    }
    for (int m = 0; m < found; m++)
        big[m] = (unsigned char)BIT(end - 41L * (found - m));
    #undef BIT
    return found;
}

int in_fsb_ogg(InFsb *b, int k, unsigned char **out, size_t *size)
{
    *out = NULL, *size = 0;
    if (k < 0 || k >= b->count)
        return -2;
    const InFsbSound *s = &b->sound[k];
    const unsigned char *setup = s->channels == 1 ? in_vorbis_setup1 : in_vorbis_setup2;
    size_t setup_n = s->channels == 1 ? IN_SETUP1 : IN_SETUP2;
    if (s->setup != (s->channels == 1 ? 3311335958u : 2767611644u) || s->channels > 2 || s->rate <= 0)
        return -2;
    unsigned char big[64];
    int nm = modes(setup, setup_n, big), bits = 0;
    while ((nm - 1) >> bits)
        bits++;
    if (!nm)
        return -2;
    if (!g_crc[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i << 24;
            for (int j = 0; j < 8; j++)
                c = c << 1 ^ (c & 0x80000000u ? 0x04C11DB7u : 0);
            g_crc[i] = c;
        }
    unsigned char *in = malloc(s->size ? s->size : 1);
    Ogg *o = calloc(1, sizeof *o);
    if (o) {
        o->cap = s->size + s->size / 32 + 8192;
        o->out = malloc(o->cap);
    }
    if (!in || !o || !o->out || fseeko(b->f, (off_t)s->at, SEEK_SET) != 0 || fread(in, 1, s->size, b->f) != s->size) {
        free(in);
        if (o)
            free(o->out);
        free(o);
        return -3;
    }
    unsigned char id[30] = "\1vorbis";
    id[11] = (unsigned char)s->channels;
    for (int i = 0; i < 4; i++)
        id[12 + i] = (unsigned char)((uint32_t)s->rate >> 8 * i);
    id[28] = 0xB8; /* blocks of 256 and 2048 */
    id[29] = 1;
    packet_out(o, id, sizeof id, 0);
    page_out(o, 0);
    static const unsigned char comment[17] = "\3vorbis\0\0\0\0\0\0\0\0\1"; /* 16 and the string's end */
    packet_out(o, comment, 16, 0);
    packet_out(o, setup, setup_n, 0);
    page_out(o, 0);
    int64_t g = 0;
    int before = 0;
    uint32_t p = 0;
    while (p + 2 <= s->size) {
        uint32_t n = in[p] | (uint32_t)in[p + 1] << 8;
        p += 2;
        if (n == 0 || n == 0xFFFF || n > s->size - p)
            break;
        int block = 0;
        if (!(in[p] & 1)) { /* a sound packet: its mode in the next bits */
            int m = in[p] >> 1 & ((1 << bits) - 1);
            block = m < nm && big[m] ? 2048 : 256;
            if (before)
                g += before / 4 + block / 4;
            before = block;
        }
        if (o->laces + (int)(n / 255) + 1 > 255 || o->len > 8192)
            page_out(o, 0);
        packet_out(o, in + p, n, s->frames && g > s->frames ? (int64_t)s->frames : g);
        p += n;
    }
    page_out(o, 1);
    int rc = o->fail ? -3 : 0;
    if (rc == 0)
        *out = o->out, *size = o->n;
    else
        free(o->out);
    free(o);
    free(in);
    return rc;
}
