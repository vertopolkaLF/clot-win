// Compile this test with the Windows SDK. No playback or microphone access.
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <assert.h>
#include "../engine/movie.h"
#define RELEASE(o)                                                                                           \
    do {                                                                                                     \
        if (o) IUnknown_Release((IUnknown *)(o));                                                            \
    } while (0)
#include "../engine/audio.h"

int wmain(int argc, WCHAR **argv) {
    assert(argc == 2);
    HRESULT hr;
    Movie movie = {.width = 320, .height = 180, .fps = 25, .sound = TRUE};
    static Mixer m = {.both = TRUE};
    static DWORD pixels[320 * 180];
    WAVEFORMATEX mono = {.nSamplesPerSec = 44100, .nChannels = 1, .nBlockAlign = 2};
    WAVEFORMATEX stereo = {.nSamplesPerSec = 48000, .nChannels = 2, .nBlockAlign = 8};
    Endpoint a = {.format = &mono}, b = {.format = &stereo, .floating = TRUE};
    short voice[441];
    float loopback[480][2];
    for (int i = 0; i < 441; i++)
        voice[i] = i % 40 < 20 ? 8192 : -8192;
    for (int i = 0; i < 480; i++) {
        loopback[i][0] = 0;
        loopback[i][1] = i % 64 < 32 ? 0.5f : -0.5f;
    }
    CHECK(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    CHECK(MFStartup(MF_VERSION, MFSTARTUP_FULL));
    CHECK(begin_movie(&movie, argv[1]));
    for (int i = 0; i < 50; i++) {
        for (int j = 0; j < 4; j++) {
            LONGLONG t = (i * 4 + j) * 100000LL;
            if (i < 20) mix_packet(&m, &a, (BYTE *)voice, 441, t);
            if ((i >= 12 && i < 20) || i >= 30) mix_packet(&m, &b, (BYTE *)loopback, 480, t);
        }
        CHECK(append_sample(&movie, movie.stream, pixels, sizeof(pixels), i, i + 1, 25));
        CHECK(write_audio(&m, &movie, (i + 1) * 1920));
    }
    CHECK(IMFSinkWriter_Finalize(movie.writer));
done:
    RELEASE(movie.writer);
    RELEASE(movie.file);
    MFShutdown();
    CoUninitialize();
    return FAILED(hr);
}
