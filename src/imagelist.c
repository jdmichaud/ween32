/* Image lists, and the bitmaps that go into them.
 *
 * COMCTL32's shape: a list holds any number of images, all the same size, and
 * a control refers to one by index. That is how a tree view or a list view
 * gets an icon beside a label without knowing anything about where the picture
 * came from.
 *
 * An image is a surface plus a transparency mask — one bit per pixel, because
 * that is what the classic shell had. Colour depth beyond that (alpha, hot
 * spots, overlays) is not something Windows 2000's comctl32 did either.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ween_internal.h"

struct ween_imagelist {
    int cx, cy;
    int count, cap;
    ween_color *px;      /* count images, cx*cy each, one after another */
    unsigned char *mask; /* 1 where the pixel is drawn, 0 where it is not */
    int bits5;           /* ILC_COLOR16: five bits of each channel */
};

/* Five bits of a channel, widened back to eight as a 16-bit display shows
 * them: the top bits repeated in the low ones. */
static unsigned widen5(unsigned v5)
{
    return (v5 << 3) | (v5 >> 2);
}

/* A colour as the list keeps it. */
static ween_color kept(HIMAGELIST il, ween_color c)
{
    if (!il->bits5)
        return c;
    ween_color out = c & 0xff000000u;
    for (int sh = 0; sh < 24; sh += 8)
        out |= widen5(((c >> sh) & 0xff) >> 3) << sh;
    return out;
}

/* ---- bitmaps -------------------------------------------------------------- */

HBITMAP CreateBitmap(int w, int h, UINT planes, UINT bpp, const void *bits)
{
    if (w <= 0 || h <= 0 || planes != 1 || (bpp != 1 && bpp != 24 && bpp != 32))
        return NULL;
    ween_gdiobj *b = calloc(1, sizeof(*b));
    if (!b)
        return NULL;
    b->kind = WEEN_OBJ_BITMAP;
    if (!ween_surface_init(&b->bitmap, w, h)) {
        free(b);
        return NULL;
    }
    if (bpp == 1) {
        /* Rows of whole 16-bit words, the high bit first: a 1 is white. */
        const unsigned char *src = bits;
        int stride = ((w + 15) / 16) * 2;
        b->is_mono = 1;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int on = src && (src[(size_t)y * stride + x / 8] >> (7 - x % 8)) & 1;
                b->bitmap.px[(size_t)y * w + x] = on ? WEEN_WHITE : WEEN_BLACK;
            }
    } else if (bits) {
        const unsigned char *src = bits;
        int stride = bpp / 8;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                const unsigned char *p = src + ((size_t)y * w + x) * stride;
                /* the caller's rows are B,G,R as every win32 DIB is */
                b->bitmap.px[(size_t)y * w + x] =
                    WEEN_RGBX(p[2], p[1], p[0]);
            }
        }
    }
    return b;
}

/* A .bmp, which is the only image format ween32 reads — and the one it
 * writes, so a headless screenshot can be loaded straight back in. 24- and
 * 32-bit uncompressed only, which is what BI_RGB means in practice. */
/* A DIB in memory: a BITMAPINFOHEADER, whatever palette follows it, and the
 * rows. That is a .bmp file with its fourteen-byte file header taken off,
 * which is exactly what a BITMAP resource is -- the compiler strips it -- so
 * this is what LoadBitmapA reads and what load_bmp uses once it has read the
 * file header for the offset.
 *
 * 4 and 8 bits go through the palette; 24 and 32 are already colours. */
HBITMAP ween_bitmap_from_dib(const unsigned char *dib, size_t len)
{
#define D32(o) ((unsigned)dib[o] | ((unsigned)dib[(o) + 1] << 8) |             \
                ((unsigned)dib[(o) + 2] << 16) | ((unsigned)dib[(o) + 3] << 24))
    unsigned hdr, ncol;
    int w, h, bpp, flip, stride;
    ween_gdiobj *b;
    const unsigned char *bits;

    if (!dib || len < 40)
        return NULL;
    hdr = D32(0);
    w = (int)D32(4);
    h = (int)D32(8);
    bpp = dib[14] | (dib[15] << 8);
    if (D32(16) != 0) /* compressed: not something a toolbar strip is */
        return NULL;
    ncol = D32(32);
    if (!ncol && bpp <= 8)
        ncol = 1u << bpp;
    flip = h > 0; /* a positive height means the rows run bottom-up */
    if (h < 0)
        h = -h;
    if (w <= 0 || h <= 0 || hdr < 40 || hdr > len)
        return NULL;
    if (bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)
        return NULL;
    bits = dib + hdr + (size_t)ncol * 4;
    stride = (((w * bpp + 7) / 8) + 3) & ~3;
    if ((size_t)(bits - dib) + (size_t)stride * h > len)
        return NULL;

    b = calloc(1, sizeof(*b));
    if (!b || !ween_surface_init(&b->bitmap, w, h)) {
        free(b);
        return NULL;
    }
    b->kind = WEEN_OBJ_BITMAP;
    for (int i = 0; i < h; i++) {
        int y = flip ? h - 1 - i : i;
        const unsigned char *row = bits + (size_t)i * stride;
        for (int x = 0; x < w; x++) {
            ween_color c;
            if (bpp <= 8) {
                unsigned idx = bpp == 4
                                   ? (x & 1 ? row[x / 2] & 15 : row[x / 2] >> 4)
                                   : row[x];
                const unsigned char *e = dib + hdr + idx * 4;
                if (idx >= ncol)
                    e = dib + hdr;
                c = WEEN_RGBX(e[2], e[1], e[0]);
            } else {
                const unsigned char *e = row + (size_t)x * (bpp / 8);
                c = WEEN_RGBX(e[2], e[1], e[0]);
            }
            b->bitmap.px[(size_t)y * w + x] = c;
        }
    }
    return b;
#undef D32
}

static HBITMAP load_bmp(const char *path)
{
    unsigned char hdr[54];
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr) || hdr[0] != 'B' ||
        hdr[1] != 'M') {
        fclose(f);
        return NULL;
    }
#define RD32(o) ((unsigned)hdr[o] | ((unsigned)hdr[(o) + 1] << 8) |            \
                 ((unsigned)hdr[(o) + 2] << 16) | ((unsigned)hdr[(o) + 3] << 24))
    unsigned offset = RD32(10);
    int w = (int)RD32(18);
    int h = (int)RD32(22);
    int bpp = hdr[28] | (hdr[29] << 8);
    unsigned compression = RD32(30);
#undef RD32
    int flip = h > 0; /* a positive height means the rows run bottom-up */
    if (h < 0)
        h = -h;
    if (w <= 0 || h <= 0 || compression != 0 || (bpp != 24 && bpp != 32)) {
        fclose(f);
        return NULL;
    }

    ween_gdiobj *b = calloc(1, sizeof(*b));
    if (!b || !ween_surface_init(&b->bitmap, w, h)) {
        free(b);
        fclose(f);
        return NULL;
    }
    b->kind = WEEN_OBJ_BITMAP;

    int stride = ((w * bpp / 8) + 3) & ~3; /* rows are DWORD-aligned */
    unsigned char *row = malloc((size_t)stride);
    if (!row || fseek(f, (long)offset, SEEK_SET) != 0) {
        free(row);
        ween_surface_free(&b->bitmap);
        free(b);
        fclose(f);
        return NULL;
    }
    for (int i = 0; i < h; i++) {
        int y = flip ? h - 1 - i : i;
        if (fread(row, 1, (size_t)stride, f) != (size_t)stride)
            break;
        for (int x = 0; x < w; x++) {
            const unsigned char *p = row + (size_t)x * (bpp / 8);
            b->bitmap.px[(size_t)y * w + x] = WEEN_RGBX(p[2], p[1], p[0]);
        }
    }
    free(row);
    fclose(f);
    return b;
}

/* A .ico file.
 *
 * It is a directory of images at different sizes and colour depths; the one
 * nearest the size asked for is taken. Each image is a BITMAPINFOHEADER whose
 * height counts double, because two bitmaps are stacked in it: the colours,
 * then a one-bit mask saying which pixels are drawn. That mask is why an icon
 * is not just a bitmap, and why one can be put over any background.
 */
static int ico_read_image(const unsigned char *p, size_t len, ween_gdiobj *out)
{
#define RD16(o) ((unsigned)p[o] | ((unsigned)p[(o) + 1] << 8))
#define RD32(o) (RD16(o) | ((unsigned long)RD16((o) + 2) << 16))
    if (len < 40)
        return 0;
    unsigned long hdr = RD32(0);
    int w = (int)RD32(4);
    int h = (int)RD32(8) / 2; /* colours and mask, stacked */
    int bpp = (int)RD16(14);
    unsigned long compression = RD32(16);
    unsigned long used = RD32(32);
    if (hdr < 40 || w <= 0 || h <= 0 || compression != 0)
        return 0;
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)
        return 0;

    size_t pal_entries = bpp <= 8 ? (used ? used : (size_t)1u << bpp) : 0;
    size_t pal = hdr;
    size_t bits = pal + pal_entries * 4;
    int xor_stride = ((w * bpp + 31) / 32) * 4;
    int and_stride = ((w + 31) / 32) * 4;
    if (bits + (size_t)xor_stride * h + (size_t)and_stride * h > len)
        return 0;

    if (!ween_surface_init(&out->bitmap, w, h))
        return 0;
    out->mask = calloc((size_t)w * h, 1);
    if (!out->mask) {
        ween_surface_free(&out->bitmap);
        return 0;
    }
    out->kind = WEEN_OBJ_ICON;

    for (int row = 0; row < h; row++) {
        int y = h - 1 - row; /* stored bottom-up */
        const unsigned char *xr = p + bits + (size_t)row * xor_stride;
        const unsigned char *ar = p + bits + (size_t)xor_stride * h +
                                  (size_t)row * and_stride;
        for (int x = 0; x < w; x++) {
            unsigned idx = 0, r, g, b;
            if (bpp == 32 || bpp == 24) {
                const unsigned char *q = xr + (size_t)x * (bpp / 8);
                b = q[0];
                g = q[1];
                r = q[2];
            } else {
                if (bpp == 8)
                    idx = xr[x];
                else if (bpp == 4)
                    idx = (x & 1) ? (xr[x / 2] & 0xf) : (xr[x / 2] >> 4);
                else
                    idx = (xr[x / 8] >> (7 - (x % 8))) & 1;
                const unsigned char *q = p + pal + idx * 4;
                b = q[0];
                g = q[1];
                r = q[2];
            }
            out->bitmap.px[(size_t)y * w + x] = WEEN_RGBX(r, g, b);
            /* the AND mask is 1 where the background shows through */
            out->mask[(size_t)y * w + x] =
                (unsigned char)(((ar[x / 8] >> (7 - (x % 8))) & 1) == 0);
        }
    }
    return 1;
#undef RD16
#undef RD32
}

static HICON load_ico(const char *path, int cx, int cy)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    unsigned char dir[6];
    if (fread(dir, 1, 6, f) != 6 || dir[0] || dir[1] || dir[2] != 1) {
        fclose(f);
        return NULL;
    }
    int count = dir[4] | (dir[5] << 8);
    if (count <= 0 || count > 64) {
        fclose(f);
        return NULL;
    }
    unsigned char *ent = malloc((size_t)count * 16);
    if (!ent || fread(ent, 1, (size_t)count * 16, f) != (size_t)count * 16) {
        free(ent);
        fclose(f);
        return NULL;
    }
    /* The entry nearest the size asked for, and of those the one with the
     * most colours in it — which is what win32 picks and is not the same as
     * the first of that size: a shell icon file often carries the sixteen
     * colour image ahead of the two hundred and fifty six colour one, and
     * taking the first gives a flat, wrong-coloured icon. */
    int best = 0, best_d = 1 << 20, best_bpp = -1;
    for (int i = 0; i < count; i++) {
        int w = ent[i * 16] ? ent[i * 16] : 256;
        int d = cx > 0 ? (w > cx ? w - cx : cx - w) : 0;
        int bpp = ent[i * 16 + 6] | (ent[i * 16 + 7] << 8);
        if (!bpp) { /* older files leave it out and count the colours instead */
            int colours = ent[i * 16 + 2];
            bpp = colours == 0 ? 8 : colours <= 2 ? 1 : colours <= 16 ? 4 : 8;
        }
        if (d < best_d || (d == best_d && bpp > best_bpp)) {
            best_d = d;
            best_bpp = bpp;
            best = i;
        }
    }
    (void)cy;
    unsigned long size = (unsigned long)ent[best * 16 + 8] |
                         ((unsigned long)ent[best * 16 + 9] << 8) |
                         ((unsigned long)ent[best * 16 + 10] << 16) |
                         ((unsigned long)ent[best * 16 + 11] << 24);
    unsigned long off = (unsigned long)ent[best * 16 + 12] |
                        ((unsigned long)ent[best * 16 + 13] << 8) |
                        ((unsigned long)ent[best * 16 + 14] << 16) |
                        ((unsigned long)ent[best * 16 + 15] << 24);
    free(ent);
    unsigned char *blob = malloc(size ? size : 1);
    ween_gdiobj *icon = calloc(1, sizeof(*icon));
    if (!blob || !icon || fseek(f, (long)off, SEEK_SET) != 0 ||
        fread(blob, 1, size, f) != size || !ico_read_image(blob, size, icon)) {
        free(blob);
        free(icon);
        fclose(f);
        return NULL;
    }
    free(blob);
    fclose(f);
    return (HICON)icon;
}

/* One image's worth of bytes -- a BITMAPINFOHEADER with the colours and the
 * mask stacked under it -- made into an icon. That is exactly what an RT_ICON
 * resource holds, which is why resource.c can hand its bytes straight here:
 * an .ico file is this with a directory in front of it, and inside a program
 * the directory is a resource of its own. */
HICON ween_icon_from_bits(const unsigned char *bits, size_t len)
{
    ween_gdiobj *icon;
    if (!bits || !len)
        return NULL;
    icon = calloc(1, sizeof(*icon));
    if (!icon)
        return NULL;
    if (!ico_read_image(bits, len, icon)) {
        free(icon);
        return NULL;
    }
    return (HICON)icon;
}

/* win32's oldest way of making an icon: an AND mask, a row per scanline
 * padded to a word, and the colours under it. Only the 32-bit colour form is
 * taken, which is what a program building an icon in memory hands over. */
HICON CreateIcon(HINSTANCE inst, int w, int h, BYTE planes, BYTE bpp,
                 const BYTE *and_bits, const BYTE *xor_bits)
{
    ween_gdiobj *icon;
    int and_stride = ((w + 15) / 16) * 2;
    (void)inst;
    (void)planes;
    if (w <= 0 || h <= 0 || bpp != 32 || !xor_bits)
        return NULL;
    icon = calloc(1, sizeof(*icon));
    if (!icon)
        return NULL;
    icon->kind = WEEN_OBJ_ICON;
    if (!ween_surface_init(&icon->bitmap, w, h)) {
        free(icon);
        return NULL;
    }
    icon->mask = calloc((size_t)w * h, 1);
    if (!icon->mask) {
        ween_surface_free(&icon->bitmap);
        free(icon);
        return NULL;
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const BYTE *p = xor_bits + ((size_t)y * w + x) * 4;
            int off = and_bits ? (and_bits[y * and_stride + x / 8] >>
                                  (7 - x % 8)) & 1
                               : 0;
            icon->bitmap.px[(size_t)y * w + x] =
                0xff000000u | ((unsigned)p[2] << 16) | ((unsigned)p[1] << 8) |
                p[0];
            icon->mask[(size_t)y * w + x] = (unsigned char)!off;
        }
    }
    return (HICON)icon;
}

HANDLE LoadImageA(HINSTANCE inst, LPCSTR name, UINT type, int cx, int cy,
                  UINT flags)
{
    (void)inst;
    /* Only a file on disk: there are no resources to load from, ween32 having
     * no .exe to hold them. */
    if (!(flags & LR_LOADFROMFILE) || !name)
        return NULL;
    if (type == IMAGE_ICON)
        return load_ico(name, cx, cy);
    if (type != IMAGE_BITMAP)
        return NULL;
    return load_bmp(name);
}

/* ---- the list ------------------------------------------------------------- */

HIMAGELIST ImageList_Create(int cx, int cy, UINT flags, int initial, int grow)
{
    (void)grow;
    if (cx <= 0 || cy <= 0)
        return NULL;
    HIMAGELIST il = calloc(1, sizeof(*il));
    if (!il)
        return NULL;
    il->cx = cx;
    il->cy = cy;
    il->bits5 = (flags & ILC_COLORDDB) == ILC_COLOR16;
    if (initial > 0 && !ween_imagelist_reserve(il, initial)) {
        free(il);
        return NULL;
    }
    return il;
}

int ween_imagelist_reserve(HIMAGELIST il, int count)
{
    if (count <= il->cap)
        return 1;
    int cap = il->cap ? il->cap : 4;
    while (cap < count)
        cap *= 2;
    size_t pixels = (size_t)cap * il->cx * il->cy;
    ween_color *px = realloc(il->px, pixels * sizeof(*px));
    unsigned char *mask = realloc(il->mask, pixels);
    if (px)
        il->px = px;
    if (mask)
        il->mask = mask;
    if (!px || !mask)
        return 0;
    il->cap = cap;
    return 1;
}

BOOL ImageList_Destroy(HIMAGELIST il)
{
    if (!il)
        return FALSE;
    free(il->px);
    free(il->mask);
    free(il);
    return TRUE;
}

int ImageList_GetImageCount(HIMAGELIST il)
{
    return il ? il->count : 0;
}

BOOL ImageList_GetIconSize(HIMAGELIST il, int *cx, int *cy)
{
    if (!il)
        return FALSE;
    if (cx)
        *cx = il->cx;
    if (cy)
        *cy = il->cy;
    return TRUE;
}

/* Copy one image in, taking everything of the given colour as transparent.
 * CLR_NONE keeps the lot. */
/* One image out of a strip: `slot` is where it goes in the list and `from`
 * is which cell of the bitmap it comes from. */
static void add_one(HIMAGELIST il, HBITMAP bmp, COLORREF transparent, int from)
{
    ween_color clear = ween_cr_to_px(transparent);
    size_t base = (size_t)il->count * il->cx * il->cy;
    int x0 = from * il->cx;
    for (int y = 0; y < il->cy; y++) {
        for (int x = 0; x < il->cx; x++) {
            size_t at = base + (size_t)y * il->cx + x;
            int inside = x0 + x < bmp->bitmap.w && y < bmp->bitmap.h;
            ween_color c = inside ? bmp->bitmap.px[(size_t)y * bmp->bitmap.w +
                                                   x0 + x]
                                  : 0;
            il->px[at] = kept(il, c);
            il->mask[at] = (unsigned char)(inside &&
                                           (transparent == CLR_NONE ||
                                            c != clear));
        }
    }
    il->count++;
}

/* A bitmap wider than one image is a strip of them, which is how toolbar art
 * has always been shipped: win32 cuts it into width/cx images and adds them
 * all, and returns the index of the first. */
int ImageList_AddMasked(HIMAGELIST il, HBITMAP bmp, COLORREF transparent)
{
    int n, first;
    if (!il || !bmp || bmp->kind != WEEN_OBJ_BITMAP || il->cx <= 0)
        return -1;
    n = bmp->bitmap.w / il->cx;
    if (n < 1)
        n = 1;
    if (!ween_imagelist_reserve(il, il->count + n))
        return -1;
    first = il->count;
    for (int i = 0; i < n; i++)
        add_one(il, bmp, transparent, i);
    return first;
}

/* An icon brings its own mask, which is the whole reason it is not a bitmap:
 * it goes into the list a view draws from without needing a colour picked out
 * as transparent. */
int ImageList_AddIcon(HIMAGELIST il, HICON icon)
{
    ween_gdiobj *ic = (ween_gdiobj *)icon;
    if (!il || !ic || ic->kind != WEEN_OBJ_ICON)
        return -1;
    if (!ween_imagelist_reserve(il, il->count + 1))
        return -1;
    size_t base = (size_t)il->count * il->cx * il->cy;
    for (int y = 0; y < il->cy; y++) {
        for (int x = 0; x < il->cx; x++) {
            size_t at = base + (size_t)y * il->cx + x;
            int inside = x < ic->bitmap.w && y < ic->bitmap.h;
            size_t from = (size_t)y * ic->bitmap.w + x;
            il->px[at] = inside ? kept(il, ic->bitmap.px[from]) : 0;
            il->mask[at] = (unsigned char)(inside && ic->mask[from]);
        }
    }
    return il->count++;
}

void DestroyIcon(HICON icon)
{
    ween_gdiobj *ic = (ween_gdiobj *)icon;
    if (!ic || ic->kind != WEEN_OBJ_ICON)
        return;
    ween_surface_free(&ic->bitmap);
    free(ic->mask);
    free(ic);
}

/* The size asked for is the size drawn, which is what cx and cy are for:
 * an icon file usually carries one 32x32 image and a caption wants sixteen,
 * so something has to shrink it. Windows stretches with StretchBlt, which
 * without a halftone mode drops pixels -- so nearest is not an approximation
 * of what it does, it is what it does. Nought means the icon's own size.
 *
 * The frame of an animated cursor, the flicker-free brush and the DI_ flags
 * are taken and not used: nothing here animates, nothing double-buffers
 * through a brush, and every caller wants DI_NORMAL. */
BOOL DrawIconEx(HDC dc, int x, int y, HICON icon, int cx, int cy,
                UINT frame, HBRUSH flicker, UINT flags)
{
    ween_gdiobj *ic = (ween_gdiobj *)icon;
    int w, h;
    (void)frame;
    (void)flicker;
    (void)flags;
    if (!dc || !ic || ic->kind != WEEN_OBJ_ICON)
        return FALSE;
    w = cx > 0 ? cx : ic->bitmap.w;
    h = cy > 0 ? cy : ic->bitmap.h;
    for (int dy = 0; dy < h; dy++) {
        int iy = h == ic->bitmap.h ? dy : dy * ic->bitmap.h / h;
        for (int dx = 0; dx < w; dx++) {
            int ix = w == ic->bitmap.w ? dx : dx * ic->bitmap.w / w;
            if (ic->mask[(size_t)iy * ic->bitmap.w + ix])
                ween_surface_pixel(dc->s, dc->org_x + x + dx,
                                   dc->org_y + y + dy,
                                   ic->bitmap.px[(size_t)iy * ic->bitmap.w + ix]);
        }
    }
    return TRUE;
}

int ImageList_Add(HIMAGELIST il, HBITMAP bmp, HBITMAP mask)
{
    int index = ImageList_AddMasked(il, bmp, CLR_NONE);
    if (index < 0 || !mask || mask->kind != WEEN_OBJ_BITMAP)
        return index;
    /* a separate mask bitmap: black means draw, white means leave alone, as
     * every win32 icon has done since 3.0. It is a strip too, cut the same
     * way the picture was. */
    for (int i = index; i < il->count; i++) {
        size_t base = (size_t)i * il->cx * il->cy;
        int x0 = (i - index) * il->cx;
        for (int y = 0; y < il->cy && y < mask->bitmap.h; y++)
            for (int x = 0; x < il->cx && x0 + x < mask->bitmap.w; x++)
                il->mask[base + (size_t)y * il->cx + x] = (unsigned char)(
                    mask->bitmap.px[(size_t)y * mask->bitmap.w + x0 + x] == 0);
    }
    return index;
}

/* ---- drawing -------------------------------------------------------------- */

void ween_imagelist_draw(HIMAGELIST il, int index, ween_surface *s, int x,
                         int y)
{
    if (!il || index < 0 || index >= il->count || !s)
        return;
    size_t base = (size_t)index * il->cx * il->cy;
    for (int iy = 0; iy < il->cy; iy++) {
        for (int ix = 0; ix < il->cx; ix++) {
            size_t at = base + (size_t)iy * il->cx + ix;
            if (il->mask[at])
                ween_surface_pixel(s, x + ix, y + iy, il->px[at]);
        }
    }
}

/* Half way to a colour, which is what a selected icon is: win32 blends the
 * image with COLOR_HIGHLIGHT so the picture goes blue with the row rather
 * than sitting on it in its own colours. ILD_BLEND50, in win32's words. A
 * 16-bit list blends in its five bits, each halved before they are added:
 * under the highlight #0A246A, black comes out #001031 and white #7B8CAD
 * (measured on Office's file list, whose pictures are all 5-bit colours). */
void ween_imagelist_draw_blend(HIMAGELIST il, int index, ween_surface *s, int x,
                               int y, ween_color c)
{
    if (!il || index < 0 || index >= il->count || !s)
        return;
    size_t base = (size_t)index * il->cx * il->cy;
    for (int iy = 0; iy < il->cy; iy++) {
        for (int ix = 0; ix < il->cx; ix++) {
            size_t at = base + (size_t)iy * il->cx + ix;
            ween_color p = il->px[at];
            ween_color out = 0xff000000u;
            if (!il->mask[at])
                continue;
            for (int sh = 0; sh < 24; sh += 8) {
                unsigned a = (p >> sh) & 0xff, b = (c >> sh) & 0xff;
                out |= (il->bits5 ? widen5((a >> 4) + (b >> 4))
                                  : (a + b) / 2)
                       << sh;
            }
            ween_surface_pixel(s, x + ix, y + iy, out);
        }
    }
}

/* The same shape in one colour, which is what greying one takes: win32 draws
 * a dead image as its silhouette in white a pixel down and to the right, then
 * again in shadow on the spot.
 *
 * White does not belong to the silhouette. A shell's toolbar images are lit
 * from the top left and the highlight is pure white; leaving it in fills the
 * shape solid and the dead image loses the detail the real one keeps. Taken
 * out, the emboss comes out pixel for pixel. */
void ween_imagelist_draw_mono(HIMAGELIST il, int index, ween_surface *s, int x,
                              int y, ween_color c)
{
    if (!il || index < 0 || index >= il->count || !s)
        return;
    size_t base = (size_t)index * il->cx * il->cy;
    for (int iy = 0; iy < il->cy; iy++) {
        for (int ix = 0; ix < il->cx; ix++) {
            size_t at = base + (size_t)iy * il->cx + ix;
            if (il->mask[at] && (il->px[at] & 0xffffff) != WEEN_WHITE)
                ween_surface_pixel(s, x + ix, y + iy, c);
        }
    }
}

BOOL ImageList_Draw(HIMAGELIST il, int index, HDC dc, int x, int y, UINT style)
{
    /* ILD_NORMAL and ILD_TRANSPARENT are the same here: the mask decides,
     * and there is no background to fill against */
    if (!dc || !il)
        return FALSE;
    if (style & ILD_BLEND50)
        ween_imagelist_draw_blend(il, index, dc->s, dc->org_x + x,
                                  dc->org_y + y,
                                  ween_cr_to_px(GetSysColor(COLOR_HIGHLIGHT)));
    else
        ween_imagelist_draw(il, index, dc->s, dc->org_x + x, dc->org_y + y);
    return TRUE;
}
