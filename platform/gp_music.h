/* gridcore platform: music streamed from OGG Vorbis files (G7 step 6c; tracks
 * and changes 2026-12-21).
 *
 * stb_vorbis (allowed dependency) decodes the files piece by piece, so a
 * track is never in memory as a whole (design notes section 9: stream music
 * from the SD card). gp_mix.c calls gp_music_fill in the audio callback; the
 * other functions are for the main thread (they take gp_audio_lock, and no
 * file is opened or closed in the audio thread). Pure C, no SDL.
 */
#ifndef GP_MUSIC_H
#define GP_MUSIC_H

#include <stdint.h>

/* One track, as the game's sound bank plays it (pack/music/index.txt,
   tools/convert/sound_map.py --music-dir) */
typedef struct {
    char file[256];
    char intro[256]; /* played once before file; "" for none */
    int level;       /* x 4096 */
    int loop_ms;     /* after this much of file it starts again, its rest rings out over the start; 0: at its end */
    int delay_ms;    /* silence before the track */
    int once;        /* it does not start again */
} GpTrack;

#define GP_MUSIC_FADE_MS 4000 /* the fade of a track that ends: 80 dB in 4 s (the bank's release) */
#define GP_MUSIC_JOIN_MS 1000 /* the rise of a track that joins the playing one */

/* Play t and fade out what plays now; t NULL: only fade out. join: t starts
   at the place of the track that plays (two layers of one piece). rate: the
   audio device's (the file must have the same). 0, or -1 when a file is not
   readable or has another rate (nothing changes then). */
int gp_music_play(const GpTrack *t, int join, int rate);
/* Open one file at once as looping music (it stops what plays); 0, or -1 when it is
   not a readable OGG Vorbis file. */
int gp_music_open(const char *path);
int gp_music_file_rate(const char *path); /* a file's samples per second, 0 when it is not readable */
int gp_music_rate(void);     /* samples per second, 0 when closed */
int gp_music_channels(void); /* of the file, 0 when closed */
/* tracks that sound now (the current one and those that fade out) */
int gp_music_playing(void);
/* Fill frames stereo frames (interleaved 16-bit: left, right); a mono file
   goes to both sides. Returns the frames written (frames, or 0 when no
   track is open: then out is silence). */
int gp_music_fill(int16_t *out, int frames);
int gp_music_heard(void); /* 1: gp_music_fill gives more than silence now (the audio thread's question: no lock) */
void gp_music_close(void);
/* the music volume, 0 to 1000 (the game's settings.lua scale); 1000 at the start */
void gp_music_set_volume(int v);
/* the level of a file opened by gp_music_open, x 4096 (the game's mix,
   gp_sfx.h); 4096 (as recorded) at the start */
void gp_music_set_level(int level);

#endif
