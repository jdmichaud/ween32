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

/* The caption, as the frame painted it. */
static unsigned long caption_sum(HWND wnd)
{
    unsigned long sum = 0;
    ween_flush_paint();
    for (int y = 4; y < 20; y++)
        for (int x = 4; x < 120; x++)
            sum = sum * 31 +
                  (wnd->surface.px[(size_t)y * wnd->surface.w + x] & 0xffffff);
    return sum;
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

    DestroyWindow(wide);
    DestroyWindow(ansi);

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("wide_test: all passed\n");
    return 0;
}
