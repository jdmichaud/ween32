/* A window manager that will not give a window the size it asked for.
 *
 * A tiling one never does: i3 hands a window its tile, in a split, a tabbed
 * or a stacked container, and its fullscreen is the screen less nothing at
 * all. X tells the window in a ConfigureNotify, which the X11 backend turns
 * into a WEEN_EV_RESIZE; the window has to take that size and lay itself out
 * again, as a Windows program does when a person drags its frame. Not doing
 * so draws the right and the bottom of the window past its edge -- the three
 * caption buttons, the status bar, the sizing grip -- where nobody sees them.
 *
 * The backend here is the headless one made to keep the X11 backend's
 * contract: no `maximize` hook, so a maximised window is only asked for at
 * the size of the screen and the window manager decides, and a resize that
 * is answered. The events come in through the backend's own next_event,
 * which is the way X11's come in. */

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

static WPARAM g_size_kind = 99;
static int g_size_w, g_size_h, g_sizes;

/* Whether the last frame sent to the screen covered the whole window. */
static int shown_whole(HWND wnd)
{
    RECT d;
    ween_headless_last_damage(&d);
    return d.left <= 0 && d.top <= 0 && d.right >= wnd->surface.w &&
           d.bottom >= wnd->surface.h;
}

/* Changes a corner of the window, so that the last frame sent is a small
 * one. */
static void show_a_corner(HWND wnd)
{
    RECT corner = {0, 0, 4, 4};
    InvalidateRect(wnd, &corner, TRUE);
    UpdateWindow(wnd);
}

static LRESULT CALLBACK host_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SIZE:
        g_size_kind = wp;
        g_size_w = LOWORD(lp);
        g_size_h = HIWORD(lp);
        g_sizes++;
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/* What the X11 backend does with a ConfigureNotify: the window is now that
 * size on the screen, and the program is told so. */
static void wm_imposes(HWND wnd, int w, int h)
{
    ween_event ev;
    ween_headless_set_window_size(w, h);
    memset(&ev, 0, sizeof(ev));
    ev.win = wnd->backend_win; /* X names the window it configured */
    ev.kind = WEEN_EV_RESIZE;
    ev.x = w;
    ev.y = h;
    ween_headless_inject(ev);
}

static void pump(void)
{
    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0))
        DispatchMessageA(&msg);
}

int main(void)
{
    setenv("WEEN32_DPI", "96", 1);
    ween_backend x11_like = *ween_backend_headless();
    x11_like.maximize = NULL;
    x11_like.work_area = NULL;
    x11_like.resize_is_answered = 1;
    ween_active_backend = &x11_like;

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = host_proc;
    wc.lpszClassName = "weenwmsize";
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    RegisterClassA(&wc);

    HWND wnd = CreateWindowExA(0, "weenwmsize", "tiled", WS_OVERLAPPEDWINDOW,
                               0, 0, 640, 480, NULL, NULL, NULL, NULL);
    ShowWindow(wnd, SW_SHOWMAXIMIZED);
    RECT r;
    GetWindowRect(wnd, &r);
    CHECK(IsZoomed(wnd) && r.right - r.left == 1024 && r.bottom - r.top == 768,
          "without a maximize hook a maximised window asks for the screen");

    /* i3 gives it a tile instead: a split of the screen, under a tab bar */
    wm_imposes(wnd, 700, 520);
    pump();
    GetWindowRect(wnd, &r);
    CHECK(r.right - r.left == 700 && r.bottom - r.top == 520,
          "a maximised window takes the size the window manager gave");
    CHECK(wnd->surface.w == 700 && wnd->surface.h == 520,
          "and it is drawn at that size");
    const ween_surface *shown = ween_headless_surface();
    CHECK(shown && shown->w == 700 && shown->h == 520,
          "which is the size of the frame that reaches the screen");
    RECT cr;
    GetClientRect(wnd, &cr);
    CHECK(g_size_kind == SIZE_MAXIMIZED && g_size_w == cr.right &&
              g_size_h == cr.bottom && cr.right > 0 && cr.right < 700,
          "WM_SIZE tells the program, with the client size");
    CHECK(IsZoomed(wnd), "the window is still maximised");

    /* the same while a menu is up: its loop reads the events, and X says a
     * window's new size only once */
    {
        HMENU menu = CreatePopupMenu();
        AppendMenuA(menu, MF_STRING, 1, "Item");
        wm_imposes(wnd, 900, 600);
        ween_event esc;
        memset(&esc, 0, sizeof(esc));
        esc.kind = WEEN_EV_KEY;
        esc.vk = VK_ESCAPE;
        ween_headless_inject(esc);
        int before = g_sizes;
        TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_RETURNCMD, 10, 30, 0, wnd,
                       NULL);
        GetWindowRect(wnd, &r);
        CHECK(r.right - r.left == 900 && r.bottom - r.top == 600 &&
                  g_sizes == before + 1,
              "a new size that comes while a menu is up is not lost");
        DestroyMenu(menu);
        pump();
    }

    /* restored, it asks for its own size again, and a tiling window manager
     * keeps it in its tile: the window follows that as well */
    SendMessageA(wnd, WM_SYSCOMMAND, SC_RESTORE, 0);
    CHECK(!IsZoomed(wnd), "SC_RESTORE restores");
    wm_imposes(wnd, 900, 600);
    pump();
    GetWindowRect(wnd, &r);
    CHECK(r.right - r.left == 900 && r.bottom - r.top == 600 &&
              g_size_kind == SIZE_RESTORED,
          "a restored window takes the size the window manager gave");

    /* a window without a sizing border keeps the size it was made at: the
     * backend centres it in whatever it is given */
    HWND fixed = CreateWindowExA(0, "weenwmsize", "fixed",
                                 WS_POPUP | WS_CAPTION | WS_SYSMENU |
                                     WS_VISIBLE,
                                 0, 0, 300, 200, NULL, NULL, NULL, NULL);
    wm_imposes(fixed, 500, 400);
    pump();
    GetWindowRect(fixed, &r);
    CHECK(r.right - r.left == 300 && r.bottom - r.top == 200,
          "a window of a fixed size keeps it");

    /* A window manager that puts a window up tells it where it is, and the
     * X11 backend drops the exposes that come with that notice: the size it
     * announces is taken to be drawn anyway. A window of a fixed size takes
     * no size, so the notice itself must have it drawn again, whole. Without
     * that a dialog put up by a reparenting window manager stayed blank
     * until something else damaged it. */
    {
        show_a_corner(fixed);
        pump();
        CHECK(!shown_whole(fixed), "(a small change sends a small frame)");
        wm_imposes(fixed, 300, 200);
        pump();
        CHECK(shown_whole(fixed),
              "a notice of geometry has a window of a fixed size shown again");
        show_a_corner(wnd);
        pump();
        CHECK(!shown_whole(wnd), "(a small change sends a small frame)");
        wm_imposes(wnd, 900, 600);
        pump();
        CHECK(shown_whole(wnd),
              "and a sizeable one told the size it already has");
    }

    if (g_failures)
        printf("%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}
