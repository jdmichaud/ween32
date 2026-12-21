/* The window of documents (class MDICLIENT) and its children: the workbook
 * windows of a spreadsheet, each a child with a caption, one of them active.
 *
 * What is here is what a program with documents needs: creating and
 * destroying a child, which child is active and telling the two that change,
 * maximising and restoring through the client, the next and the previous
 * child, arranging the icons, and the three keys. **Left out**: WM_MDITILE,
 * WM_MDICASCADE, the list of windows a client keeps in a menu, and the
 * buttons of a maximised child in the menu bar of the frame. The first
 * program written against this draws its own menu bar and arranges its
 * windows by its own rules.
 *
 * The order of the children is their stacking order, the first on top, and
 * the active child is the first one. */

#include <string.h>

#include "ween_internal.h"

static int is_client(const struct ween_wnd *w)
{
    return w && w->mdi_client;
}

/* A child that can be made active: shown, and not disabled. */
static int can_activate(const struct ween_wnd *c)
{
    return c->visible && !(c->style & WS_DISABLED) && !c->destroyed;
}

static void to_top(struct ween_wnd *child)
{
    if (child->parent->first_child != child)
        SetWindowPos(child, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
}

/* Behind every sibling: what the next-window key does to the child it
 * leaves. */
static void to_bottom(struct ween_wnd *child)
{
    struct ween_wnd **link = &child->parent->first_child;
    while (*link && *link != child)
        link = &(*link)->next_sibling;
    if (!*link || !child->next_sibling)
        return;
    *link = child->next_sibling;
    while (*link)
        link = &(*link)->next_sibling;
    *link = child;
    child->next_sibling = NULL;
    InvalidateRect(child->parent, NULL, TRUE);
}

/* Makes `child` the active child of `client` (NULL: none). The child that
 * was active hears WM_NCACTIVATE and WM_MDIACTIVATE first, then the new one
 * hears WM_CHILDACTIVATE, WM_NCACTIVATE and WM_MDIACTIVATE, as in win32. A
 * maximised child hands its state on: the new one is maximised and the old
 * one restored. */
static void activate(struct ween_wnd *client, struct ween_wnd *child)
{
    struct ween_wnd *was = client->mdi_active;
    int maximised = was && was->maximized;
    if (was == child)
        return;
    if (was) {
        SendMessageA(was, WM_NCACTIVATE, FALSE, 0);
        SendMessageA(was, WM_MDIACTIVATE, (WPARAM)was, (LPARAM)child);
    }
    client->mdi_active = child;
    if (!child) {
        InvalidateRect(client, NULL, TRUE);
        return;
    }
    /* One child at most is maximised: the one that takes the place of a
     * maximised one is maximised in its turn, and the other restored, also
     * when the new one was made maximised. */
    if (maximised && !child->minimized) {
        if (!child->maximized)
            ween_maximize(child);
        ween_restore(was);
    }
    to_top(child);
    SendMessageA(child, WM_CHILDACTIVATE, 0, 0);
    SendMessageA(child, WM_NCACTIVATE, TRUE, 0);
    /* the keyboard follows while the frame is the active window */
    if (GetActiveWindow() == ween_top_level(client))
        SetFocus(child);
    SendMessageA(child, WM_MDIACTIVATE, (WPARAM)was, (LPARAM)child);
    InvalidateRect(client, NULL, TRUE);
}

/* The child the next-window key goes to from `from`: the one under it in
 * the stacking order, or, going back, the last one. An icon is passed over
 * while a window that is not one can be had. */
static struct ween_wnd *neighbour(struct ween_wnd *client,
                                  struct ween_wnd *from, int back, int icons)
{
    struct ween_wnd *found = NULL;
    for (struct ween_wnd *c = client->first_child; c; c = c->next_sibling) {
        if (c == from || !can_activate(c) || (c->minimized && !icons))
            continue;
        if (!back)
            return c; /* the first one that is not `from` */
        found = c;    /* the last one */
    }
    return found;
}

static struct ween_wnd *next_child(struct ween_wnd *client,
                                   struct ween_wnd *from, int back)
{
    struct ween_wnd *n = neighbour(client, from, back, 0);
    return n ? n : neighbour(client, from, back, 1);
}

/* A child was made in `client`, or shown in it: it becomes the active one,
 * maximised if the active one is. Called by CreateWindowEx for a child with
 * WS_EX_MDICHILD. */
void ween_mdi_adopt(struct ween_wnd *client, struct ween_wnd *child)
{
    if (!is_client(client) || !child->visible)
        return;
    activate(client, child);
}

/* A child of a client was made an icon, by its button or by ShowWindow. An
 * icon is not worked in: the next window becomes active, if there is one
 * that is not an icon, as the window of documents of Windows does when a
 * child tells it of its new size. */
void ween_mdi_minimized(struct ween_wnd *client, struct ween_wnd *child)
{
    struct ween_wnd *to;
    if (!is_client(client) || client->mdi_active != child)
        return;
    to = neighbour(client, child, 0, 0);
    if (to) {
        to_bottom(child);
        activate(client, to);
    }
}

/* A child of a client is going: the next one becomes active first. */
void ween_mdi_forget(struct ween_wnd *client, struct ween_wnd *child)
{
    if (!is_client(client) || client->mdi_active != child)
        return;
    if (client->destroyed) {
        client->mdi_active = NULL;
        return;
    }
    activate(client, next_child(client, child, 0));
}

/* A press in a child of a client makes it the active one. */
int ween_mdi_pressed(struct ween_wnd *child)
{
    if (!child->parent || !is_client(child->parent))
        return 0;
    if (can_activate(child))
        activate(child->parent, child);
    return 1;
}

/* Whether the caption of `child` is drawn active, its top-level window being
 * the active one: in a client only the active child is. */
int ween_mdi_caption_active(const struct ween_wnd *child)
{
    return !child->parent || !is_client(child->parent) ||
           child->parent->mdi_active == child;
}

static LRESULT CALLBACK client_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        const CREATESTRUCTA *cs = (const CREATESTRUCTA *)lp;
        const CLIENTCREATESTRUCT *ccs =
            cs ? (const CLIENTCREATESTRUCT *)cs->lpCreateParams : NULL;
        wnd->mdi_client = 1;
        wnd->mdi_first_id = ccs ? ccs->idFirstChild : 0;
        return 0;
    }
    case WM_MDICREATE: {
        const MDICREATESTRUCTA *m = (const MDICREATESTRUCTA *)lp;
        DWORD style;
        if (!m)
            return 0;
        /* the styles of a document, unless the client was made to take the
         * child's as they are */
        style = m->style;
        if (!(wnd->style & MDIS_ALLCHILDSTYLES))
            style = (style & (WS_MINIMIZE | WS_MAXIMIZE | WS_HSCROLL |
                              WS_VSCROLL | WS_DISABLED)) |
                    WS_CAPTION | WS_SYSMENU | WS_THICKFRAME |
                    WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPSIBLINGS;
        return (LRESULT)CreateWindowExA(
            WS_EX_MDICHILD, m->szClass, m->szTitle,
            style | WS_CHILD | WS_VISIBLE, m->x, m->y, m->cx, m->cy, wnd,
            (HMENU)(UINT_PTR)(wnd->mdi_first_id + wnd->mdi_made), m->hOwner,
            (LPVOID)m->lParam);
    }
    case WM_MDIDESTROY: {
        struct ween_wnd *child = (struct ween_wnd *)wp;
        if (child && child->parent == wnd)
            DestroyWindow(child);
        return 0;
    }
    case WM_MDIACTIVATE: {
        struct ween_wnd *child = (struct ween_wnd *)wp;
        if (child && child->parent == wnd && can_activate(child))
            activate(wnd, child);
        return 0;
    }
    case WM_MDIGETACTIVE:
        if (lp)
            *(BOOL *)lp = wnd->mdi_active && wnd->mdi_active->maximized;
        return (LRESULT)wnd->mdi_active;
    case WM_MDIMAXIMIZE: {
        struct ween_wnd *child = (struct ween_wnd *)wp;
        if (child && child->parent == wnd) {
            /* the active child is the maximised one: one made maximised
             * comes to the front */
            ween_maximize(child);
            if (can_activate(child))
                activate(wnd, child);
        }
        return 0;
    }
    case WM_MDIRESTORE: {
        struct ween_wnd *child = (struct ween_wnd *)wp;
        if (child && child->parent == wnd)
            ween_restore(child);
        return 0;
    }
    case WM_MDINEXT: {
        /* Next: the active child goes behind the others and the one then on
         * top becomes active. Previous: the last one comes to the front. */
        struct ween_wnd *from = wp ? (struct ween_wnd *)wp : wnd->mdi_active;
        struct ween_wnd *to;
        if (!from || from->parent != wnd)
            return 0;
        to = next_child(wnd, from, lp != 0);
        if (!to)
            return 0;
        if (!lp)
            to_bottom(from);
        activate(wnd, to);
        return 0;
    }
    case WM_MDIICONARRANGE:
        ween_arrange_icons(wnd);
        return 0;
    case WM_SETFOCUS:
        /* the keyboard belongs to the active child */
        if (wnd->mdi_active && can_activate(wnd->mdi_active))
            SetFocus(wnd->mdi_active);
        return 0;
    default:
        break;
    }
    return DefWindowProcA(wnd, msg, wp, lp);
}

void ween_register_mdi(void)
{
    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = client_proc;
    wc.lpszClassName = "MDICLIENT";
    wc.hbrBackground = (HBRUSH)(UINT_PTR)(COLOR_APPWORKSPACE + 1);
    RegisterClassA(&wc);
}

/* What the procedure of a child does before DefWindowProc: 1 when the
 * message is answered, with the answer in `out`. */
static int child_default(HWND wnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT *out)
{
    struct ween_wnd *client = wnd ? wnd->parent : NULL;
    (void)lp;
    *out = 0;
    if (!is_client(client))
        return 0;
    switch (msg) {
    case WM_SETFOCUS:
        /* a child given the keyboard is the active one */
        if (client->mdi_active != wnd && can_activate(wnd))
            activate(client, wnd);
        return 0;
    case WM_CLOSE:
        SendMessageA(client, WM_MDIDESTROY, (WPARAM)wnd, 0);
        return 1;
    case WM_SYSCOMMAND:
        switch (wp & 0xfff0) {
        case SC_NEXTWINDOW:
            SendMessageA(client, WM_MDINEXT, (WPARAM)wnd, 0);
            return 1;
        case SC_PREVWINDOW:
            SendMessageA(client, WM_MDINEXT, (WPARAM)wnd, 1);
            return 1;
        case SC_MAXIMIZE:
            SendMessageA(client, WM_MDIMAXIMIZE, (WPARAM)wnd, 0);
            return 1;
        case SC_MINIMIZE:
            ween_minimize(wnd);
            return 1;
        case SC_RESTORE:
            ween_restore(wnd);
            if (can_activate(wnd))
                activate(client, wnd);
            return 1;
        default:
            return 0;
        }
    default:
        return 0;
    }
}

LRESULT DefMDIChildProcA(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT out;
    if (child_default(wnd, msg, wp, lp, &out))
        return out;
    return DefWindowProcA(wnd, msg, wp, lp);
}

LRESULT DefMDIChildProcW(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT out;
    if (child_default(wnd, msg, wp, lp, &out))
        return out;
    return DefWindowProcW(wnd, msg, wp, lp);
}

/* What the procedure of the frame does before DefWindowProc. */
static int frame_default(HWND wnd, HWND client, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)wp;
    (void)lp;
    if (!wnd || !is_client(client))
        return 0;
    switch (msg) {
    case WM_SIZE: {
        /* the client fills the frame; a program with bars of its own
         * answers WM_SIZE itself and places the client between them */
        RECT r;
        GetClientRect(wnd, &r);
        MoveWindow(client, 0, 0, r.right, r.bottom, TRUE);
        return 1;
    }
    case WM_SETFOCUS:
        SetFocus(client);
        return 1;
    default:
        return 0;
    }
}

LRESULT DefFrameProcA(HWND wnd, HWND client, UINT msg, WPARAM wp, LPARAM lp)
{
    if (frame_default(wnd, client, msg, wp, lp))
        return 0;
    return DefWindowProcA(wnd, msg, wp, lp);
}

LRESULT DefFrameProcW(HWND wnd, HWND client, UINT msg, WPARAM wp, LPARAM lp)
{
    if (frame_default(wnd, client, msg, wp, lp))
        return 0;
    return DefWindowProcW(wnd, msg, wp, lp);
}

/* The three keys of the windows of documents: Ctrl+F6 and Ctrl+Tab go to
 * the next child, with Shift to the previous one, and Ctrl+F4 closes the
 * active one. Each is sent to the active child as its system command. */
BOOL TranslateMDISysAccel(HWND client, LPMSG msg)
{
    struct ween_wnd *child;
    WPARAM command;
    if (!is_client(client) || !msg || msg->message != WM_KEYDOWN)
        return FALSE;
    child = client->mdi_active;
    if (!child || !(GetKeyState(VK_CONTROL) & 0x8000) ||
        (GetKeyState(VK_MENU) & 0x8000))
        return FALSE;
    if (msg->wParam == VK_F6 || msg->wParam == VK_TAB)
        command = (GetKeyState(VK_SHIFT) & 0x8000) ? SC_PREVWINDOW
                                                   : SC_NEXTWINDOW;
    else if (msg->wParam == VK_F4)
        command = SC_CLOSE;
    else
        return FALSE;
    SendMessageA(child, WM_SYSCOMMAND, command, 0);
    return TRUE;
}

HWND CreateMDIWindowA(LPCSTR class_name, LPCSTR title, DWORD style, int x,
                      int y, int w, int h, HWND client, HINSTANCE inst,
                      LPARAM param)
{
    return CreateWindowExA(WS_EX_MDICHILD, class_name, title,
                           style | WS_CHILD, x, y, w, h, client, NULL, inst,
                           (LPVOID)param);
}

HWND CreateMDIWindowW(LPCWSTR class_name, LPCWSTR title, DWORD style, int x,
                      int y, int w, int h, HWND client, HINSTANCE inst,
                      LPARAM param)
{
    return CreateWindowExW(WS_EX_MDICHILD, class_name, title,
                           style | WS_CHILD, x, y, w, h, client, NULL, inst,
                           (LPVOID)param);
}
