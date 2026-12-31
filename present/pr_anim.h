/* gridcore present: short animations as a queue of board pictures.
 *
 * Our own presentation (not measured game behaviour): a move steps the pawn
 * through the tiles of a path, one tile per frame; an attack flashes the
 * tiles it changes (PR_MARK_HIT) on the state before it, then shows the
 * state after it. The caller draws the frame that pr_anim_frame returns and
 * holds input until it returns NULL. Fixed storage, no heap.
 */
#ifndef PR_ANIM_H
#define PR_ANIM_H

#include <stdint.h>

#include "gc_effect.h"
#include "gc_state.h"
#include "gs_play.h"

#define PR_ANIM_MAX 320 /* 1.9 MB (5.9 KB a frame; the final cave's opening takes about 250); smooth shots take 4 frames a tile (2026-11-18) */
/* device test 2026-11-06: 70 ms and 110 ms were not visible to the tester */
/* The game counts screen frames, not time (preview recording 2026-12-21, a
   VM at 57 to 60 frames a second: a shot 83 ms a tile = 5 frames, a shell's
   flight 800 ms = 48; the same frame counts as in the older logs, where a
   frame took 22 ms). So the recorder's frame counts are times at 60 a second. */
#define PR_ANIM_FRAMES(n) (((n) * 1000 + 30) / 60)
/* One tile of a move: 8 frames (the recorder's step events, logs 0660 to
   0663, 889 steps: 491 of 539 in the enemy turn, 7 or 8 in the player's). */
#define PR_ANIM_STEP_MS PR_ANIM_FRAMES(8)
/* an environment that attacks tile by tile (VM videos 2026-12-22, the final
   cave): each step lasts to its settled board and then 0.5 s (rocks 1.78 s
   apart, 4 of them; lava 1.1 s); from the last one's settled board to the first
   Vek's attack 1.73, 1.92, 1.92 s. A step that changes nothing (lava on
   lava: one sample) takes no time */
#define PR_ANIM_ENV_GAP_MS 500
/* a lightning strike to the next step: 11 pairs of strikes in 4 turns, 1.73 to
   1.94 s, mean 1.84 s, of which the script waits 1.0 s (VM video 2026-12-23,
   08:33 to 08:37) */
#define PR_ANIM_ENV_BOLT_MS 840
/* the pauses before the first Vek that were measured one by one (the
   attacker's portrait comes with its telegraph; VM videos 2026-12-23): from
   the last strike 2.05 and 2.09 s; from the bombs 2.15 and 2.17 s; from the
   ice's start 1.34 to 1.54 s, 4 turns */
#define PR_ANIM_ENV_END_BOLT_MS 1730
#define PR_ANIM_ENV_END_BOMB_MS 1210
#define PR_ANIM_ENV_END_ICE_MS 1283
#define PR_ANIM_ENV_END_MS 1850
#define PR_ANIM_FLASH_MS 200 /* one flash of an attack */

/* a hit that armor stops: the attacker rests this long after it (VM video
   2026-12-23 05:20:58, one case) */
#define PR_ANIM_ARMOR_REST_MS 1770
/* the robot leader repairs itself: from its first green flash to the next
   attacker (comparison video 0832_004 at 132.6 s: 39 frames of 1/30 s; at
   195.1 s: 1.3 to 1.4 s) */
#define PR_ANIM_HEAL_REST_MS 1300

/* one tile of a projectile's flight: 5 frames (1422 recorded shots; previews
   of 2026-12-21: 1 tile 45 to 96 ms, 2 tiles 125 to 220, 3 tiles 127 to 298) */
#define PR_ANIM_SHOT_MS PR_ANIM_FRAMES(5)
/* An attack's length from its start to the settled board, from the
   recorder's frames: a punch 32
   frames (1085 attacks); a direct shot 34 frames and 5 frames a tile
   (Brute_Tankmech 1422 shots, Brute_Sniper the same); an artillery shot 95
   frames at every distance (1625 shots). */
#define PR_ANIM_SETTLE_MS PR_ANIM_FRAMES(32)
/* a resisted hit: from the hit to the next attack's red tile (VM video
   2026-12-23 11:33:01: 1.96 s, as after a power loss, 1.98 s; the last attack
   of a turn 1.63 s, 10:29:25) */
#define PR_ANIM_RESIST_MS 1960
#define PR_ANIM_ARTILLERY_MS PR_ANIM_FRAMES(95)
#define PR_ANIM_SHELL_REST_MS (PR_ANIM_ARTILLERY_MS - PR_ANIM_SHELL_MS) /* from the shell's hit to the settled board */
/* an enemy's own turn (videos 1307_000, 1287_001, 1333_001, 1340_002; the
   slowest speed, 4 pictures a second): selected on its red tile with its
   move range in green 1.25 s, the walk, 1.25 s more, then the range goes and
   its aim shows for 0.75 s */
#define PR_ANIM_SELECT_MS 1250
#define PR_ANIM_DECIDE_MS 1250
#define PR_ANIM_AIM_MS 750
/* a unit of the player's side with a queued skill (the train; VM video
   2026-12-23 12:10:54 and 12:11:15): it decides in one step, its yellow box,
   its bar and its arrow for 0.83 s; after its ride the box stays 1.28 s */
#define PR_ANIM_OWN_AIM_MS 830
#define PR_ANIM_OWN_END_MS 1280
/* health lost at the turn's end, one unit after the other: fire (1287_001,
   1338_001: 7 pictures at 4 a second), the Psion Tyrant (1338_001: 6).
   Regeneration: 0.8 s (1257_002, 1300_000; several units at once: assumed) */
#define PR_ANIM_STORM_MS 1570 /* the Storm Generator: from one unit's damage to the next (VM lab 2026-12-26) */
#define PR_ANIM_BURN_MS 1750
#define PR_ANIM_TEMP_MS 2000 /* a temporary unit explodes, its label (VM video 2026-12-23 03:18:10) */
#define PR_ANIM_TYRANT_MS 1500
#define PR_ANIM_REGEN_MS 800
/* the Void Shocker's hit: from its lightning to the next Vek's turn (VM videos
   2026-12-26: 1.6 s, 2 of 2) */
#define PR_ANIM_SHOCK_MS 1600
/* a repair by smoke: the flashes go on by themselves */
#define PR_ANIM_MEND_MS 400
/* the new spawn marks appear one after the other (1340_002, 1339_001) */
#define PR_ANIM_WARN_MS 1100
#define PR_ANIM_TELEGRAPH_MS 1300 /* a queued enemy attack is shown before it runs (same video: 8 pictures) */
/* An artillery shell's whole flight: 48 frames (12 rounds of 6 weapons in the
   preview recording 2026-12-21: 758 to 828 ms, mean 795) */
#define PR_ANIM_SHELL_MS PR_ANIM_FRAMES(48)
/* AddAirstrike: the plane flies along the target's row, over the middle of
   tile (0, y) at PR_ANIM_PLANE_AT_MS, then PR_ANIM_PLANE_TILE_MS a tile, off
   the board on both sides. Nothing waits for it: the bombs fall after the
   script's own delay (preview recordings 2026-12-22, Support_Force and
   Support_TC_Bombline_A: 14 places, all within 3 px). */
#define PR_ANIM_PLANE_AT_MS 370
#define PR_ANIM_PLANE_TILE_MS 140
#define PR_ANIM_PLANE_MS (PR_ANIM_PLANE_AT_MS + 10 * PR_ANIM_PLANE_TILE_MS)
#define PR_ANIM_SHELL_FRAMES 16
/* the shell's height over the straight line at the middle of its arc: the
   game's Artillery Mech shot over about 3 tiles rose about 60 px (comparison
   video 0601_026 at 1:32, one shot; whether it grows with the distance is
   not measured) */
#define PR_ANIM_SHELL_PEAK 60
#define PR_ANIM_FX 40 /* the final cave: a path of up to 15 tiles, each with its strip, all at once; was 6: an attack with impact strips on 5 tiles dropped its death strips; an Airstrike with the Judo squad needed 28 (sweep 2026-12-24) */

/* An effect that a frame starts. One list, numbered by the compiler: two
   lists gave 12, 13 and 14 to two kinds each (2026-12-23: every alert label
   came out as rubble, a landed pod stayed hidden). */
enum {
    PR_ANIM_FX_ANIM = 1,    /* an animation of the pack: it runs on to its end */
    PR_ANIM_FX_IMAGE,       /* an image shown during the frame only, offset dx, dy from the tile anchor plus its Location */
    PR_ANIM_FX_HOLD,        /* an animation that keeps its last frame until the queue ends */
    PR_ANIM_FX_BOUNCE,      /* the tile bounces by dx (the weapon's AddBounce amount) */
    PR_ANIM_FX_REVERSE,     /* an animation of the pack played backwards (the retreat's burrow) */
    PR_ANIM_FX_FALL,        /* a unit's own picture (pawn:TYPE) falls out of sight (a ground unit in a chasm; pr_board_fx_fall) */
    PR_ANIM_FX_FLASH,       /* the unit on the tile flashes in the colour its name holds (hex RRGGBB; pr_board_set_flash_rgb) */
    PR_ANIM_FX_SHAKE,       /* the board shakes for dx ms (a row's Board:StartShake(T): SkillEffect:AddBoardShake, sScript) */
    PR_ANIM_FX_SOUND,       /* the sound named by name (a row's sSound, AddSound; gp_sfx.h, M4) */
    PR_ANIM_FX_BURST,       /* the emitter named by name gives its burst at the tile (SkillEffect:AddBurst's script row;
                               "$tile" in the name: the island's tile set, "tiles_grass") */
    PR_ANIM_FX_SHADOW,      /* a shell's shadow on the ground at (dx, dy) from the tile at */
    PR_ANIM_FX_SNOWFALL,    /* Board:SetWeather with snow (row script): dx x dy tiles from at, alpha seconds: pr_board_snowfall */
    PR_ANIM_FX_RAIN,        /* the same with rain: pr_board_rain */
    PR_ANIM_FX_ALERT,       /* Board:AddAlert (row script), or the engine's own: the text id's label over the tile; dx: the casualties (Alert_Power) */
    PR_ANIM_FX_POD,         /* the time pod has landed: the board shows it */
    PR_ANIM_FX_DROP_SHADOW, /* a falling object's shadow on the tile: picture dx of Shadow_Falling */
    PR_ANIM_FX_RUBBLE,      /* the landing of a falling object: the stones that fade out */
    PR_ANIM_FX_LAND,        /* mech dx falls onto its tile (Pawn:SpawnAnimation) */
    PR_ANIM_FX_VOICE,       /* the voice line NAME (SkillEffect:AddVoice), said by dx (the game's pawn1) */
    PR_ANIM_FX_BUILD,       /* a dropped pylon rises on the tile (tiles_SET_AddBuilding) */
    PR_ANIM_FX_SLIDE_UP,    /* Board:Slide(DIR_UP): the board leaves over the screen's top */
    PR_ANIM_FX_ARMOR,       /* armor stops or lessens the hit on the unit there (dx: its id): pr_board_fx_armor */
    PR_ANIM_FX_HEAL,        /* the unit there, not a mech, gains dy health by a row: the look of a repair */
    PR_ANIM_FX_SINK,        /* the held strip on the tile ends: the water takes the unit (pr_board_fx_sink) */
    PR_ANIM_FX_FLYAWAY      /* Pawn:FlyAway after SetCustomAnim(name): the unit climbs and fades (the satellite rocket) */
};
/* SkillEffect:AddDropper (the final cave's rocks, pylons and bomb): the image
   falls PR_BOARD_DROPPER_H pixels at an even speed onto the tile's middle; the
   row acts when it lands. Lab clips bomb_drop, bomb_on_unit, rock_and_pylon
   (2026-12-22): 730 to 800 ms, 0.37 to 0.42 pixels a ms */
#define PR_ANIM_CRUSH_MS 1750 /* the bomb lands on a Vek (23.72 s) to the ENEMY TURN band (25.48 s), VM video 2026-12-22 */
#define PR_ANIM_DROPPER_MS 750
/* The fired weapon's own sounds for the next pr_anim_attack_fx call only
   (then forgotten): its LaunchSound at the attack's first frame, its
   ImpactSound at the impact. The scripts define both on 170 and 114 weapons
   and put them into rows for 6 only: the game's program plays them. A sound
   that a row already names is not played twice. NULL or "": none. */
void pr_anim_weapon_sounds(const char *launch, const char *impact);
/* the shake length in ms of a row script with Board:StartShake(T); 0 none */
int pr_anim_shake_ms(const char *script);

/* How long a corpse (the last frame of a death strip) stays after the strip:
   PROVISIONAL. Burst pictures of the game at speed 0 (2026-11-06,
   docs/research/g7-plan.md): the strip starts at the hit and runs at its
   frame time; the corpse was still there when the burst ended. */
#define PR_ANIM_CORPSE_MS 500
#define PR_ANIM_FALL_MS 250 /* a unit falling into a chasm (PR_ANIM_FX_FALL): PR_BOARD_FALL_MS */
typedef struct {
    GcPoint at;
    int8_t kind;
    int8_t why; /* a death strip's cause (PR_WHY_*), for the video index; 0 other effects */
    int16_t dx, dy;
    uint8_t alpha; /* PR_ANIM_FX_IMAGE: 0 opaque, 1 to 15 sixteenths (a fade); PR_ANIM_FX_FALL: 1: in its ice block, PR_FALL_UP: up and away */
    uint8_t dead;  /* PR_ANIM_FX_HOLD: who died, PR_DEAD_* (0: not known) */
    uint8_t with;  /* PR_ANIM_FX_HOLD: 1: the strip goes with unit `unit` while it slides (killed by the hit that pushes it) */
    int32_t unit;
    char name[56];
} PrAnimFx;
enum { PR_DEAD_TEAM = 7, PR_DEAD_MINOR = 8, PR_DEAD_MECH = 16, PR_DEAD = 32 };
/* why a death strip plays: the attack's hit, a push that moved the unit
   (it dies on its new tile), a blocked push (the bump), water, a chasm, or
   found between two frames (pr_anim_frame) */
enum { PR_WHY_HIT = 1, PR_WHY_PUSH, PR_WHY_BUMP, PR_WHY_WATER, PR_WHY_CHASM, PR_WHY_OTHER, PR_WHY_LANDED /* its strip plays since the hit */ };
const char *pr_anim_why(int why);

/* A pawn that glides during the frame from the tile (dx, dy) away from its
   tile in st to its tile (a move step or a push). */
#define PR_ANIM_SLIDES 8
typedef struct {
    int32_t id;
    int8_t dx, dy;
    int8_t bump; /* 1: a blocked push: out towards (dx, dy) (PR_ANIM_BUMP_PEAK of a tile), then back at once */
    int8_t hit;  /* 1: the hit's damage kills it: a glide shows its death strip from the hit on (not its own
                    picture), then the water or the chasm of its new tile takes it; a bump too. VM lab
                    2026-12-26: dead_water, dead_chasm, dead_ground, dead_bump, fly_dead_water, fly_dead_chasm */
    int8_t hop;  /* 3: a leap: the glide along the preview's dotted arc (pr_board_arc_height);
                    4: a melee lunge: from its tile toward (dx, dy), PR_ANIM_LUNGE_PEAK at the end;
                    5: a charge: a plain glide with a trail of copies (PR_BOARD_TRAIL);
                    6: a teleport: it fades out on its tile (the first half), then in on the other;
                    7: a walk round one corner, along y first (AddMove; CLOSE MODEL: not round what stands in the way) */
    uint8_t part0, part1; /* part1 != 0: this frame covers the glide from part0 to part1 (of 255) */
} PrAnimSlide;
/* A leap (SkillEffect:AddLeap): 800 ms for any distance, at an even speed.
   VM clips: Prime_Leap 2, 3 and 4 tiles (2026-12-12 03:07:32, 12-20 17:55:46,
   12-19 20:56:39): 735 to 807 ms fits all three; Brute_Jetmech 2 tiles (12-12
   13:12:00, 12-19 11:39:05) about the same. 1 tile and 5 or more: not seen.
   Was 270 ms a tile.
   The rows after it start at its fDelay (FULL_DELAY -1: at the landing). */
#define PR_ANIM_LEAP_MS 800
/* a thrown unit (a leap row that moves another unit): 800 ms for any distance,
   as a leap (VM clip 2026-12-19 09:56:02: a Hornet thrown 2 tiles; the lab's
   recording of 2026-12-22, Prime_TC_Punt: 1 tile in about 750 ms; was 400 ms a tile) */
#define PR_ANIM_THROW_MS 800
/* a melee attack (SkillEffect:AddMelee and AddQueuedMelee): the attacker first
   goes about 0.7 of a tile toward its target at an even speed, then stands on
   its tile again at once and the hit (or the Vice Fist's throw) starts. VM
   clips: Vice Fist 2026-12-19 09:56:02 and 10:02:54, Shield Bash 12-20
   07:41:49, a Scorpion's strike 12-19 10:28:52: 3 pictures at 24 a second each,
   the last one at 0.5 to 0.7 of a tile */
#define PR_ANIM_LUNGE_MS 130
/* a charge (AddCharge): the same speed as a shot (Ramming Engines' previews
   2026-12-21: 2 tiles in 125 to 210 ms) */
/* a teleport: the game's UnitRift strip where the unit leaves, then again
   where it arrives, each its 11 pictures of 3 screen frames (preview recording
   2026-12-21, Science_Swap: 1.05 to 1.60 s and 1.60 to 2.15 s) */
#define PR_ANIM_RIFT_MS 550
#define PR_ANIM_CHARGE_MS 83
/* a laser's beam, then its fade (the push beam's clip 2026-12-18 13:48:30) */
#define PR_ANIM_BEAM_MS 330
#define PR_ANIM_BEAM_FADE_MS 120
#define PR_ANIM_LUNGE_PEAK 180 /* of 256 */
#define PR_FALL_UP 2 /* a flyer's retreat over water or a chasm */
/* A push's glide: one tile in about 370 ms (game burst 033024_8, 22 pictures
   a second: a punched Vek slides from 3999 to about 4370 ms; ours was one move
   step, 165 ms). */
#define PR_ANIM_PUSH_MS 370
/* a blocked push (bump): about 0.7 of a tile out at an even speed, then on its
   tile again at once, and the bump's damage shows on both (the lab's recordings
   of 2026-12-22, Science_TC_Gravity and Science_Pullmech: 0.68 to 0.8 of a tile
   in 340 to 400 ms; was a soft 0.35 of a tile out and back in 280 ms) */
#define PR_ANIM_BUMP_PEAK 180 /* of 256 */
#define PR_ANIM_BUMP_MS 390 /* to the second loss of health: 378 to 440 ms (lab 2026-12-26, 8 cases); was 350 */

typedef struct {
    GcState st;
    uint8_t marks[GC_BOARD_MAX * GC_BOARD_MAX];
    uint16_t ms;
    PrAnimFx fx[PR_ANIM_FX];
    int nfx;
    PrAnimSlide slide[PR_ANIM_SLIDES];
    int nslide;
    int8_t label_x, label_y; /* a "THREATENED" label starts on this tile with the frame; -1 none */
    int8_t label_blocked;    /* the label is the game's "BLOCKED ENEMY" (Alert_Blocked), not THREATENED */
    int8_t arc_fx, arc_fy, arc_tx, arc_ty; /* an aiming arc starts with the frame; arc_fx -1 none */
    int32_t face_id; /* pawn face_id turns with the frame (pr_board_face): */
    int8_t face_dx;  /* its screen direction (> 0 right, < 0 left); 0 none */
    int8_t retreat;  /* 1: the mission end's retreat starts with this frame (the backdrop turns normal) */
    uint8_t self_aim; /* the aim of a unit that heals itself: no other tile is marked */
    int8_t env_off;  /* 1: the environment's effect starts with this frame: its tile icons go */
    uint8_t env_tiles[GC_BOARD_MAX]; /* env_off 2: only the icons of these tiles go (bit x of row y): the step's own (VM video 2026-12-22 21:51:42) */
                                        /* env_off 3: only the marks of these tiles show, from this frame on (pr_anim_env_plan) */
    uint16_t env_rest; /* the pause before the first Vek after this step (0: PR_ANIM_ENV_END_MS) */
    int8_t env_end;  /* 1: the last frame of an environment's step (pr_anim_env_rest) */
    /* the damage number on a tile (1 to 18; 0 none): a queued enemy attack about
       to run (video 0707_065 at 55.6 s: a yellow "1" on the dark red tile) */
    uint8_t dmg[GC_BOARD_MAX * GC_BOARD_MAX];
    char walk[GC_TYPE_LEN]; /* the type of the unit whose move starts with this frame, "" none (its move sound: pr_sound.h) */
} PrAnimFrame;

typedef struct {
    PrAnimFrame f[PR_ANIM_MAX];
    int n, cur;
    uint32_t at; /* the time the current frame started; 0 = not started */
    /* the units' health before the first attack (an attack that hits at once
       has no frame of before: its health bars) */
    int32_t hp0_id[GC_PAWN_MAX];
    int16_t hp0[GC_PAWN_MAX];
    int nhp0;
} PrAnim;

void pr_anim_clear(PrAnim *a);
/* Add a frame: st with marks (NULL: none) for ms. Returns 0, or -1 when full. */
int pr_anim_add(PrAnim *a, const GcState *st, const uint8_t *marks, int ms);
/* The tiles of a 4-neighbour path of pawn id from its tile to tile to (the
   start left out, to included) over tiles without another pawn, a building
   or a mountain (flying pawns: any tile); the count, 0 when there is none.
   Our presentation, not the engine's path. */
int pr_anim_path(const GcState *before, int32_t id, GcPoint to, GcPoint *out, int max);
/* Pawn id of before walks to tile to: one frame per tile of a 4-neighbour
   path over tiles without another pawn, a building or a mountain (flying
   pawns: any tile), each a glide from the tile before; without such a path
   one frame at to. */
void pr_anim_move(PrAnim *a, const GcState *before, int32_t id, GcPoint to);
/* The same along the given path (tiles after the start, the end last; from
   gc_move_path); n 0: one frame at to. */
void pr_anim_move_path(PrAnim *a, const GcState *before, int32_t id, const GcPoint *path, int n, GcPoint to);
/* TP1: the warps between teleport pads that the last action of after logged
   (after->warp), each the game's UnitRift strip on the first pad, then on the
   other (game video 1300, 2026-12-22 05:54:07: as Science_Swap). The caller
   adds the walk or the attack first; pr_anim_attack_fx does both itself. */
void pr_anim_warps(PrAnim *a, const GcState *after);
/* where pawn id of after ended its own walk: the first pad when it warped */
GcPoint pr_anim_walk_end(const GcState *after, int32_t id);
/* An attack that changed before into after: the changed tiles flash three times on
   before, then after with them marked. Nothing when nothing changed. */
void pr_anim_attack(PrAnim *a, const GcState *before, const GcState *after);
/* Health changed from before to after with no attack: a frame of ms for each
   unit in turn (together: one frame), with the alert (a text id; NULL none)
   and, on a unit that lives or not, the strips fx0 and fx1 (NULL none); a unit
   that died shows its death. Nothing when no health changed. */
void pr_anim_hurt(PrAnim *a, const GcState *before, const GcState *after, int ms, int together, const char *alert,
                  const char *fx0, const char *fx1);
/* The tiles with a new spawn mark in after appear one by one, each with the
   alert Alert_Warning for PR_ANIM_WARN_MS. */
void pr_anim_marks(PrAnim *a, const GcState *before, const GcState *after);
/* an effect on the last frame (kind: PR_ANIM_FX_...) */
void pr_anim_fx(PrAnim *a, GcPoint at, int kind, int dx, int dy, const char *name);
/* The time pod arrives on tile at (VM video 2026-12-22 17:24:43, recording
   1340): POD INCOMING for 2 s, 0.4 s more, the burning pod in a straight line
   from the left with its shadow and its smoke, then the crashed pod in a burst
   of smoke (PR_ANIM_FX_POD: the pod shows from now on). */
void pr_anim_pod(PrAnim *a, const GcState *st, GcPoint at);
/* The unit's tile in each frame from k on gets this mark, the tiles without a mark the marks of
   under (NULL: none): the acting enemy's red tile and its move range. */
void pr_anim_mark_unit(PrAnim *a, int k, int32_t id, uint8_t mark, const uint8_t *under);
/* the casualties shown for lost health points of the building on tile at. PROVISIONAL: the
   game draws each building's people at random (saves: 1 health 31 to 189, about 110 on Normal);
   the number is only shown */
int pr_anim_casualties(GcPoint at, int lost);
/* the final battles: only pylons that the mission dropped. A building that an
   effect made shows "0 Casualties" (lab new_building 2026-12-23; tester: "they
   didn't send people down with them"): pr_anim_casualties gives -1 */
void pr_anim_set_no_people(int on);
/* The attack of a pawn on tile from with the rows and their presentation
   fields (gs_rows_fx): the projectile's flight (image NAME_R / NAME_U by the
   direction; NAME_L / NAME_D when the pack has them, else R / U), or the
   shell's arc (image NAME); then the rows' sAnimation animations on their
   tiles on before; then after, with the pawns that moved (pushes) gliding
   from their tiles in before. The death animation ("pawn_death:TYPE") of
   each pawn the attack destroys starts with the impact (the pawn hidden:
   the strip's first frame shows it) and keeps its last frame to the end. Without any
   presentation field: as pr_anim_attack. PROVISIONAL (our timing; the
   image and animation names and offsets are the game's). The duration of
   an animation: anim_ms(ctx, name), the caller's (the pack). */
typedef int (*PrAnimLength)(void *ctx, const char *anim);
void pr_anim_attack_fx(PrAnim *a, const GcState *before, const GcState *after, GcPoint from, const GcDamage *rows,
                       const GsRowFx *fx, int n);
/* The function that gives an animation's length in ms (-1: not in the pack). */
/* Vek emerge: the pawns of after that before does not have come out of the
   ground with their "pawn_emerge:TYPE" animation (the game's emerge strip),
   hidden until it ends. Nothing when no such pawn or animation exists. */
/* After a move: the Old Earth mines that went off (before has the item,
   after not) explode (ExploAir2) in one frame of the after state. */
void pr_anim_items(PrAnim *a, const GcState *before, const GcState *after);
/* The marked tiles at the enemy turn's start, one after the other in the order
   of the marks, 1.02 s each (VM lab 2026-12-26, tools/vm/falllab.py `block`,
   `emerge`, `emerge2`: 17 marks): a Vek comes out (its strip goes on while the
   next mark plays), or the unit or wreck on it is hit: label, health bar, and
   0.17 s later its tile bounces by 5; a unit that dies of it: until its strip and
   its body are gone. before: before the hits (gs_play.h GS_STEP_BLOCKS_BEFORE);
   hit: after them; after: the new Vek are there. */
#define PR_SPAWN_STEP_MS 1020
#define PR_SPAWN_BOUNCE_MS 170
#define PR_SPAWN_BOUNCE -5
void pr_anim_emerge(PrAnim *a, const GcState *before, const GcState *hit, const GcState *after);

/* The grid is at 0 (two losses of 2026-12-22 on the game video, 20 pictures a
   second, 20:32:17 and 20:57:01): the enemy phase stops at the hit; 1 s later
   Vek come out of the ground all over the board, one each 320 ms (15 in both),
   each with its emerge strip; 0.5 s after the last one starts, the scripts'
   Mech_TimeTravel plays on each mech alive, 350 ms apart; 1 s after its first
   beam is seen the mech has no power (its broken picture). */
#define PR_LOST_WAIT_MS 1000
#define PR_LOST_GAP_MS 320
#define PR_LOST_VEK 15
#define PR_LOST_TRAVEL_MS 500
#define PR_LOST_MECH_MS 350
#define PR_LOST_SEEN_MS 2980   /* Mech_TimeTravel (its Lengths): the first picture, empty, 3.06 s, then 18 of 80 ms */
#define PR_LOST_OFF_MS 4060
#define PR_LOST_BEAM_MS 4500
/* cuts the queue after its first frame with the grid at 0 (adds one of now
   when there is none); the board at that time goes to now */
void pr_anim_lost_cut(PrAnim *a, GcState *now);
/* the units of after that before does not have come out, then the mechs leave;
   after gets the mechs without power */
void pr_anim_lost(PrAnim *a, const GcState *before, GcState *after);
/* The victory (Board:StartMechTravel; VM video 2026-12-22 21:54:36): one mech
   after the other, each for PR_LOST_BEAM_MS (Mech_TimeTravel's length): its
   outline in yellow and its line at once, the light at PR_LOST_SEEN_MS, no
   power PR_BYE_OFF_MS after its start; then PR_BYE_END_MS to the explosion.
   st gets the mechs without power. */
#define PR_BYE_OFF_MS 3860
#define PR_BYE_END_MS 2870
void pr_anim_farewell(PrAnim *a, GcState *st);

/* frames n0 and on are one step of an environment that attacks tiles
   (Env_Attack); pr_anim_env_rest, before the next frames are added: the pause
   after it (more 1: another step follows, 0: the Vek do) */
void pr_anim_env_step(PrAnim *a, int n0, const GcState *before, const GcState *after, const GcDamage *rows,
                      const GsRowFx *fx, int n);
void pr_anim_env_rest(PrAnim *a, int more);
/* An effect of no unit from frame n0 on whose rows make chasms (a
   Cataclysm's column): its marks stay and go down with their tiles
   (pr_board_tile_drop), the others go at the start; 1.8 s from the last
   tile's start to the first Vek (1.80, 1.77, 1.80 s: VM videos 1376_002,
   1309_002). Returns 0 when no row makes a chasm. */
#define PR_ANIM_ENV_COLUMN_MS 1800
int pr_anim_env_column(PrAnim *a, int n0, const GcState *before, const GcDamage *rows, int n);
/* the environment has planned: the marks of these tiles (bit x of row y) show
   from now on. more 1: it plans on, 1.3 s for each mark, the first Vek 1.3 s
   after the last one (VM videos 2026-12-22 21:22:32 lightning: 2.79, 4.13,
   5.42, 8.05 s; 21:49:08 the final cave: 2.57, 3.84, 5.24, Vek 7.77 s); 0:
   all at once, with the first Vek (14:10:39 the ice storm). Returns the new
   frame, -1 when nothing is new. */
int pr_anim_env_plan(PrAnim *a, const GcState *st, const uint8_t tiles[GC_BOARD_MAX], int more);
#define PR_ANIM_ENV_PLAN_MS 1310
/* The repairs by smoke (GcState.mend) that after has and before has not: a
   frame of after with the look of a repair on each unit. */
void pr_anim_mends(PrAnim *a, const GcState *before, const GcState *after);
/* The Vek leave the board one by one at the mission end: each its emerge
   strip backwards; the first frame has the mark retreat. */
#define PR_RETREAT_STEP_MS 500
#define PR_RETREAT_MS 4050      /* to the band MISSION COMPLETE */
#define PR_RETREAT_LAST_MS 1000 /* more than 7 Vek: CLOSE MODEL */
void pr_anim_burrow(PrAnim *a, const GcState *st);
/* The piece count of the building on each tile (index y * width + x: the
   board's building_max), for the game's collapse strips
   ("Building<N>A_Collapse<k>": piece k of a building with N pieces); NULL:
   no collapse strips. A destroyed mountain plays "Mountain_Collapse". */
void pr_anim_set_buildings(const int8_t *pieces);
void pr_anim_set_structures(const int16_t *structure_on); /* tiles with a mission structure (>= 0): no collapse strips */
/* The shells of a death effect that put units on their tiles (the Goo
   boss's split; gs_death_shells): those units are hidden from frame
   from_frame on, all shells fly together (the artillery arc), then the
   units show. Game video (comparison 0724_391 at 85 s): the death strip,
   green pieces arc to two tiles in about 0.6 s, the two units appear. */
#define PR_ANIM_SPLIT_MS 600
void pr_anim_death_shells(PrAnim *a, const GcState *before, const GcState *after, int from_frame,
                          const GsDeathShell *s, int n);
void pr_anim_set_length(PrAnimLength f, void *ctx);
/* The frame to draw at time now_ms, or NULL when the queue is done (then it
   is empty again). */
const PrAnimFrame *pr_anim_frame(PrAnim *a, uint32_t now_ms);
/* The part of the current frame that has passed at time now_ms, 0 to 256
   (after pr_anim_frame returned that frame). */
int pr_anim_progress(const PrAnim *a, uint32_t now_ms);
/* The tile (x, y) or a pawn on it differs between a and b (pawn turn flags
   left out). */
int pr_anim_tile_changed(const GcState *a, const GcState *b, int x, int y);

/* 1: this unit leaps or charges in this frame: no bar and no badges (VM
   videos 2026-12-23: the Spider Leader 10:06:14, the train 12:11:05) */
int pr_anim_leaps(const PrAnimFrame *f, int32_t id);

/* Moves the pictures and flashes of frame k to the last frame and drops k: a
   psion's gift shows while the first Vek is selected (VM video 2026-12-23
   10:06:13). -1: something longer than the environment's quick plan (33 ms)
   stands between: nothing changes. */
int pr_anim_merge_fx(PrAnim *a, int k);

#endif
