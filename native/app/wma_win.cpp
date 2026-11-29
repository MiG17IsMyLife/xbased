/*
 * xbased front end — a song into Windows Media Audio for the custom
 * soundtracks (soundtracks.h), with Windows' own Media Foundation: its source
 * reader decodes whatever Windows plays (MP3, WAV, FLAC, AAC, WMA) to PCM at
 * 44.1 kHz stereo, its WMA encoder makes the dashboard's format (WMA 9
 * Standard, the WMA v2 bitstream, 128 kbit/s) and its sink writer the file.
 */
#include "native/app/soundtracks.h"

#ifdef _WIN32
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <cstring>

namespace {

template <class T>
void release(T *&p)
{
    if (p) {
        p->Release();
        p = nullptr;
    }
}

bool wide(const char *s, wchar_t *out, int n)
{
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, out, n) > 0;
}

/* the encoder's 44.1 kHz stereo type nearest 128 kbit/s (16000 bytes a
 * second: its own is 16003) */
IMFMediaType *wma_type()
{
    IMFCollection *types = nullptr;
    if (FAILED(MFTranscodeGetAudioOutputAvailableTypes(MFAudioFormat_WMAudioV8, MFT_ENUM_FLAG_ALL, nullptr, &types))) {
        return nullptr;
    }
    IMFMediaType *best = nullptr;
    UINT32 best_off = UINT32_MAX;
    DWORD n = 0;
    types->GetElementCount(&n);
    for (DWORD i = 0; i < n; i++) {
        IUnknown *u = nullptr;
        IMFMediaType *t = nullptr;
        if (FAILED(types->GetElement(i, &u)) || FAILED(u->QueryInterface(IID_PPV_ARGS(&t)))) {
            release(u);
            continue;
        }
        release(u);
        UINT32 hz = 0, ch = 0, bytes = 0;
        t->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &hz);
        t->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
        t->GetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &bytes);
        const UINT32 off = bytes > 16000 ? bytes - 16000 : 16000 - bytes;
        if (hz == 44100 && ch == 2 && off < best_off) {
            release(best);
            best = t;
            best_off = off;
        } else {
            release(t);
        }
    }
    release(types);
    return best;
}

}  // namespace

extern "C" bool st_encode_wma(const char *src, const char *dst, uint32_t *ms)
{
    wchar_t wsrc[1100], wdst[1100];
    if (!wide(src, wsrc, 1100) || !wide(dst, wdst, 1100)) {
        return false;
    }
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        if (SUCCEEDED(co)) {
            CoUninitialize();
        }
        return false;
    }
    bool ok = false;
    IMFSourceReader *rd = nullptr;
    IMFMediaType *pcm = nullptr, *cur = nullptr, *out = nullptr;
    IMFSinkWriter *wr = nullptr;
    DWORD stream = 0;
    const DWORD audio = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    *ms = 0;
    if (FAILED(MFCreateSourceReaderFromURL(wsrc, nullptr, &rd))) {
        goto done;
    }
    rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    rd->SetStreamSelection(audio, TRUE);
    /* 16-bit PCM, 44.1 kHz, stereo: the reader's resampler when it has one,
     * else its own rate (the writer's converter then) */
    if (FAILED(MFCreateMediaType(&pcm))) {
        goto done;
    }
    pcm->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    pcm->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    pcm->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    pcm->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
    pcm->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    if (FAILED(rd->SetCurrentMediaType(audio, nullptr, pcm))) {
        pcm->DeleteItem(MF_MT_AUDIO_SAMPLES_PER_SECOND);
        pcm->DeleteItem(MF_MT_AUDIO_NUM_CHANNELS);
        if (FAILED(rd->SetCurrentMediaType(audio, nullptr, pcm))) {
            goto done;
        }
    }
    if (FAILED(rd->GetCurrentMediaType(audio, &cur)) || !(out = wma_type())) {
        goto done;
    }
    if (FAILED(MFCreateSinkWriterFromURL(wdst, nullptr, nullptr, &wr)) || FAILED(wr->AddStream(out, &stream)) ||
        FAILED(wr->SetInputMediaType(stream, cur, nullptr)) || FAILED(wr->BeginWriting())) {
        goto done;
    }
    for (;;) {
        DWORD flags = 0;
        LONGLONG ts = 0;
        IMFSample *s = nullptr;
        if (FAILED(rd->ReadSample(audio, 0, nullptr, &flags, &ts, &s))) {
            release(s);
            break;
        }
        if (s) {
            const HRESULT w = wr->WriteSample(stream, s);
            release(s);
            if (FAILED(w)) {
                break;
            }
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            ok = true;
            break;
        }
        if (flags & MF_SOURCE_READERF_ERROR) {
            break;
        }
    }
    ok = SUCCEEDED(wr->Finalize()) && ok;
    if (ok) {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(rd->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &pv))) {
            *ms = (uint32_t)(pv.uhVal.QuadPart / 10000);
        }
        PropVariantClear(&pv);
        ok = *ms != 0;
    }
done:
    release(wr);
    release(out);
    release(cur);
    release(pcm);
    release(rd);
    MFShutdown();
    if (SUCCEEDED(co)) {
        CoUninitialize();
    }
    if (!ok) {
        DeleteFileW(wdst);
    }
    return ok;
}
#endif
