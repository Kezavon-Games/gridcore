#define _DEFAULT_SOURCE /* getrusage */
/* gridcore_lang_make GAME_DIR OUT_DIR OWN_TEXT [NAME]: in_lang.h on the command line
 * (OWN_TEXT: present/pr_words.c) */
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>

#include "in_lang.h"

int main(int argc, char **argv)
{
    if (argc != 4 && argc != 5) {
        fprintf(stderr, "usage: gridcore_lang_make GAME_DIR OUT_DIR OWN_TEXT [latin|ru|zhs|zht|ja|ko|th|ar]\n");
        return 2;
    }
    static char own[1 << 20];
    FILE *f = fopen(argv[3], "rb");
    if (!f) {
        fprintf(stderr, "no file %s\n", argv[3]);
        return 1;
    }
    own[fread(own, 1, sizeof own - 1, f)] = 0;
    fclose(f);
    InLangReport rep;
    int rc = in_lang_make(&(InLang){ argv[1], argv[2], own, NULL, NULL }, argc == 5 ? argv[4] : NULL, &rep);
    printf("%s: %d files, %d letters, %.1f MB\n", rc ? rep.error : "ok", rep.files, rep.letters, rep.bytes / 1e6);
    struct rusage u;
    if (getrusage(RUSAGE_SELF, &u) == 0)
        printf("processor %.1f + %.1f s; memory %.1f MB\n", (double)u.ru_utime.tv_sec + (double)u.ru_utime.tv_usec / 1e6,
               (double)u.ru_stime.tv_sec + (double)u.ru_stime.tv_usec / 1e6, (double)u.ru_maxrss / 1024);
    return rc ? 1 : 0;
}
