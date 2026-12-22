/* Fonts a program adds with AddFontMemResourceEx, and how a face is chosen
 * once there are some: the added one when its family, its weight (400 or
 * 700, the nearer) and a strike of exactly the size asked for match, the
 * built-in faces otherwise. Wine's bold Tahoma, added again from its own
 * bytes, stands in for a program's font: a copy is a different file. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/ween_internal.h"

extern unsigned char ween_tahomabd_ttf[];
extern unsigned int ween_tahomabd_ttf_len;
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

static int builtin(const ween_strike *f)
{
    return f && (f->ttf == ween_tahomabd_ttf || f->ttf == ween_tahoma_ttf);
}

int main(void)
{
    const ween_strike *before = ween_font_create("Tahoma", -13, 700);
    CHECK(builtin(before) && before->embolden,
          "before: bold Tahoma at 13 ppem is the built-in one, overstruck");

    DWORD count = 7;
    char junk[64] = { 0 };
    CHECK(AddFontMemResourceEx(junk, sizeof junk, NULL, &count) == NULL && count == 0,
          "bytes that are no font are refused, and count says none");

    unsigned char *copy = malloc(ween_tahomabd_ttf_len);
    memcpy(copy, ween_tahomabd_ttf, ween_tahomabd_ttf_len);
    void *h = AddFontMemResourceEx(copy, ween_tahomabd_ttf_len, NULL, &count);
    CHECK(h != NULL && count == 1, "a font is added, one face");
    memset(copy, 0, ween_tahomabd_ttf_len);
    free(copy);

    const ween_strike *bold = ween_font_create("Tahoma", -13, 700);
    CHECK(bold && !builtin(bold), "bold Tahoma at 13 ppem is now the added one");
    CHECK(bold && !bold->embolden, "and is not overstruck");
    CHECK(bold && bold->ppem == 13, "at the size asked for");
    CHECK(bold && ween_strike_text_width(bold, "Tahoma", 6) > 0,
          "and draws from its own copy of the bytes");
    CHECK(!builtin(ween_font_create("tahoma", -13, 650)),
          "the family is matched without regard to case, 650 is bold");
    CHECK(builtin(ween_font_create("Tahoma", -13, 400)),
          "regular Tahoma is still the built-in one: the weight differs");
    CHECK(builtin(ween_font_create("Tahoma", -13, 500)),
          "500 is nearer 400 than 700");
    CHECK(builtin(ween_font_create("Tahoma", -40, 700)),
          "a size the added font has no strike of is the built-in one");
    {
        const ween_strike *arial = ween_font_create("Arial", -13, 700);
        CHECK(arial && bold && arial->ttf != bold->ttf,
              "another family is not given the added font");
    }

    const ween_strike *gui = ween_gui_font_bold();
    CHECK(gui && !builtin(gui) && !gui->embolden,
          "the bold GUI font is chosen again, from the added font");
    CHECK(builtin(ween_gui_font()), "the regular GUI font is not");

    CHECK(RemoveFontMemResourceEx(h), "the font is removed");
    CHECK(!RemoveFontMemResourceEx(h), "once");
    CHECK(builtin(ween_font_create("Tahoma", -15, 700)),
          "and is no longer chosen");
    CHECK(builtin(ween_gui_font_bold()), "nor for the GUI");

    /* A raster font: the same file with the private table `rstr`. It
     * answers for every size with its nearest strike, and for bold. */
    {
        size_t len = ween_tahoma_ttf_len;
        unsigned tables = (unsigned)(ween_tahoma_ttf[4] << 8 | ween_tahoma_ttf[5]);
        size_t dir = 12 + (size_t)tables * 16;
        unsigned char *raster = malloc(len + 16);
        memcpy(raster, ween_tahoma_ttf, dir);
        memcpy(raster + dir + 16, ween_tahoma_ttf + dir, len - dir);
        raster[4] = (unsigned char)((tables + 1) >> 8);
        raster[5] = (unsigned char)(tables + 1);
        for (unsigned i = 0; i < tables; i++) { /* every table is 16 bytes further */
            unsigned char *o = raster + 12 + i * 16 + 8;
            unsigned long at = ((unsigned long)o[0] << 24 | (unsigned long)o[1] << 16 |
                                (unsigned long)o[2] << 8 | o[3]) + 16;
            o[0] = (unsigned char)(at >> 24);
            o[1] = (unsigned char)(at >> 16);
            o[2] = (unsigned char)(at >> 8);
            o[3] = (unsigned char)at;
        }
        memset(raster + dir, 0, 16);
        memcpy(raster + dir, "rstr", 4);
        raster[dir + 11] = 12; /* a place in the file; the table is empty */
        void *r = AddFontMemResourceEx(raster, (DWORD)(len + 16), NULL, &count);
        free(raster);
        CHECK(r != NULL, "a raster font is added");
        const ween_strike *big = ween_font_create("Tahoma", -200, 400);
        const ween_strike *small = ween_font_create("Tahoma", -1, 400);
        CHECK(big && !builtin(big) && big->ppem < 200, "a size above its strikes is drawn with the largest");
        CHECK(small && !builtin(small) && small->ppem > 1 && small->ppem < big->ppem,
              "a size under its strikes with the smallest");
        const ween_strike *near = ween_font_create("Tahoma", -(big->ppem + 1), 400);
        CHECK(near == big, "a size between two strikes with the one under it");
        const ween_strike *heavy = ween_font_create("Tahoma", -200, 700);
        CHECK(heavy && heavy != big && heavy->ppem == big->ppem && heavy->embolden && !big->embolden,
              "its bold is the same strike struck twice");
        {
            HDC dc = CreateCompatibleDC(NULL);
            HFONT plain = CreateFontA(-200, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0, "Tahoma");
            HFONT bold_font = CreateFontA(-200, 0, 0, 0, 700, 0, 0, 0, 0, 0, 0, 0, 0, "Tahoma");
            SIZE one, two, heavy_two;
            TEXTMETRICA tm;
            SelectObject(dc, plain);
            GetTextExtentPoint32A(dc, "0", 1, &one);
            GetTextExtentPoint32A(dc, "00", 2, &two);
            GetTextMetricsA(dc, &tm);
            CHECK(two.cx == 2 * one.cx && tm.tmOverhang == 0, "plain, a text is as wide as its characters");
            CHECK(tm.tmInternalLeading == tm.tmHeight - big->ppem,
                  "the internal leading is what the cell has over the height of the characters");
            SelectObject(dc, bold_font);
            GetTextExtentPoint32A(dc, "00", 2, &heavy_two);
            GetTextMetricsA(dc, &tm);
            CHECK(heavy_two.cx == two.cx + 2 + 1 && tm.tmOverhang == 1,
                  "in bold each character is a pixel wider, and the text one more");
            DeleteDC(dc);
            DeleteObject(plain);
            DeleteObject(bold_font);
        }
        {
            /* In italic a raster font leans a pixel every two rows from
             * the bottom of its cell: the stem of `l` is one column to the
             * right every two rows up. */
            enum { W = 40, H = 40 };
            HDC dc = CreateCompatibleDC(NULL);
            HBITMAP bmp = CreateCompatibleBitmap(dc, W, H);
            HFONT slanted = CreateFontA(-200, 0, 0, 0, 400, 1, 0, 0, 0, 0, 0, 0, 0, "Tahoma");
            RECT all = {0, 0, W, H};
            TEXTMETRICA tm;
            int first[H], rows = 0, steps_ok = 1, top_row = -1, bottom_row = -1;
            SelectObject(dc, bmp);
            SelectObject(dc, slanted);
            FillRect(dc, &all, GetStockObject(WHITE_BRUSH));
            GetTextMetricsA(dc, &tm);
            TextOutA(dc, 4, 0, "l", 1);
            for (int y = 0; y < H; y++) {
                first[y] = -1;
                for (int x = 0; x < W && first[y] < 0; x++)
                    if (GetPixel(dc, x, y) == RGB(0, 0, 0))
                        first[y] = x;
                if (first[y] >= 0) {
                    if (top_row < 0)
                        top_row = y;
                    bottom_row = y;
                    rows++;
                }
            }
            for (int y = top_row; y >= 0 && y < bottom_row; y++)
                if (first[y] - first[bottom_row] !=
                    (tm.tmHeight - 1 - y) / 2 - (tm.tmHeight - 1 - bottom_row) / 2)
                    steps_ok = 0;
            CHECK(rows > 4 && steps_ok, "in italic it leans a pixel every two rows from the bottom of its cell");
            DeleteDC(dc);
            DeleteObject(bmp);
            DeleteObject(slanted);
        }
        CHECK(RemoveFontMemResourceEx(r) && builtin(ween_font_create("Tahoma", -200, 400)),
              "removed, the face is the built-in one again");
    }

    if (g_failures)
        printf("addfont_test: %d failed\n", g_failures);
    else
        printf("addfont_test: all passed\n");
    return g_failures != 0;
}
