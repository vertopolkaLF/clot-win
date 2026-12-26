#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include "movie.h"
#include "demo.h"

typedef struct {
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ previous;
    void *pixels;
} Surface;

static BOOL create_surface(Surface *s, int w, int h) {
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER),
                                     .biWidth = w,
                                     .biHeight = -h,
                                     .biPlanes = 1,
                                     .biBitCount = 32,
                                     .biCompression = BI_RGB}};
    s->dc = CreateCompatibleDC(NULL);
    if (!s->dc) return FALSE;
    s->bitmap = CreateDIBSection(s->dc, &info, DIB_RGB_COLORS, &s->pixels, NULL, 0);
    if (!s->bitmap) return FALSE;
    s->previous = SelectObject(s->dc, s->bitmap);
    return s->previous != NULL;
}

static void free_surface(Surface *s) {
    if (s->previous) SelectObject(s->dc, s->previous);
    if (s->bitmap) DeleteObject(s->bitmap);
    if (s->dc) DeleteDC(s->dc);
}

static double ease(double t) {
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    return t * t * (3 - 2 * t);
}

typedef struct {
    POINT focus, anchor, previous;
    double zoom, previous_zoom;
    double clicked;
    BOOL down;
} Camera;

static BOOL render(HDC dst, HDC src, int sw, int sh, int w, int h, Camera *cam, double t, BOOL demo) {
    POINT pt;
    BOOL down;
    HCURSOR cursor = NULL;
    if (demo) {
        double move = ease((t - 0.15) / 0.85) - 0.6 * ease((t - 2.6) / 1.4);
        pt = (POINT){(LONG)(660 + 690 * move), (LONG)(720 - 270 * move)};
        down = t >= 1 && t < 1.25;
        cursor = LoadCursorW(NULL, IDC_ARROW);
    } else {
        CURSORINFO ci = {.cbSize = sizeof(ci)};
        if (!GetCursorInfo(&ci)) return FALSE;
        pt = ci.ptScreenPos;
        if (ci.flags & CURSOR_SHOWING) cursor = ci.hCursor;
        down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    }
    if (down && !cam->down && pt.x >= 0 && pt.x < sw && pt.y >= 0 && pt.y < sh) {
        // Start a new click from the current crop, including during a zoom.
        cam->previous = cam->anchor;
        cam->previous_zoom = cam->zoom;
        cam->clicked = t;
        cam->focus = pt;
    }
    cam->down = down;
    double age = t - cam->clicked;
    double enter = ease(age / 0.38);
    cam->anchor.x = (LONG)(cam->previous.x + (cam->focus.x - cam->previous.x) * enter);
    cam->anchor.y = (LONG)(cam->previous.y + (cam->focus.y - cam->previous.y) * enter);
    cam->zoom = (cam->previous_zoom + (0.65 - cam->previous_zoom) * enter) * (1 - ease((age - 1.15) / 0.65));
    double scale = 1 + cam->zoom;
    int cw = (int)(sw / scale + 0.5), ch = (int)(sh / scale + 0.5);
    int x = MulDiv(cam->anchor.x, sw - cw, sw), y = MulDiv(cam->anchor.y, sh - ch, sh);
    if (!StretchBlt(dst, 0, 0, w, h, src, x, y, cw, ch, demo ? SRCCOPY : SRCCOPY | CAPTUREBLT)) return FALSE;
    if (age < 0.48) {
        int r = 12 + (int)(48 * ease(age / 0.48));
        int cx = MulDiv(cam->focus.x - x, w, cw), cy = MulDiv(cam->focus.y - y, h, ch);
        HPEN ring = CreatePen(PS_SOLID, 5 - (int)(4 * ease(age / 0.48)), RGB(255, 255, 255));
        HGDIOBJ pen = SelectObject(dst, ring);
        HGDIOBJ brush = SelectObject(dst, GetStockObject(NULL_BRUSH));
        Ellipse(dst, cx - r, cy - r, cx + r, cy + r);
        SelectObject(dst, brush);
        SelectObject(dst, pen);
        DeleteObject(ring);
    }
    if (cursor && pt.x >= x && pt.x < x + cw && pt.y >= y && pt.y < y + ch) {
        ICONINFO icon;
        if (GetIconInfo(cursor, &icon)) {
            DrawIconEx(dst, MulDiv(pt.x - x, w, cw) - (int)icon.xHotspot,
                       MulDiv(pt.y - y, h, ch) - (int)icon.yHotspot, cursor, 0, 0, 0, NULL, DI_NORMAL);
            if (icon.hbmColor) DeleteObject(icon.hbmColor);
            DeleteObject(icon.hbmMask);
        }
    }
    return GdiFlush();
}

static volatile LONG stopped;

static BOOL WINAPI interrupt(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    InterlockedExchange(&stopped, 1);
    return TRUE;
}

static LONGLONG counter(void) {
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}

int32_t rec_run(const uint8_t *utf8, size_t len, uint32_t seconds, uint32_t fps, int32_t demo) {
    WCHAR path[32768];
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)utf8, (int)len, path,
                                ARRAYSIZE(path) - 1);
    if (!n) {
        fprintf(stderr, "Invalid output path.\n");
        return 2;
    }
    path[n] = 0;
    if (!demo) SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int sw = demo ? 1920 : GetSystemMetrics(SM_CXSCREEN);
    int sh = demo ? 1080 : GetSystemMetrics(SM_CYSCREEN);
    if (sw < 2 || sh < 2) return 1;
    double ratio = 1.0;
    if (sw > 1920) ratio = 1920.0 / sw;
    if (sh * ratio > 1080) ratio = 1080.0 / sh;
    int w = (int)(sw * ratio + 0.5) & ~1, h = (int)(sh * ratio + 0.5) & ~1;
    Movie movie = {.width = w, .height = h, .fps = fps};
    Surface art = {0}, frame = {0};
    HDC desktop = NULL;
    BOOL com = FALSE, mf = FALSE, started = FALSE;
    UINT32 frames = 0, tick = 0, limit = seconds * fps;
    HRESULT hr;
    CHECK(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    com = TRUE;
    CHECK(MFStartup(MF_VERSION, MFSTARTUP_FULL));
    mf = TRUE;
    CHECK(create_surface(&frame, w, h) ? S_OK : E_FAIL);
    SetStretchBltMode(frame.dc, COLORONCOLOR);
    if (demo) {
        CHECK(create_surface(&art, sw, sh) ? S_OK : E_FAIL);
        draw_landscape(art.dc);
    } else {
        desktop = GetDC(NULL);
        CHECK(desktop ? S_OK : E_FAIL);
    }
    CHECK(SetConsoleCtrlHandler(interrupt, TRUE) ? S_OK : E_FAIL);
    hr = begin_movie(&movie, path);
    if (FAILED(hr)) goto done;
    started = TRUE;
    Camera camera = {.clicked = -10};
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    printf("%s %dx%d @ %u fps, up to %u s. Ctrl+C to save.\n", demo ? "Demo" : "Primary screen", w, h, fps,
           seconds);
    fflush(stdout);
    LONGLONG start = counter();
    while (tick < limit && !stopped) {
        LONGLONG due = start + tick * freq.QuadPart / fps;
        while (!stopped && counter() < due)
            Sleep(1);
        if (stopped) break;
        CHECK(render(frame.dc, demo ? art.dc : desktop, sw, sh, w, h, &camera, (double)tick / fps, demo)
                  ? S_OK
                  : E_FAIL);
        // Keep the wall clock timeline if capture or encoding falls behind.
        UINT32 next = (UINT32)((counter() - start) * fps / freq.QuadPart);
        if (next <= tick) next = tick + 1;
        if (next > limit) next = limit;
        hr = append_frame(&movie, frame.pixels, tick, next);
        if (FAILED(hr)) goto done;
        tick = next;
        ++frames;
    }
done:
    if (started) {
        HRESULT final = IMFSinkWriter_Finalize(movie.writer);
        if (FAILED(final)) fprintf(stderr, "Finalize failed (0x%08lx)\n", (unsigned long) final);
        if (SUCCEEDED(hr)) hr = final;
    }
    if (movie.writer) IMFSinkWriter_Release(movie.writer);
    if (movie.file) {
        IMFByteStream_Close(movie.file);
        IMFByteStream_Release(movie.file);
        if (!frames) DeleteFileW(path);
    }
    SetConsoleCtrlHandler(interrupt, FALSE);
    if (desktop) ReleaseDC(NULL, desktop);
    free_surface(&art);
    free_surface(&frame);
    if (mf) MFShutdown();
    if (com) CoUninitialize();
    if (FAILED(hr) || !frames) return 1;
    printf("Saved %u frames in %.3f s of video (%u missed ticks).\n", frames, (double)tick / fps,
           tick - frames);
    return 0;
}
