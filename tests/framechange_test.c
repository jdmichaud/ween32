/* A frame changed at run time: a style set with SetWindowLong(GWL_STYLE)
 * takes effect on the frame when SetWindowPos says SWP_FRAMECHANGED. The
 * window rectangle stays; the client area is laid out again inside it, the
 * window hears WM_SIZE once with its new client size, and the rows the
 * caption held are painted as client. */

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

static int g_sizes, g_size_w, g_size_h;

static LRESULT CALLBACK host_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_SIZE) {
        g_sizes++;
        g_size_w = LOWORD(lp);
        g_size_h = HIWORD(lp);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

/* A COLORREF (0x00BBGGRR) as the 0xRRGGBB a BMP pixel is read as. */
static unsigned rgb_of(COLORREF c)
{
    return (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
}

/* The colour at (x, y) of a 24-bit BMP the backend wrote. */
static int read_bmp(const char *path, int x, int y, unsigned *rgb)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    unsigned char head[54];
    int ok = fread(head, 1, 54, f) == 54;
    if (ok) {
        int w = head[18] | head[19] << 8 | head[20] << 16 | head[21] << 24;
        int h = head[22] | head[23] << 8 | head[24] << 16 | head[25] << 24;
        long stride = ((long)w * 3 + 3) & ~3L;
        unsigned char px[3];
        ok = fseek(f, 54 + (long)(h - 1 - y) * stride + (long)x * 3,
                   SEEK_SET) == 0 &&
             fread(px, 1, 3, f) == 3;
        *rgb = (unsigned)px[2] << 16 | (unsigned)px[1] << 8 | px[0];
    }
    fclose(f);
    return ok;
}

/* The size of a BMP the backend wrote. */
static int bmp_size(const char *path, int *w, int *h)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    unsigned char head[54];
    int ok = fread(head, 1, 54, f) == 54;
    if (ok) {
        *w = head[18] | head[19] << 8 | head[20] << 16 | head[21] << 24;
        *h = head[22] | head[23] << 8 | head[24] << 16 | head[25] << 24;
    }
    fclose(f);
    return ok;
}

int main(void)
{
    const char *bmp = "tests/framechange_test.bmp";
    setenv("WEEN32_DPI", "96", 1);
    ween_active_backend = ween_backend_headless();

    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = host_proc;
    wc.lpszClassName = "weenframe";
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    RegisterClassA(&wc);

    HWND wnd = CreateWindowExA(0, "weenframe", "frame", WS_OVERLAPPEDWINDOW,
                               30, 20, 400, 300, NULL, NULL, NULL, NULL);
    ShowWindow(wnd, SW_SHOW);

    CHECK(GetWindowLongA(wnd, GWL_STYLE) & WS_VISIBLE,
          "a window shown has WS_VISIBLE in its style");

    RECT before, r;
    GetClientRect(wnd, &before);
    int caption = GetSystemMetrics(SM_CYCAPTION);
    int frame = GetSystemMetrics(SM_CXFRAME);
    CHECK(before.right == 400 - 2 * frame &&
              before.bottom == 300 - 2 * frame - caption,
          "a captioned window: the client area is inside frame and caption");

    /* The window loses its caption and its sizing frame. */
    g_sizes = 0;
    LONG style = GetWindowLongA(wnd, GWL_STYLE);
    SetWindowLongA(wnd, GWL_STYLE,
                   (style & ~(LONG)(WS_CAPTION | WS_THICKFRAME)) | WS_POPUP);
    CHECK(g_sizes == 0, "SetWindowLong alone tells the window nothing");
    SetWindowPos(wnd, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    GetWindowRect(wnd, &r);
    CHECK(r.right - r.left == 400 && r.bottom - r.top == 300,
          "the window rectangle stays");
    GetClientRect(wnd, &r);
    CHECK(r.right == 400 && r.bottom == 300,
          "the client area is the whole window");
    CHECK(g_sizes == 1 && g_size_w == 400 && g_size_h == 300,
          "WM_SIZE, once, with the new client size");

    /* The same call with nothing changed says nothing. */
    SetWindowPos(wnd, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    CHECK(g_sizes == 1, "a frame that did not change: no WM_SIZE");

    ween_flush_paint();
    ween_surface_write_bmp(&wnd->surface, bmp);
    unsigned top = 0, middle = 0;
    int read = read_bmp(bmp, 200, 8, &top) && read_bmp(bmp, 200, 150, &middle);
    CHECK(read && top == rgb_of(GetSysColor(COLOR_WINDOW)),
          "the rows of the caption are the client's");
    CHECK(read && middle == top, "as the rest of it");

    /* And back: the caption returns, with one WM_SIZE of the first size. */
    SetWindowLongA(wnd, GWL_STYLE, style);
    SetWindowPos(wnd, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    GetClientRect(wnd, &r);
    CHECK(r.right == before.right && r.bottom == before.bottom,
          "the caption back: the client area as at first");
    CHECK(g_sizes == 2 && g_size_w == before.right && g_size_h == before.bottom,
          "and WM_SIZE says so");

    /* A size changed in the same call is told once, by the move. */
    SetWindowLongA(wnd, GWL_STYLE,
                   (style & ~(LONG)(WS_CAPTION | WS_THICKFRAME)) | WS_POPUP);
    SetWindowPos(wnd, NULL, 0, 0, 500, 350,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);
    CHECK(g_sizes == 3 && g_size_w == 500 && g_size_h == 350,
          "a new size with the new frame: one WM_SIZE");

    remove(bmp);
    DestroyWindow(wnd);

    /* A maximised window going full screen: without its caption it covers
     * the screen, and the picture is the whole of it; with the caption
     * back at its maximised place, the picture is the work area again. */
    setenv("WEEN32_BMP", bmp, 1);
    ween_active_backend = ween_backend_headless();
    HWND full = CreateWindowExA(0, "weenframe", "full", WS_OVERLAPPEDWINDOW,
                                0, 0, 400, 300, NULL, NULL, NULL, NULL);
    ShowWindow(full, SW_SHOWMAXIMIZED);
    RECT max_rect;
    GetWindowRect(full, &max_rect);
    style = GetWindowLongA(full, GWL_STYLE);
    SetWindowLongA(full, GWL_STYLE,
                   (style & ~(LONG)(WS_CAPTION | WS_THICKFRAME)) | WS_POPUP);
    SetWindowPos(full, NULL, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                 GetSystemMetrics(SM_CYSCREEN),
                 SWP_NOZORDER | SWP_FRAMECHANGED);
    GetClientRect(full, &r);
    CHECK(r.right == 1024 && r.bottom == 768,
          "full screen: the client area is the screen");
    ween_flush_paint();
    int bw = 0, bh = 0;
    CHECK(bmp_size(bmp, &bw, &bh) && bw == 1024 && bh == 768,
          "and so is the picture");
    SetWindowLongA(full, GWL_STYLE, style);
    SetWindowPos(full, NULL, max_rect.left, max_rect.top,
                 max_rect.right - max_rect.left, max_rect.bottom - max_rect.top,
                 SWP_NOZORDER | SWP_FRAMECHANGED);
    GetClientRect(full, &r);
    CHECK(IsZoomed(full) && r.right == 1024 && r.bottom == 721,
          "back: maximised, with the client area it had");
    ween_flush_paint();
    CHECK(bmp_size(bmp, &bw, &bh) && bw == 1024 && bh == 740,
          "and the picture is the work area");
    remove(bmp);
    DestroyWindow(full);
    if (g_failures)
        printf("%d FAILED\n", g_failures);
    return g_failures != 0;
}
