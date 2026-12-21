/* The USER32-shaped windowing core: window classes, the window tree, the
 * message queue and loop, DefWindowProc's non-client chrome (caption bar,
 * close box, drag), and the built-in BUTTON and STATIC control classes.
 *
 * Model: a top-level window owns one backend (native) window and one software
 * surface; child windows are rectangles painted into the parent's surface and
 * receive their input via hit-testing, exactly the USER32 shape. Children do
 * not overlap; a window procedure can be replaced, which is how an
 * application gets between a control and its messages.
 */

#define _POSIX_C_SOURCE 200112L /* clock_gettime */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pwd.h>
#include <unistd.h>
#include <time.h>

#include "ween_internal.h"

const ween_backend *ween_active_backend = NULL;

/* ---- system dpi --------------------------------------------------------- */

static int g_render_dpi = 0; /* 0 = not initialised */
static int g_zoom = 1;

/* Parse "Xft.dpi: <value>" out of an X resource-manager string — the same
 * resource Xft/GTK/Qt read; desktops set it when the user scales the UI. */
int ween_parse_xft_dpi(const char *resources)
{
    for (const char *line = resources; line && *line;) {
        if (strncmp(line, "Xft.dpi", 7) == 0) {
            const char *p = line + 7;
            while (*p == ' ' || *p == '\t')
                p++;
            if (*p == ':') {
                double v = strtod(p + 1, NULL);
                if (v >= 48.0 && v <= 480.0)
                    return (int)(v + 0.5);
            }
        }
        const char *nl = strchr(line, '\n');
        line = nl ? nl + 1 : NULL;
    }
    return 0;
}

static void dpi_init(void)
{
    if (g_render_dpi)
        return;
    int dpi = 0;
    const char *e = getenv("WEEN32_DPI");
    if (e)
        dpi = atoi(e); /* explicit override (also the deterministic CI knob) */
    if (dpi < 48 || dpi > 480)
        dpi = 0;
    /* Autodetect from the desktop's Xft.dpi resource — unless running
     * headless, where determinism matters more than the host's scaling. */
    if (!dpi && !getenv("WEEN32_HEADLESS"))
        dpi = ween_x11_probe_dpi();
    if (dpi < 48 || dpi > 480)
        dpi = 96;
    /* Near-integer multiples >= 2x render native and pixel-double (the crisp
     * HiDPI path); fractional scales re-render at the scaled dpi. */
    int z = (dpi + 48) / 96;
    int d = dpi - z * 96;
    if (z >= 2 && d >= -5 && d <= 5) {
        g_zoom = z;
        g_render_dpi = 96;
    } else {
        g_zoom = 1;
        g_render_dpi = dpi;
    }
}

int ween_render_dpi(void)
{
    dpi_init();
    return g_render_dpi;
}

/* Whether anything has been typed yet. A dialog created after it has takes
 * its keyboard cues from this, the way win32 takes them from the system's
 * own "the last thing the user did was type" flag. */
/* The virtual key of the key that types a printable ASCII character on a US
 * keyboard, shifted or not, or 0. A character is not its own virtual key:
 * '.' is 0x2E, which is VK_DELETE, so a period typed into a box deleted the
 * character after the caret before it was inserted. */
unsigned ween_vk_of_ascii(unsigned ch)
{
    if (ch >= 'a' && ch <= 'z')
        return ch - 32; /* VK codes are uppercase ASCII */
    if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == ' ')
        return ch;
    switch (ch) {
    case ')': return '0';
    case '!': return '1';
    case '@': return '2';
    case '#': return '3';
    case '$': return '4';
    case '%': return '5';
    case '^': return '6';
    case '&': return '7';
    case '*': return '8';
    case '(': return '9';
    case ';': case ':': return VK_OEM_1;
    case '=': case '+': return VK_OEM_PLUS;
    case ',': case '<': return VK_OEM_COMMA;
    case '-': case '_': return VK_OEM_MINUS;
    case '.': case '>': return VK_OEM_PERIOD;
    case '/': case '?': return VK_OEM_2;
    case '`': case '~': return VK_OEM_3;
    case '[': case '{': return VK_OEM_4;
    case '\\': case '|': return VK_OEM_5;
    case ']': case '}': return VK_OEM_6;
    case '\'': case '"': return VK_OEM_7;
    default: return 0;
    }
}

int ween_last_input = WEEN_INPUT_NONE;

void ween_ui_initialize(void)
{
    ween_menu_cues = ween_ui_focus_cues = ween_last_input != WEEN_INPUT_MOUSE;
    ween_ui_focus_kept = ween_ui_focus_cues;
}

int ween_zoom(void)
{
    dpi_init();
    return g_zoom;
}

int ween_ncm(int base96)
{
    return MulDiv(base96, ween_render_dpi(), 96);
}

UINT GetDpiForSystem(void)
{
    dpi_init();
    return (UINT)(g_render_dpi * g_zoom);
}

/* Registered classes. Each is allocated on its own because a window holds a
 * pointer to its class for life, so the table cannot move them; the table of
 * pointers is what grows. There used to be room for 32, and RegisterClassA
 * returned 0 with no other sign once they were gone. */
static ween_class **g_classes;
static int g_nclasses, g_classes_cap;
/* Every top-level window, newest first. g_active is the one an event with no
 * window of its own belongs to — a headless script's input, and the focus
 * fallback. */
static struct ween_wnd *g_tops = NULL;
static struct ween_wnd *g_active = NULL;

static HWND g_focus = NULL;
/* Windows destroyed but not yet freed; see the end of DestroyWindow. */
static struct ween_wnd *g_dead = NULL;
static HWND g_capture = NULL;
static HWND g_hot = NULL; /* what the pointer was last over, for hover */
static int g_dblclk = 0;  /* this press is the second of a pair */

/* The classic default; win32 reads it from Control Panel. */
#define WEEN_DOUBLE_CLICK_MS 500

/* The message queue grows as needed. It was 64 entries and dropped whatever
 * did not fit, which is what USER32 does at its own (far higher) limit, but at
 * 64 a burst of mouse moves could swallow a keystroke behind it. */
static MSG *g_queue;
/* **The modifiers as of each queued message, kept beside the ring.**
 *
 * `MSG` is win32's own struct and `make win32` compiles this against the real
 * `<windows.h>`, so nothing may be added to it -- the state travels in a
 * parallel array instead.
 *
 * It has to travel at all because win32's `GetKeyState` answers as of the
 * message *retrieved*, not as of now. ween32 set these at event ingest and a
 * handler runs at dispatch, so a batched gesture reported the last event's
 * modifiers to every message in the batch. That is why Shift was smuggled
 * into `lParam` bit 0 instead -- where win32 keeps the repeat count, so a
 * program sending an ordinary keydown with a repeat count of 1 got shifted
 * behaviour out of us. */
static unsigned char *g_qmods;
/* What was held when the message now being handled was queued. GetKeyState
 * answers from it. */
static int g_shift_down, g_ctrl_down, g_alt_down;
/* **The lock keys' toggles**, the low bit win32's `GetKeyState` gives for
 * VK_CAPITAL, VK_NUMLOCK and VK_SCROLL: flipped at each key-down of the key.
 * They travel with the messages as the modifiers do, in bits 3 to 5 of
 * `g_qmods`; `g_locks_in` is the state as of the last event taken in, which
 * is what a message posted now carries, and `g_locks` the state as of the
 * message retrieved, which is what `GetKeyState` answers. Both start off,
 * whatever the lights of the machine say. */
enum { LOCK_CAPS = 8, LOCK_NUM = 16, LOCK_SCROLL = 32 };
static int g_locks_in, g_locks;
static int g_qcap = 0, g_qhead = 0, g_qtail = 0;
static int g_quit = 0, g_quit_code = 0;
/* Whether the quit came from a drained event queue rather than from the
 * program or the user. **Only that one may be undone**: see
 * `ween_unquit_scripted`. */
static int g_quit_scripted = 0;

static LRESULT button_proc(HWND, UINT, WPARAM, LPARAM);
static LRESULT static_proc(HWND, UINT, WPARAM, LPARAM);
static void resize_top(struct ween_wnd *top, int w, int h);

/* ---- class registry --------------------------------------------------- */

/* Class names are case-insensitive, as on Windows ("button" == "BUTTON"). */
static int name_ieq(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a;
        char cb = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if (ca != cb)
            return 0;
        a++;
        b++;
    }
    return *a == *b;
}

static const ween_class *find_class(LPCSTR name)
{
    for (int i = 0; i < g_nclasses; i++) {
        if (g_classes[i]->in_use && name_ieq(g_classes[i]->name, name))
            return g_classes[i];
    }
    return NULL;
}

/* Say that a class draws its own scroll bars, so that a window of it never
 * gets the non-client ones as well. Called once per class, at registration.*/
void ween_class_owns_scroll(LPCSTR name)
{
    ween_class *cls = (ween_class *)find_class(name);
    if (cls)
        cls->own_scroll = 1;
}

static void register_builtin(const char *name, WNDPROC proc, UINT style)
{
    if (find_class(name))
        return;
    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.style = style;
    wc.lpfnWndProc = proc;
    wc.lpszClassName = name;
    /* **No class background.** win32's BUTTON and STATIC have none: a control
     * paints what it needs and lets the parent's colour show through the
     * rest. Giving them one means a control's *window* is filled before it
     * paints, so a group box -- which draws nothing but a frame and a label --
     * erased whatever sibling had been painted before it.
     *
     * That is not hypothetical. probe.exe reads the machine's own first
     * Options page declaring its group box **fifth of six**, after the four
     * option buttons it holds, and the machine keeps them; ours lost all four
     * and the application had to declare its group boxes first to get them
     * back. An application compensating for a library is how the hardest
     * puzzles of this project have been made. */
    wc.hbrBackground = NULL;
    RegisterClassA(&wc);
}

static void ensure_builtins(void)
{
    /* BUTTON takes double clicks because win32's does — and treats one as
     * another press, so clicking fast never loses a click. STATIC does not
     * care, so it is left to receive ordinary presses. */
    register_builtin("BUTTON", button_proc, CS_DBLCLKS);
    register_builtin("STATIC", static_proc, 0);
    ween_register_controls();
    ween_register_mdi();
}

/* Window text grows to fit. It used to be a fixed 128 bytes that truncated in
 * silence — the tail of a string simply went missing, with nothing returned to
 * say so. Capacity doubles, so repeated typing does not reallocate per key. */
int ween_wnd_reserve_text(struct ween_wnd *w, int len)
{
    if (len + 1 <= w->text_cap)
        return 1;
    int cap = w->text_cap ? w->text_cap : 32;
    while (cap < len + 1)
        cap *= 2;
    char *grown = realloc(w->text, (size_t)cap);
    if (!grown)
        return 0; /* the old text is still there and still valid */
    w->text = grown;
    w->text_cap = cap;
    return 1;
}

int ween_wnd_set_text(struct ween_wnd *w, const char *text)
{
    if (!text)
        text = "";
    int len = (int)strlen(text);
    if (!ween_wnd_reserve_text(w, len))
        return 0;
    memcpy(w->text, text, (size_t)len + 1);
    return ween_wnd_sync_wide(w);
}

/* The class RegisterClassW made: its windows are Unicode ones (wide.c). */
void ween_class_set_unicode(ATOM atom)
{
    if (atom >= 1 && atom <= g_nclasses)
        g_classes[atom - 1]->unicode = 1;
}

ATOM RegisterClassA(const WNDCLASSA *wc)
{
    if (!wc || !wc->lpszClassName || !wc->lpfnWndProc)
        return 0;
    /* Registering a name twice hands back the class already under it, so the
     * ensure_*_class() idiom can be called from wherever it is needed without
     * piling up entries that lookup would never reach. */
    for (int i = 0; i < g_nclasses; i++)
        if (name_ieq(g_classes[i]->name, wc->lpszClassName))
            return (ATOM)(i + 1);
    if (g_nclasses == g_classes_cap) {
        int cap = g_classes_cap ? g_classes_cap * 2 : 32;
        ween_class **grown = realloc(g_classes, (size_t)cap * sizeof *grown);
        if (!grown)
            return 0;
        g_classes = grown;
        g_classes_cap = cap;
    }
    ween_class *c = calloc(1, sizeof(*c));
    if (!c)
        return 0;
    size_t n = strlen(wc->lpszClassName) + 1;
    c->name = malloc(n);
    if (!c->name) {
        free(c);
        return 0;
    }
    memcpy(c->name, wc->lpszClassName, n);
    c->style = wc->style;
    /* A stock class cursor is a shape, not a handle: LoadCursorA hands back
     * the shape number plus one, so there is nothing to keep alive. One the
     * application made is kept by pointer, and it must outlive the class. */
    c->cursor_img = ween_cursor_of(wc->hCursor);
    c->cursor = wc->hCursor && !c->cursor_img
                    ? (int)(INT_PTR)wc->hCursor - 1
                    : WEEN_CURSOR_ARROW;
    c->proc = wc->lpfnWndProc;
    c->background = wc->hbrBackground;
    c->icon = wc->hIcon;
    /* The menu every window of this class is given. A name here is a
     * resource name -- usually a number in a pointer -- and it is kept as it
     * came: what it means is LoadMenu's business, at the moment a window
     * needs one. */
    c->menu_name = (char *)wc->lpszMenuName;
    c->in_use = 1;
    g_classes[g_nclasses++] = c;
    return (ATOM)g_nclasses;
}

/* The later form of the same call. The two extra fields are its own size,
 * which says which one was passed, and a small icon; the small one is drawn
 * in the caption here, so it is taken when there is no other. */
ATOM RegisterClassExA(const WNDCLASSEXA *wc)
{
    WNDCLASSA plain;
    ATOM atom;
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
    atom = RegisterClassA(&plain);
    return atom;
}

/* ---- geometry ---------------------------------------------------------- */

/* WS_CAPTION is WS_BORDER | WS_DLGFRAME, so a captioned window has the border
 * bit set and draws it as part of its frame. Everything else that asks for
 * WS_BORDER — a window of its own, a control in a dialog — gets the flat line
 * instead; see ween_border_width. */
int ween_has_caption(const struct ween_wnd *w)
{
    /* **A child has one too**, as in win32: the window of a document inside
     * its frame is a child with WS_CAPTION, and its frame is the frame of a
     * top-level window drawn on the surface of the top-level it is in. */
    return (w->style & WS_CAPTION) == WS_CAPTION;
}

/* A window of its own with WS_BORDER and no caption is bordered the way a
 * combo box's dropped list is: one pixel of COLOR_WINDOWFRAME, flat black,
 * rather than the raised edge a menu wears. Its own frame paints it; a
 * control's is painted with its other borders, in ween_paint_border. */
static int has_flat_border(const struct ween_wnd *w)
{
    return !w->parent && !ween_has_caption(w) && (w->style & WS_BORDER);
}

/* A window with a sizing border has a wider frame than a fixed one. */
int ween_frame_width(const struct ween_wnd *w)
{
    /* an icon has the frame of a window that cannot be sized */
    return ween_ncm((w->style & WS_THICKFRAME) && !w->minimized
                        ? WEEN_NC_SIZEFRAME
                        : WEEN_NC_FRAME);
}

/* How tall this window's caption is. A tool window -- a palette floating over
 * the window it belongs to -- wears a shorter one with a smaller close box in
 * it and nothing else, which is what the machine's Fonts bar is. */
int ween_caption_height(const struct ween_wnd *w)
{
    return ween_ncm((w->ex_style & WS_EX_TOOLWINDOW) ? WEEN_NC_SMCAPTION
                                                     : WEEN_NC_CAPTION);
}

/* The strip the menu bar occupies, 0 when the window has no menu. A window
 * whose menu goes in a band of its own — a shell's is inside the rebar —
 * hangs none off the frame, so there is nothing to except here. */
int ween_menu_bar_height(const struct ween_wnd *w)
{
    return w->menu ? ween_ncm(WEEN_NC_MENU) : 0;
}

/* The sunken edge WS_EX_CLIENTEDGE puts round the client area of a window
 * with a caption, inside its frame and under its caption and menu: two
 * lines, as round a control (ween_border_width has those). An icon is a
 * caption and nothing under it, so it has none. */
static int caption_client_edge(const struct ween_wnd *w)
{
    return (w->ex_style & WS_EX_CLIENTEDGE) && !w->minimized ? 2 : 0;
}

/* Client origin within the window's own rectangle. */
static void own_client_origin(const struct ween_wnd *w, int *ox, int *oy)
{
    if (ween_has_caption(w)) {
        int edge = caption_client_edge(w);
        *ox = ween_frame_width(w) + edge;
        *oy = ween_frame_width(w) + ween_caption_height(w) +
              ween_menu_bar_height(w) + edge;
    } else {
        *ox = ween_border_width(w);
        *oy = ween_border_width(w);
    }
}

/* The top-left corner of a window, frame included, on the surface of its
 * top-level window: (0, 0) for the top-level itself. */
void ween_window_pos(const struct ween_wnd *w, int *x, int *y)
{
    int ox, oy, cx, cy;
    ween_client_origin((HWND)w, &ox, &oy);
    own_client_origin(w, &cx, &cy);
    *x = ox - cx;
    *y = oy - cy;
}

/* What the frame takes around the client area, the window's own scroll bars
 * not counted: `lead_x` and `lead_y` left of it and above it, `trail` right
 * of it and below it. */
void ween_nc_insets(const struct ween_wnd *w, int *lead_x, int *lead_y,
                    int *trail)
{
    own_client_origin(w, lead_x, lead_y);
    *trail = ween_has_caption(w)
                 ? ween_frame_width(w) + caption_client_edge(w)
                 : ween_border_width(w);
}

/* The menu a window wears from now on. What was there is *not* destroyed:
 * the application put it there and may put it back, and win32 leaves it to
 * them. Destroying the window destroys whatever it is wearing then. */
BOOL SetMenu(HWND wnd, HMENU menu)
{
    if (!wnd)
        return FALSE;
    wnd->menu = menu;
    wnd->menu_hot = -1;
    ween_damage_all(wnd);
    return TRUE;
}

HMENU GetMenu(HWND wnd)
{
    return wnd ? wnd->menu : NULL;
}

BOOL GetWindowRect(HWND wnd, LPRECT rect)
{
    if (!wnd || !rect)
        return FALSE;
    /* A top-level window's rectangle is where the backend put it; a child's is
     * relative to the same origin, reached through its parents. The top's
     * corner comes from the same place ClientToScreen takes it, or the two
     * disagree and ScreenToClient of a rectangle read back here — which is
     * how a window works out where the pointer is inside itself — lands
     * somewhere else entirely. */
    int x = 0, y = 0;
    for (const struct ween_wnd *w = wnd; w; w = w->parent) {
        if (w->parent) {
            int cox, coy;
            own_client_origin(w->parent, &cox, &coy);
            x += w->x + cox;
            y += w->y + coy;
        } else {
            int wx, wy;
            ween_window_origin((struct ween_wnd *)w, &wx, &wy);
            x += wx;
            y += wy;
        }
    }
    rect->left = x;
    rect->top = y;
    rect->right = x + wnd->w;
    rect->bottom = y + wnd->h;
    return TRUE;
}

/* Client coordinates to the desktop and back.
 *
 * Anything positioned in desktop coordinates goes through here — a menu
 * tracked with TrackPopupMenu is the usual reason, and an application hosting
 * its own menu bar has no other way to say where the drop-down belongs. The
 * top-level's own origin comes from the window system rather than from where
 * it asked to be, because a window manager may have put it somewhere else.
 */
HWND GetParent(HWND wnd)
{
    return wnd ? wnd->parent : NULL;
}

BOOL ClientToScreen(HWND wnd, POINT *pt)
{
    struct ween_wnd *top;
    int ox, oy, wx = 0, wy = 0;
    if (!wnd || !pt)
        return FALSE;
    top = ween_top_level(wnd);
    /* where this window's client area is inside its top-level */
    for (const struct ween_wnd *w = wnd; w && w->parent; w = w->parent) {
        int cox, coy;
        own_client_origin(w->parent, &cox, &coy);
        wx += w->x + cox;
        wy += w->y + coy;
    }
    { int cox, coy; own_client_origin(wnd, &cox, &coy); wx += cox; wy += coy; }
    ween_window_origin(top, &ox, &oy);
    pt->x += wx + ox;
    pt->y += wy + oy;
    return TRUE;
}

/* Where the pointer is now, in desktop coordinates.
 *
 * The pump remembers where it last saw it, in the coordinates events arrive
 * in — its top-level window's — and this puts that back on the desktop the
 * same way ClientToScreen does, so that a window asking where the pointer is
 * inside itself gets an answer that agrees with its own rectangle. A window
 * that wants the pointer while handling WM_SETCURSOR has no other way to ask:
 * the message does not carry it. */
static struct ween_wnd *g_cursor_top;
static int g_cursor_x, g_cursor_y;

BOOL GetCursorPos(POINT *pt)
{
    int ox = 0, oy = 0;
    if (!pt)
        return FALSE;
    if (g_cursor_top)
        ween_window_origin(g_cursor_top, &ox, &oy);
    pt->x = g_cursor_x + ox;
    pt->y = g_cursor_y + oy;
    return TRUE;
}

BOOL ScreenToClient(HWND wnd, POINT *pt)
{
    POINT zero;
    zero.x = 0;
    zero.y = 0;
    if (!ClientToScreen(wnd, &zero))
        return FALSE;
    pt->x -= zero.x;
    pt->y -= zero.y;
    return TRUE;
}

/* The command line, as one string with the program name first: what win32
 * hands over, rebuilt here from what this machine keeps instead. An
 * argument with a space in it is quoted, as the caller will expect. */
/* The running program, as a handle. There is no loaded image here to point
 * at and every call taking an HINSTANCE ignores it, so what matters is only
 * that it is not NULL and is the same one every time: a program compares the
 * handle it was given in WinMain with this. A name asks for some other
 * module, and there are none. */
HINSTANCE GetModuleHandleA(LPCSTR name)
{
    static char self;
    return name ? NULL : (HINSTANCE)&self;
}

LPSTR GetCommandLineA(void)
{
    static char line[4096];
    static int built;
    if (built)
        return line;
    built = 1;
    FILE *f = fopen("/proc/self/cmdline", "rb");
    if (f) {
        char buf[4096];
        size_t n = fread(buf, 1, sizeof buf, f);
        size_t at = 0;
        fclose(f);
        for (size_t i = 0; i < n;) {
            size_t len = strlen(buf + i);
            int quote = strchr(buf + i, ' ') != NULL;
            if (at && at + 1 < sizeof line)
                line[at++] = ' ';
            if (quote && at + 1 < sizeof line)
                line[at++] = '"';
            if (at + len < sizeof line) {
                memcpy(line + at, buf + i, len);
                at += len;
            }
            if (quote && at + 1 < sizeof line)
                line[at++] = '"';
            i += len + 1;
        }
        line[at < sizeof line ? at : sizeof line - 1] = 0;
    }
    return line;
}

/* What the machine has, read where this machine keeps it. On Windows this
 * is kernel32's; here it is the page count, which is the same number. */
void GlobalMemoryStatus(LPMEMORYSTATUS status)
{
    if (!status)
        return;
    memset(status, 0, sizeof(*status));
    status->dwLength = sizeof(*status);
#ifdef _SC_PHYS_PAGES
    long pages = sysconf(_SC_PHYS_PAGES), avail = sysconf(_SC_AVPHYS_PAGES);
    long page = sysconf(_SC_PAGESIZE);
    if (pages > 0 && page > 0) {
        /* The byte counts are SIZE_T, as win32 declares them -- as wide as a
         * pointer, not as wide as a DWORD. They were DWORD here, which both
         * put every field after the second one where win32 does not have it
         * and clamped a machine like this one to four gigabytes; the clamp
         * was written to match what a 32-bit Windows answers, and on a 64-bit
         * build it was inventing a wrong number rather than reporting a
         * ceiling. GlobalMemoryStatusEx exists for the 32-bit case, not for
         * this one. */
        status->dwTotalPhys = (SIZE_T)pages * (SIZE_T)page;
        status->dwAvailPhys = (SIZE_T)(avail > 0 ? avail : 0) * (SIZE_T)page;
        status->dwMemoryLoad =
            (DWORD)(100 - (avail > 0 ? avail * 100 / pages : 0));
    }
#endif
}

/* Windows answers with the account of the thread's token. Here that is the
 * effective user's entry in the password database, or USER, then LOGNAME,
 * when there is none: a container may run as a uid nobody named. */
BOOL GetUserNameA(LPSTR buffer, DWORD *size)
{
    char store[1024];
    struct passwd entry, *found = NULL;
    const char *name = NULL;
    if (!size)
        return FALSE;
    if (getpwuid_r(geteuid(), &entry, store, sizeof store, &found) == 0 &&
        found)
        name = found->pw_name;
    if (!name || !*name)
        name = getenv("USER");
    if (!name || !*name)
        name = getenv("LOGNAME");
    if (!name || !*name)
        return FALSE;
    DWORD need = (DWORD)strlen(name) + 1;
    if (!buffer || *size < need) {
        *size = need;
        return FALSE;
    }
    memcpy(buffer, name, need);
    *size = need;
    return TRUE;
}

int GetSystemMetrics(int index)
{
    switch (index) {
    case SM_CYCAPTION:
        return ween_ncm(WEEN_NC_CAPTION);
    case SM_CYMENU:
        return ween_ncm(WEEN_NC_MENU);
    case SM_CXBORDER:
    case SM_CYBORDER:
        return 1;
    case SM_CXVSCROLL:
    case SM_CYHSCROLL:
        return ween_scroll_metric();
    case SM_CXMENUCHECK:
    case SM_CYMENUCHECK:
        return ween_ncm(WEEN_NC_MENUCHECK);
    case SM_CXFRAME:
    case SM_CYFRAME:
        return ween_ncm(WEEN_NC_SIZEFRAME);
    /* the smallest a frame can be dragged to: 112 by a caption and its
     * sizing frame, the values of Windows 2000 at 96 dpi */
    /* a child as an icon: a caption of 18 in a frame of 3, 160 wide (Excel
     * 2000's workbook windows, measured) */
    case SM_CXMINIMIZED:
    case SM_CXMINSPACING:
        return ween_ncm(160);
    case SM_CYMINIMIZED:
    case SM_CYMINSPACING:
        return ween_ncm(WEEN_NC_CAPTION) - 1 + 2 * ween_ncm(WEEN_NC_FRAME);
    case SM_CXMINTRACK:
        return ween_ncm(112);
    case SM_CYMINTRACK:
        return ween_ncm(WEEN_NC_CAPTION) + 2 * ween_ncm(WEEN_NC_SIZEFRAME);
    case SM_CXMAXIMIZED:
    case SM_CYMAXIMIZED: {
        /* the work area with a sizing frame round it: what a maximised
         * window measures, its frame off the screen */
        RECT r;
        ween_work_area(&r);
        int frame = ween_ncm(WEEN_NC_SIZEFRAME);
        return index == SM_CXMAXIMIZED ? r.right - r.left + 2 * frame
                                       : r.bottom - r.top + 2 * frame;
    }
    case SM_CXSCREEN:
    case SM_CYSCREEN: {
        /* the desktop the app is actually on, or a plausible classic one
         * where there is no desktop to ask */
        int w = 1024, h = 768;
        if (ween_active_backend && ween_active_backend->screen_size)
            ween_active_backend->screen_size(&w, &h);
        return index == SM_CXSCREEN ? w : h;
    }
    default:
        return 0;
    }
}

/* The screen less what the desktop keeps for itself. The headless backend
 * answers with the reference machine's: a 1024x768 screen under a taskbar of
 * 28 pixels, so a maximised window and its picture come out as they do on
 * that machine. */
void ween_work_area(RECT *r)
{
    r->left = r->top = 0;
    r->right = GetSystemMetrics(SM_CXSCREEN);
    r->bottom = GetSystemMetrics(SM_CYSCREEN);
    if (ween_active_backend && ween_active_backend->work_area)
        ween_active_backend->work_area(r);
}

BOOL SystemParametersInfoA(UINT action, UINT param, LPVOID out, UINT win_ini)
{
    (void)param;
    (void)win_ini;
    if (action == SPI_GETWORKAREA && out) {
        ween_work_area((RECT *)out);
        return TRUE;
    }
    return FALSE;
}

BOOL AdjustWindowRectEx(LPRECT rect, DWORD style, BOOL menu, DWORD ex_style)
{
    if (!rect)
        return FALSE;
    if ((style & WS_CAPTION) == WS_CAPTION && !(style & WS_CHILD)) {
        int frame = ween_ncm((style & WS_THICKFRAME) ? WEEN_NC_SIZEFRAME
                                                     : WEEN_NC_FRAME) +
                    ((ex_style & WS_EX_CLIENTEDGE) ? 2 : 0);
        rect->left -= frame;
        rect->right += frame;
        rect->top -= frame +
                     ween_ncm((ex_style & WS_EX_TOOLWINDOW) ? WEEN_NC_SMCAPTION
                                                            : WEEN_NC_CAPTION) +
                     (menu ? ween_ncm(WEEN_NC_MENU) : 0);
        rect->bottom += frame;
    }
    return TRUE;
}

BOOL AdjustWindowRect(LPRECT rect, DWORD style, BOOL menu)
{
    return AdjustWindowRectEx(rect, style, menu, 0);
}

BOOL GetClientRect(HWND wnd, LPRECT rect)
{
    if (!wnd || !rect)
        return FALSE;
    int ox, oy;
    own_client_origin(wnd, &ox, &oy);
    rect->left = 0;
    rect->top = 0;
    int trail = ween_has_caption(wnd)
                    ? ween_frame_width(wnd) + caption_client_edge(wnd)
                    : ween_border_width(wnd);
    rect->right = wnd->w - ox - trail;
    rect->bottom = wnd->h - oy - trail;
    /* A window's own scroll bars live outside the client area, which is why
     * asking for one makes the client rectangle smaller. */
    if (ween_wnd_sb_shown(wnd, 1))
        rect->right -= ween_scroll_metric();
    if (ween_wnd_sb_shown(wnd, 0))
        rect->bottom -= ween_scroll_metric();
    /* an icon is a caption and nothing under it */
    if (rect->right < 0 || wnd->minimized)
        rect->right = 0;
    if (rect->bottom < 0 || wnd->minimized)
        rect->bottom = 0;
    return TRUE;
}

/* The client origin of `wnd` within its top-level surface. */
void ween_client_origin(HWND wnd, int *ox, int *oy)
{
    int x = 0, y = 0;
    for (const struct ween_wnd *w = wnd; w; w = w->parent) {
        int cox, coy;
        own_client_origin(w, &cox, &coy);
        x += cox;
        y += coy;
        if (w->parent) {
            x += w->x;
            y += w->y;
        }
    }
    *ox = x;
    *oy = y;
}

HWND ween_top_level(HWND wnd)
{
    struct ween_wnd *w = wnd;
    while (w && w->parent)
        w = w->parent;
    return w;
}

/* The caption buttons, right to left: close at the edge, then a two-pixel gap,
 * then maximize and minimize side by side — the arrangement in a Windows 2000
 * caption, measured off a screenshot of one. `which` is 0 for close, 1 for
 * maximize, 2 for minimize. */
static RECT nc_button_rect(const struct ween_wnd *w, int which)
{
    RECT r;
    int tool = (w->ex_style & WS_EX_TOOLWINDOW) != 0;
    int frame = ween_frame_width(w);
    int cap = ween_caption_height(w);
    int bw = ween_ncm(tool ? WEEN_NC_SMBTN_W : WEEN_NC_BTN_W);
    int bh = ween_ncm(tool ? WEEN_NC_SMBTN_H : WEEN_NC_BTN_H);
    r.left = w->w - frame - ween_ncm(2) - bw;
    if (which >= 1) /* the gap sits between close and the other two */
        r.left -= ween_ncm(2) + bw * which;
    r.top = frame + (cap - bh) / 2;
    r.right = r.left + bw;
    r.bottom = r.top + bh;
    return r;
}

static RECT nc_close_rect(const struct ween_wnd *w)
{
    return nc_button_rect(w, 0);
}

/* Which caption buttons a window has, by its style. */
static int nc_has_min(const struct ween_wnd *w)
{
    /* a tool window's caption holds the close box and nothing else */
    return !(w->ex_style & WS_EX_TOOLWINDOW) && (w->style & WS_MINIMIZEBOX);
}

static int nc_has_max(const struct ween_wnd *w)
{
    return !(w->ex_style & WS_EX_TOOLWINDOW) && (w->style & WS_MAXIMIZEBOX);
}

/* A question mark before the close box, which a window asks for with
 * WS_EX_CONTEXTHELP. It only appears on one that has neither a minimise nor a
 * maximise box: the strip is not shared. */
static int nc_has_help(const struct ween_wnd *w)
{
    return (w->ex_style & WS_EX_CONTEXTHELP) && !nc_has_min(w) &&
           !nc_has_max(w);
}

/* ---- creation / destruction ------------------------------------------- */

HWND CreateWindowExA(DWORD ex_style, LPCSTR class_name, LPCSTR window_name,
                     DWORD style, int x, int y, int w, int h,
                     HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    return ween_create_window(ex_style, class_name, window_name, NULL, NULL,
                              style, x, y, w, h, parent, menu, inst, param);
}

/* Both forms of CreateWindowEx. The names come in code page 1252 and, from
 * CreateWindowExW, also as they were given: a Unicode window keeps its name
 * in UTF-16, and WM_CREATE is sent in the form of the caller, as Windows
 * sends it. */
HWND ween_create_window(DWORD ex_style, LPCSTR class_name, LPCSTR window_name,
                        LPCWSTR wide_name, LPCWSTR wide_class, DWORD style,
                        int x, int y, int w, int h, HWND parent, HMENU menu,
                        HINSTANCE inst, LPVOID param)
{
    (void)inst;
    ensure_builtins();
    const ween_class *cls = find_class(class_name ? class_name : "");
    if (!cls)
        return NULL;

    struct ween_wnd *wnd = calloc(1, sizeof(*wnd));
    if (!wnd)
        return NULL;
    wnd->cls = cls;
    wnd->icon = cls->icon;
    wnd->proc = cls->proc;
    wnd->unicode = cls->unicode;
    wnd->style = style;
    wnd->ex_style = ex_style;
    wnd->scroll_max = 100;
    /* Nothing has been said about the pointer yet, which is not the same as
     * having said "an arrow": a window that never tells the server what it
     * wants inherits the root's cursor, and on a bare X server that is the
     * X shape rather than an arrow. */
    wnd->cursor_shown = -1;
    /* CW_USEDEFAULT: the system picks. For a size it is valid only on an
     * overlapped window -- win32 sets a popup or a child asking for one to
     * nothing, and so does this -- and where it is valid Windows cascades a
     * window across the desktop at about three quarters of it. Nothing here
     * cascades; the size is those three quarters, which is what a program
     * that says "you decide" is asking for. Before this, a window created
     * that way took the number itself as its width and failed to be made at
     * all. */
    if (w == CW_USEDEFAULT || h == CW_USEDEFAULT) {
        int overlapped = !(style & (WS_CHILD | WS_POPUP));
        if (w == CW_USEDEFAULT)
            w = overlapped ? GetSystemMetrics(SM_CXSCREEN) * 3 / 4 : 0;
        if (h == CW_USEDEFAULT)
            h = overlapped ? GetSystemMetrics(SM_CYSCREEN) * 3 / 4 : 0;
    }
    wnd->x = x == CW_USEDEFAULT ? 0 : x;
    wnd->y = y == CW_USEDEFAULT ? 0 : y;
    wnd->w = w;
    wnd->h = h;
    /* The same parameter means two things, as it does in win32: a child's
     * control id, and a top-level window's menu. */
    if (style & WS_CHILD)
        wnd->id = (UINT_PTR)menu;
    else
        wnd->menu = (HMENU)menu;
    /* A window made from a class that names a menu is given that menu when
     * it asks for none of its own, which is how a program that keeps its bar
     * in its resource script comes to have one without a line about it. */
    if (!(style & WS_CHILD) && !wnd->menu && cls && cls->menu_name)
        wnd->menu = LoadMenuA(inst, cls->menu_name);
    wnd->menu_hot = -1;
    wnd->font = ween_gui_font();
    wnd->visible = (style & WS_VISIBLE) != 0;
    if (!(wide_name ? ween_wnd_set_text_w(wnd, wide_name)
                    : ween_wnd_set_text(wnd, window_name))) {
        free(wnd->text);
        free(wnd->wtext);
        free(wnd);
        return NULL;
    }

    if (style & WS_CHILD) {
        if (!parent) {
            free(wnd);
            return NULL;
        }
        wnd->parent = parent;
        /* append to preserve creation (tab) order */
        struct ween_wnd **link = &parent->first_child;
        while (*link)
            link = &(*link)->next_sibling;
        *link = wnd;
    } else {
        if (!ween_active_backend) {
            /* WEEN32_HEADLESS=1 runs any app without a display (present goes
             * to $WEEN32_BMP if set) — used to screenshot examples in CI. */
            if (getenv("WEEN32_HEADLESS"))
                ween_active_backend = ween_backend_headless();
            else
                ween_active_backend = ween_backend_x11();
        }
        if (!ween_active_backend) {
            free(wnd);
            return NULL;
        }
        if (!ween_surface_init(&wnd->surface, w, h)) {
            free(wnd);
            return NULL;
        }
        /* A top-level without a caption that never takes the keyboard, or
         * stays above everything, is a menu, a drop-down list or a tooltip:
         * the window system should place it exactly and leave it alone,
         * which on X11 also puts it above every other application's
         * windows. Any other window is one the window manager keeps -- a
         * tool palette included, which win32 keeps above its owner only,
         * not above the rest of the desktop. */
        unsigned wflags = (style & WS_CAPTION) != WS_CAPTION &&
                                  (ex_style &
                                   (WS_EX_NOACTIVATE | WS_EX_TOPMOST))
                              ? WEEN_WIN_UNMANAGED
                              : 0u;
        wnd->backend_win =
            ween_active_backend->open(x, y, w, h, wnd->text, wflags);
        if (wnd->backend_win && (style & WS_THICKFRAME) &&
            ween_active_backend->set_resizable)
            ween_active_backend->set_resizable(wnd->backend_win, 1);
        /* Who put it up, and whether it is a dialog. A window system that is
         * told neither has no reason to treat a modal box differently from an
         * application's main window -- and a window manager that arranges
         * windows for you will arrange it. */
        wnd->owner = parent;
        if (wnd->backend_win && ween_active_backend->set_owner) {
            int is_dialog = (style & DS_MODALFRAME) != 0 ||
                            (cls->name && !strcmp(cls->name, "#32770"));
            ween_active_backend->set_owner(
                wnd->backend_win,
                parent && parent->backend_win ? parent->backend_win : NULL,
                is_dialog                       ? WEEN_KIND_DIALOG
                : ex_style & WS_EX_TOOLWINDOW ? WEEN_KIND_UTILITY
                                                : WEEN_KIND_NORMAL);
        }
        /* A window is opened off the screen and appears when it is shown.
         * Without WS_VISIBLE it stays back — which is how a box that is made
         * once and put up later avoids standing in the corner of the screen
         * from the moment the program starts.
         *
         * Last, after it is said whether it can be resized and whose it is:
         * a window manager decides how to manage a window when it is first
         * put on the screen, from what it reads then. i3 floats a window
         * whose size hints say it cannot be resized, and a dialog, and tiles
         * everything else -- shown first, a resizable frame went up with the
         * fixed size it was opened at, and a dialog as an application. */
        if (wnd->backend_win && ween_active_backend->show)
            ween_active_backend->show(wnd->backend_win, (style & WS_VISIBLE) != 0);
        /* A window that did not say where it goes is put somewhere by the
         * window system, and where that is has to be read back rather than
         * assumed: taking it for the origin is what left a maximised window
         * sized to the screen but still sitting where it was. */
        if (wnd->backend_win && (x == CW_USEDEFAULT || y == CW_USEDEFAULT) &&
            ween_active_backend->origin)
            ween_active_backend->origin(wnd->backend_win, &wnd->x, &wnd->y);
        if (!wnd->backend_win) {
            ween_surface_free(&wnd->surface);
            free(wnd);
            return NULL;
        }
        wnd->next_top = g_tops;
        g_tops = wnd;
        /* A menu does not take the keyboard: the window under it keeps its
         * focus, so its caret is still there when the menu goes away. And a
         * window made without being shown takes nothing either — what is
         * active is what is on the screen, so a palette built ahead of time
         * and shown later leaves the caret where it was. */
        if (!(ex_style & WS_EX_NOACTIVATE) && (style & WS_VISIBLE)) {
            g_active = wnd;
            g_focus = wnd;
        }
    }

    CREATESTRUCTA cs;
    memset(&cs, 0, sizeof(cs));
    cs.lpCreateParams = param;
    cs.hwndParent = parent;
    cs.x = wnd->x;
    cs.y = wnd->y;
    cs.cx = w;
    cs.cy = h;
    cs.style = (LONG)style;
    cs.lpszName = window_name;
    cs.lpszClass = class_name;
    if (wide_name) {
        CREATESTRUCTW csw;
        memcpy(&csw, &cs, sizeof csw);
        csw.lpszName = wide_name;
        csw.lpszClass = wide_class;
        SendMessageW(wnd, WM_CREATE, 0, (LPARAM)&csw);
    } else {
        SendMessageA(wnd, WM_CREATE, 0, (LPARAM)&cs);
    }

    /* win32 sends WM_SIZE as part of creating a window, and an app that lays
     * its children out there — which is the usual way — sees nothing at all
     * without it. */
    {
        RECT cr;
        GetClientRect(wnd, &cr);
        SendMessageA(wnd, WM_SIZE, SIZE_RESTORED,
                     MAKELPARAM((WORD)cr.right, (WORD)cr.bottom));
    }

    ween_damage_all(wnd);
    if (wnd->parent)
        ween_damage_all(wnd);
    /* A document made in a window of documents: it counts among them, is
     * maximised if it asks to be, and becomes the active one. */
    if (wnd->parent && wnd->parent->mdi_client &&
        (ex_style & WS_EX_MDICHILD)) {
        wnd->parent->mdi_made++;
        if (style & WS_MAXIMIZE)
            ween_maximize(wnd);
        else if (style & WS_MINIMIZE)
            ween_minimize(wnd);
        ween_mdi_adopt(wnd->parent, wnd);
    }
    return wnd;
}

BOOL DestroyWindow(HWND wnd)
{
    if (!wnd || wnd->destroyed)
        return FALSE;
    wnd->destroyed = 1;
    /* the active document going: the next one becomes active first */
    if (wnd->parent && wnd->parent->mdi_client)
        ween_mdi_forget(wnd->parent, wnd);

    while (wnd->first_child) {
        struct ween_wnd *c = wnd->first_child;
        wnd->first_child = c->next_sibling;
        c->next_sibling = NULL;
        DestroyWindow(c);
    }
    /* A window going away with the pointer lets go of it first, and hears
     * that it has, while it can still answer. */
    if (g_capture == wnd)
        ReleaseCapture();
    SendMessageA(wnd, WM_DESTROY, 0, 0);

    /* The parent is told its child is going, while the child is still there
     * to be named. A control that holds one of its children by handle — a
     * rebar's band, and it will not be the last — has nothing else to tell it
     * that the window it is pointing at has been freed, and lays the freed
     * one out the next time it lays anything out. win32 sends the same
     * message for a child being created and for one being pressed; only this
     * half is here, and the ROADMAP says so. */
    if (wnd->parent && !(wnd->ex_style & WS_EX_NOPARENTNOTIFY))
        SendMessageA(wnd->parent, WM_PARENTNOTIFY,
                     MAKEWPARAM(WM_DESTROY, (WORD)wnd->id), (LPARAM)wnd);

    if (wnd->parent) {
        struct ween_wnd **link = &wnd->parent->first_child;
        while (*link && *link != wnd)
            link = &(*link)->next_sibling;
        if (*link)
            *link = wnd->next_sibling;
    } else {
        if (ween_active_backend && wnd->backend_win)
            ween_active_backend->close(wnd->backend_win);
        ween_surface_free(&wnd->surface);
        for (struct ween_wnd **link = &g_tops; *link; link = &(*link)->next_top) {
            if (*link == wnd) {
                *link = wnd->next_top;
                break;
            }
        }
        if (g_active == wnd) {
            /* What takes the keyboard when the active window goes: the first
             * one that can have it. A window put up not to be activated — a
             * menu, the box under an address bar — never becomes active, and
             * neither does one that is hidden or disabled. Handing it to
             * whichever window happens to be newest is how a hidden popup
             * came to swallow every press meant for the window behind it. */
            struct ween_wnd *next = NULL;
            for (struct ween_wnd *t = g_tops; t; t = t->next_top)
                if (t->visible && !(t->style & WS_DISABLED) &&
                    !(t->ex_style & WS_EX_NOACTIVATE)) {
                    next = t;
                    break;
                }
            g_active = next;
            /* And it is repainted, because a caption says which window has
             * the keyboard: the one that takes it back from a box that has
             * just closed was still wearing the grey caption otherwise, with
             * the state right and the pixels a lie. Only the new one is
             * damaged -- the old one is this window, half torn down. */
            if (next)
                ween_damage_all(next);
        }
    }
    if (g_focus == wnd) {
        /* A box that closes hands the keyboard back to the window now
         * active, which hears WM_SETFOCUS as on Windows, where activating
         * it gives it the focus: that is where a program puts the keyboard
         * back in the child it wants (a spreadsheet frame, in its grid).
         * Not for a child: its top level is still the one being torn down,
         * or still has the keyboard. */
        if (!wnd->parent && g_active) {
            g_focus = NULL;
            SetFocus(g_active);
        } else
            g_focus = g_active;
    }
    if (g_capture == wnd)
        g_capture = NULL;
    if (g_hot == wnd)
        g_hot = NULL;
    ween_controls_free(wnd);
    ween_kill_timers_of(wnd);
    /* The menu a window wears goes with it, submenus and all, which is
     * win32's rule and the only way a menu a class loaded can ever be freed:
     * the application never sees that handle. SetMenu is the other half of
     * the rule and does *not* free the one it replaces -- that one the
     * application put there and still owns. */
    if (wnd->menu)
        DestroyMenu(wnd->menu);
    /* Not freed here. A window destroyed from inside its own message
     * procedure is the ordinary way a modeless dialog closes itself --
     * `case IDCANCEL: DestroyWindow(hDlg)` -- and whoever called that
     * procedure is still inside it and about to read the window again: the
     * dialog manager wants the result the procedure left, the message loop
     * asks whether a window has gone before dispatching to it. On Windows a
     * window is a handle and the memory outlives the moment; here it is a
     * pointer, and freeing it under the caller is a use-after-free the
     * sanitizer finds and a crash it does not.
     *
     * So the window is taken out of every list, marked, and put aside. What
     * is left is freed by the message loop, which is the one place nothing
     * is inside a window procedure. Until then it is still readable and
     * still says it is destroyed, which is what every one of those callers
     * is asking. */
    wnd->next_top = g_dead;
    g_dead = wnd;
    return TRUE;
}

/* Free what DestroyWindow set aside. Called from the message loop only: a
 * window procedure may be somewhere up the stack anywhere else. */
static void reap_windows(void)
{
    while (g_dead) {
        struct ween_wnd *w = g_dead;
        g_dead = w->next_top;
        free(w->text);
        free(w->wtext);
        free(w);
    }
}

/* Maximise a window of its own, as Windows does: it fills the work area and
 * its sizing frame lies just outside, off the screen, so that its caption
 * starts at the top of the work area. A backend that cannot put a window
 * partly off the screen gets it filling the screen, frame and all. */
/* ---- a child maximised, or shown as an icon, in its parent -------------- */

static void child_tell_size(struct ween_wnd *child)
{
    RECT cr;
    GetClientRect(child, &cr);
    SendMessageA(child, WM_SIZE,
                 child->maximized ? SIZE_MAXIMIZED
                 : child->minimized ? SIZE_MINIMIZED
                                    : SIZE_RESTORED,
                 MAKELPARAM((WORD)cr.right, (WORD)cr.bottom));
}

/* A maximised child covers the client area of its parent with its own: its
 * frame and its caption lie outside, where the parent clips them. */
static void child_fit(struct ween_wnd *child)
{
    RECT pr;
    /* everything outside its client area is out of sight: the frame, the
     * caption and the sunken edge of the client area */
    int frame = ween_has_caption(child)
                    ? ween_frame_width(child) + caption_client_edge(child)
                    : 0;
    int cap = ween_has_caption(child) ? ween_caption_height(child) : 0;
    GetClientRect(child->parent, &pr);
    MoveWindow(child, -frame, -frame - cap, pr.right + 2 * frame,
               pr.bottom + 2 * frame + cap, TRUE);
}

/* Where icon number `slot` of a parent stands: the icons fill the bottom
 * row from the left, then the row above it. */
static void icon_slot(struct ween_wnd *parent, int slot, int *x, int *y)
{
    RECT pr;
    int cx = GetSystemMetrics(SM_CXMINSPACING);
    int cy = GetSystemMetrics(SM_CYMINSPACING);
    int per_row;
    GetClientRect(parent, &pr);
    per_row = pr.right / cx > 0 ? pr.right / cx : 1;
    *x = slot % per_row * cx;
    *y = pr.bottom - (slot / per_row + 1) * cy;
}

/* The first slot no other icon of the parent stands on. */
static int icon_free_slot(struct ween_wnd *child)
{
    for (int slot = 0;; slot++) {
        int x, y, taken = 0;
        icon_slot(child->parent, slot, &x, &y);
        for (struct ween_wnd *s = child->parent->first_child; s;
             s = s->next_sibling)
            taken |= s != child && s->minimized && s->x == x && s->y == y;
        if (!taken)
            return slot;
    }
}

/* Puts the icons of `parent` back on their grid, without a gap, in the
 * order they stand in: by row from the bottom, then from the left. */
void ween_arrange_icons(struct ween_wnd *parent)
{
    int slot = 0;
    for (;;) {
        struct ween_wnd *next = NULL;
        for (struct ween_wnd *s = parent->first_child; s; s = s->next_sibling) {
            if (!s->minimized || s->icon_placed)
                continue;
            if (!next || s->y > next->y || (s->y == next->y && s->x < next->x))
                next = s;
        }
        if (!next)
            break;
        next->icon_placed = 1;
        next->icon_slot = slot++;
    }
    for (struct ween_wnd *s = parent->first_child; s; s = s->next_sibling) {
        int x, y;
        if (!s->minimized)
            continue;
        s->icon_placed = 0;
        icon_slot(parent, s->icon_slot, &x, &y);
        if (x != s->x || y != s->y) {
            InvalidateRect(s, NULL, TRUE);
            MoveWindow(s, x, y, s->w, s->h, TRUE);
        }
    }
}

/* The client area of `wnd` changed: its maximised children follow it, and
 * its icons stay at its bottom. */
static void children_follow(struct ween_wnd *wnd)
{
    int icons = 0;
    for (struct ween_wnd *c = wnd->first_child; c;) {
        struct ween_wnd *next = c->next_sibling;
        if (c->maximized)
            child_fit(c);
        icons |= c->minimized;
        c = next;
    }
    if (icons)
        ween_arrange_icons(wnd);
}

static void child_maximize(struct ween_wnd *child)
{
    if (child->maximized)
        return;
    if (!child->minimized) {
        RECT r = { child->x, child->y, child->x + child->w,
                   child->y + child->h };
        child->restore_rect = r;
    }
    InvalidateRect(child, NULL, TRUE);
    child->minimized = 0;
    child->maximized = 1;
    {
        int w = child->w, h = child->h;
        child_fit(child);
        if (child->w == w && child->h == h)
            child_tell_size(child);
    }
    ween_damage_all(child);
}

static void child_minimize(struct ween_wnd *child)
{
    int x, y;
    if (child->minimized)
        return;
    if (!child->maximized) {
        RECT r = { child->x, child->y, child->x + child->w,
                   child->y + child->h };
        child->restore_rect = r;
    }
    InvalidateRect(child, NULL, TRUE);
    child->max_before_min = child->maximized;
    child->maximized = 0;
    child->minimized = 1;
    icon_slot(child->parent, icon_free_slot(child), &x, &y);
    MoveWindow(child, x, y, GetSystemMetrics(SM_CXMINIMIZED),
               GetSystemMetrics(SM_CYMINIMIZED), TRUE);
    ween_damage_all(child);
}

static void child_restore(struct ween_wnd *child)
{
    RECT r = child->restore_rect;
    if (!child->minimized && !child->maximized)
        return;
    InvalidateRect(child, NULL, TRUE);
    if (child->minimized && child->max_before_min) {
        child->minimized = 0;
        child->maximized = 1;
        child_fit(child);
    } else {
        child->minimized = 0;
        child->maximized = 0;
        MoveWindow(child, r.left, r.top, r.right - r.left, r.bottom - r.top,
                   TRUE);
    }
    ween_damage_all(child);
}

void ween_minimize(struct ween_wnd *wnd)
{
    /* a window of its own is minimised by the window system, which this
     * library does not ask */
    if (wnd && wnd->parent) {
        int was = wnd->minimized;
        child_minimize(wnd);
        if (!was && wnd->parent->mdi_client)
            ween_mdi_minimized(wnd->parent, wnd);
    }
}

void ween_maximize(struct ween_wnd *wnd)
{
    if (wnd && wnd->parent) {
        child_maximize(wnd);
        return;
    }
    if (!wnd || wnd->parent || wnd->maximized)
        return;
    RECT r, work;
    GetWindowRect(wnd, &r);
    wnd->restore_rect = r;
    wnd->maximized = 1;
    int w = wnd->w, h = wnd->h;
    if (ween_active_backend && ween_active_backend->maximize) {
        int frame = ween_has_caption(wnd) ? ween_frame_width(wnd) : 0;
        ween_work_area(&work);
        if (wnd->backend_win)
            ween_active_backend->maximize(wnd->backend_win, frame);
        MoveWindow(wnd, work.left - frame, work.top - frame,
                   work.right - work.left + 2 * frame,
                   work.bottom - work.top + 2 * frame, TRUE);
    } else {
        MoveWindow(wnd, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                   GetSystemMetrics(SM_CYSCREEN), TRUE);
    }
    /* It may have been made at that size already; it is maximised now all
     * the same, and Windows says so. */
    if (wnd->w == w && wnd->h == h) {
        RECT cr;
        GetClientRect(wnd, &cr);
        SendMessageA(wnd, WM_SIZE, SIZE_MAXIMIZED,
                     MAKELPARAM((WORD)cr.right, (WORD)cr.bottom));
    }
    ween_damage_all(wnd);
}

void ween_restore(struct ween_wnd *wnd)
{
    if (wnd && wnd->parent) {
        child_restore(wnd);
        return;
    }
    if (!wnd || wnd->parent || !wnd->maximized)
        return;
    RECT r = wnd->restore_rect;
    wnd->maximized = 0;
    if (ween_active_backend && ween_active_backend->maximize && wnd->backend_win)
        ween_active_backend->maximize(wnd->backend_win, 0);
    if (r.right > r.left)
        MoveWindow(wnd, r.left, r.top, r.right - r.left, r.bottom - r.top,
                   TRUE);
    ween_damage_all(wnd);
}

BOOL ShowWindow(HWND wnd, int cmd)
{
    if (!wnd)
        return FALSE;
    BOOL was = wnd->visible;
    /* Maximised before it is shown, so that it goes up at its full size
     * rather than being seen at the size it was made and then grown. */
    if (cmd == SW_SHOWMAXIMIZED && !wnd->parent)
        ween_maximize(wnd);
    else if (cmd == SW_RESTORE && !wnd->parent)
        ween_restore(wnd);
    /* a child with a caption: maximised in its parent, shown as an icon in
     * it, or put back where it was */
    else if (wnd->parent && ween_has_caption(wnd)) {
        if (cmd == SW_SHOWMAXIMIZED)
            ween_maximize(wnd);
        else if (cmd == SW_MINIMIZE || cmd == SW_SHOWMINIMIZED ||
                 cmd == SW_SHOWMINNOACTIVE)
            ween_minimize(wnd);
        else if (cmd == SW_RESTORE || cmd == SW_SHOWNORMAL)
            ween_restore(wnd);
    }
    wnd->visible = cmd != SW_HIDE;
    /* WS_VISIBLE follows, as in win32: a style read with GetWindowLong and
     * written back with a bit changed must not hide a window that shows. */
    if (wnd->visible)
        wnd->style |= WS_VISIBLE;
    else
        wnd->style &= ~(DWORD)WS_VISIBLE;
    /* A window of its own is put on the screen or taken off it; a child is
     * only a rectangle in its parent's, and repainting is the whole of it. */
    if (!wnd->parent && wnd->backend_win && ween_active_backend) {
        /* Told before it goes up, not after: a window manager decides where
         * the keyboard goes at the moment it puts a window on the screen. */
        if (wnd->visible && (cmd == SW_SHOWNA || cmd == SW_SHOWNOACTIVATE) &&
            ween_active_backend->no_activate)
            ween_active_backend->no_activate(wnd->backend_win);
        if (ween_active_backend->show)
            ween_active_backend->show(wnd->backend_win, wnd->visible);
    }
    /* Showing a window of its own is what makes it the active one — that is
     * where a dialog gets the keyboard from. The two commands that say "and
     * do not activate it" are how a palette is floated over the window being
     * worked in without taking the caret out of it. */
    if (!wnd->parent && wnd->visible && cmd != SW_SHOWNA &&
        cmd != SW_SHOWNOACTIVATE && !(wnd->ex_style & WS_EX_NOACTIVATE)) {
        ween_set_active(wnd);
        /* The keyboard goes to it unless it is already inside it: a dialog
         * that put the caret in one of its fields while it was still hidden
         * keeps it there when it comes up.
         *
         * Through SetFocus rather than by assignment, so that the window
         * hears WM_SETFOCUS -- which is where a program puts the keyboard
         * where it really wants it. Notepad's whole answer to that message is
         * `SetFocus(hwndEdit)`, and until this it was never sent: the program
         * came up with the caret nowhere and typing went into the void until
         * something was clicked. Every program written to win32 assumes the
         * window it shows has the keyboard, because on Windows it does. */
        if (!g_focus || ween_top_level(g_focus) != wnd)
            SetFocus(wnd);
    }
    ween_damage_all(wnd);
    return was;
}

LRESULT SendDlgItemMessageA(HWND dlg, int id, UINT msg, WPARAM wp, LPARAM lp)
{
    HWND c = GetDlgItem(dlg, id);
    return c ? SendMessageA(c, msg, wp, lp) : 0;
}

BOOL SetWindowTextA(HWND wnd, LPCSTR text)
{
    if (!wnd)
        return FALSE;
    if (!ween_wnd_set_text(wnd, text))
        return FALSE;
    SendMessageA(wnd, WM_SETTEXT, 0, (LPARAM)text);
    ween_damage_all(wnd);
    return TRUE;
}

/* A window's text is whatever it answers WM_GETTEXT with, not what is in its
 * own field: a combo box's is its edit's, and asking the window rather than
 * reading the structure is what lets it say so. */
int GetWindowTextA(HWND wnd, LPSTR out, int max)
{
    if (!wnd || !out || max <= 0)
        return 0;
    out[0] = 0;
    return (int)SendMessageA(wnd, WM_GETTEXT, (WPARAM)max, (LPARAM)out);
}

int GetClassNameA(HWND wnd, LPSTR out, int max)
{
    const char *name;
    int n;
    if (!wnd || !out || max <= 0)
        return 0;
    name = wnd->cls && wnd->cls->name ? wnd->cls->name : "";
    n = (int)strlen(name);
    if (n > max - 1)
        n = max - 1;
    memcpy(out, name, (size_t)n);
    out[n] = 0;
    return n;
}

BOOL MoveWindow(HWND wnd, int x, int y, int w, int h, BOOL repaint)
{
    if (!wnd)
        return FALSE;
    /* A window of its own has to be moved on the screen, not only in the
     * bookkeeping: the window system is the thing that knows where it is,
     * and a popup put up once and moved afterwards — a box under a field
     * that follows it — would otherwise stay where it was made. */
    int moved_to = x != wnd->x || y != wnd->y;
    if (!wnd->parent && moved_to && wnd->backend_win && ween_active_backend &&
        ween_active_backend->move_by)
        ween_active_backend->move_by(wnd->backend_win, x - wnd->x, y - wnd->y);
    wnd->x = x;
    wnd->y = y;
    /* win32 tells a window it moved, before it tells it its new size: WM_MOVE
     * with where its client area now begins, on the screen for a top-level
     * and in its parent's client area for a child. A window that keeps its
     * own place -- a floating toolbar hit-testing its close box -- otherwise
     * goes on believing it is where it was made. */
    if (moved_to) {
        int ox, oy;
        own_client_origin(wnd, &ox, &oy);
        SendMessageA(wnd, WM_MOVE, 0,
                     MAKELPARAM((WORD)(short)(x + ox), (WORD)(short)(y + oy)));
    }
    if (!wnd->parent && (w != wnd->w || h != wnd->h)) {
        resize_top(wnd, w, h);
        if (ween_active_backend && ween_active_backend->resize)
            ween_active_backend->resize(wnd->backend_win, wnd->w, wnd->h);
    } else {
        h = ween_combo_moved_height(wnd, h);
        int moved = w != wnd->w || h != wnd->h;
        wnd->w = w;
        wnd->h = h;
        /* Moving a child is a size change like any other, and win32 says so.
         * A control that lays its own contents out — which is the usual way
         * to write one — otherwise never hears that it grew. */
        if (moved) {
            child_tell_size(wnd);
            children_follow(wnd);
        }
    }
    if (repaint)
        ween_damage_all(wnd);
    return TRUE;
}

/* MoveWindow with the parts a caller does not care about left out. The one
 * that matters here is SWP_NOMOVE: a window that resizes itself must not
 * have to ask where it is first, because on a display with a window manager
 * the answer is where the manager put it, and moving it back there again
 * walks it across the screen by the width of its own frame. */
/* ween32's own z-order: `g_tops` head first.
 *
 * **What the library can promise and what it cannot.** This order is exact
 * and a program can read it back through GetTopWindow and GetWindow. What
 * the screen shows is the window manager's business: on X11 a raise is a
 * request that may be reordered or refused, so the backend is *asked* and
 * never assumed to have obeyed. The two agreeing is the normal case and not
 * a guarantee. */
void ween_raise_top(struct ween_wnd *wnd)
{
    if (!wnd)
        return;
    for (struct ween_wnd **link = &g_tops; *link; link = &(*link)->next_top)
        if (*link == wnd) {
            *link = wnd->next_top;
            break;
        }
    wnd->next_top = g_tops;
    g_tops = wnd;
    if (ween_active_backend && ween_active_backend->raise && wnd->backend_win)
        ween_active_backend->raise(wnd->backend_win);
}

HWND GetTopWindow(HWND parent)
{
    /* NULL asks about the desktop, whose children are the top-levels. */
    if (!parent)
        return g_tops;
    return parent->first_child;
}

HWND GetWindow(HWND wnd, UINT cmd)
{
    if (!wnd)
        return NULL;
    switch (cmd) {
    case GW_CHILD:
        return wnd->first_child;
    case GW_OWNER:
        return wnd->owner;
    case GW_HWNDNEXT:
    case GW_HWNDPREV:
    case GW_HWNDFIRST:
    case GW_HWNDLAST: {
        /* A top-level's siblings are the other top-levels, in ween32's own
         * order; a child's are its parent's children. */
        struct ween_wnd *first =
            wnd->parent ? wnd->parent->first_child : g_tops;
        struct ween_wnd *t, *prev = NULL, *last = NULL;
        if (cmd == GW_HWNDFIRST)
            return first;
        for (t = first; t; t = wnd->parent ? t->next_sibling : t->next_top) {
            last = t;
            if (t == wnd)
                break;
            prev = t;
        }
        if (cmd == GW_HWNDPREV)
            return t == wnd ? prev : NULL;
        if (cmd == GW_HWNDNEXT)
            return t == wnd ? (wnd->parent ? wnd->next_sibling : wnd->next_top)
                            : NULL;
        for (t = first; t; t = wnd->parent ? t->next_sibling : t->next_top)
            last = t;
        return last;
    }
    default:
        return NULL;
    }
}

BOOL SetWindowPos(HWND wnd, HWND after, int x, int y, int cx, int cy,
                  UINT flags)
{
    if (!wnd)
        return FALSE;
    /* **`after` is honoured for HWND_TOP, and only for HWND_TOP.** It used
     * to be dropped entirely, with a comment saying one window was in front
     * of another by its age -- which was true, and was the whole reason an
     * application could not raise a window.
     *
     * HWND_BOTTOM and a named window are **not** here, and their absence is
     * deliberate: this argument is where raising and activating turn out to
     * be told apart, and only HWND_TOP has been read off the machine. A
     * symmetric guess at the rest would be three quarters of a parameter
     * invented in the one place the whole design lives.
     *
     * HWND_TOP is NULL, so a caller meaning to leave the order alone says
     * SWP_NOZORDER rather than passing nothing.
     *
     * **And this moves the z-order without activating**, which is not what
     * the machine does for a plain HWND_TOP: it raises *and* activates
     * unless SWP_NOACTIVATE. Activation is not built yet and this does not
     * pretend to it. */
    if (!(flags & SWP_NOZORDER) && !wnd->parent) {
        if (after == HWND_TOP)
            ween_raise_top(wnd);
    }
    /* **A child goes to the top of its siblings too.** The first child is
     * the top of a window's z-order, which is also the order GetWindow
     * walks and the order Tab visits: a tabbed dialog puts each page it
     * creates after its buttons back behind the tab strip this way. Only
     * HWND_TOP, as for the top-levels. */
    if (!(flags & SWP_NOZORDER) && wnd->parent && after == HWND_TOP) {
        struct ween_wnd **link = &wnd->parent->first_child;
        while (*link && *link != wnd)
            link = &(*link)->next_sibling;
        if (*link) {
            *link = wnd->next_sibling;
            wnd->next_sibling = wnd->parent->first_child;
            wnd->parent->first_child = wnd;
            InvalidateRect(wnd, NULL, TRUE);
        }
    }
    if (flags & SWP_NOMOVE) {
        x = wnd->x;
        y = wnd->y;
    }
    if (flags & SWP_NOSIZE) {
        cx = wnd->w;
        cy = wnd->h;
    }
    /* **The frame is whatever the style says when it is asked for**: the
     * client rectangle is computed from the style each time, so a style
     * changed with SetWindowLong already moved it. What SWP_FRAMECHANGED
     * adds is what the window was not told: its client size, when the move
     * itself does not change the window's size and so says nothing, and a
     * repaint of the frame. SetWindowLong kept the client size the window
     * last heard of (`told_w`, `told_h`). */
    int same_size = cx == wnd->w && cy == wnd->h;
    /* A maximised window keeps its frame off the screen, and the backend
     * was told how wide that frame is. A window that loses its caption
     * while maximised -- a program going full screen -- has none left to
     * keep off, and one that gets it back has it again. */
    if ((flags & SWP_FRAMECHANGED) && !wnd->parent && wnd->maximized &&
        wnd->backend_win && ween_active_backend &&
        ween_active_backend->maximize)
        ween_active_backend->maximize(
            wnd->backend_win,
            ween_has_caption(wnd) ? ween_frame_width(wnd) : 0);
    MoveWindow(wnd, x, y, cx, cy, (flags & SWP_NOREDRAW) ? FALSE : TRUE);
    if (flags & SWP_FRAMECHANGED) {
        RECT cr;
        GetClientRect(wnd, &cr);
        if (wnd->frame_stale && same_size &&
            (cr.right != wnd->told_w || cr.bottom != wnd->told_h))
        {
            SendMessageA(wnd, WM_SIZE,
                         wnd->maximized ? SIZE_MAXIMIZED : SIZE_RESTORED,
                         MAKELPARAM((WORD)cr.right, (WORD)cr.bottom));
            children_follow(wnd);
        }
        wnd->frame_stale = 0;
        if (!(flags & SWP_NOREDRAW))
            ween_damage_all(wnd);
    }
    if (flags & SWP_SHOWWINDOW)
        ShowWindow(wnd, SW_SHOW);
    if (flags & SWP_HIDEWINDOW)
        ShowWindow(wnd, SW_HIDE);
    return TRUE;
}

/* A control's text by its id, and setting it: what a dialog reads back from
 * what was typed, and writes into a field it fills in. */
UINT GetDlgItemTextA(HWND dlg, int id, LPSTR out, int max)
{
    HWND c = GetDlgItem(dlg, id);
    if (!out || max <= 0)
        return 0;
    out[0] = 0;
    if (!c)
        return 0;
    return (UINT)GetWindowTextA(c, out, max);
}

BOOL SetDlgItemTextA(HWND dlg, int id, LPCSTR text)
{
    HWND c = GetDlgItem(dlg, id);
    return c ? SetWindowTextA(c, text) : FALSE;
}

HWND GetDlgItem(HWND dlg, int id)
{
    if (!dlg)
        return NULL;
    for (struct ween_wnd *c = dlg->first_child; c; c = c->next_sibling) {
        if ((int)c->id == id)
            return c;
    }
    return NULL;
}

int GetDlgCtrlID(HWND wnd)
{
    return wnd ? (int)wnd->id : 0;
}

HWND ween_focus_get(void)
{
    return g_focus;
}

/* Walk the child list in creation order to the next/previous WS_TABSTOP window
 * after `cur`, wrapping around — the dialog manager's Tab navigation. */
/* The tab stops under a window, in the order Tab visits them. A container
 * that is not itself a stop but marks itself WS_EX_CONTROLPARENT is walked
 * into rather than over: that is how a control inside a rebar band, or
 * inside any other grouping window, gets into the ring. Without it Tab only
 * ever sees a window's own children, and a shell's address bar — which sits
 * two windows down — is unreachable. */
static void tab_collect(struct ween_wnd *parent, HWND *out, int *n, int max)
{
    for (struct ween_wnd *c = parent->first_child; c; c = c->next_sibling) {
        if (!c->visible || (c->style & WS_DISABLED)) /* as win32 skips them */
            continue;
        if (c->style & WS_TABSTOP) {
            if (*n < max)
                out[(*n)++] = c;
        } else if (c->ex_style & WS_EX_CONTROLPARENT) {
            tab_collect(c, out, n, max);
        }
    }
}

HWND ween_tab_next(HWND dlg, HWND cur, int forward)
{
    HWND stop[64];
    int n = 0, at = -1;
    tab_collect(dlg, stop, &n, (int)(sizeof(stop) / sizeof(*stop)));
    if (!n)
        return NULL;
    for (int i = 0; i < n; i++)
        if (stop[i] == cur)
            at = i;
    if (at < 0) /* the focus is nowhere in the ring: start at either end */
        return forward ? stop[0] : stop[n - 1];
    return stop[(at + (forward ? 1 : n - 1)) % n];
}

/* **HideCaret and ShowCaret.** The caret a window draws (an edit's) goes
 * away for as many ShowCaret calls as there were HideCaret ones, as in
 * win32; a program hides it while it draws over it, and a test shows the
 * phase of the blink a capture caught. */
BOOL HideCaret(HWND wnd)
{
    if (!wnd)
        wnd = ween_focus_get();
    if (!wnd)
        return FALSE;
    wnd->caret_hidden++;
    InvalidateRect(wnd, NULL, FALSE);
    return TRUE;
}

BOOL ShowCaret(HWND wnd)
{
    if (!wnd)
        wnd = ween_focus_get();
    if (!wnd || wnd->caret_hidden <= 0)
        return FALSE;
    wnd->caret_hidden--;
    InvalidateRect(wnd, NULL, FALSE);
    return TRUE;
}

/* The character a label marks with '&', lowercased, or 0 if it marks none. */
static char mnemonic_of(const struct ween_wnd *w)
{
    for (const char *p = w->text; p && *p; p++) {
        if (*p != '&')
            continue;
        if (p[1] == '&') { /* a literal ampersand, not a marker */
            p++;
            continue;
        }
        if (p[1] >= 'A' && p[1] <= 'Z')
            return (char)(p[1] + 32);
        return p[1];
    }
    return 0;
}

/* Alt+key: the control whose label marks that letter takes the key. A button
 * is clicked; anything else just takes the focus; a static label hands its
 * key to the control after it, as win32 does.
 *
 * **The search goes into a DS_CONTROL page, as Tab does.** A tabbed dialog
 * keeps each page's controls in a child dialog; searching only the frame's
 * own children left every underlined letter on the page dead (Office's
 * Customize, Alt+S on its Options page). Win32's IsDialogMessage walks into
 * WS_EX_CONTROLPARENT children for mnemonics the same way. */
static HWND after_label(HWND label)
{
    for (struct ween_wnd *c = label->next_sibling; c; c = c->next_sibling) {
        if (!c->visible || (c->style & WS_DISABLED))
            continue;
        if (!(SendMessageA(c, WM_GETDLGCODE, 0, 0) & DLGC_STATIC))
            return c;
    }
    return NULL;
}

HWND ween_mnemonic_target(HWND parent, unsigned ch)
{
    if (ch >= 'A' && ch <= 'Z')
        ch += 32;
    for (struct ween_wnd *c = parent->first_child; c; c = c->next_sibling) {
        if (!c->visible || (c->style & WS_DISABLED))
            continue;
        /* **A label's key is the next control's.** "&Name:" over a field
         * puts the caret in the field; the label itself cannot hold the
         * focus. A label with nothing after it gives nothing. */
        if (mnemonic_of(c) == (char)ch) {
            if (SendMessageA(c, WM_GETDLGCODE, 0, 0) & DLGC_STATIC) {
                HWND next = after_label(c);
                if (next)
                    return next;
                continue;
            }
            return c;
        }
        if (c->ex_style & WS_EX_CONTROLPARENT) {
            HWND inner = ween_mnemonic_target(c, ch);
            if (inner)
                return inner;
        }
    }
    return NULL;
}

static UINT button_type(const struct ween_wnd *w); /* defined with BUTTON */

/* A group of option buttons is one tab stop, and it is the *checked* button
 * that holds it: Tab into the group lands on what is set, not on whatever
 * happens to be first. Win32 does this by moving WS_TABSTOP as the selection
 * moves, and so does this — which is why the machine's Folder Options shows
 * its focus rectangle around "Use Windows classic desktop" rather than around
 * the button above it. */
static void radio_take_tabstop(struct ween_wnd *w)
{
    struct ween_wnd *c, *start;
    if (!w || !w->parent)
        return;
    start = w->parent->first_child;
    for (c = w->parent->first_child; c; c = c->next_sibling) {
        if (c->style & WS_GROUP)
            start = c;
        if (c == w)
            break;
    }
    for (c = start; c; c = c->next_sibling) {
        if (c != start && (c->style & WS_GROUP))
            break;
        if (button_type(c) != BS_AUTORADIOBUTTON &&
            button_type(c) != BS_RADIOBUTTON)
            continue;
        if (c == w)
            c->style |= WS_TABSTOP;
        else
            c->style &= ~(DWORD)WS_TABSTOP;
    }
}

/* Arrow keys inside a group of auto-radio buttons move the selection, as they
 * do on Windows: the group is the run between WS_GROUP markers. */
HWND ween_radio_step(HWND cur, int forward)
{
    if (!cur || !cur->parent || button_type(cur) != BS_AUTORADIOBUTTON)
        return NULL;
    struct ween_wnd *start = cur->parent->first_child, *c;
    for (c = cur->parent->first_child; c; c = c->next_sibling) {
        if (c->style & WS_GROUP)
            start = c;
        if (c == cur)
            break;
    }
    HWND list[64];
    int n = 0, idx = -1;
    for (c = start; c && n < 64; c = c->next_sibling) {
        if (c != start && (c->style & WS_GROUP))
            break;
        if (button_type(c) != BS_AUTORADIOBUTTON || !c->visible ||
            (c->style & WS_DISABLED))
            continue;
        if (c == cur)
            idx = n;
        list[n++] = c;
    }
    if (n < 2 || idx < 0)
        return NULL;
    return list[(idx + (forward ? 1 : n - 1)) % n];
}

/* The window that loses the pointer is told, after the change, so that
 * GetCapture already names the new holder when it asks: that is how a drag
 * learns it has been cut short -- a menu opened from the keyboard in the
 * middle of it, or a box put up -- and does not go on following a pointer
 * whose button it will never see come up. A window that takes the capture
 * it already holds has lost nothing and hears nothing. Every change goes
 * through here, the ones the library makes for itself included. */
HWND SetCapture(HWND wnd)
{
    HWND prev = g_capture;
    g_capture = wnd;
    if (prev && prev != wnd)
        SendMessageA(prev, WM_CAPTURECHANGED, 0, (LPARAM)wnd);
    return prev;
}

BOOL ReleaseCapture(void)
{
    SetCapture(NULL);
    return TRUE;
}

HWND GetCapture(void)
{
    return g_capture;
}

BOOL EnableWindow(HWND wnd, BOOL enable)
{
    if (!wnd)
        return FALSE;
    BOOL was_disabled = (wnd->style & WS_DISABLED) != 0;
    if (enable)
        wnd->style &= ~(DWORD)WS_DISABLED;
    else
        wnd->style |= WS_DISABLED;
    if (was_disabled != !enable) {
        SendMessageA(wnd, WM_ENABLE, (WPARAM)enable, 0);
        ween_damage_all(wnd);
    }
    return was_disabled;
}

BOOL IsWindowEnabled(HWND wnd)
{
    return wnd && !(wnd->style & WS_DISABLED);
}

/* Whether `in` or a window inside it is `wnd`, comparing addresses only. */
static BOOL holds(const struct ween_wnd *in, HWND wnd)
{
    for (const struct ween_wnd *c = in; c; c = c->next_sibling)
        if (c == wnd || holds(c->first_child, wnd))
            return TRUE;
    return FALSE;
}

BOOL IsWindow(HWND wnd)
{
    /* A handle is the window's address, so a stale or made-up one cannot be
     * read: it is looked for among the windows that exist. */
    if (!wnd)
        return FALSE;
    for (const struct ween_wnd *t = g_tops; t; t = t->next_top)
        if (t == wnd || holds(t->first_child, wnd))
            return TRUE;
    return FALSE;
}

BOOL IsWindowVisible(HWND wnd)
{
    /* and every window above it, since one inside a hidden window is not
     * shown either */
    for (const struct ween_wnd *w = wnd; w; w = w->parent)
        if (!w->visible)
            return FALSE;
    return wnd != NULL;
}

/* How long the text is, which a program asks before allocating room for it.
 * Through WM_GETTEXTLENGTH, so a control that keeps its text somewhere of its
 * own answers for itself. */
int GetWindowTextLengthA(HWND wnd)
{
    return wnd ? (int)SendMessageA(wnd, WM_GETTEXTLENGTH, 0, 0) : 0;
}

/* A message named rather than numbered. The same name always gives the same
 * number, and a name nobody has asked for before takes the next one; win32
 * hands these out from 0xC000 upwards, which is above every WM_ there is. */
UINT RegisterWindowMessageA(LPCSTR name)
{
    static char *names[256];
    static int count;
    if (!name || !*name)
        return 0;
    for (int i = 0; i < count; i++)
        if (!strcmp(names[i], name))
            return (UINT)(0xC000 + i);
    if (count == (int)(sizeof names / sizeof names[0]))
        return 0;
    names[count] = malloc(strlen(name) + 1);
    if (!names[count])
        return 0;
    strcpy(names[count], name);
    return (UINT)(0xC000 + count++);
}

/* Minimising is the window manager's, and nothing here asks for it, so a
 * window is never an icon. Saying so is what a program checking before it
 * saves its position needs; being told it is minimised when it is not would
 * lose the position instead. */
BOOL IsIconic(HWND wnd)
{
    /* a child can be one, in its parent */
    return wnd && wnd->minimized ? TRUE : FALSE;
}

/* Maximised, though, the library does know: a window filling the screen is
 * drawn with the restore button and SC_MAXIMIZE toggles it. */
BOOL IsZoomed(HWND wnd)
{
    return wnd && wnd->maximized ? TRUE : FALSE;
}

BOOL CheckDlgButton(HWND dlg, int id, UINT check)
{
    HWND c = GetDlgItem(dlg, id);
    if (!c)
        return FALSE;
    SendMessageA(c, BM_SETCHECK, check, 0);
    return TRUE;
}

UINT IsDlgButtonChecked(HWND dlg, int id)
{
    HWND c = GetDlgItem(dlg, id);
    return c ? (UINT)SendMessageA(c, BM_GETCHECK, 0, 0) : 0;
}

BOOL CheckRadioButton(HWND dlg, int first, int last, int check)
{
    if (!dlg)
        return FALSE;
    for (struct ween_wnd *c = dlg->first_child; c; c = c->next_sibling)
        if ((int)c->id >= first && (int)c->id <= last)
            SendMessageA(c, BM_SETCHECK,
                         (int)c->id == check ? BST_CHECKED : BST_UNCHECKED, 0);
    return TRUE;
}

/* win32's own string calls. A shell orders names case-insensitively, and this
 * is what it uses to do it. */
int lstrcmpA(LPCSTR a, LPCSTR b)
{
    return strcmp(a ? a : "", b ? b : "");
}

int lstrcmpiA(LPCSTR a, LPCSTR b)
{
    const unsigned char *p = (const unsigned char *)(a ? a : "");
    const unsigned char *q = (const unsigned char *)(b ? b : "");
    for (; *p && *q; p++, q++) {
        int ca = *p >= 'A' && *p <= 'Z' ? *p + 32 : *p;
        int cb = *q >= 'A' && *q <= 'Z' ? *q + 32 : *q;
        if (ca != cb)
            return ca < cb ? -1 : 1;
    }
    return *p ? 1 : (*q ? -1 : 0);
}

int lstrlenA(LPCSTR s)
{
    return s ? (int)strlen(s) : 0;
}

/* Which window has the keyboard. A control drawing itself needs this: a
 * selection is one colour with the focus and another without it. */
HWND GetFocus(void)
{
    return g_focus;
}

/* A window's style after the fact. Changing it tells the window, which is how
 * a list view comes to lay its folder out a different way. */
/* A window's procedure, and everything else GWL_ names, as a pointer — which
 * is what a procedure needs on a build where a LONG is half a pointer. */
LONG_PTR GetWindowLongPtrA(HWND wnd, int index)
{
    if (!wnd)
        return 0;
    if (index == GWL_WNDPROC)
        return (LONG_PTR)wnd->proc;
    if (index == GWL_USERDATA) /* whole, not squeezed through a LONG */
        return wnd->userdata;
    if (index == DWLP_MSGRESULT && wnd->is_dialog)
        return (LONG_PTR)wnd->dlg_msgresult;
    if (index == DWLP_USER && wnd->is_dialog)
        return wnd->dlg_user;
    return (LONG_PTR)GetWindowLongA(wnd, index);
}

LONG_PTR SetWindowLongPtrA(HWND wnd, int index, LONG_PTR value)
{
    if (!wnd)
        return 0;
    if (index == GWL_WNDPROC) {
        WNDPROC was = wnd->proc;
        wnd->proc = (WNDPROC)value;
        /* A procedure handed back by GetWindowLongPtr and put in place again
         * keeps the form it has: Windows hands back a thunk that remembers
         * it, this hands back the procedure and looks it up (wide.c). */
        ween_wnd_set_unicode(wnd, ween_proc_is_unicode((WNDPROC)value));
        return (LONG_PTR)was;
    }
    if (index == GWL_USERDATA) {
        LONG_PTR was = wnd->userdata;
        wnd->userdata = value;
        return was;
    }
    if (index == DWLP_USER && wnd->is_dialog) {
        LONG_PTR was = wnd->dlg_user;
        wnd->dlg_user = value;
        return was;
    }
    if (index == DWLP_MSGRESULT && wnd->is_dialog) {
        LONG_PTR was = (LONG_PTR)wnd->dlg_msgresult;
        wnd->dlg_msgresult = (LRESULT)value;
        wnd->dlg_msgresult_set = 1;
        return was;
    }
    return (LONG_PTR)SetWindowLongA(wnd, index, (LONG)value);
}

/* Hand a message to a procedure that was subclassed away. */
LRESULT CallWindowProcA(WNDPROC proc, HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (!proc)
        return DefWindowProcA(wnd, msg, wp, lp);
    if (ween_proc_is_unicode(proc))
        return ween_call_w_from_a(proc, wnd, msg, wp, lp);
    return proc(wnd, msg, wp, lp);
}

LONG GetWindowLongA(HWND wnd, int index)
{
    if (!wnd)
        return 0;
    switch (index) {
    case GWL_STYLE:
        return (LONG)wnd->style;
    case GWL_EXSTYLE:
        return (LONG)wnd->ex_style;
    case GWL_ID:
        return (LONG)wnd->id;
    case GWL_USERDATA:
        return (LONG)wnd->userdata;
    default:
        return 0;
    }
}

LONG SetWindowLongA(HWND wnd, int index, LONG value)
{
    LONG was;
    if (!wnd)
        return 0;
    was = GetWindowLongA(wnd, index);
    switch (index) {
    case GWL_STYLE:
        if (!wnd->frame_stale) {
            RECT cr;
            GetClientRect(wnd, &cr);
            wnd->told_w = cr.right;
            wnd->told_h = cr.bottom;
            wnd->frame_stale = 1;
        }
        wnd->style = (DWORD)value;
        wnd->visible = (wnd->style & WS_VISIBLE) != 0;
        SendMessageA(wnd, WM_STYLECHANGED, (WPARAM)GWL_STYLE, 0);
        InvalidateRect(wnd, NULL, TRUE);
        break;
    case GWL_EXSTYLE:
        wnd->ex_style = (DWORD)value;
        InvalidateRect(wnd, NULL, TRUE);
        break;
    case GWL_ID:
        wnd->id = (UINT)value;
        break;
    case GWL_USERDATA:
        wnd->userdata = (LONG_PTR)value;
        break;
    default:
        break;
    }
    return was;
}

/* Make a window the active one, and repaint the captions that say so: the
 * one losing it goes grey and the one taking it goes blue, and neither
 * happens unless both are told to draw themselves again. */
void ween_set_active(struct ween_wnd *w)
{
    struct ween_wnd *was = g_active;
    if (was == w)
        return;
    g_active = w;
    if (was)
        ween_damage_all(was);
    if (w)
        ween_damage_all(w);
}

/* The window the keyboard belongs to at the top level: what a menu, a dialog
 * or a box put up beside something is measured against. */
HWND GetActiveWindow(void)
{
    return g_active;
}

HWND SetFocus(HWND wnd)
{
    HWND prev = g_focus;
    if (prev == wnd)
        return prev;
    /* A window that was made not to be activated does not take the keyboard
     * either: that is the whole of what the style is for. Menus and the boxes
     * that drop under a field are put up this way, so that a press in one is
     * a press on the thing it belongs to and the caret stays where it was. */
    if (wnd && (ween_top_level(wnd)->ex_style & WS_EX_NOACTIVATE))
        return prev;
    if (prev)
        SendMessageA(prev, WM_KILLFOCUS, (WPARAM)wnd, 0);
    g_focus = wnd;
    if (wnd)
        SendMessageA(wnd, WM_SETFOCUS, (WPARAM)prev, 0);
    /* Both ends of the move repaint: the focus rectangle has to appear on one
     * and go from the other, and a control should not have to ask for that. */
    if (prev)
        InvalidateRect(prev, NULL, FALSE);
    if (wnd)
        InvalidateRect(wnd, NULL, FALSE);
    return prev;
}

static RECT rect_union(const RECT *a, const RECT *b)
{
    RECT u = *a;
    if (b->left < u.left)
        u.left = b->left;
    if (b->top < u.top)
        u.top = b->top;
    if (b->right > u.right)
        u.right = b->right;
    if (b->bottom > u.bottom)
        u.bottom = b->bottom;
    return u;
}

static long rect_area(const RECT *r)
{
    return (long)(r->right - r->left) * (long)(r->bottom - r->top);
}

static void damage_drop(struct ween_wnd *top, int i)
{
    top->damage[i] = top->damage[--top->ndamage];
}

/* One rectangle into a top-level's list. One already inside another adds
 * nothing; two that overlap become their bounding box, so that no pixel is
 * painted twice in one pass. When the list is full, the two -- the new one
 * included -- whose bounding box adds the least area are merged: closest
 * in the sense that matters, the pixels painted that nobody asked for. */
static void damage_add(struct ween_wnd *top, RECT r)
{
    int i;
    for (i = 0; i < top->ndamage; i++) {
        const RECT *d = &top->damage[i];
        if (r.left >= d->left && r.top >= d->top && r.right <= d->right &&
            r.bottom <= d->bottom)
            return;
    }
    for (i = 0; i < top->ndamage;) {
        const RECT *d = &top->damage[i];
        if (r.left < d->right && d->left < r.right && r.top < d->bottom &&
            d->top < r.bottom) {
            r = rect_union(&r, d);
            damage_drop(top, i);
            i = 0; /* grown: what it missed before it may touch now */
            continue;
        }
        i++;
    }
    if (top->ndamage == WEEN_DAMAGE_MAX) {
        /* index WEEN_DAMAGE_MAX stands for the new one */
        int bi = 0, bj = 1;
        long best = -1;
        for (i = 0; i <= WEEN_DAMAGE_MAX; i++)
            for (int j = i + 1; j <= WEEN_DAMAGE_MAX; j++) {
                const RECT *a = &top->damage[i];
                const RECT *b = j < WEEN_DAMAGE_MAX ? &top->damage[j] : &r;
                RECT u = rect_union(a, b);
                long cost = rect_area(&u) - rect_area(a) - rect_area(b);
                if (best < 0 || cost < best) {
                    best = cost;
                    bi = i;
                    bj = j;
                }
            }
        if (bj == WEEN_DAMAGE_MAX) {
            RECT u = rect_union(&top->damage[bi], &r);
            damage_drop(top, bi);
            damage_add(top, u);
        } else {
            RECT u = rect_union(&top->damage[bi], &top->damage[bj]);
            damage_drop(top, bj); /* the higher first: the swap moves the last */
            damage_drop(top, bi);
            damage_add(top, u);
            damage_add(top, r);
        }
        return;
    }
    top->damage[top->ndamage++] = r;
}

/* Add a rectangle of the surface to what has to be painted again. */
void ween_damage_rect(struct ween_wnd *w, int x, int y, int cx, int cy)
{
    RECT r;
    if (!w || cx <= 0 || cy <= 0)
        return;
    r.left = x;
    r.top = y;
    r.right = x + cx;
    r.bottom = y + cy;
    damage_add(ween_top_level(w), r);
}

/* The whole of a top-level, which is what most things that ask for a repaint
 * mean: a window moved, a title changed, a menu opened. */
void ween_damage_all(struct ween_wnd *w)
{
    struct ween_wnd *top = ween_top_level(w);
    if (top)
        ween_damage_rect(top, 0, 0, top->surface.w, top->surface.h);
}

BOOL InvalidateRect(HWND wnd, const RECT *rect, BOOL erase)
{
    (void)erase;
    if (!wnd)
        return FALSE;
    if (!rect) {
        /* the whole window, frame and all: a child asking for itself still
         * means its own client area */
        if (wnd->parent) {
            RECT cr;
            int ox, oy;
            ween_client_origin(wnd, &ox, &oy);
            GetClientRect(wnd, &cr);
            ween_window_pos(wnd, &ox, &oy);
            ween_damage_rect(wnd, ox, oy, wnd->w, wnd->h);
            (void)cr;
        } else {
            ween_damage_all(wnd);
        }
        return TRUE;
    }
    {
        /* a rectangle in the window's own client coordinates */
        int ox, oy;
        ween_client_origin(wnd, &ox, &oy);
        ween_damage_rect(wnd, ox + rect->left, oy + rect->top,
                         rect->right - rect->left, rect->bottom - rect->top);
    }
    return TRUE;
}

/* ---- painting ----------------------------------------------------------- */

static struct ween_dc g_dc; /* single-threaded: one DC serves every paint */
/* Whether a paint pass is running, and the rectangle of the list it is
 * painting: the list itself has been emptied by then, so that whatever a
 * window asks for while it paints waits for the next pass. */
static int ween_painting;
static RECT ween_paint_rect;

/* Set `dc` up to draw into `wnd`, and say in `ps` what needs painting. */
static HDC open_dc(struct ween_dc *dc, HWND wnd, PAINTSTRUCT *ps)
{
    struct ween_wnd *top = ween_top_level(wnd);
    int ox, oy;
    ween_client_origin(wnd, &ox, &oy);

    memset(dc, 0, sizeof(*dc));
    dc->s = &top->surface;
    dc->org_x = ox;
    dc->org_y = oy;
    RECT cr;
    GetClientRect(wnd, &cr);
    dc->clip_w = cr.right;
    dc->clip_h = cr.bottom;
    dc->text_color = GetSysColor(COLOR_BTNTEXT);
    dc->bk_color = RGB(255, 255, 255); /* a fresh DC's, as in win32 */
    dc->bk_mode = TRANSPARENT;
    ween_dc_set_font(dc, wnd->font);

    memset(ps, 0, sizeof(*ps));
    ps->hdc = dc;
    /* What actually needs painting, in the window's own coordinates: an
     * application that looks at this paints a stroke's worth instead of a
     * window's worth. Never larger than the client area, and the whole of it
     * when nothing narrower was asked for. */
    ps->rcPaint = cr;
    if (top->ndamage || ween_painting) {
        RECT d = ween_paint_rect;
        if (!ween_painting) { /* outside a pass: all that is waiting */
            d = top->damage[0];
            for (int i = 1; i < top->ndamage; i++)
                d = rect_union(&d, &top->damage[i]);
        }
        int l = d.left - ox, t = d.top - oy;
        int r = d.right - ox, b = d.bottom - oy;
        if (l > ps->rcPaint.left)
            ps->rcPaint.left = l;
        if (t > ps->rcPaint.top)
            ps->rcPaint.top = t;
        if (r < ps->rcPaint.right)
            ps->rcPaint.right = r;
        if (b < ps->rcPaint.bottom)
            ps->rcPaint.bottom = b;
        if (ps->rcPaint.right < ps->rcPaint.left)
            ps->rcPaint.right = ps->rcPaint.left;
        if (ps->rcPaint.bottom < ps->rcPaint.top)
            ps->rcPaint.bottom = ps->rcPaint.top;
    }
    return dc;
}

HDC BeginPaint(HWND wnd, PAINTSTRUCT *ps)
{
    if (!wnd || !ps)
        return NULL;
    return open_dc(&g_dc, wnd, ps);
}

/* A device context for a window outside a paint. What it is for is measuring:
 * an application that lays something out has to ask how wide its text is
 * before it can draw any of it. Drawing through it works too — it is the same
 * context BeginPaint hands out, on the same surface — but a window that draws
 * outside WM_PAINT is drawing over whatever the next paint will put there. */
HDC GetDC(HWND wnd)
{
    /* **Not the context a paint is drawing through.** A window that
     * measures its text while it paints -- a box that centres what it shows
     * does -- asks for one of these in the middle of its WM_PAINT, and when
     * both were the same context the measuring moved the paint's origin to
     * the window measured with and everything drawn after it went there.
     * A few are kept in turn, so that one held across another's use stays
     * as it was set up. */
    static struct ween_dc ring[8];
    static int next;
    PAINTSTRUCT ps;
    if (!wnd)
        wnd = g_tops;
    if (!wnd)
        return NULL;
    struct ween_dc *dc = &ring[next];
    next = (next + 1) % (int)(sizeof(ring) / sizeof(ring[0]));
    return open_dc(dc, wnd, &ps);
}

/* A device context for the whole window: the origin at the corner of its
 * frame rather than of its client area, and room for all of it. A window
 * that draws its own frame, in WM_NCPAINT, draws through this. */
HDC GetWindowDC(HWND wnd)
{
    static struct ween_dc ring[4];
    static int next;
    PAINTSTRUCT ps;
    int cx, cy;
    if (!wnd)
        wnd = g_tops;
    if (!wnd)
        return NULL;
    struct ween_dc *dc = &ring[next];
    next = (next + 1) % (int)(sizeof(ring) / sizeof(ring[0]));
    open_dc(dc, wnd, &ps);
    own_client_origin(wnd, &cx, &cy);
    dc->org_x -= cx;
    dc->org_y -= cy;
    dc->clip_w = wnd->w;
    dc->clip_h = wnd->h;
    return dc;
}

int ReleaseDC(HWND wnd, HDC dc)
{
    (void)wnd;
    (void)dc; /* the contexts are static: there is nothing to give back */
    return 1;
}

BOOL EndPaint(HWND wnd, const PAINTSTRUCT *ps)
{
    (void)wnd;
    (void)ps;
    return TRUE; /* the surface is presented after the full paint pass */
}

/* Paint one window (background + WM_PAINT) and recurse into its children.
 *
 * Each window paints through a clip rectangle: its non-client edge within the
 * parent's clip, then its client area within that. Children of a shared
 * surface would otherwise scribble over each other — a long tree-view label
 * would run out past its own border. */
static void paint_one(struct ween_wnd *w);

/* The rectangle of a window on its top-level's surface, frame included. */
static RECT surface_rect(struct ween_wnd *w)
{
    int wx, wy;
    ween_window_pos(w, &wx, &wy);
    RECT r = { wx, wy, wx + w->w, wy + w->h };
    return r;
}

/* What is left of `in` once `cut` is taken out of it: up to four pieces,
 * into `out`; their count. */
static int rect_minus(RECT in, RECT cut, RECT *out)
{
    int n = 0;
    if (cut.left >= in.right || cut.right <= in.left || cut.top >= in.bottom ||
        cut.bottom <= in.top) {
        out[0] = in;
        return 1;
    }
    if (cut.top > in.top)
        out[n++] = (RECT){ in.left, in.top, in.right, cut.top };
    if (cut.bottom < in.bottom)
        out[n++] = (RECT){ in.left, cut.bottom, in.right, in.bottom };
    int t = cut.top > in.top ? cut.top : in.top;
    int b = cut.bottom < in.bottom ? cut.bottom : in.bottom;
    if (cut.left > in.left)
        out[n++] = (RECT){ in.left, t, cut.left, b };
    if (cut.right < in.right)
        out[n++] = (RECT){ cut.right, t, in.right, b };
    return n;
}

/* A window and what is in it. **A window with WS_CLIPSIBLINGS paints only
 * where no sibling above it is**, as in win32: the siblings before it in the
 * list are above it, and it is painted once for each piece the clip leaves
 * once theirs are taken out. Without the style it paints over them, as in
 * win32, where a sibling below is painted after the ones above it (the radio
 * buttons inside a group box). */
#define WEEN_CLIP_PIECES 32
static void paint_tree(struct ween_wnd *w)
{
    struct ween_wnd *top = ween_top_level(w);
    RECT outer, piece[WEEN_CLIP_PIECES];
    int n = 1, cut = 0;

    if (!w->visible || !w->parent || !(w->style & WS_CLIPSIBLINGS)) {
        paint_one(w);
        return;
    }
    ween_surface_get_clip(&top->surface, &outer);
    piece[0] = outer;
    for (struct ween_wnd *s = w->parent->first_child; s && s != w;
         s = s->next_sibling) {
        RECT next[WEEN_CLIP_PIECES], r;
        int m = 0;
        if (!s->visible)
            continue;
        r = surface_rect(s);
        for (int i = 0; i < n && m >= 0; i++) {
            RECT four[4];
            int k = rect_minus(piece[i], r, four);
            if (m + k > WEEN_CLIP_PIECES) {
                m = -1; /* too many pieces: paint it all, as without the style */
                break;
            }
            for (int j = 0; j < k; j++)
                next[m++] = four[j];
            cut |= k != 1 || memcmp(&four[0], &piece[i], sizeof four[0]);
        }
        if (m < 0) {
            cut = 0;
            break;
        }
        memcpy(piece, next, (size_t)m * sizeof next[0]);
        n = m;
    }
    if (!cut) {
        paint_one(w);
        return;
    }
    for (int i = 0; i < n; i++) {
        ween_surface_clip(&top->surface, piece[i].left, piece[i].top,
                          piece[i].right - piece[i].left,
                          piece[i].bottom - piece[i].top);
        paint_one(w);
    }
    ween_surface_clip(&top->surface, outer.left, outer.top,
                      outer.right - outer.left, outer.bottom - outer.top);
}

static void paint_one(struct ween_wnd *w)
{
    struct ween_wnd *top = ween_top_level(w);
    RECT outer;
    int ox, oy, org_x, org_y;
    RECT cr;

    if (!w->visible)
        return;

    ween_surface_get_clip(&top->surface, &outer);
    ween_client_origin(w, &ox, &oy);
    GetClientRect(w, &cr);
    /* Nothing of this window is inside what has to be painted: neither it
     * nor anything under it can have anything to say. */
    if (ox >= outer.right || oy >= outer.bottom || ox + cr.right <= outer.left ||
        oy + cr.bottom <= outer.top) {
        int wx, wy;
        ween_window_pos(w, &wx, &wy);
        if (wx >= outer.right || wy >= outer.bottom ||
            wx + w->w <= outer.left || wy + w->h <= outer.top)
            return;
    }

    org_x = top->surface.org_x;
    org_y = top->surface.org_y;
    /* the brush origin is the window's top-left, as a DC's is */
    if (w->parent)
        ween_window_pos(w, &top->surface.org_x, &top->surface.org_y);
    else
        top->surface.org_x = top->surface.org_y = 0;
    if (w->parent) {
        /* the frame sits outside the client area: clip it to the window rect */
        int wx, wy;
        ween_window_pos(w, &wx, &wy);
        int l = wx > outer.left ? wx : outer.left;
        int t = wy > outer.top ? wy : outer.top;
        int r = wx + w->w < outer.right ? wx + w->w : outer.right;
        int b = wy + w->h < outer.bottom ? wy + w->h : outer.bottom;
        ween_surface_clip(&top->surface, l, t, r - l, b - t);
        /* The frame is the window's own business, as in win32: what it
         * does not draw itself DefWindowProc draws. */
        SendMessageA(w, WM_NCPAINT, 1, 0);
    }

    {   /* the client area, within whatever the parent allows */
        int l = ox > outer.left ? ox : outer.left;
        int t = oy > outer.top ? oy : outer.top;
        int r = ox + cr.right < outer.right ? ox + cr.right : outer.right;
        int b = oy + cr.bottom < outer.bottom ? oy + cr.bottom : outer.bottom;
        ween_surface_clip(&top->surface, l, t, r - l, b - t);
    }
    {
        /* A class background is either a brush or, by an old win32 habit, a
         * system colour index with one added -- `(HBRUSH)(COLOR_WINDOW + 1)`
         * is how nearly every program written since 1993 spells "the window
         * colour", and it is a small number rather than anything that can be
         * read through. */
        HBRUSH back = w->cls ? w->cls->background : NULL;
        if ((UINT_PTR)back &&
            (UINT_PTR)back <= COLOR_GRADIENTINACTIVECAPTION + 1)
            back = GetSysColorBrush((int)(UINT_PTR)back - 1);
        if (back)
            ween_surface_fill(&top->surface, ox, oy, cr.right, cr.bottom,
                              back->color);
    }
    SendMessageA(w, WM_PAINT, 0, 0);
    for (struct ween_wnd *c = w->first_child; c; c = c->next_sibling)
        paint_tree(c);
    ween_surface_clip(&top->surface, outer.left, outer.top,
                      outer.right - outer.left, outer.bottom - outer.top);
    top->surface.org_x = org_x;
    top->surface.org_y = org_y;
}

static void flush_one(struct ween_wnd *top)
{
    RECT list[WEEN_DAMAGE_MAX], box = { 0, 0, 0, 0 };
    int n, painted = 0;
    if (!top || !top->ndamage)
        return;
    n = top->ndamage;
    memcpy(list, top->damage, (size_t)n * sizeof list[0]);
    top->ndamage = 0;
    ween_painting = 1;
    /* Everything below draws through one damaged rectangle at a time, which
     * is what makes a small change cost a small paint: the frame, the
     * children and anything dropped down over them are all clipped to it,
     * and a window that lies between two of them is not painted at all. */
    for (int i = 0; i < n; i++) {
        RECT d = list[i];
        if (d.left < 0)
            d.left = 0;
        if (d.top < 0)
            d.top = 0;
        if (d.right > top->surface.w)
            d.right = top->surface.w;
        if (d.bottom > top->surface.h)
            d.bottom = top->surface.h;
        if (d.right <= d.left || d.bottom <= d.top)
            continue;
        ween_paint_rect = d;
        ween_surface_clip(&top->surface, d.left, d.top, d.right - d.left,
                          d.bottom - d.top);
        SendMessageA(top, WM_NCPAINT, 0, 0);
        paint_tree(top);
        box = painted ? rect_union(&box, &d) : d;
        painted = 1;
    }
    ween_painting = 0;
    if (!painted)
        return;
    /* Put on the screen once, all of it: the pixels between the rectangles
     * are the ones already there, so showing them again changes nothing, and
     * a headless run writes one picture a pass as it always has. */
    ween_surface_clip(&top->surface, box.left, box.top, box.right - box.left,
                      box.bottom - box.top);
    if (ween_active_backend)
        ween_active_backend->present(top->backend_win, &top->surface, &box);
}

void ween_flush_paint(void)
{
    /* Each top-level owns a surface and a backend window, so they are painted
     * and presented one at a time; nothing is shared but the paint code. */
    for (struct ween_wnd *t = g_tops; t;) {
        struct ween_wnd *next = t->next_top; /* a proc may destroy its window */
        flush_one(t);
        t = next;
    }
}

BOOL UpdateWindow(HWND wnd)
{
    if (!wnd)
        return FALSE;
    ween_flush_paint();
    return TRUE;
}

/* ---- timers ---------------------------------------------------------------
 *
 * A due timer posts WM_TIMER; the message loop asks how long it may wait
 * before the next one is due and hands that to the backend as its timeout.
 * Time is milliseconds from a monotonic clock, except under the headless
 * backend, where it only moves when a test says so (WEEN_EV_TIME) — that keeps
 * scripted runs deterministic, and keeps a repeating timer from making a
 * screenshot run that never ends. */

typedef struct ween_timer {
    HWND wnd;
    UINT_PTR id;
    UINT elapse;
    unsigned long due;
    TIMERPROC fn;
    struct ween_timer *next;
} ween_timer;

static ween_timer *g_timers;
static unsigned long g_virtual_ms; /* headless only */


static int clock_is_virtual(void)
{
    return ween_active_backend == ween_backend_headless();
}

static unsigned long now_ms(void);

/* The clock the whole library counts by: the real one, or the headless
 * backend's virtual one so that a scripted run is reproducible. Exported
 * because a control that has to tell a third click from a first needs it --
 * win32 has no triple-click message and the control counts for itself. */
unsigned long ween_now_ms(void)
{
    return now_ms();
}

static unsigned long now_ms(void)
{
    if (clock_is_virtual())
        return g_virtual_ms;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long)ts.tv_sec * 1000 + (unsigned long)(ts.tv_nsec / 1000000);
}

/* How close together two presses have to be to be a double click. win32 lets
 * the mouse control panel set it; ween32 keeps the number Windows ships with,
 * and a control that has to tell a pair from two clicks asks here rather than
 * inventing its own delay. */
UINT GetDoubleClickTime(void)
{
    return WEEN_DOUBLE_CLICK_MS;
}

DWORD GetTickCount(void)
{
    return (DWORD)now_ms();
}

UINT_PTR SetTimer(HWND wnd, UINT_PTR id, UINT elapse_ms, TIMERPROC fn)
{
    if (!wnd) { /* no window: the id is ours to choose */
        static UINT_PTR next_free = 1;
        id = next_free++;
    }
    ween_timer *t = NULL;
    for (ween_timer *p = g_timers; p; p = p->next) {
        if (p->wnd == wnd && p->id == id) {
            t = p; /* an id already running is reset, not duplicated */
            break;
        }
    }
    if (!t) {
        t = calloc(1, sizeof(*t));
        if (!t)
            return 0;
        t->next = g_timers;
        g_timers = t;
    }
    t->wnd = wnd;
    t->id = id;
    t->elapse = elapse_ms;
    t->fn = fn;
    t->due = now_ms() + elapse_ms;
    return id ? id : 1;
}

BOOL KillTimer(HWND wnd, UINT_PTR id)
{
    for (ween_timer **link = &g_timers; *link; link = &(*link)->next) {
        if ((*link)->wnd == wnd && (*link)->id == id) {
            ween_timer *dead = *link;
            *link = dead->next;
            free(dead);
            return TRUE;
        }
    }
    return FALSE;
}

void ween_kill_timers_of(HWND wnd)
{
    for (ween_timer **link = &g_timers; *link;) {
        if ((*link)->wnd == wnd) {
            ween_timer *dead = *link;
            *link = dead->next;
            free(dead);
        } else {
            link = &(*link)->next;
        }
    }
}

/* How long the loop may sleep: 0 if a timer is already due, -1 if none. */
static int timer_timeout(void)
{
    if (!g_timers)
        return -1;
    unsigned long now = now_ms(), soonest = 0;
    int have = 0;
    for (ween_timer *t = g_timers; t; t = t->next) {
        if (t->due <= now)
            return 0;
        if (!have || t->due < soonest) {
            soonest = t->due;
            have = 1;
        }
    }
    return (int)(soonest - now);
}

static void post_msg(HWND wnd, UINT msg, WPARAM wp, LPARAM lp);

static void fire_due_timers(void)
{
    unsigned long now = now_ms();
    for (ween_timer *t = g_timers; t; t = t->next) {
        if (t->due > now)
            continue;
        /* Step by the period rather than from now, so a timer keeps its
         * cadence instead of drifting by however late the loop was; if it has
         * fallen a whole period behind, give up the lost ticks and resync. */
        t->due += t->elapse;
        if (t->due <= now)
            t->due = now + t->elapse;
        post_msg(t->wnd, WM_TIMER, (WPARAM)t->id, (LPARAM)t->fn);
    }
}

/* ---- the clipboard -------------------------------------------------------
 *
 * USER32's shape: open it, empty it, put something in, close it. The data
 * belongs to the clipboard once handed over, and what comes back out stays
 * valid until the next thing replaces it.
 *
 * This is the process's own clipboard. Nothing is shared with other X clients
 * yet — that needs selection ownership and the round trip that goes with it —
 * so cut and paste work within an application and not yet between them. */

static HGLOBAL g_clipboard_text;    /* CF_TEXT, a GlobalAlloc block owned here */
static HGLOBAL g_clipboard_unicode; /* CF_UNICODETEXT, likewise */
static HBITMAP g_clipboard_bitmap;  /* CF_BITMAP, likewise */
static HWND g_clipboard_owner;
static int g_clipboard_open;

BOOL OpenClipboard(HWND owner)
{
    if (g_clipboard_open)
        return FALSE;
    g_clipboard_open = 1;
    g_clipboard_owner = owner;
    return TRUE;
}

BOOL CloseClipboard(void)
{
    if (!g_clipboard_open)
        return FALSE;
    g_clipboard_open = 0;
    return TRUE;
}

static void clipboard_drop_text(void)
{
    GlobalFree(g_clipboard_text);
    GlobalFree(g_clipboard_unicode);
    g_clipboard_text = NULL;
    g_clipboard_unicode = NULL;
}

BOOL EmptyClipboard(void)
{
    if (!g_clipboard_open)
        return FALSE;
    clipboard_drop_text();
    if (g_clipboard_bitmap) {
        DeleteObject(g_clipboard_bitmap);
        g_clipboard_bitmap = NULL;
    }
    return TRUE;
}

HANDLE SetClipboardData(UINT format, HANDLE data)
{
    if (!g_clipboard_open)
        return NULL;
    if (format == CF_TEXT || format == CF_UNICODETEXT) {
        /* A text replaces the text in either format: the other is made from
         * it when asked for. The clipboard owns the block from here. */
        clipboard_drop_text();
        if (format == CF_TEXT)
            g_clipboard_text = data;
        else
            g_clipboard_unicode = data;
        return data;
    }
    if (format == CF_BITMAP) {
        /* A picture, which is what a drawing program cuts and pastes. The
         * clipboard owns the bitmap from here, as it does the text. */
        if (g_clipboard_bitmap)
            DeleteObject(g_clipboard_bitmap);
        g_clipboard_bitmap = (HBITMAP)data;
        return data;
    }
    return NULL;
}

/* The text in the format not given, made as Windows makes it: CF_TEXT is in
 * the ANSI code page (1252 here), what it cannot hold becoming '?'. */
static HGLOBAL clipboard_convert(UINT format)
{
    if (format == CF_UNICODETEXT && g_clipboard_text) {
        const char *in = g_clipboard_text;
        int n = MultiByteToWideChar(CP_ACP, 0, in, -1, NULL, 0);
        WCHAR *out = GlobalAlloc(GMEM_FIXED, (size_t)n * sizeof(WCHAR));
        if (out)
            MultiByteToWideChar(CP_ACP, 0, in, -1, out, n);
        return out;
    }
    if (format == CF_TEXT && g_clipboard_unicode) {
        const WCHAR *in = g_clipboard_unicode;
        int n = WideCharToMultiByte(CP_ACP, 0, in, -1, NULL, 0, NULL, NULL);
        char *out = GlobalAlloc(GMEM_FIXED, (size_t)n);
        if (out)
            WideCharToMultiByte(CP_ACP, 0, in, -1, out, n, NULL, NULL);
        return out;
    }
    return NULL;
}

HANDLE GetClipboardData(UINT format)
{
    if (!g_clipboard_open)
        return NULL;
    if (format == CF_TEXT) {
        if (!g_clipboard_text)
            g_clipboard_text = clipboard_convert(CF_TEXT);
        return g_clipboard_text;
    }
    if (format == CF_UNICODETEXT) {
        if (!g_clipboard_unicode)
            g_clipboard_unicode = clipboard_convert(CF_UNICODETEXT);
        return g_clipboard_unicode;
    }
    if (format == CF_BITMAP)
        return g_clipboard_bitmap;
    return NULL;
}

BOOL IsClipboardFormatAvailable(UINT format)
{
    if (format == CF_TEXT || format == CF_UNICODETEXT)
        return g_clipboard_text != NULL || g_clipboard_unicode != NULL;
    if (format == CF_BITMAP)
        return g_clipboard_bitmap != NULL;
    return FALSE;
}

BOOL ween_clipboard_put_text(HWND owner, char *text)
{
    size_t n = strlen(text) + 1;
    HGLOBAL block = GlobalAlloc(GMEM_FIXED, n);
    BOOL ok = FALSE;
    if (block && OpenClipboard(owner)) {
        memcpy(block, text, n);
        EmptyClipboard();
        SetClipboardData(CF_TEXT, block);
        CloseClipboard();
        ok = TRUE;
    } else {
        GlobalFree(block);
    }
    free(text);
    return ok;
}

/* ---- messages ------------------------------------------------------------ */

/* Doubles the ring, unrolling it so the entries come out in order. */
static int queue_grow(void)
{
    int cap = g_qcap ? g_qcap * 2 : 64;
    MSG *grown = malloc((size_t)cap * sizeof *grown);
    unsigned char *gmods = malloc((size_t)cap);
    if (!grown || !gmods) {
        free(grown);
        free(gmods);
        return 0;
    }
    int n = 0;
    for (int i = g_qhead; i != g_qtail; i = (i + 1) % g_qcap) {
        gmods[n] = g_qmods ? g_qmods[i] : 0;
        grown[n++] = g_queue[i];
    }
    free(g_queue);
    free(g_qmods);
    g_qmods = gmods;
    g_queue = grown;
    g_qcap = cap;
    g_qhead = 0;
    g_qtail = n;
    return 1;
}

static void post_msg(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (!g_qcap && !queue_grow())
        return;
    int next = (g_qtail + 1) % g_qcap;
    if (next == g_qhead) { /* full */
        if (!queue_grow())
            return; /* out of memory: drop, as USER32 drops to a full queue */
        next = (g_qtail + 1) % g_qcap;
    }
    g_queue[g_qtail].hwnd = wnd;
    g_queue[g_qtail].message = msg;
    g_queue[g_qtail].wParam = wp;
    g_queue[g_qtail].lParam = lp;
    g_qmods[g_qtail] = (unsigned char)((g_shift_down ? 1 : 0) |
                                       (g_ctrl_down ? 2 : 0) |
                                       (g_alt_down ? 4 : 0) | g_locks_in);
    g_qtail = next;
}

void ween_post_message(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    post_msg(wnd, msg, wp, lp);
}

/* The queue holds characters in UTF-16 (wide.c). */
BOOL PostMessageA(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (!wnd)
        return FALSE;
    if (ween_msg_has_char(msg))
        wp = ween_wide_char((unsigned)wp & 0xff);
    post_msg(wnd, msg, wp, lp);
    return TRUE;
}

void PostQuitMessage(int code)
{
    g_quit = 1;
    g_quit_code = code;
    g_quit_scripted = 0; /* the program asked; injection must not undo it */
}
/* **A drained queue is not a finished application.**
 *
 * `WEEN_EV_END` arrives whenever the injected queue is empty, and it set
 * `g_quit` for good. That is right for a front-loaded script -- every
 * instrument we had injects the whole thing and then pumps once -- and wrong
 * for anything that drives the program a gesture at a time, which is what a
 * monkey does. Measured: three identical drags in one program gave
 * `0..12`, then `0..0`, `0..0`. **The first drag drained the queue and every
 * later one was delivered to a program that had already decided it was over**,
 * so a monkey could exercise the handlers and say nothing about the route
 * that reaches them.
 *
 * Injection undoes it. **Only the scripted one**: `PostQuitMessage` and the
 * last window closing both set `g_quit` too, and undoing either of those
 * would mean an injected event could cancel a real quit and keep a closed
 * program alive. That is why this remembers which of the three it was rather
 * than simply clearing the flag. */
void ween_unquit_scripted(void)
{
    if (!g_quit_scripted)
        return;
    g_quit = 0;
    g_quit_scripted = 0;
}


LRESULT SendMessageA(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (!wnd || !wnd->proc)
        return 0;
    if (wnd->unicode)
        return ween_call_w_from_a(wnd->proc, wnd, msg, wp, lp);
    return wnd->proc(wnd, msg, wp, lp);
}

LRESULT DispatchMessageA(const MSG *msg)
{
    if (!msg || !msg->hwnd)
        return 0;
    if (msg->message == WM_TIMER && msg->lParam) {
        /* win32 calls the TIMERPROC from here, not the window procedure */
        ((TIMERPROC)msg->lParam)(msg->hwnd, WM_TIMER, (UINT_PTR)msg->wParam,
                                 (DWORD)now_ms());
        return 0;
    }
    return SendMessageA(msg->hwnd, msg->message, msg->wParam, msg->lParam);
}

/* Turn a key press into the character message that follows it, as win32's
 * TranslateMessage does — the EDIT control lives on these. */
BOOL TranslateMessage(const MSG *msg)
{
    unsigned ch;
    if (!msg || msg->message != WM_KEYDOWN)
        return FALSE;
    /* Bits 16 to 28, where the backend puts the character (route_event):
     * bit 29 above them is Alt, and reading it as part of the character
     * made Alt and a key that types nothing type U+2000. */
    ch = (unsigned)((msg->lParam >> 16) & 0x1fff);
    if (!ch)
        switch (msg->wParam) { /* keys a layout always turns into characters */
        case VK_BACK:
            ch = '\b';
            break;
        case VK_TAB:
            ch = '\t';
            break;
        case VK_RETURN:
            ch = '\r';
            break;
        case VK_ESCAPE:
            ch = 27;
            break;
        default:
            return FALSE;
        }
    /* A key typed with Alt gives WM_SYSCHAR, as on Windows, where it comes
     * from WM_SYSKEYDOWN: it is the menu's or the dialog's letter, and a
     * window that types what WM_CHAR brings must not type it. */
    post_msg(msg->hwnd, (msg->lParam & (1L << 29)) ? WM_SYSCHAR : WM_CHAR,
             (WPARAM)ch, msg->lParam);
    return TRUE;
}

/* Route a mouse event to the child under the point (or the capture), sending
 * `msg` with client-relative coordinates. */
/* Whether `c` lets the mouse through at (x, y) of its top-level window: it
 * answers HTTRANSPARENT to WM_NCHITTEST, which carries the point on the
 * screen, as in win32. */
static LRESULT nc_hit(struct ween_wnd *c, int x, int y);

static int lets_through(struct ween_wnd *c, int x, int y)
{
    return nc_hit(c, x, y) == HTTRANSPARENT;
}

/* Asks `c` what part of it is at (x, y) of its top-level window.
 * WM_NCHITTEST carries the point on the screen, as in win32, whoever
 * asks: a window that answers for itself turns it into its own
 * coordinates with ScreenToClient. */
static LRESULT nc_hit(struct ween_wnd *c, int x, int y)
{
    int ox = 0, oy = 0;
    ween_window_origin(ween_top_level(c), &ox, &oy);
    return SendMessageA(c, WM_NCHITTEST, 0,
                        MAKELPARAM((WORD)(ox + x), (WORD)(oy + y)));
}

/* The window under a point inside `parent`, however deep, or NULL. The first
 * child is the top of the z-order, as in win32 (a new child goes to the
 * bottom), so the children are tried from the first. In each, what it holds
 * is tried before it: a control may hold controls of its own, and it is the
 * innermost that the mouse belongs to. A window that lets the mouse through
 * is passed over, after its own children: a group box, made before its radio
 * buttons and so above them, lets their clicks through, while a control
 * nested inside it still gets its own. win32 does the same: it lists the
 * windows under the point deepest first and asks each in turn. */
static struct ween_wnd *window_at(struct ween_wnd *parent, int x, int y)
{
    int cx0, cy0;
    ween_client_origin(parent, &cx0, &cy0);
    for (struct ween_wnd *c = parent->first_child; c; c = c->next_sibling) {
        struct ween_wnd *in;
        if (!c->visible || x - cx0 < c->x || x - cx0 >= c->x + c->w ||
            y - cy0 < c->y || y - cy0 >= c->y + c->h)
            continue;
        in = window_at(c, x, y);
        if (in)
            return in;
        if (!lets_through(c, x, y))
            return c;
    }
    return NULL;
}

static struct ween_wnd *child_at(struct ween_wnd *parent, int x, int y)
{
    struct ween_wnd *hit = window_at(parent, x, y);
    return hit ? hit : parent;
}

/* **WindowFromPoint**: the window under a point of the screen, the
 * frontmost top-level window first (`g_tops` is the z-order, head first),
 * then the innermost child as a click there would find it. A hidden window
 * is never the answer; a disabled child gives way to its parent, as in
 * win32. A program dragging something between windows asks it where the
 * pointer is (Office's toolbar buttons, dragged from one bar to another). */
HWND WindowFromPoint(POINT p)
{
    for (struct ween_wnd *t = g_tops; t; t = t->next_top) {
        struct ween_wnd *hit;
        if (!t->visible || p.x < t->x || p.x >= t->x + t->w || p.y < t->y ||
            p.y >= t->y + t->h)
            continue;
        hit = child_at(t, p.x - t->x, p.y - t->y);
        while (hit != t && (hit->style & WS_DISABLED) && hit->parent)
            hit = hit->parent;
        return hit;
    }
    return NULL;
}

/* Hover tracking. A window that asked for it with TrackMouseEvent hears
 * WM_MOUSELEAVE once, when the pointer next goes somewhere else — the
 * one-shot win32 gives, so a control re-arms it each time it is entered. */

BOOL TrackMouseEvent(TRACKMOUSEEVENT *track)
{
    if (!track || !track->hwndTrack)
        return FALSE;
    if (track->dwFlags & TME_CANCEL)
        track->hwndTrack->track_leave = 0;
    else if (track->dwFlags & TME_LEAVE)
        track->hwndTrack->track_leave = 1;
    return TRUE;
}

static void hover_moved_to(struct ween_wnd *now)
{
    if (g_hot == now)
        return;
    if (g_hot && !g_hot->destroyed && g_hot->track_leave) {
        g_hot->track_leave = 0; /* one shot, as win32 does */
        post_msg(g_hot, WM_MOUSELEAVE, 0, 0);
    }
    g_hot = now;
}

/* ---- cursors --------------------------------------------------------------
 *
 * A shape, not a bitmap: the window system has these already, and the classic
 * shell used its own. A handle is the shape number plus one, so it is never
 * NULL and there is nothing to free.
 *
 * The shape follows the pointer. A window's class says what it should be; a
 * control that wants something different over part of itself answers
 * WM_SETCURSOR, which is asked first — that is how a splitter shows a resize
 * arrow over the bar and an ordinary one either side of it.
 */

static int g_cursor_override = -1; /* what SetCursor asked for, this move */

/* A cursor of the program's own, out of its resource script, or one of the
 * stock shapes. As on Windows, an instance asks the program's resources and
 * NULL asks the system's. Where Windows would then answer NULL -- an
 * instance whose script has no such cursor, a number the system does not
 * have -- this gives the stock shape or the arrow, as it always has here. */
HCURSOR LoadCursorA(HINSTANCE inst, LPCSTR name)
{
    int shape;
    HCURSOR own = inst ? ween_cursor_resource(name) : NULL;
    if (own)
        return own;
    switch ((int)(INT_PTR)name) {
    case 32513: shape = WEEN_CURSOR_IBEAM; break;
    case 32514: shape = WEEN_CURSOR_WAIT; break;
    case 32515: shape = WEEN_CURSOR_CROSS; break;
    case 32642: shape = WEEN_CURSOR_SIZENWSE; break;
    case 32643: shape = WEEN_CURSOR_SIZENESW; break;
    case 32644: shape = WEEN_CURSOR_SIZEWE; break;
    case 32645: shape = WEEN_CURSOR_SIZENS; break;
    case 32646: shape = WEEN_CURSOR_SIZEALL; break;
    case 32649: shape = WEEN_CURSOR_HAND; break;
    default: shape = WEEN_CURSOR_ARROW; break;
    }
    return (HCURSOR)(INT_PTR)(shape + 1);
}

/* A handle is either a small number -- a stock shape, plus one, so that zero
 * stays "none" -- or a pointer to one the application made. Nothing is
 * allocated in the first WEEN_CURSOR_COUNT bytes of an address space, so the
 * two cannot be confused. */
const ween_cursor *ween_cursor_of(void *handle)
{
    const ween_cursor *c = handle;
    if (!handle || (INT_PTR)handle <= WEEN_CURSOR_COUNT)
        return NULL;
    return c->magic == WEEN_CURSOR_MAGIC ? c : NULL;
}

HCURSOR CreateCursor(HINSTANCE inst, int xhot, int yhot, int width,
                     int height, const void *and_plane, const void *xor_plane)
{
    const unsigned char *ap = and_plane, *xp = xor_plane;
    ween_cursor *c;
    (void)inst;
    if (width <= 0 || height <= 0 || !ap || !xp)
        return NULL;
    c = calloc(1, sizeof(*c));
    if (!c)
        return NULL;
    c->argb = calloc((size_t)width * (size_t)height, sizeof(unsigned));
    if (!c->argb) {
        free(c);
        return NULL;
    }
    c->magic = WEEN_CURSOR_MAGIC;
    c->w = width;
    c->h = height;
    c->xhot = xhot;
    c->yhot = yhot;
    int stride = (width + 7) / 8;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int bit = 0x80 >> (x % 8);
            int a = (ap[y * stride + x / 8] & bit) != 0;
            int v = (xp[y * stride + x / 8] & bit) != 0;
            /* AND set and XOR clear is the transparent one; AND set and XOR
             * set means invert, which is drawn black here. */
            unsigned px = a ? (v ? 0xFF000000u : 0u)
                            : (v ? 0xFFFFFFFFu : 0xFF000000u);
            c->argb[y * width + x] = px;
        }
    }
    return (HCURSOR)c;
}

/* An RT_CURSOR image made into a cursor: read as the icon it is laid out
 * as, then the colours kept where the mask draws and nothing elsewhere. */
HCURSOR ween_cursor_from_bits(const unsigned char *bits, size_t len, int xhot,
                              int yhot)
{
    ween_gdiobj *icon = (ween_gdiobj *)ween_icon_from_bits(bits, len);
    ween_cursor *c;
    size_t n;
    if (!icon)
        return NULL;
    c = calloc(1, sizeof(*c));
    n = (size_t)icon->bitmap.w * (size_t)icon->bitmap.h;
    if (c)
        c->argb = calloc(n, sizeof(unsigned));
    if (!c || !c->argb) {
        free(c);
        DestroyIcon(icon);
        return NULL;
    }
    c->magic = WEEN_CURSOR_MAGIC;
    c->w = icon->bitmap.w;
    c->h = icon->bitmap.h;
    c->xhot = xhot;
    c->yhot = yhot;
    for (size_t i = 0; i < n; i++)
        c->argb[i] = icon->mask[i] ? 0xFF000000u | (icon->bitmap.px[i] & 0xFFFFFFu)
                                   : 0u;
    DestroyIcon(icon);
    return (HCURSOR)c;
}

BOOL DestroyCursor(HCURSOR cursor)
{
    ween_cursor *c = (ween_cursor *)ween_cursor_of(cursor);
    if (!c)
        return FALSE;
    if (c->shared) /* LoadCursor's own: Windows keeps it too */
        return TRUE;
    /* whatever the backend made of it goes with it */
    if (ween_active_backend && ween_active_backend->set_cursor && c->backend)
        ween_active_backend->set_cursor(NULL, WEEN_CURSOR_ARROW, c);
    free(c->argb);
    c->magic = 0;
    free(c);
    return TRUE;
}

/* A bitmap of w by h, filled by the caller: what GetIconInfo hands out. */
static HBITMAP info_bitmap(int w, int h)
{
    return CreateBitmap(w, h, 1, 32, NULL);
}

/* The hot spot and two bitmaps of a cursor or an icon. A stock shape has
 * a picture only where ween32 draws it itself -- the sizing arrows -- and
 * answers FALSE for the rest, whose pictures belong to the window system. */
BOOL GetIconInfo(HICON icon, PICONINFO info)
{
    const ween_cursor *c = ween_cursor_of(icon);
    const ween_gdiobj *ic = NULL;
    int w, h;
    if (!icon || !info)
        return FALSE;
    if (!c && (INT_PTR)icon <= WEEN_CURSOR_COUNT)
        c = ween_stock_cursor((int)(INT_PTR)icon - 1);
    if (!c) {
        ic = (const ween_gdiobj *)icon;
        if (ic->kind != WEEN_OBJ_ICON)
            return FALSE;
    }
    w = c ? c->w : ic->bitmap.w;
    h = c ? c->h : ic->bitmap.h;
    info->fIcon = c ? FALSE : TRUE;
    info->xHotspot = (DWORD)(c ? c->xhot : w / 2);
    info->yHotspot = (DWORD)(c ? c->yhot : h / 2);
    info->hbmColor = info_bitmap(w, h);
    info->hbmMask = info_bitmap(w, h);
    if (!info->hbmColor || !info->hbmMask) {
        DeleteObject(info->hbmColor);
        DeleteObject(info->hbmMask);
        return FALSE;
    }
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
        int drawn = c ? (c->argb[i] >> 24) != 0 : ic->mask[i] != 0;
        ween_color col = c ? (ween_color)(c->argb[i] & 0xFFFFFFu) : ic->bitmap.px[i];
        info->hbmColor->bitmap.px[i] = drawn ? col : 0;
        info->hbmMask->bitmap.px[i] = drawn ? WEEN_RGBX(0, 0, 0)
                                            : WEEN_RGBX(255, 255, 255);
    }
    return TRUE;
}

/* What SetCursor was handed, kept whole rather than as a shape number, so a
 * picture survives the trip to apply_cursor. */
static HCURSOR g_cursor_override_img;

HCURSOR SetCursor(HCURSOR cursor)
{
    int was = g_cursor_override;
    HCURSOR was_img = g_cursor_override_img;
    if (ween_cursor_of(cursor)) {
        g_cursor_override_img = cursor;
        g_cursor_override = WEEN_CURSOR_ARROW;
        return was_img ? was_img
                       : (was < 0 ? NULL : (HCURSOR)(INT_PTR)(was + 1));
    }
    g_cursor_override_img = NULL;
    g_cursor_override = cursor ? (int)(INT_PTR)cursor - 1 : WEEN_CURSOR_ARROW;
    return was_img ? was_img : (was < 0 ? NULL : (HCURSOR)(INT_PTR)(was + 1));
}

/* Ask the window under the pointer what shape it wants, and tell the backend
 * if it has changed. Called as the pointer moves, so this is the one place
 * the shape is decided. */
static void apply_cursor(struct ween_wnd *top, struct ween_wnd *under, int x,
                         int y)
{
    int shape;
    const ween_cursor *img;
    if (!ween_active_backend || !ween_active_backend->set_cursor || !top ||
        !under)
        return;
    g_cursor_override = -1;
    g_cursor_override_img = NULL;
    /* WM_SETCURSOR carries where the pointer is, as a hit-test code, and
     * which message asked -- an application that has a cursor of its own
     * answers only for HTCLIENT, and would sit on its hands if this said
     * nothing. */
    LRESULT hit = nc_hit(under, x, y);
    SendMessageA(under, WM_SETCURSOR, (WPARAM)under,
                 MAKELPARAM((WORD)hit, WM_MOUSEMOVE));
    img = ween_cursor_of(g_cursor_override_img);
    shape = g_cursor_override >= 0
                ? g_cursor_override
                : (under->cls ? under->cls->cursor : WEEN_CURSOR_ARROW);
    if (!img && under->cls && g_cursor_override < 0)
        img = under->cls->cursor_img;
    /* Over the frame of a child with a caption the pointer is the frame's:
     * the arrows of the edge it would size, the plain arrow elsewhere. The
     * window system does this for a top-level window. */
    if (under->parent && ween_has_caption(under) && hit != HTCLIENT &&
        g_cursor_override < 0) {
        img = NULL;
        shape = hit == HTLEFT || hit == HTRIGHT ? WEEN_CURSOR_SIZEWE
                : hit == HTTOP || hit == HTBOTTOM ? WEEN_CURSOR_SIZENS
                : hit == HTTOPLEFT || hit == HTBOTTOMRIGHT
                      ? WEEN_CURSOR_SIZENWSE
                      : hit == HTTOPRIGHT || hit == HTBOTTOMLEFT
                            ? WEEN_CURSOR_SIZENESW
                            : WEEN_CURSOR_ARROW;
    }
    if (shape != top->cursor_shown || img != top->cursor_img_shown) {
        top->cursor_shown = shape;
        top->cursor_img_shown = img;
        ween_active_backend->set_cursor(top->backend_win, shape, img);
    }
}

/* What is held down as far as the backend has told us: the events carry it,
 * and a mouse message passes it on in its wParam the way win32 does. */
static int g_mods;
/* Which mouse buttons are down, as MK_* bits: set on the press and cleared
 * on the release, so that a move between the two says so. */
static int g_buttons;

static int button_bit(int button)
{
    switch (button) {
    case 1:
        return MK_LBUTTON;
    case 2:
        return MK_MBUTTON;
    case 3:
        return MK_RBUTTON;
    default:
        return 0;
    }
}
/* Whether a modifier is down right now. win32 answers for every key; here
 * only the three an application asks about mid-gesture are tracked -- a
 * drawing program holding Shift to constrain a line, say. */
/* **For code that injects a keystroke with SendMessage**, which does not go
 * through a queue and so cannot carry modifiers with it. win32's own input
 * system sets this state; here the tests and the headless script driver are
 * the input system, so they say it directly. Internal on purpose: it must not
 * reach the public header, which `make win32` compiles against the real one. */
void ween_set_modifiers(int shift, int ctrl, int alt)
{
    g_shift_down = shift;
    g_ctrl_down = ctrl;
    g_alt_down = alt;
}

/* **The whole keyboard, which is how win32 lets a caller press a modifier for
 * a message it is about to send.** `SendMessage` carries no modifiers -- it
 * does not go through a queue -- so a program synthesising Ctrl+Right sets the
 * state first and win32 answers `GetKeyState` from it. The differential
 * harness needs exactly this: `tools/vm/replay.h` compiles against the real
 * `<windows.h>` as well as ours, so it cannot call anything of ours, and
 * without a shared way to hold Ctrl the language could not say "Ctrl+Right" at
 * all -- which is why the reported word-movement bug was invisible to it.
 *
 * Only the three modifiers and the toggles of the three lock keys are kept
 * (see g_shift_down and g_locks), so the array is written and read at those
 * indices and zero elsewhere rather than stored whole: reporting keys we do
 * not track as up is honest, and pretending to remember 256 of them would
 * not be. */
BOOL GetKeyboardState(PBYTE state)
{
    if (!state)
        return FALSE;
    memset(state, 0, 256);
    state[VK_SHIFT] = (BYTE)(g_shift_down ? 0x80 : 0);
    state[VK_CONTROL] = (BYTE)(g_ctrl_down ? 0x80 : 0);
    state[VK_MENU] = (BYTE)(g_alt_down ? 0x80 : 0);
    state[VK_LBUTTON] = (BYTE)((g_buttons & MK_LBUTTON) ? 0x80 : 0);
    state[VK_RBUTTON] = (BYTE)((g_buttons & MK_RBUTTON) ? 0x80 : 0);
    state[VK_MBUTTON] = (BYTE)((g_buttons & MK_MBUTTON) ? 0x80 : 0);
    state[VK_CAPITAL] = (BYTE)((g_locks & LOCK_CAPS) ? 1 : 0);
    state[VK_NUMLOCK] = (BYTE)((g_locks & LOCK_NUM) ? 1 : 0);
    state[VK_SCROLL] = (BYTE)((g_locks & LOCK_SCROLL) ? 1 : 0);
    return TRUE;
}

BOOL SetKeyboardState(LPBYTE state)
{
    if (!state)
        return FALSE;
    g_shift_down = (state[VK_SHIFT] & 0x80) != 0;
    g_ctrl_down = (state[VK_CONTROL] & 0x80) != 0;
    g_alt_down = (state[VK_MENU] & 0x80) != 0;
    g_buttons = ((state[VK_LBUTTON] & 0x80) ? MK_LBUTTON : 0) |
                ((state[VK_RBUTTON] & 0x80) ? MK_RBUTTON : 0) |
                ((state[VK_MBUTTON] & 0x80) ? MK_MBUTTON : 0);
    g_locks = ((state[VK_CAPITAL] & 1) ? LOCK_CAPS : 0) |
              ((state[VK_NUMLOCK] & 1) ? LOCK_NUM : 0) |
              ((state[VK_SCROLL] & 1) ? LOCK_SCROLL : 0);
    g_locks_in = g_locks;
    return TRUE;
}

SHORT GetKeyState(int vk)
{
    int down = 0;
    switch (vk) {
    case VK_SHIFT:
        down = g_shift_down;
        break;
    case VK_CONTROL:
        down = g_ctrl_down;
        break;
    case VK_MENU:
        down = g_alt_down;
        break;
    /* The buttons of the mouse, as of the event being handled: a window
     * told something in the middle of a press can ask whether it is one. */
    case VK_LBUTTON:
        down = g_buttons & MK_LBUTTON;
        break;
    case VK_RBUTTON:
        down = g_buttons & MK_RBUTTON;
        break;
    case VK_MBUTTON:
        down = g_buttons & MK_MBUTTON;
        break;
    /* The lock keys: whether they are held is not kept, their toggle is. */
    case VK_CAPITAL:
        return (SHORT)((g_locks & LOCK_CAPS) ? 1 : 0);
    case VK_NUMLOCK:
        return (SHORT)((g_locks & LOCK_NUM) ? 1 : 0);
    case VK_SCROLL:
        return (SHORT)((g_locks & LOCK_SCROLL) ? 1 : 0);
    default:
        return 0;
    }
    return (SHORT)(down ? (short)0x8000 : 0);
}

static void route_mouse(struct ween_wnd *top, UINT msg, int x, int y)
{
    int ox, oy;
    struct ween_wnd *dst = g_capture;
    g_cursor_top = top; /* the last place the pointer was seen */
    g_cursor_x = x;
    g_cursor_y = y;
    if (!dst)
        dst = child_at(top, x, y);
    if (msg == WM_MOUSEMOVE) {
        hover_moved_to(dst);
        apply_cursor(top, dst, x, y);
    }
    /* Whether the second of a quick pair is a double click is up to the window
     * it lands on: only a class registered with CS_DBLCLKS hears about them.
     * Anything else gets another ordinary press, which is what stops rapid
     * clicking from losing every other one on a control that does not care. */
    if (msg == WM_LBUTTONDOWN && g_dblclk && dst->cls &&
        (dst->cls->style & CS_DBLCLKS))
        msg = WM_LBUTTONDBLCLK;
    /* x,y arrived measured against the window the pointer was in. What they
     * are being delivered to may be in another one — a drag that started on a
     * popup keeps the pointer while it wanders off the popup — so they are
     * moved into that window's own frame first. */
    {
        struct ween_wnd *dtop = ween_top_level(dst);
        if (dtop != top) {
            int tx, ty, dx, dy;
            ween_window_origin(top, &tx, &ty);
            ween_window_origin(dtop, &dx, &dy);
            x += tx - dx;
            y += ty - dy;
        }
    }
    /* A press in the window's own scroll bar is not a click in its client
     * area: the library owns those pixels, as USER32 does. */
    if (ween_wnd_sb_mouse(dst, msg, x, y))
        return;
    ween_client_origin(dst, &ox, &oy);
    /* Nor is the frame of a child with a caption: what happens there is
     * tracked by the library, and the window hears no client message with
     * a point outside its client area. A window holding the pointer hears
     * everything, as in win32. */
    if (!g_capture && dst->parent && ween_has_caption(dst)) {
        RECT cr;
        GetClientRect(dst, &cr);
        if (x - ox < 0 || y - oy < 0 || x - ox >= cr.right ||
            y - oy >= cr.bottom) {
            /* The right button let go on the frame still asks for a
             * context menu, at the point on the screen: win32 makes
             * WM_CONTEXTMENU of WM_NCRBUTTONUP, and the window or one
             * of its parents answers with a menu for its caption. */
            if (msg == WM_RBUTTONUP) {
                int sx = 0, sy = 0;
                ween_window_origin(ween_top_level(dst), &sx, &sy);
                post_msg(dst, WM_CONTEXTMENU, (WPARAM)dst,
                         MAKELPARAM((WORD)(sx + x), (WORD)(sy + y)));
            }
            return;
        }
    }
    /* x,y are window coords of the top-level == surface coords */
    post_msg(dst, msg, (WPARAM)g_mods,
             MAKELPARAM((WORD)(x - ox), (WORD)(y - oy)));
}

/* Grow or shrink the top-level window: the surface follows the backend, and
 * the app hears about it through WM_SIZE. */
static void resize_top(struct ween_wnd *top, int w, int h)
{
    RECT cr;
    /* A person dragging a frame cannot pull it down to nothing; a program
     * saying what size it wants is taken at its word, since a menu or a box
     * with two names in it is smaller than any floor worth having. */
    if (top->style & WS_THICKFRAME) {
        if (w < 120)
            w = 120;
        if (h < 60)
            h = 60;
    }
    if (w == top->w && h == top->h)
        return;
    top->w = w;
    top->h = h;
    ween_surface_resize(&top->surface, w, h);
    GetClientRect(top, &cr);
    SendMessageA(top, WM_SIZE, top->maximized ? SIZE_MAXIMIZED : SIZE_RESTORED,
                 MAKELPARAM((WORD)cr.right, (WORD)cr.bottom));
    children_follow(top);
    ween_damage_all(top);
}

/* The window manager gave a window of its own a geometry.
 *
 * A window with a sizing border follows it -- that is what resizable means.
 * One without has told the window manager its size is fixed, and win32
 * semantics are that it cannot be resized at all; a tiling window manager
 * hands back its tile regardless, and stretching to fill it would lay out a
 * dialog at a size it was never written for. The backend centres it instead.
 *
 * **A maximised window follows it too, unless ween32 is the one keeping it
 * maximised.** A backend with a `maximize` hook puts the window over the work
 * area itself, as Windows does, and nothing else may resize it then. A
 * backend without one (X11) only asked for the screen: the window manager
 * decides, and a tiling one -- i3 in any of its layouts, or its fullscreen --
 * answers with a tile smaller than the screen. Keeping the screen's size
 * meant laying the window out for pixels it did not have: the right of its
 * caption, with its three buttons, and the bottom, with a status bar and the
 * sizing grip, were drawn past the edge of the window and never seen. The
 * window stays maximised, and WM_SIZE says SIZE_MAXIMIZED, since the tile is
 * the whole of the screen it is given. */
static void take_window_system_size(struct ween_wnd *top, int w, int h)
{
    if (!top)
        return;
    /* The notice also stands for the exposes that came with it, which the
     * backend drops (ween_internal.h, WEEN_EV_RESIZE). A window that takes a
     * new size is drawn whole for that; one that does not -- a fixed size, or
     * the size it already had -- is still owed the drawing. Without it a
     * dialog put up by a reparenting window manager stayed blank until
     * something else damaged it. */
    ween_damage_all(top);
    if (top->parent || !(top->style & WS_THICKFRAME))
        return;
    if (top->maximized && ween_active_backend &&
        ween_active_backend->maximize)
        return;
    resize_top(top, w, h);
}

void ween_window_system_resized(const ween_event *ev)
{
    struct ween_wnd *top = ev->win ? NULL : g_active;
    for (struct ween_wnd *t = g_tops; ev->win && t; t = t->next_top)
        if (t->backend_win == ev->win)
            top = t;
    take_window_system_size(top, ev->x, ev->y);
}

/* Dragging a sizing border: the pointer moves an edge, the window follows.
 *
 * Two things this cannot do by counting steps. The size is measured from
 * where the drag began, not added up move by move, because the window may not
 * end up the size that was asked for — a window manager clamps, a minimum
 * stops a shrink — and adding the next step to a size that was refused walks
 * the border away from the pointer. And the pointer moves in screen pixels
 * while the window is measured in the pixels it is drawn from, which at 2x
 * are not the same pixel: following it one for one grew the window twice as
 * fast as the hand moved. */
static void nc_drag_size(struct ween_wnd *top, const ween_event *down, int edge)
{
    int zoom = ween_zoom();
    int x0 = down->x_root, y0 = down->y_root, w0 = top->w, h0 = top->h;
    int want_w = w0, want_h = h0;
    /* USER32 runs this loop with the frame holding the pointer, and whoever
     * held it before is told so; the four loops below all do the same. */
    SetCapture(top);
    for (;;) {
        ween_event ev = ween_active_backend->next_event(top->backend_win, -1);
        if (ev.kind == WEEN_EV_EXPOSE) {
            ween_mark_exposed(&ev); /* whatever was uncovered still needs it */
            ween_flush_paint();
            continue;
        }
        if (ev.kind == WEEN_EV_MOUSE_MOVE) {
            int dx = (ev.x_root - x0) / zoom, dy = (ev.y_root - y0) / zoom;
            int w = w0, h = h0;
            if (edge == HTRIGHT || edge == HTBOTTOMRIGHT || edge == HTTOPRIGHT)
                w = w0 + dx;
            if (edge == HTBOTTOM || edge == HTBOTTOMRIGHT || edge == HTBOTTOMLEFT)
                h = h0 + dy;
            /* win32 will not let a drag pull a window past the screen it is
             * on — the maximum tracking size WM_GETMINMAXINFO gives — and a
             * window bigger than the display is one whose every frame is
             * copied to a screen that cannot show it. */
            {
                int max_w = GetSystemMetrics(SM_CXSCREEN);
                int max_h = GetSystemMetrics(SM_CYSCREEN);
                if (max_w > 0 && w > max_w)
                    w = max_w;
                if (max_h > 0 && h > max_h)
                    h = max_h;
            }
            if (w == want_w && h == want_h)
                continue;
            want_w = w;
            want_h = h;
            /* Ask, and let the answer do the resizing. Resizing here as well
             * means a window manager that hands back a size of its own is
             * answered by our asking again, and the window flickers between
             * the two for as long as the drag lasts. */
            if (ween_active_backend->resize)
                ween_active_backend->resize(top->backend_win, w, h);
            if (!ween_active_backend->resize_is_answered) {
                resize_top(top, w, h);
                ween_flush_paint();
            }
        } else if (ev.kind == WEEN_EV_MOUSE_UP || ev.kind == WEEN_EV_END) {
            ReleaseCapture();
            return;
        } else if (ev.kind == WEEN_EV_RESIZE) {
            resize_top(top, ev.x, ev.y);
            ween_flush_paint();
        }
    }
}

/* Non-client interactions that USER32 handled internally: dragging the window
 * by its caption and tracking the close box. */
static void nc_drag_caption(struct ween_wnd *top, const ween_event *down)
{
    int zoom = ween_zoom();
    /* Measured from where the drag began and counted in the pixels the window
     * is measured in, for the same two reasons a sizing drag is: the pointer
     * moves in screen pixels, and a step that rounds to nothing must not be
     * lost — a hundred of them are a hundred pixels. */
    int x0 = down->x_root, y0 = down->y_root, dx = 0, dy = 0;
    SetCapture(top);
    for (;;) {
        ween_event ev = ween_active_backend->next_event(top->backend_win, -1);
        if (ev.kind == WEEN_EV_EXPOSE) {
            ween_mark_exposed(&ev);
            ween_flush_paint();
            continue;
        }
        if (ev.kind == WEEN_EV_RESIZE) { /* not to be lost: X says it once */
            ween_window_system_resized(&ev);
            ween_flush_paint();
            continue;
        }
        if (ev.kind == WEEN_EV_MOUSE_MOVE) {
            int want_x = (ev.x_root - x0) / zoom, want_y = (ev.y_root - y0) / zoom;
            if (want_x == dx && want_y == dy)
                continue;
            ween_active_backend->move_by(top->backend_win, want_x - dx,
                                         want_y - dy);
            /* the window rect follows the window: a program that asks where
             * it is, or is moved somewhere else afterwards, is otherwise
             * working from where it was before anyone touched it */
            top->x += want_x - dx;
            top->y += want_y - dy;
            dx = want_x;
            dy = want_y;
        } else if (ev.kind == WEEN_EV_MOUSE_UP || ev.kind == WEEN_EV_END) {
            ReleaseCapture();
            return;
        }
    }
}

/* Holding a caption button: it goes down, follows the pointer in and out, and
 * acts on the release — the same contract as the close box. */
static void nc_track_button(struct ween_wnd *top, int which)
{
    /* `top` is the window whose button it is: a top-level window, or a
     * child with a caption, whose events come through its top-level window
     * and whose buttons stand where the child does. */
    void *source = ween_top_level(top)->backend_win;
    int bx, by;
    ween_window_pos(top, &bx, &by);
    top->nc_button_pressed = which;
    SetCapture(top);
    ween_damage_all(top);
    ween_flush_paint();
    for (;;) {
        ween_event ev = ween_active_backend->next_event(source, -1);
        if (ev.kind == WEEN_EV_EXPOSE) {
            ween_mark_exposed(&ev);
            ween_flush_paint();
            continue;
        }
        if (ev.kind == WEEN_EV_RESIZE) { /* not to be lost: X says it once */
            ween_window_system_resized(&ev);
            ween_flush_paint();
            continue;
        }
        if (ev.kind == WEEN_EV_MOUSE_MOVE) {
            RECT c = nc_button_rect(top, which);
            int in = ev.x - bx >= c.left && ev.x - bx < c.right &&
                     ev.y - by >= c.top && ev.y - by < c.bottom;
            if (in != (top->nc_button_pressed == which)) {
                top->nc_button_pressed = in ? which : 0;
                ween_damage_all(top);
                ween_flush_paint();
            }
        } else if (ev.kind == WEEN_EV_MOUSE_UP || ev.kind == WEEN_EV_END) {
            int acted = top->nc_button_pressed == which;
            top->nc_button_pressed = 0;
            ReleaseCapture();
            ween_damage_all(top);
            ween_flush_paint();
            if (acted)
                SendMessageA(top, WM_SYSCOMMAND,
                             which != 1 ? (top->minimized ? SC_RESTORE
                                                          : SC_MINIMIZE)
                             : nc_has_help(top)
                                 ? SC_CONTEXTHELP
                                 : top->maximized ? SC_RESTORE : SC_MAXIMIZE,
                             0);
            return;
        }
    }
}

static void nc_track_close(struct ween_wnd *top)
{
    void *source = ween_top_level(top)->backend_win;
    int bx, by;
    ween_window_pos(top, &bx, &by);
    top->nc_close_pressed = 1;
    SetCapture(top);
    ween_damage_all(top);
    ween_flush_paint();
    for (;;) {
        ween_event ev = ween_active_backend->next_event(source, -1);
        if (ev.kind == WEEN_EV_EXPOSE) {
            ween_mark_exposed(&ev);
            ween_flush_paint();
            continue;
        }
        if (ev.kind == WEEN_EV_RESIZE) { /* not to be lost: X says it once */
            ween_window_system_resized(&ev);
            ween_flush_paint();
            continue;
        }
        if (ev.kind == WEEN_EV_MOUSE_MOVE) {
            RECT c = nc_close_rect(top);
            int in = ev.x - bx >= c.left && ev.x - bx < c.right &&
                     ev.y - by >= c.top && ev.y - by < c.bottom;
            if (in != top->nc_close_pressed) {
                top->nc_close_pressed = in;
                ween_damage_all(top);
                ween_flush_paint();
            }
        } else if (ev.kind == WEEN_EV_MOUSE_UP || ev.kind == WEEN_EV_END) {
            int fire = top->nc_close_pressed;
            top->nc_close_pressed = 0;
            ReleaseCapture();
            ween_damage_all(top);
            ween_flush_paint();
            /* a child is asked through its system command, which is where
             * the window of a document answers for its close box */
            if (fire && top->parent)
                SendMessageA(top, WM_SYSCOMMAND, SC_CLOSE, 0);
            else if (fire)
                post_msg(top, WM_CLOSE, 0, 0);
            return;
        }
    }
}

/* ---- a child with a caption, moved and sized inside its parent ---------- */

/* The smallest and the largest a window lets itself be made, asked with
 * WM_GETMINMAXINFO: the defaults are win32's smallest tracking size and no
 * largest one. */
static void track_limits(struct ween_wnd *w, POINT *least, POINT *most)
{
    MINMAXINFO info;
    memset(&info, 0, sizeof info);
    info.ptMinTrackSize.x = GetSystemMetrics(SM_CXMINTRACK);
    info.ptMinTrackSize.y = GetSystemMetrics(SM_CYMINTRACK);
    info.ptMaxTrackSize.x = 32767;
    info.ptMaxTrackSize.y = 32767;
    SendMessageA(w, WM_GETMINMAXINFO, 0, (LPARAM)&info);
    *least = info.ptMinTrackSize;
    *most = info.ptMaxTrackSize;
}

/* The rectangle of `child` in its parent, with the edges `edge` names moved
 * by (dx, dy) from `from` and held inside the sizes the window allows: the
 * edge that is not moved stays where it is. */
static RECT sized_rect(struct ween_wnd *child, RECT from, int edge, int dx,
                       int dy)
{
    POINT least, most;
    RECT r = from;
    int left = edge == HTLEFT || edge == HTTOPLEFT || edge == HTBOTTOMLEFT;
    int right = edge == HTRIGHT || edge == HTTOPRIGHT || edge == HTBOTTOMRIGHT;
    int top = edge == HTTOP || edge == HTTOPLEFT || edge == HTTOPRIGHT;
    int bottom =
        edge == HTBOTTOM || edge == HTBOTTOMLEFT || edge == HTBOTTOMRIGHT;
    int w, h;
    track_limits(child, &least, &most);
    if (left)
        r.left += dx;
    if (right)
        r.right += dx;
    if (top)
        r.top += dy;
    if (bottom)
        r.bottom += dy;
    w = r.right - r.left;
    h = r.bottom - r.top;
    if (w < least.x)
        w = least.x;
    if (w > most.x)
        w = most.x;
    if (h < least.y)
        h = least.y;
    if (h > most.y)
        h = most.y;
    if (left)
        r.left = r.right - w;
    else
        r.right = r.left + w;
    if (top)
        r.top = r.bottom - h;
    else
        r.bottom = r.top + h;
    return r;
}

static void child_place(struct ween_wnd *child, RECT r)
{
    if (r.left == child->x && r.top == child->y &&
        r.right - r.left == child->w && r.bottom - r.top == child->h)
        return;
    /* what it leaves and where it goes are both painted again */
    InvalidateRect(child, NULL, TRUE);
    MoveWindow(child, r.left, r.top, r.right - r.left, r.bottom - r.top,
               FALSE);
    InvalidateRect(child, NULL, TRUE);
    ween_flush_paint();
}

/* A drag of the caption (`edge` HTCAPTION) or of a sizing edge of a child:
 * the whole window follows the pointer, as with "show window contents while
 * dragging". The pointer is measured in its top-level window, which does not
 * move meanwhile. */
static void child_drag(struct ween_wnd *child, const ween_event *down, int edge)
{
    void *source = ween_top_level(child)->backend_win;
    RECT from = { child->x, child->y, child->x + child->w,
                  child->y + child->h };
    SetCapture(child);
    for (;;) {
        ween_event ev = ween_active_backend->next_event(source, -1);
        if (ev.kind == WEEN_EV_EXPOSE) {
            ween_mark_exposed(&ev);
            ween_flush_paint();
            continue;
        }
        if (ev.kind == WEEN_EV_RESIZE) {
            ween_window_system_resized(&ev);
            ween_flush_paint();
            continue;
        }
        if (ev.kind == WEEN_EV_MOUSE_MOVE) {
            int dx = ev.x - down->x, dy = ev.y - down->y;
            RECT r = from;
            if (edge == HTCAPTION) {
                r.left += dx;
                r.right += dx;
                r.top += dy;
                r.bottom += dy;
            } else {
                r = sized_rect(child, from, edge, dx, dy);
            }
            child_place(child, r);
        } else if (ev.kind == WEEN_EV_MOUSE_UP || ev.kind == WEEN_EV_END) {
            ReleaseCapture();
            return;
        }
    }
}

/* SC_MOVE and SC_SIZE from the keyboard, on a child: each arrow moves the
 * window, or the edge it chose, by nine pixels (Excel 2000's workbook window
 * under Ctrl+F7, measured: three arrows, 27 px); Enter keeps the result and
 * Escape puts the window back. The first arrow of a size chooses the edge,
 * the right or the bottom one for the arrows that point there. */
#define WEEN_KEY_STEP 9
static void child_key_track(struct ween_wnd *child, int sizing)
{
    void *source = ween_top_level(child)->backend_win;
    RECT from = { child->x, child->y, child->x + child->w,
                  child->y + child->h };
    RECT now = from;
    int edge_x = 0, edge_y = 0; /* -1 the left or top edge, 1 the other */
    for (;;) {
        ween_event ev;
        MSG posted;
        int dx = 0, dy = 0;
        /* A key already in the queue of messages counts first, as in the
         * loop of Windows, which reads its keys there: a program can post
         * the arrows and Enter before it asks for the move. */
        if (PeekMessageA(&posted, NULL, WM_KEYDOWN, WM_KEYDOWN, PM_REMOVE)) {
            memset(&ev, 0, sizeof(ev));
            ev.kind = WEEN_EV_KEY;
            ev.vk = (unsigned)posted.wParam;
        } else {
            ev = ween_active_backend->next_event(source, -1);
        }
        if (ev.kind == WEEN_EV_EXPOSE) {
            ween_mark_exposed(&ev);
            ween_flush_paint();
            continue;
        }
        if (ev.kind == WEEN_EV_END || ev.kind == WEEN_EV_MOUSE_DOWN)
            return; /* kept where it is, as after Enter */
        if (ev.kind != WEEN_EV_KEY)
            continue;
        if (ev.vk == VK_RETURN)
            return;
        if (ev.vk == VK_ESCAPE) {
            child_place(child, from);
            return;
        }
        if (ev.vk == VK_LEFT)
            dx = -WEEN_KEY_STEP;
        else if (ev.vk == VK_RIGHT)
            dx = WEEN_KEY_STEP;
        else if (ev.vk == VK_UP)
            dy = -WEEN_KEY_STEP;
        else if (ev.vk == VK_DOWN)
            dy = WEEN_KEY_STEP;
        else
            continue;
        if (!sizing) {
            now.left += dx;
            now.right += dx;
            now.top += dy;
            now.bottom += dy;
        } else {
            int edge;
            if (dx && !edge_x) {
                edge_x = dx < 0 ? -1 : 1;
                continue; /* the first arrow only chooses the edge */
            }
            if (dy && !edge_y) {
                edge_y = dy < 0 ? -1 : 1;
                continue;
            }
            edge = dx ? (edge_x < 0 ? HTLEFT : HTRIGHT)
                      : (edge_y < 0 ? HTTOP : HTBOTTOM);
            now = sized_rect(child, now, edge, dx, dy);
        }
        child_place(child, now);
    }
}

/* A press on the menu bar: the item under it opens, and stays open while the
 * drop-down is tracked. win32 keeps the bar item drawn selected throughout,
 * which is what menu_hot is for. */
static void nc_track_menu(struct ween_wnd *top, const ween_event *ev)
{
    int frame = ween_frame_width(top);
    int bar_y = frame + ween_caption_height(top);
    int index;

    ween_menu_layout_bar(top->menu, ween_gui_font(), top->w - 2 * frame);
    index = ween_menu_hit(top->menu, ev->x - frame, ev->y - bar_y);
    if (index < 0)
        return;
    UINT cmd = ween_menu_track_bar(top, index, 0);
    if (cmd)
        post_msg(top, WM_COMMAND, MAKEWPARAM((WORD)cmd, 0), 0);
}

/* Shown to begin with, unlike the menu's underlines: a Windows 2000 folder
 * opens with the caret on its first item and no selection at all. A click in
 * a list puts it away again, and a key brings it back. */
int ween_ui_focus_cues = 1;
/* **Whether the keyboard has asked for them**, by a key or by an
 * application saying so (WM_CHANGEUISTATE). Then a click leaves them: the
 * Office Open dialog, opened by Ctrl+O, keeps the focus rectangle on its
 * list after a click on it (exzel's p5-rows-list-click-low.png). Only the
 * cues a window starts with go at the first click. */
int ween_ui_focus_kept = 0;

/* Alt, or Alt+letter, opens the bar from the keyboard. Returns whether the
 * key was one the menu wanted. */
/* Alt on its own arms the bar rather than opening it: the underlines come
 * out, the first item goes under the keyboard, and the bar waits — for a
 * letter, for the arrows to walk it, or for Down to open what it is on.
 * That is what Windows does, in a frame's bar and in a shell's band alike. */
static int g_menu_armed;
static int g_menu_armed_at;
static HWND g_menu_armed_top;

int ween_menu_armed(void)
{
    return g_menu_armed;
}

/* Where the armed bar shows itself: the frame's own strip. */
static void armed_mark(HWND top, int index)
{
    if (top) {
        top->menu_hot = index;
        ween_damage_all(top);
        InvalidateRect(top, NULL, FALSE);
    }
}

/* Once Alt has been pressed the underlines stay out: they are what the window
 * has been told about how it is being driven, not part of the menu being up.
 * A dialog opened from a menu that was walked by key has them, which is what
 * the machine's Column Settings shows — and one opened with the mouse never
 * turned them on in the first place. */

void ween_menu_disarm(void)
{
    HWND top = g_menu_armed_top;
    if (!g_menu_armed)
        return;
    g_menu_armed = 0;
    armed_mark(top, -1);
    g_menu_armed_top = NULL;
}

int ween_menu_key(HWND top, unsigned vk, unsigned ch)
{
    int index = 0;
    UINT cmd;
    if (!top || !top->menu)
        return 0;
    ween_menu_layout_bar(top->menu, ween_gui_font(),
                         top->w - 2 * ween_frame_width(top));
    if (ch) {
        index = ween_menu_mnemonic(top->menu, ch);
        if (index < 0)
            return 0;
    } else if (vk != VK_MENU && vk != VK_F10) {
        return 0;
    }
    /* the bar was reached by key, so the letters show — and Alt brings out
     * the focus rectangles with them */
    ween_menu_cues = 1;
    ween_ui_focus_cues = ween_ui_focus_kept = 1;
    if (!ch) { /* Alt alone: arm it and wait, opening nothing */
        if (g_menu_armed) {
            ween_menu_disarm(); /* a second Alt puts it away again */
            return 1;
        }
        g_menu_armed = 1;
        g_menu_armed_at = 0;
        g_menu_armed_top = top;
        armed_mark(top, 0);
        ween_damage_all(top);
        return 1;
    }
    g_menu_armed = 0;
    g_menu_armed_top = NULL;
    cmd = ween_menu_track_bar(top, index, 1);
    if (cmd)
        post_msg(top, WM_COMMAND, MAKEWPARAM((WORD)cmd, 0), 0);
    return 1;
}

/* The keys the armed bar answers before anything else sees them: the arrows
 * walk it, Down or Enter opens what it is on with that drop-down's first item
 * picked, Escape puts it away. Returns whether the key was one of them. */
int ween_menu_armed_key(HWND top, unsigned vk)
{
    int count;
    UINT cmd;
    if (!g_menu_armed || !top || !top->menu)
        return 0;
    count = GetMenuItemCount(top->menu);
    if (count <= 0)
        return 0;
    switch (vk) {
    case VK_LEFT:
    case VK_RIGHT:
        g_menu_armed_at = (g_menu_armed_at + (vk == VK_RIGHT ? 1 : count - 1)) %
                          count;
        armed_mark(top, g_menu_armed_at);
        return 1;
    case VK_ESCAPE:
        ween_menu_disarm();
        return 1;
    case VK_DOWN:
    case VK_RETURN:
    case VK_SPACE: {
        int index = g_menu_armed_at;
        g_menu_armed = 0; /* the session draws the item open from here */
        g_menu_armed_top = NULL;
        cmd = ween_menu_track_bar(top, index, 1);
        if (cmd)
            post_msg(top, WM_COMMAND, MAKEWPARAM((WORD)cmd, 0), 0);
        return 1;
    }
    default:
        return 0;
    }
}

/* An expose that arrives inside a nested loop — a drag, a menu being tracked —
 * belongs to whichever window it names, not to the loop. Swallowing it leaves
 * that window holding whatever was on screen before, which is how a window
 * ends up as a lump of grey after something in front of it goes away. */
void ween_window_origin(struct ween_wnd *top, int *x, int *y)
{
    *x = top ? top->x : 0;
    *y = top ? top->y : 0;
    if (top && top->backend_win && ween_active_backend &&
        ween_active_backend->origin)
        ween_active_backend->origin(top->backend_win, x, y);
}

void ween_mark_exposed(const ween_event *ev)
{
    struct ween_wnd *target = g_active;
    if (ev->win) {
        for (struct ween_wnd *t = g_tops; t; t = t->next_top)
            if (t->backend_win == ev->win)
                target = t;
    }
    if (target)
        ween_damage_all(target);
}

/* The window whose coordinates a pointer event arrives in: the active one,
 * as `pointer_over` reads them. Not the newest top-level window: a popup that
 * never takes the activation -- a tip put up during a drag -- would otherwise
 * move the coordinates of every event after it by the frame the active
 * window leaves out. */
static struct ween_wnd *pointer_frame(void)
{
    return g_active ? g_active : g_tops;
}

/* Which window a pointer event happened in, and the event moved into that
 * window's coordinates. Events arrive measured against the active window; a
 * popup standing over it takes any that land on it, without becoming active
 * — a menu and a drop-down are put up precisely so as not to.
 */
static struct ween_wnd *pointer_over(struct ween_wnd *active, ween_event *ev)
{
    int ax, ay, sx, sy;
    if (!active || (ev->kind != WEEN_EV_MOUSE_DOWN &&
                    ev->kind != WEEN_EV_MOUSE_UP &&
                    ev->kind != WEEN_EV_MOUSE_MOVE && ev->kind != WEEN_EV_WHEEL))
        return active;
    if (g_capture) /* a drag holds on to the pointer wherever it goes */
        return active;
    ween_window_origin(active, &ax, &ay);
    sx = ax + ev->x;
    sy = ay + ev->y;
    for (struct ween_wnd *t = g_tops; t; t = t->next_top) {
        int ox, oy;
        if (t == active || !t->visible || !(t->style & WS_POPUP))
            continue;
        ween_window_origin(t, &ox, &oy);
        if (sx >= ox && sy >= oy && sx < ox + t->w && sy < oy + t->h) {
            ev->x = sx - ox;
            ev->y = sy - oy;
            return t;
        }
    }
    return active;
}

/* A press of the left button is first told to the parents of the window
 * pressed, the nearest first, each with the point in its own client area
 * (tools/vm/mactprobe.txt). A parent whose child on the way has a caption
 * then brings that child forward: the window of documents makes it the
 * active one, any other parent **raises it above its siblings**, its own
 * children included, because the windows of documents overlap and the one
 * pressed comes to the front. A child made WS_EX_NOPARENTNOTIFY tells
 * nobody, and nobody above it hears either (win32 as its author knows it,
 * not measured). */
static void press_told_to_parents(struct ween_wnd *pressed, int x, int y)
{
    int quiet = 0;
    struct ween_wnd *below = pressed;
    while (below->parent) {
        struct ween_wnd *p = below->parent;
        quiet = quiet || (below->ex_style & WS_EX_NOPARENTNOTIFY);
        if (!quiet) {
            int px = 0, py = 0;
            ween_client_origin(p, &px, &py);
            SendMessageA(p, WM_PARENTNOTIFY, MAKEWPARAM(WM_LBUTTONDOWN, 0),
                         MAKELPARAM((WORD)(x - px), (WORD)(y - py)));
            if (!IsWindow((HWND)below) || !IsWindow((HWND)p))
                return;
        }
        if (ween_has_caption(below) && !ween_mdi_pressed(below) &&
            p->first_child != below)
            SetWindowPos(below, HWND_TOP, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE);
        below = p;
    }
}

/* Then the window pressed is asked whether the press activates and whether
 * it is kept: WM_MOUSEACTIVATE, on every press and not only towards a window
 * that is not active, after the document pressed became the active one
 * (tools/vm/mactprobe.txt). Either of the two answers that eat it and the
 * press is not delivered; the release still is. The two answers that refuse
 * the activation refuse nothing here: a top-level window is made active by
 * the window system before the press arrives. */
static int press_is_eaten(struct ween_wnd *top, struct ween_wnd *pressed,
                          LRESULT hit)
{
    LRESULT r = SendMessageA(pressed, WM_MOUSEACTIVATE, (WPARAM)top,
                             MAKELPARAM((WORD)hit, WM_LBUTTONDOWN));
    return r == MA_ACTIVATEANDEAT || r == MA_NOACTIVATEANDEAT;
}

/* Translate one backend event into posted messages. */
static void pump_event(struct ween_wnd *top, const ween_event *ev)
{
    /* A disabled window takes no input — not in its client area and not in
     * its caption either. That is the whole of what a modal dialog does to
     * the window that owns it, and without it the owner can still be dragged
     * and closed from under the dialog. */
    if ((top->style & WS_DISABLED) &&
        (ev->kind == WEEN_EV_MOUSE_DOWN || ev->kind == WEEN_EV_MOUSE_UP ||
         ev->kind == WEEN_EV_MOUSE_MOVE || ev->kind == WEEN_EV_KEY ||
         ev->kind == WEEN_EV_WHEEL || ev->kind == WEEN_EV_CLOSE))
        return;

    /* Every event says what was held when it happened; a mouse message passes
     * that on as win32 does, in the low bits of its wParam — the two
     * modifier keys, and which mouse buttons are down. The buttons are what
     * a drag is written against: `if (!(wp & MK_LBUTTON)) return;` is how
     * every control in win32 tells a drag from a pointer wandering over it,
     * and without them nothing could be dragged. */
    if (ev->kind == WEEN_EV_MOUSE_DOWN)
        g_buttons |= button_bit(ev->button);
    else if (ev->kind == WEEN_EV_MOUSE_UP)
        g_buttons &= ~button_bit(ev->button);
    g_mods = (ev->shift ? MK_SHIFT : 0) | (ev->ctrl ? MK_CONTROL : 0) |
             g_buttons;
    g_shift_down = ev->shift;
    g_ctrl_down = ev->ctrl;
    g_alt_down = ev->alt;
    switch (ev->kind) {
    case WEEN_EV_EXPOSE:
        ween_damage_all(top);
        break;
    case WEEN_EV_MOUSE_DOWN: {
        LRESULT hit;
        /* The last input is the mouse now: a dialog it puts up hides its
         * cues, even after keys were typed before (alert-merge.png: a and b
         * typed, then Merge and Center clicked -- no focus rectangle). */
        ween_last_input = WEEN_INPUT_MOUSE;
        if (ev->button == 3) { /* the right one, which asks for a menu */
            route_mouse(top, WM_RBUTTONDOWN, ev->x, ev->y);
            break;
        }
        if (ev->button != 1) /* the wheel arrives as buttons 4 and 5 */
            break;
        /* Two presses close together in time and place are a double click.
         * win32 measures both — a drag away and back is not one — and counts
         * the pair, so a third press starts a new pair rather than making a
         * triple. */
        {
            static unsigned long last_ms;
            static int last_x, last_y, have_last;
            static struct ween_wnd *last_top;
            unsigned long now = now_ms();
            int near = ev->x - last_x <= 4 && last_x - ev->x <= 4 &&
                       ev->y - last_y <= 4 && last_y - ev->y <= 4;
            g_dblclk = have_last && last_top == top && near &&
                       now - last_ms <= WEEN_DOUBLE_CLICK_MS;
            /* A pair is a pair, not a run: the click that completes one does
             * not start the next. Tracked with a flag rather than a sentinel
             * time, because under the headless clock zero is a real time and
             * every click would pair with the one before it. */
            have_last = !g_dblclk;
            last_ms = now;
            last_x = ev->x;
            last_y = ev->y;
            last_top = top;
        }
        hit = nc_hit(top, ev->x, ev->y);
        if (hit == HTMENU)
            nc_track_menu(top, ev);
        else if (hit == HTCAPTION && !top->maximized)
            nc_drag_caption(top, ev);
        else if (hit == HTCLOSE)
            nc_track_close(top);
        else if (hit == HTMAXBUTTON || hit == HTHELP)
            nc_track_button(top, 1);
        else if (hit == HTMINBUTTON)
            nc_track_button(top, 2);
        else if (hit >= HTLEFT && hit <= HTBOTTOMRIGHT)
            nc_drag_size(top, ev, (int)hit);
        else {
            /* a child can claim a sizing corner too: that is what the status
             * bar's grip is */
            struct ween_wnd *child = child_at(top, ev->x, ev->y);
            LRESULT ch = child != top ? nc_hit(child, ev->x, ev->y)
                                      : HTCLIENT;
            int eaten = 0;
            /* A window that holds the pointer hears the press as it is: the
             * parents are not told and nothing is asked (win32 as its author
             * knows it, not measured). */
            if (!g_capture) {
                press_told_to_parents(child, ev->x, ev->y);
                if (!IsWindow((HWND)child))
                    break;
                eaten = press_is_eaten(top, child, ch);
                if (!IsWindow((HWND)child))
                    break;
            }
            if (eaten)
                break;
            if (child != top && ween_has_caption(child) && ch != HTCLIENT) {
                /* the frame of a child: its own to track, inside its parent */
                /* twice on the caption: an icon goes back to what it was, a
                 * window with a maximise box is maximised */
                if (ch == HTSYSMENU) {
                    /* the icon: its menu, which the window shows itself
                     * (the library has none), and twice, Close */
                    int sx = 0, sy = 0;
                    ween_window_origin(top, &sx, &sy);
                    SendMessageA(child, WM_SYSCOMMAND,
                                 g_dblclk ? SC_CLOSE : SC_MOUSEMENU,
                                 MAKELPARAM((WORD)(sx + ev->x),
                                            (WORD)(sy + ev->y)));
                } else if (ch == HTCAPTION && g_dblclk &&
                    (child->minimized || nc_has_max(child)))
                    SendMessageA(child, WM_SYSCOMMAND,
                                 child->minimized ? SC_RESTORE : SC_MAXIMIZE,
                                 0);
                else if (ch == HTCAPTION && !child->maximized)
                    child_drag(child, ev, HTCAPTION);
                else if (ch == HTCLOSE)
                    nc_track_close(child);
                else if (ch == HTMAXBUTTON || ch == HTHELP)
                    nc_track_button(child, 1);
                else if (ch == HTMINBUTTON)
                    nc_track_button(child, 2);
                else if (ch >= HTLEFT && ch <= HTBOTTOMRIGHT)
                    child_drag(child, ev, (int)ch);
            } else if (ch >= HTLEFT && ch <= HTBOTTOMRIGHT &&
                (top->style & WS_THICKFRAME))
                nc_drag_size(top, ev, (int)ch);
            else
                route_mouse(top, WM_LBUTTONDOWN, ev->x, ev->y);
        }
        break;
    }
    case WEEN_EV_MOUSE_UP:
        if (ev->button == 3) {
            route_mouse(top, WM_RBUTTONUP, ev->x, ev->y);
            break;
        }
        if (ev->button != 1)
            break;
        route_mouse(top, WM_LBUTTONUP, ev->x, ev->y);
        break;
    case WEEN_EV_MOUSE_MOVE:
        route_mouse(top, WM_MOUSEMOVE, ev->x, ev->y);
        break;
    case WEEN_EV_RESIZE:
        take_window_system_size(top, ev->x, ev->y);
        break;
    case WEEN_EV_WHEEL:
        /* win32 sends the wheel to the focused window, not the one under the
         * pointer — a control scrolls once it has been clicked */
        post_msg(g_focus ? g_focus : (HWND)top, WM_MOUSEWHEEL,
                 MAKEWPARAM(0, (WORD)(short)(ev->button * 120)),
                 MAKELPARAM((WORD)ev->x, (WORD)ev->y));
        break;
    case WEEN_EV_KEY:
        /* A lock key toggles its state, which the key-down itself already
         * carries: its handler reads the light as it now is. */
        if (ev->vk == VK_CAPITAL)
            g_locks_in ^= LOCK_CAPS;
        else if (ev->vk == VK_NUMLOCK)
            g_locks_in ^= LOCK_NUM;
        else if (ev->vk == VK_SCROLL)
            g_locks_in ^= LOCK_SCROLL;
        /* Alt with anything brings the underlines out, whether or not a menu
         * wants the key: they are what the window has been told about how it
         * is being driven, and Alt and Enter — which opens a Properties sheet
         * without going near a menu — brings them out on the machine. */
        if (ev->alt) {
            ween_menu_cues = 1;
            ween_ui_focus_cues = ween_ui_focus_kept = 1;
        }
        /* Somebody is using the keyboard, which is what a window put up from
         * here on has to know: the machine shows the underlines under the
         * mnemonics of a dialog opened by key and not of one opened by mouse,
         * and Ctrl+O is enough to count -- its Open box comes up with them.
         * The windows already on the screen keep what they had. */
        ween_last_input = WEEN_INPUT_KEY;
        /* The character rides in the high word, where win32 keeps the scan
         * code; TranslateMessage turns it into WM_CHAR.
         *
         * **The low word is the repeat count and holds 1**, which is what an
         * ordinary keystroke carries. It used to hold Shift, and bit 28 --
         * reserved in win32 -- used to hold Ctrl; both now travel with the
         * message and come back out of `GetKeyState`. Bit 29 keeps Alt
         * because that one is win32's own context code. */
        post_msg(g_focus ? g_focus : (HWND)top, WM_KEYDOWN, ev->vk,
                 (LPARAM)(ev->ch << 16) | 1 |
                     (ev->alt ? (1L << 29) : 0));
        break;
    case WEEN_EV_KEY_UP:
        /* Bits 30 and 31 say the key was down and is going up, as win32 has
         * them; Alt is no longer held once it is the key let go. */
        post_msg(g_focus ? g_focus : (HWND)top, WM_KEYUP, ev->vk,
                 (LPARAM)(1 | (1L << 30) | (1UL << 31) |
                          (ev->alt && ev->vk != VK_MENU ? (1L << 29) : 0)));
        break;
    case WEEN_EV_CLOSE:
        post_msg(top, WM_CLOSE, 0, 0);
        break;
    case WEEN_EV_END:
        g_quit = 1;
        g_quit_scripted = 1;
        break;
    case WEEN_EV_TIME: /* both are handled by the loop, before dispatch */
    case WEEN_EV_NONE:
        break;
    }
}

/* An event a nested loop decided was not its own. A menu that dismisses on a
 * press of the right button has to hand that press back: Windows delivers it,
 * which is how a right click on another file closes one menu, picks the file
 * and opens the next. It is put here rather than dispatched on the spot so
 * that the menu's loop has really finished before the window below hears it. */
static ween_event g_replay;
static int g_has_replay;

void ween_replay_event(const ween_event *ev)
{
    g_replay = *ev;
    g_has_replay = 1;
}

/* A backend event, handed to the window it belongs to. */
static void route_event(ween_event *ev)
{
    struct ween_wnd *target = g_active;
    if (ev->win) {
        for (struct ween_wnd *t = g_tops; t; t = t->next_top)
            if (t->backend_win == ev->win)
                target = t;
        if (!target)
            return;
        /* What a window is sent is not what makes it the active one. A
         * press is a person turning to it, and that does; a repaint, the
         * pointer crossing it, or a key are none of them. A key least of
         * all: it arrives at whatever window the window system thinks
         * has the keyboard, and a palette it handed the keyboard to on
         * its own account must not take the typing away from the window
         * being worked in. Where a key goes is settled here, not there. */
        if (ev->kind == WEEN_EV_MOUSE_DOWN &&
            !(target->ex_style & WS_EX_NOACTIVATE)) {
            ween_set_active(target);
            if (!g_focus || ween_top_level(g_focus) != target)
                g_focus = target;
        }
    } else {
        /* A backend that does not say which window an event was in —
         * the headless one — leaves it to be worked out from where the
         * pointer is, which is what a window system does anyway. A press
         * over a popup belongs to the popup even though the popup is not
         * the active window; that is how a menu, or a box of suggestions
         * under a field, is reached at all. */
        struct ween_wnd *over = pointer_over(target, ev);
        if (!target)
            return;
        if (over != target) {
            pump_event(over, ev);
            return;
        }
    }
    pump_event(target, ev);
}

/* What a nested loop handed back, if anything: delivered now. */
static int take_replay(void)
{
    ween_event ev = g_replay;
    struct ween_wnd *target = g_active;
    if (!g_has_replay)
        return 0;
    g_has_replay = 0;
    if (ev.win)
        for (struct ween_wnd *t = g_tops; t; t = t->next_top)
            if (t->backend_win == ev.win)
                target = t;
    if (target) {
        g_active = target;
        pump_event(target, &ev);
    }
    return 1;
}

/* A character comes out of the queue in UTF-16, and out of the A forms in
 * code page 1252. */
static void narrow_msg(LPMSG msg)
{
    if (msg && ween_msg_has_char(msg->message))
        msg->wParam = ween_narrow_char((unsigned)msg->wParam & 0xffff);
}

/* Alt pressed and let go with nothing in between asks for the menu bar; Alt
 * held over another key or a click does not: Alt and Enter is a key of the
 * program, not the menu followed by Enter.
 *
 * Set when the press of Alt reaches DefWindowProc, which is where a program
 * that wants no part of it sends it. Cleared as any press of a key or of a
 * mouse button leaves the queue, whoever takes it: a loop of the program's
 * own that swallows the press of Alt -- a menu it runs itself, which Alt
 * puts away -- leaves this clear, and the release then asks for nothing. */
static int g_alt_alone;

static void alt_alone_retrieved(const MSG *msg)
{
    switch (msg->message) {
    case WM_KEYDOWN:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_NCLBUTTONDOWN:
        g_alt_alone = 0;
        break;
    default:
        break;
    }
}

BOOL GetMessageA(LPMSG msg, HWND wnd, UINT min, UINT max)
{
    BOOL r = ween_get_message(msg, wnd, min, max);
    if (r > 0)
        narrow_msg(msg);
    return r;
}

BOOL PeekMessageA(LPMSG msg, HWND wnd, UINT min, UINT max, UINT remove)
{
    BOOL r = ween_peek_message(msg, wnd, min, max, remove);
    if (r)
        narrow_msg(msg);
    return r;
}

BOOL ween_get_message(LPMSG msg, HWND wnd, UINT min, UINT max)
{
    (void)wnd;
    (void)min;
    (void)max;
    if (!msg)
        return -1;
    /* The safe point for the windows DestroyWindow set aside: nothing is
     * inside a window procedure here. */
    reap_windows();
    for (;;) {
        if (g_qhead != g_qtail) {
            int at = g_qhead;
            *msg = g_queue[at];
            g_qhead = (g_qhead + 1) % g_qcap;
            if (msg->hwnd && msg->hwnd->destroyed)
                continue;
            /* **As of the message retrieved**, which is win32's rule and the
             * whole point of carrying it. Set after the destroyed-window skip
             * so a message nobody will handle does not leave its modifiers
             * behind. */
            g_shift_down = (g_qmods[at] & 1) != 0;
            g_ctrl_down = (g_qmods[at] & 2) != 0;
            g_alt_down = (g_qmods[at] & 4) != 0;
            g_locks = g_qmods[at] & (LOCK_CAPS | LOCK_NUM | LOCK_SCROLL);
            alt_alone_retrieved(msg);
            return TRUE;
        }
        if (g_quit) {
            memset(msg, 0, sizeof(*msg));
            msg->message = WM_QUIT;
            msg->wParam = (WPARAM)g_quit_code;
            return FALSE;
        }
        if (take_replay()) /* something a nested loop handed back */
            continue;
        /* Idle: paint (WM_PAINT is lowest priority, as in USER32), then block
         * for input. */
        ween_flush_paint();
        if (!g_tops || !ween_active_backend) {
            g_quit = 1; /* the last window closed and nothing can arrive now */
            g_quit_scripted = 0;
            continue;
        }
        ween_event ev = ween_active_backend->next_event(
            pointer_frame()->backend_win, timer_timeout());
        if (ev.kind == WEEN_EV_NONE) { /* the wait expired: a timer is due */
            fire_due_timers();
            continue;
        }
        if (ev.kind == WEEN_EV_TIME) { /* a test moved the clock forward */
            g_virtual_ms += (unsigned long)ev.x;
            fire_due_timers();
            continue;
        }
        route_event(&ev);
    }
}

/* Whether a queued message passes a PeekMessage filter: the window or any
 * of its children, or with (HWND)-1 only the messages posted to no window;
 * and a range of message numbers, both ends included, where 0 and 0 mean
 * every one. */
static int msg_passes(const MSG *m, HWND wnd, UINT min, UINT max)
{
    if (wnd == (HWND)-1) {
        if (m->hwnd)
            return 0;
    } else if (wnd) {
        struct ween_wnd *w = m->hwnd;
        while (w && w != wnd)
            w = w->parent;
        if (!w)
            return 0;
    }
    if (min || max)
        return m->message >= min && m->message <= max;
    return 1;
}

/* The first queued message that passes the filter, taken out of the ring
 * when asked to: those behind it close up, so the order of the rest is
 * kept. Messages for windows already destroyed are dropped on the way. */
static int queue_take(MSG *msg, HWND wnd, UINT min, UINT max, int remove)
{
    for (int i = g_qhead; i != g_qtail; i = (i + 1) % g_qcap) {
        int dead = g_queue[i].hwnd && g_queue[i].hwnd->destroyed;
        if (!dead && !msg_passes(&g_queue[i], wnd, min, max))
            continue;
        if (!dead) {
            *msg = g_queue[i];
            if (!remove)
                return 1;
            g_shift_down = (g_qmods[i] & 1) != 0;
            g_ctrl_down = (g_qmods[i] & 2) != 0;
            g_alt_down = (g_qmods[i] & 4) != 0;
            g_locks = g_qmods[i] & (LOCK_CAPS | LOCK_NUM | LOCK_SCROLL);
            alt_alone_retrieved(msg);
        }
        for (int j = i, k = (i + 1) % g_qcap; k != g_qtail;
             j = k, k = (k + 1) % g_qcap) {
            g_queue[j] = g_queue[k];
            g_qmods[j] = g_qmods[k];
        }
        g_qtail = (g_qtail + g_qcap - 1) % g_qcap;
        if (!dead)
            return 1;
        i = (i + g_qcap - 1) % g_qcap; /* look at what closed up into i */
    }
    return 0;
}

/* GetMessage that does not wait. What has already happened is taken in
 * first -- the backend's pending events, a due timer, a press a menu handed
 * back -- exactly as GetMessage would take it in, and then the queue is
 * looked at; if nothing in it passes the filter, waiting repaints are done
 * (Windows would hand them over as WM_PAINT at this point) and the answer
 * is 0, at once.
 *
 * Under the headless backend the scripted events are the queue, as they are
 * for GetMessage: each call takes in the next of them until something is
 * there to return. The end of the script is an empty queue here and not a
 * quit, which only GetMessage concludes from it. */
BOOL ween_peek_message(LPMSG msg, HWND wnd, UINT min, UINT max, UINT remove)
{
    int take = (remove & PM_REMOVE) != 0;
    if (!msg)
        return FALSE;
    for (;;) {
        if (queue_take(msg, wnd, min, max, take))
            return TRUE;
        /* WM_QUIT is not posted to a window: it comes out once the queue
         * has nothing else, whatever window was asked for */
        if (g_quit && ((!min && !max) || (WM_QUIT >= min && WM_QUIT <= max))) {
            memset(msg, 0, sizeof(*msg));
            msg->message = WM_QUIT;
            msg->wParam = (WPARAM)g_quit_code;
            if (take)
                g_quit = g_quit_scripted = 0;
            return TRUE;
        }
        if (take_replay())
            continue;
        if (!g_tops || !ween_active_backend)
            return FALSE;
        if (timer_timeout() == 0) {
            int before = g_qtail;
            fire_due_timers();
            if (g_qtail != before)
                continue;
        }
        ween_event ev =
            ween_active_backend->next_event(pointer_frame()->backend_win, 0);
        if (ev.kind == WEEN_EV_NONE || ev.kind == WEEN_EV_END) {
            ween_flush_paint();
            /* a paint may post, and the window it painted may want it now */
            return queue_take(msg, wnd, min, max, take);
        }
        if (ev.kind == WEEN_EV_TIME) {
            g_virtual_ms += (unsigned long)ev.x;
            fire_due_timers();
            continue;
        }
        route_event(&ev);
    }
}

/* ---- DefWindowProc --------------------------------------------------------- */

/* The keys the menu bar answers rather than whatever has the keyboard: Alt
 * or F10 arms it, Alt and a letter opens the drop-down that letter marks, and
 * once it is armed the arrows walk it and Escape puts it away. Answers 1 when
 * the menus took the key.
 *
 * Asked through WM_SYSCOMMAND with SC_KEYMENU rather than of the menu
 * directly, because an application whose menu is not the frame's -- a shell
 * keeps its bar in a rebar band -- answers that message itself.
 *
 * Both the message loop's helper and the window procedure come here, which is
 * the point: on Windows this is DefWindowProc's work, through WM_SYSKEYDOWN
 * and WM_SYSCHAR, so a program with a menu bar and nothing else gets it for
 * nothing. It used to live in IsDialogMessage alone, and a program that never
 * calls that -- Notepad does not -- could not open its own File menu. */
int ween_menu_keydown(HWND wnd, unsigned vk, LPARAM lp)
{
    HWND top = ween_top_level(wnd);
    /* the backend puts Alt in bit 29, where win32 keeps the context code,
     * and the character the key would type in the high word */
    int alt = (lp & (1L << 29)) != 0;
    unsigned ch = (unsigned)(lp >> 16) & 0xff;
    unsigned key = ch ? ch : vk;
    if (!top)
        return 0;
    if (vk == VK_MENU) {
        /* A bar already armed is put away at once, as on Windows. Otherwise
         * the press only starts the wait: the release asks for the bar, if
         * nothing else was pressed meanwhile (ween_menu_keyup). */
        if (ween_menu_armed())
            return SendMessageA(top, WM_SYSCOMMAND, SC_KEYMENU, 0) == 0;
        g_alt_alone = 1;
        return 0;
    }
    if (vk == VK_F10)
        return SendMessageA(top, WM_SYSCOMMAND, SC_KEYMENU, 0) == 0;
    if (!alt && ween_menu_armed()) {
        if (ween_menu_armed_key(top, vk))
            return 1;
        if (ween_menu_key(top, 0, key))
            return 1;
    }
    if (alt)
        return SendMessageA(top, WM_SYSCOMMAND, SC_KEYMENU, (LPARAM)key) == 0;
    return 0;
}

/* The release of a key, for the menu bar: Alt let go with nothing pressed
 * since it went down asks for the bar, as DefWindowProc does on Windows with
 * WM_SYSKEYUP. Answers 1 when the menus took it. */
int ween_menu_keyup(HWND wnd, unsigned vk)
{
    HWND top = ween_top_level(wnd);
    if (vk != VK_MENU || !g_alt_alone || !top)
        return 0;
    g_alt_alone = 0;
    return SendMessageA(top, WM_SYSCOMMAND, SC_KEYMENU, 0) == 0;
}

/* The brush a scroll bar's track is filled with when its parent does not
 * choose: the one-pixel checker of Windows, in face and highlight. */
HBRUSH ween_halftone_brush(void)
{
    static ween_gdiobj brush = { .kind = WEEN_OBJ_BRUSH, .is_pattern = 1,
                                 .is_mono = 1, .is_static = 1 };
    if (!brush.pattern[1])
        for (int i = 0; i < 64; i++)
            brush.pattern[i] = ((i / 8 + i % 8) & 1) ? WEEN_WHITE : WEEN_BLACK;
    return &brush;
}

LRESULT DefWindowProcA(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_MOUSEACTIVATE:
        /* A child passes the question to its parent and gives the answer of
         * the first window that has one. A window with none activates and
         * keeps the press, except on a caption, whose press the frame tracks
         * (tools/vm/mactprobe.txt: hit tests 1 and 2 measured). */
        if (wnd->parent) {
            LRESULT r = SendMessageA(wnd->parent, msg, wp, lp);
            if (r)
                return r;
        }
        return LOWORD(lp) == HTCAPTION ? MA_NOACTIVATE : MA_ACTIVATE;
    case WM_CTLCOLORSCROLLBAR:
        /* As Windows answers it when the highlight is the window colour:
         * the checker, face on the pixels of the brush origin's parity and
         * highlight on the others. */
        SetTextColor((HDC)wp, GetSysColor(COLOR_BTNFACE));
        SetBkColor((HDC)wp, GetSysColor(COLOR_BTNHIGHLIGHT));
        return (LRESULT)ween_halftone_brush();
    case WM_KEYDOWN:
        /* Alt, F10 and Alt+letter belong to the menu bar wherever they are
         * pressed, which is why they are answered here rather than by
         * whatever has the keyboard. A window with no menu takes none of
         * them and the key goes on as before. */
        if (ween_menu_keydown(wnd, (unsigned)wp, lp))
            return 0;
        return 0;
    case WM_KEYUP:
        ween_menu_keyup(wnd, (unsigned)wp);
        return 0;
    case WM_TIMER:
        /* The repeat behind a held scroll-bar arrow. Windows runs this on a
         * timer of its own that the application never sees; here it arrives
         * as a WM_TIMER the application has passed on, which is the same
         * thing as long as it does pass it on. */
        if (wp == (WPARAM)WEEN_SB_TIMER_ID)
            return ween_wnd_sb_timer(wnd);
        return 0;
    case WM_RBUTTONUP: {
        /* What asks for a context menu, carrying the point in desktop
         * coordinates the way TrackPopupMenu wants it. A control that does
         * not handle it passes it up, so the window gets asked in the end. */
        POINT pt;
        pt.x = GET_X_LPARAM(lp);
        pt.y = GET_Y_LPARAM(lp);
        ClientToScreen(wnd, &pt);
        return SendMessageA(wnd, WM_CONTEXTMENU, (WPARAM)wnd,
                            MAKELPARAM((WORD)pt.x, (WORD)pt.y));
    }
    case WM_CONTEXTMENU:
        /* Unhandled here means the parent is asked, which is how a control
         * inside a window comes to show the window's menu. */
        if (wnd->parent)
            return SendMessageA(wnd->parent, WM_CONTEXTMENU, wp, lp);
        return 0;
    case WM_CHANGEUISTATE: {
        /* An application saying the cues should show or stop showing. Windows
         * keeps this per window and passes it down the tree; ween32 keeps one
         * for the process, which is as much as one keyboard can mean. */
        UINT action = LOWORD(wp), flags = HIWORD(wp);
        int show = action == UIS_CLEAR; /* the flags name what is hidden */
        if (action == UIS_INITIALIZE) {
            ween_ui_initialize();
            ween_damage_all(wnd);
            InvalidateRect(ween_top_level(wnd), NULL, FALSE);
            return 0;
        }
        if (flags & UISF_HIDEACCEL)
            ween_menu_cues = show;
        if (flags & UISF_HIDEFOCUS)
            ween_ui_focus_cues = ween_ui_focus_kept = show;
        ween_damage_all(wnd);
        InvalidateRect(ween_top_level(wnd), NULL, FALSE);
        return 0;
    }
    case WM_SETFONT:
        /* The font a control draws with. An application makes one and hands
         * it to everything it creates, which is how a window comes to be in
         * one face rather than whatever each control thought of. */
        if (wp) {
            const ween_gdiobj *o = (const ween_gdiobj *)wp;
            if (o->kind == WEEN_OBJ_FONT && o->font)
                wnd->font = o->font;
        } else {
            wnd->font = ween_gui_font();
        }
        if (LOWORD(lp))
            InvalidateRect(wnd, NULL, TRUE);
        return 0;
    case WM_QUERYUISTATE:
        /* What is hidden, not what is shown — the flags are named for what
         * they take away. An application drawing its own labels asks this to
         * know whether to underline the mnemonics. */
        return (ween_menu_cues ? 0 : UISF_HIDEACCEL) |
               (ween_ui_focus_cues ? 0 : UISF_HIDEFOCUS);
    case WM_SETICON: {
        /* One icon, not win32's small-and-large pair: the caption is the only
         * place ween32 draws one, and it wants the small one. */
        HICON was = wnd->icon;
        wnd->icon = (HICON)lp;
        ween_damage_all(wnd);
        return (LRESULT)(INT_PTR)was;
    }
    case WM_GETICON:
        return (LRESULT)(INT_PTR)wnd->icon;
    case WM_NEXTDLGCTL: {
        /* wParam is the control to focus when lParam says so, otherwise a
         * direction: 0 forward, non-zero back. win32 handles this in the
         * dialog procedure only; ween32 answers it from any window, for the
         * same reason IsDialogMessageA works on any window — a window with
         * controls in it wants the dialog keyboard whether or not it is one. */
        HWND next = lp ? (HWND)wp : ween_tab_next(wnd, ween_focus_get(), !wp);
        if (next)
            SetFocus(next);
        return 0;
    }
    case WM_NCHITTEST: {
        if (!ween_has_caption(wnd))
            return HTCLIENT;
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        /* the point comes on the screen: first into the top-level window,
         * then into this one */
        {
            int ox = 0, oy = 0;
            ween_window_origin(ween_top_level(wnd), &ox, &oy);
            x -= ox;
            y -= oy;
        }
        if (wnd->parent) {
            int bx, by;
            ween_window_pos(wnd, &bx, &by);
            x -= bx;
            y -= by;
        }
        RECT c = nc_button_rect(wnd, 0);
        /* the buttons come with the system menu: a caption without it has
         * none to press */
        int buttons = (wnd->style & WS_SYSMENU) != 0;
        if (buttons && x >= c.left && x < c.right && y >= c.top &&
            y < c.bottom)
            return HTCLOSE;
        if (buttons && (nc_has_max(wnd) || nc_has_help(wnd))) {
            c = nc_button_rect(wnd, 1);
            if (x >= c.left && x < c.right && y >= c.top && y < c.bottom)
                return nc_has_max(wnd) ? HTMAXBUTTON : HTHELP;
        }
        if (buttons && nc_has_min(wnd)) {
            c = nc_button_rect(wnd, 2);
            if (x >= c.left && x < c.right && y >= c.top && y < c.bottom)
                return HTMINBUTTON;
        }
        int frame = ween_frame_width(wnd);
        /* The icon of a child is the button of its system menu. A window
         * of its own keeps its icon as a part of the caption: its system
         * menu is the window system's, which this library does not draw. */
        if (wnd->parent && wnd->icon && (wnd->style & WS_SYSMENU) &&
            !(wnd->ex_style & WS_EX_TOOLWINDOW)) {
            int side = ween_ncm(16);
            int ix = frame + ween_ncm(2);
            int iy = frame + (ween_caption_height(wnd) - side) / 2;
            if (x >= ix && x < ix + side && y >= iy && y < iy + side)
                return HTSYSMENU;
        }
        if ((wnd->style & WS_THICKFRAME) && !wnd->maximized &&
            !wnd->minimized) {
            /* the sizing border, corners first; a maximised window has
             * none to pull, nor has an icon */
            int r = x >= wnd->w - frame, l = x < frame;
            int b = y >= wnd->h - frame, t = y < frame;
            if (b && r)
                return HTBOTTOMRIGHT;
            if (b && l)
                return HTBOTTOMLEFT;
            if (t && r)
                return HTTOPRIGHT;
            if (t && l)
                return HTTOPLEFT;
            if (l)
                return HTLEFT;
            if (r)
                return HTRIGHT;
            if (t)
                return HTTOP;
            if (b)
                return HTBOTTOM;
        }
        if (wnd->menu &&
            y >= frame + ween_caption_height(wnd) &&
            y < frame + ween_caption_height(wnd) + ween_ncm(WEEN_NC_MENU) &&
            x >= frame && x < wnd->w - frame)
            return HTMENU;
        if (y < frame + ween_caption_height(wnd) && y >= frame && x >= frame &&
            x < wnd->w - frame)
            return HTCAPTION;
        if (caption_client_edge(wnd)) {
            /* the sunken edge round the client area is nobody's to press */
            int cox, coy, edge = caption_client_edge(wnd);
            own_client_origin(wnd, &cox, &coy);
            if (x >= frame && x < wnd->w - frame && y >= coy - edge &&
                y < wnd->h - frame &&
                (x < cox || y < coy || x >= wnd->w - frame - edge ||
                 y >= wnd->h - frame - edge))
                return HTBORDER;
        }
        return HTCLIENT;
    }

    case WM_NCPAINT: {
        if (wnd->parent && !ween_has_caption(wnd)) {
            /* a child's frame: its border, sunken edge and scroll bars */
            ween_paint_border(wnd);
            ween_wnd_sb_paint(wnd);
            return 0;
        }
        /* A top-level window draws its frame at the corner of its own
         * surface; a child with a caption draws the same frame where it
         * stands on the surface of its top-level window. */
        ween_surface *s = &ween_top_level(wnd)->surface;
        int bx = 0, by = 0;
        if (wnd->parent)
            ween_window_pos(wnd, &bx, &by);
        if (has_flat_border(wnd)) {
            /* one line of COLOR_WINDOWFRAME and nothing else; what is inside
             * it is the client area's own business */
            ween_surface_fill(s, 0, 0, wnd->w, 1, WEEN_BLACK);
            ween_surface_fill(s, 0, wnd->h - 1, wnd->w, 1, WEEN_BLACK);
            ween_surface_fill(s, 0, 0, 1, wnd->h, WEEN_BLACK);
            ween_surface_fill(s, wnd->w - 1, 0, 1, wnd->h, WEEN_BLACK);
            return 0;
        }
        /* Raised frame + face border. Only the band outside the client
         * area: what is inside it belongs to the window and is filled with
         * its class's brush before its WM_PAINT, so clearing the whole
         * surface here painted a hundred and ten thousand pixels a frame
         * that were painted again immediately. */
        {
            int cox, coy;
            RECT cr;
            own_client_origin(wnd, &cox, &coy);
            GetClientRect(wnd, &cr);
            ween_surface_fill(s, bx, by, wnd->w, coy, WEEN_FACE);
            ween_surface_fill(s, bx, by + coy + cr.bottom, wnd->w,
                              wnd->h - coy - cr.bottom, WEEN_FACE);
            ween_surface_fill(s, bx, by + coy, cox, cr.bottom, WEEN_FACE);
            ween_surface_fill(s, bx + cox + cr.right, by + coy,
                              wnd->w - cox - cr.right, cr.bottom, WEEN_FACE);
        }
        /* A window frame is the plain EDGE_RAISED: its outer line is
         * COLOR_3DLIGHT (face), the white one sits inside it. */
        ween_classic_edge(s, bx, by, wnd->w, wnd->h, EDGE_RAISED, BF_RECT,
                          NULL);
        if (!ween_has_caption(wnd))
            return 0;
        if (caption_client_edge(wnd)) {
            /* the sunken edge round the client area and the window's own
             * scroll bars */
            int cox, coy, f = ween_frame_width(wnd);
            int edge = caption_client_edge(wnd);
            own_client_origin(wnd, &cox, &coy);
            ween_classic_edge(s, bx + cox - edge, by + coy - edge,
                              wnd->w - f - cox + edge, wnd->h - f - coy + edge,
                              EDGE_SUNKEN, BF_RECT, NULL);
        }
        /* caption gradient + title (bold, as Win2k captions were) + close */
        int frame = ween_frame_width(wnd);
        int cap = ween_caption_height(wnd);
        /* the gradient holds its end colours behind the icon and the
         * buttons; see ween_classic_caption */
        /* What the gradient holds its start colour across. Two past the
         * icon when there is one to draw: the machine's ramp starts there,
         * and starting it at the icon's edge puts every step two columns
         * early. A window that reserves the room without drawing anything
         * gets the room alone. */
        /* Room for the small icon. A window with a system menu keeps it
         * whether or not it has one of its own, because it would show the
         * default; a dialog has no system-menu icon at all, so its title
         * starts hard left and its gradient starts there — which is where
         * the machine's Folder Options has it. */
        /* A tool window's caption holds its title and its close box and
         * nothing else — no icon, and no room kept for one. */
        /* The icon is the button of the system menu: a child without
         * WS_SYSMENU has none, whatever its class says. (A top-level window
         * keeps the one it was given: not measured without the style.) */
        int shows_icon = !(wnd->ex_style & WS_EX_TOOLWINDOW) &&
                         ((wnd->icon &&
                           (!wnd->parent || (wnd->style & WS_SYSMENU))) ||
                          ((wnd->style & WS_SYSMENU) && !wnd->is_dialog));
        /* The room the icon takes and the two columns past it, which is
         * where the ramp begins -- eighteen at 96 dpi, whether or not this
         * window has an icon of its own. Both cases are measured:
         * `caption-400-machine.png` and its neighbours are WordPad, which
         * has one, and `caption-460-noicon-machine.png` is ctlprobe's own
         * window, whose class icon is NULL. Their ramps hold the same
         * eighteen columns -- because the machine puts its own default icon
         * in that room rather than leaving it empty, which is a thing this
         * library does not do yet: see docs/testing.md. */
        int icon_w = shows_icon ? ween_ncm(WEEN_NC_SMICON) + ween_ncm(2) : 0;
        /* The gradient stops short of every caption button, not just the
         * close one: on the machine it has reached its end colour three
         * pixels before the leftmost of the three. A caption with only a
         * close box keeps a single button's width, which is what both
         * reference renders show and what the machine has not been measured
         * with. */
        /* The gradient stops short of the buttons. Where exactly depends on
         * which they are: before the group of minimise, maximise and close it
         * leaves two pixels of caption, and against a question mark it stops
         * at its very edge. Both are measured — the first off the reference
         * render, the second off the machine's Folder Options. */
        int nbtn = 1 + (nc_has_min(wnd) ? 1 : 0) + (nc_has_max(wnd) ? 1 : 0) +
                   (nc_has_help(wnd) ? 1 : 0);
        RECT lb = nc_button_rect(wnd, nbtn - 1);
        /* A tool window's ramp stops at the close box's very edge too: its
         * caption has no room to spare and the machine's leaves none. */
        int flush = nc_has_help(wnd) || (wnd->ex_style & WS_EX_TOOLWINDOW);
        /* A caption without WS_SYSMENU has no button at all, and its ramp
         * runs to its end (an inactive workbook window of Excel, measured
         * on its icons: p6-icons-8.png of Exzel). */
        int buttons_w = !(wnd->style & WS_SYSMENU)
                            ? 0
                            : wnd->w - frame -
                                  (lb.left - (flush ? 0 : ween_ncm(2)));
        /* Whether this is the window the keyboard belongs to: the active one
         * itself, or something it owns — a palette floating over its own
         * window is drawn active with it, the way the machine draws one. */
        /* A child is drawn as its top-level window is, until the window of
         * documents it is in says which of its children is the active one. */
        struct ween_wnd *self = ween_top_level(wnd);
        int active = (self == g_active ||
                      (g_active && ween_top_level(g_active) == self)) &&
                     ween_mdi_caption_active(wnd);
        ween_classic_caption(s, bx + frame, by + frame, wnd->w - 2 * frame,
                             cap - 1,
                             icon_w, buttons_w, active);
        /* The gradient already holds its start colour across icon_w; this is
         * what goes there. A window without one keeps its title hard left,
         * which is where a window without a system menu wants it anyway. */
        int title_x = bx + frame + ween_ncm(2);
        if (wnd->icon && icon_w) {
            struct ween_dc idc;
            int side = ween_ncm(16);
            memset(&idc, 0, sizeof(idc));
            idc.s = s;
            idc.org_x = bx;
            idc.org_y = by;
            idc.clip_w = wnd->w;
            idc.clip_h = wnd->h;
            /* centred in the caption, the odd pixel going above it */
            /* centred in the caption, the odd pixel going below it — which
             * is where the machine's sits */
            DrawIconEx(&idc, frame + ween_ncm(2), frame + (cap - side) / 2,
                       wnd->icon, side, side, 0, NULL, DI_NORMAL);
            title_x = bx + frame + ween_ncm(2) + side + ween_ncm(2);
        }
        const ween_strike *f = ween_gui_font_bold();
        if (f) {
            /* Centred in the caption, the odd pixel going below the
             * title rather than above it: a nineteen-pixel caption comes out
             * the same either way, a tool window's sixteen does not, and the
             * machine's sits low. */
            int ty = by + frame + (cap - (f->ascent - f->descent) + 1) / 2 - 1;
            ween_color c = active ? WEEN_CAP_TEXT : WEEN_CAP_INACT_TEXT;
            if (wnd->wtext)
                ween_strike_draw_w(f, s, title_x, ty, wnd->wtext,
                                   ween_wide_len(wnd->wtext), c);
            else
                ween_strike_draw(f, s, title_x, ty, wnd->text,
                                 (int)strlen(wnd->text), c);
        }
        if (wnd->style & WS_SYSMENU) {
            struct ween_dc dc;
            RECT c;
            memset(&dc, 0, sizeof(dc));
            dc.s = s;
            dc.org_x = bx;
            dc.org_y = by;
            dc.clip_w = wnd->w;
            dc.clip_h = wnd->h;
            c = nc_button_rect(wnd, 0);
            DrawFrameControl(&dc, &c, DFC_CAPTION,
                             DFCS_CAPTIONCLOSE |
                                 (wnd->nc_close_pressed ? DFCS_PUSHED : 0));
            if (nc_has_help(wnd)) {
                c = nc_button_rect(wnd, 1);
                DrawFrameControl(&dc, &c, DFC_CAPTION,
                                 DFCS_CAPTIONHELP |
                                     (wnd->nc_button_pressed == 1 ? DFCS_PUSHED
                                                                  : 0));
            }
            if (nc_has_max(wnd)) {
                c = nc_button_rect(wnd, 1);
                DrawFrameControl(&dc, &c, DFC_CAPTION,
                                 (nc_has_help(wnd)
                                      ? DFCS_CAPTIONHELP
                                      : wnd->maximized ? DFCS_CAPTIONRESTORE
                                                       : DFCS_CAPTIONMAX) |
                                     (wnd->nc_button_pressed == 1 ? DFCS_PUSHED
                                                                  : 0));
            }
            if (nc_has_min(wnd)) {
                c = nc_button_rect(wnd, 2);
                DrawFrameControl(&dc, &c, DFC_CAPTION,
                                 (wnd->minimized ? DFCS_CAPTIONRESTORE
                                                 : DFCS_CAPTIONMIN) |
                                     (wnd->nc_button_pressed == 2 ? DFCS_PUSHED
                                                                  : 0));
            }
        }
        if (wnd->parent)
            ween_wnd_sb_paint(wnd);
        if (wnd->menu) { /* between caption and client */
            const ween_strike *mf = ween_gui_font();
            int bar_w = wnd->w - 2 * frame;
            ween_menu_layout_bar(wnd->menu, mf, bar_w);
            ween_menu_draw_bar(wnd->menu, s, bx + frame, by + frame + cap,
                               bar_w, mf,
                               wnd->menu_hot);
        }
        return 0;
    }

    case WM_SYSCOMMAND:
        switch (wp & 0xfff0) {
        case SC_KEYMENU:
            /* Alt, F10, or Alt and a letter: the keyboard is asking for the
             * menu. An application whose menu is not the frame's — a shell
             * keeps its in a rebar band — answers this itself and puts its
             * own bar under the keyboard; what is left here is the frame's
             * own menu bar. */
            /* zero means it was used, as a window proc says of anything it
             * has handled: the caller falls back to a control's own mnemonic
             * only when the menus wanted none of it */
            return ween_menu_key(wnd, lp ? 0 : VK_MENU, (unsigned)lp) ? 0 : 1;
        case SC_MOVE:
        case SC_SIZE:
            /* by the keyboard, for a child with a caption; a top-level
             * window is moved and sized by the window system */
            if (wnd->parent && ween_has_caption(wnd) && !wnd->maximized)
                child_key_track(wnd, (wp & 0xfff0) == SC_SIZE);
            return 0;
        case SC_MAXIMIZE:
            ween_maximize(wnd);
            return 0;
        case SC_RESTORE:
            ween_restore(wnd);
            return 0;
        case SC_MINIMIZE:
            /* Nothing to minimise a window of its own into: there is no
             * taskbar, and hiding the window would strand it. The app hears
             * the command and can do what it likes with it. A child becomes
             * an icon in its parent. */
            ween_minimize(wnd);
            return 0;
        case SC_CLOSE:
            SendMessageA(wnd, WM_CLOSE, 0, 0);
            return 0;
        default:
            return 0;
        }
    case WM_CLOSE:
        DestroyWindow(wnd);
        return 0;
    case WM_NCACTIVATE:
        /* the caption is drawn again, active or not; TRUE lets the change
         * go on */
        InvalidateRect(wnd, NULL, TRUE);
        return TRUE;

    case WM_SETTEXT:
        /* A window keeps the text it is sent, as DefWindowProc does in
         * Windows: a control that hands WM_SETTEXT on to a child it holds
         * sets the child's text. SetWindowTextA has stored it already; the
         * window's own copy is not copied onto itself. */
        if ((const char *)lp != wnd->text && !ween_wnd_set_text(wnd, (const char *)lp))
            return FALSE;
        ween_damage_all(wnd);
        return TRUE;
    case WM_GETTEXT: {
        /* the window's own copy, which is what every window that keeps one
         * answers with; a control that keeps its text somewhere else -- a
         * combo box in its field -- handles this itself */
        char *out = (char *)lp;
        int max = (int)wp;
        int n;
        if (!out || max <= 0)
            return 0;
        n = (int)strlen(wnd->text);
        if (n >= max)
            n = max - 1;
        memcpy(out, wnd->text, (size_t)n);
        out[n] = 0;
        return n;
    }
    case WM_GETTEXTLENGTH:
        return (LRESULT)strlen(wnd->text);
    case WM_GETFONT:
        return (LRESULT)GetStockObject(DEFAULT_GUI_FONT);

    default:
        return 0;
    }
}

/* ---- built-in BUTTON class --------------------------------------------------
 *
 * Ports of Wine's button.c: PB_Paint for push buttons, CB_Paint for check
 * boxes and radio buttons, GB_Paint for group boxes. The layout arithmetic is
 * theirs verbatim, because it is what puts every pixel where win32 puts it. */

static UINT button_type(const struct ween_wnd *w)
{
    return (UINT)(w->style & BS_TYPEMASK);
}

/* A disabled label is embossed: the text again in the highlight colour, one
 * pixel down and right, with grey over it. */
static void button_label(HWND wnd, HDC dc, RECT *r, UINT fmt)
{
    /* The line under a mnemonic keeps the same company a menu's does: out of
     * sight until Alt has been pressed. A control is not a menu, but the
     * state is one state — UISF_HIDEACCEL covers both. */
    if (!ween_menu_cues)
        fmt |= DT_HIDEPREFIX;
    if (wnd->style & WS_DISABLED) {
        RECT sh = *r;
        sh.left++;
        sh.top++;
        sh.right++;
        sh.bottom++;
        SetTextColor(dc, GetSysColor(COLOR_BTNHIGHLIGHT));
        DrawTextA(dc, wnd->text, -1, &sh, fmt);
        SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
    } else {
        SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    }
    DrawTextA(dc, wnd->text, -1, r, fmt);
}

/* The cell a label is centred within: the strike's, not the outline's. */
/* How wide a control's label draws: what is between the '&' markers, which
 * are what tells a letter to be underlined rather than characters to draw. */
static int label_width(const struct ween_wnd *w)
{
    const ween_strike *f = w->font ? w->font : ween_gui_font();
    int tw = 0;
    if (!f || !w->text)
        return 0;
    for (const char *p = w->text; *p; p++) {
        if (*p == '&') {
            if (p[1] == '&')
                p++; /* a literal one: drawn, so measured */
            else
                continue;
        }
        /* what the glyphs take, which is what the rectangle round them is
         * measured off: the machine's Properties page draws "Read-only" its
         * forty-nine wide and the focus rectangle one pixel either side */
        tw += ween_strike_char_advance(f, (unsigned char)*p);
    }
    return tw;
}

/* How tall a line of text is: the ascent, the descent, and the row that
 * separates one line from the next. It is what the machine centres a button's
 * label by — not the strike's own cell, which is a row taller than this in the
 * dialog face and a row shorter in the shell's, and either would put a label a
 * pixel out of where the machine has it. */
static int label_line(const ween_strike *f)
{
    return f ? f->ascent - f->descent + 1 : 14;
}

static int label_height(const struct ween_wnd *w)
{
    const ween_strike *f = w->font ? w->font : ween_gui_font();
    if (!f)
        return 13;
    return f->cell_h ? f->cell_h : f->ascent - f->descent;
}

/* Whether a push button wears the black ring. The one the template marked
 * wears it until the keyboard reaches another: in win32 the focus takes the
 * default with it, so a dialog whose focus is on a page's button draws the
 * ring there and not around OK — which is what the machine's Folder Options
 * shows. Enter follows the same rule; see ween_dialog_key. */
/* Whether a window is a push button — which has to be asked of its class as
 * well as its style, since BS_PUSHBUTTON is zero and every other control's
 * style has those bits clear too. */
static int is_push_button(const struct ween_wnd *w)
{
    UINT kind;
    if (!w || !w->cls || !w->cls->name || strcmp(w->cls->name, "BUTTON"))
        return 0;
    kind = button_type(w);
    return kind == BS_PUSHBUTTON || kind == BS_DEFPUSHBUTTON;
}

int ween_button_is_default(const struct ween_wnd *w)
{
    HWND focus = ween_focus_get();
    if (!is_push_button(w))
        return 0;
    if (focus == w)
        return 1;
    if (focus && is_push_button(focus) &&
        ween_top_level(focus) == ween_top_level((struct ween_wnd *)w))
        return 0; /* another button has it */
    return button_type(w) == BS_DEFPUSHBUTTON;
}

static void pb_paint(HWND wnd, HDC dc, const PAINTSTRUCT *ps)
{
    RECT r = ps->rcPaint;
    if (ween_button_is_default(wnd)) {
        /* the default ring: 1px black outline, button inset within */
        struct ween_wnd *top = ween_top_level(wnd);
        int ox, oy;
        ween_client_origin(wnd, &ox, &oy);
        ween_surface_rect(&top->surface, ox, oy, wnd->w, wnd->h, WEEN_BLACK);
        r.left += 1;
        r.top += 1;
        r.right -= 1;
        r.bottom -= 1;
    }
    FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
    DrawEdge(dc, &r, wnd->pressed ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | BF_SOFT);
    RECT tr = r;
    const ween_strike *f = wnd->font ? wnd->font : ween_gui_font();
    int lh = label_line(f);
    if (wnd->pressed) {
        tr.left += 1;
        tr.top += 1;
        tr.right += 1;
        tr.bottom += 1;
    }
    /* The label sits in a line of its own, centred in the button: placed
     * rather than centred again, since a strike's cell is not the line. */
    tr.top += ((tr.bottom - tr.top) - lh) / 2;
    tr.bottom = tr.top + lh;
    button_label(wnd, dc, &tr, DT_CENTER | DT_SINGLELINE);
    if (ween_focus_get() == wnd && !(wnd->style & WS_DISABLED) &&
        ween_ui_focus_cues) {
        /* Wine's PB_Paint: the focus rectangle is the face, inset past the
         * bevel — how a keyboard user sees where they are; not while the
         * focus cues are hidden (UISF_HIDEFOCUS), as after the mouse. */
        struct ween_wnd *top = ween_top_level(wnd);
        int ox, oy;
        ween_client_origin(wnd, &ox, &oy);
        int in = ween_button_is_default(wnd) ? 4 : 3;
        ween_surface_focus_rect_in(&top->surface, ox + in, oy + in,
                                   wnd->w - 2 * in, wnd->h - 2 * in,
                                   (ox + oy) & 1, WEEN_BLACK);
    }
}

/* Wine's CB_Paint: a 13px box (at 96 dpi) on the left, the label beside it
 * half a '0' further right. */
static void cb_paint(HWND wnd, HDC dc, const PAINTSTRUCT *ps)
{
    const ween_strike *f = wnd->font ? wnd->font : ween_gui_font();
    RECT client = ps->rcPaint, rbox = client, rtext = client;
    int box = MulDiv(12, ween_render_dpi(), 96) + 1;
    int offset = f ? ween_strike_char_advance(f, '0') / 2 : 3;
    /* An option button's circle is drawn one column inside its control and
     * on its top row; a tick box's box is drawn on the control's own corner.
     * Both labels start in the same place, measured from the control -- the
     * machine's Folder Options looked as though a tick box kept one more
     * column only because the circle had moved.
     *
     * Windows' own rectangles say so, in two dialogs at once. Asked with
     * GetWindowRect inside the guest (tools/vm/probe.c), Folder Options
     * General has its `Use Windows classic desktop' button at x=245 and its
     * circle's leftmost pixel is 246; Notepad's Find box has `&Up' at 307
     * and `&Down' at 347 -- dialog units 111 and 138 -- with circles at 308
     * and 348. The tick box in the same Find box is at 146 and its box's
     * leftmost pixel is 146. */
    int radio = button_type(wnd) == BS_RADIOBUTTON ||
                button_type(wnd) == BS_AUTORADIOBUTTON;
    int lh = label_line(f), delta;
    UINT flags;

    FillRect(dc, &client, GetSysColorBrush(COLOR_BTNFACE));

    rtext.left += box + offset + 1;
    rbox.left += radio;
    rbox.right = rbox.left + box;

    /* the label is vertically centred, and the box follows it */
    rtext.top = client.top + ((client.bottom - client.top) - lh) / 2;
    rtext.bottom = rtext.top + lh;
    rbox.top = rtext.top;
    rbox.bottom = rtext.bottom;
    delta = (rbox.bottom - rbox.top) - box;
    if (delta > 0) {
        rbox.bottom -= delta / 2 + 1;
        rbox.top = rbox.bottom - box;
    } else if (delta < 0) {
        rbox.top -= -delta / 2 + 1;
        rbox.bottom = rbox.top + box;
    }

    if (button_type(wnd) == BS_RADIOBUTTON ||
        button_type(wnd) == BS_AUTORADIOBUTTON)
        flags = DFCS_BUTTONRADIO;
    else if (wnd->check == BST_INDETERMINATE)
        flags = DFCS_BUTTON3STATE;
    else
        flags = DFCS_BUTTONCHECK;
    if (wnd->check == BST_CHECKED || wnd->check == BST_INDETERMINATE)
        flags |= DFCS_CHECKED;
    if (wnd->pressed)
        flags |= DFCS_PUSHED;
    if (wnd->style & WS_DISABLED)
        flags |= DFCS_INACTIVE;
    DrawFrameControl(dc, &rbox, DFC_BUTTON, flags);

    /* Wine's BUTTON_CalcLabelRect shifts a side-aligned label one pixel away
     * from its edge, to leave room for the focus rectangle. */
    rtext.left++;
    rtext.right++;
    button_label(wnd, dc, &rtext, DT_LEFT | DT_SINGLELINE);
    if (ween_focus_get() == wnd && !(wnd->style & WS_DISABLED) &&
        ween_ui_focus_cues) {
        /* Not while the focus cues are hidden (UISF_HIDEFOCUS), as a push
         * button: Office's Save Options, opened from a menu, shows its
         * focused check box without one.
         * The rectangle goes round the label, not the box, and not round the
         * control either: the label's own rectangle with a pixel of margin
         * on every side. On a control sixteen pixels tall the two readings
         * agree, which is why the Folder Options pages could not tell them
         * apart; the machine's Find box can, because its option buttons are
         * twenty pixels tall and the rectangle round "Down" is sixteen —
         * rows 86 to 101 of a control that runs 84 to 103. The marker in
         * "Use Windows &classic desktop" is not measured: it is not drawn
         * either. */
        struct ween_wnd *top = ween_top_level(wnd);
        int tw = label_width(wnd);
        int fy = rtext.top - 1, fh = lh + 2;
        int ox, oy;
        /* ...and it stops at the control's own edge. A label's rectangle is
         * the text's height with a pixel round it, which is two rows more
         * than a thirteen-pixel option button has got: asked for those rows
         * the library drew them outside the control, where the page's own
         * paint took them straight back and left the two upright sides of a
         * rectangle with no top and no bottom -- 142 pixels of Folder
         * Options General. The machine's rectangle round "Use Windows
         * classic desktop" is the control's thirteen rows exactly, and the
         * one round Find's "Down" is sixteen inside a control of twenty. One
         * rule gives both: the label's rectangle, clipped to the control. */
        if (fy < client.top) {
            fh -= client.top - fy;
            fy = client.top;
        }
        if (fy + fh > client.bottom)
            fh = client.bottom - fy;
        ween_client_origin(wnd, &ox, &oy);
        ween_surface_focus_rect_in(&top->surface, ox + rtext.left - 1,
                                   oy + fy, tw + 2, fh,
                                   (ox + oy) & 1, WEEN_BLACK);
    }
}

/* Wine's GB_Paint: an etched frame starting half a text height down, with the
 * label punched out of it. */
static void gb_paint(HWND wnd, HDC dc, const PAINTSTRUCT *ps)
{
    const ween_strike *f = wnd->font ? wnd->font : ween_gui_font();
    /* **The control's own rectangle, not the damage.** This read
     * `ps->rcPaint`, which `BeginPaint` narrows to whatever needs painting,
     * so a group box asked to repaint part of itself drew its etched frame
     * around that part -- a line down its own middle. Every capture we own is
     * a full repaint, where the two rectangles are equal, which is why
     * nothing had ever seen it. */
    RECT client, frame, r;
    int lh = label_height(wnd);
    int tw = f ? ween_strike_text_extent(f, wnd->text, (int)strlen(wnd->text)) : 0;

    (void)ps;
    GetClientRect(wnd, &client);
    frame = client;
    frame.top += lh / 2 - 1;
    DrawEdge(dc, &frame, EDGE_ETCHED, BF_RECT);

    if (!wnd->text[0])
        return;
    r = client;
    /* The label sits eight in, not seven: the machine's group boxes have it
     * there and wine's have it a pixel to the left. */
    r.left += 8;
    r.right -= 7;
    r.top -= 1;
    r.bottom += 1;
    r.left++; /* the DT_LEFT / DT_TOP nudge, as in CalcLabelRect */
    r.right++;
    r.top++;
    r.bottom = r.top + lh;
    r.right = r.left + tw;
    /* Two pixels of margin either side of the label and one below, so the
     * frame is erased: on the machine's Find box the top of the Direction
     * frame stops at 170 and starts again at 217 for a label whose ink runs
     * 174 to 214, which is the label's rectangle and two more each way. */
    r.left -= 2;
    r.right += 2;
    r.bottom++;
    FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
    r.left += 2;
    r.right -= 2;
    r.bottom--;
    button_label(wnd, dc, &r, DT_LEFT | DT_SINGLELINE);
}

/* An auto button toggles on click; an auto radio also clears its group. */
static void button_click(HWND wnd)
{
    switch (button_type(wnd)) {
    case BS_AUTOCHECKBOX:
        wnd->check = wnd->check == BST_CHECKED ? BST_UNCHECKED : BST_CHECKED;
        break;
    case BS_AUTO3STATE:
        wnd->check = wnd->check == BST_UNCHECKED     ? BST_CHECKED
                     : wnd->check == BST_CHECKED     ? BST_INDETERMINATE
                                                     : BST_UNCHECKED;
        break;
    case BS_AUTORADIOBUTTON:
        if (wnd->parent) {
            /* the group runs from the last WS_GROUP at or before this button
             * up to the next one after it */
            struct ween_wnd *c, *start = wnd->parent->first_child;
            for (c = wnd->parent->first_child; c; c = c->next_sibling) {
                if (c->style & WS_GROUP)
                    start = c;
                if (c == wnd)
                    break;
            }
            for (c = start; c; c = c->next_sibling) {
                if (c != start && (c->style & WS_GROUP))
                    break;
                if (button_type(c) == BS_AUTORADIOBUTTON)
                    c->check = c == wnd ? BST_CHECKED : BST_UNCHECKED;
            }
            ween_damage_all(wnd);
        }
        wnd->check = BST_CHECKED;
        radio_take_tabstop(wnd);
        break;
    default:
        break;
    }
    if (wnd->parent)
        SendMessageA(wnd->parent, WM_COMMAND,
                     MAKEWPARAM((WORD)wnd->id, BN_CLICKED), (LPARAM)wnd);
}

static LRESULT button_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    /* A group box sits above the buttons it holds, which were made after
     * it; the clicks go through it to them, as in win32. */
    case WM_NCHITTEST:
        if (button_type(wnd) == BS_GROUPBOX)
            return HTTRANSPARENT;
        return DefWindowProcA(wnd, msg, wp, lp);
    case WM_LBUTTONDBLCLK:
        /* win32's BUTTON falls through to its press handling for all but the
         * owner-draw and radio styles, so clicking fast keeps working. */
        msg = WM_LBUTTONDOWN;
        return button_proc(wnd, msg, wp, lp);
    case BM_CLICK: /* the keyboard's way in, and what a mnemonic sends */
        if (!(wnd->style & WS_DISABLED)) {
            button_click(wnd);
            InvalidateRect(wnd, NULL, FALSE);
        }
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_SPACE && !(wnd->style & WS_DISABLED)) {
            SendMessageA(wnd, BM_CLICK, 0, 0);
            return 0;
        }
        return DefWindowProcA(wnd, msg, wp, lp);
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(wnd, &ps);
        switch (button_type(wnd)) {
        case BS_OWNERDRAW: {
            /* the parent paints it (WM_DRAWITEM), as on Windows */
            DRAWITEMSTRUCT dis;
            memset(&dis, 0, sizeof(dis));
            dis.CtlType = ODT_BUTTON;
            dis.CtlID = (UINT)wnd->id;
            dis.itemAction = ODA_DRAWENTIRE;
            /* the state as Windows reports it: pressed, disabled, and
             * focused; and the whole button, whatever part is repainted */
            dis.itemState = (wnd->pressed ? ODS_SELECTED : 0) |
                            ((wnd->style & WS_DISABLED) ? ODS_DISABLED : 0) |
                            (GetFocus() == wnd ? ODS_FOCUS : 0);
            dis.hwndItem = wnd;
            dis.hDC = dc;
            GetClientRect(wnd, &dis.rcItem);
            if (wnd->parent)
                SendMessageA(wnd->parent, WM_DRAWITEM, (WPARAM)wnd->id,
                             (LPARAM)&dis);
            break;
        }
        case BS_CHECKBOX:
        case BS_AUTOCHECKBOX:
        case BS_RADIOBUTTON:
        case BS_3STATE:
        case BS_AUTO3STATE:
        case BS_AUTORADIOBUTTON:
            cb_paint(wnd, dc, &ps);
            break;
        case BS_GROUPBOX:
            gb_paint(wnd, dc, &ps);
            break;
        default:
            pb_paint(wnd, dc, &ps);
            break;
        }
        EndPaint(wnd, &ps);
        return 0;
    }
    case BM_GETCHECK:
        return (LRESULT)wnd->check;
    case BM_SETCHECK:
        wnd->check = (UINT)wp;
        /* the tab stop follows the selection, as it does when it is clicked */
        if (wnd->check == BST_CHECKED &&
            (button_type(wnd) == BS_AUTORADIOBUTTON ||
             button_type(wnd) == BS_RADIOBUTTON))
            radio_take_tabstop(wnd);
        InvalidateRect(wnd, NULL, FALSE);
        return 0;
    case BM_GETSTATE:
        return (LRESULT)(wnd->check | (wnd->pressed ? BST_PUSHED : 0));
    case WM_LBUTTONDOWN:
        if (wnd->style & WS_DISABLED || button_type(wnd) == BS_GROUPBOX)
            return 0;
        SetCapture(wnd);
        wnd->pressed = 1;
        InvalidateRect(wnd, NULL, FALSE);
        return 0;
    case WM_CAPTURECHANGED:
        /* Something else took the pointer while the button was held: it
         * comes back up without firing, as USER32's button does. */
        if (wnd->pressed) {
            wnd->pressed = 0;
            InvalidateRect(wnd, NULL, FALSE);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (g_capture == wnd) {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            int in = x >= 0 && x < wnd->w && y >= 0 && y < wnd->h;
            if (in != wnd->pressed) {
                wnd->pressed = in;
                InvalidateRect(wnd, NULL, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (g_capture == wnd) {
            int fire = wnd->pressed;
            wnd->pressed = 0;
            ReleaseCapture();
            InvalidateRect(wnd, NULL, FALSE);
            if (fire)
                button_click(wnd);
        }
        return 0;
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}

/* ---- built-in STATIC class ----------------------------------------------------- */

static LRESULT static_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    /* A label is not there for the mouse unless it asks to be told of
     * clicks: the window under it gets them, as in win32. */
    case WM_NCHITTEST:
        return (wnd->style & SS_NOTIFY) ? HTCLIENT : HTTRANSPARENT;
    /* A label says it is one, so that its access key goes to the control
     * after it (ween_mnemonic_target) -- found by asking, as win32 does, so
     * that a subclassed label is still a label. */
    case WM_GETDLGCODE:
        return DLGC_STATIC;
    case STM_SETICON: {
        /* The picture this one shows. A label with SS_ICON is how a dialog
         * puts a picture beside a group of things without drawing it itself
         * — and, being a control, it is painted after whatever it sits on. */
        HICON was = wnd->icon;
        wnd->icon = (HICON)wp;
        InvalidateRect(wnd, NULL, TRUE);
        return (LRESULT)(INT_PTR)was;
    }
    case STM_GETICON:
        return (LRESULT)(INT_PTR)wnd->icon;
    /* The same for a bitmap: a static that says SS_BITMAP draws what was
     * hung on it here rather than its text. */
    case STM_SETIMAGE: {
        HANDLE was = wnd->image;
        wnd->image = (HANDLE)lp;
        InvalidateRect(wnd, NULL, FALSE);
        (void)wp;
        return (LRESULT)(INT_PTR)was;
    }
    case STM_GETIMAGE:
        return (LRESULT)(INT_PTR)wnd->image;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(wnd, &ps);
        RECT r;
        GetClientRect(wnd, &r);
        /* The low five bits are a type, not a set of flags. */
        DWORD kind = wnd->style & SS_TYPEMASK;
        switch (kind) {
        case SS_ICON:
            if (wnd->icon)
                DrawIconEx(dc, 0, 0, wnd->icon, r.right, r.bottom, 0, NULL,
                           DI_NORMAL);
            EndPaint(wnd, &ps);
            return 0;
        case SS_BITMAP:
            FillRect(dc, &r, GetSysColorBrush(COLOR_BTNFACE));
            if (wnd->image) {
                BITMAP bm;
                HDC src = CreateCompatibleDC(dc);
                HGDIOBJ old = SelectObject(src, (HGDIOBJ)wnd->image);
                if (GetObjectA((HGDIOBJ)wnd->image, sizeof bm, &bm))
                    BitBlt(dc, 0, 0, bm.bmWidth, bm.bmHeight, src, 0, 0,
                           SRCCOPY);
                if (old)
                    SelectObject(src, old);
                DeleteDC(src);
            }
            EndPaint(wnd, &ps);
            return 0;
        /* Drawn by the parent: WM_DRAWITEM with the whole client area, as
         * a sample box of a dialog wants. */
        case SS_OWNERDRAW: {
            HWND parent = GetParent(wnd);
            if (parent) {
                DRAWITEMSTRUCT di;
                memset(&di, 0, sizeof di);
                di.CtlType = ODT_STATIC;
                di.CtlID = (UINT)wnd->id;
                di.itemAction = ODA_DRAWENTIRE;
                di.itemState = (wnd->style & WS_DISABLED) ? ODS_DISABLED : 0;
                di.hwndItem = wnd;
                di.hDC = dc;
                di.rcItem = r;
                SendMessageA(parent, WM_DRAWITEM, (WPARAM)wnd->id, (LPARAM)&di);
            }
            EndPaint(wnd, &ps);
            return 0;
        }
        /* A rule, a column or a frame of them: an etched edge and no text at
         * all. What a dialog rules a section off with. */
        case SS_ETCHEDHORZ:
        case SS_ETCHEDVERT:
        case SS_ETCHEDFRAME:
            /* A line is a frame two pixels thick, not an edge on its own:
             * that is what puts the highlight round the far end of it, which
             * is where the machine's Properties page has it. */
            if (kind == SS_ETCHEDHORZ)
                r.bottom = r.top + 2;
            else if (kind == SS_ETCHEDVERT)
                r.right = r.left + 2;
            DrawEdge(dc, &r, EDGE_ETCHED, BF_RECT);
            EndPaint(wnd, &ps);
            return 0;
        case SS_BLACKRECT:
        case SS_GRAYRECT:
        case SS_WHITERECT: {
            int c = kind == SS_BLACKRECT  ? COLOR_WINDOWFRAME
                    : kind == SS_GRAYRECT ? COLOR_BTNSHADOW
                                          : COLOR_WINDOW;
            FillRect(dc, &r, GetSysColorBrush(c));
            EndPaint(wnd, &ps);
            return 0;
        }
        default:
            break;
        }
        FillRect(dc, &ps.rcPaint, GetSysColorBrush(COLOR_BTNFACE));
        /* A disabled label is embossed, as a button's caption is: its text
         * in white a pixel down and to the right, then in grey (Office's
         * Properties: Template:, on Summary). Excel 2000 draws its own
         * labels flat, but those are not this control. */
        int disabled = (wnd->style & WS_DISABLED) != 0;
        SetTextColor(dc, GetSysColor(disabled ? COLOR_GRAYTEXT : COLOR_BTNTEXT));
        /* A label wraps at its own width unless it was made not to, which is
         * what SS_LEFT means in win32 and what a paragraph in a dialog needs.
         * SS_SIMPLE and SS_LEFTNOWORDWRAP are the ones that stay on one
         * line. */
        UINT fmt = (kind == SS_SIMPLE || kind == SS_LEFTNOWORDWRAP)
                       ? DT_SINGLELINE
                       : DT_WORDBREAK;
        if (wnd->style & SS_NOPREFIX) /* an ampersand that means one */
            fmt |= DT_NOPREFIX;
        if (!ween_menu_cues) /* as a control's mnemonic hides, so does a label's */
            fmt |= DT_HIDEPREFIX;
        switch (wnd->style & 0x03) {
        case SS_CENTER:
            fmt |= DT_CENTER;
            break;
        case SS_RIGHT:
            fmt |= DT_RIGHT;
            break;
        default:
            fmt |= DT_LEFT;
            break;
        }
        /* Laid out in the whole label, not in whatever part of it was
         * damaged: where a line breaks is a property of the control's width,
         * so a repaint of half of it must not rewrap the words. */
        if (disabled) {
            RECT shadow = r;
            shadow.left++, shadow.top++, shadow.right++, shadow.bottom++;
            SetTextColor(dc, GetSysColor(COLOR_BTNHIGHLIGHT));
            DrawTextA(dc, wnd->text, -1, &shadow, fmt);
            SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
        }
        DrawTextA(dc, wnd->text, -1, &r, fmt);
        EndPaint(wnd, &ps);
        return 0;
    }
    default:
        return DefWindowProcA(wnd, msg, wp, lp);
    }
}
