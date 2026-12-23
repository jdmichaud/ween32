/* Lists as Office's Properties (Custom page) shows them: a list box's rows,
 * a simple combo's list and the bar beside it, a closed drop-down's line,
 * and a list view whose headings cannot be pressed. Headless, so CI runs
 * it; every number here is from exzel's dialog5/properties-custom capture
 * of the machine. */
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

enum { ID_LIST = 100, ID_LABEL, ID_COMBO, ID_DROP, ID_DROP22, ID_VIEW, ID_BAR };

static int g_selchanges;

static LRESULT CALLBACK host_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_COMMAND && LOWORD(wp) == ID_COMBO &&
        HIWORD(wp) == CBN_SELCHANGE)
        g_selchanges++;
    return DefWindowProcA(w, msg, wp, lp);
}

static struct ween_wnd *g_host;

static ween_color px(int x, int y)
{
    return g_host->surface.px[(size_t)y * g_host->surface.w + x] & 0xffffff;
}

/* The first column, and the first row, with black in them inside a box. */
static int ink_left(int x0, int y0, int x1, int y1)
{
    for (int x = x0; x < x1; x++)
        for (int y = y0; y < y1; y++)
            if (px(x, y) == WEEN_BLACK)
                return x;
    return -1;
}

static int ink_top(int x0, int y0, int x1, int y1)
{
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            if (px(x, y) == WEEN_BLACK)
                return y;
    return -1;
}

int main(void)
{
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = host_proc;
    wc.lpszClassName = "weenlists";
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    RegisterClassA(&wc);

    HWND host = CreateWindowExA(0, "weenlists", "lists", WS_POPUP | WS_VISIBLE,
                                0, 0, 600, 400, NULL, NULL, NULL, NULL);
    g_host = (struct ween_wnd *)host;

    /* A plain list box with no border, and a label of the same text at the
     * same x: the label's text starts at its edge, a row's two in. */
    HWND list = CreateWindowExA(0, "LISTBOX", "",
                                WS_CHILD | WS_VISIBLE | LBS_NOINTEGRALHEIGHT,
                                10, 10, 100, 40, host,
                                (HMENU)(UINT_PTR)ID_LIST, NULL, NULL);
    SendMessageA(list, LB_ADDSTRING, 0, (LPARAM) "Client");
    CreateWindowExA(0, "STATIC", "Client", WS_CHILD | WS_VISIBLE, 10, 60, 100,
                    15, host, (HMENU)(UINT_PTR)ID_LABEL, NULL, NULL);

    /* An odd-width list with a bar: its track is patterned from the list's
     * own corner, where the brush starts. */
    HWND bar = CreateWindowExA(WS_EX_CLIENTEDGE, "LISTBOX", "",
                               WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                   LBS_NOINTEGRALHEIGHT,
                               10, 90, 155, 82, host, (HMENU)(UINT_PTR)ID_BAR,
                               NULL, NULL);
    for (int i = 0; i < 30; i++)
        SendMessageA(bar, LB_ADDSTRING, 0, (LPARAM) "row");

    /* A simple combo with more than it shows. */
    HWND combo = CreateWindowExA(0, "COMBOBOX", "",
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                     CBS_SIMPLE,
                                 200, 10, 155, 82, host,
                                 (HMENU)(UINT_PTR)ID_COMBO, NULL, NULL);
    static const char *names[] = { "Checked by", "Client", "Date completed",
                                   "Department", "Destination", "Disposition",
                                   "Division", "Document number", "Editor" };
    for (int i = 0; i < 9; i++)
        SendMessageA(combo, CB_ADDSTRING, 0, (LPARAM)names[i]);

    /* Drop-down lists closed at 21 and at 22 pixels. */
    HWND drop = CreateWindowExA(0, "COMBOBOX", "",
                                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 200,
                                120, 155, 120, host, (HMENU)(UINT_PTR)ID_DROP,
                                NULL, NULL);
    HWND drop22 = CreateWindowExA(0, "COMBOBOX", "",
                                  WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                  200, 160, 155, 120, host,
                                  (HMENU)(UINT_PTR)ID_DROP22, NULL, NULL);
    SendMessageA(drop22, CB_SETITEMHEIGHT, (WPARAM)-1, 16);
    SendMessageA(drop, CB_ADDSTRING, 0, (LPARAM) "Client");
    SendMessageA(drop, CB_SETCURSEL, 0, 0);
    SendMessageA(drop22, CB_ADDSTRING, 0, (LPARAM) "Client");
    SendMessageA(drop22, CB_SETCURSEL, 0, 0);

    /* A report whose headings are names only. */
    HWND view = CreateWindowExA(WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
                                WS_CHILD | WS_VISIBLE | LVS_REPORT |
                                    LVS_NOSORTHEADER,
                                10, 200, 180, 80, host,
                                (HMENU)(UINT_PTR)ID_VIEW, NULL, NULL);
    {
        LVCOLUMNA col;
        memset(&col, 0, sizeof col);
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.cx = 80;
        col.pszText = "Name";
        SendMessageA(view, LVM_INSERTCOLUMNA, 0, (LPARAM)&col);
    }

    InvalidateRect(host, NULL, TRUE);
    ween_flush_paint();

    {
        int row = ink_left(10, 10, 110, 50);
        int label = ink_left(10, 60, 110, 75);
        CHECK(row >= 0 && label >= 0 && row - label == 2,
              "a list box's row starts its text two in from its edge");
    }

    {
        /* 155 wide with a two-pixel edge: the track is at 137 across, and
         * its last row, above the down arrow, is 63 down. 137 + 63 is even:
         * face there, and white beside it. */
        CHECK(px(10 + 137, 90 + 63) == WEEN_FACE &&
                  px(10 + 138, 90 + 63) == WEEN_WHITE,
              "a bar's weave starts at the corner of the window it is in");
    }

    {
        /* the field is 21 tall, the list under it from there, with its
         * two-pixel edge: rows of 13 from 23 */
        int field = 21;
        CHECK(px(200 + 155 - 2 - 8, 10 + field + 2 + 8) != WEEN_WINDOWBG,
              "a simple combo with more than it shows has a bar beside its "
              "list");
        SendMessageA(combo, WM_LBUTTONDOWN, MK_LBUTTON,
                     MAKELPARAM(20, field + 2 + 13 + 5));
        SendMessageA(combo, WM_LBUTTONUP, 0, MAKELPARAM(20, field + 2 + 13 + 5));
        CHECK(SendMessageA(combo, CB_GETCURSEL, 0, 0) == 1 && g_selchanges == 1,
              "a click on its second row chooses it, and the owner hears "
              "CBN_SELCHANGE");
        {
            char buf[32] = "";
            GetWindowTextA(GetDlgItem(combo, 1001), buf, sizeof buf);
            CHECK(strcmp(buf, "Client") == 0, "and its field shows it");
        }
        /* the down arrow at the foot of the bar scrolls the list a row */
        SendMessageA(combo, WM_LBUTTONDOWN, MK_LBUTTON,
                     MAKELPARAM(155 - 2 - 8, 82 - 2 - 8));
        SendMessageA(combo, WM_LBUTTONUP, 0, MAKELPARAM(155 - 2 - 8, 82 - 2 - 8));
        SendMessageA(combo, WM_LBUTTONDOWN, MK_LBUTTON,
                     MAKELPARAM(20, field + 2 + 5));
        SendMessageA(combo, WM_LBUTTONUP, 0, MAKELPARAM(20, field + 2 + 5));
        CHECK(SendMessageA(combo, CB_GETCURSEL, 0, 0) == 1 &&
                  g_selchanges == 2,
              "and after its down arrow, the top row is the second");
    }

    {
        RECT r21, r22;
        int t21 = ink_top(203, 120, 330, 141);
        int t22 = ink_top(203, 160, 330, 182);
        int label = ink_top(10, 60, 110, 75);
        GetWindowRect(drop, &r21);
        GetWindowRect(drop22, &r22);
        CHECK(r21.bottom - r21.top == 21 && r22.bottom - r22.top == 22,
              "closed, the drop-downs are 21 and 22 tall");
        CHECK(t21 - 120 == label - 60 + 3 && t22 - 160 == label - 60 + 4,
              "and their lines start 3 and 4 down: the middle of the box "
              "less its bottom row");
    }

    {
        /* A disabled drop-down is on the face, its item greyed; enabled
         * again it is white with a black item. */
        int x, y, black = 0, grey = 0;
        CHECK(px(300, 130) == WEEN_WHITE,
              "an enabled drop-down has a white field");
        EnableWindow(drop, FALSE);
        InvalidateRect(drop, NULL, TRUE);
        ween_flush_paint();
        for (y = 123; y < 138; y++)
            for (x = 203; x < 330; x++) {
                black += px(x, y) == WEEN_BLACK;
                grey += px(x, y) == WEEN_SHADOW;
            }
        CHECK(px(300, 130) == WEEN_FACE,
              "a disabled drop-down has its field on the face");
        CHECK(black == 0 && grey > 10,
              "and its item in grey, with no black left in it");
        EnableWindow(drop, TRUE);
        InvalidateRect(drop, NULL, TRUE);
        ween_flush_paint();
        CHECK(px(300, 130) == WEEN_WHITE, "enabled again, it is white again");
    }

    {
        /* the heading: face, with an etched line down its right and along
         * its bottom; past it, the face with the same bottom line */
        int ox = 12, oy = 202, h = 17;
        CHECK(px(ox + 40, oy) == WEEN_FACE && px(ox, oy + 5) == WEEN_FACE,
              "a heading that cannot be pressed has no raised edge");
        CHECK(px(ox + 80 - 2, oy + 5) == WEEN_SHADOW &&
                  px(ox + 80 - 1, oy + 5) == WEEN_WHITE,
              "and is etched down its right");
        CHECK(px(ox + 40, oy + h - 2) == WEEN_SHADOW &&
                  px(ox + 40, oy + h - 1) == WEEN_WHITE,
              "and along its bottom");
        CHECK(px(ox + 120, oy + 5) == WEEN_FACE &&
                  px(ox + 120, oy + h - 2) == WEEN_SHADOW &&
                  px(ox + 120, oy + h - 1) == WEEN_WHITE,
              "and the width past it is the face, etched along its bottom");
    }

    DestroyWindow(host);
    if (g_failures)
        printf("%d failure(s)\n", g_failures);
    return g_failures ? 1 : 0;
}
