/* X11 backend (port of telemouse's window.zig): a borderless, fixed-size
 * native window that blits the finished surface (XPutImage) and yields raw
 * input events. It never draws — ween32 windows paint their own Win2k chrome,
 * so the WM's decorations are disabled via Motif hints.
 *
 * The surface's 0x00RRGGBB pixels match a 24-bit TrueColor ZPixmap directly on
 * little-endian hosts, so present() is a straight memory blit.
 *
 * Compiled only when WEEN_BACKEND_X11 is defined (link with -lX11); otherwise
 * ween_backend_x11() reports the backend unavailable. */

#include <stdio.h>
#define _POSIX_C_SOURCE 200112L /* select */

#include <stdlib.h>
#include <sys/select.h>
#include <string.h>

#include "ween_internal.h"

/* X keysym -> win32 virtual key. Outside the backend's own gate, and named
 * rather than static, because it is a table with nothing of Xlib in it and a
 * key missing from it is invisible from the outside: F2 renames a file and
 * F5 refreshes, and neither did anything at all until the function keys were
 * in here. The tests read it directly for that reason. */
unsigned ween_x11_keysym_to_vk(unsigned long ks)
{
    switch (ks) {
    case 0xff1b:
        return VK_ESCAPE;
    case 0xff0d: /* Return */
    case 0xff8d: /* KP_Enter */
        return VK_RETURN;
    case 0xff09:
        return VK_TAB;
    case 0xff08:
        return VK_BACK;
    case 0xffff:
        return VK_DELETE;
    case 0xff63: /* Insert */
    case 0xff9e: /* KP_Insert */
        return VK_INSERT;
    case 0xff50:
        return VK_HOME;
    case 0xff57:
        return VK_END;
    case 0xff51:
        return VK_LEFT;
    case 0xff52:
        return VK_UP;
    case 0xff53:
        return VK_RIGHT;
    case 0xff54:
        return VK_DOWN;
    case 0xffe9: /* Alt_L */
    case 0xffea: /* Alt_R */
        return 0x12; /* VK_MENU */
    case 0xffe5:
        return VK_CAPITAL;
    case 0xff7f:
        return VK_NUMLOCK;
    case 0xff14:
        return VK_SCROLL;
    case 0xff55:
        return VK_PRIOR;
    case 0xff56:
        return VK_NEXT;
    default:
        /* The function keys: X runs F1..F12 from 0xffbe and win32 runs
         * VK_F1..VK_F12 from 0x70, both without a gap. Without them F2 never
         * reaches an accelerator table and a file cannot be renamed with the
         * keyboard, which is what happened until this was here. */
        if (ks >= 0xffbe && ks <= 0xffbe + 11)
            return (unsigned)(VK_F1 + (ks - 0xffbe));
        if (ks < 128)
            return ween_vk_of_ascii((unsigned)ks);
        return 0;
    }
}


#ifndef WEEN_BACKEND_X11

const ween_backend *ween_backend_x11(void)
{
    return NULL;
}

int ween_x11_probe_dpi(void)
{
    return 0;
}

#else

/* Self-declared Xlib subset (no Xlib.h dependency at build time). */

typedef struct XDisplay XDisplay;
typedef unsigned long XWindow;
typedef unsigned long XAtom;
typedef unsigned long XPixmap;
typedef struct XGC XGC;

typedef struct {
    int type;
    unsigned long serial;
    int send_event;
    XDisplay *display;
    XWindow window;
    XWindow root;
    XWindow subwindow;
    unsigned long time;
    int x, y;
    int x_root, y_root;
    unsigned state;
    unsigned button; /* keycode for key events */
    int same_screen;
} XButtonEvent;

typedef struct {
    int type;
    unsigned long serial;
    int send_event;
    XDisplay *display;
    XWindow window;
    XAtom message_type;
    int format;
    long data[5];
} XClientMessageEvent;

typedef struct {
    int type;
    unsigned long serial;
    int send_event;
    XDisplay *display;
    XWindow event;
    XWindow window;
    int x, y;
    int width, height;
    int border_width;
    XWindow above;
    int override_redirect;
} XConfigureEvent;

typedef struct {
    int type;
    unsigned long serial;
    int send_event;
    XDisplay *display;
    XWindow window;
} XAnyEvent;

typedef union {
    int type;
    XAnyEvent xany;
    XButtonEvent xbutton;
    XClientMessageEvent xclient;
    XConfigureEvent xconfigure;
    long pad[24];
} XEvent;

/* Xlib's XImage, declared as far as the fields we set. Width, height and
 * bytes_per_line have to be updated together when the window is resized:
 * XPutImage reads the stride from here, so an image that still describes the
 * old width shears every row across the next one. */
typedef struct {
    int width, height;
    int xoffset;
    int format;
    char *data;
    int byte_order;
    int bitmap_unit;
    int bitmap_bit_order;
    int bitmap_pad;
    int depth;
    int bytes_per_line;
    int bits_per_pixel;
    unsigned char rest[200];
} XImage;

/* Xlib's XSetWindowAttributes, declared in full: the two fields that matter
 * here sit in the middle of it, so the tail has to be the right size. */
typedef struct {
    XPixmap background_pixmap;
    unsigned long background_pixel;
    XPixmap border_pixmap;
    unsigned long border_pixel;
    int bit_gravity;
    int win_gravity;
    int backing_store;
    unsigned long backing_planes;
    unsigned long backing_pixel;
    int save_under;
    long event_mask;
    long do_not_propagate_mask;
    int override_redirect;
    unsigned long colormap;
    unsigned long cursor;
} XSetWindowAttributes;

typedef struct {
    long flags;
    int x, y;
    int width, height;
    int min_width, min_height;
    int max_width, max_height;
    int width_inc, height_inc;
    int min_aspect_x, min_aspect_y;
    int max_aspect_x, max_aspect_y;
    int base_width, base_height;
    int win_gravity;
} XSizeHints;

enum {
    X_KeyPress = 2,
    X_KeyRelease = 3,
    X_ButtonPress = 4,
    X_ButtonRelease = 5,
    X_MotionNotify = 6,
    X_Expose = 12,
    X_ConfigureNotify = 22,
    X_ClientMessage = 33
};

/* The bits X puts the modifier keys in, which a button event carries as much
 * as a key event does. */
#define X_ShiftMask (1u << 0)
#define X_ControlMask (1u << 2)
#define X_Mod1Mask (1u << 3) /* Alt */

#define X_ExposureMask (1L << 15)
#define X_ButtonPressMask (1L << 2)
#define X_ButtonReleaseMask (1L << 3)
#define X_PointerMotionMask (1L << 6)
#define X_KeyPressMask (1L << 0)
#define X_KeyReleaseMask (1L << 1)
#define X_StructureNotifyMask (1L << 17)
#define X_ZPixmap 2
#define X_CWBitGravity (1L << 4)
#define X_CWOverrideRedirect (1L << 9)
#define X_NorthWestGravity 1
#define X_PPosition (1L << 2)
#define X_PSize (1L << 3)
#define X_PMinSize (1L << 4)
#define X_PMaxSize (1L << 5)

extern XDisplay *XOpenDisplay(const char *);
extern int XCloseDisplay(XDisplay *);
extern int XDestroyWindow(XDisplay *, XWindow);
extern int XFreeGC(XDisplay *, XGC *);
extern int XDefaultScreen(XDisplay *);
extern void *XDefaultVisual(XDisplay *, int);
extern int XDefaultDepth(XDisplay *, int);
extern XWindow XDefaultRootWindow(XDisplay *);
extern int XDisplayWidth(XDisplay *, int);
extern int XDisplayHeight(XDisplay *, int);
extern XWindow XCreateSimpleWindow(XDisplay *, XWindow, int, int, unsigned,
                                   unsigned, unsigned, unsigned long,
                                   unsigned long);
extern int XStoreName(XDisplay *, XWindow, const char *);
extern int XSelectInput(XDisplay *, XWindow, long);
extern int XMapWindow(XDisplay *, XWindow);
extern int XUnmapWindow(XDisplay *, XWindow);
extern int XRaiseWindow(XDisplay *, XWindow);
extern XGC *XCreateGC(XDisplay *, XWindow, unsigned long, void *);
extern XImage *XCreateImage(XDisplay *, void *, unsigned, int, int, char *,
                            unsigned, unsigned, int, int);
extern int XPutImage(XDisplay *, XWindow, XGC *, XImage *, int, int, int, int,
                     unsigned, unsigned);
extern int XSetForeground(XDisplay *, XGC *, unsigned long);
extern unsigned long XCreateFontCursor(XDisplay *, unsigned);
extern int XDefineCursor(XDisplay *, XWindow, unsigned long);
/* what a cursor of the application's own needs: two one-bit pixmaps and the
 * two colours they are drawn in */
typedef struct {
    unsigned long pixel;
    unsigned short red, green, blue;
    char flags, pad;
} XColor;
extern XPixmap XCreateBitmapFromData(XDisplay *, XWindow, const char *,
                                     unsigned, unsigned);
extern unsigned long XCreatePixmapCursor(XDisplay *, XPixmap, XPixmap,
                                         XColor *, XColor *, unsigned,
                                         unsigned);
extern int XFreePixmap(XDisplay *, XPixmap);
extern int XFreeCursor(XDisplay *, unsigned long);
extern int XFillRectangle(XDisplay *, XWindow, XGC *, int, int, unsigned,
                          unsigned);
extern int XNextEvent(XDisplay *, XEvent *);
extern int XPeekEvent(XDisplay *, XEvent *);
extern int XPending(XDisplay *);
extern int XConnectionNumber(XDisplay *);
extern int XCheckTypedWindowEvent(XDisplay *, XWindow, int, XEvent *);
extern int XChangeWindowAttributes(XDisplay *, XWindow, unsigned long,
                                   XSetWindowAttributes *);
extern int XFlush(XDisplay *);
extern XAtom XInternAtom(XDisplay *, const char *, int);
extern int XSetWMProtocols(XDisplay *, XWindow, XAtom *, int);
extern int XSetTransientForHint(XDisplay *, XWindow, XWindow);
extern void XSetWMNormalHints(XDisplay *, XWindow, XSizeHints *);
extern int XMoveWindow(XDisplay *, XWindow, int, int);
extern int XTranslateCoordinates(XDisplay *, XWindow, XWindow, int, int, int *,
                                 int *, XWindow *);
extern int XResizeWindow(XDisplay *, XWindow, unsigned, unsigned);
extern int XChangeProperty(XDisplay *, XWindow, XAtom, XAtom, int, int,
                           const void *, int);
extern unsigned long XLookupKeysym(XButtonEvent *, int);
extern char *XResourceManagerString(XDisplay *);

/* System dpi from the desktop's Xft.dpi resource (a brief probe connection —
 * dpi is needed before any window exists, e.g. for GetDialogBaseUnits).
 * Physical DisplayWidthMM math is deliberately not used: monitors lie. */
int ween_x11_probe_dpi(void)
{
    XDisplay *dpy = XOpenDisplay(NULL);
    if (!dpy)
        return 0;
    int dpi = 0;
    const char *rm = XResourceManagerString(dpy);
    if (rm)
        dpi = ween_parse_xft_dpi(rm);
    XCloseDisplay(dpy);
    return dpi;
}

typedef struct x11_win_s {
    XDisplay *dpy;
    XWindow win;
    XGC *gc;
    XImage *img;
    XAtom wm_delete;
    int pos_x, pos_y;
    /* What the app asked for, in renderer pixels. Only the size hints want
     * this: it goes stale the moment a window manager resizes the window,
     * because the core resizes the surface without telling us. Anything to do
     * with where things are on screen goes through the letterbox instead. */
    int w, h;
    ween_letterbox box;
    int zoom;    /* integer HiDPI magnification */
    int mapped;  /* shown at least once */
    int resizable; /* the window manager may size it */
    ween_surface zbuf; /* zoomed present buffer (zoom > 1) */
    struct x11_win_s *next;
} x11_win;

/* One connection for the whole process, and every window on it. X delivers a
 * display's events through a single queue, so waiting on one window would mean
 * never hearing from the others; the pump takes them all and hands each event
 * back tagged with the window it names. */
static XDisplay *g_dpy;
static int g_windows;
static x11_win *g_list;

static x11_win *find_window(XWindow id)
{
    for (x11_win *w = g_list; w; w = w->next)
        if (w->win == id)
            return w;
    return NULL;
}

static void *x11_open(int x, int y, int w, int h, const char *title,
                      unsigned flags)
{
    if (!g_dpy)
        g_dpy = XOpenDisplay(NULL);
    XDisplay *dpy = g_dpy;
    if (!dpy)
        return NULL;
    x11_win *xw = calloc(1, sizeof(*xw));
    if (!xw)
        return NULL;
    int zoom = ween_zoom();
    int ww = w * zoom, wh = h * zoom;
    if (zoom > 1 && !ween_surface_init(&xw->zbuf, ww, wh)) {
        free(xw);
        return NULL;
    }
    int scr = XDefaultScreen(dpy);
    XWindow root = XDefaultRootWindow(dpy);

    /* where the app asked for, or centred on the primary screen when it did
     * not care — two windows that both centre would sit on top of each other */
    int px = x == CW_USEDEFAULT ? (XDisplayWidth(dpy, scr) - ww) / 2 : x * zoom;
    int py = y == CW_USEDEFAULT ? (XDisplayHeight(dpy, scr) - wh) / 2 : y * zoom;
    /* On the grid the window is drawn on: half of one of its pixels is not a
     * position it can have, and rounding one away is a window that comes back
     * a pixel from where it was sent. */
    px -= px % zoom;
    py -= py % zoom;

    XWindow win = XCreateSimpleWindow(dpy, root, px, py, (unsigned)ww,
                                      (unsigned)wh, 0, 0, 0x00c0c0c0);
    XStoreName(dpy, win, title);

    if (flags & WEEN_WIN_UNMANAGED) {
        /* Override-redirect: the window manager does not see this window at
         * all, so it cannot decorate it, stack it, or resize it to a tile.
         * A menu has to appear exactly where and at exactly the size it was
         * asked for, which is the whole reason this exists. */
        XSetWindowAttributes over;
        memset(&over, 0, sizeof(over));
        over.override_redirect = 1;
        XChangeWindowAttributes(dpy, win, X_CWOverrideRedirect, &over);
    }

    /* Keep what is already on screen across a resize. The default gravity is
     * Forget: the server throws the contents away and tiles the whole window
     * with the background at every single step of a drag, so what you see is a
     * run of grey flashes with our frames in between — the flicker. North-west
     * pins the old pixels to the corner the window grows from, and only the
     * newly uncovered strip is filled, in the face grey it is about to be
     * painted anyway. The background is deliberately left as it is: on a
     * forwarded display a frame takes long enough to arrive that no background
     * at all would show the framebuffer's leftovers instead. */
    XSetWindowAttributes attrs;
    memset(&attrs, 0, sizeof(attrs));
    attrs.bit_gravity = X_NorthWestGravity;
    XChangeWindowAttributes(dpy, win, X_CWBitGravity, &attrs);

    /* fixed size: no WM resize handles */
    /* fixed size until the window says otherwise: a window whose style has
     * no sizing border must not be resizable by the window manager either */
    XSizeHints hints;
    memset(&hints, 0, sizeof(hints));
    hints.flags = X_PPosition | X_PSize | X_PMinSize | X_PMaxSize;
    hints.x = px;
    hints.y = py;
    hints.width = hints.min_width = hints.max_width = ww;
    hints.height = hints.min_height = hints.max_height = wh;
    XSetWMNormalHints(dpy, win, &hints);

    /* no WM decorations: ween32 windows draw their own Win2k caption */
    long motif[5] = { 2, 0, 0, 0, 0 }; /* MWM_HINTS_DECORATIONS, none */
    XAtom motif_atom = XInternAtom(dpy, "_MOTIF_WM_HINTS", 0);
    XChangeProperty(dpy, win, motif_atom, motif_atom, 32, 0, motif, 5);

    XSelectInput(dpy, win,
                 X_ExposureMask | X_ButtonPressMask | X_ButtonReleaseMask |
                     X_PointerMotionMask | X_KeyPressMask | X_KeyReleaseMask |
                     X_StructureNotifyMask);
    XAtom wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", 0);
    XSetWMProtocols(dpy, win, &wm_delete, 1);
    /* Not mapped here: x11_show does that, once the core has said whether
     * the window can be resized and whose it is. A window manager reads the
     * hints when the window is mapped, and mapping it now handed it the
     * fixed size above, which i3 takes as a reason to float it. */

    XGC *gc = XCreateGC(dpy, win, 0, NULL);
    XImage *img = XCreateImage(dpy, XDefaultVisual(dpy, scr),
                               (unsigned)XDefaultDepth(dpy, scr), X_ZPixmap, 0,
                               NULL, (unsigned)ww, (unsigned)wh, 32, ww * 4);
    if (!gc || !img) {
        XDestroyWindow(dpy, win);
        free(xw);
        return NULL;
    }
    xw->dpy = dpy;
    xw->win = win;
    xw->gc = gc;
    xw->img = img;
    xw->wm_delete = wm_delete;
    xw->pos_x = px;
    xw->pos_y = py;
    xw->w = w;
    xw->h = h;
    ween_letterbox_window(&xw->box, ww, wh);
    xw->zoom = zoom;
    xw->next = g_list;
    g_list = xw;
    g_windows++;
    return xw;
}

static void x11_present(void *win, const ween_surface *s, const RECT *damage)
{
    x11_win *xw = win;
    const ween_surface *out = s;
    int px = 0, py = 0, pw = s->w, ph = s->h;
    /* Only the part that changed: a stroke of a pencil moves a few hundred
     * pixels, and copying the whole window to the server for each of them is
     * most of what a frame costs once the drawing itself is quick. */
    if (damage) {
        px = damage->left < 0 ? 0 : damage->left;
        py = damage->top < 0 ? 0 : damage->top;
        pw = (damage->right > s->w ? s->w : damage->right) - px;
        ph = (damage->bottom > s->h ? s->h : damage->bottom) - py;
        if (pw <= 0 || ph <= 0) {
            XFlush(xw->dpy);
            return;
        }
    }
    if (xw->zoom > 1) { /* crisp HiDPI: pixel-double the finished frame */
        if (xw->zbuf.w != s->w * xw->zoom || xw->zbuf.h != s->h * xw->zoom)
            ween_surface_resize(&xw->zbuf, s->w * xw->zoom, s->h * xw->zoom);
        /* magnifying the whole window for a damaged corner of it is the same
         * waste as sending the whole window to the server */
        ween_surface_zoom_rect(&xw->zbuf, s, xw->zoom, px, py, pw, ph);
        out = &xw->zbuf;
    }
    /* the image must describe the buffer being handed over, whatever size the
     * window happens to be at this moment */
    if (xw->img->width != out->w || xw->img->height != out->h) {
        xw->img->width = out->w;
        xw->img->height = out->h;
        xw->img->bytes_per_line = out->w * 4;
    }
    xw->img->data = (char *)out->px;
    /* what the pointer will be offset against, from here on */
    ween_letterbox_shown(&xw->box, out->w, out->h);

    /* A window manager that will not respect a fixed size hands back a window
     * bigger than the one the app asked for. Stretching the app to fill it
     * would mean laying out a fixed dialog at a size it was never written for,
     * so centre it instead and letterbox what is left over. */
    int ox, oy;
    ween_letterbox_origin(&xw->box, &ox, &oy);
    if (ox > 0 || oy > 0) {
        XSetForeground(xw->dpy, xw->gc, 0x00404040);
        if (oy > 0) { /* above and below */
            XFillRectangle(xw->dpy, xw->win, xw->gc, 0, 0,
                           (unsigned)xw->box.win_w, (unsigned)oy);
            XFillRectangle(xw->dpy, xw->win, xw->gc, 0, oy + out->h,
                           (unsigned)xw->box.win_w,
                           (unsigned)(xw->box.win_h - oy - out->h));
        }
        if (ox > 0) { /* left and right */
            XFillRectangle(xw->dpy, xw->win, xw->gc, 0, oy, (unsigned)ox,
                           (unsigned)out->h);
            XFillRectangle(xw->dpy, xw->win, xw->gc, ox + out->w, oy,
                           (unsigned)(xw->box.win_w - ox - out->w),
                           (unsigned)out->h);
        }
    }
    px *= xw->zoom;
    py *= xw->zoom;
    pw *= xw->zoom;
    ph *= xw->zoom;
    XPutImage(xw->dpy, xw->win, xw->gc, xw->img, px, py, ox + px, oy + py,
              (unsigned)pw, (unsigned)ph);
    XFlush(xw->dpy);
}

/* The desktop's size, in the pixels a window is measured in: at 2x a window
 * as wide as the screen is half as many of them. */
/* Who put this window up, and what kind of window it is.
 *
 * WM_TRANSIENT_FOR and _NET_WM_WINDOW_TYPE_DIALOG are the two things a window
 * manager reads to tell a modal box from an application: without them a
 * tiling one has every reason to give the box a tile of the screen, and the
 * Open dialog comes up as big as the display. */
static void x11_set_owner(void *win, void *owner, int kind)
{
    x11_win *xw = win;
    x11_win *ow = owner;
    if (!xw || !g_dpy)
        return;
    if (ow)
        XSetTransientForHint(g_dpy, xw->win, ow->win);
    /* A tool window is a utility to the window manager: kept above the
     * window it belongs to, floated by a tiling one, left off the task bar. */
    if (kind != WEEN_KIND_NORMAL) {
        XAtom type = XInternAtom(g_dpy, "_NET_WM_WINDOW_TYPE", 0);
        XAtom is = XInternAtom(g_dpy,
                               kind == WEEN_KIND_DIALOG
                                   ? "_NET_WM_WINDOW_TYPE_DIALOG"
                                   : "_NET_WM_WINDOW_TYPE_UTILITY",
                               0);
        long value = (long)is;
        XChangeProperty(g_dpy, xw->win, type, 4 /* XA_ATOM */, 32, 0, &value,
                        1);
    }
    XFlush(g_dpy);
}

/* Ask the window manager not to give this window the keyboard when it goes
 * up. _NET_WM_USER_TIME is when a window last had a person's attention, and
 * zero is the value that says "never": a window manager reading it knows
 * this one was not put up in answer to anything and leaves the keyboard
 * where it was. It has to be there before the map, which is why this is a
 * call of its own rather than part of showing.
 *
 * A window manager that ignores it is not the end of the matter -- where a
 * key goes is settled by the library, not by which window the key arrived
 * on -- but the caption then reads active when it should not. */
static void x11_no_activate(void *win)
{
    x11_win *xw = win;
    XAtom user_time;
    long zero = 0;
    if (!xw || !g_dpy)
        return;
    user_time = XInternAtom(g_dpy, "_NET_WM_USER_TIME", 0);
    XChangeProperty(g_dpy, xw->win, user_time, 6 /* XA_CARDINAL */, 32, 0,
                    &zero, 1);
    XFlush(g_dpy);
}

static void x11_screen_size(int *w, int *h)
{
    if (!g_dpy)
        return;
    int scr = XDefaultScreen(g_dpy);
    int zoom = ween_zoom();
    *w = XDisplayWidth(g_dpy, scr) / zoom;
    *h = XDisplayHeight(g_dpy, scr) / zoom;
}

/* Tells the window manager what sizes the window may take: any, or only
 * the one it has now. A fixed window that changes its own size has to say
 * so again, or a window manager that respects the hints keeps it at the
 * size it was opened at: an alert is opened at one size and then sized to
 * its text, and it came up cut on the right with a band above and below. */
static void x11_size_hints(x11_win *xw)
{
    XSizeHints hints;
    int resizable = xw->resizable;
    memset(&hints, 0, sizeof(hints));
    hints.flags = X_PMinSize | (resizable ? 0 : X_PMaxSize);
    hints.min_width = resizable ? 120 : xw->w * xw->zoom;
    hints.min_height = resizable ? 60 : xw->h * xw->zoom;
    hints.max_width = xw->w * xw->zoom;
    hints.max_height = xw->h * xw->zoom;
    XSetWMNormalHints(xw->dpy, xw->win, &hints);
}

static void x11_set_resizable(void *win, int resizable)
{
    x11_win *xw = win;
    xw->resizable = resizable;
    x11_size_hints(xw);
    XFlush(xw->dpy);
}

/* X's standard cursor font, by the names in X11/cursorfont.h. Windows has no
 * exact match for some of these; these are the ones every desktop shows for
 * the same job. */
static unsigned cursor_glyph(int shape)
{
    switch (shape) {
    case WEEN_CURSOR_IBEAM:
        return 152; /* XC_xterm */
    case WEEN_CURSOR_WAIT:
        return 150; /* XC_watch */
    case WEEN_CURSOR_CROSS:
        return 34; /* XC_crosshair */
    /* The two diagonals, and they are easy to swap: 12 is the bottom LEFT
     * corner and 14 the bottom right. Swapped, the corner that sizes a
     * picture from its bottom-right points the other way -- which is what a
     * flipped cursor looks like. */
    case WEEN_CURSOR_SIZENWSE:
        return 14; /* XC_bottom_right_corner */
    case WEEN_CURSOR_SIZENESW:
        return 12; /* XC_bottom_left_corner */
    case WEEN_CURSOR_SIZEWE:
        return 108; /* XC_sb_h_double_arrow */
    case WEEN_CURSOR_SIZENS:
        return 116; /* XC_sb_v_double_arrow */
    case WEEN_CURSOR_SIZEALL:
        return 52; /* XC_fleur */
    case WEEN_CURSOR_HAND:
        return 60; /* XC_hand2, the pointing one; 58 is hand1, a fist */
    default:
        return 68; /* XC_left_ptr */
    }
}

/* A cursor the application drew, turned into an X one: two one-bit pixmaps,
 * the picture and the mask that says which of it is there. Kept on the
 * ween_cursor, because the pointer crosses a window boundary often. */
static unsigned long x11_cursor_image(const ween_cursor *c)
{
    int stride = (c->w + 7) / 8;
    unsigned char *src, *msk;
    XPixmap sp, mp;
    XColor black, white;
    unsigned long cur;
    if (c->backend)
        return (unsigned long)(uintptr_t)c->backend;
    src = calloc((size_t)stride * (size_t)c->h, 1);
    msk = calloc((size_t)stride * (size_t)c->h, 1);
    if (!src || !msk) {
        free(src);
        free(msk);
        return 0;
    }
    for (int y = 0; y < c->h; y++) {
        for (int x = 0; x < c->w; x++) {
            unsigned px = c->argb[y * c->w + x];
            /* X packs a bitmap the other way round from win32: within a
             * byte the *least* significant bit is the leftmost pixel. */
            int bit = 1 << (x % 8);
            if (!(px >> 24))
                continue; /* transparent: neither in the mask nor the picture */
            msk[y * stride + x / 8] |= (unsigned char)bit;
            /* the source pixmap is 1 where the foreground colour goes, and
             * XCreatePixmapCursor is handed white as the foreground */
            if ((px & 0xFFFFFFu) == 0xFFFFFFu)
                src[y * stride + x / 8] |= (unsigned char)bit;
        }
    }
    sp = XCreateBitmapFromData(g_dpy, XDefaultRootWindow(g_dpy), (char *)src,
                               c->w, c->h);
    mp = XCreateBitmapFromData(g_dpy, XDefaultRootWindow(g_dpy), (char *)msk,
                               c->w, c->h);
    free(src);
    free(msk);
    memset(&black, 0, sizeof black);
    memset(&white, 0, sizeof white);
    white.red = white.green = white.blue = 65535;
    cur = XCreatePixmapCursor(g_dpy, sp, mp, &white, &black,
                              (unsigned)c->xhot, (unsigned)c->yhot);
    XFreePixmap(g_dpy, sp);
    XFreePixmap(g_dpy, mp);
    ((ween_cursor *)c)->backend = (void *)(uintptr_t)cur;
    return cur;
}

static void x11_set_cursor(void *win, int shape, const ween_cursor *custom)
{
    /* Made once each and kept: a cursor is a server resource, and the pointer
     * crosses a window boundary often enough that creating one per crossing
     * would be silly. */
    static unsigned long made[WEEN_CURSOR_COUNT];
    x11_win *xw = win;
    if (!win) {
        /* a cursor being destroyed: give the server its resource back */
        if (custom && custom->backend) {
            XFreeCursor(g_dpy, (unsigned long)(uintptr_t)custom->backend);
            ((ween_cursor *)custom)->backend = NULL;
        }
        return;
    }
    if (!custom)
        custom = ween_stock_cursor(shape); /* the ones ween32 draws itself */
    if (custom) {
        unsigned long cur = x11_cursor_image(custom);
        if (cur) {
            XDefineCursor(xw->dpy, xw->win, cur);
            XFlush(xw->dpy);
            return;
        }
    }
    if (shape < 0 || shape >= WEEN_CURSOR_COUNT)
        shape = WEEN_CURSOR_ARROW;
    if (!made[shape])
        made[shape] = XCreateFontCursor(g_dpy, cursor_glyph(shape));
    XDefineCursor(xw->dpy, xw->win, made[shape]);
    /* The pointer's shape is not part of a frame: nothing else is going to
     * flush this. A cursor that changes only the next time the window happens
     * to repaint is one that does not change when it should. */
    XFlush(xw->dpy);
}

/* Where the surface's top-left is on the desktop.
 *
 * Not where the window asked to be: a window manager may have put it
 * somewhere else, and a reparenting one wraps it in a frame, so the window's
 * own coordinates are relative to that frame rather than the root. Asking the
 * server to translate (0, 0) is the answer that survives both — and then the
 * letterbox offset, because what is drawn need not fill what the window
 * manager gave us.
 */
static void x11_origin(void *win, int *x, int *y)
{
    x11_win *xw = win;
    XWindow child;
    int rx = 0, ry = 0, ox = 0, oy = 0;
    if (!XTranslateCoordinates(g_dpy, xw->win, XDefaultRootWindow(g_dpy), 0, 0,
                               &rx, &ry, &child))
        return; /* a different screen: leave the caller its own answer */
    ween_letterbox_origin(&xw->box, &ox, &oy);
    *x = (rx + ox) / xw->zoom;
    *y = (ry + oy) / xw->zoom;
}

static void x11_resize(void *win, int w, int h)
{
    x11_win *xw = win;
    /* This is the size the renderer works at from now on, whether or not the
     * window manager grants the request. */
    xw->w = w;
    xw->h = h;
    /* before the request: the hints are what it is judged against */
    x11_size_hints(xw);
    XResizeWindow(xw->dpy, xw->win, (unsigned)(w * xw->zoom),
                  (unsigned)(h * xw->zoom));
    /* And the letterbox with it, rather than waiting for the server to say
     * ConfigureNotify. A window that resizes itself and paints in the same
     * breath -- the colour box does, shrinking to its left half before it is
     * ever shown -- would otherwise be centred inside the size it was opened
     * at: the surface pushed right by half the difference, and everything
     * past the window's edge cut off. A window manager's own resize still
     * arrives as a configure and is handled there. */
    ween_letterbox_window(&xw->box, w * xw->zoom, h * xw->zoom);
    XFlush(xw->dpy);
}

static void x11_show(void *win, int on)
{
    x11_win *xw = win;
    if (on) {
        XMapWindow(xw->dpy, xw->win);
        /* some window managers ignore the position a window was created at */
        if (!xw->mapped)
            XMoveWindow(xw->dpy, xw->win, xw->pos_x, xw->pos_y);
        xw->mapped = 1;
    } else
        XUnmapWindow(xw->dpy, xw->win);
    XFlush(xw->dpy);
}

/* Ask the server to put this window above its siblings.
 *
 * **`XRaiseWindow` is a request and this cannot report whether it was
 * granted.** A reparenting window manager owns the frame our window sits in,
 * so the raise it receives is a hint it may reorder, ignore, or refuse under
 * a focus-stealing-prevention policy; `_NET_ACTIVE_WINDOW` is advisory for
 * the same reason. ween32's own order has already moved by the time this is
 * called and stays exact whatever the server does with it -- see
 * `ween_raise_top`.
 *
 * **No test in this repository runs on the X11 backend**, which is a fact
 * about the harness rather than about what can be observed: `XQueryTree`
 * answers "what order are these windows in" programmatically, which is the
 * same question the headless recorder answers.
 *
 * So it has been observed, once, by hand, rather than left labelled
 * untestable -- `xwininfo -root -tree` against two ween32 top-levels under
 * i3, topmost first:
 *
 *     created, B newest          B, A
 *     SetWindowPos(A, HWND_TOP)  A, B      the request was granted
 *     SetWindowPos(B, HWND_TOP)  B, A      unchanged; B was already there
 *
 * The second line is the control: raising the window that is already on top
 * moves nothing, which is what says the first line is a raise and not a
 * coincidence of listing order.
 *
 * **A tiling manager may still legitimately refuse**, and i3 puts both
 * windows at the same geometry so nothing is occluded either way -- the
 * order changed without anything looking different. The contract stands as
 * written: what moved for certain is ween32's own order, and the server was
 * asked and on this machine agreed. */
static void x11_raise(void *win)
{
    x11_win *xw = win;
    if (!xw)
        return;
    XRaiseWindow(xw->dpy, xw->win);
    XFlush(xw->dpy);
}

/* dx, dy are in the pixels the window is measured in, as everywhere else in
 * this interface: at 2x the window moves two screen pixels for each of them. */
static void x11_move_by(void *win, int dx, int dy)
{
    x11_win *xw = win;
    xw->pos_x += dx * xw->zoom;
    xw->pos_y += dy * xw->zoom;
    XMoveWindow(xw->dpy, xw->win, xw->pos_x, xw->pos_y);
}

/* The argument is only a hint about which connection to wait on: the event
 * that comes back names its own window, and every window shares the queue. */
static ween_event x11_next_event(void *win, int timeout_ms)
{
    ween_event out;
    for (;;) {
        memset(&out, 0, sizeof(out));
        /* A timeout means a timer is waiting to run, so the wait cannot be the
         * indefinite one XNextEvent does. Xlib buffers events of its own, so
         * ask it first and only then sleep on the connection. */
        if (timeout_ms >= 0 && !XPending(g_dpy)) {
            int fd = XConnectionNumber(g_dpy);
            fd_set r;
            FD_ZERO(&r);
            FD_SET(fd, &r);
            struct timeval tv;
            tv.tv_sec = timeout_ms / 1000;
            tv.tv_usec = (timeout_ms % 1000) * 1000;
            if (select(fd + 1, &r, NULL, NULL, &tv) <= 0) {
                out.kind = WEEN_EV_NONE; /* expired, or interrupted */
                return out;
            }
        }
        XEvent ev;
        XNextEvent(g_dpy, &ev);
        x11_win *xw = find_window(ev.xany.window);
        if (!xw) /* a window closed while its events were still in flight */
            continue;
        out.win = xw;
        (void)win;
        XButtonEvent *b = &ev.xbutton;
        switch (ev.type) {
        case X_Expose: {
            /* One present covers the window, so the rest of the burst is work
             * we would only throw away. */
            XEvent drop;
            while (XCheckTypedWindowEvent(g_dpy, xw->win, X_Expose, &drop))
                ;
            out.kind = WEEN_EV_EXPOSE;
            return out;
        }
        case X_ConfigureNotify: {
            /* Keep the last geometry of a drag's burst and drop the exposes it
             * dragged along: repainting at each size the pointer swept through
             * is what makes a resize crawl and tear. */
            XEvent newer;
            while (XCheckTypedWindowEvent(g_dpy, xw->win, X_ConfigureNotify,
                                          &newer))
                ev = newer;
            while (XCheckTypedWindowEvent(g_dpy, xw->win, X_Expose, &newer))
                ;
            /* Always report it, even when the size has not changed: a window
             * manager that refuses a resize answers with the geometry it is
             * keeping, and that is how the surface learns to go back. */
            ween_letterbox_window(&xw->box, ev.xconfigure.width,
                                  ev.xconfigure.height);
            out.kind = WEEN_EV_RESIZE;
            out.x = ev.xconfigure.width / xw->zoom;
            out.y = ev.xconfigure.height / xw->zoom;
            return out;
        }
        case X_ButtonPress:
        case X_ButtonRelease:
            if (b->button == 4 || b->button == 5) { /* the wheel */
                if (ev.type != X_ButtonPress)
                    continue;
                out.kind = WEEN_EV_WHEEL;
                out.button = b->button == 4 ? 1 : -1;
                out.x = b->x;
                out.y = b->y;
                ween_letterbox_to_surface(&xw->box, xw->zoom, &out.x, &out.y);
                return out;
            }
            out.kind = ev.type == X_ButtonPress ? WEEN_EV_MOUSE_DOWN
                                                : WEEN_EV_MOUSE_UP;
            /* Which modifier keys were down when it happened. A press carries
             * them as much as a key does — Shift and a click take the run of
             * files between this one and the last, and Control and a click
             * adds one to what is picked — and without them a control is told
             * about a plain click and can do neither. */
            out.shift = (b->state & X_ShiftMask) != 0;
            out.ctrl = (b->state & X_ControlMask) != 0;
            out.alt = (b->state & X_Mod1Mask) != 0;
            /* window px -> renderer px, past whatever letterbox is in front */
            out.x = b->x;
            out.y = b->y;
            ween_letterbox_to_surface(&xw->box, xw->zoom, &out.x, &out.y);
            out.x_root = b->x_root;
            out.y_root = b->y_root;
            out.button = (int)b->button;
            return out;
        case X_MotionNotify: {
            /* Where the pointer is now, not everywhere it has been. A mouse
             * reports a hundred times a second and a window being dragged by
             * its corner repaints whole; answering each report in turn means
             * the window falls further behind the pointer the longer the drag
             * goes on. Windows queues one mouse move for the same reason, and
             * an app that draws joins the points it is given. */
            XEvent newer;
            while (XCheckTypedWindowEvent(g_dpy, xw->win, X_MotionNotify,
                                          &newer))
                ev = newer;
            out.kind = WEEN_EV_MOUSE_MOVE;
            /* and while it is moving, so a drag with Control held stays one */
            out.shift = (b->state & X_ShiftMask) != 0;
            out.ctrl = (b->state & X_ControlMask) != 0;
            out.alt = (b->state & X_Mod1Mask) != 0;
            out.x = b->x;
            out.y = b->y;
            ween_letterbox_to_surface(&xw->box, xw->zoom, &out.x, &out.y);
            out.x_root = b->x_root;
            out.y_root = b->y_root;
            return out;
        }
        case X_KeyPress: {
            /* index 1 of the keysym list is the shifted symbol, which is what
             * the character (but not the virtual key) depends on */
            int shift = (b->state & 1) != 0;
            unsigned long sym = XLookupKeysym(b, shift);
            unsigned vk = ween_x11_keysym_to_vk(XLookupKeysym(b, 0));
            if (!vk)
                continue;
            out.kind = WEEN_EV_KEY;
            out.vk = vk;
            out.shift = shift;
            out.alt = (b->state & (1 << 3)) != 0;   /* Mod1: Alt */
            out.ctrl = (b->state & (1 << 2)) != 0;  /* Control */
            if (sym >= 0x20 && sym <= 0x7e) /* Latin-1 keysyms are their code */
                out.ch = (unsigned)sym;
            else if (vk == VK_RETURN)
                out.ch = '\r';
            else if (vk == VK_BACK)
                out.ch = '\b';
            else if (vk == VK_TAB)
                out.ch = '\t';
            return out;
        }
        case X_KeyRelease: {
            /* A held key repeats as a release and a press at the same
             * moment: that release is not the key being let go, and the
             * press that follows is reported as any other. */
            unsigned vk = ween_x11_keysym_to_vk(XLookupKeysym(b, 0));
            if (XPending(g_dpy)) {
                XEvent next;
                XPeekEvent(g_dpy, &next);
                if (next.type == X_KeyPress &&
                    next.xbutton.time == b->time &&
                    next.xbutton.button == b->button)
                    continue;
            }
            if (!vk)
                continue;
            out.kind = WEEN_EV_KEY_UP;
            out.vk = vk;
            out.shift = (b->state & 1) != 0;
            out.alt = (b->state & (1 << 3)) != 0;
            out.ctrl = (b->state & (1 << 2)) != 0;
            return out;
        }
        case X_ClientMessage:
            if (ev.xclient.data[0] == (long)xw->wm_delete) {
                out.kind = WEEN_EV_CLOSE;
                return out;
            }
            continue;
        default:
            continue;
        }
    }
}

static void x11_close(void *win)
{
    x11_win *xw = win;
    for (x11_win **link = &g_list; *link; link = &(*link)->next) {
        if (*link == xw) {
            *link = xw->next;
            break;
        }
    }
    XFreeGC(xw->dpy, xw->gc);
    XDestroyWindow(xw->dpy, xw->win);
    xw->img->data = NULL; /* the pixels belong to the surface */
    free(xw->img);
    if (xw->zoom > 1)
        ween_surface_free(&xw->zbuf);
    free(xw);
    if (--g_windows == 0) { /* the last window takes the connection with it */
        XCloseDisplay(g_dpy);
        g_dpy = NULL;
    }
}

const ween_backend *ween_backend_x11(void)
{
    static const ween_backend b = { .open = x11_open,
                                    .present = x11_present,
                                    .move_by = x11_move_by,
                                    .resize = x11_resize,
                                    /* the server answers with the size it
                                       actually gave, which may not be the one
                                       that was asked for */
                                    .resize_is_answered = 1,
                                    .set_resizable = x11_set_resizable,
                                    .show = x11_show,
                                    .raise = x11_raise,
                                    .set_cursor = x11_set_cursor,
                                    .no_activate = x11_no_activate,
                                    .set_owner = x11_set_owner,
                                    .screen_size = x11_screen_size,
                                    .origin = x11_origin,
                                    .next_event = x11_next_event,
                                    .close = x11_close };
    return &b;
}

#endif /* WEEN_BACKEND_X11 */
