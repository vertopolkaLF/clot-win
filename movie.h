// Media Foundation accepts BGRA frames and supplies the color converter,
// H.264 encoder and MP4 muxer. Hardware transforms are allowed, not required.
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

typedef struct {
    IMFByteStream *file;
    IMFSinkWriter *writer;
    DWORD stream;
    UINT32 width, height, fps;
} Movie;

#define CHECK(call)                                                                                          \
    do {                                                                                                     \
        hr = (call);                                                                                         \
        if (FAILED(hr)) {                                                                                    \
            fprintf(stderr, "%s failed (0x%08lx)\n", #call, (unsigned long)hr);                              \
            goto done;                                                                                       \
        }                                                                                                    \
    } while (0)

static UINT64 pair(UINT32 a, UINT32 b) { return ((UINT64)a << 32) | b; }

static HRESULT video_type(Movie *m, IMFMediaType **out, BOOL encoded) {
    HRESULT hr;
    CHECK(MFCreateMediaType(out));
    IMFMediaType *t = *out;
    CHECK(IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Video));
    CHECK(IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, encoded ? &MFVideoFormat_H264 : &MFVideoFormat_RGB32));
    CHECK(IMFMediaType_SetUINT32(t, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    CHECK(IMFMediaType_SetUINT64(t, &MF_MT_FRAME_SIZE, pair(m->width, m->height)));
    CHECK(IMFMediaType_SetUINT64(t, &MF_MT_FRAME_RATE, pair(m->fps, 1)));
    CHECK(IMFMediaType_SetUINT64(t, &MF_MT_PIXEL_ASPECT_RATIO, pair(1, 1)));
    if (encoded) {
        CHECK(IMFMediaType_SetUINT32(t, &MF_MT_AVG_BITRATE, m->fps * 250000));
    } else {
        CHECK(IMFMediaType_SetUINT32(t, &MF_MT_DEFAULT_STRIDE, m->width * 4));
    }
done:
    return hr;
}

static HRESULT begin_movie(Movie *m, const WCHAR *path) {
    HRESULT hr;
    IMFAttributes *attrs = NULL;
    IMFMediaType *input = NULL, *output = NULL;
    CHECK(MFCreateAttributes(&attrs, 2));
    CHECK(IMFAttributes_SetGUID(attrs, &MF_TRANSCODE_CONTAINERTYPE, &MFTranscodeContainerType_MPEG4));
    CHECK(IMFAttributes_SetUINT32(attrs, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE));
    hr = MFCreateFile(MF_ACCESSMODE_WRITE, MF_OPENMODE_FAIL_IF_EXIST, MF_FILEFLAGS_NONE, path, &m->file);
    if (FAILED(hr)) {
        if (hr == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS) || hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS))
            fprintf(stderr, "Output already exists. Choose a new path.\n");
        else
            fprintf(stderr, "Cannot create output file (0x%08lx).\n", (unsigned long)hr);
        goto done;
    }
    CHECK(MFCreateSinkWriterFromURL(NULL, m->file, attrs, &m->writer));
    CHECK(video_type(m, &output, TRUE));
    CHECK(IMFSinkWriter_AddStream(m->writer, output, &m->stream));
    CHECK(video_type(m, &input, FALSE));
    CHECK(IMFSinkWriter_SetInputMediaType(m->writer, m->stream, input, NULL));
    CHECK(IMFSinkWriter_BeginWriting(m->writer));
done:
    if (input) IMFMediaType_Release(input);
    if (output) IMFMediaType_Release(output);
    if (attrs) IMFAttributes_Release(attrs);
    return hr;
}

static HRESULT append_frame(Movie *m, const void *pixels, UINT32 tick, UINT32 next) {
    HRESULT hr;
    IMFSample *sample = NULL;
    IMFMediaBuffer *buffer = NULL;
    BYTE *dst = NULL;
    DWORD bytes = m->width * m->height * 4;
    LONGLONG start = tick * 10000000LL / m->fps;
    CHECK(MFCreateMemoryBuffer(bytes, &buffer));
    CHECK(IMFMediaBuffer_Lock(buffer, &dst, NULL, NULL));
    memcpy(dst, pixels, bytes);
    CHECK(IMFMediaBuffer_Unlock(buffer));
    CHECK(IMFMediaBuffer_SetCurrentLength(buffer, bytes));
    CHECK(MFCreateSample(&sample));
    CHECK(IMFSample_AddBuffer(sample, buffer));
    CHECK(IMFSample_SetSampleTime(sample, start));
    CHECK(IMFSample_SetSampleDuration(sample, next * 10000000LL / m->fps - start));
    CHECK(IMFSinkWriter_WriteSample(m->writer, m->stream, sample));
done:
    if (sample) IMFSample_Release(sample);
    if (buffer) IMFMediaBuffer_Release(buffer);
    return hr;
}
