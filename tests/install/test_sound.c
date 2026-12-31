/* install/in_sound.c with made-up banks (no game data): names, the sounds an event reaches, levels
 * over the buses, a playlist, a music loop with its intro and second layer; the filter; damaged files. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "in_sound.h"
#include "test.h"

static const char *g_dir;
static unsigned char g_b[65536];
static size_t g_n, g_open[16];
static int g_depth;

static void w8(int v) { g_b[g_n++] = (unsigned char)v; }
static void w16(uint32_t v) { w8((int)(v & 255)), w8((int)(v >> 8 & 255)); }
static void w32(uint32_t v) { w16(v & 0xFFFF), w16(v >> 16); }
static void wf(float f)
{
    uint32_t v;
    memcpy(&v, &f, 4);
    w32(v);
}
static void fill(int v, int n)
{
    while (n-- > 0)
        w8(v);
}
static void guid(int k) { fill(k, 16); }
static void begin(const char *id)
{
    memcpy(g_b + g_n, id, 4);
    g_n += 8;
    g_open[g_depth++] = g_n;
}
static void list(const char *kind)
{
    begin(kind[0] == 'F' ? "RIFF" : "LIST");
    memcpy(g_b + g_n, kind, 4);
    g_n += 4;
}
static void end(void)
{
    size_t at = g_open[--g_depth], n = g_n - at;
    for (int i = 0; i < 4; i++)
        g_b[at - 4 + (size_t)i] = (unsigned char)(n >> 8 * i);
    if (n & 1)
        w8(0);
}
static void leaf(const char *id, int a, int b) /* a chunk of two GUIDs */
{
    begin(id), guid(a), guid(b), end();
}

static char *path(const char *name)
{
    static char p[2][512];
    static int k;
    k ^= 1;
    snprintf(p[k], sizeof p[k], "%s/%s", g_dir, name);
    return p[k];
}
static void save(const char *name, size_t n)
{
    FILE *f = fopen(path(name), "wb");
    CHECK(f != NULL);
    if (f) {
        fwrite(g_b, 1, n, f);
        fclose(f);
    }
}
static unsigned char *load(const char *name, size_t *n)
{
    FILE *f = fopen(path(name), "rb");
    unsigned char *d = calloc(1, 1 << 20);
    *n = 0;
    if (f && d) {
        *n = fread(d, 1, (1 << 20) - 1, f);
        fclose(f);
    }
    return d;
}

/* the sounds, all of one kind: mono at 48000, three packets */
static void sounds(int count)
{
    begin("SND ");
    memcpy(g_b + g_n, "FSB5", 4), g_n += 4;
    w32(1), w32((uint32_t)count), w32((uint32_t)count * 16), w32(0), w32((uint32_t)count * 512), w32(15);
    fill(0, 32);
    for (int k = 0; k < count; k++) {
        uint64_t v = 1 | 9u << 1 | (uint64_t)(k * 512 / 32) << 7 | (uint64_t)1000 << 34;
        w32((uint32_t)v), w32((uint32_t)(v >> 32)), w32(4u << 1 | 11u << 25), w32(3311335958u);
    }
    for (int k = 0; k < count; k++) {
        size_t at = g_n;
        for (int j = 0; j < 3; j++)
            w16(100), fill(0x54, 100);
        fill(0, (int)(at + 512 - g_n));
    }
    end();
}

static void event(int g, int timeline, int input, int master)
{
    list("EVNT"), begin("EVTB");
    guid(g), guid(0), guid(timeline), guid(input), guid(master);
    end(), end();
}
static void inst(float db, int count, int out)
{
    begin("INST");
    fill(0, 16), wf(db), wf(5), w32((uint32_t)count), fill(0, 53), w16(24), guid(out), fill(0, 24);
    end();
}
static void wave_inst(int g, int wave, float db, int count, int out)
{
    list("WAIT"), leaf("WAIB", g, wave), inst(db, count, out), end();
}
static void bus(const char *kind, const char *head, int g, int out, float db, int effect)
{
    list(kind), begin(head), guid(g), w16(24), guid(out), fill(0, 8), end();
    begin("BUS "), w8(1), w32(2);
    if (effect)
        w16(3), w16(16), guid(effect);
    else
        w16(1); /* an empty list has no size */
    w16(1), w16(8), wf(db), wf(0), fill(0, 12), end(), end();
}
static void wave(int g, int sub) { begin("WAV "), guid(g), w16(12), w32(0), w32((uint32_t)sub), w32(0), end(); }
static void box(int g, double start, double length) { guid(g), w32((uint32_t)(start * 48000)), w32((uint32_t)(length * 48000)); }

static void names(void)
{
    static const char *const P[] = { "event:/a/hit", "event:/b/again", "bus:/c", "event:/m/song" };
    static const int G[] = { 10, 11, 12, 13 };
    g_n = 0;
    list("FEV "), begin("STDT"), w32(1);
    w16(5 << 1), w16(8), w32(0xFFFFFF), w32(0);
    uint32_t at = 0;
    for (int i = 0; i < 4; i++)
        w32(at), w32(0), at += (uint32_t)strlen(P[i]) + 1;
    w16(4 << 1), w16(16);
    for (int i = 0; i < 4; i++)
        guid(G[i]);
    w16(at);
    for (int i = 0; i < 4; i++)
        memcpy(g_b + g_n, P[i], strlen(P[i]) + 1), g_n += strlen(P[i]) + 1;
    w16(4);
    for (int i = 0; i < 4; i++)
        w8(1 + i), w8(0), w8(0);
    w16(5), fill(255, 3);
    for (int i = 0; i < 4; i++)
        fill(0, 3);
    end(), end();
    save("resources/Master Bank.strings.bank", g_n);
}

/* the banks of tests/tools/test_sound_map.py test_levels and test_music_tracks (a number is
   used in one bank only, as in the game's) */
static size_t sfx(void)
{
    g_n = 0;
    list("FEV "), list("PROJ");
    list("EVTS"), event(10, 20, 62, 61), event(11, 21, 62, 64), end();
    list("TLNS");
    list("TMLN"), begin("TLNB"), guid(20), w8(5), guid(30), guid(32), end(), end();
    list("TMLN"), leaf("TLNB", 21, 31), end();
    end();
    list("WAIS"), wave_inst(30, 40, -2, 0, 60), wave_inst(33, 41, -3, 0, 0), end();
    list("MUIS"), list("MUIT"), begin("MUIB"), guid(32), end(), begin("PLST"), fill(2, 4), guid(33), end(), inst(0, 0, 60), end(), end();
    list("EVIS"), list("EVIT"), leaf("EVIB", 31, 10), inst(-4, 0, 64), end(), end();
    list("IBSS"), bus("IBUS", "IBSB", 62, 63, 0, 0), end();
    list("GBSS"), bus("GBUS", "GBSB", 60, 61, -6, 70), bus("GBUS", "GBSB", 63, 0, -0.5f, 0), end();
    list("MBSS"), bus("MBUS", "MBSB", 61, 0, -1, 0), bus("MBUS", "MBSB", 64, 0, 0, 0), end();
    list("WAVS"), wave(40, 2), wave(41, 1), end();
    end();
    sounds(3);
    end();
    save("resources/sfx.bank", g_n);
    return g_n;
}

static void curve(int g, float at0, float at1)
{
    begin("CURV"), guid(g), guid(0), w16(5), w16(16), wf(0), wf(at0), w32(0), w32(0), wf(1), wf(at1), w32(0), w32(0), end();
}
static void control(int g, int target, int curve_g) { begin("CTRL"), guid(g), guid(target), guid(curve_g), w32(0), end(); }

static void music(void)
{
    g_n = 0;
    list("FEV "), list("PROJ");
    list("EVTS"), event(13, 120, 0, 0), end();
    list("TLNS"), list("TMLN"), begin("TLNB"), guid(120), guid(0);
    w16(7), w16(24), box(130, 0, 1), box(131, 1, 10), box(132, 1, 10); /* an intro, two layers */
    w16(1), w16(1), w16(3), w16(24), box(80, 1, 0); /* no other boxes; no list; a marker */
    end(), end(), end();
    list("TRNS"), begin("TRNB"), guid(80), guid(80), w32(0), w32(9 * 48000), end(), end();
    list("WAIS"), wave_inst(130, 140, 0, 1, 0), wave_inst(131, 141, 0, 0, 160), wave_inst(132, 142, -6, 0, 161), end();
    list("CTRS"), control(90, 160, 91), control(92, 161, 93), curve(91, 0, -42), curve(93, -42, 0), end();
    list("GBSS"), bus("GBUS", "GBSB", 160, 0, 0, 0), bus("GBUS", "GBSB", 161, 0, 0, 0), end();
    list("WAVS"), wave(140, 0), wave(141, 1), wave(142, 2), end();
    end();
    sounds(4);
    end();
    save("resources/music.bank", g_n);
}

static int make(InSoundReport *rep)
{
    InSound job = { g_dir, path("out"), "# made up\n* -3.0\n/b/again 1.5 # louder\n", NULL, NULL };
    return in_sound_make(&job, rep);
}

static uint32_t r32(const unsigned char *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static int near_level(uint32_t v, double db) { return fabs((double)v - 4096 * pow(10, db / 20)) <= 0.51; }

TEST(pack_and_music)
{
    InSoundReport rep;
    names(), sfx(), music();
    CHECK_EQ(make(&rep), 0);
    CHECK_STR(rep.error, "");
    CHECK_EQ(rep.sounds, 2);
    CHECK_EQ(rep.events, 2);
    size_t n;
    unsigned char *d = load("out/sfx.pak", &n);
    CHECK(memcmp(d, "GCSF", 4) == 0);
    uint32_t ev = r32(d + 16), li = r32(d + 20), na = r32(d + 24);
    if (n > 200 && ev < n && li < n && na < n) {
        CHECK_STR((char *)d + na + r32(d + ev), "/a/hit");
        CHECK_STR((char *)d + na + r32(d + ev + 12), "/b/again");
        /* the levels of test_sound_map.py, -3 dB and +1.5 dB on them; the list goes by the sound's number */
        CHECK_EQ(r32(d + ev + 8), 2u);
        CHECK(near_level(r32(d + li) >> 16, -10.5 - 3));
        CHECK(near_level(r32(d + li + 4) >> 16, -9.5 - 3));
        CHECK(near_level(r32(d + li + 8) >> 16, -14.5 + 1.5));
        CHECK(near_level(r32(d + li + 12) >> 16, -13.5 + 1.5));
        for (int k = 0; k < 2; k++) {
            const unsigned char *s = d + r32(d + 32 + 8 * k);
            CHECK(memcmp(s, "GCPM", 4) == 0);
            CHECK_EQ(r32(s + 4), 24000u);
            CHECK(r32(d + 36 + 8 * k) > 8);
        }
    }
    CHECK(near_level(r32(d + 28), 0)); /* the music's first sound */
    free(d);
    d = load("out/music/index.txt", &n);
    CHECK_STR((char *)d, "/m/song 002.ogg 001.ogg 4096 8000 0 0\n/m/song@1 003.ogg 001.ogg 2053 8000 0 0\n");
    free(d);
    CHECK_EQ(rep.files, 3);
    CHECK_EQ(access(path("out/music/003.ogg"), F_OK), 0);
    CHECK(access(path("out/music/004.ogg"), F_OK) != 0); /* no event plays it */
    CHECK_EQ(access(path("out/music.ogg"), F_OK), 0);
    CHECK(access(path("out/sfx.pak.part"), F_OK) != 0);
}

TEST(faults)
{
    InSoundReport rep;
    remove(path("resources/music.bank"));
    CHECK_EQ(make(&rep), -1);
    CHECK_STR(rep.error, "The file resources/music.bank is missing");
    music();
    size_t n = sfx();
    static unsigned char whole[65536];
    memcpy(whole, g_b, n);
    int good = 0;
    for (size_t k = 0; k < n; k += k < 3000 ? 7 : 61) { /* a wrong byte anywhere: no crash; made or refused */
        memcpy(g_b, whole, n);
        g_b[k] ^= (unsigned char)(k % 3 ? 0xFF : 0x10);
        save("resources/sfx.bank", n);
        int rc = make(&rep);
        CHECK(rc == 0 || rep.error[0]);
        good += rc == 0;
    }
    CHECK(good > 0);
    memcpy(g_b, whole, n);
    for (size_t k = 0; k < n; k += 97) { /* cut short */
        save("resources/sfx.bank", k);
        int rc = make(&rep);
        CHECK(rc == 0 || rep.error[0]);
    }
    names();
    memcpy(whole, g_b, g_n);
    for (size_t k = 0; k < g_n; k += 3) {
        memcpy(g_b, whole, g_n);
        g_b[k] ^= 0xFF;
        save("resources/Master Bank.strings.bank", g_n);
        int rc = make(&rep);
        CHECK(rc == 0 || rep.error[0]);
    }
}

static double after_halving(double hz)
{
    static short s[9600];
    for (int i = 0; i < 9600; i++)
        s[i] = (short)lrint(10000 * sin(2 * 3.14159265358979 * hz * i / 48000));
    CHECK_EQ(in_sound_halve(s, 9600), 4800);
    double sum = 0;
    for (int i = 100; i < 4700; i++)
        sum += (double)s[i] * s[i];
    return sqrt(2 * sum / 4600) / 10000;
}

TEST(half_the_rate)
{
    CHECK(fabs(after_halving(440) - 1) < 0.01);
    CHECK(fabs(after_halving(9000) - 1) < 0.02);
    CHECK(after_halving(15000) < 0.02); /* it would come back as 9000 */
    CHECK(after_halving(20000) < 0.02);
    short one[1] = { 1000 };
    CHECK_EQ(in_sound_halve(one, 1), 1);
    CHECK_EQ(in_sound_halve(one, 0), 0);
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    g_dir = argv[1];
    mkdir(g_dir, 0777), mkdir(path("resources"), 0777), mkdir(path("out"), 0777);
    RUN(pack_and_music);
    RUN(faults);
    RUN(half_the_rate);
    return test_report();
}
