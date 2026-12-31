/* gp_music.c as the Miyoo compiles it: long is 32 bits there (2026-12-21: a
 * loop point over 67 s was negative, the islands' maps had no music). The
 * headers come first, so only our own code gets the short long. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gp_music.h"
#include "gp_sfx.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#define long int
#include "../../platform/gp_music.c"
