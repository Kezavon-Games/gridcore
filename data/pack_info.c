/* gridcore_pack_info PACK [NAME...]: check a device pack and print its
 * counts; for each NAME print the image or animation entry. PC tool. */
#include <stdio.h>
#include <stdlib.h>

#include "gd_pack.h"

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s PACK [NAME...]\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *data = size > 0 ? malloc((size_t)size) : NULL; /* malloc: aligned for pixels */
    if (!data || fread(data, 1, (size_t)size, f) != (size_t)size) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        fclose(f);
        free(data);
        return 1;
    }
    fclose(f);
    GdPack pk;
    int rc = gd_pack_parse(&pk, data, (size_t)size);
    if (rc != GD_PACK_OK) {
        fprintf(stderr, "%s: %s\n", argv[1], gd_pack_error(rc));
        free(data);
        return 1;
    }
    long pixels = 0, located = 0, split = 0;
    for (int i = 0; i < pk.image_count; i++) {
        GdImage im;
        gd_pack_image_at(&pk, i, &im);
        pixels += (long)im.width * im.height;
        located += (im.flags & GD_IMAGE_HAS_LOCATION) != 0;
    }
    for (int i = 0; i < pk.anim_count; i++) {
        GdAnim an;
        gd_pack_anim_at(&pk, i, &an);
        split += an.frame_w > 0;
    }
    printf("pack ok: %ld bytes, %d images (%ld with a location, %ld pixels), %d animations (%ld split)\n", size,
           pk.image_count, located, pixels, pk.anim_count, split);
    for (int a = 2; a < argc; a++) {
        GdImage im;
        GdAnim an;
        if (gd_pack_find_image(&pk, argv[a], &im) >= 0)
            printf("image %s: %d x %d, location %s %d %d\n", im.name, im.width, im.height,
                   im.flags & GD_IMAGE_HAS_LOCATION ? "yes" : "no", im.loc_x, im.loc_y);
        else if (gd_pack_find_anim(&pk, argv[a], &an) >= 0) {
            gd_pack_image_at(&pk, an.image, &im);
            printf("anim %s: image %s, pos %.1f %.1f, frames %d (width %d), time %d ms, height %d, loop %d\n",
                   an.name, im.name, an.pos_x2 / 2.0, an.pos_y2 / 2.0, an.frames, an.frame_w, an.time_ms,
                   an.height, an.loop);
        } else
            printf("%s: not in the pack\n", argv[a]);
    }
    free(data);
    return 0;
}
