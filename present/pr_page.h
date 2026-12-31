/* gridcore presentation: the full pages of the first-time tips (gs_tips.h):
 * Mission Rewards, Final Mission, Weapon Effects, Artillery Mech. The layout
 * is the game's (VM pictures 2026-12-24, docs/research/tips.md), its sizes
 * ours. The caller draws them over the already darker screen. */
#ifndef PR_PAGE_H
#define PR_PAGE_H

#include "../data/gd_pack.h"
#include "pr_board.h"
#include "pr_story.h"

enum { PR_PAGE_REWARDS, PR_PAGE_FINAL, PR_PAGE_WEAPONS, PR_PAGE_ART, PR_PAGE_ASK };
#define PR_PAGE_TEXTS 7
#define PR_PAGE_PIC_KEY 0x0821u /* the pictures' transparent colour */

typedef struct {
    int kind;
    char title[120], cont[72];
    /* REWARDS: the words, cores, power, reputation, the warning, the region's name.
       FINAL: the words, a title and its words, a title and its words.
       WEAPONS: the words, then three titles, each with its words.
       ART: the words, the words under the picture.
       ASK (the question Combat Simulation): the words, then the choices "BUTTON: WORDS" */
    char text[PR_PAGE_TEXTS][720];
    int img[6]; /* pack image + 1. REWARDS: the region, core, power, star, the warning sign.
                   FINAL: the volcano, the warning sign, people */
    const uint16_t *pic[3]; /* WEAPONS: the three columns' pictures; ART: the first */
    int pw, ph, stride; /* a picture's size; the words of a line of its pixels */
} PrPage;

/* the page's panel (for the pictures' redraw: pr_page_pics) */
PrRect pr_page_panel(const PrPage *p);
void pr_page_draw(const GdPack *pack, const PrPage *p, const PrStoryFonts *f, PrFrame *fb);
/* only the pictures again (their next frame); returns the rectangle to present */
PrRect pr_page_pics(const PrPage *p, PrFrame *fb);

#endif
