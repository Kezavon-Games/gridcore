/* gridcore present: the player turn. See pr_play.h. */
#include "pr_play.h"

#include <string.h>

/* the mission's Board:AddEffect calls in its BaseUpdate after an attack
   (gs_mission_hook_steps): kept to be animated after the attack */
#define HOOK_MAX 4
#define HOOK_ROWS 64
static struct {
    GcState before, after;
    GcDamage rows[HOOK_ROWS];
    GsRowFx fx[HOOK_ROWS];
    int n;
} g_hook[HOOK_MAX];
static int g_nhook;
static void hook_step(void *ctx, int kind, int32_t id, const GcState *st, const GcDamage *rows, const GsRowFx *fx, int n)
{
    (void)ctx;
    (void)id;
    if (g_nhook >= HOOK_MAX)
        return;
    if (kind == GS_STEP_ATTACK_BEFORE) {
        g_hook[g_nhook].before = *st;
        return;
    }
    if (kind != GS_STEP_ATTACK_AFTER)
        return;
    g_hook[g_nhook].after = *st;
    int m = n < HOOK_ROWS ? n : HOOK_ROWS;
    memcpy(g_hook[g_nhook].rows, rows, sizeof(GcDamage) * (size_t)m);
    memcpy(g_hook[g_nhook].fx, fx, sizeof(GsRowFx) * (size_t)m);
    g_hook[g_nhook].n = m;
    g_nhook++;
}

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gc_turn.h"
#include "pr_anim.h"
#include "pr_buttons.h"

static int controllable(const GcPawn *m); /* the units the player controls (K18) */

static const GcPawn *pawn_at(const GcState *st, GcPoint c)
{
    for (int i = 0; i < st->pawn_count; i++) {
        const GcPawn *q = &st->pawns[i];
        if (q->pos.x == c.x && q->pos.y == c.y && q->health > 0 && !(q->flags & GC_PAWN_DEAD))
            return q;
    }
    return NULL;
}

static int has_moved(const PrPlay *p, int32_t id) { return gs_battle_has_moved(&p->b, id); }

/* the preview's effects in msg: pawn health, pushes, deaths, buildings, power */
static void preview_text(PrPlay *p)
{
    char t[80] = "";
    size_t n = 0;
#define ADD(...) (n < sizeof t ? (n += (size_t)snprintf(t + n, sizeof t - n, __VA_ARGS__)) : 0)
    for (int i = 0; i < p->b.st.pawn_count; i++) {
        const GcPawn *a = &p->b.st.pawns[i];
        const GcPawn *b = gc_pawn_find(&p->view, a->id);
        if (!b || a->pos.x < 0 || (a->flags & GC_PAWN_DEAD))
            continue;
        int dead = (b->flags & GC_PAWN_DEAD) || b->health <= 0;
        int moved = a->pos.x != b->pos.x || a->pos.y != b->pos.y;
        if (!dead && !moved && a->health == b->health)
            continue;
        ADD("%s%.36s", n ? ", " : "", a->type);
        if (dead)
            ADD(" DIES");
        else if (a->health != b->health)
            ADD(" %d>%d", a->health, b->health);
        if (moved && !dead)
            ADD(" PUSHED");
    }
    int bld = 0;
    for (int k = 0; k < p->b.st.width * p->b.st.height; k++)
        if ((p->b.st.tiles[k].flags & GC_TILE_BUILDING) &&
            (!(p->view.tiles[k].flags & GC_TILE_BUILDING) || p->view.tiles[k].health < p->b.st.tiles[k].health))
            bld++;
    if (bld)
        ADD("%sBUILDING HIT x%d", n ? ", " : "", bld);
    if (p->view.power != p->b.st.power)
        ADD("%sPOWER %d>%d", n ? ", " : "", p->b.st.power, p->view.power);
#undef ADD
    snprintf(p->msg, sizeof p->msg, "%.240s. A: FIRE", n ? t : "NO EFFECT");
}

static void kill_icons(PrPlay *p, const GcState *after);
static int hidden_row(const PrPlay *p, int x, int y);
static int on_pull(const PrPlay *p, int x, int y);
static int moved_from(const PrPlay *p, int x, int y);
static int hit_on(const PrPlay *p, const GcPawn *a);
static int bumped(const PrPlay *p, int x, int y);

/* PR_ICON_HIGHLIGHT while the icons of the enemy under the cursor are added */
static int g_icon_highlight;
static int g_tele; /* pr_play_queued_view draws an enemy's attack that is about to run (the telegraph) */

static void add_icon(PrPlay *p, GcPoint t, int icon)
{
    if (g_icon_highlight && ((icon >= PR_ICON_DAMAGE && icon < PR_ICON_MOVE_CAP) || icon == PR_ICON_ZERO))
        icon |= PR_ICON_HIGHLIGHT; /* the damage number in yellow too (game video 0601_083) */
    if (!gc_in_board(&p->b.st, t) || icon <= PR_ICON_NONE || (icon & ~PR_ICON_HIGHLIGHT) >= PR_ICON_COUNT)
        return;
    PrIcon *slot = p->icons[t.y * p->b.st.width + t.x];
    for (int k = 0; k < PR_ICON_SLOTS; k++) {
        if (slot[k] == icon)
            return;
        if (slot[k] == PR_ICON_NONE) {
            slot[k] = (PrIcon)icon;
            return;
        }
    }
}

static int damage_icon(int damage)
{
    return damage >= 1 && damage <= 18 ? PR_ICON_DAMAGE + damage - 1 : PR_ICON_NONE;
}

/* A hit on tile t that armor or a shield takes (core rules P3, P4 and the
   shield): PR_ICON_SHIELD for a shielded unit, PR_ICON_ARMOR for a unit with
   its own armor or a live Shell psion (LEADER_ARMOR) of its team (tester
   2026-11-17: "the Shell psion was preventing damage but there was no
   indicator"), else PR_ICON_NONE. */
static int guard_icon(const GcState *st, GcPoint t)
{
    const GcPawn *q = NULL;
    for (int k = 0; k < st->pawn_count; k++) {
        const GcPawn *c = &st->pawns[k];
        if (c->pos.x == t.x && c->pos.y == t.y && c->health > 0 && !(c->flags & GC_PAWN_DEAD))
            q = c;
    }
    if (!q) { /* a building or a mountain in ice or with a shield (VM lab 2026-12-26) */
        const GcTile *g = gc_in_board(st, t) ? &st->tiles[t.y * st->width + t.x] : NULL;
        if (!g || g->health <= 0 || !((g->flags & GC_TILE_BUILDING) || g->terrain == 4 /* mountain */))
            return PR_ICON_NONE;
        return g->flags & GC_TILE_SHIELD ? PR_ICON_SHIELD : g->flags & GC_TILE_FROZEN ? PR_ICON_ICE : PR_ICON_NONE;
    }
    if (q->flags & GC_PAWN_SHIELD)
        return PR_ICON_SHIELD;
    if (q->flags & GC_PAWN_FROZEN)
        return PR_ICON_ICE;
    if (q->flags & GC_PAWN_ACID) /* acid cancels armor (A4) */
        return PR_ICON_ACID_HIT;
    if (pr_armored(st, q))
        return PR_ICON_ARMOR;
    return PR_ICON_NONE;
}

/* 1 while the rows of a boosted unit are shown: they do 1 more (rules BO1, PN3), in the game's number too (VM lab 2026-12-26) */
static int g_boost;

static int boosted(const GcState *st, const GcPawn *q) { return q && (q->boosted || gc_psion_bonus(st, GC_PSION_BOOST, q)); }

int pr_play_boosted(const PrPlay *p) { return p->preview && p->sel >= 0 && boosted(&p->b.st, gc_pawn_find((GcState *)&p->b.st, p->sel)); }

/* the damage that lands on tile t, behind it the badge of what changes it */
static void add_damage(PrPlay *p, GcPoint t, int damage)
{
    if (damage > 0 && damage < 500)
        damage += g_boost;
    int badge = damage > 0 && damage < 100 ? guard_icon(&p->b.st, t) : PR_ICON_NONE;
    add_icon(p, t, badge);
    if (badge == PR_ICON_SHIELD || badge == PR_ICON_ICE)
        return; /* these pictures hold their 0 */
    if (badge == PR_ICON_ARMOR)
        add_icon(p, t, damage > 1 ? damage_icon(damage - 1) : PR_ICON_ZERO);
    else
        add_icon(p, t, damage_icon(badge == PR_ICON_ACID_HIT ? 2 * damage : damage));
}

/* the icons of rows: the damage on each row tile; a push arrow on a row
   tile with a pawn. With after (the state after the rows): the arrow by what
   happened to the pawn (moved: push; not moved and more damage than the row:
   blocked; not moved: guard). The choice of image by its name: PROVISIONAL,
   not compared with game pictures yet. Without after (a queued enemy
   attack): the game's red arrow (arrow_off tinted, measured). */
/* The rows' icons. after: the state after the previewed attack (NULL: a queued
   enemy attack); fx: the rows' display fields (NULL: none). The aim's look is
   measured (the game's weapon previews and battle clips, 2026-12-21;
   docs/research/weapon-previews.md): yellow numbers; a push shows the yellow
   arrow and box where a unit moves or bumps, the grey arrow where nothing
   moves, with a grey box when no unit is there. */
/* 1: something stands on tile to, so a push there is a bump */
static int push_blocked(const GcState *st, GcPoint to)
{
    if (!gc_in_board(st, to))
        return 0;
    const GcTile *t = gc_tile_c(st, to);
    if ((t->flags & GC_TILE_BUILDING) || t->terrain == 4 /* mountain */)
        return 1;
    for (int k = 0; k < st->pawn_count; k++) {
        const GcPawn *c = &st->pawns[k];
        if (gc_pawn_covers(c, to) && ((c->health > 0 && !(c->flags & GC_PAWN_DEAD)) || (c->flags & (GC_PAWN_CORPSE | GC_PAWN_MECH))))
            return 1;
    }
    return 0;
}

static const uint8_t *g_row_kind; /* a planned attack's rows: PR_DANGER_HIDDEN has no skull (bHideIcon: the Blob) */


static void row_icons(PrPlay *p, const GcDamage *rows, const GsRowFx *fx, int n, const GcState *after)
{
    for (int i = 0; i < n; i++) {
        GcPoint t = { rows[i].x, rows[i].y };
        if (rows[i].moves || (fx && fx[i].hide))
            continue;
        if (fx && fx[i].mark[0]) {
            int over = 0; /* a later row on the tile takes its icon's place (preview recordings, Science_TelePush, Science_TC_SwapOther_A) */
            for (int k = i + 1; k < n; k++)
                over |= !rows[k].moves && !fx[k].hide && !fx[k].mark[0] && rows[k].x == t.x && rows[k].y == t.y;
            if (!over && fx[i].kind != GS_FX_LEAP && strncmp(fx[i].mark, "advanced/combat/throw_", 22) != 0)
                add_icon(p, t, pr_board_mark_icon(fx[i].mark));
            if (rows[i].damage <= 0 && (rows[i].push < 0 || rows[i].push > 3))
                continue;
        }
        int number = !(fx && (fx[i].hide_icon || fx[i].mark[0]));
        /* queued enemy attacks show no number (turn pictures: stripes and
           arrows only), but the one of the enemy under the cursor does, in
           yellow (game video 0601_083, 5:32) */
        if (after && number && fx && fx[i].ko && rows[i].damage > 0)
            add_icon(p, t, PR_ICON_KO);
        if ((after || g_icon_highlight) && number) {
            if (rows[i].damage == 500) /* DAMAGE_ZERO */
                add_icon(p, t, PR_ICON_ZERO);
            else
                add_damage(p, t, rows[i].damage);
        }
        /* DAMAGE_DEATH (1000): the game's skull on each such tile, with a
           unit or not (the Terraformer's aim, VM video 2026-11-26 15:20:36;
           tester 2026-11-27: "match the video") */
        if (rows[i].damage < 1000 || rows[i].damage >= 1100 || (g_row_kind && g_row_kind[i] == PR_DANGER_HIDDEN))
            ;
        else if (after || g_icon_highlight)
            add_icon(p, t, PR_ICON_KILL | PR_ICON_HIGHLIGHT);
        else if (gc_pawn_at(&p->b.st, t)) /* a planned attack too: a Spore's own death, a unit next to the rocket (End Turn pictures: 42 of 44) */
            add_icon(p, t, PR_ICON_KILL);
        if (!after && g_icon_highlight && number && rows[i].damage < -1 && rows[i].damage > -100) /* the robot leader's own turn: a green "+5" (video 0832_004) */
            add_icon(p, t, PR_ICON_HEAL_N + (rows[i].damage < -10 ? 10 : -rows[i].damage) - 1);
        if (after && rows[i].damage < 0 && rows[i].damage > -100) { /* a repair (negative damage); a boosted one 1 more (BO2) */
            int heals = -rows[i].damage + g_boost;
            add_icon(p, t, heals == 1 ? PR_ICON_HEAL : PR_ICON_HEAL_N + (heals > 10 ? 10 : heals) - 1);
            for (int k = 0; k < p->b.st.pawn_count; k++)
                if (p->b.st.pawns[k].pos.x == t.x && p->b.st.pawns[k].pos.y == t.y && p->b.st.pawns[k].health > 0) {
                    if (rows[i].damage == -1)
                        p->heal_mark = (GcPoint){ t.x, t.y };
                    else { /* a weapon's heal: a grey outline, on the unit that stood here (preview recording 2026-12-22, Science_TC_SwapOther_A) */
                        const GcPawn *z = gc_pawn_find(&p->shown, p->b.st.pawns[k].id);
                        add_icon(p, z ? z->pos : t, PR_ICON_STATUS);
                    }
                }
        }
        if (((after && fx) || (g_tele && g_icon_highlight)) && number) { /* what the row puts on its tile (the telegraph too, 2026-12-23 08:20:28) */
            if (rows[i].smoke == 1)
                add_icon(p, t, PR_ICON_SMOKE);
            if (rows[i].fire == 1)
                add_icon(p, t, PR_ICON_FIRE);
            if (rows[i].acid == 1)
                add_icon(p, t, PR_ICON_ACID);
            /* nothing there that can freeze or take a shield: the grey icon
               (preview recording 2026-12-21: Science_FreezeBeam, _LocalShield) */
            const GcTile *tl = gc_in_board(&p->b.st, t) ? gc_tile_c(&p->b.st, t) : NULL;
            int solid = tl && (gc_pawn_at(&p->b.st, t) || (tl->flags & GC_TILE_BUILDING));
            if (rows[i].frozen == 1)
                add_icon(p, t, solid || (tl && tl->terrain == 4 /* mountain */) ? PR_ICON_FROZEN : PR_ICON_FROZEN_MISS);
            /* a crack where the ground can crack; a chasm: a row that makes one,
               or a hit on cracked ground */
            int ground = tl && !(tl->flags & GC_TILE_BUILDING) && (tl->terrain == 0 || tl->terrain == 2 || tl->terrain == 6 || tl->terrain == 7);
            if (rows[i].terrain == 9 || (ground && (tl->flags & GC_TILE_CRACKED) && rows[i].damage > 0 && rows[i].damage != 500))
                add_icon(p, t, PR_ICON_HOLE);
            else if (rows[i].crack == 1 && ground)
                add_icon(p, t, PR_ICON_CRACK);
            if (rows[i].shield == 1)
                add_icon(p, t, solid ? PR_ICON_SHIELDED : PR_ICON_SHIELD_MISS);
        }
        if (after && rows[i].push == 6) { /* DIR_FLIP: the unit's attack turns round (preview recording 2026-12-21, Support_Confuse) */
            const GcPawn *u = gc_pawn_at(&p->b.st, t);
            int unit = u && u->health > 0;
            add_icon(p, t, unit ? PR_ICON_BOX : PR_ICON_BOX_OFF);
            if (rows[i].damage <= 0) /* with damage: the box only (Science_KO_Crack) */
                add_icon(p, t, unit ? PR_ICON_FLIP : PR_ICON_FLIP_OFF);
        }
        if (rows[i].push < 0 || rows[i].push > 3)
            continue;
        const GcPawn *q = NULL;
        for (int k = 0; k < p->b.st.pawn_count; k++) {
            const GcPawn *c = &p->b.st.pawns[k];
            if (gc_pawn_covers(c, t) && c->health > 0 && !(c->flags & GC_PAWN_DEAD)) /* the dam's second tile too (lab 2026-12-26) */
                q = c;
        }
        if (!after) { /* a queued push: always the pale arrow; on the unit's edge, or in the middle of a tile with no unit */
            int at = 0; /* one arrow a tile: the later attack's (5 of 5 pictures, 2026-12-27) */
            while (at < p->nqarc && !((p->qarc[at].hl & PR_QARC_PUSH) && p->qarc[at].fx == t.x && p->qarc[at].fy == t.y))
                at++;
            if (at < PR_QARCS) {
                p->nqarc += at == p->nqarc;
                p->qarc[at].fx = p->qarc[at].tx = t.x;
                p->qarc[at].fy = p->qarc[at].ty = t.y;
                p->qarc[at].hl = (int8_t)(PR_QARC_PUSH | rows[i].push << 4 | (q ? PR_QARC_UNIT : 0));
            }
            continue;
        }
        if (!q) {
            add_icon(p, t, PR_ICON_PUSH_OFF + rows[i].push);
            add_icon(p, t, PR_ICON_BOX_OFF);
        }
        if (!q)
            continue;
        int icon = PR_ICON_PUSH;
        {
            const GcPawn *r = NULL;
            for (int k = 0; k < after->pawn_count; k++)
                if (after->pawns[k].id == q->id)
                    r = &after->pawns[k];
            int moved = r && (r->pos.x != q->pos.x || r->pos.y != q->pos.y);
            int extra = r && q->health - r->health > (rows[i].damage > 0 ? rows[i].damage : 0);
            const int8_t dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
            GcPoint to = { (int8_t)(t.x + dx[rows[i].push]), (int8_t)(t.y + dy[rows[i].push]) };
            if (!moved && !(q->flags & GC_PAWN_UNPUSHABLE) && gc_in_board(&p->b.st, to)) {
                /* blocked: the arrow with the star, also when ice or a shield
                   takes the hit or the hit destroys it (VM lab 2026-12-26);
                   destroyed with a free tile or water behind it: the arrow */
                if (push_blocked(&p->b.st, to))
                    extra = 1;
                else if (!r || r->health <= 0 || (r->flags & GC_PAWN_DEAD))
                    moved = 1;
            }
            icon = moved ? PR_ICON_PUSH : extra ? PR_ICON_PUSH_HIT
                   : !gc_in_board(&p->b.st, to) ? PR_ICON_PUSH_OFF : PR_ICON_PUSH_GUARD;
            if (icon != PR_ICON_PUSH_GUARD)
                add_icon(p, t, PR_ICON_BOX);
        }
        add_icon(p, t, icon + rows[i].push);
    }
}

static int dir_of(GcPoint a, GcPoint b);

/* What the queued enemy attacks will do (their q_effect rows and the tiles
   they hit) comes from the game's scripts: two script calls for each queued
   enemy. The marks are made again on every button press and cursor step, but
   the answer changes only with the state: it is kept for the last state
   (device 2026-11-13: input response mean 36 ms). */
#define QCACHE_PAWNS 16
static struct {
    int valid;
    GsScript *gs;
    GcState st;
    int nq;
    struct {
        int32_t id;
        int n; /* gs_queued_rows' result; -2: the pawn has no weapon */
        int shot; /* the rows come from a projectile (AddProjectile): it stops at the first tile it hits */
        int art;  /* the rows come from an artillery shot (AddArtillery) */
        int charge; /* a row moves the attacker (AddQueuedCharge: the Beetle) */
        uint8_t proj[64]; /* the row is a projectile's own */
        GcDamage rows[64];
        uint8_t kind[64]; /* the row's stripes: PR_DANGER_* (0: none) */
    } q[QCACHE_PAWNS];
    GcPoint tg[64];
    int ntg, skipped;
    char err[160];
} g_qc;

/* tester N11 (2026-11-23): a Vek on smoke loses its attack (gs_play.c: the
   cancel at the attack); the game takes its icons away when the smoke lands,
   so the board shows no attack for it from then on */
static int smoked(const GcState *st, const GcPawn *e)
{
    const GcTile *t = gc_tile_c(st, e->pos);
    return t && (t->flags & GC_TILE_SMOKE);
}
/* a copy of st with the smoked Vek's attacks taken away (for the marks) */
static GcState *unsmoked(const GcState *st)
{
    static GcState c;
    c = *st;
    for (int i = 0; i < c.pawn_count; i++)
        /* also a frozen Vek's: its attack does not run (core: frozen queued
           attacks are skipped; tester 2026-11-29: a frozen unit showed its
           attack zone) */
        if ((c.pawns[i].flags & GC_PAWN_QUEUED) && (smoked(&c, &c.pawns[i]) || (c.pawns[i].flags & GC_PAWN_FROZEN)))
            c.pawns[i].flags &= ~(uint32_t)GC_PAWN_QUEUED;
    return &c;
}

static void queued_refresh(PrPlay *p)
{
    if (g_qc.valid && g_qc.gs == p->b.gs && memcmp(&g_qc.st, &p->b.st, sizeof g_qc.st) == 0)
        return;
    char err[160], names[GS_WEAPONS_MAX][GS_NAME_LEN];
    g_qc.valid = 0;
    g_qc.gs = p->b.gs;
    g_qc.nq = 0;
    for (int i = 0; i < p->b.st.pawn_count && g_qc.nq < QCACHE_PAWNS; i++) {
        const GcPawn *e = &p->b.st.pawns[i];
        if (!(e->flags & GC_PAWN_QUEUED) || !(e->flags & GC_PAWN_HISTORY) || e->health <= 0 ||
            (e->flags & (GC_PAWN_DEAD | GC_PAWN_FROZEN)) || smoked(&p->b.st, e)) /* frozen: its attack does not run */
            continue;
        GcPoint t;
        if (!gc_queued_aim(&p->b.st, e, &t)) /* T6c: off the board, no attack */
            continue;
        int32_t id = e->id;
        int k = g_qc.nq++;
        g_qc.q[k].id = id;
        g_qc.q[k].n = -2;
        g_qc.q[k].shot = 0;
        g_qc.q[k].art = 0;
        g_qc.q[k].charge = 0;
        if (gs_pawn_weapons(p->b.gs, &p->b.st, id, names, err, sizeof err) >= 1) {
            static GsRowFx fx[64];
            g_qc.q[k].n = gs_rows_fx(p->b.gs, &p->b.st, id, names[0], t, 1, g_qc.q[k].rows, fx, 64, err, sizeof err);
            for (int r = 0; r < g_qc.q[k].n; r++) {
                g_qc.q[k].shot |= fx[r].kind == GS_FX_PROJECTILE && /* the Burnbug's grapple does nothing itself: an arrow head at the next tile, no dots (62 of 63 pictures) */
                                  (g_qc.q[k].rows[r].damage != 0 || g_qc.q[k].rows[r].push != 4 || g_qc.q[k].rows[r].fire || g_qc.q[k].rows[r].smoke ||
                                   g_qc.q[k].rows[r].acid || g_qc.q[k].rows[r].frozen || g_qc.q[k].rows[r].shield || fx[r].spawn[0]);
                g_qc.q[k].proj[r] = fx[r].kind == GS_FX_PROJECTILE;
                g_qc.q[k].art |= fx[r].kind == GS_FX_ARTILLERY;
                g_qc.q[k].charge |= g_qc.q[k].rows[r].moves != 0;
                const GcDamage *d = &g_qc.q[k].rows[r];
                if (getenv("GRIDCORE_AI_DEBUG"))
                    fprintf(stderr, "queued row %ld (%d,%d) damage %d push %d fire %d moves %d kind %d spawn '%s' hide %d %d mark '%s'\n", (long)id, d->x, d->y,
                            d->damage, d->push, d->fire, d->moves, fx[r].kind, fx[r].spawn, fx[r].hide, fx[r].hide_icon, fx[r].mark);
                g_qc.q[k].kind[r] = (uint8_t)(d->damage != 0 || d->push != 4 ? (fx[r].hide_icon ? PR_DANGER_HIDDEN : d->damage != 0 ? PR_DANGER_HIT : PR_DANGER_PUSH)
                                              : d->fire || d->smoke || d->acid || d->frozen || d->shield || d->crack || fx[r].spawn[0] ? PR_DANGER_CHANGE
                                                                                                                                      : 0);
            }
        }
    }
    g_qc.err[0] = '\0';
    g_qc.skipped = 0;
    g_qc.ntg = gs_targeted_from_queue(p->b.gs, unsmoked(&p->b.st), g_qc.tg, 64, &g_qc.skipped, g_qc.err, sizeof g_qc.err);
    /* the script calls set Board on the state and take it away again: the
       state itself is not changed, so the copy made now is the key */
    g_qc.st = p->b.st;
    g_qc.valid = g_qc.nq < QCACHE_PAWNS; /* more queued pawns than the cache holds: never from the cache */
}

/* the icons of the queued enemy attacks (their q_effect rows), and the
   arrowhead on the target tile from the attacker's side */
static int flipped(const PrPlay *p, GcPoint at)
{
    for (int r = 0; p->preview && r < p->nprev; r++)
        if (p->prev_rows[r].push == 6 && !p->prev_rows[r].moves && p->prev_rows[r].x == at.x && p->prev_rows[r].y == at.y)
            return 1;
    return 0;
}

static int any_flipped(const PrPlay *p)
{
    for (int r = 0; p->preview && r < p->nprev; r++)
        if (p->prev_rows[r].push == 6 && !p->prev_rows[r].moves)
            return 1;
    return 0;
}

static void queued_icons(PrPlay *p)
{
    queued_refresh(p);
    char err[160], names[GS_WEAPONS_MAX][GS_NAME_LEN];
    static GcDamage rows[64];
    for (int i = 0; i < p->b.st.pawn_count; i++) {
        const GcPawn *e = &p->b.st.pawns[i];
        if ((e->flags & GC_PAWN_QUEUED) && !(e->flags & GC_PAWN_HISTORY) && getenv("GRIDCORE_AI_DEBUG"))
            fprintf(stderr, "queued icon %ld %s: queued with no target (no history): no icon\n", (long)e->id, e->type);
        if (!(e->flags & GC_PAWN_QUEUED) || !(e->flags & GC_PAWN_HISTORY) || e->health <= 0 ||
            (e->flags & (GC_PAWN_DEAD | GC_PAWN_FROZEN)) || smoked(&p->b.st, e)) /* frozen: its attack does not run */
            continue;
        if (flipped(p, e->pos)) /* the aim that turns its attack round hides it (preview recording 2026-12-21, Support_Confuse) */
            continue;
        GcPoint t;
        if (!gc_queued_aim(&p->b.st, e, &t)) /* T6c: off the board, no attack */
            continue;
        /* A shot in a line stops at the first tile it hits: the dots and the
           arrow end there, not at the aimed tile beyond it (tester 2026-11-16:
           "the Firefly's shot hits the first target; the build shows a lob").
           The end: the row on the line nearest to the attacker. */
        int shot = 0, art = 0, charge = 0;
        for (int k = 0; k < g_qc.nq && g_qc.nq < QCACHE_PAWNS; k++)
            if (g_qc.q[k].id == e->id) {
                art = g_qc.q[k].art;
                charge = g_qc.q[k].charge;
            }
        if ((t.x == e->pos.x) != (t.y == e->pos.y) && g_qc.nq < QCACHE_PAWNS) {
            for (int k = 0; k < g_qc.nq; k++) {
                if (g_qc.q[k].id != e->id || g_qc.q[k].n <= 0 || !(g_qc.q[k].shot || g_qc.q[k].charge))
                    continue;
                shot = 1;
                int best = 99, near = -1;
                for (int r = 0; r < g_qc.q[k].n; r++) {
                    GcPoint q = { g_qc.q[k].rows[r].x, g_qc.q[k].rows[r].y };
                    int on = (q.x == e->pos.x && t.x == e->pos.x && (q.y - e->pos.y) * (t.y - e->pos.y) > 0) ||
                             (q.y == e->pos.y && t.y == e->pos.y && (q.x - e->pos.x) * (t.x - e->pos.x) > 0);
                    int d = abs(q.x - e->pos.x) + abs(q.y - e->pos.y);
                    if (on && d < best && (g_qc.q[k].rows[r].damage != 0 || g_qc.q[k].rows[r].push != 4)) {
                        best = d;
                        near = r;
                        t = q;
                    }
                }
                if (best == 1 && !g_qc.q[k].proj[near] && !g_qc.q[k].charge) /* a laser: an arrow head at the next tile, no dots (3 of 3 pictures) */
                    shot = 0;
            }
        }
        if (getenv("GRIDCORE_AI_DEBUG"))
            fprintf(stderr, "queued icon %ld %s at (%d,%d) to (%d,%d) shot %d art %d charge %d\n", (long)e->id, e->type,
                    e->pos.x, e->pos.y, t.x, t.y, shot, art, charge);
        /* an artillery shot: the target's stripes and push arrows, and a pink
           dotted arc from the attacker (the controller session of 2026-11-18,
           about 19 pictures a second, shows the arcs in both turns; video
           0698_002 at 6 a second had not) */
        /* a charge (the Beetle, its leader): the move path's pieces in red at
           half strength, to the tile where the charge stops (24 End Turn
           pictures, still audit 2026-12-22). The path is the row's own: the
           unit that a Burnbug pulls comes to it, and the path is grey when
           nobody stands at its start (End Turn pictures 2026-12-27) */
        if (charge && (t.x != e->pos.x || t.y != e->pos.y)) {
            for (int k = 0; k < g_qc.nq; k++)
                for (int r = 0; g_qc.q[k].id == e->id && r < g_qc.q[k].n; r++)
                    if (g_qc.q[k].rows[r].moves && p->nqarc < PR_QARCS) {
                        GcPoint to = g_qc.q[k].rows[r].to, from = g_qc.q[k].rows[r].from;
                        if ((to.x == from.x) == (to.y == from.y))
                            continue; /* it does not move, or not in a line */
                        p->qarc[p->nqarc].fx = from.x;
                        p->qarc[p->nqarc].fy = from.y;
                        p->qarc[p->nqarc].tx = to.x;
                        p->qarc[p->nqarc].ty = to.y;
                        p->qarc[p->nqarc++].hl = (int8_t)((e->id == p->look_id ? PR_QARC_HL : 0) | PR_QARC_CHARGE |
                                                               (e->team != GC_TEAM_ENEMY ? PR_QARC_OWN : gc_pawn_at(&p->b.st, from) ? 0 : PR_QARC_EMPTY));
                    }
        } else if ((t.x != e->pos.x || t.y != e->pos.y) && !art)
            add_icon(p, t, ((shot ? PR_ICON_QSHOT : PR_ICON_QARROW) + dir_of(e->pos, t)) |
                               (e->id == p->look_id && (shot || !g_tele) ? PR_ICON_HIGHLIGHT : 0)); /* the telegraph: a melee arrow stays red (10:29:25) */
        /* aimed at its own tile, with hits around it (the Blob, the Digger): an
           arrow head to each neighbour (still audit 2026-12-22) */
        for (int k = 0; t.x == e->pos.x && t.y == e->pos.y && k < g_qc.nq; k++)
            for (int r = 0; g_qc.q[k].id == e->id && r < g_qc.q[k].n; r++) {
                GcPoint q = { g_qc.q[k].rows[r].x, g_qc.q[k].rows[r].y };
                int kd = g_qc.q[k].kind[r];
                if (kd == PR_DANGER_HIT && abs(q.x - t.x) == 1 && abs(q.y - t.y) == 1) /* the Starfish: up, left, down, right on the screen */
                    add_icon(p, q, (PR_ICON_QDIAG + (q.x < t.x ? (q.y < t.y ? 0 : 1) : q.y > t.y ? 2 : 3)) | (e->id == p->look_id && !g_tele ? PR_ICON_HIGHLIGHT : 0));
                if ((kd == PR_DANGER_HIT || kd == PR_DANGER_PUSH) && g_qc.q[k].rows[r].damage < 1000 /* not the rocket's launch */ && abs(q.x - t.x) + abs(q.y - t.y) == 1)
                    add_icon(p, q, (PR_ICON_QARROW + dir_of(t, q)) | (e->id == p->look_id && !g_tele ? PR_ICON_HIGHLIGHT : 0));
            }
        if (art && (t.x != e->pos.x || t.y != e->pos.y) && p->nqarc < PR_QARCS) {
            p->qarc[p->nqarc].fx = e->pos.x;
            p->qarc[p->nqarc].fy = e->pos.y;
            p->qarc[p->nqarc].tx = t.x;
            p->qarc[p->nqarc].ty = t.y;
            p->qarc[p->nqarc++].hl = e->id != p->look_id ? 0 : g_tele ? PR_QARC_HL | PR_QARC_TELE : PR_QARC_HL;
        }
        /* a ranged attack in a line: a dot on each tile between (the game's
           dotted path; game pictures 2026-11-11) */
        if ((t.x == e->pos.x) != (t.y == e->pos.y) && !art && !charge) {
            int dx = (t.x > e->pos.x) - (t.x < e->pos.x), dy = (t.y > e->pos.y) - (t.y < e->pos.y);
            for (GcPoint c = { (int8_t)(e->pos.x + dx), (int8_t)(e->pos.y + dy) }; c.x != t.x || c.y != t.y;
                 c.x = (int8_t)(c.x + dx), c.y = (int8_t)(c.y + dy))
                add_icon(p, c, (PR_ICON_QDOT2 + dir_of(e->pos, t)) | (e->id == p->look_id ? PR_ICON_HIGHLIGHT : 0));
        }
        /* a second shot the other way (the Firefly Leader's FireflyAtkB: two
           queued projectiles, forward and back; tester 2026-12-09: "the attack
           trajectory for two direction vek attacks", an elite unit): its own
           arrow and dots to the first row it hits behind the Vek */
        if (shot && !art && !charge && (t.x == e->pos.x) != (t.y == e->pos.y)) {
            GcPoint back = e->pos;
            int best = 99;
            for (int k = 0; k < g_qc.nq; k++) {
                if (g_qc.q[k].id != e->id)
                    continue;
                for (int r = 0; r < g_qc.q[k].n; r++) {
                    GcPoint q = { g_qc.q[k].rows[r].x, g_qc.q[k].rows[r].y };
                    int on = (q.x == e->pos.x && t.x == e->pos.x && (q.y - e->pos.y) * (t.y - e->pos.y) < 0) ||
                             (q.y == e->pos.y && t.y == e->pos.y && (q.x - e->pos.x) * (t.x - e->pos.x) < 0);
                    int d = abs(q.x - e->pos.x) + abs(q.y - e->pos.y);
                    if (on && d < best && (g_qc.q[k].rows[r].damage != 0 || g_qc.q[k].rows[r].push != 4)) {
                        best = d;
                        back = q;
                    }
                }
            }
            if (best < 99) {
                add_icon(p, back, (PR_ICON_QSHOT + dir_of(e->pos, back)) | (e->id == p->look_id ? PR_ICON_HIGHLIGHT : 0));
                int dx = (back.x > e->pos.x) - (back.x < e->pos.x), dy = (back.y > e->pos.y) - (back.y < e->pos.y);
                for (GcPoint c = { (int8_t)(e->pos.x + dx), (int8_t)(e->pos.y + dy) }; c.x != back.x || c.y != back.y;
                     c.x = (int8_t)(c.x + dx), c.y = (int8_t)(c.y + dy))
                    add_icon(p, c, (PR_ICON_QDOT2 + dir_of(e->pos, back)) | (e->id == p->look_id ? PR_ICON_HIGHLIGHT : 0));
            }
        }
        int32_t id = e->id;
        if (g_qc.nq >= QCACHE_PAWNS) { /* too many for the cache: ask the scripts */
            if (gs_pawn_weapons(p->b.gs, &p->b.st, id, names, err, sizeof err) < 1)
                continue;
            int n = gs_queued_rows(p->b.gs, &p->b.st, id, names[0], t, rows, 64, err, sizeof err);
            if (n > 0)
                row_icons(p, rows, NULL, n, NULL);
            continue;
        }
        for (int k = 0; k < g_qc.nq; k++)
            if (g_qc.q[k].id == id && g_qc.q[k].n > 0) {
                g_icon_highlight = id == p->look_id;
                g_boost = boosted(&p->b.st, e);
                g_row_kind = g_qc.q[k].kind;
                row_icons(p, g_qc.q[k].rows, NULL, g_qc.q[k].n, NULL);
                g_row_kind = NULL;
                g_icon_highlight = g_boost = 0;
                if (id == p->look_id) {
                    /* what this attack alone will destroy (as the board is now) */
                    static GcState sim;
                    sim = p->b.st;
                    sim.grid_defense = 0; /* a preview never tells that a building will resist */
                    if (gc_queued_attack(&sim, id, g_qc.q[k].rows, g_qc.q[k].n) >= 0)
                        kill_icons(p, &sim);
                }
                for (int r = 0; r < g_qc.q[k].n && id == p->look_id; r++) {
                    const GcDamage *d = &g_qc.q[k].rows[r];
                    GcPoint q = { d->x, d->y };
                    if (gc_in_board(&p->b.st, q) && (d->damage != 0 || d->push != 4) && p->nlook_tiles < 16)
                        p->look_tiles[p->nlook_tiles++] = q;
                }
            }
    }
}

static int dir_of(GcPoint a, GcPoint b)
{
    return b.x > a.x ? 1 : b.x < a.x ? 3 : b.y > a.y ? 2 : 0;
}

/* the move path's pieces (PR_ICON_MOVE_*) */
static void route_icons(PrPlay *p, GcPoint from, const GcPoint *path, int n, int head)
{
    add_icon(p, from, PR_ICON_MOVE_CAP + dir_of(from, path[0]));
    for (int i = 0; i < n; i++) {
        GcPoint prev = i ? path[i - 1] : from;
        int in = dir_of(prev, path[i]);
        if (i == n - 1) {
            add_icon(p, path[i], head ? PR_ICON_MOVE_HEAD + in : PR_ICON_MOVE_CAP + (in + 2) % 4);
            break;
        }
        int a = (in + 2) % 4, b = dir_of(path[i], path[i + 1]); /* the sides it connects */
        int set = (1 << a) | (1 << b), icon;
        if (set == 0x5)
            icon = PR_ICON_MOVE_DU;
        else if (set == 0xA)
            icon = PR_ICON_MOVE_LR;
        else
            icon = PR_ICON_MOVE_CORNER + (set == 0x6 ? 0 : set == 0x9 ? 1 : set == 0x3 ? 2 : 3);
        add_icon(p, path[i], icon);
    }
}

static void path_icons(PrPlay *p)
{
    const GcPawn *m = p->sel >= 0 ? gc_pawn_find(&p->b.st, p->sel) : NULL;
    if (m && p->npath > 0)
        route_icons(p, m->pos, p->path, p->npath, 1);
}

/* the preview row moves a unit round a corner (AddMove along a path: Science_TC_Control) */
static int bent_move(const PrPlay *p, int r)
{
    GcPoint a = p->prev_rows[r].from, z = p->prev_rows[r].to;
    return p->prev_rows[r].moves && p->prev_fx[r].kind != GS_FX_LEAP && p->prev_fx[r].kind != GS_FX_TELEPORT &&
           gc_in_board(&p->b.st, a) && gc_in_board(&p->b.st, z) && a.x != z.x && a.y != z.y;
}

/* the game's kill icon on each unit that is alive in the state in play and
   destroyed in after (the previewed attack, or the queued attack of the
   enemy under the cursor) */
/* The health that the aim's bar shows for a unit that a push puts into a
   chasm, water, lava or onto a mine: only the hit's own loss (VM lab
   2026-12-26, statelab.py "V5|hole", "V5|lava", "V5|mine": 3 of 5 left after a
   hit of 2). -1: no such push. */
static int hit_health(const PrPlay *p, const GcPawn *q)
{
    static const int8_t dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    static GcState sim;
    static GcDamage still[sizeof p->prev_rows / sizeof p->prev_rows[0]];
    int goes = 0;
    for (int i = 0; i < p->nprev; i++) {
        still[i] = p->prev_rows[i];
        if (still[i].moves || still[i].push < 0 || still[i].push > 3)
            continue;
        GcPoint to = { (int8_t)(still[i].x + dx[still[i].push]), (int8_t)(still[i].y + dy[still[i].push]) };
        if (still[i].x == q->pos.x && still[i].y == q->pos.y && gc_in_board(&p->b.st, to) && !push_blocked(&p->b.st, to))
            goes = 1;
        still[i].push = -1;
    }
    if (!goes)
        return -1;
    sim = p->b.st;
    sim.death_count = 0;
    sim.grid_defense = 0;
    if (gc_mech_attack(&sim, p->sel, still, p->nprev) < 0)
        return -1;
    const GcPawn *z = gc_pawn_find(&sim, q->id);
    return z && !(z->flags & GC_PAWN_DEAD) && z->health > 0 ? z->health : 0;
}

static void kill_icons(PrPlay *p, const GcState *after)
{
    for (int i = 0; i < p->b.st.pawn_count; i++) {
        const GcPawn *q = &p->b.st.pawns[i];
        if (q->health <= 0 || (q->flags & GC_PAWN_DEAD) || !gc_in_board(&p->b.st, q->pos))
            continue;
        const GcPawn *r = NULL;
        for (int k = 0; k < after->pawn_count; k++)
            if (after->pawns[k].id == q->id)
                r = &after->pawns[k];
        /* The game marks a unit that an attack kills with a fully blinking
           health bar, not the skull (tester 2026-11-16: the skull is for
           deaths from the environment; ours shows it on deadly environment
           tiles). Every unit that loses health gets the blinking part. */
        int after_hp = !r || (r->flags & GC_PAWN_DEAD) ? 0 : r->health < 0 ? 0 : r->health;
        if (p->preview && after == &p->view && p->sel >= 0) {
            int hit = hit_health(p, q);
            after_hp = hit >= 0 ? hit : after_hp;
        }
        if (after_hp < q->health && p->nhp < 16 && !hidden_row(p, q->pos.x, q->pos.y)) {
            p->hp_ids[p->nhp] = q->id;
            p->hp_before[p->nhp] = q->health;
            p->hp_after[p->nhp] = (int16_t)after_hp;
            p->nhp++;
        }
    }
}

/* 1: a hidden row (bHide) changes the tile and no shown one: the game's aim
   shows nothing there (Shield Bash's preview, 2026-12-21); or rows without
   damage make water or a chasm of it: no number, outline or bar for the unit
   that will drown (preview recording 2026-12-22, Support_Waterdrill) */
static int hidden_row(const PrPlay *p, int x, int y)
{
    int hidden = 0;
    for (int k = 0; k < p->nprev; k++)
        if (p->prev_rows[k].x == x && p->prev_rows[k].y == y) {
            int sinks = (p->prev_rows[k].terrain == 3 || p->prev_rows[k].terrain == 9) && p->prev_rows[k].damage <= 0;
            if (hidden != 2 && !p->prev_fx[k].hide && !sinks)
                return 0;
            hidden = sinks ? 2 : 1;
        }
    return hidden;
}

/* A push that a row makes and that something blocks: 1: from (x, y), 2: into
   (x, y), 0: none. The aim shows the bump's star, no number and no red
   outline (preview recording 2026-12-21, Ranged_SmokeBlast) */
/* A row's damage or a bump on one of the tiles of a unit that has more than
   one (dam, train). The game (lab 2026-12-26, both tiles of each): the number
   and the shield are on the tile that is hit only; the outline is red when
   that is the unit's own tile, else it keeps the target area's orange. */
static int hit_on(const PrPlay *p, const GcPawn *a)
{
    for (int i = 0; i < p->nprev; i++)
        if (!p->prev_rows[i].moves && p->prev_rows[i].damage > 0 && gc_pawn_covers(a, (GcPoint){ p->prev_rows[i].x, p->prev_rows[i].y }))
            return 1;
    for (int k = -1; k < a->extra_count; k++)
        if (bumped(p, a->pos.x + (k < 0 ? 0 : a->extra[k].x), a->pos.y + (k < 0 ? 0 : a->extra[k].y)))
            return 1;
    return 0;
}

static int bumped(const PrPlay *p, int x, int y)
{
    static const int8_t dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    for (int k = 0; k < p->nprev; k++) {
        const GcDamage *w = &p->prev_rows[k];
        if (w->moves || w->push < 0 || w->push > 3)
            continue;
        int from = w->x == x && w->y == y, into = w->x + dx[w->push] == x && w->y + dy[w->push] == y;
        if (!from && !into)
            continue;
        const GcPawn *a = gc_pawn_at(&p->b.st, (GcPoint){ w->x, w->y });
        if (a && a->health > 0 && !(a->flags & GC_PAWN_UNPUSHABLE) &&
            push_blocked(&p->b.st, (GcPoint){ (int8_t)(w->x + dx[w->push]), (int8_t)(w->y + dy[w->push]) }))
            return from ? 1 : 2;
    }
    return 0;
}

/* 1: the previewed attack moves or removes the unit on (x, y) */
static int moved_from(const PrPlay *p, int x, int y)
{
    for (int i = 0; i < p->b.st.pawn_count; i++) {
        const GcPawn *a = &p->b.st.pawns[i];
        if (a->health <= 0 || a->pos.x != x || a->pos.y != y)
            continue;
        for (int k = 0; k < p->view.pawn_count; k++)
            if (p->view.pawns[k].id == a->id)
                return p->view.pawns[k].pos.x != x || p->view.pawns[k].pos.y != y;
        return 1;
    }
    return 0;
}

/* 1: the aimed attack pushes the aiming mech itself (the Rocket Fist): its
   yellow outline (preview recording 2026-12-21) */
static int own_push(const PrPlay *p)
{
    const GcPawn *m = gc_pawn_find((GcState *)&p->b.st, p->sel);
    for (int k = 0; m && p->preview && k < p->nprev; k++)
        if (p->prev_rows[k].x == m->pos.x && p->prev_rows[k].y == m->pos.y && p->prev_rows[k].push >= 0 && p->prev_rows[k].push <= 3 &&
            !p->prev_fx[k].hide)
            return 1;
    return 0;
}

/* 1: a tile a pull starts or ends on (no mark there) */
static int on_pull(const PrPlay *p, int x, int y)
{
    for (int k = 0; k < p->npulled; k++) {
        const GcPawn *o = NULL;
        for (int i = 0; i < p->shown.pawn_count; i++)
            if (p->shown.pawns[i].id == p->pulled_id[k])
                o = &p->shown.pawns[i];
        if ((p->pulled_from[k].x == x && p->pulled_from[k].y == y) || (o && o->pos.x == x && o->pos.y == y))
            return 1;
    }
    return 0;
}

static void update_marks(PrPlay *p)
{
    memset(p->marks, 0, sizeof p->marks);
    memset(p->danger, 0, sizeof p->danger);
    p->nqarc = 0;
    memset(p->icons, 0, sizeof p->icons);
    p->nlook_tiles = 0;
    p->nhp = 0;
    p->heal_mark = (GcPoint){ -1, -1 };
    int w = p->b.st.width;
    if (p->b.gs)
        queued_icons(p);
    if (p->preview) {
        g_icon_highlight = 1;
        g_boost = pr_play_boosted(p);
        row_icons(p, p->prev_rows, p->prev_fx, p->nprev, &p->view);
        g_boost = 0;
        kill_icons(p, &p->view);
        /* damage the rows do not name (a death explosion, a bump): its number
           where a building or a unit loses health */
        for (int y = 0; y < p->b.st.height; y++)
            for (int x = 0; x < p->b.st.width; x++) {
                int named = 0;
                for (int i = 0; i < p->nprev; i++)
                    named |= p->prev_rows[i].x == x && p->prev_rows[i].y == y && p->prev_rows[i].damage > 0;
                if (named || hidden_row(p, x, y) || bumped(p, x, y) || on_pull(p, x, y) || (p->mover.x == x && p->mover.y == y)) /* a mech that leaves: its damage is at its landing tile */
                    continue;
                const GcTile *t0 = gc_tile_c(&p->b.st, (GcPoint){ (int8_t)x, (int8_t)y });
                const GcTile *t1 = gc_tile_c(&p->view, (GcPoint){ (int8_t)x, (int8_t)y });
                int lost = (t0->flags & GC_TILE_BUILDING) && t1->health < t0->health ? t0->health - t1->health : 0;
                const GcPawn *a = gc_pawn_at(&p->b.st, (GcPoint){ (int8_t)x, (int8_t)y });
                if (a && a->health > 0 && !(a->extra_count > 0 && ((a->pos.x != x || a->pos.y != y) || hit_on(p, a)))) {
                    const GcPawn *b2 = gc_pawn_find(&p->view, a->id);
                    int hb = b2 && !(b2->flags & GC_PAWN_DEAD) ? (b2->health > 0 ? b2->health : 0) : 0;
                    if (a->health - hb > lost)
                        lost = a->health - hb;
                }
                if (lost > 0)
                    add_icon(p, (GcPoint){ (int8_t)x, (int8_t)y }, damage_icon(lost));
            }
        g_icon_highlight = 0;
        /* a charge (an attack that moves the mech in a line: Ramming
           Engines, the Titan Fist's Dash): the game draws the green route
           from the mech's tile to where it stops (VM video 2026-12-13
           11:28:15, Brute_Beetle; tester 2026-12-13: "an arrow along the path
           it will move"); ours: the move route's pieces */
        {
            const GcPawn *m0 = p->sel >= 0 ? gc_pawn_find(&p->b.st, p->sel) : NULL;
            /* the landing tile: the row that moves the mech (moves != 0, from its tile) */
            GcPoint to = { -1, -1 };
            int leaps = 0; /* a leap has its arc, no line */
            for (int r = 0; m0 && r < p->nprev; r++)
                if (p->prev_rows[r].moves && p->prev_rows[r].from.x == m0->pos.x && p->prev_rows[r].from.y == m0->pos.y) {
                    to = p->prev_rows[r].to;
                    leaps |= p->prev_fx[r].kind == GS_FX_LEAP || p->prev_fx[r].kind == GS_FX_TELEPORT; /* a teleport: no line either (Science_Swap) */
                }
            if (m0 && !leaps && gc_in_board(&p->b.st, to) && (to.x == m0->pos.x) != (to.y == m0->pos.y)) {
                int dx = (to.x > m0->pos.x) - (to.x < m0->pos.x), dy = (to.y > m0->pos.y) - (to.y < m0->pos.y);
                int d = dir_of(m0->pos, to);
                add_icon(p, m0->pos, PR_ICON_MOVE_CAP + d);
                GcPoint c = { (int8_t)(m0->pos.x + dx), (int8_t)(m0->pos.y + dy) };
                for (; c.x != to.x || c.y != to.y; c.x = (int8_t)(c.x + dx), c.y = (int8_t)(c.y + dy))
                    add_icon(p, c, dx ? PR_ICON_MOVE_LR : PR_ICON_MOVE_DU);
                /* no arrow head: the mech itself is drawn there */
                add_icon(p, to, PR_ICON_MOVE_CAP + (d + 2) % 4);
            }
            /* another unit that a row moves (the Grappling Hook's pull): the
               same line, the unit drawn at its landing tile (preview
               recording 2026-12-21, Brute_Grapple) */
            for (int r = 0; r < p->nprev; r++) {
                GcPoint a = p->prev_rows[r].from, z = p->prev_rows[r].to;
                if (bent_move(p, r)) { /* a walk (preview recording 2026-12-22, Science_TC_Control) */
                    GcPoint path[GC_BOARD_MAX * GC_BOARD_MAX];
                    for (int i = 0; i < p->b.st.pawn_count; i++) {
                        const GcPawn *q = &p->b.st.pawns[i];
                        if (q->health <= 0 || q->pos.x != a.x || q->pos.y != a.y)
                            continue;
                        int np = gc_move_path(&p->b.st, q->id, GC_BOARD_MAX * GC_BOARD_MAX, q->flags & GC_PAWN_FLYING ? 97 : 96, z,
                                              path, GC_BOARD_MAX * GC_BOARD_MAX);
                        if (np > 0)
                            route_icons(p, a, path, np, 0);
                        break;
                    }
                    continue;
                }
                if (!p->prev_rows[r].moves || p->prev_fx[r].kind == GS_FX_LEAP || p->prev_fx[r].kind == GS_FX_TELEPORT || (m0 && a.x == m0->pos.x && a.y == m0->pos.y) ||
                    !gc_in_board(&p->b.st, a) || !gc_in_board(&p->b.st, z) || (a.x == z.x) == (a.y == z.y))
                    continue;
                int dx = (z.x > a.x) - (z.x < a.x), dy = (z.y > a.y) - (z.y < a.y), d = dir_of(a, z);
                add_icon(p, a, PR_ICON_MOVE_CAP + d);
                for (GcPoint c = { (int8_t)(a.x + dx), (int8_t)(a.y + dy) }; c.x != z.x || c.y != z.y;
                     c.x = (int8_t)(c.x + dx), c.y = (int8_t)(c.y + dy))
                    add_icon(p, c, dx ? PR_ICON_MOVE_LR : PR_ICON_MOVE_DU);
                add_icon(p, z, PR_ICON_MOVE_CAP + (d + 2) % 4);
            }
            for (int r = 0; r < p->nprev; r++)
                if (p->prev_rows[r].moves && p->prev_fx[r].kind == GS_FX_LEAP)
                    add_icon(p, p->prev_rows[r].from, PR_ICON_LEAP + dir_of(p->prev_rows[r].from, p->prev_rows[r].to));
        }
        /* the shot's path (the game's preview: the dotted line of
           projectile_arrow_D on each tile between the mech and the target) */
        const GcPawn *sh = p->sel >= 0 ? gc_pawn_find(&p->b.st, p->sel) : NULL;
        /* the shot ends where its projectile row is (the Taurus Cannon flies
           on past the chosen tile to what it hits; tester 2026-11-11) */
        /* every projectile row has its own path (tester 2026-12-08: the
           Janus Cannon fires both ways; only the first shot had its path) */
        for (int shot = 0; sh && shot < p->nprev; shot++) {
            if (p->prev_fx[shot].kind != GS_FX_PROJECTILE || p->prev_fx[shot].hide_path)
                continue;
            /* a laser: its beam, not the dotted path (pr_play_beam; tester
               2026-12-11: the first dot showed as an off-centre "beam") */
            if (pr_beam_is_laser(p->prev_fx[shot].image))
                continue;
            GcPoint end = { p->prev_rows[shot].x, p->prev_rows[shot].y };
            /* a shot from another tile (the second leg of a Ricochet) */
            GcPoint s0 = gc_in_board(&p->b.st, p->prev_fx[shot].from) ? p->prev_fx[shot].from : sh->pos;
            if (!gc_in_board(&p->b.st, end) || (end.x == s0.x) == (end.y == s0.y))
                continue;
            int dx = (end.x > s0.x) - (end.x < s0.x), dy = (end.y > s0.y) - (end.y < s0.y);
            int d = dir_of(s0, end);
            if (s0.x + dx == end.x && s0.y + dy == end.y)
                add_icon(p, end, PR_ICON_PROJ_NEAR + d);
            for (GcPoint c = { (int8_t)(s0.x + dx), (int8_t)(s0.y + dy) }; c.x != end.x || c.y != end.y;
                 c.x = (int8_t)(c.x + dx), c.y = (int8_t)(c.y + dy)) {
                int turn = 0; /* the tile where the shot turns: no dots (preview recording 2026-12-21, Brute_TC_GuidedMissile) */
                for (int r = 0; r < p->nprev; r++)
                    turn |= p->prev_fx[r].kind == GS_FX_PROJECTILE && p->prev_fx[r].from.x == c.x && p->prev_fx[r].from.y == c.y;
                if (!turn)
                    add_icon(p, c, PR_ICON_PROJ + d);
            }
        }
    }
    path_icons(p);
    /* the tiles the queued enemy attacks will hit (the game's red tiles):
       under the other marks */
    if (p->b.gs) {
        GcPoint tg[64];
        int skipped = 0;
        char err[160];
        int n;
        queued_refresh(p);
        if (g_qc.valid) {
            n = g_qc.ntg;
            skipped = g_qc.skipped;
            memcpy(tg, g_qc.tg, sizeof tg);
            snprintf(err, sizeof err, "%s", g_qc.err);
        } else
            n = gs_targeted_from_queue(p->b.gs, unsmoked(&p->b.st), tg, 64, &skipped, err, sizeof err);
        if (any_flipped(p)) { /* the aim that turns attacks round: without them */
            static GcState c;
            c = *unsmoked(&p->b.st);
            for (int i = 0; i < c.pawn_count; i++)
                if (flipped(p, c.pawns[i].pos))
                    c.pawns[i].flags &= ~(uint32_t)GC_PAWN_QUEUED;
            n = gs_targeted_from_queue(p->b.gs, &c, tg, 64, &skipped, err, sizeof err);
        }
        if (n < 0) { /* log each new script error once (they repeat every frame) */
            static char last[160];
            if (strcmp(last, err) != 0) {
                snprintf(last, sizeof last, "%s", err);
                fprintf(stderr, "queued target marks: %s\n", err);
            }
        }
        for (int i = 0; i < n; i++) {
            /* a tile that the attacks only push has a box, no stripes (Bouncer, Moth, the Starfish leader: End Turn pictures 2026-12-27) */
            int push = 0, other = 0;
            for (int k = 0; k < g_qc.nq && g_qc.valid; k++)
                for (int r = 0; r < g_qc.q[k].n; r++)
                    if (g_qc.q[k].rows[r].x == tg[i].x && g_qc.q[k].rows[r].y == tg[i].y && g_qc.q[k].kind[r])
                        g_qc.q[k].kind[r] == PR_DANGER_PUSH ? push++ : other++;
            if (push && !other)
                continue;
            p->marks[tg[i].y * w + tg[i].x] = PR_MARK_DANGER;
            p->danger[tg[i].y * w + tg[i].x] = 1;
        }
        /* the tiles that an attack only changes (fire, a unit made there) and
           those with a hidden icon (the Blob's own tile): still audit 2026-12-22 */
        for (int k = 0; k < g_qc.nq && g_qc.valid; k++) {
            const GcPawn *e = gc_pawn_find(&p->b.st, g_qc.q[k].id);
            if (!e || flipped(p, e->pos))
                continue;
            for (int r = 0; r < g_qc.q[k].n; r++) {
                GcPoint q = { g_qc.q[k].rows[r].x, g_qc.q[k].rows[r].y };
                if (!g_qc.q[k].kind[r] || g_qc.q[k].kind[r] == PR_DANGER_PUSH || !gc_in_board(&p->b.st, q))
                    continue;
                int at = q.y * w + q.x, hit = 0;
                for (int k2 = 0; k2 < g_qc.nq; k2++) /* the strongest kind on the tile */
                    for (int r2 = 0; r2 < g_qc.q[k2].n; r2++)
                        if (g_qc.q[k2].kind[r2] && g_qc.q[k2].rows[r2].x == q.x && g_qc.q[k2].rows[r2].y == q.y &&
                            (!hit || g_qc.q[k2].kind[r2] < hit))
                            hit = g_qc.q[k2].kind[r2];
                if (p->marks[at] == PR_MARK_NONE)
                    p->marks[at] = PR_MARK_DANGER;
                p->danger[at] = (uint8_t)hit;
            }
        }
    }
    /* the selected enemy: its move range in green, its tile outlined in red */
    if (p->range_id >= 0) {
        const GcPawn *e = gc_pawn_find(&p->b.st, p->range_id);
        for (int i = 0; i < p->look_reach.count; i++) {
            GcPoint q = p->look_reach.tiles[i];
            p->marks[q.y * w + q.x] = PR_MARK_REACH;
        }
        if (e && gc_in_board(&p->b.st, e->pos))
            p->marks[e->pos.y * w + e->pos.x] = PR_MARK_ENEMY;
    }
    const GcPawn *m = p->sel >= 0 ? gc_pawn_find(&p->b.st, p->sel) : NULL;
    if (!m && p->own_id >= 0 && p->range_id < 0) {
        const GcPawn *e = gc_pawn_find(&p->b.st, p->own_id);
        for (int i = 0; e && i < p->look_reach.count; i++) {
            GcPoint q = p->look_reach.tiles[i];
            if (q.x != e->pos.x || q.y != e->pos.y)
                p->marks[q.y * w + q.x] = PR_MARK_REACH;
        }
    }
    if (!m)
        return;
    if (p->weapon >= 0) {
        for (int i = 0; i < p->narea; i++)
            if (gc_in_board(&p->b.st, p->area[i]))
                p->marks[p->area[i].y * w + p->area[i].x] = p->first.x >= 0 ? PR_MARK_TARGET2 : PR_MARK_TARGET;
        /* the cursor on a two-click weapon's first tile: the second area shows
           at once, beside the first (video 2026-12-22 21:39:58) */
        for (int i = 0; p->first.x < 0 && p->preview && i < p->narea2; i++)
            if (gc_in_board(&p->b.st, p->area2[i]) && p->marks[p->area2[i].y * w + p->area2[i].x] == PR_MARK_NONE)
                p->marks[p->area2[i].y * w + p->area2[i].x] = PR_MARK_TARGET2;
        /* a two-click weapon's first tile stays marked while the second is
           picked: yellow (video 2026-12-22 21:40:00) */
        if (p->first.x >= 0 && gc_in_board(&p->b.st, p->first))
            p->marks[p->first.y * w + p->first.x] = PR_MARK_FIRST;
    } else if (!has_moved(p, p->sel)) {
        for (int i = 0; i < p->reach.count; i++)
            p->marks[p->reach.tiles[i].y * w + p->reach.tiles[i].x] = PR_MARK_RANGE;
    }
    if (p->preview) {
        /* every tile of the attack's rows: yellow where it changes something,
           grey where it does not (tester 2026-11-16: the artillery shows its
           four side tiles always; the game's own colours, not measured) */
        for (int i = 0; i < p->nprev; i++) {
            GcPoint q = { p->prev_rows[i].x, p->prev_rows[i].y };
            /* only where nothing else is marked: an enemy's target stripes
               stay */
            if (gc_in_board(&p->b.st, q) && p->marks[q.y * w + q.x] == PR_MARK_NONE)
                p->marks[q.y * w + q.x] = PR_MARK_NOEFFECT;
        }
        for (int y = 0; y < p->b.st.height; y++)
            for (int x = 0; x < w; x++)
                if (pr_anim_tile_changed(&p->b.st, &p->view, x, y) && !(p->mover.x == x && p->mover.y == y) &&
                    !(p->landing.x == x && p->landing.y == y) && !on_pull(p, x, y) && !hidden_row(p, x, y)) {
                    const GcTile *t0 = &p->b.st.tiles[y * w + x], *t1 = &p->view.tiles[y * w + x];
                    int broken = (t0->flags & GC_TILE_BUILDING) && t1->health < t0->health;
                    if (bumped(p, x, y) == 2) { /* the star only; a building's bolts, the lost one pulses (VM lab 2026-12-26) */
                        int lost = t0->health - (t1->health > 0 ? t1->health : 0);
                        if (broken)
                            add_icon(p, (GcPoint){ (int8_t)x, (int8_t)y }, PR_ICON_POWER + (lost > 4 ? 4 : lost) - 1);
                        continue;
                    }
                    if (!broken && !moved_from(p, x, y) && !bumped(p, x, y)) { /* fire, smoke, ice, a shield alone: the icon, a unit's grey outline */
                        int hurt = 0; /* a damage row: the red outline, no marker */
                        for (int i = 0; i < p->nprev; i++)
                            hurt |= !p->prev_rows[i].moves && !p->prev_fx[i].hide && p->prev_rows[i].damage > 0 &&
                                    p->prev_rows[i].damage != 500 && p->prev_rows[i].x == x && p->prev_rows[i].y == y;
                        for (int i = 0; !hurt && i < p->b.st.pawn_count; i++) /* the dam's other tile is hit */
                            hurt = p->b.st.pawns[i].extra_count > 0 && gc_pawn_covers(&p->b.st.pawns[i], (GcPoint){ (int8_t)x, (int8_t)y }) && hit_on(p, &p->b.st.pawns[i]);
                        for (int i = 0; !hurt && i < p->b.st.pawn_count; i++)
                            if (p->b.st.pawns[i].health > 0 && p->b.st.pawns[i].pos.x == x && p->b.st.pawns[i].pos.y == y) {
                                add_icon(p, (GcPoint){ (int8_t)x, (int8_t)y }, PR_ICON_STATUS);
                                break;
                            }
                        continue;
                    }
                    p->marks[y * w + x] = broken ? PR_MARK_HURT : PR_MARK_PUSHED;
                    if (broken) {
                        int lost = t0->health - (t1->health > 0 ? t1->health : 0);
                        add_icon(p, (GcPoint){ (int8_t)x, (int8_t)y }, PR_ICON_POWER + (lost > 4 ? 4 : lost) - 1);
                    }
                }
        for (int i = 0; i < p->nprev; i++) { /* a unit whose attack turns round: the yellow outline (Support_Confuse) */
            GcPoint q = { p->prev_rows[i].x, p->prev_rows[i].y };
            const GcPawn *u = p->prev_rows[i].push == 6 && !p->prev_rows[i].moves && gc_in_board(&p->b.st, q) ? gc_pawn_at(&p->b.st, q) : NULL;
            if (u && u->health > 0)
                p->marks[q.y * w + q.x] = PR_MARK_PUSHED;
        }
        /* a row's damage: the red fill, on an empty tile too */
        for (int i = 0; i < p->nprev; i++) {
            GcPoint q = { p->prev_rows[i].x, p->prev_rows[i].y };
            if (!p->prev_rows[i].moves && !p->prev_fx[i].hide && p->prev_rows[i].damage > 0 && p->prev_rows[i].damage != 500 &&
                gc_in_board(&p->b.st, q))
                p->marks[q.y * w + q.x] = (q.x == p->landing.x && q.y == p->landing.y) || on_pull(p, q.x, q.y) ? PR_MARK_HURT_SELF : PR_MARK_HURT;
        }
        /* the attacker hurts itself, then moves (preview recording 2026-12-22,
           Brute_KickBack): its ghost has no outline, the mech where it lands
           has the red one */
        if (gc_in_board(&p->b.st, p->mover) && gc_in_board(&p->b.st, p->landing) &&
            (p->mover.x != p->landing.x || p->mover.y != p->landing.y) &&
            p->marks[p->mover.y * w + p->mover.x] == PR_MARK_HURT) {
            p->marks[p->mover.y * w + p->mover.x] = PR_MARK_HURT_SELF;
            if (p->marks[p->landing.y * w + p->landing.x] == PR_MARK_NONE || p->marks[p->landing.y * w + p->landing.x] == PR_MARK_TARGET || p->marks[p->landing.y * w + p->landing.x] == PR_MARK_TARGET2 ||
                p->marks[p->landing.y * w + p->landing.x] == PR_MARK_FIRST)
                p->marks[p->landing.y * w + p->landing.x] = PR_MARK_HURT_UNIT;
        }
        for (int i = 0; i < p->b.st.pawn_count; i++) { /* damage that no row names (a bump, a blast) */
            const GcPawn *a = &p->b.st.pawns[i], *z = gc_pawn_find(&p->view, a->id);
            if (a->health > 0 && gc_in_board(&p->b.st, a->pos) && a->id != p->sel && !hidden_row(p, a->pos.x, a->pos.y) &&
                !on_pull(p, a->pos.x, a->pos.y) && !bumped(p, a->pos.x, a->pos.y) && !(a->extra_count > 0 && hit_on(p, a)) && (!z || z->health < a->health))
                p->marks[a->pos.y * w + a->pos.x] = PR_MARK_HURT;
        }
        /* pink, not red, where the player's own unit or a building takes it */
        for (int y = 0; y < p->b.st.height; y++)
            for (int x = 0; x < w; x++) {
                uint8_t *k = &p->marks[y * w + x];
                const GcTile *t = &p->b.st.tiles[y * w + x];
                int own = (t->flags & GC_TILE_BUILDING) && t->health > 0;
                if (*k != PR_MARK_HURT && *k != PR_MARK_HURT_SELF)
                    continue;
                for (int i = 0; i < p->b.st.pawn_count; i++)
                    own |= p->b.st.pawns[i].team == GC_TEAM_PLAYER && p->b.st.pawns[i].health > 0 && gc_pawn_covers(&p->b.st.pawns[i], (GcPoint){ (int8_t)x, (int8_t)y });
                if (own)
                    *k = *k == PR_MARK_HURT ? PR_MARK_HURT_OWN : PR_MARK_HURT_OWN_SELF;
            }
        /* DAMAGE_DEATH rows: as any damage, with the skull (preview recording
           2026-12-21, Support_Destruct; was the dark red of the acting enemy) */
    }
    /* the selected mech's green tile outline, while it aims too (the game's
       battle clips 2026-12-19; tester 2026-11-16: no yellow box); a preview
       that damages or repairs its own tile keeps that mark */
    if (gc_in_board(&p->b.st, m->pos) &&
        (p->weapon < 0 || p->marks[m->pos.y * w + m->pos.x] == PR_MARK_NONE ||
         p->marks[m->pos.y * w + m->pos.x] == PR_MARK_NOEFFECT ||
         (p->marks[m->pos.y * w + m->pos.x] == PR_MARK_PUSHED && !own_push(p))))
        p->marks[m->pos.y * w + m->pos.x] = PR_MARK_SELECTED;
    else if (gc_in_board(&p->b.st, m->pos) && p->marks[m->pos.y * w + m->pos.x] == PR_MARK_TARGET)
        p->marks[m->pos.y * w + m->pos.x] = PR_MARK_REPAIR; /* its own tile is a target (Repulse): the green edge on the orange (VM lab 2026-12-26) */
    if (p->preview && gc_in_board(&p->b.st, p->heal_mark))
        p->marks[p->heal_mark.y * w + p->heal_mark.x] =
            p->heal_mark.x == m->pos.x && p->heal_mark.y == m->pos.y && p->weapon >= 0 && pr_play_is_repair(p->weapons[p->weapon]) ? PR_MARK_REPAIR : PR_MARK_HEAL;
}

static PrPlay g_qview; /* the last pr_play_queued_view (its arcs: pr_play_queued_arcs) */

const PrPlay *pr_play_queued_arcs(void) { return &g_qview; }

void pr_play_queued_view(const PrPlay *p, const GcState *st, uint8_t *marks, PrIcon (*icons)[PR_ICON_SLOTS], int32_t acting, const uint8_t *dmg)
{
#define tmp g_qview
    tmp = *p;
    tmp.b.st = *st;
    tmp.sel = -1;
    tmp.weapon = -1;
    tmp.preview = 0;
    tmp.range_id = -1;
    tmp.look_id = acting;
    tmp.own_id = -1;
    tmp.nprev = tmp.npulled = 0;
    g_tele = acting >= 0;
    update_marks(&tmp);
    g_tele = 0;
    for (int k = 0; acting >= 0 && k < st->width * st->height; k++) {
        if (!dmg[k])
            continue;
        GcPoint q = { (int8_t)(k % st->width), (int8_t)(k / st->width) };
        const GcTile *t = &st->tiles[k];
        const GcPawn *u = gc_pawn_at(&tmp.b.st, q);
        int house = (t->flags & GC_TILE_BUILDING) && t->health > 0;
        tmp.marks[k] = house || (u && u->health > 0 && u->team == GC_TEAM_PLAYER) ? PR_MARK_HURT_OWN : PR_MARK_HURT;
        if (house && !(t->flags & (GC_TILE_SHIELD | GC_TILE_FROZEN))) {
            int lost = dmg[k] < t->health ? dmg[k] : t->health;
            add_icon(&tmp, q, PR_ICON_POWER + (lost > 4 ? 4 : lost) - 1);
        }
        g_icon_highlight = 1; /* the number, where the rows gave none */
        add_damage(&tmp, q, dmg[k]);
        g_icon_highlight = 0;
    }
    memcpy(marks, tmp.marks, sizeof tmp.marks);
    memcpy(icons, tmp.icons, sizeof tmp.icons);
#undef tmp
}

static void load_weapons(PrPlay *p, int32_t id) { p->nweapons = gs_battle_weapons(&p->b, id, p->weapons); }

static void select_mech(PrPlay *p, const GcPawn *m)
{
    p->range_id = -1;
    p->sel = m->id;
    p->last_sel = m->id + 1; /* the cycle goes on from it after an action clears sel */
    p->weapon = -1;
    load_weapons(p, m->id);
    snprintf(p->msg, sizeof p->msg, "%s", m->type);
    if (gs_battle_reach(&p->b, m->id, &p->reach, &p->move_speed, &p->move_prof) != GS_BATTLE_OK) {
        /* the script's error to the log, a short line on the screen (tester
           2026-12-16: "a long string of code at the bottom ... the swap mech
           ... wasn't able to move") */
        fprintf(stderr, "reach of %ld %s: %s\n", (long)m->id, m->type, p->b.msg);
        snprintf(p->msg, sizeof p->msg, "CANNOT MOVE");
    }
}

void pr_play_begin(PrPlay *p, GsScript *gs, const GcState *st)
{
    if (p->b.gs != gs || p->b.turn_snap == 0) { /* first use (a zeroed struct), or other scripts */
        /* keep the equipment and the battle's fields across turns */
        GsBattle keep = p->b;
        gs_battle_init(&p->b, gs, st);
        if (keep.gs == gs || keep.gs == NULL) {
            memcpy(p->b.equip, keep.equip, sizeof keep.equip);
            p->b.nequip = keep.nequip;
            p->b.resets_used = keep.resets_used;
            memcpy(p->b.xp, keep.xp, sizeof keep.xp);
            memcpy(p->b.xp_start, keep.xp, sizeof keep.xp);
            memcpy(p->b.mission, keep.mission, sizeof keep.mission);
            if (keep.gs == gs) {
                p->b.ai_seed = keep.ai_seed;
                p->b.turn_limit = keep.turn_limit;
                p->b.pod_state = keep.pod_state;
                p->b.pod_track = keep.pod_track;
            }
        }
    } else {
        gs_battle_begin_turn(&p->b, st);
    }
    p->sel = -1;
    p->weapon = -1;
    p->nmade = 0;
    p->narea = 0;
    p->reach.count = 0;
    p->look_id = p->range_id = p->own_id = -1;
    p->confirm_end = 0;
    p->confirm_reset = 0;
    p->preview = 0;
    p->npath = 0;
    snprintf(p->msg, sizeof p->msg, "YOUR TURN");
    update_marks(p);
}

void pr_play_equip(PrPlay *p, int32_t id, const char *w1, const char *w2) { gs_battle_equip(&p->b, id, w1, w2); }

/* the repair button's skill: Skill_Repair, a pilot's Skill_Repair_Power or
   the Mantis pilots' Skill_Repair_Punch */
int pr_play_is_repair(const char *weapon) { return strncmp(weapon, "Skill_Repair", 12) == 0; }

/* the index of the n-th weapon (0 first) that is not the repair skill */
static int first_weapon(const PrPlay *p, int n)
{
    for (int i = 0; i < p->nweapons; i++)
        if (!pr_play_is_repair(p->weapons[i]) && n-- == 0)
            return i;
    return p->nweapons; /* none: choose_weapon says so */
}

static int choose_weapon(PrPlay *p, int k)
{
    char err[160];
    if (p->sel < 0)
        return PR_PLAY_NONE;
    if (k >= p->nweapons) {
        snprintf(p->msg, sizeof p->msg, "NO WEAPON %d", k + 1);
        return PR_PLAY_CHANGED;
    }
    if (p->weapons[k][0] == '~') { /* the game: shown greyed, not usable */
        const char *w = p->weapons[k] + 1; /* '~': no power, or a Limited weapon that is spent */
        snprintf(p->msg, sizeof p->msg, "%.120s: %s", w, gs_battle_uses(&p->b, p->sel, w) == 0 ? "NO USES LEFT" : "NOT POWERED");
        return PR_PLAY_CHANGED;
    }
    /* a passive (Passive_*: Flame Shielding, ...) is not fired (tester
       2026-12-16: R2 on Flame Shielding armed it, "A: FIRE" and a range) */
    if (strncmp(p->weapons[k], "Passive_", 8) == 0) {
        snprintf(p->msg, sizeof p->msg, "PASSIVE");
        return PR_PLAY_CHANGED;
    }
    if (gs_battle_can_use(&p->b, p->sel, p->weapons[k]) != GS_BATTLE_OK) {
        snprintf(p->msg, sizeof p->msg, "%s", p->b.msg);
        return PR_PLAY_CHANGED;
    }
    int n = gs_target_area(p->b.gs, &p->b.st, p->sel, p->weapons[k], p->area, GC_BOARD_MAX * GC_BOARD_MAX, err, sizeof err);
    if (n < 0) {
        fprintf(stderr, "target area of %s: %s\n", p->weapons[k], err);
        snprintf(p->msg, sizeof p->msg, "%.120s: NO TARGETS", p->weapons[k]);
        return PR_PLAY_CHANGED;
    }
    p->weapon = k;
    p->narea = n;
    p->first = (GcPoint){ -1, -1 };
    snprintf(p->msg, sizeof p->msg, "%.120s: A ON A TARGET TILE, B BACK", p->weapons[k]);
    return PR_PLAY_CHANGED;
}

static int press_a(PrPlay *p, GcPoint c)
{
    const GcPawn *at = pawn_at(&p->b.st, c);
    if (p->sel >= 0 && p->weapon >= 0) {
        int in = 0;
        for (int i = 0; i < p->narea; i++)
            in |= p->area[i].x == c.x && p->area[i].y == c.y;
        if (!in)
            return PR_PLAY_NONE;
        /* a two-click weapon (the Advanced Edition's TwoClick): the first A
           picks the first tile, the area becomes the second tiles
           (GetSecondTargetArea), the second A fires GetFinalEffect */
        GcPoint second = { -1, -1 };
        if (p->first.x < 0) {
            static GcPoint a2[GC_BOARD_MAX * GC_BOARD_MAX];
            int n2 = gs_battle_second_area(&p->b, p->sel, p->weapons[p->weapon], c, a2, GC_BOARD_MAX * GC_BOARD_MAX);
            if (n2 > 0) {
                p->first = c;
                memcpy(p->area, a2, (size_t)n2 * sizeof a2[0]);
                p->narea = n2;
                p->preview = 0;
                snprintf(p->msg, sizeof p->msg, "%.120s: A ON A SECOND TILE, B BACK", p->weapons[p->weapon]);
                update_marks(p);
                return PR_PLAY_CHANGED;
            }
        } else {
            second = c;
            c = p->first;
        }
        GcDamage *rows = p->fired_rows;
        const GcPawn *shooter = gc_pawn_find(&p->b.st, p->sel);
        g_nhook = 0;
        p->b.hook_step = p->anim ? hook_step : NULL; /* the mission's own effects after it (the dam's flood) */
        p->b.hook_ctx = NULL;
        p->fired_from = shooter ? shooter->pos : c;
        static GcState before;
        int n = 0;
        int r = gs_battle_attack2(&p->b, p->sel, p->weapons[p->weapon], c, second, rows, p->fired_fx, 256, &n, &before);
        p->b.hook_step = NULL;
        p->nfired = n;
        p->fire_count++;
        if (r != GS_BATTLE_OK) {
            snprintf(p->msg, sizeof p->msg, "%s", p->b.msg);
            return PR_PLAY_CHANGED;
        }
        snprintf(p->msg, sizeof p->msg, "%.120s: ATTACK DONE (%d EFFECT ROWS)", p->weapons[p->weapon], n);
        p->fired_ok++;
        p->fired_before = &before;
        p->fired_id = p->sel;
        for (int i = 0; i < p->b.st.pawn_count; i++) { /* a unit to play that this shot made is the next one of the cycle */
            const GcPawn *m = &p->b.st.pawns[i];
            if (p->nmade < (int)(sizeof p->made / sizeof p->made[0]) && !(m->flags & GC_PAWN_MECH) && controllable(m) && !gc_pawn_find(&before, m->id))
                p->made[p->nmade++] = m->id;
        }
        snprintf(p->fired_weapon, sizeof p->fired_weapon, "%s", p->weapons[p->weapon]);
        if (p->anim) {
            int n0 = p->anim->n;
            /* the attack up to the mission's own effects, then those with
               their delays (tester 2026-12-03: "the destroy dam effect feels
               too abrupt"; the game's Mission_Dam floods row by row, 0.3 s
               apart, each tile bouncing) */
            const GcState *upto = g_nhook ? &g_hook[0].before : &p->b.st;
            char launch[64] = "", hit[64] = ""; /* M4: the weapon's own sounds */
            gs_table_string(p->b.gs, p->fired_weapon, "LaunchSound", launch, sizeof launch);
            gs_table_string(p->b.gs, p->fired_weapon, "ImpactSound", hit, sizeof hit);
            pr_anim_weapon_sounds(launch, hit);
            pr_anim_attack_fx(p->anim, &before, upto, p->fired_from, rows, p->fired_fx, n);
            const GcPawn *mb = gc_pawn_find(&before, p->fired_id), *ma = gc_pawn_find((GcState *)upto, p->fired_id);
            int was = mb ? mb->health : 0, full = ma ? ma->health : 0;
            if (upto->leeched > 0) /* the nanobots' heal comes when the attack has ended (video 1335_002 at 150.7 s) */
                for (int k = n0; k < p->anim->n; k++) {
                    GcPawn *me = gc_pawn_find(&p->anim->f[k].st, p->fired_id);
                    if (me && me->health == full && was != full && full > upto->leeched) /* not the frames before the hit */
                        me->health = (int16_t)(me->health - upto->leeched);
                }
            GsDeathShell sh[8];
            pr_anim_death_shells(p->anim, &before, upto, n0, sh, gs_death_shells(sh, 8)); /* the Goo boss's split */
            for (int h = 0; h < g_nhook; h++)
                pr_anim_attack_fx(p->anim, &g_hook[h].before, &g_hook[h].after, (GcPoint){ -1, -1 }, g_hook[h].rows,
                                  g_hook[h].fx, g_hook[h].n);
        }
        /* a mech with an action left (Sidestep, Post_Move, Double_Shot) stays
           selected (VM lab 2026-12-26, w1_shot, q0_shot, q1_shot) */
        const GcPawn *still = gc_pawn_find(&p->b.st, p->sel);
        p->sel = -1;
        p->weapon = -1;
        if (still && controllable(still) && (still->flags & GC_PAWN_ACTIVE))
            select_mech(p, still);
        return PR_PLAY_CHANGED;
    }
    if (p->sel >= 0 && !has_moved(p, p->sel) && gc_point_set_has(&p->reach, c)) {
        if (gs_battle_move(&p->b, p->sel, c) != GS_BATTLE_OK) {
            snprintf(p->msg, sizeof p->msg, "%s", p->b.msg);
            return PR_PLAY_CHANGED;
        }
        if (p->anim) {
            GcPoint path[GC_BOARD_MAX * GC_BOARD_MAX];
            int np = gc_move_path(&p->b.undo, p->sel, p->move_speed, p->move_prof, c, path, GC_BOARD_MAX * GC_BOARD_MAX);
            pr_anim_move_path(p->anim, &p->b.undo, p->sel, path, np, c);
            pr_anim_items(p->anim, &p->b.undo, &p->b.st);
            pr_anim_warps(p->anim, &p->b.st); /* TP1 */
            pr_anim_mends(p->anim, &p->b.undo, &p->b.st);
        }
        snprintf(p->msg, sizeof p->msg, "MOVED. R2: WEAPON, L2: UNDO");
        return PR_PLAY_CHANGED;
    }
    if (at && at->team == GC_TEAM_ENEMY && at->health > 0 && !(p->sel >= 0 && p->weapon >= 0)) {
        /* A on an enemy selects it: its move range shows (the game's Select Unit) */
        p->sel = -1;
        if (gs_battle_reach(&p->b, at->id, &p->look_reach, NULL, NULL) == GS_BATTLE_OK) {
            p->range_id = at->id;
            snprintf(p->msg, sizeof p->msg, "%.120s: MOVE RANGE. B BACK", at->type);
        } else
            snprintf(p->msg, sizeof p->msg, "%s", p->b.msg);
        return PR_PLAY_CHANGED;
    }
    if (at && controllable(at)) {
        if (!(at->flags & GC_PAWN_ACTIVE)) {
            snprintf(p->msg, sizeof p->msg, "%s HAS ACTED", at->type);
            return PR_PLAY_CHANGED;
        }
        select_mech(p, at);
        return PR_PLAY_CHANGED;
    }
    if (p->sel >= 0 && !has_moved(p, p->sel)) { /* any other tile: the mech is no more selected; one that has moved stays selected (VM lab 2026-12-26: a building; a road and a mountain) */
        p->sel = -1;
        return PR_PLAY_CHANGED;
    }
    return PR_PLAY_NONE;
}

int pr_play_button(PrPlay *p, int button, GcPoint cursor)
{
    int r = PR_PLAY_NONE;
    p->own_id = -1; /* asked again at the next hover: the button can change the board */
    /* the game's controller scheme (docs/research/controls.md, measured
       2026-11-11 with a virtual Xbox controller): Y End Turn, RT (R2) weapon
       1, X Repair, LT (L2) Undo Move, View (Select) Reset Turn; R1 weapon 2:
       PROVISIONAL (not shown: the measured mech had one weapon). Start stays
       an End Turn too. */
    /* tester 2026-12-02: the game's buttons by place, not by letter (the
       Xbox Y is the top button, the Miyoo's top button is X): X End Turn,
       Y Repair */
    if (button != GP_START && button != GP_X)
        p->confirm_end = 0;
    if (button != GP_SELECT)
        p->confirm_reset = 0;
    p->preview = 0;
    p->npath = 0;
    switch (button) {
    case GP_A: r = press_a(p, cursor); break;
    case GP_B:
        if (p->weapon >= 0 && p->first.x >= 0)
            choose_weapon(p, p->weapon); /* back to the first tiles */
        else if (p->weapon >= 0)
            p->weapon = -1;
        else if (p->sel >= 0)
            p->sel = -1;
        else
            p->range_id = -1; /* the selected enemy */
        r = PR_PLAY_CHANGED;
        break;
    /* tester 2026-11-18: R1 weapon 1, R2 weapon 2 (the game: RT weapon 1, RB
       weapon 2; the R1 tap comes from the viewer at the release: R1 held is
       the objectives panel) */
    case GP_R1:
    case GP_R2: {
        int slot = button == GP_R1 ? 0 : 1, k = first_weapon(p, slot);
        if (p->sel >= 0 && k >= p->nweapons) {
            snprintf(p->msg, sizeof p->msg, "NO WEAPON %d", slot + 1);
            r = PR_PLAY_CHANGED;
        } else
            r = choose_weapon(p, k);
        break;
    }
    case GP_Y: { /* repair: the Skill_Repair entry of the mech's skills */
        int k = -1;
        for (int i = 0; i < p->nweapons; i++)
            if (pr_play_is_repair(p->weapons[i]))
                k = i;
        if (p->sel >= 0 && k < 0)
            snprintf(p->msg, sizeof p->msg, "NO REPAIR");
        /* Y again confirms the repair (tester 2026-11-16: once shows it,
           again does it): as A on the mech's own tile */
        const GcPawn *self = p->sel >= 0 ? gc_pawn_find(&p->b.st, p->sel) : NULL;
        if (k >= 0 && p->weapon == k && self && strcmp(p->weapons[k], "Skill_Repair_Punch") != 0) {
            r = press_a(p, self->pos);
            break;
        }
        r = k >= 0 ? choose_weapon(p, k) : PR_PLAY_CHANGED;
        break;
    }
    case GP_SELECT: /* Reset Turn: back to the turn's start, once per battle */
        if (p->b.resets_used >= (p->b.resets_max > 0 ? p->b.resets_max : 1))
            snprintf(p->msg, sizeof p->msg, "RESET USED");
        else if (!gs_battle_can_reset(&p->b)) /* a move without an undo can be reset too */
            snprintf(p->msg, sizeof p->msg, "NOTHING TO RESET");
        else if (!p->confirm_reset) {
            p->confirm_reset = 1;
            snprintf(p->msg, sizeof p->msg, "RESET TURN? PRESS SELECT AGAIN");
        } else {
            p->confirm_reset = 0;
            gs_battle_reset(&p->b);
            p->sel = -1;
            p->weapon = -1;
            snprintf(p->msg, sizeof p->msg, "TURN RESET");
        }
        r = PR_PLAY_CHANGED;
        break;
    case GP_L2:
        if (p->b.undo_id >= 0 || p->b.nundo > 0) {
            /* the selected mech's move when it has one (any move since the
               last attack), else the last move */
            int32_t uid = p->sel >= 0 ? gs_battle_undo_mech(&p->b, p->sel) : -1;
            if (uid < 0)
                uid = gs_battle_undo(&p->b);
            /* it stays selected when it was; else no unit is selected (VM lab 2026-12-26) */
            const GcPawn *m = uid >= 0 && uid == p->sel ? gc_pawn_find(&p->b.st, uid) : NULL;
            if (m)
                select_mech(p, m);
            else if (uid >= 0)
                p->sel = p->weapon = -1;
            snprintf(p->msg, sizeof p->msg, "MOVE UNDONE");
            r = PR_PLAY_CHANGED;
        }
        break;
    case GP_START:
    case GP_X:
        if (p->confirm_end) {
            p->confirm_end = 0;
            p->sel = -1;
            p->weapon = -1;
            update_marks(p);
            return PR_PLAY_END_TURN;
        }
        {
            /* a mech that can still act: the first press only arms End Turn
               (the button blinks, the viewer); none left: one press, as the
               game (tester 2026-11-17: "something more subtle"; the game has
               no confirmation, bursts 213506_5 and 213528_6) */
            int can_act = 0;
            for (int i = 0; i < p->b.st.pawn_count; i++) {
                const GcPawn *m = &p->b.st.pawns[i];
                can_act |= controllable(m) && (m->flags & GC_PAWN_ACTIVE);
            }
            if (!can_act || p->no_confirm) {
                p->sel = -1;
                p->weapon = -1;
                update_marks(p);
                return PR_PLAY_END_TURN;
            }
        }
        p->confirm_end = 1;
        r = PR_PLAY_CHANGED;
        break;
    default: break;
    }
    update_marks(p);
    return r;
}

/* tester K18 (2026-11-19): the units the player controls: the mechs and the
   other units of the player's team that are neither neutral nor unpowered
   (replay corpus: the bot moved or fired Archive_Tank, ArchiveArtillery,
   Acid_Tank, Deploy_Tank, Deploy_AcidTank, Terraformer and Disposal_Unit; it
   never controlled Train_Pawn, BigBomb, ProtoBomb, SatelliteRocket, Filler_Pawn
   or Snowmine1, all Neutral in their type tables; Mission_Tanks turns its
   tanks on with SetNeutral(false) and SetPowered(true)) */
static int controllable(const GcPawn *m)
{
    if (m->team != GC_TEAM_PLAYER || (m->flags & GC_PAWN_DEAD) || m->health <= 0 || m->pos.x < 0)
        return 0;
    if (m->flags & GC_PAWN_MECH)
        return 1;
    return !(m->flags & (GC_PAWN_NEUTRAL | GC_PAWN_UNPOWERED | GC_PAWN_ENEMY_ACTIVE));
}

int pr_play_cycle(PrPlay *p, int dir, GcPoint *cursor)
{
    /* the live mechs on the board in id order; the next (dir 1) or previous
       (dir -1) one after the selected mech, or the first / last */
    int idx[GC_PAWN_MAX], n = 0, cur = -1;
    for (int i = 0; i < p->b.st.pawn_count; i++) {
        const GcPawn *m = &p->b.st.pawns[i];
        if (controllable(m)) {
            if (m->id == p->sel)
                cur = n;
            idx[n++] = i;
        }
    }
    if (n == 0)
        return PR_PLAY_NONE;
    /* the units that the last shots made come first, each once; one that acted or was selected by hand: no more */
    int next = -1;
    while (next < 0 && p->nmade > 0) {
        int32_t id = p->made[0];
        memmove(p->made, p->made + 1, (size_t)--p->nmade * sizeof p->made[0]);
        for (int j = 0; j < n; j++)
            if (p->b.st.pawns[idx[j]].id == id && (p->b.st.pawns[idx[j]].flags & GC_PAWN_ACTIVE) && j != cur)
                next = j;
    }
    /* nothing selected (an action cleared it): go on from the last selected
       mech, not from the top */
    for (int j = 0; cur < 0 && p->last_sel > 0 && j < n; j++)
        if (p->b.st.pawns[idx[j]].id == p->last_sel - 1)
            cur = j;
    int k = next >= 0 ? next : cur < 0 ? (dir > 0 ? 0 : n - 1) : (cur + (dir > 0 ? 1 : n - 1)) % n;
    const GcPawn *m = &p->b.st.pawns[idx[k]];
    p->confirm_end = 0;
    p->preview = 0;
    p->npath = 0;
    select_mech(p, m);
    *cursor = m->pos;
    update_marks(p);
    return PR_PLAY_CHANGED;
}

static int hover_inner(PrPlay *p, GcPoint c);

int pr_play_hover(PrPlay *p, GcPoint c)
{
    const GcPawn *e = pawn_at(&p->b.st, c);
    int32_t look = e && e->team == GC_TEAM_ENEMY && e->health > 0 && !(p->sel >= 0 && p->weapon >= 0) ? e->id : -1;
    int changed = 0;
    int32_t own = e && p->sel < 0 && p->range_id < 0 && controllable(e) && (e->flags & GC_PAWN_ACTIVE) && p->b.st.team == GC_TEAM_PLAYER ? e->id : -1;
    if (own != p->own_id) {
        p->own_id = own;
        if (own >= 0 && gs_battle_reach(&p->b, own, &p->look_reach, NULL, NULL) != GS_BATTLE_OK)
            p->look_reach.count = 0;
        if (look == p->look_id)
            update_marks(p);
        changed = 1;
    }
    if (look != p->look_id) {
        p->look_id = look;
        update_marks(p);
        changed = 1;
    }
    return hover_inner(p, c) | changed;
}

static int hover_inner(PrPlay *p, GcPoint c)
{
    GcPoint path[GC_BOARD_MAX * GC_BOARD_MAX];
    int np = 0;
    if (p->sel >= 0 && p->weapon < 0 && !has_moved(p, p->sel) && gc_point_set_has(&p->reach, c))
        np = gc_move_path(&p->b.st, p->sel, p->move_speed, p->move_prof, c, path, GC_BOARD_MAX * GC_BOARD_MAX);
    if (np != p->npath || memcmp(path, p->path, (size_t)np * sizeof path[0]) != 0) {
        memcpy(p->path, path, (size_t)np * sizeof path[0]);
        p->npath = np;
        if (np > 0) { /* the mech stands where it would go, its grey copy at the start (VM lab 2026-12-26) */
            p->shown = p->b.st;
            gc_pawn_find(&p->shown, p->sel)->pos = c;
        }
        update_marks(p);
        if (!(p->sel >= 0 && p->weapon >= 0))
            return 1;
    }
    int in = 0;
    if (p->sel >= 0 && p->weapon >= 0)
        for (int i = 0; i < p->narea; i++)
            in |= p->area[i].x == c.x && p->area[i].y == c.y;
    /* the first tile is chosen and the cursor is on no second tile: the first
       click's own picture stays (the same video: the spiral) */
    GcPoint second = c;
    int first_only = p->sel >= 0 && p->weapon >= 0 && p->first.x >= 0 && !in;
    if (first_only)
        c = p->first, in = 1;
    if (!in) {
        if (!p->preview)
            return 0;
        p->preview = 0;
        snprintf(p->msg, sizeof p->msg, "%.120s: A ON A TARGET TILE, B BACK", p->weapons[p->weapon]);
        update_marks(p);
        return 1;
    }
    if (p->preview && p->preview_at.x == c.x && p->preview_at.y == c.y)
        return 0;
    char err[160];
    p->preview = 0;
    p->narea2 = p->first.x < 0 ? gs_battle_second_area(&p->b, p->sel, p->weapons[p->weapon], c, p->area2, GC_BOARD_MAX * GC_BOARD_MAX) : 0;
    int n = p->first.x >= 0 && !first_only
                ? gs_rows_fx2(p->b.gs, &p->b.st, p->sel, p->weapons[p->weapon], p->first, second, p->prev_rows, p->prev_fx, 256,
                              err, sizeof err)
                : gs_rows_fx(p->b.gs, &p->b.st, p->sel, p->weapons[p->weapon], c, 0, p->prev_rows, p->prev_fx, 256, err,
                             sizeof err);
    p->nprev = n > 0 ? n : 0;
    p->view = p->b.st;
    p->view.death_count = 0;
    p->view.grid_defense = 0; /* a preview never tells that a building will resist */
    if (n < 0 || gc_mech_attack(&p->view, p->sel, p->prev_rows, n) < 0) {
        snprintf(p->msg, sizeof p->msg, "NO PREVIEW: %.210s", n < 0 ? err : "the core refused the attack");
        update_marks(p);
        return 1;
    }
    /* what the deaths do too (a Volatile Vek's explosion, an acid vat; tester
       2026-11-17: "a mech that explodes did not show the building damage") */
    gs_death_effects(p->b.gs, &p->view, 0);
    p->preview = 1;
    p->preview_at = c;
    /* the shown state: the board of before (the game's aim draws no smoke,
       fire or ice of the attack yet, only its icons; measured 2026-12-21);
       the health after the attack is in hp_after (kill_icons) */
    p->mover = p->landing = (GcPoint){ -1, -1 };
    p->shown = p->b.st;
    /* a charge or a leap: the mech is drawn where it lands, its ghost at its
       start tile (pr_play_aim_ghosts) */
    {
        const GcPawn *a = gc_pawn_find(&p->b.st, p->sel), *z = gc_pawn_find(&p->view, p->sel);
        GcPawn *s = gc_pawn_find(&p->shown, p->sel);
        for (int i = 0; a && s && i < p->nprev; i++) {
            GcPoint to = z && z->health > 0 ? z->pos : p->prev_rows[i].to;
            if (!p->prev_rows[i].moves || p->prev_rows[i].from.x != a->pos.x || p->prev_rows[i].from.y != a->pos.y ||
                !gc_in_board(&p->b.st, to) || (to.x == a->pos.x && to.y == a->pos.y))
                continue;
            p->mover = a->pos;
            p->landing = to;
            s->pos = to;
            break;
        }
        /* the other units that a row moves in a line (the Grappling Hook, the
           Vice Fist's throw) or teleports anywhere */
        p->npulled = 0;
        for (int i = 0; i < p->nprev && p->npulled < PR_PLAY_PULLED; i++) {
            const GcDamage *row = &p->prev_rows[i];
            if (!row->moves || !gc_in_board(&p->b.st, row->from) || !gc_in_board(&p->b.st, row->to) ||
                (p->mover.x == row->from.x && p->mover.y == row->from.y) ||
                ((row->from.x == row->to.x) == (row->from.y == row->to.y) && p->prev_fx[i].kind != GS_FX_TELEPORT && !bent_move(p, i)))
                continue;
            for (int k = 0; k < p->shown.pawn_count; k++) {
                GcPawn *o = &p->shown.pawns[k];
                const GcPawn *o1 = gc_pawn_find(&p->view, o->id);
                const GcPawn *o0 = gc_pawn_find(&p->b.st, o->id); /* where it stood: a swap's two units cross */
                if (o->id == p->sel || o->health <= 0 || !o0 || o0->pos.x != row->from.x || o0->pos.y != row->from.y)
                    continue;
                p->pulled_id[p->npulled] = o->id;
                p->pulled_from[p->npulled++] = o->pos;
                o->pos = o1 && o1->health > 0 ? o1->pos : row->to;
                break;
            }
        }
    }
    preview_text(p);
    if (p->narea2 > 0 || first_only) /* the first click of two has no effect of its own: the usual keys */
        snprintf(p->msg, sizeof p->msg, "%.120s: A ON A TARGET TILE, B BACK", p->weapons[p->weapon]);
    update_marks(p);
    return 1;
}

int pr_play_aim_ghosts(const PrPlay *p, PrBoard *b)
{
    pr_board_clear_ghosts(b);
    if (pr_play_going(p)) {
        for (int i = 0; i < p->b.st.pawn_count; i++)
            if (p->b.st.pawns[i].id == p->sel)
                pr_board_add_ghost(b, p->b.st.pawns[i].type, p->sel, p->b.st.pawns[i].pos.x, p->b.st.pawns[i].pos.y, 2);
        return 1;
    }
    if (!p->preview)
        return 0;
    int n = 0;
    const GcPawn *a = NULL;
    for (int i = 0; i < p->b.st.pawn_count; i++)
        if (p->b.st.pawns[i].id == p->sel)
            a = &p->b.st.pawns[i];
    if (a && p->mover.x >= 0) {
        pr_board_add_ghost(b, a->type, a->id, p->mover.x, p->mover.y, 0);
        n++;
    }
    for (int k = 0; k < p->npulled; k++)
        for (int i = 0; i < p->b.st.pawn_count; i++)
            if (p->b.st.pawns[i].id == p->pulled_id[k]) {
                pr_board_add_ghost(b, p->b.st.pawns[i].type, p->pulled_id[k], p->pulled_from[k].x, p->pulled_from[k].y, 0);
                n++;
            }
    for (int i = 0; i < p->nprev; i++)
        if (p->prev_fx[i].spawn[0] && !p->prev_fx[i].hide) {
            pr_board_add_ghost(b, p->prev_fx[i].spawn, -1, p->prev_rows[i].x, p->prev_rows[i].y, 1);
            n++;
        }
    return n;
}

void pr_play_view(PrPlay *p, GsScript *gs, const GcState *st)
{
    p->b.gs = gs;
    p->b.st = *st;
    p->sel = -1;
    p->weapon = -1;
    p->preview = 0;
    p->npath = 0;
    p->reach.count = 0;
    update_marks(p);
}

int pr_play_going(const PrPlay *p) { return p->npath > 0 && p->sel >= 0 && p->weapon < 0 && !p->preview; }

const GcState *pr_play_state(const PrPlay *p) { return p->preview || pr_play_going(p) ? &p->shown : &p->b.st; }
