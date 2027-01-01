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

#ifndef MEDIASTREAMER_H
#define MEDIASTREAMER_H

#include "codec/MediaUtil.h"
#include "mystd/MyQueue.h"

#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

constexpr auto DEBUG_MEDIASTREAMER = false;

struct MediaStream
{
    media::AudioFormat audio;
    media::VideoFormat video;

    bool IsValid() const { return HasAudio() || HasVideo(); }
    bool HasAudio() const { return audio.IsValid(); }
    // some video format don't have frame rate information, but they're still valid...
    bool HasVideo() const { return video.IsValid(); /*video.width > 0 && video.height > 0 && video.fps_numerator > 0 && video.fps_denominator > 0;*/ }
};

struct MediaFileProp : public MediaStream
{
    uint32_t duration_ms = 0, elapsed_ms = 0;
    tstring filename;

    MediaFileProp() = default;
    explicit MediaFileProp(tstring  fname) : filename(std::move(fname)) { }
};

struct MediaStreamOutput : public MediaStream
{
    // 'audio_samples' and 'audio_duration_ms' are mutually exclusive
    // and therefore set as const
    int audio_samples = 0;
    uint32_t audio_duration_ms = 0;
    MediaStreamOutput() = default;

    MediaStreamOutput(const media::AudioFormat& afmt, int audio_samples) : audio_samples(audio_samples) { audio = afmt; }
    explicit MediaStreamOutput(const media::VideoFormat& vfmt) { video = vfmt; }
    MediaStreamOutput(const media::AudioFormat& afmt, int audio_samples, const media::VideoFormat& vfmt)
    : audio_samples(audio_samples) { audio = afmt; video = vfmt; }
    MediaStreamOutput(const media::AudioFormat& afmt, int audio_samples, media::FourCC fourcc)
    : audio_samples(audio_samples)
    {
        audio = afmt;
        // scaling is currently not supported so just set FourCC
        video.fourcc = fourcc;
    }
    MediaStreamOutput(int audio_msec, media::FourCC fourcc) : audio_duration_ms(audio_msec)
    {
        // scaling is currently not supported so just set FourCC
        video.fourcc = fourcc;
    }
    MediaStreamOutput(int audio_msec, const media::VideoFormat& vfmt) : audio_duration_ms(audio_msec)
    {
        video = vfmt;
    }
};

bool GetMediaFileProp(const tstring& filename, MediaFileProp& fileprop);

enum MediaStreamStatus
{
    MEDIASTREAM_NONE        = 0,
    MEDIASTREAM_STARTED     = 1,
    MEDIASTREAM_ERROR       = 2,
    MEDIASTREAM_FINISHED    = 3,
    MEDIASTREAM_PAUSED      = 4,
    MEDIASTREAM_PLAYING     = 5,
};

using mediastream_videocallback_t = std::function< void (media::VideoFrame& video_frame,
                             msgblock_t mb_video) >;

//'audio_frame' is a reference to mb_audio->rd_ptr()
using mediastream_audiocallback_t = std::function< void (media::AudioFrame& audio_frame,
                             msgblock_t mb_audio) >;

using mediastream_statuscallback_t = std::function< void (const MediaFileProp& mfp,
                             MediaStreamStatus status) >;


enum MediaStreamControl
{
    MEDIASTREAM_CTRL_NONE,
    MEDIASTREAM_CTRL_PAUSE,
    MEDIASTREAM_CTRL_RESUME,
    MEDIASTREAM_CTRL_STOP,
};

static const uint32_t MEDIASTREAMER_OFFSET_IGNORE = 0xFFFFFFFF;

class MediaStreamer
{
public:
    explicit MediaStreamer(const MediaStreamOutput& out_prop);
    virtual ~MediaStreamer();

    void RegisterVideoCallback(mediastream_videocallback_t cb, bool enable);
    void RegisterAudioCallback(mediastream_audiocallback_t cb, bool enable);
    
    bool Open();

    bool StartStream();

    bool Pause();

    const MediaStreamOutput& GetMediaOutput() const { return m_media_out; }
    // completed is set prior to MEDIASTREAM_FINISHED callback
    bool Completed() const { return m_completed; }

protected:
    static constexpr int BUFFER_DURATION_SECONDS = 3;

    MediaStreamOutput& ModifyMediaOutput() { return m_media_out; }

    void Close();

    virtual void Run() = 0;
    virtual void AudioProgress(uint32_t queuedmsec, uint32_t elapsedmsec) {}
    void SetCompleted() { m_completed = true; }

    bool QueueAudio(const media::AudioFrame& frame);
    bool QueueAudio(std::unique_ptr<MsgBlock> mb);
    bool QueueVideo(const media::VideoFrame& frame);
    
    void InitBuffers();
    void ClearBuffers();
    uint32_t GetMinimumFrameDurationMSec() const;
    int GetQueuedAudioDataSize();

    MediaStreamControl GetStreamControl(std::chrono::milliseconds timeout = std::chrono::milliseconds::max(),
                                        MediaStreamControl default_value = MEDIASTREAM_CTRL_NONE);
    std::promise<bool> m_open;
    
    //return 'true' if it should be called again
    bool ProcessAVQueues(uint32_t starttime, uint32_t curtime, bool flush);

private:
    MediaStreamOutput m_media_out;
    std::thread m_thread;
    std::atomic<bool> m_completed = false;
    BlockingQueue<MediaStreamControl> m_stream_control_queue;

    mediastream_videocallback_t m_videocallback;
    mediastream_audiocallback_t m_audiocallback;

    bool ProcessAudioFrame(uint32_t starttime, uint32_t curtime, bool flush);
    bool ProcessVideoFrame(uint32_t starttime, uint32_t curtime);
    
    MsgQueue m_audio_frames;
    MsgQueue m_video_frames;
};

class MediaFileStreamer : public MediaStreamer
{
public:
    MediaFileStreamer(const tstring& filename, const MediaStreamOutput& out_prop);
    
    void RegisterStatusCallback(mediastream_statuscallback_t cb, bool enable);
    
    // return previous offset (was)
    uint32_t SetOffset(uint32_t offset);

    const MediaFileProp& GetMediaFile() const { return m_media_in; }

private:
    uint32_t m_offset = MEDIASTREAMER_OFFSET_IGNORE;
    std::mutex m_mutex;

protected:
    MediaFileProp m_media_in;    
    mediastream_statuscallback_t m_statuscallback;
};

using mediafile_streamer_t = std::shared_ptr< MediaFileStreamer >;

mediafile_streamer_t MakeMediaFileStreamer(const tstring& filename, const MediaStreamOutput& out_prop);

#endif
