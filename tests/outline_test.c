/* Fonts drawn from their outlines (src/outline.c, built with FreeType):
 * a strike of any size from a TrueType font, and fonts without bitmap
 * strikes added with AddFontMemResourceEx.
 *
 * ween32 ships no font with outlines, so the test reads Liberation Sans
 * from the system (or the folder WEEN_TEST_FONTS names) and is skipped
 * where it is not installed. */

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

/* The runs of ink of one row of a surface. */
static int runs(const ween_surface *s, int y, ween_color ink)
{
    int n = 0, in = 0;
    for (int x = 0; x < s->w; x++) {
        int on = s->px[y * s->w + x] == ink;
        if (on && !in)
            n++;
        in = on;
    }
    return n;
}

static unsigned char *read_font(const char *name, size_t *len)
{
    char path[512];
    const char *dir = getenv("WEEN_TEST_FONTS");
    snprintf(path, sizeof path, "%s/%s", dir ? dir : "/usr/share/fonts/truetype/liberation", name);
    FILE *in = fopen(path, "rb");
    if (!in)
        return NULL;
    fseek(in, 0, SEEK_END);
    long size = ftell(in);
    fseek(in, 0, SEEK_SET);
    unsigned char *data = malloc((size_t)size);
    if (data && fread(data, 1, (size_t)size, in) != (size_t)size) {
        free(data);
        data = NULL;
    }
    fclose(in);
    *len = (size_t)size;
    return data;
}

int main(void)
{
    size_t len = 0, italic_len = 0;
    unsigned char *regular = read_font("LiberationSans-Regular.ttf", &len);
    unsigned char *italic = read_font("LiberationSans-Italic.ttf", &italic_len);
    if (!regular || !italic) {
        printf("outline_test: skipped, Liberation Sans is not installed\n");
        return 0;
    }
    CHECK(ween_outline_fonts(), "this build draws outlines");

    ween_strike f;
    if (!ween_strike_init_outline(&f, regular, len, 23)) {
        printf("FAIL a strike at 23 ppem\n");
        return 1;
    }
    CHECK(f.outline != NULL && f.ppem == 23, "a strike at 23 ppem is an outline strike of that size");
    CHECK(f.ascent > 15 && f.ascent < 24 && f.descent < 0 && f.descent > -8, "with an ascent and a descent");
    CHECK(f.cell_h == f.ascent - f.descent, "its cell is the ascent and the descent");

    int wide = ween_strike_char_advance(&f, 'W'), narrow = ween_strike_char_advance(&f, 'i');
    CHECK(wide > 2 * narrow && narrow > 2, "W is wider than two i");
    CHECK(ween_strike_char_advance(&f, ' ') > 3, "the space has the advance of the font, not a fixed one");
    CHECK(ween_strike_char_extent(&f, 'W') == wide, "a character measures what it advances");
    CHECK(ween_strike_text_width(&f, "Wii", 3) == wide + 2 * narrow, "a text is the sum of its characters");

    /* An H: two stems on every row but the bar, which is one run. */
    ween_surface s;
    ween_color ink = WEEN_BLACK, paper = WEEN_WHITE;
    CHECK(ween_surface_init(&s, 40, 40), "a surface");
    ween_surface_clear(&s, paper);
    ween_strike_draw(&f, &s, 4, 4, "H", 1, ink);
    int two = 0, one = 0, none = 0;
    for (int y = 0; y < s.h; y++) {
        int r = runs(&s, y, ink);
        two += r == 2;
        one += r == 1;
        none += r == 0;
    }
    CHECK(two >= 12 && one >= 1 && one <= 3 && two + one + none == s.h, "H is two stems and a bar");
    CHECK(runs(&s, 4 + f.ascent - 1, ink) == 2 && runs(&s, 4 + f.ascent, ink) == 0, "and stands on the baseline");

    ween_strike g;
    CHECK(ween_strike_init_outline(&g, regular, len, 11) && g.ascent < f.ascent, "another size of the same font");
    char junk[64] = { 0 };
    CHECK(!ween_strike_init_outline(&g, (const unsigned char *)junk, sizeof junk, 11),
          "bytes that are no font give no strike");

    /* Added fonts: the regular and the italic file of one family. */
    DWORD count = 0;
    CHECK(AddFontMemResourceEx(regular, (DWORD)len, NULL, &count) != NULL && count == 1,
          "a font without bitmap strikes is added");
    CHECK(AddFontMemResourceEx(italic, (DWORD)italic_len, NULL, &count) != NULL, "and its italic");
    const char *family = "Liberation Sans";
    int slanted = 1;
    const ween_strike *a = ween_font_create_styled(family, -19, 400, 0, &slanted);
    CHECK(a && a->outline && a->ppem == 19 && !slanted, "the family serves a size no strike was made for");
    CHECK(ween_font_create_styled(family, -19, 400, 0, NULL) == a, "the same strike when asked again");
    const ween_strike *it = ween_font_create_styled(family, -19, 400, 1, &slanted);
    CHECK(it && it != a && it->outline && slanted, "italic: the italic file, not to be sheared");
    const ween_strike *b = ween_font_create_styled(family, -19, 700, 1, &slanted);
    CHECK(b != a && b != it && !slanted, "bold, with no bold file: not this family");

    HFONT font = CreateFontA(-19, 0, 0, 0, 400, TRUE, FALSE, FALSE, 0, 0, 0, 0, 0, family);
    HDC dc = CreateCompatibleDC(NULL);
    HGDIOBJ old = SelectObject(dc, font);
    TEXTMETRICA tm;
    CHECK(GetTextMetricsA(dc, &tm) && tm.tmItalic && tm.tmHeight == it->ascent - it->descent,
          "a font made italic reports italic and the metrics of the italic file");
    SelectObject(dc, old);
    DeleteObject(font);
    DeleteDC(dc);

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("all outline font tests passed\n");
    return 0;
}
