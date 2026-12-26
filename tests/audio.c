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

static Mixer mix;
static WAVEFORMATEX mono = {.nChannels = 1, .nSamplesPerSec = RATE, .nBlockAlign = sizeof(float)};
static float packet[480];

static void reset(UINT rate) {
    memset(&mix, 0, sizeof(mix));
    mono.nSamplesPerSec = rate;
    mix.source[1].format = &mono;
    mix.source[1].floating = TRUE;
    for (int i = 0; i < 480; ++i) packet[i] = 0.25f;
    assert(switch_audio(&mix, TRUE, 10000000) == S_OK);
}

static void jitter(void) {
    reset(RATE);
    mix.both = TRUE;
    mix.source[0] = mix.source[1];
    for (int i = 0; i < 100; ++i) {
        LONGLONG time = mix.origin + i * 100000;
        // Loopback has a real silent interval. Mic timestamps wobble by 30 frames.
        if (i < 10 || i >= 20)
            mix_loopback(&mix, &mix.source[0], (BYTE *)packet, 480, time);
        mix_microphone(&mix, (BYTE *)packet, 480, 0, time + (i % 2) * 6250);
    }
    for (int i = 0; i < RATE; ++i)
        for (int c = 0; c < 2; ++c)
            assert(mix.samples[i][c] == (i >= 4800 && i < 9600 ? 0.125f : 0.25f));
}

static void silence_and_resume(void) {
    reset(RATE);
    mix_microphone(&mix, (BYTE *)packet, 480, 0, mix.origin);
    mix_microphone(&mix, NULL, 480, AUDCLNT_BUFFERFLAGS_SILENT, mix.origin + 100000);
    mix_microphone(&mix, (BYTE *)packet, 480, AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR, 0);
    mix_microphone(&mix, (BYTE *)packet, 480, AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY, mix.origin + 500000);
    for (int i = 0; i < 2880; ++i)
        assert(mix.samples[i][0] == (i / 480 == 0 || i / 480 == 2 || i / 480 == 5 ? 0.25f : 0));
    assert(switch_audio(&mix, FALSE, 0) == S_OK);
    mix.written = 3200;
    assert(switch_audio(&mix, TRUE, 20000000) == S_OK);
    mix_microphone(&mix, (BYTE *)packet, 480, 0, mix.origin + 700000);
    assert(mix.samples[3360][0] == 0.25f && mix.mic.next == 3840);
}

static void fractional_packets(void) {
    reset(44100);
    for (int i = 0; i < 100; ++i) {
        for (int j = 0; j < 137; ++j) packet[j] = (i * 137 + j) / 16384.0f;
        mix_microphone(&mix, (BYTE *)packet, 137, 0, mix.origin + 137LL * i * 10000000 / 44100);
    }
    for (int i = 0; i < 14910; ++i)
        assert(fabs(mix.samples[i][0] - i * 44100.0 / RATE / 16384) < 1e-6);
}

static void clock_drift(int ppm) {
    reset(RATE);
    for (int i = 0; i < 6000; ++i) {
        LONGLONG time = i * (100000LL + ppm / 10);
        mix_microphone(&mix, (BYTE *)packet, 480, 0, mix.origin + time);
        assert(llabs(mix.mic.next - 480 - time * RATE / 10000000) < RATE / 200);
        while (mix.written < mix.mic.next) {
            float *frame = mix.samples[mix.written++ % RATE];
            assert(frame[0] == 0.25f && frame[1] == 0.25f);
            frame[0] = frame[1] = 0;
        }
    }
}

int wmain(int argc, WCHAR **argv) {
    assert(argc == 2);
    jitter();
    silence_and_resume();
    fractional_packets();
    clock_drift(1000);
    clock_drift(-1000);
    HRESULT hr;
    Movie movie = {.width = 320, .height = 180, .fps = 25, .sound = TRUE};
    static Mixer m = {.both = TRUE};
    static DWORD pixels[320 * 180];
    WAVEFORMATEX voice_format = {.nSamplesPerSec = 44100, .nChannels = 1, .nBlockAlign = 2};
    WAVEFORMATEX stereo = {.nSamplesPerSec = 48000, .nChannels = 2, .nBlockAlign = 8};
    m.source[1].format = &voice_format;
    m.source[0] = (Endpoint){.format = &stereo, .floating = TRUE};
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
            if (i < 20) mix_microphone(&m, (BYTE *)voice, 441, 0, t + (j % 2) * 6250);
            if ((i >= 12 && i < 20) || i >= 30) mix_loopback(&m, &m.source[0], (BYTE *)loopback, 480, t);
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
