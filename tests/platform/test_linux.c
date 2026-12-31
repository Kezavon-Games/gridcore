/* Tests for platform/gp_linux.c, the file functions of the device build (the
 * headless viewer has its own, so its runs do not cover these). */
#include <stdio.h>
#include <string.h>

#include "../test.h"
#include "gp.h"

/* more files at one time than the mapping list holds, closed in the order they
   were opened (2026-12-21: only the last mapped file was known; the first one
   went to free(), and the battle's end aborted) */
TEST(map_many_files)
{
    enum { N = 12 };
    const uint8_t *d[N];
    size_t size[N];
    char path[64];
    for (int i = 0; i < N; i++) {
        snprintf(path, sizeof path, "test_linux_%d.tmp", i);
        FILE *f = fopen(path, "wb");
        CHECK(f != NULL);
        if (!f)
            return;
        for (int k = 0; k <= i; k++)
            fputc('a' + i, f);
        fclose(f);
        d[i] = gp_map_file(path, &size[i]);
        CHECK(d[i] != NULL);
        CHECK_EQ((int)size[i], i + 1);
        remove(path);
    }
    for (int i = 0; i < N; i++) {
        CHECK_EQ(d[i][i], 'a' + i); /* still there after the others closed */
        gp_unmap_file(d[i], size[i]);
    }
    gp_unmap_file(NULL, 0);
}

int main(void)
{
    RUN(map_many_files);
    return test_report();
}
