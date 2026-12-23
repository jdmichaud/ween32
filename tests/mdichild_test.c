/* A child window with a caption: the window of a document inside the frame
 * of its program. It has the frame of a top-level window of the same style
 * and size, drawn where it stands in its parent; it is moved by its caption
 * and sized by its edges, by the mouse and by the keyboard, inside its
 * parent and clipped by it; and a press anywhere in it raises it above its
 * siblings. */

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

static int g_least; /* the least width the document allows, 0: the default */
static int g_presses, g_press_x, g_press_y;
static int g_closes;
static int g_menus, g_menu_x, g_menu_y;
static int g_icon_menus;

static LRESULT CALLBACK doc_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_GETMINMAXINFO && g_least) {
        ((MINMAXINFO *)lp)->ptMinTrackSize.x = g_least;
        return 0;
    }
    if (msg == WM_LBUTTONDOWN) {
        g_presses++;
        g_press_x = (short)LOWORD(lp);
        g_press_y = (short)HIWORD(lp);
        return 0;
    }
    if (msg == WM_CLOSE) {
        g_closes++;
        return 0;
    }
    if (msg == WM_SYSCOMMAND && (wp & 0xfff0) == SC_MOUSEMENU) {
        g_icon_menus++;
        return 0;
    }
    if (msg == WM_CONTEXTMENU) {
        g_menus++;
        g_menu_x = (short)LOWORD(lp);
        g_menu_y = (short)HIWORD(lp);
        return 0;
    }
    return DefWindowProcA(w, msg, wp, lp);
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

static void key(unsigned vk)
{
    ween_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = WEEN_EV_KEY;
    ev.vk = vk;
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

/* A press at (x, y) of the frame, a move to (x + dx, y + dy), a release. */
static void drag(int x, int y, int dx, int dy)
{
    mouse(WEEN_EV_MOUSE_DOWN, x, y);
    mouse(WEEN_EV_MOUSE_MOVE, x + dx, y + dy);
    mouse(WEEN_EV_MOUSE_UP, x + dx, y + dy);
    pump();
}

static ween_color at(HWND top, int x, int y)
{
    return top->surface.px[y * top->surface.w + x];
}

#define DOC_STYLE                                                              \
    (WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)

int main(void)
{
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = DefWindowProcA;
    wc.lpszClassName = "weenframe";
    wc.hbrBackground = GetSysColorBrush(COLOR_APPWORKSPACE);
    RegisterClassA(&wc);
    wc.lpfnWndProc = doc_proc;
    wc.lpszClassName = "weendoc";
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    RegisterClassA(&wc);

    /* ---- 4.1: the frame of a child is that of a top-level window -------- */

    const int W = 300, H = 200, X = 40, Y = 30;
    HWND alone = CreateWindowExA(0, "weendoc", "Book1", DOC_STYLE | WS_VISIBLE,
                                 0, 0, W, H, NULL, NULL, NULL, NULL);
    ween_flush_paint();
    ween_color *want = malloc((size_t)W * H * sizeof *want);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            want[y * W + x] = at(alone, x, y);
    RECT alone_client;
    GetClientRect(alone, &alone_client);
    ShowWindow(alone, SW_HIDE);

    HWND frame = CreateWindowExA(0, "weenframe", "frame",
                                 WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN |
                                     WS_VISIBLE,
                                 0, 0, 640, 480, NULL, NULL, NULL, NULL);
    HWND doc = CreateWindowExA(0, "weendoc", "Book1",
                               WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS |
                                   DOC_STYLE,
                               X, Y, W, H, frame, NULL, NULL, NULL);
    ween_flush_paint();

    RECT r, fr;
    POINT origin = { 0, 0 };
    ClientToScreen(frame, &origin);
    GetWindowRect(frame, &fr);
    int fx = origin.x - fr.left, fy = origin.y - fr.top; /* the client in the frame */
    GetClientRect(doc, &r);
    CHECK(r.right == alone_client.right && r.bottom == alone_client.bottom,
          "the client area of a captioned child is that of a top-level window");
    GetWindowRect(doc, &r);
    CHECK(r.left == origin.x + X && r.top == origin.y + Y &&
              r.right - r.left == W && r.bottom - r.top == H,
          "its window rectangle is where it was put in its parent");
    {
        POINT c = { 0, 0 };
        ClientToScreen(doc, &c);
        CHECK(c.x == r.left + GetSystemMetrics(SM_CXFRAME) &&
                  c.y == r.top + GetSystemMetrics(SM_CYFRAME) +
                             GetSystemMetrics(SM_CYCAPTION),
              "its client area starts under its frame and caption");
    }
    {
        int differing = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                differing += at(frame, fx + X + x, fy + Y + y) != want[y * W + x];
        if (differing)
            printf("     %d pixels differ\n", differing);
        CHECK(differing == 0,
              "its pixels are those of a top-level window of its style and size");
    }
    {
        /* the hit test, in the coordinates of the top-level window */
        int wx = fx + X, wy = fy + Y;
        CHECK(SendMessageA(doc, WM_NCHITTEST, 0,
                           MAKELPARAM(wx + 100, wy + 10)) == HTCAPTION,
              "its caption answers HTCAPTION");
        CHECK(SendMessageA(doc, WM_NCHITTEST, 0,
                           MAKELPARAM(wx + W - 14, wy + 12)) == HTCLOSE,
              "its close box HTCLOSE");
        CHECK(SendMessageA(doc, WM_NCHITTEST, 0,
                           MAKELPARAM(wx + W - 1, wy + 100)) == HTRIGHT,
              "its right edge HTRIGHT");
        CHECK(SendMessageA(doc, WM_NCHITTEST, 0,
                           MAKELPARAM(wx + 100, wy + 100)) == HTCLIENT,
              "its client area HTCLIENT");
    }
    {
        /* without WS_SYSMENU: neither icon nor buttons */
        HWND bare = CreateWindowExA(0, "weendoc", "Bare",
                                    WS_CHILD | WS_VISIBLE | WS_CAPTION |
                                        WS_THICKFRAME,
                                    360, 30, 200, 100, frame, NULL, NULL, NULL);
        CHECK(SendMessageA(bare, WM_NCHITTEST, 0,
                           MAKELPARAM(fx + 360 + 200 - 14, fy + 30 + 12)) ==
                  HTCAPTION,
              "without WS_SYSMENU the place of the close box is caption");
        DestroyWindow(bare);
    }

    /* ---- 4.2: moved and sized inside the parent ------------------------- */

    int wx = fx + X, wy = fy + Y;
    mouse(WEEN_EV_MOUSE_MOVE, wx + W - 1, wy + 100);
    pump();
    CHECK(ween_headless_cursor(frame->backend_win) == WEEN_CURSOR_SIZEWE,
          "over its right edge the pointer is the horizontal arrows");
    mouse(WEEN_EV_MOUSE_MOVE, wx + 1, wy + H - 1);
    pump();
    CHECK(ween_headless_cursor(frame->backend_win) == WEEN_CURSOR_SIZENESW,
          "over its bottom left corner the slanted ones");
    mouse(WEEN_EV_MOUSE_MOVE, wx + 100, wy + 10);
    pump();
    CHECK(ween_headless_cursor(frame->backend_win) == WEEN_CURSOR_ARROW,
          "over its caption the arrow");
    g_presses = 0;
    drag(wx + 100, wy + 10, 50, 20);
    CHECK(doc->x == X + 50 && doc->y == Y + 20 && doc->w == W && doc->h == H,
          "a drag of the caption moves the child");
    CHECK(g_presses == 0, "and is no press in its client area");
    CHECK(at(frame, fx + X + 2, fy + Y + 2) ==
              GetSysColorBrush(COLOR_APPWORKSPACE)->color,
          "the place it left is the parent's again");
    wx += 50;
    wy += 20;
    drag(wx + W - 1, wy + 100, 10, 0);
    CHECK(doc->w == W + 10 && doc->x == X + 50, "the right edge sizes it");
    drag(wx, wy + 100, -10, 0);
    CHECK(doc->w == W + 20 && doc->x == X + 40,
          "the left edge sizes it and moves its corner");
    drag(wx + 100, wy, 0, -5);
    CHECK(doc->h == H + 5 && doc->y == Y + 15, "the top edge");
    drag(wx + 100, wy - 5 + H + 5 - 1, 0, 7);
    CHECK(doc->h == H + 12 && doc->y == Y + 15, "the bottom edge");
    drag(wx - 10, wy - 5, 10, 5);
    CHECK(doc->x == X + 50 && doc->y == Y + 20 && doc->w == W + 10 &&
              doc->h == H + 7,
          "the top left corner both");
    drag(wx + W + 10 - 1, wy + H + 7 - 1, -10, -7);
    CHECK(doc->w == W && doc->h == H, "the bottom right corner both");

    drag(wx + W - 1, wy + 100, -1000, 0);
    CHECK(doc->w == GetSystemMetrics(SM_CXMINTRACK) && doc->x == X + 50,
          "an edge stops at the smallest size of a frame");
    g_least = 150;
    drag(wx + doc->w - 1, wy + 100, 200, 0);
    drag(wx + doc->w - 1, wy + 100, -1000, 0);
    CHECK(doc->w == 150, "or at the one WM_GETMINMAXINFO gives");
    drag(wx, wy + 100, 1000, 0);
    CHECK(doc->w == 150 && doc->x == X + 50,
          "and the edge that is not dragged stays where it is");
    g_least = 0;
    MoveWindow(doc, X, Y, W, H, TRUE);
    wx = fx + X;
    wy = fy + Y;

    /* clipped by the parent: dragged half out, the frame of the parent
     * keeps its pixels */
    {
        ween_flush_paint();
        ween_color edge = at(frame, 1, 200), cap = at(frame, 320, 10);
        drag(wx + 100, wy + 10, -200, -100);
        CHECK(doc->x == X - 200 && doc->y == Y - 100,
              "a child can be dragged out of its parent");
        CHECK(at(frame, 1, 200) == edge && at(frame, 320, 10) == cap,
              "and is clipped by it");
        MoveWindow(doc, X, Y, W, H, TRUE);
    }

    /* the keyboard: nine pixels an arrow */
    key(VK_RIGHT);
    key(VK_RIGHT);
    key(VK_RIGHT);
    key(VK_DOWN);
    key(VK_DOWN);
    key(VK_RETURN);
    SendMessageA(doc, WM_SYSCOMMAND, SC_MOVE, 0);
    CHECK(doc->x == X + 27 && doc->y == Y + 18,
          "SC_MOVE: each arrow moves the child nine pixels");
    key(VK_LEFT);
    key(VK_ESCAPE);
    SendMessageA(doc, WM_SYSCOMMAND, SC_MOVE, 0);
    CHECK(doc->x == X + 27 && doc->y == Y + 18, "Escape puts it back");
    key(VK_RIGHT);
    key(VK_RIGHT);
    key(VK_RIGHT);
    key(VK_RIGHT);
    key(VK_RETURN);
    SendMessageA(doc, WM_SYSCOMMAND, SC_SIZE, 0);
    CHECK(doc->w == W + 27 && doc->x == X + 27,
          "SC_SIZE: the first arrow chooses the edge, the next ones move it");
    key(VK_UP);
    key(VK_UP);
    key(VK_RETURN);
    SendMessageA(doc, WM_SYSCOMMAND, SC_SIZE, 0);
    CHECK(doc->h == H + 9 && doc->y == Y + 18 - 9, "the top edge for Up");
    key(VK_DOWN);
    key(VK_DOWN);
    key(VK_ESCAPE);
    SendMessageA(doc, WM_SYSCOMMAND, SC_SIZE, 0);
    CHECK(doc->h == H + 9, "Escape drops the size");
    pump();
    MoveWindow(doc, X, Y, W, H, TRUE);

    /* keys posted before the move are read by it, as Windows reads them */
    PostMessageA(doc, WM_KEYDOWN, VK_RIGHT, 0);
    PostMessageA(doc, WM_KEYDOWN, VK_DOWN, 0);
    PostMessageA(doc, WM_KEYDOWN, VK_RETURN, 0);
    SendMessageA(doc, WM_SYSCOMMAND, SC_MOVE, 0);
    CHECK(doc->x == X + 9 && doc->y == Y + 9,
          "SC_MOVE takes the arrows posted to the queue");
    pump();
    MoveWindow(doc, X, Y, W, H, TRUE);

    /* the close box asks the child through its system command */
    mouse(WEEN_EV_MOUSE_DOWN, wx + W - 14, wy + 12);
    mouse(WEEN_EV_MOUSE_UP, wx + W - 14, wy + 12);
    pump();
    CHECK(g_closes == 1, "the close box of a child sends it WM_CLOSE");

    /* two that overlap: a press raises the one behind */
    {
        HWND second = CreateWindowExA(0, "weendoc", "Book2",
                                      WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS |
                                          DOC_STYLE,
                                      X + 150, Y + 80, W, H, frame, NULL, NULL,
                                      NULL);
        HWND inner = CreateWindowExA(0, "BUTTON", "in",
                                     WS_CHILD | WS_VISIBLE, 200, 120, 60, 23,
                                     second, NULL, NULL, NULL);
        ween_flush_paint();
        CHECK(GetWindow(frame, GW_CHILD) == doc,
              "the first child is above the second");
        /* a point of both: the first one's client, white */
        int px = fx + X + 200, py = fy + Y + 120;
        CHECK(at(frame, px, py) == GetSysColorBrush(COLOR_WINDOW)->color,
              "and covers it");
        g_presses = 0;
        /* a press in the client area of the second, where it shows */
        mouse(WEEN_EV_MOUSE_DOWN, fx + X + 150 + W - 20, fy + Y + 80 + H - 20);
        mouse(WEEN_EV_MOUSE_UP, fx + X + 150 + W - 20, fy + Y + 80 + H - 20);
        pump();
        CHECK(GetWindow(frame, GW_CHILD) == second,
              "a press in its client area raises the child behind");
        CHECK(g_presses == 1 && g_press_x > 0 && g_press_y > 0,
              "and is a press there as well");
        /* the caption of the second now shows over the first */
        CHECK(at(frame, px, fy + Y + 80 + 10) !=
                  GetSysColorBrush(COLOR_WINDOW)->color,
              "it is painted above the other");
        /* a press on the caption of the first raises it again */
        mouse(WEEN_EV_MOUSE_DOWN, wx + 60, wy + 10);
        mouse(WEEN_EV_MOUSE_UP, wx + 60, wy + 10);
        pump();
        CHECK(GetWindow(frame, GW_CHILD) == doc,
              "a press on a caption raises its child");
        /* and one on a control inside the second raises the second */
        {
            POINT b = { 10, 10 };
            ClientToScreen(inner, &b);
            mouse(WEEN_EV_MOUSE_DOWN, b.x - fr.left, b.y - fr.top);
            mouse(WEEN_EV_MOUSE_UP, b.x - fr.left, b.y - fr.top);
            pump();
            CHECK(GetWindow(frame, GW_CHILD) == second,
                  "a press on a control inside a child raises the child");
        }
        DestroyWindow(second);
    }

    /* ---- 4.3: maximised, an icon, and back ------------------------------ */
    {
        RECT pr, cr;
        int frame_w = GetSystemMetrics(SM_CXFRAME);
        int cap = GetSystemMetrics(SM_CYCAPTION);
        MoveWindow(doc, X, Y, W, H, TRUE);
        GetClientRect(frame, &pr);

        SendMessageA(doc, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
        GetClientRect(doc, &cr);
        CHECK(IsZoomed(doc) && cr.right == pr.right && cr.bottom == pr.bottom,
              "a maximised child has the client area of its parent");
        CHECK(doc->x == -frame_w && doc->y == -frame_w - cap &&
                  doc->w == pr.right + 2 * frame_w &&
                  doc->h == pr.bottom + 2 * frame_w + cap,
              "its frame and its caption lie outside");
        ween_flush_paint();
        CHECK(at(frame, fx + 1, fy + 1) ==
                      GetSysColorBrush(COLOR_WINDOW)->color &&
                  at(frame, fx + pr.right - 1, fy + pr.bottom - 1) ==
                      GetSysColorBrush(COLOR_WINDOW)->color,
              "it covers the client area from corner to corner");
        MoveWindow(frame, 0, 0, 700, 500, TRUE);
        GetClientRect(frame, &pr);
        GetClientRect(doc, &cr);
        CHECK(cr.right == pr.right && cr.bottom == pr.bottom,
              "and follows its parent when that is sized");
        MoveWindow(frame, 0, 0, 640, 480, TRUE);
        GetClientRect(frame, &pr);

        ShowWindow(doc, SW_MINIMIZE);
        CHECK(IsIconic(doc) && !IsZoomed(doc) && doc->w == 160 && doc->h == 24,
              "an icon is 160 by 24");
        CHECK(doc->x == 0 && doc->y == pr.bottom - 24,
              "at the bottom left of its parent");
        GetClientRect(doc, &cr);
        CHECK(cr.right == 0 && cr.bottom == 0, "with no client area");
        ween_flush_paint();
        CHECK(at(frame, fx + 200, fy + 100) ==
                  GetSysColorBrush(COLOR_APPWORKSPACE)->color,
              "the parent shows where it was");
        ShowWindow(doc, SW_RESTORE);
        CHECK(IsZoomed(doc) && !IsIconic(doc),
              "restored, an icon that was maximised is maximised again");
        SendMessageA(doc, WM_SYSCOMMAND, SC_RESTORE, 0);
        CHECK(!IsZoomed(doc) && doc->x == X && doc->y == Y && doc->w == W &&
                  doc->h == H,
              "restored from maximised it is where it was");
        SendMessageA(doc, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        SendMessageA(doc, WM_SYSCOMMAND, SC_RESTORE, 0);
        CHECK(!IsIconic(doc) && doc->x == X && doc->y == Y && doc->w == W &&
                  doc->h == H,
              "and from an icon too");

        /* the buttons of the caption */
        mouse(WEEN_EV_MOUSE_DOWN, fx + X + W - 14 - 18 - 16, fy + Y + 12);
        mouse(WEEN_EV_MOUSE_UP, fx + X + W - 14 - 18 - 16, fy + Y + 12);
        pump();
        CHECK(IsIconic(doc), "the minimise box makes it an icon");
        {
            int iy = fy + pr.bottom - 24 + 12;
            /* an icon is moved by its caption and has no edge to size */
            CHECK(SendMessageA(doc, WM_NCHITTEST, 0,
                               MAKELPARAM(fx + 1, iy)) == HTCAPTION ||
                      SendMessageA(doc, WM_NCHITTEST, 0,
                                   MAKELPARAM(fx + 1, iy)) == HTCLIENT,
                  "an icon has no sizing edge");
            mouse(WEEN_EV_MOUSE_DOWN, fx + 160 - 3 - 2 - 16 - 2 - 16 - 8, iy);
            mouse(WEEN_EV_MOUSE_UP, fx + 160 - 3 - 2 - 16 - 2 - 16 - 8, iy);
            pump();
            CHECK(!IsIconic(doc) && doc->w == W,
                  "its first box restores it");
        }
        /* twice on the caption: maximised; and an icon back */
        mouse(WEEN_EV_MOUSE_DOWN, fx + X + 100, fy + Y + 10);
        mouse(WEEN_EV_MOUSE_UP, fx + X + 100, fy + Y + 10);
        mouse(WEEN_EV_MOUSE_DOWN, fx + X + 100, fy + Y + 10);
        mouse(WEEN_EV_MOUSE_UP, fx + X + 100, fy + Y + 10);
        pump();
        CHECK(IsZoomed(doc), "a double click on the caption maximises");
        ShowWindow(doc, SW_RESTORE);
        ShowWindow(doc, SW_MINIMIZE);
        {
            int iy = fy + pr.bottom - 24 + 12;
            mouse(WEEN_EV_MOUSE_DOWN, fx + 60, iy);
            mouse(WEEN_EV_MOUSE_UP, fx + 60, iy);
            mouse(WEEN_EV_MOUSE_DOWN, fx + 60, iy);
            mouse(WEEN_EV_MOUSE_UP, fx + 60, iy);
            pump();
            CHECK(!IsIconic(doc) && doc->x == X && doc->w == W,
                  "a double click on an icon restores it");
        }
        ShowWindow(doc, SW_HIDE);
    }
    {
        /* eight icons in a parent whose client area is 1022 wide: six in
         * the bottom row, two in the row above (Excel 2000,
         * p6-icons-8.png) */
        RECT pr;
        HWND icon[8];
        int ok = 1;
        GetClientRect(frame, &pr);
        MoveWindow(frame, 0, 0, 640 + 1022 - pr.right, 480, TRUE);
        GetClientRect(frame, &pr);
        CHECK(pr.right == 1022, "a parent 1022 wide");
        for (int i = 0; i < 8; i++) {
            icon[i] = CreateWindowExA(0, "weendoc", "Book",
                                      WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS |
                                          DOC_STYLE,
                                      10 * i, 10 * i, 200, 150, frame, NULL,
                                      NULL, NULL);
            ShowWindow(icon[i], SW_MINIMIZE);
        }
        for (int i = 0; i < 8; i++)
            ok &= icon[i]->x == (i % 6) * 160 &&
                  icon[i]->y == pr.bottom - 24 * (i / 6 + 1);
        CHECK(ok, "eight icons: six from the bottom left, two above them");
        /* one restored leaves its place, which the next icon takes */
        ShowWindow(icon[1], SW_RESTORE);
        ShowWindow(icon[1], SW_MINIMIZE);
        CHECK(icon[1]->x == 160 && icon[1]->y == pr.bottom - 24,
              "an icon takes the first free place");
        DestroyWindow(icon[2]);
        ween_arrange_icons(frame);
        CHECK(icon[3]->x == 2 * 160 && icon[6]->x == 5 * 160 &&
                  icon[6]->y == pr.bottom - 24 && icon[7]->x == 0 &&
                  icon[7]->y == pr.bottom - 48,
              "arranged, the icons close the gap in their order");
        /* the parent made lower: the icons stay at its bottom */
        MoveWindow(frame, 0, 0, frame->w, 400, TRUE);
        GetClientRect(frame, &pr);
        CHECK(icon[0]->y == pr.bottom - 24 && icon[7]->y == pr.bottom - 48,
              "and follow the bottom of their parent");
        for (int i = 0; i < 8; i++)
            if (i != 2)
                DestroyWindow(icon[i]);
    }

    /* ---- the sunken edge of the client area, and where a hit test is -- */
    {
        /* a frame that is not at the corner of the screen: WM_NCHITTEST
         * carries the point on the screen, as in win32 */
        HWND far = CreateWindowExA(0, "weenframe", "far",
                                   WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN |
                                       WS_VISIBLE,
                                   100, 60, 500, 400, NULL, NULL, NULL, NULL);
        HWND edged = CreateWindowExA(WS_EX_CLIENTEDGE, "weendoc", "Edged",
                                     WS_CHILD | WS_VISIBLE | DOC_STYLE, 20, 10,
                                     W, H, far, NULL, NULL, NULL);
        RECT cr, wr, pr;
        POINT co = { 0, 0 }, fo = { 0, 0 };
        ween_flush_paint();
        GetClientRect(edged, &cr);
        GetWindowRect(edged, &wr);
        ClientToScreen(edged, &co);
        ClientToScreen(far, &fo);
        CHECK(cr.right == alone_client.right - 4 &&
                  cr.bottom == alone_client.bottom - 4,
              "WS_EX_CLIENTEDGE takes two pixels on each side of the client "
              "area of a window with a caption");
        CHECK(co.x - wr.left == 4 + 2 && co.y - wr.top == 4 + 19 + 2,
              "inside the frame and under the caption");
        {
            /* the surface of the frame starts at its corner on the screen */
            RECT fw;
            GetWindowRect(far, &fw);
            int sx = co.x - fw.left, sy = co.y - fw.top;
            CHECK(at(far, sx - 2, sy + 20) == WEEN_SHADOW &&
                      at(far, sx - 1, sy + 20) == WEEN_DKSHADOW &&
                      at(far, sx + cr.right, sy + 20) == WEEN_FACE &&
                      at(far, sx + cr.right + 1, sy + 20) == WEEN_WHITE,
                  "the edge is sunken: shadow and dark at the left, face and "
                  "white at the right");
        }
        CHECK(SendMessageA(edged, WM_NCHITTEST, 0,
                           MAKELPARAM(wr.left + 100, wr.top + 10)) == HTCAPTION,
              "a point on the screen in its caption answers HTCAPTION");
        CHECK(SendMessageA(edged, WM_NCHITTEST, 0,
                           MAKELPARAM(co.x - 1, co.y + 20)) == HTBORDER,
              "the sunken edge HTBORDER");
        CHECK(SendMessageA(edged, WM_NCHITTEST, 0,
                           MAKELPARAM(co.x, co.y)) == HTCLIENT,
              "the first pixel of the client area HTCLIENT");
        CHECK(SendMessageA(edged, WM_NCHITTEST, 0,
                           MAKELPARAM(wr.right - 1, wr.top + 100)) == HTRIGHT,
              "its right edge HTRIGHT");
        /* a press in the client area arrives at the point pressed */
        g_presses = 0;
        {
            /* an event comes in the coordinates of the top-level window */
            RECT fw;
            GetWindowRect(far, &fw);
            mouse(WEEN_EV_MOUSE_DOWN, co.x - fw.left + 7, co.y - fw.top + 9);
            mouse(WEEN_EV_MOUSE_UP, co.x - fw.left + 7, co.y - fw.top + 9);
        }
        pump();
        CHECK(g_presses == 1 && g_press_x == 7 && g_press_y == 9,
              "a press reaches the client area at its own coordinates");
        {
            /* the right button let go on the caption asks for a context
             * menu at that point of the screen, and presses nothing */
            RECT fw;
            ween_event ev;
            GetWindowRect(far, &fw);
            g_menus = g_presses = 0;
            memset(&ev, 0, sizeof(ev));
            ev.x = wr.left - fw.left + 100;
            ev.y = wr.top - fw.top + 10;
            ev.button = 3;
            ev.kind = WEEN_EV_MOUSE_DOWN;
            ween_headless_inject(ev);
            ev.kind = WEEN_EV_MOUSE_UP;
            ween_headless_inject(ev);
            pump();
            CHECK(g_menus == 1 && g_menu_x == wr.left + 100 &&
                      g_menu_y == wr.top + 10 && g_presses == 0,
                  "the right button on its caption asks it for a context menu");
        }
        {
            /* the icon of a child is the button of its system menu: a press
             * asks the window for the menu, two presses to close */
            /* the AND mask has its rows padded to 16 bits: 4 rows of 2 bytes */
            static BYTE andb[4 * 2], xorb[4 * 4 * 4];
            HICON icon = CreateIcon(NULL, 4, 4, 1, 32, andb, xorb);
            RECT fw;
            int ix, iy;
            GetWindowRect(far, &fw);
            CHECK(SendMessageA(edged, WM_NCHITTEST, 0,
                               MAKELPARAM(wr.left + 10, wr.top + 12)) ==
                      HTCAPTION,
                  "without an icon the start of the caption is HTCAPTION");
            SendMessageA(edged, WM_SETICON, ICON_SMALL, (LPARAM)icon);
            CHECK(SendMessageA(edged, WM_NCHITTEST, 0,
                               MAKELPARAM(wr.left + 10, wr.top + 12)) ==
                      HTSYSMENU,
                  "the icon of a child is HTSYSMENU");
            CHECK(SendMessageA(edged, WM_NCHITTEST, 0,
                               MAKELPARAM(wr.left + 30, wr.top + 12)) ==
                      HTCAPTION,
                  "the caption after it HTCAPTION");
            ix = wr.left - fw.left + 10;
            iy = wr.top - fw.top + 12;
            g_icon_menus = g_closes = 0;
            mouse(WEEN_EV_MOUSE_DOWN, ix, iy);
            mouse(WEEN_EV_MOUSE_UP, ix, iy);
            pump();
            CHECK(g_icon_menus == 1 && g_closes == 0,
                  "a press on the icon sends SC_MOUSEMENU");
            mouse(WEEN_EV_MOUSE_DOWN, ix, iy);
            mouse(WEEN_EV_MOUSE_UP, ix, iy);
            pump();
            CHECK(g_closes == 1, "a second press at once sends WM_CLOSE");
            SendMessageA(edged, WM_SETICON, ICON_SMALL, 0);
            DestroyIcon(icon);
        }
        /* maximised, the edge is out of sight with the frame */
        ShowWindow(edged, SW_MAXIMIZE);
        GetClientRect(edged, &cr);
        GetClientRect(far, &pr);
        co.x = co.y = 0;
        ClientToScreen(edged, &co);
        CHECK(cr.right == pr.right && cr.bottom == pr.bottom &&
                  co.x == fo.x && co.y == fo.y,
              "maximised, its client area is that of its parent");
        DestroyWindow(far);
    }

    free(want);
    DestroyWindow(frame);
    DestroyWindow(alone);
    return g_failures ? 1 : 0;
}
