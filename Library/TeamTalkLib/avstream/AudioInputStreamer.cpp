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

#include "AudioInputStreamer.h"
#include "mystd/MyStd.h"

#include <cassert>
#include <cstdint>
#include <utility>

AudioInputStreamer::AudioInputStreamer(int streamid, const MediaStreamOutput& out_prop)
: MediaStreamer(out_prop), m_streamid(streamid)
{

}

AudioInputStreamer::~AudioInputStreamer()
{
    m_resample_frames.Close();

    Close();
}

void AudioInputStreamer::RegisterAudioInputStatusCallback(audioinput_statuscallback_t cb, bool enable)
{
    if (enable)
        m_statuscb = std::move(cb);
    else
        m_statuscb = {};
}

bool AudioInputStreamer::InsertAudio(const media::AudioFrame& frame)
{
    if (!m_inputfmt.IsValid())
    {
        if (!frame.inputfmt.IsValid())
            return false;

        m_inputfmt = frame.inputfmt;
        m_resample_frames.SetCapacity(PCM16_BYTES(m_inputfmt.samplerate, m_inputfmt.channels) * BUFFER_DURATION_SECONDS);
    }
    else if (frame.inputfmt != m_inputfmt)
    {
        // don't allow input format to change
        return false;
    }

    if (frame.inputfmt != GetMediaOutput().audio)
    {
        if (!m_resampler)
        {
            m_resampler = MakeAudioResampler(frame.inputfmt, GetMediaOutput().audio);
            assert(m_resampler);
            if (!m_resampler)
            {
                return false;
            }
        }
    }

    return m_resample_frames.Put(AudioFrameToMsgBlock(frame));
}

bool AudioInputStreamer::Flush()
{
    return m_resample_frames.Put(AudioFrameToMsgBlock(media::AudioFrame()));
}

void AudioInputStreamer::AudioProgress(uint32_t queuedmsec, uint32_t elapsedmsec)
{
    if (m_statuscb)
        m_statuscb(AudioInputStatus(queuedmsec, elapsedmsec, m_streamid));
}

void AudioInputStreamer::Run()
{
    bool const ready = GetMediaOutput().audio.IsValid();
    m_open.set_value(ready);
    MYTRACE_COND(DEBUG_MEDIASTREAMER && !ready, TTEXT("MediaStreamer %p cannot open\n"), this);

    if (!ready)
        return;

    InitBuffers();

    //wait for start signal
    auto state = GetStreamControl();
    bool stop = state == MEDIASTREAM_CTRL_STOP;

    uint32_t const starttime = GETTIMESTAMP();

    bool flush = false, done = false;
    while (!stop && !done)
    {
        switch (state)
        {
        case MEDIASTREAM_CTRL_PAUSE:
            assert(false); // unsupported
            break;
        case MEDIASTREAM_CTRL_STOP:
            stop = true;
            break;
        case MEDIASTREAM_CTRL_RESUME:
        case MEDIASTREAM_CTRL_NONE:
            if (!ProcessAVQueues(starttime, GETTIMESTAMP(), flush))
            {
                if (flush)
                {
                    done = true;
                    break;
                }
                // wait for more data
                flush = ProcessResample();
            }
            break;
        }
        state = GetStreamControl(std::chrono::milliseconds(0));
    }

    SetCompleted();
    if (!stop && flush && m_statuscb)
        m_statuscb(AudioInputStatus(0, 0, m_streamid));
}

bool AudioInputStreamer::ProcessResample()
{
    std::unique_ptr<MsgBlock> mb;
    if (!m_resample_frames.Get(mb) || mb == nullptr)
        return false;

    media::AudioFrame const frame(mb.get());

    if (frame.input_samples == 0)
    {
        return true;
    }

    if (frame.inputfmt != GetMediaOutput().audio)
    {
        assert(frame.inputfmt == m_inputfmt);
        assert(m_resampler);
        int ret = 0;
        int const osamples = CalcSamples(frame.inputfmt.samplerate, frame.input_samples, GetMediaOutput().audio.samplerate);
        if (m_resamplebuffer.size() != static_cast<size_t>(osamples) * GetMediaOutput().audio.channels)
            m_resamplebuffer.resize(static_cast<size_t>(osamples) * GetMediaOutput().audio.channels);
        ret = m_resampler->Resample(frame.input_buffer, frame.input_samples, m_resamplebuffer.data(), osamples);
        assert(ret > 0);
        media::AudioFrame const resam_frame(GetMediaOutput().audio, m_resamplebuffer.data(), osamples);
        Submit(resam_frame);
    }
    else
    {
        Submit(std::move(mb)); // block dropped if queue is full
    }

    return false; // no flush
}

bool AudioInputStreamer::Submit(const media::AudioFrame& frame)
{
    if (!GetMediaOutput().audio.IsValid())
        return false;

    media::AudioFrame copy = frame;
    UpdateTimeStamp(copy);
    return QueueAudio(copy);
}

bool AudioInputStreamer::Submit(std::unique_ptr<MsgBlock> mb)
{
    if(!GetMediaOutput().audio.IsValid())
        return false;

    media::AudioFrame* frame = AudioFrameFromMsgBlock(*mb);
    UpdateTimeStamp(*frame);
    return QueueAudio(std::move(mb));
}

void AudioInputStreamer::UpdateTimeStamp(media::AudioFrame& frame)
{
    assert(frame.inputfmt == GetMediaOutput().audio);
    frame.timestamp = static_cast<uint32_t>( (m_sampleindex * 1000) / GetMediaOutput().audio.samplerate );
    m_sampleindex += frame.input_samples;
}
