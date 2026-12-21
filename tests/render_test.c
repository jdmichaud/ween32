/* Engine render tests (headless): the same pixel assertions the original Zig
 * tests made, plus BMP dumps for visual inspection. Uses the internal engine
 * API directly — the win32 layer is exercised by api_test.c. */

#define _POSIX_C_SOURCE 200112L /* setenv */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/ween_internal.h"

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

static const char *out_path(const char *name)
{
    static char buf[512];
    const char *dir = getenv("WEEN_TEST_OUT");
    snprintf(buf, sizeof(buf), "%s/%s", dir ? dir : ".", name);
    return buf;
}

static void test_classic_dialog(void)
{
    ween_surface s;
    ween_surface_init(&s, 320, 180);

    /* dialog body + raised frame + caption + well (mirrors classic.zig test) */
    ween_surface_clear(&s, WEEN_FACE);
    ween_classic_bevel(&s, 0, 0, s.w, s.h, 0);
    /* icon strip and button strip held at the end colours, as win32 does */
    ween_classic_caption(&s, 3, 3, s.w - 6, 20, WEEN_NC_SMICON,
                         WEEN_NC_CAPTION - 1, 1);
    const ween_strike *f = ween_gui_font();
    ween_strike_draw(f, &s, 8, 8, "ween32 - classic dialog", 23, WEEN_CAP_TEXT);
    ween_surface_fill(&s, 10, 30, 300, 110, WEEN_RGBX(58, 110, 165));
    ween_classic_bevel(&s, 10, 30, 300, 110, 1);

    CHECK(s.px[0] == WEEN_WHITE, "raised frame top-left outer is white");
    CHECK(s.px[(long)(s.h - 1) * s.w + (s.w - 1)] == WEEN_DKSHADOW,
          "raised frame bottom-right outer is dark shadow");
    CHECK(s.px[(long)4 * s.w + 3] == WEEN_CAP_LEFT,
          "caption gradient starts at #0A246A");
    CHECK(s.px[(long)31 * s.w + 11] == WEEN_SHADOW,
          "well sunken inner top-left is shadow");

    ween_surface_write_bmp(&s, out_path("engine_dialog.bmp"));
    ween_surface_free(&s);
}

/* DrawText stays inside the rectangle it was given. A status bar hands it one
 * part of itself and expects a long string to stop at the divider rather than
 * run on through the part beside it; so does a list view with a cell. */
static void test_drawtext_clips(void)
{
    ween_surface s;
    struct ween_dc dc;
    RECT r;
    const char *long_text = "a string far longer than forty pixels";
    int outside;

    ween_surface_init(&s, 200, 24);
    memset(&dc, 0, sizeof(dc));
    dc.s = &s;
    dc.clip_w = s.w;
    dc.clip_h = s.h;
    dc.text_color = RGB(0, 0, 0);
    r.left = 4;
    r.top = 4;
    r.right = 40;
    r.bottom = 20;

    ween_surface_clear(&s, WEEN_WHITE);
    DrawTextA(&dc, long_text, -1, &r, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    outside = 0;
    for (int y = 0; y < s.h; y++)
        for (int x = r.right; x < s.w; x++)
            if ((s.px[(size_t)y * s.w + x] & 0xffffff) != WEEN_WHITE)
                outside++;
    CHECK(outside == 0, "DrawText draws nothing past its rectangle");

    ween_surface_clear(&s, WEEN_WHITE);
    DrawTextA(&dc, long_text, -1, &r,
              DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOCLIP);
    outside = 0;
    for (int y = 0; y < s.h; y++)
        for (int x = r.right; x < s.w; x++)
            if ((s.px[(size_t)y * s.w + x] & 0xffffff) != WEEN_WHITE)
                outside++;
    CHECK(outside > 0, "and runs on past it when told DT_NOCLIP");

    ween_surface_free(&s);
}

static void test_text(void)
{
    ween_surface s;
    ween_surface_init(&s, 380, 100);
    ween_surface_clear(&s, WEEN_FACE);
    const ween_strike *f = ween_gui_font();
    CHECK(f != NULL, "embedded Tahoma strike parses");
    const char *l1 = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    const char *l2 = "abcdefghijklmnopqrstuvwxyz 0123456789";
    const char *l3 = "OK  Cancel  203.0.113.20:24800  1920x1080";
    ween_strike_draw(f, &s, 6, 6, l1, (int)strlen(l1), WEEN_BLACK);
    ween_strike_draw(f, &s, 6, 22, l2, (int)strlen(l2), WEEN_BLACK);
    ween_strike_draw(f, &s, 6, 38, l3, (int)strlen(l3), WEEN_BLACK);

    long black = 0;
    for (long i = 0; i < (long)s.w * s.h; i++)
        if (s.px[i] == WEEN_BLACK)
            black++;
    CHECK(black > 300, "text rendered a substantial glyph mass");
    CHECK(ween_strike_text_width(f, "OK", 2) > 5, "text width is positive");

    ween_surface_write_bmp(&s, out_path("engine_text.bmp"));
    ween_surface_free(&s);
}

static void test_marlett(void)
{
    ween_surface s;
    ween_surface_init(&s, 16, 16);
    ween_surface_clear(&s, WEEN_WHITE);
    const ween_marlett *m = ween_caption_font();
    CHECK(m != NULL, "embedded Marlett parses");
    ween_marlett_draw(m, &s, 0x72 /* close */, 2, 2, 12, WEEN_BLACK);

    long black = 0;
    for (long i = 0; i < (long)s.w * s.h; i++)
        if (s.px[i] == WEEN_BLACK)
            black++;
    CHECK(black > 20 && black < 90, "close glyph is an X, not a blob");
    CHECK(s.px[(long)8 * s.w + 8] == WEEN_BLACK, "the X's centre is filled");

    ween_surface_write_bmp(&s, out_path("engine_marlett.bmp"));
    ween_surface_free(&s);
}

static void test_dialog_units(void)
{
    LONG base = GetDialogBaseUnits();
    int bx = LOWORD(base), by = HIWORD(base);
    printf("info: dialog base units = %d x %d\n", bx, by);
    /* Tahoma 11 ppem carries the classic GUI-font metrics. */
    CHECK(bx == 6, "horizontal base unit (avg char width) is 6");
    CHECK(by == 13, "vertical base unit (font height) is 13");

    /* The standard 50x14 DLU push button maps to the classic 75x23 px. */
    int bw = MulDiv(50, bx, 4);
    int bh = MulDiv(14, by, 8);
    printf("info: 50x14 DLU button = %d x %d px\n", bw, bh);
    CHECK(bw == 75, "50 DLU wide button is 75 px");
    CHECK(bh == 23, "14 DLU tall button is 23 px");
}

static void test_xft_dpi_parser(void)
{
    CHECK(ween_parse_xft_dpi("Xft.dpi:\t120\nXft.rgba: none\n") == 120,
          "Xft.dpi parses (tab separated)");
    CHECK(ween_parse_xft_dpi("Xft.antialias: 1\nXft.dpi: 96.5\n") == 97,
          "fractional Xft.dpi rounds");
    CHECK(ween_parse_xft_dpi("Xft.dpiX: 999\nfoo: bar\n") == 0,
          "prefix keys are not mistaken for Xft.dpi");
    CHECK(ween_parse_xft_dpi("") == 0, "empty resources yield no dpi");
}

/* DT_CALCRECT measures and draws nothing: one line keeps the corner and
 * takes the text's width and height; a paragraph broken into lines takes
 * its widest line and the height of all of them. */
static void test_drawtext_calcrect(void)
{
    ween_surface s;
    struct ween_dc dc;
    RECT r = { 4, 4, 200, 30 };
    int drawn = 0;

    ween_surface_init(&s, 200, 40);
    memset(&dc, 0, sizeof(dc));
    dc.s = &s;
    dc.clip_w = s.w;
    dc.clip_h = s.h;
    dc.text_color = RGB(0, 0, 0);
    ween_surface_clear(&s, WEEN_WHITE);
    int h = DrawTextA(&dc, "Width", -1, &r, DT_CALCRECT | DT_SINGLELINE);
    for (int i = 0; i < s.w * s.h; i++)
        if ((s.px[i] & 0xffffff) != WEEN_WHITE)
            drawn++;
    CHECK(drawn == 0, "DT_CALCRECT draws nothing");
    CHECK(r.left == 4 && r.top == 4 && r.bottom == 4 + h && h > 0,
          "DT_CALCRECT keeps the corner and gives the line's height");
    SIZE size = { 0, 0 };
    GetTextExtentPoint32A(&dc, "Width", 5, &size);
    CHECK(r.right - r.left == size.cx && size.cx > 0,
          "DT_CALCRECT gives the text's width");

    RECT p = { 0, 0, 40, 0 };
    int ph = DrawTextA(&dc, "one two three", -1, &p, DT_CALCRECT | DT_WORDBREAK);
    CHECK(ph > h && p.bottom == ph, "a broken paragraph is the height of its lines");
    CHECK(p.right > 0 && p.right <= 40, "and as wide as its widest line");

    /* A space hangs past the right edge: a box as wide as "one two" keeps
     * both words on the first line of "one two three". */
    const uint16_t pair[] = { 'o', 'n', 'e', ' ', 't', 'w', 'o' };
    RECT exact = { 0, 0, ween_strike_text_extent_w(ween_gui_font(), pair, 7), 0 };
    CHECK(DrawTextA(&dc, "one two three", -1, &exact, DT_CALCRECT | DT_WORDBREAK) == 2 * ph / 3,
          "a line as wide as the box keeps its last word");
    exact.right--;
    exact.bottom = 0;
    CHECK(DrawTextA(&dc, "one two three", -1, &exact, DT_CALCRECT | DT_WORDBREAK) == ph,
          "and a box one pixel narrower does not");

    /* A line feed ends a line in a box that would hold the whole text, with
     * DT_WORDBREAK or without it; DT_SINGLELINE keeps one line. */
    RECT wide = { 0, 0, 400, 0 };
    int two = DrawTextA(&dc, "ab\ncd", -1, &wide, DT_CALCRECT | DT_WORDBREAK);
    CHECK(two == 2 * ph / 3 && wide.bottom == two,
          "a line feed breaks a short text into two lines");
    RECT plain = { 0, 0, 400, 0 };
    CHECK(DrawTextA(&dc, "ab\r\ncd", -1, &plain, DT_CALCRECT) == two,
          "without DT_WORDBREAK too, CR LF counting as one break");
    RECT one = { 0, 0, 400, 0 };
    CHECK(DrawTextA(&dc, "ab\ncd", -1, &one, DT_CALCRECT | DT_SINGLELINE) == h,
          "DT_SINGLELINE keeps it on one line");
    ween_surface_free(&s);
}

/* The access key of a text on several lines is underlined on its line:
 * "ab\n&cd" draws more than "ab\ncd" by the line under the c. */
static void test_drawtext_prefix_lines(void)
{
    ween_surface s;
    struct ween_dc dc;
    int black[2] = { 0, 0 };
    const char *texts[2] = { "ab\ncd", "ab\n&cd" };

    ween_surface_init(&s, 60, 40);
    memset(&dc, 0, sizeof(dc));
    dc.s = &s;
    dc.clip_w = s.w;
    dc.clip_h = s.h;
    dc.text_color = RGB(0, 0, 0);
    for (int t = 0; t < 2; t++) {
        RECT r = { 0, 0, 60, 40 };
        ween_surface_clear(&s, WEEN_WHITE);
        DrawTextA(&dc, texts[t], -1, &r, DT_WORDBREAK);
        for (int i = 0; i < s.w * s.h; i++)
            black[t] += (s.px[i] & 0xffffff) == 0;
    }
    CHECK(black[1] > black[0], "the access key of a second line is underlined");
    ween_surface_free(&s);
}

/* A disabled option button's inside turns to the face, its white highlight
 * round the bottom and right does not (win32; Excel's Options > Chart). */
static void test_radio_inactive(void)
{
    ween_surface s;
    ween_surface_init(&s, 16, 16);
    ween_surface_clear(&s, WEEN_FACE);
    ween_classic_radio(&s, 0, 0, 12, 12, DFCS_BUTTONRADIO | DFCS_INACTIVE);
    CHECK((s.px[5 * s.w + 5] & 0xffffff) == (WEEN_FACE & 0xffffff),
          "a disabled option button's inside is the face");
    CHECK((s.px[5 * s.w + 11] & 0xffffff) == (WEEN_WHITE & 0xffffff) &&
              (s.px[11 * s.w + 5] & 0xffffff) == (WEEN_WHITE & 0xffffff),
          "and its highlight stays white");
    ween_surface_free(&s);
}

int main(void)
{
    /* Pin the dpi: these tests assert 96-dpi pixels and must not pick up the
     * desktop's Xft.dpi. The env override exists exactly for this. */
    setenv("WEEN32_DPI", "96", 1);

    test_classic_dialog();
    test_drawtext_clips();
    test_drawtext_calcrect();
    test_drawtext_prefix_lines();
    test_radio_inactive();
    test_text();
    test_marlett();
    test_dialog_units();
    test_xft_dpi_parser();
    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("render_test: all passed\n");
    return 0;
}
