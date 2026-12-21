/* Opens a fixed window at one size, gives it another before it is shown, and
 * stays up for tests/x11_hints.sh to read its size hints. */

#define _DEFAULT_SOURCE /* usleep */

#include <string.h>
#include <unistd.h>

#include <ween32.h>

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    return DefWindowProcA(h, m, w, l);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASSA wc;
    MSG msg;
    HWND w;
    int i;
    (void)prev;
    (void)cmd;
    (void)show;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.lpszClassName = "hints";
    RegisterClassA(&wc);
    w = CreateWindowExA(0, "hints", "hints probe", WS_CAPTION | WS_SYSMENU, 50,
                        50, 200, 120, NULL, NULL, inst, NULL);
    SetWindowPos(w, NULL, 0, 0, 330, 104, SWP_NOMOVE | SWP_NOZORDER);
    ShowWindow(w, SW_SHOW);
    for (i = 0; i < 100; i++) {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageA(&msg);
        usleep(50000);
    }
    return 0;
}
