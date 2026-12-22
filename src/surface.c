/* Software surface and 2D primitives (port of telemouse's framebuffer.zig).
 * Everything ween32 shows is drawn into one of these, then blitted by a
 * backend — rendering is pixel-identical on every platform. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ween_internal.h"

int ween_surface_init(ween_surface *s, int w, int h)
{
    if (w <= 0 || h <= 0)
        return 0;
    s->px = calloc((size_t)w * (size_t)h, sizeof(ween_color));
    if (!s->px)
        return 0;
    s->cap = (long)w * (long)h;
    s->w = w;
    s->h = h;
    s->org_x = 0;
    s->org_y = 0;
    ween_surface_clip(s, 0, 0, w, h);
    return 1;
}

/* Grow or shrink the buffer, keeping nothing: the window repaints anyway. */
int ween_surface_resize(ween_surface *s, int w, int h)
{
    ween_color *px;
    long want = (long)w * (long)h;
    if (w <= 0 || h <= 0)
        return 0;
    if (w == s->w && h == s->h)
        return 1;
    if (want <= s->cap) { /* it already fits: keep the buffer */
        memset(s->px, 0, (size_t)want * sizeof(ween_color));
        s->w = w;
        s->h = h;
        ween_surface_clip(s, 0, 0, w, h);
        return 1;
    }
    /* Room to grow, so that a drag that widens a window a pixel at a time
     * does not ask for a new block at every pixel. */
    px = calloc((size_t)(want + want / 4), sizeof(ween_color));
    if (!px)
        return 0;
    free(s->px);
    s->px = px;
    s->cap = want + want / 4;
    s->w = w;
    s->h = h;
    ween_surface_clip(s, 0, 0, w, h);
    return 1;
}

void ween_surface_free(ween_surface *s)
{
    free(s->px);
    s->px = NULL;
    s->cap = 0;
    s->w = s->h = 0;
}

/* Every primitive draws through the clip rectangle: a window paints into its
 * own area of the shared surface and no further, which is what stops a long
 * tree-view label running out over its neighbour. */
void ween_surface_clip(ween_surface *s, int x, int y, int w, int h)
{
    int x1 = x + w, y1 = y + h;
    s->clip_x = x < 0 ? 0 : x;
    s->clip_y = y < 0 ? 0 : y;
    s->clip_r = x1 > s->w ? s->w : x1;
    s->clip_b = y1 > s->h ? s->h : y1;
}

void ween_surface_get_clip(const ween_surface *s, RECT *r)
{
    r->left = s->clip_x;
    r->top = s->clip_y;
    r->right = s->clip_r;
    r->bottom = s->clip_b;
}

/* Whether a rectangle would draw nothing at all. Every pixel is clipped on
 * its way in anyway, so this changes no picture: what it saves is the work
 * of asking, which for something drawn a pixel at a time -- a scroll bar's
 * weave, a line of text -- is the whole of the cost when it is off-screen or
 * outside the damaged part of it. */
int ween_surface_clipped_out(const ween_surface *s, int x, int y, int w, int h)
{
    return x + w <= s->clip_x || y + h <= s->clip_y || x >= s->clip_r ||
           y >= s->clip_b;
}

void ween_surface_clear(ween_surface *s, ween_color c)
{
    for (long i = 0; i < (long)s->w * s->h; i++)
        s->px[i] = c;
}

void ween_surface_pixel(ween_surface *s, int x, int y, ween_color c)
{
    if (x < s->clip_x || y < s->clip_y || x >= s->clip_r || y >= s->clip_b)
        return;
    s->px[(long)y * s->w + x] = c;
}

void ween_surface_fill(ween_surface *s, int x, int y, int w, int h, ween_color c)
{
    int x0 = x < s->clip_x ? s->clip_x : x;
    int y0 = y < s->clip_y ? s->clip_y : y;
    int x1 = x + w > s->clip_r ? s->clip_r : x + w;
    int y1 = y + h > s->clip_b ? s->clip_b : y + h;
    for (int yy = y0; yy < y1; yy++) {
        ween_color *row = s->px + (long)yy * s->w;
        for (int xx = x0; xx < x1; xx++)
            row[xx] = c;
    }
}

void ween_surface_hline(ween_surface *s, int x, int y, int w, ween_color c)
{
    ween_surface_fill(s, x, y, w, 1, c);
}

void ween_surface_vline(ween_surface *s, int x, int y, int h, ween_color c)
{
    ween_surface_fill(s, x, y, 1, h, c);
}

/* DrawFocusRect: a dotted rectangle drawn by inverting the pixels under it,
 * so it shows against a selection bar as well as against white. The dots fall
 * on device coordinates, which is what lines two of them up. */
static void invert_pixel(ween_surface *s, int x, int y)
{
    if (x < s->clip_x || y < s->clip_y || x >= s->clip_r || y >= s->clip_b)
        return;
    s->px[(long)y * s->w + x] ^= 0x00ffffffu;
}

/* A column inverted: a caret. The machine's caret is not painted in a colour,
 * it inverts what it stands on, so where it lies over the stem of a letter
 * the stem comes out white (Office's Insert Hyperlink, the caret before the
 * B of "B5"). */
void ween_surface_invert_vline(ween_surface *s, int x, int y, int h)
{
    for (int j = y; j < y + h; j++)
        invert_pixel(s, x, j);
}

/* `phase` shifts which of the two chequers the dots fall on. The pattern is
 * laid on the coordinates of the window being drawn in, not of the surface it
 * lives in, so a window whose corner sits on an odd pixel needs the other
 * chequer to come out where win32 puts it. */
static void focus_dot(ween_surface *s, int x, int y, int phase)
{
    if (!((x + y + phase) & 1))
        invert_pixel(s, x, y);
}

void ween_surface_focus_rect(ween_surface *s, int x, int y, int w, int h,
                             int phase)
{
    int r = x + w - 1, b = y + h - 1;
    if (w <= 0 || h <= 0)
        return;
    /* The four sides in the order and the extents win32 lays them down, which
     * matters because the pattern is inverted rather than drawn: the left side
     * and the top overlap in one pixel, and a pixel inverted twice is not
     * there at all. That blank top-left corner is on the machine too. */
    for (int j = y; j <= b - 1; j++) /* left */
        focus_dot(s, x, j, phase);
    for (int i = x + 1; i <= r; i++) /* bottom */
        focus_dot(s, i, b, phase);
    for (int j = y; j <= b - 1; j++) /* right */
        focus_dot(s, r, j, phase);
    for (int i = x; i <= r - 1; i++) /* top */
        focus_dot(s, i, y, phase);
}

/* The same dots inverted, each pixel of the edge once: the corners keep
 * their dot. The name of an Icons view item is framed so (Office's New
 * dialog: the top-left and bottom-left corners are dotted, over the
 * highlight and over white alike). */
void ween_surface_focus_rect_once(ween_surface *s, int x, int y, int w, int h,
                                  int phase)
{
    int r = x + w - 1, b = y + h - 1;
    if (w <= 0 || h <= 0)
        return;
    for (int i = x; i <= r; i++) {
        focus_dot(s, i, y, phase);
        if (b != y)
            focus_dot(s, i, b, phase);
    }
    for (int j = y + 1; j < b; j++) {
        focus_dot(s, x, j, phase);
        if (r != x)
            focus_dot(s, r, j, phase);
    }
}

/* The same dots in a colour of their own rather than inverted. A view's
 * caret inverts what it lands on — on the machine's file-type list the dots
 * over a picked row come out the exact inverse of the highlight — but a
 * button's rectangle is drawn, not inverted: on the face of a dialog the
 * machine's dots are black, where inverting that face would leave a dark
 * blue-grey. */
void ween_surface_focus_rect_in(ween_surface *s, int x, int y, int w, int h,
                                int phase, ween_color c)
{
    int r = x + w - 1, b = y + h - 1;
    if (w <= 0 || h <= 0)
        return;
    /* `phase` picks the chequer, the same way it does for the inverting one:
     * the dots are laid out from the corner of the window that is drawing
     * them, not from the corner of the screen. Two tick boxes at different
     * places on the screen then dot their rectangles the same way — off the
     * screen's corner one of them comes out the other way round, which is
     * what the machine's Properties page showed against ours. */
#define DOT(px, py) (((px) + (py) + phase) & 1)
    for (int i = x; i <= r; i++) {
        if (DOT(i, y))
            ween_surface_pixel(s, i, y, c);
        if (DOT(i, b))
            ween_surface_pixel(s, i, b, c);
    }
    for (int j = y + 1; j < b; j++) {
        if (DOT(x, j))
            ween_surface_pixel(s, x, j, c);
        if (DOT(r, j))
            ween_surface_pixel(s, r, j, c);
    }
#undef DOT
}

void ween_surface_rect(ween_surface *s, int x, int y, int w, int h, ween_color c)
{
    ween_surface_hline(s, x, y, w, c);
    ween_surface_hline(s, x, y + h - 1, w, c);
    ween_surface_vline(s, x, y, h, c);
    ween_surface_vline(s, x + w - 1, y, h, c);
}

/* Nearest-neighbour integer magnification: the crisp HiDPI path (render at
 * 96 dpi, pixel-double on the way out). dst must be sized src * zoom. */
void ween_surface_zoom_rect(ween_surface *dst, const ween_surface *src,
                            int zoom, int x, int y, int w, int h)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > src->w)
        w = src->w - x;
    if (y + h > src->h)
        h = src->h - y;
    for (int r = 0; r < h; r++) {
        /* expand one source row into the first destination row... */
        ween_color *d0 =
            dst->px + (long)(y + r) * zoom * dst->w + (long)x * zoom;
        const ween_color *sp = src->px + (long)(y + r) * src->w + x;
        for (int c = 0; c < w; c++) {
            ween_color v = sp[c];
            for (int i = 0; i < zoom; i++)
                d0[c * zoom + i] = v;
        }
        /* ...then replicate it */
        for (int i = 1; i < zoom; i++)
            memcpy(d0 + (long)i * dst->w, d0,
                   (size_t)(w * zoom) * sizeof(ween_color));
    }
}

void ween_surface_zoom_into(ween_surface *dst, const ween_surface *src, int zoom)
{
    ween_surface_zoom_rect(dst, src, zoom, 0, 0, src->w, src->h);
}

static void put_le32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

int ween_surface_write_bmp(const ween_surface *s, const char *path)
{
    size_t w = (size_t)s->w, h = (size_t)s->h;
    size_t stride = (w * 3 + 3) & ~(size_t)3;
    size_t total = 54 + stride * h;
    unsigned char *out = calloc(1, total);
    if (!out)
        return 0;

    out[0] = 'B';
    out[1] = 'M';
    put_le32(out + 2, (uint32_t)total);
    put_le32(out + 10, 54); /* pixel data offset */
    put_le32(out + 14, 40); /* BITMAPINFOHEADER */
    put_le32(out + 18, (uint32_t)s->w);
    put_le32(out + 22, (uint32_t)s->h);
    out[26] = 1;  /* planes */
    out[28] = 24; /* bpp */
    put_le32(out + 34, (uint32_t)(stride * h));

    /* Bottom-up rows, BGR. */
    for (size_t y = 0; y < h; y++) {
        const ween_color *src = s->px + (h - 1 - y) * w;
        unsigned char *dst = out + 54 + y * stride;
        for (size_t x = 0; x < w; x++) {
            dst[x * 3] = (unsigned char)src[x];
            dst[x * 3 + 1] = (unsigned char)(src[x] >> 8);
            dst[x * 3 + 2] = (unsigned char)(src[x] >> 16);
        }
    }

    FILE *f = fopen(path, "wb");
    if (!f) {
        free(out);
        return 0;
    }
    size_t n = fwrite(out, 1, total, f);
    fclose(f);
    free(out);
    return n == total;
}

/* ---- the letterbox --------------------------------------------------------
 *
 * See ween_internal.h. The whole of it is four small functions, and the point
 * of them being here is that every backend uses these rather than its own
 * arithmetic — a click and the pixel under it are then answering to the same
 * numbers by construction.
 */

void ween_letterbox_window(ween_letterbox *lb, int w, int h)
{
    lb->win_w = w;
    lb->win_h = h;
}

void ween_letterbox_shown(ween_letterbox *lb, int w, int h)
{
    lb->shown_w = w;
    lb->shown_h = h;
}

void ween_letterbox_origin(const ween_letterbox *lb, int *ox, int *oy)
{
    /* Nothing has been presented yet: there is no offset to speak of. */
    int sw = lb->shown_w, sh = lb->shown_h;
    *ox = (sw > 0 && lb->win_w > sw) ? (lb->win_w - sw) / 2 : 0;
    *oy = (sh > 0 && lb->win_h > sh) ? (lb->win_h - sh) / 2 : 0;
}

void ween_letterbox_to_surface(const ween_letterbox *lb, int zoom, int *x,
                               int *y)
{
    int ox, oy;
    ween_letterbox_origin(lb, &ox, &oy);
    if (zoom < 1)
        zoom = 1;
    *x = (*x - ox) / zoom;
    *y = (*y - oy) / zoom;
}
