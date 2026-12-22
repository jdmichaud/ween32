/* See scanconv.h. The rules, each measured on the bitmaps of Windows 2000
 * (Arial, 1 to 128 pixels; third_party/freetype/README.md
 * says how the outlines were compared):
 *
 *  - the point between two control points is a whole 1/64, the half up;
 *  - a curve that turns back in y is cut where it turns, the three new
 *    points rounded to the nearest 1/64;
 *  - a pixel is lit when its centre is inside the outline (non-zero
 *    winding) or on it; but a centre exactly on the inside of a curve
 *    counts as on the side of the control point of the curve;
 *  - a span that holds no centre is a drop-out: it lights the pixel at
 *    its left (below, for a column) when neither neighbour is lit; a
 *    pixel outside the box of the glyph (its extremes rounded to the
 *    nearest pixel edge) gives way to the other one;
 *  - but not when it is a stub: on each side of its line, the two edges
 *    of the span must go on, along the outline, out of the square of the
 *    four centres around the span, without coming back to the line.
 */
#include "scanconv.h"

#include <math.h>
#include <stdlib.h>

typedef struct Seg {
    long x0, y0, x1, y1, x2, y2; /* a line when !conic: (x0, y0) to (x2, y2) */
    int conic;
    int prev, next; /* the segments before and after it on its contour */
} Seg;

typedef struct Cross {
    double pos;
    int dir;
    int seg;  /* the segment that crosses */
    double t; /* and where on it, 0 to 1 */
} Cross;

/* The crossings of the lines of one direction, line by line. */
typedef struct Lines {
    int first, count; /* index of the first line, number of lines */
    int *start;       /* count + 1 offsets into `all` */
    Cross *all;
} Lines;

static long middle(long a, long b) {
    long sum = a + b + 1;
    return sum >= 0 ? sum / 2 : -((-sum + 1) / 2);
}

static long floor_div(long a, long b) {
    long q = a / b;
    return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}

/* Index of the first centre at or after `v`, and of the last at or before it. */
static long centre_ceil(double v) {
    return (long)ceil((v - 32.0) / 64.0);
}
static long centre_floor(double v) {
    return (long)floor((v - 32.0) / 64.0);
}
#define CENTRE(i) ((long)(i) * 64 + 32)

/* v / q rounded to the nearest whole number, the half up; q > 0. */
static long long nearest(long long v, long long q) {
    long long n = 2 * v + q, d = 2 * q;
    long long r = n / d;
    return (n % d != 0 && n < 0) ? r - 1 : r;
}

/* Appends a curve, cut in two where it turns back in y: Windows fills
 * with curves that only rise or only fall, and rounds the points of the
 * cut to the nearest 1/64 (Arial Bold 9, `ª`; Arial 15, `µ`). */
static void add_curve(Seg *segs, int *n, Seg s) {
    int turns = (s.y1 > s.y0 && s.y1 > s.y2) || (s.y1 < s.y0 && s.y1 < s.y2);
    if (!turns) {
        segs[(*n)++] = s;
        return;
    }
    /* The turn is at t = p / q. */
    long long p = s.y0 - s.y1, q = s.y0 - 2 * s.y1 + s.y2;
    if (q < 0) {
        p = -p;
        q = -q;
    }
    long ax = (long)nearest(s.x0 * q + p * (s.x1 - s.x0), q);
    long bx = (long)nearest(s.x1 * q + p * (s.x2 - s.x1), q);
    long mx = (long)nearest(s.x0 * q * q + 2 * p * q * (s.x1 - s.x0) + p * p * (s.x0 - 2 * s.x1 + s.x2), q * q);
    long my = (long)nearest(s.y0 * q * q + 2 * p * q * (s.y1 - s.y0) + p * p * (s.y0 - 2 * s.y1 + s.y2), q * q);
    segs[(*n)++] = (Seg){s.x0, s.y0, ax, my, mx, my, 1, 0, 0};
    segs[(*n)++] = (Seg){mx, my, bx, my, s.x2, s.y2, 1, 0, 0};
}

static int segments(const long *xs, const long *ys, const unsigned char *on, const int *ends, int contours,
                    Seg **out) {
    int total = ends[contours - 1] + 1;
    /* a point gives two curves at most, each cut in two at most */
    Seg *segs = malloc(sizeof(Seg) * (size_t)(4 * total + 2 * contours + 2));
    int n = 0, first = 0;
    if (!segs) return -1;
    for (int c = 0; c < contours; c++) {
        int last = ends[c], count = last - first + 1, start = -1, ring = n;
        long cx, cy, kx = 0, ky = 0, fx, fy;
        int have = 0;
        if (count >= 2) {
            for (int i = 0; i < count && start < 0; i++)
                if (on[first + i]) start = i;
            if (start < 0) {
                fx = middle(xs[last], xs[first]);
                fy = middle(ys[last], ys[first]);
            } else {
                fx = xs[first + start];
                fy = ys[first + start];
            }
            cx = fx;
            cy = fy;
            /* every other point in order, then back to the first */
            for (int i = 1; i <= count + (start < 0 ? 1 : 0); i++) {
                long px, py;
                int is_on;
                if (start < 0 && i <= count) {
                    px = xs[first + i - 1];
                    py = ys[first + i - 1];
                    is_on = 0;
                } else if (start < 0 || i == count) {
                    px = fx;
                    py = fy;
                    is_on = 1;
                } else {
                    int at = first + (start + i) % count;
                    px = xs[at];
                    py = ys[at];
                    is_on = on[at];
                }
                if (!is_on && have) {
                    long mx = middle(kx, px), my = middle(ky, py);
                    add_curve(segs, &n, (Seg){cx, cy, kx, ky, mx, my, 1, 0, 0});
                    cx = mx;
                    cy = my;
                    kx = px;
                    ky = py;
                } else if (!is_on) {
                    kx = px;
                    ky = py;
                    have = 1;
                } else {
                    if (have)
                        add_curve(segs, &n, (Seg){cx, cy, kx, ky, px, py, 1, 0, 0});
                    else if (cx != px || cy != py)
                        segs[n++] = (Seg){cx, cy, cx, cy, px, py, 0, 0, 0};
                    cx = px;
                    cy = py;
                    have = 0;
                }
            }
        }
        for (int i = ring; i < n; i++) {
            segs[i].prev = i == ring ? n - 1 : i - 1;
            segs[i].next = i == n - 1 ? ring : i + 1;
        }
        first = last + 1;
    }
    *out = segs;
    return n;
}

/* Appends the crossings of `s` with the line coordinate == c. `rows`:
 * the line is y == c and positions are x; otherwise x == c and y. */
static int cross_one(const Seg *s, int index, long c, int rows, Cross *out) {
    long a0 = rows ? s->x0 : s->y0, b0 = rows ? s->y0 : s->x0;
    long a1 = rows ? s->x1 : s->y1, b1 = rows ? s->y1 : s->x1;
    long a2 = rows ? s->x2 : s->y2, b2 = rows ? s->y2 : s->x2;
    int n = 0;
    if (!s->conic) {
        long lo = b0 < b2 ? b0 : b2, hi = b0 < b2 ? b2 : b0;
        if (b0 == b2 || c < lo || c >= hi) return 0;
        /* one division: exact when the crossing is at a whole 1/64 */
        out[n].pos = (double)(a0 * (b2 - b0) + (c - b0) * (a2 - a0)) / (double)(b2 - b0);
        out[n].seg = index;
        out[n].t = (double)(c - b0) / (double)(b2 - b0);
        out[n++].dir = b2 > b0 ? 1 : -1;
        return n;
    }
    double A = (double)(b0 - 2 * b1 + b2), B = (double)(2 * (b1 - b0)), C = (double)(b0 - c);
    double roots[2];
    int count = 0;
    if (A == 0) {
        if (B != 0) roots[count++] = -C / B;
    } else {
        double disc = B * B - 4 * A * C;
        if (disc > 0) {
            double r = sqrt(disc);
            roots[count++] = (-B - r) / (2 * A);
            roots[count++] = (-B + r) / (2 * A);
        }
    }
    for (int i = 0; i < count; i++) {
        double t = roots[i];
        if (t < 0 || t > 1) continue;
        double slope = 2 * A * t + B;
        /* half-open at the ends: an end counts only where the curve leaves upward */
        if (slope == 0 || (t == 0 && slope < 0) || (t == 1 && slope > 0)) continue;
        out[n].pos = (double)a0 * (1 - t) * (1 - t) + 2 * (double)a1 * t * (1 - t) + (double)a2 * t * t;
        /* A centre exactly on the inside of a curve is on the side of
         * its control point: the curve is taken a hair nearer to its
         * chord (48 such centres in Arial, 9 to 128 pixels: 39 follow
         * the rule). The ends of a curve do not move. */
        double bulge = out[n].pos - ((double)a0 + ((double)a2 - (double)a0) * t);
        if (bulge > 1e-9) out[n].pos -= 1e-6;
        else if (bulge < -1e-9) out[n].pos += 1e-6;
        out[n].seg = index;
        out[n].t = t;
        out[n++].dir = slope > 0 ? 1 : -1;
    }
    return n;
}

static int by_pos(const void *a, const void *b) {
    const Cross *x = a, *y = b;
    return x->pos < y->pos ? -1 : x->pos > y->pos ? 1 : 0;
}

static int build(const Seg *segs, int n, int rows, int first, int count, Lines *out) {
    out->first = first;
    out->count = count;
    out->start = malloc(sizeof(int) * (size_t)(count + 1));
    /* a segment crosses a line twice at most */
    size_t room = 0;
    for (int i = 0; i < n; i++) {
        long lo = rows ? segs[i].y0 : segs[i].x0, hi = lo;
        long v1 = rows ? segs[i].y1 : segs[i].x1, v2 = rows ? segs[i].y2 : segs[i].x2;
        if (v1 < lo) lo = v1;
        if (v2 < lo) lo = v2;
        if (v1 > hi) hi = v1;
        if (v2 > hi) hi = v2;
        room += 2 * (size_t)((hi - lo) / 64 + 2);
    }
    out->all = malloc(sizeof(Cross) * (room + 1));
    if (!out->start || !out->all) return -1;
    int used = 0;
    for (int k = 0; k < count; k++) {
        long c = CENTRE(first + k);
        out->start[k] = used;
        for (int i = 0; i < n; i++) {
            long lo = rows ? segs[i].y0 : segs[i].x0, hi = lo;
            long v1 = rows ? segs[i].y1 : segs[i].x1, v2 = rows ? segs[i].y2 : segs[i].x2;
            if (v1 < lo) lo = v1;
            if (v2 < lo) lo = v2;
            if (v1 > hi) hi = v1;
            if (v2 > hi) hi = v2;
            if (c < lo || c > hi) continue;
            used += cross_one(&segs[i], i, c, rows, out->all + used);
        }
        qsort(out->all + out->start[k], (size_t)(used - out->start[k]), sizeof(Cross), by_pos);
    }
    out->start[count] = used;
    return 0;
}

static unsigned char *cell(ween_scan_bitmap *m, long i, long k) {
    static unsigned char outside;
    if (i < m->left || i >= m->left + m->width || k < m->bottom || k >= m->bottom + m->rows) {
        outside = 0;
        return &outside;
    }
    return &m->bits[(k - m->bottom) * m->width + (i - m->left)];
}

/* Calls `fn` for each span (from, to) of each line. */
typedef void SpanFn(void *ctx, long k, const Cross *from, const Cross *to);
static void spans(const Lines *lines, SpanFn *fn, void *ctx) {
    for (int k = 0; k < lines->count; k++) {
        int winding = 0;
        const Cross *from = 0;
        for (int i = lines->start[k]; i < lines->start[k + 1]; i++) {
            if (winding == 0) from = &lines->all[i];
            winding += lines->all[i].dir;
            if (winding == 0) fn(ctx, lines->first + k, from, &lines->all[i]);
        }
    }
}

typedef struct Pass {
    ween_scan_bitmap *map;
    const Seg *segs;
    int count; /* of segs */
    int rows, mode;
    /* The box of the glyph in pixels: its extremes rounded to the nearest
     * pixel edge. Columns box_x0 to box_x1 - 1, lines box_y0 to box_y1 - 1. */
    long box_x0, box_x1, box_y0, box_y1;
} Pass;

static void fill_row(void *ctx, long k, const Cross *from, const Cross *to) {
    Pass *p = ctx;
    for (long i = centre_ceil(from->pos); i <= centre_floor(to->pos); i++) *cell(p->map, i, k) = 1;
}

/* The ends of the column spans that are at a centre: on the outline. */
static void ends_column(void *ctx, long i, const Cross *from, const Cross *to) {
    Pass *p = ctx;
    if (fmod(from->pos - 32.0, 64.0) == 0) *cell(p->map, i, centre_floor(from->pos)) = 1;
    if (fmod(to->pos - 32.0, 64.0) == 0) *cell(p->map, i, centre_floor(to->pos)) = 1;
}

/* The roots of q2 t^2 + q1 t + q0 == 0, a root that only touches left
 * out. Returns their number. */
static int roots_of(double q2, double q1, double q0, double *roots) {
    if (q2 == 0) {
        if (q1 == 0) return 0;
        roots[0] = -q0 / q1;
        return 1;
    }
    double disc = q1 * q1 - 4 * q2 * q0;
    if (disc <= 0) return 0;
    double r = sqrt(disc);
    roots[0] = (-q1 - r) / (2 * q2);
    roots[1] = (-q1 + r) / (2 * q2);
    return 2;
}

/* Follows the outline from the crossing `from` of the line `k`, on the
 * side `side` of that line (1 above, -1 below). Returns 1 when the
 * outline leaves the square between the centres `lo` and `hi` through one
 * of its three other sides, and 0 when it comes back to the line first:
 * the span is then the tip of a stub on that side. */
static int goes_on(const Pass *p, const Cross *from, long k, int side, long lo, long hi) {
    const double line = (double)CENTRE(k), far = line + 64.0 * side;
    const double a_lo = (double)CENTRE(lo), a_hi = (double)CENTRE(hi);
    const int step = from->dir == side ? 1 : -1;
    int at = from->seg;
    double t0 = from->t;
    for (int walked = 0; walked <= p->count; walked++) {
        const Seg *s = &p->segs[at];
        /* a: along the line, b: across it; each q2 t^2 + q1 t + q0 */
        const double a0 = (double)(p->rows ? s->x0 : s->y0), b0 = (double)(p->rows ? s->y0 : s->x0);
        const double a1 = (double)(p->rows ? s->x1 : s->y1), b1 = (double)(p->rows ? s->y1 : s->x1);
        const double a2 = (double)(p->rows ? s->x2 : s->y2), b2 = (double)(p->rows ? s->y2 : s->x2);
        const double aq2 = s->conic ? a0 - 2 * a1 + a2 : 0, aq1 = s->conic ? 2 * (a1 - a0) : a2 - a0;
        const double bq2 = s->conic ? b0 - 2 * b1 + b2 : 0, bq1 = s->conic ? 2 * (b1 - b0) : b2 - b0;
        /* the first of: back to the line, the far side, the side at lo, the side at hi */
        const double q2[4] = {bq2, bq2, aq2, aq2}, q1[4] = {bq1, bq1, aq1, aq1};
        const double q0[4] = {b0 - line, b0 - far, a0 - a_lo, a0 - a_hi};
        double best = 2;
        int kind = -1;
        for (int j = 0; j < 4; j++) {
            double roots[2];
            int count = roots_of(q2[j], q1[j], q0[j], roots);
            for (int i = 0; i < count; i++) {
                double ahead = step * (roots[i] - t0);
                if (roots[i] < 0 || roots[i] > 1 || ahead <= 1e-9 || ahead >= best) continue;
                best = ahead;
                kind = j;
            }
        }
        if (kind == 0) return 0;
        if (kind == 1) return 1;
        if (kind > 1) {
            /* out by a side: a stub all the same if it left on the wrong side of the line */
            double t = t0 + step * best;
            double b = b0 + (s->conic ? bq1 * t + bq2 * t * t : bq1 * t);
            return (b - line) * side >= 0;
        }
        at = step > 0 ? s->next : s->prev;
        t0 = step > 0 ? 0 : 1;
    }
    return 0;
}

static void dropout(void *ctx, long k, const Cross *from_cross, const Cross *to_cross) {
    Pass *p = ctx;
    const double from = from_cross->pos, to = to_cross->pos;
    long lo = centre_floor(to), hi = centre_ceil(from);
    if (hi <= lo) return; /* the span holds a centre */
    if (p->mode & WEEN_SCAN_NO_STUBS) {
        for (int side = -1; side <= 1; side += 2)
            if (!goes_on(p, from_cross, k, side, lo, hi) || !goes_on(p, to_cross, k, side, lo, hi)) return;
    }
    unsigned char *a = p->rows ? cell(p->map, lo, k) : cell(p->map, k, lo);
    unsigned char *b = p->rows ? cell(p->map, hi, k) : cell(p->map, k, hi);
    if (*a || *b) return;
    if (p->mode & WEEN_SCAN_SMART) {
        double mid = (from + to) / 2;
        if (mid - (double)CENTRE(lo) > (double)CENTRE(hi) - mid) a = b;
    }
    /* A pixel outside the box of the glyph gives way to the one inside. */
    long first = p->rows ? p->box_x0 : p->box_y0, end = p->rows ? p->box_x1 : p->box_y1;
    if (lo < first)
        a = b;
    else if (hi >= end)
        a = p->rows ? cell(p->map, lo, k) : cell(p->map, k, lo);
    *a = 1;
}

void ween_scan_free(ween_scan_bitmap *bitmap) {
    free(bitmap->bits);
    bitmap->bits = 0;
}

int ween_scan_convert(const long *xs, const long *ys, const unsigned char *on, const int *ends, int contours, int mode,
            ween_scan_bitmap *out) {
    Seg *segs = 0;
    Lines rows = {0}, cols = {0};
    int result = -1;
    *out = (ween_scan_bitmap){0};
    if (contours <= 0) return 0;
    int n = segments(xs, ys, on, ends, contours, &segs);
    if (n < 0) return -1;
    if (n == 0) {
        free(segs);
        return 0;
    }
    long min_x = segs[0].x0, max_x = min_x, min_y = segs[0].y0, max_y = min_y;
    for (int i = 0; i < n; i++) {
        const long vx[3] = {segs[i].x0, segs[i].x1, segs[i].x2}, vy[3] = {segs[i].y0, segs[i].y1, segs[i].y2};
        for (int j = 0; j < 3; j++) {
            if (vx[j] < min_x) min_x = vx[j];
            if (vx[j] > max_x) max_x = vx[j];
            if (vy[j] < min_y) min_y = vy[j];
            if (vy[j] > max_y) max_y = vy[j];
        }
    }
    /* two lines of margin around the outline */
    int i0 = (int)floor_div(min_x - 32, 64) - 2, i1 = (int)floor_div(max_x - 32 + 63, 64) + 2;
    int k0 = (int)floor_div(min_y - 32, 64) - 2, k1 = (int)floor_div(max_y - 32 + 63, 64) + 2;
    out->left = i0;
    out->bottom = k0;
    out->width = i1 - i0 + 1;
    out->rows = k1 - k0 + 1;
    out->bits = calloc((size_t)out->width * (size_t)out->rows, 1);
    if (!out->bits) goto done;
    if (build(segs, n, 1, k0, out->rows, &rows) || build(segs, n, 0, i0, out->width, &cols)) goto done;

    Pass pass = {out, segs, n, 1, mode, floor_div(min_x + 32, 64), floor_div(max_x + 32, 64),
                 floor_div(min_y + 32, 64), floor_div(max_y + 32, 64)};
    spans(&rows, fill_row, &pass);
    spans(&cols, ends_column, &pass);
    for (int i = 0; i < n; i++) {
        const long vx[2] = {segs[i].x0, segs[i].x2}, vy[2] = {segs[i].y0, segs[i].y2};
        for (int j = 0; j < 2; j++)
            if (floor_div(vx[j] - 32, 64) * 64 == vx[j] - 32 && floor_div(vy[j] - 32, 64) * 64 == vy[j] - 32)
                *cell(out, floor_div(vx[j] - 32, 64), floor_div(vy[j] - 32, 64)) = 1;
    }
    if (!(mode & WEEN_SCAN_NO_DROPOUTS)) {
        spans(&rows, dropout, &pass);
        pass.rows = 0;
        spans(&cols, dropout, &pass);
    }
    result = 0;
done:
    free(segs);
    free(rows.start);
    free(rows.all);
    free(cols.start);
    free(cols.all);
    if (result) ween_scan_free(out);
    return result;
}
