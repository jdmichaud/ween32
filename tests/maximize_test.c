/* A maximised window, as Windows 2000 shows one on the reference machine:
 * it fills the work area (the 1024x768 screen less a taskbar of 28 pixels)
 * with its sizing frame just off the screen, its caption at the top of the
 * picture, and WM_SIZE saying SIZE_MAXIMIZED. A script's coordinates are
 * those of the picture, and the window manager cannot resize it. */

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

static WPARAM g_size_kind = 99;
static int g_size_w, g_size_h;
static int g_down_x = -1, g_down_y = -1;

static LRESULT CALLBACK host_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SIZE:
        g_size_kind = wp;
        g_size_w = LOWORD(lp);
        g_size_h = HIWORD(lp);
        return 0;
    case WM_LBUTTONDOWN:
        g_down_x = (short)LOWORD(lp);
        g_down_y = (short)HIWORD(lp);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/* A COLORREF (0x00BBGGRR) as the 0xRRGGBB a BMP pixel is read as. */
static unsigned rgb_of(COLORREF c)
{
    return (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
}

/* Width, height and the colour at (x, y) of a 24-bit BMP the backend wrote. */
static int read_bmp(const char *path, int *w, int *h, int x, int y,
                    unsigned *rgb)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    unsigned char head[54];
    int ok = fread(head, 1, 54, f) == 54;
    if (ok) {
        *w = head[18] | head[19] << 8 | head[20] << 16 | head[21] << 24;
        *h = head[22] | head[23] << 8 | head[24] << 16 | head[25] << 24;
        long stride = ((long)*w * 3 + 3) & ~3L;
        unsigned char px[3];
        ok = fseek(f, 54 + (long)(*h - 1 - y) * stride + (long)x * 3,
                   SEEK_SET) == 0 &&
             fread(px, 1, 3, f) == 3;
        *rgb = (unsigned)px[2] << 16 | (unsigned)px[1] << 8 | px[0];
    }
    fclose(f);
    return ok;
}

int main(void)
{
    const char *bmp = "tests/maximize_test.bmp";
    setenv("WEEN32_DPI", "96", 1);
    setenv("WEEN32_BMP", bmp, 1);
    /* a press at (10, 25) of the picture, then a window manager's resize */
    setenv("WEEN32_SCRIPT", "d:10,25 u:10,25 r:500,400", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = host_proc;
    wc.lpszClassName = "weenmax";
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    RegisterClassA(&wc);

    RECT work;
    CHECK(SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0) &&
              work.left == 0 && work.top == 0 && work.right == 1024 &&
              work.bottom == 740,
          "the work area is the screen less a taskbar of 28 pixels");
    CHECK(GetSystemMetrics(SM_CXFRAME) == 4 && GetSystemMetrics(SM_CYFRAME) == 4,
          "a sizing frame is 4 pixels");
    CHECK(GetSystemMetrics(SM_CXMAXIMIZED) == 1032 &&
              GetSystemMetrics(SM_CYMAXIMIZED) == 748,
          "a maximised window is the work area and its frame");

    HWND wnd = CreateWindowExA(0, "weenmax", "maximised", WS_OVERLAPPEDWINDOW,
                               30, 20, 400, 300, NULL, NULL, NULL, NULL);
    ShowWindow(wnd, SW_SHOWMAXIMIZED);
    CHECK(IsZoomed(wnd), "SW_SHOWMAXIMIZED maximises");

    RECT r;
    GetWindowRect(wnd, &r);
    CHECK(r.left == -4 && r.top == -4 && r.right == 1028 && r.bottom == 744,
          "the window rectangle has its frame off the screen");
    GetClientRect(wnd, &r);
    CHECK(r.right == 1024 && r.bottom == 721, "the client area is 1024x721");
    CHECK(g_size_kind == SIZE_MAXIMIZED && g_size_w == 1024 && g_size_h == 721,
          "WM_SIZE says SIZE_MAXIMIZED, with the client size");

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0))
        DispatchMessageA(&msg);

    CHECK(g_down_x == 10 && g_down_y == 6,
          "a script's point is a point of the picture");
    CHECK(wnd->w == 1032 && wnd->h == 748,
          "the window manager cannot resize a maximised window");

    int bw = 0, bh = 0;
    unsigned top_left = 0, below = 0;
    int read = read_bmp(bmp, &bw, &bh, 0, 0, &top_left) &&
               read_bmp(bmp, &bw, &bh, 0, 19, &below);
    CHECK(read && bw == 1024 && bh == 740,
          "the picture is the work area, without the frame");
    CHECK(read && top_left == rgb_of(GetSysColor(COLOR_ACTIVECAPTION)),
          "the caption starts at the top left of the picture");
    CHECK(read && below == rgb_of(GetSysColor(COLOR_BTNFACE)),
          "and the client area right under its 19 rows");
    remove(bmp);

    SendMessageA(wnd, WM_SYSCOMMAND, SC_RESTORE, 0);
    GetWindowRect(wnd, &r);
    CHECK(!IsZoomed(wnd) && r.right - r.left == 400 && r.bottom - r.top == 300,
          "SC_RESTORE gives the window its size back");
    CHECK(g_size_kind == SIZE_RESTORED, "and WM_SIZE says SIZE_RESTORED");

    SendMessageA(wnd, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
    GetWindowRect(wnd, &r);
    CHECK(IsZoomed(wnd) && r.left == -4 && r.right == 1028,
          "SC_MAXIMIZE maximises as SW_SHOWMAXIMIZED does");

    if (g_failures)
        printf("%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}
