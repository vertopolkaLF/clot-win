// Exercise the public API with a muted live session and synthetic track data.
// Optional fourth argument: a private, offscreen HWND supplied by the test.
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../engine/clot.h"

static int muted(void *ctx, uint32_t event, const ClotProgress *p) {
    int *ready = ctx;
    assert((event >> CLOT_FAILED_SHIFT) == 0);
    if (event == CLOT_READY) ++*ready;
    assert(p->frames <= p->ticks);
    return CLOT_RUN;
}

int wmain(int argc, wchar_t **argv) {
    assert(argc == 4 || argc == 5);
    HANDLE tracks = CreateFileW(argv[2], GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW,
                                FILE_FLAG_DELETE_ON_CLOSE, NULL);
    assert(tracks != INVALID_HANDLE_VALUE);
    int ready = 0;
    ClotOptions o = {.path = argv[1], .fps = 60, .duration_ms = 2000, .source = CLOT_DEMO,
                     .flags = CLOT_LIVE_AUDIO | CLOT_NO_POINTER, .context = &ready, .tracks = tracks};
    if (argc == 5) {
        o.source = CLOT_WINDOW;
        o.window = (void *)(uintptr_t)_wcstoui64(argv[4], NULL, 10);
    }
    ClotProgress p = {0};
    assert(clot_record(&o, &p) == E_INVALIDARG);
    o.control = muted;
    assert(clot_record(&o, &p) == S_OK && ready == 1 && p.ticks == 120);
    if (argc == 5) assert(p.frames > 0 && p.frames <= 10);
    LARGE_INTEGER size;
    assert(GetFileSizeEx(tracks, &size) && size.QuadPart == 96000 * 8);
    assert(SetFilePointer(tracks, 0, NULL, FILE_BEGIN) == 0);
    short block[480][4];
    for (int i = 0; i < 480; ++i) {
        block[i][0] = i % 96 < 48 ? 9000 : -9000;
        block[i][1] = block[i][2] = 0;
        block[i][3] = i % 48 < 24 ? 6000 : -6000;
    }
    for (int j = 0; j < 200; ++j) {
        DWORD count;
        assert(WriteFile(tracks, block, sizeof(block), &count, NULL) && count == sizeof(block));
    }
    assert(clot_mix(argv[1], tracks, argv[3], 0) == E_INVALIDARG);
    for (int mask = 1; mask <= 3; ++mask) {
        wchar_t path[1024];
        swprintf(path, 1024, L"%ls\\mix%d.mp4", argv[3], mask);
        assert(clot_mix(argv[1], tracks, path, mask) == S_OK);
        assert(FAILED(clot_mix(argv[1], tracks, path, mask)));
    }
    CloseHandle(tracks);
    assert(GetFileAttributesW(argv[2]) == INVALID_FILE_ATTRIBUTES);
    return 0;
}
