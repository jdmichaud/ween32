/* A list box whose owner draws its rows (LBS_OWNERDRAWFIXED): the parent is
 * handed each visible row, as high as LB_SETITEMHEIGHT says, with the
 * selected one marked. Headless, so CI runs it. */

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

enum { ID_LIST = 100, ID_BUTTON };

static int g_drawn, g_selected_drawn, g_bad_type, g_static_drawn;
static int g_focus_drawn = -1;
static int g_chosen_drawn; /* a bit per row of g_multi drawn chosen */
static int g_multi_focus = -1;
static HWND g_multi;
static HWND g_empty;
static int g_empty_drawn;
static int g_empty_item = 99;
static UINT g_empty_state;
static int g_selchanges;
static RECT g_static;
static RECT g_second;
static RECT g_button;
static UINT g_button_state;

static LRESULT CALLBACK host_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_DRAWITEM && wp == ID_BUTTON) {
        const DRAWITEMSTRUCT *di = (const DRAWITEMSTRUCT *)lp;
        g_button = di->rcItem;
        g_button_state = di->itemState;
        return TRUE;
    }
    if (msg == WM_DRAWITEM && ((const DRAWITEMSTRUCT *)lp)->CtlType == ODT_STATIC) {
        const DRAWITEMSTRUCT *di = (const DRAWITEMSTRUCT *)lp;
        g_static_drawn++;
        g_static = di->rcItem;
        return TRUE;
    }
    if (msg == WM_DRAWITEM) {
        const DRAWITEMSTRUCT *di = (const DRAWITEMSTRUCT *)lp;
        if (di->hwndItem == g_empty) {
            g_empty_drawn++;
            g_empty_item = (int)di->itemID;
            g_empty_state = di->itemState;
            return TRUE;
        }
        if (di->CtlType != ODT_LISTBOX || di->CtlID != ID_LIST)
            g_bad_type++;
        g_drawn++;
        if (di->itemState & ODS_SELECTED)
            g_selected_drawn = (int)di->itemID;
        if (di->itemState & ODS_FOCUS)
            g_focus_drawn = (int)di->itemID;
        if (di->hwndItem == g_multi && (di->itemState & ODS_SELECTED))
            g_chosen_drawn |= 1 << di->itemID;
        if (di->hwndItem == g_multi && (di->itemState & ODS_FOCUS))
            g_multi_focus = (int)di->itemID;
        if (di->itemID == 1)
            g_second = di->rcItem;
        return TRUE;
    }
    if (msg == WM_COMMAND && HIWORD(wp) == LBN_SELCHANGE)
        g_selchanges++;
    return DefWindowProcA(w, msg, wp, lp);
}

int main(void)
{
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = host_proc;
    wc.lpszClassName = "weenownerdraw";
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    RegisterClassA(&wc);

    HWND host = CreateWindowExA(0, "weenownerdraw", "owner draw",
                                WS_POPUP | WS_VISIBLE, 0, 0, 200, 300, NULL,
                                NULL, NULL, NULL);
    HWND list = CreateWindowExA(0, "LISTBOX", "",
                                WS_CHILD | WS_VISIBLE | LBS_OWNERDRAWFIXED |
                                    LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
                                10, 10, 120, 50, host,
                                (HMENU)(UINT_PTR)ID_LIST, NULL, NULL);
    SendMessageA(list, LB_SETITEMHEIGHT, 0, 16);
    for (int i = 0; i < 6; i++)
        SendMessageA(list, LB_ADDSTRING, 0, (LPARAM) "row");
    SendMessageA(list, LB_SETCURSEL, 2, 0);
    InvalidateRect(list, NULL, TRUE);
    UpdateWindow(list);

    CHECK(g_bad_type == 0, "each row is a list box row of its control");
    CHECK(g_drawn == 4, "the rows in view are handed to the owner, and only they");
    CHECK(g_selected_drawn == 2, "the selected row says so");
    CHECK(g_second.top == 16 && g_second.bottom == 32 && g_second.left == 0 &&
              g_second.right == 120,
          "a row is as high as LB_SETITEMHEIGHT and as wide as the box");
    CHECK(SendMessageA(list, LB_GETITEMHEIGHT, 0, 0) == 16,
          "the height asked for is the height kept");

    /* with the focus and nothing chosen, the first row has the focus
     * rectangle (Excel's Paste Name as it opens) */
    SendMessageA(list, LB_SETCURSEL, (WPARAM)-1, 0);
    SetFocus(list);
    g_focus_drawn = -1;
    g_selected_drawn = -1;
    InvalidateRect(list, NULL, TRUE);
    UpdateWindow(list);
    CHECK(g_focus_drawn == 0 && g_selected_drawn == -1,
          "a list with nothing chosen has its focus on its first row");
    SendMessageA(list, LB_SETCURSEL, 2, 0);
    g_focus_drawn = -1;
    InvalidateRect(list, NULL, TRUE);
    UpdateWindow(list);
    CHECK(g_focus_drawn == 2, "and on the chosen row once one is chosen");

    /* LBS_MULTIPLESEL: a click turns its row on or off, Space the row of
     * the caret, the arrows move the caret only (Excel's Apply Names) */
    {
        HWND multi = CreateWindowExA(0, "LISTBOX", "",
                                     WS_CHILD | WS_VISIBLE | LBS_OWNERDRAWFIXED |
                                         LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT |
                                         LBS_MULTIPLESEL | LBS_NOTIFY,
                                     10, 100, 120, 80, host,
                                     (HMENU)(UINT_PTR)ID_LIST, NULL, NULL);
        int rows[8], n;
        g_multi = multi;
        SendMessageA(multi, LB_SETITEMHEIGHT, 0, 16);
        for (int i = 0; i < 4; i++)
            SendMessageA(multi, LB_ADDSTRING, 0, (LPARAM) "row");
        CHECK(SendMessageA(multi, LB_SETSEL, TRUE, 0) == 0 &&
                  SendMessageA(multi, LB_GETSELCOUNT, 0, 0) == 1,
              "LB_SETSEL turns a row on");
        SetFocus(multi);
        g_selchanges = 0;
        SendMessageA(multi, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 16 * 2 + 4));
        SendMessageA(multi, WM_LBUTTONUP, 0, MAKELPARAM(20, 16 * 2 + 4));
        SendMessageA(multi, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 16 * 3 + 4));
        SendMessageA(multi, WM_LBUTTONUP, 0, MAKELPARAM(20, 16 * 3 + 4));
        n = (int)SendMessageA(multi, LB_GETSELITEMS, 8, (LPARAM)rows);
        CHECK(n == 3 && rows[0] == 0 && rows[1] == 2 && rows[2] == 3 && g_selchanges == 2,
              "a click turns its row on, the others staying on");
        SendMessageA(multi, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 16 * 2 + 4));
        SendMessageA(multi, WM_LBUTTONUP, 0, MAKELPARAM(20, 16 * 2 + 4));
        CHECK(SendMessageA(multi, LB_GETSEL, 2, 0) == 0 &&
                  SendMessageA(multi, LB_GETSELCOUNT, 0, 0) == 2,
              "and a click on a row on turns it off");
        SendMessageA(multi, WM_KEYDOWN, VK_UP, 0);
        CHECK(SendMessageA(multi, LB_GETCARETINDEX, 0, 0) == 1 &&
                  SendMessageA(multi, LB_GETSEL, 1, 0) == 0,
              "Up moves the caret and chooses nothing");
        SendMessageA(multi, WM_KEYDOWN, VK_SPACE, 0);
        CHECK(SendMessageA(multi, LB_GETSEL, 1, 0) == 1, "Space turns the row of the caret on");
        g_chosen_drawn = 0;
        g_multi_focus = -1;
        InvalidateRect(multi, NULL, TRUE);
        UpdateWindow(multi);
        CHECK(g_chosen_drawn == 0xB && g_multi_focus == 1,
              "each row on is drawn chosen, the caret row with the focus");
        SendMessageA(multi, LB_SETSEL, FALSE, -1);
        CHECK(SendMessageA(multi, LB_GETSELCOUNT, 0, 0) == 0, "LB_SETSEL with -1 turns every row off");
        DestroyWindow(multi);
    }

    /* 24 rows of 14 in a box 210 high: the thumb is 15/24 of the track,
     * as Office's Customize list shows it (178 px of track, 111 of thumb) */
    {
        HWND tall = CreateWindowExA(0, "LISTBOX", "",
                                    WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                        LBS_NOINTEGRALHEIGHT,
                                    10, 0, 120, 210, host, NULL, NULL, NULL);
        struct ween_wnd *top = ween_top_level((struct ween_wnd *)tall);
        int ox, oy, x, y, first = -1, last = -1;
        SendMessageA(tall, LB_SETITEMHEIGHT, 0, 14);
        for (int i = 0; i < 24; i++)
            SendMessageA(tall, LB_ADDSTRING, 0, (LPARAM) "row");
        InvalidateRect(tall, NULL, TRUE);
        UpdateWindow(tall);
        ween_client_origin(tall, &ox, &oy);
        x = ox + 120 - ween_scroll_metric() / 2;
        /* the thumb: a light row, a white one, ..., a dark one */
        for (y = oy + ween_scroll_metric(); y < oy + 210; y++) {
            ween_color px = top->surface.px[y * top->surface.w + x];
            if ((px & 0xFFFFFF) == 0xFFFFFF && first < 0)
                first = y;
            if (first >= 0 && (px & 0xFFFFFF) == 0x404040) {
                last = y;
                break;
            }
        }
        CHECK(first == oy + 17 && last - (first - 1) + 1 == 111,
              "a list box's thumb is its page over its items");
        SendMessageA(tall, LB_SETCURSEL, 23, 0);
        CHECK(SendMessageA(tall, LB_GETTOPINDEX, 0, 0) == 9,
              "selecting the last row scrolls it to the bottom of the box");
        SendMessageA(tall, LB_SETCURSEL, 2, 0);
        CHECK(SendMessageA(tall, LB_GETTOPINDEX, 0, 0) == 2,
              "and selecting one above the view scrolls it to the top");
        DestroyWindow(tall);
    }

    /* LBS_DISABLENOSCROLL keeps the bar of a list with nothing to scroll,
     * greyed: the up arrow is drawn in the shadow colour, not in black */
    {
        HWND few = CreateWindowExA(0, "LISTBOX", "",
                                   WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                       LBS_NOINTEGRALHEIGHT | LBS_DISABLENOSCROLL,
                                   10, 0, 120, 100, host, NULL, NULL, NULL);
        struct ween_wnd *top = ween_top_level((struct ween_wnd *)few);
        int ox, oy, black = 0, grey = 0;
        SendMessageA(few, LB_ADDSTRING, 0, (LPARAM) "one");
        InvalidateRect(few, NULL, TRUE);
        UpdateWindow(few);
        ween_client_origin(few, &ox, &oy);
        for (int y = oy; y < oy + ween_scroll_metric(); y++)
            for (int x = ox + 120 - ween_scroll_metric(); x < ox + 120; x++) {
                ween_color px = top->surface.px[y * top->surface.w + x] & 0xFFFFFF;
                black += px == 0;
                grey += px == 0x808080;
            }
        CHECK(black == 0 && grey > 0,
              "a bar kept with nothing to scroll has greyed arrows");
        DestroyWindow(few);
    }

    /* a disabled list with something to scroll greys its bar too: no black
     * arrow, and no thumb */
    {
        HWND off = CreateWindowExA(0, "LISTBOX", "",
                                   WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_DISABLED |
                                       LBS_NOINTEGRALHEIGHT | LBS_DISABLENOSCROLL,
                                   10, 0, 120, 40, host, NULL, NULL, NULL);
        struct ween_wnd *top = ween_top_level((struct ween_wnd *)off);
        int ox, oy, black = 0;
        for (int i = 0; i < 12; i++)
            SendMessageA(off, LB_ADDSTRING, 0, (LPARAM) "item");
        InvalidateRect(off, NULL, TRUE);
        UpdateWindow(off);
        ween_client_origin(off, &ox, &oy);
        for (int y = oy; y < oy + 40; y++)
            for (int x = ox + 120 - ween_scroll_metric(); x < ox + 120; x++)
                black += (top->surface.px[y * top->surface.w + x] & 0xFFFFFF) == 0;
        CHECK(black == 0, "a disabled list has its bar greyed");
        DestroyWindow(off);
    }

    /* the third state of a check box: the face and white in a checkerboard
     * inside the box, and a grey tick, no black one */
    {
        HWND box = CreateWindowExA(0, "BUTTON", "Strikethrough",
                                   WS_CHILD | WS_VISIBLE | BS_AUTO3STATE,
                                   20, 200, 120, 16, host, NULL, NULL, NULL);
        struct ween_wnd *top = ween_top_level((struct ween_wnd *)box);
        int ox, oy, black = 0, white = 0, face = 0;
        SendMessageA(box, BM_SETCHECK, BST_INDETERMINATE, 0);
        UpdateWindow(box);
        ween_client_origin(box, &ox, &oy);
        for (int y = oy + 4; y < oy + 12; y++)
            for (int x = ox + 2; x < ox + 10; x++) {
                ween_color px = top->surface.px[y * top->surface.w + x] & 0xFFFFFF;
                black += px == 0;
                white += px == 0xFFFFFF;
                face += px == 0xD4D0C8;
            }
        CHECK(black == 0 && white > 8 && face > 8,
              "a check box in its third state is a grey checkerboard with a grey tick");
        DestroyWindow(box);
    }

    /* a disabled label is embossed: grey text over its white shadow, and no
     * black (win32's static) */
    {
        HWND label = CreateWindowExA(0, "STATIC", "Indent:", WS_CHILD | WS_VISIBLE | WS_DISABLED,
                                     20, 240, 60, 16, host, NULL, NULL, NULL);
        struct ween_wnd *top = ween_top_level((struct ween_wnd *)label);
        int ox, oy, black = 0, grey = 0, white = 0;
        InvalidateRect(label, NULL, TRUE);
        UpdateWindow(label);
        ween_client_origin(label, &ox, &oy);
        for (int y = oy; y < oy + 16; y++)
            for (int x = ox; x < ox + 60; x++) {
                ween_color px = top->surface.px[y * top->surface.w + x] & 0xFFFFFF;
                black += px == 0;
                grey += px == 0x808080;
                white += px == 0xFFFFFF;
            }
        CHECK(black == 0 && grey > 0 && white > 0, "a disabled label is embossed");
        DestroyWindow(label);
    }

    /* a static the parent draws (SS_OWNERDRAW): its whole client area */
    {
        HWND sample = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                      20, 200, 60, 30, host, (HMENU)(UINT_PTR)300, NULL, NULL);
        InvalidateRect(sample, NULL, TRUE);
        UpdateWindow(sample);
        CHECK(g_static_drawn > 0 && g_static.left == 0 && g_static.top == 0 &&
                  g_static.right == 60 && g_static.bottom == 30,
              "an owner-drawn static is handed its whole client area");
        DestroyWindow(sample);
    }

    /* a button the parent draws: the whole of it, and its state */
    HWND button = CreateWindowExA(0, "BUTTON", "", WS_CHILD | WS_VISIBLE |
                                  BS_OWNERDRAW | WS_DISABLED, 140, 10, 24, 23,
                                  host, (HMENU)(UINT_PTR)ID_BUTTON, NULL, NULL);
    {
        RECT part = { 0, 0, 5, 5 };
        InvalidateRect(button, &part, TRUE);
        UpdateWindow(button);
    }
    CHECK(g_button.left == 0 && g_button.top == 0 && g_button.right == 24 &&
              g_button.bottom == 23,
          "an owner-drawn button is handed all of itself, not the part repainted");
    CHECK(g_button_state & ODS_DISABLED, "and told it is disabled");
    EnableWindow(button, TRUE);
    SetFocus(button);
    UpdateWindow(button);
    InvalidateRect(button, NULL, TRUE);
    UpdateWindow(button);
    CHECK(!(g_button_state & ODS_DISABLED) && (g_button_state & ODS_FOCUS),
          "and that it has the focus");

    /* an empty list with the focus: the owner is asked for the focus
     * rectangle of the row the first item would have, as item -1 */
    HWND empty = g_empty = CreateWindowExA(0, "LISTBOX", "",
                                 WS_CHILD | WS_VISIBLE | LBS_OWNERDRAWFIXED |
                                     LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
                                 10, 200, 120, 50, host,
                                 (HMENU)(UINT_PTR)ID_LIST, NULL, NULL);
    SendMessageA(empty, LB_SETITEMHEIGHT, 0, 16);
    InvalidateRect(empty, NULL, TRUE);
    UpdateWindow(empty);
    CHECK(g_empty_drawn == 0,
          "an empty list without the focus asks its owner nothing");
    SetFocus(empty);
    InvalidateRect(empty, NULL, TRUE);
    UpdateWindow(empty);
    CHECK(g_empty_drawn > 0 && g_empty_item == -1 &&
              (g_empty_state & ODS_FOCUS),
          "with the focus it asks for the focus rectangle of item -1");

    DestroyWindow(host);
    return g_failures ? 1 : 0;
}
