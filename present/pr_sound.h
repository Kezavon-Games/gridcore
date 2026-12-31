/* gridcore presentation: the sounds that the game's program plays itself
 * (M4): a unit's move, hit and death, and the board's own events. The
 * scripts name none of these in an effect row; what they give is the unit
 * type's SoundLocation (a folder of the sound pack: move, hurt, death).
 *
 * Pure: it reads the state of the frame before and the new frame of the
 * animation queue and lists the sounds that start with the frame. The caller
 * finds the names in the pack and plays them (platform/main_viewer.c).
 *
 * PROVISIONAL: which event plays which
 * sound follows the names of the pack and the scripts' fields; the moment is
 * ours (the frame where the change shows). Evidence that closes it: a
 * recording of the game with its sound on.
 */
#ifndef PR_SOUND_H
#define PR_SOUND_H

#include "pr_anim.h"

#define PR_SOUND_MAX 16

typedef struct {
    char type[GC_TYPE_LEN]; /* a unit type: name is in its SoundLocation folder; "": name is whole */
    char name[64];
} PrSound;

/* The sounds that start with frame f after the state prev (NULL: the first
   frame, no change of state is known). Each sound once a frame (three hit
   buildings: one sound). The rows' own sounds (PR_ANIM_FX_SOUND) come first.
   Returns the count, at most max. */
int pr_sound_frame(const GcState *prev, const PrAnimFrame *f, PrSound *out, int max);

#endif
