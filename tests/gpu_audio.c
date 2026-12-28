// Build like engine/clot.c as a single translation unit. No audio device or
// capture session: simulate long stretches of unchanged pictures with AAC.
#include "../engine/clot.c"

int wmain(int argc, wchar_t **argv) {
    if (argc != 2) return 2;
    HRESULT hr;
    GpuPipe gpu = {0};
    Movie movie = {.width = 320, .height = 180, .fps = 60, .sound = TRUE};
    static Mixer mix;
    static BYTE pixels[320 * 180 * 3 / 2];
    ID3D11DeviceContext *dc = NULL;
    ID3D11Texture2D *texture = NULL;
    IMFSample *sample = NULL;
    IMFMediaBuffer *buffer = NULL;

    if (FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_FULL))) {
        RoUninitialize();
        return 1;
    }
    CHECK(gpu_device(&gpu, NULL));
    CHECK(gpu_pool(&gpu, &movie));
    ID3D11Device_GetImmediateContext(gpu.device, &dc);
    CHECK(begin_movie(&movie, argv[1]));
    memset(pixels, 128, sizeof(pixels));
    for (int frame = 0; frame < 6; ++frame) {
        CHECK(IMFVideoSampleAllocatorEx_AllocateSample(gpu.pool, &sample));
        CHECK(gpu_texture(sample, &texture));
        memset(pixels, frame % 2 ? 235 : 16, 320 * 180);
        ID3D11DeviceContext_UpdateSubresource(dc, (ID3D11Resource *)texture, 0, NULL, pixels, 320, 0);
        RELEASE(texture);
        texture = NULL;
        CHECK(IMFSample_GetBufferByIndex(sample, 0, &buffer));
        CHECK(IMFMediaBuffer_SetCurrentLength(buffer, sizeof(pixels)));
        RELEASE(buffer);
        buffer = NULL;
        CHECK(IMFSample_SetSampleTime(sample, frame * 5000000LL));
        // Audio arrives before the next picture tells the writer this one's duration.
        CHECK(write_audio(&mix, &movie, (frame + 1) * RATE / 2 - RATE * 80 / 1000));
        CHECK(gpu_submit(&movie, sample, 5000000));
        RELEASE(sample);
        sample = NULL;
    }
    CHECK(write_audio(&mix, &movie, 3 * RATE));
    CHECK(IMFSinkWriter_Finalize(movie.writer));
done:
    RELEASE(buffer);
    RELEASE(texture);
    RELEASE(sample);
    RELEASE(dc);
    RELEASE(movie.writer);
    if (movie.file) IMFByteStream_Close(movie.file);
    RELEASE(movie.file);
    gpu_close(&gpu);
    MFShutdown();
    RoUninitialize();
    if (FAILED(hr)) fprintf(stderr, "GPU/audio test failed (0x%08lx)\n", (unsigned long)hr);
    return FAILED(hr);
}
