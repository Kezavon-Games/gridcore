/* The sound pack (sfx.pak, platform/gp_sfx.h) and the music folder (index.txt and the
 * tracks) from the player's own banks: the events, the game's own levels and the music's
 * loops as tools/convert/sound_map.py reads them (tools/convert/check_sounds.py compares).
 * The sounds themselves are made without an encoder: an effect is decoded once, mixed to one
 * channel and halved to 24000 a second (then nothing is decoded while the game runs); a music
 * track is the bank's own packets (in_fsb.h). */
#ifndef IN_SOUND_H
#define IN_SOUND_H

typedef struct {
    const char *game;     /* the game's folder */
    const char *out;      /* gets sfx.pak, music.ogg and music/ */
    const char *measured; /* the text of tools/convert/sound_measured.txt, or NULL */
    void (*progress)(void *ctx, int done, int all); /* sounds and tracks; may be NULL */
    void *ctx;
} InSound;

typedef struct {
    int sounds, events, tracks, files; /* of the pack; of the music folder */
    double bytes;
    char error[160];
} InSoundReport;

/* 0, or -1 with a sentence in rep->error. A file is written under another name first
   (.part), so that a file with its own name is always whole. */
int in_sound_make(const InSound *job, InSoundReport *rep);

/* n samples to half their rate, in place (a low pass first); the new number */
int in_sound_halve(short *s, int n);

#endif
