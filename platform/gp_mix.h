/* gridcore platform: the last stage of the sound: music (gp_music.h) plus
 * effects (gp_sfx.h), a low cut and a limiter.
 *
 * The Miyoo's speaker cannot play low notes: they move its cone far and make
 * the other sounds crackle (tester 2026-12-21; 46 % of the battle music's
 * energy is below 150 Hz). The low cut (4th order) takes them
 * away. The limiter lowers the whole for a moment where the sum would be cut
 * off at the 16-bit limit (that is a crackle of its own). The backends call
 * gp_mix_fill from their audio callback. Pure C, no SDL.
 */
#ifndef GP_MIX_H
#define GP_MIX_H

#include <stdint.h>

#define GP_MIX_BLOCK 64      /* frames; the sound is this much later (2 ms) */
#define GP_MIX_CEILING 29200 /* the highest output: -1 dB */
#define GP_MIX_LOW_CUT 250   /* Hz, at the start (200 to 2026-12-21: "the bassier parts" still crackle). PROVISIONAL */

/* frames stereo frames (interleaved 16-bit) at rate frames a second */
void gp_mix_fill(int16_t *out, int frames, int rate);
/* the same at 1.5 times the rate (the mix at rate, the output at rate * 3 / 2).
   The Miyoo's audio server passes 48000 Hz through as it is; any other rate it
   converts itself, each block of 256 frames alone, half a frame lost at each
   block's end: a tone of 1 kHz got noise 26 dB below it, one of 4 kHz 14 dB.
   So the backend asks for 48000 and the 32000 Hz mix is converted here. */
void gp_mix_fill_up(int16_t *out, int frames, int rate);
/* the conversion alone, from any source (gp_mix_fill; the tests) */
void gp_mix_up(int16_t *out, int frames, void (*src)(int16_t *out, int frames, int rate), int rate);
/* the low cut's frequency, 0 (off: headphones) to 1000 Hz */
void gp_mix_set_low_cut(int hz);
/* the stage alone, for the tests: one block of wide samples, in place */
void gp_mix_block(int32_t *mix, int rate);
/* forget the past sound (a new stream) */
void gp_mix_reset(void);

#endif
