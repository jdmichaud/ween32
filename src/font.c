/* Bitmap-strike text (port of telemouse's font.zig).
 *
 * Classic GDI text was drawn from the hand-tuned 1-bit bitmaps embedded in the
 * font (Tahoma at 11 ppem: the EBLC/EBDT tables) — not from rasterised
 * outlines. We read those same bitmaps straight out of the font, so the result
 * is pixel-identical to the reference on every platform: no rasteriser, no
 * FreeType, no antialiasing.
 *
 * Supports the layout Tahoma's strikes use: format-4 cmap, EBLC index format 1,
 * EBDT image format 2 (small metrics, bit-aligned data). */

#include <stdlib.h>
#include <string.h>

#include "ween_internal.h"

#ifdef WEEN_OUTLINE_FONTS
#include "outline.h"
#endif

static uint16_t rd16(const unsigned char *p, size_t o)
{
    return (uint16_t)((p[o] << 8) | p[o + 1]);
}

static uint32_t rd32(const unsigned char *p, size_t o)
{
    return ((uint32_t)rd16(p, o) << 16) | rd16(p, o + 2);
}

static int8_t rdi8(const unsigned char *p, size_t o)
{
    return (int8_t)p[o];
}

static size_t find_table(const unsigned char *ttf, const char tag[4])
{
    uint16_t n = rd16(ttf, 4);
    for (size_t i = 0; i < n; i++) {
        size_t o = 12 + i * 16;
        if (memcmp(ttf + o, tag, 4) == 0)
            return rd32(ttf, o + 8);
    }
    return 0;
}

/* The record of a table of the hdmx layout for one size: the offset of its
 * widths, one byte per glyph, and their count; 0 when there is none. */
static size_t device_widths(const unsigned char *ttf, size_t len,
                            const char *tag, int ppem, int *count)
{
    size_t hx = find_table(ttf, tag);
    *count = 0;
    if (!hx || hx + 8 > len)
        return 0;
    int records = (int16_t)rd16(ttf, hx + 2);
    uint32_t size = rd32(ttf, hx + 4);
    for (int r = 0; r < records && size > 2; r++) {
        size_t rec = hx + 8 + (size_t)r * size;
        if (rec + size > len)
            break;
        if (ttf[rec] == ppem) {
            *count = (int)size - 2;
            return rec + 2;
        }
    }
    return 0;
}

int ween_strike_init(ween_strike *f, const unsigned char *ttf, size_t len, int ppem)
{
    memset(f, 0, sizeof(*f));
    f->ttf = ttf;
    f->len = len;

    size_t cmap = find_table(ttf, "cmap");
    size_t eblc = find_table(ttf, "EBLC");
    f->ebdt = find_table(ttf, "EBDT");
    if (!cmap || !eblc || !f->ebdt)
        return 0;

    /* Pick a format-4 cmap subtable (prefer platform 3 / encoding 1). */
    uint16_t ntab = rd16(ttf, cmap + 2);
    for (size_t i = 0; i < ntab; i++) {
        size_t e = cmap + 4 + i * 8;
        uint16_t pid = rd16(ttf, e);
        uint16_t eid = rd16(ttf, e + 2);
        size_t sub = cmap + rd32(ttf, e + 4);
        if (rd16(ttf, sub) == 4) {
            if (pid == 3 && eid == 1)
                f->cmap4 = sub;
            else if (f->cmap4 == 0)
                f->cmap4 = sub;
        }
    }
    if (!f->cmap4)
        return 0;

    /* Pick the strike nearest the requested ppem. */
    uint32_t num_strikes = rd32(ttf, eblc + 4);
    size_t chosen = eblc + 8;
    int best = 999;
    for (uint32_t s = 0; s < num_strikes; s++) {
        size_t base = eblc + 8 + s * 48;
        int d = (int)ttf[base + 44] - ppem;
        if (d < 0)
            d = -d;
        if (d < best) {
            best = d;
            chosen = base;
        }
    }
    f->isa = eblc + rd32(ttf, chosen);
    f->nidx = rd32(ttf, chosen + 8);
    f->ascent = rdi8(ttf, chosen + 16); /* hori sbitLineMetrics: the baseline */

    /* Two heights are in play, and both are measured from the reference: the
     * strike's own cell (ascender + descender + 1) is what labels are centred
     * within, while multi-line text is laid out on the outline's taller cell.
     *
     * GDI reports the *logical* font's character widths, not the strike's:
     * they come from the outline (hmtx), rounded up. Drawing still uses the
     * strike's own advances, so a measured string comes out a shade wider than
     * it renders — a discrepancy real GDI has too, and one that visibly moves
     * centred labels. */
    f->cell_h = rdi8(ttf, chosen + 16) - rdi8(ttf, chosen + 17) + 1;
    f->ppem = ttf[chosen + 45];
    f->hmtx = find_table(ttf, "hmtx");
    {
        size_t hh = find_table(ttf, "hhea");
        size_t hd = find_table(ttf, "head");
        f->nhmtx = hh ? rd16(ttf, hh + 34) : 0;
        f->upem = hd ? rd16(ttf, hd + 18) : 0;
    }
    /* A font that lists device widths for this size (hdmx) is measured with
     * them, as GDI does: the outline cannot give every size its widths when
     * the sizes were hinted apart (Tahoma's 'm' is 8 px at 11 ppem but 11 at
     * 13, which no one hmtx advance rounds to). */
    f->hdmx = device_widths(ttf, len, "hdmx", f->ppem, &f->nhdmx);
    /* Text turned a quarter: Windows lays TrueType text out turned with
     * widths of its own, hinted in the turned grid (Tahoma's 'i' is 2 px
     * level but 3 turned). They are not in any table of a font as shipped;
     * a font that carries them for a size holds them in a private table of
     * the hdmx layout, 'tdmx'. Drawing a font turned asks for them with
     * ween_strike_turned. */
    f->tdmx = device_widths(ttf, len, "tdmx", f->ppem, &f->ntdmx);

    /* The cell height (GDI's tmAscent/tmDescent) comes from the scaled hhea
     * metrics, not the strike (whose descender some fonts leave at 0). */
    size_t head = find_table(ttf, "head");
    size_t hhea = find_table(ttf, "hhea");
    int strike_ppem = ttf[chosen + 45]; /* ppemY */
    if (head && hhea && strike_ppem > 0) {
        int upem = rd16(ttf, head + 18);
        int asc = (int16_t)rd16(ttf, hhea + 4);
        int desc = (int16_t)rd16(ttf, hhea + 6); /* negative */
        if (upem > 0) {
            f->ascent = (asc * strike_ppem + upem / 2) / upem;
            f->descent = -((-desc * strike_ppem + upem / 2) / upem);
        }
    }
    return 1;
}

/* The character a byte of an ANSI string stands for. The A functions take
 * text in the ANSI code page, which on this Windows is 1252: Latin-1, but
 * for 0x80 to 0x9F, which hold the euro sign, curly quotes, dashes and the
 * like. The five codes 1252 leaves undefined stay themselves, as
 * MultiByteToWideChar leaves them, and draw the font's missing glyph. */
uint16_t ween_ansi_char(unsigned char c)
{
    static const uint16_t high[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
    };
    return c >= 0x80 && c < 0xA0 ? high[c - 0x80] : c;
}

/* The byte of a character in code page 1252, or -1 when it has none. */
int ween_ansi_byte(uint16_t cp)
{
    if (cp < 0x80 || (cp >= 0xA0 && cp <= 0xFF))
        return cp;
    for (int c = 0x80; c < 0xA0; c++)
        if (ween_ansi_char((unsigned char)c) == cp)
            return c;
    return -1;
}

/* ---- strikes drawn from outlines ---------------------------------------- */

/* A glyph of an outline strike, once drawn: its bits are packed like those
 * of a bitmap strike, row after row with no padding. */
typedef struct {
    unsigned char made;
    short w, h, bx, by, adv;
    unsigned char *bits; /* NULL for a glyph without a pixel */
} outline_glyph;

struct ween_outline_strike {
#ifdef WEEN_OUTLINE_FONTS
    ween_outline *face;
#endif
    int ppem;
    int nglyphs;
    outline_glyph *glyphs; /* by glyph index */
};

int ween_outline_fonts(void)
{
#ifdef WEEN_OUTLINE_FONTS
    return 1;
#else
    return 0;
#endif
}

#ifdef WEEN_OUTLINE_FONTS

/* One FreeType face a font file, shared by its strikes of every size. */
static ween_outline *outline_face(const unsigned char *ttf, size_t len)
{
    enum { FACES = 32 };
    static struct {
        const unsigned char *ttf;
        ween_outline *face;
    } open[FACES];
    static int count;
    for (int i = 0; i < count; i++)
        if (open[i].ttf == ttf)
            return open[i].face;
    if (count == FACES)
        return NULL;
    ween_outline *face = ween_outline_open(ttf, len);
    if (!face)
        return NULL;
    open[count].ttf = ttf;
    open[count].face = face;
    count++;
    return face;
}

int ween_strike_init_outline(ween_strike *f, const unsigned char *ttf, size_t len, int ppem)
{
    memset(f, 0, sizeof(*f));
    if (ppem <= 0 || ppem > 255 || len < 12)
        return 0;
    size_t maxp = find_table(ttf, "maxp");
    size_t head = find_table(ttf, "head");
    size_t hhea = find_table(ttf, "hhea");
    if (!maxp || !head || !hhea || !find_table(ttf, "glyf"))
        return 0;
    ween_outline *face = outline_face(ttf, len);
    struct ween_outline_strike *o = calloc(1, sizeof *o);
    if (!face || !o) {
        free(o);
        return 0;
    }
    o->face = face;
    o->ppem = ppem;
    o->nglyphs = rd16(ttf, maxp + 4);
    o->glyphs = calloc((size_t)o->nglyphs + 1, sizeof *o->glyphs);
    if (!o->glyphs) {
        free(o);
        return 0;
    }
    f->ttf = ttf;
    f->len = len;
    f->outline = o;
    f->ppem = ppem;
    f->hmtx = find_table(ttf, "hmtx");
    f->nhmtx = rd16(ttf, hhea + 34);
    f->upem = rd16(ttf, head + 18);
    int ascent, descent;
    ween_outline_line(face, ppem, &ascent, &descent);
    f->ascent = ascent;
    f->descent = -descent;
    f->cell_h = ascent + descent;
    return 1;
}

/* The glyph of an outline strike, drawn the first time it is asked for. */
static const outline_glyph *outline_made(const ween_strike *f, uint16_t g)
{
    struct ween_outline_strike *o = f->outline;
    if (g >= o->nglyphs)
        g = 0;
    outline_glyph *og = &o->glyphs[g];
    if (og->made)
        return og;
    og->made = 1;
    og->adv = (short)ween_outline_advance(o->face, o->ppem, g);
    ween_outline_glyph drawn;
    if (ween_outline_draw(o->face, o->ppem, g, &drawn) || !drawn.bits)
        return og;
    size_t bits = (size_t)drawn.width * (size_t)drawn.rows;
    og->bits = calloc((bits + 7) / 8, 1);
    if (og->bits) {
        for (size_t i = 0; i < bits; i++)
            if (drawn.bits[i])
                og->bits[i / 8] |= (unsigned char)(0x80 >> (i % 8));
        og->w = (short)drawn.width;
        og->h = (short)drawn.rows;
        og->bx = (short)drawn.left;
        og->by = (short)drawn.top;
    }
    ween_outline_glyph_free(&drawn);
    return og;
}

#else

int ween_strike_init_outline(ween_strike *f, const unsigned char *ttf, size_t len, int ppem)
{
    (void)ttf;
    (void)len;
    (void)ppem;
    memset(f, 0, sizeof(*f));
    return 0;
}

#endif

static uint16_t glyph_index(const ween_strike *f, uint16_t cp)
{
    const unsigned char *ttf = f->ttf;
#ifdef WEEN_OUTLINE_FONTS
    if (f->outline)
        return (uint16_t)ween_outline_index(f->outline->face, cp);
#endif
    size_t c = f->cmap4;
    uint16_t seg_x2 = rd16(ttf, c + 6);
    size_t segc = seg_x2 / 2;
    size_t end_o = c + 14;
    size_t start_o = end_o + seg_x2 + 2;
    size_t delta_o = start_o + seg_x2;
    size_t range_o = delta_o + seg_x2;
    for (size_t s = 0; s < segc; s++) {
        uint16_t end = rd16(ttf, end_o + s * 2);
        if (cp <= end) {
            uint16_t start = rd16(ttf, start_o + s * 2);
            if (cp < start)
                return 0;
            uint16_t delta = rd16(ttf, delta_o + s * 2);
            uint16_t ro = rd16(ttf, range_o + s * 2);
            if (ro == 0)
                return (uint16_t)(cp + delta);
            uint16_t gi = rd16(ttf, range_o + s * 2 + ro + (size_t)(cp - start) * 2);
            return gi == 0 ? 0 : (uint16_t)(gi + delta);
        }
    }
    return 0;
}

typedef struct {
    int w, h, bx, by, adv;
    const unsigned char *bits; /* packed, row after row with no padding */
} ween_glyph;

/* Locate glyph g's small-metrics bitmap (EBLC index format 1 / EBDT format 2). */
static int glyph_bitmap(const ween_strike *f, uint16_t g, ween_glyph *out)
{
    const unsigned char *ttf = f->ttf;
#ifdef WEEN_OUTLINE_FONTS
    if (f->outline) {
        const outline_glyph *og = outline_made(f, g);
        if (!og->bits)
            return 0;
        out->w = og->w;
        out->h = og->h;
        out->bx = og->bx;
        out->by = og->by;
        out->adv = og->adv;
        out->bits = og->bits;
        return 1;
    }
#endif
    for (size_t k = 0; k < f->nidx; k++) {
        size_t e = f->isa + k * 8;
        uint16_t fg = rd16(ttf, e);
        uint16_t lg = rd16(ttf, e + 2);
        if (g < fg || g > lg)
            continue;
        size_t ist = f->isa + rd32(ttf, e + 4);
        uint32_t image_data_off = rd32(ttf, ist + 4);
        size_t offs = ist + 8;
        uint32_t o0 = rd32(ttf, offs + (size_t)(g - fg) * 4);
        uint32_t o1 = rd32(ttf, offs + (size_t)(g - fg + 1) * 4);
        if (o0 == o1)
            return 0; /* blank glyph (e.g. space) */
        size_t base = f->ebdt + image_data_off + o0;
        out->h = ttf[base];
        out->w = ttf[base + 1];
        out->bx = rdi8(ttf, base + 2);
        out->by = rdi8(ttf, base + 3);
        out->adv = ttf[base + 4];
        out->bits = ttf + base + 5;
        return 1;
    }
    return 0;
}

static int blank_advance(void)
{
    return 3; /* space and unknown glyphs */
}

/* Every measure and every glyph is by character, a UTF-16 code unit (the
 * fonts map the Basic Multilingual Plane only); the byte functions take
 * their bytes in code page 1252 and go through the same code. */

/* The advance of a glyph as drawn: the strike's own, or the font's turned
 * width when the strike is drawn turned and the font has one. */
static int drawn_advance(const ween_strike *f, uint16_t gi, int adv)
{
    if (f->turned && f->tdmx && gi < f->ntdmx)
        return f->ttf[f->tdmx + gi] + f->embolden;
    return adv + f->embolden;
}

int ween_strike_cp_advance(const ween_strike *f, uint16_t cp)
{
    ween_glyph g;
    uint16_t gi = glyph_index(f, cp);
#ifdef WEEN_OUTLINE_FONTS
    /* An outline strike knows the advance of every glyph, the space too. */
    if (f->outline)
        return outline_made(f, gi)->adv + f->embolden;
#endif
    if (!glyph_bitmap(f, gi, &g))
        return f->turned && f->tdmx && gi < f->ntdmx ? drawn_advance(f, gi, 0)
                                                    : blank_advance();
    return drawn_advance(f, gi, g.adv);
}

ween_strike ween_strike_turned(const ween_strike *f)
{
    ween_strike t = *f;
    t.turned = 1;
    return t;
}

int ween_strike_char_advance(const ween_strike *f, unsigned char c)
{
    return ween_strike_cp_advance(f, ween_ansi_char(c));
}

/* A character's advance in the font's own design units, before any rounding
 * to pixels. */
static uint32_t cp_units(const ween_strike *f, uint16_t cp)
{
    uint16_t g;
    if (!f->hmtx || !f->upem || !f->nhmtx)
        return 0;
    g = glyph_index(f, cp);
    if (g >= f->nhmtx)
        g = (uint16_t)(f->nhmtx - 1);
    return rd16(f->ttf, f->hmtx + 4u * g);
}

uint32_t ween_strike_char_units(const ween_strike *f, unsigned char c)
{
    return cp_units(f, ween_ansi_char(c));
}

/* The advance GDI would report for a character: the device width of the
 * size (hdmx) when the font has it, else the outline's, scaled to the
 * strike's ppem and rounded up. */
static int cp_extent(const ween_strike *f, uint16_t cp)
{
    uint32_t units;
    /* An outline strike draws with the widths GDI measures with. */
    if (f->bitmap_only || f->outline || !f->hmtx || !f->upem || !f->nhmtx)
        return ween_strike_cp_advance(f, cp);
    if (f->hdmx) {
        uint16_t g = glyph_index(f, cp);
        if (g < f->nhdmx)
            return f->ttf[f->hdmx + g];
    }
    units = cp_units(f, cp);
    return (int)((units * (uint32_t)f->ppem + f->upem - 1) / f->upem);
}

int ween_strike_char_extent(const ween_strike *f, unsigned char c)
{
    return cp_extent(f, ween_ansi_char(c));
}

int ween_strike_text_extent(const ween_strike *f, const char *s, int len)
{
    int w = 0;
    for (int i = 0; i < len; i++)
        w += cp_extent(f, ween_ansi_char((unsigned char)s[i]));
    return w;
}

int ween_strike_text_extent_w(const ween_strike *f, const uint16_t *s, int len)
{
    int w = 0;
    for (int i = 0; i < len; i++)
        w += cp_extent(f, s[i]);
    return w;
}

int ween_strike_text_width(const ween_strike *f, const char *s, int len)
{
    int w = 0;
    for (int i = 0; i < len; i++)
        w += ween_strike_char_advance(f, (unsigned char)s[i]);
    return w;
}

int ween_strike_text_width_w(const ween_strike *f, const uint16_t *s, int len)
{
    int w = 0;
    for (int i = 0; i < len; i++)
        w += ween_strike_cp_advance(f, s[i]);
    return w;
}

static int draw_char(const ween_strike *f, ween_surface *s, int pen_x,
                     int baseline, uint16_t cp, ween_color color,
                     int italic)
{
    ween_glyph g;
    uint16_t gi = glyph_index(f, cp);
    if (!glyph_bitmap(f, gi, &g))
        return ween_strike_cp_advance(f, cp);
    int top = baseline - g.by;
    int left = pen_x + g.bx;
    for (int row = 0; row < g.h; row++) {
        /* Synthetic italic: a row is pushed right by a quarter of its height
         * above the baseline, which is the slant GDI shears a face by when
         * the font has no italic cut of its own. */
        int lean = italic ? (baseline - (top + row) + 2) / 4 : 0;
        /* A raster font leans a pixel every two rows, from the bottom of
         * its cell (Small Fonts 6 in italic, in Excel 2000). */
        if (italic && f->raster)
            lean = (baseline - f->descent - 1 - (top + row)) / 2;
        for (int col = 0; col < g.w; col++) {
            size_t bi = (size_t)(row * g.w + col);
            if ((g.bits[bi / 8] >> (7 - bi % 8)) & 1) {
                ween_surface_pixel(s, left + col + lean, top + row, color);
                if (f->embolden) /* synthetic bold: 1px overstrike */
                    ween_surface_pixel(s, left + col + lean + 1, top + row,
                                       color);
            }
        }
    }
    return drawn_advance(f, gi, g.adv);
}

/* A line of text is drawn a pixel at a time, so a line that is nowhere near
 * what is being painted is worth refusing before the first glyph rather
 * than clipping sixty of them away one pixel at a time. The height is the
 * cell's; the width is not known without measuring, so only the row is
 * tested. */
static int off_clip(const ween_strike *f, const ween_surface *s, int x, int y)
{
    return y + f->cell_h + f->ascent <= s->clip_y || y >= s->clip_b ||
           x >= s->clip_r;
}

void ween_strike_draw_styled_w(const ween_strike *f, ween_surface *s, int x,
                               int y, const uint16_t *text, int len,
                               ween_color color, int italic, int underline)
{
    int baseline = y + f->ascent;
    int pen = x;
    if (off_clip(f, s, x, y))
        return;
    for (int i = 0; i < len; i++)
        pen += draw_char(f, s, pen, baseline, text[i], color, italic);
    /* The rule runs the width of the text, on the row below the baseline —
     * the same row a mnemonic's does. */
    if (underline && pen > x)
        ween_surface_hline(s, x, baseline + 1, pen - x, color);
}

void ween_strike_draw_styled(const ween_strike *f, ween_surface *s, int x,
                             int y, const char *text, int len,
                             ween_color color, int italic, int underline)
{
    int baseline = y + f->ascent;
    int pen = x;
    if (off_clip(f, s, x, y))
        return;
    for (int i = 0; i < len; i++)
        pen += draw_char(f, s, pen, baseline,
                         ween_ansi_char((unsigned char)text[i]), color, italic);
    if (underline && pen > x)
        ween_surface_hline(s, x, baseline + 1, pen - x, color);
}

void ween_strike_draw(const ween_strike *f, ween_surface *s, int x, int y,
                      const char *text, int len, ween_color color)
{
    ween_strike_draw_styled(f, s, x, y, text, len, color, 0, 0);
}

void ween_strike_draw_w(const ween_strike *f, ween_surface *s, int x, int y,
                        const uint16_t *text, int len, ween_color color)
{
    ween_strike_draw_styled_w(f, s, x, y, text, len, color, 0, 0);
}

int ween_strike_pen_w(const ween_strike *f, const uint16_t *text, int index)
{
    int pen = 0;
    for (int i = 0; i < index; i++)
        pen += ween_strike_cp_advance(f, text[i]);
    return pen;
}

/* Where the caret sits before character `index`.
 *
 * Text in an edit is laid out on the strike's own advances, the same as a
 * label or a list item. Wine spreads an edit's characters out to the width
 * GDI *reports* instead, which is wider — the letters come out unevenly
 * spaced, and inserting one character shifts the ones after it by a pixel or
 * two. Windows did not look like that, and neither do we. */
int ween_strike_pen(const ween_strike *f, const char *text, int index)
{
    int pen = 0;
    for (int i = 0; i < index; i++)
        pen += ween_strike_char_advance(f, (unsigned char)text[i]);
    return pen;
}
