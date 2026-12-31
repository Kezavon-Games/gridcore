/* gridcore platform: sound effects (M4) from the sound pack (pack/sfx.pak,
 * tools/convert/sound_map.py --pack).
 *
 * The pack is mapped (gp_map_file): its sounds stay on the card until they
 * play. A sound is an OGG file, or "GCPM", u32 rate and 16-bit samples of one
 * channel (install/in_sound.c: copied to the cache, not decoded). A sound is decoded (stb_vorbis) when it is started, in the
 * caller's thread, never in the audio callback, into a cache of decoded
 * sounds with a fixed budget (GP_SFX_CACHE_BYTES, part of the 8 MB audio
 * budget, design notes section 9). The least recently used sounds leave the
 * cache first; a sound that a voice plays stays. Up to GP_SFX_VOICES play at
 * once over the music (gp_sfx_mix in the audio callback). Pure C, no SDL: the
 * backends lock their audio thread around the voice changes (gp_audio_lock).
 */
#ifndef GP_SFX_H
#define GP_SFX_H

#include <stddef.h>
#include <stdint.h>

#define GP_SFX_CACHE_BYTES (4u << 20)
#define GP_SFX_VOICES 8
/* The pack has the game's own levels (dB of its mixer): about -13 dB for the
   battle music, -15 to -5 for most effects. On the small speaker all of it is
   raised by the same factor (x 4096; 8175: 6 dB), so the balance stays the
   game's. PROVISIONAL: the factor is ours. */
#define GP_SFX_MAKEUP 8175

/* The pack's bytes (they must stay valid until gp_sfx_close). 0, or -1 when
   they are not a sound pack (no sound then). */
int gp_sfx_open(const uint8_t *pack, size_t size);
void gp_sfx_close(void);
/* The event of a sound name as the scripts write it ("/weapons/..."); -1 when
   the pack has none. Binary search. */
int gp_sfx_find(const char *name);
/* Start event ev: one of its sounds (pick % count when it has more), at its
   level in the game's mix times volume 0 to 1000. Returns the voice (0 or more), or -1 (no event, no free
   voice: the oldest is replaced; a sound that does not decode). */
int gp_sfx_play(int ev, uint32_t pick, int volume);
/* Decode event ev's sounds into the cache, with nothing played: call it where
   a wait does not show (on the device a long sound takes about 100 ms).
   0, or -1 (no event, a sound that does not decode). */
int gp_sfx_warm(int ev);
/* Add the playing voices to out (frames stereo frames, interleaved; wider
   than 16 bits: the sum is not cut off here, gp_mix.h limits it)
   at rate frames a second (the sounds are resampled to it). Called by
   gp_mix_fill after the music. */
void gp_sfx_mix(int32_t *out, int frames, int rate);
/* the gain (x 4096) of a level from the pack at a volume 0 to 1000 */
int gp_sfx_gain(int level, int volume);
/* the level of the pack's music track; 4096 (as recorded) with no pack open */
int gp_sfx_music_level(void);
/* the effects' volume, 0 to 1000 (the game's settings.lua scale); 1000 at the start */
void gp_sfx_set_volume(int v);
/* counts for the logs and tests: events in the pack, bytes in the cache,
   voices playing, sounds decoded so far */
int gp_sfx_events(void);
size_t gp_sfx_cache_bytes(void);
int gp_sfx_playing(void);
int gp_sfx_decodes(void);

/* the backend's lock of its audio thread (1 lock, 0 unlock); every backend
   has it (gp_sdl12.c, gp_sdl2.c; gp_headless.c: no thread) */
void gp_audio_lock(int on);

#endif
