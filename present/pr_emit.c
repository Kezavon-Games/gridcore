/* gridcore present: particle emitters (pr_emit.h). */
#include "pr_emit.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static uint32_t next(PrEmit *s)
{
    uint32_t x = s->rng; /* xorshift32 */
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng = x;
    return x;
}

/* uniform in [-1, 1] */
static float spread(PrEmit *s) { return (float)(next(s) % 20001u) / 10000.0f - 1.0f; }

void pr_emit_init(PrEmit *s, uint32_t seed)
{
    memset(s, 0, sizeof *s);
    s->rng = seed ? seed : 0x9E3779B9u;
}

static void spawn(PrEmit *s, int k, uint32_t now)
{
    PrEmitter *m = &s->em[k];
    int live = 0;
    for (int i = 0; i < s->n; i++)
        live += s->p[i].emitter == k;
    if (live >= m->e.max_particles || s->n >= PR_EMIT_PARTICLES)
        return;
    PrEmitParticle *p = &s->p[s->n++];
    float var = (float)m->e.variance;
    p->px = m->ex + (float)m->e.x + spread(s) * (var + (float)m->e.variance_x);
    p->py = m->ey + (float)m->e.y + spread(s) * (var + (float)m->e.variance_y);
    /* angle: degrees, 0 right, -90 up (Emitter_Repair rises with -90) */
    float a = (float)((m->e.angle + spread(s) * m->e.angle_variance) * 3.14159265358979 / 180.0);
    float v = (float)(m->e.speed * PR_EMIT_SPEED_PX);
    p->vx = v * cosf(a);
    p->vy = v * sinf(a);
    p->rot = m->e.random_rot ? (float)(next(s) % 360u) : 0.0f;
    p->born = now;
    p->emitter = (int8_t)k;
    p->weak = 0;
    p->variant = m->e.image_count > 1 ? (uint8_t)(next(s) % (uint32_t)m->e.image_count) : 0;
}

int pr_emit_start(PrEmit *s, const GdPack *pack, const GsEmitter *e, int tx, int ty, int dx, int dy, uint32_t now)
{
    int k = 0;
    while (k < PR_EMIT_MAX && s->em[k].on)
        k++;
    if (k == PR_EMIT_MAX)
        return -1;
    PrEmitter *m = &s->em[k];
    memset(m, 0, sizeof *m);
    if (e->image_count > 1) {
        /* numbered images NAME0.png .. NAME<count-1>.png (emitters.lua:
           Emitter_Pod_Crashed "ui/combat/pod_smoke", image_count 5), one
           per particle; no turned copies */
        int nimg = e->image_count < PR_EMIT_TURNS ? e->image_count : PR_EMIT_TURNS;
        for (int t = 0; t < PR_EMIT_TURNS; t++) {
            char name[80];
            snprintf(name, sizeof name, "%s%d.png", e->image, t);
            m->image[t] = t < nimg ? gd_pack_find_image(pack, name, NULL) : -1;
        }
        if (m->image[0] < 0)
            return -1;
        m->e = *e;
        m->e.image_count = nimg;
        m->e.random_rot = 0;
        m->e.rot_speed = 0;
        goto started;
    }
    m->image[0] = gd_pack_find_image(pack, e->image, NULL);
    if (m->image[0] < 0)
        return -1;
    for (int t = 1; t < PR_EMIT_TURNS; t++) {
        char name[80];
        snprintf(name, sizeof name, "%s@%d", e->image, t);
        m->image[t] = e->random_rot || e->rot_speed != 0 ? gd_pack_find_image(pack, name, NULL) : -1;
    }
    m->e = *e;
started:
    m->on = m->emitting = 1;
    m->tx = (int8_t)tx;
    m->ty = (int8_t)ty;
    m->ex = (float)dx;
    m->ey = (float)dy;
    m->last = now;
    m->stop_at = e->timer > 0 ? now + (uint32_t)(e->timer * 1000.0) : 0;
    /* a burst: burst_count particles at once, then no more (PROVISIONAL:
       Emitter_Pod_Burst, not measured) */
    for (int i = 0; i < e->burst_count; i++)
        spawn(s, k, now);
    if (e->burst_count > 0)
        m->emitting = 0;
    return k;
}

int pr_emit_mites(PrEmit *s, const GdPack *pack, const GsEmitter *e, int tx, int ty, uint32_t now)
{
    GsEmitter m = *e;
    m.speed *= PR_EMIT_MITES_SPEED;
    m.y -= 21; /* the script's y counts from the tile's top corner, ours from its middle (the four starts) */
    int k = pr_emit_start(s, pack, &m, tx, ty, 0, 0, now);
    if (k < 0)
        return k;
    s->em[k].pull = PR_EMIT_MITES_PULL;
    for (int i = 0, first = 1; i < s->n; i++)
        if (s->p[i].emitter == k && s->p[i].born == now) {
            s->p[i].weak = first ? 0 : (uint8_t)(6 + next(s) % 4u);
            first = 0;
        }
    pr_emit_stop(s, k);
    return k;
}

void pr_emit_move(PrEmit *s, int k, int dx, int dy)
{
    if (k >= 0 && k < PR_EMIT_MAX && s->em[k].on) {
        s->em[k].ex = (float)dx;
        s->em[k].ey = (float)dy;
    }
}

void pr_emit_stop(PrEmit *s, int k)
{
    if (k >= 0 && k < PR_EMIT_MAX)
        s->em[k].emitting = 0;
}

void pr_emit_step(PrEmit *s, uint32_t now)
{
    /* deaths: older than the emitter's lifespan */
    int n = 0;
    for (int i = 0; i < s->n; i++) {
        const PrEmitParticle *p = &s->p[i];
        uint32_t life = (uint32_t)(s->em[p->emitter].e.lifespan * 1000.0);
        if (now - p->born < life)
            s->p[n++] = *p;
    }
    s->n = n;
    for (int k = 0; k < PR_EMIT_MAX; k++) {
        PrEmitter *m = &s->em[k];
        if (!m->on)
            continue;
        if (m->stop_at && now >= m->stop_at)
            m->emitting = 0;
        if (m->emitting && now > m->last) {
            m->carry += (float)((double)(now - m->last) * PR_EMIT_TICK_HZ / 1000.0 * m->e.birth_rate);
            while (m->carry >= 1.0f) {
                spawn(s, k, now);
                m->carry -= 1.0f;
            }
        }
        m->last = now;
        if (!m->emitting) { /* free the slot when its last particle is gone */
            int any = 0;
            for (int i = 0; i < s->n; i++)
                any |= s->p[i].emitter == k;
            m->on = any;
        }
    }
}

int pr_emit_particles(const PrEmit *s, uint32_t now, PrParticle *out, int max)
{
    int n = 0;
    for (int i = 0; i < s->n && n < max; i++) {
        const PrEmitParticle *p = &s->p[i];
        const PrEmitter *m = &s->em[p->emitter];
        float t = (float)(now - p->born) / 1000.0f, life = (float)m->e.lifespan;
        if (life <= 0 || t >= life)
            continue;
        /* alpha: max_alpha to min_alpha over the lifespan (the video: the puffs fade out) */
        float al = (float)m->e.max_alpha + ((float)m->e.min_alpha - (float)m->e.max_alpha) * t / life;
        int a16 = (int)(al * (float)(16 - p->weak) + 0.5f);
        if (a16 <= 0)
            continue;
        float rot = p->rot + (float)m->e.rot_speed * t;
        int turn = ((int)floorf(rot / (360.0f / PR_EMIT_TURNS) + 0.5f) % PR_EMIT_TURNS + PR_EMIT_TURNS) % PR_EMIT_TURNS;
        int img = m->e.image_count > 1 ? m->image[p->variant] : m->image[turn] >= 0 ? m->image[turn] : m->image[0];
        if (img < 0)
            img = m->image[0];
        out[n++] = (PrParticle){ m->tx, m->ty, (int16_t)lrintf(p->px + p->vx * t), (int16_t)lrintf(p->py + p->vy * t + 0.5f * m->pull * t * t),
                                 img, (uint8_t)(a16 > 16 ? 16 : a16) };
    }
    return n;
}

const char *pr_emit_trail(const char *shell_image)
{
    /* the guided missile (Ranged_Rocket's UpShot): a smoke trail along its arc
       (VM clip 2026-12-12 12:49:06, attack Ranged_Rocket: grey puffs behind
       the rocket that stay after it lands) */
    static const char *const pairs[][2] = { { "effects/shotup_tribomb_missile.png", "Emitter_Missile" },
                                            { "combat/pod/pod_air.png", "Emitter_Pod" }, /* the time pod (1340_002) */
                                            { "combat/pod/pod_air_ftl.png", "Emitter_Pod" }, /* SO: the strange pod */
                                            /* SkillEffect:AddDropper's three images (lab clips 2026-12-22) */
                                            { "units/mission/bomb.png", "Emitter_Pod" },
                                            { "effects/shotdown_rock.png", "Emitter_Pod" },
                                            { "combat/tiles_grass/building_fall.png", "Emitter_Pod" },
                                            { "effects/shotup_guided_missile.png", "Emitter_Missile" },
                                            /* Defense Strike (preview recording 2026-12-21) */
                                            { "effects/shotup_dstrike_missile.png", "Emitter_Missile" },
                                            { "effects/shotup_missileswarm.png", "Emitter_Missile" },
                                            /* the dual rockets and the fire shells (the same recording) */
                                            { "effects/shotup_smallbullet_missile.png", "Emitter_Missile" },
                                            { "effects/shotup_smokeblast_missile.png", "Emitter_Missile" },
                                            { "effects/shotup_acidtank.png", "Emitter_Acid" },
                                            { "effects/shotup_ignite_fireball.png", "Emitter_Fireball" },
                                            { "effects/shotup_fireball.png", "Emitter_Fireball" } };
    size_t n = strcspn(shell_image, "@");
    for (size_t i = 0; i < sizeof pairs / sizeof pairs[0]; i++)
        if (strlen(pairs[i][0]) == n && strncmp(shell_image, pairs[i][0], n) == 0)
            return pairs[i][1];
    return NULL;
}
