/* The game's resources/resource.dat: a count, that many offsets, and at each offset the
 * data's size, the name's length, the name and the data. */
#ifndef IN_RES_H
#define IN_RES_H

#include <stdint.h>
#include <stdio.h>

typedef struct {
    const char *name; /* "img/units/player/x.png" */
    int64_t at;
    uint32_t size;
} InResEntry;

typedef struct {
    FILE *f;
    InResEntry *e; /* sorted by name (bytes) */
    int count;
    char *names;
} InRes;

/* 0; -1 no file, -2 not such a file or cut short, -3 no memory */
int in_res_open(InRes *r, const char *path);
void in_res_close(InRes *r);
int in_res_find(const InRes *r, const char *name);  /* index or -1 */
int in_res_first(const InRes *r, const char *name); /* the first entry not before name */
unsigned char *in_res_read(const InRes *r, int k);  /* the caller frees; NULL: a fault */

/* A picture as RGBA, 4 bytes a pixel (the caller frees); NULL: no PNG that we know */
unsigned char *in_res_image(const InRes *r, int k, int *w, int *h);

#endif
