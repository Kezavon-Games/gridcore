/* gridcore present: particle emitters (the game's emitters.lua: smoke
 * trails, fire smoke, dust). The fields come from the scripts (GsEmitter);
 * how the game moves its particles is engine code, so the units below are
 * measured from the game videos or marked
 * PROVISIONAL. No heap; deterministic (own seeded generator). */
#ifndef PR_EMIT_H
#define PR_EMIT_H

#include <stdint.h>

#include "gd_pack.h"
#include "gs_play.h"
#include "pr_board.h"

#define PR_EMIT_TURNS 16      /* the converter's turned copies NAME@K (22.5 degrees each) */
#define PR_EMIT_MAX 8         /* emitters at a time (Support_Missiles: a trail for each target) */
#define PR_EMIT_PARTICLES 320 /* particles at a time, all emitters (128 cut the trails of Support_Missiles short: recording 2026-12-22) */
/* birth_rate: particles per tick of 1/60 s (video 0601_026: about 15 puffs a
   second for Emitter_Missile's 0.3, i.e. 18 a second) */
#define PR_EMIT_TICK_HZ 60
/* a shell's trail: 4.5 times as many puffs, up to 11 px off the path each way
   (preview recording 2026-12-21, the dark smoke of Ranged_Fireball and
   Ranged_Ignite, 4 flights: the puffs stand still 9 to 12 px beside the path,
   and the smoke's mass on snow; the fade is the model's). The other emitters
   are not measured this way. */
#define PR_EMIT_TRAIL_RATE 4.5
#define PR_EMIT_TRAIL_SPREAD 11
/* speed: px per second per unit. Video 0601_026 at 1:32.9: the missile
   smoke's puffs do not move measurably from 0.1 to 0.5 s after the landing
   (at most about 1 px in 0.4 s): Emitter_Missile's 1.25 -> 2.5 px/s. The
   unit itself is not measured (one emitter, speed near 0). */
#define PR_EMIT_SPEED_PX 2
/* the pod's emitters (the time pod, a dropped object) do move: 14 to 17 px a
   second to the right at speed 1.25, the landing's cloud up and to the left at
   1.75; that cloud starts within 18 px of a point 5 px above the tile's
   middle; a dropped object leaves a puff each 14 px (lab clips bomb_drop,
   rock_and_pylon 2026-12-22) */
#define PR_EMIT_POD_SPEED 6.5  /* times PR_EMIT_SPEED_PX */
#define PR_EMIT_POD_SPREAD 18
#define PR_EMIT_POD_UP 5
#define PR_EMIT_DROP_RATE 0.5

/* Emitter_Infected (mites leave a mech, video 2026-12-23 11:44:28, four
   tracks): 64 px a second at speed 3, pulled down by 60 px/s2; one mite at
   full strength, three weaker from the start (the share: CLOSE MODEL) */
#define PR_EMIT_MITES_SPEED 10.7f /* times PR_EMIT_SPEED_PX */
#define PR_EMIT_MITES_PULL 60.0f

typedef struct {
    float px, py, vx, vy; /* offset from the emitter's anchor tile, px and px/s */
    float rot;            /* degrees clockwise */
    uint32_t born;        /* ms */
    int8_t emitter;
    uint8_t weak;         /* Emitter_Infected: 16ths taken off its strength */
    uint8_t variant;      /* image_count > 1: which of the emitter's numbered images */
} PrEmitParticle;

typedef struct {
    int on, emitting;
    int8_t tx, ty;     /* anchor tile */
    float ex, ey;      /* emitter offset from the anchor */
    float carry;       /* births owed (fractional) */
    uint32_t last, stop_at;
    float pull;        /* px/s2 down */
    int image[PR_EMIT_TURNS]; /* pack images NAME, NAME@1 .. @15 (-1: NAME) */
    GsEmitter e;
} PrEmitter;

typedef struct {
    PrEmitter em[PR_EMIT_MAX];
    PrEmitParticle p[PR_EMIT_PARTICLES];
    int n;
    uint32_t rng;
} PrEmit;

void pr_emit_init(PrEmit *s, uint32_t seed);
/* Start emitter e at the offset (dx, dy) from tile (tx, ty) at time now (ms).
   The images come from pack (e->image and its turned copies). Returns the
   emitter's slot, or -1 (no image, no free slot). */
int pr_emit_start(PrEmit *s, const GdPack *pack, const GsEmitter *e, int tx, int ty, int dx, int dy, uint32_t now);
/* The burst of Emitter_Infected (e) on tile (tx, ty): pr_emit_start at the
   measured speed, pull and strengths. */
int pr_emit_mites(PrEmit *s, const GdPack *pack, const GsEmitter *e, int tx, int ty, uint32_t now);
/* Move emitter slot k (offset from its anchor tile). */
void pr_emit_move(PrEmit *s, int k, int dx, int dy);
/* No more births from slot k; its particles live out their lifespan. */
void pr_emit_stop(PrEmit *s, int k);
/* Advance to time now: births, motion, deaths. */
void pr_emit_step(PrEmit *s, uint32_t now);
/* The particles to draw (at most max), oldest first. */
int pr_emit_particles(const PrEmit *s, uint32_t now, PrParticle *out, int max);

/* The emitter the game trails behind a shell image (effects/shotup_*.png,
   with or without its @K turn), or NULL. Only measured pairs (the game
   attaches trails in engine code; no script names them):
   - shotup_tribomb_missile (Artillery Mech): Emitter_Missile (video 0601_026). */
const char *pr_emit_trail(const char *shell_image);

#endif
