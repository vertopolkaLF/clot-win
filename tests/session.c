#include <assert.h>
#include "../engine/clot.h"

static int control(void *ctx, uint32_t event, const ClotProgress *p) {
    int *stage = ctx;
    if (event == CLOT_READY) *stage = 1;
    if (*stage == 1 && p->frames) *stage = 2;
    if (event == CLOT_PAUSED) *stage = 3;
    if (event == CLOT_RESUMED && *stage == 3) *stage = 4;
    if (*stage == 2) return CLOT_PAUSE;
    return p->frames >= 3 ? CLOT_STOP : CLOT_RUN;
}

int wmain(int argc, wchar_t **argv) {
    assert(argc == 2);
    int stage = 0;
    ClotProgress result = {0};
    ClotOptions options = {.path = argv[1], .fps = 30, .source = CLOT_WINDOW};
    assert(clot_record(&options, &result) < 0);
    options.source = CLOT_DEMO;
    options.control = control;
    options.context = &stage;
    options.duration_ms = 2000;
    assert(clot_record(&options, &result) == 0);
    assert(stage == 4 && result.frames == 3 && result.width == 1920);
    assert(clot_record(&options, &result) < 0);
    return 0;
}
