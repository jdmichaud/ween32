/* Ask Windows how a press of the mouse decides whether it activates.
 *
 * WM_MOUSEACTIVATE is the message a window answers to say whether a press
 * activates it and whether the press itself is kept or thrown away. ween32
 * does not send it. Before it is written, this asks the machine: when it is
 * sent (only towards an inactive top-level window, or for every press in a
 * child too), to which window, what DefWindowProc answers, in which order it
 * comes with WM_PARENTNOTIFY and the activation of an MDI child, and what
 * each of the four answers does to the press.
 *
 *   zig cc -target x86-windows-gnu -fno-sanitize=undefined -c \
 *          -o mactprobe.obj mactprobe.c
 *   zig cc -target x86-windows-gnu -nostdlib -Wl,--subsystem,windows \
 *          -Wl,--entry,WinMainCRTStartup -o mactprobe.exe mactprobe.obj \
 *          -lkernel32 -luser32 -lgdi32
 *   tools/vm/pe2k.py mactprobe.exe
 *
 *   Z:\mactprobe.exe <answer> Z:\mact<answer>.txt
 *
 * A frame at 20,20 holds an MDI client and two document windows, A at 10,10
 * and B at 270,10, each 250 by 200 and each filled by one child, its pane.
 * B is made last, so it starts active. <answer> is what the pane of a
 * document answers to WM_MOUSEACTIVATE when the press found its document
 * not active (the document knows from WM_PARENTNOTIFY, which comes first):
 *
 *   0   what DefWindowProc answers
 *   1   MA_ACTIVATE          2   MA_ACTIVATEANDEAT
 *   3   MA_NOACTIVATE        4   MA_NOACTIVATEANDEAT
 *
 * Every message that matters is written as it arrives, with the tick count,
 * so the presses the host makes are told apart by time. The probe ends by
 * itself after 40 seconds.
 */
#include <windows.h>

void *memset(void *d, int c, unsigned n)
{
    unsigned char *p = (unsigned char *)d;
    while (n--)
        *p++ = (unsigned char)c;
    return d;
}

void *memcpy(void *d, const void *s, unsigned n)
{
    unsigned char *a = (unsigned char *)d;
    const unsigned char *b = (const unsigned char *)s;
    while (n--)
        *a++ = *b++;
    return d;
}

void *__stack_chk_guard = (void *)0x0bad57ac;

void __stack_chk_fail(void)
{
    ExitProcess(3);
}

static HANDLE out_file;
static char buf[512];
static HWND g_frame, g_client, g_doc[2], g_pane[2];
static int g_answer;
/* Whether the document was the active one when the press now handled
 * reached it: WM_PARENTNOTIFY comes before the client activates it. */
static int g_was_active[2];
static DWORD g_start;

static void emit(const char *s)
{
    DWORD n;
    if (!out_file)
        return;
    WriteFile(out_file, s, (DWORD)lstrlenA(s), &n, NULL);
    FlushFileBuffers(out_file);
}

static const char *name_of(HWND h)
{
    if (!h)
        return "(none)";
    if (h == g_frame)
        return "frame";
    if (h == g_client)
        return "client";
    if (h == g_doc[0])
        return "doc A";
    if (h == g_doc[1])
        return "doc B";
    if (h == g_pane[0])
        return "pane A";
    if (h == g_pane[1])
        return "pane B";
    return "other";
}

static const char *answer_name(LRESULT r)
{
    return r == MA_ACTIVATE ? "MA_ACTIVATE" :
           r == MA_ACTIVATEANDEAT ? "MA_ACTIVATEANDEAT" :
           r == MA_NOACTIVATE ? "MA_NOACTIVATE" :
           r == MA_NOACTIVATEANDEAT ? "MA_NOACTIVATEANDEAT" : "0 or other";
}

static void line(HWND h, const char *what)
{
    wsprintfA(buf, "%6lu  %-7s %s\r\n", GetTickCount() - g_start, name_of(h), what);
    emit(buf);
}

/* What every window of the probe records before it does its own part. */
static void record(HWND h, UINT m, WPARAM w, LPARAM l)
{
    static char t[256];
    switch (m) {
    case WM_LBUTTONDOWN:
        line(h, "WM_LBUTTONDOWN");
        break;
    case WM_LBUTTONUP:
        line(h, "WM_LBUTTONUP");
        break;
    case WM_NCLBUTTONDOWN:
        wsprintfA(t, "WM_NCLBUTTONDOWN hit %d", (int)w);
        line(h, t);
        break;
    case WM_PARENTNOTIFY:
        if (LOWORD(w) == WM_LBUTTONDOWN) {
            if (h == g_doc[0] || h == g_doc[1])
                g_was_active[h == g_doc[1]] =
                    (HWND)SendMessageA(g_client, WM_MDIGETACTIVE, 0, 0) == h;
            line(h, "WM_PARENTNOTIFY of a press");
        }
        break;
    case WM_CHILDACTIVATE:
        line(h, "WM_CHILDACTIVATE");
        break;
    case WM_MDIACTIVATE:
        if (h == g_doc[0] || h == g_doc[1]) {
            wsprintfA(t, "WM_MDIACTIVATE %s", (HWND)l == h ? "taking it" : "losing it");
            line(h, t);
        }
        break;
    case WM_SETFOCUS:
        line(h, "WM_SETFOCUS");
        break;
    case WM_ACTIVATE:
        line(h, LOWORD(w) == WA_INACTIVE ? "WM_ACTIVATE losing it" :
                LOWORD(w) == WA_CLICKACTIVE ? "WM_ACTIVATE by a press" : "WM_ACTIVATE");
        break;
    }
    (void)l;
}

static HWND active_doc(void)
{
    return (HWND)SendMessageA(g_client, WM_MDIGETACTIVE, 0, 0);
}

static void mouse_activate(HWND h, WPARAM w, LPARAM l, LRESULT r, const char *by)
{
    static char t[256];
    wsprintfA(t, "WM_MOUSEACTIVATE top %s hit %d for message 0x%04X -> %s (%s); active doc %s",
              name_of((HWND)w), (int)(short)LOWORD(l), (unsigned)HIWORD(l),
              answer_name(r), by, name_of(active_doc()));
    line(h, t);
}

static LRESULT CALLBACK pane_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    record(h, m, w, l);
    if (m == WM_MOUSEACTIVATE && out_file) {
        int own = (h == g_pane[0]) ? 0 : 1;
        LRESULT r;
        if (g_answer && !g_was_active[own]) {
            r = g_answer;
            mouse_activate(h, w, l, r, "its own answer");
            return r;
        }
        r = DefWindowProcA(h, m, w, l);
        mouse_activate(h, w, l, r, "DefWindowProc");
        return r;
    }
    return DefWindowProcA(h, m, w, l);
}

static LRESULT CALLBACK doc_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    record(h, m, w, l);
    if (m == WM_MOUSEACTIVATE && out_file) {
        LRESULT r = DefMDIChildProcA(h, m, w, l);
        mouse_activate(h, w, l, r, "DefMDIChildProc");
        return r;
    }
    if (m == WM_SIZE) {
        int i = (h == g_doc[0]) ? 0 : 1;
        if (g_pane[i])
            MoveWindow(g_pane[i], 0, 0, LOWORD(l), HIWORD(l), TRUE);
    }
    return DefMDIChildProcA(h, m, w, l);
}

static LRESULT CALLBACK frame_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    record(h, m, w, l);
    if (m == WM_MOUSEACTIVATE && out_file) {
        LRESULT r = DefFrameProcA(h, g_client, m, w, l);
        mouse_activate(h, w, l, r, "DefFrameProc");
        return r;
    }
    return DefFrameProcA(h, g_client, m, w, l);
}

static void pump(int ms)
{
    DWORD end = GetTickCount() + (DWORD)ms;
    MSG msg;
    while (GetTickCount() < end) {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        Sleep(10);
    }
}

static char *arg(int want, char *dst, int cap)
{
    char *p = GetCommandLineA();
    int i = 0;
    for (;;) {
        int q = 0, n = 0;
        while (*p == ' ')
            p++;
        if (!*p)
            return NULL;
        if (*p == '"') {
            q = 1;
            p++;
        }
        while (*p && (q ? *p != '"' : *p != ' ')) {
            if (n < cap - 1)
                dst[n++] = *p;
            p++;
        }
        dst[n] = 0;
        if (*p)
            p++;
        if (i++ == want)
            return dst;
    }
}

static void probe_main(void)
{
    static char a1[64], a2[512];
    char *ans = arg(1, a1, sizeof a1);
    char *path = arg(2, a2, sizeof a2);
    WNDCLASSA wc;
    CLIENTCREATESTRUCT ccs;
    HINSTANCE inst = GetModuleHandleA(NULL);
    int i;

    g_answer = ans && ans[0] >= '0' && ans[0] <= '4' ? ans[0] - '0' : 0;

    memset(&wc, 0, sizeof wc);
    wc.hInstance = inst;
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.lpfnWndProc = frame_proc;
    wc.hbrBackground = (HBRUSH)(COLOR_APPWORKSPACE + 1);
    wc.lpszClassName = "mactframe";
    RegisterClassA(&wc);
    wc.lpfnWndProc = doc_proc;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "mactdoc";
    RegisterClassA(&wc);
    wc.lpfnWndProc = pane_proc;
    wc.lpszClassName = "mactpane";
    RegisterClassA(&wc);

    g_frame = CreateWindowExA(0, "mactframe", "mactprobe",
                              WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE,
                              20, 20, 600, 420, NULL, NULL, inst, NULL);
    memset(&ccs, 0, sizeof ccs);
    ccs.idFirstChild = 1000;
    g_client = CreateWindowExA(WS_EX_CLIENTEDGE, "MDICLIENT", NULL,
                               WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE,
                               0, 0, 592, 393, g_frame, NULL, inst, &ccs);
    for (i = 0; i < 2; i++) {
        g_doc[i] = CreateWindowExA(WS_EX_MDICHILD, "mactdoc", i ? "B" : "A",
                                   WS_VISIBLE, 10 + 260 * i, 10, 250, 200,
                                   g_client, NULL, inst, NULL);
        g_pane[i] = CreateWindowExA(0, "mactpane", NULL, WS_CHILD | WS_VISIBLE,
                                    0, 0, 240, 170, g_doc[i], NULL, inst, NULL);
    }
    SetForegroundWindow(g_frame);
    pump(700);

    g_start = GetTickCount();
    out_file = CreateFileA(path ? path : "Z:\\mact.txt", GENERIC_WRITE,
                           FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    if (out_file == INVALID_HANDLE_VALUE)
        ExitProcess(1);
    wsprintfA(buf, "== the pane of a document that is not active answers %s ==\r\n",
              g_answer ? answer_name(g_answer) : "as DefWindowProc");
    emit(buf);
    wsprintfA(buf, "start: active doc %s, focus %s, foreground %s\r\n",
              name_of(active_doc()), name_of(GetFocus()),
              GetForegroundWindow() == g_frame ? "frame" : "another window");
    emit(buf);
    {
        RECT r;
        for (i = 0; i < 2; i++) {
            GetWindowRect(g_pane[i], &r);
            wsprintfA(buf, "pane %c on screen %ld,%ld to %ld,%ld\r\n", 'A' + i,
                      r.left, r.top, r.right, r.bottom);
            emit(buf);
        }
        GetWindowRect(g_doc[0], &r);
        wsprintfA(buf, "doc A on screen %ld,%ld to %ld,%ld\r\n", r.left, r.top, r.right, r.bottom);
        emit(buf);
    }
    pump(40000);
    wsprintfA(buf, "end: active doc %s, focus %s\r\n", name_of(active_doc()), name_of(GetFocus()));
    emit(buf);
    CloseHandle(out_file);
    ExitProcess(0);
}

void WinMainCRTStartup(void)
{
    probe_main();
}
