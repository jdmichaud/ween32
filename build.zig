//! Zig package for ween32: exposes
//!   - module "ween32": the Zig bindings (zig/ween32.zig) — the win32 API
//!     surface, identical on every platform;
//!   - on non-Windows targets, the bindings link the bundled C library
//!     (software renderer + X11 backend);
//!   - on Windows they link the real user32/gdi32 instead: ween32 *is*
//!     win32 there, so the same application code gets the native system.
//!
//! Consume from a build.zig:
//!   const ween32 = b.dependency("ween32", .{ .target = t, .optimize = o });
//!   exe.root_module.addImport("ween32", ween32.module("ween32"));

const std = @import("std");

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    // A program someone runs rather than steps through, so the default is
    // the fast one: Debug leaves every blit and every bounds check
    // unoptimised, which is the difference between a pencil that follows the
    // pointer and one that lags a tenth of a second behind it.
    // `-Doptimize=Debug` still asks for the other thing.
    // Which member means "as fast as it goes" is asked for by name rather
    // than written down; optimizeNamed below says why it cannot be.
    const fast = optimizeNamed("fast");

    const optimize = b.option(std.builtin.OptimizeMode, "optimize",
        "Prioritize performance, safety, or binary size") orelse fast;

    // Fonts drawn from their outlines, as Windows 2000 draws them, for a
    // program that adds TrueType fonts without bitmap strikes. Off unless
    // asked for: it brings FreeType in (third_party/freetype/README.md),
    // and a program that adds no such font draws the same without it.
    const outline_fonts = b.option(bool, "outline-fonts",
        "Draw added TrueType fonts from their outlines (builds FreeType)") orelse false;

    const mod = b.addModule("ween32", .{
        .root_source_file = b.path("zig/ween32.zig"),
        .target = target,
        .optimize = optimize,
    });

    if (target.result.os.tag == .windows) {
        mod.linkSystemLibrary("user32", .{});
        mod.linkSystemLibrary("gdi32", .{});
        mod.linkSystemLibrary("comctl32", .{});
        mod.linkSystemLibrary("comdlg32", .{});
        // the registry, where a program keeps its settings
        mod.linkSystemLibrary("advapi32", .{});
        // and the one a program without a C runtime would otherwise be
        // missing: the file calls, and what Zig's own start-up needs
        mod.linkSystemLibrary("kernel32", .{});
        addExamples(b, mod, target, optimize);
        return;
    }

    const lib_mod = b.createModule(.{
        .target = target,
        .optimize = optimize,
        .link_libc = true,
    });
    lib_mod.addCSourceFiles(.{
        .files = &.{
            "src/surface.c",
            "src/classic.c",
            "src/scanconv.c",
            "src/font.c",
            "src/marlett.c",
            "src/fonts.c",
            "src/propsheet.c",
            "src/gdi.c",
            "src/draw.c",
            "src/comdlg.c",
            "src/menu.c",
            "src/imagelist.c",
            "src/user.c",
            "src/wide.c",
            "src/richedit.c",
            "src/dialog.c",
            "src/mdi.c",
            "src/registry.c",
            "src/resource.c",
            "src/resource_none.c",
            "src/controls.c",
            "src/printing.c",
            "src/file.c",
            "src/kernel.c",
            "src/shell.c",
            "src/winmain.c",
            "src/shellart.c",
            "src/cursorart.c",
            "src/headless.c",
            "src/x11.c",
        },
        .flags = &.{ "-std=c99", "-DWEEN_BACKEND_X11" },
    });
    lib_mod.addIncludePath(b.path("include"));
    lib_mod.linkSystemLibrary("X11", .{});
    if (outline_fonts) addOutlineFonts(b, lib_mod);

    const lib = b.addLibrary(.{
        .name = "ween32",
        .linkage = .static,
        .root_module = lib_mod,
    });
    // Installed as well, for `zig build install` and anything that consumes
    // the artifact's headers rather than linking the package: ween32.h at the
    // root, and the win32 one-liners beside it. On Windows the package is not
    // built at all and the real headers are the ones found.
    lib.installHeadersDirectory(b.path("include"), "", .{});
    lib.installHeadersDirectory(b.path("include/win32"), "", .{});
    b.installArtifact(lib);

    mod.linkLibrary(lib);
    addExamples(b, mod, target, optimize);
}

/// The outline fonts: the font layer, the scan converter, and the part of
/// FreeType that reads a TrueType font and runs its hinting. Three files of
/// its TrueType driver are replaced by those of third_party/freetype.
fn addOutlineFonts(b: *std.Build, lib_mod: *std.Build.Module) void {
    const dep = b.lazyDependency("freetype_src", .{}) orelse return;
    // The archive of the tag unpacks one folder down.
    const root = dep.path("freetype-VER-2-13-3");
    const ft_flags: []const []const u8 = &.{
        "-DFT2_BUILD_LIBRARY",
        "-DFT_CONFIG_MODULES_H=<ftmodule.h>",
        "-fno-sanitize=undefined",
    };
    lib_mod.addCMacro("WEEN_OUTLINE_FONTS", "1");
    lib_mod.addCSourceFiles(.{
        .files = &.{"src/outline.c"},
        .flags = &.{"-std=c99"},
    });
    lib_mod.addIncludePath(root.path(b, "include"));
    // truetype.c finds its three changed files beside itself, and the
    // other files of the driver in the sources of FreeType.
    lib_mod.addIncludePath(root.path(b, "src/truetype"));
    // ftmodule.h, the list of the modules built
    lib_mod.addIncludePath(b.path("third_party/freetype"));
    lib_mod.addCSourceFiles(.{
        .root = root,
        .files = &.{
            "src/base/ftbase.c",
            "src/base/ftbitmap.c",
            "src/base/ftdebug.c",
            "src/base/ftinit.c",
            "src/base/ftmm.c",
            "src/base/ftsystem.c",
            // sfnt reads compressed fonts through it; its zlib is private
            "src/gzip/ftgzip.c",
            "src/sfnt/sfnt.c",
        },
        .flags = ft_flags,
    });
    lib_mod.addCSourceFiles(.{
        .files = &.{"third_party/freetype/truetype.c"},
        .flags = ft_flags,
    });
}

/// The member of the optimize enum that means what you asked for, found by
/// name rather than written down: `ReleaseFast` in one Zig, `release_fast` in
/// the next, and the type info the enum answers with has changed shape as
/// well. Ask for "fast", "safe" or "small" and a rename you never see cannot
/// break the build.
///
/// A program building against this package wants it too -- notepad's default
/// is ReleaseSafe -- so it is public rather than a local in build().
pub fn optimizeNamed(comptime want: []const u8) std.builtin.OptimizeMode {
    return comptime blk: {
        const info = @typeInfo(std.builtin.OptimizeMode).@"enum";
        const names: []const [:0]const u8 =
            if (@hasField(@TypeOf(info), "field_names")) info.field_names else nb: {
                var out: [info.fields.len][:0]const u8 = undefined;
                for (info.fields, 0..) |f, i| out[i] = f.name;
                const frozen = out;
                break :nb &frozen;
            };
        for (names) |name| {
            var lower: [name.len]u8 = undefined;
            for (name, 0..) |c, i| lower[i] = std.ascii.toLower(c);
            if (std.mem.indexOf(u8, &lower, want) != null)
                break :blk std.meta.stringToEnum(std.builtin.OptimizeMode, name).?;
        }
        break :blk @enumFromInt(0); // Debug, if nothing carries that name
    };
}

/// Where a C program finds ween32's headers: `#include <windows.h>` has to
/// resolve off Windows, and `<ween32.h>` under it.
///
/// Both are added as include paths straight into the package, rather than
/// left to the copy `installHeadersDirectory` makes: an include path is read
/// where it stands, so there is no copy step that can come out empty and
/// leave a program failing on `'windows.h' file not found` while the Windows
/// build of the same source, which uses the real headers, stays green.
///
///     const w = b.dependency("ween32", .{ .target = t, .optimize = o });
///     exe.root_module.linkLibrary(w.artifact("ween32"));
///     ween32.addHeaders(w, exe);
pub fn addHeaders(ween32: *std.Build.Dependency,
                  exe: *std.Build.Step.Compile) void {
    exe.root_module.addIncludePath(ween32.path("include"));
    exe.root_module.addIncludePath(ween32.path("include/win32"));
}

/// What to compile, and where its includes come from.
pub const ResourceOptions = struct {
    /// The .rc itself.
    file: std.Build.LazyPath,
    /// Directories its #includes are looked for in -- the one it sits in,
    /// usually, since a resource script includes the program's resource.h.
    include_dirs: []const std.Build.LazyPath = &.{},
    /// The files the script includes or names (headers, cursors, icons).
    /// Away from Windows nothing else tells the build that the resources
    /// are out of date when one of them changes: list them all.
    inputs: []const std.Build.LazyPath = &.{},
};

/// Give a program its resources: its menus, its accelerators, its dialogs and
/// its strings, out of the .rc it already has.
///
/// On Windows this is `addWin32ResourceFile` and the linker puts them in the
/// .exe, which is where USER32 looks. Everywhere else there is no .exe to
/// look in, so the script is compiled with the same `zig rc` and the bytes it
/// produces are carried into the program as an object; ween32 reads the .res
/// itself. Either way the program calls LoadMenu and gets its menu, which is
/// the whole point: nothing in the program knows which of the two happened.
///
///     const w = b.dependency("ween32", .{ .target = t, .optimize = o });
///     ween32.addResources(b, w, exe, .{ .file = b.path("app.rc"),
///                                       .include_dirs = &.{b.path(".")} });
pub fn addResources(b: *std.Build, ween32: *std.Build.Dependency,
                    exe: *std.Build.Step.Compile, opts: ResourceOptions) void {
    if (exe.rootModuleTarget().os.tag == .windows) {
        exe.root_module.addWin32ResourceFile(.{ .file = opts.file, .include_paths = opts.include_dirs });
        return;
    }
    const rc = b.addSystemCommand(&.{ b.graph.zig_exe, "rc", "/fo" });
    const res = rc.addOutputFileArg("app.res");
    for (opts.include_dirs) |dir| {
        rc.addArg("/i");
        rc.addDirectoryArg(dir);
    }
    // Everything after `--` is the input, however it begins: an absolute path
    // starts with a slash and `zig rc` takes options with one too, so without
    // this the script's own path is read as an option and the compile stops
    // on it.
    rc.addArg("--");
    rc.addFileArg(opts.file);
    for (opts.inputs) |input| rc.addFileInput(input);

    const blob = b.createModule(.{
        .root_source_file = ween32.path("zig/resource_blob.zig"),
        .target = exe.root_module.resolved_target,
        .optimize = exe.root_module.optimize orelse .Debug,
    });
    blob.addAnonymousImport("app_res", .{ .root_source_file = res });
    exe.root_module.addObject(b.addObject(.{
        .name = "ween32_resources",
        .root_module = blob,
    }));
}

/// The Zig examples. `zig build paint` builds Paint; `zig build` builds it
/// along with the library, on either kind of host.
fn addExamples(b: *std.Build, mod: *std.Build.Module, target: std.Build.ResolvedTarget, optimize: std.builtin.OptimizeMode) void {
    const paint = b.addExecutable(.{
        .name = "paint",
        .root_module = b.createModule(.{
            .root_source_file = b.path("examples/paint/main.zig"),
            .target = target,
            .optimize = optimize,
            // libpng, which reads and writes the .png half of Paint's file
            // handling, is a C library and brings the C runtime with it on
            // either kind of host. The picture files themselves still go in
            // and out through CreateFile, ReadFile and WriteFile, as a
            // win32 program does; it is only the deflate that asks the
            // runtime for anything.
            .link_libc = true,
        }),
    });
    paint.root_module.addImport("ween32", mod);
    // libpng, from allyourcodebase's packaging: the upstream sources built
    // by `zig build`, with zlib under them. The declarations the program
    // calls it through are translated out of png.h as the library built it,
    // read where it stands out of the very sources the wrapper pins -- not
    // out of the library's installed headers, which are gathered by copying
    // directories and do not survive every filesystem this checkout builds
    // on (the note beside addHeaders above says how that goes). This Zig
    // has no @cImport to do it in place with.
    const png_dep = b.dependency("libpng", .{ .target = target, .optimize = optimize });
    const png_lib = png_dep.artifact("png");
    // zlib's headers, reached for libpng's compile the plain way: the
    // wrapper is handed them through the installed-headers copy that does
    // not survive every filesystem this checkout builds on, and on a host
    // with a zlib of its own the compile quietly uses *that* header
    // instead. Read where they stand, out of the very sources pinned in
    // build.zig.zon, and neither can happen.
    const zlib_src = b.dependency("zlib_src", .{});
    png_lib.root_module.addIncludePath(zlib_src.path(""));
    paint.root_module.linkLibrary(png_lib);
    const png_src = b.dependency("libpng_src", .{});
    const png_h = b.addTranslateC(.{
        .root_source_file = png_src.path("png.h"),
        .target = target,
        .optimize = optimize,
    });
    // pnglibconf.h, which png.h was built expecting, sits in the wrapper
    png_h.addIncludePath(png_dep.path(""));
    paint.root_module.addImport("libpng", png_h.createModule());
    // A program with windows, not a console one: without this the loader
    // opens a console beside it.
    if (target.result.os.tag == .windows)
        paint.subsystem = .windows;
    b.installArtifact(paint);
    const step = b.step("paint", "Build Paint");
    step.dependOn(&b.addInstallArtifact(paint, .{}).step);
}
