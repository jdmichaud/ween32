/* WM_CAPTURECHANGED: the window that loses the mouse is told.
 *
 * A control that starts a drag takes the capture and ends the drag when the
 * button comes up. If something else takes the pointer in between -- another
 * window, or a menu opened from the keyboard while the button is held -- the
 * button-up goes elsewhere, and without this message the control goes on
 * dragging with no button held. Windows sends it from every change of
 * capture, its own menu loop and caption tracking included; so must ween32. */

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

enum { NWATCH = 4 };

/* What each watched window was told, and what GetCapture said meanwhile. */
static HWND g_watched[NWATCH];
static int g_changed[NWATCH];
static HWND g_new_holder[NWATCH];
static HWND g_capture_then[NWATCH];

static int watch_index(HWND wnd)
{
    for (int i = 0; i < NWATCH; i++)
        if (g_watched[i] == wnd)
            return i;
    return -1;
}

static LRESULT CALLBACK watch_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_CAPTURECHANGED) {
        int i = watch_index(wnd);
        if (i >= 0) {
            g_changed[i]++;
            g_new_holder[i] = (HWND)lp;
            g_capture_then[i] = GetCapture();
        }
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

static void reset(void)
{
    memset(g_changed, 0, sizeof g_changed);
    memset(g_new_holder, 0, sizeof g_new_holder);
    memset(g_capture_then, 0, sizeof g_capture_then);
}

static void inject(ween_ev_kind kind, int x, int y, unsigned vk, int alt)
{
    ween_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = kind;
    ev.x = x;
    ev.y = y;
    ev.button = 1;
    ev.vk = vk;
    ev.alt = alt;
    ween_headless_inject(ev);
}

/* A drag that puts up a popup which never takes the activation -- the tip
 * of a column being sized -- and the pointer positions it hears after. */
static int g_drag_x[4];
static int g_drag_n;
static HWND g_drag_tip;

static LRESULT CALLBACK drag_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_LBUTTONDOWN || msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP) {
        if (g_drag_n < 4)
            g_drag_x[g_drag_n++] = (short)LOWORD(lp);
        if (msg == WM_LBUTTONDOWN) {
            SetCapture(wnd);
            g_drag_tip = CreateWindowExA(WS_EX_TOOLWINDOW, "weencapture", "",
                                         WS_POPUP, 300, 20, 60, 17, wnd, NULL,
                                         NULL, NULL);
            ShowWindow(g_drag_tip, SW_SHOWNOACTIVATE);
        } else if (msg == WM_LBUTTONUP) {
            ReleaseCapture();
        }
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

static void run_loop(void)
{
    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    ween_unquit_scripted();
}

int main(void)
{
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = watch_proc;
    wc.lpszClassName = "weencapture";
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    RegisterClassA(&wc);

    HMENU bar = CreateMenu();
    HMENU file = CreatePopupMenu();
    AppendMenuA(file, MF_STRING, 100, "&New");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)file, "&File");

    HWND top = CreateWindowExA(0, "weencapture", "capture",
                               WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               0, 0, 300, 200, NULL, bar, NULL, NULL);
    HWND a = CreateWindowExA(0, "weencapture", "", WS_CHILD | WS_VISIBLE, 10,
                             10, 60, 40, top, NULL, NULL, NULL);
    HWND b = CreateWindowExA(0, "weencapture", "", WS_CHILD | WS_VISIBLE, 100,
                             10, 60, 40, top, NULL, NULL, NULL);
    HWND button = CreateWindowExA(0, "BUTTON", "Push",
                                  WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 10,
                                  80, 75, 23, top, NULL, NULL, NULL);
    g_watched[0] = top;
    g_watched[1] = a;
    g_watched[2] = b;
    CHECK(top && a && b && button, "a frame with a menu and two windows");
    UpdateWindow(top);

    /* ---- one window takes it from another ---- */
    reset();
    SetCapture(a);
    CHECK(g_changed[1] == 0, "taking a free capture tells nobody");
    CHECK(SetCapture(b) == a, "SetCapture answers the previous holder");
    CHECK(g_changed[1] == 1, "the window that lost it is told");
    CHECK(g_new_holder[1] == b, "and lParam names the new holder");
    CHECK(g_capture_then[1] == b, "which GetCapture already answers");
    CHECK(g_changed[2] == 0, "the new holder is told nothing");

    reset();
    SetCapture(b);
    CHECK(g_changed[2] == 0, "taking the capture one holds already: no message");

    reset();
    ReleaseCapture();
    CHECK(g_changed[2] == 1 && g_new_holder[2] == NULL,
          "ReleaseCapture tells the holder, with no new one");
    CHECK(GetCapture() == NULL, "and nobody holds it");
    reset();
    ReleaseCapture();
    CHECK(g_changed[2] == 0, "releasing a capture nobody holds tells nobody");

    /* ---- a button takes it, as the library's own controls do ---- */
    reset();
    SetCapture(a);
    SendMessageA(button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
    CHECK(GetCapture() == button, "a pressed button holds the pointer");
    CHECK(g_changed[1] == 1 && g_new_holder[1] == button,
          "and the window it took it from is told");
    SetCapture(b);
    CHECK(!(SendMessageA(button, BM_GETSTATE, 0, 0) & BST_PUSHED),
          "a held button that loses the pointer comes back up");
    ReleaseCapture();

    /* ---- a menu opened by a press on the bar ---- */
    {
        int frame = ween_frame_width(top);
        int bar_y = frame + ween_caption_height(top);
        reset();
        SetCapture(a);
        inject(WEEN_EV_MOUSE_DOWN, frame + 4, bar_y + 5, 0, 0); /* on "File" */
        inject(WEEN_EV_KEY, 0, 0, VK_ESCAPE, 0);
        inject(WEEN_EV_KEY, 0, 0, VK_ESCAPE, 0);
        run_loop();
        CHECK(g_changed[1] == 1, "a menu opening takes the capture from a drag");
        CHECK(g_new_holder[1] == top, "for the window that owns the menu");
        CHECK(g_changed[0] == 1 && g_new_holder[0] == NULL,
              "which is told in turn when the menu lets go");
        CHECK(GetCapture() == NULL, "and nobody holds it afterwards");
    }

    /* ---- and by Alt and a letter, with the button still held ---- */
    reset();
    SetCapture(a);
    inject(WEEN_EV_KEY, 0, 0, 'F', 1);
    inject(WEEN_EV_KEY, 0, 0, VK_ESCAPE, 0);
    inject(WEEN_EV_KEY, 0, 0, VK_ESCAPE, 0);
    run_loop();
    CHECK(g_changed[1] == 1 && g_new_holder[1] == top,
          "a menu opened from the keyboard takes it too");

    /* ---- TrackPopupMenu ---- */
    reset();
    SetCapture(b);
    inject(WEEN_EV_KEY, 0, 0, VK_ESCAPE, 0);
    TrackPopupMenu(file, TPM_LEFTALIGN | TPM_RETURNCMD, 0, 0, 0, top, NULL);
    CHECK(g_changed[2] == 1 && g_new_holder[2] == top,
          "a popup menu takes it from whoever held it");

    /* ---- the caption's own loop ---- */
    reset();
    SetCapture(a);
    {
        int frame = ween_frame_width(top);
        inject(WEEN_EV_MOUSE_DOWN, 280 - 4 - frame, frame + 8, 0, 0);
        inject(WEEN_EV_MOUSE_UP, 10, 100, 0, 0); /* off the box: no close */
        run_loop();
    }
    CHECK(g_changed[1] == 1 && g_new_holder[1] == top,
          "holding a caption button takes the capture for the frame");
    CHECK(!top->destroyed, "the release off the box closed nothing");

    /* ---- a holder going away ---- */
    reset();
    SetCapture(b);
    DestroyWindow(b);
    CHECK(g_changed[2] == 1 && g_new_holder[2] == NULL,
          "a window destroyed with the capture is told it has let go");
    CHECK(GetCapture() == NULL, "and nobody holds it");

    DestroyWindow(top);

    /* ---- a popup put up during a drag moves nothing (the frame above,
     * a popup itself, is gone: it would take the pointer) ---- */
    {
        WNDCLASSA dc;
        memset(&dc, 0, sizeof(dc));
        dc.lpfnWndProc = drag_proc;
        dc.lpszClassName = "weendrag";
        RegisterClassA(&dc);
        HWND big = CreateWindowExA(0, "weencapture", "big",
                                   WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL,
                                   NULL, NULL, NULL);
        HWND pad = CreateWindowExA(0, "weendrag", "", WS_CHILD | WS_VISIBLE,
                                   10, 10, 200, 100, big, NULL, NULL, NULL);
        ShowWindow(big, SW_SHOWMAXIMIZED);
        UpdateWindow(big);
        g_drag_n = 0;
        inject(WEEN_EV_MOUSE_DOWN, 50, 60, 0, 0);
        inject(WEEN_EV_MOUSE_MOVE, 60, 60, 0, 0);
        inject(WEEN_EV_MOUSE_UP, 70, 60, 0, 0);
        run_loop();
        CHECK(g_drag_n == 3 && g_drag_x[1] - g_drag_x[0] == 10 &&
                  g_drag_x[2] - g_drag_x[0] == 20,
              "the pointer keeps its place after a popup is put up");
        DestroyWindow(g_drag_tip);
        DestroyWindow(pad);
        DestroyWindow(big);
    }

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("capture_test: all passed\n");
    return 0;
}
