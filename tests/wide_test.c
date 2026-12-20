/* Unicode windows: the W forms of classes, windows, window text and
 * messages, and the conversions between a Unicode window and an ANSI one
 * (src/wide.c; docs of Exzel, phase 0, item 7a).
 *
 * The text is the euro sign, which code page 1252 has (0x80), and the Greek
 * capital omega, which it has not: a Unicode window keeps both, an ANSI one
 * keeps the euro sign and turns the omega into a question mark, as Windows
 * does. */

#define _POSIX_C_SOURCE 200112L /* setenv */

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

static const WCHAR title[] = { 0x20AC, ' ', 0x03A9, 0 }; /* "€ Ω" */
static const WCHAR wide_class[] = { 'W', 'i', 'd', 'e', 0 };

static int wide_eq(const WCHAR *a, const WCHAR *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* What the last message of each kind brought. */
static WCHAR g_created[16];
static WCHAR g_wchar;
static WCHAR g_wset[16];
static char g_aset[16];
static unsigned g_achar;

static LRESULT CALLBACK wide_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        const CREATESTRUCTW *cs = (const CREATESTRUCTW *)lp;
        int n = 0;
        while (cs->lpszName[n] && n < 15)
            g_created[n] = cs->lpszName[n], n++;
        g_created[n] = 0;
        return 0;
    }
    case WM_CHAR:
        g_wchar = (WCHAR)wp;
        return 0;
    case WM_SETTEXT: {
        const WCHAR *t = (const WCHAR *)lp;
        int n = 0;
        while (t[n] && n < 15)
            g_wset[n] = t[n], n++;
        g_wset[n] = 0;
        break;
    }
    default:
        break;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

static LRESULT CALLBACK ansi_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CHAR:
        g_achar = (unsigned)wp;
        return 0;
    case WM_SETTEXT:
        strncpy(g_aset, (const char *)lp, sizeof g_aset - 1);
        break;
    default:
        break;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

static WNDPROC g_old;
static int g_subclass_saw;

/* An ANSI procedure put over a Unicode window, which hands on what it does
 * not want. */
static LRESULT CALLBACK ansi_subclass(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_CHAR)
        g_subclass_saw = (int)wp;
    return CallWindowProcA(g_old, wnd, msg, wp, lp);
}

/* ---- a dialog template in memory ---- */

static WORD g_tmpl[256];
static int g_at;

static void put(WORD w) { g_tmpl[g_at++] = w; }
static void put_d(DWORD d)
{
    put((WORD)(d & 0xffff));
    put((WORD)(d >> 16));
}
static void put_s(const WCHAR *t)
{
    while (*t)
        put(*t++);
    put(0);
}

/* A box titled "€ Ω" holding an edit with "€x" in it, id 10, and a control
 * of the Unicode class with "Ω", id 11. */
static const DLGTEMPLATE *make_template(void)
{
    static const WCHAR edit_text[] = { 0x20AC, 'x', 0 };
    static const WCHAR omega[] = { 0x03A9, 0 };
    g_at = 0;
    put_d(WS_POPUP | WS_CAPTION);
    put_d(0);
    put(2);
    put(0), put(0), put(100), put(60);
    put(0); /* no menu */
    put(0); /* the dialog class */
    put_s(title);
    if (g_at & 1)
        put(0);
    put_d(WS_CHILD | WS_VISIBLE);
    put_d(0);
    put(4), put(4), put(60), put(12);
    put(10);
    put(0xFFFF), put(0x0081); /* EDIT */
    put_s(edit_text);
    put(0);
    if (g_at & 1)
        put(0);
    put_d(WS_CHILD | WS_VISIBLE);
    put_d(0);
    put(4), put(20), put(60), put(12);
    put(11);
    put_s(wide_class);
    put_s(omega);
    put(0);
    return (const DLGTEMPLATE *)g_tmpl;
}

static UINT g_init_msg;
static int g_init_unicode_text;

static INT_PTR CALLBACK wide_dlgproc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)wp;
    (void)lp;
    if (msg == WM_INITDIALOG) {
        WCHAR t[8];
        g_init_msg = msg;
        /* asked in the W form, as a Unicode dialog procedure would */
        g_init_unicode_text =
            GetWindowTextW(dlg, t, 8) == 3 && t[2] == 0x03A9;
        return TRUE;
    }
    return FALSE;
}

static INT_PTR CALLBACK ansi_dlgproc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)dlg;
    (void)wp;
    (void)lp;
    return msg == WM_INITDIALOG;
}

/* Rows of the frame, as it painted them: the caption is rows 4 to 19, the
 * menu bar the nineteen under it. */
static unsigned long rows_sum(HWND wnd, int top, int bottom)
{
    unsigned long sum = 0;
    ween_flush_paint();
    for (int y = top; y < bottom; y++)
        for (int x = 4; x < 120; x++)
            sum = sum * 31 +
                  (wnd->surface.px[(size_t)y * wnd->surface.w + x] & 0xffffff);
    return sum;
}

static unsigned long caption_sum(HWND wnd)
{
    return rows_sum(wnd, 4, 20);
}

int main(void)
{
    HINSTANCE inst = GetModuleHandleA(NULL);
    WNDCLASSW wc;
    WNDCLASSA ac;
    HWND wide, ansi, list, edit;
    WCHAR wbuf[32];
    char abuf[32];
    MSG msg;

    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wide_proc;
    wc.hInstance = inst;
    wc.lpszClassName = wide_class;
    CHECK(RegisterClassW(&wc) != 0, "RegisterClassW registers a class");
    memset(&ac, 0, sizeof ac);
    ac.lpfnWndProc = ansi_proc;
    ac.hInstance = inst;
    ac.lpszClassName = "Ansi";
    CHECK(RegisterClassA(&ac) != 0, "and RegisterClassA one beside it");

    /* ---- a Unicode window ---- */
    wide = CreateWindowExW(0, wide_class, title, WS_OVERLAPPEDWINDOW, 0, 0,
                           300, 200, NULL, NULL, inst, NULL);
    CHECK(wide != NULL, "CreateWindowExW makes a window of a W class");
    CHECK(IsWindowUnicode(wide), "and it is a Unicode window");
    CHECK(wide_eq(g_created, title),
          "WM_CREATE hands it the name in UTF-16, omega and all");
    CHECK(GetWindowTextW(wide, wbuf, 32) == 3 && wide_eq(wbuf, title),
          "GetWindowTextW reads the title back unchanged");
    CHECK(GetWindowTextLengthW(wide) == 3 && GetWindowTextLengthA(wide) == 3,
          "the text is three characters long in both forms");
    CHECK(GetWindowTextA(wide, abuf, 32) == 3 && !strcmp(abuf, "\x80 ?"),
          "GetWindowTextA reads the euro sign as 0x80 and the omega as ?");
    CHECK(GetWindowTextW(wide, wbuf, 2) == 1 && wbuf[0] == 0x20AC && !wbuf[1],
          "GetWindowTextW stops at the room it is given");
    CHECK(GetClassNameW(wide, wbuf, 32) == 4 && wide_eq(wbuf, wide_class),
          "GetClassNameW reads the class name back");

    SetWindowTextA(wide, "\x80" "5");
    CHECK(g_wset[0] == 0x20AC && g_wset[1] == '5' && !g_wset[2],
          "SetWindowTextA reaches a Unicode window as UTF-16");

    SendMessageA(wide, WM_CHAR, 0x80, 0);
    CHECK(g_wchar == 0x20AC, "WM_CHAR sent in code page 1252 arrives as U+20AC");
    SendMessageW(wide, WM_CHAR, 0x03A9, 0);
    CHECK(g_wchar == 0x03A9, "and one sent in UTF-16 arrives as it is");

    /* ---- an ANSI window ---- */
    ansi = CreateWindowExA(0, "Ansi", "x", WS_OVERLAPPEDWINDOW, 0, 0, 300,
                           200, NULL, NULL, inst, NULL);
    CHECK(ansi && !IsWindowUnicode(ansi), "a window of an A class is ANSI");
    SetWindowTextW(ansi, title);
    CHECK(!strcmp(g_aset, "\x80 ?"),
          "SetWindowTextW reaches it in code page 1252, the omega lost");
    CHECK(GetWindowTextW(ansi, wbuf, 32) == 3 && wbuf[0] == 0x20AC &&
              wbuf[2] == '?',
          "and GetWindowTextW reads back what it kept");
    SendMessageW(ansi, WM_CHAR, 0x20AC, 0);
    CHECK(g_achar == 0x80, "WM_CHAR in UTF-16 arrives in code page 1252");
    SendMessageW(ansi, WM_CHAR, 0x03A9, 0);
    CHECK(g_achar == '?', "and a character it has no byte for as ?");

    /* ---- the queue ---- */
    PostMessageA(wide, WM_CHAR, 0x80, 0);
    CHECK(PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE) && msg.message == WM_CHAR &&
              msg.wParam == 0x20AC,
          "a character posted in code page 1252 comes out of PeekMessageW in UTF-16");
    PostMessageW(wide, WM_CHAR, 0x03A9, 0);
    CHECK(PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE) && msg.wParam == '?',
          "one posted in UTF-16 comes out of PeekMessageA as ?");
    PostMessageW(wide, WM_CHAR, 0x03A9, 0);
    g_wchar = 0;
    if (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
    CHECK(g_wchar == 0x03A9, "DispatchMessageW hands it on unchanged");

    /* ---- subclassing ---- */
    g_old = (WNDPROC)SetWindowLongPtrA(wide, GWLP_WNDPROC,
                                       (LONG_PTR)ansi_subclass);
    CHECK(g_old == wide_proc && !IsWindowUnicode(wide),
          "an A procedure put over a Unicode window makes it ANSI");
    SendMessageW(wide, WM_CHAR, 0x20AC, 0);
    CHECK(g_subclass_saw == 0x80 && g_wchar == 0x20AC,
          "the A procedure sees 0x80, and CallWindowProcA hands U+20AC on");
    SetWindowLongPtrA(wide, GWLP_WNDPROC, (LONG_PTR)g_old);
    CHECK(IsWindowUnicode(wide),
          "putting the W procedure back makes it Unicode again");
    SetWindowTextW(wide, title);
    CHECK(GetWindowTextW(wide, wbuf, 32) == 3 && wide_eq(wbuf, title),
          "and its text keeps the omega");

    /* ---- the caption ---- */
    {
        static const WCHAR omega[] = { 'A', 0x03A9, 0 };
        unsigned long with_omega, with_mark;
        SetWindowTextW(wide, omega);
        ShowWindow(wide, SW_SHOW);
        with_omega = caption_sum(wide);
        SetWindowTextA(wide, "A?");
        with_mark = caption_sum(wide);
        CHECK(with_omega != with_mark,
              "the caption of a Unicode window draws the omega, not a ?");
    }

    /* ---- menus ---- */
    {
        HMENU bar = CreateMenu(), sub = CreatePopupMenu();
        static const WCHAR sub_text[] = { '&', 0x03A9, 0 };
        unsigned long with_omega, with_mark;
        CHECK(AppendMenuW(sub, MF_STRING, 7, title) &&
                  AppendMenuA(sub, MF_STRING, 8, "\x80" "5"),
              "AppendMenuW and AppendMenuA add items");
        CHECK(GetMenuStringW(sub, 7, wbuf, 32, MF_BYCOMMAND) == 3 &&
                  wide_eq(wbuf, title),
              "GetMenuStringW reads an item back unchanged");
        CHECK(GetMenuStringA(sub, 7, abuf, 32, MF_BYCOMMAND) == 3 &&
                  !strcmp(abuf, "\x80 ?"),
              "GetMenuStringA reads it in code page 1252");
        CHECK(GetMenuStringW(sub, 1, wbuf, 32, MF_BYPOSITION) == 2 &&
                  wbuf[0] == 0x20AC,
              "an item added in code page 1252 reads back in UTF-16");
        CHECK(ModifyMenuW(sub, 8, MF_BYCOMMAND | MF_STRING, 8, sub_text) &&
                  GetMenuStringW(sub, 8, wbuf, 32, MF_BYCOMMAND) == 2 &&
                  wbuf[1] == 0x03A9,
              "ModifyMenuW changes an item's text");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)sub, sub_text);
        SetMenu(wide, bar);
        ween_damage_all(wide);
        with_omega = rows_sum(wide, 23, 42);
        ModifyMenuA(bar, 0, MF_BYPOSITION | MF_STRING, 0, "&?");
        ween_damage_all(wide);
        with_mark = rows_sum(wide, 23, 42);
        CHECK(with_omega != with_mark,
              "the menu bar draws the omega, not a ?");
    }

    /* ---- dialogs ---- */
    {
        HWND dlg = CreateDialogIndirectParamW(inst, make_template(), NULL,
                                              wide_dlgproc, 0);
        HWND custom;
        CHECK(dlg && IsWindowUnicode(dlg), "CreateDialogIndirectParamW makes a Unicode dialog");
        CHECK(g_init_msg == WM_INITDIALOG && g_init_unicode_text,
              "its procedure is handed WM_INITDIALOG and reads the title in UTF-16");
        CHECK(GetWindowTextW(dlg, wbuf, 32) == 3 && wide_eq(wbuf, title),
              "the frame keeps the title of the template, omega and all");
        CHECK(GetDlgItemTextW(dlg, 10, wbuf, 32) == 2 && wbuf[0] == 0x20AC,
              "an edit of the template has the euro sign");
        custom = GetDlgItem(dlg, 11);
        CHECK(custom && IsWindowUnicode(custom) &&
                  GetWindowTextW(custom, wbuf, 32) == 1 && wbuf[0] == 0x03A9,
              "a control of a Unicode class keeps the omega of the template");
        DestroyWindow(dlg);

        dlg = CreateDialogIndirectParamA(inst, make_template(), NULL,
                                         ansi_dlgproc, 0);
        CHECK(dlg && !IsWindowUnicode(dlg), "CreateDialogIndirectParamA makes an ANSI one");
        CHECK(GetWindowTextA(dlg, abuf, 32) == 3 && !strcmp(abuf, "\x80 ?"),
              "whose title reads the euro sign as 0x80 (it was 0xAC) and the omega as ?");
        CHECK(GetDlgItemTextA(dlg, 10, abuf, 32) == 2 &&
                  (unsigned char)abuf[0] == 0x80,
              "and so does its edit");
        DestroyWindow(dlg);
    }

    /* ---- the controls, which are ANSI ---- */
    list = CreateWindowExW(0, (const WCHAR[]){ 'L', 'I', 'S', 'T', 'B', 'O',
                                               'X', 0 },
                           NULL, WS_CHILD | LBS_HASSTRINGS, 0, 0, 100, 100,
                           ansi, (HMENU)1, inst, NULL);
    CHECK(list && !IsWindowUnicode(list), "a list box made by its W name is ANSI");
    {
        static const WCHAR euro[] = { 0x20AC, 'u', 'r', 'o', 0 };
        SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)euro);
        CHECK(SendMessageW(list, LB_GETTEXT, 0, (LPARAM)wbuf) == 4 &&
                  wide_eq(wbuf, euro),
              "LB_ADDSTRING and LB_GETTEXT in UTF-16 keep the euro sign");
        CHECK(SendMessageA(list, LB_GETTEXT, 0, (LPARAM)abuf) == 4 &&
                  !strcmp(abuf, "\x80uro"),
              "and LB_GETTEXT in code page 1252 reads it as 0x80");
    }
    edit = CreateWindowExA(0, "EDIT", "", WS_CHILD, 0, 0, 100, 20, ansi,
                           (HMENU)2, inst, NULL);
    SetWindowTextW(edit, title);
    CHECK(GetWindowTextW(edit, wbuf, 32) == 3 && wbuf[0] == 0x20AC,
          "an edit control set in UTF-16 reads back the euro sign");
    memset(wbuf, 0, sizeof wbuf);
    wbuf[0] = 31;
    CHECK(SendMessageW(edit, EM_GETLINE, 0, (LPARAM)wbuf) == 3 &&
              wbuf[0] == 0x20AC && wbuf[1] == ' ',
          "EM_GETLINE in UTF-16 copies the line");

    /* ---- fonts ---- */
    {
        static const WCHAR arial[] = { 'A', 'r', 'i', 'a', 'l', 0 };
        HDC dc = GetDC(ansi);
        TEXTMETRICA ta;
        TEXTMETRICW tw;
        SIZE sa, sw;
        HFONT fa = CreateFontA(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, 0, 0, 0, 0,
                               0, "Arial");
        HFONT fw = CreateFontW(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, 0, 0, 0, 0,
                               0, arial);
        SelectObject(dc, fa);
        GetTextMetricsA(dc, &ta);
        GetTextExtentPoint32A(dc, "hello", 5, &sa);
        SelectObject(dc, fw);
        GetTextMetricsW(dc, &tw);
        GetTextExtentPoint32A(dc, "hello", 5, &sw);
        CHECK(tw.tmHeight == ta.tmHeight && tw.tmAscent == ta.tmAscent &&
                  tw.tmAveCharWidth == ta.tmAveCharWidth && sa.cx == sw.cx,
              "CreateFontW and GetTextMetricsW give the font the A calls give");
        SelectObject(dc, GetStockObject(SYSTEM_FONT));
        DeleteObject(fa);
        DeleteObject(fw);
        ReleaseDC(ansi, dc);
    }

    /* ---- a list view and its W messages ---- */
    {
        static const WCHAR lv_class[] = { 'S', 'y', 's', 'L', 'i', 's', 't',
                                          'V', 'i', 'e', 'w', '3', '2', 0 };
        static const WCHAR head[] = { 'N', 'a', 'm', 'e', 0 };
        static const WCHAR cell[] = { 0x20AC, '1', 0 };
        HWND lv = CreateWindowExW(0, lv_class, NULL, WS_CHILD | LVS_REPORT,
                                  0, 0, 200, 100, ansi, (HMENU)3, inst, NULL);
        LVCOLUMNW col;
        LVITEMW item;
        WCHAR got[16];
        memset(&col, 0, sizeof col);
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.cx = 80;
        col.pszText = (LPWSTR)head;
        CHECK(lv && SendMessageW(lv, LVM_INSERTCOLUMNW, 0, (LPARAM)&col) == 0,
              "LVM_INSERTCOLUMNW adds a column");
        memset(&item, 0, sizeof item);
        item.mask = LVIF_TEXT;
        item.pszText = (LPWSTR)cell;
        CHECK(SendMessageW(lv, LVM_INSERTITEMW, 0, (LPARAM)&item) == 0,
              "LVM_INSERTITEMW adds a row");
        memset(&item, 0, sizeof item);
        item.pszText = got;
        item.cchTextMax = 16;
        CHECK(SendMessageW(lv, LVM_GETITEMTEXTW, 0, (LPARAM)&item) == 2 &&
                  got[0] == 0x20AC && got[1] == '1',
              "LVM_GETITEMTEXTW reads its text back in UTF-16");
        DestroyWindow(lv);
    }

    CHECK(GetCommandLineW() && GetCommandLineW()[0],
          "GetCommandLineW gives the command line");

    CHECK(LoadCursorW(NULL, MAKEINTRESOURCEW(32512)) ==
              LoadCursorA(NULL, MAKEINTRESOURCEA(32512)),
          "LoadCursorW gives the stock arrow LoadCursorA gives");

    DestroyWindow(wide);
    DestroyWindow(ansi);

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("wide_test: all passed\n");
    return 0;
}
