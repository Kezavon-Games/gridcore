/* gridcore present: the timeline's end screens and the pilots' news boxes,
 * from the game's pictures and clips of 2026-12-20 to 2026-12-22
 *: Timeline Lost / Saved, Victory and the
 * credits, DECEASED / PROMOTED / REVIVED. No text in here: the caller gives
 * the install's words. */
#ifndef PR_STORY_H
#define PR_STORY_H

#include "gd_pack.h"
#include "pr_board.h"
#include "pr_font.h"

/* the menus' fonts; each must be loaded */
typedef struct {
    const PrFont *title; /* the large pixel font */
    const PrFont *mid;   /* the medium pixel font */
    const PrFont *text;  /* the reading font */
    const PrFont *small; /* the hints */
} PrStoryFonts;

#define PR_STORY_PILOTS 16

typedef struct {
    int image;          /* the portrait, pack image + 1; 0 none */
    char name[192];
    char special[192], special_text[780];
    char skill[2][144];  /* "" none earned */
} PrStoryPilot;

/* a pilot's box (the game's LB Info): the name, Special and its text, Skills;
   its height; fb NULL: only measured */
int pr_story_pilot_box(const PrStoryPilot *p, const char *special, const char *skills, const PrFont *text, const PrFont *mid, int x, int y,
                       PrFrame *fb);

typedef struct {
    const GdPack *pack;
    const uint16_t *back;      /* 640 x 480: the screen behind */
    int keep_back;             /* 1: the screen behind does not get darker (the stars) */
    char title[144];
    char ask[480], none[288], hint[288];
    char civ[192], time[144], islands[144];
    char lbl_special[72], lbl_skills[72];
    int n, sel, info;
    PrStoryPilot p[PR_STORY_PILOTS];
} PrStoryEnd;

/* the panel's slide: 250 ms, linear (three clips, 24 pictures a second) */
#define PR_STORY_SLIDE_MS 250
/* progress: 0 to 256 */
void pr_story_end_draw(const PrStoryEnd *e, const PrStoryFonts *f, int progress, PrFrame *fb);

/* one line of the victory page and the credits */
enum { PR_STORY_LABEL, PR_STORY_NAME, PR_STORY_TITLE, PR_STORY_SMALL };
typedef struct {
    int y;            /* the line's middle at scroll 0 */
    int kind;
    char text[360];
} PrStoryLine;
/* the credits' speed: 48 of the game's 720 rows a second (8 picture pairs,
   9.6 to 10.3 s apart: 47.7 to 48.0) */
#define PR_STORY_SCROLL_PX 32
/* hint_corner 0: the hint in the middle of the page (Victory), 1: at the
   lower right (the credits) */
void pr_story_credits_draw(const GdPack *pack, int stars, const PrStoryLine *l, int n, int scroll, const PrStoryFonts *f,
                           const char *hint, int hint_y, int hint_corner, PrFrame *fb);

/* a pilot's news over the (already darker) screen */
typedef struct {
    int good;            /* 1: green title (PROMOTED), 0: red (DECEASED) */
    char title[96];
    int image;           /* the portrait, pack image + 1 */
    char text[780];
    char sub[144], skill[144]; /* PROMOTED: "New Skill Unlocked:" and the skill */
    char hint[144];
} PrStoryNews;
void pr_story_news_draw(const GdPack *pack, const PrStoryNews *w, const PrStoryFonts *f, PrFrame *fb);

/* the head office over the (already darker) map: the office's picture and
   the CEO's portrait, pack image + 1; back: B's word, "" none */
void pr_story_office_draw(const GdPack *pack, int office, int ceo, const char *title, const char *line, const char *cont, const char *back,
                          const PrStoryFonts *f, PrFrame *fb);

/* the words centred on cx, wrapped at w pixels, the first line's middle at y;
   lh the line height. Returns the number of lines */
int pr_story_wrap(PrFrame *fb, const PrFont *f, int cx, int y, int w, int lh, const char *text, uint16_t color);

#endif
