/* install/in_fsb.c with a made-up bank: two sounds, right Ogg pages, damaged files refused. */
#include <stdlib.h>
#include <string.h>

#include "in_fsb.h"
#include "test.h"

static unsigned char g_bank[8192];
static size_t g_n;
static const char *g_path;

static void w32(size_t at, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        g_bank[at + (size_t)i] = (unsigned char)(v >> 8 * i);
}

static void write_bank(size_t n)
{
    FILE *f = fopen(g_path, "wb");
    if (f) {
        fwrite(g_bank, 1, n, f);
        fclose(f);
    }
}

/* 100 bytes of something else, "FSB5" by chance, then the bank: a mono and a stereo sound */
static void make_bank(void)
{
    memset(g_bank, 0, sizeof g_bank);
    memcpy(g_bank + 20, "FSB5", 4);
    size_t h = 100, p = h + 60;
    memcpy(g_bank + h, "FSB5", 4);
    w32(h + 4, 1), w32(h + 8, 2), w32(h + 12, 32), w32(h + 20, 1024), w32(h + 24, 15);
    for (uint32_t k = 0; k < 2; k++) {
        uint64_t v = 1 | 9u << 1 | k << 5 | (uint64_t)(k * 512 / 32) << 7 | (uint64_t)5000 << 34;
        w32(p, (uint32_t)v), w32(p + 4, (uint32_t)(v >> 32));
        w32(p + 8, 4u << 1 | 11u << 25);
        w32(p + 12, k ? 2767611644u : 3311335958u);
        p += 16;
    }
    for (int k = 0; k < 2; k++) {
        size_t d = p + (size_t)k * 512;
        for (int j = 0; j < 3; j++) { /* three sound packets of 100 bytes */
            g_bank[d] = 100;
            memset(g_bank + d + 2, 0x54, 100); /* even: a sound packet */
            d += 102;
        }
    }
    g_n = p + 1024;
}

TEST(two_sounds)
{
    make_bank();
    write_bank(g_n);
    InFsb b;
    CHECK_EQ(in_fsb_open(&b, g_path), 0);
    CHECK_EQ(b.count, 2);
    CHECK_EQ(b.sound[0].channels, 1);
    CHECK_EQ(b.sound[1].channels, 2);
    CHECK_EQ(b.sound[1].rate, 48000);
    CHECK_EQ(b.sound[1].frames, 5000u);
    for (int k = 0; k < 2; k++) {
        unsigned char *o;
        size_t n, at = 0;
        int pages = 0, last = 0;
        CHECK_EQ(in_fsb_ogg(&b, k, &o, &n), 0);
        while (at + 27 <= n && memcmp(o + at, "OggS", 4) == 0) {
            size_t len = 27u + o[at + 26];
            for (int i = 0; i < o[at + 26]; i++)
                len += o[at + 27 + (size_t)i];
            last = o[at + 5] & 4;
            at += len, pages++;
        }
        CHECK_EQ(at, n);
        CHECK_EQ(pages, 3); /* who it is; comment and setup; the sound */
        CHECK(last != 0);
        CHECK(memcmp(o + 28, "\1vorbis", 7) == 0);
        CHECK_EQ(o[28 + 11], k + 1);
        free(o);
    }
    unsigned char *o;
    size_t n;
    CHECK(in_fsb_ogg(&b, 2, &o, &n) < 0);
    b.sound[0].setup = 1; /* a setup we do not know */
    CHECK(in_fsb_ogg(&b, 0, &o, &n) < 0);
    in_fsb_close(&b);
}

TEST(damaged_files)
{
    make_bank();
    InFsb b;
    CHECK_EQ(in_fsb_open(&b, "/no/such/file"), -1);
    for (size_t n = 0; n < g_n; n += 7) { /* cut short anywhere */
        write_bank(n);
        CHECK(in_fsb_open(&b, g_path) < 0);
    }
    srand(5);
    for (int t = 0; t < 400; t++) { /* wrong bytes in the headers and lengths: no crash */
        make_bank();
        for (int i = 0; i < 3; i++)
            g_bank[100 + (size_t)rand() % (g_n - 100)] = (unsigned char)rand();
        write_bank(g_n);
        if (in_fsb_open(&b, g_path) == 0) {
            for (int k = 0; k < b.count; k++) {
                unsigned char *o;
                size_t n;
                in_fsb_ogg(&b, k, &o, &n);
                free(o);
            }
            in_fsb_close(&b);
        }
    }
}

int main(int argc, char **argv)
{
    if (argc < 2)
        return 2;
    g_path = argv[1];
    RUN(two_sounds);
    RUN(damaged_files);
    return test_report();
}
