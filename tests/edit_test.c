/* The edit control, asked the things a program asks it.
 *
 * A text editor is a multiline EDIT with menus round it, and what it does to
 * the text it does through messages: where the selection is, what to put in
 * its place, which line the caret is on, whether anything has been edited,
 * and whether the last thing can be taken back. Each one is checked here
 * against what win32 answers, and the typing that goes with them -- a return
 * making a line, a backspace taking a line break as one thing, an arrow
 * keeping its column as it moves between lines.
 */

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

static int g_maxtext;
static int g_vscroll;

static LRESULT CALLBACK host_proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_COMMAND && HIWORD(wp) == EN_MAXTEXT)
        g_maxtext++;
    if (msg == WM_COMMAND && HIWORD(wp) == EN_VSCROLL)
        g_vscroll++;
    return DefWindowProcA(wnd, msg, wp, lp);
}

/* A field subclassed to draw its own frame, as a program that wants another
 * look of the sunken edge does: WM_NCPAINT is the frame's, and what it does
 * not handle goes on to the edit. */
static WNDPROC g_edit_was;
static int g_ncpaints;
static LRESULT CALLBACK own_frame(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCPAINT) {
        HDC dc = GetWindowDC(wnd);
        RECT r;
        HBRUSH red = CreateSolidBrush(RGB(255, 0, 0));
        g_ncpaints++;
        GetWindowRect(wnd, &r);
        r.right -= r.left;
        r.bottom -= r.top;
        r.left = r.top = 0;
        FrameRect(dc, &r, red);
        DeleteObject(red);
        ReleaseDC(wnd, dc);
        return 0;
    }
    return CallWindowProcA(g_edit_was, wnd, msg, wp, lp);
}

/* A key, as the pump delivers one: a repeat count of 1 in the low word, and
 * the modifiers taken from the key state rather than smuggled into lParam.
 *
 * **This helper used to encode the bug it was covering** -- Shift in bit 0,
 * Ctrl in bit 28 -- so the whole suite agreed with the library and neither
 * agreed with win32, and no assertion could have noticed. `SendMessage` does
 * not go through a queue and so carries no modifiers of its own; win32's
 * input system sets that state, and here the test is the input system.
 * Cleared afterwards so the next message is not shifted by this one. */
static void key(HWND w, int vk, int shift, int ctrl)
{
    ween_set_modifiers(shift, ctrl, 0);
    SendMessageA(w, WM_KEYDOWN, (WPARAM)vk, 1);
    ween_set_modifiers(0, 0, 0);
}

static void typed(HWND w, const char *text)
{
    for (const char *p = text; *p; p++)
        SendMessageA(w, WM_CHAR, (WPARAM)(unsigned char)*p, 0);
}

static const char *text_of(HWND w)
{
    static char buf[512];
    GetWindowTextA(w, buf, sizeof buf);
    return buf;
}

int main(void)
{
    setenv("WEEN32_HEADLESS", "1", 1);
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = host_proc;
    wc.lpszClassName = "weenedit";
    RegisterClassA(&wc);
    HWND host = CreateWindowExA(0, "weenedit", "host",
                                WS_POPUP | WS_CAPTION | WS_VISIBLE, 0, 0, 400,
                                300, NULL, NULL, NULL, NULL);
    HWND ed = CreateWindowExA(0, "EDIT", "",
                              WS_CHILD | WS_VISIBLE | ES_MULTILINE, 0, 0, 380,
                              260, host, (HMENU)(UINT_PTR)10, NULL, NULL);
    CHECK(ed != NULL, "a multiline field");
    SetFocus(ed);

    /* ---- what is in it, and where ---- */

    SetWindowTextA(ed, "one\r\ntwo\r\nthree");
    CHECK(SendMessageA(ed, EM_GETLINECOUNT, 0, 0) == 3,
          "three lines, counted by the breaks between them");
    CHECK(SendMessageA(ed, EM_LINEINDEX, 0, 0) == 0, "the first starts at nought");
    CHECK(SendMessageA(ed, EM_LINEINDEX, 1, 0) == 5,
          "and the second past the first's break, both characters of it");
    CHECK(SendMessageA(ed, EM_LINEINDEX, 2, 0) == 10, "and the third past that");
    CHECK(SendMessageA(ed, EM_LINEFROMCHAR, 6, 0) == 1,
          "an offset says which line it is on");
    CHECK(SendMessageA(ed, EM_LINELENGTH, 6, 0) == 3,
          "and the line it is on is three characters, break not counted");
    CHECK(SendMessageA(ed, EM_LINELENGTH, 12, 0) == 5,
          "the last line has no break and is measured to the end");

    {   /* EM_GETLINE: the room is a word at the front of the buffer, which
         * is the one place win32 puts it there rather than in a parameter */
        char buf[32];
        *(WORD *)buf = (WORD)sizeof buf;
        int n = (int)SendMessageA(ed, EM_GETLINE, 1, (LPARAM)buf);
        CHECK(n == 3 && memcmp(buf, "two", 3) == 0,
              "a line comes back by number, without its break");
        char small[4];
        *(WORD *)small = 2;
        n = (int)SendMessageA(ed, EM_GETLINE, 2, (LPARAM)small);
        CHECK(n == 2 && memcmp(small, "th", 2) == 0,
              "and only as much of it as the buffer said it had room for");
    }

    /* ---- the selection ---- */

    SendMessageA(ed, EM_SETSEL, 4, 7);
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(from == 4 && to == 7, "the selection comes back as it was set");
        LRESULT packed = SendMessageA(ed, EM_GETSEL, 0, 0);
        CHECK(LOWORD(packed) == 4 && HIWORD(packed) == 7,
              "and packed into the answer as well, for a caller with no room");
    }
    SendMessageA(ed, EM_SETSEL, 0, -1);
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(from == 0 && to == 15, "minus one means the end of the text");
    }

    /* ---- putting something in its place ---- */

    SetWindowTextA(ed, "one\r\ntwo");
    SendMessageA(ed, EM_SETSEL, 5, 8);
    SendMessageA(ed, EM_REPLACESEL, TRUE, (LPARAM) "TWO");
    CHECK(strcmp(text_of(ed), "one\r\nTWO") == 0,
          "what is picked out is what a replacement replaces");
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(from == 8 && to == 8, "and the caret is left after it");
    }

    /* ---- whether it has been edited ---- */

    SendMessageA(ed, EM_SETMODIFY, FALSE, 0);
    CHECK(SendMessageA(ed, EM_GETMODIFY, 0, 0) == 0,
          "a program can say it has been saved");
    typed(ed, "x");
    CHECK(SendMessageA(ed, EM_GETMODIFY, 0, 0) != 0,
          "and typing says otherwise again");
    SendMessageA(ed, EM_SETMODIFY, FALSE, 0);
    SendMessageA(ed, EM_SETSEL, 0, 1);
    SendMessageA(ed, EM_REPLACESEL, TRUE, (LPARAM) "O");
    CHECK(SendMessageA(ed, EM_GETMODIFY, 0, 0) != 0,
          "so does a replacement");

    /* ---- read-only ---- */

    SetWindowTextA(ed, "kept");
    CHECK(SendMessageA(ed, EM_SETREADONLY, TRUE, 0) != 0,
          "a field can be made read-only");
    CHECK((GetWindowLongA(ed, GWL_STYLE) & ES_READONLY) != 0,
          "and its style says so");
    SendMessageA(ed, EM_SETSEL, 0, 4);
    typed(ed, "x");
    {
        char now[16];
        GetWindowTextA(ed, now, sizeof now);
        CHECK(strcmp(now, "kept") == 0, "typing changes nothing in it");
    }
    SendMessageA(ed, EM_SETREADONLY, FALSE, 0);
    CHECK((GetWindowLongA(ed, GWL_STYLE) & ES_READONLY) == 0,
          "and it can be made writable again");

    /* ---- WM_SETTEXT sent, not SetWindowTextA ---- */

    CHECK(SendMessageA(ed, WM_SETTEXT, 0, (LPARAM) "sent") != 0,
          "a field takes WM_SETTEXT sent to it");
    CHECK(strcmp(text_of(ed), "sent") == 0,
          "and keeps that text, as a control handing it on needs");
    SendMessageA(ed, WM_SETTEXT, 0, (LPARAM)ed->text);
    CHECK(strcmp(text_of(ed), "sent") == 0, "its own text sent to it stays");

    /* ---- taking it back ---- */

    SetWindowTextA(ed, "before");
    SendMessageA(ed, EM_EMPTYUNDOBUFFER, 0, 0);
    CHECK(SendMessageA(ed, EM_CANUNDO, 0, 0) == 0,
          "nothing to undo in a field that has just been set");
    SendMessageA(ed, EM_SETSEL, 0, 6);
    SendMessageA(ed, EM_REPLACESEL, TRUE, (LPARAM) "after");
    CHECK(SendMessageA(ed, EM_CANUNDO, 0, 0) != 0, "a replacement can be undone");
    CHECK(SendMessageA(ed, EM_UNDO, 0, 0) != 0 &&
              strcmp(text_of(ed), "before") == 0,
          "and undoing it puts back what was there");
    CHECK(SendMessageA(ed, EM_UNDO, 0, 0) != 0 &&
              strcmp(text_of(ed), "after") == 0,
          "and undoing again puts it back the other way, as an edit does");

    /* ---- typing ---- */

    SetWindowTextA(ed, "");
    typed(ed, "ab");
    SendMessageA(ed, WM_CHAR, (WPARAM)'\r', 0);
    typed(ed, "cd");
    CHECK(strcmp(text_of(ed), "ab\r\ncd") == 0,
          "a return makes a line, written the way Windows writes one");
    CHECK(SendMessageA(ed, EM_GETLINECOUNT, 0, 0) == 2, "so there are two");
    SendMessageA(ed, WM_CHAR, (WPARAM)'\b', 0);
    SendMessageA(ed, WM_CHAR, (WPARAM)'\b', 0);
    SendMessageA(ed, WM_CHAR, (WPARAM)'\b', 0);
    CHECK(strcmp(text_of(ed), "ab") == 0,
          "and a backspace over a line break takes both its characters at once");

    /* ---- moving about ---- */

    SetWindowTextA(ed, "hello\r\nworld\r\nagain");
    SendMessageA(ed, EM_SETSEL, 3, 3); /* on the first line, three along */
    key(ed, VK_DOWN, 0, 0);
    CHECK(SendMessageA(ed, EM_LINEFROMCHAR, -1, 0) == 1 &&
              SendMessageA(ed, EM_LINEINDEX, -1, 0) == 7,
          "Down goes to the line below");
    {
        /* Landing on the character nearest the *pixel* the caret was
         * standing at, which in a proportional face is not the character
         * with the same number. "hel" is fourteen pixels wide and "wo" is
         * fifteen, so the caret lands after "wo" rather than after "wor".
         * The machine settles it -- see "What a text control does with the
         * column" in docs/testing.md. */
        const ween_strike *f = ween_gui_font();
        int x = ween_strike_pen(f, "hello", 3);
        int want = 0, bestd = 1 << 30, i;
        for (i = 0; i <= 5; i++) {
            int pen = ween_strike_pen(f, "world", i);
            int d = pen > x ? pen - x : x - pen;
            if (d < bestd) {
                bestd = d;
                want = i;
            }
        }
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK((int)from == 7 + want,
              "landing where the caret was standing, which is a pixel and "
              "not a count of characters");
    }
    key(ed, VK_UP, 0, 0);
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(from == 3, "and Up comes back to it");
    }

    /* And what an EDIT does *not* do, which is the difference between it and
     * the rich edit: it takes that pixel from where the caret is now rather
     * than from where the walk set out. Down through a line too short for
     * the caret's place leaves the walk at the short line's own end, and a
     * second Down carries that forward instead of the original. Both
     * numbers are the machine's own, read with tools/vm/ctlprobe.c: 21 and
     * 29, and Up twice comes out at 6 rather than back at 12. */
    SetWindowTextA(ed, "long line here\r\nshort\r\nlong line again");
    SendMessageA(ed, EM_SETSEL, 12, 12);
    key(ed, VK_DOWN, 0, 0);
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(to == 21, "Down through a short line stops at its end");
    }
    key(ed, VK_DOWN, 0, 0);
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(to == 29,
              "and the line after takes the short line's pixel, not the one "
              "the walk began at");
    }
    key(ed, VK_UP, 0, 0);
    key(ed, VK_UP, 0, 0);
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(to == 6,
              "so walking back up does not come out where it started, and "
              "the machine's does not either");
    }
    SetWindowTextA(ed, "hello\r\nworld\r\nagain");
    SendMessageA(ed, EM_SETSEL, 3, 3);
    key(ed, VK_END, 0, 0);
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(from == 5, "End is the end of the line, not of the text");
    }
    key(ed, VK_HOME, 0, 0);
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(from == 0, "and Home its start");
    }
    key(ed, VK_END, 0, 1); /* with Control */
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(from == 19, "Control and End is the end of the whole text");
    }
    /* Shift keeps the far end where it was, which is how a run is picked out
     * with the keyboard. */
    SendMessageA(ed, EM_SETSEL, 0, 0);
    key(ed, VK_DOWN, 1, 0);
    {
        DWORD from = 0, to = 0;
        SendMessageA(ed, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK(from == 0 && to == 7, "Shift and Down picks out the line it left");
    }

    /* ---- how much it will hold ---- */

    SetWindowTextA(ed, "");
    SendMessageA(ed, EM_SETLIMITTEXT, 4, 0);
    g_maxtext = 0;
    typed(ed, "abcdef");
    CHECK(strcmp(text_of(ed), "abcd") == 0,
          "a field told what it will hold stops there");
    CHECK(g_maxtext > 0, "and says so, which is what a program listens for");
    SendMessageA(ed, EM_SETLIMITTEXT, 0, 0);
    typed(ed, "ef");
    CHECK(strcmp(text_of(ed), "abcdef") == 0, "and nought means no limit");

    /* ---- the text itself ---- */

    SetWindowTextA(ed, "handle");
    {
        const char *p = (const char *)SendMessageA(ed, EM_GETHANDLE, 0, 0);
        CHECK(p && strcmp(p, "handle") == 0,
              "the field hands over the text it is holding");
    }

    /* ---- scrolling ----
     *
     * A note longer than its window is what a text editor mostly is, so the
     * top visible line follows the caret, and a program can move it itself.
     * The field is made short on purpose: how many lines it shows depends on
     * the font, so what is checked here is the behaviour rather than a
     * number of rows. */

    /* Its own window, so that what is drawn where it is is its own and not
     * whichever of two overlapping fields painted last. */
    HWND host2 = CreateWindowExA(0, "weenedit", "host2",
                                 WS_POPUP | WS_CAPTION | WS_VISIBLE, 0, 0, 160,
                                 80, NULL, NULL, NULL, NULL);
    HWND shortfield = CreateWindowExA(0, "EDIT", "",
                                 WS_CHILD | WS_VISIBLE | ES_MULTILINE, 0, 0,
                                 120, 40, host2, (HMENU)(UINT_PTR)12, NULL,
                                 NULL);
    SetFocus(shortfield);
    SetWindowTextA(shortfield, "l0\r\nl1\r\nl2\r\nl3\r\nl4\r\nl5\r\nl6\r\nl7\r\nl8\r\nl9");
    CHECK(SendMessageA(shortfield, EM_GETLINECOUNT, 0, 0) == 10, "ten lines to move about in");
    CHECK(SendMessageA(shortfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 0,
          "a field starts at its first line");
    SendMessageA(shortfield, EM_SETSEL, 36, 36); /* on the last line */
    SendMessageA(shortfield, EM_SCROLLCARET, 0, 0);
    {
        /* Forty pixels of a thirteen-pixel line is three rows, so the last
         * line of ten is in view when the seventh is at the top -- far
         * enough to reach it and no further. */
        LRESULT top = SendMessageA(shortfield, EM_GETFIRSTVISIBLELINE, 0, 0);
        CHECK(top == 7, "and scrolls just far enough to keep the caret in view");
    }
    SendMessageA(shortfield, EM_SETSEL, 0, 0);
    SendMessageA(shortfield, EM_SCROLLCARET, 0, 0);
    CHECK(SendMessageA(shortfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 0,
          "and back to the top when the caret goes there");
    CHECK(SendMessageA(shortfield, EM_LINESCROLL, 0, 3) == TRUE,
          "a program can scroll it itself");
    CHECK(SendMessageA(shortfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 3,
          "three lines down");
    SendMessageA(shortfield, EM_LINESCROLL, 0, -1);
    CHECK(SendMessageA(shortfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 2,
          "and one back up");
    SendMessageA(shortfield, EM_LINESCROLL, 0, -50);
    CHECK(SendMessageA(shortfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 0,
          "past the top stops at the top");
    SendMessageA(shortfield, EM_LINESCROLL, 0, 500);
    CHECK(SendMessageA(shortfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 9,
          "and past the end at the last line");
    /* What is drawn is what is scrolled to: the top row of a field scrolled
     * five lines down has to be the same pixels as the top row of a field
     * holding the same text from line five on. Painting and the top visible
     * line agreeing is the whole of what scrolling is. */
    {
        static const char tail[] = "l5\r\nl6\r\nl7\r\nl8\r\nl9";
        struct ween_wnd *top = ween_top_level(shortfield);
        int ox, oy, w = 120, h = 13, differs = 0, ink = 0;
        ween_color *band = malloc((size_t)w * h * sizeof *band);
        ween_client_origin(shortfield, &ox, &oy);
        /* Neither capture has the caret in it: it blinks, and a bar that is
         * on in one render and off in the other is not a difference in what
         * was scrolled to. */
        SetFocus(ed);
        SendMessageA(shortfield, EM_LINESCROLL, 0, -500);
        SendMessageA(shortfield, EM_LINESCROLL, 0, 5);
        InvalidateRect(shortfield, NULL, TRUE);
        ween_flush_paint();
        for (int y = 0; band && y < h; y++)
            for (int x = 0; x < w; x++)
                band[y * w + x] = top->surface.px[(size_t)(oy + y) * top->surface.w + ox + x];
        SetWindowTextA(shortfield, tail);
        SendMessageA(shortfield, EM_SETSEL, 0, 0);
        InvalidateRect(shortfield, NULL, TRUE);
        ween_flush_paint();
        for (int y = 0; band && y < h; y++)
            for (int x = 0; x < w; x++) {
                ween_color c = top->surface.px[(size_t)(oy + y) * top->surface.w + ox + x];
                if ((c & 0xffffff) != (band[y * w + x] & 0xffffff))
                    differs++;
                if ((c & 0xffffff) != (WEEN_WHITE & 0xffffff))
                    ink++;
            }
        CHECK(ink > 0, "the top row of the field has text on it");
        CHECK(differs == 0, "and a field scrolled five lines down draws the same");
        free(band);
        SetFocus(shortfield);
    }

    /* New text is read from the top, however far down the last was. */
    SendMessageA(shortfield, EM_LINESCROLL, 0, 5);
    SetWindowTextA(shortfield, "fresh\r\ntext");
    CHECK(SendMessageA(shortfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 0,
          "a field given new text is back at the top of it");

    /* A click on the top row of a scrolled field lands on the line shown
     * there, not on the first line of the text. */
    SetWindowTextA(shortfield, "l0\r\nl1\r\nl2\r\nl3\r\nl4\r\nl5\r\nl6\r\nl7\r\nl8\r\nl9");
    SendMessageA(shortfield, EM_LINESCROLL, 0, -500);
    SendMessageA(shortfield, EM_LINESCROLL, 0, 5);
    SendMessageA(shortfield, WM_LBUTTONDOWN, 0, MAKELPARAM(0, 2));
    SendMessageA(shortfield, WM_LBUTTONUP, 0, MAKELPARAM(0, 2));
    {
        DWORD from = 0, to = 0;
        SendMessageA(shortfield, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
        CHECK((int)from == (int)SendMessageA(shortfield, EM_LINEINDEX, 5, 0),
              "a click on the top row lands on the line shown there");
    }

    /* Typing where it already is leaves the view alone. */
    SendMessageA(shortfield, EM_LINESCROLL, 0, -500);
    SendMessageA(shortfield, EM_SETSEL, 0, 0);
    typed(shortfield, "x");
    CHECK(SendMessageA(shortfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 0,
          "typing on a line in view does not move it");

    /* ---- the bar an application asks for with WS_VSCROLL ----
     *
     * Ten lines showing in a field of twenty: the thumb is half the track and
     * the arrows step a line, which is the same bar the list box and the
     * views draw and the same hit-testing behind it. */

    HWND host3 = CreateWindowExA(0, "weenedit", "host3",
                                 WS_POPUP | WS_CAPTION | WS_VISIBLE, 0, 0, 160,
                                 170, NULL, NULL, NULL, NULL);
    HWND barfield = CreateWindowExA(0, "EDIT", "",
                                    WS_CHILD | WS_VISIBLE | ES_MULTILINE |
                                        WS_VSCROLL,
                                    0, 0, 120, 130, host3,
                                    (HMENU)(UINT_PTR)13, NULL, NULL);
    {
        char many[256];
        int n = 0;
        for (int i = 0; i < 20; i++)
            n += sprintf(many + n, "line%d%s", i, i < 19 ? "\r\n" : "");
        SetWindowTextA(barfield, many);
    }
    SetFocus(barfield);
    CHECK(SendMessageA(barfield, EM_GETLINECOUNT, 0, 0) == 20,
          "twenty lines in a field showing ten");
    {
        /* Sixteen pixels of bar down the right-hand edge; its bottom arrow is
         * the last sixteen of a hundred and thirty. */
        int bar = 120 - 16;
        SendMessageA(barfield, EM_SETSEL, 0, 0);
        g_vscroll = 0;
        SendMessageA(barfield, WM_LBUTTONDOWN, 0, MAKELPARAM(bar + 8, 122));
        SendMessageA(barfield, WM_LBUTTONUP, 0, MAKELPARAM(bar + 8, 122));
        CHECK(SendMessageA(barfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 1,
              "the bar's down arrow steps one line");
        CHECK(g_vscroll == 1,
              "and the parent hears EN_VSCROLL, as it does on Windows");
        {
            DWORD from = 0, to = 0;
            SendMessageA(barfield, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
            CHECK(from == 0 && to == 0,
                  "and a click in the bar does not move the caret");
        }
        SendMessageA(barfield, WM_LBUTTONDOWN, 0, MAKELPARAM(bar + 8, 2));
        SendMessageA(barfield, WM_LBUTTONUP, 0, MAKELPARAM(bar + 8, 2));
        CHECK(SendMessageA(barfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 0,
              "and its up arrow steps back");
        /* Below the thumb is a screenful less one line: the line that was at
         * the bottom is at the top afterwards. Ten showing, so nine. That is
         * the machine's number, read off its own Notepad -- 36 lines
         * showing and a track click moving 35. */
        SendMessageA(barfield, WM_LBUTTONDOWN, 0, MAKELPARAM(bar + 8, 100));
        SendMessageA(barfield, WM_LBUTTONUP, 0, MAKELPARAM(bar + 8, 100));
        CHECK(SendMessageA(barfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 9,
              "the track below the thumb is a screenful less one line");
        SendMessageA(barfield, WM_LBUTTONDOWN, 0, MAKELPARAM(bar + 8, 20));
        SendMessageA(barfield, WM_LBUTTONUP, 0, MAKELPARAM(bar + 8, 20));
        CHECK(SendMessageA(barfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 0,
              "and back up the same way");
        /* And the thumb is dragged: to the foot of the track is the last line
         * that still shows a full page. */
        SendMessageA(barfield, EM_LINESCROLL, 0, -50);
        SendMessageA(barfield, WM_LBUTTONDOWN, 0, MAKELPARAM(bar + 8, 20));
        SendMessageA(barfield, WM_MOUSEMOVE, 0, MAKELPARAM(bar + 8, 120));
        CHECK(SendMessageA(barfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 10,
              "dragging the thumb down goes to the last full page");
        SendMessageA(barfield, WM_MOUSEMOVE, 0, MAKELPARAM(bar + 8, 16));
        CHECK(SendMessageA(barfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 0,
              "and back up to the top");
        SendMessageA(barfield, WM_LBUTTONUP, 0, MAKELPARAM(bar + 8, 16));
    }
    g_vscroll = 0;
    SendMessageA(barfield, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)-WHEEL_DELTA), 0);
    CHECK(SendMessageA(barfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 3,
          "a notch of the wheel is three lines");
    CHECK(g_vscroll == 0, "which is not the bar, and says nothing");
    SendMessageA(barfield, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)WHEEL_DELTA), 0);
    CHECK(SendMessageA(barfield, EM_GETFIRSTVISIBLELINE, 0, 0) == 0,
          "and back the other way");

    /* A single-line field has no lines to move between, and hands the key
     * back so that a dialog can move the focus with it. */
    HWND one = CreateWindowExA(0, "EDIT", "single", WS_CHILD | WS_VISIBLE, 0,
                               0, 100, 20, host, (HMENU)(UINT_PTR)11, NULL,
                               NULL);
    SetFocus(one);
    SendMessageA(one, EM_SETSEL, 3, 3);
    SendMessageA(one, WM_CHAR, (WPARAM)'\r', 0);
    CHECK(strcmp(text_of(one), "single") == 0,
          "a return is not typing in a field of one line");
    CHECK(SendMessageA(one, EM_GETLINECOUNT, 0, 0) == 1,
          "which has one line whatever is in it");
    CHECK(SendMessageA(one, EM_LINESCROLL, 0, 1) == FALSE,
          "and nothing to scroll, which is what it answers");

    DestroyWindow(host3);
    DestroyWindow(host2);
    DestroyWindow(host);

    {
        /* EM_POSFROMCHAR and EM_CHARFROMPOS, which this control answered
         * nought to for every index until it was asked. Every boundary below
         * is the machine's, out of a capture from it (ctl14.txt, not in the
         * repository) -- an EDIT holding "abc\r\ndef", which is what this
         * field holds:
         *
         *     index 0..2  ->  4,1   10,1   16,1
         *     index 3, 4  ->  21,1  21,1     the CR and the LF share the end
         *                                    of the first line
         *     index 5..7  ->  4,14  10,14  16,14
         *     index 8     ->  -1            and 8 is the length
         *     empty field, index 0 -> -1
         *     CHARFROMPOS  x = 1 -> 0, 9 -> 1, 17 -> 2, 25 -> 3
         *
         * The x's are the machine's font and are not asserted; the shape is.
         * And the check for a position is not arithmetic against the same
         * arithmetic -- it is **the caret**, since a test that re-computed
         * the pen would pass whatever the implementation did.
         */
        HWND host3 = CreateWindowExA(0, "weenedit", "host3",
                                     WS_POPUP | WS_CAPTION | WS_VISIBLE, 0, 0,
                                     300, 120, NULL, NULL, NULL, NULL);
        HWND f3 = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                  WS_CHILD | WS_VISIBLE | ES_MULTILINE, 10, 10,
                                  200, 60, host3, NULL, NULL, NULL);
        struct ween_wnd *hw = (struct ween_wnd *)host3;
        static const int reachable[] = { 0, 1, 2, 3, 5, 6, 7 };
        int k, bad = 0;
        SetWindowTextA(f3, "abc\r\ndef");
        SetFocus(f3);
        for (k = 0; k < 7 && !bad; k++) {
            int i = reachable[k];
            LRESULT r;
            int ox, oy, want_x, want_y, seen = -1, y;
            SendMessageA(f3, EM_SETSEL, i, i);
            InvalidateRect(f3, NULL, TRUE);
            ween_flush_paint();
            r = SendMessageA(f3, EM_POSFROMCHAR, (WPARAM)i, 0);
            ween_client_origin(f3, &ox, &oy);
            want_x = ox + (short)LOWORD(r);
            want_y = oy + (short)HIWORD(r);
            for (y = want_y; y < want_y + 4 && seen < 0; y++)
                for (int x = ox; x < ox + 190; x++)
                    if (hw->surface.px &&
                        (hw->surface.px[(size_t)y * hw->surface.w + x] &
                         0xffffff) == WEEN_BLACK &&
                        x >= want_x - 6 && x <= want_x + 6) {
                        seen = x;
                        break;
                    }
            if (seen != want_x) {
                printf("     index %d: EM_POSFROMCHAR says %d, the caret is "
                       "drawn at %d\n", i, want_x, seen);
                bad = 1;
            }
        }
        CHECK(!bad,
              "EM_POSFROMCHAR answers where the caret is actually drawn, at "
              "every index of a two-line field a caret can reach");

        {
            LRESULT a = SendMessageA(f3, EM_POSFROMCHAR, 0, 0);
            LRESULT cr = SendMessageA(f3, EM_POSFROMCHAR, 3, 0);
            LRESULT lf = SendMessageA(f3, EM_POSFROMCHAR, 4, 0);
            LRESULT b = SendMessageA(f3, EM_POSFROMCHAR, 5, 0);
            const ween_strike *sf = ween_gui_font();
            int line = sf ? sf->ascent - sf->descent : 13;
            CHECK(cr == lf && (short)HIWORD(cr) == (short)HIWORD(a),
                  "the CR and the LF of a break answer the same place, and it "
                  "is on the line the break ends rather than the one it "
                  "begins");
            CHECK((short)LOWORD(a) == (short)LOWORD(b) &&
                      (short)HIWORD(b) - (short)HIWORD(a) == line,
                  "and the second line's first character is one line below "
                  "the first's, in the same column");
        }

        {
            /* EM_SETRECT: the formatting rectangle of a field of many
             * lines. The first line starts at its top, and giving none
             * brings the field's own back. A field of one line does not
             * listen. */
            LRESULT before = SendMessageA(f3, EM_POSFROMCHAR, 0, 0);
            RECT want = { 1, 0, 195, 56 }, got = { 9, 9, 9, 9 };
            LRESULT after, back;
            HWND one = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "x",
                                       WS_CHILD | WS_VISIBLE, 10, 80, 100, 20,
                                       host3, NULL, NULL, NULL);
            LRESULT one_before = SendMessageA(one, EM_POSFROMCHAR, 0, 0);
            SendMessageA(f3, EM_SETRECT, 0, (LPARAM)&want);
            after = SendMessageA(f3, EM_POSFROMCHAR, 0, 0);
            SendMessageA(f3, EM_GETRECT, 0, (LPARAM)&got);
            CHECK((short)HIWORD(before) == 1 && (short)HIWORD(after) == 0 &&
                      (short)LOWORD(after) == (short)LOWORD(before),
                  "EM_SETRECT with a top of nought lifts the first line of a "
                  "bordered field from row 1 to row 0, in the same column");
            CHECK(got.left == 1 && got.top == 0 && got.right == 195 &&
                      got.bottom == 56,
                  "and EM_GETRECT answers the rectangle that was given");
            SendMessageA(f3, EM_SETRECT, 0, 0);
            back = SendMessageA(f3, EM_POSFROMCHAR, 0, 0);
            CHECK(back == before,
                  "EM_SETRECT with no rectangle brings the field's own back");
            SendMessageA(one, EM_SETRECT, 0, (LPARAM)&want);
            CHECK(SendMessageA(one, EM_POSFROMCHAR, 0, 0) == one_before,
                  "a field of one line ignores EM_SETRECT");
            DestroyWindow(one);
        }

        /* The boundary, which is the part that was wrong before it was
         * measured: a field refuses the position *after* its last character,
         * and an empty one refuses everything. */
        CHECK(SendMessageA(f3, EM_POSFROMCHAR, 8, 0) == -1,
              "the index one past the last character -- the length itself, "
              "where a caret sits most often -- is refused");
        CHECK(SendMessageA(f3, EM_POSFROMCHAR, 99, 0) == -1,
              "and so is one well past the end");
        SetWindowTextA(f3, "");
        CHECK(SendMessageA(f3, EM_POSFROMCHAR, 0, 0) == -1,
              "an empty field refuses index nought rather than answering "
              "where its caret would go");

        /* EM_CHARFROMPOS is the inverse, and asking it where a character is
         * has to give that character back. */
        SetWindowTextA(f3, "abc\r\ndef");
        {
            static const int back[] = { 0, 1, 2, 5, 6, 7 };
            int n;
            bad = 0;
            for (n = 0; n < 6; n++) {
                LRESULT p = SendMessageA(f3, EM_POSFROMCHAR, back[n], 0);
                LRESULT c = SendMessageA(f3, EM_CHARFROMPOS, 0,
                                         MAKELPARAM((short)LOWORD(p),
                                                    (short)HIWORD(p) + 2));
                int row = back[n] < 3 ? 0 : 1;
                if ((short)LOWORD(c) != back[n] || (short)HIWORD(c) != row) {
                    printf("     char %d is at %d,%d, and that point answers "
                           "%d on line %d\n",
                           back[n], (short)LOWORD(p), (short)HIWORD(p),
                           (short)LOWORD(c), (short)HIWORD(c));
                    bad = 1;
                }
            }
            CHECK(!bad, "EM_CHARFROMPOS gives back the character "
                        "EM_POSFROMCHAR placed, with its line");
        }
        DestroyWindow(host3);
    }

    /* ---- the caret hidden and shown ---- */
    {
        HWND box = CreateWindowExA(0, "weenedit", "caret",
                                   WS_POPUP | WS_VISIBLE, 0, 0, 200, 100,
                                   NULL, NULL, NULL, NULL);
        HWND line = CreateWindowExA(0, "EDIT", "ab", WS_CHILD | WS_VISIBLE,
                                    10, 10, 100, 20, box,
                                    (HMENU)(UINT_PTR)11, NULL, NULL);
        struct ween_wnd *top = ween_top_level((struct ween_wnd *)line);
        int counts[3];
        SetFocus(line);
        SendMessageA(line, EM_SETSEL, 2, 2);
        for (int pass = 0; pass < 3; pass++) {
            int ox, oy, n = 0;
            if (pass == 1)
                CHECK(HideCaret(line), "HideCaret answers TRUE");
            if (pass == 2) {
                CHECK(ShowCaret(line), "ShowCaret answers TRUE");
                CHECK(!ShowCaret(line), "but not once more than it was hidden");
            }
            InvalidateRect(line, NULL, TRUE);
            UpdateWindow(line);
            ween_client_origin(line, &ox, &oy);
            for (int y = oy; y < oy + 20; y++)
                for (int x = ox; x < ox + 100; x++)
                    n += (top->surface.px[y * top->surface.w + x] & 0xFFFFFF) == 0;
            counts[pass] = n;
        }
        CHECK(counts[1] < counts[0], "a hidden caret is not drawn");
        CHECK(counts[2] == counts[0], "shown again, it is drawn as before");
        DestroyWindow(box);
    }

    /* ---- a password ---- */
    /* A field made with ES_PASSWORD keeps what is typed and shows an asterisk
     * for each character, so the caret stands where the asterisks end; it
     * gives nothing to the clipboard. EM_SETPASSWORDCHAR 0 shows the text. */
    {
        HWND box = CreateWindowExA(0, "weenedit", "password",
                                   WS_POPUP | WS_VISIBLE, 0, 0, 200, 100,
                                   NULL, NULL, NULL, NULL);
        HWND pw = CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE |
                                                     ES_PASSWORD,
                                  10, 10, 150, 20, box,
                                  (HMENU)(UINT_PTR)12, NULL, NULL);
        LRESULT masked, plain;
        SetFocus(pw);
        typed(pw, "iii");
        CHECK(strcmp(text_of(pw), "iii") == 0, "a password keeps what is typed");
        CHECK(SendMessageA(pw, EM_GETPASSWORDCHAR, 0, 0) == '*',
              "and shows asterisks");
        masked = SendMessageA(pw, EM_POSFROMCHAR, 2, 0);
        SendMessageA(pw, EM_SETPASSWORDCHAR, 0, 0);
        plain = SendMessageA(pw, EM_POSFROMCHAR, 2, 0);
        CHECK((short)LOWORD(masked) > (short)LOWORD(plain),
              "measured as asterisks, wider than i");
        SendMessageA(pw, EM_SETPASSWORDCHAR, '*', 0);
        OpenClipboard(box);
        EmptyClipboard();
        CloseClipboard();
        SendMessageA(pw, EM_SETSEL, 0, -1);
        SendMessageA(pw, WM_COPY, 0, 0);
        CHECK(!IsClipboardFormatAvailable(CF_TEXT),
              "and a copy gives nothing away");
        DestroyWindow(box);
    }

    /* ---- the frame is the window's own, through WM_NCPAINT ---- */
    /* A child gets WM_NCPAINT as a top-level window does, and the sunken
     * edge of WS_EX_CLIENTEDGE is what DefWindowProc draws for it: a field
     * left alone keeps its edge, one subclassed draws its own instead. */
    {
        HWND box = CreateWindowExA(0, "weenedit", "frames",
                                   WS_POPUP | WS_VISIBLE, 0, 0, 200, 100,
                                   NULL, NULL, NULL, NULL);
        HWND plain = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                     WS_CHILD | WS_VISIBLE, 10, 10, 80, 20,
                                     box, (HMENU)(UINT_PTR)13, NULL, NULL);
        HWND own = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                   WS_CHILD | WS_VISIBLE, 100, 10, 80, 20,
                                   box, (HMENU)(UINT_PTR)14, NULL, NULL);
        struct ween_wnd *top = ween_top_level((struct ween_wnd *)box);
        int bx, by;
        g_edit_was = (WNDPROC)SetWindowLongPtrA(own, GWLP_WNDPROC,
                                                (LONG_PTR)own_frame);
        g_ncpaints = 0;
        InvalidateRect(box, NULL, TRUE);
        UpdateWindow(box);
        ween_client_origin((struct ween_wnd *)box, &bx, &by);
        CHECK(g_ncpaints > 0, "a child window is sent WM_NCPAINT");
        CHECK((top->surface.px[(size_t)(by + 10) * top->surface.w + bx + 10] &
               0xFFFFFF) == 0x808080,
              "and DefWindowProc draws the sunken edge of one left alone");
        CHECK((top->surface.px[(size_t)(by + 10) * top->surface.w + bx + 100] &
               0xFFFFFF) == 0xFF0000,
              "while one that handles it draws its own");
        (void)plain;
        DestroyWindow(box);
    }

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("edit_test: all passed\n");
    return 0;
}
