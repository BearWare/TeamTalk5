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

#include "FFmpegStreamer.h"
#include "codec/MediaUtil.h"
#include "mystd/MyStd.h"

#if defined(__APPLE__)
#include <mach/mach_time.h>
#endif

// FFmpeg type collides with AVFoundation, so keep in cpp file
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavdevice/avdevice.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/rational.h>
}

#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>


constexpr auto DEBUG_FFMPEG = 0;

using namespace media;

void InitAVConv()
{
    static std::once_flag flag;
    std::call_once(flag, [] {
        av_log_set_level(DEBUG_FFMPEG ? AV_LOG_MAX_OFFSET : AV_LOG_QUIET);
        avdevice_register_all();
    });
}

bool OpenInput(const tstring& filename,
               const AVInputFormat *iformat,
               AVDictionary *options,
               AVFormatContext*& fmt_ctx,
               AVCodecContext*& aud_dec_ctx,
               AVCodecContext*& vid_dec_ctx,
               int& audio_stream_index,
               int& video_stream_index)
{
    const AVCodec *aud_dec = nullptr;
    const AVCodec *vid_dec = nullptr;

    auto utf8name = UnicodeToUtf8(filename);

    if (utf8name.starts_with("file:///"))
    {
        utf8name = utf8name.substr(8);
        std::string decoded;
        for (size_t i = 0; i < utf8name.length(); ++i)
        {
            if (utf8name[i] == '%' && i + 2 < utf8name.length())
            {
                std::array<char, 3> hex = { utf8name[i+1], utf8name[i+2], 0 };
                decoded += static_cast<char>(strtol(hex.data(), nullptr, 16));
                i += 2;
            }
            else
            {
                decoded += utf8name[i];
            }
        }
        utf8name = decoded;
    }

    if (avformat_open_input(&fmt_ctx, utf8name.c_str(), iformat, &options) < 0)
    {
        MYTRACE(TTEXT("FFmpeg failed to open %s\n"), filename.c_str());
        goto cleanup;
    }

    if (avformat_find_stream_info(fmt_ctx, nullptr) < 0)
    {
        MYTRACE(TTEXT("FFmpeg found stream info\n"));
        goto cleanup;
    }

    /* select the audio stream */
    audio_stream_index = av_find_best_stream(fmt_ctx, AVMEDIA_TYPE_AUDIO,
                                             -1, -1, &aud_dec, 0);
    if (audio_stream_index >= 0) {

        const AVCodecParameters* audparms = fmt_ctx->streams[audio_stream_index]->codecpar;
        const AVCodec *audcodec = avcodec_find_decoder(audparms->codec_id);
        if (audcodec != nullptr)
        {
            aud_dec_ctx = avcodec_alloc_context3(audcodec);
            /* transfer audio codec parameters to context */
            if (avcodec_parameters_to_context(aud_dec_ctx, audparms) < 0)
            {
                MYTRACE(TTEXT("Failed to transfer audio codec properties to decoder context\n"));
                audio_stream_index = -1;
            }
            /* init the audio decoder */
            else if (avcodec_open2(aud_dec_ctx, aud_dec, nullptr) < 0)
            {
                MYTRACE(TTEXT("Failed to open FFmpeg audio decoder\n"));
                audio_stream_index = -1;
            }
        }
        else
        {
            audio_stream_index = -1;
        }
    }

    /* select the video stream */
    video_stream_index = av_find_best_stream(fmt_ctx, AVMEDIA_TYPE_VIDEO,
                                             -1, -1, &vid_dec, 0);
    if (video_stream_index >= 0) {
        const AVStream* vidstream = fmt_ctx->streams[video_stream_index];
        if ((vidstream->disposition & AV_DISPOSITION_ATTACHED_PIC) != 0)
        {
            video_stream_index = -1;
        }
    }
    if (video_stream_index >= 0) {
        const AVStream* vidstream = fmt_ctx->streams[video_stream_index];
        const AVCodecParameters* vidparms = vidstream->codecpar;
        const AVCodec *vidcodec = avcodec_find_decoder(vidparms->codec_id);
        if (vidcodec != nullptr)
        {
            vid_dec_ctx = avcodec_alloc_context3(vidcodec);
            /* transfer video codec parameters to context */
            if (avcodec_parameters_to_context(vid_dec_ctx, vidparms) < 0)
            {
                MYTRACE(TTEXT("Failed to transfer video codec properties to decoder context\n"));
                video_stream_index = -1;
            }
            /* init the video decoder */
            else if (avcodec_open2(vid_dec_ctx, vid_dec, nullptr) < 0)
            {
                video_stream_index = -1;
            }
        }
        else
        {
            video_stream_index = -1;
        }

    }


cleanup:

    if(audio_stream_index < 0 && video_stream_index < 0)
    {
        avformat_close_input(&fmt_ctx);
        fmt_ctx = nullptr;

        return false;
    }
    return true;    
}



static AVFilterGraph* CreateVideoFilterGraph(AVFormatContext *fmt_ctx,
                                      AVCodecContext* vid_dec_ctx,
                                      AVFilterContext*& vid_buffersink_ctx,
                                      AVFilterContext*& vid_buffersrc_ctx,
                                      int video_stream_index,
                                      AVPixelFormat output_pixfmt);

static void FillMediaFileProp(AVFormatContext *fmt_ctx,
                       AVCodecContext *aud_dec_ctx,
                       AVCodecContext *vid_dec_ctx,
                       int video_stream_index,
                       MediaFileProp& out_prop)
{
    if (aud_dec_ctx != nullptr)
    {
        out_prop.audio = media::AudioFormat(aud_dec_ctx->sample_rate, aud_dec_ctx->ch_layout.nb_channels);
    }

    if ((vid_dec_ctx != nullptr) && video_stream_index >= 0)
    {
        // set frame rate
        const AVStream* vidstream = fmt_ctx->streams[video_stream_index];
        out_prop.video = media::VideoFormat(vid_dec_ctx->width, vid_dec_ctx->height,
                                            vidstream->avg_frame_rate.num,
                                            vidstream->avg_frame_rate.den,
                                            media::FOURCC_RGB32);
    }

    out_prop.duration_ms = static_cast<uint32_t>((fmt_ctx->duration * av_q2d(AV_TIME_BASE_Q)) * 1000);
}

bool GetAVMediaFileProp(const tstring& filename, MediaFileProp& out_prop)
{
    InitAVConv();

    AVFormatContext *fmt_ctx = nullptr;
    AVCodecContext *aud_dec_ctx = nullptr;
    AVCodecContext *vid_dec_ctx = nullptr;
    int audio_stream_index = -1;
    int video_stream_index = -1;

    if(!OpenInput(filename, nullptr, nullptr, fmt_ctx, aud_dec_ctx, vid_dec_ctx,
                  audio_stream_index, video_stream_index))
        return false;

    FillMediaFileProp(fmt_ctx, aud_dec_ctx, vid_dec_ctx, video_stream_index, out_prop);
    out_prop.filename = filename;

    if (aud_dec_ctx != nullptr)
        avcodec_free_context(&aud_dec_ctx);

    if (vid_dec_ctx != nullptr)
        avcodec_free_context(&vid_dec_ctx);

    avformat_close_input(&fmt_ctx);

    return out_prop.IsValid();
}


FFmpegStreamer::FFmpegStreamer(const tstring& filename, const MediaStreamOutput& out_prop)
    : MediaFileStreamer(filename, out_prop)
{
    InitAVConv();
}

FFmpegStreamer::~FFmpegStreamer()
{
    Close();
    MYTRACE(TTEXT("~FFmpegStreamer()\n"));
}

bool FFmpegStreamer::SetupInput(const AVInputFormat *iformat,
                                AVDictionary *options,
                                AVFormatContext*& fmt_ctx,
                                AVCodecContext*& aud_dec_ctx,
                                AVCodecContext*& vid_dec_ctx,
                                int& audio_stream_index,
                                int& video_stream_index)
{
    return OpenInput(m_media_in.filename, iformat, options, fmt_ctx, aud_dec_ctx,
                     vid_dec_ctx, audio_stream_index, video_stream_index);
}


void FFmpegStreamer::Run()
{
    AVFormatContext *fmt_ctx = nullptr;
    int audio_stream_index = -1;
    int video_stream_index = -1;
    AVInputFormat *in_fmt = nullptr;
    AVDictionary *options = nullptr;
    AVCodecContext *aud_dec_ctx= nullptr;
    AVCodecContext *vid_dec_ctx = nullptr;

    AVFilterContext *aud_buffersink_ctx = nullptr;
    AVFilterContext *aud_buffersrc_ctx = nullptr;
    AVFilterContext *vid_buffersink_ctx = nullptr;
    AVFilterContext *vid_buffersrc_ctx = nullptr;
    AVFilterGraph *audio_filter_graph = nullptr;
    AVFilterGraph *video_filter_graph = nullptr;
    AVFrame* aud_frame = av_frame_alloc();
    AVFrame* vid_frame = av_frame_alloc();
    AVFrame* filt_frame = av_frame_alloc();

    int ret = 0;
    bool stop = false, initial_mediastream_ctl = true;;
    MediaStreamControl state = MEDIASTREAM_CTRL_NONE;

    if(!SetupInput(in_fmt, options, fmt_ctx, aud_dec_ctx, vid_dec_ctx,
                   audio_stream_index, video_stream_index))
    {
        MYTRACE(TTEXT("Failed to setup input: %s\n"), m_media_in.filename.c_str());
        m_open.set_value(false);
        goto end;
    }

    FillMediaFileProp(fmt_ctx, aud_dec_ctx, vid_dec_ctx, video_stream_index, m_media_in);

    if (m_media_in.HasAudio() && !GetMediaOutput().HasAudio() && (GetMediaOutput().audio_duration_ms != 0u))
    {
        int const audio_samples = PCM16_DURATION_SAMPLES(GetMediaOutput().audio_duration_ms, m_media_in.audio.samplerate);
        MediaStreamOutput const newoutput(m_media_in.audio, audio_samples, GetMediaOutput().video);
        ModifyMediaOutput() = newoutput;
    }

    if(GetMediaOutput().HasAudio() && audio_stream_index >= 0)
    {
        audio_filter_graph = CreateAudioFilterGraph(fmt_ctx, aud_dec_ctx,
                                                    aud_buffersink_ctx,
                                                    aud_buffersrc_ctx,
                                                    audio_stream_index,
                                                    GetMediaOutput().audio.channels,
                                                    GetMediaOutput().audio.samplerate);

        if(audio_filter_graph == nullptr)
        {
            m_open.set_value(false);
            goto end;
        }
    }
    else
    {
        audio_stream_index = -1; //disable audio processing
        ModifyMediaOutput().audio = media::AudioFormat();
    }

    if (GetMediaOutput().video.fourcc != media::FOURCC_NONE && video_stream_index >= 0)
    {
        video_filter_graph = CreateVideoFilterGraph(fmt_ctx, vid_dec_ctx,
                                                    vid_buffersink_ctx,
                                                    vid_buffersrc_ctx,
                                                    video_stream_index,
                                                    AV_PIX_FMT_RGB32);
        if(video_filter_graph == nullptr)
        {
            m_open.set_value(false);
            MYTRACE(TTEXT("Failed to create video filter. Device: %s, fmt %dx%d@%d fourCC: %u\n"),
                    m_media_in.filename.c_str(), GetMediaOutput().video.width, GetMediaOutput().video.height,
                    ((GetMediaOutput().video.fps_denominator != 0) ? GetMediaOutput().video.fps_numerator / GetMediaOutput().video.fps_denominator : -1),
                    GetMediaOutput().video.fourcc);
            goto end;
        }

        ModifyMediaOutput().video = m_media_in.video;
        ModifyMediaOutput().video.fourcc = media::FOURCC_RGB32;
    }
    else
    {
        video_stream_index = -1;
        ModifyMediaOutput().video = media::VideoFormat();
    }

    //open and ready to start
    m_open.set_value(true);

    InitBuffers();

    //wait for start signal
    MYTRACE_COND(DEBUG_MEDIASTREAMER, TTEXT("MediaStreamer %p FFmpeg waiting to start streaming: %s\n"),
                 this, m_media_in.filename.c_str());
    state = GetStreamControl();
    stop = state == MEDIASTREAM_CTRL_STOP;

    MediaStreamStatus status;
    uint32_t start_time;
    uint32_t start_offset;
    uint32_t totalpausetime;
    int64_t curaudiotime;
    int64_t curvideotime;

    status = MEDIASTREAM_STARTED;
    start_time = GETTIMESTAMP();
    start_offset = MEDIASTREAMER_OFFSET_IGNORE;
    totalpausetime = 0;
    curaudiotime = curvideotime = 0;

    /* read all packets */
    AVPacket packet;

    while (!stop)
    {
        MYTRACE_COND(DEBUG_MEDIASTREAMER, TTEXT("MediaStreamer %p time sync: Audio %u, Video %u\n"),
                     this, uint32_t(curaudiotime), uint32_t(curvideotime));

        if (curaudiotime >= 0)
            m_media_in.elapsed_ms = static_cast<uint32_t>(curaudiotime);
        else if (curvideotime >= 0)
            m_media_in.elapsed_ms = static_cast<uint32_t>(curvideotime);

        if (start_offset != MEDIASTREAMER_OFFSET_IGNORE)
            m_media_in.elapsed_ms += start_offset;

        switch (state)
        {
        case MEDIASTREAM_CTRL_PAUSE:
        {
            // we have been told to pause. If stream started in paused state then we don't
            // send a status update that we're paused (backwards compatible)
            if (m_statuscallback && !initial_mediastream_ctl)
                m_statuscallback(m_media_in, MEDIASTREAM_PAUSED);

            MYTRACE_COND(DEBUG_MEDIASTREAMER, TTEXT("MediaStreamer %p playback pausing\n"), this);

            uint32_t pausetime = GETTIMESTAMP();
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
                MYTRACE_COND(DEBUG_MEDIASTREAMER, TTEXT("MediaStreamer %p playback resumed\n"), this);
                break;
            case MEDIASTREAM_CTRL_NONE:
                assert(false); // unknown state;
            case MEDIASTREAM_CTRL_STOP:
                stop = true;
                MYTRACE_COND(DEBUG_MEDIASTREAMER, TTEXT("MediaStreamer %p playback aborted during pause\n"), this);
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

        // check if we should seek
        auto newoffset = SetOffset(MEDIASTREAMER_OFFSET_IGNORE);
        if (newoffset != MEDIASTREAMER_OFFSET_IGNORE)
        {
            double offset_sec = newoffset;
            offset_sec /= 1000.0;

            bool seek_success = true;

            if (audio_stream_index >= 0)
            {
                auto *aud_stream = fmt_ctx->streams[audio_stream_index];
                double const curaudio_sec = curaudiotime / 1000.0;
                double const difftime_sec = (offset_sec > curaudio_sec)? offset_sec - curaudio_sec : curaudio_sec - offset_sec;

                if (av_seek_frame(fmt_ctx, audio_stream_index, difftime_sec / av_q2d(aud_stream->time_base),
                                  (offset_sec > curaudio_sec? 0 : AVSEEK_FLAG_BACKWARD)) < 0)
                {
                    MYTRACE(TTEXT("Failed to seek to audio position %u in %s\n"), static_cast<uint32_t>(offset_sec * 1000), m_media_in.filename.c_str());
                    seek_success = false;
                }
                else
                {
                    MYTRACE(TTEXT("Seeked to audio position %u in %s\n"), static_cast<uint32_t>(offset_sec * 1000), m_media_in.filename.c_str());
                }
            }

            if (video_stream_index >= 0)
            {
                auto *vid_stream = fmt_ctx->streams[video_stream_index];
                double const curvideo_sec = curvideotime / 1000.0;
                double const difftime_sec = (offset_sec > curvideo_sec)? offset_sec - curvideo_sec : curvideo_sec - offset_sec;

                if (av_seek_frame(fmt_ctx, video_stream_index, difftime_sec / av_q2d(vid_stream->time_base),
                                  (offset_sec > curvideo_sec? 0 : AVSEEK_FLAG_BACKWARD)) < 0)
                {
                    MYTRACE(TTEXT("Failed to seek to video position %u in %s\n"), static_cast<uint32_t>(offset_sec * 1000), m_media_in.filename.c_str());
                    seek_success = false;
                }
                else
                {
                    MYTRACE(TTEXT("Seeked to video position %u in %s\n"), static_cast<uint32_t>(offset_sec * 1000), m_media_in.filename.c_str());
                }

            }

            if (seek_success)
            {
                m_media_in.elapsed_ms = newoffset;
                start_time = GETTIMESTAMP();
                totalpausetime = 0;
                start_offset = MEDIASTREAMER_OFFSET_IGNORE;

                ClearBuffers();

                status = MEDIASTREAM_STARTED;
            }
        }

        if (status != MEDIASTREAM_NONE)
        {
            if (m_statuscallback)
                m_statuscallback(m_media_in, status);

            status = MEDIASTREAM_NONE;
        }

        if (av_read_frame(fmt_ctx, &packet) < 0)
            break;

        if (packet.stream_index == audio_stream_index)
        {
            ret = avcodec_send_packet(aud_dec_ctx, &packet);
            if (ret < 0)
            {
                MYTRACE(TTEXT("Error decoding audio\n"));
                continue;
            }

            ret = avcodec_receive_frame(aud_dec_ctx, aud_frame);
            if (ret == 0)
            {
//                 cout << "Audio frame " << n_audframe++ << " at time " << (tm * av_q2d(aud_time_base)) << endl;

                /* push the audio data from decoded frame into the filtergraph */
                if (av_buffersrc_add_frame(aud_buffersrc_ctx, aud_frame) < 0) {
                    MYTRACE(TTEXT("Error while feeding the audio filtergraph\n"));
                    break;
                }

                curaudiotime = ProcessAudioBuffer(aud_buffersink_ctx, filt_frame,
                                                  fmt_ctx->streams[audio_stream_index],
                                                  start_time, start_offset);
                if (curaudiotime < 0)
                {
                    goto fail;
                }
            }
            else if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
            {
                MYTRACE(TTEXT("Cannot decode audio frame\n"));
            }
            else
            {
                MYTRACE(TTEXT("Error decoding audio stream.\n"));
                // should we just exit?
            }
        }
        else if(packet.stream_index == video_stream_index)
        {
            ret = avcodec_send_packet(vid_dec_ctx, &packet);
            if (ret < 0) {
                MYTRACE(TTEXT("Error decoding video\n"));
                break;
            }

            ret = avcodec_receive_frame(vid_dec_ctx, vid_frame);
            if (ret == 0)
            {
                // vid_frame->pts = av_frame_get_best_effort_timestamp(vid_frame);

                /* push the decoded frame into the filtergraph */
                if (av_buffersrc_add_frame(vid_buffersrc_ctx, vid_frame) < 0)
                {
                    MYTRACE(TTEXT("Error while feeding the filtergraph\n"));
                    break;
                }

                curvideotime = ProcessVideoBuffer(vid_buffersink_ctx, filt_frame,
                                                  fmt_ctx->streams[video_stream_index],
                                                  start_time, start_offset);
                if (curvideotime < 0)
                {
                    goto fail;
                }

            }
            else if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
            {
                MYTRACE(TTEXT("Cannot decode video frame\n"));
            }
            else
            {
                MYTRACE(TTEXT("Error decoding video stream.\n"));
                // should we just exit?
            }
        } // stream index
        av_packet_unref(&packet);

        if (m_statuscallback)
            m_statuscallback(m_media_in, MEDIASTREAM_PLAYING);

        while (!stop && ProcessAVQueues(start_time, GETTIMESTAMP() - totalpausetime, false))
        {
            // check for new user request to break loop
            state = GetStreamControl(std::chrono::milliseconds(0));
            if (state != MEDIASTREAM_CTRL_NONE)
                break;
        }

        initial_mediastream_ctl = false;
        // check for new user request
        state = state != MEDIASTREAM_CTRL_NONE ? state : GetStreamControl(std::chrono::milliseconds(0));
    } // while

    // flushing. Only check for MEDIASTREAM_CTRL_STOP
    while (!stop && ProcessAVQueues(start_time, GETTIMESTAMP() - totalpausetime, true))
    {
        stop = GetStreamControl(std::chrono::milliseconds(0)) == MEDIASTREAM_CTRL_STOP;
    }

    //don't do callback if thread is asked to quit
    SetCompleted();
    if (m_statuscallback && !stop)
        m_statuscallback(m_media_in, MEDIASTREAM_FINISHED);

    MYTRACE_COND(DEBUG_MEDIASTREAMER, TTEXT("MediaStreamer %p FFmpeg finished streaming: %s\n"),
                 this, m_media_in.filename.c_str());
    goto end;

fail:
    //don't do callback if thread is asked to quit
    if (m_statuscallback && !stop)
        m_statuscallback(m_media_in, MEDIASTREAM_ERROR);

end:
    if (audio_filter_graph != nullptr)
        avfilter_graph_free(&audio_filter_graph);
    if (aud_dec_ctx != nullptr)
        avcodec_free_context(&aud_dec_ctx);
    if (video_filter_graph != nullptr)
        avfilter_graph_free(&video_filter_graph);
    if (vid_dec_ctx != nullptr)
        avcodec_free_context(&vid_dec_ctx);
    if(fmt_ctx != nullptr)
        avformat_close_input(&fmt_ctx);
    av_frame_free(&aud_frame);
    av_frame_free(&vid_frame);
    av_frame_free(&filt_frame);
    MYTRACE_COND(DEBUG_MEDIASTREAMER, TTEXT("MediaStreamer %p quitting FFmpegStreamer thread\n"), this);
}

int64_t FFmpegStreamer::ProcessAudioBuffer(AVFilterContext* aud_buffersink_ctx,
                                           AVFrame* filt_frame,
                                           AVStream* aud_stream,
                                           uint32_t  /*start_time*/,
                                           uint32_t& start_offset)
{

    /* pull filtered audio from the filtergraph */

    int const ret = av_buffersink_get_frame(aud_buffersink_ctx, filt_frame);
    if(ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
        return 0;

    if(ret < 0)
        return -1;

    int64_t const frame_tm = filt_frame->best_effort_timestamp;
    double frame_sec = frame_tm * av_q2d(aud_stream->time_base);
    // initial frame may be -0.000072
    MYTRACE_COND(frame_sec < 0., TTEXT("MediaStreamer %p audio frame time is less than 0: %g\n"), this, frame_sec);
    frame_sec = std::max(0., frame_sec);
    auto frame_timestamp = static_cast<uint32_t>(frame_sec * 1000.0); //msec

    if (!IsSystemTime())
    {
        // initial frame should be timestamp = 0 msec. HTTP streams
        // can start in the middle of a long session
        if (start_offset == MEDIASTREAMER_OFFSET_IGNORE)
            start_offset = frame_timestamp;
        frame_timestamp -= start_offset;
    }

    int const n_channels = filt_frame->ch_layout.nb_channels;
    auto* audio_data = reinterpret_cast<short*>(filt_frame->data[0]);

    AudioFrame media_frame;
    media_frame.timestamp = frame_timestamp;
    media_frame.input_buffer = audio_data;
    media_frame.input_samples = filt_frame->nb_samples;
    assert(GetMediaOutput().audio.channels == n_channels);
    media_frame.inputfmt = GetMediaOutput().audio;
    QueueAudio(media_frame);

    av_frame_unref(filt_frame);

    return frame_timestamp;
}

int64_t FFmpegStreamer::ProcessVideoBuffer(AVFilterContext* vid_buffersink_ctx,
                                           AVFrame* filt_frame,
                                           AVStream* vid_stream,
                                           uint32_t start_time,
                                           uint32_t& start_offset)
{
    assert(W32_LEQ(start_time, GETTIMESTAMP()));

    /* pull filtered pictures from the filtergraph */

    int const ret = av_buffersink_get_frame(vid_buffersink_ctx, filt_frame);
    if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
        return 0;
    if (ret < 0)
        return -1;

    int64_t const frame_tm = filt_frame->best_effort_timestamp;
    double frame_sec = frame_tm * av_q2d(vid_stream->time_base);
    MYTRACE_COND(frame_sec < 0., TTEXT("MediaStreamer %p video frame time is less than 0: %g\n"), this, frame_sec);
    frame_sec = std::max(0., frame_sec);
    auto frame_timestamp = static_cast<uint32_t>(frame_sec * 1000.0); //msec

    if (!IsSystemTime())
    {
        // initial frame should be timestamp = 0 msec
        if (start_offset == MEDIASTREAMER_OFFSET_IGNORE)
            start_offset = frame_timestamp;
        frame_timestamp -= start_offset;
    }
    else
    {
#if defined(__APPLE__)
        // System time on Apple doesn't increase when computer
        // sleeps so we need to add the difference between
        // system time and monotonic time
        uint32_t const monotonicDiffMSec = GETTIMESTAMP() - (mach_absolute_time() / 1000000);
        frame_timestamp += monotonicDiffMSec;
        frame_sec += (monotonicDiffMSec / 1000) + ((monotonicDiffMSec % 1000) / 1000.);
#endif
        if (start_offset == MEDIASTREAMER_OFFSET_IGNORE)
        {
            // the first couple of frames we get might be from before 'start_time'
            if (W32_LT(frame_timestamp, start_time))
            {
                MYTRACE(TTEXT("Dropped video frame timestamped %u because it's before start time %u, pts: %.3f\n"),
                        frame_timestamp, start_time, frame_sec);
                av_frame_unref(filt_frame);
                return 1;
            }
            start_offset = 0;
        }
        assert(W32_GEQ(GETTIMESTAMP(), frame_timestamp));
        frame_timestamp -= start_time;
    }

    MYTRACE_COND(DEBUG_FFMPEG,
                 TTEXT("MediaStreamer %p Frame time: %u, Tick: %u. Duration: %u msec, pts: %.3f\n"),
                 this, frame_timestamp, GETTIMESTAMP(), GETTIMESTAMP() - start_time, frame_sec);

    int const bmp_size = filt_frame->height * filt_frame->linesize[0];
    VideoFrame media_frame(reinterpret_cast<char*>(filt_frame->data[0]),
                           bmp_size, filt_frame->width, filt_frame->height,
                           GetMediaOutput().video.fourcc, true);
    media_frame.timestamp = frame_timestamp;

    assert(filt_frame->width == m_media_in.video.width);
    assert(filt_frame->height == m_media_in.video.height);

    QueueVideo(media_frame);

    av_frame_unref(filt_frame);

    return frame_timestamp;
}



AVFilterGraph* CreateAudioFilterGraph(AVFormatContext *fmt_ctx,
                                      AVCodecContext* aud_dec_ctx,
                                      AVFilterContext*& aud_buffersink_ctx,
                                      AVFilterContext*& aud_buffersrc_ctx,
                                      int audio_stream_index,
                                      int out_channels,
                                      int out_samplerate)
{
    //init filters
    AVFilterGraph *filter_graph = nullptr;

    const AVFilter *abuffersrc  = avfilter_get_by_name("abuffer");
    const AVFilter *abuffersink = avfilter_get_by_name("abuffersink");
    AVFilterInOut *outputs = avfilter_inout_alloc();
    AVFilterInOut *inputs  = avfilter_inout_alloc();
    const AVFilterLink *outlink = nullptr;
    std::array<char, 512> args{};
    std::array<char, 100> filter_descr{};
    std::array<char, 64> ch_layout_str{};
    int ret = 0;
    AVRational const time_base = fmt_ctx->streams[audio_stream_index]->time_base;
    AVChannelLayout out_ch_layout = {};
    av_channel_layout_default(&out_ch_layout, out_channels);

    filter_graph = avfilter_graph_alloc();

    if (aud_dec_ctx->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC)
        av_channel_layout_default(&aud_dec_ctx->ch_layout, aud_dec_ctx->ch_layout.nb_channels);

    av_channel_layout_describe(&aud_dec_ctx->ch_layout, ch_layout_str.data(), ch_layout_str.size());
    snprintf(args.data(), args.size(),
             "time_base=%d/%d:sample_rate=%d:sample_fmt=%s:channel_layout=%s",
             time_base.num, time_base.den, aud_dec_ctx->sample_rate,
             av_get_sample_fmt_name(aud_dec_ctx->sample_fmt), ch_layout_str.data());

    ret = avfilter_graph_create_filter(&aud_buffersrc_ctx, abuffersrc, "in",
                                       args.data(), nullptr, filter_graph);
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot create audio buffer source\n"));
        goto error;
    }

    /* buffer audio sink: to terminate the filter chain. */
#if LIBAVUTIL_VERSION_MAJOR >= 60
    aud_buffersink_ctx = avfilter_graph_alloc_filter(filter_graph, abuffersink, "out");
    if (aud_buffersink_ctx == nullptr) {
        MYTRACE(TTEXT("Cannot create audio buffer sink\n"));
        goto error;
    }

    {
        const std::array<enum AVSampleFormat, 1> sample_fmts = { AV_SAMPLE_FMT_S16 };
        ret = av_opt_set_array(aud_buffersink_ctx, "sample_formats",
                               AV_OPT_SEARCH_CHILDREN,
                               0, sample_fmts.size(), AV_OPT_TYPE_SAMPLE_FMT, sample_fmts.data());
    }
    if (ret < 0) {
        MYTRACE(TTEXT("Failed to set output sample fmt\n"));
        goto error;
    }

    {
        const std::array<AVChannelLayout, 1> channel_layouts = { out_ch_layout };
        ret = av_opt_set_array(aud_buffersink_ctx, "channel_layouts",
                               AV_OPT_SEARCH_CHILDREN,
                               0, channel_layouts.size(), AV_OPT_TYPE_CHLAYOUT, channel_layouts.data());
    }
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot set output channel layout\n"));
        goto error;
    }

    {
        const std::array<int, 1> samplerates = { out_samplerate };
        ret = av_opt_set_array(aud_buffersink_ctx, "samplerates",
                               AV_OPT_SEARCH_CHILDREN,
                               0, samplerates.size(), AV_OPT_TYPE_INT, samplerates.data());
    }
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot set output sample rate\n"));
        goto error;
    }

    ret = avfilter_init_dict(aud_buffersink_ctx, nullptr);
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot initialize audio buffer sink\n"));
        goto error;
    }
#else
    ret = avfilter_graph_create_filter(&aud_buffersink_ctx, abuffersink, "out",
                                       nullptr, nullptr, filter_graph);
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot create audio buffer sink\n"));
        goto error;
    }

    {
        const std::array<enum AVSampleFormat, 2> OUT_SAMPLE_FMTS = { AV_SAMPLE_FMT_S16, AV_SAMPLE_FMT_NONE };
        ret = av_opt_set_int_list(aud_buffersink_ctx, "sample_fmts", OUT_SAMPLE_FMTS.data(), -1,
                                  AV_OPT_SEARCH_CHILDREN);
    }
    if (ret < 0) {
        MYTRACE(TTEXT("Failed to set output sample fmt\n"));
        goto error;
    }

    {
        std::array<int64_t, 2> out_channel_layouts = { static_cast<int64_t>(out_channels == 1 ? AV_CH_LAYOUT_MONO : AV_CH_LAYOUT_STEREO), -1 };
        ret = av_opt_set_int_list(aud_buffersink_ctx, "channel_layouts", out_channel_layouts.data(), -1,
                                  AV_OPT_SEARCH_CHILDREN);
    }
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot set output channel layout\n"));
        goto error;
    }

    {
        std::array<int, 2> out_sample_rates = { out_samplerate, -1 };
        ret = av_opt_set_int_list(aud_buffersink_ctx, "sample_rates", out_sample_rates.data(), -1,
                                  AV_OPT_SEARCH_CHILDREN);
    }
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot set output sample rate\n"));
        goto error;
    }
#endif

    /* Endpoints for the filter graph. */
    outputs->name       = av_strdup("in");
    outputs->filter_ctx = aud_buffersrc_ctx;
    outputs->pad_idx    = 0;
    outputs->next       = nullptr;

    inputs->name       = av_strdup("out");
    inputs->filter_ctx = aud_buffersink_ctx;
    inputs->pad_idx    = 0;
    inputs->next       = nullptr;

    snprintf(filter_descr.data(), filter_descr.size(),
             "aresample=%d,aformat=sample_fmts=s16:channel_layouts=%s",
             out_samplerate, (out_channels == 2?"stereo":"mono"));

    if ((ret = avfilter_graph_parse(filter_graph, filter_descr.data(),
                                    inputs, outputs, nullptr)) < 0)
    {
        MYTRACE(TTEXT("Failed to parse graph\n"));
        goto error;
    }

    if ((ret = avfilter_graph_config(filter_graph, nullptr)) < 0)
        goto error;

    /* Print summary of the sink buffer
     * Note: args buffer is reused to store channel layout string */
    outlink = aud_buffersink_ctx->inputs[0];
    // av_get_channel_layout_string(args, sizeof(args), -1, outlink->channel_layout);
    // av_log(NULL, AV_LOG_INFO, "Output: srate:%dHz fmt:%s chlayout:%s\n",
    //        (int)outlink->sample_rate,
    //        (char *)av_x_if_null(av_get_sample_fmt_name((AVSampleFormat)outlink->format), "?"),
    //        args);

    goto end;

error:
    avfilter_graph_free(&filter_graph);
    filter_graph = nullptr;

end:
    // avfilter_inout_free(&inputs);
    // avfilter_inout_free(&outputs);

    return filter_graph;
}


AVFilterGraph* CreateVideoFilterGraph(AVFormatContext *fmt_ctx,
                                      AVCodecContext* vid_dec_ctx,
                                      AVFilterContext*& vid_buffersink_ctx,
                                      AVFilterContext*& vid_buffersrc_ctx,
                                      int video_stream_index,
                                      AVPixelFormat output_pixfmt)
{
    //init filters
    AVFilterGraph *filter_graph = nullptr;
    std::array<char, 512> args{};
    int ret = 0;
    const AVFilter *buffersrc  = avfilter_get_by_name("buffer");
    const AVFilter *buffersink = avfilter_get_by_name("buffersink");
    AVFilterInOut *outputs = avfilter_inout_alloc();
    AVFilterInOut *inputs  = avfilter_inout_alloc();
    AVRational const time_base = fmt_ctx->streams[video_stream_index]->time_base;
    std::array<char, 100> filters_descr{};

    snprintf(filters_descr.data(), filters_descr.size(), "scale=%d:%d",
             vid_dec_ctx->width, vid_dec_ctx->height);

    filter_graph = avfilter_graph_alloc();

    /* buffer video source: the decoded frames from the decoder will be inserted here. */
    snprintf(args.data(), args.size(),
             "video_size=%dx%d:pix_fmt=%d:time_base=%d/%d:pixel_aspect=%d/%d",
             vid_dec_ctx->width, vid_dec_ctx->height, vid_dec_ctx->pix_fmt,
             time_base.num, time_base.den,
             vid_dec_ctx->sample_aspect_ratio.num, vid_dec_ctx->sample_aspect_ratio.den);

    MYTRACE(TTEXT("%s\n"), args.data());

    ret = avfilter_graph_create_filter(&vid_buffersrc_ctx, buffersrc, "in",
                                       args.data(), nullptr, filter_graph);
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot create buffer source\n"));
        goto error;
    }

    /* buffer video sink: to terminate the filter chain. */
#if LIBAVUTIL_VERSION_MAJOR >= 60
    vid_buffersink_ctx = avfilter_graph_alloc_filter(filter_graph, buffersink, "out");
    if (vid_buffersink_ctx == nullptr) {
        MYTRACE(TTEXT("Cannot create buffer sink\n"));
        goto error;
    }

    {
        const std::array<enum AVPixelFormat, 1> pixel_formats = { output_pixfmt };
        ret = av_opt_set_array(vid_buffersink_ctx, "pixel_formats",
                               AV_OPT_SEARCH_CHILDREN,
                               0, pixel_formats.size(), AV_OPT_TYPE_PIXEL_FMT, pixel_formats.data());
    }
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot set output pixel format\n"));
        goto error;
    }

    ret = avfilter_init_dict(vid_buffersink_ctx, nullptr);
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot initialize video buffer sink\n"));
        goto error;
    }
#else
    {
        const std::array<enum AVPixelFormat, 2> PIX_FMTS = { output_pixfmt, AV_PIX_FMT_NONE };
        ret = avfilter_graph_create_filter(&vid_buffersink_ctx, buffersink, "out",
                                           nullptr, nullptr, filter_graph);
        if (ret < 0) {
            MYTRACE(TTEXT("Cannot create buffer sink\n"));
            goto error;
        }

        ret = av_opt_set_int_list(vid_buffersink_ctx, "pix_fmts", PIX_FMTS.data(),
                                  AV_PIX_FMT_NONE, AV_OPT_SEARCH_CHILDREN);
    }
    if (ret < 0) {
        MYTRACE(TTEXT("Cannot set output pixel format\n"));
        goto error;
    }
#endif

    /* Endpoints for the filter graph. */
    outputs->name       = av_strdup("in");
    outputs->filter_ctx = vid_buffersrc_ctx;
    outputs->pad_idx    = 0;
    outputs->next       = nullptr;

    inputs->name       = av_strdup("out");
    inputs->filter_ctx = vid_buffersink_ctx;
    inputs->pad_idx    = 0;
    inputs->next       = nullptr;

    if ((ret = avfilter_graph_parse(filter_graph, filters_descr.data(),
                                    inputs, outputs, nullptr)) < 0)
        goto error;

    if ((ret = avfilter_graph_config(filter_graph, nullptr)) < 0)
        goto error;

    goto end;

error:
    avfilter_graph_free(&filter_graph);
    filter_graph = nullptr;

end:
    // avfilter_inout_free(&inputs);
    // avfilter_inout_free(&outputs);

    return filter_graph;

}
