/* The z-order of child windows, as win32 keeps it: one order, the first child
 * at the top, that GetWindow, SetWindowPos, the hit test and painting all
 * follow. A click goes to the top child under it unless that child lets it
 * through (HTTRANSPARENT: a group box, a label without SS_NOTIFY); a child
 * with WS_CLIPSIBLINGS paints only where no sibling above it is, and one
 * without paints over them. */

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

static HWND g_clicked;

/* A child that fills itself with the colour in its user data and says when
 * it is clicked. */
static LRESULT CALLBACK colour_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_LBUTTONDOWN) {
        g_clicked = w;
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        RECT r;
        HDC dc = BeginPaint(w, &ps);
        HBRUSH b = CreateSolidBrush((COLORREF)GetWindowLongPtrA(w, GWLP_USERDATA));
        GetClientRect(w, &r);
        FillRect(dc, &r, b);
        DeleteObject(b);
        EndPaint(w, &ps);
        return 0;
    }
    return DefWindowProcA(w, msg, wp, lp);
}

static LRESULT CALLBACK host_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_LBUTTONDOWN) {
        g_clicked = w;
        return 0;
    }
    return DefWindowProcA(w, msg, wp, lp);
}

static void pump(void)
{
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

/* Which window a press at (x, y) of the host lands on. */
static HWND click(HWND host, int x, int y)
{
    ween_event ev;
    g_clicked = NULL;
    memset(&ev, 0, sizeof(ev));
    ev.kind = WEEN_EV_MOUSE_DOWN;
    ev.button = 1;
    ev.win = host->backend_win;
    ev.x = x;
    ev.y = y;
    ween_headless_inject(ev);
    pump();
    ev.kind = WEEN_EV_MOUSE_UP;
    ween_headless_inject(ev);
    pump();
    return g_clicked;
}

static HWND colour(HWND host, COLORREF c, DWORD style, int x, int y, int w,
                   int h)
{
    HWND wnd = CreateWindowExA(0, "zcolour", "", WS_CHILD | WS_VISIBLE | style,
                               x, y, w, h, host, NULL, NULL, NULL);
    SetWindowLongPtrA(wnd, GWLP_USERDATA, (LONG_PTR)c);
    return wnd;
}

static unsigned pixel(HWND host, int x, int y)
{
    const ween_surface *s;
    InvalidateRect(host, NULL, TRUE);
    UpdateWindow(host);
    s = ween_headless_surface();
    return s ? s->px[(long)y * s->w + x] : 0xdeadbeef;
}

int main(void)
{
    WNDCLASSA wc;
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = host_proc;
    wc.lpszClassName = "zhost";
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    RegisterClassA(&wc);
    wc.lpfnWndProc = colour_proc;
    wc.lpszClassName = "zcolour";
    wc.hbrBackground = NULL;
    RegisterClassA(&wc);

    HWND host = CreateWindowExA(0, "zhost", "", WS_POPUP | WS_VISIBLE, 0, 0, 200,
                                120, NULL, NULL, NULL, NULL);

    /* ---- one order -------------------------------------------------- */
    HWND a = colour(host, RGB(255, 0, 0), 0, 10, 10, 60, 40);
    HWND b = colour(host, RGB(0, 0, 255), 0, 40, 30, 60, 40);
    CHECK(GetWindow(host, GW_CHILD) == a && GetWindow(a, GW_HWNDNEXT) == b,
          "GetWindow walks from the first child made, the top");
    CHECK(click(host, 50, 40) == a, "a click where two overlap goes to the top one");
    CHECK(click(host, 90, 60) == b, "and where only the lower is, to it");
    unsigned red = pixel(host, 15, 15), blue = pixel(host, 95, 65);
    CHECK(red != blue, "the two are painted");
    CHECK(pixel(host, 50, 40) == blue,
          "without WS_CLIPSIBLINGS the lower one paints over the top one");
    SetWindowLongA(b, GWL_STYLE, GetWindowLongA(b, GWL_STYLE) | WS_CLIPSIBLINGS);
    CHECK(pixel(host, 50, 40) == red,
          "with WS_CLIPSIBLINGS it leaves the top one alone");
    CHECK(pixel(host, 95, 65) == blue && pixel(host, 45, 65) == blue &&
              pixel(host, 80, 35) == blue,
          "and paints all of itself around it");
    SetWindowPos(b, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    CHECK(GetWindow(host, GW_CHILD) == b, "HWND_TOP puts a child first");
    CHECK(click(host, 50, 40) == b, "and the hit test follows it");
    CHECK(pixel(host, 50, 40) == red,
          "the one now below, without WS_CLIPSIBLINGS, paints over it");
    SetWindowLongA(a, GWL_STYLE, GetWindowLongA(a, GWL_STYLE) | WS_CLIPSIBLINGS);
    CHECK(pixel(host, 50, 40) == blue && pixel(host, 15, 15) == red,
          "the one now below clips itself to what the top one leaves");
    ShowWindow(b, SW_HIDE);
    CHECK(pixel(host, 50, 40) == red && click(host, 50, 40) == a,
          "a hidden sibling neither clips nor takes clicks");
    DestroyWindow(a);
    DestroyWindow(b);

    /* ---- letting the mouse through ------------------------------------ */
    HWND group = CreateWindowExA(0, "BUTTON", "Group", WS_CHILD | WS_VISIBLE |
                                 BS_GROUPBOX, 5, 5, 150, 100, host, NULL, NULL,
                                 NULL);
    HWND label = CreateWindowExA(0, "STATIC", "Label", WS_CHILD | WS_VISIBLE, 20,
                                 20, 60, 30, host, NULL, NULL, NULL);
    HWND told = CreateWindowExA(0, "STATIC", "Told", WS_CHILD | WS_VISIBLE |
                                SS_NOTIFY, 90, 20, 50, 30, host, NULL, NULL,
                                NULL);
    HWND under = colour(host, RGB(0, 128, 0), 0, 10, 15, 140, 80);
    CHECK(SendMessageA(group, WM_NCHITTEST, 0, 0) == HTTRANSPARENT,
          "a group box answers HTTRANSPARENT");
    CHECK(SendMessageA(label, WM_NCHITTEST, 0, 0) == HTTRANSPARENT &&
              SendMessageA(told, WM_NCHITTEST, 0, 0) == HTCLIENT,
          "a label does, unless it has SS_NOTIFY");
    CHECK(click(host, 30, 70) == under,
          "a click through the group box above reaches the window below");
    CHECK(click(host, 30, 30) == under, "and one through a label");
    CHECK(click(host, 100, 30) != under, "a label with SS_NOTIFY keeps it");
    CHECK(click(host, 180, 110) == host, "outside them all it goes to the host");
    (void)told;

    DestroyWindow(host);
    printf("%s (%d failures)\n", g_failures ? "FAILED" : "passed", g_failures);
    return g_failures ? 1 : 0;
}
