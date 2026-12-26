#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include "movie.h"
#include "demo.h"
#include "window.h"
#include "audio.h"
#include "sources.h"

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

#include "camera.h"

static BOOL render(Surface *dest, Surface *art, HDC desktop, int sw, int sh, int w, int h, Camera *cam,
                   double t, BOOL demo, POINT origin, HWND hwnd, UINT flags) {
    HDC dst = dest->dc;
    POINT pt;
    BOOL down;
    HCURSOR cursor = NULL;
    if (demo) {
        double move = ease((t - 0.15) / 0.85) - ease((t - 3.3) / 1.25);
        pt = (POINT){(LONG)(660 + 690 * move), (LONG)(720 - 270 * move)};
        down = t >= 1 && t < 1.25;
        cursor = LoadCursorW(NULL, IDC_ARROW);
    } else if ((flags & NO_POINTER) && !(flags & (ZOOM | HIGHLIGHT))) {
        pt = (POINT){0, 0};
        down = FALSE;
    } else {
        CURSORINFO ci = {.cbSize = sizeof(ci)};
        if (!GetCursorInfo(&ci)) return FALSE;
        pt = ci.ptScreenPos;
        BOOL visible = !hwnd || GetAncestor(WindowFromPoint(pt), GA_ROOT) == hwnd;
        pt.x -= origin.x;
        pt.y -= origin.y;
        if (visible && (ci.flags & CURSOR_SHOWING)) cursor = ci.hCursor;
        down = (flags & (ZOOM | HIGHLIGHT)) && visible && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    }
    if (flags & NO_POINTER) cursor = NULL;
    View view = camera_view(cam, t, pt, down, sw, sh, flags & ZOOM);
    if (view.scale > 1) {
        if (desktop && !BitBlt(art->dc, 0, 0, sw, sh, desktop, origin.x, origin.y, SRCCOPY | CAPTUREBLT))
            return FALSE;
        if (!GdiFlush()) return FALSE;
        zoom_pixels(dest->pixels, art->pixels, w, h, sw, sh, view);
    } else if (!StretchBlt(dst, 0, 0, w, h, desktop ? desktop : art->dc, desktop ? origin.x : 0,
                           desktop ? origin.y : 0, sw, sh, desktop ? SRCCOPY | CAPTUREBLT : SRCCOPY))
        return FALSE;
    if ((flags & HIGHLIGHT) && t - cam->clicked < 0.52) {
        if (!GdiFlush()) return FALSE;
        click_ring(dest->pixels, w, h, project(view, cam->focus, w, h, sw, sh), t - cam->clicked);
    }
    POINT position = project(view, pt, w, h, sw, sh);
    if (cursor && position.x >= 0 && position.x < w && position.y >= 0 && position.y < h) {
        ICONINFO icon;
        if (GetIconInfo(cursor, &icon)) {
            DrawIconEx(dst, position.x - (int)icon.xHotspot, position.y - (int)icon.yHotspot, cursor, 0, 0, 0,
                       NULL, DI_NORMAL);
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

// A controlling process keeps stdin open and writes p, r or q. A broken
// pipe is also a graceful finish, so recording cannot outlive its host.
static void commands(HANDLE input, BOOL *paused) {
    if (!input) return;
    DWORD count, got;
    BYTE c;
    for (;;) {
        if (!PeekNamedPipe(input, NULL, 0, NULL, &count, NULL)) {
            stopped = 1;
            return;
        }
        if (!count) return;
        if (!ReadFile(input, &c, 1, &got, NULL) || !got || c == 'q') {
            stopped = 1;
            return;
        }
        if (c == 'p') *paused = TRUE;
        if (c == 'r') *paused = FALSE;
    }
}

static LONGLONG clock100(LONGLONG value, LONGLONG frequency) {
    return value / frequency * 10000000 + (value % frequency) * 10000000 / frequency;
}

static BOOL decode(WCHAR *out, int cap, const uint8_t *in, size_t len) {
    if (!len) {
        *out = 0;
        return TRUE;
    }
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)in, (int)len, out, cap - 1);
    if (!n) return FALSE;
    out[n] = 0;
    return TRUE;
}

int32_t rec_run(const uint8_t *utf8, size_t len, const uint8_t *target, size_t target_len, uint32_t kind,
                uint32_t duration_ms, uint32_t fps, uint32_t audio, uint32_t flags) {
    WCHAR path[32768], name[1024];
    if (!decode(path, ARRAYSIZE(path), utf8, len) || !decode(name, ARRAYSIZE(name), target, target_len))
        return 2;
    if (!*path) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        swprintf(path, ARRAYSIZE(path), L"clot-%04u%02u%02u-%02u%02u%02u-%03u.mp4", t.wYear, t.wMonth, t.wDay,
                 t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    }
    HANDLE pipe = NULL;
    if (flags & CONTROL) {
        pipe = GetStdHandle(STD_INPUT_HANDLE);
        if (GetFileType(pipe) != FILE_TYPE_PIPE) {
            fprintf(stderr, "--control needs a stdin pipe.\n");
            return 2;
        }
    }
    BOOL demo = kind == DEMO;
    if (!demo) SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (kind == CHOOSE) {
        if (pipe || (flags & JSON_OUTPUT) || !_isatty(_fileno(stdin))) {
            fprintf(stderr, "Specify --display, --window ID or --region X,Y,W,H.\n");
            return 2;
        }
        rec_inspect(1, 0);
        fprintf(stderr, "Window ID (empty to cancel): ");
        if (!fgetws(name, ARRAYSIZE(name), stdin)) return 2;
        name[wcscspn(name, L"\r\n")] = 0;
        if (!*name) return 2;
        kind = WINDOW;
    }
    HWND hwnd = NULL;
    POINT origin = {0};
    int sw = demo ? 1920 : GetSystemMetrics(SM_CXSCREEN), sh = demo ? 1080 : GetSystemMetrics(SM_CYSCREEN);
    if (kind == REGION && !region(name, &origin, &sw, &sh)) {
        fprintf(stderr, "Expected a visible region X,Y,WIDTH,HEIGHT in desktop pixels.\n");
        return 2;
    }
    if (kind == WINDOW && !(hwnd = select_window(name))) return 2;
    WindowSource window = {0};
    Movie movie = {.fps = fps, .sound = audio != 0, .hevc = (flags & HEVC) != 0};
    Surface art = {0}, frame = {0};
    HDC desktop = NULL;
    Mixer *m = NULL;
    BOOL com = FALSE, mf = FALSE, started = FALSE, paused = FALSE;
    UINT32 frames = 0, tick = 0,
           limit = duration_ms ? (UINT32)(((UINT64)duration_ms * fps + 500) / 1000) : UINT32_MAX;
    if (!limit) limit = 1;
    HRESULT hr;
    CHECK(RoInitialize(RO_INIT_MULTITHREADED));
    com = TRUE;
    CHECK(MFStartup(MF_VERSION, MFSTARTUP_FULL));
    mf = TRUE;
    if (hwnd) {
        CHECK(start_window(&window, hwnd));
        sw = window.size.Width;
        sh = window.size.Height;
    }
    CHECK(sw >= 2 && sh >= 2 && sw <= 32768 && sh <= 32768 ? S_OK : E_INVALIDARG);
    int max_h = flags & UHD ? 2160 : 1080, max_w = flags & UHD ? 3840 : 1920;
    double ratio = sw > max_w ? (double)max_w / sw : 1.0;
    if (sh * ratio > max_h) ratio = (double)max_h / sh;
    int w = (int)(sw * ratio + 0.5) & ~1, h = (int)(sh * ratio + 0.5) & ~1;
    movie.width = w;
    movie.height = h;
    CHECK(create_surface(&frame, w, h) ? S_OK : E_FAIL);
    SetStretchBltMode(frame.dc, COLORONCOLOR);
    if (demo || hwnd) {
        CHECK(create_surface(&art, sw, sh) ? S_OK : E_FAIL);
        if (demo)
            draw_landscape(art.dc);
        else
            CHECK(first_window_frame(&window, art.pixels));
    } else {
        if (flags & ZOOM) CHECK(create_surface(&art, sw, sh) ? S_OK : E_FAIL);
        desktop = GetDC(NULL);
        CHECK(desktop ? S_OK : E_FAIL);
    }
    if (audio) {
        m = calloc(1, sizeof(*m));
        CHECK(m ? S_OK : E_OUTOFMEMORY);
        m->both = audio == 3;
        for (int i = 0; i < 2; i++)
            if (audio & (1u << i)) CHECK(open_endpoint(&m->source[i], i));
    }
    if (!pipe) CHECK(SetConsoleCtrlHandler(interrupt, TRUE) ? S_OK : E_FAIL);
    hr = begin_movie(&movie, path);
    if (FAILED(hr)) goto done;
    started = TRUE;
    Camera camera = {.view = {1, 0, 0}, .clicked = -10};
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    LONGLONG start = counter();
    CHECK(switch_audio(m, TRUE, clock100(start, freq.QuadPart)));
    if (pipe) {
        fprintf(stderr, "ready\n");
        fflush(stderr);
    }
    if (!(flags & JSON_OUTPUT)) {
        printf("Recording %dx%d @ %u fps. %s\n", w, h, fps, pipe ? "Ready." : "Ctrl+C saves early.");
        fflush(stdout);
    }
    while (tick < limit && !stopped) {
        commands(pipe, &paused);
        if (stopped) break;
        if (paused) {
            CHECK(drain_audio(m));
            CHECK(write_audio(m, &movie, (LONGLONG)tick * RATE / fps));
            CHECK(switch_audio(m, FALSE, 0));
            if (m) memset(m->samples, 0, sizeof(m->samples));
            if (hwnd) suspend_window(&window);
            fprintf(stderr, "paused\n");
            fflush(stderr);
            while (paused && !stopped) {
                Sleep(15);
                commands(pipe, &paused);
            }
            if (stopped) break;
            if (hwnd) {
                if (!IsWindow(hwnd) || IsIconic(hwnd)) break;
                CHECK(resume_window(&window));
                CHECK(first_window_frame(&window, art.pixels));
            }
            start = counter() - (LONGLONG)tick * freq.QuadPart / fps;
            CHECK(switch_audio(m, TRUE, clock100(start, freq.QuadPart)));
            fprintf(stderr, "resumed\n");
            fflush(stderr);
        }
        LONGLONG due = start + (LONGLONG)tick * freq.QuadPart / fps;
        while (!stopped && !paused && counter() < due) {
            Sleep(1);
            commands(pipe, &paused);
            if (m && counter() + freq.QuadPart / 25 < due) CHECK(drain_audio(m));
        }
        if (stopped || paused) continue;
        if (hwnd) {
            RECT bounds;
            if (!IsWindow(hwnd) || IsIconic(hwnd) ||
                FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))))
                break;
            origin = (POINT){bounds.left, bounds.top};
            hr = window_pixels(&window, art.pixels);
            if (hr == HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE)) {
                fprintf(stderr, "Window size changed. Finishing the current take.\n");
                hr = S_OK;
                break;
            }
            if (FAILED(hr)) goto done;
        }
        CHECK(render(&frame, &art, desktop, sw, sh, w, h, &camera, (double)tick / fps, demo, origin, hwnd,
                     flags)
                  ? S_OK
                  : E_FAIL);
        UINT32 next = (UINT32)((counter() - start) * fps / freq.QuadPart);
        if (next <= tick) next = tick + 1;
        if (next > limit) next = limit;
        CHECK(drain_audio(m));
        CHECK(append_sample(&movie, movie.stream, frame.pixels, w * h * 4, tick, next, fps));
        tick = next;
        ++frames;
        // Allow 80 ms for WASAPI buffers before filling missing samples with silence.
        CHECK(write_audio(m, &movie, (LONGLONG)tick * RATE / fps - RATE * 80 / 1000));
    }
    CHECK(drain_audio(m));
    CHECK(write_audio(m, &movie, (LONGLONG)tick * RATE / fps));
done:
    close_audio(m);
    end_window(&window);
    if (started) {
        HRESULT final = IMFSinkWriter_Finalize(movie.writer);
        if (FAILED(final)) fprintf(stderr, "Finalize failed (0x%08lx)\n", (unsigned long) final);
        if (SUCCEEDED(hr)) hr = final;
    }
    RELEASE(movie.writer);
    if (movie.file) {
        IMFByteStream_Close(movie.file);
        RELEASE(movie.file);
        if (!frames) DeleteFileW(path);
    }
    if (!pipe) SetConsoleCtrlHandler(interrupt, FALSE);
    if (desktop) ReleaseDC(NULL, desktop);
    free_surface(&art);
    free_surface(&frame);
    if (mf) MFShutdown();
    if (com) RoUninitialize();
    if (FAILED(hr) || !frames) {
        if (!frames && SUCCEEDED(hr)) fprintf(stderr, "No frames recorded.\n");
        return 1;
    }
    if (flags & JSON_OUTPUT) {
        WIN32_FILE_ATTRIBUTE_DATA attr = {0};
        GetFileAttributesExW(path, GetFileExInfoStandard, &attr);
        printf("{\"bytes\":%llu,", (UINT64)attr.nFileSizeHigh << 32 | attr.nFileSizeLow);
        printf("\"path\":\"");
        print_text(path, TRUE);
        printf("\",\"width\":%u,\"height\":%u,\"fps\":%u,\"frames\":%u,\"duration_ms\":%llu,\"missed_ticks\":"
               "%u,\"audio\":\"%s\",\"codec\":\"%s\"}\n",
               movie.width, movie.height, fps, frames, (UINT64)tick * 1000 / fps, tick - frames,
               audio == 3   ? "both"
               : audio == 2 ? "mic"
               : audio      ? "system"
                            : "none",
               movie.hevc ? "hevc" : "h264");
    } else {
        printf("Saved %u frames in %.3f s (%u missed ticks) to ", frames, (double)tick / fps, tick - frames);
        print_text(path, FALSE);
        putchar('\n');
    }
    return 0;
}
