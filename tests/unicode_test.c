/* Text in UTF-16: the W functions draw and measure it, the A functions read
 * their bytes in code page 1252 and come to the same pixels, and the
 * conversions of KERNEL32 agree with both. Windows and their messages,
 * menus and dialogs are in wide_test.c, the registry in registry_test.c
 * (docs of Exzel, phase 0, item 7). */

#define _POSIX_C_SOURCE 200112L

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

enum { W = 80, H = 20 };

static HBITMAP g_bmp;

static HDC scratch(void)
{
    HDC dc = CreateCompatibleDC(NULL);
    g_bmp = CreateCompatibleBitmap(dc, W, H);
    SelectObject(dc, g_bmp);
    return dc;
}

static void clear(HDC dc)
{
    RECT r = { 0, 0, W, H };
    FillRect(dc, &r, GetStockObject(WHITE_BRUSH));
}

/* The black pixels of the picture, one bit a pixel. */
static void picture(HDC dc, unsigned char *out)
{
    memset(out, 0, W * H / 8 + 1);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (GetPixel(dc, x, y) == RGB(0, 0, 0))
                out[(y * W + x) / 8] |= (unsigned char)(1 << ((y * W + x) % 8));
}

static int ink(const unsigned char *p)
{
    int n = 0;
    for (int i = 0; i < W * H / 8 + 1; i++)
        for (int b = 0; b < 8; b++)
            n += (p[i] >> b) & 1;
    return n;
}

int main(void)
{
    HDC dc = scratch();
    unsigned char a[W * H / 8 + 1], w[W * H / 8 + 1];
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0, 0, 0));

    /* The euro sign is 0x80 in code page 1252 and U+20AC in UTF-16. */
    static const WCHAR euro_w[] = { 0x20AC, '5', 0 };
    clear(dc);
    TextOutA(dc, 2, 2, "\x80" "5", 2);
    picture(dc, a);
    clear(dc);
    TextOutW(dc, 2, 2, euro_w, -1);
    picture(dc, w);
    CHECK(ink(w) > 0, "TextOutW draws the euro sign");
    CHECK(!memcmp(a, w, sizeof a), "and TextOutA draws the same pixels from 0x80");

    {
        SIZE sa, sw;
        GetTextExtentPoint32A(dc, "\x80" "5", 2, &sa);
        GetTextExtentPoint32W(dc, euro_w, 2, &sw);
        CHECK(sa.cx == sw.cx && sa.cy == sw.cy && sw.cx > 0,
              "GetTextExtentPoint32W measures what the A form measures");
    }

    /* A Cyrillic letter has no byte in 1252: only the W form can name it.
     * (Wine's Tahoma has Cyrillic glyphs but no Greek ones; no built-in
     * strike draws Greek.) */
    {
        static const WCHAR alpha[] = { 0x0416, 0 };
        static const WCHAR box[] = { 0x0081, 0 };
        SIZE s;
        clear(dc);
        TextOutW(dc, 2, 2, alpha, 1);
        picture(dc, w);
        clear(dc);
        TextOutW(dc, 2, 2, box, 1);
        picture(dc, a);
        GetTextExtentPoint32W(dc, alpha, 1, &s);
        CHECK(ink(w) > 0 && memcmp(a, w, sizeof a) != 0,
              "TextOutW draws Zhe (U+0416) with its own glyph, not the missing one");
        CHECK(s.cx > 0, "and measures it");
    }

    /* DrawTextW centres, strips the mnemonic and underlines what follows. */
    {
        static const WCHAR label[] = { '&', 0x20AC, 'x', 0 };
        RECT r = { 0, 0, W, H };
        clear(dc);
        DrawTextA(dc, "&\x80x", -1, &r, DT_CENTER | DT_SINGLELINE);
        picture(dc, a);
        clear(dc);
        DrawTextW(dc, label, -1, &r, DT_CENTER | DT_SINGLELINE);
        picture(dc, w);
        CHECK(ink(w) > 0 && !memcmp(a, w, sizeof a),
              "DrawTextW and DrawTextA give the same label, mnemonic and all");
    }

    /* ExtTextOutW: opaque fills the rectangle, clipped cuts the text. */
    {
        RECT r = { 0, 0, 6, H };
        clear(dc);
        SetBkColor(dc, RGB(0, 0, 0));
        ExtTextOutW(dc, 2, 2, ETO_OPAQUE, &r, NULL, 0, NULL);
        CHECK(GetPixel(dc, 5, 10) == RGB(0, 0, 0) && GetPixel(dc, 6, 10) == RGB(255, 255, 255),
              "ExtTextOutW with ETO_OPAQUE fills its rectangle and no further");
        clear(dc);
        ExtTextOutW(dc, 2, 2, ETO_CLIPPED, &r, euro_w, 2, NULL);
        picture(dc, w);
        int outside = 0;
        for (int y = 0; y < H; y++)
            for (int x = 6; x < W; x++)
                outside += GetPixel(dc, x, y) == RGB(0, 0, 0);
        CHECK(ink(w) > 0 && outside == 0, "ExtTextOutW with ETO_CLIPPED stays inside");
    }

    /* KERNEL32 reads and writes code page 1252 the same way. */
    {
        WCHAR out[4] = { 0 };
        char back[4] = { 0 };
        MultiByteToWideChar(CP_ACP, 0, "\x80\x93", 2, out, 4);
        CHECK(out[0] == 0x20AC && out[1] == 0x201C,
              "MultiByteToWideChar reads 0x80 and 0x93 as the euro and a quote");
        WideCharToMultiByte(CP_ACP, 0, out, 2, back, 4, NULL, NULL);
        CHECK(back[0] == '\x80' && back[1] == '\x93', "and WideCharToMultiByte writes them back");
        static const WCHAR alpha[] = { 0x03B1 };
        WideCharToMultiByte(CP_ACP, 0, alpha, 1, back, 4, NULL, NULL);
        CHECK(back[0] == '?', "a character 1252 has not becomes a question mark");
    }

    DeleteDC(dc);
    DeleteObject(g_bmp);
    if (g_failures) {
        printf("unicode_test: %d failed\n", g_failures);
        return 1;
    }
    printf("unicode_test: all passed\n");
    return 0;
}
