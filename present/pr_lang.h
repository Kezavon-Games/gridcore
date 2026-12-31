/* gridcore present: the languages of the game (17; its page Select language,
 * VM pictures 2026-12-26, docs/research/languages.md): the glyphs that the
 * fonts of pr_font.h do not have, the line breaks, and the Arabic letters'
 * forms and direction. */
#ifndef PR_LANG_H
#define PR_LANG_H

#include <stddef.h>
#include <stdint.h>

/* the order of the page Select language: its columns from the left, each from the top */
enum { PR_LANG_EN, PR_LANG_ZH, PR_LANG_ZHT, PR_LANG_FR, PR_LANG_DE, PR_LANG_IT, PR_LANG_PL, PR_LANG_PT, PR_LANG_RU, PR_LANG_ES,
       PR_LANG_ESL, PR_LANG_JA, PR_LANG_KO, PR_LANG_SV, PR_LANG_TH, PR_LANG_TR, PR_LANG_AR, PR_LANGS };

typedef struct PrLang {
    const char *id;     /* the game's name of it: the column of its text files */
    const char *folder; /* its own folder of text files; NULL: a column of the common ones */
    const char *glyphs; /* its glyph file (pack/lang/NAME.glf) */
} PrLang;
const PrLang *pr_lang(int lang); /* English for a number out of range */

/* The language in use and its glyph files' bytes (kept by the caller; NULL:
   none): common holds the Latin letters and every language's own name, own the
   letters of LANG. A key's glyphs of own replace the pack's font. */
void pr_lang_set(int lang, const uint8_t *common, size_t common_len, const uint8_t *own, size_t own_len);
int pr_lang_now(void);
int pr_lang_rtl(void); /* the texts go from the right to the left */

typedef struct PrGlyph {
    const uint8_t *bits; /* 4 bits a pixel, rows of (w + 1) / 2 bytes */
    int adv, x, y, w, h; /* y: rows under the baseline of its first row (negative: over it) */
} PrGlyph;
/* The glyph of CODE for the font FONT (a number of pr_lang_font) in the
   language's own file (own) or the common one; 0, -1: none */
int pr_lang_glyph(int font, uint32_t code, int own, PrGlyph *g);
int pr_lang_font(const char *key); /* the number of a font key, -1 */

/* The next character of a UTF-8 text */
uint32_t pr_utf8(const char **text);
/* The first line of TEXT as it is drawn, from the left to the right: the
   Arabic letters in their joined forms, the right-to-left parts turned. TEXT
   itself when it has no Arabic letter, else a buffer of this function. */
const char *pr_lang_visual(const char *text);

/* The bytes to the next place where a line can end, 1 character at least: up to a
   space, a line's end, or between two letters that need no space (Chinese,
   Japanese, Thai) */
size_t pr_lang_word(const char *text);

/* Upper case for the letters of the game's languages, in place (as long or
   shorter; a Turkish i: I) */
void pr_lang_upper(char *text);
/* cut TEXT to fewer than CAP bytes, not inside a character */
void pr_lang_cut(char *text, size_t cap);

/* a person's first name, in place: up to the space or the middle dot (Japanese,
   Chinese), without the quote mark of the Arabic names */
void pr_lang_first(char *name);

#endif
