/* The GDI32-shaped drawing API over the software engine.
 *
 * COLORREF is 0x00BBGGRR (as on Windows); the surface stores 0x00RRGGBB, so
 * every color crosses cr_to_px()/px_to_cr() at this boundary. System colors
 * are the authentic Wine Win2000 defaults, which is what makes DrawEdge and
 * friends come out pixel-identical to the classic look. */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "ween_internal.h"

static ween_color cr_to_px(COLORREF c)
{
    return WEEN_RGBX(GetRValue(c), GetGValue(c), GetBValue(c));
}

static COLORREF px_to_cr(ween_color p)
{
    return RGB((p >> 16) & 0xff, (p >> 8) & 0xff, p & 0xff);
}

ween_color ween_cr_to_px(COLORREF c)
{
    return cr_to_px(c);
}

/* ---- system colors (Wine Win2000 GetSysColor defaults) ------------------- */

static ween_color sys_color_px(int index)
{
    switch (index) {
    case COLOR_ACTIVECAPTION:
        return WEEN_CAP_LEFT;
    case COLOR_GRADIENTACTIVECAPTION:
        return WEEN_CAP_RIGHT;
    case COLOR_CAPTIONTEXT:
        return WEEN_CAP_TEXT;
    case COLOR_INACTIVECAPTION:
        return WEEN_CAP_INACT_LEFT;
    case COLOR_GRADIENTINACTIVECAPTION:
        return WEEN_CAP_INACT_RIGHT;
    case COLOR_INACTIVECAPTIONTEXT:
        return WEEN_CAP_INACT_TEXT;
    case COLOR_WINDOW:
        return WEEN_WINDOWBG;
    case COLOR_WINDOWTEXT:
    case COLOR_BTNTEXT:
    case COLOR_MENUTEXT:
    case COLOR_INFOTEXT:
        return WEEN_BLACK;
    case COLOR_INFOBK: /* the pale yellow a tip is painted on */
        return WEEN_RGBX(255, 255, 225);
    case COLOR_BTNFACE:
    case COLOR_3DLIGHT:
    case COLOR_MENU:
        return WEEN_FACE;
    case COLOR_BTNSHADOW:
    case COLOR_GRAYTEXT:
    case COLOR_APPWORKSPACE: /* the grey behind a document window */
        return WEEN_SHADOW;
    case COLOR_WINDOWFRAME:
        return WEEN_BLACK;
    case COLOR_HIGHLIGHT:
        return WEEN_CAP_LEFT; /* the Win2k selection navy is the caption navy */
    case COLOR_HIGHLIGHTTEXT:
        return WEEN_WHITE;
    case COLOR_BTNHIGHLIGHT:
        return WEEN_WHITE;
    case COLOR_3DDKSHADOW:
        return WEEN_DKSHADOW;
    default:
        return WEEN_BLACK;
    }
}

DWORD GetSysColor(int index)
{
    return px_to_cr(sys_color_px(index));
}

/* ---- GDI objects ----------------------------------------------------------- */

HBRUSH GetSysColorBrush(int index)
{
    /* One static brush per system color index, as on Windows. */
    static ween_gdiobj brushes[32];
    if (index < 0 || index >= 32)
        return NULL;
    brushes[index].kind = WEEN_OBJ_BRUSH;
    brushes[index].color = sys_color_px(index);
    brushes[index].is_static = 1;
    return &brushes[index];
}

HBRUSH CreateSolidBrush(COLORREF color)
{
    ween_gdiobj *b = calloc(1, sizeof(*b));
    if (!b)
        return NULL;
    b->kind = WEEN_OBJ_BRUSH;
    b->color = cr_to_px(color);
    return b;
}

/* A brush that tiles a bitmap's top-left eight by eight pixels, as Windows
 * 95 and later do with a bigger one. The bitmap can be deleted after. */
HBRUSH CreatePatternBrush(HBITMAP bmp)
{
    if (!bmp || bmp->kind != WEEN_OBJ_BITMAP || bmp->bitmap.w <= 0 ||
        bmp->bitmap.h <= 0)
        return NULL;
    ween_gdiobj *b = calloc(1, sizeof(*b));
    if (!b)
        return NULL;
    b->kind = WEEN_OBJ_BRUSH;
    b->is_pattern = 1;
    b->is_mono = bmp->is_mono;
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++)
            b->pattern[y * 8 + x] =
                bmp->bitmap.px[(size_t)(y % bmp->bitmap.h) * bmp->bitmap.w +
                               x % bmp->bitmap.w];
    b->color = b->pattern[0];
    if (bmp->bitmap.w != 8 || bmp->bitmap.h != 8) {
        size_t n = (size_t)bmp->bitmap.w * bmp->bitmap.h;
        b->tile = malloc(n * sizeof(*b->tile));
        if (!b->tile) {
            free(b);
            return NULL;
        }
        memcpy(b->tile, bmp->bitmap.px, n * sizeof(*b->tile));
        b->tile_w = bmp->bitmap.w;
        b->tile_h = bmp->bitmap.h;
    }
    return b;
}

/* How far into a tile of `n` a pixel `d` from its origin falls, the
 * origin being anywhere. */
static int tile_at(int d, int n)
{
    int r = d % n;
    return r < 0 ? r + n : r;
}

/* Where a pattern starts, in the window: the pixel that takes the top-left
 * of the pattern. */
BOOL SetBrushOrgEx(HDC dc, int x, int y, POINT *prev)
{
    if (!dc)
        return FALSE;
    if (prev) {
        prev->x = dc->brush_org_x;
        prev->y = dc->brush_org_y;
    }
    dc->brush_org_x = x;
    dc->brush_org_y = y;
    return TRUE;
}

void ween_brush_fill(const struct ween_dc *dc, int x, int y, int w, int h,
                     const ween_gdiobj *brush)
{
    if (!brush->is_pattern) {
        ween_surface_fill(dc->s, x, y, w, h, brush->color);
        return;
    }
    if (ween_surface_clipped_out(dc->s, x, y, w, h))
        return;
    ween_color fg = cr_to_px(dc->text_color), bg = cr_to_px(dc->bk_color);
    int ax = dc->org_x + dc->brush_org_x, ay = dc->org_y + dc->brush_org_y;
    for (int py = y; py < y + h; py++)
        for (int px = x; px < x + w; px++) {
            ween_color c =
                brush->tile
                    ? brush->tile[(size_t)tile_at(py - ay, brush->tile_h) *
                                      brush->tile_w +
                                  tile_at(px - ax, brush->tile_w)]
                    : brush->pattern[((py - ay) & 7) * 8 + ((px - ax) & 7)];
            if (brush->is_mono)
                c = c == WEEN_WHITE ? bg : fg;
            ween_surface_pixel(dc->s, px, py, c);
        }
}

/* Font realisation: the engine carries the strikes each face was shipped with
 * — Tahoma, its bold cut, MS Sans Serif and Marlett — and a request picks the
 * face by name and the nearest size it carries, with the weight choosing the
 * bold cut (GDI's threshold: above FW_MEDIUM is bold). Slant and underline
 * are not in any strike, so they are put on when the text is drawn. */
HFONT CreateFontA(int height, int width, int escapement, int orientation,
                  int weight, DWORD italic, DWORD underline, DWORD strike_out,
                  DWORD charset, DWORD out_precision, DWORD clip_precision,
                  DWORD quality, DWORD pitch_and_family, LPCSTR face_name)
{
    (void)width;
    (void)orientation;
    (void)strike_out;
    (void)charset;
    (void)out_precision;
    (void)clip_precision;
    (void)quality;
    (void)pitch_and_family;
    ween_gdiobj *f = calloc(1, sizeof(*f));
    if (!f)
        return NULL;
    f->kind = WEEN_OBJ_FONT;
    /* The face and the size are asked for by name and by height. The rule
     * is put on when the text is drawn; so is the slant, unless the face
     * has an italic file of its own. */
    int slanted = 0;
    f->font = ween_font_create_styled(face_name, height, weight, italic != 0, &slanted);
    f->font_italic = italic != 0;
    f->font_shear = italic != 0 && !slanted;
    f->font_underline = underline != 0;
    f->font_escapement = ((escapement % 3600) + 3600) % 3600;
    f->font_weight = weight ? weight : FW_NORMAL;
    return f;
}

/* The same font, described in a structure rather than in fourteen arguments.
 * Windows implements one as the other, and so does this. */
HFONT CreateFontIndirectA(const LOGFONTA *lf)
{
    if (!lf)
        return NULL;
    return CreateFontA(lf->lfHeight, lf->lfWidth, lf->lfEscapement,
                       lf->lfOrientation, lf->lfWeight, lf->lfItalic,
                       lf->lfUnderline, lf->lfStrikeOut, lf->lfCharSet,
                       lf->lfOutPrecision, lf->lfClipPrecision, lf->lfQuality,
                       lf->lfPitchAndFamily, lf->lfFaceName);
}

/* What the font selected into this DC comes out as. The strike carries the
 * ascent and the descent it was cut with -- the descent negative, as the font
 * writes it -- and everything a program lays text out with is worked from
 * those and from the widths of the characters themselves. */
/* A strike's metrics, which both `GetTextMetricsA` and `EnumFontFamiliesA`
 * need and which used to be written out only inside the first. **An
 * enumeration that reports every face with the same metrics is a list nobody
 * can choose from**, so the two must not drift: one function, two callers. */
static void metrics_of(const ween_strike *f, int weight, int italic,
                       int underline, TEXTMETRICA *tm)
{
    int wide = 0, sum = 0, n = 0;
    memset(tm, 0, sizeof *tm);
    if (!f)
        return;
    for (int c = 32; c < 127; c++) {
        int w = ween_strike_char_advance(f, (unsigned char)c);
        sum += w;
        n++;
        if (w > wide)
            wide = w;
    }
    tm->tmAscent = f->ascent;
    tm->tmDescent = -f->descent; /* the strike keeps it negative */
    tm->tmHeight = tm->tmAscent + tm->tmDescent;
    /* What the height of the cell has over the height asked for. */
    tm->tmInternalLeading = tm->tmHeight > f->ppem ? tm->tmHeight - f->ppem : 0;
    tm->tmOverhang = f->overhang;
    tm->tmAveCharWidth = n ? (sum + n / 2) / n : 0;
    tm->tmMaxCharWidth = wide;
    tm->tmWeight = weight ? weight : FW_NORMAL;
    tm->tmItalic = (BYTE)italic;
    tm->tmUnderlined = (BYTE)underline;
    tm->tmFirstChar = 32;
    tm->tmLastChar = 255;
    tm->tmDefaultChar = '?';
    tm->tmBreakChar = ' ';
    tm->tmCharSet = ANSI_CHARSET;
    tm->tmDigitizedAspectX = (LONG)ween_render_dpi();
    tm->tmDigitizedAspectY = (LONG)ween_render_dpi();
}

BOOL GetTextMetricsA(HDC dc, TEXTMETRICA *tm)
{
    const ween_strike *f;
    if (!dc || !tm)
        return FALSE;
    f = dc->font ? dc->font : ween_gui_font();
    if (!f) {
        memset(tm, 0, sizeof *tm);
        return FALSE;
    }
    metrics_of(f, dc->font_obj ? dc->font_obj->font_weight : 0,
               dc->font_obj ? dc->font_obj->font_italic : 0,
               dc->font_obj ? dc->font_obj->font_underline : 0, tm);
    return TRUE;
}

/* Every face the library has, one call to `proc` each. **Two of them**, and
 * that is the honest number: `ween_font_create` resolves any other name to
 * Tahoma without saying so, so a longer list would be names with the same
 * strike behind each. Returning zero from the callback stops it, as win32's
 * does.
 *
 * `family` names one face to enumerate, or is NULL for all of them. The DC
 * is unused: this library has one device and its faces do not depend on it. */
int EnumFontFamiliesA(HDC dc, LPCSTR family, FONTENUMPROCA proc, LPARAM param)
{
    int n = ween_font_family_count();
    (void)dc;
    if (!proc)
        return 0;
    for (int i = 0; i < n; i++) {
        const char *name = ween_font_family(i);
        const ween_strike *f;
        ENUMLOGFONTA elf;
        TEXTMETRICA tm;
        if (!name || (family && *family && strcmp(family, name) != 0))
            continue;
        f = ween_font_create(name, 0, FW_NORMAL);
        memset(&elf, 0, sizeof elf);
        metrics_of(f, FW_NORMAL, 0, 0, &tm);
        elf.elfLogFont.lfHeight = tm.tmHeight;
        elf.elfLogFont.lfWeight = FW_NORMAL;
        elf.elfLogFont.lfCharSet = (BYTE)ANSI_CHARSET;
        strncpy(elf.elfLogFont.lfFaceName, name, LF_FACESIZE - 1);
        strncpy((char *)elf.elfFullName, name, LF_FULLFACESIZE - 1);
        if (!proc(&elf.elfLogFont, &tm, RASTER_FONTTYPE, param))
            return 0;
    }
    return 1;
}

/* What the device is like. The screen is the desktop, and its dots per inch
 * are the ones the library scales everything else by -- so a program working
 * a point size into a height with LOGPIXELSY lands on the size the library
 * would have chosen anyway. */
int GetDeviceCaps(HDC dc, int index)
{
    (void)dc;
    switch (index) {
    case LOGPIXELSX:
    case LOGPIXELSY:
        return ween_render_dpi();
    case HORZRES:
        return GetSystemMetrics(SM_CXSCREEN);
    case VERTRES:
        return GetSystemMetrics(SM_CYSCREEN);
    case BITSPIXEL:
        return 32;
    case PLANES:
        return 1;
    case TECHNOLOGY:
        return 1; /* DT_RASDISPLAY */
    case HORZSIZE: /* the screen in millimetres, from its dots */
        return MulDiv(GetSystemMetrics(SM_CXSCREEN), 254, ween_render_dpi() * 10);
    case VERTSIZE:
        return MulDiv(GetSystemMetrics(SM_CYSCREEN), 254, ween_render_dpi() * 10);
    default:
        return 0;
    }
}

BOOL DeleteObject(HGDIOBJ obj)
{
    if (!obj)
        return FALSE;
    if (obj->is_static)
        return TRUE;
    if (obj->kind == WEEN_OBJ_BITMAP)
        ween_surface_free(&obj->bitmap);
    free(obj->tile);
    free(obj);
    return TRUE;
}

HGDIOBJ GetStockObject(int what)
{
    /* is_static is what keeps DeleteObject from freeing these. */
    static ween_gdiobj gui_font = { .kind = WEEN_OBJ_FONT, .color = 0, .is_static = 1 };
    static ween_gdiobj white = { .kind = WEEN_OBJ_BRUSH, .color = 0x00ffffff, .is_static = 1 };
    static ween_gdiobj black = { .kind = WEEN_OBJ_BRUSH, .color = 0x00000000, .is_static = 1 };
    static ween_gdiobj gray = { .kind = WEEN_OBJ_BRUSH, .color = 0x00808080, .is_static = 1 };
    static ween_gdiobj ltgray = { .kind = WEEN_OBJ_BRUSH, .color = 0x00c0c0c0, .is_static = 1 };
    static ween_gdiobj dkgray = { .kind = WEEN_OBJ_BRUSH, .color = 0x00404040, .is_static = 1 };
    static ween_gdiobj hollow = { .kind = WEEN_OBJ_BRUSH, .color = 0,
                                  .is_null = 1, .is_static = 1 };
    static ween_gdiobj white_pen = { .kind = WEEN_OBJ_PEN, .color = 0x00ffffff,
                                     .pen_style = PS_SOLID, .pen_width = 1,
                                     .is_static = 1 };
    static ween_gdiobj black_pen = { .kind = WEEN_OBJ_PEN, .color = 0,
                                     .pen_style = PS_SOLID, .pen_width = 1,
                                     .is_static = 1 };
    static ween_gdiobj null_pen = { .kind = WEEN_OBJ_PEN, .color = 0,
                                    .pen_style = PS_NULL, .pen_width = 1,
                                    .is_null = 1, .is_static = 1 };
    switch (what) {
    case DEFAULT_GUI_FONT:
    case SYSTEM_FONT:
        gui_font.font = ween_gui_font();
        return &gui_font;
    case WHITE_BRUSH:
        return &white;
    case BLACK_BRUSH:
        return &black;
    case GRAY_BRUSH:
        return &gray;
    case LTGRAY_BRUSH:
        return &ltgray;
    case DKGRAY_BRUSH:
        return &dkgray;
    case NULL_BRUSH:
        return &hollow;
    case WHITE_PEN:
        return &white_pen;
    case BLACK_PEN:
        return &black_pen;
    case NULL_PEN:
        return &null_pen;
    default:
        return NULL;
    }
}

/* The font a DC starts with, as a selectable object: a paint DC comes with
 * the window's font already in it, and restoring a "previous" object has to
 * put that back rather than the stock one. */
void ween_dc_set_font(struct ween_dc *dc, const ween_strike *font)
{
    dc->initial_font.kind = WEEN_OBJ_FONT;
    dc->initial_font.font = font;
    dc->initial_font.is_static = 1;
    dc->font_obj = &dc->initial_font;
    dc->font = font;
}

/* Returns what was selected before, which is the whole point of the call: the
 * usual idiom is old = SelectObject(dc, f); ...; SelectObject(dc, old), and
 * handing back the stock font instead quietly dropped a bold selection on the
 * way out. A fresh DC holds the stock objects, as GDI's does. */
HGDIOBJ SelectObject(HDC dc, HGDIOBJ obj)
{
    if (!dc || !obj)
        return NULL;
    if (obj->kind == WEEN_OBJ_FONT) {
        HGDIOBJ prev = dc->font_obj ? dc->font_obj
                                    : GetStockObject(DEFAULT_GUI_FONT);
        dc->font_obj = obj;
        dc->font = obj->font;
        return prev;
    }
    if (obj->kind == WEEN_OBJ_BRUSH) {
        /* FillRect and the rest take a brush explicitly; the shapes in draw.c
         * fill with the selected one, as GDI's do. */
        HGDIOBJ prev = dc->brush_obj ? dc->brush_obj
                                     : GetStockObject(WHITE_BRUSH);
        dc->brush_obj = obj;
        return prev;
    }
    if (obj->kind == WEEN_OBJ_PEN) {
        HGDIOBJ prev = dc->pen_obj ? dc->pen_obj : GetStockObject(BLACK_PEN);
        dc->pen_obj = obj;
        return prev;
    }
    if (obj->kind == WEEN_OBJ_BITMAP)
        return ween_select_bitmap(dc, obj);
    return NULL;
}

/* ---- drawing ----------------------------------------------------------------- */

/* Clamp a window-relative rect to the DC's clip and convert it to surface
 * coordinates. Returns 0 for an empty result. */
static int dc_rect(HDC dc, const RECT *r, int *x, int *y, int *w, int *h)
{
    /* on the surface first, since that is where the clip is measured: a view
     * that has moved its origin draws in coordinates of its own, and clamping
     * those against the window's size would pull what is off the left edge
     * back into view instead of cutting it off */
    RECT box;
    LONG left = dc->org_x + dc->vp_x + r->left;
    LONG top = dc->org_y + dc->vp_y + r->top;
    LONG right = dc->org_x + dc->vp_x + r->right;
    LONG bottom = dc->org_y + dc->vp_y + r->bottom;
    ween_dc_clip_box(dc, &box);
    if (left < box.left)
        left = box.left;
    if (top < box.top)
        top = box.top;
    if (right > box.right)
        right = box.right;
    if (bottom > box.bottom)
        bottom = box.bottom;
    if (right <= left || bottom <= top)
        return 0;
    *x = left;
    *y = top;
    *w = right - left;
    *h = bottom - top;
    return 1;
}

BOOL FillRect(HDC dc, const RECT *rect, HBRUSH brush)
{
    int x, y, w, h;
    if (!dc || !rect || !brush || !dc_rect(dc, rect, &x, &y, &w, &h))
        return FALSE;
    ween_brush_fill(dc, x, y, w, h, brush);
    return TRUE;
}

int FrameRect(HDC dc, const RECT *rect, HBRUSH brush)
{
    if (!dc || !rect || !brush)
        return 0;
    /* a 1-logical-unit border drawn with the brush, as on Windows */
    RECT r;
    r = *rect;
    r.bottom = r.top + 1;
    FillRect(dc, &r, brush); /* top */
    r = *rect;
    r.top = r.bottom - 1;
    FillRect(dc, &r, brush); /* bottom */
    r = *rect;
    r.right = r.left + 1;
    FillRect(dc, &r, brush); /* left */
    r = *rect;
    r.left = r.right - 1;
    FillRect(dc, &r, brush); /* right */
    return 1;
}

/* Where the caller's origin sits in the window. A scrolling view sets it
 * once and then draws in the coordinates of the thing it is showing, which
 * is what keeps the arithmetic out of every call. */
BOOL SetViewportOrgEx(HDC dc, int x, int y, POINT *prev)
{
    if (!dc)
        return FALSE;
    if (prev) {
        prev->x = dc->vp_x;
        prev->y = dc->vp_y;
    }
    dc->vp_x = x;
    dc->vp_y = y;
    return TRUE;
}

BOOL GetViewportOrgEx(HDC dc, POINT *pt)
{
    if (!dc || !pt)
        return FALSE;
    pt->x = dc->vp_x;
    pt->y = dc->vp_y;
    return TRUE;
}

BOOL DrawEdge(HDC dc, LPRECT rect, UINT edge, UINT flags)
{
    int x, y, w, h;
    RECT inner, saved;
    if (!dc || !rect)
        return FALSE;
    /* At the rectangle asked for, cut by the clip, as Windows draws it --
     * not at the rectangle shrunk to fit. A button whose edge starts a row
     * above the window shows its inner white line on the first row; shrunk,
     * it showed its outer one there and the rest a row too low. */
    x = dc->org_x + dc->vp_x + rect->left;
    y = dc->org_y + dc->vp_y + rect->top;
    w = rect->right - rect->left;
    h = rect->bottom - rect->top;
    if (w <= 0 || h <= 0)
        return FALSE;
    ween_dc_clip_push(dc, &saved);
    int drawn = ween_classic_edge(dc->s, x, y, w, h, edge, flags, &inner);
    ween_dc_clip_pop(dc, &saved);
    if (!drawn && !(flags & BF_ADJUST))
        return FALSE;
    if (flags & BF_ADJUST) {
        /* hand back the interior, in the caller's coordinates */
        rect->left = inner.left - dc->org_x;
        rect->top = inner.top - dc->org_y;
        rect->right = inner.right - dc->org_x;
        rect->bottom = inner.bottom - dc->org_y;
    }
    return TRUE;
}

BOOL DrawFrameControl(HDC dc, LPRECT rect, UINT type, UINT state)
{
    int x, y, w, h;
    if (!dc || !rect || !dc_rect(dc, rect, &x, &y, &w, &h))
        return FALSE;

    if (type == DFC_BUTTON) {
        switch (state & 0x1f) {
        case DFCS_BUTTONCHECK:
        case DFCS_BUTTON3STATE:
            ween_classic_check(dc->s, x, y, w, h, state);
            return TRUE;
        case DFCS_BUTTONRADIO:
        case DFCS_BUTTONRADIOIMAGE:
        case DFCS_BUTTONRADIOMASK:
            ween_classic_radio(dc->s, x, y, w, h, state);
            return TRUE;
        case DFCS_BUTTONPUSH:
            ween_classic_edge(dc->s, x, y, w, h,
                              (state & DFCS_PUSHED) ? EDGE_SUNKEN : EDGE_RAISED,
                              BF_RECT | BF_SOFT | BF_MIDDLE, NULL);
            return TRUE;
        default:
            return FALSE;
        }
    }
    if (type != DFC_CAPTION)
        return FALSE;

    int pushed = (state & DFCS_PUSHED) != 0;
    int code;
    switch (state & 0x000f) {
    case DFCS_CAPTIONCLOSE:
        code = 0x72;
        break;
    case DFCS_CAPTIONMIN:
        code = 0x30;
        break;
    case DFCS_CAPTIONMAX:
        code = 0x31;
        break;
    case DFCS_CAPTIONRESTORE:
        code = 0x32;
        break;
    case DFCS_CAPTIONHELP:
        code = 0x73;
        break;
    default:
        return FALSE;
    }

    /* The face and its bevel on the full rect, then the glyph. */
    /* A soft edge: white on the outside of the top and left, shadow inside
     * the bottom and right with dark shadow outside them. Without it the
     * white lands a pixel in and the button reads as smaller than it is. */
    ween_classic_edge(dc->s, x, y, w, h, pushed ? EDGE_SUNKEN : EDGE_RAISED,
                      BF_RECT | BF_SOFT | BF_MIDDLE, NULL);
    /* The four a caption wears are drawn as they are on the machine rather
     * than through Marlett: the font's outlines at this size do not land on
     * the same pixels, and each of the three sits in its own place in the
     * button — the minimise bar low, the boxes up, the cross between. */
    {
        static const unsigned short mini[] = { 0x3f, 0x3f };
        static const unsigned short maxi[] = { 0x1ff, 0x1ff, 0x101, 0x101,
                                               0x101, 0x101, 0x101, 0x101,
                                               0x1ff };
        static const unsigned short cross[] = { 0xc3, 0x66, 0x3c, 0x18,
                                                0x3c, 0x66, 0xc3 };
        /* The cross a tool window's smaller box wears: five by five, a
         * single pixel thick, two in and two down. Measured on one. */
        static const unsigned short small_cross[] = { 0x11, 0x0a, 0x04, 0x0a,
                                                      0x11 };
        /* Two windows, the front one six by six with a thick top, the
         * back one two right and three up: read off Excel's maximised
         * caption on the reference machine. */
        static const unsigned short restore[] = { 0xfc, 0xfc, 0x84, 0xbf, 0xbf,
                                                  0xe1, 0x21, 0x21, 0x3f };
        /* The question mark a property sheet wears, read off the machine's:
         * six wide and nine tall, five in and two down in the button. */
        static const unsigned short help[] = { 0x1e, 0x33, 0x33, 0x18, 0x0c,
                                               0x0c, 0x00, 0x0c, 0x0c };
        const unsigned short *art = NULL;
        int aw = 0, ah = 0, ax = 0, ay = 0;
        switch (state & 0x000f) {
        case DFCS_CAPTIONMIN:
            art = mini; aw = 6; ah = 2; ax = 4; ay = 9;
            break;
        case DFCS_CAPTIONMAX:
            art = maxi; aw = 9; ah = 9; ax = 3; ay = 2;
            break;
        case DFCS_CAPTIONCLOSE:
            if (w < 16) {
                art = small_cross; aw = 5; ah = 5; ax = 2; ay = 2;
            } else {
                art = cross; aw = 8; ah = 7; ax = 4; ay = 3;
            }
            break;
        case DFCS_CAPTIONRESTORE:
            art = restore; aw = 8; ah = 9; ax = 3; ay = 2;
            break;
        case DFCS_CAPTIONHELP:
            art = help; aw = 6; ah = 9; ax = 5; ay = 2;
            break;
        default:
            break;
        }
        if (art) {
            for (int r = 0; r < ah; r++)
                for (int i = 0; i < aw; i++)
                    if (art[r] & (1u << i))
                        ween_surface_pixel(dc->s, x + ax + i + pushed,
                                           y + ay + r + pushed, WEEN_BLACK);
        } else {
            const ween_marlett *m = ween_caption_font();
            if (m) {
                int size = (w < h ? w : h) - 2;
                ween_marlett_draw(m, dc->s, code, x + (w - size) / 2,
                                  y + (h - size) / 2, size, WEEN_BLACK);
            }
        }
    }
    return TRUE;
}

/* ---- text --------------------------------------------------------------------- */

static const ween_strike *dc_font(HDC dc)
{
    return dc->font ? dc->font : ween_gui_font();
}

/* Text arrives in UTF-16 through the W functions, which do the work; the A
 * functions read their bytes in the ANSI code page (1252) and call them. */

/* `len` bytes of ANSI text as UTF-16, in `buf` when it is big enough, else
 * in memory the caller frees (`*owned`). */
static WCHAR *ansi_to_wide(const char *text, int len, WCHAR *buf, int cap,
                           WCHAR **owned)
{
    WCHAR *out = buf;
    *owned = NULL;
    if (len > cap) {
        out = malloc(sizeof(WCHAR) * (size_t)len);
        if (!out)
            return NULL;
        *owned = out;
    }
    for (int i = 0; i < len; i++)
        out[i] = ween_ansi_char((unsigned char)text[i]);
    return out;
}

static int wide_len(const WCHAR *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

/* Text whose baseline is turned by a quarter or a half: drawn level on a
 * scratch surface, then each inked pixel is put down turned about the
 * reference point, as GDI turns the cell. At 2700 (a quarter clockwise) the
 * text reads downwards and its cell lies left of x; at 900 it reads upwards
 * and its cell lies right of x. A half turn keeps the level widths. */
static BOOL text_out_turned(HDC dc, const ween_strike *level, int x, int y,
                            LPCWSTR text, int len, int angle)
{
    const ween_color none = 0x01000000; /* not a colour: no ink */
    /* Laid out with the widths Windows gives the font turned, when the font
     * has them: the glyphs are the level ones, the pen moves further. */
    ween_strike turned = angle == 1800 ? *level : ween_strike_turned(level);
    const ween_strike *f = &turned;
    int w = ween_strike_text_width_w(f, text, len);
    int h = f->cell_h ? f->cell_h : f->ascent - f->descent;
    ween_surface s = { 0 };
    if (w <= 0 || h <= 0)
        return TRUE;
    /* An italic slant reaches past the advance of the last letter. */
    w += h;
    if (!ween_surface_init(&s, w, h + 2))
        return FALSE;
    ween_surface_clear(&s, none);
    ween_strike_draw_styled_w(f, &s, 0, 0, text, len,
                              cr_to_px(dc->text_color),
                              dc->font_obj->font_shear,
                              dc->font_obj->font_underline);
    int ox = dc->org_x + dc->vp_x + x, oy = dc->org_y + dc->vp_y + y;
    for (int v = 0; v < s.h; v++)
        for (int u = 0; u < s.w; u++) {
            ween_color c = s.px[v * s.w + u];
            if (c == none)
                continue;
            if (angle == 2700)
                ween_surface_pixel(dc->s, ox - v - 1, oy + u, c);
            else if (angle == 900)
                ween_surface_pixel(dc->s, ox + v, oy - u - 1, c);
            else
                ween_surface_pixel(dc->s, ox - u - 1, oy - v - 1, c);
        }
    ween_surface_free(&s);
    return TRUE;
}

/* Text at any other angle: drawn level on a scratch surface, then each
 * pixel of the device near the turned text takes the level pixel its
 * centre falls on, turned back about the reference point (the top left of
 * the text cell, which GDI turns with the text). Sampling from the device
 * side leaves no holes. Windows turns the outlines of TrueType glyphs; the
 * fonts here are bitmaps, so the letters are the level ones turned, close
 * to Windows but not pixel for pixel. */
static BOOL text_out_angled(HDC dc, const ween_strike *f, int x, int y,
                            LPCWSTR text, int len, int angle)
{
    const ween_color none = 0x01000000; /* not a colour: no ink */
    int w = ween_strike_text_width_w(f, text, len);
    int h = f->cell_h ? f->cell_h : f->ascent - f->descent;
    ween_surface s = { 0 };
    if (w <= 0 || h <= 0)
        return TRUE;
    w += h; /* an italic slant reaches past the last advance */
    if (!ween_surface_init(&s, w, h + 2))
        return FALSE;
    ween_surface_clear(&s, none);
    ween_strike_draw_styled_w(f, &s, 0, 0, text, len,
                              cr_to_px(dc->text_color),
                              dc->font_obj->font_shear,
                              dc->font_obj->font_underline);
    double a = angle * 3.14159265358979323846 / 1800.0;
    double c = cos(a), sn = sin(a);
    int ox = dc->org_x + dc->vp_x + x, oy = dc->org_y + dc->vp_y + y;
    /* The device box of the four corners of the level surface. */
    double xs[4], ys[4];
    int corners[4][2] = { { 0, 0 }, { s.w, 0 }, { 0, s.h }, { s.w, s.h } };
    int x0 = ox, x1 = ox, y0 = oy, y1 = oy;
    for (int i = 0; i < 4; i++) {
        xs[i] = ox + corners[i][0] * c + corners[i][1] * sn;
        ys[i] = oy - corners[i][0] * sn + corners[i][1] * c;
        if ((int)floor(xs[i]) < x0)
            x0 = (int)floor(xs[i]);
        if ((int)ceil(xs[i]) > x1)
            x1 = (int)ceil(xs[i]);
        if ((int)floor(ys[i]) < y0)
            y0 = (int)floor(ys[i]);
        if ((int)ceil(ys[i]) > y1)
            y1 = (int)ceil(ys[i]);
    }
    for (int py = y0; py <= y1; py++)
        for (int px = x0; px <= x1; px++) {
            double dx = px + 0.5 - ox, dy = py + 0.5 - oy;
            double u = dx * c - dy * sn, v = dx * sn + dy * c;
            int iu = (int)floor(u), iv = (int)floor(v);
            if (iu < 0 || iv < 0 || iu >= s.w || iv >= s.h)
                continue;
            ween_color col = s.px[iv * s.w + iu];
            if (col != none)
                ween_surface_pixel(dc->s, px, py, col);
        }
    ween_surface_free(&s);
    return TRUE;
}

BOOL TextOutW(HDC dc, int x, int y, LPCWSTR text, int len)
{
    const ween_strike *f = dc_font(dc);
    if (!dc || !text || !f)
        return FALSE;
    if (len < 0)
        len = wide_len(text);
    if (dc->font_obj && (dc->font_obj->font_escapement == 900 ||
                         dc->font_obj->font_escapement == 1800 ||
                         dc->font_obj->font_escapement == 2700))
        return text_out_turned(dc, f, x, y, text, len,
                               dc->font_obj->font_escapement);
    if (dc->font_obj && dc->font_obj->font_escapement != 0)
        return text_out_angled(dc, f, x, y, text, len,
                               dc->font_obj->font_escapement);
    ween_strike_draw_styled_w(f, dc->s, dc->org_x + dc->vp_x + x,
                              dc->org_y + dc->vp_y + y, text, len,
                              cr_to_px(dc->text_color),
                              dc->font_obj ? dc->font_obj->font_shear : 0,
                              dc->font_obj ? dc->font_obj->font_underline : 0);
    return TRUE;
}

BOOL TextOutA(HDC dc, int x, int y, LPCSTR text, int len)
{
    WCHAR buf[256], *owned, *w;
    BOOL ok;
    if (!text)
        return FALSE;
    if (len < 0)
        len = (int)strlen(text);
    w = ansi_to_wide(text, len, buf, 256, &owned);
    if (!w)
        return FALSE;
    ok = TextOutW(dc, x, y, w, len);
    free(owned);
    return ok;
}

BOOL GetTextExtentPoint32W(HDC dc, LPCWSTR text, int len, SIZE *size)
{
    const ween_strike *f = dc_font(dc);
    if (!dc || !text || !size || !f)
        return FALSE;
    if (len < 0)
        len = wide_len(text);
    /* A font turned a quarter is measured with its turned widths, as
     * Windows measures it. */
    if (dc->font_obj && (dc->font_obj->font_escapement == 900 ||
                         dc->font_obj->font_escapement == 2700)) {
        ween_strike turned = ween_strike_turned(f);
        size->cx = ween_strike_text_width_w(&turned, text, len);
    } else {
        size->cx = ween_strike_text_width_w(f, text, len);
    }
    /* The second strike of the last character of a raster font in bold. */
    if (len > 0)
        size->cx += f->overhang;
    size->cy = f->cell_h ? f->cell_h : f->ascent - f->descent;
    return TRUE;
}

BOOL GetTextExtentPoint32A(HDC dc, LPCSTR text, int len, SIZE *size)
{
    WCHAR buf[256], *owned, *w;
    BOOL ok;
    if (!text)
        return FALSE;
    if (len < 0)
        len = (int)strlen(text);
    w = ansi_to_wide(text, len, buf, 256, &owned);
    if (!w)
        return FALSE;
    ok = GetTextExtentPoint32W(dc, w, len, size);
    free(owned);
    return ok;
}

/* Text in a rectangle: filled first with the background colour when
 * ETO_OPAQUE says so, and cut to it when ETO_CLIPPED does. `dx`, when given,
 * is where each character's successor starts, one distance a character. */
BOOL ExtTextOutW(HDC dc, int x, int y, UINT options, const RECT *rect,
                 LPCWSTR text, UINT len, const INT *dx)
{
    const ween_strike *f = dc_font(dc);
    RECT saved;
    if (!dc || !f)
        return FALSE;
    if (rect && (options & ETO_OPAQUE)) {
        HBRUSH b = CreateSolidBrush(dc->bk_color);
        FillRect(dc, rect, b);
        DeleteObject(b);
    }
    if (!text || !len)
        return TRUE;
    ween_surface_get_clip(dc->s, &saved);
    if (rect && (options & ETO_CLIPPED)) {
        int l = dc->org_x + dc->vp_x + rect->left;
        int t = dc->org_y + dc->vp_y + rect->top;
        int r = dc->org_x + dc->vp_x + rect->right;
        int b = dc->org_y + dc->vp_y + rect->bottom;
        if (l < saved.left)
            l = saved.left;
        if (t < saved.top)
            t = saved.top;
        if (r > saved.right)
            r = saved.right;
        if (b > saved.bottom)
            b = saved.bottom;
        if (r < l)
            r = l;
        if (b < t)
            b = t;
        ween_surface_clip(dc->s, l, t, r - l, b - t);
    }
    if (dx) {
        int pen = x;
        for (UINT i = 0; i < len; i++) {
            TextOutW(dc, pen, y, text + i, 1);
            pen += dx[i];
        }
    } else {
        TextOutW(dc, x, y, text, (int)len);
    }
    ween_surface_clip(dc->s, saved.left, saved.top, saved.right - saved.left,
                      saved.bottom - saved.top);
    return TRUE;
}

BOOL ExtTextOutA(HDC dc, int x, int y, UINT options, const RECT *rect,
                 LPCSTR text, UINT len, const INT *dx)
{
    WCHAR buf[256], *owned = NULL, *w = NULL;
    BOOL ok;
    if (text && len) {
        w = ansi_to_wide(text, (int)len, buf, 256, &owned);
        if (!w)
            return FALSE;
    }
    ok = ExtTextOutW(dc, x, y, options, rect, w, text ? len : 0, dx);
    free(owned);
    return ok;
}

/* '&' marks the next character as the label's mnemonic: it is not drawn, and
 * the character after it is underlined. "&&" is a literal ampersand. Returns
 * the stripped length, and where the underline goes (-1 for nowhere). */
static int strip_prefix(const WCHAR *text, int len, WCHAR *out, int cap,
                        int *underline)
{
    int n = 0;
    *underline = -1;
    for (int i = 0; i < len && n < cap - 1; i++) {
        if (text[i] == '&' && i + 1 < len) {
            if (text[i + 1] == '&') { /* && is one real ampersand */
                out[n++] = '&';
                i++;
                continue;
            }
            if (*underline < 0)
                *underline = n; /* the first & wins, as in win32 */
            continue;
        }
        out[n++] = text[i];
    }
    out[n] = 0;
    return n;
}

static const WCHAR g_dots[4] = { '.', '.', '.', 0 };

int DrawTextW(HDC dc, LPCWSTR text, int len, LPRECT rect, UINT format)
{
    const ween_strike *f = dc_font(dc);
    if (!dc || !text || !rect || !f)
        return 0;
    if (len < 0)
        len = wide_len(text);

    WCHAR stripped[512];
    int underline = -1;
    if (!(format & DT_NOPREFIX)) {
        int amp = 0;
        for (int i = 0; i < len && !amp; i++)
            amp = text[i] == '&';
        if (amp) {
            len = strip_prefix(text, len, stripped, 512, &underline);
            text = stripped;
            if (format & DT_HIDEPREFIX)
                underline = -1; /* the '&' goes, the line under it never comes */
        }
    }

    /* Too wide for the rectangle, and told to cut it: as many characters as
     * fit with three dots after them, which is what a places bar does with
     * "My Network Places" and a status bar with a long path. */
    WCHAR cut[512];
    if ((format & DT_END_ELLIPSIS) && rect->right > rect->left &&
        ween_strike_text_extent_w(f, text, len) > rect->right - rect->left) {
        int avail = rect->right - rect->left;
        int dots = ween_strike_text_extent_w(f, g_dots, 3);
        /* Counts down from len and stops at zero; the clamp keeps the copy
         * and the three dots inside cut. */
        int take = len > 0 ? len : 0;
        while (take > 0 &&
               ween_strike_text_extent_w(f, text, take) + dots > avail)
            take--;
        if (take > 512 - 4)
            take = 512 - 4;
        memcpy(cut, text, sizeof(WCHAR) * (size_t)take);
        memcpy(cut + take, g_dots, sizeof g_dots);
        text = cut;
        len = take + 3;
        if (underline >= len)
            underline = -1;
    }

    /* Alignment is by the width the glyphs will actually take, not by what
     * the face measures: for a bitmap strike the two are the same, but the
     * shell's face is measured off its outline and comes out wider than it
     * draws — which would put a centred label a pixel to the left of where
     * the machine has it. */
    int tw = ween_strike_text_width_w(f, text, len);
    int th = f->cell_h ? f->cell_h : f->ascent - f->descent;

    /* More than the rectangle is wide, and told to break: each line is drawn
     * on its own, aligned the same way, and the answer is how tall the lot
     * came out. A word too long for the rectangle takes a line of its own
     * rather than being cut mid-way.
     *
     * One line sits below the next by the *outline* cell — win32 steps by the
     * font's ascent and descent, not by the strike's own cell, which for a
     * bitmap face is a row taller. A paragraph in a dialog is where the two
     * part company. */
    /* A line feed ends a line whenever the text is not told to stay on
     * one, with or without DT_WORDBREAK and however short the text: "Select
     * an icon to\nsee a preview." is two lines in a box that would hold it
     * as one (Office's New dialog). */
    int breaks = 0;
    for (int k = 0; k < len && !(format & DT_SINGLELINE); k++)
        if (text[k] == '\n' || text[k] == '\r')
            breaks = 1;
    int wrap = (format & DT_WORDBREAK) && !(format & DT_SINGLELINE) &&
               rect->right > rect->left && tw > rect->right - rect->left;
    if (breaks || wrap) {
        int avail = rect->right - rect->left;
        int step = f->ascent - f->descent > 0 ? f->ascent - f->descent : th;
        int at = 0, line = 0, widest = 0;
        RECT one = *rect;
        while (at < len) {
            int take = 0, last_space = -1, i, hard = 0;
            for (i = at; i < len; i++) {
                if (text[i] == '\n' || text[i] == '\r') {
                    hard = 1;
                    break;
                }
                /* A space never starts a new line: it hangs past the right
                 * edge, so a line may be as wide as the rectangle without
                 * the space that follows it (Excel's Confirm Password: "...
                 * a list of passwords and", 274 pixels of 276). */
                if (text[i] == ' ') {
                    last_space = i;
                    continue;
                }
                if (wrap &&
                    ween_strike_text_extent_w(f, text + at, i - at + 1) > avail)
                    break;
            }
            take = hard                ? i - at
                   : i >= len          ? len - at
                   : last_space > at   ? last_space - at
                                       : (i > at ? i - at : 1);
            one.top = rect->top + line * step;
            /* Clipped by the caller's rectangle, not by the line's height:
             * the rule under an access key falls a row below the glyphs of
             * a small face. */
            one.bottom = one.top + th > rect->bottom ? one.top + th : rect->bottom;
            {
                int lw = ween_strike_text_width_w(f, text + at, take);
                if (lw > widest)
                    widest = lw;
            }
            if (!(format & DT_CALCRECT) && take > 0) {
                UINT one_format =
                    (format & ~(DT_WORDBREAK | DT_VCENTER)) |
                    DT_SINGLELINE | DT_NOPREFIX;
                if (underline >= at && underline < at + take) {
                    /* The line with the access key: its '&' put back (and
                     * any '&' of the text doubled), so that the letter is
                     * underlined on whichever line it falls ("&Document
                     * contents:" of Office's Properties). */
                    WCHAR marked[1024];
                    int m = 0;
                    for (int k = at; k < at + take && m < 1022; k++) {
                        if (k == underline || text[k] == '&')
                            marked[m++] = '&';
                        marked[m++] = text[k];
                    }
                    DrawTextW(dc, marked, m, &one, one_format & ~DT_NOPREFIX);
                } else {
                    DrawTextW(dc, text + at, take, &one, one_format);
                }
            }
            at += take;
            if (hard) { /* the break itself, CR LF counting as one */
                if (at < len && text[at] == '\r')
                    at++;
                if (at < len && text[at] == '\n')
                    at++;
            } else {
                while (at < len && text[at] == ' ')
                    at++;
            }
            line++;
        }
        if (format & DT_CALCRECT) {
            rect->right = rect->left + widest;
            rect->bottom = rect->top + line * step;
        }
        return line * step;
    }

    /* Asked only for the size: as win32, nothing is drawn, and the rectangle
     * keeps its top left corner and takes the text's width and height. */
    if (format & DT_CALCRECT) {
        rect->right = rect->left + tw;
        rect->bottom = rect->top + th;
        return th;
    }

    LONG x = rect->left;
    if (format & DT_CENTER)
        x = rect->left + ((rect->right - rect->left) - tw) / 2;
    else if (format & DT_RIGHT)
        x = rect->right - tw;

    LONG y = rect->top;
    if ((format & DT_VCENTER) && (format & DT_SINGLELINE))
        y = rect->top + ((rect->bottom - rect->top) - th) / 2;

    /* win32 clips to the rectangle unless told not to, and a caller that
     * hands over a rectangle usually means it: a status bar's part, a list
     * view's cell. Without this a long string runs straight through whatever
     * is beside it. */
    RECT saved, box;
    ween_surface_get_clip(dc->s, &saved);
    /* whatever the caller asked for, a DC never draws outside itself */
    ween_dc_clip_box(dc, &box);
    {
        RECT c = box;
        if (!(format & DT_NOCLIP)) {
            if (dc->org_x + dc->vp_x + rect->left > c.left)
                c.left = dc->org_x + dc->vp_x + rect->left;
            if (dc->org_y + dc->vp_y + rect->top > c.top)
                c.top = dc->org_y + dc->vp_y + rect->top;
            if (dc->org_x + dc->vp_x + rect->right < c.right)
                c.right = dc->org_x + dc->vp_x + rect->right;
            if (dc->org_y + dc->vp_y + rect->bottom < c.bottom)
                c.bottom = dc->org_y + dc->vp_y + rect->bottom;
        }
        if (c.left < saved.left)
            c.left = saved.left;
        if (c.top < saved.top)
            c.top = saved.top;
        if (c.right > saved.right)
            c.right = saved.right;
        if (c.bottom > saved.bottom)
            c.bottom = saved.bottom;
        if (c.right < c.left)
            c.right = c.left;
        if (c.bottom < c.top)
            c.bottom = c.top;
        ween_surface_clip(dc->s, c.left, c.top, c.right - c.left,
                          c.bottom - c.top);
    }

    ween_strike_draw_w(f, dc->s, dc->org_x + dc->vp_x + x,
                       dc->org_y + dc->vp_y + y, text, len,
                       cr_to_px(dc->text_color));
    if (underline >= 0 && underline < len) {
        /* A one-pixel rule under the mnemonic character, on the row below the
         * baseline — which for the eleven-pixel faces is twelve down, where
         * both the reference capture and the machine put it. */
        int x0 = ween_strike_pen_w(f, text, underline);
        int x1 = ween_strike_pen_w(f, text, underline + 1);
        ween_surface_hline(dc->s, dc->org_x + dc->vp_x + x + x0,
                           dc->org_y + dc->vp_y + y + f->ascent + 1, x1 - x0,
                           cr_to_px(dc->text_color));
    }
    ween_surface_clip(dc->s, saved.left, saved.top, saved.right - saved.left,
                      saved.bottom - saved.top);
    return th;
}

int DrawTextA(HDC dc, LPCSTR text, int len, LPRECT rect, UINT format)
{
    WCHAR buf[512], *owned, *w;
    int h;
    if (!text)
        return 0;
    if (len < 0)
        len = (int)strlen(text);
    w = ansi_to_wide(text, len, buf, 512, &owned);
    if (!w)
        return 0;
    h = DrawTextW(dc, w, len, rect, format);
    free(owned);
    return h;
}

COLORREF SetTextColor(HDC dc, COLORREF color)
{
    if (!dc)
        return 0;
    COLORREF prev = dc->text_color;
    dc->text_color = color;
    return prev;
}

int SetBkMode(HDC dc, int mode)
{
    if (!dc)
        return 0;
    int prev = dc->bk_mode;
    dc->bk_mode = mode; /* text is always drawn transparent in v1 */
    return prev;
}

/* ---- the W forms ------------------------------------------------------------
 *
 * A face is named in ASCII ("Arial", "Tahoma"), so its name is converted and
 * the A call made; the metrics name characters, which are the same numbers
 * in both forms for the ones a strike here carries. */

HFONT CreateFontW(int height, int width, int escapement, int orientation,
                  int weight, DWORD italic, DWORD underline, DWORD strike_out,
                  DWORD charset, DWORD out_precision, DWORD clip_precision,
                  DWORD quality, DWORD pitch_and_family, LPCWSTR face_name)
{
    char *face = face_name ? ween_narrow_dup(face_name) : NULL;
    HFONT f = CreateFontA(height, width, escapement, orientation, weight,
                          italic, underline, strike_out, charset,
                          out_precision, clip_precision, quality,
                          pitch_and_family, face);
    free(face);
    return f;
}

HFONT CreateFontIndirectW(const LOGFONTW *lf)
{
    if (!lf)
        return NULL;
    return CreateFontW(lf->lfHeight, lf->lfWidth, lf->lfEscapement,
                       lf->lfOrientation, lf->lfWeight, lf->lfItalic,
                       lf->lfUnderline, lf->lfStrikeOut, lf->lfCharSet,
                       lf->lfOutPrecision, lf->lfClipPrecision, lf->lfQuality,
                       lf->lfPitchAndFamily, lf->lfFaceName);
}

BOOL GetTextMetricsW(HDC dc, TEXTMETRICW *tm)
{
    TEXTMETRICA a;
    BOOL ok;
    if (!tm)
        return FALSE;
    ok = GetTextMetricsA(dc, &a);
    memset(tm, 0, sizeof *tm);
    tm->tmHeight = a.tmHeight;
    tm->tmAscent = a.tmAscent;
    tm->tmDescent = a.tmDescent;
    tm->tmInternalLeading = a.tmInternalLeading;
    tm->tmExternalLeading = a.tmExternalLeading;
    tm->tmAveCharWidth = a.tmAveCharWidth;
    tm->tmMaxCharWidth = a.tmMaxCharWidth;
    tm->tmWeight = a.tmWeight;
    tm->tmOverhang = a.tmOverhang;
    tm->tmDigitizedAspectX = a.tmDigitizedAspectX;
    tm->tmDigitizedAspectY = a.tmDigitizedAspectY;
    tm->tmFirstChar = ween_ansi_char(a.tmFirstChar);
    tm->tmLastChar = ween_ansi_char(a.tmLastChar);
    tm->tmDefaultChar = ween_ansi_char(a.tmDefaultChar);
    tm->tmBreakChar = ween_ansi_char(a.tmBreakChar);
    tm->tmItalic = a.tmItalic;
    tm->tmUnderlined = a.tmUnderlined;
    tm->tmStruckOut = a.tmStruckOut;
    tm->tmPitchAndFamily = a.tmPitchAndFamily;
    tm->tmCharSet = a.tmCharSet;
    return ok;
}
