/* Unicode windows: the W forms of the window calls, and the conversion of
 * the messages that carry text between the two forms.
 *
 * Windows keeps a window's procedure in one of two character sets. One
 * registered with RegisterClassW, or put in place with SetWindowLongPtrW,
 * takes UTF-16: WM_SETTEXT hands it a wide string, WM_CHAR a UTF-16 code
 * unit. Every other procedure takes code page 1252. A message sent in the
 * form the procedure does not take is converted on the way in, and what the
 * procedure writes back -- the text WM_GETTEXT asks for -- on the way out.
 * That is what lets an ANSI program and a Unicode one, or a Unicode program
 * and the ANSI controls this library still draws, talk to each other: a
 * character code page 1252 has no byte for reaches an ANSI procedure as a
 * question mark, as on Windows.
 *
 * Which procedures take UTF-16 is known from where they came in: a table of
 * the procedures registered or set in their W form. Windows hands back a
 * thunk from GetWindowLongPtr when the two sets differ; here the procedure
 * itself is handed back and CallWindowProc looks it up in the table, which
 * comes to the same for a program that subclasses a window and calls on. */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ween_internal.h"

/* ---- text ----------------------------------------------------------------- */

int ween_wide_len(const WCHAR *s)
{
    int n = 0;
    while (s && s[n])
        n++;
    return n;
}

WCHAR ween_wide_char(unsigned ch)
{
    return ch < 0x100 ? ween_ansi_char((unsigned char)ch) : (WCHAR)ch;
}

/* One code unit at a time: half of a surrogate pair has no byte either, so
 * a pair comes out as two question marks and a text keeps its length in
 * both forms, which is what WM_GETTEXTLENGTH relies on. */
unsigned ween_narrow_char(unsigned ch)
{
    int b = ween_ansi_byte((uint16_t)ch);
    return b < 0 ? '?' : (unsigned)b;
}

WCHAR *ween_wide_dup(const char *text)
{
    size_t n;
    WCHAR *w;
    if (!text)
        return NULL;
    n = strlen(text);
    w = malloc((n + 1) * sizeof *w);
    if (!w)
        return NULL;
    for (size_t i = 0; i < n; i++)
        w[i] = ween_ansi_char((unsigned char)text[i]);
    w[n] = 0;
    return w;
}

char *ween_narrow_dup(const WCHAR *text)
{
    int n;
    char *a;
    if (!text)
        return NULL;
    n = ween_wide_len(text);
    a = malloc((size_t)n + 1);
    if (!a)
        return NULL;
    for (int i = 0; i < n; i++)
        a[i] = (char)ween_narrow_char(text[i]);
    a[n] = 0;
    return a;
}

/* A name that is a number in a pointer -- an atom, a resource ordinal --
 * is the same in both forms. */
static int is_number(const void *p)
{
    return ((uintptr_t)p >> 16) == 0;
}

static void narrow_into(char *out, const WCHAR *in, int n)
{
    for (int i = 0; i < n; i++)
        out[i] = (char)ween_narrow_char(in[i]);
}

static void wide_into(WCHAR *out, const char *in, int n)
{
    for (int i = 0; i < n; i++)
        out[i] = ween_ansi_char((unsigned char)in[i]);
}

/* ---- which procedures take UTF-16 ------------------------------------------ */

static WNDPROC *g_wprocs;
static int g_nwprocs, g_wprocs_cap;

int ween_proc_is_unicode(WNDPROC proc)
{
    for (int i = 0; i < g_nwprocs; i++)
        if (g_wprocs[i] == proc)
            return 1;
    return 0;
}

void ween_proc_mark_unicode(WNDPROC proc)
{
    if (!proc || ween_proc_is_unicode(proc))
        return;
    if (g_nwprocs == g_wprocs_cap) {
        int cap = g_wprocs_cap ? g_wprocs_cap * 2 : 32;
        WNDPROC *grown = realloc(g_wprocs, (size_t)cap * sizeof *grown);
        if (!grown)
            return;
        g_wprocs = grown;
        g_wprocs_cap = cap;
    }
    g_wprocs[g_nwprocs++] = proc;
}

/* ---- a window's text ------------------------------------------------------- */

static int same_text(const WCHAR *w, const char *a)
{
    int i = 0;
    for (; w[i] && a[i]; i++)
        if (ween_narrow_char(w[i]) != (unsigned char)a[i])
            return 0;
    return !w[i] && !a[i];
}

/* The bytes and, on a Unicode window, the UTF-16 they came from. Text set
 * in code page 1252 replaces the UTF-16 only when it says something else:
 * an ANSI procedure that hands WM_SETTEXT on to the Unicode one it
 * subclassed passes the text through code page 1252, and what code page
 * 1252 could not say would be lost on the way. */
int ween_wnd_sync_wide(struct ween_wnd *w)
{
    WCHAR *wide;
    if (!w->unicode)
        return 1;
    if (w->wtext && same_text(w->wtext, w->text))
        return 1;
    wide = ween_wide_dup(w->text);
    if (!wide)
        return 0;
    free(w->wtext);
    w->wtext = wide;
    return 1;
}

int ween_wnd_set_text_w(struct ween_wnd *w, const WCHAR *text)
{
    static const WCHAR empty[1];
    int n;
    WCHAR *wide = NULL;
    if (!text)
        text = empty;
    n = ween_wide_len(text);
    if (w->unicode) {
        wide = malloc(((size_t)n + 1) * sizeof *wide);
        if (!wide)
            return 0;
        memcpy(wide, text, ((size_t)n + 1) * sizeof *wide);
    }
    if (!ween_wnd_reserve_text(w, n)) {
        free(wide);
        return 0;
    }
    narrow_into(w->text, text, n);
    w->text[n] = 0;
    if (w->unicode) {
        free(w->wtext);
        w->wtext = wide;
    }
    return 1;
}

void ween_wnd_set_unicode(struct ween_wnd *w, int unicode)
{
    if (!w || w->unicode == !!unicode)
        return;
    w->unicode = !!unicode;
    if (w->unicode) {
        ween_wnd_sync_wide(w);
    } else {
        free(w->wtext);
        w->wtext = NULL;
    }
}

/* ---- the messages that change with the form --------------------------------- */

enum carry {
    CARRY_NONE,
    CARRY_STRING,   /* lp is a string handed in */
    CARRY_GETTEXT,  /* wp is the room, lp the buffer the text goes into */
    CARRY_CHAR,     /* wp is a character */
    CARRY_LOWCHAR,  /* the low word of wp is one */
    CARRY_CREATE,   /* lp is a CREATESTRUCT */
    CARRY_GETLINE,  /* EM_GETLINE: the room is in the buffer's first word */
    CARRY_ITEMTEXT, /* LB_GETTEXT, CB_GETLBTEXT: as long as its _GETTEXTLEN */
    CARRY_RESULTCHAR /* the answer is a character */
};

static int class_is(HWND wnd, const char *name)
{
    const char *c = wnd && wnd->cls ? wnd->cls->name : NULL;
    if (!c)
        return 0;
    for (; *c && *name; c++, name++) {
        char x = *c, y = *name;
        if (x >= 'a' && x <= 'z')
            x = (char)(x - 'a' + 'A');
        if (y >= 'a' && y <= 'z')
            y = (char)(y - 'a' + 'A');
        if (x != y)
            return 0;
    }
    return !*c && !*name;
}

/* A list that draws its items itself and was not asked to keep strings
 * holds a number for each item, not a text, and that is handed through. */
static int list_has_strings(HWND wnd, int combo)
{
    DWORD owner = combo ? (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)
                        : (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE);
    DWORD keeps = combo ? CBS_HASSTRINGS : LBS_HASSTRINGS;
    return !(wnd->style & owner) || (wnd->style & keeps);
}

int ween_msg_has_char(UINT msg)
{
    switch (msg) {
    case WM_CHAR:
    case WM_DEADCHAR:
    case WM_SYSCHAR:
    case WM_SYSDEADCHAR:
        return 1;
    default:
        return 0;
    }
}

static enum carry carry_of(HWND wnd, UINT msg)
{
    switch (msg) {
    case WM_SETTEXT:
    case WM_SETTINGCHANGE:
        return CARRY_STRING;
    case WM_GETTEXT:
        return CARRY_GETTEXT;
    case WM_CHAR:
    case WM_DEADCHAR:
    case WM_SYSCHAR:
    case WM_SYSDEADCHAR:
        return CARRY_CHAR;
    case WM_MENUCHAR:
    case WM_CHARTOITEM:
        return CARRY_LOWCHAR;
    case WM_CREATE:
    case WM_NCCREATE:
        return CARRY_CREATE;
    default:
        break;
    }
    if (class_is(wnd, "EDIT"))
        switch (msg) {
        case EM_REPLACESEL:
            return CARRY_STRING;
        case EM_GETLINE:
            return CARRY_GETLINE;
        case EM_SETPASSWORDCHAR:
            return CARRY_CHAR;
        case EM_GETPASSWORDCHAR:
            return CARRY_RESULTCHAR;
        default:
            return CARRY_NONE;
        }
    if (class_is(wnd, "LISTBOX") && list_has_strings(wnd, 0))
        switch (msg) {
        case LB_ADDSTRING:
        case LB_INSERTSTRING:
        case LB_FINDSTRING:
        case LB_FINDSTRINGEXACT:
        case LB_SELECTSTRING:
        case LB_DIR:
            return CARRY_STRING;
        case LB_GETTEXT:
            return CARRY_ITEMTEXT;
        default:
            return CARRY_NONE;
        }
    if (class_is(wnd, "COMBOBOX") && list_has_strings(wnd, 1))
        switch (msg) {
        case CB_ADDSTRING:
        case CB_INSERTSTRING:
        case CB_FINDSTRING:
        case CB_FINDSTRINGEXACT:
        case CB_SELECTSTRING:
        case CB_DIR:
            return CARRY_STRING;
        case CB_GETLBTEXT:
            return CARRY_ITEMTEXT;
        default:
            return CARRY_NONE;
        }
    return CARRY_NONE;
}

static UINT item_length_msg(UINT msg)
{
    return msg == LB_GETTEXT ? LB_GETTEXTLEN : CB_GETLBTEXTLEN;
}

/* The caller speaks code page 1252; the procedure takes UTF-16. */
LRESULT ween_call_w_from_a(WNDPROC proc, HWND wnd, UINT msg, WPARAM wp,
                           LPARAM lp)
{
    LRESULT r;
    switch (carry_of(wnd, msg)) {
    case CARRY_NONE:
        return proc(wnd, msg, wp, lp);
    case CARRY_STRING: {
        WCHAR *w;
        if (!lp || is_number((const void *)lp))
            return proc(wnd, msg, wp, lp);
        w = ween_wide_dup((const char *)lp);
        if (!w)
            return 0;
        r = proc(wnd, msg, wp, (LPARAM)w);
        free(w);
        return r;
    }
    case CARRY_GETTEXT: {
        int max = (int)wp, n;
        WCHAR *w;
        if (!lp || max <= 0)
            return proc(wnd, msg, wp, lp);
        w = calloc((size_t)max, sizeof *w);
        if (!w)
            return 0;
        n = (int)proc(wnd, msg, wp, (LPARAM)w);
        if (n < 0)
            n = 0;
        if (n > max - 1)
            n = max - 1;
        narrow_into((char *)lp, w, n);
        ((char *)lp)[n] = 0;
        free(w);
        return n;
    }
    case CARRY_CHAR:
        return proc(wnd, msg, ween_wide_char((unsigned)wp & 0xff), lp);
    case CARRY_LOWCHAR:
        return proc(wnd, msg,
                    (wp & ~(WPARAM)0xffff) |
                        ween_wide_char((unsigned)wp & 0xff),
                    lp);
    case CARRY_RESULTCHAR:
        return (LRESULT)ween_narrow_char((unsigned)proc(wnd, msg, wp, lp));
    case CARRY_CREATE: {
        const CREATESTRUCTA *a = (const CREATESTRUCTA *)lp;
        CREATESTRUCTW cs;
        WCHAR *name = NULL, *cls = NULL;
        if (!a)
            return proc(wnd, msg, wp, lp);
        memcpy(&cs, a, sizeof cs);
        if (a->lpszName && !is_number(a->lpszName))
            cs.lpszName = name = ween_wide_dup(a->lpszName);
        if (a->lpszClass && !is_number(a->lpszClass))
            cs.lpszClass = cls = ween_wide_dup(a->lpszClass);
        r = proc(wnd, msg, wp, (LPARAM)&cs);
        free(name);
        free(cls);
        return r;
    }
    case CARRY_GETLINE: {
        int room, n;
        WCHAR *w;
        if (!lp)
            return 0;
        room = *(const WORD *)lp;
        w = calloc((size_t)room + 1, sizeof *w);
        if (!w)
            return 0;
        w[0] = (WCHAR)room;
        n = (int)proc(wnd, msg, wp, (LPARAM)w);
        if (n < 0)
            n = 0;
        if (n > room)
            n = room;
        narrow_into((char *)lp, w, n);
        free(w);
        return n;
    }
    case CARRY_ITEMTEXT: {
        int len = (int)proc(wnd, item_length_msg(msg), wp, 0), n;
        WCHAR *w;
        if (len < 0 || !lp)
            return proc(wnd, msg, wp, lp);
        w = calloc((size_t)len + 1, sizeof *w);
        if (!w)
            return -1;
        n = (int)proc(wnd, msg, wp, (LPARAM)w);
        if (n < 0) {
            free(w);
            return n;
        }
        if (n > len)
            n = len;
        narrow_into((char *)lp, w, n);
        ((char *)lp)[n] = 0;
        free(w);
        return n;
    }
    }
    return proc(wnd, msg, wp, lp);
}

/* The caller speaks UTF-16; the procedure takes code page 1252. */
LRESULT ween_call_a_from_w(WNDPROC proc, HWND wnd, UINT msg, WPARAM wp,
                           LPARAM lp)
{
    LRESULT r;
    switch (carry_of(wnd, msg)) {
    case CARRY_NONE:
        return proc(wnd, msg, wp, lp);
    case CARRY_STRING: {
        char *a;
        if (!lp || is_number((const void *)lp))
            return proc(wnd, msg, wp, lp);
        a = ween_narrow_dup((const WCHAR *)lp);
        if (!a)
            return 0;
        r = proc(wnd, msg, wp, (LPARAM)a);
        free(a);
        return r;
    }
    case CARRY_GETTEXT: {
        int max = (int)wp, n;
        char *a;
        if (!lp || max <= 0)
            return proc(wnd, msg, wp, lp);
        a = calloc((size_t)max, 1);
        if (!a)
            return 0;
        n = (int)proc(wnd, msg, wp, (LPARAM)a);
        if (n < 0)
            n = 0;
        if (n > max - 1)
            n = max - 1;
        wide_into((WCHAR *)lp, a, n);
        ((WCHAR *)lp)[n] = 0;
        free(a);
        return n;
    }
    case CARRY_CHAR:
        return proc(wnd, msg, ween_narrow_char((unsigned)wp & 0xffff), lp);
    case CARRY_LOWCHAR:
        return proc(wnd, msg,
                    (wp & ~(WPARAM)0xffff) |
                        ween_narrow_char((unsigned)wp & 0xffff),
                    lp);
    case CARRY_RESULTCHAR:
        return (LRESULT)ween_wide_char(
            (unsigned)proc(wnd, msg, wp, lp) & 0xff);
    case CARRY_CREATE: {
        const CREATESTRUCTW *w = (const CREATESTRUCTW *)lp;
        CREATESTRUCTA cs;
        char *name = NULL, *cls = NULL;
        if (!w)
            return proc(wnd, msg, wp, lp);
        memcpy(&cs, w, sizeof cs);
        if (w->lpszName && !is_number(w->lpszName))
            cs.lpszName = name = ween_narrow_dup(w->lpszName);
        if (w->lpszClass && !is_number(w->lpszClass))
            cs.lpszClass = cls = ween_narrow_dup(w->lpszClass);
        r = proc(wnd, msg, wp, (LPARAM)&cs);
        free(name);
        free(cls);
        return r;
    }
    case CARRY_GETLINE: {
        int room, n;
        char *a;
        if (!lp)
            return 0;
        room = *(const WORD *)lp;
        a = calloc((size_t)room + sizeof(WORD) + 1, 1);
        if (!a)
            return 0;
        memcpy(a, &(WORD){ (WORD)room }, sizeof(WORD));
        n = (int)proc(wnd, msg, wp, (LPARAM)a);
        if (n < 0)
            n = 0;
        if (n > room)
            n = room;
        wide_into((WCHAR *)lp, a, n);
        free(a);
        return n;
    }
    case CARRY_ITEMTEXT: {
        int len = (int)proc(wnd, item_length_msg(msg), wp, 0), n;
        char *a;
        if (len < 0 || !lp)
            return proc(wnd, msg, wp, lp);
        a = calloc((size_t)len + 1, 1);
        if (!a)
            return -1;
        n = (int)proc(wnd, msg, wp, (LPARAM)a);
        if (n < 0) {
            free(a);
            return n;
        }
        if (n > len)
            n = len;
        wide_into((WCHAR *)lp, a, n);
        ((WCHAR *)lp)[n] = 0;
        free(a);
        return n;
    }
    }
    return proc(wnd, msg, wp, lp);
}

/* ---- the W calls ------------------------------------------------------------ */

BOOL IsWindowUnicode(HWND wnd)
{
    return wnd && wnd->unicode;
}

LRESULT SendMessageW(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (!wnd || !wnd->proc)
        return 0;
    if (wnd->unicode)
        return wnd->proc(wnd, msg, wp, lp);
    return ween_call_a_from_w(wnd->proc, wnd, msg, wp, lp);
}

LRESULT SendDlgItemMessageW(HWND dlg, int id, UINT msg, WPARAM wp, LPARAM lp)
{
    HWND c = GetDlgItem(dlg, id);
    return c ? SendMessageW(c, msg, wp, lp) : 0;
}

LRESULT CallWindowProcW(WNDPROC proc, HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (!proc)
        return DefWindowProcW(wnd, msg, wp, lp);
    if (ween_proc_is_unicode(proc))
        return proc(wnd, msg, wp, lp);
    return ween_call_a_from_w(proc, wnd, msg, wp, lp);
}

/* What DefWindowProc does with text, in UTF-16; the rest is what the A form
 * does, which is handed the message in its own form. */
LRESULT DefWindowProcW(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (!wnd)
        return 0;
    switch (msg) {
    case WM_SETTEXT:
        if (wnd->unicode) {
            if ((const WCHAR *)lp != wnd->wtext &&
                !ween_wnd_set_text_w(wnd, (const WCHAR *)lp))
                return FALSE;
            ween_damage_all(wnd);
            return TRUE;
        }
        break;
    case WM_GETTEXT:
        if (wnd->unicode && wnd->wtext) {
            WCHAR *out = (WCHAR *)lp;
            int max = (int)wp, n;
            if (!out || max <= 0)
                return 0;
            n = ween_wide_len(wnd->wtext);
            if (n >= max)
                n = max - 1;
            memcpy(out, wnd->wtext, (size_t)n * sizeof *out);
            out[n] = 0;
            return n;
        }
        break;
    case WM_GETTEXTLENGTH:
        if (wnd->unicode && wnd->wtext)
            return ween_wide_len(wnd->wtext);
        break;
    default:
        break;
    }
    return ween_call_a_from_w(DefWindowProcA, wnd, msg, wp, lp);
}

BOOL SetWindowTextW(HWND wnd, LPCWSTR text)
{
    if (!wnd)
        return FALSE;
    if (!ween_wnd_set_text_w(wnd, text))
        return FALSE;
    SendMessageW(wnd, WM_SETTEXT, 0,
                 (LPARAM)(wnd->unicode ? wnd->wtext : text));
    ween_damage_all(wnd);
    return TRUE;
}

int GetWindowTextW(HWND wnd, LPWSTR out, int max)
{
    if (!wnd || !out || max <= 0)
        return 0;
    out[0] = 0;
    return (int)SendMessageW(wnd, WM_GETTEXT, (WPARAM)max, (LPARAM)out);
}

int GetWindowTextLengthW(HWND wnd)
{
    return wnd ? (int)SendMessageW(wnd, WM_GETTEXTLENGTH, 0, 0) : 0;
}

int GetClassNameW(HWND wnd, LPWSTR out, int max)
{
    char name[256];
    int n;
    if (!out || max <= 0)
        return 0;
    n = GetClassNameA(wnd, name, (int)sizeof name);
    if (n > max - 1)
        n = max - 1;
    wide_into(out, name, n);
    out[n] = 0;
    return n;
}

UINT RegisterWindowMessageW(LPCWSTR name)
{
    char *a = ween_narrow_dup(name);
    UINT id = a ? RegisterWindowMessageA(a) : 0;
    free(a);
    return id;
}

BOOL SetDlgItemTextW(HWND dlg, int id, LPCWSTR text)
{
    HWND c = GetDlgItem(dlg, id);
    return c ? SetWindowTextW(c, text) : FALSE;
}

UINT GetDlgItemTextW(HWND dlg, int id, LPWSTR out, int max)
{
    HWND c = GetDlgItem(dlg, id);
    if (!out || max <= 0)
        return 0;
    out[0] = 0;
    return c ? (UINT)GetWindowTextW(c, out, max) : 0;
}

/* The longs are the same in both forms but for the procedure, whose form
 * decides the window's. */
LONG_PTR GetWindowLongPtrW(HWND wnd, int index)
{
    return GetWindowLongPtrA(wnd, index);
}

LONG_PTR SetWindowLongPtrW(HWND wnd, int index, LONG_PTR value)
{
    LONG_PTR was;
    if (!wnd)
        return 0;
    if (index != GWLP_WNDPROC)
        return SetWindowLongPtrA(wnd, index, value);
    ween_proc_mark_unicode((WNDPROC)value);
    was = (LONG_PTR)wnd->proc;
    wnd->proc = (WNDPROC)value;
    ween_wnd_set_unicode(wnd, 1);
    return was;
}

LONG GetWindowLongW(HWND wnd, int index)
{
    return GetWindowLongA(wnd, index);
}

LONG SetWindowLongW(HWND wnd, int index, LONG value)
{
    return SetWindowLongA(wnd, index, value);
}

ATOM RegisterClassW(const WNDCLASSW *wc)
{
    WNDCLASSA a;
    char *name, *menu = NULL;
    ATOM atom;
    if (!wc || !wc->lpszClassName || !wc->lpfnWndProc)
        return 0;
    memset(&a, 0, sizeof a);
    a.style = wc->style;
    a.lpfnWndProc = wc->lpfnWndProc;
    a.cbClsExtra = wc->cbClsExtra;
    a.cbWndExtra = wc->cbWndExtra;
    a.hInstance = wc->hInstance;
    a.hIcon = wc->hIcon;
    a.hCursor = wc->hCursor;
    a.hbrBackground = wc->hbrBackground;
    name = ween_narrow_dup(wc->lpszClassName);
    if (!name)
        return 0;
    a.lpszClassName = name;
    /* The class keeps the menu name as it came, for LoadMenu to read when a
     * window is made, so a name rather than a number is kept for good. */
    if (wc->lpszMenuName && !is_number(wc->lpszMenuName)) {
        menu = ween_narrow_dup(wc->lpszMenuName);
        a.lpszMenuName = menu;
    } else {
        a.lpszMenuName = (LPCSTR)wc->lpszMenuName;
    }
    atom = RegisterClassA(&a);
    free(name);
    if (!atom) {
        free(menu);
        return 0;
    }
    ween_proc_mark_unicode(wc->lpfnWndProc);
    ween_class_set_unicode(atom);
    return atom;
}

ATOM RegisterClassExW(const WNDCLASSEXW *wc)
{
    WNDCLASSW plain;
    if (!wc || wc->cbSize < sizeof(*wc))
        return 0;
    memset(&plain, 0, sizeof plain);
    plain.style = wc->style;
    plain.lpfnWndProc = wc->lpfnWndProc;
    plain.cbClsExtra = wc->cbClsExtra;
    plain.cbWndExtra = wc->cbWndExtra;
    plain.hInstance = wc->hInstance;
    plain.hIcon = wc->hIcon ? wc->hIcon : wc->hIconSm;
    plain.hCursor = wc->hCursor;
    plain.hbrBackground = wc->hbrBackground;
    plain.lpszMenuName = wc->lpszMenuName;
    plain.lpszClassName = wc->lpszClassName;
    return RegisterClassW(&plain);
}

HWND CreateWindowExW(DWORD ex_style, LPCWSTR class_name, LPCWSTR window_name,
                     DWORD style, int x, int y, int w, int h, HWND parent,
                     HMENU menu, HINSTANCE inst, LPVOID param)
{
    static const WCHAR empty[1];
    char *cls = NULL, *name = NULL;
    HWND wnd;
    if (class_name && !is_number(class_name)) {
        cls = ween_narrow_dup(class_name);
        if (!cls)
            return NULL;
    }
    if (!window_name)
        window_name = empty;
    if (!is_number(window_name)) {
        name = ween_narrow_dup(window_name);
        if (!name) {
            free(cls);
            return NULL;
        }
    }
    wnd = ween_create_window(ex_style, cls ? cls : (LPCSTR)class_name,
                             name ? name : (LPCSTR)window_name, window_name,
                             class_name, style, x, y, w, h, parent, menu, inst,
                             param);
    free(cls);
    free(name);
    return wnd;
}

/* ---- the queue -------------------------------------------------------------- */

/* A posted character travels in UTF-16, which is what the queue holds. */
BOOL PostMessageW(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (!wnd)
        return FALSE;
    ween_post_message(wnd, msg, wp, lp);
    return TRUE;
}

BOOL GetMessageW(LPMSG msg, HWND wnd, UINT min, UINT max)
{
    return ween_get_message(msg, wnd, min, max);
}

BOOL PeekMessageW(LPMSG msg, HWND wnd, UINT min, UINT max, UINT remove)
{
    return ween_peek_message(msg, wnd, min, max, remove);
}

LRESULT DispatchMessageW(const MSG *msg)
{
    if (!msg || !msg->hwnd)
        return 0;
    if (msg->message == WM_TIMER && msg->lParam)
        return DispatchMessageA(msg); /* the TIMERPROC: no text in it */
    return SendMessageW(msg->hwnd, msg->message, msg->wParam, msg->lParam);
}

/* The dialog manager reads a character only to find the control it marks,
 * and that it does in code page 1252; a message it does not take is handed
 * on as it came. */
BOOL IsDialogMessageW(HWND dlg, LPMSG msg)
{
    MSG a;
    if (!msg)
        return FALSE;
    a = *msg;
    if (ween_msg_has_char(a.message))
        a.wParam = ween_narrow_char((unsigned)a.wParam & 0xffff);
    return IsDialogMessageA(dlg, &a);
}

/* Accelerators are keys, not characters: the two forms are one. */
int TranslateAcceleratorW(HWND wnd, HACCEL table, LPMSG msg)
{
    return TranslateAcceleratorA(wnd, table, msg);
}

/* ---- resources -------------------------------------------------------------
 *
 * A resource name is a number in a pointer, which is the same in both
 * forms, or the name the script gave it, which a script writes in ASCII.
 * The W calls convert a name and call the A ones; LoadImageW with
 * LR_LOADFROMFILE takes a path, and a path goes to the disk in UTF-8, as
 * the file boxes hand paths over (comdlg.c). */
static char *resource_name(LPCWSTR name, int path)
{
    int n;
    char *out;
    if (!name || is_number(name))
        return NULL;
    if (!path)
        return ween_narrow_dup(name);
    n = WideCharToMultiByte(CP_UTF8, 0, name, -1, NULL, 0, NULL, NULL);
    out = n > 0 ? malloc((size_t)n) : NULL;
    if (out)
        WideCharToMultiByte(CP_UTF8, 0, name, -1, out, n, NULL, NULL);
    return out;
}

/* The name in the form the A call takes, or 0 when it could not be made. */
#define RESOURCE_W(name, path)                                                 \
    char *a_ = resource_name(name, path);                                      \
    LPCSTR n_ = a_ ? a_ : (LPCSTR)(name);                                      \
    if ((name) && !is_number(name) && !a_)                                     \
        return 0;

HCURSOR LoadCursorW(HINSTANCE inst, LPCWSTR name)
{
    HCURSOR r;
    RESOURCE_W(name, 0)
    r = LoadCursorA(inst, n_);
    free(a_);
    return r;
}

HICON LoadIconW(HINSTANCE inst, LPCWSTR name)
{
    HICON r;
    RESOURCE_W(name, 0)
    r = LoadIconA(inst, n_);
    free(a_);
    return r;
}

HBITMAP LoadBitmapW(HINSTANCE inst, LPCWSTR name)
{
    HBITMAP r;
    RESOURCE_W(name, 0)
    r = LoadBitmapA(inst, n_);
    free(a_);
    return r;
}

HMENU LoadMenuW(HINSTANCE inst, LPCWSTR name)
{
    HMENU r;
    RESOURCE_W(name, 0)
    r = LoadMenuA(inst, n_);
    free(a_);
    return r;
}

HACCEL LoadAcceleratorsW(HINSTANCE inst, LPCWSTR name)
{
    HACCEL r;
    RESOURCE_W(name, 0)
    r = LoadAcceleratorsA(inst, n_);
    free(a_);
    return r;
}

HANDLE LoadImageW(HINSTANCE inst, LPCWSTR name, UINT type, int cx, int cy,
                  UINT flags)
{
    HANDLE r;
    RESOURCE_W(name, (flags & LR_LOADFROMFILE) != 0)
    r = LoadImageA(inst, n_, type, cx, cy, flags);
    free(a_);
    return r;
}

/* A menu template is UTF-16 in both forms. */
HMENU LoadMenuIndirectW(const void *tmpl)
{
    return LoadMenuIndirectA(tmpl);
}

/* ---- the process ------------------------------------------------------------
 *
 * The command line and the user's name come from the system in UTF-8, which
 * is what the A calls hand over as they are; the W calls decode it. */

HINSTANCE GetModuleHandleW(LPCWSTR name)
{
    return name ? NULL : GetModuleHandleA(NULL);
}

LPWSTR GetCommandLineW(void)
{
    static WCHAR *line;
    if (!line) {
        const char *a = GetCommandLineA();
        int n = MultiByteToWideChar(CP_UTF8, 0, a, -1, NULL, 0);
        line = n > 0 ? malloc((size_t)n * sizeof *line) : NULL;
        if (line)
            MultiByteToWideChar(CP_UTF8, 0, a, -1, line, n);
    }
    return line;
}

BOOL GetUserNameW(LPWSTR buffer, DWORD *size)
{
    char name[512];
    DWORD n = sizeof name;
    int need;
    if (!size)
        return FALSE;
    if (!GetUserNameA(name, &n))
        return FALSE;
    need = MultiByteToWideChar(CP_UTF8, 0, name, -1, NULL, 0);
    if (!buffer || *size < (DWORD)need) {
        *size = (DWORD)need;
        return FALSE;
    }
    MultiByteToWideChar(CP_UTF8, 0, name, -1, buffer, need);
    *size = (DWORD)need;
    return TRUE;
}
