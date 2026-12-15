/* PeekMessage: GetMessage that does not wait.
 *
 * What a program with idle work does -- a recalculation that yields between
 * steps, an animation -- is ask whether anything is waiting and get on with
 * its own work when nothing is. So the answer has to come at once, the
 * message has to stay in the queue when PM_NOREMOVE says so, and the input
 * a script injects has to be found by it as GetMessage finds it. */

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

static int g_paints; /* of the child: the tree under it is ween32's affair */
static HWND g_kid;

static LRESULT CALLBACK proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        BeginPaint(wnd, &ps);
        if (wnd == g_kid)
            g_paints++;
        EndPaint(wnd, &ps);
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

static void drain(void)
{
    MSG m;
    while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
        ;
}

int main(void)
{
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = proc;
    wc.lpszClassName = "weenpeek";
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    RegisterClassA(&wc);

    HWND top = CreateWindowExA(0, "weenpeek", "peek", WS_POPUP | WS_VISIBLE, 0,
                               0, 200, 100, NULL, NULL, NULL, NULL);
    HWND kid = CreateWindowExA(0, "weenpeek", "", WS_CHILD | WS_VISIBLE, 10,
                               10, 50, 30, top, NULL, NULL, NULL);
    HWND other = CreateWindowExA(0, "weenpeek", "other", WS_POPUP | WS_VISIBLE,
                                 300, 0, 100, 100, NULL, NULL, NULL, NULL);
    CHECK(top && kid && other, "three windows");
    g_kid = kid;
    drain();

    MSG m;
    memset(&m, 0, sizeof m);
    CHECK(!PeekMessageA(&m, NULL, 0, 0, PM_REMOVE), "an empty queue answers 0");
    CHECK(!PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE), "with either flag");

    /* ---- seen, and then taken ---- */
    PostMessageA(top, WM_USER + 1, 7, 8);
    CHECK(PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE) && m.hwnd == top &&
              m.message == WM_USER + 1 && m.wParam == 7 && m.lParam == 8,
          "a posted message is seen with PM_NOREMOVE");
    memset(&m, 0, sizeof m);
    CHECK(PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE) && m.message == WM_USER + 1,
          "and is still there to be seen again");
    memset(&m, 0, sizeof m);
    CHECK(PeekMessageA(&m, NULL, 0, 0, PM_REMOVE) && m.message == WM_USER + 1,
          "PM_REMOVE takes it");
    CHECK(!PeekMessageA(&m, NULL, 0, 0, PM_REMOVE), "and then it is gone");

    /* ---- the filters ---- */
    PostMessageA(top, WM_USER + 1, 1, 0);
    PostMessageA(other, WM_USER + 2, 2, 0);
    PostMessageA(kid, WM_USER + 3, 3, 0);
    CHECK(PeekMessageA(&m, NULL, WM_USER + 2, WM_USER + 3, PM_REMOVE) &&
              m.wParam == 2,
          "a range skips what is outside it");
    CHECK(PeekMessageA(&m, top, 0, 0, PM_NOREMOVE) && m.wParam == 1,
          "a window filter takes the window's own");
    CHECK(PeekMessageA(&m, top, WM_USER + 3, WM_USER + 3, PM_REMOVE) &&
              m.hwnd == kid,
          "and its children's");
    CHECK(PeekMessageA(&m, NULL, 0, 0, PM_REMOVE) && m.wParam == 1,
          "taking from the middle keeps the rest in order");
    CHECK(!PeekMessageA(&m, other, 0, 0, PM_REMOVE),
          "a window with nothing queued answers 0");
    PostMessageA(top, WM_USER + 4, 0, 0);
    CHECK(!PeekMessageA(&m, (HWND)-1, 0, 0, PM_REMOVE),
          "(HWND)-1 takes only what was posted to no window");
    drain();

    /* ---- a message for a window gone is not handed out ---- */
    {
        HWND gone = CreateWindowExA(0, "weenpeek", "", WS_CHILD, 0, 0, 5, 5,
                                    top, NULL, NULL, NULL);
        drain();
        PostMessageA(gone, WM_USER + 5, 0, 0);
        PostMessageA(top, WM_USER + 6, 0, 0);
        DestroyWindow(gone);
        CHECK(PeekMessageA(&m, NULL, 0, 0, PM_REMOVE) &&
                  m.message == WM_USER + 6,
              "a destroyed window's message is skipped");
        drain();
    }

    /* ---- the script is the queue ---- */
    {
        ween_event ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = WEEN_EV_KEY;
        ev.vk = 'A';
        ev.ch = 'a';
        SetFocus(kid);
        drain();
        ween_headless_inject(ev);
        CHECK(PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE) &&
                  m.message == WM_KEYDOWN && m.hwnd == kid && m.wParam == 'A',
              "a scripted key is found without waiting");
        CHECK(PeekMessageA(&m, NULL, 0, 0, PM_REMOVE) && m.message == WM_KEYDOWN,
              "and taken");
        CHECK(!PeekMessageA(&m, NULL, 0, 0, PM_REMOVE),
              "the end of the script is an empty queue");
    }

    /* ---- a timer comes due ---- */
    {
        ween_event ev;
        memset(&ev, 0, sizeof ev);
        SetTimer(top, 1, 100, NULL);
        CHECK(!PeekMessageA(&m, NULL, 0, 0, PM_REMOVE), "no timer before its time");
        ev.kind = WEEN_EV_TIME;
        ev.x = 100;
        ween_headless_inject(ev);
        CHECK(PeekMessageA(&m, NULL, 0, 0, PM_REMOVE) && m.message == WM_TIMER &&
                  m.wParam == 1,
              "and WM_TIMER once the clock reaches it");
        KillTimer(top, 1);
        drain();
    }

    /* ---- an idle peek paints ---- */
    g_paints = 0;
    InvalidateRect(kid, NULL, FALSE);
    CHECK(!PeekMessageA(&m, NULL, 0, 0, PM_REMOVE) && g_paints == 1,
          "what waited to be painted is painted before 0 comes back");

    /* ---- WM_QUIT ---- */
    PostQuitMessage(3);
    CHECK(PeekMessageA(&m, top, 0, 0, PM_NOREMOVE) && m.message == WM_QUIT &&
              m.wParam == 3,
          "WM_QUIT is seen whatever window is asked for");
    CHECK(PeekMessageA(&m, NULL, 0, 0, PM_REMOVE) && m.message == WM_QUIT,
          "and taken");
    CHECK(!PeekMessageA(&m, NULL, 0, 0, PM_REMOVE), "once");

    DestroyWindow(other);
    DestroyWindow(top);
    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("peek_test: all passed\n");
    return 0;
}
