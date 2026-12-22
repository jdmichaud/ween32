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
        /* A stroke a quarter of a pixel wide between two columns of centres,
         * four lines high: no centre is inside it. */
        const long xs[4] = { 40, 40, 56, 56 }, ys[4] = { 0, 256, 256, 0 };
        CHECK(!strcmp(one_contour(xs, ys, on4, 4, 0, 0, 1, 0, 3), "#./#./#./#."),
              "a span without a centre lights the pixel at its left");
        CHECK(!strcmp(one_contour(xs, ys, on4, 4, WEEN_SCAN_NO_DROPOUTS, 0, 1, 0, 3), "../../../.."),
              "nothing without drop-out control");
        CHECK(!strcmp(one_contour(xs, ys, on4, 4, WEEN_SCAN_NO_STUBS, 0, 1, 0, 3), "../#./#./.."),
              "the two ends of the stroke are stubs: the outline does not go on past them");
        /* Nearer the right column: the smart mode takes the nearest pixel. */
        const long right[4] = { 72, 72, 88, 88 };
        CHECK(!strcmp(one_contour(right, ys, on4, 4, WEEN_SCAN_SMART, 0, 1, 0, 3), ".#/.#/.#/.#"),
              "the smart mode lights the pixel nearest to the middle of the span");
        CHECK(!strcmp(one_contour(right, ys, on4, 4, 0, 0, 1, 0, 3), "#./#./#./#."),
              "the plain mode still lights the left one");
    }
    {
        /* A flat stroke between two lines of centres: the columns see it. */
        const long xs[4] = { 0, 0, 256, 256 }, ys[4] = { 40, 56, 56, 40 };
        CHECK(!strcmp(one_contour(xs, ys, on4, 4, 0, 0, 3, 0, 1), "..../####"),
              "a column span without a centre lights the pixel below");
    }
    {
        /* Four control points and no point on the curve: a round dot. The
         * points between them are whole 1/64, the half going up. */
        const long xs[4] = { 0, 128, 256, 128 }, ys[4] = { 128, 256, 128, 0 };
        static const unsigned char off4[4] = { 0, 0, 0, 0 };
        CHECK(!strcmp(one_contour(xs, ys, off4, 4, 0, 0, 3, 0, 3), "..../.##./.##./...."),
              "a contour of control points only is a closed curve");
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
