/* gridcore core: replay script inputs (format: tools/convert/replay.py).
 *
 * Parses the lines of one input (the 'in' line and the row lines after it)
 * and applies the input to a state. Text from memory: no file I/O, no heap.
 * Used by the replay tests (tests/core/replay_run.h) and the replay viewer.
 */
#ifndef GC_REPLAY_H
#define GC_REPLAY_H

#include "gc_effect.h"
#include "gc_state.h"

#define GC_INPUT_LINE 160
#define GC_INPUT_ROWS 256

typedef struct {
    char line[GC_INPUT_LINE]; /* "in ..." */
    int nrows;
    GcDamage rows[GC_INPUT_ROWS]; /* 'fx' / 'qfx' rows, with 'fxx' / 'qfxx' move extras */
    GcPawn spawn;                 /* 'in spawn' with its 'maxhp' and 'extra' lines */
} GcInput;

/* Start a new input from its 'in ...' line. */
void gc_input_begin(GcInput *in, const char *line);

/* Add one line that follows the 'in' line. Returns 1 when the line is one of
   this input's rows ('fx', 'qfx', 'fxx', 'qfxx', 'maxhp', 'extra'), else 0.
   Other row kinds of the script layer (env, mhook, ...) return 0. */
int gc_input_add_line(GcInput *in, const char *line);

/* Apply the input to the state. Returns 0, or -1 when the line is not an
   input the core knows or the core refuses it. */
int gc_input_apply(GcState *st, const GcInput *in);

#endif
