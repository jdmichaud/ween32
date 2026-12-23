//! Zig bindings for the win32-compatible API.
//!
//! On non-Windows targets these symbols resolve to libween32 (link the
//! `ween32` artifact); on Windows they are the real USER32/GDI32/COMCTL32 —
//! same names, signatures and constants, so application code is identical on
//! both. This mirrors include/ween32.h; keep the two in sync.
//!
//! The constants at the end are *generated* from that header by
//! `tools/zigbind/genconsts.py --merge`, because a constant copied wrong is a
//! bug that compiles, links and runs — and `make win32` already checks the C
//! header's values against the real Windows SDK, so the Zig side inherits
//! that check instead of needing a second one. Everything above them is
//! written by hand.

const std = @import("std");


// ---- fundamental types (LLP64-faithful) ---------------------------------

pub const BOOL = c_int;
pub const BYTE = u8;
pub const WORD = u16;
pub const SHORT = i16;
pub const DWORD = u32;
pub const LONG = i32;
pub const UINT = c_uint;
pub const WPARAM = usize;
pub const LONG_PTR = isize;
pub const LPARAM = isize;
pub const LRESULT = isize;
pub const INT_PTR = isize;
pub const UINT_PTR = usize;
pub const SIZE_T = usize;
pub const ATOM = u16;
pub const COLORREF = u32; // 0x00BBGGRR
pub const LPCSTR = [*:0]const u8;
pub const LPSTR = [*:0]u8;
pub const WCHAR = u16;
pub const LPCWSTR = [*:0]const u16;
pub const TRUE: BOOL = 1;
pub const FALSE: BOOL = 0;

pub const HWND = *opaque {};
pub const HDC = *opaque {};
pub const HGDIOBJ = *opaque {};
pub const HBRUSH = HGDIOBJ;
pub const HFONT = HGDIOBJ;
pub const HPEN = HGDIOBJ;
pub const HBITMAP = HGDIOBJ;
pub const HINSTANCE = ?*anyopaque;
pub const HICON = ?*anyopaque;
pub const HCURSOR = ?*anyopaque;
pub const HMENU = ?*anyopaque;
pub const HANDLE = ?*anyopaque;
pub const HACCEL = ?*anyopaque;
pub const HIMAGELIST = ?*anyopaque;
pub const HPALETTE = ?*anyopaque;
pub const HPROPSHEETPAGE = ?*anyopaque;
pub const HMODULE = HINSTANCE;
pub const HRSRC = ?*anyopaque;
pub const HGLOBAL = ?*anyopaque;

pub const POINT = extern struct { x: LONG, y: LONG };
/// What WM_GETMINMAXINFO fills.
pub const MINMAXINFO = extern struct {
    ptReserved: POINT,
    ptMaxSize: POINT,
    ptMaxPosition: POINT,
    ptMinTrackSize: POINT,
    ptMaxTrackSize: POINT,
};
pub const RECT = extern struct { left: LONG, top: LONG, right: LONG, bottom: LONG };
pub const SIZE = extern struct { cx: LONG, cy: LONG };

pub const MSG = extern struct {
    hwnd: ?HWND,
    message: UINT,
    wParam: WPARAM,
    lParam: LPARAM,
    time: DWORD,
    pt: POINT,
};

pub const WNDPROC = *const fn (HWND, UINT, WPARAM, LPARAM) callconv(.c) LRESULT;
pub const DLGPROC = *const fn (HWND, UINT, WPARAM, LPARAM) callconv(.c) INT_PTR;
pub const TIMERPROC = *const fn (HWND, UINT, UINT_PTR, DWORD) callconv(.c) void;

pub const WNDCLASSA = extern struct {
    style: UINT = 0,
    lpfnWndProc: WNDPROC,
    cbClsExtra: c_int = 0,
    cbWndExtra: c_int = 0,
    hInstance: HINSTANCE = null,
    hIcon: HICON = null,
    hCursor: HCURSOR = null,
    hbrBackground: ?HBRUSH = null,
    lpszMenuName: ?LPCSTR = null,
    lpszClassName: LPCSTR,
};

pub const PAINTSTRUCT = extern struct {
    hdc: HDC,
    fErase: BOOL,
    rcPaint: RECT,
    fRestore: BOOL,
    fIncUpdate: BOOL,
    rgbReserved: [32]BYTE,
};

pub const CREATESTRUCTA = extern struct {
    lpCreateParams: ?*anyopaque,
    hInstance: HINSTANCE,
    hMenu: HMENU,
    hwndParent: ?HWND,
    cy: c_int,
    cx: c_int,
    y: c_int,
    x: c_int,
    style: LONG,
    lpszName: ?LPCSTR,
    lpszClass: ?LPCSTR,
    dwExStyle: DWORD,
};

pub const DRAWITEMSTRUCT = extern struct {
    CtlType: UINT,
    CtlID: UINT,
    itemID: UINT,
    itemAction: UINT,
    itemState: UINT,
    hwndItem: HWND,
    hDC: HDC,
    rcItem: RECT,
    itemData: UINT_PTR,
};

pub const LVITEMA = extern struct {
    mask: UINT = 0,
    iItem: c_int = 0,
    iSubItem: c_int = 0,
    state: UINT = 0,
    stateMask: UINT = 0,
    pszText: ?[*:0]u8 = null,
    cchTextMax: c_int = 0,
    iImage: c_int = 0,
    lParam: LPARAM = 0,
    iIndent: c_int = 0,
    iGroupId: c_int = 0,
    cColumns: UINT = 0,
    puColumns: ?*UINT = null,
};

pub const LVCOLUMNA = extern struct {
    mask: UINT = 0,
    fmt: c_int = 0,
    cx: c_int = 0,
    pszText: ?[*:0]u8 = null,
    cchTextMax: c_int = 0,
    iSubItem: c_int = 0,
    iImage: c_int = 0,
    iOrder: c_int = 0,
};

pub const NMHDR = extern struct {
    hwndFrom: HWND,
    idFrom: UINT_PTR,
    code: UINT,
};

pub const NMLVDISPINFOA = extern struct {
    hdr: NMHDR,
    item: LVITEMA,
};

pub const NMLISTVIEW = extern struct {
    hdr: NMHDR,
    iItem: c_int,
    iSubItem: c_int,
    uNewState: UINT,
    uOldState: UINT,
    uChanged: UINT,
    ptAction: POINT,
    lParam: LPARAM,
};

/// What a tooltip asks its owner for, through WM_NOTIFY. Point `lpszText` at
/// your own string or fill `szText`; the control reads whichever you set.
pub const NMTTDISPINFOA = extern struct {
    hdr: NMHDR,
    lpszText: ?[*:0]u8,
    szText: [80]u8,
    hinst: HINSTANCE,
    uFlags: UINT,
    lParam: LPARAM,
};

pub const TRACKMOUSEEVENT = extern struct {
    cbSize: DWORD,
    dwFlags: DWORD,
    hwndTrack: ?HWND,
    dwHoverTime: DWORD,
};

pub const INITCOMMONCONTROLSEX = extern struct {
    dwSize: DWORD,
    dwICC: DWORD,
};

pub const ACCEL = extern struct {
    fVirt: BYTE,
    key: WORD,
    cmd: WORD,
};

pub const SCROLLINFO = extern struct {
    cbSize: UINT = @sizeOf(SCROLLINFO),
    fMask: UINT = 0,
    nMin: c_int = 0,
    nMax: c_int = 0,
    nPage: UINT = 0,
    nPos: c_int = 0,
    nTrackPos: c_int = 0,
};

pub const BITMAP = extern struct {
    bmType: LONG = 0,
    bmWidth: LONG = 0,
    bmHeight: LONG = 0,
    bmWidthBytes: LONG = 0,
    bmPlanes: WORD = 0,
    bmBitsPixel: WORD = 0,
    bmBits: ?*anyopaque = null,
};

pub const RGBQUAD = extern struct {
    rgbBlue: BYTE = 0,
    rgbGreen: BYTE = 0,
    rgbRed: BYTE = 0,
    rgbReserved: BYTE = 0,
};

pub const BITMAPINFOHEADER = extern struct {
    biSize: DWORD = @sizeOf(BITMAPINFOHEADER),
    biWidth: LONG = 0,
    biHeight: LONG = 0,
    biPlanes: WORD = 1,
    biBitCount: WORD = 24,
    biCompression: DWORD = 0,
    biSizeImage: DWORD = 0,
    biXPelsPerMeter: LONG = 0,
    biYPelsPerMeter: LONG = 0,
    biClrUsed: DWORD = 0,
    biClrImportant: DWORD = 0,
};

pub const BITMAPINFO = extern struct {
    bmiHeader: BITMAPINFOHEADER = .{},
    bmiColors: [1]RGBQUAD = .{.{}},
};

pub const BITMAPFILEHEADER = extern struct {
    bfType: WORD align(1) = 0x4D42, // "BM"
    bfSize: DWORD align(1) = 0,
    bfReserved1: WORD align(1) = 0,
    bfReserved2: WORD align(1) = 0,
    bfOffBits: DWORD align(1) = 0,
};

// A dialog template, as CreateDialogIndirectParam takes one: the header, then
// each control, every one of them padded to a 4-byte boundary. The strings
// are UTF-16 in a real template; ween32 and win32 both read them that way.
// align(2), not align(4): the C header wraps these two in `#pragma pack(2)`,
// as win32 does, so DLGTEMPLATE is eighteen bytes and not twenty. A dialog
// template is a run of bytes -- the header, then the menu, class and title,
// then the items -- so two bytes of tail padding here put everything after it
// out of place. Caught by tools/zigbind/genstructs.py.
pub const DLGTEMPLATE = extern struct {
    style: DWORD align(2),
    dwExtendedStyle: DWORD align(2),
    cdit: WORD,
    x: i16,
    y: i16,
    cx: i16,
    cy: i16,
};

pub const DLGITEMTEMPLATE = extern struct {
    style: DWORD align(2),
    dwExtendedStyle: DWORD align(2),
    x: i16,
    y: i16,
    cx: i16,
    cy: i16,
    id: WORD,
};

// ---- the property sheet ---------------------------------------------------
//
// A tabbed dialog: one page per tab, each page a dialog of its own, and the
// sheet's own frame and buttons around them. `examples/explorer`'s Folder
// Options and Properties are two, and WordPad's View > Options is a third.
//
// The C header has had this since before there was a Zig module, and the
// module had none of it -- so a Zig program could create a tab control and
// nothing that drives one. That absence is the shape the binding gate cannot
// report: it checks that what the module *says* agrees with the header, and a
// name the module never mentions is a name it never disagrees with.

/// One page. `pResource` is the dialog template it is built from and
/// `pfnDlgProc` the procedure that runs it, exactly as a modal dialog's are;
/// `pszTitle` is the tab's own label when PSP_USETITLE is set, which is how
/// five pages built from one template come to have five different tabs.
pub const PROPSHEETPAGEA = extern struct {
    dwSize: DWORD = @sizeOf(PROPSHEETPAGEA),
    dwFlags: DWORD = 0,
    hInstance: HINSTANCE = null,
    pResource: ?*const DLGTEMPLATE = null,
    hIcon: HICON = null,
    pszTitle: ?LPCSTR = null,
    pfnDlgProc: ?DLGPROC = null,
    lParam: LPARAM = 0,
    pfnCallback: ?*anyopaque = null,
    pcRefParent: ?*UINT = null,
};

/// **Five of the sheet's members are unions on win32**, and the C header says
/// why that matters: a union of a UINT and a pointer is eight bytes and
/// eight-aligned, so a `nStartPage` declared as a bare UINT sits at 44 where
/// win32 has it at 48, and every field after it is out too.
///
/// Zig has no anonymous struct member, so each union is a named type here.
/// **The names are ween32's** -- win32 does not name these, its header being
/// C11 where ours is C99 -- and each carries win32's own member names inside,
/// so a caller writes the member the documentation names.
pub const PROPSHEETHEADERA_ICON = extern union {
    hIcon: HICON,
    pszIcon: LPCSTR,
};
/// A page number, or the name of a page: PSH_USEPSTARTPAGE picks the second.
///
/// **The field that holds this is called `pStartPage` and not `nStartPage`**,
/// which reads oddly and is deliberate. `tools/zigbind/genstructs.py` checks
/// each field's width against `sizeof` of the C member of the *same name*, and
/// of these two -- the same eight bytes between them -- only `pStartPage`
/// answers 8. So the page to open on is written
///
///     .pStartPage = .{ .nStartPage = 0 }
///
/// and the arrangement that reads better is the one that could be silently
/// wrong. The other four unions hold two pointers each, so either name would
/// have passed and they take the one win32's documentation leads with.
pub const PROPSHEETHEADERA_STARTPAGE = extern union {
    nStartPage: UINT,
    pStartPage: LPCSTR,
};
/// An array of pages, or an array of handles to them: PSH_PROPSHEETPAGE picks
/// the first.
pub const PROPSHEETHEADERA_PAGES = extern union {
    ppsp: ?[*]const PROPSHEETPAGEA,
    phpage: ?[*]HPROPSHEETPAGE,
};
pub const PROPSHEETHEADERA_WATERMARK = extern union {
    hbmWatermark: ?HBITMAP,
    pszbmWatermark: LPCSTR,
};
pub const PROPSHEETHEADERA_HEADER = extern union {
    hbmHeader: ?HBITMAP,
    pszbmHeader: LPCSTR,
};

/// The sheet itself: its frame, its caption, and the pages it is made of.
pub const PROPSHEETHEADERA = extern struct {
    dwSize: DWORD = @sizeOf(PROPSHEETHEADERA),
    dwFlags: DWORD = 0,
    hwndParent: ?HWND = null,
    hInstance: HINSTANCE = null,
    hIcon: PROPSHEETHEADERA_ICON = .{ .hIcon = null },
    pszCaption: ?LPCSTR = null,
    nPages: UINT = 0,
    pStartPage: PROPSHEETHEADERA_STARTPAGE = .{ .nStartPage = 0 },
    ppsp: PROPSHEETHEADERA_PAGES = .{ .ppsp = null },
    pfnCallback: ?*anyopaque = null,
    hbmWatermark: PROPSHEETHEADERA_WATERMARK = .{ .hbmWatermark = null },
    hplWatermark: HPALETTE = null,
    hbmHeader: PROPSHEETHEADERA_HEADER = .{ .hbmHeader = null },
};

/// What a page is told through WM_NOTIFY -- PSN_SETACTIVE when it comes up,
/// PSN_APPLY when OK or Apply is pressed, PSN_RESET when Cancel is.
pub const PSHNOTIFY = extern struct {
    hdr: NMHDR,
    lParam: LPARAM,
};

// ---- macros --------------------------------------------------------------

inline fn asUsize(v: anytype) usize {
    return switch (@typeInfo(@TypeOf(v))) {
        .int => |i| if (i.signedness == .signed)
            @bitCast(@as(isize, v))
        else
            @as(usize, v),
        else => v, // comptime_int
    };
}

pub inline fn LOWORD(l: anytype) WORD {
    return @truncate(asUsize(l));
}
pub inline fn HIWORD(l: anytype) WORD {
    return @truncate(asUsize(l) >> 16);
}
pub inline fn MAKELPARAM(a: WORD, b: WORD) LPARAM {
    return @bitCast(@as(usize, a) | (@as(usize, b) << 16));
}
pub inline fn MAKEWPARAM(a: WORD, b: WORD) WPARAM {
    return @as(usize, a) | (@as(usize, b) << 16);
}
pub inline fn GET_X_LPARAM(lp: LPARAM) i32 {
    return @as(i16, @bitCast(LOWORD(lp)));
}
pub inline fn GET_Y_LPARAM(lp: LPARAM) i32 {
    return @as(i16, @bitCast(HIWORD(lp)));
}
pub inline fn RGB(r: u8, g: u8, b: u8) COLORREF {
    return @as(u32, r) | (@as(u32, g) << 8) | (@as(u32, b) << 16);
}
pub inline fn GetRValue(c: COLORREF) u8 {
    return @truncate(c);
}
pub inline fn GetGValue(c: COLORREF) u8 {
    return @truncate(c >> 8);
}
pub inline fn GetBValue(c: COLORREF) u8 {
    return @truncate(c >> 16);
}
pub inline fn MAKEINTRESOURCE(i: u16) LPCSTR {
    return @ptrFromInt(@as(usize, i));
}
/// The W form can name an odd number, which no aligned UTF-16 pointer can
/// hold: so it is a byte-aligned one, which any LPCWSTR passes as.
pub const LPCWSTR_RESOURCE = [*:0]align(1) const u16;
pub inline fn MAKEINTRESOURCEW(i: u16) LPCWSTR_RESOURCE {
    return @ptrFromInt(@as(usize, i));
}

pub const CW_USEDEFAULT: c_int = @bitCast(@as(u32, 0x80000000));

// The stock cursors, which are numbers pretending to be strings: the C
// header spells them as casts, so they are written out here rather than
// generated with the rest.
pub const IDC_ARROW = MAKEINTRESOURCE(32512);
pub const IDC_IBEAM = MAKEINTRESOURCE(32513);
pub const IDC_WAIT = MAKEINTRESOURCE(32514);
pub const IDC_CROSS = MAKEINTRESOURCE(32515);
pub const IDC_SIZENWSE = MAKEINTRESOURCE(32642);
pub const IDC_SIZENESW = MAKEINTRESOURCE(32643);
pub const IDC_SIZEWE = MAKEINTRESOURCE(32644);
pub const IDC_SIZENS = MAKEINTRESOURCE(32645);
pub const IDC_SIZEALL = MAKEINTRESOURCE(32646);
pub const IDC_HAND = MAKEINTRESOURCE(32649);

// The resource types, numbers pretending to be strings as the cursors are.
pub const RT_CURSOR = MAKEINTRESOURCE(1);
pub const RT_BITMAP = MAKEINTRESOURCE(2);
pub const RT_ICON = MAKEINTRESOURCE(3);
pub const RT_MENU = MAKEINTRESOURCE(4);
pub const RT_DIALOG = MAKEINTRESOURCE(5);
pub const RT_STRING = MAKEINTRESOURCE(6);
pub const RT_ACCELERATOR = MAKEINTRESOURCE(9);
pub const RT_RCDATA = MAKEINTRESOURCE(10);
pub const RT_GROUP_CURSOR = MAKEINTRESOURCE(12);
pub const RT_GROUP_ICON = MAKEINTRESOURCE(14);

// ---- USER32: windows and messages ---------------------------------------

pub extern fn RegisterClassA(wc: *const WNDCLASSA) callconv(.c) ATOM;
/// A message number every program in the system agrees on, from a name.
/// Ask twice for the same name and you get the same number; ask for a
/// name nobody else has used and you get one nobody else will get. It is
/// how `FINDMSGSTRING` becomes something a window procedure can compare
/// `msg` against.
pub extern fn RegisterWindowMessageA(name: LPCSTR) callconv(.c) UINT;
pub extern fn CreateWindowExA(ex_style: DWORD, class_name: LPCSTR, window_name: ?LPCSTR, style: DWORD, x: c_int, y: c_int, w: c_int, h: c_int, parent: ?HWND, menu: HMENU, inst: HINSTANCE, param: ?*anyopaque) callconv(.c) ?HWND;
pub fn CreateWindowA(class_name: LPCSTR, window_name: ?LPCSTR, style: DWORD, x: c_int, y: c_int, w: c_int, h: c_int, parent: ?HWND, menu: HMENU, inst: HINSTANCE, param: ?*anyopaque) ?HWND {
    return CreateWindowExA(0, class_name, window_name, style, x, y, w, h, parent, menu, inst, param);
}
pub extern fn DestroyWindow(wnd: HWND) callconv(.c) BOOL;
pub extern fn ShowWindow(wnd: HWND, cmd: c_int) callconv(.c) BOOL;
pub extern fn IsZoomed(wnd: HWND) callconv(.c) BOOL;
pub extern fn IsIconic(wnd: HWND) callconv(.c) BOOL;
pub extern fn SystemParametersInfoA(action: UINT, param: UINT, out: ?*anyopaque, win_ini: UINT) callconv(.c) BOOL;
pub extern fn SetWindowTextA(wnd: HWND, text: LPCSTR) callconv(.c) BOOL;
pub extern fn GetWindowTextA(wnd: HWND, out: LPSTR, max: c_int) callconv(.c) c_int;
pub extern fn GetClassNameA(wnd: HWND, out: LPSTR, max: c_int) callconv(.c) c_int;
pub extern fn GetWindowTextLengthA(wnd: HWND) callconv(.c) c_int;

/// The local time, as a program asks for it rather than as libc gives it.
pub const SYSTEMTIME = extern struct {
    wYear: WORD = 0,
    wMonth: WORD = 0,
    wDayOfWeek: WORD = 0,
    wDay: WORD = 0,
    wHour: WORD = 0,
    wMinute: WORD = 0,
    wSecond: WORD = 0,
    wMilliseconds: WORD = 0,
};
pub extern fn GetLocalTime(st: *SYSTEMTIME) callconv(.c) void;
pub extern fn GetClientRect(wnd: HWND, rect: *RECT) callconv(.c) BOOL;
pub extern fn GetWindowRect(wnd: HWND, rect: *RECT) callconv(.c) BOOL;
pub extern fn AdjustWindowRect(rect: *RECT, style: DWORD, menu: BOOL) callconv(.c) BOOL;
pub extern fn AdjustWindowRectEx(rect: *RECT, style: DWORD, menu: BOOL, ex_style: DWORD) callconv(.c) BOOL;
pub extern fn GetDpiForSystem() callconv(.c) UINT;
pub extern fn MoveWindow(wnd: HWND, x: c_int, y: c_int, w: c_int, h: c_int, repaint: BOOL) callconv(.c) BOOL;
pub extern fn SetWindowPos(wnd: HWND, after: ?HWND, x: c_int, y: c_int, cx: c_int, cy: c_int, flags: UINT) callconv(.c) BOOL;
pub const SWP_NOSIZE = 0x0001;
pub const SWP_NOMOVE = 0x0002;
pub const SWP_NOZORDER = 0x0004;
pub const SWP_NOREDRAW = 0x0008;
pub const SWP_NOACTIVATE = 0x0010;
pub const SWP_SHOWWINDOW = 0x0040;
pub const SWP_HIDEWINDOW = 0x0080;
pub const SWP_FRAMECHANGED = 0x0020;
pub extern fn InvalidateRect(wnd: HWND, rect: ?*const RECT, erase: BOOL) callconv(.c) BOOL;
pub extern fn UpdateWindow(wnd: HWND) callconv(.c) BOOL;
pub extern fn GetDlgItem(dlg: HWND, id: c_int) callconv(.c) ?HWND;
pub extern fn GetDlgCtrlID(wnd: HWND) callconv(.c) c_int;
/// A window related to `wnd`: GW_CHILD its first child, GW_HWNDNEXT the
/// sibling after it, in the order of the z-order.
pub extern fn GetWindow(wnd: HWND, cmd: UINT) callconv(.c) ?HWND;
pub const GW_HWNDFIRST: UINT = 0;
pub const GW_HWNDLAST: UINT = 1;
pub const GW_HWNDNEXT: UINT = 2;
pub const GW_HWNDPREV: UINT = 3;
pub const GW_OWNER: UINT = 4;
pub const GW_CHILD: UINT = 5;
pub extern fn GetActiveWindow() callconv(.c) ?HWND;
pub extern fn GetDlgItemTextA(dlg: HWND, id: c_int, out: LPSTR, max: c_int) callconv(.c) UINT;
pub extern fn SetDlgItemTextA(dlg: HWND, id: c_int, text: LPCSTR) callconv(.c) BOOL;
pub extern fn SetFocus(wnd: ?HWND) callconv(.c) ?HWND;
pub extern fn GetFocus() callconv(.c) ?HWND;
pub extern fn SetCapture(wnd: HWND) callconv(.c) ?HWND;
pub extern fn ReleaseCapture() callconv(.c) BOOL;
pub extern fn GetCapture() callconv(.c) ?HWND;
pub extern fn GetParent(wnd: HWND) callconv(.c) ?HWND;
pub extern fn EnableWindow(wnd: HWND, enable: BOOL) callconv(.c) BOOL;
pub extern fn IsWindowEnabled(wnd: HWND) callconv(.c) BOOL;
pub extern fn CheckDlgButton(dlg: HWND, id: c_int, check: UINT) callconv(.c) BOOL;
pub extern fn IsDlgButtonChecked(dlg: HWND, id: c_int) callconv(.c) UINT;
pub extern fn CheckRadioButton(dlg: HWND, first: c_int, last: c_int, check: c_int) callconv(.c) BOOL;
pub extern fn GetSystemMetrics(index: c_int) callconv(.c) c_int;
pub extern fn GetCommandLineA() callconv(.c) LPSTR;

/// The six byte counts are SIZE_T -- as wide as a pointer -- and only the
/// length and the load are DWORD. Declaring them all DWORD makes this struct
/// half the size win32 fills in, and GlobalMemoryStatus writes the whole of
/// its own over the top of it: the fields read wrong and the stack takes the
/// rest. That is true of the real USER32 as much as of ween32, so this was
/// wrong on Windows too.
pub const MEMORYSTATUS = extern struct {
    dwLength: DWORD = @sizeOf(MEMORYSTATUS),
    dwMemoryLoad: DWORD = 0,
    dwTotalPhys: SIZE_T = 0,
    dwAvailPhys: SIZE_T = 0,
    dwTotalPageFile: SIZE_T = 0,
    dwAvailPageFile: SIZE_T = 0,
    dwTotalVirtual: SIZE_T = 0,
    dwAvailVirtual: SIZE_T = 0,
};
pub extern fn GlobalMemoryStatus(status: *MEMORYSTATUS) callconv(.c) void;
/// The login name of the user the process runs as (ADVAPI32). `size` is the
/// room in characters and comes back as the length with the terminator, or,
/// with FALSE, as the room needed.
pub extern fn GetUserNameA(buffer: ?LPSTR, size: *DWORD) callconv(.c) BOOL;
pub extern fn ClientToScreen(wnd: HWND, pt: *POINT) callconv(.c) BOOL;
pub extern fn ScreenToClient(wnd: HWND, pt: *POINT) callconv(.c) BOOL;
pub extern fn GetCursorPos(pt: *POINT) callconv(.c) BOOL;

// ---- files ----------------------------------------------------------------
// What a win32 program reads and writes a file with. Going through these
// rather than the C library's is also what lets the Windows build carry no C
// runtime: the one a modern toolchain links is the UCRT, which a machine of
// this vintage cannot even start a program that asks for.
pub const INVALID_HANDLE_VALUE: HANDLE = @ptrFromInt(std.math.maxInt(usize));
pub const GENERIC_READ: u32 = 0x80000000;
pub const GENERIC_WRITE: u32 = 0x40000000;
pub const FILE_SHARE_READ: u32 = 1;
pub const FILE_SHARE_WRITE: u32 = 2;
pub const CREATE_ALWAYS: u32 = 2;
pub const OPEN_EXISTING: u32 = 3;
pub const FILE_ATTRIBUTE_NORMAL: u32 = 0x80;
pub const FILE_BEGIN: u32 = 0;
pub const FILE_CURRENT: u32 = 1;
pub const FILE_END: u32 = 2;
pub const INVALID_SET_FILE_POINTER: u32 = 0xFFFFFFFF;
pub const INVALID_FILE_SIZE: u32 = 0xFFFFFFFF;
pub extern fn CreateFileA(name: [*:0]const u8, access: u32, share: u32, security: ?*anyopaque, disposition: u32, flags: u32, template: HANDLE) callconv(.c) HANDLE;
pub extern fn ReadFile(file: HANDLE, buf: [*]u8, to_read: u32, read: *u32, ovl: ?*anyopaque) callconv(.c) BOOL;
pub extern fn WriteFile(file: HANDLE, buf: [*]const u8, to_write: u32, written: *u32, ovl: ?*anyopaque) callconv(.c) BOOL;
pub extern fn SetFilePointer(file: HANDLE, distance: i32, high: ?*i32, method: u32) callconv(.c) u32;
pub extern fn GetFileSize(file: HANDLE, high: ?*u32) callconv(.c) u32;
pub extern fn CloseHandle(h: HANDLE) callconv(.c) BOOL;
pub extern fn IsWindow(wnd: ?HWND) callconv(.c) BOOL;
pub extern fn IsWindowVisible(wnd: HWND) callconv(.c) BOOL;
pub extern fn GetWindowLongA(wnd: HWND, index: c_int) callconv(.c) LONG;
pub extern fn SetWindowLongA(wnd: HWND, index: c_int, value: LONG) callconv(.c) LONG;
pub extern fn GetWindowLongPtrA(wnd: HWND, index: c_int) callconv(.c) LONG_PTR;
pub extern fn SetWindowLongPtrA(wnd: HWND, index: c_int, value: LONG_PTR) callconv(.c) LONG_PTR;
/// Subclassing: keep what SetWindowLongPtrA(GWLP_WNDPROC) handed back and
/// call it for everything the new procedure does not want.
pub extern fn CallWindowProcA(proc: WNDPROC, wnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn TrackMouseEvent(track: *TRACKMOUSEEVENT) callconv(.c) BOOL;
pub extern fn GetKeyState(vk: c_int) callconv(.c) SHORT;
/// The window under a point of the screen: the frontmost top-level window
/// there, then its innermost visible child; null over no window.
pub extern fn WindowFromPoint(p: POINT) callconv(.c) ?HWND;
/// The caret of a window hidden until as many ShowCaret calls undo it.
pub extern fn HideCaret(wnd: ?HWND) callconv(.c) BOOL;
pub extern fn ShowCaret(wnd: ?HWND) callconv(.c) BOOL;
pub extern fn GetKeyboardState(state: *[256]BYTE) callconv(.c) BOOL;
pub extern fn SetKeyboardState(state: *[256]BYTE) callconv(.c) BOOL;
pub extern fn SetTimer(wnd: HWND, id: UINT_PTR, ms: UINT, proc: ?TIMERPROC) callconv(.c) UINT_PTR;
pub extern fn KillTimer(wnd: HWND, id: UINT_PTR) callconv(.c) BOOL;
/// The program itself, as a handle (null names it): what LoadCursorA and
/// the other loaders take to read the program's own resources.
pub extern fn GetModuleHandleA(name: ?LPCSTR) callconv(.c) HINSTANCE;
pub extern fn LoadCursorA(inst: HINSTANCE, name: LPCSTR) callconv(.c) HCURSOR;
/// An icon out of the script -- the name asks for an RT_GROUP_ICON, the
/// directory of the sizes it was drawn at, and the row nearest a caption's
/// icon is the one that comes back.
pub extern fn LoadIconA(inst: HINSTANCE, name: LPCSTR) callconv(.c) HICON;
pub extern fn SetCursor(cursor: HCURSOR) callconv(.c) HCURSOR;
pub extern fn CreateCursor(inst: HINSTANCE, xhot: c_int, yhot: c_int, width: c_int, height: c_int, and_plane: *const anyopaque, xor_plane: *const anyopaque) callconv(.c) HCURSOR;
pub extern fn DestroyCursor(cursor: HCURSOR) callconv(.c) BOOL;
pub const ICONINFO = extern struct {
    fIcon: BOOL,
    xHotspot: DWORD,
    yHotspot: DWORD,
    hbmMask: ?HBITMAP,
    hbmColor: ?HBITMAP,
};
/// The hot spot and two bitmaps of a cursor or an icon; the caller deletes
/// the bitmaps.
pub extern fn GetIconInfo(icon: HICON, info: *ICONINFO) callconv(.c) BOOL;
/// Any resource of the program's own, of a type it names (`"GRIDDATA"`) or
/// RT_RCDATA, read in place: LockResource gives the bytes, SizeofResource
/// how many.
pub extern fn FindResourceA(module: HMODULE, name: LPCSTR, kind: LPCSTR) callconv(.c) HRSRC;
pub extern fn FindResourceW(module: HMODULE, name: LPCWSTR_RESOURCE, kind: LPCWSTR_RESOURCE) callconv(.c) HRSRC;
pub extern fn LoadResource(module: HMODULE, res: HRSRC) callconv(.c) HGLOBAL;
pub extern fn LockResource(data: HGLOBAL) callconv(.c) ?*anyopaque;
pub extern fn SizeofResource(module: HMODULE, res: HRSRC) callconv(.c) DWORD;
pub extern fn FreeResource(data: HGLOBAL) callconv(.c) BOOL;
pub extern fn LoadImageA(inst: HINSTANCE, name: LPCSTR, kind: UINT, cx: c_int, cy: c_int, flags: UINT) callconv(.c) HANDLE;
/// The menu and the accelerator table a program keeps in its resources.
/// WordPad's frame is built from both, which is what put them here: the C
/// header has had them since the .res reader landed and the Zig module had
/// not, and a missing declaration here is a compile error in the application
/// rather than a wrong answer -- which is the right way round.
pub extern fn LoadMenuA(instance: HINSTANCE, name: LPCSTR) callconv(.c) HMENU;
pub extern fn LoadAcceleratorsA(instance: HINSTANCE, name: LPCSTR) callconv(.c) HACCEL;
/// The string `id` of the program's STRINGTABLE, cut to `max` - 1 bytes and
/// ended by a zero; its length, 0 when there is none.
pub extern fn LoadStringA(inst: HINSTANCE, id: UINT, buf: LPSTR, max: c_int) callconv(.c) c_int;
/// The string as stored, in UTF-16, ended by a zero; its length.
pub extern fn LoadStringW(inst: HINSTANCE, id: UINT, buf: [*]u16, max: c_int) callconv(.c) c_int;
/// A modeless dialog of the program's resources: the window.
pub extern fn CreateDialogParamA(inst: HINSTANCE, name: LPCSTR, owner: ?HWND, proc: DLGPROC, param: LPARAM) callconv(.c) ?HWND;
pub extern fn MessageBoxA(owner: ?HWND, text: LPCSTR, caption: LPCSTR, kind: UINT) callconv(.c) c_int;
pub extern fn MessageBeep(kind: UINT) callconv(.c) BOOL;

pub extern fn GetMessageA(msg: *MSG, wnd: ?HWND, min: UINT, max: UINT) callconv(.c) BOOL;
pub extern fn GetTickCount() callconv(.c) DWORD;
pub extern fn GetDoubleClickTime() callconv(.c) UINT;
pub extern fn PeekMessageA(msg: *MSG, wnd: ?HWND, min: UINT, max: UINT, remove: UINT) callconv(.c) BOOL;
pub const PM_NOREMOVE = 0x0000;
pub const PM_REMOVE = 0x0001;
pub const PM_NOYIELD = 0x0002;
pub extern fn TranslateMessage(msg: *const MSG) callconv(.c) BOOL;
pub extern fn DispatchMessageA(msg: *const MSG) callconv(.c) LRESULT;
pub extern fn PostQuitMessage(code: c_int) callconv(.c) void;
pub extern fn SendMessageA(wnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn PostMessageA(wnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) BOOL;
pub extern fn DefWindowProcA(wnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;

// ---- ADVAPI32: the registry ---------------------------------------------
// Where a program keeps its settings: values under a key of
// HKEY_CURRENT_USER. Off Windows, src/registry.c keeps them in a file in the
// REGEDIT4 format, under the user's config directory or WEEN32_REGISTRY.
pub const HKEY = *opaque {};
pub const LSTATUS = LONG;
pub const REGSAM = DWORD;
/// `((HKEY)(UINT_PTR)((LONG)0x80000001))`: the LONG sign-extends.
pub const HKEY_CURRENT_USER: HKEY = @ptrFromInt(@as(usize, @bitCast(@as(isize, @as(i32, @bitCast(@as(u32, 0x80000001)))))));
pub const ERROR_SUCCESS = 0;
pub const ERROR_FILE_NOT_FOUND = 2;
pub const REG_SZ = 1;
pub const REG_BINARY = 3;
pub const REG_DWORD = 4;
pub const REG_OPTION_NON_VOLATILE = 0x00000000;
pub const KEY_QUERY_VALUE = 0x0001;
pub const KEY_SET_VALUE = 0x0002;
pub const KEY_READ = 0x20019;
pub const KEY_WRITE = 0x20006;
pub const KEY_ALL_ACCESS = 0xF003F;
pub extern fn RegCreateKeyExA(key: HKEY, sub: LPCSTR, reserved: DWORD, class: ?[*:0]u8, options: DWORD, access: REGSAM, security: ?*anyopaque, out: *HKEY, disposition: ?*DWORD) callconv(.c) LSTATUS;
pub extern fn RegOpenKeyExA(key: HKEY, sub: LPCSTR, options: DWORD, access: REGSAM, out: *HKEY) callconv(.c) LSTATUS;
pub extern fn RegCloseKey(key: HKEY) callconv(.c) LSTATUS;
pub extern fn RegQueryValueExA(key: HKEY, name: ?LPCSTR, reserved: ?*DWORD, kind: ?*DWORD, data: ?[*]BYTE, size: ?*DWORD) callconv(.c) LSTATUS;
pub extern fn RegSetValueExA(key: HKEY, name: ?LPCSTR, reserved: DWORD, kind: DWORD, data: ?[*]const BYTE, size: DWORD) callconv(.c) LSTATUS;
pub extern fn RegDeleteValueA(key: HKEY, name: ?LPCSTR) callconv(.c) LSTATUS;

// ---- USER32: menus -------------------------------------------------------

pub extern fn CreateMenu() callconv(.c) HMENU;
pub extern fn CreatePopupMenu() callconv(.c) HMENU;
pub extern fn DestroyMenu(menu: HMENU) callconv(.c) BOOL;
pub extern fn AppendMenuA(menu: HMENU, flags: UINT, id: UINT_PTR, text: ?LPCSTR) callconv(.c) BOOL;
pub extern fn SetMenu(wnd: HWND, menu: HMENU) callconv(.c) BOOL;
pub extern fn GetMenu(wnd: HWND) callconv(.c) HMENU;
pub extern fn GetSubMenu(menu: HMENU, pos: c_int) callconv(.c) HMENU;
pub extern fn GetMenuItemCount(menu: HMENU) callconv(.c) c_int;
pub extern fn InsertMenuA(menu: HMENU, before: UINT, flags: UINT, id: usize, text: ?LPCSTR) callconv(.c) BOOL;
pub extern fn DeleteMenu(menu: HMENU, item: UINT, flags: UINT) callconv(.c) BOOL;
pub extern fn CheckMenuItem(menu: HMENU, id: UINT, check: UINT) callconv(.c) DWORD;
pub extern fn CheckMenuRadioItem(menu: HMENU, first: UINT, last: UINT, check: UINT, flags: UINT) callconv(.c) BOOL;
pub extern fn EnableMenuItem(menu: HMENU, id: UINT, enable: UINT) callconv(.c) BOOL;
pub extern fn ModifyMenuA(menu: HMENU, item: UINT, flags: UINT, id: UINT_PTR, text: ?LPCSTR) callconv(.c) BOOL;
pub extern fn TrackPopupMenu(menu: HMENU, flags: UINT, x: c_int, y: c_int, reserved: c_int, owner: HWND, rect: ?*const RECT) callconv(.c) BOOL;

// ---- USER32: accelerators, clipboard, dialogs ----------------------------

pub extern fn CreateAcceleratorTableA(accels: [*]const ACCEL, count: c_int) callconv(.c) HACCEL;
pub extern fn DestroyAcceleratorTable(table: HACCEL) callconv(.c) BOOL;
pub extern fn TranslateAcceleratorA(wnd: HWND, table: HACCEL, msg: *MSG) callconv(.c) c_int;

pub extern fn OpenClipboard(owner: ?HWND) callconv(.c) BOOL;
pub extern fn CloseClipboard() callconv(.c) BOOL;
pub extern fn EmptyClipboard() callconv(.c) BOOL;
pub extern fn SetClipboardData(format: UINT, data: HANDLE) callconv(.c) HANDLE;
pub extern fn GetClipboardData(format: UINT) callconv(.c) HANDLE;
pub extern fn IsClipboardFormatAvailable(format: UINT) callconv(.c) BOOL;
pub extern fn GlobalAlloc(flags: UINT, bytes: usize) callconv(.c) HGLOBAL;
pub extern fn GlobalLock(mem: HGLOBAL) callconv(.c) ?*anyopaque;
pub extern fn GlobalUnlock(mem: HGLOBAL) callconv(.c) BOOL;
pub extern fn GlobalFree(mem: HGLOBAL) callconv(.c) HGLOBAL;
pub extern fn GlobalSize(mem: HGLOBAL) callconv(.c) usize;

pub extern fn GetDialogBaseUnits() callconv(.c) LONG;
pub extern fn MapDialogRect(dlg: ?HWND, rect: *RECT) callconv(.c) BOOL;
pub extern fn MulDiv(number: c_int, numerator: c_int, denominator: c_int) callconv(.c) c_int;
pub extern fn IsDialogMessageA(dlg: HWND, msg: *MSG) callconv(.c) BOOL;
pub extern fn DefDlgProcA(dlg: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn EndDialog(dlg: HWND, result: INT_PTR) callconv(.c) BOOL;
pub extern fn CreateDialogIndirectParamA(inst: HINSTANCE, tmpl: *const DLGTEMPLATE, parent: ?HWND, proc: DLGPROC, param: LPARAM) callconv(.c) ?HWND;
pub extern fn DialogBoxIndirectParamA(inst: HINSTANCE, tmpl: *const DLGTEMPLATE, owner: ?HWND, proc: DLGPROC, param: LPARAM) callconv(.c) INT_PTR;
/// The same, from a DIALOG in the script rather than a template in memory --
/// which is how a program that has a resource script writes it.
pub extern fn DialogBoxParamA(inst: HINSTANCE, name: LPCSTR, owner: ?HWND, proc: DLGPROC, param: LPARAM) callconv(.c) INT_PTR;

// ---- USER32: a window's own scroll bars ---------------------------------

pub extern fn SetScrollInfo(wnd: HWND, bar: c_int, info: *const SCROLLINFO, redraw: BOOL) callconv(.c) c_int;
pub extern fn GetScrollInfo(wnd: HWND, bar: c_int, info: *SCROLLINFO) callconv(.c) BOOL;
pub extern fn SetScrollPos(wnd: HWND, bar: c_int, pos: c_int, redraw: BOOL) callconv(.c) c_int;
pub extern fn GetScrollPos(wnd: HWND, bar: c_int) callconv(.c) c_int;
pub extern fn SetScrollRange(wnd: HWND, bar: c_int, min: c_int, max: c_int, redraw: BOOL) callconv(.c) BOOL;
pub extern fn GetScrollRange(wnd: HWND, bar: c_int, min: *c_int, max: *c_int) callconv(.c) BOOL;
pub extern fn ShowScrollBar(wnd: HWND, bar: c_int, show: BOOL) callconv(.c) BOOL;
pub extern fn EnableScrollBar(wnd: HWND, bar: UINT, flags: UINT) callconv(.c) BOOL;

// ---- COMDLG32 ------------------------------------------------------------

/// What Find and Replace are asked for and what they answer with.
///
/// **Both boxes are modeless**, which is what makes this struct different from
/// every other one here: the call puts a window up and returns straight away,
/// and the program hears about each press through a message rather than from
/// the call. So **this struct has to outlive the call** -- the box keeps the
/// pointer and hands it back with every message -- which means a local is
/// wrong and a `var` at file scope is right.
///
/// `lpstrFindWhat` and `lpstrReplaceWith` are the program's own buffers and
/// the box types into them, so they are `LPSTR` rather than `LPCSTR` and
/// `wFindWhatLen` says how big they are.
pub const FINDREPLACEA = extern struct {
    lStructSize: DWORD = @sizeOf(FINDREPLACEA),
    hwndOwner: ?HWND = null,
    hInstance: HINSTANCE = null,
    Flags: DWORD = 0,
    lpstrFindWhat: ?LPSTR = null,
    lpstrReplaceWith: ?LPSTR = null,
    wFindWhatLen: WORD = 0,
    wReplaceWithLen: WORD = 0,
    lCustData: LPARAM = 0,
    lpfnHook: ?*const fn (HWND, UINT, WPARAM, LPARAM) callconv(.c) INT_PTR = null,
    lpTemplateName: ?LPCSTR = null,
};

/// The name to hand `RegisterWindowMessageA` to get the message both boxes
/// send. **Not checked by any gate** -- `tools/zigbind/genconsts.py` derives
/// numbers from the header and this is a string -- so it is written out
/// exactly as `include/ween32.h` has it and must stay that way.
pub const FINDMSGSTRING = "commdlg_FindReplace";

/// Put the Find box up. Modeless: this answers with the window at once, and
/// every press arrives afterwards as `RegisterWindowMessageA(FINDMSGSTRING)`
/// with the FINDREPLACEA in `lParam`. **Neither box searches** -- the
/// searching is the program's, which is why a text editor and a hex editor
/// can wear the same dialog.
pub extern fn FindTextA(fr: *FINDREPLACEA) callconv(.c) ?HWND;
/// The same, with the two extra fields and the three extra buttons.
pub extern fn ReplaceTextA(fr: *FINDREPLACEA) callconv(.c) ?HWND;

pub const OPENFILENAMEA = extern struct {
    lStructSize: DWORD = @sizeOf(OPENFILENAMEA),
    hwndOwner: ?HWND = null,
    hInstance: HINSTANCE = null,
    lpstrFilter: ?LPCSTR = null,
    lpstrCustomFilter: ?LPSTR = null,
    nMaxCustFilter: DWORD = 0,
    nFilterIndex: DWORD = 1,
    lpstrFile: LPSTR,
    nMaxFile: DWORD,
    lpstrFileTitle: ?LPSTR = null,
    nMaxFileTitle: DWORD = 0,
    lpstrInitialDir: ?LPCSTR = null,
    lpstrTitle: ?LPCSTR = null,
    Flags: DWORD = 0,
    nFileOffset: WORD = 0,
    nFileExtension: WORD = 0,
    lpstrDefExt: ?LPCSTR = null,
    lCustData: LPARAM = 0,
    /// Offered every message before the dialog sees it, when the flags say
    /// CC_ENABLEHOOK: what an application gives the system's colour box a
    /// title of its own with.
    lpfnHook: ?*const fn (HWND, UINT, WPARAM, LPARAM) callconv(.c) INT_PTR = null,
    lpTemplateName: ?LPCSTR = null,
    /// win32's three, which nothing here reads. They are declared because the
    /// struct an application fills in has to be the struct it is filling --
    /// the C header grew them for the same reason.
    pvReserved: ?*anyopaque = null,
    dwReserved: DWORD = 0,
    FlagsEx: DWORD = 0,
};

pub const CHOOSECOLORA = extern struct {
    lStructSize: DWORD = @sizeOf(CHOOSECOLORA),
    hwndOwner: ?HWND = null,
    hInstance: ?HWND = null,
    rgbResult: COLORREF = 0,
    lpCustColors: [*]COLORREF,
    Flags: DWORD = 0,
    lCustData: LPARAM = 0,
    /// Offered every message before the dialog sees it, when the flags say
    /// CC_ENABLEHOOK: what an application gives the system's colour box a
    /// title of its own with.
    lpfnHook: ?*const fn (HWND, UINT, WPARAM, LPARAM) callconv(.c) INT_PTR = null,
    lpTemplateName: ?LPCSTR = null,
};

pub extern fn GetOpenFileNameA(ofn: *OPENFILENAMEA) callconv(.c) BOOL;
pub extern fn GetSaveFileNameA(ofn: *OPENFILENAMEA) callconv(.c) BOOL;

/// The file boxes for a Unicode program: paths in UTF-16 (through UTF-8 on
/// disk), the title and the filter shown in the ANSI code page.
pub const OPENFILENAMEW = extern struct {
    lStructSize: DWORD = @sizeOf(OPENFILENAMEW),
    hwndOwner: ?HWND = null,
    hInstance: HINSTANCE = null,
    lpstrFilter: ?[*:0]const u16 = null,
    lpstrCustomFilter: ?[*]u16 = null,
    nMaxCustFilter: DWORD = 0,
    nFilterIndex: DWORD = 1,
    lpstrFile: [*]u16,
    nMaxFile: DWORD,
    lpstrFileTitle: ?[*]u16 = null,
    nMaxFileTitle: DWORD = 0,
    lpstrInitialDir: ?[*:0]const u16 = null,
    lpstrTitle: ?[*:0]const u16 = null,
    Flags: DWORD = 0,
    nFileOffset: WORD = 0,
    nFileExtension: WORD = 0,
    lpstrDefExt: ?[*:0]const u16 = null,
    lCustData: LPARAM = 0,
    lpfnHook: ?*const fn (HWND, UINT, WPARAM, LPARAM) callconv(.c) INT_PTR = null,
    lpTemplateName: ?[*:0]const u16 = null,
    pvReserved: ?*anyopaque = null,
    dwReserved: DWORD = 0,
    FlagsEx: DWORD = 0,
};

pub extern fn GetOpenFileNameW(ofn: *OPENFILENAMEW) callconv(.c) BOOL;
pub extern fn GetSaveFileNameW(ofn: *OPENFILENAMEW) callconv(.c) BOOL;
pub extern fn ChooseColorA(cc: *CHOOSECOLORA) callconv(.c) BOOL;

// ---- COMCTL32 ------------------------------------------------------------

pub extern fn InitCommonControlsEx(icc: *const INITCOMMONCONTROLSEX) callconv(.c) BOOL;
pub extern fn InitCommonControls() callconv(.c) void;
/// A BITMAP a program keeps in its script: a strip of toolbar art is the
/// usual reason to want one.
/// Returns null when the script has not got it, which HBITMAP -- an
/// unadorned `*opaque{}` here -- cannot say on its own.
pub extern fn LoadBitmapA(inst: HINSTANCE, name: LPCSTR) callconv(.c) ?HBITMAP;
pub extern fn ImageList_Create(cx: c_int, cy: c_int, flags: UINT, initial: c_int, grow: c_int) callconv(.c) HIMAGELIST;
pub extern fn ImageList_Destroy(il: HIMAGELIST) callconv(.c) BOOL;
pub extern fn ImageList_Add(il: HIMAGELIST, image: HBITMAP, mask: ?HBITMAP) callconv(.c) c_int;
pub extern fn ImageList_AddMasked(il: HIMAGELIST, image: HBITMAP, transparent: COLORREF) callconv(.c) c_int;
pub extern fn ImageList_Draw(il: HIMAGELIST, index: c_int, dc: HDC, x: c_int, y: c_int, style: UINT) callconv(.c) BOOL;

/// Put a property sheet up and do not return until it is answered: greater
/// than zero if OK or Apply was pressed, zero if it was cancelled, -1 if it
/// could not be made.
pub extern fn PropertySheetA(header: *const PROPSHEETHEADERA) callconv(.c) INT_PTR;

// ---- GDI: contexts, objects and text ------------------------------------

pub extern fn BeginPaint(wnd: HWND, ps: *PAINTSTRUCT) callconv(.c) ?HDC;
pub extern fn EndPaint(wnd: HWND, ps: *const PAINTSTRUCT) callconv(.c) BOOL;
pub extern fn GetDC(wnd: ?HWND) callconv(.c) ?HDC;
pub extern fn GetWindowDC(wnd: ?HWND) callconv(.c) ?HDC;
pub extern fn ReleaseDC(wnd: ?HWND, dc: HDC) callconv(.c) c_int;

/// What the device is, in the units that matter for scaling. `LOGPIXELSX`
/// answers the dots per inch, which is the only honest source for an inch:
/// a program that writes 96 for one has written down the dpi it was measured
/// at and called it a constant of the world.
pub extern fn GetDeviceCaps(dc: ?HDC, index: c_int) callconv(.c) c_int;
pub extern fn FillRect(dc: HDC, rect: *const RECT, brush: HBRUSH) callconv(.c) BOOL;
pub extern fn FrameRect(dc: HDC, rect: *const RECT, brush: HBRUSH) callconv(.c) c_int;
pub extern fn DrawEdge(dc: HDC, rect: *RECT, edge: UINT, flags: UINT) callconv(.c) BOOL;
pub extern fn DrawFrameControl(dc: HDC, rect: *RECT, kind: UINT, state: UINT) callconv(.c) BOOL;
pub extern fn TextOutA(dc: HDC, x: c_int, y: c_int, text: [*]const u8, len: c_int) callconv(.c) BOOL;
pub extern fn DrawTextA(dc: HDC, text: [*]const u8, len: c_int, rect: *RECT, format: UINT) callconv(.c) c_int;
pub extern fn GetTextExtentPoint32A(dc: HDC, text: [*]const u8, len: c_int, size: *SIZE) callconv(.c) BOOL;
/// The same in UTF-16, which is what they do; the A forms read their bytes in
/// code page 1252.
pub extern fn TextOutW(dc: HDC, x: c_int, y: c_int, text: [*]const u16, len: c_int) callconv(.c) BOOL;
pub extern fn DrawTextW(dc: HDC, text: [*]const u16, len: c_int, rect: *RECT, format: UINT) callconv(.c) c_int;
pub extern fn GetTextExtentPoint32W(dc: HDC, text: [*]const u16, len: c_int, size: *SIZE) callconv(.c) BOOL;
pub const ETO_OPAQUE: UINT = 0x0002;
pub const ETO_CLIPPED: UINT = 0x0004;
/// Text with a rectangle: filled with the background colour first
/// (ETO_OPAQUE), the text cut to it (ETO_CLIPPED); `dx`, when given, the
/// distance from each character to the next.
pub extern fn ExtTextOutA(dc: HDC, x: c_int, y: c_int, options: UINT, rect: ?*const RECT, text: ?[*]const u8, len: UINT, dx: ?[*]const c_int) callconv(.c) BOOL;
pub extern fn ExtTextOutW(dc: HDC, x: c_int, y: c_int, options: UINT, rect: ?*const RECT, text: ?[*]const u16, len: UINT, dx: ?[*]const c_int) callconv(.c) BOOL;
pub extern fn SetTextColor(dc: HDC, color: COLORREF) callconv(.c) COLORREF;
pub extern fn SetBkMode(dc: HDC, mode: c_int) callconv(.c) c_int;
pub extern fn SetBkColor(dc: HDC, color: COLORREF) callconv(.c) COLORREF;
pub extern fn GetBkColor(dc: HDC) callconv(.c) COLORREF;
pub extern fn GetSysColor(index: c_int) callconv(.c) DWORD;
pub extern fn GetSysColorBrush(index: c_int) callconv(.c) ?HBRUSH;
pub extern fn CreateSolidBrush(color: COLORREF) callconv(.c) ?HBRUSH;
pub extern fn CreatePatternBrush(bmp: HBITMAP) callconv(.c) ?HBRUSH;
pub extern fn SetBrushOrgEx(dc: HDC, x: c_int, y: c_int, prev: ?*POINT) callconv(.c) BOOL;
pub extern fn CreateFontA(height: c_int, width: c_int, escapement: c_int, orientation: c_int, weight: c_int, italic: DWORD, underline: DWORD, strike_out: DWORD, charset: DWORD, out_precision: DWORD, clip_precision: DWORD, quality: DWORD, pitch_and_family: DWORD, face_name: LPCSTR) callconv(.c) ?HFONT;
pub extern fn DeleteObject(obj: HGDIOBJ) callconv(.c) BOOL;
pub extern fn GetStockObject(what: c_int) callconv(.c) ?HGDIOBJ;
pub extern fn SelectObject(dc: HDC, obj: HGDIOBJ) callconv(.c) ?HGDIOBJ;
pub extern fn CreateBitmap(w: c_int, h: c_int, planes: UINT, bpp: UINT, bits: ?*const anyopaque) callconv(.c) ?HBITMAP;
pub extern fn CreateIcon(inst: HINSTANCE, w_: c_int, h_: c_int, planes: BYTE, bpp: BYTE, and_bits: [*]const BYTE, xor_bits: [*]const BYTE) callconv(.c) HICON;
pub extern fn DestroyIcon(icon: HICON) callconv(.c) void;
pub extern fn DrawIconEx(dc: HDC, x: c_int, y: c_int, icon: HICON, cx: c_int, cy: c_int, frame: UINT, flicker: ?HBRUSH, flags: UINT) callconv(.c) BOOL;

// ---- GDI: the drawing half ----------------------------------------------

pub extern fn CreateCompatibleDC(dc: ?HDC) callconv(.c) ?HDC;
pub extern fn DeleteDC(dc: HDC) callconv(.c) BOOL;
pub extern fn CreateCompatibleBitmap(dc: HDC, w: c_int, h: c_int) callconv(.c) ?HBITMAP;
pub extern fn GetObjectA(obj: HGDIOBJ, size: c_int, out: ?*anyopaque) callconv(.c) c_int;
pub extern fn CreatePen(style: c_int, width: c_int, color: COLORREF) callconv(.c) ?HPEN;
pub extern fn SetROP2(dc: HDC, mode: c_int) callconv(.c) c_int;
pub extern fn GetROP2(dc: HDC) callconv(.c) c_int;
pub extern fn SetStretchBltMode(dc: HDC, mode: c_int) callconv(.c) c_int;
pub extern fn SetViewportOrgEx(dc: HDC, x: c_int, y: c_int, prev: ?*POINT) callconv(.c) BOOL;
pub extern fn GetViewportOrgEx(dc: HDC, pt: *POINT) callconv(.c) BOOL;
pub extern fn MoveToEx(dc: HDC, x: c_int, y: c_int, prev: ?*POINT) callconv(.c) BOOL;
pub extern fn LineTo(dc: HDC, x: c_int, y: c_int) callconv(.c) BOOL;
pub extern fn Polyline(dc: HDC, pts: [*]const POINT, count: c_int) callconv(.c) BOOL;
pub extern fn PolyBezier(dc: HDC, pts: [*]const POINT, count: DWORD) callconv(.c) BOOL;
pub extern fn Polygon(dc: HDC, pts: [*]const POINT, count: c_int) callconv(.c) BOOL;
pub extern fn Rectangle(dc: HDC, left: c_int, top: c_int, right: c_int, bottom: c_int) callconv(.c) BOOL;
pub extern fn Ellipse(dc: HDC, left: c_int, top: c_int, right: c_int, bottom: c_int) callconv(.c) BOOL;
pub extern fn RoundRect(dc: HDC, left: c_int, top: c_int, right: c_int, bottom: c_int, ew: c_int, eh: c_int) callconv(.c) BOOL;
pub extern fn SetPixel(dc: HDC, x: c_int, y: c_int, color: COLORREF) callconv(.c) COLORREF;
pub extern fn GetPixel(dc: HDC, x: c_int, y: c_int) callconv(.c) COLORREF;
pub extern fn ExtFloodFill(dc: HDC, x: c_int, y: c_int, color: COLORREF, kind: UINT) callconv(.c) BOOL;
pub extern fn BitBlt(dst: HDC, x: c_int, y: c_int, w: c_int, h: c_int, src: ?HDC, sx: c_int, sy: c_int, rop: DWORD) callconv(.c) BOOL;
pub extern fn StretchBlt(dst: HDC, x: c_int, y: c_int, w: c_int, h: c_int, src: ?HDC, sx: c_int, sy: c_int, sw: c_int, sh: c_int, rop: DWORD) callconv(.c) BOOL;
pub extern fn PatBlt(dc: HDC, x: c_int, y: c_int, w: c_int, h: c_int, rop: DWORD) callconv(.c) BOOL;
pub extern fn InvertRect(dc: HDC, rect: *const RECT) callconv(.c) BOOL;
pub extern fn DrawFocusRect(dc: HDC, rect: *const RECT) callconv(.c) BOOL;
pub extern fn IntersectClipRect(dc: HDC, left: i32, top: i32, right: i32, bottom: i32) callconv(.c) i32;
pub extern fn SelectClipRgn(dc: HDC, region: ?HGDIOBJ) callconv(.c) i32;
pub extern fn GetDIBits(dc: ?HDC, bmp: HBITMAP, start: UINT, lines: UINT, bits: ?*anyopaque, info: *BITMAPINFO, usage: UINT) callconv(.c) c_int;
pub extern fn SetDIBits(dc: ?HDC, bmp: HBITMAP, start: UINT, lines: UINT, bits: *const anyopaque, info: *const BITMAPINFO, usage: UINT) callconv(.c) c_int;

// ---- the W forms ---------------------------------------------------------
// A window whose procedure came in by a W call (RegisterClassW,
// SetWindowLongPtrW) keeps its text in UTF-16 and is handed the W form of
// every message that carries text; ween32 converts a message sent in one
// form to a window of the other, as Windows does (include/ween32.h,
// "Unicode windows").

pub const LPWSTR = [*:0]u16;

pub const WNDCLASSW = extern struct {
    style: UINT = 0,
    lpfnWndProc: WNDPROC,
    cbClsExtra: c_int = 0,
    cbWndExtra: c_int = 0,
    hInstance: HINSTANCE = null,
    hIcon: HICON = null,
    hCursor: HCURSOR = null,
    hbrBackground: ?HBRUSH = null,
    lpszMenuName: ?LPCWSTR_RESOURCE = null,
    lpszClassName: LPCWSTR,
};

pub const CREATESTRUCTW = extern struct {
    lpCreateParams: ?*anyopaque,
    hInstance: HINSTANCE,
    hMenu: HMENU,
    hwndParent: ?HWND,
    cy: c_int,
    cx: c_int,
    y: c_int,
    x: c_int,
    style: LONG,
    lpszName: ?LPCWSTR,
    lpszClass: ?LPCWSTR_RESOURCE,
    dwExStyle: DWORD,
};

pub extern fn RegisterClassW(wc: *const WNDCLASSW) callconv(.c) ATOM;
pub extern fn RegisterWindowMessageW(name: LPCWSTR) callconv(.c) UINT;
pub extern fn CreateWindowExW(ex_style: DWORD, class_name: LPCWSTR_RESOURCE, window_name: ?LPCWSTR, style: DWORD, x: c_int, y: c_int, w: c_int, h: c_int, parent: ?HWND, menu: HMENU, inst: HINSTANCE, param: ?*anyopaque) callconv(.c) ?HWND;
pub extern fn IsWindowUnicode(wnd: HWND) callconv(.c) BOOL;
pub extern fn SetWindowTextW(wnd: HWND, text: LPCWSTR) callconv(.c) BOOL;
pub extern fn GetWindowTextW(wnd: HWND, out: LPWSTR, max: c_int) callconv(.c) c_int;
pub extern fn GetWindowTextLengthW(wnd: HWND) callconv(.c) c_int;
pub extern fn GetClassNameW(wnd: HWND, out: LPWSTR, max: c_int) callconv(.c) c_int;
pub extern fn GetDlgItemTextW(dlg: HWND, id: c_int, out: LPWSTR, max: c_int) callconv(.c) UINT;
pub extern fn SetDlgItemTextW(dlg: HWND, id: c_int, text: LPCWSTR) callconv(.c) BOOL;
pub extern fn GetWindowLongW(wnd: HWND, index: c_int) callconv(.c) LONG;
pub extern fn SetWindowLongW(wnd: HWND, index: c_int, value: LONG) callconv(.c) LONG;
pub extern fn GetWindowLongPtrW(wnd: HWND, index: c_int) callconv(.c) LONG_PTR;
pub extern fn SetWindowLongPtrW(wnd: HWND, index: c_int, value: LONG_PTR) callconv(.c) LONG_PTR;
pub extern fn CallWindowProcW(proc: WNDPROC, wnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn DefWindowProcW(wnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;

// The windows of documents (MDI): a frame holds a window of class
// "MDICLIENT" whose children are the documents.
pub const CLIENTCREATESTRUCT = extern struct {
    hWindowMenu: HANDLE,
    idFirstChild: UINT,
};
pub const MDICREATESTRUCTA = extern struct {
    szClass: ?[*:0]const u8,
    szTitle: ?[*:0]const u8,
    hOwner: HANDLE,
    x: c_int,
    y: c_int,
    cx: c_int,
    cy: c_int,
    style: DWORD,
    lParam: LPARAM,
};
pub extern fn DefMDIChildProcA(wnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn DefMDIChildProcW(wnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn DefFrameProcA(wnd: HWND, client: ?HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn DefFrameProcW(wnd: HWND, client: ?HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn TranslateMDISysAccel(client: ?HWND, msg: *MSG) callconv(.c) BOOL;
pub extern fn CreateMDIWindowA(class_name: ?[*:0]const u8, title: ?[*:0]const u8, style: DWORD, x: c_int, y: c_int, w: c_int, h: c_int, client: ?HWND, inst: ?HINSTANCE, param: LPARAM) callconv(.c) ?HWND;
pub extern fn CreateMDIWindowW(class_name: ?[*:0]const u16, title: ?[*:0]const u16, style: DWORD, x: c_int, y: c_int, w: c_int, h: c_int, client: ?HWND, inst: ?HINSTANCE, param: LPARAM) callconv(.c) ?HWND;
pub extern fn SendMessageW(wnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn SendDlgItemMessageW(dlg: HWND, id: c_int, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn PostMessageW(wnd: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) BOOL;
pub extern fn GetMessageW(msg: *MSG, wnd: ?HWND, min: UINT, max: UINT) callconv(.c) BOOL;
pub extern fn PeekMessageW(msg: *MSG, wnd: ?HWND, min: UINT, max: UINT, remove: UINT) callconv(.c) BOOL;
pub extern fn DispatchMessageW(msg: *const MSG) callconv(.c) LRESULT;
pub extern fn IsDialogMessageW(dlg: HWND, msg: *MSG) callconv(.c) BOOL;
pub extern fn TranslateAcceleratorW(wnd: HWND, table: HACCEL, msg: *MSG) callconv(.c) c_int;
pub extern fn DefDlgProcW(dlg: HWND, msg: UINT, wp: WPARAM, lp: LPARAM) callconv(.c) LRESULT;
pub extern fn CreateDialogParamW(inst: HINSTANCE, name: LPCWSTR_RESOURCE, owner: ?HWND, proc: DLGPROC, param: LPARAM) callconv(.c) ?HWND;
pub extern fn DialogBoxParamW(inst: HINSTANCE, name: LPCWSTR_RESOURCE, owner: ?HWND, proc: DLGPROC, param: LPARAM) callconv(.c) INT_PTR;
pub extern fn CreateDialogIndirectParamW(inst: HINSTANCE, tmpl: *const DLGTEMPLATE, parent: ?HWND, proc: DLGPROC, param: LPARAM) callconv(.c) ?HWND;
pub extern fn DialogBoxIndirectParamW(inst: HINSTANCE, tmpl: *const DLGTEMPLATE, owner: ?HWND, proc: DLGPROC, param: LPARAM) callconv(.c) INT_PTR;
pub extern fn MessageBoxW(owner: ?HWND, text: LPCWSTR, caption: ?LPCWSTR, kind: UINT) callconv(.c) c_int;
pub extern fn AppendMenuW(menu: HMENU, flags: UINT, id: UINT_PTR, text: ?LPCWSTR) callconv(.c) BOOL;
pub extern fn InsertMenuW(menu: HMENU, before: UINT, flags: UINT, id: usize, text: ?LPCWSTR) callconv(.c) BOOL;
pub extern fn ModifyMenuW(menu: HMENU, item: UINT, flags: UINT, id: UINT_PTR, text: ?LPCWSTR) callconv(.c) BOOL;
pub extern fn GetMenuStringW(menu: HMENU, item: UINT, out: ?LPWSTR, max: c_int, flags: UINT) callconv(.c) c_int;
pub extern fn LoadCursorW(inst: HINSTANCE, name: LPCWSTR_RESOURCE) callconv(.c) HCURSOR;
pub extern fn LoadIconW(inst: HINSTANCE, name: LPCWSTR_RESOURCE) callconv(.c) HICON;
pub extern fn LoadBitmapW(inst: HINSTANCE, name: LPCWSTR_RESOURCE) callconv(.c) ?HBITMAP;
pub extern fn LoadMenuW(instance: HINSTANCE, name: LPCWSTR_RESOURCE) callconv(.c) HMENU;
pub extern fn LoadAcceleratorsW(instance: HINSTANCE, name: LPCWSTR_RESOURCE) callconv(.c) HACCEL;
pub extern fn LoadImageW(inst: HINSTANCE, name: LPCWSTR_RESOURCE, kind: UINT, cx: c_int, cy: c_int, flags: UINT) callconv(.c) HANDLE;
pub extern fn GetModuleHandleW(name: ?LPCWSTR) callconv(.c) HINSTANCE;
pub extern fn GetCommandLineW() callconv(.c) LPWSTR;
pub extern fn GetUserNameW(buffer: ?LPWSTR, size: *DWORD) callconv(.c) BOOL;
pub extern fn RegCreateKeyExW(key: HKEY, sub: LPCWSTR, reserved: DWORD, class: ?LPWSTR, options: DWORD, access: REGSAM, security: ?*anyopaque, out: *HKEY, disposition: ?*DWORD) callconv(.c) LSTATUS;
pub extern fn RegOpenKeyExW(key: HKEY, sub: LPCWSTR, options: DWORD, access: REGSAM, out: *HKEY) callconv(.c) LSTATUS;
pub extern fn RegQueryValueExW(key: HKEY, name: ?LPCWSTR, reserved: ?*DWORD, kind: ?*DWORD, data: ?[*]BYTE, size: ?*DWORD) callconv(.c) LSTATUS;
pub extern fn RegSetValueExW(key: HKEY, name: ?LPCWSTR, reserved: DWORD, kind: DWORD, data: ?[*]const BYTE, size: DWORD) callconv(.c) LSTATUS;
pub extern fn RegDeleteValueW(key: HKEY, name: ?LPCWSTR) callconv(.c) LSTATUS;

pub const LOGFONTW = extern struct {
    lfHeight: LONG = 0,
    lfWidth: LONG = 0,
    lfEscapement: LONG = 0,
    lfOrientation: LONG = 0,
    lfWeight: LONG = 0,
    lfItalic: BYTE = 0,
    lfUnderline: BYTE = 0,
    lfStrikeOut: BYTE = 0,
    lfCharSet: BYTE = 0,
    lfOutPrecision: BYTE = 0,
    lfClipPrecision: BYTE = 0,
    lfQuality: BYTE = 0,
    lfPitchAndFamily: BYTE = 0,
    lfFaceName: [LF_FACESIZE]u16 = std.mem.zeroes([LF_FACESIZE]u16),
};

pub const TEXTMETRICW = extern struct {
    tmHeight: LONG = 0,
    tmAscent: LONG = 0,
    tmDescent: LONG = 0,
    tmInternalLeading: LONG = 0,
    tmExternalLeading: LONG = 0,
    tmAveCharWidth: LONG = 0,
    tmMaxCharWidth: LONG = 0,
    tmWeight: LONG = 0,
    tmOverhang: LONG = 0,
    tmDigitizedAspectX: LONG = 0,
    tmDigitizedAspectY: LONG = 0,
    tmFirstChar: u16 = 0,
    tmLastChar: u16 = 0,
    tmDefaultChar: u16 = 0,
    tmBreakChar: u16 = 0,
    tmItalic: BYTE = 0,
    tmUnderlined: BYTE = 0,
    tmStruckOut: BYTE = 0,
    tmPitchAndFamily: BYTE = 0,
    tmCharSet: BYTE = 0,
};

pub extern fn CreateFontW(height: c_int, width: c_int, escapement: c_int, orientation: c_int, weight: c_int, italic: DWORD, underline: DWORD, strike_out: DWORD, charset: DWORD, out_precision: DWORD, clip_precision: DWORD, quality: DWORD, pitch_and_family: DWORD, face_name: ?LPCWSTR) callconv(.c) ?HFONT;
pub extern fn CreateFontIndirectW(lf: *const LOGFONTW) callconv(.c) ?HFONT;
pub extern fn GetTextMetricsW(dc: HDC, tm: *TEXTMETRICW) callconv(.c) BOOL;
pub extern fn GetObjectW(obj: HGDIOBJ, size: c_int, out: ?*anyopaque) callconv(.c) c_int;

pub const LVITEMW = extern struct {
    mask: UINT = 0,
    iItem: c_int = 0,
    iSubItem: c_int = 0,
    state: UINT = 0,
    stateMask: UINT = 0,
    pszText: ?[*:0]u16 = null,
    cchTextMax: c_int = 0,
    iImage: c_int = 0,
    lParam: LPARAM = 0,
    iIndent: c_int = 0,
    iGroupId: c_int = 0,
    cColumns: UINT = 0,
    puColumns: ?*UINT = null,
};

pub const LVCOLUMNW = extern struct {
    mask: UINT = 0,
    fmt: c_int = 0,
    cx: c_int = 0,
    pszText: ?[*:0]u16 = null,
    cchTextMax: c_int = 0,
    iSubItem: c_int = 0,
    iImage: c_int = 0,
    iOrder: c_int = 0,
};

pub const NMLVDISPINFOW = extern struct {
    hdr: NMHDR,
    item: LVITEMW,
};

// ---- constants (generated: see the note at the top) ----------------------
// >>> genconsts
// Generated by tools/zigbind/genconsts.py from include/ween32.h.
// Every value comes from the C header, which `make win32` checks
// against the real Windows SDK -- so these agree with Windows too.

pub const WM_NULL = 0x0000;
pub const WM_CREATE = 0x0001;
pub const WM_DESTROY = 0x0002;
pub const WM_MOVE = 0x0003;
pub const WM_GETMINMAXINFO = 0x0024;
pub const WM_SIZE = 0x0005;
pub const SIZE_RESTORED = 0;
pub const SIZE_MINIMIZED = 1;
pub const SIZE_MAXIMIZED = 2;
pub const WM_SETFOCUS = 0x0007;
pub const WM_CHILDACTIVATE = 0x0022;
pub const WM_NCACTIVATE = 0x0086;
pub const WM_MDICREATE = 0x0220;
pub const WM_MDIDESTROY = 0x0221;
pub const WM_MDIACTIVATE = 0x0222;
pub const WM_MDIRESTORE = 0x0223;
pub const WM_MDINEXT = 0x0224;
pub const WM_MDIMAXIMIZE = 0x0225;
pub const WM_MDIICONARRANGE = 0x0228;
pub const WM_MDIGETACTIVE = 0x0229;
pub const WM_KILLFOCUS = 0x0008;
pub const WM_SETTEXT = 0x000C;
pub const WM_GETTEXT = 0x000D;
pub const WM_PAINT = 0x000F;
pub const WM_CLOSE = 0x0010;
pub const WM_QUIT = 0x0012;
pub const WM_ENABLE = 0x000A;
pub const WM_SETFONT = 0x0030;
pub const WM_GETFONT = 0x0031;
pub const WM_SETICON = 0x0080;
pub const WM_GETICON = 0x007F;
pub const ICON_SMALL = 0;
pub const ICON_BIG = 1;
pub const WM_NCHITTEST = 0x0084;
pub const WM_NCPAINT = 0x0085;
pub const WM_NCMOUSEMOVE = 0x00A0;
pub const WM_NCLBUTTONDOWN = 0x00A1;
pub const WM_NCLBUTTONUP = 0x00A2;
pub const WM_DRAWITEM = 0x002B;
pub const WM_INITDIALOG = 0x0110;
pub const WM_USER = 0x0400;
pub const DM_GETDEFID = (WM_USER + 0);
pub const DS_ABSALIGN = 0x0001;
pub const DM_SETDEFID = (WM_USER + 1);
pub const DC_HASDEFID = 0x534B;
pub const WM_KEYDOWN = 0x0100;
pub const WM_KEYUP = 0x0101;
pub const WM_CHAR = 0x0102;
/// Keys pressed with Alt, on Windows; ween32 sends WM_KEYDOWN with bit 29
/// of the lParam set instead.
pub const WM_SYSKEYDOWN = 0x0104;
pub const WM_SYSKEYUP = 0x0105;
pub const WM_SYSCHAR = 0x0106;
pub const WM_COMMAND = 0x0111;
pub const WM_TIMER = 0x0113;
pub const WM_SYSCOMMAND = 0x0112;
pub const WM_INITMENU = 0x0116;
pub const WM_INITMENUPOPUP = 0x0117;
pub const WM_MENUSELECT = 0x011F;
pub const SC_KEYMENU = 0xF100;
pub const WM_NOTIFY = 0x004E;
pub const WM_CTLCOLORSCROLLBAR = 0x0137;
pub const WM_VSCROLL = 0x0115;
pub const WM_HSCROLL = 0x0114;
pub const WM_MOUSEMOVE = 0x0200;
pub const WM_LBUTTONDOWN = 0x0201;
pub const WM_LBUTTONUP = 0x0202;
pub const WM_LBUTTONDBLCLK = 0x0203;
pub const WM_RBUTTONDOWN = 0x0204;
pub const WM_RBUTTONUP = 0x0205;
pub const WM_CONTEXTMENU = 0x007B;
pub const MK_LBUTTON = 0x0001;
pub const MK_RBUTTON = 0x0002;
pub const MK_SHIFT = 0x0004;
pub const MK_CONTROL = 0x0008;
pub const CS_DBLCLKS = 0x0008;
pub const WM_MOUSEWHEEL = 0x020A;
pub const WM_MOUSELEAVE = 0x02A3;
pub const WM_CAPTURECHANGED = 0x0215;
pub const WM_CHANGEUISTATE = 0x0127;
pub const WM_UPDATEUISTATE = 0x0128;
pub const WM_QUERYUISTATE = 0x0129;
pub const UIS_SET = 1;
pub const UIS_CLEAR = 2;
pub const UIS_INITIALIZE = 3;
pub const UISF_HIDEFOCUS = 0x1;
pub const UISF_HIDEACCEL = 0x2;
pub const UISF_ACTIVE = 0x4;
pub const TME_LEAVE = 0x00000002;
pub const TME_CANCEL = 0x80000000;
pub const WM_SETCURSOR = 0x0020;
/// Asked of the window under a press of the left button before the press
/// is delivered; DefWindowProc passes it to the parent. An answer that eats
/// and the press is not delivered (include/ween32.h).
pub const WM_MOUSEACTIVATE = 0x0021;
pub const MA_ACTIVATE = 1;
pub const MA_ACTIVATEANDEAT = 2;
pub const MA_NOACTIVATE = 3;
pub const MA_NOACTIVATEANDEAT = 4;
pub const WHEEL_DELTA = 120;
pub const WS_OVERLAPPED = 0x00000000;
pub const WS_POPUP = 0x80000000;
pub const WS_CHILD = 0x40000000;
pub const WS_VISIBLE = 0x10000000;
pub const WS_CAPTION = 0x00C00000;
pub const WS_BORDER = 0x00800000;
pub const WS_DLGFRAME = 0x00400000;
pub const WS_SYSMENU = 0x00080000;
pub const WS_DISABLED = 0x08000000;
pub const WS_THICKFRAME = 0x00040000;
pub const WS_SIZEBOX = WS_THICKFRAME;
pub const WS_MINIMIZE = 0x20000000;
pub const WS_MAXIMIZE = 0x01000000;
pub const WS_MINIMIZEBOX = 0x00020000;
pub const WS_MAXIMIZEBOX = 0x00010000;
pub const WS_VSCROLL = 0x00200000;
pub const WS_HSCROLL = 0x00100000;
pub const WS_GROUP = 0x00020000;
pub const WS_TABSTOP = 0x00010000;
pub const WS_CLIPSIBLINGS = 0x04000000;
pub const WS_CLIPCHILDREN = 0x02000000;
pub const WS_OVERLAPPEDWINDOW = (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
pub const WS_EX_DLGMODALFRAME = 0x00000001;
pub const WS_EX_TOOLWINDOW = 0x00000080;
pub const WS_EX_MDICHILD = 0x00000040;
pub const MDIS_ALLCHILDSTYLES = 0x0001;
pub const WS_EX_CLIENTEDGE = 0x00000200;
pub const WS_EX_CONTROLPARENT = 0x00010000;
pub const WS_EX_CONTEXTHELP = 0x00000400;
pub const WS_EX_NOACTIVATE = 0x08000000;
pub const WS_EX_TOPMOST = 0x00000008;
pub const WS_EX_STATICEDGE = 0x00020000;
/// A window that takes files dropped on it. Nothing here acts on it yet;
/// a program that accepts files still says so when it creates its window.
pub const WS_EX_ACCEPTFILES = 0x00000010;
pub const ES_LEFT = 0x0000;
pub const ES_CENTER = 0x0001;
pub const ES_RIGHT = 0x0002;
pub const ES_MULTILINE = 0x0004;
pub const ES_AUTOVSCROLL = 0x0040;
pub const ES_NOHIDESEL = 0x0100;
/// The strip down the left of a rich edit where the pointer becomes an
/// arrow and a click takes a whole line -- WordPad's editor has it.
pub const ES_SELECTIONBAR = 0x01000000;
pub const ES_AUTOHSCROLL = 0x0080;
pub const ES_READONLY = 0x0800;
pub const LBS_NOTIFY = 0x0001;
pub const LBS_SORT = 0x0002;
pub const LBS_OWNERDRAWFIXED = 0x0010;
pub const LBS_MULTIPLESEL = 0x0008;
pub const LBS_HASSTRINGS = 0x0040;
pub const LBS_DISABLENOSCROLL = 0x1000;
pub const LB_ADDSTRING = 0x0180;
pub const LB_INSERTSTRING = 0x0181;
pub const LB_DELETESTRING = 0x0182;
pub const LB_RESETCONTENT = 0x0184;
pub const LB_SETCURSEL = 0x0186;
pub const LB_GETCURSEL = 0x0188;
pub const LB_GETTEXT = 0x0189;
pub const LB_GETCOUNT = 0x018B;
pub const LB_GETTOPINDEX = 0x018E;
pub const LB_SETTOPINDEX = 0x0197;
pub const LB_SETSEL = 0x0185;
pub const LB_GETSEL = 0x0187;
pub const LB_GETSELCOUNT = 0x0190;
pub const LB_GETSELITEMS = 0x0191;
pub const LB_SETCARETINDEX = 0x019E;
pub const LB_GETCARETINDEX = 0x019F;
pub const LB_GETITEMHEIGHT = 0x01A1;
pub const LB_SETITEMHEIGHT = 0x01A0;
pub const LBN_SELCHANGE = 1;
pub const LBN_DBLCLK = 2;
pub const CBS_SIMPLE = 0x0001;
pub const CBS_DROPDOWN = 0x0002;
pub const CBS_DROPDOWNLIST = 0x0003;
pub const CBS_OWNERDRAWFIXED = 0x0010;
pub const CB_ADDSTRING = 0x0143;
pub const CB_DELETESTRING = 0x0144;
pub const CB_GETCOUNT = 0x0146;
pub const CB_GETCURSEL = 0x0147;
pub const CB_GETLBTEXT = 0x0148;
pub const CB_GETLBTEXTLEN = 0x0149;
pub const UDM_SETBUDDY = (WM_USER + 105);
pub const UDM_GETBUDDY = (WM_USER + 106);
pub const CB_INSERTSTRING = 0x014A;
pub const CB_RESETCONTENT = 0x014B;
pub const CBEM_INSERTITEMA = (WM_USER + 1);
pub const CB_SETITEMHEIGHT = 0x0153;
pub const CB_GETITEMHEIGHT = 0x0154;
pub const CBEM_SETIMAGELIST = (WM_USER + 2);
pub const CBEIF_TEXT = 0x0001;
pub const CBEIF_IMAGE = 0x0002;
pub const CBEIF_SELECTEDIMAGE = 0x0004;
pub const CBEIF_INDENT = 0x0010;
pub const CB_SETCURSEL = 0x014E;
pub const CB_SHOWDROPDOWN = 0x014F;
pub const CB_GETDROPPEDSTATE = 0x0157;
pub const CB_SETEXTENDEDUI = 0x0155;
pub const CB_GETEXTENDEDUI = 0x0156;
pub const CBN_SELCHANGE = 1;
pub const CBN_EDITCHANGE = 5;
pub const CBN_DROPDOWN = 7;
pub const CBEN_FIRST = (0 - 800);
pub const CBEN_ENDEDITA = (CBEN_FIRST - 5);
pub const CBENF_KILLFOCUS = 1;
pub const CBENF_RETURN = 2;
pub const CBENF_ESCAPE = 3;
pub const CBENF_DROPDOWN = 4;
pub const CBEMAXSTRLEN = 260;
pub const CBEM_GETEDITCONTROL = (WM_USER + 7);
pub const EN_SETFOCUS = 0x0100;
pub const EN_KILLFOCUS = 0x0200;
pub const EN_CHANGE = 0x0300;
pub const EN_UPDATE = 0x0400;
pub const EN_ENTER = 0x1300;
pub const EN_ESCAPE = 0x1301;
pub const EM_GETMODIFY = 0x00B8;
pub const EM_SETMODIFY = 0x00B9;
pub const EM_SETSEL = 0x00B1;
pub const EM_SETREADONLY = 0x00CF;
pub const EM_LIMITTEXT = 0x00C5;
pub const EM_SETPASSWORDCHAR = 0x00CC;
pub const EM_GETPASSWORDCHAR = 0x00D2;
pub const EM_GETSEL = 0x00B0;
pub const EM_SETMARGINS = 0x00D3;
pub const EC_LEFTMARGIN = 0x0001;
pub const EC_RIGHTMARGIN = 0x0002;

// The rich edit. Its class comes from riched20.dll on Windows and from this
// library everywhere else, and the name is the ANSI one either way: WordPad
// asks for RICHEDIT_CLASS, which is the W name only in a UNICODE build.
pub const RICHEDIT_CLASSA = "RichEdit20A";
pub const RICHEDIT_CLASS10A = "RICHEDIT";
pub const EM_CANPASTE = (WM_USER + 50);
/// Scroll whatever is needed to bring the caret into view. What a program
/// sends after moving the selection somewhere the user cannot see -- the end
/// of a search, for one.
pub const EM_SCROLLCARET = 0x00B7;
pub const EM_EXGETSEL = (WM_USER + 52);
pub const EM_EXLIMITTEXT = (WM_USER + 53);
pub const EM_EXSETSEL = (WM_USER + 55);
pub const EM_GETEVENTMASK = (WM_USER + 59);
pub const EM_GETSELTEXT = (WM_USER + 62);
pub const EM_SETEVENTMASK = (WM_USER + 69);
pub const EM_GETTEXTRANGE = (WM_USER + 75);
pub const EM_SETUNDOLIMIT = (WM_USER + 82);
pub const ENM_NONE = 0x00000000;
pub const ENM_CHANGE = 0x00000001;
pub const ENM_UPDATE = 0x00000002;
pub const ENM_SCROLL = 0x00000004;
pub const ENM_SELCHANGE = 0x00080000;
pub const EN_SELCHANGE = 0x0702;
pub const CHARRANGE = extern struct {
    cpMin: LONG = 0,
    cpMax: LONG = 0,
};
pub const TEXTRANGEA = extern struct {
    chrg: CHARRANGE = .{},
    lpstrText: ?LPSTR = null,
};
/// The flags EM_FINDTEXT takes in wParam, which are the Find box's own.
pub const FR_DOWN = 0x00000001;
pub const FR_WHOLEWORD = 0x00000002;
pub const FR_MATCHCASE = 0x00000004;
/// The rest of the same word, which only the *box* uses: which button was
/// pressed, and which parts of the box to leave out. A program reads the
/// first group to search with and the second group to find out why it was
/// asked. See FINDREPLACEA.
pub const FR_FINDNEXT = 0x00000008;
pub const FR_REPLACE = 0x00000010;
pub const FR_REPLACEALL = 0x00000020;
pub const FR_DIALOGTERM = 0x00000040;
pub const FR_SHOWHELP = 0x00000080;
pub const FR_NOUPDOWN = 0x00000400;
pub const FR_NOMATCHCASE = 0x00000800;
pub const FR_NOWHOLEWORD = 0x00001000;
pub const FR_HIDEUPDOWN = 0x00004000;
pub const FR_HIDEMATCHCASE = 0x00008000;
pub const FR_HIDEWHOLEWORD = 0x00010000;
pub const EM_FINDTEXT = (WM_USER + 56);
pub const EM_FINDTEXTEX = (WM_USER + 79);
pub const FINDTEXTA = extern struct {
    chrg: CHARRANGE = .{},
    lpstrText: ?LPSTR = null,
};
pub const FINDTEXTEXA = extern struct {
    chrg: CHARRANGE = .{},
    lpstrText: ?LPSTR = null,
    chrgText: CHARRANGE = .{},
};
pub const LF_FACESIZE = 32;
pub const EM_GETCHARFORMAT = (WM_USER + 58);
pub const EM_SETCHARFORMAT = (WM_USER + 68);
/// The formatting rectangle: the box inside a control that its text is laid
/// out in, which need not be the client rectangle. `EM_SETRECTNP` is the same
/// message without the repaint, and a NULL rectangle puts a control back on
/// its client less the border.
pub const EM_GETRECT = 0x00B2;
pub const EM_SETRECT = 0x00B3;
pub const EM_SETRECTNP = 0x00B4;
pub const EM_POSFROMCHAR = 0x00D6;
pub const EM_CHARFROMPOS = 0x00D7;
pub const SCF_DEFAULT = 0x0000;
pub const SCF_SELECTION = 0x0001;
pub const SCF_WORD = 0x0002;
pub const SCF_ALL = 0x0004;
pub const CFM_BOLD = 0x00000001;
pub const CFM_ITALIC = 0x00000002;
pub const CFM_UNDERLINE = 0x00000004;
pub const CFM_STRIKEOUT = 0x00000008;
pub const CFM_PROTECTED = 0x00000010;
pub const CFM_LINK = 0x00000020;
pub const CFM_SIZE = 0x80000000;
pub const CFM_COLOR = 0x40000000;
pub const CFM_FACE = 0x20000000;
pub const CFM_OFFSET = 0x10000000;
pub const CFM_CHARSET = 0x08000000;
pub const CFE_BOLD = 0x00000001;
pub const CFE_ITALIC = 0x00000002;
pub const CFE_UNDERLINE = 0x00000004;
pub const CFE_STRIKEOUT = 0x00000008;
pub const CFE_PROTECTED = 0x00000010;
pub const CFE_LINK = 0x00000020;
pub const CFE_AUTOCOLOR = 0x40000000;
pub const SEL_EMPTY = 0x0000;
pub const SEL_TEXT = 0x0001;
pub const SEL_OBJECT = 0x0002;
pub const SEL_MULTICHAR = 0x0004;
pub const SEL_MULTIOBJECT = 0x0008;
/// What a font looks like, as GDI and the Font box describe one.
/// The Font box's own struct. `lpLogFont` is filled in on the way out, and on
/// the way in too when the flags say CF_INITTOLOGFONTSTRUCT.
pub const CHOOSEFONTA = extern struct {
    lStructSize: DWORD = @sizeOf(CHOOSEFONTA),
    hwndOwner: ?HWND = null,
    hDC: ?HDC = null,
    lpLogFont: ?*LOGFONTA = null,
    iPointSize: c_int = 0,
    Flags: DWORD = 0,
    rgbColors: COLORREF = 0,
    lCustData: LPARAM = 0,
    lpfnHook: ?*const fn (HWND, UINT, WPARAM, LPARAM) callconv(.c) INT_PTR = null,
    lpTemplateName: ?LPCSTR = null,
    hInstance: HINSTANCE = null,
    lpszStyle: ?LPSTR = null,
    nFontType: WORD = 0,
    ___MISSING_ALIGNMENT__: WORD = 0,
    nSizeMin: c_int = 0,
    nSizeMax: c_int = 0,
};
pub extern fn ChooseFontA(cf: *CHOOSEFONTA) callconv(.c) BOOL;
pub const CF_SCREENFONTS = 0x00000001;
pub const CF_INITTOLOGFONTSTRUCT = 0x00000040;
pub const CF_EFFECTS = 0x00000100;
pub const CF_NOSCRIPTSEL = 0x00800000;

pub const LOGFONTA = extern struct {
    lfHeight: LONG = 0,
    lfWidth: LONG = 0,
    lfEscapement: LONG = 0,
    lfOrientation: LONG = 0,
    lfWeight: LONG = 0,
    lfItalic: BYTE = 0,
    lfUnderline: BYTE = 0,
    lfStrikeOut: BYTE = 0,
    lfCharSet: BYTE = 0,
    lfOutPrecision: BYTE = 0,
    lfClipPrecision: BYTE = 0,
    lfQuality: BYTE = 0,
    lfPitchAndFamily: BYTE = 0,
    lfFaceName: [LF_FACESIZE]u8 = std.mem.zeroes([LF_FACESIZE]u8),
};

pub const TEXTMETRICA = extern struct {
    tmHeight: LONG = 0,
    tmAscent: LONG = 0,
    tmDescent: LONG = 0,
    tmInternalLeading: LONG = 0,
    tmExternalLeading: LONG = 0,
    tmAveCharWidth: LONG = 0,
    tmMaxCharWidth: LONG = 0,
    tmWeight: LONG = 0,
    tmOverhang: LONG = 0,
    tmDigitizedAspectX: LONG = 0,
    tmDigitizedAspectY: LONG = 0,
    tmFirstChar: BYTE = 0,
    tmLastChar: BYTE = 0,
    tmDefaultChar: BYTE = 0,
    tmBreakChar: BYTE = 0,
    tmItalic: BYTE = 0,
    tmUnderlined: BYTE = 0,
    tmStruckOut: BYTE = 0,
    tmPitchAndFamily: BYTE = 0,
    tmCharSet: BYTE = 0,
};

/// Called once per face by `EnumFontFamiliesA`. **Returning zero stops the
/// enumeration**, which is win32's rule and not an error path.
pub const FONTENUMPROCA = *const fn (*const LOGFONTA, *const TEXTMETRICA, DWORD, LPARAM) callconv(.c) c_int;

/// Every face the library has. **Two**, and that is the honest number: any
/// other name resolves to Tahoma silently, so a longer list would be names
/// with the same strike behind each of them.
pub extern fn EnumFontFamiliesA(dc: ?HDC, family: ?LPCSTR, proc: FONTENUMPROCA, param: LPARAM) callconv(.c) c_int;
/// Adds a font from memory (bytes copied); preferred to a built-in face of
/// the same family, weight (400 or 700) and exact strike size.
pub extern fn AddFontMemResourceEx(data: *const anyopaque, len: DWORD, reserved: ?*anyopaque, count: ?*DWORD) callconv(.c) HANDLE;
pub extern fn RemoveFontMemResourceEx(font: HANDLE) callconv(.c) BOOL;
pub extern fn GetTextMetricsA(dc: HDC, tm: *TEXTMETRICA) callconv(.c) BOOL;

pub const RASTER_FONTTYPE = 0x0001;
pub const DEVICE_FONTTYPE = 0x0002;
pub const TRUETYPE_FONTTYPE = 0x0004;
pub const LF_FULLFACESIZE = 64;

pub const CHARFORMATA = extern struct {
    cbSize: UINT = @sizeOf(CHARFORMATA),
    dwMask: DWORD = 0,
    dwEffects: DWORD = 0,
    yHeight: LONG = 0,
    yOffset: LONG = 0,
    crTextColor: COLORREF = 0,
    bCharSet: BYTE = 0,
    bPitchAndFamily: BYTE = 0,
    szFaceName: [LF_FACESIZE]u8 = std.mem.zeroes([LF_FACESIZE]u8),
};
pub const POINTL = extern struct {
    x: LONG = 0,
    y: LONG = 0,
};
pub const EM_REPLACESEL = 0x00C2;
pub const EM_CANUNDO = 0x00C6;
pub const EM_UNDO = 0x00C7;
pub const EM_GETPARAFORMAT = (WM_USER + 61);
pub const EM_SETPARAFORMAT = (WM_USER + 71);
pub const PFM_STARTINDENT = 0x00000001;
pub const PFM_RIGHTINDENT = 0x00000002;
pub const PFM_OFFSET = 0x00000004;
pub const PFM_ALIGNMENT = 0x00000008;
pub const PFM_TABSTOPS = 0x00000010;
pub const PFN_BULLET = 1;
pub const PFM_NUMBERING = 0x00000020;
pub const PFM_OFFSETINDENT = 0x80000000;
pub const PFA_LEFT = 1;
pub const PFA_RIGHT = 2;
pub const PFA_CENTER = 3;
pub const MAX_TAB_STOPS = 32;
pub const EM_SETTARGETDEVICE = (WM_USER + 72);
pub const EM_STREAMIN = (WM_USER + 73);
pub const EM_STREAMOUT = (WM_USER + 74);
pub const SF_TEXT = 0x0001;
pub const SF_RTF = 0x0002;
pub const SFF_SELECTION = 0x8000;
pub const EDITSTREAMCALLBACK = *const fn (usize, [*]u8, LONG, *LONG) callconv(.c) DWORD;
// Packed to four the way <richedit.h> is, which puts the callback at twelve
// rather than sixteen: an eight-byte pointer straight after a DWORD.
pub const EDITSTREAM = extern struct {
    dwCookie: usize align(4) = 0,
    dwError: DWORD = 0,
    pfnCallback: ?EDITSTREAMCALLBACK align(4) = null,
};
pub const PARAFORMAT = extern struct {
    cbSize: UINT = @sizeOf(PARAFORMAT),
    dwMask: DWORD = 0,
    wNumbering: WORD = 0,
    wReserved: WORD = 0,
    dxStartIndent: LONG = 0,
    dxRightIndent: LONG = 0,
    dxOffset: LONG = 0,
    wAlignment: WORD = 0,
    cTabCount: SHORT = 0,
    rgxTabs: [MAX_TAB_STOPS]LONG = std.mem.zeroes([MAX_TAB_STOPS]LONG),
};
pub const TBS_AUTOTICKS = 0x0001;
pub const TBS_VERT = 0x0002;
pub const TBS_HORZ = 0x0000;
pub const TBS_BOTH = 0x0008;
pub const TBS_NOTICKS = 0x0010;
pub const TBM_GETPOS = (WM_USER);
pub const TBM_SETPOS = (WM_USER + 5);
pub const TBM_SETRANGE = (WM_USER + 6);
pub const TBM_SETRANGEMIN = (WM_USER + 7);
pub const TBM_SETRANGEMAX = (WM_USER + 8);
pub const TBM_SETTICFREQ = (WM_USER + 20);
pub const TVS_HASBUTTONS = 0x0001;
pub const TVS_HASLINES = 0x0002;
pub const TVS_LINESATROOT = 0x0004;
pub const TVS_SHOWSELALWAYS = 0x0020;
pub const TVIF_TEXT = 0x0001;
pub const TVIF_IMAGE = 0x0002;
pub const TVIF_HANDLE = 0x0010;
pub const TVIF_SELECTEDIMAGE = 0x0020;
pub const TVIF_CHILDREN = 0x0040;
pub const TVSIL_NORMAL = 0;
pub const TVE_COLLAPSE = 0x0001;
pub const TVE_EXPAND = 0x0002;
pub const TV_FIRST = 0x1100;
pub const TVM_INSERTITEMA = (TV_FIRST + 0);
pub const TVM_SETIMAGELIST = (TV_FIRST + 9);
pub const TVM_DELETEITEM = (TV_FIRST + 1);
pub const TVM_GETNEXTITEM = (TV_FIRST + 10);
pub const TVM_GETITEMA = (TV_FIRST + 12);
pub const TVGN_ROOT = 0x0000;
pub const TVGN_NEXT = 0x0001;
pub const TVGN_PARENT = 0x0003;
pub const TVGN_CHILD = 0x0004;
pub const TVGN_CARET = 0x0009;
pub const TVM_EXPAND = (TV_FIRST + 2);
pub const TVM_SELECTITEM = (TV_FIRST + 11);
pub const TVM_HITTEST = (TV_FIRST + 17);
pub const TVHT_ONITEMICON = 0x0002;
pub const TVHT_ONITEMLABEL = 0x0004;
pub const TVHT_ONITEMBUTTON = 0x0010;
pub const TVHT_ONITEMRIGHT = 0x0020;
pub const TVHT_ONITEMSTATEICON = 0x0040;
pub const TVHT_ONITEM = (TVHT_ONITEMICON | TVHT_ONITEMLABEL | TVHT_ONITEMSTATEICON);
pub const LVS_ICON = 0x0000;
pub const LVS_REPORT = 0x0001;
pub const LVS_SMALLICON = 0x0002;
pub const LVS_LIST = 0x0003;
pub const LVS_TYPEMASK = 0x0003;
pub const LVS_SINGLESEL = 0x0004;
pub const LVS_SHAREIMAGELISTS = 0x0040;
pub const LVS_SHOWSELALWAYS = 0x0008;
pub const LVS_EDITLABELS = 0x0200;
pub const LVS_OWNERDRAWFIXED = 0x0400;
pub const LVS_NOCOLUMNHEADER = 0x4000;
pub const LVS_NOSORTHEADER = 0x8000;
pub const LVIF_TEXT = 0x0001;
pub const LVIF_IMAGE = 0x0002;
pub const LVIF_STATE = 0x0008;
pub const LVSIL_NORMAL = 0;
pub const LVSIL_SMALL = 1;
pub const LVIS_FOCUSED = 0x0001;
pub const LVIS_CUT = 0x0004;
pub const LVIS_SELECTED = 0x0002;
pub const LVCF_FMT = 0x0001;
pub const LVCF_WIDTH = 0x0002;
pub const LVCFMT_LEFT = 0x0000;
pub const LVCFMT_RIGHT = 0x0001;
pub const HDM_FIRST = 0x1200;
pub const HDM_GETITEMCOUNT = (HDM_FIRST + 0);
pub const HDM_GETITEMA = (HDM_FIRST + 3);
pub const HDM_SETITEMA = (HDM_FIRST + 4);
pub const HDI_WIDTH = 0x0001;
pub const HDI_HEIGHT = 0x0001;
pub const HDI_TEXT = 0x0002;
pub const HDI_FORMAT = 0x0004;
pub const HDI_LPARAM = 0x0008;
pub const HDI_BITMAP = 0x0010;
pub const HDI_IMAGE = 0x0020;
pub const HDI_ORDER = 0x0080;
pub const HDF_STRING = 0x4000;
pub const HDF_LEFT = 0x0000;
pub const HDF_RIGHT = 0x0001;
pub const HDF_CENTER = 0x0002;
pub const HDF_SORTDOWN = 0x0200;
pub const HDF_SORTUP = 0x0400;
pub const LVCF_TEXT = 0x0004;
pub const LVM_FIRST = 0x1000;
pub const LVM_INSERTCOLUMNA = (LVM_FIRST + 27);
pub const LVM_INSERTITEMA = (LVM_FIRST + 7);
pub const LVM_GETITEMA = (LVM_FIRST + 5);
pub const LVM_SETIMAGELIST = (LVM_FIRST + 3);
pub const LVM_DELETEALLITEMS = (LVM_FIRST + 9);
pub const LVM_GETITEMCOUNT = (LVM_FIRST + 4);
pub const LVM_GETSELECTEDCOUNT = (LVM_FIRST + 50);
pub const LVM_EDITLABELA = (LVM_FIRST + 23);
pub const LVM_GETEDITCONTROL = (LVM_FIRST + 24);
pub const LVM_GETNEXTITEM = (LVM_FIRST + 12);
pub const LVM_SETCOLUMNA = (LVM_FIRST + 26);
pub const LVM_GETHEADER = (LVM_FIRST + 31);
pub const LVM_GETCOLUMNWIDTH = (LVM_FIRST + 29);
pub const LVM_GETTOPINDEX = (LVM_FIRST + 39);
pub const LVM_GETCOUNTPERPAGE = (LVM_FIRST + 40);
pub const LVM_SETCOLUMNWIDTH = (LVM_FIRST + 30);
pub const LVSCW_AUTOSIZE = (-1);
pub const LVSCW_AUTOSIZE_USEHEADER = (-2);
pub const LVM_ENSUREVISIBLE = (LVM_FIRST + 19);
pub const LVNI_SELECTED = 0x0002;
pub const LVNI_FOCUSED = 0x0001;
pub const LVM_HITTEST = (LVM_FIRST + 18);
pub const LVM_GETITEMRECT = (LVM_FIRST + 14);
pub const LVIR_BOUNDS = 0;
pub const LVIR_ICON = 1;
pub const LVIR_LABEL = 2;
pub const LVIR_SELECTBOUNDS = 3;
pub const LVHT_NOWHERE = 0x0001;
pub const LVHT_ONITEMICON = 0x0002;
pub const LVHT_ONITEMLABEL = 0x0004;
pub const LVHT_ONITEMSTATEICON = 0x0008;
pub const LVHT_ONITEM = (LVHT_ONITEMICON | LVHT_ONITEMLABEL | LVHT_ONITEMSTATEICON);
pub const LVM_SETITEMTEXTA = (LVM_FIRST + 46);
pub const LVM_GETITEMTEXTA = (LVM_FIRST + 45);
pub const LVM_SETITEMSTATE = (LVM_FIRST + 43);
pub const TCS_MULTILINE = 0x0200;
pub const TCM_FIRST = 0x1300;
pub const TCM_INSERTITEMA = (TCM_FIRST + 7);
pub const TCM_SETCURSEL = (TCM_FIRST + 12);
pub const TCM_GETCURSEL = (TCM_FIRST + 11);
pub const TCM_ADJUSTRECT = (TCM_FIRST + 40);
pub const TCIF_TEXT = 0x0001;
pub const TCIF_IMAGE = 0x0002;
pub const TCN_SELCHANGE = (0 - 551);

// The property sheet's, from include/ween32.h. A page's flags, then the
// sheet's, then what a page is told and what it says back.
pub const PSP_DEFAULT = 0x0000;
pub const PSP_DLGINDIRECT = 0x0001;
pub const PSP_USEHICON = 0x0002;
pub const PSP_USEICONID = 0x0004;
pub const PSP_USETITLE = 0x0008;
pub const PSP_HASHELP = 0x0020;
pub const PSP_PREMATURE = 0x0400;
pub const PSH_DEFAULT = 0x00000000;
pub const PSH_PROPTITLE = 0x00000001;
pub const PSH_USEHICON = 0x00000002;
pub const PSH_USEICONID = 0x00000004;
pub const PSH_PROPSHEETPAGE = 0x00000008;
pub const PSH_USEPSTARTPAGE = 0x00000040;
pub const PSH_NOAPPLYNOW = 0x00000080;
pub const PSH_USECALLBACK = 0x00000100;
pub const PSH_HASHELP = 0x00000200;
pub const PSH_MODELESS = 0x00000400;
pub const PSH_NOCONTEXTHELP = 0x02000000;
pub const PSN_FIRST = (0 - 200);
pub const PSN_SETACTIVE = (PSN_FIRST - 0);
pub const PSN_KILLACTIVE = (PSN_FIRST - 1);
pub const PSN_APPLY = (PSN_FIRST - 2);
pub const PSN_RESET = (PSN_FIRST - 3);
pub const PSN_HELP = (PSN_FIRST - 5);
pub const PSN_QUERYCANCEL = (PSN_FIRST - 9);
pub const PSNRET_NOERROR = 0;
pub const PSNRET_INVALID = 1;
pub const PSNRET_INVALID_NOCHANGEPAGE = 2;
pub const PSM_SETCURSEL = (WM_USER + 101);
pub const PSM_CHANGED = (WM_USER + 104);
pub const PSM_CANCELTOCLOSE = (WM_USER + 107);
pub const PSM_UNCHANGED = (WM_USER + 109);
pub const PSM_APPLY = (WM_USER + 110);
pub const PSM_GETTABCONTROL = (WM_USER + 116);
pub const PSM_GETCURRENTPAGEHWND = (WM_USER + 118);
/// The Apply button's id, which is comctl32's own.
pub const IDD_APPLYNOW = 0x3021;
pub const TVN_SELCHANGEDA = (0 - 402);
pub const TVN_ITEMEXPANDINGA = (0 - 405);
pub const TVN_ITEMEXPANDEDA = (0 - 406);
pub const NM_DBLCLK = (0 - 3);
pub const NM_RETURN = (0 - 4);
pub const LVN_ITEMCHANGED = (0 - 101);
pub const LVN_COLUMNCLICK = (0 - 108);
pub const LVN_BEGINLABELEDITA = (0 - 105);
pub const LVN_ENDLABELEDITA = (0 - 106);
pub const SB_LINEUP = 0;
pub const SB_LINELEFT = 0;
pub const SB_LINEDOWN = 1;
pub const SB_LINERIGHT = 1;
pub const SB_PAGEUP = 2;
pub const SB_PAGELEFT = 2;
pub const SB_PAGEDOWN = 3;
pub const SB_PAGERIGHT = 3;
pub const SB_THUMBPOSITION = 4;
pub const SB_THUMBTRACK = 5;
pub const SB_ENDSCROLL = 8;
pub const SBARS_SIZEGRIP = 0x0100;
pub const SB_SETTEXTA = (WM_USER + 1);
pub const SB_GETTEXTA = (WM_USER + 2);
pub const SB_SETICON = (WM_USER + 15);
pub const SB_SETPARTS = (WM_USER + 4);
pub const SB_GETRECT = (WM_USER + 10);
pub const SBT_NOBORDERS = 0x0100;
pub const SBT_POPOUT = 0x0200;
pub const SBT_RTLREADING = 0x0400;
pub const SBT_OWNERDRAW = 0x1000;
pub const SB_GETPARTS = (WM_USER + 6);
pub const SB_SIMPLE = (WM_USER + 9);
pub const PBS_SMOOTH = 0x01;
pub const PBS_VERTICAL = 0x04;
pub const PBM_SETRANGE = (WM_USER + 1);
pub const PBM_SETPOS = (WM_USER + 2);
pub const PBM_DELTAPOS = (WM_USER + 3);
pub const PBM_SETSTEP = (WM_USER + 4);
pub const PBM_STEPIT = (WM_USER + 5);
pub const PBM_SETRANGE32 = (WM_USER + 6);
pub const SBS_HORZ = 0x0000;
pub const SBS_VERT = 0x0001;
pub const DS_3DLOOK = 0x0004;
pub const DS_SETFONT = 0x40;
pub const DS_MODALFRAME = 0x80;
pub const DS_CENTER = 0x0800;
pub const DS_CONTEXTHELP = 0x2000;
pub const DS_CONTROL = 0x0400;
pub const IDOK = 1;
pub const IDCANCEL = 2;
pub const BS_PUSHBUTTON = 0x00000000;
pub const BS_DEFPUSHBUTTON = 0x00000001;
pub const BS_CHECKBOX = 0x00000002;
pub const BS_AUTOCHECKBOX = 0x00000003;
pub const BS_RADIOBUTTON = 0x00000004;
pub const BS_3STATE = 0x00000005;
pub const BS_AUTO3STATE = 0x00000006;
pub const BS_GROUPBOX = 0x00000007;
pub const BS_AUTORADIOBUTTON = 0x00000009;
pub const BS_OWNERDRAW = 0x0000000B;
pub const BS_TYPEMASK = 0x0000000F;
pub const BS_LEFTTEXT = 0x00000020;
pub const SS_LEFT = 0x00000000;
pub const SS_CENTER = 0x00000001;
pub const SS_RIGHT = 0x00000002;
pub const STM_SETICON = 0x0170;
pub const SS_ICON = 0x00000003;
pub const SS_BLACKRECT = 0x00000004;
pub const SS_GRAYRECT = 0x00000005;
pub const SS_WHITERECT = 0x00000006;
pub const SS_BLACKFRAME = 0x00000007;
pub const SS_GRAYFRAME = 0x00000008;
pub const SS_WHITEFRAME = 0x00000009;
pub const SS_SIMPLE = 0x0000000B;
pub const SS_LEFTNOWORDWRAP = 0x0000000C;
pub const SS_OWNERDRAW = 0x0000000D;
pub const SS_BITMAP = 0x0000000E;
pub const SS_ETCHEDHORZ = 0x00000010;
pub const SS_ETCHEDVERT = 0x00000011;
pub const SS_ETCHEDFRAME = 0x00000012;
pub const SS_TYPEMASK = 0x0000001F;
pub const SS_NOPREFIX = 0x00000080;
pub const SS_CENTERIMAGE = 0x00000200;
pub const SS_SUNKEN = 0x00001000;
pub const SS_NOTIFY = 0x00000100;
pub const STM_SETIMAGE = 0x0172;
pub const STM_GETIMAGE = 0x0173;
pub const BN_CLICKED = 0;
pub const BM_GETCHECK = 0x00F0;
pub const BM_CLICK = 0x00F5;
pub const BM_SETCHECK = 0x00F1;
pub const BM_GETSTATE = 0x00F2;
pub const BM_SETSTATE = 0x00F3;
pub const BST_UNCHECKED = 0x0000;
pub const BST_CHECKED = 0x0001;
pub const BST_INDETERMINATE = 0x0002;
pub const BST_PUSHED = 0x0004;
pub const ODT_BUTTON = 4;
pub const ODA_DRAWENTIRE = 0x0001;
pub const ODA_SELECT = 0x0002;
pub const ODS_SELECTED = 0x0001;
pub const ODS_DISABLED = 0x0004;
pub const ODS_FOCUS = 0x0010;
pub const ODS_COMBOBOXEDIT = 0x1000;
pub const ODT_LISTBOX = 2;
pub const ODT_LISTVIEW = 102;
pub const HTTRANSPARENT = (-1);
pub const HTNOWHERE = 0;
pub const HTCLIENT = 1;
pub const HTCAPTION = 2;
pub const HTSYSMENU = 3;
pub const HTMENU = 5;
pub const HTLEFT = 10;
pub const HTRIGHT = 11;
pub const HTTOP = 12;
pub const HTTOPLEFT = 13;
pub const HTTOPRIGHT = 14;
pub const HTBOTTOM = 15;
pub const HTBOTTOMLEFT = 16;
pub const HTBOTTOMRIGHT = 17;
pub const HTBORDER = 18;
pub const HTCLOSE = 20;
pub const HTHELP = 21;
pub const HTMINBUTTON = 8;
pub const HTMAXBUTTON = 9;
pub const SC_SIZE = 0xF000;
pub const SC_MOVE = 0xF010;
pub const SC_MINIMIZE = 0xF020;
pub const SC_NEXTWINDOW = 0xF040;
pub const SC_PREVWINDOW = 0xF050;
pub const SC_MAXIMIZE = 0xF030;
pub const SC_CLOSE = 0xF060;
pub const SC_MOUSEMENU = 0xF090;
pub const SC_CONTEXTHELP = 0xF180;
pub const SC_RESTORE = 0xF120;
pub const SW_HIDE = 0;
pub const SW_SHOWNORMAL = 1;
pub const SW_SHOWNOACTIVATE = 4;
pub const SW_SHOW = 5;
pub const SW_SHOWMAXIMIZED = 3;
pub const SW_RESTORE = 9;
pub const SW_SHOWNA = 8;
pub const VK_LBUTTON = 0x01;
pub const VK_RBUTTON = 0x02;
pub const VK_MBUTTON = 0x04;
pub const VK_BACK = 0x08;
pub const VK_TAB = 0x09;
pub const VK_RETURN = 0x0D;
pub const VK_ESCAPE = 0x1B;
pub const VK_SHIFT = 0x10;
pub const VK_CAPITAL = 0x14;
pub const VK_NUMLOCK = 0x90;
pub const VK_SCROLL = 0x91;
pub const VK_CONTROL = 0x11;
pub const VK_MENU = 0x12;
pub const VK_PRIOR = 0x21;
pub const VK_NEXT = 0x22;
pub const VK_F1 = 0x70;
pub const VK_F2 = 0x71;
pub const VK_F3 = 0x72;
pub const VK_F4 = 0x73;
pub const VK_F5 = 0x74;
pub const VK_F6 = 0x75;
pub const VK_F10 = 0x79;
pub const VK_SPACE = 0x20;
pub const VK_END = 0x23;
pub const VK_HOME = 0x24;
pub const VK_LEFT = 0x25;
pub const VK_UP = 0x26;
pub const VK_RIGHT = 0x27;
pub const VK_DOWN = 0x28;
pub const VK_INSERT = 0x2D;
pub const VK_DELETE = 0x2E;
pub const VK_F7 = 0x76;
pub const VK_F8 = 0x77;
pub const VK_F9 = 0x78;
pub const VK_F11 = 0x7A;
pub const VK_F12 = 0x7B;
pub const VK_OEM_1 = 0xBA;
pub const VK_OEM_PLUS = 0xBB;
pub const VK_OEM_COMMA = 0xBC;
pub const VK_OEM_MINUS = 0xBD;
pub const VK_OEM_PERIOD = 0xBE;
pub const VK_OEM_2 = 0xBF;
pub const VK_OEM_3 = 0xC0;
pub const VK_OEM_4 = 0xDB;
pub const VK_OEM_5 = 0xDC;
pub const VK_OEM_6 = 0xDD;
pub const VK_OEM_7 = 0xDE;
pub const COLOR_ACTIVECAPTION = 2;
pub const COLOR_WINDOWFRAME = 6;
pub const COLOR_APPWORKSPACE = 12;
pub const COLOR_WINDOW = 5;
pub const COLOR_MENU = 4;
pub const COLOR_MENUTEXT = 7;
pub const COLOR_WINDOWTEXT = 8;
pub const COLOR_CAPTIONTEXT = 9;
pub const COLOR_BTNFACE = 15;
pub const COLOR_BTNSHADOW = 16;
pub const COLOR_HIGHLIGHT = 13;
pub const COLOR_HIGHLIGHTTEXT = 14;
pub const COLOR_GRAYTEXT = 17;
pub const COLOR_BTNTEXT = 18;
pub const COLOR_BTNHIGHLIGHT = 20;
pub const COLOR_3DDKSHADOW = 21;
pub const COLOR_3DLIGHT = 22;
pub const COLOR_INFOTEXT = 23;
pub const COLOR_INFOBK = 24;
pub const COLOR_GRADIENTACTIVECAPTION = 27;
pub const BDR_RAISEDOUTER = 0x0001;
pub const BDR_SUNKENOUTER = 0x0002;
pub const BDR_RAISEDINNER = 0x0004;
pub const BDR_SUNKENINNER = 0x0008;
pub const EDGE_RAISED = (BDR_RAISEDOUTER | BDR_RAISEDINNER);
pub const EDGE_SUNKEN = (BDR_SUNKENOUTER | BDR_SUNKENINNER);
pub const BDR_OUTER = (BDR_RAISEDOUTER | BDR_SUNKENOUTER);
pub const BDR_INNER = (BDR_RAISEDINNER | BDR_SUNKENINNER);
pub const EDGE_ETCHED = (BDR_SUNKENOUTER | BDR_RAISEDINNER);
pub const EDGE_BUMP = (BDR_RAISEDOUTER | BDR_SUNKENINNER);
pub const BF_LEFT = 0x0001;
pub const BF_TOP = 0x0002;
pub const BF_RIGHT = 0x0004;
pub const BF_BOTTOM = 0x0008;
pub const BF_TOPLEFT = (BF_TOP | BF_LEFT);
pub const BF_TOPRIGHT = (BF_TOP | BF_RIGHT);
pub const BF_BOTTOMLEFT = (BF_BOTTOM | BF_LEFT);
pub const BF_BOTTOMRIGHT = (BF_BOTTOM | BF_RIGHT);
pub const BF_RECT = (BF_LEFT | BF_TOP | BF_RIGHT | BF_BOTTOM);
pub const BF_MIDDLE = 0x0800;
pub const BF_SOFT = 0x1000;
pub const BF_ADJUST = 0x2000;
pub const BF_FLAT = 0x4000;
pub const BF_MONO = 0x8000;
pub const DFC_CAPTION = 1;
pub const DFC_BUTTON = 4;
pub const DFCS_CAPTIONCLOSE = 0x0000;
pub const DFCS_CAPTIONMIN = 0x0001;
pub const DFCS_CAPTIONMAX = 0x0002;
pub const DFCS_CAPTIONRESTORE = 0x0003;
pub const DFCS_CAPTIONHELP = 0x0004;
pub const DFCS_PUSHED = 0x0200;
pub const DFCS_BUTTONCHECK = 0x0000;
pub const DFCS_BUTTONRADIOIMAGE = 0x0001;
pub const DFCS_BUTTONRADIOMASK = 0x0002;
pub const DFCS_BUTTONRADIO = 0x0004;
pub const DFCS_BUTTON3STATE = 0x0008;
pub const DFCS_BUTTONPUSH = 0x0010;
pub const DFCS_INACTIVE = 0x0100;
pub const DFCS_CHECKED = 0x0400;
pub const DFCS_FLAT = 0x4000;
pub const DFCS_MONO = 0x8000;
pub const DT_LEFT = 0x00000000;
pub const DT_CENTER = 0x00000001;
pub const DT_RIGHT = 0x00000002;
pub const DT_VCENTER = 0x00000004;
pub const DT_WORDBREAK = 0x00000010;
pub const DT_SINGLELINE = 0x00000020;
pub const DT_NOCLIP = 0x00000100;
pub const DT_CALCRECT = 0x00000400;
pub const DT_NOPREFIX = 0x00000800;
pub const DT_HIDEPREFIX = 0x00100000;
pub const TRANSPARENT = 1;
pub const OPAQUE = 2;
pub const WHITE_BRUSH = 0;
pub const LTGRAY_BRUSH = 1;
pub const GRAY_BRUSH = 2;
pub const DKGRAY_BRUSH = 3;
pub const BLACK_BRUSH = 4;
pub const SYSTEM_FONT = 13;
pub const DEFAULT_GUI_FONT = 17;
pub const FW_NORMAL = 400;
pub const FW_BOLD = 700;
pub const ANSI_CHARSET = 0;
pub const DEFAULT_CHARSET = 1;
pub const SYMBOL_CHARSET = 2;
pub const OUT_DEFAULT_PRECIS = 0;
pub const CLIP_DEFAULT_PRECIS = 0;
pub const DEFAULT_QUALITY = 0;
pub const DEFAULT_PITCH = 0;
pub const FIXED_PITCH = 1;
pub const FF_DONTCARE = (0 << 4);
pub const SB_HORZ = 0;
pub const SB_VERT = 1;
pub const SB_CTL = 2;
pub const SB_BOTH = 3;
pub const SIF_RANGE = 0x0001;
pub const SIF_PAGE = 0x0002;
pub const SIF_POS = 0x0004;
pub const SIF_DISABLENOSCROLL = 0x0008;
pub const SIF_TRACKPOS = 0x0010;
pub const SIF_ALL = (SIF_RANGE | SIF_PAGE | SIF_POS | SIF_TRACKPOS);
pub const ESB_ENABLE_BOTH = 0x0000;
pub const ESB_DISABLE_BOTH = 0x0003;
pub const NULL_BRUSH = 5;
pub const HOLLOW_BRUSH = NULL_BRUSH;
pub const WHITE_PEN = 6;
pub const BLACK_PEN = 7;
pub const NULL_PEN = 8;
pub const PS_SOLID = 0;
pub const PS_DASH = 1;
pub const PS_DOT = 2;
pub const PS_DASHDOT = 3;
pub const PS_DASHDOTDOT = 4;
pub const PS_NULL = 5;
pub const PS_INSIDEFRAME = 6;
pub const R2_BLACK = 1;
pub const R2_NOTMERGEPEN = 2;
pub const R2_MASKNOTPEN = 3;
pub const R2_NOTCOPYPEN = 4;
pub const R2_MASKPENNOT = 5;
pub const R2_NOT = 6;
pub const R2_XORPEN = 7;
pub const R2_NOTMASKPEN = 8;
pub const R2_MASKPEN = 9;
pub const R2_NOTXORPEN = 10;
pub const R2_NOP = 11;
pub const R2_MERGENOTPEN = 12;
pub const R2_COPYPEN = 13;
pub const R2_MERGEPENNOT = 14;
pub const R2_MERGEPEN = 15;
pub const R2_WHITE = 16;
pub const BLACKNESS = 0x00000042;
pub const NOTSRCERASE = 0x001100A6;
pub const NOTSRCCOPY = 0x00330008;
pub const SRCERASE = 0x00440328;
pub const DSTINVERT = 0x00550009;
pub const PATINVERT = 0x005A0049;
pub const SRCINVERT = 0x00660046;
pub const SRCAND = 0x008800C6;
pub const MERGEPAINT = 0x00BB0226;
pub const MERGECOPY = 0x00C000CA;
pub const SRCCOPY = 0x00CC0020;
pub const SRCPAINT = 0x00EE0086;
pub const PATCOPY = 0x00F00021;
pub const PATPAINT = 0x00FB0A09;
pub const WHITENESS = 0x00FF0062;
pub const BLACKONWHITE = 1;
pub const WHITEONBLACK = 2;
pub const COLORONCOLOR = 3;
pub const HALFTONE = 4;
pub const STRETCH_ANDSCANS = BLACKONWHITE;
pub const STRETCH_ORSCANS = WHITEONBLACK;
pub const STRETCH_DELETESCANS = COLORONCOLOR;
pub const STRETCH_HALFTONE = HALFTONE;
pub const FLOODFILLBORDER = 0;
pub const FLOODFILLSURFACE = 1;
pub const OBJ_PEN = 1;
pub const OBJ_BRUSH = 2;
pub const OBJ_DC = 3;
pub const OBJ_BITMAP = 7;
pub const OBJ_FONT = 6;
pub const BI_RGB = 0;
pub const DIB_RGB_COLORS = 0;
pub const OFN_READONLY = 0x00000001;
pub const OFN_OVERWRITEPROMPT = 0x00000002;
pub const OFN_HIDEREADONLY = 0x00000004;
pub const OFN_PATHMUSTEXIST = 0x00000800;
pub const OFN_FILEMUSTEXIST = 0x00001000;
pub const OFN_CREATEPROMPT = 0x00002000;
pub const OFN_EXPLORER = 0x00080000;
pub const CC_RGBINIT = 0x00000001;
pub const CC_FULLOPEN = 0x00000002;
pub const CC_PREVENTFULLOPEN = 0x00000004;
pub const CC_ANYCOLOR = 0x00000100;
pub const CC_ENABLEHOOK = 0x00000010;
pub const WEEN32_HAS_DISABLED = 1;
pub const WEEN32_HAS_CHECKBOX = 1;
pub const WEEN32_HAS_RADIO = 1;
pub const WEEN32_HAS_GROUPBOX = 1;
pub const WEEN32_HAS_EDIT = 1;
pub const WEEN32_HAS_SCROLLBAR = 1;
pub const WEEN32_HAS_LISTBOX = 1;
pub const WEEN32_HAS_COMBOBOX = 1;
pub const WEEN32_HAS_PROGRESS = 1;
pub const WEEN32_HAS_STATUSBAR = 1;
pub const WEEN32_HAS_TABS = 1;
pub const WEEN32_HAS_TREEVIEW = 1;
pub const WEEN32_HAS_LISTVIEW = 1;
pub const WEEN32_HAS_TRACKBAR = 1;
pub const TOOLBARCLASSNAMEA = "ToolbarWindow32";
pub const TTN_FIRST = (0 - 520);
pub const TTN_GETDISPINFOA = (TTN_FIRST - 0);
pub const TBSTYLE_TOOLTIPS = 0x0100;
pub const TB_GETTOOLTIPS = (WM_USER + 35);
pub const STATUSCLASSNAMEA = "msctls_statusbar32";

/// One button on a toolbar, as TB_ADDBUTTONS takes them.
pub const TBBUTTON = extern struct {
    iBitmap: c_int = 0,
    idCommand: c_int = 0,
    fsState: u8 = 0,
    fsStyle: u8 = 0,
    /// Six on a 64-bit build, which is what this is; win32 declares [2] on a
    /// 32-bit one. Every offset and the struct's size come out the same
    /// either way, so only a comparison of the field's own width finds it --
    /// which is what tools/zigbind/genstructs.py does.
    bReserved: [6]u8 = .{ 0, 0, 0, 0, 0, 0 },
    dwData: usize = 0,
    iString: isize = 0,
};

pub const TBSTYLE_BUTTON = 0x0000;
pub const TBSTYLE_SEP = 0x0001;
pub const TBSTYLE_CHECK = 0x0002;
pub const TBSTYLE_GROUP = 0x0004;
pub const TBSTYLE_CHECKGROUP = (TBSTYLE_GROUP | TBSTYLE_CHECK);
pub const TBSTYLE_DROPDOWN = 0x0008;
pub const BTNS_BUTTON = 0x0000;
pub const BTNS_SEP = 0x0001;
pub const BTNS_CHECK = 0x0002;
pub const BTNS_GROUP = 0x0004;
pub const BTNS_CHECKGROUP = (BTNS_GROUP | BTNS_CHECK);
pub const BTNS_DROPDOWN = 0x0008;
pub const BTNS_AUTOSIZE = 0x0010;
pub const BTNS_NOPREFIX = 0x0020;
pub const BTNS_SHOWTEXT = 0x0040;
pub const BTNS_WHOLEDROPDOWN = 0x0080;
pub const TBSTYLE_FLAT = 0x0800;
pub const TBSTYLE_LIST = 0x1000;
pub const TBSTATE_CHECKED = 0x01;
pub const TBSTATE_PRESSED = 0x02;
pub const TBSTATE_ENABLED = 0x04;
pub const TBSTATE_HIDDEN = 0x08;
pub const TB_GETBUTTON = (WM_USER + 23);
pub const TB_ENABLEBUTTON = (WM_USER + 1);
pub const TB_CHECKBUTTON = (WM_USER + 2);
pub const TB_ISBUTTONCHECKED = (WM_USER + 10);
pub const TB_ISBUTTONENABLED = (WM_USER + 9);
pub const TB_ADDBUTTONSA = (WM_USER + 20);
pub const TB_BUTTONSTRUCTSIZE = (WM_USER + 30);
pub const TB_SETBUTTONINFOA = (WM_USER + 66);
pub const TBIF_IMAGE = 0x0001;
pub const TBIF_STYLE = 0x0008;
pub const TBIF_SIZE = 0x0040;
pub const TBIF_BYINDEX = 0x80000000;
pub const TB_SETBUTTONSIZE = (WM_USER + 31);
pub const TB_SETINDENT = (WM_USER + 47);
pub const TB_SETBITMAPSIZE = (WM_USER + 32);
pub const TB_SETPADDING = (WM_USER + 87);
pub const TB_GETPADDING = (WM_USER + 86);
pub const TB_SETHOTITEM = (WM_USER + 72);
pub const TB_GETHOTITEM = (WM_USER + 71);
pub const TB_MAPACCELERATORA = (WM_USER + 78);
pub const TB_SETEXTENDEDSTYLE = (WM_USER + 84);
pub const TB_GETEXTENDEDSTYLE = (WM_USER + 85);
pub const TBSTYLE_EX_DRAWDDARROWS = 0x00000001;
pub const I_IMAGENONE = (-2);
pub const TB_SETIMAGELIST = (WM_USER + 48);
pub const TB_SETHOTIMAGELIST = (WM_USER + 52);
pub const TB_GETITEMRECT = (WM_USER + 29);
pub const TB_COMMANDTOINDEX = (WM_USER + 25);
pub const TB_BUTTONCOUNT = (WM_USER + 24);
pub const TB_AUTOSIZE = (WM_USER + 33);
pub const TBN_DROPDOWN = (0 - 710);
pub const RBS_TOOLTIPS = 0x0100;
pub const RBS_VARHEIGHT = 0x0200;
pub const RBS_BANDBORDERS = 0x0400;
pub const RBS_FIXEDORDER = 0x0800;
pub const RBBIM_STYLE = 0x00000001;
pub const RBBIM_TEXT = 0x00000004;
pub const RBBIM_CHILD = 0x00000010;
pub const RBBIM_CHILDSIZE = 0x00000020;
pub const RBBIM_SIZE = 0x00000040;
pub const CCS_TOP = 0x00000001;
pub const CCS_NOMOVEY = 0x00000002;
pub const CCS_BOTTOM = 0x00000003;
pub const CCS_NORESIZE = 0x00000004;
pub const CCS_NOPARENTALIGN = 0x00000008;
pub const CCS_ADJUSTABLE = 0x00000020;
pub const CCS_NODIVIDER = 0x00000040;
pub const CCS_VERT = 0x00000080;
pub const RBBS_BREAK = 0x00000001;
pub const RBBS_FIXEDSIZE = 0x00000002;
pub const RBBS_HIDDEN = 0x00000008;
pub const RBBS_GRIPPERALWAYS = 0x00000080;
pub const RBBS_NOGRIPPER = 0x00000100;
pub const RB_INSERTBANDA = (WM_USER + 1);
pub const RB_SETBANDINFOA = (WM_USER + 6);
pub const RB_GETBANDCOUNT = (WM_USER + 12);
pub const RB_GETBARHEIGHT = (WM_USER + 27);
pub const RB_SHOWBAND = (WM_USER + 35);
pub const ICC_LISTVIEW_CLASSES = 0x00000001;
pub const ICC_TREEVIEW_CLASSES = 0x00000002;
pub const ICC_BAR_CLASSES = 0x00000004;
pub const ICC_TAB_CLASSES = 0x00000008;
pub const ICC_UPDOWN_CLASS = 0x00000010;
pub const ICC_PROGRESS_CLASS = 0x00000020;
pub const ICC_HOTKEY_CLASS = 0x00000040;
pub const ICC_ANIMATE_CLASS = 0x00000080;
pub const ICC_WIN95_CLASSES = 0x000000FF;
pub const ICC_DATE_CLASSES = 0x00000100;
pub const ICC_USEREX_CLASSES = 0x00000200;
pub const ICC_COOL_CLASSES = 0x00000400;
pub const ICC_INTERNET_CLASSES = 0x00000800;
pub const ICC_PAGESCROLLER_CLASS = 0x00001000;
pub const ICC_NATIVEFNTCTL_CLASS = 0x00002000;
pub const ICC_STANDARD_CLASSES = 0x00004000;
pub const ICC_LINK_CLASS = 0x00008000;
pub const WEEN32_HAS_REBAR = 1;
pub const WEEN32_HAS_TOOLBAR = 1;
pub const WEEN32_HAS_MENU = 1;
pub const WEEN32_HAS_MESSAGEBOX = 1;
pub const WEEN32_HAS_DIALOGBOX = 1;
pub const WEEN32_HAS_ACCELERATORS = 1;
pub const WEEN32_HAS_IMAGELIST = 1;
pub const WEEN32_HAS_CLIPBOARD = 1;
pub const WEEN32_HAS_CURSORS = 1;
pub const GWL_WNDPROC = (-4);
pub const GWLP_WNDPROC = (-4);
/// A window's own spare pointer. The C header has had it since dialogs did,
/// and the module had `GWLP_WNDPROC` beside it and not this -- so a Zig
/// program could subclass a window and not remember anything about it.
pub const GWLP_USERDATA = (-21);
pub const DWLP_MSGRESULT = 0;
pub const GWL_STYLE = (-16);
pub const GWL_EXSTYLE = (-20);
pub const GWL_ID = (-12);
pub const WM_STYLECHANGED = 0x007D;
pub const MF_STRING = 0x0000;
pub const MF_ENABLED = 0x0000;
pub const MF_UNCHECKED = 0x0000;
pub const MF_BYCOMMAND = 0x0000;
pub const MF_GRAYED = 0x0001;
pub const MF_DISABLED = 0x0002;
pub const MF_CHECKED = 0x0008;
pub const MF_POPUP = 0x0010;
pub const MF_BYPOSITION = 0x0400;
pub const MF_SEPARATOR = 0x0800;
pub const MF_DEFAULT = 0x1000;
pub const TPM_LEFTALIGN = 0x0000;
pub const TPM_RIGHTBUTTON = 0x0002;
pub const TPM_RETURNCMD = 0x0100;
pub const LOGPIXELSX = 88;
pub const LOGPIXELSY = 90;
pub const HORZRES = 8;
pub const VERTRES = 10;
pub const SM_CXSCREEN = 0;
pub const SM_CYSCREEN = 1;
pub const SM_CYCAPTION = 4;
pub const SM_CXBORDER = 5;
pub const SM_CYBORDER = 6;
pub const SM_CYMENU = 15;
pub const SM_CXVSCROLL = 2;
pub const SM_CYHSCROLL = 3;
pub const SM_CXMENUCHECK = 71;
pub const SM_CYMENUCHECK = 72;
pub const SM_CXFRAME = 32;
pub const SM_CYFRAME = 33;
pub const SM_CXMINTRACK = 34;
pub const SM_CYMINTRACK = 35;
pub const SM_CXMINSPACING = 47;
pub const SM_CYMINSPACING = 48;
pub const SM_CXMINIMIZED = 57;
pub const SM_CYMINIMIZED = 58;
pub const SM_CXMAXIMIZED = 61;
pub const SM_CYMAXIMIZED = 62;
pub const SPI_GETWORKAREA = 0x0030;
pub const CF_TEXT = 1;
pub const CF_BITMAP = 2;
pub const CF_UNICODETEXT = 13;
pub const GMEM_FIXED = 0x0000;
pub const GMEM_MOVEABLE = 0x0002;
pub const GMEM_ZEROINIT = 0x0040;
pub const WM_CUT = 0x0300;
pub const WM_COPY = 0x0301;
pub const WM_PASTE = 0x0302;
pub const WM_CLEAR = 0x0303;
pub const IMAGE_BITMAP = 0;
pub const IMAGE_ICON = 1;
pub const LR_LOADFROMFILE = 0x0010;
pub const CLR_NONE = 0xFFFFFFFF;
pub const ILC_COLOR = 0x0000;
pub const ILC_MASK = 0x0001;
pub const ILC_COLOR16 = 0x0010;
pub const ILD_NORMAL = 0x0000;
pub const ILD_TRANSPARENT = 0x0001;
pub const ILD_BLEND50 = 0x0004;
pub const ILD_SELECTED = ILD_BLEND50;
pub const DI_NORMAL = 0x0003;
pub const FVIRTKEY = 0x01;
pub const FSHIFT = 0x04;
pub const FCONTROL = 0x08;
pub const FALT = 0x10;
pub const WM_NEXTDLGCTL = 0x0028;
pub const WM_GETDLGCODE = 0x0087;
/// What a control answers to WM_GETDLGCODE: the keys it keeps from the
/// dialog's own navigation.
pub const DLGC_WANTARROWS = 0x0001;
pub const DLGC_WANTTAB = 0x0002;
pub const DLGC_WANTALLKEYS = 0x0004;
pub const DLGC_WANTMESSAGE = 0x0004;
pub const DLGC_HASSETSEL = 0x0008;
pub const DLGC_DEFPUSHBUTTON = 0x0010;
pub const DLGC_UNDEFPUSHBUTTON = 0x0020;
pub const DLGC_RADIOBUTTON = 0x0040;
pub const DLGC_WANTCHARS = 0x0080;
pub const DLGC_STATIC = 0x0100;
pub const DLGC_BUTTON = 0x2000;
pub const MB_OK = 0x00000000;
pub const MB_OKCANCEL = 0x00000001;
pub const MB_YESNOCANCEL = 0x00000003;
pub const MB_YESNO = 0x00000004;
pub const MB_TYPEMASK = 0x0000000F;
pub const MB_ICONHAND = 0x00000010;
pub const MB_ICONQUESTION = 0x00000020;
pub const MB_ICONEXCLAMATION = 0x00000030;
pub const MB_ICONASTERISK = 0x00000040;
pub const MB_ICONERROR = MB_ICONHAND;
pub const MB_ICONSTOP = MB_ICONHAND;
pub const MB_ICONWARNING = MB_ICONEXCLAMATION;
pub const MB_ICONINFORMATION = MB_ICONASTERISK;
pub const MB_ICONMASK = 0x000000f0;
pub const MB_DEFBUTTON1 = 0x00000000;
pub const MB_DEFBUTTON2 = 0x00000100;
pub const IDYES = 6;
pub const IDNO = 7;
pub const LVM_GETITEMW = (LVM_FIRST + 75);
pub const LVM_INSERTITEMW = (LVM_FIRST + 77);
pub const LVM_SETCOLUMNW = (LVM_FIRST + 96);
pub const LVM_INSERTCOLUMNW = (LVM_FIRST + 97);
pub const LVM_GETITEMTEXTW = (LVM_FIRST + 115);
pub const LVM_SETITEMTEXTW = (LVM_FIRST + 116);
pub const LVM_EDITLABELW = (LVM_FIRST + 118);
pub const LVN_BEGINLABELEDITW = (0 - 175);
pub const LVN_ENDLABELEDITW = (0 - 176);
pub const TB_ADDBUTTONSW = (WM_USER + 68);
pub const WM_GETTEXTLENGTH = 0x000E;
pub const WM_SETREDRAW = 0x000B;
pub const WM_MEASUREITEM = 0x002C;
pub const WM_PARENTNOTIFY = 0x0210;
pub const MK_MBUTTON = 0x0010;
pub const WS_EX_NOPARENTNOTIFY = 0x00000004;
pub const ES_NUMBER = 0x2000;
pub const ES_UPPERCASE = 0x0008;
pub const ES_LOWERCASE = 0x0010;
pub const ES_PASSWORD = 0x0020;
pub const ES_WANTRETURN = 0x1000;
pub const LBS_NOINTEGRALHEIGHT = 0x0100;
pub const LB_GETTEXTLEN = 0x018A;
pub const LB_ERR = (-1);
pub const CB_ERR = (-1);
pub const CB_OKAY = 0;
pub const CB_FINDSTRINGEXACT = 0x0158;
pub const CB_GETTOPINDEX = 0x015B;
pub const CB_SETTOPINDEX = 0x015C;
pub const EN_MAXTEXT = 0x0501;
pub const EN_HSCROLL = 0x0601;
pub const EN_VSCROLL = 0x0602;
pub const EM_LINESCROLL = 0x00B6;
pub const EM_GETLINECOUNT = 0x00BA;
pub const EM_LINEINDEX = 0x00BB;
pub const EM_GETHANDLE = 0x00BD;
pub const EM_LINELENGTH = 0x00C1;
pub const EM_GETLINE = 0x00C4;
pub const EM_LINEFROMCHAR = 0x00C9;
pub const EM_EMPTYUNDOBUFFER = 0x00CD;
pub const EM_GETFIRSTVISIBLELINE = 0x00CE;
pub const EM_SETLIMITTEXT = EM_LIMITTEXT;
pub const ES_DISABLENOSCROLL = 0x00002000;
pub const UDS_WRAP = 0x0001;
pub const UDS_SETBUDDYINT = 0x0002;
pub const UDS_ALIGNRIGHT = 0x0004;
pub const UDS_ALIGNLEFT = 0x0008;
pub const UDS_AUTOBUDDY = 0x0010;
pub const UDS_ARROWKEYS = 0x0020;
pub const UDS_NOTHOUSANDS = 0x0080;
pub const UDM_SETRANGE = (WM_USER + 101);
pub const UDM_GETRANGE = (WM_USER + 102);
pub const UDM_SETPOS = (WM_USER + 103);
pub const UDM_GETPOS = (WM_USER + 104);
pub const UDN_DELTAPOS = (0 - 722);
pub const TVSIL_STATE = 2;
pub const TVIS_STATEIMAGEMASK = 0xF000;
pub const TVIF_STATE = 0x0008;
pub const TVM_SETITEMA = (TV_FIRST + 13);
pub const TVGN_FIRSTVISIBLE = 0x0005;
pub const TVM_GETVISIBLECOUNT = (TV_FIRST + 16);
pub const LVIS_STATEIMAGEMASK = 0xF000;
pub const HDN_FIRST = (0 - 300);
pub const HDN_ENDDRAG = (HDN_FIRST - 11);
pub const LVM_DELETECOLUMN = (LVM_FIRST + 28);
pub const LVM_GETITEMSTATE = (LVM_FIRST + 44);
pub const LVM_SETEXTENDEDLISTVIEWSTYLE = (LVM_FIRST + 54);
pub const LVM_GETEXTENDEDLISTVIEWSTYLE = (LVM_FIRST + 55);
pub const LVS_EX_CHECKBOXES = 0x00000004;
pub const LVS_EX_FULLROWSELECT = 0x00000020;
pub const TCN_SELCHANGING = (0 - 552);
pub const NM_CLICK = (0 - 2);
pub const SB_TOP = 6;
pub const SB_LEFT = 6;
pub const SB_BOTTOM = 7;
pub const SB_RIGHT = 7;
pub const SBS_SIZEBOX = 0x0008;
pub const SBS_SIZEGRIP = 0x0010;
pub const IDHELP = 9;
pub const STM_GETICON = 0x0171;
pub const ODT_MENU = 1;
pub const ODT_COMBOBOX = 3;
pub const ODT_STATIC = 5;
pub const ODA_FOCUS = 0x0004;
pub const WMSZ_LEFT = 1;
pub const WMSZ_RIGHT = 2;
pub const WMSZ_TOP = 3;
pub const WMSZ_BOTTOM = 6;
pub const WMSZ_BOTTOMRIGHT = 8;
pub const SW_MINIMIZE = 6;
pub const SW_SHOWMINIMIZED = 2;
pub const SW_SHOWMINNOACTIVE = 7;
pub const SW_MAXIMIZE = 3;
pub const SW_SHOWDEFAULT = 10;
pub const COLOR_INACTIVECAPTION = 3;
pub const COLOR_INACTIVECAPTIONTEXT = 19;
pub const COLOR_GRADIENTINACTIVECAPTION = 28;
pub const DT_END_ELLIPSIS = 0x00008000;
pub const DT_EDITCONTROL = 0x00002000;
pub const VARIABLE_PITCH = 2;
pub const FF_ROMAN = (1 << 4);
pub const FF_SWISS = (2 << 4);
pub const FF_MODERN = (3 << 4);
pub const FF_SCRIPT = (4 << 4);
pub const FF_DECORATIVE = (5 << 4);
pub const FW_DONTCARE = 0;
pub const FW_THIN = 100;
pub const FW_LIGHT = 300;
pub const FW_REGULAR = 400;
pub const FW_MEDIUM = 500;
pub const FW_SEMIBOLD = 600;
pub const FW_HEAVY = 900;
pub const OEM_CHARSET = 255;
pub const OUT_TT_PRECIS = 4;
pub const OUT_TT_ONLY_PRECIS = 7;
pub const CLIP_STROKE_PRECIS = 2;
pub const DRAFT_QUALITY = 1;
pub const PROOF_QUALITY = 2;
pub const NONANTIALIASED_QUALITY = 3;
pub const ANTIALIASED_QUALITY = 4;
pub const CLEARTYPE_QUALITY = 5;
pub const DRIVERVERSION = 0;
pub const TECHNOLOGY = 2;
pub const HORZSIZE = 4;
pub const VERTSIZE = 6;
pub const BITSPIXEL = 12;
pub const PLANES = 14;
pub const NUMCOLORS = 24;
pub const PHYSICALWIDTH = 110;
pub const PHYSICALHEIGHT = 111;
pub const PHYSICALOFFSETX = 112;
pub const PHYSICALOFFSETY = 113;
pub const ERROR = 0;
pub const NULLREGION = 1;
pub const SIMPLEREGION = 2;
pub const COMPLEXREGION = 3;
pub const CF_PRINTERFONTS = 0x00000002;
pub const CF_BOTH = 0x00000003;
pub const CF_USESTYLE = 0x00000080;
pub const CF_APPLY = 0x00000200;
pub const CF_ANSIONLY = 0x00000400;
pub const CF_NOVECTORFONTS = 0x00000800;
pub const CF_NOSIMULATIONS = 0x00001000;
pub const CF_LIMITSIZE = 0x00002000;
pub const CF_FIXEDPITCHONLY = 0x00004000;
pub const CF_FORCEFONTEXIST = 0x00010000;
pub const CF_SCALABLEONLY = 0x00020000;
pub const CF_TTONLY = 0x00040000;
pub const CF_NOFACESEL = 0x00080000;
pub const CF_SHOWHELP = 0x00000004;
pub const CF_ENABLEHOOK = 0x00000008;
pub const PD_ALLPAGES = 0x00000000;
pub const PD_SELECTION = 0x00000001;
pub const PD_PAGENUMS = 0x00000002;
pub const PD_NOSELECTION = 0x00000004;
pub const PD_NOPAGENUMS = 0x00000008;
pub const PD_COLLATE = 0x00000010;
pub const PD_PRINTTOFILE = 0x00000020;
pub const PD_PRINTSETUP = 0x00000040;
pub const PD_NOWARNING = 0x00000080;
pub const PD_RETURNDC = 0x00000100;
pub const PD_RETURNIC = 0x00000200;
pub const PD_RETURNDEFAULT = 0x00000400;
pub const PD_USEDEVMODECOPIES = 0x00040000;
pub const PD_USEDEVMODECOPIESANDCOLLATE = 0x00040000;
pub const PD_HIDEPRINTTOFILE = 0x00100000;
pub const PSD_DEFAULTMINMARGINS = 0x00000000;
pub const PSD_INWININIINTLMEASURE = 0x00000000;
pub const PSD_MINMARGINS = 0x00000001;
pub const PSD_MARGINS = 0x00000002;
pub const PSD_INTHOUSANDTHSOFINCHES = 0x00000004;
pub const PSD_INHUNDREDTHSOFMILLIMETERS = 0x00000008;
pub const PSD_DISABLEMARGINS = 0x00000010;
pub const PSD_DISABLEPRINTER = 0x00000020;
pub const PSD_NOWARNING = 0x00000080;
pub const PSD_DISABLEORIENTATION = 0x00000100;
pub const PSD_RETURNDEFAULT = 0x00000400;
pub const PSD_DISABLEPAPER = 0x00000200;
pub const TTS_ALWAYSTIP = 0x01;
pub const TTS_NOPREFIX = 0x02;
pub const TTM_ACTIVATE = (WM_USER + 1);
pub const TTM_UPDATETIPTEXTA = (WM_USER + 12);
pub const TB_PRESSBUTTON = (WM_USER + 3);
pub const RBBIM_BACKGROUND = 0x00000080;
pub const RBBIM_ID = 0x00000100;
pub const RBBIM_IDEALSIZE = 0x00000200;
pub const RBBIM_LPARAM = 0x00000400;
pub const RBBIM_HEADERSIZE = 0x00000800;
pub const RBBS_USECHEVRON = 0x00000200;
pub const RB_GETBANDINFOA = (WM_USER + 29);
pub const RB_MOVEBAND = (WM_USER + 39);
pub const RBN_FIRST = (0 - 831);
pub const RBN_HEIGHTCHANGE = (RBN_FIRST - 0);
pub const RBN_LAYOUTCHANGED = (RBN_FIRST - 2);
pub const RBN_BEGINDRAG = (RBN_FIRST - 4);
pub const RBN_ENDDRAG = (RBN_FIRST - 5);
pub const RBN_CHEVRONPUSHED = (RBN_FIRST - 10);
pub const RBNM_ID = 0x1;
pub const RBNM_STYLE = 0x2;
pub const RBNM_LPARAM = 0x4;
pub const RBHT_NOWHERE = 0x1;
pub const RBHT_CAPTION = 0x2;
pub const RBHT_CLIENT = 0x3;
pub const RBHT_GRABBER = 0x4;
pub const RBHT_CHEVRON = 0x8;
pub const RB_HITTEST = (WM_USER + 8);
pub const GWL_USERDATA = (-21);
pub const DWL_MSGRESULT = 0;
pub const WM_DROPFILES = 0x0233;
pub const GPTR = 0x0040;
pub const GHND = 0x0042;
pub const LMEM_FIXED = 0x0000;
pub const LMEM_MOVEABLE = 0x0002;
pub const LMEM_ZEROINIT = 0x0040;
pub const LPTR = 0x0040;
pub const LHND = 0x0042;
pub const LOCALE_USER_DEFAULT = 0x0400;
pub const LOCALE_SYSTEM_DEFAULT = 0x0800;
pub const DATE_SHORTDATE = 0x00000001;
pub const DATE_LONGDATE = 0x00000002;
pub const TIME_NOMINUTESORSECONDS = 0x00000001;
pub const TIME_NOSECONDS = 0x00000002;
pub const TIME_NOTIMEMARKER = 0x00000004;
pub const TIME_FORCE24HOURFORMAT = 0x00000008;
pub const CP_ACP = 0;
pub const CP_UTF8 = 65001;
pub const WM_SETTINGCHANGE = 0x001A;
pub const WM_CHARTOITEM = 0x002F;
pub const WM_NCCREATE = 0x0081;
pub const WM_DEADCHAR = 0x0103;
pub const WM_SYSDEADCHAR = 0x0107;
pub const WM_MENUCHAR = 0x0120;
pub const LB_FINDSTRING = 0x018F;
pub const LB_SELECTSTRING = 0x018C;
pub const LB_DIR = 0x018D;
pub const LB_FINDSTRINGEXACT = 0x01A2;
pub const LBS_OWNERDRAWVARIABLE = 0x0020;
pub const CB_DIR = 0x0145;
pub const CB_FINDSTRING = 0x014C;
pub const CB_SELECTSTRING = 0x014D;
pub const CBS_OWNERDRAWVARIABLE = 0x0020;
pub const CBS_HASSTRINGS = 0x0200;
pub const ERROR_ACCESS_DENIED = 5;
pub const ERROR_INVALID_PARAMETER = 87;
pub const ERROR_INVALID_HANDLE = 6;
pub const ERROR_MORE_DATA = 234;
pub const ERROR_NO_MORE_ITEMS = 259;
pub const REG_NONE = 0;
pub const REG_EXPAND_SZ = 2;
pub const REG_DWORD_LITTLE_ENDIAN = 4;
pub const REG_MULTI_SZ = 7;
pub const REG_OPTION_VOLATILE = 0x00000001;
pub const REG_CREATED_NEW_KEY = 0x00000001;
pub const REG_OPENED_EXISTING_KEY = 0x00000002;
pub const KEY_CREATE_SUB_KEY = 0x0004;
pub const KEY_ENUMERATE_SUB_KEYS = 0x0008;
pub const KEY_NOTIFY = 0x0010;
pub const KEY_CREATE_LINK = 0x0020;
pub const KEY_EXECUTE = 0x20019;
pub const ILC_COLORDDB = 0x00FE;
pub const MAX_PATH = 260;
pub const SB_SETTEXT = SB_SETTEXTA;
pub const SB_GETTEXT = SB_GETTEXTA;
// <<< genconsts
