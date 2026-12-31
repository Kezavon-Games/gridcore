/* Pictures at the size that the game shows them: the same results, to the byte,
 * as tools/convert/pack.py (resample, scale_cells, rotate, ...). RGBA, 4 bytes a pixel.
 * Each function that returns an InImg makes a new one (px NULL: no memory). */
#ifndef IN_IMG_H
#define IN_IMG_H

typedef struct {
    int w, h;
    unsigned char *px;
} InImg;

InImg in_img_new(int w, int h); /* clear */
void in_img_free(InImg *a);
InImg in_img_cut(const InImg *a, int x, int y, int w, int h);

int in_img_round(double v);              /* to the nearest, halves to the even number */
int in_img_scale_place(int v, double f); /* v * f to the nearest, halves away from 0 */

InImg in_img_resample(const InImg *a, double f);                                       /* smooth */
InImg in_img_cells(const InImg *a, int cols, int rows, double fx, double fy);          /* sharp, each frame of its own */
InImg in_img_rotate(const InImg *a, double degrees);                                   /* clockwise, smooth */
InImg in_img_mirror(const InImg *a);                                                   /* left to right */
InImg in_img_half(const InImg *a);                                                     /* the pixels at odd places */
InImg in_img_outline(const InImg *a);                                                  /* the interface's blue-grey line round it */
InImg in_img_blast(const InImg *a, double f, int most_w, int most_h);                  /* the lower right quarter */
void in_img_tint(InImg *a, int r, int g, int b);                                       /* one colour, its alpha stays */
void in_img_over(InImg *to, const InImg *a, int x, int y);                             /* a on to */

#endif
