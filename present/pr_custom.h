/* gridcore presentation: the page "Customize" (a mech's name and colours).
 *
 * The game's page with a controller, opened from the mech upgrades: the title
 * with the mech, the name with a caret, a row of the squads' colours, a
 * keyboard (recorded 2026-12-24, docs/research/customize.md). The words and
 * the button pictures come from the caller; the keyboard's plan and moves are
 * here, without input or time, for the tests. */
#ifndef PR_CUSTOM_H
#define PR_CUSTOM_H

#include "pr_board.h"
#include "pr_font.h"

#define PR_CUSTOM_MAX 14 /* a name's characters: the game shows (Max Length) */

enum { PR_KEY_CHAR, PR_KEY_SHIFT, PR_KEY_ALT, PR_KEY_SPACE, PR_KEY_ACCEPT, PR_KEY_DEL };

/* The key at row 0 to 4, column 0 to 9 (a wide key has the same answer over
   all its places). */
int pr_custom_key(int row, int col);

/* The character of a PR_KEY_CHAR place in UTF-8. HELD: A stays pressed, the
   letter with its accent; "" when it has none. */
const char *pr_custom_char(int row, int col, int shift, int alt, int held);

/* Move the cursor one key: dx, dy one of (-1 0), (1 0), (0 -1), (0 1). The
   ends of a row are joined; the top and the bottom are not. */
void pr_custom_move(int *row, int *col, int dx, int dy);

/* The characters of a UTF-8 text; and the text without its last one. */
int pr_custom_length(const char *text);
void pr_custom_back(char *text);

typedef struct {
    const GdPack *pack;
    const uint16_t *back;      /* the picture behind (640 x 480), as it is */
    const PrFont *title, *name, *key, *bold, *text, *accent;
    char words[8][72];         /* by PR_KEY_*: Shift, Alt, Space, Accept, Del; [6] the title, [7] (Max Length) */
    const char *button[8];     /* by PR_KEY_*: the button of each word (pr_glyph.h) */
    char name_text[PR_CUSTOM_MAX * 4 + 1];
    char tip[2][480];          /* the box for a locked colour: its title and text */
    char hint[288];
    int mech;                  /* the mech's picture (pack image + 1) */
    int colors, color;         /* the boxes, and the one in the frame; colors 0: no row (an older pack) */
    unsigned open;             /* a bit for each colour that can be used */
    int row, col, shift, alt, caret;
} PrCustom;

void pr_custom_draw(const PrCustom *c, PrFrame *fb);

/* The part of the picture with the name, for the caret. */
extern const PrRect pr_custom_name_rect;

#endif
