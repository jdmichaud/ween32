/* What gets painted when a few windows ask for it.
 *
 * Windows keeps an update region per window: two controls far apart that each
 * ask for a repaint are each painted, and the one between them is not. ween32
 * paints a top-level's tree into one surface, once per rectangle of a short
 * list, and this is what holds it to the same answer. It matters beyond the
 * cost: a control that forgets to invalidate itself must stay unpainted here
 * as it would on Windows, or a test that repaints part against whole cannot
 * see the bug. */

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

enum { NKIDS = 12 };

static HWND g_kids[NKIDS];
static int g_paints[NKIDS];
static RECT g_rc[NKIDS]; /* the rcPaint of each one's last paint */

static int kid_index(HWND wnd)
{
    for (int i = 0; i < NKIDS; i++)
        if (g_kids[i] == wnd)
            return i;
    return -1;
}

static LRESULT CALLBACK kid_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        int i = kid_index(wnd);
        HDC dc = BeginPaint(wnd, &ps);
        (void)dc;
        if (i >= 0) {
            g_paints[i]++;
            g_rc[i] = ps.rcPaint;
        }
        EndPaint(wnd, &ps);
        return 0;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

static void reset(void)
{
    memset(g_paints, 0, sizeof g_paints);
}

int main(void)
{
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = DefWindowProcA;
    wc.lpszClassName = "weendmghost";
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    RegisterClassA(&wc);
    wc.lpfnWndProc = kid_proc;
    wc.lpszClassName = "weendmgkid";
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    RegisterClassA(&wc);

    HWND host = CreateWindowExA(0, "weendmghost", "damage",
                                WS_POPUP | WS_VISIBLE, 0, 0, 640, 200, NULL,
                                NULL, NULL, NULL);
    CHECK(host != NULL, "a window to paint in");
    /* A row of twelve, 40 wide and 50 apart: far enough apart that the box
     * around any two of them holds the ones in between. */
    for (int i = 0; i < NKIDS; i++)
        g_kids[i] = CreateWindowExA(0, "weendmgkid", "", WS_CHILD | WS_VISIBLE,
                                    10 + i * 50, 20, 40, 40, host, NULL, NULL,
                                    NULL);
    UpdateWindow(host);
    CHECK(g_paints[0] == 1 && g_paints[NKIDS - 1] == 1,
          "the first paint reaches every child");

    /* ---- two far apart, and the one between ---- */
    reset();
    {
        RECT small = { 2, 2, 8, 8 };
        InvalidateRect(g_kids[0], &small, FALSE);
        InvalidateRect(g_kids[2], &small, FALSE);
    }
    UpdateWindow(host);
    CHECK(g_paints[0] == 1, "the first window that asked is painted");
    CHECK(g_paints[2] == 1, "and the second");
    CHECK(g_paints[1] == 0, "the window between them is not painted");
    CHECK(g_rc[0].left == 2 && g_rc[0].top == 2 && g_rc[0].right == 8 &&
              g_rc[0].bottom == 8,
          "each is told only its own rectangle");
    CHECK(g_paints[3] == 0 && g_paints[NKIDS - 1] == 0,
          "nor any other window");

    /* ---- asking twice for the same pixels paints them once ---- */
    reset();
    InvalidateRect(g_kids[4], NULL, FALSE);
    {
        RECT inner = { 5, 5, 20, 20 };
        InvalidateRect(g_kids[4], &inner, FALSE);
    }
    InvalidateRect(g_kids[4], NULL, FALSE);
    UpdateWindow(host);
    CHECK(g_paints[4] == 1, "a rectangle inside another adds no paint");

    /* ---- overlapping rectangles become one ---- */
    reset();
    {
        RECT a = { 0, 0, 30, 30 }, b = { 20, 20, 40, 40 };
        InvalidateRect(g_kids[6], &a, FALSE);
        InvalidateRect(g_kids[6], &b, FALSE);
    }
    UpdateWindow(host);
    CHECK(g_paints[6] == 1 && g_rc[6].left == 0 && g_rc[6].right == 40,
          "two that overlap are painted once, as their box");

    /* ---- more than the list holds ---- */
    reset();
    for (int i = 0; i < NKIDS; i += 2)
        InvalidateRect(g_kids[i], NULL, FALSE);
    CHECK(host->ndamage <= WEEN_DAMAGE_MAX, "the list never overflows");
    UpdateWindow(host);
    {
        int all = 1;
        for (int i = 0; i < NKIDS; i += 2)
            if (g_paints[i] != 1)
                all = 0;
        CHECK(all, "every window that asked is painted, once");
    }
    /* Six asked and the list holds eight, so nothing needed merging: none of
     * the five between them is touched. */
    {
        int none = 1;
        for (int i = 1; i < NKIDS - 1; i += 2)
            if (g_paints[i])
                none = 0;
        CHECK(none, "and none of those between them");
    }

    reset();
    for (int i = 0; i < NKIDS; i++) {
        RECT dot = { 10, 10, 12, 12 };
        InvalidateRect(g_kids[i], &dot, FALSE);
    }
    CHECK(host->ndamage == WEEN_DAMAGE_MAX,
          "twelve far apart fill the list and stop there");
    UpdateWindow(host);
    {
        int all = 1;
        for (int i = 0; i < NKIDS; i++)
            if (g_paints[i] != 1)
                all = 0;
        CHECK(all, "merged, every one of them is still painted once");
    }
    CHECK(host->ndamage == 0, "and the list is empty after the paint");

    /* ---- and one alone is one alone ---- */
    reset();
    InvalidateRect(g_kids[1], NULL, FALSE);
    UpdateWindow(host);
    CHECK(g_paints[1] == 1 && g_paints[0] == 0 && g_paints[2] == 0,
          "one window alone paints alone");

    DestroyWindow(host);
    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("damage_test: all passed\n");
    return 0;
}
