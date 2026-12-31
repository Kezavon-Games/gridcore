/* The sounds in FMOD's .bank files (FSB5, Vorbis) as ordinary Ogg Vorbis, without decoding:
 * the packets as they are, with the headers and the Ogg pages that the bank leaves out.
 * No other library, no temporary files; one sound at a time. */
#ifndef IN_FSB_H
#define IN_FSB_H

#include <stdint.h>
#include <stdio.h>

typedef struct {
    int64_t at;        /* the packets in the file */
    uint32_t size;
    uint32_t setup;    /* the CRC-32 of its setup header */
    uint32_t frames;   /* sample frames */
    int rate, channels;
} InFsbSound;

typedef struct {
    FILE *f;
    InFsbSound *sound;
    int count;
} InFsb;

/* 0, or a negative number: no file (-1), no bank of the known kind (-2), no memory (-3) */
int in_fsb_open(InFsb *b, const char *path);
void in_fsb_close(InFsb *b);

/* Sound k (0-based) as an Ogg file in memory: *out is the caller's (free). 0 or negative */
int in_fsb_ogg(InFsb *b, int k, unsigned char **out, size_t *size);

enum { IN_SETUP1 = 3547, IN_SETUP2 = 3683 };
extern const unsigned char in_vorbis_setup1[IN_SETUP1], in_vorbis_setup2[IN_SETUP2];

#endif
