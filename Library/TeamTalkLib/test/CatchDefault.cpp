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

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include "CatchUtil.h"
#include "TTUnitTest.h"
#include "avstream/AudioResampler.h"
#include "avstream/MediaStreamer.h"
#include "avstream/SoundSystem.h"
#include "avstream/VideoCapture.h"
#include "bin/ttsrv/ServerUtil.h"
#include "codec/MediaUtil.h"
#include "codec/SpeexEncoder.h"
#include "codec/WaveFile.h"
#include "myace/MyACE.h"
#include "myace/MyINet.h"
#include "mystd/MyStd.h"
#include "settings/Settings.h"
#include "teamtalk/Commands.h"
#include "teamtalk/Common.h"
#include "teamtalk/CodecCommon.h"
#include "teamtalk/PacketLayout.h"
#include "teamtalk/StreamHandler.h"
#include "teamtalk/client/AudioMuxer.h"
#include "teamtalk/client/AudioThread.h"
#include "teamtalk/client/Client.h"
#include "teamtalk/client/ClientNodeBase.h"

#if defined(ENABLE_OGG)
#include "codec/OggFileIO.h"
#endif

#if defined(ENABLE_OPUS)
#include "avstream/OpusFileStreamer.h"
#include "codec/OpusDecoder.h"
#include "codec/OpusEncoder.h"
#endif

#if defined(ENABLE_FFMPEG)
#include "avstream/FFmpegStreamer.h"
#endif

#if defined(WIN32) && defined(ENABLE_MEDIAFOUNDATION)
#include "avstream/MFStreamer.h"
#include "avstream/SoundSystemBase.h"
#endif

#if defined(ENABLE_PORTAUDIO) && defined(WIN32)
#include "avstream/PortAudioWrapper.h"
#endif

#include "avstream/SoundSystemBase.h"

#include <ace/ACE.h>
#include <ace/Addr.h>
#include <ace/Connector.h>
#include <ace/FILE_Addr.h>
#include <ace/FILE_Connector.h>
#include <ace/FILE_IO.h>
#include <ace/Reactor.h>
#include <ace/SSL/SSL_Context.h>
#include <ace/Select_Reactor.h>
#include <ace/Synch_Options.h>
#include <ace/Timer_Heap.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,non-pod-global-static,readability-function-cognitive-complexity)

#if defined(WIN32)

#include <MMDeviceApi.h>
#include <Mmsystem.h>
#include <ace/Init_ACE.h>
#include <atlbase.h>
#include <cassert>
#include <mfapi.h>
#include <propsys.h>

static class WinInit
{
public:
    WinInit()
    {
        int ret = ACE::init();
        assert(ret >= 0);
#if defined(ENABLE_MEDIAFOUNDATION)
        HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
        assert(SUCCEEDED(hr));
#endif
    }
    ~WinInit()
    {
        int ret = ACE::fini();
        assert(ret >= 0);
    }
} wininit;
#endif

static std::vector<char> FlattenPacket(const teamtalk::FieldPacket& packet,
                                       std::vector<size_t>& offsets)
{
    int buffers = 0;
    const iovec* packet_buffers = packet.GetPacket(buffers);
    std::vector<char> result;
    offsets.clear();
    for(int i = 0; i < buffers; ++i)
    {
        offsets.push_back(result.size());
        const auto* begin = static_cast<const char*>(packet_buffers[i].iov_base);
        result.insert(result.end(), begin, begin + packet_buffers[i].iov_len);
    }
    return result;
}

TEST_CASE("Reject malformed 12-bit packet arrays", "[packet]")
{
    using namespace teamtalk;

    SECTION("one-byte remainder in encoded audio frame sizes")
    {
        const std::array<char, 1> audio = {0};
        AudioPacket packet(PACKET_KIND_VOICE, 1, 2, 3, 4, audio.data(),
                           audio.size(), std::vector<uint16_t>{1});
        std::vector<size_t> offsets;
        auto bytes = FlattenPacket(packet, offsets);
        auto* fields = reinterpret_cast<uint8_t*>(bytes.data()) +
                       TT_CHANNEL_HEADER_SIZE;
        auto* frame_sizes = FINDFIELD_TYPE(
            fields, AudioPacket::FIELDTYPE_ENCFRAMESIZES,
            bytes.size() - TT_CHANNEL_HEADER_SIZE);
        REQUIRE(frame_sizes != nullptr);

        const auto field_offset = static_cast<size_t>(
            frame_sizes - reinterpret_cast<uint8_t*>(bytes.data()));
        WRITEFIELD_TYPE(frame_sizes, AudioPacket::FIELDTYPE_ENCFRAMESIZES, 1);
        bytes.resize(field_offset + FIELDVALUE_PREFIX + 1);

        AudioPacket malformed(bytes.data(), static_cast<uint16_t>(bytes.size()));
        CHECK(malformed.GetEncodedFrameSizes().empty());
    }

    SECTION("declared block size exceeds block data")
    {
        const std::array<char, 2> block_data = {1, 2};
        map_block_t input_blocks = {
            {7, DesktopBlock{.block_data=block_data.data(), .block_size=static_cast<uint16_t>(block_data.size())}},
        };
        DesktopPacket packet(1, 2, 3, 51, 20, 0, 0, 1, input_blocks,
                             block_frags_t{}, mmap_dup_blocks_t{});
        std::vector<size_t> offsets;
        auto bytes = FlattenPacket(packet, offsets);
        REQUIRE(offsets.size() >= 3);

        auto* block_info = reinterpret_cast<uint8_t*>(bytes.data()) + offsets[2];
        REQUIRE(READFIELD_SIZE(block_info) == 3);
        SET2_UINT12_PTR(READFIELD_DATAPTR(block_info), 7, 3);

        DesktopPacket malformed(bytes.data(), static_cast<uint16_t>(bytes.size()));
        map_block_t output_blocks;
        CHECK_FALSE(malformed.GetBlocks(output_blocks));
        CHECK(output_blocks.empty());
    }
}
      
TEST_CASE("Reject incomplete desktop packet ranges", "[packet]")
{
    using namespace teamtalk;

    SECTION("duplicate block range missing its high value")
    {
        mmap_dup_blocks_t input_ranges;
        input_ranges.emplace(4, std::set<uint16_t>{5, 6});
        DesktopPacket packet(1, 2, 3, 51, 20, 0, 0, 1, map_block_t{},
                             block_frags_t{}, input_ranges);
        std::vector<size_t> offsets;
        auto bytes = FlattenPacket(packet, offsets);
        REQUIRE(offsets.size() >= 3);

        auto* range_field = reinterpret_cast<uint8_t*>(bytes.data()) +
                            offsets.back();
        const auto range_type = READFIELD_TYPE(range_field);
        REQUIRE(READFIELD_SIZE(range_field) == 5);
        WRITEFIELD_TYPE(range_field, range_type, 3);
        bytes.resize(offsets.back() + FIELDVALUE_PREFIX + 3);

        DesktopPacket malformed(bytes.data(), static_cast<uint16_t>(bytes.size()));
        map_dup_blocks_t output_ranges;
        CHECK_FALSE(malformed.GetDuplicateBlocks(output_ranges));
        CHECK(output_ranges.empty());
    }

    SECTION("acknowledgement range missing its high value")
    {
        DesktopAckPacket packet(1, 2, 3, 4, 5, std::set<uint16_t>{},
                                packet_range_t{{6, 7}});
        std::vector<size_t> offsets;
        auto bytes = FlattenPacket(packet, offsets);
        REQUIRE(offsets.size() >= 3);

        auto* range_field = reinterpret_cast<uint8_t*>(bytes.data()) +
                            offsets.back();
        const auto range_type = READFIELD_TYPE(range_field);
        REQUIRE(READFIELD_SIZE(range_field) == 4);
        WRITEFIELD_TYPE(range_field, range_type, 2);
        bytes.resize(offsets.back() + FIELDVALUE_PREFIX + 2);

        DesktopAckPacket malformed(bytes.data(), static_cast<uint16_t>(bytes.size()));
        std::set<uint16_t> packets;
        CHECK_FALSE(malformed.GetPacketsAcked(packets));
        CHECK(packets.empty());
    }
}

#if defined(ENABLE_OGG) && defined(ENABLE_SPEEX)
TEST_CASE( "Ogg Write", "" )
{
    if (GITHUBSKIP)
    {
        std::cout << "Skipping \"Ogg Write\"... Weird file permission on Windows GitHub" << std::endl;
        return;
    }
    SpeexEncFile spxfile;
    REQUIRE( spxfile.Open(TTEXT("/foo.spx"), 1, DEFAULT_SPEEX_COMPLEXITY, 7, 32000, 48000, false) == false);
}
#endif

TEST_CASE( "AudioMuxerRawSameStreamTypeSameAudioFormat" )
{
    media::AudioInputFormat const inputfmt(media::AudioFormat(12000, 1), static_cast<int>(12000 * .01));
    const int TOTALSAMPLES = inputfmt.GetTotalSamples();
    const int FRAMESIZE = inputfmt.samples;
    const auto FMT = inputfmt.fmt;
    const int FRAMEBYTES = inputfmt.GetBytes();

    MsgQueue mixed_frames;
    mixed_frames.SetCapacity(1024 * 1024);

    AudioMuxer muxer(teamtalk::STREAMTYPE_VOICE);
    int const muxinterval_msec = inputfmt.GetDurationMSec() * 5;
    muxer.SetMuxInterval(muxinterval_msec);
    auto mixedfunc = [&] (teamtalk::StreamTypes  /*sts*/, const media::AudioFrame& frm)
    {
        REQUIRE(mixed_frames.Put(AudioFrameToMsgBlock(frm)));
    };

    REQUIRE(muxer.RegisterMuxCallback(inputfmt, mixedfunc));

    std::vector<int> userids;
    userids.push_back(10);
    userids.push_back(20);
    userids.push_back(30);
    std::vector< std::vector<short> > user_bufs;
    std::vector<media::AudioFrame> user_frames;
    user_bufs.reserve(userids.size());
    for (auto u : userids)
        user_bufs.emplace_back(inputfmt.GetTotalSamples(), u);

    for (size_t i=0;i<userids.size();++i)
    {
        media::AudioFrame frm(FMT, user_bufs[i].data(), inputfmt.samples, userids[i] * 1000);
        frm.streamid = userids[i];
        user_frames.push_back(frm);
    }

    REQUIRE(muxer.QueueUserAudio(user_frames[0].streamid, teamtalk::STREAMTYPE_VOICE, user_frames[0]));

    // test mixing of single stream
    std::unique_ptr<MsgBlock> mb;
    REQUIRE(mixed_frames.Get(mb));
    {
        media::AudioFrame const frm_mixed(mb.get());
        REQUIRE(std::memcmp(frm_mixed.input_buffer, user_frames[0].input_buffer, FRAMEBYTES) == 0);
    }

    REQUIRE(!mixed_frames.Get(mb, std::chrono::milliseconds(50)));

    user_frames[0].sample_no += FRAMESIZE;
    REQUIRE(muxer.QueueUserAudio(user_frames[0].streamid, teamtalk::STREAMTYPE_VOICE, user_frames[0]));

    REQUIRE(mixed_frames.Get(mb));
    {
        media::AudioFrame const frm_mixed(mb.get());
        REQUIRE(std::memcmp(frm_mixed.input_buffer, user_frames[0].input_buffer, FRAMEBYTES) == 0);
    }

    // test mixing of two stream
    REQUIRE(muxer.QueueUserAudio(user_frames[1].streamid, teamtalk::STREAMTYPE_VOICE, user_frames[1]));
    user_frames[0].sample_no += FRAMESIZE;
    REQUIRE(muxer.QueueUserAudio(user_frames[0].streamid, teamtalk::STREAMTYPE_VOICE, user_frames[0]));
    REQUIRE(mixed_frames.Get(mb));
    {
        media::AudioFrame const frm_mixed(mb.get());
        for (int i=0;i<TOTALSAMPLES;++i)
            REQUIRE(frm_mixed.input_buffer[i] == userids[0] + userids[1]);
    }

    user_frames[1].sample_no += FRAMESIZE;
    REQUIRE(muxer.QueueUserAudio(user_frames[1].streamid, teamtalk::STREAMTYPE_VOICE, user_frames[1]));
    REQUIRE(!mixed_frames.Get(mb, std::chrono::milliseconds(50)));

    // terminate stream for #0
    REQUIRE(muxer.QueueUserAudio(user_frames[0].streamid, teamtalk::STREAMTYPE_VOICE, media::AudioFrame()));

    REQUIRE(mixed_frames.Get(mb));
    {
        media::AudioFrame const frm_mixed(mb.get());
        REQUIRE(std::memcmp(frm_mixed.input_buffer, user_frames[1].input_buffer, FRAMEBYTES) == 0);
    }

    // terminate stream for #1
    REQUIRE(muxer.QueueUserAudio(user_frames[1].streamid, teamtalk::STREAMTYPE_VOICE, media::AudioFrame()));

    // expect silent mix
    REQUIRE(mixed_frames.Get(mb));
    {
        media::AudioFrame const frm_mixed(mb.get());
        for (int i=0;i<TOTALSAMPLES;++i)
            REQUIRE(frm_mixed.input_buffer[i] == 0);
    }

    // start new stream for #0
    user_frames[0].sample_no += FRAMESIZE;
    REQUIRE(muxer.QueueUserAudio(user_frames[0].streamid, teamtalk::STREAMTYPE_VOICE, user_frames[0]));

    // wait for #0 audio to appear so it blocks further muxing
    while (mixed_frames.Get(mb))
    {
        media::AudioFrame const frm_mixed(mb.get());
        if (frm_mixed.input_buffer[0] == userids[0])
            break;
    }

    // overflow the buffer
    int const n_flood = 10 * muxinterval_msec / inputfmt.GetDurationMSec();
    for (int sr=0;sr<n_flood;++sr)
    {
        for (size_t i=0;i<userids.size();++i)
        {
            user_frames[i].sample_no += FRAMESIZE;
            REQUIRE(muxer.QueueUserAudio(user_frames[i].streamid, teamtalk::STREAMTYPE_VOICE, user_frames[i]));
        }
    }

    // ensure we end up with all streams being mixed
    int muxsum = 0;
    for (auto u : userids)
        muxsum += u;

    while (mixed_frames.Get(mb))
    {
        media::AudioFrame const frm_mixed(mb.get());
        if (frm_mixed.input_buffer[0] == muxsum)
            break;
    }

    // wait for audio muxer to report delayer, i.e. drain muxer
    bool gotmux = false;
    while (mixed_frames.Get(mb, std::chrono::milliseconds(50)))
    {
        media::AudioFrame const frm_mixed(mb.get());
        REQUIRE(frm_mixed.input_buffer[0] == muxsum);
        gotmux = true;
    }
    REQUIRE(gotmux);

    // ensure stream can be restarted
    for (int m=0;m<muxinterval_msec / inputfmt.GetDurationMSec();++m)
    {
        for (size_t i=0;i<userids.size();++i)
        {
            user_frames[i].sample_no += FRAMESIZE;
            REQUIRE(muxer.QueueUserAudio(user_frames[i].streamid, teamtalk::STREAMTYPE_VOICE, user_frames[i]));
        }
    }

    while (mixed_frames.Get(mb))
    {
        media::AudioFrame const frm_mixed(mb.get());
        if (frm_mixed.input_buffer[0] == muxsum)
            break;
    }

    // terminate streams so we end up with silence
    for (size_t i=0;i<userids.size();++i)
    {
        REQUIRE(muxer.QueueUserAudio(user_frames[i].streamid, teamtalk::STREAMTYPE_VOICE, media::AudioFrame()));
    }

    while (mixed_frames.Get(mb))
    {
        media::AudioFrame const frm_mixed(mb.get());
        if (frm_mixed.input_buffer[0] == 0)
            break;
    }
}

TEST_CASE("AudioMuxerIgnoreGainWhenDisabled")
{
    media::AudioInputFormat const inputfmt(media::AudioFormat(12000, 1), static_cast<int>(12000 * .01));
    const int FRAMEBYTES = inputfmt.GetBytes();

    MsgQueue mixed_frames;
    AudioMuxer muxer(teamtalk::STREAMTYPE_VOICE, false);
    muxer.SetMuxInterval(inputfmt.GetDurationMSec() * 2);
    auto mixedfunc = [&](teamtalk::StreamTypes /*sts*/, const media::AudioFrame& frm)
    {
        auto mb = AudioFrameToMsgBlock(frm);
        REQUIRE(mixed_frames.Put(std::move(mb)));
    };
    REQUIRE(muxer.RegisterMuxCallback(inputfmt, mixedfunc));

    std::vector<short> buf(inputfmt.GetTotalSamples(), 1234);
    media::AudioFrame frm(inputfmt.fmt, buf.data(), inputfmt.samples, 1000);
    frm.streamid = 10;
    frm.gain = {0, 1}; // simulates muted master playback volume

    REQUIRE(muxer.QueueUserAudio(frm.streamid, teamtalk::STREAMTYPE_VOICE, frm));
    std::unique_ptr<MsgBlock> mb;
    REQUIRE(mixed_frames.Get(mb));
    media::AudioFrame const frm_mixed(mb.get());
    REQUIRE(std::memcmp(frm_mixed.input_buffer, buf.data(), FRAMEBYTES) == 0);
    REQUIRE(muxer.QueueUserAudio(frm.streamid, teamtalk::STREAMTYPE_VOICE, media::AudioFrame()));
}

TEST_CASE("MergeAudioBlocks")
{
    media::AudioFormat const fmt(48000, 2);
    std::vector<short> rawaudio;
    short v = 1000;
    rawaudio.reserve(77000*fmt.channels);
    for (size_t i = 0; std::cmp_less(i, 77000 * fmt.channels); ++i)
        rawaudio.push_back(v++);

    std::vector<std::unique_ptr<MsgBlock>> mbs;
    media::AudioFrame frm(fmt, rawaudio.data(), 11000, 7000);
    mbs.push_back(AudioFrameToMsgBlock(frm));
    frm = media::AudioFrame(fmt, &rawaudio[11000 * fmt.channels], 22000, 7000 + 11000);
    mbs.push_back(AudioFrameToMsgBlock(frm));
    frm = media::AudioFrame(fmt, &rawaudio[(11000 + 22000) * fmt.channels], 44000, 7000 + 11000 + 22000);
    mbs.push_back(AudioFrameToMsgBlock(frm));
    auto mb = AudioFramesMerge(mbs);
    REQUIRE(mb->Length() == mbs[0]->Length() + mbs[1]->Length() + mbs[2]->Length() - sizeof(media::AudioFrame) * 2);
    frm = media::AudioFrame(mb.get());
    for (size_t i=0;i<rawaudio.size();++i)
        REQUIRE(frm.input_buffer[i] == rawaudio[i]);
    REQUIRE(frm.sample_no == 7000);
    REQUIRE(fmt == frm.inputfmt);

    for (auto& m : mbs)
    mbs.clear();

    mbs.push_back(std::move(mb));
    mb = AudioFramesMerge(mbs);
    frm = media::AudioFrame(mb.get());
    for (size_t i=0;i<rawaudio.size();++i)
        REQUIRE(frm.input_buffer[i] == rawaudio[i]);
    REQUIRE(frm.sample_no == 7000);
    REQUIRE(fmt == frm.inputfmt);
}

TEST_CASE("BuildAudioFrame")
{
    // Build from one big audio frame with remainder
    media::AudioFormat const fmt(48000, 2);
    std::vector<short> rawaudio;
    short v = 1000;
    rawaudio.reserve(77000*fmt.channels);
    for (size_t i = 0; std::cmp_less(i, 77000 * fmt.channels); ++i)
        rawaudio.push_back(v++);

    std::vector<std::unique_ptr<MsgBlock>> mbs;
    media::AudioFrame const frm(fmt, rawaudio.data(), 77000, 7000);
    mbs.push_back(AudioFrameToMsgBlock(frm));

    uint32_t sampleindex = 7000;
    v = 1000;
    while (auto mb = AudioFrameFromList(120, mbs))
    {
        REQUIRE(mbs.size());
        media::AudioFrame const newfrm(mb.get());
        REQUIRE(newfrm.sample_no == sampleindex);
        sampleindex += 120;
        for (int j=0;j<newfrm.input_samples*fmt.channels;++j)
            REQUIRE(newfrm.input_buffer[j] == v++);
    }
    REQUIRE(mbs.size());
    media::AudioFrame remain(mbs[0].get());
    for (int j=0;j<remain.input_samples*fmt.channels;++j)
        REQUIRE(remain.input_buffer[j] == v++);
    REQUIRE(remain.input_samples == 77000 % 120);
    mbs.clear();

    // Build from one big audio frame without remainder
    mbs.push_back(AudioFrameToMsgBlock(frm));
    sampleindex = 7000;
    v = 1000;
    std::vector<std::unique_ptr<MsgBlock>> mbs_next;
    while (auto mb = AudioFrameFromList(100, mbs))
    {
        media::AudioFrame const newfrm(mb.get());
        REQUIRE(newfrm.sample_no == sampleindex);
        sampleindex += 100;
        for (int j=0;j<newfrm.input_samples*fmt.channels;++j)
            REQUIRE(newfrm.input_buffer[j] == v++);

        // store for next test-case
        mbs_next.push_back(AudioFrameToMsgBlock(newfrm));
    }
    REQUIRE(mbs.empty());

    // Build from many small audio frames
    mbs = std::move(mbs_next);
    sampleindex = 7000;
    v = 1000;
    while (auto mb = AudioFrameFromList(1554, mbs))
    {
        REQUIRE(mbs.size());
        media::AudioFrame const newfrm(mb.get());
        REQUIRE(newfrm.sample_no == sampleindex);
        sampleindex += 1554;
        for (int j=0;j<newfrm.input_samples*fmt.channels;++j)
            REQUIRE(newfrm.input_buffer[j] == v++);
    }

    remain = media::AudioFrame(mbs[0].get());

    for (int j=0;j<remain.input_samples*fmt.channels;++j)
        REQUIRE(remain.input_buffer[j] == v++);
    int remainsamples = 0;
    for (auto& m : mbs)
    {
        remainsamples += media::AudioFrame(m.get()).input_samples;
    }
    REQUIRE(remainsamples == 77000 % 1554);
}

TEST_CASE("GenerateToneStereoWaveFile")
{
    media::AudioFormat const fmt(32000, 2);
    std::vector<short> buf(static_cast<size_t>(fmt.samplerate) * fmt.channels);
    media::AudioFrame frm(fmt, buf.data(), 32000);
    WavePCMFile wavfile;
    REQUIRE(wavfile.NewFile(TTEXT("stereo.wav"), fmt));
    for (int i=0;i<5;++i)
    {
        frm.sample_no = GenerateTone(frm, frm.sample_no, 500, 8000, false, true);
        REQUIRE(wavfile.AppendSamples(frm.input_buffer, frm.input_samples));
        frm.sample_no = GenerateTone(frm, frm.sample_no, 500, 8000, true, false);
        REQUIRE(wavfile.AppendSamples(frm.input_buffer, frm.input_samples));
    }
    wavfile.Close();
    REQUIRE(wavfile.OpenFile(TTEXT("stereo.wav"), true));
    for (int i=0;i<5;++i)
    {
        REQUIRE(wavfile.ReadSamples(frm.input_buffer, frm.input_samples) == frm.input_samples);
        for (int j=0;j<frm.input_samples;j+=2)
        {
            if (i % 2 == 0)
                REQUIRE(frm.input_buffer[j+1] == 0);
            else
                REQUIRE(frm.input_buffer[j] == 0);
        }
    }
}

TEST_CASE( "AudioMuxerRawDifferentStreamTypeDifferentAudioFormat" )
{
    media::AudioInputFormat const inputfmt(media::AudioFormat(12000, 1), static_cast<int>(12000 * .01));
    const int TOTALSAMPLES = inputfmt.GetTotalSamples();
    const int FRAMESIZE = inputfmt.samples;
    const auto FMT = inputfmt.fmt;
    const int FRAMEBYTES = inputfmt.GetBytes();

    MsgQueue mixed_frames;
    MsgQueue mixed_ticker;
    AudioMuxer muxer(teamtalk::STREAMTYPE_VOICE | teamtalk::STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO | teamtalk::STREAMTYPE_MEDIAFILE_AUDIO);
    int const muxinterval_msec = inputfmt.GetDurationMSec() * 5;
    muxer.SetMuxInterval(muxinterval_msec);
    auto mixedfunc = [&] (teamtalk::StreamTypes  /*sts*/, const media::AudioFrame& frm)
    {
        REQUIRE(mixed_frames.Put(AudioFrameToMsgBlock(frm)));
    };

    auto tickfunc = [&] (teamtalk::StreamTypes  /*sts*/, uint32_t sample_no)
    {
        media::AudioFrame tickfrm;
        tickfrm.sample_no = sample_no;
        REQUIRE(mixed_ticker.Put(AudioFrameToMsgBlock(tickfrm)));
    };
    muxer.RegisterMuxTick(tickfunc);
    REQUIRE(muxer.RegisterMuxCallback(inputfmt, mixedfunc));

    std::vector<int> userids;
    userids.push_back(1);
    userids.push_back(10);
    userids.push_back(100);
    userids.push_back(1000);
    std::vector<media::AudioFormat> user_fmts;
    user_fmts.push_back(FMT);
    user_fmts.emplace_back(48000, 2);
    user_fmts.emplace_back(32000, 2);
    user_fmts.push_back(FMT);
    std::vector< std::vector<short> > user_bufs;
    std::vector<media::AudioFrame> user_frames;
    user_bufs.emplace_back(inputfmt.GetTotalSamples(), userids[0]);
    user_bufs.emplace_back(static_cast<int64_t>((user_fmts[1].channels * user_fmts[1].samplerate) * .01), userids[1]);
    user_bufs.emplace_back(static_cast<int64_t>((user_fmts[2].channels * user_fmts[2].samplerate) * .015), userids[2]);
    user_bufs.emplace_back(static_cast<int64_t>((user_fmts[3].channels * user_fmts[3].samplerate) * .005), userids[3]);
    std::vector<teamtalk::StreamType> user_sts;
    user_sts.push_back(teamtalk::STREAMTYPE_VOICE);
    user_sts.push_back(teamtalk::STREAMTYPE_MEDIAFILE_AUDIO);
    user_sts.push_back(teamtalk::STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO);
    user_sts.push_back(teamtalk::STREAMTYPE_VOICE);

    for (size_t i=0;i<userids.size();++i)
    {
        media::AudioFrame frm(user_fmts[i], user_bufs[i].data(), static_cast<int>(user_bufs[i].size() / user_fmts[i].channels), static_cast<uint32_t>(user_bufs[i].size() * 1000));
        frm.streamid = userids[i];
        user_frames.push_back(frm);
    }

    REQUIRE(user_frames[0].input_samples != user_frames[3].input_samples);

    // submit audio but not enough to generate a frame
    REQUIRE(muxer.QueueUserAudio(userids[0], user_sts[0], user_frames[0]));
    REQUIRE(muxer.QueueUserAudio(userids[1], user_sts[1], user_frames[1]));
    REQUIRE(muxer.QueueUserAudio(userids[2], user_sts[2], user_frames[2]));
    REQUIRE(muxer.QueueUserAudio(userids[3], user_sts[3], user_frames[3]));
    REQUIRE(!muxer.QueueUserAudio(userids[0], teamtalk::STREAMTYPE_DESKTOP, user_frames[0]));

    std::unique_ptr<MsgBlock> mb;
    {
        mixed_ticker.Get(mb);
    }

    REQUIRE(mixed_frames.Size() == 0);

    // submit to generate full mux frame
    user_frames[3].sample_no += user_frames[3].input_samples;
    REQUIRE(muxer.QueueUserAudio(userids[3], user_sts[3], user_frames[3]));

    {
        REQUIRE(mixed_frames.Get(mb));
    }

    // test overflow of resampler buffer
    int n_overflow = static_cast<int>(3 * ((muxinterval_msec / 1000.) / .015));
    while ((n_overflow--) != 0)
    {
        user_frames[2].sample_no += user_frames[2].input_samples;
        REQUIRE(muxer.QueueUserAudio(userids[2], user_sts[2], user_frames[2]));
    }

    // not enough audio to generate mux frame
    {
        mixed_ticker.Get(mb);
    }
    REQUIRE(mixed_frames.Size() == 0);
}

TEST_CASE( "AudioMuxerRawOverflow" )
{
    media::AudioInputFormat const inputfmt(media::AudioFormat(48000, 2), static_cast<int>(48000 * .01));
    const int TOTALSAMPLES = inputfmt.GetTotalSamples();
    const int FRAMESIZE = inputfmt.samples;
    const auto FMT = inputfmt.fmt;

    MsgQueue mixed_frames;
    MsgQueue mixed_ticker;
    auto QSIZE = 1024*1024*10;
    mixed_frames.SetCapacity(QSIZE);
    mixed_ticker.SetCapacity(QSIZE);
    AudioMuxer muxer(teamtalk::STREAMTYPE_VOICE);
    auto mixedfunc = [&] (teamtalk::StreamTypes  /*sts*/, const media::AudioFrame& frm)
    {
        REQUIRE(mixed_frames.Put(AudioFrameToMsgBlock(frm)));
    };
    auto tickfunc = [&] (teamtalk::StreamTypes  /*sts*/, uint32_t sample_no)
    {
        media::AudioFrame tickfrm;
        tickfrm.sample_no = sample_no;
        REQUIRE(mixed_ticker.Put(AudioFrameToMsgBlock(tickfrm)));
    };

    muxer.RegisterMuxTick(tickfunc);
    REQUIRE(muxer.RegisterMuxCallback(inputfmt, mixedfunc));

    std::vector<short> buffer(TOTALSAMPLES, static_cast<short>(1));
    media::AudioFrame frm(FMT, buffer.data(), FRAMESIZE);

    std::unique_ptr<MsgBlock> mb;
    {
        REQUIRE(mixed_frames.Get(mb));
    }

    // overflow AudioMuxer's queue
    short v = 2;
    while (std::cmp_less(frm.sample_no ,frm.inputfmt.samplerate * 2))
    {
        REQUIRE(muxer.QueueUserAudio(16, teamtalk::STREAMTYPE_VOICE, frm));
        frm.sample_no += FRAMESIZE;
        for (short & i : buffer)
            i = v;
        ++v;
    }

    REQUIRE(muxer.QueueUserAudio(16, teamtalk::STREAMTYPE_VOICE, media::AudioFrame()));

    // verify AudioMuxer survives by ensuring AudioMuxer starts generating silence again.
    auto c = mixed_ticker.Size();
    while (mixed_frames.Get(mb))
    {
        if (media::AudioFrame(mb.get()).input_buffer[0] == 0 && c != mixed_ticker.Size())
            break;
    }

    // AudioContainer has a 3 second buffer @ 48KHz, so lets overflow that
    auto offset = frm.sample_no;
    while (frm.sample_no - offset < 48000 * 10)
    {
        REQUIRE(muxer.QueueUserAudio(16, teamtalk::STREAMTYPE_VOICE, frm));
        frm.sample_no += FRAMESIZE;
        for (short & i : buffer)
            i = v;
        ++v;
    }

    REQUIRE(muxer.QueueUserAudio(16, teamtalk::STREAMTYPE_VOICE, media::AudioFrame()));

    // verify AudioMuxer survives by ensuring AudioMuxer starts generating silence again.
    c = mixed_ticker.Size();
    while (mixed_frames.Get(mb))
    {
        if (media::AudioFrame(mb.get()).input_buffer[0] == 0 && c != mixed_ticker.Size())
            break;
    }
}

TEST_CASE( "AudioMuxerRawSampleIndex" )
{
    media::AudioInputFormat const inputfmt(media::AudioFormat(48000, 2), static_cast<int>(48000 * .01));
    const int TOTALSAMPLES = inputfmt.GetTotalSamples();
    const int FRAMESIZE = inputfmt.samples;
    const auto FMT = inputfmt.fmt;

    ACE_Time_Value zero;
    MsgQueue mixed_frames;
    MsgQueue mixed_ticker;
    auto QSIZE = 1024*1024*10;
    mixed_frames.SetCapacity(QSIZE);
    mixed_ticker.SetCapacity(QSIZE);
    AudioMuxer muxer(teamtalk::STREAMTYPE_VOICE);
    auto mixedfunc = [&] (teamtalk::StreamTypes  /*sts*/, const media::AudioFrame& frm)
    {
        auto mb = AudioFrameToMsgBlock(frm);
        REQUIRE(mixed_frames.Put(std::move(mb)));
    };
    auto tickfunc = [&] (teamtalk::StreamTypes  /*sts*/, uint32_t sample_no)
    {
        media::AudioFrame tickfrm;
        tickfrm.sample_no = sample_no;
        REQUIRE(mixed_ticker.Put(AudioFrameToMsgBlock(tickfrm)));
    };

    muxer.RegisterMuxTick(tickfunc);
    REQUIRE(muxer.RegisterMuxCallback(inputfmt, mixedfunc));

    std::vector<short> buffer(TOTALSAMPLES, static_cast<short>(1));
    media::AudioFrame frm(FMT, buffer.data(), FRAMESIZE);

    REQUIRE(muxer.QueueUserAudio(16, teamtalk::STREAMTYPE_VOICE, frm));

    std::unique_ptr<MsgBlock> mb;
    while (mixed_frames.Get(mb))
    {
        if (media::AudioFrame(mb.get()).input_buffer[0] == 1)
            break;
    }

    buffer.assign(buffer.size(), static_cast<short>(2));
    frm.sample_no += FRAMESIZE * 2; // sample index mismatch

    REQUIRE(muxer.QueueUserAudio(16, teamtalk::STREAMTYPE_VOICE, frm));
    while (mixed_frames.Get(mb))
    {
        // audio frame (2) is lost
        if (media::AudioFrame(mb.get()).input_buffer[0] == 0)
            break;
    }

    buffer.assign(buffer.size(), static_cast<short>(3));
    frm.sample_no += FRAMESIZE * 3;

    REQUIRE(muxer.QueueUserAudio(16, teamtalk::STREAMTYPE_VOICE, frm));
    while (mixed_frames.Get(mb))
    {
        if (media::AudioFrame(mb.get()).input_buffer[0] == 3)
            break;
    }
}

#if defined(ENABLE_ENCRYPTION)
TEST_CASE("TestHTTPS")
{
    if (GITHUBSKIP)
    {
        std::cout << "Skipping \"TestHTTPS\"... No Internet" << std::endl;
        return;
    }

    std::string response1;
    std::string response2;
    std::string response3;
    REQUIRE(1 == HttpGetRequest("http://www.bearware.dk/teamtalk/weblogin.php?ping=1", response1));
    REQUIRE(1 == HttpGetRequest("https://www.bearware.dk/teamtalk/weblogin.php?ping=1", response2));
    REQUIRE(response1 == response2);
    REQUIRE(1 == HttpGetRequest("https://www.google.com", response3));
}

TEST_CASE("TestWebLogin")
{
    if (GITHUBSKIP)
    {
        std::cout << "Skipping \"TestHTTPS\"... No Internet" << std::endl;
        return;
    }

    tstring token;
    tstring loginid;
    REQUIRE(LoginBearWareAccount(TTEXT("foo"), TTEXT("bar"), token, loginid) == WEBLOGIN_FAILED);
}

TEST_CASE("TestHTTPPost")
{
    if (GITHUBSKIP)
    {
        std::cout << "Skipping \"TestHTTPPost\"... No Internet" << std::endl;
        return;
    }
    std::map<std::string, std::string> headers;
    headers["Content-Type"] = "application/x-www-form-urlencoded";
    std::string const content = "client=TeamTalk5&version=5.0.0.0";
    std::string result;
    REQUIRE(HttpPostRequest("http://www.bearware.dk/teamtalk/tt5update.php", content.c_str(), int(content.length()), headers, result) == 1);
}

TEST_CASE("TestHTTPPostData")
{
    if (GITHUBSKIP)
    {
        std::cout << "Skipping \"TestHTTPPost\"... No Internet" << std::endl;
        return;
    }
    std::map<std::string, std::string> formdata;
    formdata["client"] = "TeamTalk5";
    formdata["version"] = "5.0.0.0";
    std::string result;
    REQUIRE(HttpPostRequest("http://www.bearware.dk/teamtalk/tt5update.php", formdata, result) == 1);
    teamtalk::XMLDocument xmldoc("teamtalk", "1.0");
    REQUIRE(xmldoc.Parse(result));
    std::string const version = xmldoc.GetValue(false, "teamtalk/name", "");
    REQUIRE(!version.empty());
}
#endif

#if defined(ENABLE_FFMPEG)
TEST_CASE("testThumbnail")
{
    // ffmpeg -i in.mp3 -i teamtalk.png -map 0:0 -map 1:0 -c copy -id3v2_version 3 -metadata:s:v title="Album cover" -metadata:s:v comment="Cover (front)" out.mp3

    std::array<TTCHAR, TT_STRLEN> filename{};
    tstrsncpy(filename.data(), TTEXT("testdata/mp3/thumbnail.mp3"), filename.size());

    MediaFileProp mfp;
    REQUIRE(GetMediaFileProp(filename.data(), mfp));
    REQUIRE(mfp.video.IsValid() == false);

    MediaStreamOutput const prop(media::AudioFormat(16000, 2), 1600, media::FOURCC_NONE);
    FFmpegStreamer ffmpeg(filename.data(), prop);

    REQUIRE(ffmpeg.Open());

    std::promise<bool> done;
    auto sig_done = done.get_future();

    auto status = [&] (const MediaFileProp&  /*mfp*/, MediaStreamStatus status) {
                      if (status == MEDIASTREAM_FINISHED)
                          done.set_value(true);
                  };

    auto audio = [] (media::AudioFrame& /*audio_frame*/, msgblock_t /*mb_audio*/) {
                 };

    auto video = [] (media::VideoFrame& /*video_frame*/, msgblock_t /*mb_video*/) {
                };

    ffmpeg.RegisterStatusCallback(status, true);
    ffmpeg.RegisterAudioCallback(audio, true);
    ffmpeg.RegisterVideoCallback(video, true);

    REQUIRE(ffmpeg.StartStream());

    REQUIRE(sig_done.get());
}
#endif

#if defined(ENABLE_ENCRYPTION)

TEST_CASE("testSSLNonBlockConnector")
{
    ACE_Timer_Heap timer_queue;
    ACE_Reactor r(new ACE_Select_Reactor(nullptr, &timer_queue), true);
    auto grp = ACE_Thread_Manager::instance()->spawn(EventLoop, &r);
    SyncReactor(r);

    class MyClass : public StreamListener<CryptStreamHandler::StreamHandler_t>
    {
        ACE_Reactor* m_rr;
    public:
        explicit MyClass(ACE_Reactor* r) : m_rr(r) {}
        void OnOpened(CryptStreamHandler::StreamHandler_t& /*streamer*/) override { }
        void OnClosed(CryptStreamHandler::StreamHandler_t& /*streamer*/) override { }
        bool OnReceive(CryptStreamHandler::StreamHandler_t& /*streamer*/, const char* buff, int /*len*/) override
        {
            REQUIRE(std::string(buff).substr(0, 8) == "teamtalk");
            m_rr->end_reactor_event_loop();
            return true;
        }
        bool OnSend(CryptStreamHandler::StreamHandler_t& /*streamer*/) override { return true; }
    } lsn(&r);

    teamtalk::crypt_connector_t connector(&r, ACE_NONBLOCK);
    ACE_SSL_Context* context = CryptStreamHandler::AddSSLContext(&r);
    REQUIRE(context);
    CryptStreamHandler::StreamHandler_t* csh = new CryptStreamHandler(&r);
    csh->SetListener(&lsn);
    ACE_Synch_Options const options(ACE_Synch_Options::USE_REACTOR, ACE_Time_Value(0,0));
    auto addrs = DetermineHostAddress(TTEXT("127.0.0.1"), 10443);
    REQUIRE(addrs.size());
    int const ret = connector.connect(csh, addrs[0], options);
    REQUIRE((ret == -1 && ACE_OS::last_error() == EWOULDBLOCK || ret == 0));

    ACE_Thread_Manager::instance ()->wait_grp(grp);
    csh->close();
    CryptStreamHandler::RemoveSSLContext(&r);
}

TEST_CASE("testSSLBlockingConnector")
{
    ACE_Timer_Heap timer_queue;
    ACE_Reactor r(new ACE_Select_Reactor(nullptr, &timer_queue), true);
    auto grp = ACE_Thread_Manager::instance()->spawn(EventLoop, &r);
    SyncReactor(r);

    class MyClass: public StreamListener<CryptStreamHandler::StreamHandler_t>
    {
        ACE_Reactor* m_rr;
    public:
        explicit MyClass(ACE_Reactor* r) : m_rr(r) {}
        void OnOpened(CryptStreamHandler::StreamHandler_t& /*streamer*/) override { }
        void OnClosed(CryptStreamHandler::StreamHandler_t&  /*streamer*/) override { }
        bool OnReceive(CryptStreamHandler::StreamHandler_t&  /*streamer*/, const char* buff, int /*len*/) override
        {
            REQUIRE(std::string(buff).substr(0, 8) == "teamtalk");
            m_rr->end_reactor_event_loop();
            return true;
        }
        bool OnSend(CryptStreamHandler::StreamHandler_t&  /*streamer*/) override { return true; }
    } lsn(&r);

    teamtalk::crypt_connector_t connector(&r);
    ACE_SSL_Context* context = CryptStreamHandler::AddSSLContext(&r);
    REQUIRE(context);
    CryptStreamHandler::StreamHandler_t* csh = new CryptStreamHandler(&r);
    csh->SetListener(&lsn);
    auto addrs = DetermineHostAddress(TTEXT("127.0.0.1"), 10443);
    REQUIRE(addrs.size());
    REQUIRE(connector.connect(csh, addrs[0]) == 0);

    ACE_Thread_Manager::instance ()->wait_grp(grp);
    csh->close();
    CryptStreamHandler::RemoveSSLContext(&r);
}

TEST_CASE("testConnector")
{
    ACE_Timer_Heap timer_queue;
    ACE_Reactor r(new ACE_Select_Reactor(nullptr, &timer_queue), true);
    auto grp = ACE_Thread_Manager::instance()->spawn(EventLoop, &r);
    SyncReactor(r);

    class MyClass : public StreamListener<DefaultStreamHandler::StreamHandler_t>
    {
        ACE_Reactor* m_rr;
    public:
        explicit MyClass(ACE_Reactor* r) : m_rr(r) {}
        void OnOpened(DefaultStreamHandler::StreamHandler_t&  /*streamer*/) override {m_rr->end_reactor_event_loop();}
        void OnClosed(DefaultStreamHandler::StreamHandler_t&  /*streamer*/) override {}
        bool OnReceive(DefaultStreamHandler::StreamHandler_t&  /*streamer*/, const char* /*buff*/, int /*len*/) override { return true; }
        bool OnSend(DefaultStreamHandler::StreamHandler_t&  /*streamer*/) override { return true; }
    } lsn(&r);

    //teamtalk::connector_t connector(&r);
    ACE_Connector< DefaultStreamHandler, ACE_SOCK_CONNECTOR > connector(&r);
    auto* csh = new DefaultStreamHandler(&r);
    csh->SetListener(&lsn);
    ACE_Synch_Options const options(ACE_Synch_Options::USE_REACTOR, ACE_Time_Value(0,0));
    auto addrs = DetermineHostAddress(TTEXT("127.0.0.1"), 10443);
    REQUIRE(addrs.size());
    int const ret = connector.connect(csh, addrs[0], options);
    REQUIRE(((ret == -1 && ACE_OS::last_error() == EWOULDBLOCK) || ret == 0));

    ACE_Thread_Manager::instance ()->wait_grp(grp);
    csh->close();
}

#endif


#if defined(ENABLE_PORTAUDIO) && defined(WIN32)

int paSamples = 0;
uint32_t paTimeStamp = 0;

int Foo_StreamCallback(const void*  /*inputBuffer*/, void*  /*outputBuffer*/,
    unsigned long framesPerBuffer,
    const PaStreamCallbackTimeInfo*  /*timeInfo*/,
    PaStreamCallbackFlags  /*statusFlags*/,
    void*  /*pUserData*/)
{
    paSamples += framesPerBuffer;
    if (paTimeStamp == 0u)
        paTimeStamp = GETTIMESTAMP();

    return paContinue;
}

TEST_CASE("PortAudioRaw_SamplesPerSec")
{
    if (GITHUBSKIP)
    {
        std::cout << "Skipping \"PortAudioRaw_SamplesPerSec\"... No WASAPI" << std::endl;
        return;
    }

    PaError err = Pa_Initialize();

    PaDeviceIndex inputdeviceid = -1, outputdeviceid = -1;
    PaHostApiIndex hostApi = Pa_HostApiTypeIdToHostApiIndex(paWASAPI);
    if (hostApi != paHostApiNotFound)
    {
        const PaHostApiInfo* hostapi = Pa_GetHostApiInfo(hostApi);
        if (hostapi != nullptr)
        {
            inputdeviceid = hostapi->defaultInputDevice;
            outputdeviceid = hostapi->defaultOutputDevice;
        }
    }
    REQUIRE(outputdeviceid >= 0);

    const PaDeviceInfo* ininfo = Pa_GetDeviceInfo(outputdeviceid);
    REQUIRE(ininfo);
    PaStreamParameters outputParameters = {};
    outputParameters.device = outputdeviceid;
    outputParameters.channelCount = 1;
    outputParameters.hostApiSpecificStreamInfo = nullptr;
    outputParameters.sampleFormat = paInt16;
    outputParameters.suggestedLatency = ininfo->defaultLowOutputLatency;

    PaStream* outstream = nullptr;
    err = Pa_OpenStream(&outstream, nullptr, &outputParameters,
                        ininfo->defaultSampleRate, static_cast<uint32_t>(ininfo->defaultSampleRate * .04),
                        paClipOff, Foo_StreamCallback, static_cast<void*> (nullptr));

    REQUIRE(Pa_StartStream(outstream) == paNoError);
    while (paSamples < ininfo->defaultSampleRate * 2)
    {
        Pa_Sleep(1000);

        auto samplesDurationMSec = PCM16_SAMPLES_DURATION(paSamples, static_cast<int>(ininfo->defaultSampleRate));
        auto durationMSec = GETTIMESTAMP() - paTimeStamp;
        auto skew = static_cast<int>(samplesDurationMSec - durationMSec);
        // std::cout << "Samples duration: " << samplesDurationMSec << " / " << durationMSec << "  " << skew << std::endl;

        REQUIRE(skew < 0.08 * 1000);
    }

    Pa_Terminate();
}

TEST_CASE("PortAudio_SamplesPerSec")
{
    if (GITHUBSKIP)
    {
        std::cout << "Skipping \"PortAudio_SamplesPerSec\"... No WASAPI" << std::endl;
        return;
    }

    auto snd = soundsystem::GetInstance();
    auto grp = snd->OpenSoundGroup();

    int inputdeviceid = 0, outputdeviceid = 0;
    REQUIRE(snd->GetDefaultDevices(soundsystem::SOUND_API_WASAPI, inputdeviceid, outputdeviceid));
    soundsystem::devices_t devs;
    REQUIRE(snd->GetSoundDevices(devs));

    auto ioutdev = std::find_if(devs.begin(), devs.end(), [outputdeviceid](soundsystem::DeviceInfo& d)
        {
            return d.id == outputdeviceid;
        });

    REQUIRE(ioutdev != devs.end());

    soundsystem::DeviceInfo& outdev = *ioutdev;

    uint32_t samples = 0, starttime = 0;
    constexpr int SAMPLERATE = 48000, CHANNELS = 1;

    class MyStream : public soundsystem::StreamPlayer
    {
        uint32_t& samples, &starttime;
    public:
        MyStream(uint32_t& s, uint32_t& st) : samples(s), starttime(st) {}
        bool StreamPlayerCb(const soundsystem::OutputStreamer&  /*streamer*/, short*  /*buffer*/, int framesPerBuffer) override
        {
            if (starttime == 0u)
                starttime = GETTIMESTAMP();
            samples += framesPerBuffer;
            return true;
        }
    } player(samples, starttime);

    REQUIRE(snd->OpenOutputStream(&player, outputdeviceid, grp, SAMPLERATE, CHANNELS, uint32_t(SAMPLERATE * 0.04)));
    REQUIRE(snd->StartStream(&player));

    while (std::cmp_less(samples, outdev.default_samplerate * 2))
    {
        Pa_Sleep(1000);

        auto samplesDurationMSec = PCM16_SAMPLES_DURATION(samples, outdev.default_samplerate);
        auto durationMSec = GETTIMESTAMP() - starttime;
        auto skew = static_cast<int>(samplesDurationMSec - durationMSec);

        // std::cout << "Samples duration: " << samplesDurationMSec << " / " << durationMSec << "  " << skew << std::endl;

        REQUIRE(skew < 0.08 * 1000);
    }
    REQUIRE(snd->CloseOutputStream(&player));
    snd->RemoveSoundGroup(grp);
}

#endif

TEST_CASE("VideoCapture")
{
    using namespace vidcap;
    videocapture_t capture = VideoCapture::Create();

    auto devs = capture->GetDevices();

    vidcap::VidCapDevice dev;

    for (size_t i=0;i<devs.size() && dev.vidcapformats.empty();++i)
    {
        if (!devs[i].vidcapformats.empty())
            dev = devs[i];
    }

    if (dev.deviceid.empty())
        return;

    auto capformat = dev.vidcapformats.at(0);

    std::condition_variable cv;

    int frames = 10;
    auto callback = [&] (media::VideoFrame& /*video_frame*/, msgblock_t /*mb_video*/)
    {
        frames--;
        cv.notify_all();
    };

    REQUIRE(capture->InitVideoCapture(dev.deviceid, capformat));

    REQUIRE(capture->RegisterVideoFormat(callback, capformat.fourcc));

    REQUIRE(capture->StartVideoCapture());

    do {
        std::mutex mtx;
        std::unique_lock<std::mutex> lck(mtx);
        REQUIRE(cv.wait_for(lck, std::chrono::milliseconds(DEFWAIT)) == std::cv_status::no_timeout);
    } while (frames >= 0);
}

TEST_CASE("ReactorLockedTimerStart_BUG")
{
    if (!TEAMTALK_KNOWN_BUGS)
        return;

    using namespace teamtalk;
    using namespace soundsystem;

    class MyClientNode : public ClientNodeBase
                       , public VoiceLogListener
    {
        VoiceLogger m_vlog;
    public:
        MyClientNode() : m_vlog(this) {}
        void OnMediaFileStatus(int  /*userid*/, teamtalk::MediaFileStatus  /*status*/,
            const teamtalk::VoiceLogFile&  /*vlog*/) override {}

        bool SoundDuplexMode() override { return false; }

        int GetUserID() const override { return 0; }
        // Get ID of current channel (0 = not set)
        int GetChannelID() override { return 0; }

        bool QueuePacket(packet_ptr_t /*packet*/) override { return false; }
        VoiceLogger& GetVoiceLogger() override { return m_vlog; }

        void AudioUserCallback(int /*userid*/, teamtalk::StreamType /*st*/,
                               const media::AudioFrame & /*audio_frame*/) override {}

        int TimerEvent(uint32_t  /*timer_event_id*/, long  /*userdata*/) override
        {
            return 0;
        }
        void StreamDuplexCb(const DuplexStreamer& /*streamer*/, const short* /*input_buffer*/, short* /*output_buffer*/, int /*samples*/) override {}
        SoundDeviceFeatures GetDuplexFeatures() override { return soundsystem::SOUNDDEVICEFEATURE_NONE; }
    } myclient;

    std::condition_variable cv_locked, cv_hold;;
    std::mutex mtx;
    bool locked = false;
    auto reactorlock = [&]
    {
        guard_t g(myclient.ReactorLock());
        {
            std::unique_lock<std::mutex> lck(mtx);
            cv_locked.notify_all();
            locked = true;
        }

        std::unique_lock<std::mutex> lck(mtx);
        REQUIRE(cv_hold.wait_for(lck, std::chrono::milliseconds(DEFWAIT)) == std::cv_status::no_timeout);
    };

    std::thread tr(reactorlock);
    tr.detach();

    {
        std::unique_lock<std::mutex> lck(mtx);
        REQUIRE(cv_locked.wait_for(lck, std::chrono::milliseconds(DEFWAIT), [&locked]() { return locked; }));
    }

    auto *reactor = myclient.GetEventLoop();
    // Cannot schedule_timer because ClientNode::reactor_lock() is locked by 'tr'-thread
    myclient.StartUserTimer(1 | USER_TIMER_MASK, 123, 0, ACE_Time_Value::zero, ACE_Time_Value::zero);

    std::unique_lock<std::mutex> lck(mtx);
    cv_hold.notify_all();

    // Basically starting a timer should only be allowed by 
    // ACE_Reactor-thread or another thread currently holding ACE_Reactor's lock.
    //
    // This issue is currently present in:
    // - ClientNode::MediaPlaybackStatus()
    // - ClientNode::MediaStreamStatusCallback()
}

#if defined(ENABLE_OPUSTOOLS) && defined(ENABLE_OPUS)

TEST_CASE("OPUSFileEncDec")
{
    for (auto SAMPLERATE : {8000, 12000, 24000, 48000})
    {
#if defined(OPUS_FRAMESIZE_120_MS)
        for (auto FRAMESIZE_SEC : {.0025, .005, .01, .02, .04, .06, .08, .1, .12})
#else
        for (auto FRAMESIZE_SEC : {.0025, .005, .01, .02, .04, .06})
#endif
        {
            MediaFileInfo mfi = {};
            mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
            mfi.audioFmt.nChannels = 2;
            mfi.audioFmt.nSampleRate = SAMPLERATE;
            mfi.uDurationMSec = 10 * 1000;
            const size_t FRAMESIZE = mfi.audioFmt.nSampleRate * FRAMESIZE_SEC;
            tsnprintf(mfi.szFileName, TT_STRLEN, TTEXT("originalfile_%d_%dmsec.wav"),
                             mfi.audioFmt.nSampleRate, static_cast<int>(PCM16_SAMPLES_DURATION(FRAMESIZE, mfi.audioFmt.nSampleRate)));

            REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 500));

            WavePCMFile wavfile;
            REQUIRE(wavfile.OpenFile(mfi.szFileName, true));

            OpusEncFile opusenc;
            std::array<tchar, TT_STRLEN> opusencfilename{};
            tsnprintf(opusencfilename.data(), opusencfilename.size(), TTEXT("opusencfile_%d_%zumsec.ogg"),
                             mfi.audioFmt.nSampleRate, PCM16_SAMPLES_DURATION(FRAMESIZE, mfi.audioFmt.nSampleRate));
            REQUIRE(opusenc.Open(opusencfilename.data(), mfi.audioFmt.nChannels, mfi.audioFmt.nSampleRate, FRAMESIZE, OPUS_APPLICATION_AUDIO));

            std::vector<short> buf(mfi.audioFmt.nChannels * FRAMESIZE);
            int samples = 0;
            while ((samples = wavfile.ReadSamples(buf.data(), FRAMESIZE)) > 0)
            {
                REQUIRE(opusenc.Encode(buf.data(), FRAMESIZE, std::cmp_not_equal(samples, FRAMESIZE)) >= 0);
            }
            opusenc.Close();
            wavfile.Close();

            OpusFile opusread;
            REQUIRE(opusread.OpenFile(opusencfilename.data()));

            OpusDecode opusdec;
            REQUIRE(opusdec.Open(opusread.GetSampleRate(), opusread.GetChannels()));

            std::array<tchar, TT_STRLEN> opusdecfilename{};
            tsnprintf(opusdecfilename.data(), opusdecfilename.size(), TTEXT("opusdecfile_%d_%dmsec.wav"),
                             mfi.audioFmt.nSampleRate, static_cast<int>(PCM16_SAMPLES_DURATION(FRAMESIZE, mfi.audioFmt.nSampleRate)));
            REQUIRE(wavfile.NewFile(opusdecfilename.data(), opusread.GetSampleRate(), opusread.GetChannels()));

            ogg_int64_t samplesduration = 0;
            while (true)
            {
                int bytes = 0;
                const auto *opusbuf = opusread.ReadEncoded(bytes, &samplesduration);
                if (opusbuf == nullptr)
                    break;

                REQUIRE(std::cmp_equal(opusdec.Decode(reinterpret_cast<const char*>(opusbuf), bytes, buf.data(), FRAMESIZE), FRAMESIZE));
                wavfile.AppendSamples(buf.data(), FRAMESIZE);
            }

            auto durationmsec = PCM16_SAMPLES_DURATION(samplesduration, mfi.audioFmt.nSampleRate);
            // std::cout << SAMPLERATE << "@" << FRAMESIZE_SEC << " diff: " << mfi.uDurationMSec - durationmsec << std::endl;
            REQUIRE(std::abs(static_cast<int>(durationmsec) - static_cast<int>(mfi.uDurationMSec)) <= FRAMESIZE_SEC * 1000);
        }
    }
}

TEST_CASE("OPUSFileSeek")
{
    constexpr auto SAMPLERATE = 12000;
    constexpr auto FRAMESIZE_SEC = .04;
    constexpr auto CHANNELS = 2;
    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = CHANNELS;
    mfi.audioFmt.nSampleRate = SAMPLERATE;
    mfi.uDurationMSec = 10 * 1000;

    const int FRAMESIZE = static_cast<int>(mfi.audioFmt.nSampleRate * FRAMESIZE_SEC);
    tsnprintf(mfi.szFileName, TT_STRLEN, TTEXT("orgseekfile_%d_%dmsec.wav"),
                     mfi.audioFmt.nSampleRate, static_cast<int>(PCM16_SAMPLES_DURATION(FRAMESIZE, mfi.audioFmt.nSampleRate)));

    std::array<tchar, TT_STRLEN> opusencfilename{};
    tsnprintf(opusencfilename.data(), opusencfilename.size(), TTEXT("opusseekfile_%d_%dmsec.ogg"),
                     mfi.audioFmt.nSampleRate, static_cast<int>(PCM16_SAMPLES_DURATION(FRAMESIZE, mfi.audioFmt.nSampleRate)));

    CreateOpusFile(mfi, opusencfilename.data(), FRAMESIZE);

    // ensure we come back to file's origin after search
    OggFile of;
    OggFile of1;
    ogg_page og;
    ogg_page og1;
    REQUIRE(of.Open(opusencfilename.data()));
    REQUIRE(of1.Open(opusencfilename.data()));
    int count = 10;
    while((count--) != 0)
    {
        REQUIRE(of.ReadOggPage(og) == 1);
        REQUIRE(of1.ReadOggPage(og1) == 1);
    }
    REQUIRE(of.LastGranulePos() == 48000 * mfi.uDurationMSec / 1000);
    REQUIRE(of.ReadOggPage(og) == 1);
    REQUIRE(of1.ReadOggPage(og1) == 1);
    REQUIRE(ogg_page_granulepos(&og) == ogg_page_granulepos(&og1));

    // validate frame-size and total number of samples
    OpusFile opfile;
    REQUIRE(opfile.OpenFile(opusencfilename.data()));
    REQUIRE(PCM16_SAMPLES_DURATION(FRAMESIZE, opfile.GetSampleRate()) == 1000 * FRAMESIZE_SEC);
    double const duration_sec = mfi.uDurationMSec / 1000.;
    REQUIRE(opfile.GetTotalSamples() == SAMPLERATE * duration_sec);

    auto const halfsamples = static_cast<ogg_int64_t>((duration_sec * mfi.audioFmt.nSampleRate) / 2);
    REQUIRE(opfile.Seek(halfsamples));
    ogg_int64_t samplesduration = 0;
    int bytes = 0;
    REQUIRE(opfile.ReadEncoded(bytes, &samplesduration));
    REQUIRE(std::abs(halfsamples - samplesduration) <= FRAMESIZE);

    // seek using log2
    REQUIRE(of.Seek((FRAMESIZE * 10) * (48000 / SAMPLERATE), og));
    REQUIRE(of.CurrentGranulePos() / (48000 / SAMPLERATE) == FRAMESIZE * 10);
    REQUIRE(of1.SeekLog2((FRAMESIZE * 10) * (48000 / SAMPLERATE), og));
    REQUIRE(of1.CurrentGranulePos() / (48000 / SAMPLERATE) == FRAMESIZE * 10);
    REQUIRE(of.LastGranulePos() == of1.LastGranulePosLog2());
    REQUIRE(of.Seek(((FRAMESIZE * 10) + FRAMESIZE / 3) * (48000 / SAMPLERATE), og));
    REQUIRE(of1.SeekLog2(((FRAMESIZE * 10) + FRAMESIZE / 3) * (48000 / SAMPLERATE), og));
    REQUIRE(of.LastGranulePos() == of1.LastGranulePosLog2());
    std::vector<uint32_t> const seekpositions = { static_cast<uint32_t>(mfi.uDurationMSec * 0.31),
                                            static_cast<uint32_t>(mfi.uDurationMSec * 0.0),
                                            static_cast<uint32_t>(mfi.uDurationMSec * 1.0),
                                            static_cast<uint32_t>(mfi.uDurationMSec * 0.777),
                                            static_cast<uint32_t>(mfi.uDurationMSec * 0.333),
                                            static_cast<uint32_t>(mfi.uDurationMSec * 1.0),
                                            static_cast<uint32_t>(mfi.uDurationMSec * 0.0),};

    for (uint32_t const sp : seekpositions)
    {
        REQUIRE(of.Seek(48000 * sp / 1000, og));
        REQUIRE(of1.SeekLog2(48000 * sp / 1000, og));
        REQUIRE(of.LastGranulePos() == of1.LastGranulePosLog2());
    }

    // decode from 0% onwards
    OpusDecFile opusdecfile;
    REQUIRE(opusdecfile.Open(opusencfilename.data()));
    std::vector<short> frame(FRAMESIZE * CHANNELS);
    int frames = 0;
    while (opusdecfile.Decode(frame.data(), FRAMESIZE) == FRAMESIZE)frames++;
    uint32_t duration_msec = PCM16_SAMPLES_DURATION(frames * FRAMESIZE, SAMPLERATE);
    REQUIRE(duration_msec == mfi.uDurationMSec);
    REQUIRE(opusdecfile.GetDurationMSec() == mfi.uDurationMSec);
    opusdecfile.Close();

    // decode from 90% onwards
    REQUIRE(opusdecfile.Open(opusencfilename.data()));
    auto offset_msec = .9 * mfi.uDurationMSec;
    REQUIRE(opusdecfile.Seek(uint32_t(offset_msec)));
    frames = 0;
    while (opusdecfile.Decode(frame.data(), FRAMESIZE) == FRAMESIZE)frames++;
    duration_msec = PCM16_SAMPLES_DURATION(frames * FRAMESIZE, SAMPLERATE);
    REQUIRE(duration_msec == mfi.uDurationMSec - offset_msec);
    REQUIRE(opusdecfile.GetDurationMSec() == mfi.uDurationMSec);

    // check special handling of seeking to granule position 0 in Ogg file
    REQUIRE(opusdecfile.Seek(0));
    frames = 0;
    while (opusdecfile.Decode(frame.data(), FRAMESIZE) == FRAMESIZE)frames++;
    duration_msec = PCM16_SAMPLES_DURATION(frames * FRAMESIZE, SAMPLERATE);
    REQUIRE(duration_msec == mfi.uDurationMSec);
    REQUIRE(opusdecfile.GetDurationMSec() == mfi.uDurationMSec);

    // check seek offsets
    REQUIRE(opusdecfile.Seek(555));
    auto diffMSec = opusdecfile.GetElapsedMSec() - ((555 / static_cast<int>(FRAMESIZE_SEC * 1000)) * static_cast<int>(FRAMESIZE_SEC * 1000));
    REQUIRE(std::abs(int(diffMSec)) <= PCM16_SAMPLES_DURATION(FRAMESIZE, SAMPLERATE));
    REQUIRE(opusdecfile.Seek(0));
    REQUIRE(opusdecfile.GetElapsedMSec() == 0);

    // check decode output after initial duration check
    opusdecfile.Close();
    REQUIRE(opusdecfile.Open(opusencfilename.data()));
    REQUIRE(opusdecfile.GetDurationMSec() == mfi.uDurationMSec);
    frames = 0;
    while (opusdecfile.Decode(frame.data(), FRAMESIZE) == FRAMESIZE)frames++;
    duration_msec = PCM16_SAMPLES_DURATION(frames * FRAMESIZE, SAMPLERATE);
    REQUIRE(duration_msec == mfi.uDurationMSec);
    REQUIRE(opusdecfile.GetDurationMSec() == mfi.uDurationMSec);
}

TEST_CASE("OPUSStreamer")
{
    constexpr auto IN_SAMPLERATE = 12000;
    constexpr auto IN_FRAMESIZE_SEC = .04;
    constexpr auto IN_CHANNELS = 2;

    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = IN_CHANNELS;
    mfi.audioFmt.nSampleRate = IN_SAMPLERATE;
    mfi.uDurationMSec = 3 * 1000;

    const int IN_FRAMESIZE = static_cast<int>(mfi.audioFmt.nSampleRate * IN_FRAMESIZE_SEC);
    tsnprintf(mfi.szFileName, TT_STRLEN, TTEXT("opusstreamer_inputfile_%d_%dmsec.wav"),
                     mfi.audioFmt.nSampleRate, static_cast<int>(PCM16_SAMPLES_DURATION(IN_FRAMESIZE, mfi.audioFmt.nSampleRate)));
    std::array<tchar, TT_STRLEN> opusencfilename{};
    tsnprintf(opusencfilename.data(), opusencfilename.size(), TTEXT("opusstreamer_inputfile_%d_%dmsec.ogg"),
                     mfi.audioFmt.nSampleRate, static_cast<int>(PCM16_SAMPLES_DURATION(IN_FRAMESIZE, mfi.audioFmt.nSampleRate)));
    CreateOpusFile(mfi, opusencfilename.data(), IN_FRAMESIZE);

    constexpr auto OUT_SAMPLERATE = 48000;
    constexpr auto OUT_CHANNELS = 1;
    constexpr auto OUT_FRAMESIZE = static_cast<int>(OUT_SAMPLERATE * .06);

    std::array<tchar, TT_STRLEN> opusstreamerfilename{};
    tsnprintf(opusstreamerfilename.data(), opusstreamerfilename.size(), TTEXT("opusstreamer_outputfile_%d_%dmsec.wav"),
                     OUT_SAMPLERATE, static_cast<int>(PCM16_SAMPLES_DURATION(OUT_FRAMESIZE, OUT_SAMPLERATE)));

    WavePCMFile wavfile;
    REQUIRE(wavfile.NewFile(opusstreamerfilename.data(), OUT_SAMPLERATE, OUT_CHANNELS));

    MediaStreamOutput const mso(media::AudioFormat(OUT_SAMPLERATE, OUT_CHANNELS), OUT_FRAMESIZE);

    std::condition_variable cv_finished;
    std::condition_variable cv_started;
    std::condition_variable cv_paused;
    std::condition_variable cv_playing;
    std::condition_variable cv_error;
    std::mutex mtx;

    auto statusfunc = [&](const MediaFileProp& mfp, MediaStreamStatus status)
    {
        switch (status)
        {
        case MEDIASTREAM_STARTED :
            cv_started.notify_all();
            MYTRACE(TTEXT("Started\n"));
            break;
        case MEDIASTREAM_ERROR :
            REQUIRE(false);
            cv_error.notify_all();
            break;
        case MEDIASTREAM_PLAYING :
            cv_playing.notify_all();
            MYTRACE(TTEXT("Playing %u msec\n"), mfp.elapsed_ms);
            break;
        case MEDIASTREAM_PAUSED :
            REQUIRE(false);
            cv_paused.notify_all();
            break;
        case MEDIASTREAM_FINISHED :
            cv_finished.notify_all();
            MYTRACE(TTEXT("Finished %u msec\n"), mfp.elapsed_ms);
            break;
        default :
            REQUIRE(false);
            break;
        }
    };

    auto audiofunc = [&](media::AudioFrame& audio_frame, msgblock_t /*mb_audio*/)
    {
        wavfile.AppendSamples(audio_frame.input_buffer, audio_frame.input_samples);
    };

    std::unique_lock<std::mutex> lck(mtx);

    std::unique_ptr<OpusFileStreamer> ofs;
    ofs = std::make_unique<OpusFileStreamer>(opusencfilename.data(), mso);
    ofs->RegisterStatusCallback(statusfunc, true);
    ofs->RegisterAudioCallback(audiofunc, true);
    REQUIRE(ofs->Open());
    REQUIRE(ofs->StartStream());
    REQUIRE(cv_finished.wait_for(lck, std::chrono::milliseconds(mfi.uDurationMSec * 2)) == std::cv_status::no_timeout);
}

#endif

TEST_CASE("OPUS codec command property DRED/OSCE")
{
    teamtalk::AudioCodec codec;
    codec.codec = teamtalk::CODEC_OPUS;
    codec.opus.samplerate = 48000;
    codec.opus.channels = 1;
    codec.opus.application = 2048;
    codec.opus.complexity = 10;
    codec.opus.bitrate = 32000;
    codec.opus.frame_size = 960;
    codec.opus.frames_per_packet = 1;
    codec.opus.enable_dred = true;
    codec.opus.enable_osce = true;

    tstring cmd = TTEXT("makechannel");
    teamtalk::AppendProperty(TTEXT("audiocodec"), codec, cmd);
    teamtalk::mstrings_t properties;
    teamtalk::ExtractProperties(cmd, properties);
    teamtalk::AudioCodec parsed;
    REQUIRE(teamtalk::GetProperty(properties, TTEXT("audiocodec"), parsed));
    CHECK(parsed == codec);

    // property from a peer without DRED/OSCE must not keep previous values
    tstring oldcmd = TTEXT("makechannel");
    teamtalk::AppendProperty(TTEXT("audiocodec"),
                             std::vector<int>{teamtalk::CODEC_OPUS, 48000, 1, 2048, 10, 0, 0, 32000, 0, 0, 960, 1},
                             oldcmd);
    teamtalk::mstrings_t oldproperties;
    teamtalk::ExtractProperties(oldcmd, oldproperties);
    REQUIRE(teamtalk::GetProperty(oldproperties, TTEXT("audiocodec"), parsed));
    CHECK(!parsed.opus.enable_dred);
    CHECK(!parsed.opus.enable_osce);
}

#if defined(ENABLE_OPUS)
TEST_CASE("OpusDREDOSCEEncDec")
{
#if defined(OPUS_SET_DRED_DURATION_REQUEST)
    const int MAXENCBYTES = 0xFFF;
    const int MAXFRAMES = 250;

    WavePCMFile wavfile;
    REQUIRE(wavfile.OpenFile(TTEXT("testdata/AGC/input_16k_mono_low.wav"), true));
    const int SAMPLERATE = wavfile.GetSampleRate();
    const int CHANNELS = wavfile.GetChannels();
    const int FRAMESIZE = SAMPLERATE * 20 / 1000;

    std::vector<short> input;
    std::vector<short> frame(size_t(FRAMESIZE) * CHANNELS);
    while (int(input.size() / (size_t(FRAMESIZE) * CHANNELS)) < MAXFRAMES &&
           wavfile.ReadSamples(frame.data(), FRAMESIZE) == FRAMESIZE)
        input.insert(input.end(), frame.begin(), frame.end());
    const int FRAMES = int(input.size() / (size_t(FRAMESIZE) * CHANNELS));
    REQUIRE(FRAMES > 0);

    {
        OpusEncode probe;
        REQUIRE(probe.Open(SAMPLERATE, CHANNELS, OPUS_APPLICATION_VOIP));
        if (!probe.SetDREDDuration(OPUS_DEFAULT_DRED_DURATION_10MS))
            SKIP("libopus is built without DRED");
    }

    auto encodeAll = [&](int dred_duration_10ms, std::vector<std::vector<char>>& packets)
    {
        OpusEncode enc;
        REQUIRE(enc.Open(SAMPLERATE, CHANNELS, OPUS_APPLICATION_VOIP));
        REQUIRE(enc.SetComplexity(10));
        REQUIRE(enc.SetBitrate(32000));
        REQUIRE(enc.SetPacketLossPerc(OPUS_DEFAULT_PACKET_LOSS_PERC));
        REQUIRE(enc.SetDREDDuration(dred_duration_10ms));

        for (int f = 0; f < FRAMES; ++f)
        {
            std::vector<char> out(MAXENCBYTES);
            int const bytes = enc.Encode(&input[size_t(f) * FRAMESIZE * CHANNELS], FRAMESIZE,
                                         out.data(), int(out.size()));
            REQUIRE(bytes > 0);
            out.resize(bytes);
            packets.push_back(std::move(out));
        }
    };

    // DRED takes its bits from the bitrate budget, so check the payload instead of packet sizes
    auto dredSamples = [&](const std::vector<std::vector<char>>& packets)
    {
        int err = 0;
        OpusDREDDecoder* dreddec = opus_dred_decoder_create(&err);
        REQUIRE(err == OPUS_OK);
        OpusDRED* dred = opus_dred_alloc(&err);
        REQUIRE(err == OPUS_OK);

        int samples = 0;
        for (const auto& packet : packets)
        {
            int dred_end = 0;
            int const ret = opus_dred_parse(dreddec, dred,
                                            reinterpret_cast<const unsigned char*>(packet.data()),
                                            int(packet.size()), SAMPLERATE, SAMPLERATE, &dred_end, 1);
            REQUIRE(ret >= 0);
            samples = std::max(samples, ret);
        }
        opus_dred_free(dred);
        opus_dred_decoder_destroy(dreddec);
        return samples;
    };

    std::vector<std::vector<char>> nodredpackets, dredpackets;
    encodeAll(0, nodredpackets);
    encodeAll(OPUS_DEFAULT_DRED_DURATION_10MS, dredpackets);
    REQUIRE(dredSamples(nodredpackets) == 0);
    REQUIRE(dredSamples(dredpackets) > 0);

    for (int complexity : {0, 10})
    {
        OpusDecode dec;
        REQUIRE(dec.Open(SAMPLERATE, CHANNELS));
        REQUIRE(dec.SetComplexity(complexity));

        std::vector<short> out(size_t(FRAMESIZE) * CHANNELS);
        for (auto& packet : dredpackets)
            REQUIRE(dec.Decode(packet.data(), int(packet.size()), out.data(), FRAMESIZE) == FRAMESIZE);
    }
#endif
}
#endif

TEST_CASE("TimeConvert")
{
    auto const tv = std::chrono::system_clock::now();
    tstring line = TTEXT("foo ");
    teamtalk::AppendProperty(TTEXT("tm"), tv, line);
    line += EOL;
    teamtalk::mstrings_t props;
    teamtalk::ExtractProperties(line, props);
    std::chrono::system_clock::time_point tv2;
    REQUIRE(teamtalk::GetProperty(props, TTEXT("tm"), tv2));
    REQUIRE(std::chrono::system_clock::to_time_t(tv) == std::chrono::system_clock::to_time_t(tv2));
}

TEST_CASE("FileIO")
{
    {
        MyFile f;
        REQUIRE(f.NewFile(TTEXT("file.foo")));

        for (char c = 'A'; c <= 'z'; ++c)
            REQUIRE(f.Write(&c, 1) == 1);
    }
    {
        MyFile f;
        REQUIRE(f.Open(TTEXT("file.foo")));

        for (char c = 'A'; c <= 'z'; ++c)
        {
            char t = 0;
            REQUIRE(f.Read(&t, 1));
            REQUIRE(t == c);
        }
    }

    std::array<char, 256> buf_myfile{};
    std::array<char, 256> buf_ace{};
    int i = 0;
    for (char c = 'A'; c <= 'z'; ++c, i++)
    {
        buf_myfile[i] = c;
        buf_ace[i] = c;
    }
    auto *const ORG_BUF = buf_myfile.data();

    {
        MyFile f;
        ACE_FILE_IO file_ace;
        ACE_FILE_Connector con;
        REQUIRE(f.NewFile(TTEXT("file.foo")));
        REQUIRE(f.Write(ORG_BUF, i));
        // do same with ACE_FILE_IO
        REQUIRE(con.connect(file_ace, ACE_FILE_Addr(TTEXT("file.ace")), nullptr, ACE_Addr::sap_any, 0, O_RDWR | O_CREAT | O_TRUNC | O_BINARY) >= 0);
        REQUIRE(file_ace.send(ORG_BUF, i));

        std::array<char, 10> buf2{};
        REQUIRE(f.Seek(10, std::ios_base::beg));  // now index 10
        REQUIRE(f.Tell() == 10);
        REQUIRE(f.Read(buf2.data(), 10) == 10); // now index 20
        REQUIRE(memcmp(&ORG_BUF[10], buf2.data(), 10) == 0);
        REQUIRE(f.Tell() == 20);
        memset(buf2.data(), 0, buf2.size());
        // do same with ACE_FILE_IO
        REQUIRE(file_ace.seek(10, SEEK_SET) >= 0);
        REQUIRE(file_ace.recv(buf2.data(), 10) == 10);
        REQUIRE(memcmp(&ORG_BUF[10], buf2.data(), 10) == 0);
        REQUIRE(file_ace.tell() == 20);
        memset(buf2.data(), 0, buf2.size());

        for (char & i : buf2)
            i = '%';

        REQUIRE(f.Seek(10, std::ios_base::cur)); // now index 30
        REQUIRE(f.Tell() == 30);
        REQUIRE(f.Write(buf2.data(), 10) == 10); // now index 40
        REQUIRE(f.Tell() == 40);
        // do same with ACE_FILE_IO
        REQUIRE(file_ace.seek(10, SEEK_CUR) >= 0);
        REQUIRE(file_ace.tell() == 30);
        REQUIRE(file_ace.send(buf2.data(), 10) == 10);
        REQUIRE(file_ace.tell() == 40);

        REQUIRE(f.Seek(0, std::ios_base::beg));
        memset(buf_myfile.data(), 0, buf_myfile.size());
        REQUIRE(f.Read(buf_myfile.data(), buf_myfile.size()) == i);
        REQUIRE(memcmp(buf_myfile.data(), ORG_BUF, 20) == 0);
        REQUIRE(memcmp(&buf_myfile[30], buf2.data(), 10) == 0);
        // do same with ACE_FILE_IO
        REQUIRE(file_ace.seek(0, SEEK_SET) >= 0);
        memset(buf_ace.data(), 0, buf_ace.size());
        REQUIRE(file_ace.recv(buf_ace.data(), buf_ace.size()) == i);
        REQUIRE(memcmp(buf_ace.data(), ORG_BUF, 20) == 0);
        REQUIRE(memcmp(&buf_ace[30], buf2.data(), 10) == 0);

        for (char & i : buf2)
            i = '@';
        REQUIRE(f.Seek(10, std::ios_base::end));
        REQUIRE(f.Write(buf2.data(), 10) == 10);
        REQUIRE(f.Read(buf_myfile.data(), 10) == 0);
        // do same with ACE_FILE_IO
        REQUIRE(file_ace.seek(10, SEEK_END) >= 0);
        REQUIRE(file_ace.send(buf2.data(), 10) == 10);
        REQUIRE(file_ace.recv(buf_ace.data(), 10) == 0);
    }

    {
        MyFile f;
        ACE_FILE_IO file_ace;
        ACE_FILE_Connector con;

        memset(buf_myfile.data(), 0, buf_myfile.size());
        memset(buf_ace.data(), 0, buf_ace.size());

        REQUIRE(f.Open(TTEXT("file.foo"), true));
        REQUIRE(con.connect(file_ace, ACE_FILE_Addr(TTEXT("file.ace")), nullptr, ACE_Addr::sap_any, 0, O_RDONLY | O_BINARY) >= 0);

        REQUIRE(f.Read(buf_myfile.data(), buf_myfile.size()) > 0);
        REQUIRE(file_ace.recv(buf_ace.data(), buf_ace.size()) > 0);
        REQUIRE(f.Tell() == file_ace.tell());
        for (std::size_t i=0;i<buf_ace.size();i++)
            REQUIRE(buf_myfile[i] == buf_ace[i]);

        REQUIRE(f.Seek(-5, std::ios_base::end));
        REQUIRE(file_ace.seek(-5, SEEK_END) >= 0);
        REQUIRE(f.Tell() == file_ace.tell());

        REQUIRE(f.Read(buf_myfile.data(), buf_myfile.size()) > 0);
#if defined(WIN32)
        if (sizeof(void*) == 4)
        {
            // Bug in ACE_FILE_IO
            REQUIRE(file_ace.recv(buf_ace.data(), buf_ace.size()) == 0);
            REQUIRE(f.Tell() != file_ace.tell());
        }
        else
#endif
        {
            REQUIRE(file_ace.recv(buf_ace.data(), buf_ace.size()) > 0);
            REQUIRE(f.Tell() == file_ace.tell());
        }
    }

    {
        MyFile f;
        ACE_FILE_IO file_ace;
        ACE_FILE_Connector con;

        REQUIRE(f.Open(TTEXT("file.foo"), false));
        REQUIRE(f.Seek(10, std::ios_base::cur));
        REQUIRE(f.Tell() == 10);
        // do same with ACE_FILE_IO
        REQUIRE(con.connect(file_ace, ACE_FILE_Addr(TTEXT("file.ace")), nullptr, ACE_Addr::sap_any, 0, O_RDWR | O_BINARY) >= 0);
        REQUIRE(file_ace.seek(10, SEEK_CUR));
        REQUIRE(file_ace.tell() == 10);

        REQUIRE(f.Write(ORG_BUF, i) == i);
        REQUIRE(f.Read(buf_myfile.data(), 1) == 1);
        // do same with ACE_FILE_IO
        REQUIRE(file_ace.send(ORG_BUF, i) == i);
        REQUIRE(file_ace.recv(buf_ace.data(), 1) == 1);
    }
}

TEST_CASE( "TimeZoneConversion" )
{
    auto const now = std::chrono::system_clock::now();
    tstring command = TTEXT("foo ");
    teamtalk::AppendProperty(TTEXT("tm"), now, command);

    teamtalk::mstrings_t properties;
    REQUIRE(teamtalk::ExtractProperties(command, properties) == 1);

    std::chrono::system_clock::time_point tm;
    REQUIRE(teamtalk::GetProperty(properties, TTEXT("tm"), tm));
    REQUIRE(std::chrono::system_clock::to_time_t(now) == std::chrono::system_clock::to_time_t(tm));

    time_t const t_old = std::chrono::system_clock::to_time_t(tm);
    struct tm* tm_old = std::localtime(&t_old);

    struct tm tm_now = {};
    tm_now.tm_isdst = -1;
    tm_now.tm_year = tm_old->tm_year;
    tm_now.tm_mon = tm_old->tm_mon;
    tm_now.tm_mday = tm_old->tm_mday;
    tm_now.tm_hour = tm_old->tm_hour;
    tm_now.tm_min = tm_old->tm_min;
    tm_now.tm_sec = tm_old->tm_sec;

    time_t const t_now = std::mktime(&tm_now);
    REQUIRE(t_now == t_old);
}

TEST_CASE( "IPExtract" )
{
    REQUIRE(InetAddrFamily(TTEXT("192.168.1.1")) == AF_INET);
    REQUIRE(InetAddrFamily(TTEXT("2a02:9b0:402b:eed8:849b:310c:25c:bdda")) == AF_INET6);
    REQUIRE(InetAddrFamily(TTEXT("jsdofkjsodfj")) < 0);

    REQUIRE(INetAddrNetwork(TTEXT("192.168.1.1"), 32) == TTEXT("192.168.1.1"));
    REQUIRE(INetAddrNetwork(TTEXT("192.168.1.255"), 31) == TTEXT("192.168.1.254"));
    REQUIRE(INetAddrNetwork(TTEXT("192.168.1.1"), 24) == TTEXT("192.168.1.0"));
    REQUIRE(INetAddrNetwork(TTEXT("192.168.1.1"), 23) == TTEXT("192.168.0.0"));
    REQUIRE(INetAddrNetwork(TTEXT("192.168.129.1"), 23) == TTEXT("192.168.128.0"));

    REQUIRE(INetAddrNetwork(TTEXT("2a02:9b0:402b:eed8:849b:310c:25c:bdda"), 32) == TTEXT("2a02:9b0::"));
    REQUIRE(INetAddrNetwork(TTEXT("2a81::bdda"), 9) == TTEXT("2a80::"));
    REQUIRE(INetAddrNetwork(TTEXT("2a02:9b0:402b:eed8:849b:310c:25c:bdda"), 128) == TTEXT("2a02:9b0:402b:eed8:849b:310c:25c:bdda"));
}

TEST_CASE( "MatchBan" )
{
    teamtalk::BannedUser banned_ipv4;
    banned_ipv4.bantype = BANTYPE_IPADDR;
    banned_ipv4.ipaddr = TTEXT("192.168.1.111");

    teamtalk::BannedUser bancheck;

    bancheck.ipaddr = TTEXT("192.168.1.111");
    REQUIRE(banned_ipv4.Match(bancheck));

    banned_ipv4.ipaddr = TTEXT("192.168.1.111/32");
    REQUIRE(banned_ipv4.Match(bancheck));

    banned_ipv4.ipaddr = TTEXT("192.168.0.0/23");
    REQUIRE(banned_ipv4.Match(bancheck));

    bancheck.ipaddr = TTEXT("192.168.2.111");
    REQUIRE(banned_ipv4.Match(bancheck) == false);

    teamtalk::BannedUser banned_ipv6;
    banned_ipv6.bantype = BANTYPE_IPADDR;
    banned_ipv6.ipaddr = TTEXT("2a02:9b0:402b:eed8:849b:310c:25c:bdda");

    bancheck.ipaddr = TTEXT("2a02:9b0:402b:eed8:849b:310c:25c:bdda");
    REQUIRE(banned_ipv6.Match(bancheck));

    banned_ipv6.ipaddr = TTEXT("2a02:9b0:402b:eed8:849b:310c:25c:bdda/128");
    REQUIRE(banned_ipv6.Match(bancheck));

    banned_ipv6.ipaddr = TTEXT("2a02:09b0:402b:eed8::/63");
    REQUIRE(banned_ipv6.Match(bancheck));

    banned_ipv6.ipaddr = TTEXT("2a02:9b0:402b:eed8:849b:310c:25c:bdda/128");
    REQUIRE(banned_ipv6.Match(bancheck));

    bancheck.ipaddr = TTEXT("192.168.1.111");
    REQUIRE(banned_ipv6.Match(bancheck) == false);
}

#if defined(ENABLE_SPEEX) || defined(ENABLE_OPUS)
namespace {

// Supported sample rates, cf. standardSampleRates in avstream/SoundSystemBase.h
const std::vector<int> audioThreadSampleRates = {8000, 12000, 16000, 24000, 32000, 44100, 48000};

// Submits 'nframes' audio frames to an AudioThread encoder via
// AudioThread::QueueAudio(const media::AudioFrame&) and drains the encoder queue
// manually (no worker thread spawned). Returns {callback invocations, frames encoded}.
std::pair<int, int> AudioThreadEncodeFrames(const teamtalk::AudioCodec& codec, int nframes)
{
    AudioThread audio;
    int cb_count = 0, enc_count = 0;
    audioencodercallback_t const callback =
        [&cb_count, &enc_count](const teamtalk::AudioCodec&, const char* enc_data, int enc_len,
                                const std::vector<int>&, const media::AudioFrame&)
    {
        ++cb_count;
        if (enc_data != nullptr && enc_len > 0)
            ++enc_count;
    };
    REQUIRE(audio.StartEncoder(callback, codec, false));

    int const samplerate = teamtalk::GetAudioCodecSampleRate(codec);
    int const channels = teamtalk::GetAudioCodecChannels(codec);
    int const cb_samples = teamtalk::GetAudioCodecCbSamples(codec);
    REQUIRE(samplerate > 0);
    REQUIRE(channels > 0);
    REQUIRE(cb_samples > 0);
    REQUIRE(std::find(audioThreadSampleRates.begin(), audioThreadSampleRates.end(), samplerate) !=
            audioThreadSampleRates.end());

    std::vector<short> pcm(static_cast<size_t>(cb_samples) * static_cast<size_t>(channels));
    for (size_t i = 0; i < pcm.size(); ++i)
        pcm[i] = static_cast<short>(((static_cast<int>(i) % 64) * 512) - 16384); // non-silent input

    media::AudioFrame frame(media::AudioFormat(samplerate, channels), pcm.data(), cb_samples);
    frame.force_enc = true; // make ProcessAudioFrame() run the encoder
    for (int i = 0; i < nframes; ++i)
    {
        frame.sample_no = static_cast<uint32_t>(i * cb_samples);
        audio.QueueAudio(frame);
    }

    std::chrono::milliseconds zero{0}; // zero => ProcessQueue() drains the queue without blocking
    audio.ProcessQueue(&zero);
    audio.StopEncoder();
    return {cb_count, enc_count};
}

} // namespace

TEST_CASE("AudioThread codec configurations")
{
#if defined(ENABLE_SPEEX)
    // Speex bandmodes: 0 = 8 kHz narrow band, 1 = 16 kHz wide band, 2 = 32 kHz ultra-wide band
    // (cf. SPEEX_NB_MODE/SPEEX_WB_MODE/SPEEX_UWB_MODE in teamtalk/CodecCommon.cpp); all three
    // sample rates are in standardSampleRates (avstream/SoundSystemBase.h)
    for (int bandmode = 0; bandmode <= 2; ++bandmode)
    {
        for (int fpp : {1, 2, 5}) // 20/40/100 msec of audio per packet
        {
            teamtalk::AudioCodec cbr;
            cbr.codec = teamtalk::CODEC_SPEEX;
            cbr.speex.bandmode = bandmode;
            cbr.speex.quality = 5;
            cbr.speex.frames_per_packet = fpp;
            REQUIRE(teamtalk::ValidAudioCodec(cbr));
            auto const [cb, enc] = AudioThreadEncodeFrames(cbr, 5);
            REQUIRE(cb == 5);
            REQUIRE(enc == 5);

            teamtalk::AudioCodec vbr;
            vbr.codec = teamtalk::CODEC_SPEEX_VBR;
            vbr.speex_vbr.bandmode = bandmode;
            vbr.speex_vbr.vbr_quality = 5;
            vbr.speex_vbr.frames_per_packet = fpp;
            vbr.speex_vbr.dtx = true;
            REQUIRE(teamtalk::ValidAudioCodec(vbr));
            auto const [vbr_cb, vbr_enc] = AudioThreadEncodeFrames(vbr, 5);
            REQUIRE(vbr_cb == 5);
            REQUIRE(vbr_enc == 5);
        }
    }
#endif

#if defined(ENABLE_OPUS)
    for (int samplerate : audioThreadSampleRates)
    {
        // opus_encoder_create() only accepts 8/12/16/24/48 kHz
        if (samplerate != 8000 && samplerate != 12000 && samplerate != 16000 &&
            samplerate != 24000 && samplerate != 48000)
            continue;
        for (int channels : {1, 2})
        {
            for (int frame_msec : {10, 20, 40, 60})
            {
                for (int fpp : {1, 2})
                {
                    teamtalk::AudioCodec codec;
                    codec.codec = teamtalk::CODEC_OPUS;
                    codec.opus.samplerate = samplerate;
                    codec.opus.channels = channels;
                    codec.opus.application = OPUS_APPLICATION_VOIP;
                    codec.opus.complexity = 5;
                    codec.opus.bitrate = 32000;
                    codec.opus.vbr = true;
                    codec.opus.frame_size = OpusGetCbSize(samplerate, frame_msec); // in samples
                    codec.opus.frames_per_packet = fpp;
                    REQUIRE(codec.opus.frame_size > 0);
                    REQUIRE(teamtalk::ValidAudioCodec(codec));
                    auto const [cb, enc] = AudioThreadEncodeFrames(codec, 5);
                    REQUIRE(cb == 5);
                    REQUIRE(enc == 5);
                }
            }
        }
    }
#endif
}

TEST_CASE("AudioThread queue overflow boundary")
{
    std::vector<teamtalk::AudioCodec> codecs;
#if defined(ENABLE_SPEEX)
    {
        teamtalk::AudioCodec codec;
        codec.codec = teamtalk::CODEC_SPEEX;
        codec.speex.bandmode = 0; // 8 kHz narrow band
        codec.speex.quality = 5;
        codec.speex.frames_per_packet = 1; // 20 msec, 160 samples
        codecs.push_back(codec);
    }
#endif
#if defined(ENABLE_OPUS)
    {
        teamtalk::AudioCodec codec;
        codec.codec = teamtalk::CODEC_OPUS;
        codec.opus.samplerate = 48000;
        codec.opus.channels = 1;
        codec.opus.application = OPUS_APPLICATION_VOIP;
        codec.opus.complexity = 5;
        codec.opus.bitrate = 32000;
        codec.opus.vbr = true;
        codec.opus.frame_size = OpusGetCbSize(48000, 20); // 20 msec, 960 samples
        codec.opus.frames_per_packet = 1;
        codecs.push_back(codec);
    }
#endif

    for (auto const& codec : codecs)
    {
        int const samplerate = teamtalk::GetAudioCodecSampleRate(codec);
        int const channels = teamtalk::GetAudioCodecChannels(codec);
        int const cb_samples = teamtalk::GetAudioCodecCbSamples(codec);

        // each queued frame occupies sizeof(AudioFrame) + PCM bytes in the queue
        // (ACE_Message_Block::size(); output_samples == 0)
        size_t const block_size = sizeof(media::AudioFrame) + PCM16_BYTES(cb_samples, channels);
        // high water mark set by AudioThread::StartEncoder(): one second of audio
        // plus room for the frame headers
        size_t const max_queue = PCM16_BYTES(samplerate, channels) +
            ((1 + (samplerate / cb_samples)) * sizeof(media::AudioFrame));

        // ACE_Message_Queue::enqueue() with a zero timeout fails once
        // cur_bytes_ >= high_water_mark_, checked *before* the new block is added,
        // so frame k (1-based) is accepted iff (k-1)*block_size < max_queue
        size_t n_accept = 0;
        while (n_accept * block_size < max_queue)
            ++n_accept;
        REQUIRE(n_accept > 1);

        auto queued_callbacks = [&](size_t nframes)
        {
            AudioThread audio;
            int cb_count = 0;
            audioencodercallback_t const callback =
                [&cb_count](const teamtalk::AudioCodec&, const char*, int,
                            const std::vector<int>&, const media::AudioFrame&)
            { ++cb_count; };
            REQUIRE(audio.StartEncoder(callback, codec, false));

            std::vector<short> pcm(static_cast<size_t>(cb_samples) * static_cast<size_t>(channels), 0);
            media::AudioFrame frame(media::AudioFormat(samplerate, channels), pcm.data(), cb_samples);
            for (size_t i = 0; i < nframes; ++i)
                audio.QueueAudio(frame);

            std::chrono::milliseconds zero{0}; // zero => drain without blocking
            audio.ProcessQueue(&zero);
            audio.StopEncoder();
            return cb_count;
        };

        // boundary: exactly n_accept frames fit in the queue and all are processed
        REQUIRE(queued_callbacks(n_accept) == static_cast<int>(n_accept - 1));
        // overflow: frames beyond the water mark are dropped by QueueAudio()
        REQUIRE(queued_callbacks(n_accept + 10) == static_cast<int>(n_accept - 1));
    }
}

#if defined(ENABLE_OPUS)
TEST_CASE("AudioThread worker thread processes queued audio")
{
    teamtalk::AudioCodec codec;
    codec.codec = teamtalk::CODEC_OPUS;
    codec.opus.samplerate = 48000;
    codec.opus.channels = 1;
    codec.opus.application = OPUS_APPLICATION_VOIP;
    codec.opus.complexity = 5;
    codec.opus.bitrate = 32000;
    codec.opus.vbr = true;
    codec.opus.frame_size = OpusGetCbSize(48000, 20);
    codec.opus.frames_per_packet = 1;

    AudioThread audio;
    std::atomic<int> cb_count{0};
    audioencodercallback_t const callback =
        [&cb_count](const teamtalk::AudioCodec&, const char*, int,
                    const std::vector<int>&, const media::AudioFrame&)
    { ++cb_count; };
    REQUIRE(audio.StartEncoder(callback, codec, true)); // spawn worker thread

    int const cb_samples = teamtalk::GetAudioCodecCbSamples(codec);
    std::vector<short> pcm(static_cast<size_t>(cb_samples), 0);
    media::AudioFrame frame(media::AudioFormat(48000, 1), pcm.data(), cb_samples);
    frame.force_enc = true;
    constexpr int NFRAMES = 20;
    for (int i = 0; i < NFRAMES; ++i)
        audio.QueueAudio(frame);
    // wait for the worker thread to drain the queue (max 5 sec)
    for (int i = 0; i < 500 && cb_count.load() < NFRAMES; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    audio.StopEncoder();
    REQUIRE(cb_count.load() == NFRAMES);
}
#endif
#endif // defined(ENABLE_SPEEX) || defined(ENABLE_OPUS)

TEST_CASE("AudioMuxerMixedAudioDifferentUserFormats")
{
    // try all supported sample rates (cf. standardSampleRates in
    // avstream/SoundSystemBase.h) in mono and stereo as the mux input
    // format registered with AudioMuxer::RegisterMuxCallback
    auto const muxfmt = GENERATE(values<media::AudioFormat>({
        media::AudioFormat(8000, 1),  media::AudioFormat(8000, 2),
        media::AudioFormat(12000, 1), media::AudioFormat(12000, 2),
        media::AudioFormat(16000, 1), media::AudioFormat(16000, 2),
        media::AudioFormat(24000, 1), media::AudioFormat(24000, 2),
        media::AudioFormat(32000, 1), media::AudioFormat(32000, 2),
        media::AudioFormat(44100, 1), media::AudioFormat(44100, 2),
        media::AudioFormat(48000, 1), media::AudioFormat(48000, 2),
    }));
    media::AudioInputFormat const inputfmt(muxfmt, muxfmt.samplerate / 50); // 20 msec frames
    const int FRAMESIZE = inputfmt.samples;
    const auto FMT = inputfmt.fmt;

    // steady-state value of a constant signal after resampling to 'outfmt'
    // (the muxer resamples each user's audio to the mux format this way)
    auto steady_value = [](media::AudioFormat infmt, media::AudioFormat outfmt, short value)
    {
        auto resampler = MakeAudioResampler(infmt, outfmt);
        REQUIRE(resampler);
        int const insamples = infmt.samplerate / 50; // 20 msec
        std::vector<short> ibuf(static_cast<size_t>(insamples) * static_cast<size_t>(infmt.channels), value);
        int const outsamples = CalcSamples(infmt.samplerate, insamples, outfmt.samplerate);
        std::vector<short> obuf(static_cast<size_t>(outsamples) * static_cast<size_t>(outfmt.channels), 0);
        int produced = 0;
        for (int f = 0; f < 5; ++f) // skip resampler warm-up frames
            produced = resampler->Resample(ibuf.data(), insamples, obuf.data(), outsamples);
        REQUIRE(produced == outsamples);
        return static_cast<int>(obuf[obuf.size() / 2]); // constant signal: any sample
    };

    MsgQueue mixed_frames;
    auto const QSIZE = 1024 * 1024 * 10;
    mixed_frames.SetCapacity(QSIZE);
    mixed_frames.SetCapacity(QSIZE);

    AudioMuxer muxer(teamtalk::STREAMTYPE_VOICE);
    muxer.SetMuxInterval(inputfmt.GetDurationMSec() * 5); // 100 msec
    auto mixedfunc = [&](teamtalk::StreamTypes /*sts*/, const media::AudioFrame& frm)
    {
        auto mb = AudioFrameToMsgBlock(frm);
        REQUIRE(mixed_frames.Put(std::move(mb)));
    };
    REQUIRE(muxer.RegisterMuxCallback(inputfmt, mixedfunc));

    // three users, each with a different AudioFrame input format, each
    // submitting a constant-valued signal so the mix is predictable
    struct UserSrc { int userid; media::AudioFormat fmt; int framesize; short value; };
    const std::vector<UserSrc> users = {
        { .userid=1, .fmt=media::AudioFormat(16000, 1), .framesize=16000 / 50, .value=1000 },
        { .userid=2, .fmt=media::AudioFormat(8000, 1),   .framesize=8000 / 50, .value=2000 },  // upsampled by muxer
        { .userid=3, .fmt=media::AudioFormat(48000, 2),  .framesize=48000 / 50, .value=3000 }, // downsampled, stereo->mono
    };

    // expected mix = sum of each user's constant signal resampled to the
    // mux format (MuxUserAudio sums per sample and clamps to int16)
    int expected_mix = 0;
    for (auto const& u : users)
        expected_mix += steady_value(u.fmt, FMT, u.value);
    expected_mix = std::clamp(expected_mix, -32768, 32767);

    for (auto const& u : users)
    {
        std::vector<short> buf(static_cast<size_t>(u.framesize) * static_cast<size_t>(u.fmt.channels), u.value);
        media::AudioFrame frm(u.fmt, buf.data(), u.framesize);
        frm.userdata = teamtalk::STREAMTYPE_VOICE;
        for (int i = 0; i < 10; ++i) // 10 frames = 200 msec of audio per user
        {
            frm.sample_no = static_cast<uint32_t>(i * u.framesize);
            REQUIRE(muxer.QueueUserAudio(u.userid, teamtalk::STREAMTYPE_VOICE, frm));
        }
    }

    // collect mixed frames for up to 3 seconds
    std::vector<std::vector<short>> voice_frames;
    auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (std::chrono::steady_clock::now() < deadline && voice_frames.size() < 5)
    {
        std::chrono::milliseconds delay{200};
        msgblock_t mb;
        if (mixed_frames.Get(mb, delay))
        {
            media::AudioFrame const frm(mb.get());
            REQUIRE(frm.inputfmt == FMT);
            REQUIRE(frm.input_samples == FRAMESIZE);
            if (frm.userdata != teamtalk::STREAMTYPE_NONE) // skip silence frames
            {
                voice_frames.emplace_back(frm.input_buffer,
                                           frm.input_buffer + (static_cast<size_t>(frm.input_samples) * FMT.channels));
            }
        }
    }

    // the mux callback must have produced mixed voice frames in the mux format
    REQUIRE(!voice_frames.empty());

    // steady-state mixed frames must equal the sum of the users' resampled
    // signals (allow small tolerance for resampler rounding)
    int sum_ok = 0;
    for (auto const& v : voice_frames)
    {
        bool ok = true;
        for (short const s : v)
        {
            if (std::abs(static_cast<int>(s) - expected_mix) > 8)
            {
                ok = false;
                break;
            }
        }
        if (ok)
            ++sum_ok;
    }
    REQUIRE(sum_ok >= 1);
}

TEST_CASE("AudioContainerQueueOverflowBoundary")
{
    // AudioContainer uses a bounded MsgQueue with a water mark of
    // AUDIOCONTAINER_MAXSIZE (3 sec @ 48 kHz stereo).
    AudioContainer ac;
    media::AudioFormat const fmt(48000, 2);
    ac.AddAudioSource(16, teamtalk::STREAMTYPE_VOICE, fmt);
    REQUIRE(ac.Exists(16, teamtalk::STREAMTYPE_VOICE));

    int const framesize = fmt.samplerate / 100; // 10 msec frames
    size_t const block_size = sizeof(media::AudioFrame) + PCM16_BYTES(framesize, fmt.channels);
    size_t const hwm = AUDIOCONTAINER_MAXSIZE;

    // MsgQueue::Put accepts a block only when the resulting queued bytes
    // do not exceed the water mark.
    size_t const n_accept = hwm / block_size;
    REQUIRE(n_accept > 1);

    std::vector<short> buf(static_cast<size_t>(framesize) * static_cast<size_t>(fmt.channels), 1);
    media::AudioFrame frm(fmt, buf.data(), framesize);

    // boundary: exactly n_accept frames fit
    for (size_t i = 0; i < n_accept; ++i)
        REQUIRE(ac.AddAudio(16, teamtalk::STREAMTYPE_VOICE, frm));
    // next frame exceeds the MsgQueue water mark
    REQUIRE(!ac.AddAudio(16, teamtalk::STREAMTYPE_VOICE, frm));
    REQUIRE(!ac.IsEmpty(16, teamtalk::STREAMTYPE_VOICE));

    // drain one frame: exactly one more frame fits again
    {
        auto mb = ac.AcquireAudioFrame(16, teamtalk::STREAMTYPE_VOICE);
        REQUIRE(mb != nullptr);
    }
    REQUIRE(ac.AddAudio(16, teamtalk::STREAMTYPE_VOICE, frm));
    REQUIRE(!ac.AddAudio(16, teamtalk::STREAMTYPE_VOICE, frm));

    ac.RemoveAudioSource(16, teamtalk::STREAMTYPE_VOICE);
    REQUIRE(!ac.Exists(16, teamtalk::STREAMTYPE_VOICE));
}

TEST_CASE("AudioMuxerQueueOverflow")
{
    // same generated mux input formats as AudioMuxerMixedAudioDifferentUserFormats
    auto const muxfmt = GENERATE(values<media::AudioFormat>({
        media::AudioFormat(8000, 1),  media::AudioFormat(8000, 2),
        media::AudioFormat(12000, 1), media::AudioFormat(12000, 2),
        media::AudioFormat(16000, 1), media::AudioFormat(16000, 2),
        media::AudioFormat(24000, 1), media::AudioFormat(24000, 2),
        media::AudioFormat(32000, 1), media::AudioFormat(32000, 2),
        media::AudioFormat(44100, 1), media::AudioFormat(44100, 2),
        media::AudioFormat(48000, 1), media::AudioFormat(48000, 2),
    }));
    media::AudioInputFormat const inputfmt(muxfmt, muxfmt.samplerate / 100); // 10 msec frames

    MsgQueue mixed_frames;
    auto const QSIZE = 1024 * 1024 * 10;
    mixed_frames.SetCapacity(QSIZE);
    mixed_frames.SetCapacity(QSIZE);

    std::atomic<int> voice_frames{0}, total_frames{0};
    auto mixedfunc = [&](teamtalk::StreamTypes /*sts*/, const media::AudioFrame& frm)
    {
        ++total_frames;
        if (frm.userdata != teamtalk::STREAMTYPE_NONE)
            ++voice_frames;
        auto mb = AudioFrameToMsgBlock(frm);
        mixed_frames.Put(std::move(mb)); // test-side queue never overflows (10 MB water mark)
    };

    media::AudioFormat const userfmt(48000, 2);
    int const userframesize = userfmt.samplerate / 100; // 10 msec frames @ 48 kHz
    std::vector<short> buf(static_cast<size_t>(userframesize) * 2, 7);
    media::AudioFrame frm(userfmt, buf.data(), userframesize);
    frm.userdata = teamtalk::STREAMTYPE_VOICE;
    constexpr int BURST = 500; // 5 sec of audio
    {
        AudioMuxer muxer(teamtalk::STREAMTYPE_VOICE);
        // Keep the periodic worker out of the way; destruction stops it and
        // synchronously flushes queued data through the mux callback.
        muxer.SetMuxInterval(24 * 60 * 60 * 1000);
        REQUIRE(muxer.RegisterMuxCallback(inputfmt, mixedfunc));

        // The per-source preprocess queue is bounded to 3 seconds at 48 kHz
        // stereo. Overflow resets that source; the remaining burst is queued
        // again and processed by the deterministic shutdown flush.
        for (int i = 0; i < BURST; ++i)
        {
            frm.sample_no = static_cast<uint32_t>(i * userframesize);
            REQUIRE(muxer.QueueUserAudio(16, teamtalk::STREAMTYPE_VOICE, frm));
        }
        REQUIRE(muxer.QueueUserAudio(16, teamtalk::STREAMTYPE_VOICE, media::AudioFrame()));
    }

    // The ACE_Message_Queue water mark was exceeded, so the source reset
    // discarded a substantial portion of the burst.
    REQUIRE(voice_frames.load() < BURST / 2);
    REQUIRE(total_frames.load() >= 2);
    REQUIRE(mixed_frames.Size() == static_cast<size_t>(total_frames.load()));
}

#if defined(ENABLE_FFMPEG) || defined(ENABLE_MEDIAFOUNDATION)
TEST_CASE("MediaStreamerWaveToneSampleRates")
{
    // wave-file sample rates, cf. soundsystem::standardSampleRates (avstream/SoundSystemBase.h)
    auto const samplerate = GENERATE(from_range(soundsystem::standardSampleRates));
    constexpr auto FFMPEG_INDEX = 0, MF_INDEX = 1;
#if defined(ENABLE_FFMPEG) && defined(ENABLE_MEDIAFOUNDATION)
    static const std::array<int, 2> streamer_types = { FFMPEG_INDEX, MF_INDEX };
#elif defined(ENABLE_FFMPEG)
    static const std::array<int, 1> streamer_types = { FFMPEG_INDEX };
#else
    static const std::array<int, 1> streamer_types = { MF_INDEX };
#endif
    auto const streamer_type = GENERATE(from_range(streamer_types));
    constexpr int CHANNELS = 1;
    constexpr UINT32 DURATION_MSEC = 1000;

    // generate a wave file with a 500 Hz tone at this sample rate
    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = CHANNELS;
    mfi.audioFmt.nSampleRate = samplerate;
    mfi.uDurationMSec = DURATION_MSEC;
    tsnprintf(mfi.szFileName, TT_STRLEN, TTEXT("ffmpegtone_%d.wav"), samplerate);
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 500));

    // the generated wave file must have the requested sample rate
    MediaFileProp mfp;
    REQUIRE(GetMediaFileProp(mfi.szFileName, mfp));
    REQUIRE(mfp.audio.samplerate == samplerate);
    REQUIRE(mfp.audio.channels == CHANNELS);

    // stream the wave file with MediaStreamOutput using 20, 40 and 100
    // msec audio samples
    for (int msec : {20, 40, 100})
    {
        int const audio_samples = samplerate * msec / 1000;
        MediaStreamOutput const out(media::AudioFormat(samplerate, CHANNELS), audio_samples);

        std::unique_ptr<MediaFileStreamer> streamer;
#if defined(ENABLE_FFMPEG)
        if (streamer_type == FFMPEG_INDEX)
            streamer = std::make_unique<FFmpegStreamer>(mfi.szFileName, out);
#endif
#if defined(ENABLE_MEDIAFOUNDATION)
        if (streamer_type == MF_INDEX)
            streamer = std::make_unique<MFStreamer>(mfi.szFileName, out);
#endif
        REQUIRE(streamer);
        REQUIRE(streamer->Open());

        std::promise<bool> done;
        auto sig_done = done.get_future();
        std::atomic<int> audio_frames{0};
        std::atomic<int64_t> total_samples{0};

        auto status = [&](const MediaFileProp& /*mfp*/, MediaStreamStatus status) {
            if (status == MEDIASTREAM_FINISHED)
                done.set_value(true);
            else if (status == MEDIASTREAM_ERROR)
                done.set_value(false);
        };
        auto audio = [&](media::AudioFrame& frm, msgblock_t /*mb_audio*/) {
            REQUIRE(frm.inputfmt == media::AudioFormat(samplerate, CHANNELS));
            REQUIRE(frm.input_samples == audio_samples);
            ++audio_frames;
            total_samples += frm.input_samples;
        };

        streamer->RegisterStatusCallback(status, true);
        streamer->RegisterAudioCallback(audio, true);
        REQUIRE(streamer->StartStream());

        REQUIRE(sig_done.wait_for(std::chrono::seconds(20)) == std::future_status::ready);
        REQUIRE(sig_done.get());
        REQUIRE(audio_frames.load() > 0);

        // streamed duration must match the wave file (within one frame)
        int64_t const expected = static_cast<int64_t>(samplerate) * DURATION_MSEC / 1000;
        int64_t const diff = total_samples.load() - expected;
        bool const duration_ok = diff >= -audio_samples && diff <= audio_samples;
        REQUIRE(duration_ok);
    }

    std::error_code ec;
    std::filesystem::remove(mfi.szFileName, ec);
}
#endif

TEST_CASE("ACE_Message_Queue test")
{
    msg_queue_t msgs;
    msgs.high_water_mark(2048);

    auto* mb = new ACE_Message_Block(1024);
    std::array<char, 64> buf = {"this is a looooong message"};
    mb->copy(buf.data(), sizeof(buf));
    REQUIRE(msgs.enqueue(mb));
    REQUIRE(msgs.message_length() == sizeof(buf));
    REQUIRE(msgs.peek_dequeue_head(mb) == 1);

    constexpr auto READLEN = 10;
    mb->rd_ptr(READLEN);
    REQUIRE(mb->length() == sizeof(buf) - READLEN);
    REQUIRE(msgs.message_length() == sizeof(buf)); // hmm
    REQUIRE(msgs.dequeue(mb) == 0);
    REQUIRE(msgs.message_length() == READLEN); // weird

    REQUIRE(mb->length() == sizeof(buf) - READLEN);
    REQUIRE(msgs.enqueue(mb));
    REQUIRE(msgs.message_length() == sizeof(buf)); // doesn't make any sense
}

TEST_CASE("Test seek forward offset in media file")
{
    enum Streamer
    {
        FFMPEGSTREAMER,
        OPUSSTREAMER,
        MFSTREAMER,
    };
    const auto audio_output_fmt = media::AudioFormat(16000, 2);
    MediaStreamOutput output_fmt(audio_output_fmt, audio_output_fmt.samplerate * 0.04);

    // static storage since GENERATE's from_range() keeps iterators into the container
    static const std::vector<std::pair<Streamer, tstring>> streamers = {
#if defined(ENABLE_FFMPEG)
        { FFMPEGSTREAMER, TTEXT("testdata/Audio/test.wma") },
        { FFMPEGSTREAMER, TTEXT("testdata/Opus/giana.ogg") },
#endif
#if defined(ENABLE_OPUSTOOLS) && defined(ENABLE_OPUS)
        { OPUSSTREAMER, TTEXT("testdata/Opus/giana.ogg") },
#endif
#if defined(ENABLE_MEDIAFOUNDATION)
        { MFSTREAMER, TTEXT("testdata/Audio/test.wma") },
#endif
    };

    auto const [streamer_type, filename] = GENERATE(from_range(streamers));

    std::unique_ptr<MediaFileStreamer> streamer;
    switch (streamer_type)
    {
    case FFMPEGSTREAMER:
#if defined(ENABLE_FFMPEG)
        streamer = std::make_unique<FFmpegStreamer>(filename, output_fmt);
#endif
        break;
    case OPUSSTREAMER:
#if defined(ENABLE_OPUSTOOLS) && defined(ENABLE_OPUS)
        streamer = std::make_unique<OpusFileStreamer>(filename, output_fmt);
#endif
        break;
    case MFSTREAMER:
#if defined(ENABLE_MEDIAFOUNDATION)
        streamer = std::make_unique<MFStreamer>(filename, output_fmt);
#endif
        break;
    }
    constexpr uint32_t SEEK_OFFSET_TRIGGER_MSEC = 1000, SEEK_OFFSET_MSEC = 8000;
    constexpr uint32_t MEDIAFILE_DURATION_MSEC = 10000;
    std::queue<MediaFileProp> updates;
    std::promise<bool> done, seek;
    bool seeked = false;
    auto sig_done = done.get_future();
    auto sig_seek = seek.get_future();
    std::mutex mtx;
    streamer->RegisterStatusCallback([&](const MediaFileProp& mfp, MediaStreamStatus status) {
        std::scoped_lock lk(mtx);
        updates.push(mfp);
        REQUIRE(mfp.duration_ms > SEEK_OFFSET_TRIGGER_MSEC);
        REQUIRE(MEDIAFILE_DURATION_MSEC == Catch::Approx(mfp.duration_ms).margin(100));
        switch (status)
        {
        case MEDIASTREAM_PLAYING:
            if (mfp.elapsed_ms > SEEK_OFFSET_TRIGGER_MSEC && !seeked)
            {
                seek.set_value(true);
                seeked = true;
            }
            break;
        case MEDIASTREAM_FINISHED:
            done.set_value(true);
        default:
            break;
        }
        }, true);

    WavePCMFile wavfile;
    std::size_t outputsamples = 0;
    constexpr auto STREAM_SEEK_FILENAME = TTEXT("stream_seek.wav");
    REQUIRE(wavfile.NewFile(STREAM_SEEK_FILENAME, audio_output_fmt));
    streamer->RegisterAudioCallback([&](media::AudioFrame& audio_frame,
        msgblock_t /*mb_audio*/) {
            REQUIRE(audio_frame.inputfmt == audio_output_fmt);
            wavfile.AppendSamples(audio_frame.InputSamples().data(), audio_frame.input_samples);
            outputsamples += audio_frame.input_samples;
        }, true);

    REQUIRE(streamer->Open());
    REQUIRE(streamer->StartStream());

    REQUIRE(sig_seek.get());
    REQUIRE(streamer->SetOffset(SEEK_OFFSET_MSEC) >= SEEK_OFFSET_TRIGGER_MSEC);

    REQUIRE(sig_done.get());

    wavfile.Close();

    WavePCMFile wavfile2;
    REQUIRE(wavfile2.OpenFile(STREAM_SEEK_FILENAME, true));
    constexpr auto STREAM_DURATION_MSEC = SEEK_OFFSET_TRIGGER_MSEC + MEDIAFILE_DURATION_MSEC - SEEK_OFFSET_MSEC;
    REQUIRE(PCM16_DURATION_SAMPLES(STREAM_DURATION_MSEC, audio_output_fmt.samplerate) == Catch::Approx(outputsamples).margin(audio_output_fmt.samplerate * 1.5));
}

TEST_CASE("Test seek backward offset in media file")
{
    enum Streamer
    {
        FFMPEGSTREAMER,
        OPUSSTREAMER,
        MFSTREAMER,
    };
    const auto audio_output_fmt = media::AudioFormat(16000, 2);
    MediaStreamOutput output_fmt(audio_output_fmt, audio_output_fmt.samplerate * 0.04);

    static const std::vector<std::pair<Streamer, tstring>> streamers = {
#if defined(ENABLE_FFMPEG)
        { FFMPEGSTREAMER, TTEXT("testdata/Audio/test.wma") },
        { FFMPEGSTREAMER, TTEXT("testdata/Opus/giana.ogg") },
#endif
#if defined(ENABLE_OPUSTOOLS) && defined(ENABLE_OPUS)
        { OPUSSTREAMER, TTEXT("testdata/Opus/giana.ogg") },
#endif
#if defined(ENABLE_MEDIAFOUNDATION)
        { MFSTREAMER, TTEXT("testdata/Audio/test.wma") },
#endif
    };

    auto const [streamer_type, filename] = GENERATE(from_range(streamers));
    std::unique_ptr<MediaFileStreamer> streamer;
    switch (streamer_type)
    {
    case FFMPEGSTREAMER:
#if defined(ENABLE_FFMPEG)
        streamer = std::make_unique<FFmpegStreamer>(filename, output_fmt);
#endif
        break;
    case OPUSSTREAMER:
#if defined(ENABLE_OPUSTOOLS) && defined(ENABLE_OPUS)
        streamer = std::make_unique<OpusFileStreamer>(filename, output_fmt);
#endif
        break;
    case MFSTREAMER:
#if defined(ENABLE_MEDIAFOUNDATION)
        streamer = std::make_unique<MFStreamer>(filename, output_fmt);
#endif
        break;
    }

    constexpr uint32_t SEEK_OFFSET_TRIGGER_MSEC = 1000;
    constexpr uint32_t FORWARD_OFFSET_MSEC = 8000;
    constexpr uint32_t REWIND_OFFSET_MSEC = 3000;
    constexpr uint32_t MEDIAFILE_DURATION_MSEC = 10000;
    std::promise<bool> seek, forwarded, done;
    auto sig_seek = seek.get_future();
    auto sig_forwarded = forwarded.get_future();
    auto sig_done = done.get_future();
    bool seek_requested = false;
    bool forward_completed = false;
    std::mutex mtx;
    streamer->RegisterStatusCallback([&](const MediaFileProp& mfp, MediaStreamStatus status) {
        std::scoped_lock lk(mtx);
        REQUIRE(mfp.duration_ms > SEEK_OFFSET_TRIGGER_MSEC);
        REQUIRE(MEDIAFILE_DURATION_MSEC == Catch::Approx(mfp.duration_ms).margin(100));
        switch (status)
        {
        case MEDIASTREAM_PLAYING:
            if (mfp.elapsed_ms > SEEK_OFFSET_TRIGGER_MSEC && !seek_requested)
            {
                seek.set_value(true);
                seek_requested = true;
            }
            break;
        case MEDIASTREAM_STARTED:
            if (seek_requested && mfp.elapsed_ms >= FORWARD_OFFSET_MSEC && !forward_completed)
            {
                forwarded.set_value(true);
                forward_completed = true;
            }
            break;
        case MEDIASTREAM_FINISHED:
            done.set_value(true);
            break;
        default:
            break;
        }
    }, true);

    WavePCMFile wavfile;
    std::size_t outputsamples = 0;
    constexpr auto STREAM_SEEK_FILENAME = TTEXT("stream_seek.wav");
    REQUIRE(wavfile.NewFile(STREAM_SEEK_FILENAME, audio_output_fmt));
    streamer->RegisterAudioCallback([&](media::AudioFrame& audio_frame, msgblock_t /*mb_audio*/) {
        REQUIRE(audio_frame.inputfmt == audio_output_fmt);
        wavfile.AppendSamples(audio_frame.InputSamples().data(), audio_frame.input_samples);
        outputsamples += audio_frame.input_samples;
    }, true);

    REQUIRE(streamer->Open());
    REQUIRE(streamer->StartStream());
    REQUIRE(sig_seek.get());
    REQUIRE(streamer->SetOffset(FORWARD_OFFSET_MSEC) >= SEEK_OFFSET_TRIGGER_MSEC);
    REQUIRE(sig_forwarded.get());
    REQUIRE(streamer->SetOffset(REWIND_OFFSET_MSEC) >= SEEK_OFFSET_TRIGGER_MSEC);
    REQUIRE(sig_done.get());

    wavfile.Close();
    WavePCMFile wavfile2;
    REQUIRE(wavfile2.OpenFile(STREAM_SEEK_FILENAME, true));
    constexpr auto STREAM_DURATION_MSEC = SEEK_OFFSET_TRIGGER_MSEC + MEDIAFILE_DURATION_MSEC - REWIND_OFFSET_MSEC;
    REQUIRE(PCM16_DURATION_SAMPLES(STREAM_DURATION_MSEC, audio_output_fmt.samplerate) == Catch::Approx(outputsamples).margin(audio_output_fmt.samplerate * 1.5));
}

TEST_CASE("Test pause and resume media file stream")
{
    enum Streamer
    {
        FFMPEGSTREAMER,
        OPUSSTREAMER,
        MFSTREAMER,
    };
    const auto audio_output_fmt = media::AudioFormat(16000, 2);
    MediaStreamOutput output_fmt(audio_output_fmt, audio_output_fmt.samplerate * 0.04);

    static const std::vector<std::pair<Streamer, tstring>> streamers = {
#if defined(ENABLE_FFMPEG)
        { FFMPEGSTREAMER, TTEXT("testdata/Audio/test.wma") },
        { FFMPEGSTREAMER, TTEXT("testdata/Opus/giana.ogg") },
#endif
#if defined(ENABLE_OPUSTOOLS) && defined(ENABLE_OPUS)
        { OPUSSTREAMER, TTEXT("testdata/Opus/giana.ogg") },
#endif
#if defined(ENABLE_MEDIAFOUNDATION)
        { MFSTREAMER, TTEXT("testdata/Audio/test.wma") },
#endif
    };

    auto const [streamer_type, filename] = GENERATE(from_range(streamers));
    std::unique_ptr<MediaFileStreamer> streamer;
    switch (streamer_type)
    {
    case FFMPEGSTREAMER:
#if defined(ENABLE_FFMPEG)
        streamer = std::make_unique<FFmpegStreamer>(filename, output_fmt);
#endif
        break;
    case OPUSSTREAMER:
#if defined(ENABLE_OPUSTOOLS) && defined(ENABLE_OPUS)
        streamer = std::make_unique<OpusFileStreamer>(filename, output_fmt);
#endif
        break;
    case MFSTREAMER:
#if defined(ENABLE_MEDIAFOUNDATION)
        streamer = std::make_unique<MFStreamer>(filename, output_fmt);
#endif
        break;
    }

    constexpr uint32_t PAUSE_TRIGGER_MSEC = 1000;
    constexpr uint32_t MEDIAFILE_DURATION_MSEC = 10000;
    std::promise<bool> play_trigger, paused, resumed, done;
    auto sig_play_trigger = play_trigger.get_future();
    auto sig_paused = paused.get_future();
    auto sig_resumed = resumed.get_future();
    auto sig_done = done.get_future();
    bool play_trigger_seen = false;
    bool pause_seen = false;
    bool resume_seen = false;
    std::mutex mtx;
    streamer->RegisterStatusCallback([&](const MediaFileProp& mfp, MediaStreamStatus status) {
        std::scoped_lock lk(mtx);
        REQUIRE(mfp.duration_ms > PAUSE_TRIGGER_MSEC);
        REQUIRE(MEDIAFILE_DURATION_MSEC == Catch::Approx(mfp.duration_ms).margin(100));
        switch (status)
        {
        case MEDIASTREAM_PLAYING:
            if (mfp.elapsed_ms > PAUSE_TRIGGER_MSEC && !play_trigger_seen)
            {
                play_trigger.set_value(true);
                play_trigger_seen = true;
            }
            break;
        case MEDIASTREAM_PAUSED:
            pause_seen = true;
            paused.set_value(true);
            break;
        case MEDIASTREAM_STARTED:
            if (pause_seen && !resume_seen)
            {
                resumed.set_value(true);
                resume_seen = true;
            }
            break;
        case MEDIASTREAM_FINISHED:
            done.set_value(true);
            break;
        default:
            break;
        }
    }, true);

    WavePCMFile wavfile;
    std::size_t outputsamples = 0;
    constexpr auto STREAM_PAUSE_FILENAME = TTEXT("stream_pause.wav");
    REQUIRE(wavfile.NewFile(STREAM_PAUSE_FILENAME, audio_output_fmt));
    streamer->RegisterAudioCallback([&](media::AudioFrame& audio_frame, msgblock_t /*mb_audio*/) {
        REQUIRE(audio_frame.inputfmt == audio_output_fmt);
        wavfile.AppendSamples(audio_frame.InputSamples().data(), audio_frame.input_samples);
        outputsamples += audio_frame.input_samples;
    }, true);

    REQUIRE(streamer->Open());
    REQUIRE(streamer->StartStream());
    REQUIRE(sig_play_trigger.get());
    REQUIRE(streamer->Pause());
    REQUIRE(sig_paused.get());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    REQUIRE(streamer->StartStream());
    REQUIRE(sig_resumed.get());
    REQUIRE(sig_done.get());

    wavfile.Close();
    WavePCMFile wavfile2;
    REQUIRE(wavfile2.OpenFile(STREAM_PAUSE_FILENAME, true));
    REQUIRE(PCM16_DURATION_SAMPLES(MEDIAFILE_DURATION_MSEC, audio_output_fmt.samplerate) == Catch::Approx(outputsamples).margin(audio_output_fmt.samplerate * 1.5));
}

TEST_CASE("MsgQueue test")
{
    MsgQueue msgs(2048);
    msgblock_t mb = std::make_unique<MsgBlock>(128);
    std::array<char, 64> buf = {"this is a loooong message"};
    mb->Copy(buf.data(), buf.size());
    REQUIRE(msgs.Put(std::move(mb)));
    REQUIRE(msgs.LengthQueued() == buf.size());
    auto *head = msgs.PeekHead();
    constexpr auto READLEN = 10;
    head->RdPtr(READLEN);
    REQUIRE(msgs.Get(mb));
    REQUIRE(msgs.Size() == 0);
    REQUIRE(msgs.LengthQueued() == 0);

    REQUIRE(msgs.Put(std::move(mb)));
    head = msgs.PeekHead();
    head->RdPtr(READLEN);
    REQUIRE(msgs.LengthQueued() == buf.size() - READLEN - READLEN);

    auto mkblock = [](std::string const& s) {
        auto b = std::make_unique<MsgBlock>(64);
        b->Copy(s.c_str(), s.size() + 1); // include NUL
        return b;
    };
    auto getstr = [](const msgblock_t& m) { return std::string(m->Data(), m->Length() - 1); };

    // empty queue
    {
        MsgQueue q;
        REQUIRE(q.GetCapacity() == 0); // default: unlimited
        REQUIRE(q.Size() == 0);
        REQUIRE(q.BytesQueued() == 0);
        REQUIRE(q.LengthQueued() == 0);
        REQUIRE(q.PeekHead() == nullptr);
        msgblock_t m;
        REQUIRE(!q.Get(m, std::chrono::milliseconds(0))); // zero timeout never blocks
        REQUIRE(!q.Get(m, std::chrono::milliseconds(20))); // times out on empty queue
    }

    // BytesQueued() counts Capacity(), LengthQueued() counts unread Length()
    {
        MsgQueue q;
        auto b = std::make_unique<MsgBlock>(128);
        std::string const s = "hello";
        REQUIRE(b->Copy(s.c_str(), s.size() + 1) == 0);
        REQUIRE(q.Put(std::move(b)));
        REQUIRE(q.BytesQueued() == 128);
        REQUIRE(q.LengthQueued() == s.size() + 1);
    }

    // water mark: constructor argument, Set/GetWaterMark, exact boundary, 0 = unlimited
    {
        MsgQueue q(256);
        REQUIRE(q.GetCapacity() == 256);
        REQUIRE(q.Put(std::make_unique<MsgBlock>(128)));  // 0 + 128 <= 256
        REQUIRE(q.BytesQueued() == 128);
        REQUIRE(q.Put(std::make_unique<MsgBlock>(128)));  // 128 + 128 <= 256
        REQUIRE(q.BytesQueued() == 256);
        REQUIRE(!q.Put(std::make_unique<MsgBlock>(128))); // 256 + 128 > 256
        REQUIRE(!q.Put(std::make_unique<MsgBlock>(1)));   // 256 + 1 > 256
        q.SetCapacity(257);
        REQUIRE(q.GetCapacity() == 257);
        REQUIRE(q.Put(std::make_unique<MsgBlock>(1)));    // 256 + 1 <= 257
        REQUIRE(q.BytesQueued() == 257);
        msgblock_t m;
        REQUIRE(q.Get(m, std::chrono::milliseconds(0)));  // drain one 128-byte block
        REQUIRE(q.BytesQueued() == 129);
        REQUIRE(q.Put(std::make_unique<MsgBlock>(128)));  // room again: 129 + 128 <= 257
        q.SetCapacity(0); // unlimited
        REQUIRE(q.Put(std::make_unique<MsgBlock>(1024)));
        REQUIRE(q.BytesQueued() == 129 + 128 + 1024);
    }

    // FIFO order and PutFront() inserts at the head
    {
        MsgQueue q;
        REQUIRE(q.Put(mkblock("first")));
        REQUIRE(q.Put(mkblock("second")));
        REQUIRE(q.PutFront(mkblock("front")));
        REQUIRE(q.Size() == 3);
        msgblock_t m;
        REQUIRE(q.Get(m, std::chrono::milliseconds(0)));
        REQUIRE(getstr(m) == "front");
        REQUIRE(q.Get(m, std::chrono::milliseconds(0)));
        REQUIRE(getstr(m) == "first");
        REQUIRE(q.Get(m, std::chrono::milliseconds(0)));
        REQUIRE(getstr(m) == "second");
        REQUIRE(!q.Get(m, std::chrono::milliseconds(0)));
        REQUIRE(q.Size() == 0);
    }

    // PeekHead() inspects the head block without removing it
    {
        MsgQueue q;
        REQUIRE(q.Put(mkblock("x")));
        REQUIRE(q.Put(mkblock("y")));
        auto* headblock = q.PeekHead();
        REQUIRE(headblock != nullptr);
        REQUIRE(std::string(headblock->Data()) == "x");
        REQUIRE(q.PeekHead() == headblock); // stable until next Get/Close
        REQUIRE(q.Size() == 2); // not removed
    }

    // Flush() removes and returns all queued blocks
    {
        MsgQueue q;
        q.Put(mkblock("a"));
        q.Put(mkblock("b"));
        q.Put(mkblock("c"));
        auto removed = q.Flush();
        REQUIRE(removed.size() == 3);
        REQUIRE(q.Size() == 0);
        REQUIRE(q.BytesQueued() == 0);
        REQUIRE(q.LengthQueued() == 0);
        msgblock_t m;
        REQUIRE(!q.Get(m, std::chrono::milliseconds(0)));
    }

    // Get() with max timeout blocks until another thread Puts
    {
        MsgQueue q;
        std::atomic<bool> got{false};
        std::atomic<bool> has_value{false};
        std::thread waiter([&] {
            msgblock_t m;
            if (q.Get(m)) // blocks with max() timeout
            {
                got = true;
                has_value = (m != nullptr && getstr(m) == "wake");
            }
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        REQUIRE(!got.load()); // still blocked on empty queue
        REQUIRE(q.Put(mkblock("wake")));
        waiter.join();
        REQUIRE(got.load());
        REQUIRE(has_value.load());
    }

    // Close() rejects Put/PutFront, wakes up a blocked Get(), discards queued blocks;
    // Activate() reopens the queue
    {
        MsgQueue q;
        std::atomic<bool> get_result{true};
        std::thread waiter([&] {
            msgblock_t m;
            get_result = q.Get(m); // blocks with max() timeout
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        q.Close(); // wakes up the blocked Get()
        waiter.join();
        REQUIRE(!get_result.load()); // closed and empty => false
        REQUIRE(!q.Put(mkblock("a")));
        REQUIRE(!q.PutFront(mkblock("b")));
        msgblock_t m;
        REQUIRE(!q.Get(m, std::chrono::milliseconds(0))); // closed+empty => immediate false

        q.Activate(); // reopen
        REQUIRE(q.Put(mkblock("d")));
        REQUIRE(q.Get(m, std::chrono::milliseconds(0)));
        REQUIRE(getstr(m) == "d");

        q.Put(mkblock("e"));
        q.Put(mkblock("f"));
        REQUIRE(q.Size() == 2);
        q.Close(); // discards the queued blocks
        REQUIRE(q.Size() == 0);
        REQUIRE(q.BytesQueued() == 0);
        REQUIRE(q.LengthQueued() == 0);
    }

    // multiple producers, single consumer
    {
        MsgQueue q; // water mark 0 => unlimited
        constexpr int PRODUCERS = 4;
        constexpr int PER_PRODUCER = 250;
        constexpr int TOTAL = PRODUCERS * PER_PRODUCER;
        std::atomic<int> put_failures{0};
        std::vector<std::thread> producers;
        producers.reserve(PRODUCERS);
        for (int p = 0; p < PRODUCERS; ++p)
            producers.emplace_back([&, p] {
                for (int i = 0; i < PER_PRODUCER; ++i)
                {
                    auto b = std::make_unique<MsgBlock>(sizeof(int));
                    int const v = (p * PER_PRODUCER) + i + 1;
                    std::memcpy(b->Data(), &v, sizeof(v));
                    if (!q.Put(std::move(b)))
                        ++put_failures;
                }
            });
        for (auto& t : producers)
            t.join();
        REQUIRE(put_failures.load() == 0);
        REQUIRE(q.Size() == static_cast<size_t>(TOTAL));
        REQUIRE(q.BytesQueued() == TOTAL * sizeof(int));
        long long sum = 0;
        int count = 0;
        msgblock_t m;
        while (q.Get(m, std::chrono::milliseconds(0)))
        {
            int v = 0;
            std::memcpy(&v, m->Data(), sizeof(v));
            sum += v;
            ++count;
        }
        REQUIRE(count == TOTAL);
        REQUIRE(sum == static_cast<long long>(TOTAL) * (TOTAL + 1) / 2); // values 1..TOTAL
        REQUIRE(q.Size() == 0);
        REQUIRE(q.LengthQueued() == 0);
    }

    // MsgBlock read/write pointer semantics and clamping
    {
        MsgBlock b(16);
        REQUIRE(b.Capacity() == 16);
        REQUIRE(b.Length() == 0);
        std::string const s = "0123456789"; // 10 chars + NUL = 11 bytes
        REQUIRE(b.Copy(s.c_str(), s.size() + 1) == 0);
        REQUIRE(b.Length() == 11);
        REQUIRE(b.Copy(s.c_str(), 6) == -1); // only 5 bytes free
        REQUIRE(b.Length() == 11);           // failed Copy() doesn't advance wr_ptr
        b.RdPtr(4);
        REQUIRE(b.Length() == 7);
        REQUIRE(std::string(b.RdPtr(), 6) == "456789");
        b.RdPtr(100); // clamps to wr_ptr
        REQUIRE(b.Length() == 0);
        b.WrPtr(5); // 5 == capacity
        REQUIRE(b.Length() == 5);
        b.Length(5);
        REQUIRE(b.Length() == 5);
        b.Length(100); // clamps to capacity
        REQUIRE(b.Length() == 5);
    }
}

TEST_CASE("PulseAudioMonoFallbackToStereo", "[sound]")
{
    soundsystem::DeviceInfo pulse_stereo;
    pulse_stereo.soundsystem = soundsystem::SOUND_API_PULSEAUDIO;
    pulse_stereo.max_output_channels = 6;
    pulse_stereo.default_samplerate = 48000;
    pulse_stereo.output_samplerates.insert(48000);
    pulse_stereo.output_channels.insert(2);
    pulse_stereo.output_channels.insert(6);

    // Mono should not be treated as natively supported when stereo+ is advertised
    REQUIRE_FALSE(pulse_stereo.SupportsOutputFormat(1, 48000));
    REQUIRE(pulse_stereo.SupportsOutputFormat(2, 48000));
    // Must prefer stereo (2) over max channel count (6) when mono is absent
    REQUIRE(pulse_stereo.GetSupportedOutputChannels(1) == 2);

    // Genuine mono-only output device still falls back to mono when stereo requested
    soundsystem::DeviceInfo mono_only;
    mono_only.output_channels.insert(1);
    REQUIRE(mono_only.GetSupportedOutputChannels(2) == 1);

#if !defined(ENABLE_DMORESAMPLER) && (defined(ENABLE_FFMPEG) || defined(ENABLE_SPEEXDSP))
    constexpr int SAMPLERATE = 48000;
    constexpr int FRAMESIZE = 480;
    auto resampler = MakeAudioResampler(media::AudioFormat(SAMPLERATE, 1),
                                        media::AudioFormat(SAMPLERATE, 2),
                                        FRAMESIZE);
    REQUIRE(resampler != nullptr);

    std::vector<short> mono_in(FRAMESIZE, 4000);
    std::vector<short> stereo_out(static_cast<size_t>(FRAMESIZE) * 2, 0);
    // Warm up resampler (FIR filters may delay first samples slightly)
    for (int iter = 0; iter < 3; ++iter)
    {
        int const out_frames = resampler->Resample(mono_in.data(), stereo_out.data());
        REQUIRE(out_frames > 0);
    }

    int left_nonzero = 0;
    int right_nonzero = 0;
    for (int i = 0; i < FRAMESIZE; ++i)
    {
        if (stereo_out[static_cast<size_t>(i) * 2] > 1000)
            ++left_nonzero;
        if (stereo_out[static_cast<size_t>(i) * 2 + 1] > 1000)
            ++right_nonzero;
    }
    REQUIRE(left_nonzero > FRAMESIZE / 2);
    REQUIRE(right_nonzero > FRAMESIZE / 2);
#endif
}
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers,non-pod-global-static,readability-function-cognitive-complexity)
