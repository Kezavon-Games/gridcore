/* gridcore platform: D-pad to board cursor. See gp_cursor.h. */
#include "gp_cursor.h"

#include "gp.h"

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* Quick Select: the next (dir 1) or previous (dir -1) live pawn of the team
   group on the board, in id order, after the one at cur (wraps around). */
static GcPoint quick(const GcState *st, GcPoint cur, int player, int dir)
{
    int idx[GC_PAWN_MAX], n = 0, at = -1;
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *p = &st->pawns[i];
        if (p->pos.x < 0 || p->health <= 0 || (p->flags & GC_PAWN_DEAD))
            continue;
        if ((p->team == GC_TEAM_PLAYER) != player || (!player && p->team != GC_TEAM_ENEMY))
            continue;
        if (p->pos.x == cur.x && p->pos.y == cur.y)
            at = n;
        idx[n++] = i;
    }
    if (n == 0)
        return cur;
    int k = at < 0 ? (dir > 0 ? 0 : n - 1) : (at + dir + n) % n;
    return st->pawns[idx[k]].pos;
}

GcPoint gp_cursor_step(const GcState *st, GcPoint cur, int button, int mode)
{
    if (button < GP_UP || button > GP_RIGHT)
        return cur;
    if (mode == GP_DPAD_QUICK) {
        if (button == GP_UP || button == GP_DOWN)
            return quick(st, cur, 1, button == GP_DOWN ? 1 : -1);
        return quick(st, cur, 0, button == GP_RIGHT ? 1 : -1);
    }
    int dx = 0, dy = 0;
    if (mode == GP_DPAD_TILE) {
        if (button == GP_UP) dy = -1;
        if (button == GP_DOWN) dy = 1;
        if (button == GP_LEFT) dx = -1;
        if (button == GP_RIGHT) dx = 1;
    } else {
        if (button == GP_UP) dx = -1;
        if (button == GP_DOWN) dx = 1;
        if (button == GP_LEFT) dy = 1;
        if (button == GP_RIGHT) dy = -1;
    }
    GcPoint out = { (int8_t)clampi(cur.x + dx, 0, st->width - 1), (int8_t)clampi(cur.y + dy, 0, st->height - 1) };
    return out;
}
