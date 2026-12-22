/* See outline.h. */
#include "outline.h"

#include "scanconv.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_ADVANCES_H
#include FT_MODULE_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_DRIVER_H
#include FT_TRUETYPE_TABLES_H
#include FT_TRUETYPE_TAGS_H

#include <stdlib.h>
#include <string.h>

struct ween_outline {
    FT_Library library;
    FT_Face face;
    int ppem; /* the size FreeType is set to, 0 for none */
    /* Tables GDI reads and FreeType does not expose; null when absent. */
    unsigned char *ltsh, *hdmx, *vdmx;
    unsigned long ltsh_len, hdmx_len, vdmx_len;
};

static unsigned be16(const unsigned char *p) {
    return (unsigned)p[0] << 8 | p[1];
}
static int be16s(const unsigned char *p) {
    int v = (int)be16(p);
    return v >= 0x8000 ? v - 0x10000 : v;
}
static unsigned long be32(const unsigned char *p) {
    return (unsigned long)be16(p) << 16 | be16(p + 2);
}

static unsigned char *table(FT_Face face, FT_ULong tag, unsigned long *len) {
    FT_ULong size = 0;
    *len = 0;
    if (FT_Load_Sfnt_Table(face, tag, 0, NULL, &size) || size == 0) return NULL;
    unsigned char *data = malloc(size);
    if (data && FT_Load_Sfnt_Table(face, tag, 0, data, &size)) {
        free(data);
        data = NULL;
    }
    if (data) *len = size;
    return data;
}

ween_outline *ween_outline_open(const unsigned char *ttf, size_t len) {
    ween_outline *f = calloc(1, sizeof *f);
    if (!f) return NULL;
    /* The interpreter of the hinting as it was before ClearType: the one
     * the rules of Windows 2000 were measured with. */
    FT_UInt version = TT_INTERPRETER_VERSION_35;
    if (FT_Init_FreeType(&f->library) ||
        FT_Property_Set(f->library, "truetype", "interpreter-version", &version) ||
        FT_New_Memory_Face(f->library, ttf, (FT_Long)len, 0, &f->face)) {
        ween_outline_close(f);
        return NULL;
    }
    f->ltsh = table(f->face, TTAG_LTSH, &f->ltsh_len);
    f->hdmx = table(f->face, TTAG_hdmx, &f->hdmx_len);
    f->vdmx = table(f->face, TTAG_VDMX, &f->vdmx_len);
    return f;
}

void ween_outline_close(ween_outline *f) {
    if (!f) return;
    if (f->face) FT_Done_Face(f->face);
    if (f->library) FT_Done_FreeType(f->library);
    free(f->ltsh);
    free(f->hdmx);
    free(f->vdmx);
    free(f);
}

static int sized(ween_outline *f, int ppem) {
    if (f->ppem == ppem) return 0;
    if (FT_Set_Pixel_Sizes(f->face, 0, (FT_UInt)ppem)) return -1;
    f->ppem = ppem;
    return 0;
}

/* The record of VDMX for this height, in the group of the 1:1 ratio:
 * the ascent and descent the font designer fixed for the strike. */
static int vdmx_line(const ween_outline *f, int ppem, int *ascent, int *descent) {
    const unsigned char *v = f->vdmx;
    if (!v || f->vdmx_len < 6) return 0;
    unsigned ratios = be16(v + 4);
    unsigned long offsets = 6 + 4ul * ratios;
    for (unsigned i = 0; i < ratios; i++) {
        const unsigned char *r = v + 6 + 4 * i;
        if (offsets + 2ul * (i + 1) > f->vdmx_len) return 0;
        /* charset, xRatio, yStartRatio, yEndRatio: 1:1, or the default 0:0:0 */
        int square = (r[1] == 1 && r[2] <= 1 && r[3] >= 1) || (r[1] == 0 && r[2] == 0 && r[3] == 0);
        if (!square) continue;
        unsigned long group = be16(v + offsets + 2 * i);
        if (group + 4 > f->vdmx_len) return 0;
        unsigned records = be16(v + group);
        for (unsigned k = 0; k < records; k++) {
            const unsigned char *e = v + group + 4 + 6ul * k;
            if (group + 4 + 6ul * (k + 1) > f->vdmx_len) return 0;
            if ((int)be16(e) == ppem) {
                *ascent = be16s(e + 2);
                *descent = -be16s(e + 4);
                return 1;
            }
        }
        return 0;
    }
    return 0;
}

void ween_outline_line(ween_outline *f, int ppem, int *ascent, int *descent) {
    *ascent = *descent = 0;
    if (vdmx_line(f, ppem, ascent, descent)) return;
    /* No record: the Windows ascent and descent of OS/2, scaled and
     * rounded. */
    const TT_OS2 *os2 = FT_Get_Sfnt_Table(f->face, FT_SFNT_OS2);
    long upem = f->face->units_per_EM ? f->face->units_per_EM : 2048;
    long up = os2 ? os2->usWinAscent : f->face->ascender;
    long down = os2 ? os2->usWinDescent : -f->face->descender;
    *ascent = (int)((up * ppem + upem / 2) / upem);
    *descent = (int)((down * ppem + upem / 2) / upem);
}

unsigned ween_outline_index(ween_outline *f, unsigned long unicode) {
    return FT_Get_Char_Index(f->face, unicode);
}

/* The device width of hdmx for this size, or -1. */
static int hdmx_width(const ween_outline *f, int ppem, unsigned glyph) {
    const unsigned char *h = f->hdmx;
    if (!h || f->hdmx_len < 8) return -1;
    unsigned records = be16(h + 2);
    unsigned long size = be32(h + 4);
    for (unsigned i = 0; i < records; i++) {
        unsigned long at = 8 + size * i;
        if (at + size > f->hdmx_len || 2 + glyph >= size) return -1;
        if (h[at] == ppem) return h[at + 2 + glyph];
    }
    return -1;
}

static int load(ween_outline *f, int ppem, unsigned glyph) {
    if (sized(f, ppem)) return -1;
    return FT_Load_Glyph(f->face, glyph, FT_LOAD_TARGET_MONO | FT_LOAD_NO_BITMAP) ? -1 : 0;
}

int ween_outline_advance(ween_outline *f, int ppem, unsigned glyph) {
    int device = hdmx_width(f, ppem, glyph);
    if (device >= 0) return device;
    /* From the size LTSH gives, a glyph scales linearly: its advance is
     * the one of hmtx, rounded straight from font units. */
    if (f->ltsh && 4 + (unsigned long)glyph < f->ltsh_len && f->ltsh[4 + glyph] <= ppem) {
        FT_Fixed units = 0;
        long upem = f->face->units_per_EM;
        if (!FT_Get_Advance(f->face, glyph, FT_LOAD_NO_SCALE, &units) && upem)
            return (int)((units * ppem + upem / 2) / upem);
    }
    /* Otherwise the hinted advance. */
    if (load(f, ppem, glyph)) return 0;
    return (int)((f->face->glyph->metrics.horiAdvance + 32) >> 6);
}

void ween_outline_glyph_free(ween_outline_glyph *g) {
    free(g->bits);
    g->bits = NULL;
}

int ween_outline_draw(ween_outline *f, int ppem, unsigned glyph, ween_outline_glyph *out) {
    *out = (ween_outline_glyph){0};
    if (load(f, ppem, glyph)) return -1;
    if (f->face->glyph->format != FT_GLYPH_FORMAT_OUTLINE) return -1;
    const FT_Outline *o = &f->face->glyph->outline;
    if (o->n_contours <= 0 || o->n_points <= 0) return 0;

    int n = o->n_points, result = -1;
    long *xs = malloc(sizeof(long) * (size_t)n), *ys = malloc(sizeof(long) * (size_t)n);
    unsigned char *on = malloc((size_t)n);
    int *ends = malloc(sizeof(int) * (size_t)o->n_contours);
    ween_scan_bitmap map = {0};
    if (!xs || !ys || !on || !ends) goto done;
    /* Where the font turned its glyph programs off (Arial under 7
     * pixels), Windows draws a simple glyph from its origin rounded to a
     * whole pixel, not from the exact origin the outline starts at:
     * FreeType says how far that moves it (third_party/freetype). The
     * plus sign of Arial Italic at 6 pixels is 13/64 further left. */
    long shift = f->face->glyph->lsb_delta;
    for (int i = 0; i < n; i++) {
        xs[i] = o->points[i].x + shift;
        ys[i] = o->points[i].y;
        on[i] = FT_CURVE_TAG(o->tags[i]) == FT_CURVE_TAG_ON;
    }
    for (int c = 0; c < o->n_contours; c++) ends[c] = o->contours[c];

    /* The scan mode the font program set (SCANTYPE), which FreeType
     * leaves in the tag of the first point; without one, what the
     * flags of the outline say. */
    int mode = 0;
    if (o->flags & FT_OUTLINE_IGNORE_DROPOUTS) {
        /* The font turned drop-out control off at this size (SCANCTRL):
         * Arial Bold at every size, Arial above 17 pixels. The tag of
         * the first point still holds a scan type then. */
        mode = WEEN_SCAN_NO_DROPOUTS;
    } else if (o->tags[0] & FT_CURVE_TAG_HAS_SCANMODE) {
        mode = (unsigned char)o->tags[0] >> 5;
    } else {
        if (o->flags & FT_OUTLINE_IGNORE_DROPOUTS) mode |= WEEN_SCAN_NO_DROPOUTS;
        if (o->flags & FT_OUTLINE_SMART_DROPOUTS) mode |= WEEN_SCAN_SMART;
        if (!(o->flags & FT_OUTLINE_INCLUDE_STUBS)) mode |= WEEN_SCAN_NO_STUBS;
    }
    if (ween_scan_convert(xs, ys, on, ends, o->n_contours, mode, &map)) goto done;

    /* Keep the box of the lit pixels only. */
    int x0 = map.width, x1 = -1, y0 = map.rows, y1 = -1;
    for (int k = 0; k < map.rows; k++)
        for (int i = 0; i < map.width; i++)
            if (map.bits[k * map.width + i]) {
                if (i < x0) x0 = i;
                if (i > x1) x1 = i;
                if (k < y0) y0 = k;
                if (k > y1) y1 = k;
            }
    result = 0;
    if (x1 < 0) goto done;
    /* Windows 2000 keeps a glyph inside the line of the font: the box is
     * cut at the ascent and at the descent, and the rows that fit are
     * taken from the top of the glyph. So a capital with an accent that
     * is one row too tall moves down a row and loses its last row
     * (Arial at 7 pixels). */
    int ascent, descent;
    ween_outline_line(f, ppem, &ascent, &descent);
    int top = map.bottom + y1 + 1, bottom = map.bottom + y0 + 1; /* the first and last row, counted up from the baseline */
    if (top > ascent) top = ascent;
    if (bottom < 1 - descent) bottom = 1 - descent;
    if (bottom > top) goto done;
    out->width = x1 - x0 + 1;
    out->rows = top - bottom + 1;
    out->left = map.left + x0;
    out->top = top;
    out->bits = malloc((size_t)out->width * (size_t)out->rows);
    if (!out->bits) {
        *out = (ween_outline_glyph){0};
        result = -1;
        goto done;
    }
    for (int r = 0; r < out->rows; r++)
        memcpy(out->bits + (size_t)r * (size_t)out->width, map.bits + (size_t)(y1 - r) * (size_t)map.width + x0,
               (size_t)out->width);
done:
    ween_scan_free(&map);
    free(xs);
    free(ys);
    free(on);
    free(ends);
    return result;
}
