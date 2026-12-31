#define _DEFAULT_SOURCE /* getrusage */
/* gridcore_sound_make GAME_DIR OUT_DIR [MEASURED]: in_sound.h on the command line
 * (MEASURED: tools/convert/sound_measured.txt)
 * gridcore_sound_make --decode FILE.ogg...: what a music file costs while it plays */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

#include "in_sound.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

/* the first 60 s as the game reads them (platform/gp_music.c: small pieces from the file) */
static void decode(const char *path)
{
    static short out[2 * 1024];
    stb_vorbis *v = stb_vorbis_open_filename(path, NULL, NULL);
    if (!v) {
        printf("%s: no file\n", path);
        return;
    }
    stb_vorbis_info i = stb_vorbis_get_info(v);
    struct timespec a, b;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &a);
    long n = 0;
    for (int k = 1; k > 0 && n < 60L * (long)i.sample_rate; n += k)
        k = stb_vorbis_get_samples_short_interleaved(v, 2, out, 2048);
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &b);
    stb_vorbis_close(v);
    double s = (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9, len = (double)n / i.sample_rate;
    printf("%s: %u a second, %.1f s of music in %.2f s: %.1f %% of the processor\n", path, i.sample_rate, len, s, len > 0 ? 100 * s / len : 0);
}

int main(int argc, char **argv)
{
    if (argc > 2 && strcmp(argv[1], "--decode") == 0) {
        for (int i = 2; i < argc; i++)
            decode(argv[i]);
        return 0;
    }
    if (argc != 3 && argc != 4) {
        fprintf(stderr, "usage: gridcore_sound_make GAME_DIR OUT_DIR [MEASURED]\n");
        return 2;
    }
    static char text[1 << 16];
    if (argc == 4) {
        FILE *f = fopen(argv[3], "rb");
        if (!f) {
            fprintf(stderr, "no file %s\n", argv[3]);
            return 1;
        }
        text[fread(text, 1, sizeof text - 1, f)] = 0;
        fclose(f);
    }
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    InSoundReport rep;
    int rc = in_sound_make(&(InSound){ argv[1], argv[2], text, NULL, NULL }, &rep);
    clock_gettime(CLOCK_MONOTONIC, &b);
    printf("%s: %d sounds in %d events, %d tracks in %d files, %.1f MB\n", rc ? rep.error : "ok", rep.sounds, rep.events, rep.tracks, rep.files, rep.bytes / 1e6);
    struct rusage u;
    if (getrusage(RUSAGE_SELF, &u) == 0)
        printf("%.1f s; processor %.1f + %.1f s; memory %.1f MB\n", (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9,
               (double)u.ru_utime.tv_sec + (double)u.ru_utime.tv_usec / 1e6, (double)u.ru_stime.tv_sec + (double)u.ru_stime.tv_usec / 1e6, (double)u.ru_maxrss / 1024);
    return rc ? 1 : 0;
}
