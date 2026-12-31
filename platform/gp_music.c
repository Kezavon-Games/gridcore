/* gridcore platform: music streaming with stb_vorbis. See gp_music.h. */
#include "gp_music.h"

#include <math.h>
#include <string.h>

#include "gp_sfx.h" /* gp_audio_lock */

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

typedef struct {
    stb_vorbis *v[2]; /* the file and, for an intro or a ringing loop end, a second reader */
    int cur;          /* the one that plays */
    int intro;        /* v[cur] is the intro: v[!cur] follows */
    int tail;         /* v[!cur] still rings out */
    int once, plain;  /* plain: gp_music_open's (its level is g_level) */
    int ended;
    int level, rate, channels;
    int64_t pos, loop, delay; /* frames; loop 0: at the file's end. Not long: 32 bits on the Miyoo (107 s x 32000 is more) */
    float gain, step;      /* the fade: gain changes by the factor (out) or the sum (in) step a block */
    int fading;            /* 1 out, 2 in */
} Track;

enum { TRACKS = 3, BLOCK = 64 };
static Track g_t[TRACKS]; /* 0: the current one; the others fade out */
static volatile int g_volume = 1000, g_level = 4096;

static void track_close(Track *t)
{
    for (int k = 0; k < 2; k++)
        if (t->v[k])
            stb_vorbis_close(t->v[k]);
    memset(t, 0, sizeof *t);
}

static stb_vorbis *open_file(const char *path, int *rate, int *channels)
{
    int err = 0;
    stb_vorbis *v = stb_vorbis_open_filename(path, &err, NULL);
    if (v) {
        stb_vorbis_info info = stb_vorbis_get_info(v);
        *rate = (int)info.sample_rate;
        *channels = info.channels;
    }
    return v;
}

/* frames of v added to mix; fewer than n at the file's end */
static int add(stb_vorbis *v, int32_t *mix, int n)
{
    int16_t b[BLOCK * 2];
    int done = 0;
    while (done < n) {
        int got = stb_vorbis_get_samples_short_interleaved(v, 2, b, (n - done) * 2);
        if (got <= 0)
            break;
        for (int i = 0; mix && i < got * 2; i++)
            mix[done * 2 + i] += b[i];
        done += got;
    }
    return done;
}

/* n (at most BLOCK) frames of the track at its recorded level, added to mix (NULL: passed over) */
static void render(Track *t, int32_t *mix, int n)
{
    int done = 0, empty = 0;
    if (t->delay > 0) {
        done = t->delay < n ? (int)t->delay : n;
        t->delay -= done;
    }
    if (t->tail && done < n && add(t->v[!t->cur], mix ? mix + done * 2 : NULL, n - done) < n - done) {
        t->tail = 0;
        stb_vorbis_seek_start(t->v[!t->cur]); /* ready for the next time round */
    }
    while (done < n && !t->ended) {
        int want = n - done;
        if (t->loop && !t->intro && t->loop - t->pos < want)
            want = (int)(t->loop - t->pos);
        int got = want > 0 ? add(t->v[t->cur], mix ? mix + done * 2 : NULL, want) : 0;
        done += got;
        t->pos += got;
        empty = got > 0 ? 0 : empty + 1;
        if (empty > 2) { /* an empty file: silence */
            t->ended = 1;
        } else if (t->intro && got < want) {
            t->intro = 0;
            t->cur = !t->cur;
            t->pos = 0;
        } else if (t->loop && !t->intro && t->pos >= t->loop && t->v[!t->cur] && !t->tail) {
            t->tail = 1; /* the rest of this reader rings out over the other's start */
            t->cur = !t->cur;
            t->pos = 0;
        } else if (got < want || (t->loop && !t->intro && t->pos >= t->loop)) {
            if (t->once) {
                t->ended = 1;
            } else {
                stb_vorbis_seek_start(t->v[t->cur]);
                t->pos = 0;
            }
        }
    }
}

static int active(const Track *t)
{
    return t->v[0] && !t->ended;
}

int gp_music_play(const GpTrack *t, int join, int rate)
{
    Track n, drop;
    memset(&n, 0, sizeof n);
    memset(&drop, 0, sizeof drop);
    if (t) {
        int r2 = rate, c2;
        n.v[0] = open_file(t->file, &n.rate, &n.channels);
        if (!n.v[0])
            return -1;
        n.loop = (int64_t)t->loop_ms * rate / 1000;
        if (n.loop >= (int64_t)stb_vorbis_stream_length_in_samples(n.v[0]))
            n.loop = 0;
        if (t->intro[0] || n.loop) {
            n.v[1] = open_file(t->intro[0] ? t->intro : t->file, &r2, &c2);
            n.intro = n.cur = t->intro[0] != 0;
            if (n.intro)
                n.loop = 0; /* one second reader: after an intro the file plays to its end */
        }
        if (n.rate != rate || r2 != rate || ((t->intro[0] || n.loop) && !n.v[1])) {
            track_close(&n);
            return -1;
        }
        n.level = t->level;
        n.once = t->once;
        n.delay = (int64_t)t->delay_ms * rate / 1000;
        n.gain = 1.0f;
    }
    /* join: go to the other's place with no lock (it reads the file), then
       pass over what has played since */
    gp_audio_lock(1);
    Track *p = &g_t[0];
    join = join && t && active(p) && p->rate == rate;
    int intro = p->intro;
    int64_t pos = p->pos;
    gp_audio_lock(0);
    if (join) {
        if (n.intro && !intro)
            n.intro = n.cur = 0;
        if (pos > 0)
            stb_vorbis_seek(n.v[n.cur], (unsigned)pos);
        n.pos = pos;
        n.gain = 0.0f;
        n.fading = 2;
        n.step = 1000.0f * BLOCK / ((float)GP_MUSIC_JOIN_MS * (float)rate);
    }
    gp_audio_lock(1);
    if (join) {
        n.delay = p->delay;
        for (int64_t d = p->pos - pos; p->intro == intro && d > 0; d -= BLOCK)
            render(&n, NULL, d < BLOCK ? (int)d : BLOCK);
    }
    int slot = 0;
    if (active(p)) { /* it fades out in a free place, or in the most quiet one's */
        slot = 1;
        for (int k = 1; k < TRACKS; k++)
            if (!active(&g_t[k])) {
                slot = k;
                break;
            } else if (g_t[k].gain < g_t[slot].gain)
                slot = k;
        drop = g_t[slot];
        g_t[slot] = *p;
        g_t[slot].fading = 1;
        g_t[slot].step = powf(10.0f, -80.0f / 20.0f * 1000.0f * BLOCK / ((float)GP_MUSIC_FADE_MS * (float)p->rate));
    } else
        drop = *p;
    *p = n;
    gp_audio_lock(0);
    track_close(&drop); /* never in the audio thread */
    return 0;
}

int gp_music_open(const char *path)
{
    gp_music_close();
    Track n;
    memset(&n, 0, sizeof n);
    n.v[0] = open_file(path, &n.rate, &n.channels);
    if (!n.v[0])
        return -1;
    n.plain = 1;
    n.gain = 1.0f;
    gp_audio_lock(1);
    g_t[0] = n;
    gp_audio_lock(0);
    return 0;
}

int gp_music_file_rate(const char *path)
{
    int rate = 0, channels = 0;
    stb_vorbis *v = open_file(path, &rate, &channels);
    if (v)
        stb_vorbis_close(v);
    return rate;
}

int gp_music_rate(void) { return g_t[0].v[0] ? g_t[0].rate : 0; }
int gp_music_channels(void) { return g_t[0].v[0] ? g_t[0].channels : 0; }

int gp_music_playing(void)
{
    int n = 0;
    gp_audio_lock(1);
    for (int k = 0; k < TRACKS; k++)
        n += active(&g_t[k]);
    gp_audio_lock(0);
    return n;
}

int gp_music_heard(void)
{
    int any = 0;
    for (int k = 0; k < TRACKS; k++)
        any |= active(&g_t[k]) && (g_volume > 0 || g_t[k].once);
    return any;
}

int gp_music_fill(int16_t *out, int frames)
{
    int any = 0;
    memset(out, 0, (size_t)frames * 2 * sizeof *out);
    int volume = g_volume;
    for (int k = 0; k < TRACKS; k++) {
        Track *t = &g_t[k];
        if (volume == 0 && active(t) && !t->once) { /* not heard: the music waits, nothing is decoded */
            if (t->fading == 1)
                t->ended = 1;
            t->fading = 0;
            t->gain = 1.0f;
            continue;
        }
        any |= active(t);
    }
    if (!any)
        return 0;
    for (int at = 0; at < frames; at += BLOCK) {
        int n = frames - at < BLOCK ? frames - at : BLOCK;
        float sum[BLOCK * 2] = { 0 };
        for (int k = 0; k < TRACKS; k++) {
            Track *t = &g_t[k];
            if (!active(t) || (volume == 0 && !t->once))
                continue;
            int32_t b[BLOCK * 2] = { 0 };
            render(t, b, n);
            float from = t->gain, to = from;
            if (t->fading == 1) {
                to = from * t->step;
                if (to < 0.0002f) /* -74 dB: gone (its files close at the next change) */
                    t->ended = 1;
            } else if (t->fading == 2) {
                to = from + t->step;
                if (to >= 1.0f) {
                    to = 1.0f;
                    t->fading = 0;
                }
            }
            t->gain = to;
            float level = (float)(t->plain ? g_level : t->level) / 4096.0f * (float)volume / 1000.0f;
            if (from == to) { /* no fade: one level */
                float g = level * to;
                for (int i = 0; i < n * 2; i++)
                    sum[i] += (float)b[i] * g;
            } else for (int i = 0; i < n; i++) {
                float g = level * (from + (to - from) * (float)(i + 1) / (float)n);
                sum[2 * i] += (float)b[2 * i] * g;
                sum[2 * i + 1] += (float)b[2 * i + 1] * g;
            }
        }
        for (int i = 0; i < n * 2; i++) {
            float s = sum[i];
            s = s > 32767.0f ? 32767.0f : s < -32768.0f ? -32768.0f : s;
            out[at * 2 + i] = (int16_t)((int)(s + 32768.5f) - 32768); /* to the nearest */
        }
    }
    return frames;
}

void gp_music_set_volume(int v)
{
    g_volume = v < 0 ? 0 : v > 1000 ? 1000 : v;
}

void gp_music_set_level(int level)
{
    g_level = level < 0 ? 0 : level > 65535 ? 65535 : level;
}

void gp_music_close(void)
{
    Track old[TRACKS];
    gp_audio_lock(1);
    memcpy(old, g_t, sizeof old);
    memset(g_t, 0, sizeof g_t);
    gp_audio_lock(0);
    for (int k = 0; k < TRACKS; k++)
        track_close(&old[k]);
}
