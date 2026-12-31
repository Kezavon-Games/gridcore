/* The letters of the game's other languages (lang/NAME.glf, present/pr_lang.h) from the
 * player's own files: the same files as tools/convert/langfont.py makes. */
#ifndef IN_LANG_H
#define IN_LANG_H

typedef struct {
    const char *game; /* the game's folder (resources/resource.dat, scripts/localization) */
    const char *out;  /* gets lang/ */
    const char *own;  /* UTF-8 text with every letter of our own words (present/pr_words.c) */
    void (*progress)(void *ctx, int done, int all); /* files; may be NULL */
    void *ctx;
} InLang;

typedef struct {
    int files, letters;
    double bytes;
    char error[160];
} InLangReport;

/* only: one of latin ru zhs zht ja ko th ar, or NULL for all. 0, or -1 with a sentence in
 * rep->error. A file is written under another name first (.part). */
int in_lang_make(const InLang *job, const char *only, InLangReport *rep);

#endif
