/*
 * Copyright (c) 2005-2018, BearWare.dk
 * 
 * Contact Information:
 *
 * Bjoern D. Rasmussen
 * Kirketoften 5
 * DK-8260 Viby J
 * Denmark
 * Email: contact@bearware.dk
 * Phone: +45 20 20 54 59
 * Web: http://www.bearware.dk
 *
 * This source code is part of the TeamTalk SDK owned by
 * BearWare.dk. Use of this file, or its compiled unit, requires a
 * TeamTalk SDK License Key issued by BearWare.dk.
 *
 * The TeamTalk SDK License Agreement along with its Terms and
 * Conditions are outlined in the file License.txt included with the
 * TeamTalk SDK distribution.
 *
 */

#include "MFStreamer.h"
#include "MFTransform.h"

#include "mystd/MyStd.h"

#include <cassert>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>

bool GetMFMediaFileProp(const tstring &filename, MediaFileProp &fileprop)
{
    MFStreamer s(filename, MediaStreamOutput());
    if (s.Open())
    {
        fileprop = s.GetMediaFile();
        return true;
    }
    return false;
}

MFStreamer::MFStreamer(const tstring &filename, const MediaStreamOutput &out_prop)
    : MediaFileStreamer(filename, out_prop)
{
}

MFStreamer::~MFStreamer()
{
    Close();
}

static LONGLONG SeekInStream(CComPtr<IMFSourceReader> &pSourceReader,
                             DWORD dwStreamIndex,
                             LONGLONG llOffset,
                             const MediaFileProp &prop)
{
    LONGLONG llTimestamp = 0;

    // advance to the new offset (apparently we have to do this manually)
    while(true)
    {
        CComPtr<IMFSample> pSample;
        DWORD dwStreamFlags = 0;
        HRESULT const hr = pSourceReader->ReadSample(dwStreamIndex, 0, nullptr, &dwStreamFlags, &llTimestamp, &pSample);
        if (FAILED(hr))
        {
            MYTRACE(TTEXT("Failed to seek to new offset %u in %s\n"),
                    static_cast<UINT32>(llOffset / 10000),
                    prop.filename.c_str());
            llTimestamp = -1;
            break;
        }
        if ((dwStreamFlags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) != 0u)
        {
            MYTRACE(TTEXT("Failed to seek to new offset %u in %s due to EOF or error\n"), static_cast<UINT32>(llOffset / 10000), prop.filename.c_str());
            llTimestamp = -1;
            break;
        }

        if (llTimestamp >= llOffset)
            break;
    }

    return llTimestamp;
}

void MFStreamer::Run()
{
    HRESULT hr = 0;
    CComPtr<IMFSourceResolver> pSourceResolver;
    MF_OBJECT_TYPE objectType = MF_OBJECT_INVALID;
    CComPtr<IUnknown> pSource;
    CComPtr<IMFMediaSource> pMediaSource;
    CComPtr<IMFSourceReader> pSourceReader;
    CComPtr<IMFAttributes> pAttributes;
    CComPtr<IMFMediaType> pInputAudioType;
    CComPtr<IMFMediaType> pVideoType;
    DWORD dwAudioTypeIndex = 0;
    DWORD dwVideoTypeIndex = 0;
    DWORD dwVideoStreamIndex = 0;
    DWORD dwAudioStreamIndex = 0;
    LONGLONG llAudioTimestamp = 0;
    LONGLONG llVideoTimestamp = 0;
    bool stop = false, initial_mediastream_ctl = true;
    mftransform_t transform;
#define RETURNONERROR(error)                \
    do {                                    \
        if (error)                          \
        {                                   \
            m_open.set_value(false);        \
            return;                         \
        }                                   \
    } while (0)

    hr = MFCreateSourceResolver(&pSourceResolver);
    RETURNONERROR(FAILED(hr));

    hr = pSourceResolver->CreateObjectFromURL(m_media_in.filename.c_str(), // URL of the source.
                                              MF_RESOLUTION_MEDIASOURCE, // Create a source object.
                                              nullptr,                   // Optional property store.
                                              &objectType, // Receives the created object type.
                                              &pSource // Receives a pointer to the media source.
    );
    RETURNONERROR(FAILED(hr));

    // Get the IMFMediaSource interface from the media source.
    hr = pSource->QueryInterface(IID_PPV_ARGS(&pMediaSource));
    RETURNONERROR(FAILED(hr));

    hr = MFCreateAttributes(&pAttributes, 2);
    RETURNONERROR(FAILED(hr));

    hr = MFCreateSourceReaderFromMediaSource(pMediaSource, pAttributes, &pSourceReader);
    RETURNONERROR(FAILED(hr));

    // Get native media type of device
    BOOL bWavePCM16 = FALSE;
    if(SUCCEEDED(pSourceReader->GetNativeMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM,
                                                   dwAudioTypeIndex, &pInputAudioType)))
    {
        UINT32 c = 0;
        if ((c = MFGetAttributeUINT32(pInputAudioType, MF_MT_AUDIO_NUM_CHANNELS, -1)) >= 0)
            m_media_in.audio.channels = c;
        if((c = MFGetAttributeUINT32(pInputAudioType, MF_MT_AUDIO_SAMPLES_PER_SECOND, -1)) >= 0)
            m_media_in.audio.samplerate = c;
        
        GUID mtInputSubType;
        hr = pInputAudioType->GetGUID(MF_MT_SUBTYPE, &mtInputSubType);
        if (SUCCEEDED(hr) && mtInputSubType == MFAudioFormat_PCM)
        {
            UINT32 uPCM16 = 0;
            hr = pInputAudioType->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &uPCM16);
            bWavePCM16 = SUCCEEDED(hr) && uPCM16 == 16;
            hr = pInputAudioType->GetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, &uPCM16);
            bWavePCM16 &= SUCCEEDED(hr) && (uPCM16 != 0u);
        }
    }
    else
    {
        ModifyMediaOutput().audio = media::AudioFormat();
    }

    if (m_media_in.HasAudio() && !GetMediaOutput().HasAudio() && (GetMediaOutput().audio_duration_ms != 0u))
    {
        int const audio_samples = PCM16_DURATION_SAMPLES(GetMediaOutput().audio_duration_ms,
                                                         m_media_in.audio.samplerate);
        MediaStreamOutput const newoutput(m_media_in.audio, audio_samples, GetMediaOutput().video);
        ModifyMediaOutput() = newoutput;
    }

    if (m_media_in.HasAudio() && GetMediaOutput().HasAudio())
    {
        CComPtr<IMFMediaType> pAudioOutputType;
        hr = MFCreateMediaType(&pAudioOutputType);
        RETURNONERROR(FAILED(hr));

        hr = pAudioOutputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        RETURNONERROR(FAILED(hr));

        hr = pAudioOutputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        RETURNONERROR(FAILED(hr));

        hr = pAudioOutputType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, GetMediaOutput().audio.channels);
        RETURNONERROR(FAILED(hr));

        hr = pAudioOutputType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, GetMediaOutput().audio.samplerate);
        RETURNONERROR(FAILED(hr));

        hr = pAudioOutputType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, PCM16_BYTES(1, GetMediaOutput().audio.channels));
        RETURNONERROR(FAILED(hr));

        hr = pAudioOutputType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, PCM16_BYTES(GetMediaOutput().audio.samplerate, GetMediaOutput().audio.channels));
        RETURNONERROR(FAILED(hr));

        hr = pAudioOutputType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        RETURNONERROR(FAILED(hr));

        hr = pAudioOutputType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
        RETURNONERROR(FAILED(hr));

        hr = pAudioOutputType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_BLOCK, GetMediaOutput().audio_samples);
        RETURNONERROR(FAILED(hr));

        // Resampling is not supported prior to Windows 8.
        // In order to at least support PCM16 wave-files on Windows 7 we select 'pAudioInputType'
        // as the destination format.
        if (m_media_in.audio == GetMediaOutput().audio && (bWavePCM16 != 0)) {
            hr = pSourceReader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, pInputAudioType);
        } else {
            // setup resampler (this is very slow ~250 msec)
            hr = pSourceReader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, pAudioOutputType);
        }
        RETURNONERROR(FAILED(hr));
    }

    if (SUCCEEDED(pSourceReader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                                                    dwVideoTypeIndex,
                                                    &pVideoType))) {
        UINT32 w = 0;
        UINT32 h = 0;
        hr = MFGetAttributeSize(pVideoType, MF_MT_FRAME_SIZE, &w, &h);
        if (SUCCEEDED(hr)) {
            m_media_in.video.width = w;
            m_media_in.video.height = h;
        }

        UINT32 numerator = 0;
        UINT32 denominator = 0;
        hr = MFGetAttributeRatio(pVideoType, MF_MT_FRAME_RATE, &numerator, &denominator);
        if(SUCCEEDED(hr))
        {
            m_media_in.video.fps_numerator = numerator;
            m_media_in.video.fps_denominator = denominator;
        }
        else
        {
            m_media_in.video.fps_numerator = 30;
            m_media_in.video.fps_denominator = 1;
            MYTRACE(TTEXT("No frame rate information found in %s\n"), m_media_in.filename.c_str());
        }

        GUID native_subtype = {};
        hr = pVideoType->GetGUID(MF_MT_SUBTYPE, &native_subtype);
        RETURNONERROR(FAILED(hr));

        // check whether user wants to transform video stream
        switch (GetMediaOutput().video.fourcc)
        {
        case media::FOURCC_NONE :
            break;
        default :
            GUID oldSubType;
            hr = pVideoType->GetGUID(MF_MT_SUBTYPE, &oldSubType);
            assert(SUCCEEDED(hr));

            hr = pVideoType->SetGUID(MF_MT_SUBTYPE, ConvertFourCC(GetMediaOutput().video.fourcc));
            RETURNONERROR(FAILED(hr));

            hr = pSourceReader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, pVideoType);
            if(FAILED(hr))
            {
                hr = pVideoType->SetGUID(MF_MT_SUBTYPE, oldSubType);
                assert(SUCCEEDED(hr));

                transform = MFTransform::Create(pVideoType, ConvertFourCC(GetMediaOutput().video.fourcc));
                RETURNONERROR(!transform.get());
            }

            ModifyMediaOutput().video.width = static_cast<int>(w);
            ModifyMediaOutput().video.height = static_cast<int>(h);
            ModifyMediaOutput().video.fps_numerator = static_cast<int>(numerator);
            ModifyMediaOutput().video.fps_denominator = static_cast<int>(denominator);
            break;
        }
    } else {
        ModifyMediaOutput().video = media::VideoFormat();
    }

    // find duration
    PROPVARIANT var;
    hr = pSourceReader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &var);
    if (SUCCEEDED(hr))
    {
        LONGLONG nsDuration = 0;
        hr = PropVariantToInt64(var, &nsDuration);
        PropVariantClear(&var);
        m_media_in.duration_ms = static_cast<uint32_t>(nsDuration / 10000);
    }

    RETURNONERROR(!m_media_in.IsValid());

    m_open.set_value(m_media_in.IsValid());

    // wait for semaphore to be notified from ::StartStream()
    auto state = GetStreamControl();
    stop = state == MEDIASTREAM_CTRL_STOP;

    InitBuffers(); // requires m_media_out is specified

    if (m_media_in.HasAudio() && GetMediaOutput().HasAudio())
    {
        dwAudioStreamIndex = MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    }
    else
    {
        llAudioTimestamp = -1;
    }

    if (m_media_in.HasVideo() && GetMediaOutput().HasVideo())
    {
        dwVideoStreamIndex = MF_SOURCE_READER_FIRST_VIDEO_STREAM;
    }
    else
    {
        llVideoTimestamp = -1;
    }

    uint32_t start_time = GETTIMESTAMP();

    // ensure we don't submit MEDIASTREAM_STARTED twice (also for pause/seek)
    MediaStreamStatus status = MEDIASTREAM_STARTED;

    uint32_t totalpausetime = 0;
    uint32_t offset = 0;
    bool error = false;
    bool initialread = true;
    while (!stop && !error && (llAudioTimestamp >= 0 || llVideoTimestamp >= 0))
    {
        MYTRACE_COND(DEBUG_MEDIASTREAMER, 
                     TTEXT("Sync. Audio %u, Video %u\n"), unsigned(llAudioTimestamp/10000), unsigned(llVideoTimestamp/10000));

        if (llAudioTimestamp >= 0)
            m_media_in.elapsed_ms = static_cast<uint32_t>(llAudioTimestamp / 10000);
        else if (llVideoTimestamp >= 0)
            m_media_in.elapsed_ms = static_cast<uint32_t>(llVideoTimestamp / 10000);

        switch (state)
        {
        // use requested pause
        case MEDIASTREAM_CTRL_PAUSE:
        {
            if (m_statuscallback && !initial_mediastream_ctl)
                m_statuscallback(m_media_in, MEDIASTREAM_PAUSED);

            uint32_t pausetime = GETTIMESTAMP();
            // wait for pause to be cancelled
            state = GetStreamControl();
            switch (state)
            {
            case MEDIASTREAM_CTRL_RESUME:
                // ensure we don't submit MEDIASTREAM_STARTED twice (also for seek)
                status = MEDIASTREAM_STARTED;
                pausetime = GETTIMESTAMP() - pausetime;
                MYTRACE_COND(pausetime > 0, TTEXT("MediaStreamer %p pause %s for %u msec\n"), this, GetMediaFile().filename.c_str(), pausetime);
                totalpausetime += pausetime;
                break;
            case MEDIASTREAM_CTRL_NONE:
                assert(false); // unknown state;
            case MEDIASTREAM_CTRL_STOP:
                stop = true;
                MYTRACE_COND(DEBUG_MEDIASTREAMER, TTEXT("MediaStreamer %p media playback aborted during pause\n"), this);
                break;
            case MEDIASTREAM_CTRL_PAUSE :
                break;
            }
            break;
        }
        case MEDIASTREAM_CTRL_RESUME:
        case MEDIASTREAM_CTRL_NONE:
            break;
        case MEDIASTREAM_CTRL_STOP:
            stop = true;
            break;
        }

        uint32_t const newoffset = SetOffset(MEDIASTREAMER_OFFSET_IGNORE);

        // check if we should forward/rewind
        if (newoffset == 0 && initialread)
        {
            // There's a weird bug in Windows Media Foundation. If you seek to 0 in a very short audio file (<500 msec)
            // then it actually seeks a few milliseconds into the file.
            MYTRACE(TTEXT("Skipping seek to 0 in %s because already at 0 msec\n"), GetMediaFile().filename.c_str());
        }
        else if (newoffset != MEDIASTREAMER_OFFSET_IGNORE)
        {
            PROPVARIANT var;
            HRESULT const hrprop = InitPropVariantFromInt64(newoffset * 10000, &var);
            assert(SUCCEEDED(hrprop));
            hr = pSourceReader->SetCurrentPosition(GUID_NULL, var);
            assert(SUCCEEDED(hr));
            if(SUCCEEDED(hr))
            {
                // advance to the new offset (apparently we have to do this manually)
                if (llAudioTimestamp >= 0)
                    llAudioTimestamp = SeekInStream(pSourceReader, dwAudioStreamIndex, static_cast<LONGLONG>(newoffset) * 10000, GetMediaFile());
                if (llVideoTimestamp >= 0)
                    llVideoTimestamp = SeekInStream(pSourceReader, dwVideoStreamIndex, static_cast<LONGLONG>(newoffset) * 10000, GetMediaFile());

                m_media_in.elapsed_ms = newoffset;
                start_time = GETTIMESTAMP();
                totalpausetime = 0;
                offset = newoffset;
                ClearBuffers();

                // ensure we don't submit MEDIASTREAM_STARTED twice (also for pause)
                status = MEDIASTREAM_STARTED;
            }

            if(SUCCEEDED(hrprop))
                PropVariantClear(&var);

            MYTRACE(TTEXT("Media file %s starting from %u\n"), GetMediaFile().filename.c_str(), newoffset);
        }

        if (status != MEDIASTREAM_NONE)
        {
            if(m_statuscallback)
                m_statuscallback(m_media_in, status);

            status = MEDIASTREAM_NONE;
        }

        // first process audio
        if (llVideoTimestamp < 0 || (llAudioTimestamp >= 0 && llAudioTimestamp <= llVideoTimestamp))
        {
            CComPtr<IMFSample> pSample;
            DWORD dwStreamFlags = 0;
            DWORD dwActualStreamIndex = 0;
            hr = pSourceReader->ReadSample(dwAudioStreamIndex, 0, &dwActualStreamIndex, &dwStreamFlags, &llAudioTimestamp, &pSample);
            error = FAILED(hr);
            initialread = false;
            
            //if(dwStreamFlags & MF_SOURCE_READERF_NEWSTREAM)
            //{
            //}
            if ((dwStreamFlags & MF_SOURCE_READERF_ENDOFSTREAM) != 0u) {
                llAudioTimestamp = -1;
            }
            error |= (dwStreamFlags & MF_SOURCE_READERF_ERROR);

            if(error || llAudioTimestamp < 0)
                continue;

            QueueAudioSample(pSample, llAudioTimestamp);
        }

        // now process video
        if (llAudioTimestamp < 0 || (llVideoTimestamp >= 0 && llVideoTimestamp <= llAudioTimestamp))
        {
            imfsamples_t samples;
            CComPtr<IMFSample> pSample;
            DWORD dwStreamFlags = 0;
            hr = pSourceReader->ReadSample(dwVideoStreamIndex,
                                           0,
                                           nullptr,
                                           &dwStreamFlags,
                                           &llVideoTimestamp,
                                           &pSample);
            error = FAILED(hr);
            initialread = false;

            if ((dwStreamFlags & MF_SOURCE_READERF_ENDOFSTREAM) != 0u) {
                llVideoTimestamp = -1;
            }

            error |= (dwStreamFlags & MF_SOURCE_READERF_ERROR);
            assert(!error);
            MYTRACE_COND(error, TTEXT("MediaStreamer %p error in video stream\n"), this);
            if(error || llVideoTimestamp < 0)
                continue;

            static int chunks = 0;
            static int vframes = 0;
            MYTRACE(TTEXT("MediaStreamer %p video chunks %d, extracted: %d\n"), this, ++chunks, vframes);

            if (pSample != nullptr) {
                if (transform)
                {
                    samples = transform->ProcessSample(pSample);
                }
                else
                {
                    samples.push_back(pSample);
                }
            }

            for (auto& sample : samples)
            {
                vframes += QueueVideoSample(sample, llVideoTimestamp);
            }
        }

        if (m_statuscallback)
            m_statuscallback(this->GetMediaFile(), MEDIASTREAM_PLAYING);

        while (!stop && !error && ProcessAVQueues(start_time, GETTIMESTAMP() - totalpausetime + offset, false))
        {
            // check for new user request
            state = GetStreamControl(std::chrono::milliseconds(0));
            if (state != MEDIASTREAM_CTRL_NONE)
                break;
        }

        initial_mediastream_ctl = false;
        state = state != MEDIASTREAM_CTRL_NONE ? state : GetStreamControl(std::chrono::milliseconds(0));
    }

    // flushing. Only check for MEDIASTREAM_CTRL_STOP
    while (!stop && !error && ProcessAVQueues(start_time, GETTIMESTAMP() - totalpausetime + offset, true))
    {
        stop = GetStreamControl(std::chrono::milliseconds(0)) == MEDIASTREAM_CTRL_STOP;
    }

    if (!error && !stop)
    {
        assert(GetQueuedAudioDataSize() == 0);
    }

    assert(stop || GetQueuedAudioDataSize() == 0);

    SetCompleted();
    if (m_statuscallback && !stop)
        m_statuscallback(m_media_in, error? MEDIASTREAM_ERROR : MEDIASTREAM_FINISHED);
}

int MFStreamer::QueueAudioSample(CComPtr<IMFSample>& pSample, int64_t sampletime)
{
    HRESULT hr = 0;
    DWORD dwBufCount = 0;
    int aframes = 0;
    if (pSample != nullptr) {
        hr = pSample->GetBufferCount(&dwBufCount);
        assert(SUCCEEDED(hr));
    }

    for(DWORD i = 0; i<dwBufCount; i++)
    {
        CComPtr<IMFMediaBuffer> pMediaBuffer;
        hr = pSample->GetBufferByIndex(i, &pMediaBuffer);
        assert(SUCCEEDED(hr));
        BYTE *pBuffer = nullptr;
        DWORD dwCurLen = 0;
        DWORD dwMaxSize = 0;
        hr = pMediaBuffer->Lock(&pBuffer, &dwMaxSize, &dwCurLen);
        assert(SUCCEEDED(hr));
        if(SUCCEEDED(hr))
        {
            media::AudioFrame media_frame;
            media_frame.timestamp = static_cast<uint32_t>(sampletime / 10000);
            media_frame.input_buffer = reinterpret_cast<short*>(pBuffer);
            assert(GetMediaOutput().audio.channels > 0);
            media_frame.input_samples = dwCurLen / sizeof(uint16_t) / GetMediaOutput().audio.channels;
            media_frame.inputfmt = GetMediaOutput().audio;

            QueueAudio(media_frame);
            aframes++;
        }
        hr = pMediaBuffer->Unlock();
        assert(SUCCEEDED(hr));
    }
    return aframes;
}

int MFStreamer::QueueVideoSample(CComPtr<IMFSample>& pSample, int64_t sampletime)
{
    HRESULT hr = 0;
    DWORD dwBufCount = 0;
    int vframes = 0;
    if (pSample != nullptr) {
        hr = pSample->GetBufferCount(&dwBufCount);
        assert(SUCCEEDED(hr));
    }

    for(DWORD i = 0; i<dwBufCount; i++)
    {
        CComPtr<IMFMediaBuffer> pMediaBuffer;
        hr = pSample->GetBufferByIndex(i, &pMediaBuffer);
        assert(SUCCEEDED(hr));
        LONGLONG llSampleTimeStamp = sampletime;
        hr = pSample->GetSampleTime(&llSampleTimeStamp);

        BYTE *pBuffer = nullptr;
        DWORD dwCurLen = 0;
        DWORD dwMaxSize = 0;
        hr = pMediaBuffer->Lock(&pBuffer, &dwMaxSize, &dwCurLen);
        assert(SUCCEEDED(hr));
        if(SUCCEEDED(hr))
        {
            media::VideoFrame media_frame(GetMediaOutput().video,
                reinterpret_cast<char*>(pBuffer), dwCurLen);
            media_frame.timestamp = static_cast<uint32_t>(llSampleTimeStamp / 10000);
            QueueVideo(media_frame);
            vframes++;
        }
        hr = pMediaBuffer->Unlock();
        assert(SUCCEEDED(hr));
    }
    return vframes;
}
