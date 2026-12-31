/* gridcore core: the enemy choice from its scores. See gc_ai.h. */
#include "gc_ai.h"

int gc_ai_draw(uint32_t seed, int k)
{
    uint32_t s = seed;
    int out = 0;
    for (int i = 0; i <= k; i++) {
        s = s * 214013u + 2531011u;
        out = (int)((s >> 16) & 0x7fff);
    }
    return out;
}

static int same(GcPoint a, GcPoint b)
{
    return a.x == b.x && a.y == b.y;
}

/* x, then y; the start tile last */
static int before(const GcAiOption *a, const GcAiOption *b, GcPoint start)
{
    if (same(a->tile, start) != same(b->tile, start))
        return same(b->tile, start);
    return a->tile.x != b->tile.x ? a->tile.x < b->tile.x : a->tile.y < b->tile.y;
}

/* the engine works with whole numbers: 4.5 -> 4, 3.5 -> 4 (half to even; G5 result 14) */
static int whole(double v)
{
    int f = (int)v;
    if (v < f)
        f--;
    double r = v - f;
    if (r > 0.5 || (r == 0.5 && (f & 1)))
        f++;
    return f;
}

/* the score of target k; the pawn's last target counts 1 less (measured: more
   than 0, less than 5; G5 result 14) */
static int target_score(const GcAiOption *o, int k, const GcPoint *history)
{
    return whole(o->scores[k]) - (history && same(o->targets[k], *history));
}

static int best_target(const GcAiOption *o, const GcPoint *history)
{
    int b = 0;
    for (int k = 0; k < o->ntargets; k++) {
        int v = target_score(o, k, history);
        if (k == 0 || v > b)
            b = v;
    }
    return b;
}

int gc_ai_total(const GcAiOption *o, const GcPoint *history)
{
    return whole(o->pos) + best_target(o, history);
}

int gc_ai_choose(GcAiOption *options, int n, GcPoint start, const GcPoint *history, int width, int height,
                 uint32_t seed, GcAiChoice *out)
{
    if (n <= 0)
        return -1;
    if (n > GC_BOARD_MAX * GC_BOARD_MAX)
        n = GC_BOARD_MAX * GC_BOARD_MAX;
    for (int i = 1; i < n; i++) { /* insertion sort: n is at most the board size */
        GcAiOption t = options[i];
        int j = i;
        while (j > 0 && before(&t, &options[j - 1], start)) {
            options[j] = options[j - 1];
            j--;
        }
        options[j] = t;
    }
    out->flags = 0;
    int p = 0, any_target = 0;
    int total[GC_BOARD_MAX * GC_BOARD_MAX], draw_of[GC_BOARD_MAX * GC_BOARD_MAX];
    for (int i = 0; i < n; i++) {
        int b = best_target(&options[i], history);
        any_target |= options[i].ntargets > 0;
        p += options[i].pre;
        draw_of[i] = b > 0 ? p++ : -1; /* one draw per tile with a positive target: its target */
        total[i] = whole(options[i].pos) + b;
    }
    /* Two lists in scan order: the best tiles, and the best tiles before the
       last improvement (G5 result 14). */
    int lists[2][GC_BOARD_MAX * GC_BOARD_MAX], cnt[2] = { 0, 0 }, cur = 0;
    for (int i = 0; i < n; i++) {
        if (cnt[cur] == 0 || total[i] > total[lists[cur][0]]) {
            if (cnt[cur] > 0)
                cur = !cur;
            cnt[cur] = 0;
        }
        if (cnt[cur] == 0 || total[i] == total[lists[cur][0]])
            lists[cur][cnt[cur]++] = i;
    }
    const int *ties = lists[cur];
    int nt = cnt[cur], *second = lists[!cur], ns = 0;
    for (int i = 0; i < nt; i++) {
        GcPoint t = options[ties[i]].tile;
        if (t.x == width - 1 || t.y == 0 || t.y == height - 1)
            out->flags |= GC_AI_EDGE_TOP;
    }
    if (!any_target)
        out->flags |= GC_AI_NO_WEAPON;
    int d = p; /* the next draw */
    int pick = ties[gc_ai_draw(seed, d++) % nt];
    for (int i = 0; i < cnt[!cur]; i++) { /* no edge tile is in the second list */
        GcPoint t = options[second[i]].tile;
        if (t.x > 0 && t.y > 0 && t.x < width - 1 && t.y < height - 1)
            second[ns++] = second[i];
    }
    if (ns > 0 && gc_ai_draw(seed, d++) % 4 == 0) /* 1 in 4: a tile of the second list */
        while (ns > 0) {
            int k = gc_ai_draw(seed, d++) % ns, t = second[k];
            if (total[t] > GC_AI_GOOD) {
                pick = t;
                out->flags |= GC_AI_SECOND;
                break;
            }
            for (ns--; k < ns; k++)
                second[k] = second[k + 1];
        }
    const GcAiOption *c = &options[pick];
    out->tile = c->tile;
    out->ties = nt;
    out->draws = p;
    out->next_seed = (uint32_t)gc_ai_draw(seed, d);
    out->target = (GcPoint){ -1, -1 };
    int b = best_target(c, history), nbest = 0;
    for (int k = 0; k < c->ntargets; k++)
        nbest += target_score(c, k, history) == b;
    /* the tile's own draw picks one of its best targets; no draw (best 0 or less): the first */
    int want = nbest > 1 && draw_of[pick] >= 0 ? gc_ai_draw(seed, draw_of[pick]) % nbest : 0;
    for (int k = 0; k < c->ntargets; k++)
        if (target_score(c, k, history) == b && want-- == 0)
            out->target = c->targets[k];
    if (nbest > 1)
        out->flags |= GC_AI_TARGET_TIE;
    return 0;
}
