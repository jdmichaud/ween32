/* A press of the left button, before it is delivered: the parents are told
 * (WM_PARENTNOTIFY), the window of documents makes the document pressed the
 * active one, and the window pressed is asked whether the press is kept
 * (WM_MOUSEACTIVATE). The order and the answers are those Windows 2000 gave
 * to tools/vm/mactprobe.c (tools/vm/mactprobe.txt). */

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

static HWND g_frame, g_client, g_doc[2], g_pane[2];
/* What the pane of a document answers when the press found its document not
 * the active one; 0 leaves the answer to DefWindowProc. */
static LRESULT g_answer;
static int g_was_active[2];
/* What was heard, in order: a letter for the message, then a for the first
 * document or its pane, b for the second, f for the frame. */
static char g_log[256];
static POINT g_told; /* the point of the last WM_PARENTNOTIFY a document heard */
static HWND g_active_when_asked;
static int g_button_when_active; /* the left button, as a document became active */

static void note(char what, char who)
{
    size_t n = strlen(g_log);
    if (n + 4 < sizeof g_log) {
        g_log[n] = what;
        g_log[n + 1] = who;
        g_log[n + 2] = ' ';
        g_log[n + 3] = 0;
    }
}

static HWND active(void)
{
    return (HWND)SendMessageA(g_client, WM_MDIGETACTIVE, 0, 0);
}

static LRESULT CALLBACK pane_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    int own = w == g_pane[1];
    switch (msg) {
    case WM_MOUSEACTIVATE:
        note('M', own ? 'b' : 'a');
        g_active_when_asked = active();
        if (g_answer && !g_was_active[own])
            return g_answer;
        break;
    case WM_LBUTTONDOWN:
        note('D', own ? 'b' : 'a');
        break;
    case WM_LBUTTONUP:
        note('U', own ? 'b' : 'a');
        break;
    default:
        break;
    }
    return DefWindowProcA(w, msg, wp, lp);
}

static LRESULT CALLBACK doc_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    int own = w == g_doc[1];
    switch (msg) {
    case WM_PARENTNOTIFY:
        if (LOWORD(wp) == WM_LBUTTONDOWN) {
            /* still as it was before the press: the client has not heard */
            g_was_active[own] = active() == w;
            g_told.x = (short)LOWORD(lp);
            g_told.y = (short)HIWORD(lp);
            note('P', own ? 'b' : 'a');
        }
        break;
    case WM_MDIACTIVATE:
        if ((HWND)lp == w) {
            note('A', own ? 'b' : 'a');
            g_button_when_active = GetKeyState(VK_LBUTTON) < 0;
        }
        break;
    default:
        break;
    }
    return DefMDIChildProcA(w, msg, wp, lp);
}

static LRESULT CALLBACK frame_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PARENTNOTIFY && LOWORD(wp) == WM_LBUTTONDOWN)
        note('P', 'f');
    return DefFrameProcA(w, g_client, msg, wp, lp);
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

static void pump(void)
{
    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    ween_flush_paint();
}

/* A press and a release at `x`, `y` of the client area of `w`. */
static void click(HWND w, int x, int y)
{
    POINT p = { x, y };
    ClientToScreen(w, &p);
    g_log[0] = 0;
    mouse(WEEN_EV_MOUSE_DOWN, p.x - g_frame->x, p.y - g_frame->y);
    mouse(WEEN_EV_MOUSE_UP, p.x - g_frame->x, p.y - g_frame->y);
    pump();
}

int main(void)
{
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = frame_proc;
    wc.lpszClassName = "mactframe";
    RegisterClassA(&wc);
    wc.lpfnWndProc = doc_proc;
    wc.lpszClassName = "mactdoc";
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    RegisterClassA(&wc);
    wc.lpfnWndProc = pane_proc;
    wc.lpszClassName = "mactpane";
    RegisterClassA(&wc);

    g_frame = CreateWindowExA(0, "mactframe", "frame",
                              WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN |
                                  WS_VISIBLE,
                              0, 0, 600, 420, NULL, NULL, NULL, NULL);
    CLIENTCREATESTRUCT ccs = { NULL, 1000 };
    g_client = CreateWindowExA(0, "MDICLIENT", "",
                               WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0,
                               0, 0, g_frame, NULL, NULL, &ccs);
    SendMessageA(g_frame, WM_SIZE, 0, 0);
    for (int i = 0; i < 2; i++) {
        g_doc[i] = CreateMDIWindowA("mactdoc", i ? "B" : "A",
                                    WS_VISIBLE | WS_CAPTION | WS_SYSMENU |
                                        WS_THICKFRAME | WS_CLIPSIBLINGS,
                                    10 + 260 * i, 10, 250, 200, g_client, NULL,
                                    0);
        g_pane[i] = CreateWindowExA(0, "mactpane", "", WS_CHILD | WS_VISIBLE,
                                    0, 0, 240, 170, g_doc[i], NULL, NULL,
                                    NULL);
    }
    pump();
    CHECK(active() == g_doc[1], "the document made last is the active one");

    /* ---- a press in a document that is not the active one --------------- */
    click(g_pane[0], 30, 40);
    CHECK(!strcmp(g_log, "Pa Aa Pf Ma Da Ua "),
          "the document is told, becomes active, the frame is told, the pane "
          "is asked, then the press");
    CHECK(!g_was_active[0],
          "the document told of the press is not the active one yet");
    CHECK(g_active_when_asked == g_doc[0],
          "and it is when the pane is asked");
    CHECK(g_button_when_active,
          "GetKeyState: the left button is down while the press activates");
    CHECK(g_told.x == 30 && g_told.y == 40,
          "WM_PARENTNOTIFY carries the point in the client area of the parent");

    /* ---- every press asks, not only the one that activates -------------- */
    click(g_pane[0], 30, 40);
    CHECK(!strcmp(g_log, "Pa Pf Ma Da Ua "),
          "a press in the active document asks too");
    CHECK(g_was_active[0], "its document was the active one");

    /* ---- what DefWindowProc answers ------------------------------------- */
    CHECK(SendMessageA(g_pane[0], WM_MOUSEACTIVATE, (WPARAM)g_frame,
                       MAKELPARAM(HTCLIENT, WM_LBUTTONDOWN)) == MA_ACTIVATE,
          "DefWindowProc: a client area activates and keeps the press");
    CHECK(SendMessageA(g_doc[0], WM_MOUSEACTIVATE, (WPARAM)g_frame,
                       MAKELPARAM(HTCAPTION, WM_LBUTTONDOWN)) == MA_NOACTIVATE,
          "DefWindowProc: MA_NOACTIVATE on a caption");

    /* ---- the answers that eat the press --------------------------------- */
    g_answer = MA_ACTIVATEANDEAT;
    click(g_pane[1], 30, 40);
    CHECK(!strcmp(g_log, "Pb Ab Pf Mb Ub "),
          "MA_ACTIVATEANDEAT: active, the press not delivered, the release is");
    CHECK(active() == g_doc[1], "the document is the active one all the same");
    click(g_pane[1], 30, 40);
    CHECK(!strcmp(g_log, "Pb Pf Mb Db Ub "),
          "the next press in it is delivered");
    g_answer = MA_NOACTIVATEANDEAT;
    click(g_pane[0], 30, 40);
    CHECK(!strcmp(g_log, "Pa Aa Pf Ma Ua "),
          "MA_NOACTIVATEANDEAT eats it too");
    g_answer = MA_NOACTIVATE;
    click(g_pane[1], 30, 40);
    CHECK(!strcmp(g_log, "Pb Ab Pf Mb Db Ub "),
          "MA_NOACTIVATE keeps the press; the document was active already");
    g_answer = 0;

    /* ---- a child that tells nobody -------------------------------------- */
    SetWindowLongA(g_pane[0], GWL_EXSTYLE,
                   GetWindowLongA(g_pane[0], GWL_EXSTYLE) |
                       WS_EX_NOPARENTNOTIFY);
    click(g_pane[0], 30, 40);
    CHECK(!strcmp(g_log, "Aa Ma Da Ua "),
          "WS_EX_NOPARENTNOTIFY: no parent is told; the document still "
          "becomes active");

    /* ---- a window that holds the pointer hears the press as it is ------- */
    SetCapture(g_pane[0]);
    click(g_pane[1], 30, 40);
    CHECK(!strcmp(g_log, "Da Ua ") && active() == g_doc[0],
          "with the pointer held, nobody is told and nothing is asked");
    ReleaseCapture();

    /* ---- activated without the mouse: the button is up ------------------ */
    SendMessageA(g_client, WM_MDIACTIVATE, (WPARAM)g_doc[1], 0);
    CHECK(active() == g_doc[1] && !g_button_when_active,
          "GetKeyState: the button is up when a message activates");

    /* ---- the buttons in the whole state of the keyboard ----------------- */
    {
        BYTE keys[256];
        GetKeyboardState(keys);
        CHECK(!(keys[VK_LBUTTON] & 0x80), "GetKeyboardState: the button is up");
        keys[VK_LBUTTON] = 0x80;
        SetKeyboardState(keys);
        CHECK(GetKeyState(VK_LBUTTON) < 0 && GetKeyState(VK_RBUTTON) >= 0,
              "SetKeyboardState puts a button down for GetKeyState");
        keys[VK_LBUTTON] = 0;
        SetKeyboardState(keys);
        CHECK(GetKeyState(VK_LBUTTON) >= 0, "and lets it go");
    }

    DestroyWindow(g_frame);
    return g_failures ? 1 : 0;
}
