/* The built-in stock fonts: Wine's redistributable Tahoma (the classic UI
 * face, 11 ppem bitmap strikes = DEFAULT_GUI_FONT), its MS Sans Serif (which
 * is what "MS Shell Dlg" means on this Windows, and so what every dialog the
 * shell puts up is lettered in), and Marlett (the caption glyphs). Embedded
 * so the library needs no files at run time; all are lazily parsed on first
 * use. */

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "ween_internal.h"

#include "../fonts/arial_ttf.h"
#include "../fonts/marlett_ttf.h"
#include "../fonts/mssans_ttf.h"
#include "../fonts/tahoma_ttf.h"
#include "../fonts/tahomabd_ttf.h"

/* The GUI font is 8pt Tahoma sized against the system dpi, GDI-style:
 * ppem = MulDiv(8, dpi, 72) -> 11px @96, 13px @120, 16px @144 — snapped to
 * the strikes the font actually carries (a between-strike size would fall to
 * rough outline rendering). Ties snap up, Large Fonts style. */
static int gui_ppem(void)
{
    static const int strikes[] = { 9, 10, 11, 12, 13, 15, 16 };
    int want = MulDiv(8, ween_render_dpi(), 72);
    int best = strikes[0], bd = 1 << 30;
    for (size_t i = 0; i < sizeof(strikes) / sizeof(strikes[0]); i++) {
        int d = want > strikes[i] ? want - strikes[i] : strikes[i] - want;
        if (d < bd || (d == bd && strikes[i] > best)) {
            bd = d;
            best = strikes[i];
        }
    }
    return best;
}

/* ---- fonts a program adds (AddFontMemResourceEx) ------------------------
 *
 * A program that brings its own fonts registers them, and a registered face
 * is preferred to a built-in one of the same name: when its family name is
 * the face asked for, its weight (OS/2) is the nearer of 400 and 700 to the
 * weight asked for, and it carries a strike of exactly the size asked for.
 * Anything else falls to the built-in faces, as before. Programs that add
 * nothing see no change.
 *
 * A font without bitmap strikes is taken when the library draws outlines
 * (ween_outline_fonts): it serves every size. It is then also chosen by
 * its slant (OS/2 fsSelection): an italic file serves the italic fonts, and
 * a face with no italic file is sheared when drawn, as before. */

enum { ADDED_MAX = 16, ADDED_PPEMS = 8 };

typedef struct {
    unsigned char *ttf; /* our copy: the caller may free its own */
    size_t len;
    char family[32];
    int weight;
    int ppems[ADDED_PPEMS];
    int nppems;
    int outline; /* no strikes: drawn from its outlines, at any size */
    int italic;
    int raster; /* a raster font: any size and weight, from its nearest strike */
} added_font;

static added_font g_added[ADDED_MAX];
static int g_nadded;
/* Bumped by each addition, so that the GUI fonts, which keep their first
 * answer, make it again. */
static int g_generation;

static unsigned rd16be(const unsigned char *p)
{
    return ((unsigned)p[0] << 8) | p[1];
}

static unsigned long rd32be(const unsigned char *p)
{
    return ((unsigned long)rd16be(p) << 16) | rd16be(p + 2);
}

static size_t table_of(const unsigned char *ttf, size_t len, const char *tag)
{
    if (len < 12)
        return 0;
    unsigned n = rd16be(ttf + 4);
    for (unsigned i = 0; i < n && 12 + (size_t)i * 16 + 16 <= len; i++) {
        const unsigned char *e = ttf + 12 + (size_t)i * 16;
        if (!memcmp(e, tag, 4)) {
            size_t at = rd32be(e + 8);
            return at < len ? at : 0;
        }
    }
    return 0;
}

/* The family name (name id 1 of the Windows platform), in ASCII. */
static int family_of(const unsigned char *ttf, size_t len, char *out, int cap)
{
    size_t n = table_of(ttf, len, "name");
    if (!n || n + 6 > len)
        return 0;
    unsigned count = rd16be(ttf + n + 2);
    size_t strings = n + rd16be(ttf + n + 4);
    for (unsigned i = 0; i < count && n + 6 + (size_t)i * 12 + 12 <= len; i++) {
        const unsigned char *e = ttf + n + 6 + (size_t)i * 12;
        if (rd16be(e) != 3 || rd16be(e + 6) != 1)
            continue;
        unsigned bytes = rd16be(e + 8);
        size_t at = strings + rd16be(e + 10);
        int k = 0;
        for (unsigned b = 0; b + 1 < bytes && at + b + 1 < len && k < cap - 1; b += 2)
            out[k++] = (char)ttf[at + b + 1];
        out[k] = 0;
        return k > 0;
    }
    return 0;
}

void *AddFontMemResourceEx(void *data, DWORD len, void *reserved, DWORD *count)
{
    (void)reserved;
    if (count)
        *count = 0;
    if (!data || len < 12 || g_nadded == ADDED_MAX)
        return NULL;
    const unsigned char *ttf = data;
    added_font a;
    memset(&a, 0, sizeof a);
    size_t os2 = table_of(ttf, len, "OS/2");
    size_t eblc = table_of(ttf, len, "EBLC");
    if (!family_of(ttf, len, a.family, sizeof a.family) || !os2)
        return NULL;
    if (!eblc) {
        if (!ween_outline_fonts() || !table_of(ttf, len, "glyf"))
            return NULL;
        a.outline = 1;
        a.italic = os2 + 64 <= len && (rd16be(ttf + os2 + 62) & 1);
    }
    a.weight = (int)rd16be(ttf + os2 + 4);
    /* The private table `rstr` (empty) says the strikes are a raster font of
     * Windows, a .FON file: GDI draws any size of such a face with the
     * strike nearest to it, and makes its bold and its italic itself. */
    a.raster = eblc && table_of(ttf, len, "rstr");
    unsigned long strikes = eblc ? rd32be(ttf + eblc + 4) : 0;
    for (unsigned long k = 0; k < strikes && a.nppems < ADDED_PPEMS; k++) {
        size_t at = eblc + 8 + k * 48 + 45; /* ppemY */
        if (at < len)
            a.ppems[a.nppems++] = ttf[at];
    }
    a.ttf = malloc(len);
    if (!a.ttf)
        return NULL;
    memcpy(a.ttf, ttf, len);
    a.len = len;
    g_added[g_nadded] = a;
    g_nadded++;
    g_generation++;
    if (count)
        *count = 1;
    return &g_added[g_nadded - 1];
}

/* The data stays: strikes made from it may still be selected in a DC. The
 * face is no longer chosen for new fonts. */
BOOL RemoveFontMemResourceEx(void *font)
{
    for (int i = 0; i < g_nadded; i++)
        if (font == (void *)&g_added[i] && g_added[i].family[0]) {
            g_added[i].family[0] = 0;
            g_generation++;
            return TRUE;
        }
    return FALSE;
}

/* The added font for a face, weight, slant and size, or NULL. An upright
 * font answers for an italic one when the face has no italic file of that
 * weight; the last one added wins among equals. */
static const added_font *added_for(const char *face, int weight, int italic, int ppem)
{
    int want = weight >= 550 ? 700 : 400;
    const added_font *upright = NULL;
    for (int i = g_nadded - 1; i >= 0; i--) {
        const added_font *a = &g_added[i];
        int has = a->outline;
        if (!face || !a->family[0] || strcasecmp(a->family, face) || a->raster)
            continue;
        if ((a->weight >= 550 ? 700 : 400) != want)
            continue;
        for (int k = 0; k < a->nppems && !has; k++)
            has = a->ppems[k] == ppem;
        if (!has)
            continue;
        if (a->italic == (italic != 0))
            return a;
        if (!a->italic && !upright)
            upright = a;
    }
    return upright;
}

/* The raster font added for a face, and in `use` the strike of it that
 * draws a size: the largest not above the size, else its smallest (win32
 * as Claude knows it; Small Fonts under Excel 2000 agrees at six sizes).
 * The strikes of a face may be in several files. */
static const added_font *raster_for(const char *face, int ppem, int *use)
{
    const added_font *best = NULL;
    for (int i = g_nadded - 1; i >= 0; i--) {
        const added_font *a = &g_added[i];
        if (!face || !a->raster || !a->family[0] || strcasecmp(a->family, face))
            continue;
        for (int k = 0; k < a->nppems; k++) {
            int p = a->ppems[k];
            int better = !best || (*use > ppem ? p < *use : p <= ppem && p > *use);
            if (better) {
                best = a;
                *use = p;
            }
        }
    }
    return best;
}

/* A strike of an added font, kept per font, size and overstrike. */
static const ween_strike *added_strike(const added_font *a, int ppem, int embolden)
{
    /* An outline font is asked for at many sizes (a zoom, a size box). */
    enum { KEPT = 256 };
    static struct {
        const added_font *font;
        int ppem, embolden;
        ween_strike f;
    } kept[KEPT];
    static int count;
    for (int i = 0; i < count; i++)
        if (kept[i].font == a && kept[i].ppem == ppem && kept[i].embolden == embolden)
            return &kept[i].f;
    if (count == KEPT)
        return NULL;
    if (!(a->outline ? ween_strike_init_outline(&kept[count].f, a->ttf, a->len, ppem)
                     : ween_strike_init(&kept[count].f, a->ttf, a->len, ppem)))
        return NULL;
    kept[count].font = a;
    kept[count].ppem = ppem;
    kept[count].embolden = embolden;
    kept[count].f.embolden = embolden;
    kept[count].f.raster = a->raster;
    kept[count].f.overhang = embolden && a->raster;
    return &kept[count++].f;
}

const ween_strike *ween_gui_font(void)
{
    static ween_strike f;
    static int ready = 0;
    static int generation = -1;
    if (generation != g_generation) {
        const added_font *a = added_for("Tahoma", 400, 0, gui_ppem());
        const ween_strike *s = a ? added_strike(a, gui_ppem(), 0) : NULL;
        generation = g_generation;
        if (s) {
            f = *s;
            ready = 1;
        } else {
            ready = ween_strike_init(&f, ween_tahoma_ttf, ween_tahoma_ttf_len,
                                     gui_ppem());
        }
    }
    return ready ? &f : NULL;
}

/* MS Sans Serif at the size a dialog asks for it: eight point, which is the
 * thirteen-pixel strike at 96 dpi — the one the machine's dialogs are set in.
 * Its capitals are nine rows where Tahoma's are eight, which is the whole of
 * why a dialog does not look like the rest of the shell. */
const ween_strike *ween_dialog_font(void)
{
    static ween_strike f;
    static int ready = 0;
    if (!ready) {
        ready = ween_strike_init(&f, ween_mssans_ttf, ween_mssans_ttf_len,
                                 ween_ncm(13));
        /* It stands in for a bitmap-only font, so what it measures is what it
         * draws — unlike Tahoma, where GDI reports the outline's width. */
        if (ready)
            f.bitmap_only = 1;
    }
    return ready ? &f : NULL;
}

/* A face at the size and weight CreateFont was handed.
 *
 * There is no rasteriser here: a face carries a handful of bitmap strikes and
 * a request lands on the nearest of them. Tahoma has eight through sixteen
 * pixels, MS Sans Serif thirteen, sixteen and twenty, so a program asking for
 * a size in between gets the closest the font really has and one asking for
 * something enormous gets the largest. Height is read the way GDI reads
 * lfHeight: negative is the character height, positive the cell, and the
 * magnitude is what the strike is chosen by.
 *
 * The strikes are kept: a program that makes a font, draws with it and
 * deletes it — which is every program, every repaint — parses each size once.
 */
const ween_strike *ween_font_create(const char *face, int height, int weight)
{
    return ween_font_create_styled(face, height, weight, 0, NULL);
}

const ween_strike *ween_font_create_styled(const char *face, int height, int weight,
                                           int italic, int *slanted)
{
    /* **Sized for the size box, which asks for more than any program used
     * to.** This was twelve, on the grounds that *"eight sizes across three
     * faces is more than any of the programs written against this ask for"* --
     * true when a face carried eight strikes and the largest was 16 ppem.
     *
     * WordPad's size box offers sixteen sizes and two faces now carry a strike
     * for each. Measured with twelve: **Arial plateaued at 26pt and Tahoma
     * drew every one of the sixteen at the same height**, because the cache
     * filled with Arial and every later Tahoma request found no entry of its
     * own face and fell back to the GUI font. A cap that was generous became
     * the thing that made a whole face draw one size.
     *
     * Sixty-four is sixteen sizes across two faces in both weights, with room
     * for the dialog face and the odd size a program picks itself. Each entry
     * is a `ween_strike` -- offsets into a font already in memory, not glyph
     * data -- so the cost is a few hundred bytes rather than a bitmap cache. */
    enum { KEPT = 64 };
    static struct {
        const unsigned char *ttf;
        int ppem, bold;
        ween_strike f;
    } kept[KEPT];
    static int count;
    const unsigned char *ttf;
    size_t len;
    int bold = weight > 500;
    int dialog = face && (!strcmp(face, "MS Shell Dlg") ||
                          !strcmp(face, "MS Sans Serif"));
    /* **Arial is a real face here now**, and it is Liberation Sans wearing
     * the name -- metric-compatible, which is what every Linux system does
     * with that name and what was chosen over aliasing it to Tahoma. The file
     * keeps Liberation's own `name` table and its OFL notice, so it says what
     * it is; this line is where it is given the name it answers to. */
    int arial = face && !strcmp(face, "Arial");
    int ppem = height < 0 ? -height : height;

    if (ppem <= 0)
        ppem = ween_ncm(11);
    {
        /* A face the program added wins, at its own weight: no overstrike. */
        const added_font *a = added_for(face, weight, italic, ppem);
        const ween_strike *s = a ? added_strike(a, ppem, 0) : NULL;
        if (slanted)
            *slanted = s && a->italic;
        if (s)
            return s;
        /* A raster font answers for every size, and for a bold or an italic
         * it does not have: struck twice, and sheared by the caller. */
        int use = 0;
        a = raster_for(face, ppem, &use);
        s = a ? added_strike(a, use, weight >= 550 && a->weight < 550) : NULL;
        if (s)
            return s;
    }
    if (dialog) {
        /* The face has no bold cut here, so a bold one is made the way GDI
         * makes one out of a face that has none: the glyphs are struck twice,
         * a pixel apart. */
        ttf = ween_mssans_ttf;
        len = ween_mssans_ttf_len;
    } else if (arial) {
        /* No bold cut shipped for it either, for the same reason as the
         * dialog face: a second 219K file to overstrike what one already
         * gives. Bold Arial is the regular strikes struck twice. */
        ttf = ween_arial_ttf;
        len = ween_arial_ttf_len;
    } else if (bold) {
        ttf = ween_tahomabd_ttf;
        len = ween_tahomabd_ttf_len;
    } else {
        ttf = ween_tahoma_ttf;
        len = ween_tahoma_ttf_len;
    }
    for (int i = 0; i < count; i++)
        if (kept[i].ttf == ttf && kept[i].ppem == ppem &&
            kept[i].bold == bold)
            return &kept[i].f;
    if (count == KEPT) {
        /* **The nearest already-made strike, which is what the paragraph
         * above has always claimed and what this did not do.** It returned
         * the *first* entry of the face, so once twelve strikes existed the
         * drawn size depended on the order sizes had first been asked for
         * rather than on the size asked for.
         *
         * Reported: *"The size are just incorrect. Try to set a text to all
         * the value in the drop down and compare."* Sixteen sizes set in turn,
         * measured off the drawn ink rather than off `format.size`:
         *
         *     forward   8pt draws 10px ... 26pt and up draw 10px -- SMALLER
         *               than 8pt, because the first cached strike was 8pt's
         *     reverse   every one of the sixteen draws 15px, 8pt included,
         *               because the first cached strike was 72pt's
         *
         * **The same document in the same program renders differently
         * depending on what sizes it happened to be shown first**, which is
         * the half of the report that is not the strike ceiling.
         *
         * **The ceiling is the larger half and this does not touch it**:
         * Tahoma's largest strike is about sixteen pixels, so twelve of the
         * sixteen sizes in WordPad's box -- 12pt through 72pt -- draw
         * identically at 15px. Five distinct renderings across sixteen
         * values. Counted, because the estimate that first went on the
         * channel was six and the difference between six and twelve is the
         * difference between a rough edge and three quarters of the control
         * not working. Closing it needs strikes or a rasteriser. */
        int best = -1, bestd = 0;
        for (int i = 0; i < count; i++) {
            int d;
            if (kept[i].ttf != ttf)
                continue;
            d = kept[i].ppem > ppem ? kept[i].ppem - ppem : ppem - kept[i].ppem;
            if (best < 0 || d < bestd ||
                (d == bestd && kept[i].bold == bold)) {
                best = i;
                bestd = d;
            }
        }
        if (best >= 0)
            return &kept[best].f;
        return bold ? ween_gui_font_bold() : ween_gui_font();
    }
    if (!ween_strike_init(&kept[count].f, ttf, len, ppem))
        return bold ? ween_gui_font_bold() : ween_gui_font();
    kept[count].ttf = ttf;
    kept[count].ppem = ppem;
    kept[count].bold = bold;
    /* Wine's bold Tahoma has regular-weight stems at the larger strikes, and
     * a face with no bold cut has none at any size — both come out of the
     * same overstrike. MS Sans Serif measures from its glyphs rather than an
     * outline, which is the other thing ween_dialog_font works around. */
    if (bold && (dialog || arial || kept[count].f.ppem >= 13))
        kept[count].f.embolden = 1;
    if (dialog)
        kept[count].f.bitmap_only = 1;
    return &kept[count++].f;
}

/* The strike a face name asks for. A dialog template names one; "MS Shell
 * Dlg" is not a face at all but a stand-in the system resolves, and on this
 * Windows it resolves to MS Sans Serif. */
const ween_strike *ween_font_by_face(const char *face)
{
    if (!face || !*face)
        return ween_gui_font();
    {
        const added_font *a = added_for(face, 400, 0, gui_ppem());
        const ween_strike *s = a ? added_strike(a, gui_ppem(), 0) : NULL;
        if (s)
            return s;
    }
    if (!strcmp(face, "MS Shell Dlg") || !strcmp(face, "MS Sans Serif"))
        return ween_dialog_font();
    /* "MS Shell Dlg 2" is the other stand-in, and resolves to the shell's own
     * face: it is what a dialog written for this Windows asks for when it
     * wants to look like the shell rather than like an older dialog, and it
     * is what a Properties page is set in. */
    return ween_gui_font();
}

/* **Every face this library has, and the only list of them.**
 *
 * Two strikes are embedded: MS Sans Serif and Tahoma. `ween_font_create`
 * above resolves any other name to Tahoma without complaint -- which is what
 * win32's font mapper does too -- so a program could ask for a name nobody has
 * ever used and be given Tahoma with nothing to tell it so.
 *
 * **Arial used to be that example and is now a face.** Reported: *"the
 * selected font by default is Arial in the dropdown, which is wrong, there
 * is no Arial"* -- wordpad asks for it at startup and the list did not
 * contain it, so the box named a face the program could not offer. It is
 * Liberation Sans, metric-compatible, shipped under the OFL with its own
 * name table intact.
 *
 * These names must be the ones `ween_font_create` tests for. They are checked
 * against it by `tests/font_test.c`: every name here resolves to a *different*
 * strike, which is the property that makes it a list of faces rather than a
 * list of words.
 */
static const char *const g_families[] = { "Arial", "MS Sans Serif",
                                          "Tahoma" };

int ween_font_family_count(void)
{
    return (int)(sizeof g_families / sizeof *g_families);
}

const char *ween_font_family(int i)
{
    if (i < 0 || i >= ween_font_family_count())
        return NULL;
    return g_families[i];
}

const ween_strike *ween_gui_font_bold(void)
{
    static ween_strike f;
    static int ready = 0;
    static int generation = -1;
    if (generation != g_generation) {
        int ppem = gui_ppem();
        const added_font *a = added_for("Tahoma", 700, 0, ppem);
        const ween_strike *s = a ? added_strike(a, ppem, 0) : NULL;
        generation = g_generation;
        if (s) {
            f = *s;
            ready = 1;
            return &f;
        }
        ready = ween_strike_init(&f, ween_tahomabd_ttf, ween_tahomabd_ttf_len,
                                 ppem);
        /* Wine's tahomabd strikes at 13/15/16px have regular-weight stems (a
         * font defect the reference also works around): synthesise bold. */
        if (ready && (ppem == 13 || ppem == 15 || ppem == 16))
            f.embolden = 1;
    }
    return ready ? &f : NULL;
}

const ween_marlett *ween_caption_font(void)
{
    static ween_marlett m;
    static int ready = 0;
    if (!ready)
        ready = ween_marlett_init(&m, ween_marlett_ttf, ween_marlett_ttf_len);
    return ready ? &m : NULL;
}
