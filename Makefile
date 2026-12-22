# ween32 — the classic win32 API, reimplemented small and portable.
#
#   make            build libween32.a (+ examples on X11 hosts)
#   make test       build & run the headless test suite (no display needed)
#   make X11=0      build without the X11 backend (headless only)

CC      ?= cc
CFLAGS  ?= -O2
# -Wundef: a feature gate that names a flag nobody defines is a feature
# silently switched off, which is how the explorer lost its cursors.
CFLAGS  += -std=c99 -Wall -Wextra -Werror -pedantic -Wundef -Iinclude
X11     ?= 1

OBJS = src/wide.o src/surface.o src/classic.o src/scanconv.o src/font.o src/marlett.o src/fonts.o src/propsheet.o \
       src/file.o src/kernel.o src/shell.o src/shellart.o src/cursorart.o src/gdi.o src/draw.o src/comdlg.o src/printing.o src/menu.o src/imagelist.o src/user.o src/richedit.o src/dialog.o src/mdi.o src/registry.o src/resource.o src/resource_none.o src/winmain.o src/controls.o src/headless.o src/x11.o

LIBS = -lm
ifeq ($(X11),1)
src/x11.o: CFLAGS += -DWEEN_BACKEND_X11
LIBS += -lX11
endif

# Fonts drawn from their outlines, as Windows 2000 draws them: asked for by
# naming the sources of FreeType 2.13.3 (third_party/freetype/README.md).
#   make FREETYPE=/path/to/freetype-2.13.3
# Without it the library is as before and adds no such font.
ifdef FREETYPE
FT_OBJ    = third_party/freetype/obj
FT_CFLAGS = -O2 -DFT2_BUILD_LIBRARY '-DFT_CONFIG_MODULES_H=<ftmodule.h>' \
            -Ithird_party/freetype -I$(FREETYPE)/include -I$(FREETYPE)/src/truetype
FT_OBJS   = $(FT_OBJ)/base/ftbase.o $(FT_OBJ)/base/ftbitmap.o $(FT_OBJ)/base/ftdebug.o \
            $(FT_OBJ)/base/ftinit.o $(FT_OBJ)/base/ftmm.o $(FT_OBJ)/base/ftsystem.o \
            $(FT_OBJ)/gzip/ftgzip.o $(FT_OBJ)/sfnt/sfnt.o $(FT_OBJ)/truetype.o
OBJS     += src/outline.o $(FT_OBJS)
src/font.o src/fonts.o src/outline.o: CFLAGS += -DWEEN_OUTLINE_FONTS
src/outline.o: CFLAGS += -isystem $(FREETYPE)/include
src/outline.o: src/outline.h src/scanconv.h

$(FT_OBJ)/%.o: $(FREETYPE)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(FT_CFLAGS) -c -o $@ $<

$(FT_OBJ)/truetype.o: third_party/freetype/truetype.c third_party/freetype/ttinterp.c \
                      third_party/freetype/ttgload.c third_party/freetype/ttobjs.c
	@mkdir -p $(dir $@)
	$(CC) $(FT_CFLAGS) -c -o $@ $<
endif

# One list, used to build them, to run them and to clean them. Kept in one
# place because it drifted: three of the tests were run without being named
# as something `test` depends on, so a stale binary could report a pass for
# code that was no longer there.
TESTS = tests/render_test tests/api_test tests/dlg_test tests/input_test \
        tests/resize_test tests/multiwin_test tests/timer_test \
        tests/keys_test tests/menu_test tests/modal_test tests/clip_test \
        tests/image_test tests/geometry_test tests/views_test tests/lvrows_test \
        tests/script_test \
        tests/toolbar_test tests/draw_test tests/popup_test \
        tests/propsheet_test tests/comdlg_test tests/resource_test \
        tests/edit_test tests/registry_test tests/kernel_test \
        tests/font_test \
        tests/monkey_test \
        tests/richedit_test tests/richdrag_test tests/caption_test \
        tests/damage_test tests/capture_test tests/peek_test tests/main_test \
        tests/resdata_test tests/addfont_test tests/unicode_test \
        tests/maximize_test tests/framechange_test tests/ownerdraw_test tests/wmsize_test \
        tests/lists_test tests/wide_test tests/zorder_test tests/mdichild_test tests/mdi_test \
        tests/mouseactivate_test tests/scanconv_test
ifdef FREETYPE
TESTS += tests/outline_test
endif

EXAMPLES = examples/dialog examples/calc examples/controls examples/menu \
           examples/explorer

all: libween32.a $(EXAMPLES)

libween32.a: $(OBJS)
	ar rcs $@ $(OBJS)

$(OBJS): src/ween_internal.h include/ween32.h
src/fonts.o: fonts/arial_ttf.h fonts/tahoma_ttf.h fonts/tahomabd_ttf.h fonts/marlett_ttf.h \
             fonts/mssans_ttf.h

examples/dialog: examples/dialog.c libween32.a
	$(CC) $(CFLAGS) -o $@ examples/dialog.c libween32.a $(LIBS)

examples/calc: examples/calc.c examples/win32_dlg.h libween32.a
	$(CC) $(CFLAGS) -o $@ examples/calc.c libween32.a $(LIBS) -lm

# The control sampler is shared with tools/refcapture, which builds the very
# same file against real win32 to produce the reference render.
examples/controls: examples/controls.c libween32.a
	$(CC) $(CFLAGS) -o $@ examples/controls.c libween32.a $(LIBS)

examples/menu: examples/menu.c libween32.a
	$(CC) $(CFLAGS) -o $@ examples/menu.c libween32.a $(LIBS)

examples/explorer: examples/explorer.c examples/fs.h libween32.a
	$(CC) $(CFLAGS) -o $@ examples/explorer.c libween32.a $(LIBS)

tests/scanconv_test: tests/scanconv_test.c src/scanconv.h libween32.a
	$(CC) $(CFLAGS) -o $@ tests/scanconv_test.c libween32.a $(LIBS)

tests/outline_test: tests/outline_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/outline_test.c libween32.a $(LIBS)

tests/replay_test: tests/replay_test.c tools/vm/replay.h tools/vm/dump.h libween32.a
	$(CC) $(CFLAGS) -o $@ tests/replay_test.c libween32.a $(LIBS)

tests/monkey_test: tests/monkey_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/monkey_test.c libween32.a $(LIBS)

tests/render_test: tests/render_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/render_test.c libween32.a $(LIBS)

tests/api_test: tests/api_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/api_test.c libween32.a $(LIBS)

tests/dlg_test: tests/dlg_test.c examples/win32_dlg.h libween32.a
	$(CC) $(CFLAGS) -o $@ tests/dlg_test.c libween32.a $(LIBS)

tests/input_test: tests/input_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/input_test.c libween32.a $(LIBS)

tests/ownerdraw_test: tests/ownerdraw_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/ownerdraw_test.c libween32.a $(LIBS)

tests/lists_test: tests/lists_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/lists_test.c libween32.a $(LIBS)

tests/resize_test: tests/resize_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/resize_test.c libween32.a $(LIBS)

tests/maximize_test: tests/maximize_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/maximize_test.c libween32.a $(LIBS)

tests/framechange_test: tests/framechange_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/framechange_test.c libween32.a $(LIBS)

tests/mdichild_test: tests/mdichild_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/mdichild_test.c libween32.a $(LIBS)

tests/mdi_test: tests/mdi_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/mdi_test.c libween32.a $(LIBS)

tests/mouseactivate_test: tests/mouseactivate_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/mouseactivate_test.c libween32.a $(LIBS)

tests/wmsize_test: tests/wmsize_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/wmsize_test.c libween32.a $(LIBS)

tests/zorder_test: tests/zorder_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/zorder_test.c libween32.a $(LIBS)

tests/multiwin_test: tests/multiwin_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/multiwin_test.c libween32.a $(LIBS)

tests/popup_test: tests/popup_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/popup_test.c libween32.a $(LIBS)

tests/propsheet_test: tests/propsheet_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/propsheet_test.c libween32.a $(LIBS)

tests/comdlg_test: tests/comdlg_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/comdlg_test.c libween32.a $(LIBS)

tests/resdata_test: tests/resdata_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/resdata_test.c libween32.a $(LIBS)

tests/resource_test: tests/resource_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/resource_test.c libween32.a $(LIBS)

tests/edit_test: tests/edit_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/edit_test.c libween32.a $(LIBS)

tests/richedit_test: tests/richedit_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/richedit_test.c libween32.a $(LIBS)

tests/richdrag_test: tests/richdrag_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/richdrag_test.c libween32.a $(LIBS)

tests/caption_test: tests/caption_test.c tests/caption_rows.h libween32.a
	$(CC) $(CFLAGS) -o $@ tests/caption_test.c libween32.a $(LIBS)

tests/registry_test: tests/registry_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/registry_test.c libween32.a $(LIBS)

tests/kernel_test: tests/kernel_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/kernel_test.c libween32.a $(LIBS)

tests/timer_test: tests/timer_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/timer_test.c libween32.a $(LIBS)

tests/keys_test: tests/keys_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/keys_test.c libween32.a $(LIBS)

tests/menu_test: tests/menu_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/menu_test.c libween32.a $(LIBS)

tests/modal_test: tests/modal_test.c examples/win32_dlg.h libween32.a
	$(CC) $(CFLAGS) -o $@ tests/modal_test.c libween32.a $(LIBS)

tests/clip_test: tests/clip_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/clip_test.c libween32.a $(LIBS)

tests/image_test: tests/image_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/image_test.c libween32.a $(LIBS)

tests/geometry_test: tests/geometry_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/geometry_test.c libween32.a $(LIBS)

tests/script_test: tests/script_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/script_test.c libween32.a $(LIBS)

tests/views_test: tests/views_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/views_test.c libween32.a $(LIBS)

tests/lvrows_test: tests/lvrows_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/lvrows_test.c libween32.a $(LIBS)

tests/toolbar_test: tests/toolbar_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/toolbar_test.c libween32.a $(LIBS)

tests/draw_test: tests/draw_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/draw_test.c libween32.a $(LIBS)

tests/font_test: tests/font_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/font_test.c libween32.a $(LIBS)

tests/addfont_test: tests/addfont_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/addfont_test.c libween32.a $(LIBS)

tests/unicode_test: tests/unicode_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/unicode_test.c libween32.a $(LIBS)

tests/wide_test: tests/wide_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/wide_test.c libween32.a $(LIBS)

tests/damage_test: tests/damage_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/damage_test.c libween32.a $(LIBS)

tests/capture_test: tests/capture_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/capture_test.c libween32.a $(LIBS)

tests/peek_test: tests/peek_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/peek_test.c libween32.a $(LIBS)

# The archive is named before the program on purpose, as Zig orders a link:
# the C runtime has asked for main by the time it is read, so the member with
# the weak main comes in. It is named again after, for everything else.
tests/main_test: tests/main_test.c libween32.a
	$(CC) $(CFLAGS) -o $@ libween32.a tests/main_test.c libween32.a $(LIBS)

test: $(TESTS)
	@for t in $(TESTS); do ./$$t || exit 1; done

# What only a real X server can show: skipped without Xvfb.
tests/x11_hints_probe: tests/x11_hints_probe.c libween32.a
	$(CC) $(CFLAGS) -o $@ tests/x11_hints_probe.c libween32.a $(LIBS)

test-x11: tests/x11_hints_probe
	@tests/x11_hints.sh

# The other half of the promise: the same example source has to build against
# the real windows.h, and the constants have to be the numbers Windows gives
# them. Needs zig for its bundled mingw-w64 headers; skipped without it.
ZIGWIN = $(ZIG) cc -target x86_64-windows-gnu -std=c99 -Iinclude

# Which zig. The C half needs nothing but its bundled mingw-w64 headers, so
# any will do; the package -- and with it examples/paint, which is written
# in Zig -- needs the version build.zig.zon asks for, and is skipped rather
# than failed when the one on PATH is older.
ZIG ?= zig
ZIG_NEEDS = 0.17
# Where zig keeps its build cache: outside the tree, in the temporary
# directory. Override it with ZIG_CACHE=DIR.
ZIG_CACHE ?= $(or $(TMPDIR),/tmp)/ween32-zig-cache

# The same source both ways, and both of them built. The Windows half is what
# this target was written for; the host half is here because build.zig keeps
# its own list of the library's sources and `make` does not read it -- a file
# added to one and not the other leaves every Zig program that depends on
# ween32 failing to link while `make` stays green. That is exactly what
# happened to src/richedit.c, and this line is what would have said so.
win32:
	@command -v $(ZIG) >/dev/null || { echo "win32: zig not installed, skipped"; exit 0; }
	@for src in $(EXAMPLES:%=%.c); do \
	   echo "  win32 $$src"; \
	   $(ZIGWIN) $$src -luser32 -lgdi32 -lcomctl32 -lshell32 -o /tmp/ween32-win32.exe || exit 1; \
	 done
	@python3 tools/win32check/genconsts.py > /tmp/ween32-consts.c
	@$(ZIG) cc -target x86_64-windows-gnu -std=c11 -o /tmp/ween32-consts.exe \
	   /tmp/ween32-consts.c && echo "  win32 constants agree"
	@python3 tools/win32check/genstructs.py > /tmp/ween32-dump.c
	@$(CC) -std=c99 -Iinclude -o /tmp/ween32-dump /tmp/ween32-dump.c
	@/tmp/ween32-dump > /tmp/ween32-structs.c
	@$(ZIG) cc -target x86_64-windows-gnu -std=c11 -o /tmp/ween32-structs.exe \
	   /tmp/ween32-structs.c && echo "  win32 structs agree"
	@python3 tools/zigbind/checkconsts.py include/ween32.h zig/ween32.zig
	@python3 tools/zigbind/genstructs.py > /tmp/ween32-zdump.c
	@$(CC) -std=c99 -Iinclude -o /tmp/ween32-zdump /tmp/ween32-zdump.c
	@/tmp/ween32-zdump > /tmp/ween32-zcheck.zig
	@$(ZIG) build-obj -femit-bin=/tmp/ween32-zcheck.o \
	   --dep ween32 -Mroot=/tmp/ween32-zcheck.zig -Mween32=zig/ween32.zig \
	   && echo "  zig binding agrees with the header"
	@case "$$($(ZIG) version)" in \
	   $(ZIG_NEEDS)*) echo "  win32 examples/paint (zig)"; \
	      $(ZIG) build paint -Dtarget=x86_64-windows-gnu \
	         --cache-dir $(ZIG_CACHE)-win --prefix zig-out-win || exit 1; \
	      echo "  ween32 examples/paint (zig)"; \
	      $(ZIG) build paint --cache-dir $(ZIG_CACHE) || exit 1;; \
	   *) echo "  win32 examples/paint: needs zig $(ZIG_NEEDS), skipped";; \
	 esac

clean:
	rm -f $(OBJS) libween32.a $(EXAMPLES) $(TESTS)

.PHONY: all test test-x11 win32 clean
