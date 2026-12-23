/* The drawing half of GDI: a memory context with a bitmap in it, pens and
 * the shapes they draw, the raster operations, the flood fill, the device-
 * independent bitmap round trip — and the scroll bars a window wears itself.
 *
 * Several of the numbers checked here were measured off a Windows 2000
 * machine rather than reasoned about, and the comments say which: they are
 * the fidelity decisions, and a test is the only thing that keeps them from
 * being tidied away.
 */

#define _POSIX_C_SOURCE 200112L

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/ween_internal.h"

extern unsigned char ween_tahoma_ttf[];
extern unsigned int ween_tahoma_ttf_len;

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

/* A memory context with a bitmap of its own to draw on. */
static HDC scratch(int w, int h, HBITMAP *out)
{
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    SelectObject(dc, bmp);
    if (out)
        *out = bmp;
    return dc;
}

static void fill_white(HDC dc, int w, int h)
{
    RECT r = { 0, 0, w, h };
    FillRect(dc, &r, GetStockObject(WHITE_BRUSH));
}

static int black_count(HDC dc, int w, int h)
{
    int n = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (GetPixel(dc, x, y) == RGB(0, 0, 0))
                n++;
    return n;
}

/* One row of a stamp, as a string of '#' and '.', so a shape can be checked
 * against how it looks rather than against a pixel count. */
static const char *row_of(HDC dc, int x0, int y, int len, char *buf)
{
    for (int i = 0; i < len; i++)
        buf[i] = GetPixel(dc, x0 + i, y) == RGB(0, 0, 0) ? '#' : '.';
    buf[len] = 0;
    return buf;
}

static void test_memory_dc(void)
{
    HBITMAP bmp;
    HDC dc = scratch(16, 8, &bmp);
    BITMAP info;
    CHECK(dc != NULL && bmp != NULL, "a memory context takes a bitmap");
    CHECK(GetObjectA(bmp, sizeof info, &info) == (int)sizeof info &&
              info.bmWidth == 16 && info.bmHeight == 8,
          "and GetObject says how big it is");
    fill_white(dc, 16, 8);
    CHECK(GetPixel(dc, 0, 0) == RGB(255, 255, 255), "FillRect reaches it");
    SetPixel(dc, 3, 4, RGB(0, 0, 0));
    CHECK(GetPixel(dc, 3, 4) == RGB(0, 0, 0), "and so does SetPixel");
    DeleteDC(dc);
    DeleteObject(bmp);
}

static void test_rops(void)
{
    HBITMAP sb, db;
    HDC src = scratch(8, 8, &sb), dst = scratch(8, 8, &db);
    fill_white(src, 8, 8);
    SetPixel(src, 1, 1, RGB(0, 0, 0));
    fill_white(dst, 8, 8);

    BitBlt(dst, 0, 0, 8, 8, src, 0, 0, SRCCOPY);
    CHECK(GetPixel(dst, 1, 1) == RGB(0, 0, 0) &&
              GetPixel(dst, 2, 2) == RGB(255, 255, 255),
          "SRCCOPY copies the source");

    PatBlt(dst, 0, 0, 8, 8, DSTINVERT);
    CHECK(GetPixel(dst, 1, 1) == RGB(255, 255, 255) &&
              GetPixel(dst, 2, 2) == RGB(0, 0, 0),
          "DSTINVERT turns it inside out, with no source at all");

    fill_white(dst, 8, 8);
    BitBlt(dst, 0, 0, 8, 8, src, 0, 0, SRCINVERT);
    CHECK(GetPixel(dst, 1, 1) == RGB(255, 255, 255),
          "SRCINVERT is the exclusive or of the two");

    /* A blit with the extents negative mirrors, which is how Flip works.
     * The rectangle runs back from where it starts, so a mirror onto the
     * same size starts one past the right edge. */
    fill_white(dst, 8, 8);
    StretchBlt(dst, 8, 0, -8, 8, src, 0, 0, 8, 8, SRCCOPY);
    CHECK(GetPixel(dst, 6, 1) == RGB(0, 0, 0),
          "a negative width mirrors what is blitted");

    DeleteDC(src);
    DeleteDC(dst);
    DeleteObject(sb);
    DeleteObject(db);
}

static void test_pens(void)
{
    HBITMAP bmp;
    HDC dc = scratch(24, 24, &bmp);
    char buf[32];
    HPEN pen;

    /* The stamp a wide pen puts down, measured off a Windows 2000 Paint by
     * clicking its line tool at each width: two across is a full square,
     * three a plus, four and five squares with the corners taken off. */
    fill_white(dc, 24, 24);
    pen = CreatePen(PS_SOLID, 3, RGB(0, 0, 0));
    SelectObject(dc, pen);
    MoveToEx(dc, 10, 10, NULL);
    LineTo(dc, 10, 10);
    CHECK(strcmp(row_of(dc, 8, 9, 5, buf), "..#..") == 0 &&
              strcmp(row_of(dc, 8, 10, 5, buf), ".###.") == 0 &&
              strcmp(row_of(dc, 8, 11, 5, buf), "..#..") == 0,
          "a three-pixel pen is a plus, and a line of no length draws it");
    DeleteObject(pen);

    /* The extra pixel of an even width goes above and left. */
    fill_white(dc, 24, 24);
    pen = CreatePen(PS_SOLID, 2, RGB(0, 0, 0));
    SelectObject(dc, pen);
    MoveToEx(dc, 4, 10, NULL);
    LineTo(dc, 20, 10);
    CHECK(GetPixel(dc, 10, 9) == RGB(0, 0, 0) &&
              GetPixel(dc, 10, 10) == RGB(0, 0, 0) &&
              GetPixel(dc, 10, 11) != RGB(0, 0, 0),
          "a two-pixel line covers the row above the one it is on");
    DeleteObject(pen);

    /* A one-pixel line leaves its last point to whatever comes next. */
    fill_white(dc, 24, 24);
    pen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));
    SelectObject(dc, pen);
    MoveToEx(dc, 4, 4, NULL);
    LineTo(dc, 9, 4);
    CHECK(black_count(dc, 24, 24) == 5 && GetPixel(dc, 8, 4) == RGB(0, 0, 0) &&
              GetPixel(dc, 9, 4) != RGB(0, 0, 0),
          "a one-pixel line stops one short of where it was going");
    DeleteObject(pen);

    SelectObject(dc, GetStockObject(BLACK_PEN));
    DeleteDC(dc);
    DeleteObject(bmp);
}

static void test_shapes(void)
{
    HBITMAP bmp;
    HDC dc = scratch(32, 32, &bmp);
    fill_white(dc, 32, 32);
    SelectObject(dc, GetStockObject(BLACK_PEN));
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, 4, 4, 14, 12);
    /* GDI's rectangle stops one short of its right and bottom edge. */
    CHECK(GetPixel(dc, 13, 4) == RGB(0, 0, 0) &&
              GetPixel(dc, 14, 4) != RGB(0, 0, 0) &&
              GetPixel(dc, 4, 11) == RGB(0, 0, 0) &&
              GetPixel(dc, 4, 12) != RGB(0, 0, 0),
          "a rectangle stops one short of its far corner");
    CHECK(GetPixel(dc, 8, 8) == RGB(255, 255, 255),
          "and a null brush leaves the middle alone");

    fill_white(dc, 32, 32);
    SelectObject(dc, GetStockObject(BLACK_BRUSH));
    Rectangle(dc, 4, 4, 14, 12);
    CHECK(GetPixel(dc, 8, 8) == RGB(0, 0, 0), "a black one fills it");

    fill_white(dc, 32, 32);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, 4, 4, 20, 20);
    CHECK(GetPixel(dc, 11, 4) == RGB(0, 0, 0) &&
              GetPixel(dc, 4, 4) != RGB(0, 0, 0),
          "an ellipse touches the middle of its box's edge, not the corner");

    /* A flat ellipse: its outline is the same turned upside down. The upper
     * half was joined one row late, and the top row came out a few pixels
     * wide over a bottom row of the right width. */
    fill_white(dc, 32, 32);
    Ellipse(dc, 1, 4, 31, 14);
    {
        int same = 1, top = 0;
        for (int y = 4; y < 14; y++)
            for (int x = 0; x < 32; x++)
                if (GetPixel(dc, x, y) != GetPixel(dc, x, 17 - y))
                    same = 0;
        for (int x = 0; x < 32; x++)
            top += GetPixel(dc, x, 4) == RGB(0, 0, 0);
        CHECK(same, "the outline of an ellipse mirrors top to bottom");
        CHECK(top > 6, "and its top row is as wide as its bottom row");
    }

    DeleteDC(dc);
    DeleteObject(bmp);
}

static void test_flood(void)
{
    HBITMAP bmp;
    HDC dc = scratch(20, 20, &bmp);
    HBRUSH red = CreateSolidBrush(RGB(255, 0, 0));
    fill_white(dc, 20, 20);
    SelectObject(dc, GetStockObject(BLACK_PEN));
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, 2, 2, 12, 12);
    SelectObject(dc, red);
    ExtFloodFill(dc, 6, 6, GetPixel(dc, 6, 6), FLOODFILLSURFACE);
    CHECK(GetPixel(dc, 6, 6) == RGB(255, 0, 0),
          "a flood fill fills where it starts");
    CHECK(GetPixel(dc, 16, 16) == RGB(255, 255, 255),
          "and does not leak past the outline");
    DeleteObject(red);
    DeleteDC(dc);
    DeleteObject(bmp);
}

static void test_dibits(void)
{
    HBITMAP bmp;
    HDC dc = scratch(4, 3, &bmp);
    unsigned char bits[3 * 12]; /* four 24-bit pixels is twelve bytes a row */
    BITMAPINFO info;
    fill_white(dc, 4, 3);
    SetPixel(dc, 0, 0, RGB(255, 0, 0));

    memset(&info, 0, sizeof info);
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = 4;
    info.bmiHeader.biHeight = 3; /* positive: the bottom row comes first */
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 24;
    CHECK(GetDIBits(dc, bmp, 0, 3, bits, &info, DIB_RGB_COLORS) == 3,
          "GetDIBits hands back every row asked for");
    /* the top-left pixel is red, and in a bottom-up DIB it is in the last row */
    CHECK(bits[2 * 12 + 0] == 0 && bits[2 * 12 + 1] == 0 &&
              bits[2 * 12 + 2] == 0xff,
          "bottom-up, with blue first, as a .bmp holds it");

    /* and back again */
    bits[2 * 12 + 0] = 0xff;
    bits[2 * 12 + 2] = 0;
    SetDIBits(dc, bmp, 0, 3, bits, &info, DIB_RGB_COLORS);
    CHECK(GetPixel(dc, 0, 0) == RGB(0, 0, 255), "SetDIBits puts them back");

    DeleteDC(dc);
    DeleteObject(bmp);
}

static void test_viewport(void)
{
    HBITMAP bmp;
    HDC dc = scratch(20, 20, &bmp);
    POINT prev;
    fill_white(dc, 20, 20);
    SetViewportOrgEx(dc, 5, 5, &prev);
    CHECK(prev.x == 0 && prev.y == 0, "the origin starts at the corner");
    SetPixel(dc, 1, 1, RGB(0, 0, 0));
    SetViewportOrgEx(dc, 0, 0, NULL);
    CHECK(GetPixel(dc, 6, 6) == RGB(0, 0, 0),
          "and moving it moves everything drawn through it");
    DeleteDC(dc);
    DeleteObject(bmp);
}

/* The bars a window wears itself: the client rectangle loses their width,
 * and SetScrollInfo clamps the position to the last full page. */
static LRESULT CALLBACK test_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    return DefWindowProcA(w, m, wp, lp);
}

static void test_window_scrollbars(void)
{
    WNDCLASSA wc;
    HWND win, plain;
    RECT with, without;
    SCROLLINFO si;
    int bar = GetSystemMetrics(SM_CXVSCROLL);

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = test_proc;
    wc.lpszClassName = "ween32ScrollTest";
    RegisterClassA(&wc);

    plain = CreateWindowExA(0, "ween32ScrollTest", "plain",
                            WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 200,
                            NULL, NULL, NULL, NULL);
    win = CreateWindowExA(0, "ween32ScrollTest", "with bars",
                          WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_HSCROLL |
                              WS_VSCROLL,
                          0, 0, 300, 200, NULL, NULL, NULL, NULL);
    GetClientRect(plain, &without);
    GetClientRect(win, &with);
    CHECK(without.right - with.right == bar &&
              without.bottom - with.bottom == bar,
          "a window with scroll bars has that much less client area");

    memset(&si, 0, sizeof si);
    si.cbSize = sizeof si;
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = 99;
    si.nPage = 20;
    si.nPos = 95;
    SetScrollInfo(win, SB_VERT, &si, FALSE);
    CHECK(GetScrollPos(win, SB_VERT) == 80,
          "and a position past the last full page is pulled back to it");

    si.fMask = SIF_ALL;
    CHECK(GetScrollInfo(win, SB_VERT, &si) && si.nMax == 99 && si.nPage == 20,
          "GetScrollInfo gives the range back");

    ShowScrollBar(win, SB_BOTH, FALSE);
    GetClientRect(win, &with);
    CHECK(with.right == without.right && with.bottom == without.bottom,
          "hiding them gives the client area back");

    DestroyWindow(win);
    DestroyWindow(plain);
}

/* A pattern brush from a one-bit bitmap: the 0 bits in the text colour, the
 * 1 bits in the background colour, tiled from the brush origin. */
static void test_pattern_brush(void)
{
    static const unsigned char bits[16] = { 0x55, 0, 0xAA, 0, 0x55, 0, 0xAA, 0,
                                            0x55, 0, 0xAA, 0, 0x55, 0, 0xAA, 0 };
    HBITMAP own;
    HDC dc = scratch(16, 16, &own);
    HBITMAP mono = CreateBitmap(8, 8, 1, 1, bits);
    HBRUSH brush = CreatePatternBrush(mono);
    RECT r = { 0, 0, 16, 16 };
    char buf[32];
    DeleteObject(mono);
    CHECK(brush != NULL, "a pattern brush is made from a one-bit bitmap");
    SetTextColor(dc, RGB(0, 0, 0));
    SetBkColor(dc, RGB(255, 255, 255));
    FillRect(dc, &r, brush);
    CHECK(strcmp(row_of(dc, 0, 0, 8, buf), "#.#.#.#.") == 0 &&
              strcmp(row_of(dc, 0, 1, 8, buf), ".#.#.#.#") == 0,
          "its 0 bits take the text colour, its 1 bits the background");
    SetBrushOrgEx(dc, 1, 0, NULL);
    FillRect(dc, &r, brush);
    CHECK(strcmp(row_of(dc, 0, 0, 8, buf), ".#.#.#.#") == 0,
          "and it starts at the brush origin");
    SetTextColor(dc, RGB(255, 0, 0));
    FillRect(dc, &r, brush);
    CHECK(GetPixel(dc, 1, 0) == RGB(255, 0, 0) &&
              GetPixel(dc, 0, 0) == RGB(255, 255, 255),
          "with whatever colours the DC has when it fills");
    DeleteObject(brush);
    {
        /* White but for its pixel (0, 0), tiled from (3, 1): the black
         * pixels of a 16 x 16 fill are exactly (3, 1), (11, 1), (3, 9) and
         * (11, 9). */
        static const unsigned char dot[16] = { 0x7F, 0, 0xFF, 0, 0xFF, 0, 0xFF, 0,
                                               0xFF, 0, 0xFF, 0, 0xFF, 0, 0xFF, 0 };
        HBITMAP one = CreateBitmap(8, 8, 1, 1, dot);
        HBRUSH tile = CreatePatternBrush(one);
        int x, y, black = 0, placed = 1;
        DeleteObject(one);
        SetTextColor(dc, RGB(0, 0, 0));
        SetBkColor(dc, RGB(255, 255, 255));
        SetBrushOrgEx(dc, 3, 1, NULL);
        FillRect(dc, &r, tile);
        for (y = 0; y < 16; y++)
            for (x = 0; x < 16; x++)
                if (GetPixel(dc, x, y) == RGB(0, 0, 0)) {
                    black++;
                    placed = placed && x % 8 == 3 && y % 8 == 1;
                }
        CHECK(black == 4 && placed,
              "a tile of one dot repeats every 8 pixels from the brush origin");
        DeleteObject(tile);
    }
    {
        /* A bitmap of 3 x 2, red at (0, 0) and white elsewhere, tiled whole
         * from (1, 0), as NT tiles a brush of any size: red falls every 3
         * pixels across and every 2 down. */
        static const unsigned char px[3 * 2 * 3] = {
            0, 0, 255, 255, 255, 255, 255, 255, 255,
            255, 255, 255, 255, 255, 255, 255, 255, 255};
        HBITMAP small = CreateBitmap(3, 2, 1, 24, px);
        HBRUSH tile = CreatePatternBrush(small);
        int x, y, red = 0, placed = 1;
        DeleteObject(small);
        SetBrushOrgEx(dc, 1, 0, NULL);
        FillRect(dc, &r, tile);
        for (y = 0; y < 16; y++)
            for (x = 0; x < 16; x++)
                if (GetPixel(dc, x, y) == RGB(255, 0, 0)) {
                    red++;
                    placed = placed && x % 3 == 1 && y % 2 == 0;
                }
        CHECK(red == 5 * 8 && placed,
              "a bitmap of 3 x 2 is tiled whole, not cut to 8 x 8");
        DeleteObject(tile);
        SetBrushOrgEx(dc, 0, 0, NULL);
    }
    DeleteDC(dc);
    DeleteObject(own);
}

/* A SCROLLBAR control fills its track with what its parent answers to
 * WM_CTLCOLORSCROLLBAR, in the colours the parent set; DefWindowProc
 * answers with the face and white checker. */
static int g_black_track;

static LRESULT CALLBACK ctlcolor_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_CTLCOLORSCROLLBAR && g_black_track) {
        HDC dc = (HDC)wp;
        SetTextColor(dc, RGB(0, 0, 0));
        SetBkColor(dc, RGB(255, 255, 255));
        return (LRESULT)ween_halftone_brush();
    }
    return DefWindowProcA(w, m, wp, lp);
}

static void test_ctlcolor_scrollbar(void)
{
    WNDCLASSA wc;
    HWND host, bar;
    HDC dc;
    SCROLLINFO si;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = ctlcolor_proc;
    wc.lpszClassName = "ween32CtlColorTest";
    RegisterClassA(&wc);
    host = CreateWindowExA(0, "ween32CtlColorTest", "host",
                           WS_POPUP | WS_VISIBLE, 0, 0, 200, 200, NULL, NULL,
                           NULL, NULL);
    bar = CreateWindowExA(0, "SCROLLBAR", "", WS_CHILD | WS_VISIBLE | SBS_VERT,
                          0, 0, 16, 120, host, NULL, NULL, NULL);
    memset(&si, 0, sizeof si);
    si.cbSize = sizeof si;
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 1;
    si.nMax = 100;
    si.nPage = 10;
    si.nPos = 1;
    SetScrollInfo(bar, SB_CTL, &si, FALSE);
    UpdateWindow(host);
    dc = GetDC(bar);
    /* below the thumb, at the bar's foot: the track starts at row 16 */
    CHECK(GetPixel(dc, 4, 100) == GetSysColor(COLOR_BTNFACE) &&
              GetPixel(dc, 5, 100) == RGB(255, 255, 255),
          "by default the track is the face and white checker");
    ReleaseDC(bar, dc);
    g_black_track = 1;
    InvalidateRect(bar, NULL, FALSE);
    UpdateWindow(host);
    dc = GetDC(bar);
    CHECK(GetPixel(dc, 4, 100) == RGB(0, 0, 0) &&
              GetPixel(dc, 5, 100) == RGB(255, 255, 255),
          "and in the colours its parent sets for WM_CTLCOLORSCROLLBAR");
    ReleaseDC(bar, dc);
    DestroyWindow(host);
}

/* A bar too short for two whole arrows: each arrow takes half of it, an
 * odd length leaves one row of track between them, and the marks are the
 * ones measured on Windows 2000 (the vertical bar of a workbook window of
 * Excel, from 12 to 31 pixels long). */
static int black_run(HDC dc, int y, int *first, int *last)
{
    int n = 0;
    for (int x = 0; x < 16; x++)
        if (GetPixel(dc, x, y) == RGB(0, 0, 0)) {
            if (!n)
                *first = x;
            *last = x;
            n++;
        }
    return n;
}

static void test_short_scrollbar(void)
{
    /* the length of the bar, then for each arrow the rows of its mark from
     * the top of its button: row, first column, last column; -1 ends */
    static const struct {
        int len;
        int up[3][3], down[3][3];
        const char *name;
    } cases[] = {
        { 12, { { 3, 7, 7 }, { -1, 0, 0 } }, { { 2, 7, 7 }, { -1, 0, 0 } },
          "a bar of 12: two arrows of 6, each mark one pixel" },
        { 16, { { 3, 8, 8 }, { 4, 7, 9 }, { -1, 0, 0 } },
          { { 3, 7, 9 }, { 4, 8, 8 }, { -1, 0, 0 } },
          "a bar of 16: two arrows of 8, each mark two rows" },
        { 29, { { 4, 7, 7 }, { 5, 6, 8 }, { 6, 5, 9 } },
          { { 7, 5, 9 }, { 8, 6, 8 }, { 9, 7, 7 } },
          "a bar of 29: two arrows of 14 and a row of track" },
    };
    HWND host = CreateWindowExA(0, "ween32CtlColorTest", "host",
                                WS_POPUP | WS_VISIBLE, 0, 0, 200, 200, NULL,
                                NULL, NULL, NULL);
    g_black_track = 0;
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        int len = cases[c].len, a = len / 2, ok = 1;
        HWND bar = CreateWindowExA(0, "SCROLLBAR", "",
                                   WS_CHILD | WS_VISIBLE | SBS_VERT, 0, 0, 16,
                                   len, host, NULL, NULL, NULL);
        HDC dc;
        UpdateWindow(host);
        dc = GetDC(bar);
        for (int which = 0; which < 2; which++) {
            const int (*rows)[3] = which ? cases[c].down : cases[c].up;
            int top = which ? len - a : 0, k = 0;
            /* each button is a raised edge of its own: white under its
             * first row, the dark line at its foot */
            ok = ok && GetPixel(dc, 1, top + 1) == RGB(255, 255, 255) &&
                 GetPixel(dc, 4, top + a - 1) == RGB(64, 64, 64);
            for (int y = 0; y < a; y++) {
                int first = 0, last = 0, n = black_run(dc, top + y, &first, &last);
                if (k < 3 && rows[k][0] == y) {
                    ok = ok && n == rows[k][2] - rows[k][1] + 1 &&
                         first == rows[k][1] && last == rows[k][2];
                    k++;
                } else
                    ok = ok && n == 0;
            }
            ok = ok && (k == 3 || rows[k][0] == -1);
        }
        if (len % 2) /* the row between the arrows is track */
            ok = ok && GetPixel(dc, 4, a) != GetPixel(dc, 5, a);
        CHECK(ok, cases[c].name);
        ReleaseDC(bar, dc);
        DestroyWindow(bar);
    }
    {
        /* a press in the second half of a short bar is its down arrow */
        ween_sbstate st = { 5, 1, 100, 10, 1 };
        int grab;
        CHECK(ween_sb_arrow(12) == 6 && ween_sb_arrow(31) == 15 &&
                  ween_sb_arrow(32) == 16 && ween_sb_arrow(200) == 16,
              "an arrow is half a bar shorter than two of them");
        CHECK(ween_sb_click(7, 12, &st, &grab) == 6 &&
                  ween_sb_click(5, 12, &st, &grab) == 4,
              "and a press on each half of a short bar scrolls a line");
    }
    DestroyWindow(host);
}

/* DrawFocusRect, whose dots were measured against the machine while Paint's
 * page was being sized: the pattern falls on the coordinates of the window
 * being drawn in, and the corner where two of the four inverted strips
 * overlap comes out blank because inverting twice is not drawing. */
static void test_focus_rect(void)
{
    HBITMAP bmp;
    HDC dc = scratch(40, 20, &bmp);
    RECT all = {0, 0, 40, 20};
    HBRUSH white = (HBRUSH)GetStockObject(WHITE_BRUSH);
    /* a corner on an even sum, so that the pixel the top and the left both
     * want is one the pattern would otherwise have filled */
    RECT r = {2, 4, 20, 12};
    FillRect(dc, &all, white);
    DrawFocusRect(dc, &r);
    CHECK(GetPixel(dc, 2, 4) == RGB(255, 255, 255),
          "the corner two of a focus rectangle's sides share is left blank");
    CHECK(GetPixel(dc, 4, 4) == RGB(0, 0, 0) &&
              GetPixel(dc, 6, 4) == RGB(0, 0, 0),
          "its top is dotted on the even sum of its coordinates");
    CHECK(GetPixel(dc, 5, 4) == RGB(255, 255, 255) &&
              GetPixel(dc, 7, 4) == RGB(255, 255, 255),
          "and blank on the odd one");
    CHECK(GetPixel(dc, 2, 6) == RGB(0, 0, 0) &&
              GetPixel(dc, 2, 5) == RGB(255, 255, 255),
          "its left side keeps the same pattern going down");
    /* drawn twice, it is gone again: that is what makes a rubber band cheap */
    DrawFocusRect(dc, &r);
    CHECK(GetPixel(dc, 4, 4) == RGB(255, 255, 255),
          "drawn a second time it takes itself away");
    DeleteDC(dc);
    DeleteObject(bmp);
}

/* IntersectClipRect: what a drag past the edge of Paint's picture is cut
 * with. The rectangle is in the caller's coordinates when it is given and in
 * the window's from then on, so moving the origin afterwards does not move
 * the clip with it. */
static void test_clip_rect(void)
{
    HBITMAP bmp;
    HDC dc = scratch(40, 20, &bmp);
    RECT all = {0, 0, 40, 20};
    RECT half = {0, 0, 40, 20};
    HBRUSH white = (HBRUSH)GetStockObject(WHITE_BRUSH);
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    FillRect(dc, &all, white);
    CHECK(IntersectClipRect(dc, 10, 5, 20, 15) == SIMPLEREGION,
          "IntersectClipRect narrows the context to a rectangle");
    FillRect(dc, &half, black);
    CHECK(GetPixel(dc, 10, 5) == RGB(0, 0, 0) &&
              GetPixel(dc, 19, 14) == RGB(0, 0, 0),
          "a fill of the whole thing reaches the corners it left");
    CHECK(GetPixel(dc, 9, 5) == RGB(255, 255, 255) &&
              GetPixel(dc, 20, 14) == RGB(255, 255, 255) &&
              GetPixel(dc, 10, 4) == RGB(255, 255, 255) &&
              GetPixel(dc, 19, 15) == RGB(255, 255, 255),
          "and nothing outside them");
    /* a line, which goes by another path than a fill */
    FillRect(dc, &all, white); /* clipped: only the middle goes white again */
    SelectObject(dc, GetStockObject(BLACK_PEN));
    MoveToEx(dc, 0, 8, NULL);
    LineTo(dc, 40, 8);
    CHECK(GetPixel(dc, 5, 8) == RGB(255, 255, 255) &&
              GetPixel(dc, 12, 8) == RGB(0, 0, 0),
          "a line is cut at the same edge");
    /* narrowing again only ever narrows */
    CHECK(IntersectClipRect(dc, 0, 0, 12, 20) == SIMPLEREGION,
          "narrowing it again is an intersection, not a replacement");
    FillRect(dc, &all, black);
    CHECK(GetPixel(dc, 15, 10) == RGB(255, 255, 255),
          "so what the first rectangle left out stays out");
    /* and the NULL region takes the clip away */
    CHECK(SelectClipRgn(dc, NULL) == SIMPLEREGION, "SelectClipRgn takes NULL");
    FillRect(dc, &all, black);
    CHECK(GetPixel(dc, 30, 18) == RGB(0, 0, 0),
          "after which the whole context is drawn in again");
    DeleteDC(dc);
    DeleteObject(bmp);
}

/* Text with lfEscapement 2700 reads downwards from the reference point, its
 * cell to the left of x; 900 reads upwards, its cell to the right; 1800 is
 * upside down. Each is the level text turned about the point, pixel for
 * pixel. */
static void test_turned_text(void)
{
    enum { W = 64, H = 64, X = 32, Y = 32 };
    static int level[H][W];
    HBITMAP own;
    HDC dc = scratch(W, H, &own);
    LOGFONTA lf = { 0 };
    lf.lfHeight = -11;
    strcpy(lf.lfFaceName, "Tahoma");
    HFONT flat = CreateFontIndirectA(&lf);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0, 0, 0));
    SelectObject(dc, flat);
    fill_white(dc, W, H);
    TextOutA(dc, X, Y, "Fl", 2);
    int ink = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            level[y][x] = GetPixel(dc, x, y) == RGB(0, 0, 0);
            ink += level[y][x];
        }
    CHECK(ink > 0, "level text draws");
    static const int angles[] = { 2700, 900, 1800 };
    static const char *names[] = {
        "escapement 2700 turns the text a quarter clockwise about its point",
        "escapement 900 turns it a quarter the other way",
        "escapement 1800 turns it upside down",
    };
    for (int a = 0; a < 3; a++) {
        lf.lfEscapement = angles[a];
        HFONT turned = CreateFontIndirectA(&lf);
        SelectObject(dc, turned);
        fill_white(dc, W, H);
        TextOutA(dc, X, Y, "Fl", 2);
        int same = 1;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                int u = x - X, v = y - Y, lx, ly;
                if (angles[a] == 2700) {
                    lx = X + v;
                    ly = Y - u - 1;
                } else if (angles[a] == 900) {
                    lx = X - v - 1;
                    ly = Y + u;
                } else {
                    lx = X - u - 1;
                    ly = Y - v - 1;
                }
                int want = lx >= 0 && ly >= 0 && lx < W && ly < H && level[ly][lx];
                if (want != (GetPixel(dc, x, y) == RGB(0, 0, 0)))
                    same = 0;
            }
        CHECK(same, names[a]);
        SelectObject(dc, flat);
        DeleteObject(turned);
    }
    DeleteObject(flat);
    DeleteDC(dc);
    DeleteObject(own);
}

/* Text at any angle: each inked pixel, turned back about the reference
 * point, falls on ink of the level text, and the text goes the way the
 * angle says (counter-clockwise from the right, as lfEscapement). */
static void test_angled_text(void)
{
    enum { W = 96, H = 96, X = 40, Y = 48 };
    static int level[H][W];
    HBITMAP own;
    HDC dc = scratch(W, H, &own);
    LOGFONTA lf = { 0 };
    lf.lfHeight = -11;
    strcpy(lf.lfFaceName, "Tahoma");
    HFONT flat = CreateFontIndirectA(&lf);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0, 0, 0));
    SelectObject(dc, flat);
    fill_white(dc, W, H);
    TextOutA(dc, X, Y, "Flat", 4);
    int ink = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            level[y][x] = GetPixel(dc, x, y) == RGB(0, 0, 0);
            ink += level[y][x];
        }
    CHECK(ink > 0, "level text draws at 0");
    static const int angles[] = { 0, 450, 900, -600 };
    static const char *names[] = {
        "escapement 0 is the level text",
        "escapement 450 turns the text an eighth up about its point",
        "escapement 900 reads upwards",
        "escapement -600 turns it down, two thirds of a quarter",
    };
    for (int a = 0; a < 4; a++) {
        lf.lfEscapement = angles[a];
        HFONT turned = CreateFontIndirectA(&lf);
        SelectObject(dc, turned);
        fill_white(dc, W, H);
        TextOutA(dc, X, Y, "Flat", 4);
        double t = angles[a] * 3.14159265358979323846 / 1800.0;
        int count = 0, on_level = 0;
        double sum_u = 0, sum_v = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                if (GetPixel(dc, x, y) != RGB(0, 0, 0))
                    continue;
                double dx = x + 0.5 - X, dy = y + 0.5 - Y;
                double u = dx * cos(t) - dy * sin(t);
                double v = dx * sin(t) + dy * cos(t);
                int lx = X + (int)floor(u), ly = Y + (int)floor(v);
                count++;
                if (lx >= 0 && ly >= 0 && lx < W && ly < H && level[ly][lx])
                    on_level++;
                sum_u += dx;
                sum_v += dy;
            }
        /* Turned, the ink keeps about its count, every pixel of it from
         * the level ink, and its middle lies along the baseline turned. */
        double mx = sum_u / count, my = sum_v / count;
        double along = mx * cos(t) - my * sin(t);
        int ok = count > ink * 7 / 10 && count < ink * 13 / 10 &&
                 on_level == count && along > 4;
        if (angles[a] == 0)
            ok = ok && count == ink;
        CHECK(ok, names[a]);
        SelectObject(dc, flat);
        DeleteObject(turned);
    }
    DeleteObject(flat);
    DeleteDC(dc);
    DeleteObject(own);
}

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

static void put32(unsigned char *p, unsigned long v)
{
    put16(p, (unsigned)(v >> 16));
    put16(p + 2, (unsigned)v);
}

/* A copy of the built-in Tahoma with a 'tdmx' table appended: the widths
 * of the font turned a quarter at 11 ppem, every glyph 9. */
static unsigned char *tahoma_with_turned_widths(size_t *len)
{
    const unsigned char *t = ween_tahoma_ttf;
    unsigned n = (unsigned)(t[4] << 8 | t[5]);
    unsigned glyphs = 0;
    for (unsigned i = 0; i < n; i++)
        if (!memcmp(t + 12 + 16 * i, "maxp", 4)) {
            const unsigned char *e = t + 12 + 16 * i;
            unsigned long off = (unsigned long)e[8] << 24 | e[9] << 16 | e[10] << 8 | e[11];
            glyphs = (unsigned)(t[off + 4] << 8 | t[off + 5]);
        }
    size_t record = (2 + glyphs + 3) / 4 * 4;
    size_t body = ween_tahoma_ttf_len + 16; /* the directory grows by one */
    size_t table = 8 + record;
    unsigned char *f = calloc(1, body + table);
    memcpy(f, t, 12 + 16 * n);
    memcpy(f + 12 + 16 * (n + 1), t + 12 + 16 * n,
           ween_tahoma_ttf_len - 12 - 16 * n);
    put16(f + 4, n + 1);
    for (unsigned i = 0; i < n; i++) {
        unsigned char *e = f + 12 + 16 * i;
        unsigned long off = (unsigned long)e[8] << 24 | e[9] << 16 | e[10] << 8 | e[11];
        put32(e + 8, off + 16);
    }
    unsigned char *e = f + 12 + 16 * n;
    memcpy(e, "tdmx", 4);
    put32(e + 8, body);
    put32(e + 12, table);
    unsigned char *x = f + body;
    put16(x + 2, 1);
    put32(x + 4, record);
    x[8] = 11;
    x[9] = 9;
    memset(x + 10, 9, glyphs);
    *len = body + table;
    return f;
}

/* Windows lays text turned a quarter out with widths of its own, which a
 * font may carry in a 'tdmx' table: turned text is then measured and drawn
 * with them, level text and text turned upside down are not. */
static void test_turned_widths(void)
{
    enum { W = 64, H = 64, X = 40, Y = 8 };
    size_t len;
    unsigned char *bytes = tahoma_with_turned_widths(&len);
    DWORD count = 0;
    HANDLE added = AddFontMemResourceEx(bytes, (DWORD)len, NULL, &count);
    CHECK(added && count == 1, "a Tahoma with turned widths is added");
    HBITMAP own;
    HDC dc = scratch(W, H, &own);
    LOGFONTA lf = { 0 };
    lf.lfHeight = -11;
    lf.lfWeight = FW_NORMAL;
    strcpy(lf.lfFaceName, "Tahoma");
    HFONT flat = CreateFontIndirectA(&lf);
    lf.lfEscapement = 2700;
    HFONT down = CreateFontIndirectA(&lf);
    lf.lfEscapement = 1800;
    HFONT over = CreateFontIndirectA(&lf);
    SIZE level = { 0 }, turned = { 0 }, half = { 0 };
    SelectObject(dc, flat);
    GetTextExtentPoint32A(dc, "ili", 3, &level);
    SelectObject(dc, down);
    GetTextExtentPoint32A(dc, "ili", 3, &turned);
    SelectObject(dc, over);
    GetTextExtentPoint32A(dc, "ili", 3, &half);
    CHECK(turned.cx == 27, "text turned a quarter is measured with the turned widths");
    CHECK(level.cx != 27 && half.cx == level.cx,
          "level text and text upside down are not");

    SelectObject(dc, down);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0, 0, 0));
    fill_white(dc, W, H);
    TextOutA(dc, X, Y, "ili", 3);
    int rows[3] = { -1, -1, -1 }, k = 0, prev = 0;
    for (int y = 0; y < H && k < 3; y++) {
        int ink = 0;
        for (int x = 0; x < W; x++)
            ink |= GetPixel(dc, x, y) == RGB(0, 0, 0);
        if (ink && !prev)
            rows[k++] = y;
        prev = ink;
    }
    CHECK(rows[0] >= Y && rows[1] - rows[0] == 9 && rows[2] - rows[1] == 9,
          "and drawn with them: each letter 9 down from the one before");
    SelectObject(dc, flat);
    DeleteObject(down);
    DeleteObject(over);
    DeleteObject(flat);
    DeleteDC(dc);
    DeleteObject(own);
    RemoveFontMemResourceEx(added);
    free(bytes);
}

int main(void)
{
    setenv("WEEN32_HEADLESS", "1", 1);
    setenv("WEEN32_DPI", "96", 1);
    test_memory_dc();
    test_rops();
    test_pens();
    test_shapes();
    test_flood();
    test_dibits();
    test_viewport();
    test_window_scrollbars();
    test_focus_rect();
    test_clip_rect();
    test_pattern_brush();
    test_ctlcolor_scrollbar();
    test_short_scrollbar();
    test_turned_text();
    test_angled_text();
    test_turned_widths();
    printf(g_failures ? "%d failure(s)\n" : "draw_test: all passed\n",
           g_failures);
    return g_failures ? 1 : 0;
}
