/* A TrueType font drawn as Windows 2000 draws it: the glyph bitmaps, the
 * advances and the line metrics of GDI, from the font file.
 *
 * The outlines come from FreeType with the arithmetic of the rasteriser
 * of Windows 2000 (third_party/freetype/README.md), the pixels from
 * scanconv.c. Nothing of FreeType shows through this header.
 *
 * Built only with WEEN_OUTLINE_FONTS (`zig build -Doutline-fonts=true`).
 */
#ifndef WEEN_OUTLINE_H
#define WEEN_OUTLINE_H

#include <stddef.h>

typedef struct ween_outline ween_outline;

/* The bytes must stay valid until ween_outline_close. Null when the file is
 * not a TrueType font FreeType can open. */
ween_outline *ween_outline_open(const unsigned char *ttf, size_t len);
void ween_outline_close(ween_outline *face);

/* tmAscent and tmDescent of the face at `ppem` pixels per em. */
void ween_outline_line(ween_outline *face, int ppem, int *ascent, int *descent);

/* The glyph index of a Unicode character; 0 is the missing glyph. */
unsigned ween_outline_index(ween_outline *face, unsigned long unicode);

/* The advance of a glyph in pixels, as GetCharWidth32 gives it. */
int ween_outline_advance(ween_outline *face, int ppem, unsigned glyph);

typedef struct ween_outline_glyph {
    int left;            /* column of the first pixel, from the pen */
    int top;             /* lines above the baseline of the first line */
    int width, rows;
    unsigned char *bits; /* one byte a pixel, the top line first */
} ween_outline_glyph;

/* Draws a glyph; free it with ween_outline_glyph_free. Returns 0, or -1. A glyph
 * without a pixel (the space) has no bits. */
int ween_outline_draw(ween_outline *face, int ppem, unsigned glyph, ween_outline_glyph *out);
void ween_outline_glyph_free(ween_outline_glyph *glyph);

#endif
