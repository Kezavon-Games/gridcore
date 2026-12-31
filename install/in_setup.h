/* The first start: everything that the port needs from the player's own copy of the game, in
 * steps. A step that is done is written down (OUT/setup.txt), so after a power-off the next
 * start goes on where the last one stopped. */
#ifndef IN_SETUP_H
#define IN_SETUP_H

#include <stddef.h>

enum { IN_STEP_SCRIPTS, IN_STEP_PICTURES, IN_STEP_SOUNDS, IN_STEP_LETTERS, IN_STEP_PREVIEWS, IN_STEP_LANGUAGE, IN_STEPS };

typedef struct {
    const char *game;  /* the game's folder (in_setup_find) */
    const char *out;   /* the port's folder pack/ */
    const char *share; /* our own files: engine_api.txt, sound_measured.txt, own_words.txt */
    const char *viewer; /* the program that makes the weapons' previews (main_viewer.c --tip-list); NULL: none are made */
    const char *language; /* the player's language, by its name in the game's text files: the previews with words once more
                             in it; NULL or "English": not necessary */
    void (*progress)(void *ctx, int step, int permille); /* of the whole; may be NULL */
    void *ctx;
} InSetup;

/* The game's folder inside DIR (it, or up to four folders deep: a zip or a Mac copy has
 * folders around it). 0; -1: no folder has the game's scripts or its picture file */
int in_setup_find(const char *dir, char *out, size_t cap);

/* The files that the game's folder lacks, one name a line; the number */
int in_setup_missing(const char *game, char *out, size_t cap);

/* 0: all is there. Else a sentence for the page in error */
int in_setup_run(const InSetup *job, char *error, size_t cap);

/* 1: OUT has all that in_setup_run makes */
int in_setup_done(const InSetup *job);

/* Before the program ends inside progress: stops the viewer that makes the previews */
void in_setup_stop(void);

#endif
