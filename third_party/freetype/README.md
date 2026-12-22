# FreeType, with the arithmetic of the rasteriser of Windows 2000

ween32 draws a TrueType font from its outlines when the build asks for it
(`-Doutline-fonts=true`). The outlines come from FreeType 2.13.3; the
pixels come from `src/scanconv.c`.

Portions of this software are copyright © 2024 The FreeType Project
(www.freetype.org). All rights reserved. FreeType is used under the
FreeType License, `FTL.TXT` in this folder.

## What is here

| File | What |
|---|---|
| `ttinterp.c`, `ttgload.c`, `ttobjs.c` | Three files of `src/truetype` of FreeType 2.13.3, changed. Each change is marked `WIN2000` |
| `win2000.diff` | The same changes as a patch against FreeType 2.13.3 |
| `truetype.c` | Builds the TrueType driver from those three and the other files of FreeType |
| `ftmodule.h` | The modules built: the TrueType driver and sfnt |
| `FTL.TXT` | The licence of FreeType |

The other sources of FreeType are not in this repository: `build.zig.zon`
names the archive of the tag `VER-2-13-3` and `build.zig` compiles what is
needed from it.

## Why FreeType is changed

Hinted TrueType outlines depend on the rounding of each step of the
interpreter. FreeType and the rasteriser of Windows 2000 round a few steps
differently, and the glyphs then differ by a pixel here and there. The
changes give the rounding of Windows 2000:

| Step | Windows 2000 | FreeType 2.13.3 |
|---|---|---|
| Scaling by a 16.16 factor (points, control values, unscaled distances) | nearest, a half up | nearest, a half away from zero |
| Projection on a vector | each product rounded, then added | the sum rounded |
| Unit vector | the exact one, rounded to 2.14 | by iteration, truncated |
| Free vector by projection vector | rounded | truncated |
| IP | nearest by magnitude, the half being (c + 1) / 2 | `FT_MulDiv` |
| IUP, between the references | one division for each point | a 16.16 scale computed once |
| IUP, a point at the original place of both references | moves with the upper one | with the lower one |
| Origin of a simple glyph | the bearing of `hmtx` | `xMin` of the glyph |
| Offset of a component that asks for rounding, at a size where the font turned its glyph programs off (`INSTCTRL`) | rounded to a whole pixel | left as it is |
| Place of a simple glyph whose `xMin` is not its left side bearing, at a size where the font turned its glyph programs off | the bitmap is drawn from the origin rounded to a whole pixel; the outline reported starts at the exact origin | bitmap and outline both from the exact origin. Changed: the outline is as before and `lsb_delta` of the slot holds what the bitmap moves by |

Each rule was found by comparing the outlines `GetGlyphOutline` returns on
Windows 2000 for Arial (regular, bold, italic, bold italic, 1 to 128
pixels) with those of FreeType. With the changes, 39 outlines of 13 888
differ for Arial regular and bold at 9 to 40 pixels, none by more than
1/64 of a pixel and none in a way that changes a pixel.

After a change to one of the three files, save `truetype.c` again
(`touch`): `zig build` did not rebuild on a change of the files it
includes (seen on 2026-12-22 with Zig 0.17.1).

## Changing the version of FreeType

Apply `win2000.diff` to the new version, copy the three files here, and
change the archive in `build.zig.zon`.
