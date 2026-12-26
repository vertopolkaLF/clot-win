#include <io.h>
#include <errno.h>
#include <wchar.h>

enum { CHOOSE, DEMO, DISPLAY, WINDOW, REGION };
enum { NO_POINTER = 1, ZOOM = 2, JSON_OUTPUT = 4, CONTROL = 8, UHD = 16, HEVC = 32, HIGHLIGHT = 64 };

static void print_text(const WCHAR *str, BOOL json) {
    int n = WideCharToMultiByte(CP_UTF8, 0, str, -1, NULL, 0, NULL, NULL);
    char *buf = malloc(n);
    if (!buf) return;
    WideCharToMultiByte(CP_UTF8, 0, str, -1, buf, n, NULL, NULL);
    for (const unsigned char *s = (unsigned char *)buf; *s; s++) {
        if (*s < 32) {
            if (json)
                printf("\\u%04x", *s);
            else
                putchar(' ');
        } else {
            if (json && (*s == '\\' || *s == '"')) putchar('\\');
            putchar(*s);
        }
    }
    free(buf);
}

typedef struct {
    const WCHAR *title;
    HWND id, match;
    unsigned count;
    BOOL json;
} WindowList;

static BOOL CALLBACK list_window(HWND hwnd, LPARAM param) {
    WindowList *list = (WindowList *)param;
    WCHAR name[1024];
    DWORD cloaked = 0;
    RECT rect;
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || !GetWindowRect(hwnd, &rect) || IsRectEmpty(&rect) ||
        !GetWindowTextW(hwnd, name, ARRAYSIZE(name)))
        return TRUE;
    DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    if (cloaked) return TRUE;
    if (list->title) {
        if (list->id ? list->id != hwnd : _wcsicmp(name, list->title) != 0) return TRUE;
        list->match = hwnd;
    } else {
        if (list->json)
            printf("%s{\"id\":%llu,\"title\":\"", list->count ? "," : "", (UINT64)hwnd);
        else
            printf("%10llu   ", (UINT64)hwnd);
        print_text(name, list->json);
        printf("%s", list->json ? "\"}" : "\n");
    }
    list->count++;
    return TRUE;
}

static BOOL endpoint_exists(BOOL mic) {
    IMMDeviceEnumerator *devices = NULL;
    IMMDevice *endpoint = NULL;
    HRESULT hr = CoCreateInstance(&device_class, NULL, CLSCTX_ALL, &device_enum, (void **)&devices);
    if (SUCCEEDED(hr))
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(devices, mic ? eCapture : eRender, eConsole,
                                                         &endpoint);
    RELEASE(endpoint);
    RELEASE(devices);
    return SUCCEEDED(hr);
}

int32_t rec_inspect(uint32_t command, int32_t json) {
    if (command) {
        WindowList list = {.json = json};
        if (json) putchar('[');
        EnumWindows(list_window, (LPARAM)&list);
        if (json) puts("]");
        return 0;
    }
    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    HRESULT mf = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    BOOL output = endpoint_exists(FALSE), mic = endpoint_exists(TRUE);
    static const IID statics = {0x2224a540, 0x5974, 0x49aa, {0xb2, 0x32, 0x08, 0x82, 0x53, 0x6f, 0x4c, 0xb5}};
    WC(IGraphicsCaptureSessionStatics) *s = NULL;
    boolean supported = FALSE;
    if (SUCCEEDED(factory(L"Windows.Graphics.Capture.GraphicsCaptureSession", &statics, (void **)&s))) {
        s->lpVtbl->IsSupported(s, &supported);
        RELEASE(s);
    }
    if (json)
        printf("{\"media_foundation\":%s,\"window_capture\":%s,\"playback_device\":%s,\"microphone_device\":%"
               "s}\n",
               SUCCEEDED(mf) ? "true" : "false", supported ? "true" : "false", output ? "true" : "false",
               mic ? "true" : "false");
    else
        printf(
            "Media Foundation: %s\nWindow capture: %s\nDefault playback device: %s\nDefault microphone: %s\n",
            SUCCEEDED(mf) ? "ready" : "unavailable", supported ? "supported" : "unavailable",
            output ? "found" : "none", mic ? "found" : "none");
    if (SUCCEEDED(mf)) MFShutdown();
    RoUninitialize();
    return FAILED(mf);
}

static HWND select_window(const WCHAR *name) {
    WCHAR *end;
    UINT64 value = wcstoull(name, &end, 10);
    WindowList list = {.title = name, .id = *end ? NULL : (HWND)value};
    EnumWindows(list_window, (LPARAM)&list);
    if (list.count != 1) {
        fprintf(stderr, "Expected one visible window, found %u. Use clot windows and pass its numeric ID.\n",
                list.count);
        return NULL;
    }
    return list.match;
}

static BOOL region(const WCHAR *text, POINT *origin, int *width, int *height) {
    LONG values[4];
    for (int i = 0; i < 4; i++) {
        WCHAR *end;
        errno = 0;
        values[i] = wcstol(text, &end, 10);
        if (errno || text == end || *end != (i == 3 ? 0 : L',')) return FALSE;
        text = end + 1;
    }
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    if (values[0] < x || values[1] < y || values[2] < 2 || values[3] < 2 ||
        (LONGLONG)values[0] + values[2] > x + GetSystemMetrics(SM_CXVIRTUALSCREEN) ||
        (LONGLONG)values[1] + values[3] > y + GetSystemMetrics(SM_CYVIRTUALSCREEN))
        return FALSE;
    *origin = (POINT){values[0], values[1]};
    *width = values[2];
    *height = values[3];
    return TRUE;
}
