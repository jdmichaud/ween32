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

    if (g_failures)
        printf("addfont_test: %d failed\n", g_failures);
    else
        printf("addfont_test: all passed\n");
    return g_failures != 0;
}
