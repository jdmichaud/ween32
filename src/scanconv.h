/* Scan conversion of a TrueType outline as Windows 2000 does it.
 *
 * The outline is in 26.6, the y axis up. A pixel (i, k) has its centre
 * at (64 i + 32, 64 k + 32).
 */
#ifndef WEEN_SCANCONV_H
#define WEEN_SCANCONV_H

/* The scan mode, as the SCANTYPE instruction leaves it. */
#define WEEN_SCAN_NO_STUBS    1 /* a drop-out that is a stub lights nothing */
#define WEEN_SCAN_NO_DROPOUTS 2 /* no drop-out control */
#define WEEN_SCAN_SMART       4 /* a drop-out lights the pixel nearest to its middle */

typedef struct ween_scan_bitmap {
    int left;            /* i of the first column */
    int bottom;          /* k of the first line */
    int width, rows;
    unsigned char *bits; /* one byte a pixel, the bottom line first */
} ween_scan_bitmap;

/* Fills `out` (free it with ween_scan_free). `xs`, `ys`, `on` hold the
 * points; `ends[c]` is the index of the last point of contour c.
 * Returns 0, or -1 when memory is short. An empty outline gives a
 * bitmap of no pixel. */
int ween_scan_convert(const long *xs, const long *ys, const unsigned char *on, const int *ends, int contours, int mode,
            ween_scan_bitmap *out);
void ween_scan_free(ween_scan_bitmap *bitmap);

#endif
