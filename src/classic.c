/* Classic Windows chrome on the software surface (port of classic.zig).
 * The 3D edge and the caption gradient reproduce the authentic Win2000 look;
 * the edge algorithm and its colour tables are Wine's DrawEdge
 * (dlls/user32/uitools.c, UITOOLS95_DrawRectEdge), which is what makes the
 * result pixel-identical to the real thing.
 *
 * The two edges that look alike but are not: a window frame is the plain
 * EDGE_RAISED (its outer line is COLOR_3DLIGHT, which is face-coloured and so
 * invisible against the desktop), while a button is EDGE_RAISED | BF_SOFT
 * (outer line COLOR_BTNHIGHLIGHT, white). Getting these the wrong way round
 * puts the white line one pixel out. */

#include "ween_internal.h"

/* Colour slots used by the tables; -1 means "draw nothing". */
#define X (-1)
#define L 0 /* COLOR_3DLIGHT      */
#define H 1 /* COLOR_BTNHIGHLIGHT */
#define S 2 /* COLOR_BTNSHADOW    */
#define D 3 /* COLOR_3DDKSHADOW   */
#define F 4 /* COLOR_BTNFACE      */
#define W 5 /* COLOR_WINDOWFRAME  */
#define N 6 /* COLOR_WINDOW       */

static const ween_color edge_palette[] = {
    WEEN_3DLIGHT, WEEN_WHITE, WEEN_SHADOW, WEEN_DKSHADOW,
    WEEN_FACE,    WEEN_BLACK, WEEN_WINDOWBG,
};

/* Indexed by uType & (BDR_INNER | BDR_OUTER). */
static const signed char LTInnerNormal[] = {
    X, X, X, X, X, H, H, X, X, D, D, X, X, X, X, X,
};
static const signed char LTOuterNormal[] = {
    X, L, S, X, H, L, S, X, D, L, S, X, X, L, S, X,
};
static const signed char RBInnerNormal[] = {
    X, X, X, X, X, S, S, X, X, L, L, X, X, X, X, X,
};
static const signed char RBOuterNormal[] = {
    X, D, H, X, S, D, H, X, L, D, H, X, X, D, H, X,
};
static const signed char LTInnerSoft[] = {
    X, X, X, X, X, L, L, X, X, S, S, X, X, X, X, X,
};
static const signed char LTOuterSoft[] = {
    X, H, D, X, L, H, D, X, S, H, D, X, X, H, D, X,
};
/* Wine: the right/bottom soft tables are the normal ones. */
#define RBInnerSoft RBInnerNormal
#define RBOuterSoft RBOuterNormal

static const signed char LTRBInnerMono[] = {
    X, X, X, X, X, W, W, W, X, W, W, W, X, W, W, W,
};
static const signed char LTRBOuterMono[] = {
    X, W, W, W, N, W, W, W, N, W, W, W, N, W, W, W,
};
static const signed char LTRBInnerFlat[] = {
    X, X, X, X, X, S, S, S, X, S, S, S, X, S, S, S,
};
static const signed char LTRBOuterFlat[] = {
    X, S, S, S, F, S, S, S, F, S, S, S, F, S, S, S,
};

static void fill(ween_surface *s, int l, int t, int r, int b, signed char c)
{
    if (c == X || r <= l || b <= t)
        return;
    ween_surface_fill(s, l, t, r - l, b - t, edge_palette[(int)c]);
}

/* Wine's UITOOLS95_DrawRectEdge with width 1. `type` is the BDR_ or EDGE_
 * combination, `flags` the BF_ set; the interior rect lands in *inner when
 * BF_ADJUST is given and inner is non-NULL. */
int ween_classic_edge(ween_surface *s, int x, int y, int w, int h,
                      unsigned type, unsigned flags, RECT *inner)
{
    const int width = 1;
    int idx = (int)(type & (BDR_INNER | BDR_OUTER));
    signed char lti, lto, rbi, rbo;
    int left = x, top = y, right = x + w, bottom = y + h;
    int lbi_off = 0, lti_off = 0, rti_off = 0, rbi_off = 0;
    int retval = !(((type & BDR_INNER) == BDR_INNER ||
                    (type & BDR_OUTER) == BDR_OUTER) &&
                   !(flags & (BF_FLAT | BF_MONO)));

    if (flags & BF_MONO) {
        lti = rbi = LTRBInnerMono[idx];
        lto = rbo = LTRBOuterMono[idx];
    } else if (flags & BF_FLAT) {
        lti = rbi = LTRBInnerFlat[idx];
        lto = rbo = LTRBOuterFlat[idx];
        if (lti != X)
            lti = rbi = F;
    } else if (flags & BF_SOFT) {
        lti = LTInnerSoft[idx];
        lto = LTOuterSoft[idx];
        rbi = RBInnerSoft[idx];
        rbo = RBOuterSoft[idx];
    } else {
        lti = LTInnerNormal[idx];
        lto = LTOuterNormal[idx];
        rbi = RBInnerNormal[idx];
        rbo = RBOuterNormal[idx];
    }

    if ((flags & BF_BOTTOMLEFT) == BF_BOTTOMLEFT)
        lbi_off = width;
    if ((flags & BF_TOPRIGHT) == BF_TOPRIGHT)
        rti_off = width;
    if ((flags & BF_BOTTOMRIGHT) == BF_BOTTOMRIGHT)
        rbi_off = width;
    if ((flags & BF_TOPLEFT) == BF_TOPLEFT)
        lti_off = width;

    /* outer edge */
    if (flags & BF_TOP)
        fill(s, left, top, right, top + width, lto);
    if (flags & BF_LEFT)
        fill(s, left, top, left + width, bottom, lto);
    if (flags & BF_BOTTOM)
        fill(s, left, bottom - width, right, bottom, rbo);
    if (flags & BF_RIGHT)
        fill(s, right - width, top, right, bottom, rbo);

    /* inner edge */
    if (flags & BF_TOP)
        fill(s, left + lti_off, top + width, right - rti_off, top + 2 * width, lti);
    if (flags & BF_LEFT)
        fill(s, left + width, top + lti_off, left + 2 * width, bottom - lbi_off, lti);
    if (flags & BF_BOTTOM)
        fill(s, left + lbi_off, bottom - 2 * width, right - rbi_off, bottom - width,
             rbi);
    if (flags & BF_RIGHT)
        fill(s, right - 2 * width, top + rti_off, right - width, bottom - rbi_off,
             rbi);

    if (((flags & BF_MIDDLE) && retval) || (flags & BF_ADJUST)) {
        int add = (LTRBInnerMono[idx] != X ? width : 0) +
                  (LTRBOuterMono[idx] != X ? width : 0);
        if (flags & BF_LEFT)
            left += add;
        if (flags & BF_RIGHT)
            right -= add;
        if (flags & BF_TOP)
            top += add;
        if (flags & BF_BOTTOM)
            bottom -= add;
        if ((flags & BF_MIDDLE) && retval)
            fill(s, left, top, right, bottom, (flags & BF_MONO) ? N : F);
        if ((flags & BF_ADJUST) && inner) {
            inner->left = left;
            inner->top = top;
            inner->right = right;
            inner->bottom = bottom;
        }
    }
    return retval;
}

/* The 2-pixel button edge: raised or sunken with BF_SOFT, as
 * DrawFrameControl draws a push button. */
void ween_classic_bevel(ween_surface *s, int x, int y, int w, int h, int sunken)
{
    ween_classic_edge(s, x, y, w, h, sunken ? EDGE_SUNKEN : EDGE_RAISED,
                      BF_RECT | BF_SOFT, NULL);
}

/* The classic caption fill: solid behind the icon, the navy -> light-blue
 * ramp behind the title, solid behind the buttons. Wine feeds GradientFill a
 * four-vertex mesh with exactly those three regions, so a caption is not one
 * ramp across its whole width — miss that and every pixel of it is a shade
 * out. `icon_w` is the strip on the left held at the start colour (0 when the
 * window has no system menu); `buttons_w` the strip on the right held at the
 * end colour. */
/* One channel of the caption's ramp, d columns into a span of `span`.
 *
 * The step of a column is worked out once, as a fraction of 32 bits cut
 * short, and multiplied by the column. Where the division of the step is
 * not exact, the value is a hair under the true one: so wherever the true
 * value is a whole number the machine is one shade below it. Where the
 * division is exact (a dialog 374 wide: a span of 332 for a green of 166,
 * half a shade a column) there is nothing cut and the machine is on the
 * whole number. A step of 16 bits drifts at 654 wide; any width of 20 to 40
 * bits gives every column of the six captures, and 32 is what is used.
 *
 * A ramp that goes down rather than up is not measured: the machine's
 * inactive caption goes 128 to 192. It is the same arithmetic here. */
static unsigned ramp_channel(int from, int to, int d, int span)
{
    long long delta = (long long)to - from;
    long long step;
    if (span <= 0 || d <= 0 || delta == 0)
        return (unsigned)from;
    step = (delta * (1LL << 32)) / span;
    return (unsigned)((((long long)from << 32) + step * d) >> 32);
}

void ween_classic_caption(ween_surface *s, int x, int y, int w, int h,
                          int icon_w, int buttons_w, int active)
{
    /* The same ramp either way; a window that is not the active one runs it
     * between the two greys instead of the two blues. */
    ween_color left = active ? WEEN_CAP_LEFT : WEEN_CAP_INACT_LEFT;
    ween_color right = active ? WEEN_CAP_RIGHT : WEEN_CAP_INACT_RIGHT;
    int ar = (left >> 16) & 0xff, ag = (left >> 8) & 0xff;
    int ab = left & 0xff;
    int br = (right >> 16) & 0xff, bg = (right >> 8) & 0xff;
    int bb = right & 0xff;
    int x1 = x + (icon_w < w ? icon_w : w);
    int x2 = x + w - buttons_w;
    int span;
    if (w <= 0)
        return;
    if (x2 < x1)
        x2 = x1;
    span = x2 - x1;
    for (int i = x; i < x + w; i++) {
        ween_color c;
        if (i < x1 || span <= 0)
            c = left;
        else if (i >= x2)
            c = right;
        else {
            /* One channel at a time: see ramp_channel. The machine's own
             * captions settle it, at 400, 460, 500, 654 and 768 pixels wide
             * and on a dialog of 374 (tests/caption_test.c). The plain
             * floor of `d * (end - start) / span` misses the columns where
             * the division comes out whole -- every 35th at 500 wide, since
             * 156 and 420 share 12 -- and subtracting one before dividing
             * gives those but misses half the green of the dialog. */
            int d = i - x1;
            c = (ramp_channel(ar, br, d, span) << 16) |
                (ramp_channel(ag, bg, d, span) << 8) |
                ramp_channel(ab, bb, d, span);
        }
        ween_surface_vline(s, i, y, h, c);
    }
}

/* ---- DrawFrameControl's button glyphs (Wine's UITOOLS95_DFC_Button*) ----- */

/* Wine's UITOOLS_MakeSquareRect: the largest centred square of a rect. */
static int make_square(int *x, int *y, int w, int h)
{
    int d = w > h ? h : w;
    if (w < h)
        *y += (h - d) / 2;
    else if (w > h)
        *x += (w - d) / 2;
    return d;
}

/* Even-odd scanline fill of an integer polygon, testing pixel centres — GDI's
 * ALTERNATE mode, which is what Polygon() uses by default. */
static void fill_polygon(ween_surface *s, const POINT *pt, int n, ween_color c)
{
    int ymin = pt[0].y, ymax = pt[0].y, i, j;
    for (i = 1; i < n; i++) {
        if (pt[i].y < ymin)
            ymin = pt[i].y;
        if (pt[i].y > ymax)
            ymax = pt[i].y;
    }
    for (int y = ymin; y < ymax; y++) {
        double cy = y + 0.5, xs[16];
        int nx = 0;
        for (i = 0, j = n - 1; i < n; j = i++) {
            double y0 = pt[j].y, y1 = pt[i].y;
            if ((y0 <= cy) == (y1 <= cy))
                continue;
            if (nx < 16)
                xs[nx++] = pt[j].x + (cy - y0) * (pt[i].x - pt[j].x) / (y1 - y0);
        }
        for (i = 1; i < nx; i++) { /* insertion sort: at most a few crossings */
            double v = xs[i];
            for (j = i - 1; j >= 0 && xs[j] > v; j--)
                xs[j + 1] = xs[j];
            xs[j + 1] = v;
        }
        for (i = 0; i + 1 < nx; i += 2)
            for (int x = (int)(xs[i] + 0.5); x < (int)(xs[i + 1] + 0.5); x++)
                ween_surface_pixel(s, x, y, c);
    }
}

/* A filled ellipse inscribed in the w x h box at (x,y). `half` picks one of
 * the two halves Wine's DFC_ButtonRadio draws with Pie(): -1 the top-left, +1
 * the bottom-right, 0 the whole disc. The split is not the diagonal — the
 * radials run to (left-1, bottom) and (right+1, top), which is what puts the
 * odd pixel of the rim where win32 puts it.
 *
 * The membership test is a shade tighter than "centre within the radius":
 * GDI's integer rasteriser drops the pixels that only just qualify at the 45
 * degree points, and so must we. */
static void fill_ellipse(ween_surface *s, int x, int y, int w, int h, int half,
                         ween_color c)
{
    double rx = w / 2.0, ry = h / 2.0, cx = x + rx, cy = y + ry;
    double d1x = (x - 1) - cx, d1y = (y + h - 1) - cy;
    double d2x = (x + w) - cx, d2y = y - cy;
    for (int py = y; py < y + h; py++) {
        for (int px = x; px < x + w; px++) {
            double ux = (px + 0.5 - cx) / rx, uy = (py + 0.5 - cy) / ry;
            double vx = px + 0.5 - cx, vy = py + 0.5 - cy;
            double c1, c2;
            int br;
            if (ux * ux + uy * uy > 0.95)
                continue;
            c1 = d1x * vy - d1y * vx;
            c2 = d2x * vy - d2y * vx;
            br = c1 < 0 || c2 > 0;
            if ((half < 0 && br) || (half > 0 && !br))
                continue;
            ween_surface_pixel(s, px, py, c);
        }
    }
}

/* DFCS_BUTTONCHECK / DFCS_BUTTON3STATE: a sunken field box with a tick. */
/* The bare tick a menu puts beside a checked item — Wine's six-point mark,
 * with no box around it. A menu is not a check box; drawing the frame too was
 * the difference between "checked" and a control sitting in the gutter. */
/* The arrow a column header wears when the view is sorted by it: eight by
 * seven, an engraved triangle — shadow down its left, white down its right
 * and along the edge it points away from. Pointing down is the same shape
 * with its rows the other way up, which is what the machine draws. */
void ween_classic_sort_arrow(ween_surface *s, int x, int y, int up)
{
    static const unsigned char dark[7] = { 0x08, 0x0c, 0x04, 0x06,
                                           0x02, 0x03, 0x00 };
    static const unsigned char lit[7] = { 0x10, 0x30, 0x20, 0x60,
                                          0x40, 0xc0, 0xff };
    for (int r = 0; r < 7; r++) {
        int row = up ? r : 6 - r;
        for (int i = 0; i < 8; i++) {
            if (dark[row] & (1u << i))
                ween_surface_pixel(s, x + i, y + r, WEEN_SHADOW);
            if (lit[row] & (1u << i))
                ween_surface_pixel(s, x + i, y + r, WEEN_WHITE);
        }
    }
}

/* The tick a menu puts beside an item that is on: seven by seven, taken a
 * pixel at a time off a Windows 2000 column menu. A check box's mark is a
 * different glyph and a different size, which is why this one is its own. */
void ween_classic_menu_check(ween_surface *s, int x, int y, ween_color c)
{
    static const unsigned char rows[7] = { 0x40, 0x60, 0x71, 0x3b, 0x1f, 0x0e,
                                           0x04 };
    for (int r = 0; r < 7; r++)
        for (int i = 0; i < 7; i++)
            if (rows[r] & (1u << i))
                ween_surface_pixel(s, x + i, y + r, c);
}

/* The dot a menu puts beside the one of a set it is on: six by six with its
 * corners off, which is what a Windows 2000 View menu has beside Details. */
void ween_classic_menu_bullet(ween_surface *s, int x, int y, ween_color c)
{
    ween_surface_hline(s, x + 1, y, 4, c);
    for (int i = 1; i < 5; i++)
        ween_surface_hline(s, x, y + i, 6, c);
    ween_surface_hline(s, x + 1, y + 5, 4, c);
}

void ween_classic_checkmark(ween_surface *s, int x, int y, int w, int h,
                            ween_color c)
{
    RECT in;
    int d = make_square(&x, &y, w, h);
    int t3;
    POINT pt[6];
    in.left = x + 1;
    in.top = y + 1;
    in.right = x + d - 1;
    in.bottom = y + d - 1;
    t3 = (in.bottom - in.top) / 3;
    pt[0].x = in.right - 1;
    pt[0].y = in.top;
    pt[1].x = pt[0].x;
    pt[1].y = pt[0].y + t3;
    pt[2].x = in.left + (in.right - in.left) / 3;
    pt[2].y = in.bottom - 1;
    pt[3].x = in.left + 1;
    pt[3].y = pt[2].y - (pt[2].x - pt[3].x);
    pt[4].x = pt[3].x;
    pt[4].y = pt[3].y - t3;
    pt[5].x = pt[2].x;
    pt[5].y = pt[2].y - t3;
    fill_polygon(s, pt, 6, c);
}

void ween_classic_check(ween_surface *s, int x, int y, int w, int h, unsigned flags)
{
    RECT in;
    int d = make_square(&x, &y, w, h);
    unsigned bf = BF_RECT | BF_ADJUST;
    if (flags & DFCS_FLAT)
        bf |= BF_FLAT;
    else if (flags & DFCS_MONO)
        bf |= BF_MONO;
    ween_classic_edge(s, x, y, d, d, EDGE_SUNKEN, bf, &in);

    ween_surface_fill(s, in.left, in.top, in.right - in.left, in.bottom - in.top,
                      (flags & (DFCS_INACTIVE | DFCS_PUSHED)) ? WEEN_FACE
                                                             : WEEN_WINDOWBG);
    /* The third state of a check box: the face and white in a checkerboard,
     * white one pixel right of the top left, and the tick grey (Excel 2000,
     * Strikethrough of Format Cells for a condition). */
    int grey = (flags & 0x1f) == DFCS_BUTTON3STATE && (flags & DFCS_CHECKED);
    if (grey && !(flags & (DFCS_INACTIVE | DFCS_PUSHED))) {
        for (int py = in.top; py < in.bottom; py++)
            for (int px = in.left; px < in.right; px++)
                ween_surface_pixel(s, px, py,
                                   ((px - in.left) + (py - in.top)) & 1
                                       ? WEEN_WHITE
                                       : WEEN_FACE);
    }
    if (flags & DFCS_CHECKED) {
        /* Wine's six-point tick, in the adjusted interior. */
        int t3 = (in.bottom - in.top) / 3;
        POINT pt[6];
        pt[0].x = in.right - 1;
        pt[0].y = in.top;
        pt[1].x = pt[0].x;
        pt[1].y = pt[0].y + t3;
        pt[2].x = in.left + (in.right - in.left) / 3;
        pt[2].y = in.bottom - 1;
        pt[3].x = in.left + 1;
        pt[3].y = pt[2].y - (pt[2].x - pt[3].x);
        pt[4].x = pt[3].x;
        pt[4].y = pt[3].y - t3;
        pt[5].x = pt[2].x;
        pt[5].y = pt[2].y - t3;
        fill_polygon(s, pt, 6,
                     (flags & DFCS_INACTIVE) || grey ? WEEN_SHADOW
                                                     : WEEN_BLACK);
    }
}

/* The twelve-pixel circle a dialog's option button wears, read off the
 * machine's Folder Options. Windows draws this one from a bitmap rather than
 * from an ellipse, and the two do not land on the same pixels: three rows of
 * the rim come out differently. The ellipse below is what any other size
 * gets, since there is no bitmap for those.
 *
 *   . face   W white   S shadow   D dark shadow   K black (the dot) */
/* W is the inside, which a disabled or pushed button fills with the face;
 * H the white highlight round the bottom and right, which stays white. */
static const char *const radio12[12] = {
    "....SSSS....", "..SSDDDDSS..", ".SDDWWWWDDH.", ".SDWWWWWW.H.",
    "SDWWWWWWWW.H", "SDWWWWWWWW.H", "SDWWWWWWWW.H", "SDWWWWWWWW.H",
    ".SDWWWWWW.H.", ".S..WWWW..H.", "..HH....HH..", "....HHHH....",
};
static const char *const radio12_on[12] = {
    "....SSSS....", "..SSDDDDSS..", ".SDDWWWWDDH.", ".SDWWWWWW.H.",
    "SDWWWKKWWW.H", "SDWWKKKKWW.H", "SDWWKKKKWW.H", "SDWWWKKWWW.H",
    ".SDWWWWWW.H.", ".S..WWWW..H.", "..HH....HH..", "....HHHH....",
};

static int radio_art(ween_surface *s, int x, int y, int d, unsigned flags)
{
    const char *const *art;
    if (d < 12 || d > 13)
        return 0;
    art = (flags & DFCS_CHECKED) ? radio12_on : radio12;
    for (int r = 0; r < 12; r++)
        for (int c = 0; c < 12; c++) {
            unsigned px;
            switch (art[r][c]) {
            case 'W':
                px = (flags & (DFCS_INACTIVE | DFCS_PUSHED)) ? WEEN_FACE
                                                             : WEEN_WINDOWBG;
                break;
            case 'H': px = WEEN_WHITE; break;
            case 'S': px = WEEN_SHADOW; break;
            case 'D': px = WEEN_DKSHADOW; break;
            case 'K':
                px = (flags & DFCS_INACTIVE) ? WEEN_SHADOW : WEEN_BLACK;
                break;
            default: continue;
            }
            ween_surface_pixel(s, x + c, y + r, px);
        }
    return 1;
}

/* The box a list view puts before a row, which is not the box a control
 * wears: flat, two pixels of black around white, with a black tick. comctl32
 * keeps these in a state image list rather than drawing them the way a check
 * box control is drawn, and the two do not look alike. Read off the machine's
 * Column Settings. */
static const char *const lvcheck13[13] = {
    "KKKKKKKKKKKKK", "KKKKKKKKKKKKK", "KKWWWWWWWWWKK", "KKWWWWWWWWWKK",
    "KKWWWWWWWWWKK", "KKWWWWWWWWWKK", "KKWWWWWWWWWKK", "KKWWWWWWWWWKK",
    "KKWWWWWWWWWKK", "KKWWWWWWWWWKK", "KKWWWWWWWWWKK", "KKKKKKKKKKKKK",
    "KKKKKKKKKKKKK",
};
static const char *const lvcheck13_on[13] = {
    "KKKKKKKKKKKKK", "KKKKKKKKKKKKK", "KKWWWWWWWWWKK", "KKWWWWWWWKWKK",
    "KKWWWWWWKKWKK", "KKWKWWWKKKWKK", "KKWKKWKKKWWKK", "KKWKKKKKWWWKK",
    "KKWWKKKWWWWKK", "KKWWWKWWWWWKK", "KKWWWWWWWWWKK", "KKKKKKKKKKKKK",
    "KKKKKKKKKKKKK",
};

void ween_classic_check_flat(ween_surface *s, int x, int y, int on)
{
    const char *const *art = on ? lvcheck13_on : lvcheck13;
    for (int r = 0; r < 13; r++)
        for (int c = 0; c < 13; c++)
            ween_surface_pixel(s, x + c, y + r,
                               art[r][c] == 'K' ? WEEN_BLACK : WEEN_WINDOWBG);
}

/* DFCS_BUTTONRADIO: two half-discs for the rim, a white face, and the dot. */
void ween_classic_radio(ween_surface *s, int x, int y, int w, int h, unsigned flags)
{
    int d = make_square(&x, &y, w, h);
    if (radio_art(s, x, y, d, flags))
        return;
    int shrink = d / 16 < 1 ? 1 : d / 16;
    int xc = x + d - d / 2, yc = y + d - d / 2;
    int i = 14 * d / 16;
    int l = xc - i + i / 2, t = yc - i + i / 2, sz = i + 1;

    fill_ellipse(s, l, t, sz, sz, +1, WEEN_WHITE);
    fill_ellipse(s, l, t, sz, sz, -1, WEEN_SHADOW);
    fill_ellipse(s, l + shrink, t + shrink, sz - 2 * shrink, sz - 2 * shrink, +1,
                 WEEN_3DLIGHT);
    fill_ellipse(s, l + shrink, t + shrink, sz - 2 * shrink, sz - 2 * shrink, -1,
                 WEEN_DKSHADOW);

    i = 10 * d / 16;
    fill_ellipse(s, xc - i + i / 2, yc - i + i / 2, i, i, 0,
                 (flags & (DFCS_INACTIVE | DFCS_PUSHED)) ? WEEN_FACE
                                                         : WEEN_WINDOWBG);
    if (flags & DFCS_CHECKED) {
        i = 6 * d / 16;
        if (i < 1)
            i = 1;
        fill_ellipse(s, xc - i + i / 2, yc - i + i / 2, i, i, 0,
                     (flags & DFCS_INACTIVE) ? WEEN_SHADOW : WEEN_BLACK);
    }
}

/* ---- scroll bars (Wine's UITOOLS95_DrawFrameScroll) ---------------------- */

/* The 55AA dither the scroll-bar track is painted with: face and window
 * white on alternating pixels. */
void ween_classic_scroll_track(ween_surface *s, int x, int y, int w, int h)
{
    /* **The weave is anchored to the brush origin**, the top-left of the
     * window drawing the bar, which carries the face colour: the 55AA brush
     * is a pattern, and a pattern starts where the DC does. Anchored to the
     * surface instead, half the bars in a window came out inverted, and
     * which half depended on where the window was.
     *
     * It was anchored to the track's own corner before, which agrees with
     * the window whenever the window is an even number of pixels wide. The
     * list of Office's Properties, Custom, is 155 wide: its track's corner
     * is white (exzel's dialog5/properties-custom). A bar that is a window
     * of its own (a SCROLLBAR, or the lists of Office's dialog manager:
     * Excel's dialogs, Customize) starts it at the bar's corner, which is
     * that window's. */
    if (ween_surface_clipped_out(s, x, y, w, h))
        return;
    for (int py = y; py < y + h; py++)
        for (int px = x; px < x + w; px++)
            ween_surface_pixel(s, px, py,
                               ((px - s->org_x + py - s->org_y) & 1)
                                   ? WEEN_WHITE
                                   : WEEN_FACE);
}

/* The same weave the other way up. A toolbar button that is on is dithered
 * like a scroll bar's track but on the opposite parity, so the two cannot
 * share one routine: which pixels are white is fixed by where they are on
 * the surface, not by where the patch starts. */
/* The check pattern behind a button that is on.
 *
 * **Its phase is the button's, not the surface's.** Measured on the machine,
 * on two checked buttons in two programs:
 *
 *     WordPad  Align Left  button at window (464,77)  first white (467,79)
 *     explorer Folders     button at window (209,49)  first white (212,51)
 *
 * Those windows disagree in parity -- one even, one odd -- so no single phase
 * taken from the surface fits both, which is what ween32 had. Held against
 * each button's own rectangle they are the same picture: the dither starts at
 * (2,2) with a **face** pixel and the first white one is at (3,2).
 *
 * And the reason the obvious alternatives could not have settled it: every
 * origin on offer -- the window, the bar, the toolbar -- differs by an *even*
 * offset in both programs, so all of them have the same parity within a
 * program and swapping between them can never move a two-by-two checkerboard.
 * Only the button's own corner can. */
void ween_classic_check_dither_at(ween_surface *s, int x, int y, int w, int h,
                                  int ox, int oy)
{
    for (int py = y; py < y + h; py++)
        for (int px = x; px < x + w; px++)
            ween_surface_pixel(s, px, py,
                               (((px - ox) + (py - oy)) & 1) ? WEEN_WHITE
                                                             : WEEN_FACE);
}

void ween_classic_check_dither(ween_surface *s, int x, int y, int w, int h)
{
    ween_classic_check_dither_at(s, x, y, w, h, 0, 0);
}

/* ---- the pictures a message box puts beside its message -------------------
 *
 * Four of them, and win32 draws each at 32 by 32: a hand (an error), a
 * question, an exclamation and an asterisk (a notice). These are drawn rather
 * than carried as art, because the shapes are simple and the palette is the
 * scheme's.
 */
static void disc(ween_surface *s, int cx, int cy, int r, ween_color c)
{
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++)
            if (x * x + y * y <= r * r)
                ween_surface_pixel(s, cx + x, cy + y, c);
}

/* The glyph in the middle of one, in a 5x9 cell: a '?', an 'i' or a '!'. */
static void icon_mark(ween_surface *s, int x, int y, char which, ween_color c)
{
    static const unsigned char q[9] = { 0x0e, 0x11, 0x11, 0x02, 0x04,
                                        0x04, 0x00, 0x04, 0x04 };
    static const unsigned char i[9] = { 0x04, 0x04, 0x00, 0x0c, 0x04,
                                        0x04, 0x04, 0x04, 0x0e };
    static const unsigned char bang[9] = { 0x04, 0x04, 0x04, 0x04, 0x04,
                                           0x04, 0x00, 0x04, 0x04 };
    const unsigned char *rows = which == '?' ? q : which == 'i' ? i : bang;
    for (int r = 0; r < 9; r++)
        for (int b = 0; b < 5; b++)
            if (rows[r] & (1 << (4 - b)))
                ween_surface_pixel(s, x + b, y + r, c);
}

void ween_classic_msgbox_icon(ween_surface *s, int x, int y, unsigned which)
{
    int cx = x + 16, cy = y + 16;
    switch (which) {
    case WEEN_MB_ICON_ERROR: /* a red disc with a white bar across it */
        disc(s, cx, cy, 15, WEEN_RGBX(0x80, 0, 0));
        disc(s, cx, cy, 14, WEEN_RGBX(0xff, 0, 0));
        ween_surface_fill(s, cx - 9, cy - 2, 18, 5, WEEN_WHITE);
        break;
    case WEEN_MB_ICON_QUESTION:
        disc(s, cx, cy, 15, WEEN_RGBX(0, 0, 0x80));
        disc(s, cx, cy, 14, WEEN_RGBX(0, 0, 0xff));
        icon_mark(s, cx - 2, cy - 5, '?', WEEN_WHITE);
        break;
    case WEEN_MB_ICON_WARNING: { /* a yellow triangle with a black mark */
        for (int r = 0; r < 28; r++) {
            int half = r / 2 + 1;
            ween_surface_hline(s, cx - half, y + 2 + r, half * 2,
                               WEEN_RGBX(0xff, 0xff, 0));
        }
        for (int r = 0; r < 28; r++) { /* the edge, a shade darker */
            int half = r / 2 + 1;
            ween_surface_pixel(s, cx - half, y + 2 + r, WEEN_BLACK);
            ween_surface_pixel(s, cx + half - 1, y + 2 + r, WEEN_BLACK);
        }
        ween_surface_hline(s, cx - 15, y + 29, 30, WEEN_BLACK);
        icon_mark(s, cx - 2, cy - 2, '!', WEEN_BLACK);
        break;
    }
    default: /* the notice: a blue disc with an i in it */
        disc(s, cx, cy, 15, WEEN_RGBX(0, 0, 0x80));
        disc(s, cx, cy, 14, WEEN_RGBX(0, 0, 0xff));
        icon_mark(s, cx - 2, cy - 5, 'i', WEEN_WHITE);
        break;
    }
}

/* A polygon drawn the way GDI does with a pen and brush of one colour: the
 * interior plus the outline, which is a pixel wider than the fill alone. */
static void draw_polygon(ween_surface *s, const POINT *pt, int n, ween_color c)
{
    fill_polygon(s, pt, n, c);
    for (int i = 0; i < n; i++) {
        POINT a = pt[i], b = pt[(i + 1) % n];
        int dx = b.x - a.x, dy = b.y - a.y;
        int steps = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy)
                        ? (dx < 0 ? -dx : dx)
                        : (dy < 0 ? -dy : dy);
        if (!steps) {
            ween_surface_pixel(s, a.x, a.y, c);
            continue;
        }
        for (int k = 0; k <= steps; k++)
            ween_surface_pixel(s, a.x + dx * k / steps, a.y + dy * k / steps, c);
    }
}

/* The arrow of a bar too short for two whole ones: a button from 6 to 15
 * long on a bar 16 across. Windows draws the mark with a glyph of Marlett
 * at the size of the button, which no formula follows, so the marks are
 * the ones measured (Windows 2000, the vertical bar of a workbook window of
 * Excel at each length from 12 to 31): how many rows the triangle has, the
 * row of its point in an up button and its first row in a down button, and
 * the column of its point. Left and right are the same turned a quarter
 * (assumed: only the vertical bar was measured). Returns 0 when the button
 * is not one of these, and draws nothing. */
static int squeezed_arrow(ween_surface *s, int x, int y, int w, int h, int dir,
                          int inactive, int pushed)
{
    static const struct { int rows, up, down, at; } mark[] = {
        /* 6 */ { 1, 3, 2, 7 },  { 1, 3, 3, 7 }, { 2, 3, 3, 8 },
        /* 9 */ { 2, 4, 3, 7 },  { 2, 4, 4, 7 }, { 2, 4, 5, 7 },
        /* 12 */ { 3, 4, 4, 7 }, { 3, 5, 5, 7 }, { 3, 4, 7, 7 },
        /* 15 */ { 3, 5, 7, 7 },
    };
    int vert = dir < 2;
    int along = vert ? h : w, across = vert ? w : h;
    if (across != 16 || along < 6 || along > 15)
        return 0;
    if (!pushed)
        ween_classic_edge(s, x, y, w, h, EDGE_RAISED, BF_RECT | BF_MIDDLE, NULL);
    else
        ween_classic_edge(s, x, y, w, h, EDGE_SUNKEN,
                          BF_RECT | BF_SOFT | BF_MIDDLE, NULL);
    int rows = mark[along - 6].rows, at = mark[along - 6].at;
    int forward = dir == 1 || dir == 3; /* the point is at the far end */
    int first = forward ? mark[along - 6].down : mark[along - 6].up;
    /* the white emboss of a disabled mark first, one right and one down */
    for (int pass = inactive ? 0 : 1; pass < 2; pass++) {
        ween_color c = pass == 0 ? WEEN_WHITE
                                 : (inactive ? WEEN_SHADOW : WEEN_BLACK);
        int shift = pass == 0 || (pushed && !inactive) ? 1 : 0;
        for (int i = 0; i < rows; i++) {
            /* row `i` from the first: its half width */
            int half = forward ? rows - 1 - i : i;
            int a0 = first + i + shift, b0 = at - half + shift;
            if (vert)
                ween_surface_fill(s, x + b0, y + a0, 2 * half + 1, 1, c);
            else
                ween_surface_fill(s, x + a0, y + b0, 1, 2 * half + 1, c);
        }
    }
    return 1;
}

/* One scroll-bar arrow button. `dir`: 0 up, 1 down, 2 left, 3 right. */
/* The triangle at the right of an item that opens a submenu. Windows draws a
 * small solid one pointing the way the cascade will open — no bevel, no
 * button, just the mark. */
/* The small triangle beside a drop-down toolbar button: four wide, pointing
 * down, which is the shape the classic shell used. */
/* A solid triangle pointing down: `w` wide at the top, narrowing by two each
 * row, so an odd width comes to a point. Widths differ by where it is drawn —
 * a toolbar's drop-down mark is five wide, which is what the Windows 2000
 * screenshot has beside "Back". Draw a seven there and its last column falls
 * under the button's own border. */
void ween_classic_arrow_down(ween_surface *s, int x, int y, int w, ween_color c)
{
    for (int i = 0; w - 2 * i > 0; i++)
        ween_surface_hline(s, x + i, y + i, w - 2 * i, c);
}

void ween_classic_menu_arrow(ween_surface *s, int x, int y, int h,
                             ween_color c)
{
    /* Four wide and seven tall, which is what a Windows 2000 shell menu
     * draws beside "Send To": the rows are 1,2,3,4,3,2,1 pixels. Drawn as its
     * own columns rather than through fill_polygon, which stops one short of
     * the far edge and left the point blunt. */
    int half = h / 4;
    int cy = y + h / 2;
    if (half < 2)
        half = 2;
    for (int i = 0; i <= half; i++)
        ween_surface_vline(s, x + i, cy - (half - i), 2 * (half - i) + 1, c);
}

void ween_classic_scroll_arrow(ween_surface *s, int x, int y, int w, int h,
                               int dir, int inactive, int pushed)
{
    int sx = x, sy = y;
    int d = make_square(&sx, &sy, w, h);
    int small = d - 2;
    int tri = 290 * small / 1000 - 1;
    int left = sx, top = sy, right = sx + d, bottom = sy + d;
    POINT ln[3];

    if (squeezed_arrow(s, x, y, w, h, dir, inactive, pushed))
        return;
    if (tri < 2)
        tri = 2;

    /* An arrow button, enabled or not, gets the plain raised edge (light
     * outside, white inside: a list kept with nothing to scroll, captured
     * on Windows 2000, has it; Wine makes a disabled one soft); a pushed
     * one goes through the push-button path, which is soft. */
    if (!pushed)
        ween_classic_edge(s, x, y, w, h, EDGE_RAISED, BF_RECT | BF_MIDDLE, NULL);
    else
        ween_classic_edge(s, x, y, w, h, EDGE_SUNKEN,
                          BF_RECT | BF_SOFT | BF_MIDDLE, NULL);

    switch (dir) {
    case 1: /* down */
        ln[2].x = left + 470 * small / 1000 + 2;
        ln[2].y = top + 687 * small / 1000 + 1;
        ln[0].x = ln[2].x - tri;
        ln[1].x = ln[2].x + tri;
        ln[0].y = ln[1].y = ln[2].y - tri;
        break;
    case 2: /* left */
        ln[2].x = right - (687 * small / 1000 + 1);
        ln[2].y = top + 470 * small / 1000 + 2;
        ln[0].y = ln[2].y - tri;
        ln[1].y = ln[2].y + tri;
        ln[0].x = ln[1].x = ln[2].x + tri;
        break;
    case 3: /* right */
        ln[2].x = left + 687 * small / 1000 + 1;
        ln[2].y = top + 470 * small / 1000 + 2;
        ln[0].y = ln[2].y - tri;
        ln[1].y = ln[2].y + tri;
        ln[0].x = ln[1].x = ln[2].x - tri;
        break;
    default: /* up */
        /* One lower than the mirror of the down arrow. The two are not
         * symmetric in the button: the machine's up arrow starts six rows
         * into its button and its down arrow seven into its. */
        ln[2].x = left + 470 * small / 1000 + 2;
        ln[2].y = bottom - 687 * small / 1000;
        ln[0].x = ln[2].x - tri;
        ln[1].x = ln[2].x + tri;
        ln[0].y = ln[1].y = ln[2].y + tri;
        break;
    }

    if (inactive) /* the white emboss goes first, at the unshifted position */
        draw_polygon(s, ln, 3, WEEN_WHITE);
    if (inactive || !pushed)
        for (int i = 0; i < 3; i++) {
            ln[i].x--;
            ln[i].y--;
        }
    draw_polygon(s, ln, 3, inactive ? WEEN_SHADOW : WEEN_BLACK);
}

/* The size grip in a status bar's corner: three diagonal bands, each a white
 * quad with a shadow one behind it (Wine's DFCS_SCROLLSIZEGRIP). */
/* The grip in a status bar's corner: three diagonals of one white pixel and
 * two of shadow, four apart, in the twelve pixels above and left of the
 * corner given. Nothing is filled behind them — the machine runs the last
 * part of the bar on underneath, and a filled box cut it short. */
/* The hatched corner a window is dragged bigger by, `size` on a side, with
 * its bottom-right at (x1, y1). The square it sits in is filled with face —
 * the machine clears exactly that much and no more, so in a status bar the
 * part's top edge runs on above it and only its right and bottom edges are
 * cut. The diagonals run every four pixels, the last of them two in from the
 * corner, so a bigger square gets another line rather than wider spacing.
 *
 * A corner of its own fills nothing: it is lines over whatever is behind it,
 * which on the machine is white where it stands on a window and face where it
 * stands at the foot of a scroll bar. */
void ween_classic_sizegrip_size(ween_surface *s, int x1, int y1, int size,
                                int fill)
{
    int x0 = x1 - (size - 1), y0 = y1 - (size - 1);
    if (fill)
        ween_surface_fill(s, x0, y0, size, size, WEEN_FACE);
    for (int i = 0; i < size / 4; i++) {
        int line = x1 + y1 - (size - 2) + 4 * i;
        for (int y = y0; y <= y1; y++) {
            int x = line - y;
            if (x < x0 || x > x1)
                continue;
            ween_surface_pixel(s, x, y, WEEN_WHITE);
            if (x + 1 <= x1)
                ween_surface_pixel(s, x + 1, y, WEEN_SHADOW);
            if (x + 2 <= x1)
                ween_surface_pixel(s, x + 2, y, WEEN_SHADOW);
            /* A line is four wide, the last of them face. Filling first makes
             * that one free, which is why a status bar's never needed it. */
            if (x + 3 <= x1)
                ween_surface_pixel(s, x + 3, y, WEEN_FACE);
        }
    }
}

/* A status bar's, which is thirteen and anchored a pixel differently: comctl32
 * draws its own rather than asking for the corner user32 draws, and the
 * machine has the two in different places. */
void ween_classic_sizegrip(ween_surface *s, int x1, int y1)
{
    int x0 = x1 - 11, y0 = y1 - 11;
    ween_surface_fill(s, x0, y0, 13, 13, WEEN_FACE);
    for (int i = 0; i < 3; i++) {
        int line = x1 + y1 - 11 + 4 * i;
        for (int y = y0; y <= y1; y++) {
            int x = line - y;
            if (x < x0 || x > x1)
                continue;
            ween_surface_pixel(s, x, y, WEEN_WHITE);
            if (x + 1 <= x1)
                ween_surface_pixel(s, x + 1, y, WEEN_SHADOW);
            if (x + 2 <= x1)
                ween_surface_pixel(s, x + 2, y, WEEN_SHADOW);
        }
    }
}
