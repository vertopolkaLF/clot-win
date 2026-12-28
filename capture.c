#include "engine/clot.c"
#include "sources.h"

static volatile LONG stopped;

static BOOL WINAPI interrupt(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    InterlockedExchange(&stopped, 1);
    return TRUE;
}

// A controlling process keeps stdin open and writes p, r or q. A broken
// pipe is also a graceful finish, so recording cannot outlive its host.
static void commands(HANDLE input, BOOL *paused, UINT *sources) {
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
        if (sources && c >= '0' && c <= '3') *sources = c - '0';
        if (c == 'p') *paused = TRUE;
        if (c == 'r') *paused = FALSE;
    }
}

typedef struct { HANDLE pipe; BOOL paused; UINT fps, flags, sources; } Cli;

static int cli_control(void *ctx, UINT event, const ClotProgress *p) {
    Cli *cli = ctx;
    UINT failed = (event >> CLOT_FAILED_SHIFT) & 3;
    if (failed) {
        cli->sources &= ~failed;
        fprintf(stderr, "audio_failed %u\n", failed);
        fflush(stderr);
    }
    event &= 0xff;
    if (cli->pipe && event) {
        fprintf(stderr, "%s\n", event == CLOT_READY ? "ready" : event == CLOT_PAUSED ? "paused" : "resumed");
        fflush(stderr);
    }
    if (event == CLOT_READY && !(cli->flags & JSON_OUTPUT)) {
        printf("Recording %ux%u @ %u fps. %s\n", p->width, p->height, cli->fps, cli->pipe ? "Ready." : "Ctrl+C saves early.");
        fflush(stdout);
    }
    BOOL live = (cli->flags & CLOT_LIVE_AUDIO) != 0;
    commands(cli->pipe, &cli->paused, live ? &cli->sources : NULL);
    if (stopped) return CLOT_STOP;
    return (cli->paused ? CLOT_PAUSE : CLOT_RUN) | (live ? cli->sources << CLOT_AUDIO_SHIFT : 0);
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
    Cli cli = {pipe, FALSE, fps, flags, audio};
    ClotOptions options = {path, NULL, hwnd, origin.x, origin.y, sw, sh,
        demo ? CLOT_DEMO : hwnd ? CLOT_WINDOW : CLOT_REGION, duration_ms, fps, audio, flags, cli_control, &cli, NULL};
    ClotProgress progress;
    stopped = 0;
    if (!pipe && !SetConsoleCtrlHandler(interrupt, TRUE)) return 1;
    CaptureStats stats = {0};
    HRESULT hr = record_stats(&options, &progress, &stats);
    if (!pipe) SetConsoleCtrlHandler(interrupt, FALSE);
    if (hr != S_OK) {
        fprintf(stderr, "Recording failed (0x%08lx).\n", (unsigned long)hr);
        return 1;
    }
    UINT frames = progress.frames, tick = progress.ticks;
    if (flags & JSON_OUTPUT) {
        WIN32_FILE_ATTRIBUTE_DATA attr = {0};
        GetFileAttributesExW(path, GetFileExInfoStandard, &attr);
        printf("{\"bytes\":%llu,", (UINT64)attr.nFileSizeHigh << 32 | attr.nFileSizeLow);
        printf("\"path\":\"");
        print_text(path, TRUE);
        printf("\",\"width\":%u,\"height\":%u,\"fps\":%u,\"frames\":%u,\"duration_ms\":%llu,\"missed_ticks\":"
               "%u,\"idle_ticks\":%u,\"pipeline\":\"%s\",\"audio\":\"%s\",\"codec\":\"%s\"}\n",
               progress.width, progress.height, fps, frames, (UINT64)tick * 1000 / fps, tick - frames - stats.idle,
               stats.idle, stats.gpu ? "d3d11" : "cpu", flags & CLOT_LIVE_AUDIO ? "live" : audio == 3   ? "both"
               : audio == 2 ? "mic"
               : audio      ? "system"
                            : "none",
               flags & CLOT_HEVC ? "hevc" : "h264");
    } else {
        printf("Saved %u frames in %.3f s (%u missed ticks) to ", frames, (double)tick / fps, tick - frames - stats.idle);
        print_text(path, FALSE);
        putchar('\n');
    }
    return 0;
}
