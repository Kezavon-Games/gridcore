/* gridcore platform: sound effects from the sound pack. See gp_sfx.h. */
#include "gp_sfx.h"

#include <stdlib.h>
#include <string.h>

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

typedef struct {
    int16_t *pcm; /* decoded, mono (a stereo file is mixed down), NULL: not in the cache */
    int frames, rate;
    uint32_t used; /* g_clock when last started (LRU) */
    int users;     /* voices playing it */
} Cached;

typedef struct {
    int sound; /* -1: free */
    const int16_t *pcm;
    int frames, rate, gain; /* gain x 4096 */
    uint64_t pos;           /* 48.16 frames (32 bits held 65535 frames, 3 s: longer sounds never ended) */
    uint32_t started;
} Voice;

static const uint8_t *g_pack;
static size_t g_size;
static int g_nsounds, g_nevents, g_music_level = 4096;
static const uint8_t *g_sounds, *g_events, *g_lists, *g_names;
static Cached *g_cache;
static size_t g_cache_bytes;
static uint32_t g_clock;
static int g_decodes;
static Voice g_voice[GP_SFX_VOICES];
static int g_volume = 1000;

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

int gp_sfx_open(const uint8_t *pack, size_t size)
{
    gp_sfx_close();
    if (!pack || size < 32 || memcmp(pack, "GCSF", 4) != 0 || rd32(pack + 4) != 2)
        return -1;
    uint32_t ns = rd32(pack + 8), ne = rd32(pack + 12), eo = rd32(pack + 16), lo = rd32(pack + 20), no = rd32(pack + 24);
    if (ns > 65535 || ne > 65535 || 32 + 8ull * ns > size || eo + 12ull * ne > size || lo > size || no > size)
        return -1;
    for (uint32_t i = 0; i < ns; i++) { /* every sound inside the file */
        const uint8_t *s = pack + 32 + 8 * i;
        if ((uint64_t)rd32(s) + rd32(s + 4) > size)
            return -1;
    }
    for (uint32_t i = 0; i < ne; i++) { /* every event's list and name inside the file */
        const uint8_t *e = pack + eo + 12 * i;
        uint64_t l = lo + 4ull * ((uint64_t)rd32(e + 4) + rd16(e + 8));
        if (l > size || no + (uint64_t)rd32(e) >= size)
            return -1;
        for (int k = 0; k < rd16(e + 8); k++)
            if (rd16(pack + lo + 4 * (rd32(e + 4) + (uint32_t)k)) >= ns)
                return -1;
    }
    if (size == 0 || pack[size - 1] != 0) /* the last name ends in the file */
        return -1;
    Cached *cache = calloc(ns ? ns : 1, sizeof *cache);
    if (!cache)
        return -1;
    gp_audio_lock(1); /* the audio thread can run already (the music's) */
    g_cache = cache;
    g_pack = pack;
    g_size = size;
    g_nsounds = (int)ns;
    g_nevents = (int)ne;
    g_sounds = pack + 32;
    g_music_level = (int)(rd32(pack + 28) & 0xFFFF);
    g_events = pack + eo;
    g_lists = pack + lo;
    g_names = pack + no;
    for (int v = 0; v < GP_SFX_VOICES; v++)
        g_voice[v].sound = -1;
    gp_audio_lock(0);
    return 0;
}

void gp_sfx_close(void)
{
    gp_audio_lock(1);
    for (int v = 0; v < GP_SFX_VOICES; v++)
        g_voice[v].sound = -1;
    gp_audio_lock(0);
    if (g_cache)
        for (int i = 0; i < g_nsounds; i++)
            free(g_cache[i].pcm);
    free(g_cache);
    g_cache = NULL;
    g_cache_bytes = 0;
    g_pack = NULL;
    g_nsounds = g_nevents = 0;
    g_music_level = 4096;
}

int gp_sfx_find(const char *name)
{
    int lo = 0, hi = g_nevents - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int c = strcmp((const char *)g_names + rd32(g_events + 12 * mid), name);
        if (c == 0)
            return mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

/* make room for need bytes: the least recently used sounds no voice plays
   leave the cache (the caller holds the audio lock) */
static void evict(size_t need)
{
    while (g_cache_bytes + need > GP_SFX_CACHE_BYTES) {
        int best = -1;
        for (int i = 0; i < g_nsounds; i++)
            if (g_cache[i].pcm && g_cache[i].users == 0 && (best < 0 || g_cache[i].used < g_cache[best].used))
                best = i;
        if (best < 0)
            return; /* all in use: over budget for now */
        g_cache_bytes -= (size_t)g_cache[best].frames * 2;
        free(g_cache[best].pcm);
        g_cache[best].pcm = NULL;
    }
}

/* decode sound s into the cache (outside the lock: the audio thread does not
   read a sound that no voice plays) */
static int decode(int s)
{
    const uint8_t *e = g_sounds + 8 * s, *d = g_pack + rd32(e);
    int ch = 0, rate = 0, n = 0;
    uint32_t size = rd32(e + 4);
    short *out = NULL;
    if (size > 9 && memcmp(d, "GCPM", 4) == 0) { /* the first start on the device decoded it already (install/in_sound.c) */
        n = (int)((size - 8) / 2), ch = 1, rate = (int)rd32(d + 4);
        out = malloc((size_t)n * sizeof *out);
        if (out)
            memcpy(out, d + 8, (size_t)n * sizeof *out); /* read here, not from the card in the audio thread */
    } else
        n = stb_vorbis_decode_memory(d, (int)size, &ch, &rate, &out);
    if (n <= 0 || !out || ch < 1 || rate <= 0) {
        free(out);
        return -1;
    }
    if (ch > 1) { /* mono: the channels' mean */
        for (int i = 0; i < n; i++) {
            int sum = 0;
            for (int c = 0; c < ch; c++)
                sum += out[i * ch + c];
            out[i] = (short)(sum / ch);
        }
        short *m = realloc(out, (size_t)n * sizeof *out);
        if (m)
            out = m;
    }
    gp_audio_lock(1);
    evict((size_t)n * 2);
    g_cache[s].pcm = out;
    g_cache[s].frames = n;
    g_cache[s].rate = rate;
    g_cache_bytes += (size_t)n * 2;
    gp_audio_lock(0);
    g_decodes++;
    return 0;
}

int gp_sfx_gain(int level, int volume)
{
    return (int)((int64_t)level * GP_SFX_MAKEUP / 4096 * volume / 1000);
}

int gp_sfx_music_level(void) { return g_music_level; }

int gp_sfx_play(int ev, uint32_t pick, int volume)
{
    if (!g_pack || ev < 0 || ev >= g_nevents)
        return -1;
    const uint8_t *e = g_events + 12 * ev;
    int count = rd16(e + 8);
    if (count == 0)
        return -1;
    const uint8_t *l = g_lists + 4 * (rd32(e + 4) + pick % (uint32_t)count);
    int s = rd16(l);
    if (!g_cache[s].pcm && decode(s) != 0)
        return -1;
    if (volume < 0)
        volume = 0;
    if (volume > 1000)
        volume = 1000;
    gp_audio_lock(1);
    int v = -1;
    for (int k = 0; k < GP_SFX_VOICES && v < 0; k++)
        if (g_voice[k].sound < 0)
            v = k;
    if (v < 0) { /* all busy: the oldest makes way */
        v = 0;
        for (int k = 1; k < GP_SFX_VOICES; k++)
            if (g_voice[k].started < g_voice[v].started)
                v = k;
        g_cache[g_voice[v].sound].users--;
    }
    g_clock++;
    g_cache[s].used = g_clock;
    g_cache[s].users++;
    g_voice[v] = (Voice){ s, g_cache[s].pcm, g_cache[s].frames, g_cache[s].rate,
                          gp_sfx_gain(rd16(l + 2), volume * g_volume / 1000), 0, g_clock };
    gp_audio_lock(0);
    return v;
}

int gp_sfx_warm(int ev)
{
    if (!g_pack || ev < 0 || ev >= g_nevents)
        return -1;
    const uint8_t *e = g_events + 12 * ev;
    int bad = 0;
    for (int i = 0; i < rd16(e + 8); i++) {
        int s = rd16(g_lists + 4 * (rd32(e + 4) + (uint32_t)i));
        if (!g_cache[s].pcm && decode(s) != 0)
            bad = 1;
        else
            g_cache[s].used = ++g_clock;
    }
    return bad ? -1 : 0;
}

void gp_sfx_mix(int32_t *out, int frames, int rate)
{
    if (rate <= 0 || !g_cache) /* no pack yet: g_voice is all zero, which is no free voice */
        return;
    for (int v = 0; v < GP_SFX_VOICES; v++) {
        Voice *vo = &g_voice[v];
        if (vo->sound < 0)
            continue;
        uint32_t step = (uint32_t)(((uint64_t)vo->rate << 16) / (uint32_t)rate);
        for (int i = 0; i < frames; i++) {
            uint32_t at = (uint32_t)(vo->pos >> 16);
            if (at + 1 >= (uint32_t)vo->frames) {
                g_cache[vo->sound].users--;
                vo->sound = -1;
                break;
            }
            int f = (int)(vo->pos & 0xFFFF);
            int smp = (vo->pcm[at] * (65536 - f) + vo->pcm[at + 1] * f) >> 16; /* linear between frames */
            smp = (int)((int64_t)smp * vo->gain >> 12);
            out[2 * i] += smp;
            out[2 * i + 1] += smp;
            vo->pos += step;
        }
    }
}

void gp_sfx_set_volume(int v)
{
    g_volume = v < 0 ? 0 : v > 1000 ? 1000 : v;
}

int gp_sfx_events(void) { return g_nevents; }
size_t gp_sfx_cache_bytes(void) { return g_cache_bytes; }
int gp_sfx_decodes(void) { return g_decodes; }

int gp_sfx_playing(void)
{
    int n = 0;
    for (int v = 0; v < GP_SFX_VOICES; v++)
        n += g_voice[v].sound >= 0;
    return n;
}
