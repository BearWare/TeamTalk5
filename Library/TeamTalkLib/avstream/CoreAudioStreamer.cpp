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

#include "CoreAudioStreamer.h"
#include "mystd/MyStd.h"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <memory>
#include <type_traits>
#include <vector>

namespace {

using audiofile_t = std::unique_ptr<std::remove_pointer_t<ExtAudioFileRef>, decltype(&ExtAudioFileDispose)>;

bool OpenAudioFile(MediaFileProp& prop, audiofile_t& file)
{
    auto url = CFURLCreateFromFileSystemRepresentation(nullptr,
        reinterpret_cast<const UInt8*>(prop.filename.data()), static_cast<CFIndex>(prop.filename.size()), false);
    if (!url)
        return false;

    ExtAudioFileRef ref = nullptr;
    auto const result = ExtAudioFileOpenURL(url, &ref);
    CFRelease(url);
    if (result != noErr)
        return false;
    file.reset(ref);

    AudioStreamBasicDescription format = {};
    UInt32 size = sizeof(format);
    if (ExtAudioFileGetProperty(ref, kExtAudioFileProperty_FileDataFormat, &size, &format) != noErr ||
        !(format.mSampleRate >= 1 && format.mSampleRate <= 384000) || !format.mChannelsPerFrame ||
        format.mChannelsPerFrame > 2)
        return false;

    SInt64 frames = 0;
    size = sizeof(frames);
    if (ExtAudioFileGetProperty(ref, kExtAudioFileProperty_FileLengthFrames, &size, &frames) != noErr || frames <= 0)
        return false;

    double const duration = std::ceil(frames * 1000.0 / format.mSampleRate);
    if (duration >= std::numeric_limits<uint32_t>::max())
        return false;

    prop.audio = media::AudioFormat(static_cast<int>(format.mSampleRate), static_cast<int>(format.mChannelsPerFrame));
    prop.duration_ms = static_cast<uint32_t>(duration);
    return true;
}

bool SetOutputFormat(ExtAudioFileRef file, const media::AudioFormat& output)
{
    AudioStreamBasicDescription format = {};
    format.mSampleRate = output.samplerate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked | kAudioFormatFlagsNativeEndian;
    format.mChannelsPerFrame = output.channels;
    format.mBitsPerChannel = 16;
    format.mBytesPerFrame = sizeof(short) * format.mChannelsPerFrame;
    format.mFramesPerPacket = 1;
    format.mBytesPerPacket = format.mBytesPerFrame;
    return ExtAudioFileSetProperty(file, kExtAudioFileProperty_ClientDataFormat, sizeof(format), &format) == noErr;
}

}

bool GetCoreAudioMediaFileProp(const tstring& filename, MediaFileProp& fileprop)
{
    audiofile_t file(nullptr, ExtAudioFileDispose);
    fileprop = MediaFileProp(filename);
    return OpenAudioFile(fileprop, file);
}

CoreAudioStreamer::~CoreAudioStreamer()
{
    Close();
}

void CoreAudioStreamer::Run()
{
    audiofile_t file(nullptr, ExtAudioFileDispose);
    if (!OpenAudioFile(m_media_in, file))
    {
        m_open.set_value(false);
        return;
    }

    auto& output = ModifyMediaOutput();
    if (!output.HasAudio() && output.audio_duration_ms)
    {
        auto const samples = PCM16_DURATION_SAMPLES(output.audio_duration_ms, m_media_in.audio.samplerate);
        output = MediaStreamOutput(m_media_in.audio, static_cast<int>(samples));
    }
    if (!output.HasAudio() || output.audio_samples <= 0 || !SetOutputFormat(file.get(), output.audio))
    {
        m_open.set_value(false);
        return;
    }

    auto const& format = output.audio;
    std::vector<short> samples(static_cast<size_t>(output.audio_samples) * format.channels);
    AudioBufferList buffers = {};
    buffers.mNumberBuffers = 1;
    buffers.mBuffers[0].mNumberChannels = format.channels;
    buffers.mBuffers[0].mData = samples.data();

    InitBuffers();
    m_open.set_value(true);

    auto progress = m_media_in;
    auto notify = [&](MediaStreamStatus status)
    {
        if (m_statuscallback)
            m_statuscallback(progress, status);
    };

    size_t sampleindex = 0;
    uint32_t starttime = 0, lastupdate = 0;
    auto state = GetStreamControl();
    while (state != MEDIASTREAM_CTRL_STOP)
    {
        if (state != MEDIASTREAM_CTRL_NONE)
        {
            auto const offset = SetOffset(MEDIASTREAMER_OFFSET_IGNORE);
            if (offset != MEDIASTREAMER_OFFSET_IGNORE)
            {
                auto const frame = PCM16_DURATION_SAMPLES(offset, m_media_in.audio.samplerate);
                if (offset >= progress.duration_ms || ExtAudioFileSeek(file.get(), static_cast<SInt64>(frame)) != noErr)
                    break;
                ClearBuffers();
                sampleindex = PCM16_DURATION_SAMPLES(offset, format.samplerate);
                progress.elapsed_ms = offset;
            }
            if (state == MEDIASTREAM_CTRL_PAUSE)
            {
                notify(MEDIASTREAM_PAUSED);
                state = GetStreamControl();
                continue;
            }

            starttime = GETTIMESTAMP() - progress.elapsed_ms;
            lastupdate = progress.elapsed_ms;
            notify(MEDIASTREAM_STARTED);
        }

        UInt32 frames = output.audio_samples;
        buffers.mBuffers[0].mDataByteSize = static_cast<UInt32>(samples.size() * sizeof(short));
        if (ExtAudioFileRead(file.get(), &frames, &buffers) != noErr)
            break;

        if (!frames)
        {
            if (GetQueuedAudioDataSize())
                ProcessAVQueues(starttime, GETTIMESTAMP(), true);
            progress.elapsed_ms = progress.duration_ms;
            SetCompleted();
            notify(MEDIASTREAM_FINISHED);
            return;
        }

        media::AudioFrame frame(format, samples.data(), static_cast<int>(frames), static_cast<uint32_t>(sampleindex));
        frame.timestamp = static_cast<uint32_t>(PCM16_SAMPLES_DURATION(sampleindex, format.samplerate));
        if (!QueueAudio(frame))
            break;
        sampleindex += frames;

        ProcessAVQueues(starttime, GETTIMESTAMP(), false);
        auto const queued = GetQueuedAudioDataSize() / PCM16_BYTES(1, format.channels);
        auto const elapsed = PCM16_SAMPLES_DURATION(sampleindex - queued, format.samplerate);
        progress.elapsed_ms = static_cast<uint32_t>(std::min<size_t>(elapsed, progress.duration_ms));
        if (progress.elapsed_ms - lastupdate >= 250)
        {
            lastupdate = progress.elapsed_ms;
            notify(MEDIASTREAM_PLAYING);
        }
        auto const next = starttime + progress.elapsed_ms;
        auto const now = GETTIMESTAMP();
        state = GetStreamControl(std::chrono::milliseconds(W32_GT(next, now) ? next - now : 0));
    }

    SetCompleted();
    if (state != MEDIASTREAM_CTRL_STOP)
        notify(MEDIASTREAM_ERROR);
}
