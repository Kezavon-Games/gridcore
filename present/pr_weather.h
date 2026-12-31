/* The weather over a whole battle: rain, acid rain or snow (an option, off by
 * default: tester 2026-12-24).
 *
 * The drops are drawn over the finished picture just before it goes to the
 * display, and taken away again after it: the board keeps its clean picture
 * and paints nothing more. Only the drops' own small rectangles are sent.
 *
 * Measured in the game's video and in lab cases of 2026-12-24
 *: the drops fall on the board's tiles only,
 * from 96 pixels up (snow 61); how many are in the air at once; the colours.
 * The picture is a function of the time and the seed. */
#ifndef PR_WEATHER_H
#define PR_WEATHER_H

#include "pr_board.h"

enum { PR_WEATHER_NONE = 0, PR_WEATHER_RAIN, PR_WEATHER_ACID, PR_WEATHER_SNOW };

#define PR_WEATHER_SNOW_H 61
#define PR_WEATHER_SNOW_STEP_MS 66 /* the flakes move 1 to 4 pixels in it */
#define PR_WEATHER_DROPS 1000      /* at once: snow has the most, 64 tiles of 9 */
#define PR_WEATHER_PIXELS 8192

typedef struct {
    int kind;     /* PR_WEATHER_* */
    int strength; /* the scripts' number: 3 rain, 4 acid, 5 snow */
    uint32_t seed;
    int step_x, step_y; /* half a tile (28, 21) */
    /* what must stay free: a picture as large as the frame with KEY where
       nothing is (the interface's layer), and one rectangle */
    const uint16_t *cover;
    uint16_t key;
    PrRect hole;
    /* the last picture */
    uint32_t at;
    int nrect, npix, any;
    PrRect rect[PR_WEATHER_DROPS];
    struct { int32_t at; uint16_t px; } under[PR_WEATHER_PIXELS];
} PrWeather;

/* The time MS as the weather uses it: a new value is a new picture. */
uint32_t pr_weather_time(const PrWeather *w, uint32_t ms);
/* Draws the drops of the time MS into fb. (ox, oy): the anchor of tile (0, 0),
 * width x height tiles. out: the rectangles to send because drops moved: the
 * last picture's and this one's (0 when the time is the same). kind NONE:
 * draws nothing, out has the last picture's rectangles once. */
int pr_weather_draw(PrWeather *w, PrFrame *fb, uint32_t ms, int ox, int oy, int width, int height, PrRect *out, int cap);
/* The picture without the drops again (after the display has it). */
void pr_weather_undo(PrWeather *w, PrFrame *fb);

#endif
