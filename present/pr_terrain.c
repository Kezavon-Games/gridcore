/* gridcore present: floor image per terrain value. The engine picks these
 * images in compiled code, so each entry must be measured on game pictures
 * (tools/convert/art_terrain.py, turn pictures of 2026-11-03). Status:
 *   0 ground    ground_0           measured (acid, grass, volcano tile sets;
 *               top faces 0.89 to 1.00 equal). Some ground tiles show a
 *               mission's custom tile (Board:SetCustomTile; volcano mission:
 *               10 of 34 tiles were tiles_grass/ground_grass): not in the
 *               recorded state yet
 *   4 mountain  mountain_0 at health 2 (1.00), mountain_0_broken at health 1
 *               (0.82): measured on one grass picture
 *   3 water     water_0, then the tile set's water_anim over it, animated
 *               (pr_board.c; 2026-11-04: the strip's opaque pixels median 0.75
 *               to 1.00 per set; render check 0.62 to 0.67 - 0.70)
 *   3 + acid    acid_0 .. acid_3 (animation frames; acid tile set 0.82; the
 *               files are in tiles_grass only: the grass fallback)
 *   5 ice       ice_1 at health 2 (grass, 0.85; 7 tiles)
 *   6 forest    forest_0 (grass, 0.91; 178 tiles)
 *   7 sand      sand_0 / sand_1 (sand tile set through the grass fallback,
 *               0.53 / 0.67; which one when: not measured; sand_0 drawn)
 *   Grass fallback: a file missing in the island's tile set comes from
 *   tiles_grass (acid water, sand-set water and sand, custom ground_grass).
 *   0 + acid    the floor, then effects/acid_pool0 .. 3 blended over it
 *               (pr_board.c; art_overlay.py: 0.46 to 0.50 of the pool pixels
 *               within one RGB565 step, the floor alone 0.21; one image per
 *               tile, the game's pick not visible: ours from the position)
 *   9 chasm     no floor image: the backdrop (0x10A3) shows (0.75 to 0.88 of
 *               the top face; 12 tiles)
 *   2 rubble    no floor image; the last frame of mountain_explode
 *               (pr_board.c; 2026-11-04: median 0.82 to 1.00 per tile set)
 *   fire (flag 1): pr_board.c (2026-11-04). Not matched yet: smoke, the floor
 *   under fire, the rubble tiles that do not fit (13 of 53). Pictures: 141 (logs 0139 to 0145), 206
 *   (log 0157), 192 (v48 watcher, logs 0249 to 0287).
 *   1 building  ground_0 under N pieces of building_sheet (pr_board.c): health
 *               2: 2 intact pieces at building_2_0/1 (0.91, 175 tiles); health
 *               1: 1 intact piece (0.90, 170 tiles) or a damaged 2-piece
 *               building with piece 1 broken (part 2; 0.75, 7 tiles)
 *   others      not measured: the file names suggest them; drawn until a
 *               picture says otherwise
 */
#include "pr_terrain.h"

#include <stdio.h>

static const char *const k_file[PR_TERRAIN_MAX] = {
    [0] = "ground_0.png",        /* measured */
    [1] = "ground_0.png",        /* under the building pieces (pr_board.c): ground_0 best (0.30, the pieces cover most) */
    [3] = "water_0.png",         /* measured as frame 0 of 4 */
    [4] = "mountain_0.png",      /* measured (health 2) */
    [5] = "ice_1.png",           /* measured (health 2) */
    [6] = "forest_0.png",        /* measured */
    [7] = "sand_0.png",          /* measured: sand_0 or sand_1 */
};

static const char *const k_low[PR_TERRAIN_MAX] = {
    [4] = "mountain_0_broken.png", /* measured (health 1) */
    [5] = "ice_1_crack.png",       /* cracked ice (health 1; the pair of ice_1; tester 2026-12-09: "firing a weapon
                                      on the ice should weaken it": the rule ran, the picture stayed whole) */
};

static const char *const k_acid[PR_TERRAIN_MAX] = {
    [3] = "acid_0.png", /* measured as frame 0 of 4 */
};

void pr_floor_names(const char *tileset, PrFloorNames *names, PrFloorBuf *buf)
{
    const char *const *files[3] = { k_file, k_low, k_acid };
    const char **out[3] = { names->normal, names->low, names->acid };
    for (int k = 0; k < 3; k++)
        for (int t = 0; t < PR_TERRAIN_MAX; t++) {
            out[k][t] = NULL;
            if (files[k][t]) {
                snprintf(buf->s[k][t], PR_NAME_LEN, "combat/tiles_%s/%s", tileset, files[k][t]);
                out[k][t] = buf->s[k][t];
            }
        }
    snprintf(buf->rubble, PR_NAME_LEN, "combat/tiles_%s/mountain_explode.png", tileset);
    names->rubble = buf->rubble;
    snprintf(buf->water, PR_NAME_LEN, "combat/tiles_%s/water_anim.png", tileset);
    names->water = buf->water;
}
