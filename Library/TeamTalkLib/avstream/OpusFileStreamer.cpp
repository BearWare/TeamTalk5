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

#include "OpusFileStreamer.h"
#include "codec/OggFileIO.h"
#include "mystd/MyStd.h"

#include <cassert>
#include <cstdint>
#include <vector>

bool GetOpusFileMediaFileProp(const tstring& filename, MediaFileProp& mfp)
{
    OpusDecFile odf;
    if (odf.Open(filename))
    {
        mfp.audio = media::AudioFormat(odf.GetSampleRate(), odf.GetChannels());
        mfp.duration_ms = odf.GetDurationMSec();
        mfp.filename = filename;
        return true;
    }
    return false;
}

OpusFileStreamer::OpusFileStreamer(const tstring& filename, const MediaStreamOutput& out_prop)
    : MediaFileStreamer(filename, out_prop)
{
}

OpusFileStreamer::~OpusFileStreamer()
{
    Close();
}

void OpusFileStreamer::Run()
{
    if (!m_decoder.Open(m_media_in.filename))
    {
        m_open.set_value(false);
        return;
    }

    media::AudioFormat const infmt = media::AudioFormat(m_decoder.GetSampleRate(), m_decoder.GetChannels());

    if (infmt.IsValid() && !GetMediaOutput().HasAudio() && (GetMediaOutput().audio_duration_ms != 0u))
    {
        int const audio_samples = PCM16_DURATION_SAMPLES(GetMediaOutput().audio_duration_ms, infmt.samplerate);
        MediaStreamOutput const newoutput(infmt, audio_samples, GetMediaOutput().video);
        ModifyMediaOutput() = newoutput;
    }

    // max opus frame size is 120 msec
    std::vector<short> framebuf(static_cast<size_t>(m_decoder.GetSampleRate()) * m_decoder.GetChannels());
    std::vector<short> resample_framebuf;

    if (infmt != GetMediaOutput().audio)
    {
        m_resampler = MakeAudioResampler(infmt, GetMediaOutput().audio);
        if (!m_resampler)
        {
            m_open.set_value(false);
            return;
        }
        resample_framebuf.resize(static_cast<size_t>(GetMediaOutput().audio.samplerate) * GetMediaOutput().audio.channels);
    }

    // setup the audio format of input file
    m_media_in.audio = infmt;
    m_media_in.duration_ms = m_decoder.GetDurationMSec();

    // notify ready
    m_open.set_value(true);

    InitBuffers();

    //wait for start signal
    MYTRACE(TTEXT("OpusFileStreamer waiting to start streaming: %s\n"), m_media_in.filename.c_str());
    auto state = GetStreamControl();
    bool stop = state == MEDIASTREAM_CTRL_STOP, initial_media_ctl = true;

    MediaStreamStatus status = MEDIASTREAM_STARTED;
    uint32_t sampleindex = 0;
    uint32_t starttime = GETTIMESTAMP();
    uint32_t totalpausetime = 0;
    uint32_t startoffset = 0;

    while (!stop)
    {
        switch (state)
        {
        // user requested pause
        case MEDIASTREAM_CTRL_PAUSE:
        {
            if (m_statuscallback && !initial_media_ctl)
                m_statuscallback(m_media_in, MEDIASTREAM_PAUSED);

            auto pausetime = GETTIMESTAMP();
            // wait for pause to be cancelled
            state = GetStreamControl();
            switch (state)
            {
            case MEDIASTREAM_CTRL_RESUME:
                // ensure we don't submit MEDIASTREAM_STARTED twice (also for seek)
                status = MEDIASTREAM_STARTED;
                pausetime = GETTIMESTAMP() - pausetime;
                MYTRACE_COND(pausetime > 0, TTEXT("MediaStreamer %p paused %s for %u msec\n"), this, m_media_in.filename.c_str(), pausetime);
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
        }
        case MEDIASTREAM_CTRL_RESUME:
        case MEDIASTREAM_CTRL_NONE:
            break;
        case MEDIASTREAM_CTRL_STOP:
            stop = true;
            break;
        }

        // check if we need to seek into stream
        auto newoffset = SetOffset(MEDIASTREAMER_OFFSET_IGNORE);
        if (newoffset != MEDIASTREAMER_OFFSET_IGNORE)
        {
            if (m_decoder.Seek(newoffset))
            {
                ClearBuffers();

                m_media_in.elapsed_ms = m_decoder.GetElapsedMSec();
                startoffset = m_media_in.elapsed_ms;
                starttime = GETTIMESTAMP();
                totalpausetime = 0;
                status = MEDIASTREAM_STARTED;
            }
            else
            {
                if (m_statuscallback && !stop)
                    m_statuscallback(m_media_in, MEDIASTREAM_ERROR);
                return;
            }
        }

        // notify MEDIASTREAM_STARTED
        if (status != MEDIASTREAM_NONE)
        {
            if (m_statuscallback)
                m_statuscallback(m_media_in, status);

            status = MEDIASTREAM_NONE;
        }

        int const framesize = m_decoder.Decode(framebuf.data(), m_decoder.GetSampleRate());
        if (framesize <= 0)
        {
            break; // eof
        }

        // submit raw decoded audio
        bool submitted = false;
        if (m_resampler)
        {
            assert(!resample_framebuf.empty());
            int const outsamples = m_resampler->Resample(framebuf.data(), framesize, resample_framebuf.data(), GetMediaOutput().audio.samplerate);
            assert(outsamples > 0);
            auto resampleindex = CalcSamples(infmt.samplerate, sampleindex, GetMediaOutput().audio.samplerate);
            media::AudioFrame frm(GetMediaOutput().audio, resample_framebuf.data(), outsamples, resampleindex);
            frm.timestamp = m_media_in.elapsed_ms - startoffset;
            submitted = QueueAudio(frm);
        }
        else
        {
            media::AudioFrame frm(GetMediaOutput().audio, framebuf.data(), framesize, sampleindex);
            frm.timestamp = m_media_in.elapsed_ms - startoffset;
            submitted = QueueAudio(frm);
        }

        MYTRACE_COND(!submitted, TTEXT("MediaStreamer %p failed to submit OPUS audio from media streamer. File: %s. Elapsed: %u\n"),
                     this, m_media_in.filename.c_str(), m_media_in.elapsed_ms);

        // update elapsed
        sampleindex += framesize;
        m_media_in.elapsed_ms += PCM16_SAMPLES_DURATION(framesize, infmt.samplerate);

        // Notify progress
        if (m_statuscallback)
            m_statuscallback(m_media_in, MEDIASTREAM_PLAYING);

        while (!stop && ProcessAVQueues(starttime, GETTIMESTAMP() - totalpausetime, false))
        {
            // check for new user request
            state = GetStreamControl(std::chrono::milliseconds(0));
            if (state != MEDIASTREAM_CTRL_NONE)
                break;
        }

        initial_media_ctl = false;
        state = state != MEDIASTREAM_CTRL_NONE ? state : GetStreamControl(std::chrono::milliseconds(0));
    }

    // flushing. Only check for MEDIASTREAM_CTRL_STOP
    while (!stop && ProcessAVQueues(starttime, GETTIMESTAMP() - totalpausetime, true))
    {
        stop = GetStreamControl(std::chrono::milliseconds(0)) == MEDIASTREAM_CTRL_STOP;
    }

    // don't do callback if thread is asked to quit
    SetCompleted();
    if (m_statuscallback && !stop)
        m_statuscallback(m_media_in, MEDIASTREAM_FINISHED);
}
