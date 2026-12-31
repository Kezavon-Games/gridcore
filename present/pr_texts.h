/* The texts of the game's localization files (scripts/localization) in one
 * language: an index over the texts of one column, not the files (6 MB with all
 * columns; the index: about 1 MB). The caller reads the files. */
#ifndef PR_TEXTS_H
#define PR_TEXTS_H

#include <stddef.h>

/* Adds the texts of a file: COLUMN is its header's name for the language
   ("English"; NULL: the second column). A key that is there already keeps its
   text (the first file and the first line win). The count of new texts, -1:
   the file has no such column or no memory. "\\n" stays as written. */
int pr_texts_add(const char *csv, size_t len, const char *column);
const char *pr_texts_get(const char *key); /* NULL: none */
void pr_texts_clear(void);
size_t pr_texts_bytes(void); /* the memory in use */

#endif
