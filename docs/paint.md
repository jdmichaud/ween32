# Paint

`examples/paint` is Windows 2000's Paint, written to win32 and running on
ween32. It is in Zig — through the `ween32` module the package already
exposed — and the same source compiles for Windows, where the module's
declarations are the real USER32, GDI32, COMCTL32 and COMDLG32.

![Paint, on ween32](paint.png)

The window is the machine's, not an impression of it. Held up against a
Windows 2000 running the real program, it differs by **six pixels of
110,000**: three where ween32 synthesises the caption's bold title, and three
where Paint's MFC status bar draws two empty panes as zero-height boxes
beside the size grip. The tool box, the settings box under it, the colour
box, the menu bar and the view are pixel for pixel, in every one of the
sixteen tool states — and so is what the tools draw, which is checked by
drawing the same thing on both and counting (see [Checking it](#checking-it)).

## Where the numbers came from

Nothing about the layout is invented, and nothing was eyeballed off a
screenshot where the machine could be asked instead.

**The windows.** `tools/vm/probe.c` runs inside the machine, walks Paint's
own window tree and prints every rectangle, style and control id:

```
MSPaintApp            0,0   275x400   client 267x354
  AfxControlBar42u    4,42   57x282   "Tools"
  AfxFrameOrView42u  61,42  210x282   the view, with a client edge
  AfxControlBar42u    4,324 267x49    "Colors"
  msctls_statusbar32  4,373 267x23
  ToolChild           8,42   25x25    ...sixteen of them
```

The tool box is 57 wide because Paint's is 57 wide. The status bar is 23
because MFC makes Paint's 23 — taller than the font implies, which is why it
is created with `CCS_NORESIZE` and placed by the application.

The probe is built with no C runtime at all (`zig cc -nostdlib`): mingw's
imports the `api-ms-win-crt-*` stubs, which Windows 2000 has never heard of,
and its PE header has to say NT 4.0 or the machine calls it "not a valid
Win32 application" (`tools/vm/pe2k.py`).

**The menu** is the menu the probe read out of it, item ids, accelerator
text and greyed states included, and the line each item puts in the status
bar is the machine's own — checked against it by hovering and reading the
bar back.

Colors > Edit Colors is the *system's* box rather than Paint's, and it is
measured the same way: `tools/refcapture/paint/dlg-colors.png` shut and
`dlg-colors-open.png` open. Its hue-and-saturation field is drawn in sixty
blocks by thirty, which is what the machine draws, and matches it exactly.

What it *does* was measured on the machine too, click by click, and is worth
writing down because none of it is guessable:

- One square is picked out at a time across both grids, and by position
  rather than by colour. The sixteen custom squares all start white, so a
  dialog that marks the chosen one by colour rings every one of them.
- Clicking a square makes its colour the chosen one — the field's cross, the
  bar's arrow and all six numbers follow.
- Clicking in the field takes the hue and the saturation and *keeps* the
  luminosity the bar was left on. Hue runs over the field's whole width;
  saturation over one less than its height, which is why row 10 of 187 is
  228 and row 52 is 173.
- The cross and the arrow are dragged as well as clicked, and the pointer is
  held for the length of the drag, so running off the edge goes on picking
  the colour at the edge rather than handing the drag to whatever is under
  it.
- Each of the six numbers drives the colour as it is typed, and the other
  five follow it.
- "Add to Custom Colors" writes into the square the custom grid is sitting
  on and then moves on to the next — so pressing it twice fills two. The
  sixteen run *down* each column of the eight-by-two grid: the square below
  the first is the second of the array, not the ninth.
- The sixteen go back to the caller whether the box was accepted or
  cancelled, and Paint keeps them for as long as it runs.
- A double click on a square does not accept the box.

Now that ween32 letters a dialog in MS Sans Serif, what is left of the boxes
is small: **Stretch and Skew 506 pixels of 95,226**, **Edit Colors 292 of
71,928** shut and 2173 open, **Attributes 2659 of 105,315**, **Flip and
Rotate 1850 of 60,894** — and the hue field inside Edit Colors is still
exactly the machine's, 0 of 32,725. Most of the rest is a pixel here and
there in a control ween32 draws slightly differently, and the caption's bold
title, which is synthesised.

Take the captures with the keyboard, as the machine's were taken: Windows
underlines a dialog's mnemonics once the keyboard has been used, so a shot
of a dialog opened by mouse has no underlines in it and one opened by Alt
does. `a:` in `WEEN32_SCRIPT` holds Alt down over a key for exactly that.

**The dialogs.** The probe dumps a dialog's controls the same way, and
`tools/paint/dlu.py` runs the dialog manager backwards over that dump:

```sh
tools/vm/drive.py key KeyR:OSLeft ... 'Z:\probe.exe "Custom Zoom" Z:\zoom.txt'
tools/paint/dlu.py "$SHARE_DIR"/zoom.txt   # the directory served as Z:
```

```
dialog 300x135 px = 200 x 83 du   style=94C820C4
  Static   id=1065   .x = 13, .y = 7, .cx = 47, .cy = 7,  ...  'Current zoom:'
  Button   id=1082   .x = 13, .y = 38, .cx = 33, .cy = 10, ...  '&100%'
```

Every control of every box Paint opens lands on a whole number of units,
which is what says these are the resource's own numbers and not a fit to
them. `examples/paint/dialogs.zig` writes those units and the dialog
manager puts them back on the same pixels. The four little pictures in
Stretch and Skew, and the icon in About, are cut out of the machine's own
dialogs the way the tool glyphs are.

**The pictures.** The sixteen tool glyphs and the icon in the caption are cut
out of screenshots of the machine and generated into Zig by
`tools/paint/genart.py`. The settings box is generated too, by
`tools/paint/genoptions.py`, from one screenshot per setting: the pixels
that change when a setting is chosen are that setting's rectangle — which is
also where a click on it lands — and that rectangle out of its own
screenshot and out of any other are the two pictures to draw. Nothing is
interpreted, so a colour picture and a one-bit glyph need no distinction.

**The pointers.** Each tool has a drawing of its own — a pencil, a bucket, a
magnifier — and a cursor is not in the window, so the probe cannot ask for it
and a screenshot of the window does not hold it. The emulator draws the
pointer into its frame buffer, though, so a screenshot of the *screen* does:
`tools/paint/grabcursors.py` picks each tool in turn and parks the pointer
over a page flooded with the palette's grey, which tells the four kinds of
pixel apart in one shot — grey is the page showing through, black and white
are the cursor's own, and the inverse of grey is a pixel that inverts what is
under it, which is how the brush's dotted cross is drawn. The hot spot is
measured first, by leaving a pencil dot at the same place: the ink lands on
it.

**The text box**, as the machine draws and works it: a border of four navy
pixels on and four off with the eight handles a selection has; the opaque
setting filling it with the background colour before the letters go on, the
transparent one leaving what is under it alone; what is typed wrapped at the
box's right edge, word by word; a caret blinking after the last character
twice a second; Escape throwing the lot away and a click outside putting it
into the picture. All of that was measured on it -- the border's dash by
counting pixels along it, the wrap by typing a sentence too long for the box,
the opaque fill by giving the machine a background colour that is not white.

One thing that stopped a space ever reaching the box: this program calls
IsDialogMessage so that Alt reaches its menus, and dialog navigation presses
a button with the space bar. It is not called while a text box is open.

**The sizing arrows** are the library's rather than Paint's, and they are cut
out of the machine as well (`tools/refcapture/cursorart.py`). X's cursor font
has no double-headed diagonal at all -- its nearest offer is a corner bracket,
which points one way rather than two -- so a picture sized by its corner
showed the wrong thing entirely, and showed it mirrored as well, because the
font numbers the bottom-left corner 12 and the bottom-right 14 and the two
were the wrong way round. They were captured by filling the picture with
magenta and hovering the three handles: against a background that is neither
black nor white, every pixel of a cursor made of black and white can be told
from what is behind it. The other diagonal is that one mirrored, which is
what it is on the machine.

The rubber's is the one exception. Its cursor is the size it rubs out, so it
is drawn rather than read: a square outline with the pointer in the middle,
which is what the captured one is at its smallest.

**The tools.** The twelve brushes are twelve shapes, not sizes of a formula:
a click with each on the machine, read back off the screen. The disc a wide
pen puts down is the machine's too — two across is a full square, three a
plus, four and five squares with the corners off.

**What a preview costs.** A shape being dragged out is drawn twice a frame —
the picture underneath comes back, the outline goes on top — and the first
version of that asked for the whole picture back each time, which is why a
rectangle dragged across the page crawled while the pencil did not. What has
to come back is only the two rectangles the outline can be inside: where it
was and where it is now, grown by the pen. Freehand does the same with the
segment just drawn. Three thousand moves of an ellipse's corner take nine
milliseconds, and nothing is left behind on the page.

**A drag stops at the edge of the picture.** Everything a drag shows before
it is drawn — a rectangle's outline, a line, a lasso, a selection being moved
— goes on the window over the picture rather than into it, and a drag that
leaves the picture would otherwise put it on the tool box or the grey beside
it, where it stays until something repaints. The machine clips all of it to
the picture, to the pixel: on a page starting at x=66 the outline of a
rectangle dragged out to the left ends at 66, and on a 199-wide picture the
one dragged right ends at 264. Ours does the same, with `IntersectClipRect` —
which ween32 did not have, and which is the whole of the clipping win32
offers that anything here needs. The handles round the page and the rubber
band of a drag of one of them are drawn first, because those are the two
things that belong outside.

**The three handles that size the picture.** Eight sit round the page and
only three do anything — the right edge, the bottom edge and the corner
between them; the other five are drawn hollow to say so. What they do was
read off the machine: the picture does not change while the drag is on, a
dotted rectangle runs from the page's top-left corner to the pointer, and on
release the picture becomes exactly that — pointer minus origin, so a drag to
window x=246 with the page at x=66 gives a width of 180. What is there stays
in the top left and the new part is the background colour, which is Image >
Attributes' rule as well; the least a picture can be is one pixel by one, and
dragging past the corner stops there rather than going negative. It is one
step of undo. Over the three the pointer is the arrows for that edge, and the
status bar says nothing at all while it happens.

The dotted rectangle is `DrawFocusRect`, which put two library faults on
show. Its dots were laid on the coordinates of the *surface* rather than of
the window being drawn in, so in a window whose client corner sits on an odd
pixel every dot was one out — half a rectangle's perimeter wrong, invisible
until something in a child window was compared against the machine. And win32
draws a focus rectangle as four inverted strips, of which the left one and
the top overlap in a single pixel: inverted twice, that corner is not drawn
at all. The machine's rectangle has that blank top-left corner, and ours now
matches it dot for dot.

**A polyline ends where the drawing stops.** A double click closes it, which
means the window has to be told it wants double clicks (`CS_DBLCLKS`) and the
second click has to reach the tool with the vertices in it rather than start a
new one.

**Undo is Paint's own, eight deep.** win32 has no undo for a picture -- an
edit control has one for its text and that is all -- so this is the
application's: the last states of the picture, kept whole, because a drawing
program's undo is not a list of operations (a flood fill has no inverse worth
writing).

The machine keeps three, which was measured rather than remembered: five
strokes on its Paint, then Ctrl+Z five times, and the third undo is the last
one that does anything. This keeps **eight**, and that is the one number in
the program chosen because it is better rather than because it is what Paint
did -- running out of undo at three is the thing everyone remembers about
that program. Each level costs a copy of the picture, so the default 512x384
costs six megabytes for all eight, and none of it is copied until something
is drawn.

Two things about it are less obvious, and both were wrong here until the
machine was asked. What is kept has to include the picture's *size*, or an
undo of Attributes, of Stretch/Skew or of a drag of the page's corner puts
the old pixels into a picture that is still the new shape. And an undo throws
away whatever is floating: move a selection on the machine and press Ctrl+Z,
and the pixels are back where they were with nothing at the place they were
dragged to.

**The files are .bmp and .png.** The .bmp Paint writes itself, the way
the machine's does: GDI has no file format of its own, so a program that
saves a picture writes the header itself and asks for the pixels with
GetDIBits — twenty-four bits, bottom-up, rows padded to four bytes. The
.png is libpng's, from [allyourcodebase's `zig build`
packaging](https://github.com/allyourcodebase/libpng), because that format
is deflate and crcs and thirteen kinds of chunk, and no honest program
writes it out by hand. Only the library's simplified API is used — RGB in,
RGB out — with whatever was transparent laid onto white, the colour of the
paper; anything a file is that the picture is not, a palette, sixteen bits,
an alpha channel, interlacing, comes over on the way in.

The machine's Paint knew one format, and knew it completely; a .png reached
it only through the filters a later Windows could install. So the second
format is a thing chosen because it is better rather than because it is what
Paint did, like the undo depth. Which format a path means is decided by its
extension — and on the way in by what the file turns out to be, because a
name is not always telling the truth: a png picked out through "All Files"
under a name with no suffix still opens, recognised by its signature. The
Save box offers both types, and a name typed without its suffix takes the
type chosen above it rather than a fixed default.

**The Open box is the shell's.** What a program gets when it calls
`GetOpenFileNameA` on the machine is not the plain dialog the API had in 1993
but the shell's browser: a places bar down the left with History, Desktop, My
Documents, My Computer and My Network Places, a tool bar beside the "Look in"
box, the files in a list view, and a size grip in the corner because the
dialog can be resized. Every rectangle in ours was read off the machine with
`tools/vm/probe.c`, which dumps the dialog's window tree -- they are in
pixels, not dialog units, because the shell lays this one out itself -- and
the pictures were cut out of a capture of it by
`tools/refcapture/shellart.py`, background and all, since each of them sits on
a colour the library knows.

The dialog is resizable, as the machine's is -- `WS_THICKFRAME`, which is
where its size grip comes from and why its frame is four pixels rather than
three. A window that can be resized is one a window manager may decide to
resize, so it says what it is: `WM_TRANSIENT_FOR` names the window that put
it up and `_NET_WM_WINDOW_TYPE_DIALOG` says it is a dialog. Without those two,
a window manager that arranges windows for you has no reason not to arrange
this one, and the Open box comes up as big as the screen.

    tools/refcapture/shellart.py > src/shellart.c     # the pictures
    PXDIFF_REF=tools/refcapture/paint/dlg-open.png \
    PXDIFF_OUR=/tmp/open-ours.png tools/refcapture/pxdiff.py

Against the machine's own, in the same folder with the same file in it: **319
pixels of 195361**, and 218 of those are two letters. The machine's MS Sans
Serif draws a `y` with a straighter tail than the one Wine redistributes and
ween32 embeds, so every label with a `y` in it -- History, My Documents, My
Computer, My Network Places, "Files of type:", "My Pictures" -- differs by a
handful; and the bold `O` of the word "Open" in the caption differs the same
way. The rest is 47 pixels scattered over the list and the boxes.

What the box does, as well as what it looks like, was read off the machine:
the tool bar's buttons wear a raised edge under the pointer and a sunken one
with the picture a pixel down and right while they are held; "Look in" drops
the shell's tree -- History and Desktop, what is under Desktop, then the path
down to here a step at a time, ten pixels a step, with the folder picked out
-- and the view menu offers Large Icons, Small Icons, List, Details and
Thumbnails, with a dot against the one in use. Thumbnails is greyed, because
there are none. Every one of those numbers is the machine's.

It resizes the way the machine's does, too, which was measured by dragging
that one bigger and dumping its window tree again: at 555x320 and at 636x356
every part either stays where it is, moves by the difference or grows by it,
so the layout is that difference applied and nothing else. A file dialog with
its own layout was also where two ids collided -- the shell's view is inside a
SHELLDLL_DefView and so can be id 1 alongside the Open button; ours are
siblings, and moving one moved the other.

Five things came out of getting there, and all of them are the library's
rather than Paint's: `IntersectClipRect` was already there, but the file
dialog wanted `CBS_OWNERDRAWFIXED` with `WM_DRAWITEM` and `WM_MEASUREITEM`
(the "Look in" box is drawn by the shell, not by the control, which is why it
is a pixel taller than the box below it), `CB_GETLBTEXT`, `LVM_GETITEM`, and
`DT_END_ELLIPSIS` for "My Network P...". Two were faults rather than gaps: a
list view counted a column header's height in every view rather than only in
the report view, so the top seventeen pixels of a List view -- where the file
dialog's first file sits -- answered clicks as though they were a column
button; and a combo box put its text a pixel below where the machine has it.

## Checking it

```sh
zig build paint
WEEN32_HEADLESS=1 WEEN32_DPI=96 WEEN32_BMP=/tmp/paint.bmp ./zig-out/bin/paint
```

`tools/refcapture/paintdiff.py` compares that render with the machine's,
totalled by region — the tool box, the view, the colour box — so a total is
attributable rather than a percentage of a window:

```sh
tools/refcapture/paintdiff.py               # totals, by region
tools/refcapture/paintdiff.py 4 42 57 40    # one region, as an ASCII map
```

It wants `tools/refcapture/paint/00-default.png`, a screenshot of the
machine's Paint window taken with `tools/vm/drive.py`. Those captures are
gitignored: they are pictures of someone else's program, and they can be
taken again.

`tools/paint/compare.py` draws the *same thing* on both and counts the
difference:

```sh
tools/paint/compare.py "tool 12" "drag 76,57 126,87"     # a rectangle
tools/paint/compare.py "tool 7" "option 5" "click 120,100"  # one brush
```

It calibrates first. The guest's mouse is relative, and asking for (120,160)
can leave the pointer at (120,159) — consistently, and for reasons of its
own. That one pixel is not a difference in what Paint draws, but it moves
every pixel of a shape, so the numbers are calibrated by leaving a pencil dot
at each point of the gesture and reading back where they landed; our copy is
then driven with *those* coordinates.

What matches exactly: a pen dot at every width, horizontal and vertical lines
at every width, one-pixel lines at any angle, all twelve brushes, the four
rubber sizes, the flood fill, and a rectangle.

And the selection, which is most of what Paint is:

```sh
# a rectangle, the page flooded round it, the rectangle selected
# transparently and dragged onto the flood
tools/paint/compare.py "tool 10" "option 0" "tool 12" "drag 76,57 126,87" \
    "color 17" "tool 3" "click 200,200" \
    "tool 1" "option 1" "drag 70,50 132,92" "drag 100,70 160,150"
canvas: 0 differing pixels of 48433
```

Zero with the setting off as well, zero for a free-form selection round a
square path, and zero for the colour eraser — the rubber held with the right
button, which changes the pixels that are the foreground colour and passes
over the rest — down to which two pixels of a stroke it leaves behind.

Three measurements came out of getting there. A selection includes the pixel
the drag ended on, where a shape does not. A free-form one is a pixel wider
than its path on every side. And the border round it is a four-by-four
chequer of the highlight colour and white, aligned to the view's corner
rather than to the selection, with eight three-pixel handles on it.

What does not:

| | how far off | why |
| --- | --- | --- |
| a wide line at a shallow angle | ~60 px of 400 | GDI sweeps the pen as a region; ween32 stamps it along a four-connected walk, and the two round the ends of that region differently |
| an ellipse | ~86 px of an 80x60 outline | see below |
| a rounded rectangle | the same, in its corners | the same arithmetic |
| a disabled push button | its bevel, and the ring round the last one pressed | ween32 draws a disabled button flat where the machine keeps its edge, and Windows leaves the default ring on the button that was clicked even after it is greyed |
| a free-form selection round a *diagonal* | its edge, by a pixel a row | the machine's lasso is the points its mouse driver delivered, walked in twos; ours is the path we sent. The two polygons are genuinely different |

The first three are ween32's rasteriser, not Paint's drawing code.

The ellipse was measured further, since it is the largest of them. GDI's is
not the mathematically inscribed one ween32 draws, and it is not a Bresenham
ellipse either: on a ten by eleven box the machine draws

```
    ..####..        rows 4..5, then 2..7, then 1..8 twice, then 0..9 three
    ..#....#.       times -- and each row holds exactly the pixels of its
    .#......#.      span that the rows above and below do not cover
```

which is the *boundary of a filled region*, not a stroked curve. The spans of
that region are tighter than the inscribed ellipse's at some rows and equal
at others — on the ten by eleven, half-widths of 9, 9, 7, 7, 5, 1 where the
inscribed one gives 9, 9, 9, 7, 5, 3 — and the sequence of steps down the
side is not monotone, which no single Bresenham pass produces. Whatever
generates it, it is worth knowing that the outline follows from the region:
get the spans right and the outline comes with them.

Drawing that outline from the spans has one trap, and ween32 fell into it: a
row's ends have to be joined to the row above whether the shape is widening or
closing. Bridging only the widening side leaves the whole lower half of an
ellipse as an unconnected dot per row — the shape's top drawn solid and its
bottom barely visible — since below the waist each row is *narrower* than the
one before it and the gap is on the other side.

## On a display

Everything above is measured headless, which is how it can be counted. It
also runs on X:

```sh
zig build paint && ./zig-out/bin/paint
```

That builds it optimised, which for a program with a pencil in it is the
difference between following the pointer and lagging behind it;
`-Doptimize=Debug` asks for the other thing.

The window that comes up is the window in the pictures above, and the pointer
over the picture is the tool's own — which can be read back off the server,
hot spot and all, with `XFixesGetCursorImage`.

## The same source, as win32

```sh
zig build paint -Dtarget=x86_64-windows-gnu
```

That links the real user32/gdi32/comctl32/comdlg32 and produces
`zig-out/bin/paint.exe`, which runs under wine:

```sh
Xvfb :98 -screen 0 1024x768x24 &
DISPLAY=:98 wine zig-out/bin/paint.exe
```

It comes up with its tool box, its colour box, its menu and its status bar,
and it draws. It will not be pixel for pixel there — wine measures text one
way and draws it another, and with no window manager nothing takes the focus
— but it is the same source, and every call it makes is a call Windows
answers.

The things this side of the port cannot check are what to look at there.
Attributes opens with the width already selected, which is user32's dialog
manager doing what ween32 was taught to; the page's corner handle drags out a
dotted rectangle and the picture becomes it; a shape dragged out past the left
of the picture stops at the picture's edge rather than crossing the tool box;
and Save As followed by File > Open writes a .bmp — or, named .png, deflates
one through libpng — and reads it back with the file calls Windows has.
XTEST drives all of that from a script — press, move, screenshot, release —
and the pixels say the same thing on both sides.

One difference worth knowing, since it is the sort of thing a comparison
against wine would otherwise "fix": wine's `DrawFocusRect` puts its dots on
the other chequer from the machine's. Both leave the corner the top and the
left share blank, and both step every other pixel; they simply start on
opposite ones. The machine is what ween32 follows.

## What the win32 build is

`paint.exe` is a 64-bit Windows program with windows rather than a console —
`subsystem = .Windows`, or the loader opens one beside it. It reads and
writes its picture files with `CreateFile`, `ReadFile` and `WriteFile` like
any other win32 program; it is the .png half that wants a C runtime, libpng
being a C library, and with the runtime linked in what it imports is
USER32, GDI32, COMCTL32, COMDLG32, from KERNEL32 the six file calls and
`GetCommandLineA` and `GlobalMemoryStatus`, and the CRT's own
api-ms-win-crt-* set. `make win32` builds it, so it cannot quietly stop
building.

It used to carry no runtime at all — nothing but the five system DLLs — and
building it that way was worth doing once, to find that nothing else was
needed. The .png half ends that rather than complicating it: a runtime that
imports the api-ms-win-crt-* set does not exist on a Windows 2000, so a
program with a .png in it does not run there. The .bmp half is unchanged,
and still the machine's own.

It was worth finding out how far that goes, and the answer is: the same
source runs on the Windows 2000 in the emulator, beside the Paint it is a
copy of — drawing with that machine's own USER32 and GDI32, sizing its page
by the handles, saving a .bmp to a share and opening it again. That needed
three things this repository does not keep, because none of them is about
being a faithful win32 program and each of them is a tax on every line that
calls one: a 32-bit build (NT is not 64-bit) and with it stdcall on every
declaration; a PE stamped NT 4.0, which `tools/vm/pe2k.py` does; and an entry
point of its own, because Zig's start-up leaves through ntdll's
`RtlExitUserProcess`, which arrived with XP — a program that so much as names
a procedure ntdll has not got is refused by the loader before a line of it
runs. It would need a fourth now, the one thing that cannot be had: a
libpng with no C runtime in it.

The one thing to know if it is ever tried again: Zig's `.winapi` calling
convention is chosen by the *architecture*, not by the system. Writing it on
a 64-bit Linux, where these names are ween32's rather than user32's, asks for
the Microsoft register order and the first call into the library takes its
arguments from the wrong registers.

## What is not there

- **Faces the library does not carry.** The Fonts bar is the machine's, but
  the strikes behind it are Tahoma, its bold cut and MS Sans Serif: ask for
  any other face and Tahoma is what is drawn, since there is no rasteriser
  behind the box.
- **Printing**, print preview and page setup: there is no print spooler
  behind them.
- **Set As Wallpaper**, which writes a registry key on a machine that has
  one. Both items are greyed until the picture is saved, which is where they
  start.
- **A picture larger than the view can scroll to**: the view scrolls, but
  Paint's own scroll-to-cursor while drawing past the edge is not there.
