/* The window of documents (class MDICLIENT): which child is the active one
 * and what the two that change are told, the next and the previous child,
 * the three keys, a maximised child handing its state on, and the caption of
 * each child drawn active in turn while the frame stays the active window. */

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

static HWND g_client;
static HWND g_doc[4];
/* What the documents heard, in order: a letter for the message and the
 * number of the document. */
static char g_log[256];

static int number_of(HWND w)
{
    for (int i = 0; i < 4; i++)
        if (g_doc[i] == w)
            return i + 1;
    return 0;
}

static void note(char what, HWND w)
{
    size_t n = strlen(g_log);
    if (n + 3 < sizeof g_log && number_of(w)) {
        g_log[n] = what;
        g_log[n + 1] = (char)('0' + number_of(w));
        g_log[n + 2] = 0;
    }
}

static LRESULT CALLBACK doc_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        /* known by its number before its creation returns */
        for (int i = 0; i < 4; i++)
            if (!g_doc[i]) {
                g_doc[i] = w;
                break;
            }
        break;
    case WM_NCACTIVATE:
        note(wp ? 'N' : 'n', w);
        break;
    case WM_CHILDACTIVATE:
        note('C', w);
        break;
    case WM_MDIACTIVATE:
        /* told once as the one left and once as the one made active */
        note((HWND)lp == w ? 'A' : 'a', w);
        break;
    default:
        break;
    }
    return DefMDIChildProcA(w, msg, wp, lp);
}

static LRESULT CALLBACK frame_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    return DefFrameProcA(w, g_client, msg, wp, lp);
}

static void key(unsigned vk, int ctrl, int shift)
{
    ween_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = WEEN_EV_KEY;
    ev.vk = vk;
    ev.ctrl = ctrl;
    ev.shift = shift;
    ween_headless_inject(ev);
}

static void mouse(ween_ev_kind kind, int x, int y)
{
    ween_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = kind;
    ev.x = x;
    ev.y = y;
    ev.button = 1;
    ween_headless_inject(ev);
}

/* The message loop of a program with documents. */
static void pump(void)
{
    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0)) {
        if (TranslateMDISysAccel(g_client, &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    ween_flush_paint();
}

static HWND active(void)
{
    return (HWND)SendMessageA(g_client, WM_MDIGETACTIVE, 0, 0);
}

static HWND make(const char *title, int x, int y)
{
    MDICREATESTRUCTA m;
    memset(&m, 0, sizeof m);
    m.szClass = "weendoc";
    m.szTitle = title;
    m.x = x;
    m.y = y;
    m.cx = 240;
    m.cy = 160;
    return (HWND)SendMessageA(g_client, WM_MDICREATE, 0, (LPARAM)&m);
}

static ween_color at(HWND top, int x, int y)
{
    return top->surface.px[y * top->surface.w + x];
}

/* The colour of the caption of `doc` near its left end, on the frame. */
static ween_color caption_of(HWND frame, HWND doc)
{
    RECT r, fr;
    GetWindowRect(doc, &r);
    GetWindowRect(frame, &fr);
    ween_flush_paint();
    /* right of its title, left of its buttons */
    return at(frame, r.left - fr.left + 160, r.top - fr.top + 8);
}

int main(void)
{
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = frame_proc;
    wc.lpszClassName = "weenframe";
    RegisterClassA(&wc);
    wc.lpfnWndProc = doc_proc;
    wc.lpszClassName = "weendoc";
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    RegisterClassA(&wc);

    HWND frame = CreateWindowExA(0, "weenframe", "frame",
                                 WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN |
                                     WS_VISIBLE,
                                 0, 0, 800, 600, NULL, NULL, NULL, NULL);
    CLIENTCREATESTRUCT ccs = { NULL, 1000 };
    g_client = CreateWindowExA(0, "MDICLIENT", "",
                               WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0,
                               0, 0, frame, NULL, NULL, &ccs);
    {
        RECT fr, cr;
        SendMessageA(frame, WM_SIZE, 0, 0);
        GetClientRect(frame, &fr);
        GetClientRect(g_client, &cr);
        CHECK(cr.right == fr.right && cr.bottom == fr.bottom,
              "DefFrameProc: the client fills the frame");
        ween_flush_paint();
        POINT o = { 5, 5 };
        ClientToScreen(g_client, &o);
        CHECK(at(frame, o.x - frame->x, o.y - frame->y) ==
                  GetSysColorBrush(COLOR_APPWORKSPACE)->color,
              "the client is the colour of the workspace");
    }

    /* ---- creating: each new child is the active one --------------------- */
    g_doc[0] = make("Book1", 10, 10);
    CHECK(g_doc[0] && GetParent(g_doc[0]) == g_client,
          "WM_MDICREATE makes a child of the client");
    CHECK((GetWindowLongA(g_doc[0], GWL_STYLE) &
           (WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX |
            WS_MAXIMIZEBOX)) ==
              (WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX |
               WS_MAXIMIZEBOX),
          "with the styles of a document");
    CHECK(GetWindowLongA(g_doc[0], GWL_ID) == 1000,
          "and the first id the client was given");
    CHECK(active() == g_doc[0], "the first child is the active one");
    CHECK(!strcmp(g_log, "C1N1A1"),
          "it hears WM_CHILDACTIVATE, WM_NCACTIVATE, WM_MDIACTIVATE");
    g_log[0] = 0;
    g_doc[1] = make("Book2", 60, 50);
    CHECK(active() == g_doc[1] && GetWindow(g_client, GW_CHILD) == g_doc[1],
          "a new child becomes active, above the others");
    CHECK(!strcmp(g_log, "n1a1C2N2A2"),
          "the one left is told first, then the new one");
    CHECK(GetFocus() == g_doc[1], "the keyboard follows");
    g_doc[2] = CreateMDIWindowA("weendoc", "Book3",
                                WS_VISIBLE | WS_CAPTION | WS_SYSMENU |
                                    WS_THICKFRAME | WS_MINIMIZEBOX |
                                    WS_MAXIMIZEBOX | WS_CLIPSIBLINGS,
                                110, 90, 240, 160, g_client, NULL, 0);
    CHECK(active() == g_doc[2], "CreateMDIWindow does the same");
    g_doc[3] = make("Book4", 160, 130);
    CHECK(GetWindowLongA(g_doc[3], GWL_ID) == 1003, "the ids go up by one");

    /* ---- 4.5: the captions, and the frame stays active ------------------ */
    {
        ween_color on = caption_of(frame, g_doc[3]);
        ween_color off = caption_of(frame, g_doc[0]);
        ween_color frame_caption = at(frame, 40, 10);
        CHECK(on != off, "only the active child has an active caption");
        g_log[0] = 0;
        SendMessageA(g_client, WM_MDIACTIVATE, (WPARAM)g_doc[0], 0);
        CHECK(active() == g_doc[0], "WM_MDIACTIVATE makes a child active");
        CHECK(!strcmp(g_log, "n4a4C1N1A1"), "the messages in their order");
        CHECK(caption_of(frame, g_doc[0]) == on &&
                  caption_of(frame, g_doc[3]) == off,
              "the captions change places");
        CHECK(GetActiveWindow() == frame && at(frame, 40, 10) == frame_caption,
              "the frame stays the active window, its caption active");
        g_log[0] = 0;
        SendMessageA(g_client, WM_MDIACTIVATE, (WPARAM)g_doc[0], 0);
        CHECK(g_log[0] == 0, "activating the active child says nothing");
    }

    /* ---- the order: next sends the active one to the back --------------- */
    /* the stacking order is now 1 4 3 2 (the Window menu of Excel 2000:
     * 82 -> 84 -> 83 -> 81 -> 82, and back 84 -> 82 -> 81) */
    SendMessageA(g_client, WM_MDINEXT, 0, 0);
    CHECK(active() == g_doc[3], "next: the one under the active child");
    SendMessageA(g_client, WM_MDINEXT, 0, 0);
    CHECK(active() == g_doc[2], "and the one under that");
    SendMessageA(g_client, WM_MDINEXT, 0, 0);
    SendMessageA(g_client, WM_MDINEXT, 0, 0);
    CHECK(active() == g_doc[0], "round to the first again");
    SendMessageA(g_client, WM_MDINEXT, 0, 1);
    CHECK(active() == g_doc[1], "previous: the last one comes to the front");
    SendMessageA(g_client, WM_MDINEXT, 0, 1);
    CHECK(active() == g_doc[2], "and the last one again");

    /* the keys, through TranslateMDISysAccel */
    SendMessageA(g_client, WM_MDIACTIVATE, (WPARAM)g_doc[0], 0);
    {
        HWND under = GetWindow(g_doc[0], GW_HWNDNEXT);
        HWND last = GetWindow(g_doc[0], GW_HWNDLAST);
        key(VK_F6, 1, 0);
        pump();
        CHECK(active() == under, "Ctrl+F6 goes to the next child");
        CHECK(GetWindow(g_client, GW_HWNDLAST) == g_doc[0] ||
                  GetWindow(under, GW_HWNDLAST) == g_doc[0],
              "and sends the one it left to the back");
        key(VK_F6, 1, 1);
        pump();
        CHECK(active() == g_doc[0], "Ctrl+Shift+F6 comes back");
        key(VK_TAB, 1, 0);
        pump();
        CHECK(active() == under, "Ctrl+Tab is Ctrl+F6");
        key(VK_F6, 0, 0);
        pump();
        CHECK(active() == under, "F6 alone is not for the client");
        (void)last;
    }

    /* a press on a child makes it active */
    {
        RECT r, fr;
        HWND target = g_doc[0] == active() ? g_doc[1] : g_doc[0];
        SendMessageA(g_client, WM_MDIACTIVATE, (WPARAM)g_doc[3], 0);
        target = g_doc[0];
        GetWindowRect(target, &r);
        GetWindowRect(frame, &fr);
        /* its top left corner shows: every other child is further right
         * and down */
        mouse(WEEN_EV_MOUSE_DOWN, r.left - fr.left + 12, r.top - fr.top + 40);
        mouse(WEEN_EV_MOUSE_UP, r.left - fr.left + 12, r.top - fr.top + 40);
        pump();
        CHECK(active() == target, "a press in a child makes it active");
    }

    /* ---- maximised: the state goes with the active child ---------------- */
    {
        BOOL zoomed = FALSE;
        RECT cr, dr;
        SendMessageA(g_client, WM_MDIMAXIMIZE, (WPARAM)g_doc[0], 0);
        SendMessageA(g_client, WM_MDIGETACTIVE, 0, (LPARAM)&zoomed);
        GetClientRect(g_client, &cr);
        GetClientRect(g_doc[0], &dr);
        CHECK(zoomed && IsZoomed(g_doc[0]) && dr.right == cr.right &&
                  dr.bottom == cr.bottom,
              "WM_MDIMAXIMIZE: the child covers the client");
        SendMessageA(g_client, WM_MDIACTIVATE, (WPARAM)g_doc[1], 0);
        CHECK(IsZoomed(g_doc[1]) && !IsZoomed(g_doc[0]),
              "another child made active is maximised in its place");
        CHECK(g_doc[0]->x == 10 && g_doc[0]->y == 10 && g_doc[0]->w == 240,
              "and the first one is where it was");
        {
            HWND fresh = make("Book5", 20, 20);
            CHECK(active() == fresh && IsZoomed(fresh) && !IsZoomed(g_doc[1]),
                  "a new child of a maximised one is maximised");
            /* Ctrl+F4 closes the active child: the next becomes active, and
             * maximised */
            key(VK_F4, 1, 0);
            pump();
            CHECK(!IsWindow(fresh), "Ctrl+F4 closes the active child");
            CHECK(active() == g_doc[1] && IsZoomed(g_doc[1]),
                  "the next one becomes active, maximised as it was");
        }
        SendMessageA(g_client, WM_MDIRESTORE, (WPARAM)g_doc[1], 0);
        SendMessageA(g_client, WM_MDIGETACTIVE, 0, (LPARAM)&zoomed);
        CHECK(!zoomed && !IsZoomed(g_doc[1]) && g_doc[1]->x == 60,
              "WM_MDIRESTORE puts it back");
    }

    /* ---- an icon is left for the next window ---------------------------- */
    {
        HWND was = active();
        HWND under = GetWindow(was, GW_HWNDNEXT);
        SendMessageA(was, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        CHECK(IsIconic(was) && active() == under,
              "minimised, the active child gives way to the next one");
        ween_color on = caption_of(frame, under);
        CHECK(caption_of(frame, was) != on, "the icon is drawn inactive");
        SendMessageA(was, WM_SYSCOMMAND, SC_RESTORE, 0);
        CHECK(!IsIconic(was) && active() == was,
              "restored, it is the active one again");
        ShowWindow(was, SW_MINIMIZE);
        CHECK(IsIconic(was) && active() == under,
              "minimised by ShowWindow, it gives way the same");
        MoveWindow(was, 300, 300, was->w, was->h, TRUE);
        SendMessageA(g_client, WM_MDIICONARRANGE, 0, 0);
        {
            RECT cr;
            GetClientRect(g_client, &cr);
            CHECK(was->x == 0 && was->y == cr.bottom - 24,
                  "WM_MDIICONARRANGE puts an icon back in its row");
        }
        ShowWindow(was, SW_RESTORE);
    }

    /* ---- a child made maximised over a maximised one --------------------- */
    {
        HWND was = active();
        HWND made;
        ShowWindow(was, SW_MAXIMIZE);
        made = CreateWindowExA(WS_EX_MDICHILD, "weendoc", "Book9",
                               WS_CHILD | WS_VISIBLE | WS_CAPTION | WS_SYSMENU |
                                   WS_THICKFRAME | WS_MAXIMIZE,
                               0, 0, 200, 120, g_client, NULL, NULL, NULL);
        CHECK(made && active() == made && IsZoomed(made) && !IsZoomed(was),
              "a child made maximised restores the maximised one before it");
        DestroyWindow(made);
        ShowWindow(active(), SW_RESTORE);
    }

    /* ---- a caption without buttons: its ramp runs to its end ------------ */
    {
        HWND doc = active();
        LONG style = GetWindowLongA(doc, GWL_STYLE);
        RECT r, fr;
        int y, right;
        ween_color near_end, at_end;
        GetWindowRect(doc, &r);
        GetWindowRect(frame, &fr);
        y = r.top - fr.top + 8;
        right = r.right - fr.left - 4; /* past the last column of the caption */
        ween_flush_paint();
        CHECK(at(frame, right - 60, y) != at(frame, right - 20, y),
              "the three buttons stand on the caption");
        SetWindowLongA(doc, GWL_STYLE,
                       style & ~(WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX));
        SetWindowPos(doc, NULL, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
        ween_flush_paint();
        near_end = at(frame, right - 40, y);
        at_end = at(frame, right - 1, y);
        CHECK(near_end != at_end &&
                  at(frame, right - 2, y) != at(frame, right - 30, y),
              "without WS_SYSMENU the ramp is still running at the end");
        SetWindowLongA(doc, GWL_STYLE, style);
        SetWindowPos(doc, NULL, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    }

    /* ---- destroying: the next one becomes active ------------------------ */
    {
        HWND was = active();
        HWND under = GetWindow(was, GW_HWNDNEXT);
        g_log[0] = 0;
        SendMessageA(g_client, WM_MDIDESTROY, (WPARAM)was, 0);
        CHECK(!IsWindow(was) && active() == under,
              "WM_MDIDESTROY: the next child becomes active");
        was = active();
        under = GetWindow(was, GW_HWNDNEXT);
        SendMessageA(was, WM_CLOSE, 0, 0);
        CHECK(!IsWindow(was) && active() == under,
              "WM_CLOSE on a child goes the same way");
        /* a child that is not the active one goes without a change */
        was = active();
        under = GetWindow(was, GW_HWNDNEXT);
        SendMessageA(g_client, WM_MDIDESTROY, (WPARAM)under, 0);
        CHECK(active() == was, "a child that is not active leaves it alone");
        SendMessageA(g_client, WM_MDIDESTROY, (WPARAM)was, 0);
        CHECK(active() == NULL && GetWindow(g_client, GW_CHILD) == NULL,
              "the last one gone, no child is active");
    }

    DestroyWindow(frame);
    return g_failures ? 1 : 0;
}
