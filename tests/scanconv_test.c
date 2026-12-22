/* The scan converter (src/scanconv.c): which pixels an outline lights, by
 * the rules measured on Windows 2000. Coordinates are 1/64 of a pixel; the
 * centre of pixel (i, k) is at (64 i + 32, 64 k + 32). */

#include <stdio.h>
#include <string.h>

#include "../src/scanconv.h"

static int g_failures = 0;

#define CHECK(cond, name)                                                      \
    do {                                                                       \
        if (cond) {                                                            \
            printf("ok   %s\n", name);                                         \
        } else {                                                               \
            printf("FAIL %s\n", name);                                         \
            g_failures++;                                                      \
        }                                                                      \
    } while (0)

/* The lit pixels as text, the top line first, over columns x0..x1 and
 * lines y1 down to y0: '#' lit, '.' not, '/' between lines. */
static const char *picture(const ween_scan_bitmap *m, int x0, int x1, int y0, int y1)
{
    static char out[512];
    int n = 0;
    for (int k = y1; k >= y0; k--) {
        for (int i = x0; i <= x1; i++) {
            int in = i >= m->left && i < m->left + m->width && k >= m->bottom && k < m->bottom + m->rows;
            out[n++] = in && m->bits[(k - m->bottom) * m->width + (i - m->left)] ? '#' : '.';
        }
        out[n++] = k > y0 ? '/' : 0;
    }
    return out;
}

static const char *one_contour(const long *xs, const long *ys, const unsigned char *on, int n, int mode, int x0,
                               int x1, int y0, int y1)
{
    static char kept[512];
    ween_scan_bitmap m;
    int end = n - 1;
    if (ween_scan_convert(xs, ys, on, &end, 1, mode, &m))
        return "error";
    strcpy(kept, picture(&m, x0, x1, y0, y1));
    ween_scan_free(&m);
    return kept;
}

static const char *contours(const long *xs, const long *ys, const unsigned char *on, const int *ends, int count,
                            int mode, int x0, int x1, int y0, int y1)
{
    static char kept[512];
    ween_scan_bitmap m;
    if (ween_scan_convert(xs, ys, on, ends, count, mode, &m))
        return "error";
    strcpy(kept, picture(&m, x0, x1, y0, y1));
    ween_scan_free(&m);
    return kept;
}

int main(void)
{
    static const unsigned char on4[4] = { 1, 1, 1, 1 };
    {
        /* A square from (1, 1) to (3, 3) pixels: four centres inside. */
        const long xs[4] = { 64, 64, 192, 192 }, ys[4] = { 64, 192, 192, 64 };
        CHECK(!strcmp(one_contour(xs, ys, on4, 4, 0, 0, 3, 0, 3), "..../.##./.##./...."),
              "a pixel is lit when its centre is inside the outline");
        const long back[4] = { 192, 192, 64, 64 };
        CHECK(!strcmp(one_contour(back, ys, on4, 4, 0, 0, 3, 0, 3), "..../.##./.##./...."),
              "whichever way the contour turns");
    }
    {
        /* Its sides through the centres 32 and 160: the centres on a side count. */
        const long xs[4] = { 32, 32, 160, 160 }, ys[4] = { 32, 160, 160, 32 };
        CHECK(!strcmp(one_contour(xs, ys, on4, 4, 0, 0, 3, 0, 3), "..../###./###./###."),
              "a centre on the outline is lit, on every side");
    }
    {
        /* A stroke a quarter of a pixel wide and four lines high, between
         * the columns of centres 1 and 2, with a block a pixel wide on each
         * side (columns 0 and 4): no centre is inside the stroke. */
        long xs[12] = { 0, 0, 64, 64, 256, 256, 320, 320, 104, 104, 120, 120 };
        const long ys[12] = { 0, 256, 256, 0, 0, 256, 256, 0, 0, 256, 256, 0 };
        static const unsigned char on12[12] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
        const int ends[3] = { 3, 7, 11 };
        CHECK(!strcmp(contours(xs, ys, on12, ends, 3, 0, 0, 4, 0, 3), "##..#/##..#/##..#/##..#"),
              "a span without a centre lights the pixel at its left");
        CHECK(!strcmp(contours(xs, ys, on12, ends, 3, WEEN_SCAN_NO_DROPOUTS, 0, 4, 0, 3), "#...#/#...#/#...#/#...#"),
              "nothing without drop-out control");
        CHECK(!strcmp(contours(xs, ys, on12, ends, 3, WEEN_SCAN_NO_STUBS, 0, 4, 0, 3), "#...#/##..#/##..#/#...#"),
              "the two ends of the stroke are stubs: the outline does not go on past them");
        /* Nearer the right column: the smart mode takes the nearest pixel. */
        xs[8] = xs[9] = 136;
        xs[10] = xs[11] = 152;
        CHECK(!strcmp(contours(xs, ys, on12, ends, 3, WEEN_SCAN_SMART, 0, 4, 0, 3), "#.#.#/#.#.#/#.#.#/#.#.#"),
              "the smart mode lights the pixel nearest to the middle of the span");
        CHECK(!strcmp(contours(xs, ys, on12, ends, 3, 0, 0, 4, 0, 3), "##..#/##..#/##..#/##..#"),
              "the plain mode still lights the left one");
    }
    {
        /* The same turned a quarter: a flat stroke between two lines. */
        const long xs[12] = { 0, 0, 256, 256, 0, 0, 256, 256, 0, 0, 256, 256 };
        const long ys[12] = { 0, 64, 64, 0, 256, 320, 320, 256, 104, 120, 120, 104 };
        static const unsigned char on12[12] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
        const int ends[3] = { 3, 7, 11 };
        CHECK(!strcmp(contours(xs, ys, on12, ends, 3, 0, 0, 3, 0, 4), "####/..../..../####/####"),
              "a column span without a centre lights the pixel below");
    }
    {
        /* A stroke alone: the box of the glyph is rounded from 104 and
         * 120, which leaves the pixel at the left outside it. */
        const long xs[4] = { 104, 104, 120, 120 }, ys[4] = { 0, 256, 256, 0 };
        CHECK(!strcmp(one_contour(xs, ys, on4, 4, 0, 0, 3, 0, 3), "..#./..#./..#./..#."),
              "a pixel outside the box of the glyph gives way to the other one");
    }
    {
        /* A frame a fifth of a pixel thick, from 104 to 520 (the box of
         * the missing glyph of Arial at 13 pixels): each side lights the
         * pixels inside the rounded box, columns 2 to 7 and lines 0 to 7. */
        const long xs[8] = { 104, 104, 520, 520, 117, 507, 507, 117 };
        const long ys[8] = { 0, 520, 520, 0, 13, 13, 507, 507 };
        static const unsigned char on8[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };
        const int ends[2] = { 3, 7 };
        ween_scan_bitmap m;
        CHECK(ween_scan_convert(xs, ys, on8, ends, 2, WEEN_SCAN_NO_STUBS, &m) == 0 &&
                  !strcmp(picture(&m, 1, 8, -1, 8),
                          "......../.######./.#....#./.#....#./.#....#./.#....#./.#....#./.#....#./.######./........"),
              "a drop-out outside the box of the glyph lights the pixel inside it");
        ween_scan_free(&m);
    }
    {
        /* Four control points and no point on the curve: a round dot. The
         * points between them are whole 1/64, the half going up. Its
         * lowest point is on the line of row 0: a drop-out there, as
         * under the lowest corner of a diamond (mode 0 keeps stubs). */
        const long xs[4] = { 0, 128, 256, 128 }, ys[4] = { 128, 256, 128, 0 };
        static const unsigned char off4[4] = { 0, 0, 0, 0 };
        CHECK(!strcmp(one_contour(xs, ys, off4, 4, 0, 0, 3, 0, 3), "..../.##./.##./.#.."),
              "a contour of control points only is a closed curve");
    }
    {
        /* A centre exactly on the inside of a curve counts as on the side
         * of the control point (the top of Arial's `9` at 55 pixels): the
         * pixel is lit when the black is on that side, and not when it is
         * on the side of the chord. The centre of pixel (18, 38) is the
         * middle of the curve. */
        const long cx[3] = { 957, 1194, 1391 }, cy[3] = { 2496, 2496, 2368 };
        static const unsigned char curve3[3] = { 1, 0, 1 };
        const long kx[4] = { 957, 1194, 1391, 1391 }, ky[4] = { 2496, 2496, 2368, 2496 };
        static const unsigned char curve4[4] = { 1, 0, 1, 1 };
        CHECK(!strcmp(one_contour(cx, cy, curve3, 3, WEEN_SCAN_NO_DROPOUTS, 18, 18, 38, 38), "."),
              "a centre on a curve is not lit when the black is on the side of the chord");
        CHECK(!strcmp(one_contour(kx, ky, curve4, 4, WEEN_SCAN_NO_DROPOUTS, 18, 18, 38, 38), "#"),
              "and is lit when the black is on the side of the control point");
    }
    {
        /* A curve that turns back in y is cut where it turns, the points
         * of the cut rounded to 1/64: Arial Bold `\252` at 9 pixels, whose
         * curve from (0, 329) by (18, 353) to (36, 352) turns just under
         * the centre of pixel (0, 5). Windows leaves that pixel dark. */
        const long xs[52] = { 64, 0, 7, 51, 95, 141, 164, 180, 187, 192, 192, 192, 192, 192, 192, 142, 138, 135, 109, 71, 38, 0, 0, 0, 18, 36, 50, 91, 115, 128, 128, 128, 122, 115, 98, 83, 76, 70, 64, 128, 122, 111, 81, 75, 64, 64, 64, 79, 91, 107, 128, 128 };
        const long ys[52] = { 384, 384, 416, 448, 448, 448, 438, 431, 414, 404, 374, 311, 284, 265, 256, 256, 263, 276, 256, 256, 256, 287, 311, 329, 353, 352, 364, 372, 376, 380, 381, 383, 383, 384, 384, 384, 384, 384, 384, 346, 344, 343, 340, 339, 336, 330, 326, 320, 320, 320, 331, 341 };
        static const unsigned char on_a[52] = { 1, 1, 0, 0, 1, 0, 1, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1, 0, 0, 1, 0, 0, 1 };
        const int ends[2] = { 38, 51 };
        CHECK(!strcmp(contours(xs, ys, on_a, ends, 2, WEEN_SCAN_NO_STUBS, 0, 2, 4, 6), "###/.##/###"),
              "a curve is cut where it turns back in y, at a whole 1/64");
    }
    {
        /* A glyph that no column passes through at a centre has no stub
         * test: Arial `I` at 6 pixels, a stem between two columns, keeps
         * its two end rows. Windows lights four pixels. */
        const long xs[8] = { 36, 36, 72, 72, 160, 160, 288, 288 };
        const long ys[8] = { 0, 275, 275, 0, 64, 192, 192, 64 };
        static const unsigned char on8[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };
        const int ends[2] = { 3, 7 };
        CHECK(!strcmp(contours(xs, ys, on8, ends, 1, WEEN_SCAN_NO_STUBS, 0, 1, 0, 4), "../.#/.#/.#/.#"),
              "a stem that no column passes through keeps its end rows");
        /* With a second contour that a column passes through, the test
         * is back and the end rows are stubs. */
        CHECK(!strcmp(contours(xs, ys, on8, ends, 2, WEEN_SCAN_NO_STUBS, 0, 1, 0, 4), "../../.#/.#/.."),
              "the end rows are stubs when a column passes through the glyph");
    }
    {
        /* An outline that only touches a side of the square crosses it
         * twice: Arial `!` at 5 pixels. The top of the dot lies on the
         * line of row 0, under the thin end of the stem, so the span of
         * row 1 is no stub. Windows lights the four rows. */
        const long xs[10] = { 36, 28, 28, 62, 62, 54, 29, 29, 61, 61 };
        const long ys[10] = { 57, 178, 229, 229, 178, 57, 0, 32, 32, 0 };
        static const unsigned char on10[10] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
        const int ends[2] = { 5, 9 };
        CHECK(!strcmp(contours(xs, ys, on10, ends, 2, WEEN_SCAN_NO_STUBS, 0, 0, 0, 4), "./#/#/#/#"),
              "an outline that touches the next line from below is no stub");
    }
    {
        /* A curve that is level at its end on a scan line goes the way it
         * bends: Arial `B` at 6 pixels, whose lower counter has its floor
         * on the line of row 0 and rises from it in a curve. The pixel
         * right of the floor is ink; Windows lights it. */
        const long xs[43] = { 28, 28, 131, 163, 201, 222, 222, 222, 203, 184, 209, 236, 236, 236, 219, 195, 159, 133, 65, 124, 148, 159, 173, 187, 187, 187, 173, 149, 119, 65, 65, 133, 151, 158, 170, 187, 198, 198, 198, 182, 154, 128, 65 };
        const long ys[43] = { 0, 275, 275, 275, 258, 224, 205, 187, 156, 146, 139, 104, 80, 60, 27, 9, 0, 0, 159, 159, 159, 163, 167, 186, 200, 214, 235, 242, 242, 242, 32, 32, 32, 34, 36, 47, 67, 80, 95, 118, 127, 127, 127 };
        static const unsigned char on_b[43] = { 1, 1, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 1, 1, 1, 0, 1, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1 };
        const int ends[3] = { 17, 29, 42 };
        CHECK(!strcmp(contours(xs, ys, on_b, ends, 3, WEEN_SCAN_NO_STUBS, 0, 3, 0, 3), "###./#.#./##.#/###."),
              "a curve level at its end on a scan line is crossed once");
    }
    {
        ween_scan_bitmap m;
        CHECK(ween_scan_convert(NULL, NULL, NULL, NULL, 0, 0, &m) == 0 && m.bits == NULL && m.width == 0,
              "no contour, no pixel");
    }
    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("all scan converter tests passed\n");
    return 0;
}
