/* Where a list view puts its rows, as the Windows 2000 one does. Measured
 * on the machine with a probe that asks its list view for LVM_GETITEMRECT
 * and LVM_HITTEST in each view, font and image list (exzel's
 * tools/vm/guest/lvprobe.c, and its answers in
 * docs/excel2000/dialogs/pixels/listview-own.txt):
 *
 *   - a row of List, Small Icons and Details is as tall as the taller of
 *     the small picture and the font, and one more: seventeen with
 *     sixteen-pixel pictures, which is Office's file list too;
 *   - a List column, and a Small Icons cell, are sixteen of the font's "0"
 *     and the picture wide, worked out when the pictures are given and not
 *     when the font is; LVM_SETCOLUMNWIDTH on column 0 sets it;
 *   - a List column holds what fits once the bar along the bottom is
 *     counted, whether the bar shows or not;
 *   - Details rows start under the header, and two lower once
 *     LVM_SETEXTENDEDLISTVIEWSTYLE has been sent;
 *   - with LVS_OWNERDRAWFIXED the parent draws each Details row, and the
 *     whole row answers a click;
 *   - a list of one selection drops its row for the one a program picks;
 *   - Report headings pass the view by two pixels before the bar comes;
 *   - focus rectangles the keyboard asked for stay through a click. */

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

/* What the last WM_DRAWITEM from a list view said, and how many came. */
static DRAWITEMSTRUCT g_drawn[8];
static int g_draws;

static LRESULT CALLBACK host_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_DRAWITEM) {
        const DRAWITEMSTRUCT *di = (const DRAWITEMSTRUCT *)lp;
        if (di->CtlType == ODT_LISTVIEW && di->itemID < 8)
            g_drawn[di->itemID] = *di;
        g_draws++;
        return TRUE;
    }
    return DefWindowProcA(w, msg, wp, lp);
}

static HWND g_host;

/* A list view of `n` rows "item 00".., 493 by 276 with a client edge as the
 * Open dialog's is, so 489 by 272 inside. */
static HWND make_list(DWORD style, HIMAGELIST il, int n)
{
    HWND lv = CreateWindowExA(WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
                              WS_CHILD | WS_VISIBLE | LVS_SHAREIMAGELISTS |
                                  style,
                              0, 0, 493, 276, g_host, (HMENU)(UINT_PTR)7,
                              NULL, NULL);
    LVCOLUMNA col;
    memset(&col, 0, sizeof col);
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.cx = 150;
    col.pszText = (char *)"Name";
    SendMessageA(lv, LVM_INSERTCOLUMNA, 0, (LPARAM)&col);
    if (il)
        SendMessageA(lv, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)il);
    for (int i = 0; i < n; i++) {
        char name[16];
        LVITEMA it;
        snprintf(name, sizeof name, "item %02d", i);
        memset(&it, 0, sizeof it);
        it.mask = LVIF_TEXT | (il ? LVIF_IMAGE : 0);
        it.iItem = i;
        it.pszText = name;
        SendMessageA(lv, LVM_INSERTITEMA, 0, (LPARAM)&it);
    }
    return lv;
}

static RECT item_rect(HWND lv, int i, int code)
{
    RECT r;
    memset(&r, 0, sizeof r);
    r.left = code;
    SendMessageA(lv, LVM_GETITEMRECT, (WPARAM)i, (LPARAM)&r);
    return r;
}

static int hit(HWND lv, int x, int y)
{
    LVHITTESTINFO h;
    memset(&h, 0, sizeof h);
    h.pt.x = x;
    h.pt.y = y;
    return (int)SendMessageA(lv, LVM_HITTEST, 0, (LPARAM)&h);
}

int main(void)
{
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = host_proc;
    wc.lpszClassName = "weenlvrows";
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    RegisterClassA(&wc);
    g_host = CreateWindowExA(0, "weenlvrows", "rows", WS_POPUP | WS_VISIBLE,
                             0, 0, 600, 400, NULL, NULL, NULL, NULL);

    HIMAGELIST il16 = ImageList_Create(16, 16, ILC_COLOR, 2, 0);
    HIMAGELIST il24 = ImageList_Create(24, 24, ILC_COLOR, 2, 0);
    int zero = ween_strike_text_width(ween_gui_font(), "0", 1);

    /* List */
    {
        HWND lv = make_list(LVS_LIST, il16, 40);
        RECT a = item_rect(lv, 0, LVIR_BOUNDS), b = item_rect(lv, 1, LVIR_BOUNDS);
        RECT c = item_rect(lv, 15, LVIR_BOUNDS), d = item_rect(lv, 14, LVIR_BOUNDS);
        RECT ic = item_rect(lv, 1, LVIR_ICON), lb = item_rect(lv, 1, LVIR_LABEL);
        CHECK(b.top - a.top == 17, "List rows are seventeen apart with 16-pixel pictures");
        CHECK(a.right - a.left == 16 * zero + 16,
              "a List column is sixteen of the font's 0 and the picture");
        CHECK(zero != 6 || a.right - a.left == 112, "112 in the dialog font");
        CHECK(d.top == 14 * 17 && c.left == a.right && c.top == 0,
              "272 tall holds fifteen rows: the bar's room is kept");
        CHECK(ic.left == 0 && ic.right == 16 && lb.left == 16 && lb.right == a.right,
              "the picture at the left of the cell, the name after it");
        CHECK(hit(lv, 4, 17) == 1 && hit(lv, 100, 33) == 1 && hit(lv, 100, 34) == 2,
              "a List cell answers across its whole width and height");
        SendMessageA(lv, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)il24);
        a = item_rect(lv, 0, LVIR_BOUNDS);
        b = item_rect(lv, 1, LVIR_BOUNDS);
        CHECK(b.top - a.top == 25 && a.right - a.left == 16 * zero + 24,
              "24-pixel pictures make rows of 25 and widen the column by 8");
        CHECK(SendMessageA(lv, LVM_SETCOLUMNWIDTH, 1, 150) == FALSE,
              "only column 0 names a List view's width");
        SendMessageA(lv, LVM_SETCOLUMNWIDTH, 0, 150);
        c = item_rect(lv, 10, LVIR_BOUNDS);
        CHECK(c.left == 150, "LVM_SETCOLUMNWIDTH on column 0 sets it");
        DestroyWindow(lv);
    }
    /* the width is not worked out again for a font given later */
    {
        HWND lv = make_list(LVS_LIST, il16, 4);
        HFONT big = CreateFontA(-21, 0, 0, 0, FW_NORMAL, 0, 0, 0, 0, 0, 0, 0, 0,
                                "Arial");
        RECT a;
        SendMessageA(lv, WM_SETFONT, (WPARAM)big, FALSE);
        a = item_rect(lv, 0, LVIR_BOUNDS);
        CHECK(a.right - a.left == 16 * zero + 16,
              "a font given after the pictures leaves the column as it was");
        DestroyWindow(lv);
        DeleteObject(big);
    }
    /* Small Icons */
    {
        HWND lv = make_list(LVS_SMALLICON, il16, 40);
        RECT a = item_rect(lv, 0, LVIR_BOUNDS), b = item_rect(lv, 1, LVIR_BOUNDS);
        int tw = ween_strike_text_width(ween_gui_font(), "item 00", 7);
        CHECK(b.left - a.left == 16 * zero + 16 && b.top == a.top,
              "Small Icons cells go across, as wide as a List column");
        CHECK(a.right - a.left == 16 + tw + 4,
              "a Small Icons item is its picture and its name and four");
        CHECK(hit(lv, 10, 5) == 0 && hit(lv, a.right + 2, 5) == -1,
              "and past its name a click is on the background");
        DestroyWindow(lv);
    }
    /* Details: the first row under the header, two lower after the
     * extended style is set, whatever it says */
    {
        HWND lv = make_list(LVS_REPORT, il16, 4);
        RECT a = item_rect(lv, 0, LVIR_BOUNDS);
        CHECK(a.top == 17 && a.bottom == 34, "a Details row starts right under the header");
        SendMessageA(lv, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, 0);
        a = item_rect(lv, 0, LVIR_BOUNDS);
        CHECK(a.top == 19, "and two lower once LVM_SETEXTENDEDLISTVIEWSTYLE is sent");
        DestroyWindow(lv);
    }
    /* Details drawn by the owner */
    {
        HWND lv = make_list(LVS_REPORT | LVS_OWNERDRAWFIXED | LVS_SHOWSELALWAYS,
                            il16, 3);
        LVITEMA it;
        MSG m;
        memset(&it, 0, sizeof it);
        it.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
        it.state = LVIS_SELECTED | LVIS_FOCUSED;
        SendMessageA(lv, LVM_SETITEMSTATE, 1, (LPARAM)&it);
        g_draws = 0;
        memset(g_drawn, 0, sizeof g_drawn);
        InvalidateRect(lv, NULL, TRUE);
        UpdateWindow(g_host);
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
            DispatchMessageA(&m);
        CHECK(g_draws >= 3, "each row comes to the parent as WM_DRAWITEM");
        CHECK(g_drawn[1].CtlType == ODT_LISTVIEW && g_drawn[1].itemID == 1 &&
                  g_drawn[1].hwndItem == lv,
              "as a list view's, about its own row");
        CHECK(g_drawn[1].rcItem.left == 0 && g_drawn[1].rcItem.top == 34 &&
                  g_drawn[1].rcItem.right == 150 && g_drawn[1].rcItem.bottom == 51,
              "with the row's rectangle, the width of the columns");
        CHECK((g_drawn[1].itemState & ODS_SELECTED) &&
                  !(g_drawn[0].itemState & ODS_SELECTED),
              "selected without the focus when the selection always shows");
        {
            LVHITTESTINFO h;
            memset(&h, 0, sizeof h);
            h.pt.x = 120;
            h.pt.y = 60;
            CHECK(SendMessageA(lv, LVM_HITTEST, 0, (LPARAM)&h) == 2 &&
                      h.flags == LVHT_ONITEM,
                  "a point far right of the name hits the row, on the item");
        }
        DestroyWindow(lv);
    }

    /* the headings may pass the view by two pixels before the horizontal
     * bar comes: it would take a row off what Details shows */
    {
        HWND lv = make_list(LVS_REPORT, il16, 25);
        int per[4];
        static const int cx[4] = {475, 476, 490, 492};
        for (int k = 0; k < 4; k++) {
            if (k == 2) {
                DestroyWindow(lv);
                lv = make_list(LVS_REPORT, il16, 5);
            }
            SendMessageA(lv, LVM_SETCOLUMNWIDTH, 0, cx[k]);
            per[k] = (int)SendMessageA(lv, LVM_GETCOUNTPERPAGE, 0, 0);
        }
        CHECK(per[0] == 15 && per[1] == 14,
              "Details beside its vertical bar: no horizontal bar for headings "
              "2 wider than the view (15 rows), one for 3 wider (14)");
        CHECK(per[2] == 15 && per[3] == 14,
              "Details with no vertical bar: the same two pixels");
        DestroyWindow(lv);
        lv = make_list(LVS_LIST, il16, 25);
        CHECK(SendMessageA(lv, LVM_GETCOUNTPERPAGE, 0, 0) == 60,
              "List: a page is the columns shown whole, 4 of 15 in 489");
        DestroyWindow(lv);
    }

    /* focus rectangles the keyboard asked for stay through a click */
    {
        HWND lv = make_list(LVS_LIST | LVS_SHOWSELALWAYS, il16, 5);
        SendMessageA(g_host, WM_CHANGEUISTATE,
                     MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0);
        SendMessageA(lv, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(300, 200));
        SendMessageA(lv, WM_LBUTTONUP, 0, MAKELPARAM(300, 200));
        CHECK(!(SendMessageA(lv, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS),
              "a click in the list leaves the focus rectangle the keyboard "
              "asked for");
        DestroyWindow(lv);
    }

    /* a list of one selection keeps one when the program picks another */
    {
        HWND lv = make_list(LVS_LIST | LVS_SINGLESEL, il16, 5);
        LVITEMA it;
        memset(&it, 0, sizeof it);
        it.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
        it.state = LVIS_SELECTED | LVIS_FOCUSED;
        SendMessageA(lv, LVM_SETITEMSTATE, 0, (LPARAM)&it);
        SendMessageA(lv, LVM_SETITEMSTATE, 2, (LPARAM)&it);
        CHECK(SendMessageA(lv, LVM_GETSELECTEDCOUNT, 0, 0) == 1 &&
                  SendMessageA(lv, LVM_GETITEMSTATE, 0, LVIS_SELECTED) == 0 &&
                  SendMessageA(lv, LVM_GETITEMSTATE, 2, LVIS_SELECTED) ==
                      LVIS_SELECTED,
              "LVS_SINGLESEL: selecting a row drops the one selected before");
        DestroyWindow(lv);
    }

    /* the lists are the test's own: a view does not free a list it shares */
    ImageList_Destroy(il16);
    ImageList_Destroy(il24);
    DestroyWindow(g_host);
    printf("%s\n", g_failures ? "FAILED" : "all passed");
    return g_failures ? 1 : 0;
}
