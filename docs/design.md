# How ween32 works

ween32 is a C99 library that lets you write plain old win32 code —
`RegisterClassA`, `CreateWindowExA`, a `WndProc`, `GetMessageA`/
`DispatchMessageA`, `BeginPaint`, `FillRect`, `DrawEdge`, `"BUTTON"` child
windows sending `WM_COMMAND` — and run it outside Windows, with the classic
Windows 2000 look reproduced pixel for pixel.

```c
#include <ween32.h>   /* on Windows this defers to <windows.h>: same code, both worlds */
```

The same program compiles **unchanged** against real `windows.h` on Windows and
against ween32 everywhere else. That dual-compile property is the project's
fidelity contract, and CI enforces it on every example.

The flagship example is the classic Windows calculator, recreated in
`examples/calc.c` as pure win32 code — built the authentic way from a **dialog
template**: the controls are declared once in dialog units and the dialog
manager (`CreateDialogIndirectParam`) instantiates them and maps their DLUs to
pixels. Owner-drawn colored keys (`BS_OWNERDRAW`/`WM_DRAWITEM`), memory keys,
`Enter`=equals via `IsDialogMessage`, and all.

## Why it looks right

- **Software rendering, no 2D library.** Every pixel is drawn by ween32 into a
  plain `uint32_t` buffer. The classic look is crisp aliased 1px lines and
  exact palette colors — antialiasing vector libraries fight that; a ~500-line
  rasterizer nails it.
- **The authentic algorithms.** The 3D bevel is Wine's `DrawEdge`; the system
  colors are the Win2000 `GetSysColor` defaults; the caption is the real
  navy→blue gradient.
- **The authentic text.** Small GDI text was never rasterized from outlines: it
  came from hand-tuned 1-bit bitmaps embedded in the font. ween32 reads the
  embedded strikes (EBLC/EBDT) directly — Tahoma and its bold cut for the
  shell, MS Sans Serif for dialogs, which is what "MS Shell Dlg" resolves to
  on this Windows — the same glyphs GDI showed. Caption glyphs (the close box
  ✕) come from Marlett's outlines, scanline-filled with no antialiasing, as
  `DrawFrameControl` drew them.
  A font a program adds without strikes is drawn from its outlines the way
  the rasteriser of Windows 2000 drew it (see "Fonts drawn from their
  outlines" below).
- **The authentic layout.** Dialogs position controls in **dialog units** via
  `GetDialogBaseUnits`/`MapDialogRect` (`px = MulDiv(dlu, base, 4 or 8)`), so
  the standard 50×14 DLU button comes out 75×23 px — nothing is hand-placed.

## Architecture

```
 your win32-style C code
 ────────────────────────────────────────────────
 win32 API layer      user.c  wide.c  gdi.c  draw.c  dialog.c  menu.c
                      controls.c  propsheet.c  comdlg.c  imagelist.c
 software engine      surface.c classic.c font.c fonts.c marlett.c  (zero deps)
                      shellart.c  cursorart.c   the art that is not a font
 presentation         x11.c (XPutImage blit + input)  headless.c (tests)
```

`controls.c` holds the window classes an application asks for by name — the
five USER32 ones and the common controls, including the two views a shell is
built from — and `draw.c` the drawing half of GDI that a paint program needs.

A top-level window owns one native (X11) window and one surface; the library
draws the non-client chrome (caption, close box, drag) in `DefWindowProcA`,
controls are child windows hit-tested down the tree — USER32's shape, scoped
down. What has to be painted again is a short list of rectangles per
top-level, and the tree is painted once per rectangle: a window between two
that asked is left alone, as it is under Windows' update regions.

The children of a window have one order, as in USER32: the first child is
the top, a new child goes to the bottom, and `SetWindowPos(HWND_TOP)` puts
one first. `GetWindow`, the Tab order, the hit test and painting all follow
it. The hit test tries the children from the top, each one's own children
before it, and passes over a window that answers `HTTRANSPARENT` to
`WM_NCHITTEST` (a group box, a label without `SS_NOTIFY`). The children are
painted from the top down, so one below paints over one above, unless it has
`WS_CLIPSIBLINGS`: then it paints only where no visible sibling above it is.

Text is in two forms, as in USER32. A window whose procedure came in by a
`W` call (`RegisterClassW`, `SetWindowLongPtrW`) is a Unicode window: it
keeps its text in UTF-16 and is handed the `W` form of every message that
carries text. The others, the controls of this library among them for now,
are handed the `A` form, in code page 1252. `wide.c` converts a message
sent in one form to a window of the other, both ways; a character with no
byte in code page 1252 reaches an ANSI window as a question mark, as it
does on Windows. The queue holds characters in UTF-16. Menus keep their text
in UTF-16 whichever form added it. A dialog template is UTF-16 and is read
as such: its windows are made through `CreateWindowExW`, and a dialog made
by `CreateDialogW` or `DialogBoxW` has a Unicode frame and a procedure that
is handed the `W` form of the messages. The backends only blit the finished buffer and report input; they never
draw. On Windows there is no backend: your code just uses the real thing.

## Build

```sh
make            # libween32.a + the examples (libX11 to run them live)
make test       # headless test suite: engine pixels + full API path, no display needed
make X11=0      # library without the X11 backend
```

Any example also runs without a display: `WEEN32_HEADLESS=1 WEEN32_BMP=shot.bmp
WEEN32_SCRIPT="d:113,169 u:113,169" ./examples/calc` renders to a BMP, driven
by scripted input — that is how the screenshots were made and how CI exercises
real apps.

The dual-compile gate (needs zig or a mingw toolchain):

```sh
zig cc -target x86_64-windows-gnu -std=c99 -Iinclude examples/dialog.c -luser32 -lgdi32
```

There is also a Zig package: `zig build` builds the static library, and
`zig/ween32.zig` exposes the same API as a Zig module — linking the C library
off Windows and the real user32/gdi32 on it.

## DPI

The classic win32 model, faithfully: one system dpi, fonts sized in points
against it, and dialog-unit layout follows the font — so apps scale with zero
code changes. The dpi is detected from the desktop's `Xft.dpi` X resource (what
GNOME/KDE/xrdb set when you scale the UI — the same source GTK/Qt honor;
physical monitor size is deliberately not trusted). `WEEN32_DPI` overrides it,
and headless runs default to 96 for determinism:

- **120 / 144 (125% / 150%)**: the GUI font picks Tahoma's real 13px / 16px
  strikes (`MulDiv(8pt, dpi, 72)`, snapped to shipped strikes), non-client
  metrics scale like the classic `SM_*` system metrics, and
  `GetDialogBaseUnits`/`MapDialogRect` re-lay dialogs automatically.
- **192+ (200%, small hi-res screens)**: renders at 96 dpi and the backend
  pixel-doubles the finished frame — perfectly crisp, authentically chunky.
- `GetDpiForSystem()` (and `AdjustWindowRect`) are available to apps; on real
  Windows declare DPI awareness in the manifest and the same mechanism runs
  in genuine GDI.

## Fonts and licensing

The library code is MIT. The embedded fonts are Wine's redistributable Tahoma,
its bold cut, MS Sans Serif and Marlett replacements (see Wine's `fonts/` —
LGPL); they carry their own license, not MIT. They are build-time embedded byte
arrays in `fonts/*_ttf.h`; swap the files and regenerate (`xxd -i`) to use
different metrics-compatible fonts.

### Raster fonts a program adds

A raster font of Windows (a `.FON` file, such as Small Fonts) has a few
sizes and one weight. A program adds one as a TrueType file that holds
only bitmap strikes and the private, empty table `rstr`. ween32 then
treats the family as GDI treats a raster font:

| Asked for | What is drawn |
|---|---|
| A size it has no strike for | The largest strike not above the size, else the smallest |
| Bold | The strike drawn twice, the second time a pixel to the right. Each character is a pixel wider, and a text one pixel more (`tmOverhang` is 1) |
| Italic | The strike sheared a pixel every two rows, from the bottom of its cell |

The strikes of one family may be in several files. `tmInternalLeading`
is what the height of the cell has over the height asked for, for every
font.

The size rule is win32 as Claude knows it; Small Fonts under Excel 2000
agrees at its six sizes. The bold and italic rules are measured on Small
Fonts 6 in Excel 2000.

### Fonts drawn from their outlines (optional)

A program can add a TrueType font that carries no bitmap strikes
(`AddFontMemResourceEx`). ween32 then draws it from its outlines, at any
size, when it is built for that: `zig build -Doutline-fonts=true`, or
`make FREETYPE=/path/to/freetype-2.13.3`. Without the option nothing
changes and such a font is refused.

Three parts do the work:

| Part | File | What it does |
|---|---|---|
| FreeType 2.13.3, changed | `third_party/freetype` | Reads the font and runs its hinting with the rounding of the rasteriser of Windows 2000 |
| Scan converter | `src/scanconv.c` | Turns the hinted outline into pixels by the rules of Windows 2000: fill, curves cut where they turn back in y, drop-outs, stubs |
| Font layer | `src/outline.c` | The glyph, the advance (`hdmx`, `LTSH`, or hinted) and the line metrics (`VDMX`) of a size |

A strike made this way measures a character with the width it draws it
with, as GDI does for a TrueType font. A family is chosen by weight and
by slant: an italic file serves the italic fonts, and a family without
one is sheared as before.

Measured against Windows 2000 with its own Arial, regular and bold, 9 to
40 pixels: 24 glyphs of 13 952 differ, each by one pixel; every advance
and every line metric is the same. At 2 to 8 pixels, the four styles:
197 glyphs of 6 104 differ, 29 of them regular or bold.

A glyph taller than the line of the font is cut to it as Windows does:
the box is cut at the ascent and the descent, and the rows that fit are
taken from the top of the glyph. An accented capital of Arial at 7
pixels moves down a row and loses its last row.

A font says at which sizes it wants drop-out control (`SCANCTRL`).
Arial Bold wants none; Arial wants it up to 17 pixels, the italics up
to 25. The font layer passes that to the scan converter: where the font
wants none, a span without a centre lights nothing.

FreeType is under the FreeType License (`third_party/freetype/FTL.TXT`),
not MIT. A program built with the option must carry the notice of
`third_party/freetype/README.md`. The sources of FreeType are fetched by
the build; only the three changed files are in this repository.
