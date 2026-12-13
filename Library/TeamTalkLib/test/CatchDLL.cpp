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

#include <catch2/catch_test_macros.hpp>

#include "CatchUtil.h"
#include "TTUnitTest.h"
#include "codec/WaveFile.h"

#if defined(ENABLE_OGG)
#include "codec/OggFileIO.h"
#endif

#include <ace/SOCK_Acceptor.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <system_error>
#include <thread>
#include <utility>

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)

TEST_CASE( "Init TT", "" )
{
    TTInstance* ttinst = nullptr;
    REQUIRE( (ttinst = TT_InitTeamTalkPoll()) );
    REQUIRE( TT_CloseTeamTalk(ttinst) );
}

#if defined(ENABLE_OPUS)
TEST_CASE( "Record mux")
{
    std::vector<TTInstPtr> clients(2);
    for (size_t i=0;i<clients.size();++i)
    {
        REQUIRE((clients[i] = InitTeamTalk()));
        REQUIRE(InitSound(clients[i], SHARED_INPUT));
        REQUIRE(Connect(clients[i]));
        REQUIRE(Login(clients[i], TTEXT("MyNickname")));

        if (i == 0)
        {
            AudioCodec audiocodec = {};
            audiocodec.nCodec = OPUS_CODEC;
            audiocodec.opus.nApplication = OPUS_APPLICATION_VOIP;
            audiocodec.opus.nTxIntervalMSec = 240;
#if defined(OPUS_FRAMESIZE_120_MS)
            audiocodec.opus.nFrameSizeMSec = 120;
#else
            audiocodec.opus.nFrameSizeMSec = 40;
#endif
            audiocodec.opus.nBitRate = OPUS_MIN_BITRATE;
            audiocodec.opus.nChannels = 2;
            audiocodec.opus.nComplexity = 10;
            audiocodec.opus.nSampleRate= 48000;
            audiocodec.opus.bDTX = 1;
            audiocodec.opus.bFEC = 1;
            audiocodec.opus.bVBR = 0;
            audiocodec.opus.bVBRConstraint = 0;

            Channel const chan = MakeChannel(clients[i], TTEXT("foo"), TT_GetRootChannelID(clients[i]), audiocodec);
            REQUIRE(WaitForCmdSuccess(clients[i], TT_DoJoinChannel(clients[i], &chan)));
        }
        else
        {
            REQUIRE(WaitForCmdSuccess(clients[i], TT_DoJoinChannelByID(clients[i], TT_GetMyChannelID(clients[0]), TTEXT(""))));
        }
    }

    Channel chan;
    REQUIRE(TT_GetChannel(clients[1], TT_GetMyChannelID(clients[1]), &chan));

    REQUIRE(TT_EnableVoiceTransmission(clients[0], true));
    WaitForEvent(clients[0], CLIENTEVENT_NONE, 100);
    REQUIRE(TT_EnableVoiceTransmission(clients[0], false));

    REQUIRE(TT_StartRecordingMuxedAudioFile(clients[1], &chan.audiocodec, TTEXT("MyMuxFile.wav"), AFF_WAVE_FORMAT));

    REQUIRE(TT_DBG_SetSoundInputTone(clients[0], STREAMTYPE_VOICE, 500));
    REQUIRE(TT_EnableVoiceTransmission(clients[0], true));
    WaitForEvent(clients[0], CLIENTEVENT_NONE, 2500);
    REQUIRE(TT_EnableVoiceTransmission(clients[0], false));

    REQUIRE(TT_DBG_SetSoundInputTone(clients[1], STREAMTYPE_VOICE, 600));
    REQUIRE(TT_EnableVoiceTransmission(clients[1], true));
    WaitForEvent(clients[1], CLIENTEVENT_NONE, 2500);
    REQUIRE(TT_EnableVoiceTransmission(clients[1], false));

    WaitForEvent(clients[1], CLIENTEVENT_NONE, 10000);

    REQUIRE(TT_StopRecordingMuxedAudioFile(clients[1]));
}
#endif

#if defined(ENABLE_OPUS)
TEST_CASE( "Last voice packet" )
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient, SHARED_INPUT));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));

    REQUIRE(InitSound(rxclient, SHARED_INPUT));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));

    AudioCodec audiocodec = {};
    audiocodec.nCodec = OPUS_CODEC;
    audiocodec.opus.nApplication = OPUS_APPLICATION_VOIP;
    audiocodec.opus.nTxIntervalMSec = 240;
#if defined(OPUS_FRAMESIZE_120_MS)
    audiocodec.opus.nFrameSizeMSec = 120;
#else
    audiocodec.opus.nFrameSizeMSec = 60;
#endif
    audiocodec.opus.nBitRate = OPUS_MIN_BITRATE;
    audiocodec.opus.nChannels = 2;
    audiocodec.opus.nComplexity = 10;
    audiocodec.opus.nSampleRate= 48000;
    audiocodec.opus.bDTX = 1;
    audiocodec.opus.bFEC = 1;
    audiocodec.opus.bVBR = 0;
    audiocodec.opus.bVBRConstraint = 0;

    Channel const chan = MakeChannel(txclient, TTEXT("foo"), TT_GetRootChannelID(txclient), audiocodec);
    REQUIRE(WaitForCmdSuccess(txclient, TT_DoJoinChannel(txclient, &chan)));

    REQUIRE(WaitForCmdSuccess(rxclient, TT_DoJoinChannelByID(rxclient, TT_GetMyChannelID(txclient), TTEXT(""))));

    REQUIRE(TT_DBG_SetSoundInputTone(txclient, STREAMTYPE_VOICE, 600));

    REQUIRE(TT_EnableVoiceTransmission(txclient, true));
    WaitForEvent(txclient, CLIENTEVENT_NONE, static_cast<int>((audiocodec.opus.nTxIntervalMSec * 5) + (audiocodec.opus.nTxIntervalMSec * .5)));
    REQUIRE(TT_EnableVoiceTransmission(txclient, false));

    auto voicestop = [&](TTMessage msg)
    {
        return msg.nClientEvent == CLIENTEVENT_USER_STATECHANGE &&
               msg.user.nUserID == TT_GetMyUserID(txclient) &&
               (msg.user.uUserState & USERSTATE_VOICE) == 0;
    };

    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE, voicestop));
    //WaitForEvent(txclient, CLIENTEVENT_NONE, nullptr, audiocodec.opus.nTxIntervalMSec * 2);

    std::error_code ec;
    std::filesystem::path const curdir = std::filesystem::current_path(ec);
    REQUIRE(TT_SetUserMediaStorageDir(rxclient, TT_GetMyUserID(txclient), curdir.c_str(), TTEXT(""), AFF_WAVE_FORMAT));

    REQUIRE(TT_DBG_SetSoundInputTone(txclient, STREAMTYPE_VOICE, 0));
    REQUIRE(TT_EnableVoiceTransmission(txclient, true));
    WaitForEvent(txclient, CLIENTEVENT_NONE, 1000);
    REQUIRE(TT_EnableVoiceTransmission(txclient, false));
}
#endif

TEST_CASE( "AudioMuxerToFile" )
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    Channel chan;
    REQUIRE(TT_GetChannel(rxclient, TT_GetMyChannelID(rxclient), &chan));
    REQUIRE(TT_StartRecordingMuxedAudioFile(rxclient, &chan.audiocodec, TTEXT("MyMuxFile.wav"), AFF_WAVE_FORMAT));

    REQUIRE(TT_DBG_SetSoundInputTone(txclient, STREAMTYPE_VOICE, 500));
    REQUIRE(TT_EnableVoiceTransmission(txclient, true));
    WaitForEvent(txclient, CLIENTEVENT_NONE, 2000);
    REQUIRE(TT_EnableVoiceTransmission(txclient, false));

    // This tone is not being stored in 'MyMuxFile.wav' because the
    // audio block will bypass the audio encoder.
    REQUIRE(TT_DBG_SetSoundInputTone(rxclient, STREAMTYPE_VOICE, 600));
    REQUIRE(TT_EnableVoiceTransmission(rxclient, true));
    WaitForEvent(rxclient, CLIENTEVENT_NONE, 2000);
    REQUIRE(TT_EnableVoiceTransmission(rxclient, false));

    REQUIRE(TT_EnableVoiceTransmission(txclient, true));
    WaitForEvent(txclient, CLIENTEVENT_NONE, 2000);
    REQUIRE(TT_EnableVoiceTransmission(txclient, false));

    REQUIRE(TT_EnableVoiceTransmission(rxclient, true));
    WaitForEvent(rxclient, CLIENTEVENT_NONE, 2000);
    REQUIRE(TT_EnableVoiceTransmission(rxclient, false));

    REQUIRE(TT_EnableVoiceTransmission(txclient, true));
    WaitForEvent(txclient, CLIENTEVENT_NONE, 2000);
    REQUIRE(WaitForCmdSuccess(rxclient, TT_DoUnsubscribe(rxclient, TT_GetMyUserID(txclient), SUBSCRIBE_VOICE)));

    WaitForEvent(txclient, CLIENTEVENT_NONE, 2000);

    REQUIRE(WaitForCmdSuccess(rxclient, TT_DoSubscribe(rxclient, TT_GetMyUserID(txclient), SUBSCRIBE_VOICE)));

    REQUIRE(TT_EnableVoiceTransmission(rxclient, true));
    WaitForEvent(txclient, CLIENTEVENT_NONE, 2000);

    REQUIRE(TT_CloseSoundInputDevice(rxclient));
    REQUIRE(TT_EnableVoiceTransmission(txclient, true));
    WaitForEvent(txclient, CLIENTEVENT_NONE, 2000);
    REQUIRE(TT_EnableVoiceTransmission(txclient, false));

    REQUIRE(TT_StopRecordingMuxedAudioFile(rxclient));
}

TEST_CASE("AudioMuxerAndUserStorageIgnoreOutputMute")
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));
    int const txuserid = TT_GetMyUserID(txclient);

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    REQUIRE(TT_SetSoundOutputMute(rxclient, TRUE));

    std::error_code ec;
    std::filesystem::path const curdir = std::filesystem::current_path(ec);
    std::filesystem::path const muxfile = curdir / TTEXT("MyMutedMuxFile.wav");
    std::filesystem::path const storagedir = curdir / TTEXT("muted_user_storage");
    std::filesystem::remove(muxfile, ec);
    std::filesystem::remove_all(storagedir, ec);
    std::filesystem::create_directories(storagedir, ec);
    REQUIRE(!ec);
    REQUIRE(std::filesystem::is_directory(storagedir, ec));

    Channel chan;
    REQUIRE(TT_GetChannel(rxclient, TT_GetMyChannelID(rxclient), &chan));
    REQUIRE(TT_StartRecordingMuxedAudioFile(rxclient, &chan.audiocodec, muxfile.c_str(), AFF_WAVE_FORMAT));
    REQUIRE(TT_SetUserMediaStorageDir(rxclient, txuserid, storagedir.c_str(), TTEXT(""), AFF_WAVE_FORMAT));

    REQUIRE(TT_DBG_SetSoundInputTone(txclient, STREAMTYPE_VOICE, 500));
    REQUIRE(TT_EnableVoiceTransmission(txclient, TRUE));

    TTMessage msg = {};
    REQUIRE(WaitForEvent(
        rxclient,
        CLIENTEVENT_USER_STATECHANGE,
        [&](TTMessage ev) {
            return ev.user.nUserID == txuserid && (ev.user.uUserState & USERSTATE_VOICE) == USERSTATE_VOICE;
        },
        &msg));
    WaitForEvent(rxclient, CLIENTEVENT_NONE, 2000);
    REQUIRE(TT_EnableVoiceTransmission(txclient, FALSE));

    TTMessage finishedmsg = {};
    REQUIRE(WaitForEvent(
        rxclient,
        CLIENTEVENT_USER_RECORD_MEDIAFILE,
        [&](TTMessage ev) {
            return ev.nSource == txuserid && ev.mediafileinfo.nStatus == MFS_FINISHED;
        },
        &finishedmsg,
        15000));

    REQUIRE(TT_StopRecordingMuxedAudioFile(rxclient));

    auto assertNotSilentWav = [](const tstring& wavpath)
    {
        WavePCMFile wav;
        REQUIRE(wav.OpenFile(wavpath, true));
        REQUIRE(wav.GetChannels() > 0);
        std::array<short, 1024> buf{};
        long long total_samples = 0;
        long long non_zero_samples = 0;
        int max_abs = 0;
        int nread = 0;
        while ((nread = wav.ReadSamples(buf.data(), static_cast<int>(buf.size()) / wav.GetChannels())) > 0)
        {
            int const count = nread * wav.GetChannels();
            total_samples += count;
            for (int i = 0; i < count; ++i)
            {
                int const v = std::abs(static_cast<int>(buf[i]));
                if (v > 0)
                    ++non_zero_samples;
                max_abs = std::max(v, max_abs);
            }
        }
        REQUIRE(total_samples > 0);
        REQUIRE(non_zero_samples > 0);
        REQUIRE(max_abs > 100);
    };

    assertNotSilentWav(muxfile.native());
    assertNotSilentWav(tstring(finishedmsg.mediafileinfo.szFileName));

    std::filesystem::remove(muxfile, ec);
    std::filesystem::remove_all(storagedir, ec);
}

static int GetAudioBlockSamplesSum(TTInstance* ttinst, int userid, StreamTypes sts)
{
    TTMessage msg;
    REQUIRE(WaitForEvent(ttinst, CLIENTEVENT_USER_AUDIOBLOCK, msg));
    auto *ab = TT_AcquireUserAudioBlock(ttinst, sts, userid);
    REQUIRE(ab);
    auto* audiobuf = reinterpret_cast<short*>(ab->lpRawAudio);
    uint32_t sum_samples = 0;
    for (int i=0;i<ab->nSamples * ab->nChannels;i++)
        sum_samples += std::abs(audiobuf[i]);
    sum_samples = sum_samples / ab->nChannels;
    REQUIRE(TT_ReleaseUserAudioBlock(ttinst, ab));

    // std::cout << "Sum samples: " << sum_samples << std::endl;

    return sum_samples;
};

TEST_CASE( "AudioMuxerSimple" )
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE, TRUE));

    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_AUDIOBLOCK));

    REQUIRE(WaitForCmdComplete(rxclient, TT_DoLeaveChannel(rxclient)));

    REQUIRE(JoinRoot(rxclient));

    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_AUDIOBLOCK));
}

TEST_CASE( "AudioMuxerNoInputDevice" )
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    REQUIRE(InitSound(rxclient, DEFAULT, SOUNDDEVICEID_IGNORE));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE, TRUE));

    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_AUDIOBLOCK));
    auto *ab = TT_AcquireUserAudioBlock(rxclient, STREAMTYPE_VOICE, TT_MUXED_USERID);
    REQUIRE(ab != nullptr);
    REQUIRE(TT_ReleaseUserAudioBlock(rxclient, ab));

    int const sum = GetAudioBlockSamplesSum(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE);
    REQUIRE(sum == 0);

    REQUIRE(TT_DBG_SetSoundInputTone(txclient, STREAMTYPE_VOICE, 500));
    REQUIRE(TT_EnableVoiceTransmission(txclient, TRUE));

    int retries = 100;
    while (((retries--) != 0) && GetAudioBlockSamplesSum(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE) == 0);
    REQUIRE(retries > 0);
}

TEST_CASE("AudioMuxerSoundInputDisabled")
{
    auto ttclient = InitTeamTalk();

    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient")));
    REQUIRE(InitSound(ttclient));
    REQUIRE(JoinRoot(ttclient));

    REQUIRE(TT_CloseSoundInputDevice(ttclient));
    REQUIRE(TT_EnableAudioBlockEvent(ttclient, TT_MUXED_USERID, STREAMTYPE_VOICE, TRUE));

    int n_blocks = 10;
    do
    {
        TTMessage msg;
        REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_USER_AUDIOBLOCK, msg));
        REQUIRE(msg.nSource == TT_MUXED_USERID);
        AudioBlock* ab = TT_AcquireUserAudioBlock(ttclient, STREAMTYPE_VOICE, TT_MUXED_USERID);
        REQUIRE(ab);
        REQUIRE(ab->nSamples>0);
        REQUIRE(TT_ReleaseUserAudioBlock(ttclient, ab));
    } while ((n_blocks--) != 0);
}

TEST_CASE( "AudioMuxerUserEvent" )
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    REQUIRE(InitSound(rxclient, DEFAULT, SOUNDDEVICEID_IGNORE, SOUNDDEVICEID_DEFAULT));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE, TRUE));
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_AUDIOBLOCK));
    REQUIRE(TT_EnableVoiceTransmission(txclient, true));
    auto voicestart = [&](TTMessage msg)
    {
        return msg.nClientEvent == CLIENTEVENT_USER_STATECHANGE &&
               msg.user.nUserID == TT_GetMyUserID(txclient) &&
               (msg.user.uUserState & USERSTATE_VOICE) == USERSTATE_VOICE;
    };
    auto voicestop = [&](TTMessage msg)
    {
        return msg.nClientEvent == CLIENTEVENT_USER_STATECHANGE &&
               msg.user.nUserID == TT_GetMyUserID(txclient) &&
               (msg.user.uUserState & USERSTATE_VOICE) == USERSTATE_NONE;
    };

    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE, voicestart));
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_AUDIOBLOCK));
    REQUIRE(TT_EnableVoiceTransmission(txclient, false));
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE, voicestop));
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_AUDIOBLOCK));
}

TEST_CASE( "AudioMuxerVolumeControl" )
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));
    REQUIRE(TT_DBG_SetSoundInputTone(txclient, STREAMTYPE_VOICE, 500));
    int const txuserid = TT_GetMyUserID(txclient);

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    REQUIRE(TT_EnableVoiceTransmission(txclient, true));

    TTMessage msg;

    // calc default volume level of muxed audio block
    REQUIRE((WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE, msg) && (msg.user.uUserState & USERSTATE_VOICE) == USERSTATE_VOICE));
    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE, TRUE));

    uint32_t sum_nogain = 0;
    sum_nogain = GetAudioBlockSamplesSum(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE);

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE, FALSE));
    WaitForEvent(rxclient, CLIENTEVENT_NONE, 0);
    REQUIRE(TT_AcquireUserAudioBlock(rxclient,STREAMTYPE_VOICE, TT_MUXED_USERID) == nullptr);

    // double volume level of user
    User user;
    REQUIRE(TT_GetUser(rxclient, txuserid, &user));
    REQUIRE(TT_SetUserVolume(rxclient, txuserid, STREAMTYPE_VOICE, user.nVolumeVoice * 2));

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE, TRUE));

    int retries = 5;
    uint32_t sum_gain = 0;
    do
    {
        sum_gain = GetAudioBlockSamplesSum(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE);
    }
    while (sum_gain <= sum_nogain * 1.9 && (retries != 0));

    // volume level of muxed audio should now have doubled (roughly due to tone offset)
    REQUIRE(sum_gain > sum_nogain * 1.9);

    // reset
    REQUIRE(TT_SetUserVolume(rxclient, txuserid, STREAMTYPE_VOICE, SOUND_VOLUME_DEFAULT));
    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE, FALSE));
    WaitForEvent(rxclient, CLIENTEVENT_NONE, 0);

    // volume level of muxed audio when changing master volume
    REQUIRE(TT_SetSoundOutputVolume(rxclient, SOUND_VOLUME_DEFAULT * 2));

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE, TRUE));

    retries = 5;
    do
    {
        sum_gain = GetAudioBlockSamplesSum(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE);
    }
    while (sum_gain <= sum_nogain * 1.9 && ((retries--) != 0));

    // volume level of muxed audio should now have doubled (roughly due to tone offset)
    REQUIRE(sum_gain > sum_nogain * 1.9);

    // reset
    REQUIRE(TT_SetSoundOutputVolume(rxclient, SOUND_VOLUME_DEFAULT));
    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_MUXED_USERID, STREAMTYPE_VOICE, FALSE));
    WaitForEvent(rxclient, CLIENTEVENT_NONE, 0);

    // calc default volume leve of single stream audioblock
    REQUIRE(TT_EnableAudioBlockEvent(rxclient, txuserid, STREAMTYPE_VOICE, TRUE));

    for (int i=0;i<2;++i)
        sum_nogain = GetAudioBlockSamplesSum(rxclient, txuserid, STREAMTYPE_VOICE);

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, txuserid, STREAMTYPE_VOICE, FALSE));
    WaitForEvent(rxclient, CLIENTEVENT_NONE, 0);

    // double volume level
    REQUIRE(TT_SetUserVolume(rxclient, txuserid, STREAMTYPE_VOICE, user.nVolumeVoice * 2));

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, txuserid, STREAMTYPE_VOICE, TRUE));

    retries = 5;
    do
    {
        sum_gain = GetAudioBlockSamplesSum(rxclient, txuserid, STREAMTYPE_VOICE);
    }
    while (sum_gain <= sum_nogain * 1.9 && ((retries--) != 0));

    // volume level of muxed audio should now have doubled (roughly due to tone offset)
    REQUIRE(sum_gain > sum_nogain * 1.9);

    // reset
    REQUIRE(TT_SetUserVolume(rxclient, txuserid, STREAMTYPE_VOICE, SOUND_VOLUME_DEFAULT));
    REQUIRE(TT_EnableAudioBlockEvent(rxclient, txuserid, STREAMTYPE_VOICE, FALSE));
    WaitForEvent(rxclient, CLIENTEVENT_NONE, 0);

    // test master mute
    REQUIRE(TT_SetSoundOutputMute(rxclient, true));

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, txuserid, STREAMTYPE_VOICE, TRUE));

    retries = 5;
    do
    {
        sum_gain = GetAudioBlockSamplesSum(rxclient, txuserid, STREAMTYPE_VOICE);
    }
    while (sum_gain != 0 && ((retries--) != 0));

    // mute master gives 0 sum
    REQUIRE(sum_gain == 0);

    REQUIRE(TT_SetSoundOutputMute(rxclient, true));
    REQUIRE(TT_EnableAudioBlockEvent(rxclient, txuserid, STREAMTYPE_VOICE, FALSE));
    WaitForEvent(rxclient, CLIENTEVENT_NONE, 0);

    // test user mute
    REQUIRE(TT_SetUserMute(rxclient, txuserid, STREAMTYPE_VOICE, TRUE));

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, txuserid, STREAMTYPE_VOICE, TRUE));

    retries = 5;
    do
    {
        sum_gain = GetAudioBlockSamplesSum(rxclient, txuserid, STREAMTYPE_VOICE);
    }
    while (sum_gain != 0 && ((retries--) != 0));

    // mute user gives 0 sum
    REQUIRE(sum_gain == 0);
}

TEST_CASE( "AudioMuxerStreamTypesIntoAudioBlock" )
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = 2;
    mfi.audioFmt.nSampleRate = 48000;
    mfi.uDurationMSec = 10 * 1000;
    tsnprintf(mfi.szFileName, TT_STRLEN, TTEXT("muxtone.wav"));

    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 500));

    MediaFilePlayback mfp = {};
    mfp.audioPreprocessor.nPreprocessor = NO_AUDIOPREPROCESSOR;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
    mfp.bPaused = FALSE;

    auto session = TT_InitLocalPlayback(rxclient, mfi.szFileName, &mfp);
    REQUIRE(session > 0);

    REQUIRE(TT_DBG_SetSoundInputTone(txclient, STREAMTYPE_VOICE, 800));

    TTMessage msg;

    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
    REQUIRE(msg.mediafileinfo.nStatus == MFS_STARTED);

    StreamTypes const sts = STREAMTYPE_VOICE | STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO;
    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_MUXED_USERID, sts, TRUE));

    std::vector<int> premux;
    std::vector<int> aftermux;
    uint32_t sum_mux_mf = 0;
    uint32_t sum_mux_mf_voice = 0;
    sum_mux_mf = GetAudioBlockSamplesSum(rxclient, TT_MUXED_USERID, sts);

    REQUIRE(TT_EnableVoiceTransmission(txclient, true));

    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE, msg));
    REQUIRE((msg.user.uUserState & USERSTATE_VOICE) == USERSTATE_VOICE);

    // drain
    while (WaitForEvent(rxclient, CLIENTEVENT_USER_AUDIOBLOCK, msg, 0))
    {
        auto *ab = TT_AcquireUserAudioBlock(rxclient, sts, TT_MUXED_USERID);
        REQUIRE(ab);
        REQUIRE(TT_ReleaseUserAudioBlock(rxclient, ab));
    }

    int n_frames = 10;
    do
    {
        sum_mux_mf_voice = GetAudioBlockSamplesSum(rxclient, TT_MUXED_USERID, sts);
    }
    while (sum_mux_mf_voice <= sum_mux_mf * 1.2 && (--n_frames != 0));

    REQUIRE(sum_mux_mf_voice > sum_mux_mf * 1.2);
}

TEST_CASE( "AudioMuxerStreamTypeRecording" )
{
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = 2;
    mfi.audioFmt.nSampleRate = 48000;
    mfi.uDurationMSec = 1000;
    tsnprintf(mfi.szFileName, TT_STRLEN, TTEXT("tone_100.wav"));
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 100));
    mfi.audioFmt.nChannels = 1;
    mfi.audioFmt.nSampleRate = 44100;
    tsnprintf(mfi.szFileName, TT_STRLEN, TTEXT("tone_200.wav"));
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 200));
    mfi.audioFmt.nChannels = 2;
    mfi.audioFmt.nSampleRate = 12000;
    tsnprintf(mfi.szFileName, TT_STRLEN, TTEXT("tone_300.wav"));
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 300));

    Channel chan;
    REQUIRE(TT_GetChannel(rxclient, TT_GetRootChannelID(rxclient), &chan));
    REQUIRE(TT_StartRecordingMuxedStreams(rxclient, STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO, &chan.audiocodec, TTEXT("muxlocalplayback.wav"), AFF_WAVE_FORMAT));

    MediaFilePlayback mfp = {};
    mfp.audioPreprocessor.nPreprocessor = NO_AUDIOPREPROCESSOR;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
    mfp.bPaused = FALSE;

    TTMessage msg;

    auto session = TT_InitLocalPlayback(rxclient, TTEXT("tone_100.wav"), &mfp);
    REQUIRE(session > 0);
    do
    {
        REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
        REQUIRE(msg.nSource == session);
    }
    while (msg.mediafileinfo.nStatus != MFS_FINISHED);

    session = TT_InitLocalPlayback(rxclient, TTEXT("tone_200.wav"), &mfp);
    REQUIRE(session > 0);
    do
    {
        REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
        REQUIRE(msg.nSource == session);
    }
    while (msg.mediafileinfo.nStatus != MFS_FINISHED);

    session = TT_InitLocalPlayback(rxclient, TTEXT("tone_300.wav"), &mfp);
    REQUIRE(session > 0);
    do
    {
        REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
        REQUIRE(msg.nSource == session);
    }
    while (msg.mediafileinfo.nStatus != MFS_FINISHED);

    std::set<int> sessions;
    session = TT_InitLocalPlayback(rxclient, TTEXT("tone_100.wav"), &mfp);
    REQUIRE(session > 0);
    sessions.insert(session);
    session = TT_InitLocalPlayback(rxclient, TTEXT("tone_200.wav"), &mfp);
    REQUIRE(session > 0);
    sessions.insert(session);
    session = TT_InitLocalPlayback(rxclient, TTEXT("tone_300.wav"), &mfp);
    REQUIRE(session > 0);
    sessions.insert(session);

    // mix streams at same time
    while (!sessions.empty())
    {
        REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
        if (msg.mediafileinfo.nStatus == MFS_FINISHED)
            sessions.erase(msg.nSource);
    }

    // quit during playback
    session = TT_InitLocalPlayback(rxclient, TTEXT("tone_300.wav"), &mfp);
    do
    {
        REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
    }
    while (msg.mediafileinfo.uElapsedMSec < msg.mediafileinfo.uDurationMSec / 2);
    TT_StopLocalPlayback(rxclient, session);

    // pause during playback
    session = TT_InitLocalPlayback(rxclient, TTEXT("tone_300.wav"), &mfp);
    do
    {
        REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
    }
    while (msg.mediafileinfo.uElapsedMSec < msg.mediafileinfo.uDurationMSec / 2);
    mfp.bPaused = TRUE;
    REQUIRE(TT_UpdateLocalPlayback(rxclient, session, &mfp));

    // resume playback
    WaitForEvent(rxclient, CLIENTEVENT_NONE, 1000);
    mfp.bPaused = FALSE;
    REQUIRE(TT_UpdateLocalPlayback(rxclient, session, &mfp));
    do
    {
        REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
        REQUIRE(msg.nSource == session);
    }
    while (msg.mediafileinfo.nStatus != MFS_FINISHED);

    // quit during playback
    session = TT_InitLocalPlayback(rxclient, TTEXT("tone_300.wav"), &mfp);
    do
    {
        REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
    }
    while (msg.mediafileinfo.uElapsedMSec < msg.mediafileinfo.uDurationMSec / 2);

    REQUIRE(TT_StopRecordingMuxedAudioFile(rxclient));
}

TEST_CASE("AudioMuxerMixedAudioblockStream")
{
    // This test case reproduces a problem in which the Audioblock output stops
    // after playing a file.

    AudioCodec ac = MakeDefaultAudioCodec(OPUS_CODEC);
    ac.opus.nSampleRate = 48000;
    ac.opus.nChannels = 2;
    ac.opus.nTxIntervalMSec = 240;
#if defined(OPUS_FRAMESIZE_120_MS)
    ac.opus.nFrameSizeMSec = 120;
#else
    ac.opus.nFrameSizeMSec = 40;
#endif

    std::array<TTCHAR, TT_STRLEN> filename{};
    tstrsncpy(filename.data(), TTEXT("testdata/Opus/on.ogg"), filename.size());

    auto ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient, DEFAULT, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL));
    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient"), USER_ADMIN_USERNAME, USER_ADMIN_PASSWORD));

    auto chan = MakeChannel(ttclient, TTEXT("Channel5"), TT_GetRootChannelID(ttclient), ac);
    chan.uChannelType = CHANNEL_PERMANENT | CHANNEL_HIDDEN;
    REQUIRE(WaitForCmdSuccess(ttclient, TT_DoJoinChannel(ttclient, &chan)));

    AudioFormat af;
    af.nAudioFmt = AFF_WAVE_FORMAT;
    af.nChannels = 1;
    af.nSampleRate = 8000;
    REQUIRE(TT_EnableAudioBlockEventEx(ttclient, TT_MUXED_USERID, STREAMTYPE_VOICE | STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO, &af, TRUE));

    WavePCMFile wavfile;
    REQUIRE(wavfile.NewFile(TTEXT("channel5mix.wav"), af.nSampleRate, af.nChannels));

    uint32_t const starttime = GETTIMESTAMP();
    uint32_t durationMSec = 0;

    int silenceBlockCount = 0;
    bool playoutstarted = false;
    TTMessage msg;

    while (durationMSec < 3000)
    {
        REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_USER_AUDIOBLOCK, msg));
        auto const streamtype = msg.nStreamType;
        AudioBlock* ttAudioblock = TT_AcquireUserAudioBlock(ttclient, streamtype, msg.nSource);
        REQUIRE(ttAudioblock);
        REQUIRE(ttAudioblock->nSamples == int(ttAudioblock->nSampleRate * .02));
        REQUIRE(ttAudioblock->nSampleRate == af.nSampleRate);
        REQUIRE(ttAudioblock->nChannels == af.nChannels);
        wavfile.AppendSamples(reinterpret_cast<const short*>(ttAudioblock->lpRawAudio), ttAudioblock->nSamples);

        if (ttAudioblock->uStreamTypes == STREAMTYPE_NONE)
        {
            silenceBlockCount++;
        }

        // Start playout after receving a few block without audio.
        // Not required to reproduce the problem, but the mechanism might be useful
        // for debugging purpose
        if (!playoutstarted && (silenceBlockCount > 1))
        {
            MediaFilePlayback mfp = {};
            mfp.bPaused = FALSE;
            mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;

            INT32 const session = TT_InitLocalPlayback(ttclient, filename.data(), &mfp);
            REQUIRE(session > 0);
            std::cout << "Playout started" << std::endl;
            playoutstarted = true;
        }
        REQUIRE(TT_ReleaseUserAudioBlock(ttclient, ttAudioblock));

        durationMSec = GETTIMESTAMP() - starttime;
    }

    REQUIRE(WaitForCmdSuccess(ttclient, TT_DoRemoveChannel(ttclient, TT_GetMyChannelID(ttclient))));
}

#if defined(ENABLE_OGG)
TEST_CASE( "Opus Read File" )
{
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));
    AudioCodec codec;
#if defined(ENABLE_OPUSTOOLS) && 0
    codec.nCodec = OPUS_CODEC;
    codec.opus = {};
    codec.opus.nApplication = OPUS_APPLICATION_AUDIO;
    codec.opus.nBitRate = 64000;
    codec.opus.nChannels = 2;
    codec.opus.nComplexity = 9;
    codec.opus.nFrameSizeMSec = 5;
    codec.opus.nSampleRate = 24000;
    codec.opus.nTxIntervalMSec = 400;
    Channel chan = MakeChannel(rxclient, TTEXT("opustools"), TT_GetMyChannelID(rxclient), codec);
    REQUIRE(WaitForCmdSuccess(rxclient, TT_DoJoinChannel(rxclient, &chan)));
#else
    codec.nCodec = SPEEX_VBR_CODEC;
    codec.speex_vbr = {};
    codec.speex_vbr.nBandmode = 1;
    codec.speex_vbr.nBitRate = 16000;
    codec.speex_vbr.nMaxBitRate = 32000;
    codec.speex_vbr.nQuality = 5;
    codec.speex_vbr.nTxIntervalMSec = 400;
    Channel chan = MakeChannel(rxclient, TTEXT("speex"), TT_GetMyChannelID(rxclient), codec);
    REQUIRE(WaitForCmdSuccess(rxclient, TT_DoJoinChannel(rxclient, &chan)));
#endif
    std::array<TTCHAR, TT_STRLEN> FILENAME{};
    tstrsncpy(FILENAME.data(), TTEXT("MyMuxFile.ogg"), FILENAME.size());
    REQUIRE(TT_GetChannel(rxclient, TT_GetMyChannelID(rxclient), &chan));
    REQUIRE(TT_StartRecordingMuxedAudioFile(rxclient, &chan.audiocodec, FILENAME.data(), AFF_CHANNELCODEC_FORMAT));

    WaitForEvent(rxclient, CLIENTEVENT_NONE, 2000);

    OggFile of;
    REQUIRE(of.Open(FILENAME.data()));
    ogg_page op;
    int pages = 0;
    REQUIRE(of.ReadOggPage(op));
    REQUIRE(op.header_len>0);
    REQUIRE(op.body_len>0);
    pages++;
    while (of.ReadOggPage(op) != 0)pages++;
}
#endif

#if defined(WIN32)

TEST_CASE("TT_AEC")
{
    if (GITHUBSKIP)
    {
        std::cout << "Skipping \"TT_AEC\"... No WASAPI" << std::endl;
        return;
    }

    auto ttclient = InitTeamTalk();

    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient")));

    // Only WASAPI supported by CWMAudioAEC
    INT32 indev = 0, outdev = 0;
    REQUIRE(TT_GetDefaultSoundDevicesEx(SOUNDSYSTEM_WASAPI, &indev, &outdev));

    // Set sound effects prior to joining a channel results in CWMAudioAEC being enabled
    SoundDeviceEffects effects = {};
    effects.bEnableEchoCancellation = TRUE;
    REQUIRE(TT_SetSoundDeviceEffects(ttclient, &effects));
    // When using CWMAudioAEC the requirement for shared sample rate between input and output device doesn't apply
    REQUIRE(InitSound(ttclient, DUPLEX, indev, outdev));

    int chanid = TT_GetRootChannelID(ttclient);
    int waitms = DEFWAIT;
    TTMessage msg;
    int cmdid = TT_DoJoinChannelByID(ttclient, chanid, TTEXT(""));
    REQUIRE(cmdid>0);
    while(TT_GetMessage(ttclient, &msg, &waitms) != 0)
    {
        REQUIRE(msg.nClientEvent != CLIENTEVENT_INTERNAL_ERROR);
        if (msg.nClientEvent == CLIENTEVENT_CMD_PROCESSING && msg.bActive == FALSE)
            break;
    }

    REQUIRE(TT_EnableAudioBlockEvent(ttclient, TT_LOCAL_USERID, STREAMTYPE_VOICE, TRUE));
    int abCount = 20;
    AudioBlock* ab = nullptr;
    while ((abCount--) != 0)
    {
        REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_USER_AUDIOBLOCK, msg));
        ab = TT_AcquireUserAudioBlock(ttclient, STREAMTYPE_VOICE, TT_LOCAL_USERID);
        REQUIRE(ab != nullptr);
        REQUIRE(TT_ReleaseUserAudioBlock(ttclient, ab));
    }

    // Reset state
    REQUIRE(WaitForCmdSuccess(ttclient, TT_DoLeaveChannel(ttclient)));
    REQUIRE(TT_CloseSoundDuplexDevices(ttclient));
    effects.bEnableEchoCancellation = FALSE;
    REQUIRE(TT_SetSoundDeviceEffects(ttclient, &effects));
    REQUIRE(TT_EnableAudioBlockEvent(ttclient, TT_LOCAL_USERID, STREAMTYPE_VOICE, FALSE));
    while ((ab = TT_AcquireUserAudioBlock(ttclient, STREAMTYPE_VOICE, TT_LOCAL_USERID)) != nullptr)
        TT_ReleaseUserAudioBlock(ttclient, ab);

    // Test that we can also only run with AGC and NS
    effects.bEnableAGC = TRUE;
    effects.bEnableDenoise = TRUE;
    REQUIRE(TT_SetSoundDeviceEffects(ttclient, &effects));
    REQUIRE(InitSound(ttclient, DUPLEX, indev, outdev));
    cmdid = TT_DoJoinChannelByID(ttclient, chanid, TTEXT(""));
    REQUIRE(cmdid>0);
    while(TT_GetMessage(ttclient, &msg, &waitms) != 0)
    {
        REQUIRE(msg.nClientEvent != CLIENTEVENT_INTERNAL_ERROR);
        if (msg.nClientEvent == CLIENTEVENT_CMD_PROCESSING && msg.bActive == FALSE)
            break;
    }

    REQUIRE(TT_EnableAudioBlockEvent(ttclient, TT_LOCAL_USERID, STREAMTYPE_VOICE, TRUE));

    abCount = 20;
    while ((abCount--) != 0)
    {
        REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_USER_AUDIOBLOCK, msg));
        ab = TT_AcquireUserAudioBlock(ttclient, STREAMTYPE_VOICE, TT_LOCAL_USERID);
        REQUIRE(ab != nullptr);
        REQUIRE(TT_ReleaseUserAudioBlock(ttclient, ab));
    }

    // It's not possible to change sound effects when sound device is active (in channel)
    effects.bEnableEchoCancellation = TRUE;
    REQUIRE(TT_SetSoundDeviceEffects(ttclient, &effects) == FALSE);

    REQUIRE(TT_CloseSoundDuplexDevices(ttclient));
    REQUIRE(TT_SetSoundDeviceEffects(ttclient, &effects));
    REQUIRE(InitSound(ttclient, DUPLEX, indev, outdev));
    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_INTERNAL_ERROR, 500) == false);

    // cannot disable sound effects either
    effects.bEnableAGC = effects.bEnableDenoise = effects.bEnableEchoCancellation = FALSE;
    REQUIRE(TT_SetSoundDeviceEffects(ttclient, &effects) == FALSE);
}
#endif

TEST_CASE("NewVoiceStreamMatch")
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));

    REQUIRE(TT_EnableAudioBlockEvent(txclient, TT_LOCAL_TX_USERID, STREAMTYPE_VOICE, TRUE));

    REQUIRE(TT_EnableVoiceTransmission(txclient, TRUE));
    TTMessage msg;
    REQUIRE(WaitForEvent(txclient, CLIENTEVENT_USER_AUDIOBLOCK, msg));
    auto *ab = TT_AcquireUserAudioBlock(txclient, STREAMTYPE_VOICE, TT_LOCAL_TX_USERID);
    REQUIRE(ab);
    int const streamid = ab->nStreamID;
    REQUIRE(TT_ReleaseUserAudioBlock(txclient, ab));
    REQUIRE(TT_EnableVoiceTransmission(txclient, FALSE));

    REQUIRE(JoinRoot(rxclient));
    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_GetMyUserID(txclient), STREAMTYPE_VOICE, TRUE));
    REQUIRE(TT_EnableVoiceTransmission(txclient, TRUE));
    auto firststream = [streamid] (TTMessage msg)
    {
        return msg.nSource == streamid + 1;
    };
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_FIRSTVOICESTREAMPACKET, firststream, &msg));
    REQUIRE(msg.nSource == streamid + 1);
}

TEST_CASE("WAV voice transmission")
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));

    AudioCodec audiocodec = MakeDefaultAudioCodec(WAV_CODEC);
    audiocodec.wav.nChannels = 2;

    Channel const chan = MakeChannel(txclient, TTEXT("wav"), TT_GetRootChannelID(txclient), audiocodec);
    REQUIRE(WaitForCmdSuccess(txclient, TT_DoJoinChannel(txclient, &chan)));
    REQUIRE(WaitForCmdSuccess(rxclient, TT_DoJoinChannelByID(rxclient, TT_GetMyChannelID(txclient), TTEXT(""))));

    Channel joined = {};
    REQUIRE(TT_GetChannel(rxclient, TT_GetMyChannelID(rxclient), &joined));
    REQUIRE(joined.audiocodec.nCodec == WAV_CODEC);
    REQUIRE(joined.audiocodec.wav.nSampleRate == 48000);
    REQUIRE(joined.audiocodec.wav.nChannels == 2);
    REQUIRE(joined.audiocodec.wav.nSampleFormat == WAV_SAMPLEFORMAT_INT16);
    REQUIRE(joined.audiocodec.wav.nTxIntervalMSec == 40);

    REQUIRE(TT_EnableAudioBlockEvent(rxclient, TT_GetMyUserID(txclient), STREAMTYPE_VOICE, TRUE));
    REQUIRE(TT_DBG_SetSoundInputTone(txclient, STREAMTYPE_VOICE, 600));
    REQUIRE(TT_EnableVoiceTransmission(txclient, TRUE));

    bool tone = false;
    for (int i = 0; i < 25 && !tone; ++i)
    {
        REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_AUDIOBLOCK));
        AudioBlock* ab = TT_AcquireUserAudioBlock(rxclient, STREAMTYPE_VOICE, TT_GetMyUserID(txclient));
        REQUIRE(ab != nullptr);
        CHECK(ab->nSampleRate == 48000);
        CHECK(ab->nChannels == 2);
        const auto* samples = static_cast<const short*>(ab->lpRawAudio);
        tone = std::any_of(samples, samples + (ab->nSamples * ab->nChannels),
                           [](short sample) { return sample != 0; });
        REQUIRE(TT_ReleaseUserAudioBlock(rxclient, ab));
    }
    CHECK(tone);
    REQUIRE(TT_EnableVoiceTransmission(txclient, FALSE));
}

TEST_CASE("WAV insert and acquire audio block")
{
    struct WavTest
    {
        int samplerate;
        int channels;
        WavSampleFormat sampleformat;
    };

    const std::vector<WavTest> wavtests = {
        {8000, 1, WAV_SAMPLEFORMAT_UINT8},
        {11025, 2, WAV_SAMPLEFORMAT_INT16},
        {44100, 1, WAV_SAMPLEFORMAT_INT16},
        {48000, 2, WAV_SAMPLEFORMAT_UINT8},
        {48000, 2, WAV_SAMPLEFORMAT_INT16},
        {96000, 2, WAV_SAMPLEFORMAT_INT16},
    };

    for (const auto& wavtest : wavtests)
    {
        INFO("Sample rate " << wavtest.samplerate << ", channels " << wavtest.channels << ", sample format " << wavtest.sampleformat);

        auto txclient = InitTeamTalk();
        auto rxclient = InitTeamTalk();

        REQUIRE(InitSound(txclient, DEFAULT, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL));
        REQUIRE(Connect(txclient));
        REQUIRE(Login(txclient, TTEXT("TxClient")));

        REQUIRE(InitSound(rxclient, DEFAULT, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL));
        REQUIRE(Connect(rxclient));
        REQUIRE(Login(rxclient, TTEXT("RxClient")));

        AudioCodec audiocodec = MakeDefaultAudioCodec(WAV_CODEC);
        audiocodec.wav.nSampleRate = wavtest.samplerate;
        audiocodec.wav.nChannels = wavtest.channels;
        audiocodec.wav.nSampleFormat = wavtest.sampleformat;

        Channel const chan = MakeChannel(txclient, TTEXT("wav"), TT_GetRootChannelID(txclient), audiocodec);
        REQUIRE(WaitForCmdSuccess(txclient, TT_DoJoinChannel(txclient, &chan)));
        REQUIRE(WaitForCmdSuccess(rxclient, TT_DoJoinChannelByID(rxclient, TT_GetMyChannelID(txclient), TTEXT(""))));

        int const txuserid = TT_GetMyUserID(txclient);
        REQUIRE(TT_EnableAudioBlockEvent(rxclient, txuserid, STREAMTYPE_VOICE, TRUE));

        auto const N_FRAMES = 10;
        int const cbsamples = PCM16_DURATION_SAMPLES(audiocodec.wav.nTxIntervalMSec, wavtest.samplerate);
        std::vector<short> sent(static_cast<size_t>(cbsamples) * N_FRAMES * wavtest.channels);
        for (size_t i = 0; i < sent.size(); ++i)
        {
            auto const sample = static_cast<short>(1000 + ((i * 7919) % 30000));
            sent[i] = (i % 2 == 0) ? sample : static_cast<short>(-sample);
        }

        std::vector<short> expected = sent;
        if (wavtest.sampleformat == WAV_SAMPLEFORMAT_UINT8)
        {
            for (auto& sample : expected)
                sample = static_cast<short>(sample & ~0xFF);
        }

        AudioBlock ab = {};
        ab.nStreamID = 1;
        ab.nSampleRate = wavtest.samplerate;
        ab.nChannels = wavtest.channels;
        ab.lpRawAudio = sent.data();
        ab.nSamples = cbsamples * N_FRAMES;
        REQUIRE(TT_InsertAudioBlock(txclient, &ab));

        std::vector<short> received;
        while (received.size() < expected.size())
        {
            REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_AUDIOBLOCK));
            AudioBlock* rxab = TT_AcquireUserAudioBlock(rxclient, STREAMTYPE_VOICE, txuserid);
            REQUIRE(rxab != nullptr);
            int const samplerate = rxab->nSampleRate;
            int const channels = rxab->nChannels;
            const auto* samples = static_cast<const short*>(rxab->lpRawAudio);
            const auto* samples_end = samples + (static_cast<size_t>(rxab->nSamples) * rxab->nChannels);
            if (std::any_of(samples, samples_end, [](short sample) { return sample != 0; }))
                received.insert(received.end(), samples, samples_end);
            REQUIRE(TT_ReleaseUserAudioBlock(rxclient, rxab));
            REQUIRE(samplerate == wavtest.samplerate);
            REQUIRE(channels == wavtest.channels);
        }

        REQUIRE(received.size() == expected.size());
        REQUIRE(std::equal(received.begin(), received.end(), expected.begin()));
    }
}

#if defined(ENABLE_FLAC)
TEST_CASE("FLAC insert and acquire audio block")
{
    struct FlacTest
    {
        int samplerate;
        int channels;
        int compressionlevel;
    };

    const std::vector<FlacTest> flactests = {
        {8000, 1, 0},
        {11025, 2, 5},
        {44100, 1, 8},
        {48000, 2, 5},
        {96000, 2, 8},
    };

    for (const auto& flactest : flactests)
    {
        INFO("Sample rate " << flactest.samplerate << ", channels " << flactest.channels << ", compression level " << flactest.compressionlevel);

        auto txclient = InitTeamTalk();
        auto rxclient = InitTeamTalk();

        REQUIRE(InitSound(txclient, DEFAULT, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL));
        REQUIRE(Connect(txclient));
        REQUIRE(Login(txclient, TTEXT("TxClient")));

        REQUIRE(InitSound(rxclient, DEFAULT, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL));
        REQUIRE(Connect(rxclient));
        REQUIRE(Login(rxclient, TTEXT("RxClient")));

        AudioCodec audiocodec = MakeDefaultAudioCodec(FLAC_CODEC);
        audiocodec.flac.nSampleRate = flactest.samplerate;
        audiocodec.flac.nChannels = flactest.channels;
        audiocodec.flac.nCompressionLevel = flactest.compressionlevel;

        Channel const chan = MakeChannel(txclient, TTEXT("flac"), TT_GetRootChannelID(txclient), audiocodec);
        REQUIRE(WaitForCmdSuccess(txclient, TT_DoJoinChannel(txclient, &chan)));
        REQUIRE(WaitForCmdSuccess(rxclient, TT_DoJoinChannelByID(rxclient, TT_GetMyChannelID(txclient), TTEXT(""))));

        Channel joined = {};
        REQUIRE(TT_GetChannel(rxclient, TT_GetMyChannelID(rxclient), &joined));
        REQUIRE(joined.audiocodec.nCodec == FLAC_CODEC);
        REQUIRE(joined.audiocodec.flac.nSampleRate == flactest.samplerate);
        REQUIRE(joined.audiocodec.flac.nChannels == flactest.channels);
        REQUIRE(joined.audiocodec.flac.nCompressionLevel == flactest.compressionlevel);

        int const txuserid = TT_GetMyUserID(txclient);
        REQUIRE(TT_EnableAudioBlockEvent(rxclient, txuserid, STREAMTYPE_VOICE, TRUE));

        auto const N_FRAMES = 10;
        int const cbsamples = PCM16_DURATION_SAMPLES(audiocodec.flac.nTxIntervalMSec, flactest.samplerate);
        std::vector<short> sent(static_cast<size_t>(cbsamples) * N_FRAMES * flactest.channels);
        for (size_t i = 0; i < sent.size(); ++i)
        {
            auto const sample = static_cast<short>(1000 + ((i * 7919) % 30000));
            sent[i] = (i % 2 == 0) ? sample : static_cast<short>(-sample);
        }

        AudioBlock ab = {};
        ab.nStreamID = 1;
        ab.nSampleRate = flactest.samplerate;
        ab.nChannels = flactest.channels;
        ab.lpRawAudio = sent.data();
        ab.nSamples = cbsamples * N_FRAMES;
        REQUIRE(TT_InsertAudioBlock(txclient, &ab));

        std::vector<short> received;
        while (received.size() < sent.size())
        {
            REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_AUDIOBLOCK));
            AudioBlock* rxab = TT_AcquireUserAudioBlock(rxclient, STREAMTYPE_VOICE, txuserid);
            REQUIRE(rxab != nullptr);
            int const samplerate = rxab->nSampleRate;
            int const channels = rxab->nChannels;
            const auto* samples = static_cast<const short*>(rxab->lpRawAudio);
            const auto* samples_end = samples + (static_cast<size_t>(rxab->nSamples) * rxab->nChannels);
            if (std::any_of(samples, samples_end, [](short sample) { return sample != 0; }))
                received.insert(received.end(), samples, samples_end);
            REQUIRE(TT_ReleaseUserAudioBlock(rxclient, rxab));
            REQUIRE(samplerate == flactest.samplerate);
            REQUIRE(channels == flactest.channels);
        }

        REQUIRE(received.size() == sent.size());
        REQUIRE(std::equal(received.begin(), received.end(), sent.begin()));
    }
}
#endif

#if defined(ENABLE_WEBRTC)

#if 0 /* gain_controller1 doesn't work */
TEST_CASE("SoundLoopbackDuplexDBFS1")
{
    SoundDevice indev, outdev;
    REQUIRE(GetSoundDevices(indev, outdev));

    std::cout << "input: " << indev.nDeviceID << " name: " << indev.szDeviceName
              << " channels: " << indev.nMaxInputChannels << " samplerate: " << indev.nDefaultSampleRate
              << " output: " << outdev.nDeviceID << " name: " << outdev.szDeviceName << std::endl;
    TTInstPtr ttclient = InitTeamTalk();

    AudioPreprocessor preprocess = {};

    preprocess.nPreprocessor = WEBRTC_AUDIOPREPROCESSOR;
    preprocess.webrtc.gaincontroller1.bEnable = TRUE;
    preprocess.webrtc.gaincontroller1.nTargetLevelDBFS = 1;

    auto sndloop = TT_StartSoundLoopbackTestEx(indev.nDeviceID, outdev.nDeviceID, indev.nDefaultSampleRate,
                                          1, TRUE, &preprocess, nullptr);
    REQUIRE(sndloop);

    std::cout << "Recording...." << std::endl;

    WaitForEvent(ttclient, CLIENTEVENT_NONE, 10000);

    REQUIRE(TT_CloseSoundLoopbackTest(sndloop));
}

TEST_CASE("SoundLoopbackDuplexDBFS30")
{
    SoundDevice indev, outdev;
    REQUIRE(GetSoundDevices(indev, outdev));

    std::cout << "input: " << indev.nDeviceID << " name: " << indev.szDeviceName
              << " channels: " << indev.nMaxInputChannels << " samplerate: " << indev.nDefaultSampleRate
              << " output: " << outdev.nDeviceID << " name: " << outdev.szDeviceName << std::endl;
    TTInstPtr ttclient = InitTeamTalk();

    AudioPreprocessor preprocess = {};

    preprocess.nPreprocessor = WEBRTC_AUDIOPREPROCESSOR;
    preprocess.webrtc.gaincontroller1.bEnable = TRUE;
    preprocess.webrtc.gaincontroller1.nTargetLevelDBFS = 30;

    auto sndloop = TT_StartSoundLoopbackTestEx(indev.nDeviceID, outdev.nDeviceID, indev.nDefaultSampleRate,
                                          1, TRUE, &preprocess, nullptr);
    REQUIRE(sndloop);

    std::cout << "Recording...." << std::endl;

    WaitForEvent(ttclient, CLIENTEVENT_NONE, 10000);

    REQUIRE(TT_CloseSoundLoopbackTest(sndloop));
}
#endif /* gain_controller1 */

TEST_CASE("SoundLoopbackDefault")
{
    SoundDevice indev;
    SoundDevice outdev;
    REQUIRE(GetSoundDevices(indev, outdev));

    /*
#if defined(UNICODE)
    std::wcout <<
#else
    std::cout <<
#endif
        "input: " << indev.nDeviceID << " name: " << indev.szDeviceName
               << " channels: " << indev.nMaxInputChannels << " samplerate: " << indev.nDefaultSampleRate
               << " output: " << outdev.nDeviceID << " name: " << outdev.szDeviceName << std::endl;
*/
    TTInstPtr ttclient = InitTeamTalk();

    AudioPreprocessor preprocess = {};

    preprocess.nPreprocessor = WEBRTC_AUDIOPREPROCESSOR;
    preprocess.webrtc.gaincontroller2.bEnable = TRUE;
    preprocess.webrtc.gaincontroller2.fixeddigital.fGainDB = 25;

    preprocess.webrtc.noisesuppression.bEnable = FALSE;
    preprocess.webrtc.noisesuppression.nLevel = 0;

    auto *sndloop = TT_StartSoundLoopbackTestEx(indev.nDeviceID, outdev.nDeviceID, indev.nDefaultSampleRate,
                                                1, FALSE, &preprocess, nullptr);
    REQUIRE(sndloop);

    std::cout << "Recording...." << std::endl;

    WaitForEvent(ttclient, CLIENTEVENT_NONE, 30000);

    REQUIRE(TT_CloseSoundLoopbackTest(sndloop));
}

TEST_CASE("WebRTC_SampleRates")
{
    TTInstPtr const ttclient = InitTeamTalk();

    AudioPreprocessor preprocess = {};

    preprocess.nPreprocessor = WEBRTC_AUDIOPREPROCESSOR;
    preprocess.webrtc.gaincontroller2.bEnable = TRUE;
    preprocess.webrtc.gaincontroller2.fixeddigital.fGainDB = 25;

    const std::vector<int> standardSampleRates = {8000, 12000, 16000, 24000, 32000, 44100, 48000};

    for (auto samplerate : standardSampleRates)
    {
        auto *sndloop = TT_StartSoundLoopbackTestEx(TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL,
                                                    TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL,
                                                    samplerate, 2, TRUE, &preprocess, nullptr);
        REQUIRE(sndloop);

        REQUIRE(TT_CloseSoundLoopbackTest(sndloop));
    }
}

TEST_CASE("WebRTCPreprocessor")
{
    TTInstPtr ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient));
    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(ttclient));
    REQUIRE(WaitForCmdSuccess(ttclient, TT_DoSubscribe(ttclient, TT_GetMyUserID(ttclient), SUBSCRIBE_VOICE)));

    std::error_code ec;
    std::filesystem::path const curdir = std::filesystem::current_path(ec);
    REQUIRE(TT_SetUserMediaStorageDir(ttclient, TT_GetMyUserID(ttclient), curdir.c_str(), TTEXT(""), AFF_WAVE_FORMAT));

    REQUIRE(TT_EnableVoiceTransmission(ttclient, true));
    WaitForEvent(ttclient, CLIENTEVENT_NONE, 5000);

    AudioPreprocessor preprocess = {};

    preprocess.nPreprocessor = WEBRTC_AUDIOPREPROCESSOR;

    preprocess.webrtc.noisesuppression.bEnable = TRUE;
    preprocess.webrtc.noisesuppression.nLevel = 3;

    REQUIRE(TT_SetSoundInputPreprocessEx(ttclient, &preprocess));
    WaitForEvent(ttclient, CLIENTEVENT_NONE, 5000);

    preprocess.webrtc.gaincontroller2.bEnable = TRUE;
    preprocess.webrtc.gaincontroller2.fixeddigital.fGainDB = 10;

    REQUIRE(TT_SetSoundInputPreprocessEx(ttclient, &preprocess));
    WaitForEvent(ttclient, CLIENTEVENT_NONE, 5000);

    REQUIRE(TT_EnableVoiceTransmission(ttclient, false));

}

#if 0 /* gain_controller1 doesn't work */
TEST_CASE("WebRTC_gaincontroller1")
{
    TTInstPtr ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient));

    MediaFilePlayback mfp = {};
    mfp.audioPreprocessor.nPreprocessor = WEBRTC_AUDIOPREPROCESSOR;
    mfp.audioPreprocessor.webrtc.gaincontroller1.bEnable = TRUE;
    mfp.audioPreprocessor.webrtc.gaincontroller1.nTargetLevelDBFS = 25;

    auto session = TT_InitLocalPlayback(ttclient, TTEXT("input_low.wav"), &mfp);
    REQUIRE(session > 0);

    bool success = false, toggled = false, stop = false;
    TTMessage msg;
    while (WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, 5000) && !stop)
    {
        switch(msg.mediafileinfo.nStatus)
        {
        case MFS_PLAYING :
            if (msg.mediafileinfo.uElapsedMSec >= 3000 && !toggled)
            {
                mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
                mfp.audioPreprocessor.webrtc.gaincontroller1.bEnable = TRUE;
                mfp.audioPreprocessor.webrtc.gaincontroller1.nTargetLevelDBFS = 0;
                REQUIRE(TT_UpdateLocalPlayback(ttclient, session, &mfp));
                toggled = true;
                std::cout << "Toggled: " << msg.mediafileinfo.uElapsedMSec << std::endl;
            }
            if (msg.mediafileinfo.uElapsedMSec >= 10000)
            {
                std::cout << "Elapsed: " << msg.mediafileinfo.uElapsedMSec << std::endl;
                stop = true;
            }
            break;
        case MFS_FINISHED :
            success = true;
            break;
        }
    }
    REQUIRE(toggled);
    REQUIRE(success);
}
#endif /* gain_controller1 */

TEST_CASE("WebRTC_gaincontroller2")
{
    TTInstPtr ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient));

    MediaFilePlayback mfp = {};
    mfp.audioPreprocessor.nPreprocessor = WEBRTC_AUDIOPREPROCESSOR;

    mfp.audioPreprocessor.webrtc.gaincontroller2.bEnable = FALSE;
    mfp.audioPreprocessor.webrtc.gaincontroller2.fixeddigital.fGainDB = 0;

    mfp.audioPreprocessor.webrtc.noisesuppression.bEnable = FALSE;
    mfp.audioPreprocessor.webrtc.noisesuppression.nLevel = 3;

    std::array<TTCHAR, TT_STRLEN> filename{};
    tstrsncpy(filename.data(), TTEXT("testdata/AGC/input_16k_mono_low.wav"), filename.size());

    auto session = TT_InitLocalPlayback(ttclient, filename.data(), &mfp);
    REQUIRE(session > 0);

    bool success = false;
    bool toggled = false;
    bool stop = false;
    TTMessage msg;
    while (WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, 5000) && !stop)
    {
        switch(msg.mediafileinfo.nStatus)
        {
        case MFS_PLAYING :
            if (msg.mediafileinfo.uElapsedMSec >= 3000 && !toggled)
            {
                mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
                mfp.audioPreprocessor.webrtc.gaincontroller2.bEnable = TRUE;
                mfp.audioPreprocessor.webrtc.gaincontroller2.fixeddigital.fGainDB = 25;
                REQUIRE(TT_UpdateLocalPlayback(ttclient, session, &mfp));
                toggled = true;
                // std::cout << "Toggled: " << msg.mediafileinfo.uElapsedMSec << std::endl;
            }
            if (msg.mediafileinfo.uElapsedMSec >= 10000)
            {
                // std::cout << "Elapsed: " << msg.mediafileinfo.uElapsedMSec << std::endl;
                stop = true;
            }
            break;
        case MFS_FINISHED :
            success = true;
            break;
        default :
            break;
        }
    }
    REQUIRE(toggled);
    REQUIRE(success);
}

TEST_CASE("WebRTC_echocancel")
{
    TTInstPtr ttclient = InitTeamTalk();
    SoundDeviceEffects effects = {};
    effects.bEnableEchoCancellation = FALSE;
    REQUIRE(TT_SetSoundDeviceEffects(ttclient, &effects));
    REQUIRE(InitSound(ttclient, DUPLEX));
    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient")));
    // REQUIRE(JoinRoot(ttclient));

    AudioCodec codec = {};
    codec.nCodec = SPEEX_VBR_CODEC;
    codec.speex_vbr.nBandmode = 2;
    codec.speex_vbr.nBitRate = 16000;
    codec.speex_vbr.nMaxBitRate = SPEEX_UWB_MAX_BITRATE;
    codec.speex_vbr.nQuality = 10;
    codec.speex_vbr.nTxIntervalMSec = 40;
    Channel const chan = MakeChannel(ttclient, TTEXT("speex"), TT_GetRootChannelID(ttclient), codec);
    REQUIRE(WaitForCmdSuccess(ttclient, TT_DoJoinChannel(ttclient, &chan)));

    AudioPreprocessor preprocess = {};

    preprocess.nPreprocessor = WEBRTC_AUDIOPREPROCESSOR;

    switch (preprocess.nPreprocessor)
    {
    case WEBRTC_AUDIOPREPROCESSOR :
        preprocess.webrtc.echocanceller.bEnable = TRUE;

        preprocess.webrtc.noisesuppression.bEnable = TRUE;
        preprocess.webrtc.noisesuppression.nLevel = 2;

        preprocess.webrtc.gaincontroller2.bEnable = TRUE;
        preprocess.webrtc.gaincontroller2.fixeddigital.fGainDB = 25;
        break;
    case SPEEXDSP_AUDIOPREPROCESSOR : {
        constexpr auto DEFAULT_AGC_ENABLE          = TRUE;
        constexpr auto DEFAULT_AGC_GAINLEVEL       = 8000;
        constexpr auto DEFAULT_AGC_INC_MAXDB       = 12;
        constexpr auto DEFAULT_AGC_DEC_MAXDB       = (-40);
        constexpr auto DEFAULT_AGC_GAINMAXDB       = 30;
        constexpr auto DEFAULT_DENOISE_ENABLE      = TRUE;
        constexpr auto DEFAULT_DENOISE_SUPPRESS    = (-30);
        constexpr auto DEFAULT_ECHO_ENABLE         = TRUE;
        constexpr auto DEFAULT_ECHO_SUPPRESS       = (-40);
        constexpr auto DEFAULT_ECHO_SUPPRESSACTIVE = (-15);
        preprocess.speexdsp.bEnableAGC = DEFAULT_AGC_ENABLE;
        preprocess.speexdsp.nGainLevel = DEFAULT_AGC_GAINLEVEL;
        preprocess.speexdsp.nMaxIncDBSec = DEFAULT_AGC_INC_MAXDB;
        preprocess.speexdsp.nMaxDecDBSec = DEFAULT_AGC_DEC_MAXDB;
        preprocess.speexdsp.nMaxGainDB = DEFAULT_AGC_GAINMAXDB;
        preprocess.speexdsp.bEnableDenoise = DEFAULT_DENOISE_ENABLE;
        preprocess.speexdsp.nMaxNoiseSuppressDB = DEFAULT_DENOISE_SUPPRESS;
        preprocess.speexdsp.bEnableEchoCancellation = DEFAULT_ECHO_ENABLE;
        preprocess.speexdsp.nEchoSuppress = DEFAULT_ECHO_SUPPRESS;
        preprocess.speexdsp.nEchoSuppressActive = DEFAULT_ECHO_SUPPRESSACTIVE;
        break;
    }
    case NO_AUDIOPREPROCESSOR :
    case TEAMTALK_AUDIOPREPROCESSOR :
    case WEBRTC_AUDIOPREPROCESSOR_OBSOLETE_R4332 :
        REQUIRE(false);
        break;
    }

    REQUIRE(TT_SetSoundInputPreprocessEx(ttclient, &preprocess));

    REQUIRE(TT_EnableVoiceTransmission(ttclient, true));

    WaitForEvent(ttclient, CLIENTEVENT_NONE, 5000);
}

TEST_CASE("WebRTC_Preamplifier")
{
    TTInstPtr ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient));
    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(ttclient));

    int level = 0;

    REQUIRE(TT_EnableVoiceTransmission(ttclient, TRUE));
    REQUIRE(TT_DBG_SetSoundInputTone(ttclient, STREAMTYPE_VOICE, 300));
    REQUIRE(TT_EnableAudioBlockEvent(ttclient, TT_LOCAL_TX_USERID, STREAMTYPE_VOICE, TRUE));

    // no gain
    AudioPreprocessor preprocess = {};
    preprocess.nPreprocessor = WEBRTC_AUDIOPREPROCESSOR;
    REQUIRE(TT_SetSoundInputPreprocessEx(ttclient, &preprocess));

    TTMessage msg = {};
    int streamid = 0;
    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_USER_AUDIOBLOCK, msg));
    auto *ab = TT_AcquireUserAudioBlock(ttclient, STREAMTYPE_VOICE, TT_LOCAL_TX_USERID);
    REQUIRE(ab);
    streamid = ab->nStreamID;
    TT_ReleaseUserAudioBlock(ttclient, ab);
    level = TT_GetSoundInputLevel(ttclient);
    REQUIRE(WaitForCmdSuccess(ttclient, TT_DoLeaveChannel(ttclient)));
    REQUIRE(TT_EnableAudioBlockEvent(ttclient, TT_LOCAL_TX_USERID, STREAMTYPE_VOICE, FALSE));
    REQUIRE(TT_AcquireUserAudioBlock(ttclient, STREAMTYPE_VOICE, TT_LOCAL_TX_USERID) == nullptr);
    REQUIRE(TT_EnableVoiceTransmission(ttclient, FALSE));

    // half gain
    preprocess.webrtc.preamplifier.bEnable = TRUE;
    preprocess.webrtc.preamplifier.fFixedGainFactor = .5f;
    REQUIRE(TT_SetSoundInputPreprocessEx(ttclient, &preprocess));

    REQUIRE(JoinRoot(ttclient));
    REQUIRE(TT_EnableVoiceTransmission(ttclient, TRUE));
    REQUIRE(TT_EnableAudioBlockEvent(ttclient, TT_LOCAL_TX_USERID, STREAMTYPE_VOICE, TRUE));
    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_USER_AUDIOBLOCK));
    ab = TT_AcquireUserAudioBlock(ttclient, STREAMTYPE_VOICE, TT_LOCAL_TX_USERID);
    REQUIRE(ab);
    REQUIRE(streamid + 1 == ab->nStreamID);
    TT_ReleaseUserAudioBlock(ttclient, ab);
    REQUIRE(level / 2 == TT_GetSoundInputLevel(ttclient));
    REQUIRE(WaitForCmdSuccess(ttclient, TT_DoLeaveChannel(ttclient)));
    REQUIRE(TT_EnableAudioBlockEvent(ttclient, TT_LOCAL_TX_USERID, STREAMTYPE_VOICE, FALSE));
    REQUIRE(TT_EnableVoiceTransmission(ttclient, FALSE));
}

TEST_CASE("WebRTC-reinit")
{
    TTInstPtr ttclient = InitTeamTalk();
    SoundDeviceEffects effects = {};
    effects.bEnableEchoCancellation = FALSE;
    REQUIRE(TT_SetSoundDeviceEffects(ttclient, &effects));
    REQUIRE(InitSound(ttclient, DUPLEX));
    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient")));
    // REQUIRE(JoinRoot(ttclient));

    AudioCodec audiocodec = {};
    audiocodec.nCodec = OPUS_CODEC;
    audiocodec.opus.nApplication = OPUS_APPLICATION_VOIP;
    audiocodec.opus.nTxIntervalMSec = 240;
#if defined(OPUS_FRAMESIZE_120_MS)
    audiocodec.opus.nFrameSizeMSec = 120;
#else
    audiocodec.opus.nFrameSizeMSec = 40;
#endif
    audiocodec.opus.nBitRate = OPUS_MIN_BITRATE;
    audiocodec.opus.nChannels = 2;
    audiocodec.opus.nComplexity = 10;
    audiocodec.opus.nSampleRate = 48000;
    audiocodec.opus.bDTX = 1;
    audiocodec.opus.bFEC = 1;
    audiocodec.opus.bVBR = 0;
    audiocodec.opus.bVBRConstraint = 0;

    Channel const chan = MakeChannel(ttclient, TTEXT("speex"), TT_GetRootChannelID(ttclient), audiocodec);
    REQUIRE(WaitForCmdSuccess(ttclient, TT_DoJoinChannel(ttclient, &chan)));

    AudioPreprocessor preprocess = {};

    preprocess.nPreprocessor = WEBRTC_AUDIOPREPROCESSOR;
    preprocess.webrtc.echocanceller.bEnable = TRUE;

    preprocess.webrtc.noisesuppression.bEnable = TRUE;
    preprocess.webrtc.noisesuppression.nLevel = 2;

    preprocess.webrtc.gaincontroller2.bEnable = TRUE;
    preprocess.webrtc.gaincontroller2.fixeddigital.fGainDB = 25;


    AudioPreprocessor preprocess_reinit = {};
    preprocess_reinit.nPreprocessor = NO_AUDIOPREPROCESSOR;

    for (int i = 0; i < 100; i++)
    {
        REQUIRE(TT_SetSoundInputPreprocessEx(ttclient, &preprocess));
        WaitForEvent(ttclient, CLIENTEVENT_NONE, 20);

        REQUIRE(TT_SetSoundInputPreprocessEx(ttclient, &preprocess_reinit));
        WaitForEvent(ttclient, CLIENTEVENT_NONE, 20);

    }
}
#endif /* ENABLE_WEBRTC */

TEST_CASE("TeamTalk_VAD")
{
    TTInstPtr ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient));
    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(ttclient));

    REQUIRE(TT_EnableVoiceActivation(ttclient, TRUE));
    REQUIRE(TT_SetVoiceActivationLevel(ttclient, 63));
    REQUIRE(TT_SetVoiceActivationStopDelay(ttclient, 100));

    TTMessage msg = {};
    REQUIRE(TT_DBG_SetSoundInputTone(ttclient, STREAMTYPE_VOICE, 500));
    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_VOICE_ACTIVATION, msg));
    REQUIRE(msg.bActive);

    REQUIRE(TT_DBG_SetSoundInputTone(ttclient, STREAMTYPE_VOICE, 0));
    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_VOICE_ACTIVATION, msg));
    REQUIRE(!msg.bActive);
}

TEST_CASE("InjectAudio")
{
    TTInstPtr ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient, DEFAULT, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL));
    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(ttclient));

    REQUIRE(WaitForCmdSuccess(ttclient, TT_DoSubscribe(ttclient, TT_GetMyUserID(ttclient), SUBSCRIBE_VOICE)));

    Channel rootchan;
    REQUIRE(TT_GetChannel(ttclient, TT_GetRootChannelID(ttclient), &rootchan));
    REQUIRE(rootchan.audiocodec.nCodec == OPUS_CODEC);

    int SAMPLERATE = 48000;
    int CHANNELS = 2;
    std::vector<short> buf(SAMPLERATE * CHANNELS);
    AudioBlock ab = {};
    ab.nStreamID = 1;
    ab.nSampleRate = SAMPLERATE;
    ab.nChannels = CHANNELS;
    ab.lpRawAudio = buf.data();
    ab.nSamples = SAMPLERATE;

    constexpr auto DURATION_SECS = 3;
    int samples = SAMPLERATE * DURATION_SECS;

    do
    {
        REQUIRE(TT_InsertAudioBlock(ttclient, &ab));

        TTMessage msg;
        do
        {
            REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_AUDIOINPUT, msg));
        } while (std::cmp_greater_equal(msg.audioinputprogress.uQueueMSec , rootchan.audiocodec.opus.nTxIntervalMSec));

    } while ((samples -= SAMPLERATE) > 0);
}

TEST_CASE("InjectAudioInputGain")
{
    TTInstPtr ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient, DEFAULT, TT_SOUNDDEVICE_ID_TEAMTALK_VIRTUAL));
    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(ttclient));

    Channel chan = {};
    REQUIRE(TT_GetChannel(ttclient, TT_GetMyChannelID(ttclient), &chan));
    REQUIRE(chan.audiocodec.nCodec == OPUS_CODEC);
    auto const N_FRAMES = 5;
    int const samples = PCM16_DURATION_SAMPLES(chan.audiocodec.opus.nTxIntervalMSec, chan.audiocodec.opus.nSampleRate) * N_FRAMES;
    std::vector<short> buffer(static_cast<size_t>(samples) * chan.audiocodec.opus.nChannels);
    media::AudioFrame frm(media::AudioFormat(chan.audiocodec.opus.nSampleRate, chan.audiocodec.opus.nChannels), buffer.data(), samples);
    REQUIRE(GenerateTone(frm, 0, 500) == samples);

    AudioBlock ab = {};
    ab.lpRawAudio = frm.input_buffer;
    ab.nChannels = frm.inputfmt.channels;
    ab.nSampleRate = frm.inputfmt.samplerate;
    ab.uSampleIndex = frm.sample_no;
    ab.nSamples = frm.input_samples;

    REQUIRE(TT_EnableAudioBlockEvent(ttclient, TT_MUXED_USERID, STREAMTYPE_VOICE, TRUE));
    REQUIRE(TT_InsertAudioBlock(ttclient, &ab));

    // wait for 'ab' to appear with tone (none silense)
    int sumsamples_pregain = 0;
    while ((sumsamples_pregain = GetAudioBlockSamplesSum(ttclient, TT_MUXED_USERID, STREAMTYPE_VOICE)) == 0);
    int recv_frames = 1; // ignore previously received
    for (;recv_frames < N_FRAMES;++recv_frames)
        sumsamples_pregain += GetAudioBlockSamplesSum(ttclient, TT_MUXED_USERID, STREAMTYPE_VOICE);

    // AudioMuxer underflow
    REQUIRE(!WaitForEvent(ttclient, CLIENTEVENT_USER_AUDIOBLOCK, chan.audiocodec.opus.nTxIntervalMSec * 2));

    // double gain
    REQUIRE(TT_SetSoundInputGainLevel(ttclient, TT_GetSoundInputGainLevel(ttclient) * 2));
    ab.uSampleIndex = ab.nSamples;
    REQUIRE(TT_InsertAudioBlock(ttclient, &ab));

    int sumsamples_postgain = 0;
    for (recv_frames=0;recv_frames < N_FRAMES;++recv_frames)
        sumsamples_postgain += GetAudioBlockSamplesSum(ttclient, TT_MUXED_USERID, STREAMTYPE_VOICE);

    REQUIRE(sumsamples_pregain * 1.9 < sumsamples_postgain);
}

TEST_CASE("FixedJitterBuffer")
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    uint32_t const fixeddelay = 240;

    JitterConfig jitterconf{};
    jitterconf.nFixedDelayMSec = fixeddelay;
    jitterconf.bUseAdativeDejitter = 0;
    jitterconf.nMaxAdaptiveDelayMSec = 10000;

    TT_SetUserJitterControl(rxclient, TT_GetMyUserID(txclient), STREAMTYPE_VOICE, &jitterconf);

    REQUIRE(TT_DBG_SetSoundInputTone(txclient, STREAMTYPE_VOICE, 500));
    REQUIRE(TT_EnableVoiceTransmission(txclient, true));

    auto voicestart = [&](TTMessage msg)
    {
        return msg.nClientEvent == CLIENTEVENT_USER_STATECHANGE &&
               msg.user.nUserID == TT_GetMyUserID(txclient) &&
               (msg.user.uUserState & USERSTATE_VOICE) == USERSTATE_VOICE;
    };

    uint32_t const starttime = GETTIMESTAMP();
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE, voicestart));

    uint32_t const endtime = GETTIMESTAMP();
    uint32_t const delay = (endtime - starttime);
    INFO("Measured voice delay is " << delay);

    REQUIRE((delay >= fixeddelay));
    //Measuring the maximum deviation of the delay is not reliably possible because the CLIENTEVENT_USER_STATECHANGE is detected/notified on it's own timer.
}

TEST_CASE("SetGetJitterBufferControl")
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    uint32_t const fixeddelay = 240;

    JitterConfig jitterconf_in{};
    jitterconf_in.nFixedDelayMSec = fixeddelay;
    jitterconf_in.bUseAdativeDejitter = 0;
    jitterconf_in.nMaxAdaptiveDelayMSec = 10000;
    jitterconf_in.nActiveAdaptiveDelayMSec = 800;

    TT_SetUserJitterControl(rxclient, TT_GetMyUserID(txclient), STREAMTYPE_VOICE, &jitterconf_in);

    JitterConfig jitterconf_out{};
    TT_GetUserJitterControl(rxclient, TT_GetMyUserID(txclient), STREAMTYPE_VOICE, &jitterconf_out);

    REQUIRE(jitterconf_out.nFixedDelayMSec == jitterconf_out.nFixedDelayMSec);
    REQUIRE(jitterconf_out.bUseAdativeDejitter == jitterconf_out.bUseAdativeDejitter);
    REQUIRE(jitterconf_out.nMaxAdaptiveDelayMSec == jitterconf_out.nMaxAdaptiveDelayMSec);
    REQUIRE(jitterconf_out.nActiveAdaptiveDelayMSec == jitterconf_out.nActiveAdaptiveDelayMSec);
}

#if defined(ENABLE_VPX)
TEST_CASE("StreamVideoFile")
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    VideoCodec vid = {};
    vid.nCodec = WEBM_VP8_CODEC;
    vid.webm_vp8.nRcTargetBitrate = 128;
    vid.webm_vp8.nEncodeDeadline = WEBM_VPX_DL_REALTIME;

#if defined(WIN32)
    std::array<TTCHAR, TT_STRLEN> filename{};
    tstrsncpy(filename.data(), TTEXT("testdata/Video/EasterFlowers.wmv"), filename.size());
#else
    std::array<TTCHAR, TT_STRLEN> filename{};
    tstrsncpy(filename.data(), TTEXT("testdata/Video/MOV03830.MPG"), filename.size());
#endif

    REQUIRE(TT_StartStreamingMediaFileToChannel(txclient, filename.data(), &vid));

    TTMessage msg;
    bool stop = false;
    while (!stop)
    {
        REQUIRE(WaitForEvent(txclient, CLIENTEVENT_STREAM_MEDIAFILE, msg));
        switch(msg.mediafileinfo.nStatus)
        {
        case MFS_PLAYING :
            break;
        case MFS_FINISHED :
            stop = true;
            break;
        default :
            break;
        }

        if (WaitForEvent(rxclient, CLIENTEVENT_USER_MEDIAFILE_VIDEO, msg, 0))
        {
            auto *vb = TT_AcquireUserMediaVideoFrame(rxclient, msg.nSource);
            if (vb != nullptr)
            {
                REQUIRE(TT_ReleaseUserMediaVideoFrame(rxclient, vb));
            }
        }
    }
}
#endif /* ENABLE_VPX */

TEST_CASE("ReactorDeadlock_BUG")
{
    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = 2;
    mfi.audioFmt.nSampleRate = 48000;
    tstrncpy(mfi.szFileName, TTEXT("temp.wav"), TT_STRLEN);
    mfi.uDurationMSec = 1000;
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 500));

    MediaFilePlayback mfp = {};
    mfp.audioPreprocessor.nPreprocessor = NO_AUDIOPREPROCESSOR;
    mfp.bPaused = FALSE;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
    TTMessage msg;
    INT32 playid = 0;

    TTInstPtr ttclient(TT_InitTeamTalkPoll());
    REQUIRE(InitSound(ttclient));
    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(ttclient));
    playid = TT_InitLocalPlayback(ttclient, TTEXT("temp.wav"), &mfp);
    REQUIRE(playid > 0);
    for (int i=0;i<10;++i)
    {
        REQUIRE(TT_InitLocalPlayback(ttclient, TTEXT("temp.wav"), &mfp) > 0);
        WaitForEvent(ttclient, CLIENTEVENT_NONE, 10);
    }

    bool done = false;
    while(WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg) && !done)
    {
        switch (msg.mediafileinfo.nStatus)
        {
        default :
        case MFS_FINISHED :
            if (playid == msg.nSource)
                done = true;
            break;
        case MFS_PLAYING :
            break;
        }
    }
    REQUIRE(TT_Disconnect(ttclient));
}

TEST_CASE("LocalPlaybackEventOrder")
{
    std::vector<MediaFileInfo> mfis;
    for (int const duration : {10, 20, 50, 80, 120})
    {
        MediaFileInfo mfi = {};
        mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
        mfi.audioFmt.nChannels = 2;
        mfi.audioFmt.nSampleRate = 48000;
        tsnprintf(mfi.szFileName, TT_STRLEN, TTEXT("temp_%d.wav"), duration);
        mfi.uDurationMSec = duration;
        REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 500));
        mfis.push_back(mfi);
    }

    MediaFilePlayback mfp = {};
    mfp.audioPreprocessor.nPreprocessor = NO_AUDIOPREPROCESSOR;
    mfp.bPaused = FALSE;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
    auto ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient));

    for (auto mfi : mfis)
    {
        TTMessage msg;
        INT32 playid = 0;
        bool done = false;
        bool gotmsg = false;
        int started = 0;
        int waittime = DEFWAIT;

        playid = TT_InitLocalPlayback(ttclient, mfi.szFileName, &mfp);
        REQUIRE(playid > 0);
        while ((gotmsg = WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, waittime)))
        {
            REQUIRE(msg.nSource == playid);
            switch (msg.mediafileinfo.nStatus)
            {
            case MFS_STARTED :
                started++;
                REQUIRE(started == 1);
                REQUIRE(!done);
                break;
            case MFS_FINISHED :
                REQUIRE(!done);
                done = true;
                waittime = mfi.uDurationMSec * 2;
                break;
            default :
                // no event should take place after MFS_FINISHED
                REQUIRE(!done);
                break;
            }
        }
        REQUIRE(!gotmsg);
        REQUIRE(done);
        REQUIRE(started == 1);
    }
}

TEST_CASE("LocalPlaybackPerformance")
{
    constexpr auto IN_SAMPLERATE = 48000;
    constexpr auto IN_CHANNELS = 2;
    constexpr auto IN_FRAMESIZE = static_cast<int>(IN_SAMPLERATE * .01);

    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = IN_CHANNELS;
    mfi.audioFmt.nSampleRate = IN_SAMPLERATE;
    mfi.uDurationMSec = 100;
    tstrncpy(mfi.szFileName, TTEXT("TTPlayOpusOgg.wav"), TT_STRLEN);
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 500));

    TTInstPtr ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient));

    MediaFilePlayback mfp = {};
    mfp.audioPreprocessor.nPreprocessor = NO_AUDIOPREPROCESSOR;
    mfp.bPaused = FALSE;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;

    bool stop = false;
    bool started = false;
    bool paused = false;
    TTMessage msg;
    INT32 session = 0;
    uint32_t durationMSec = GETTIMESTAMP();
    uint32_t startupMSec = GETTIMESTAMP();

    // test duration of OpusFileStreamer playback
    session = TT_InitLocalPlayback(ttclient, mfi.szFileName, &mfp);
    REQUIRE(session > 0);

    while (!stop && WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, DEFWAIT))
    {
        switch (msg.mediafileinfo.nStatus)
        {
        case MFS_STARTED:
            REQUIRE(msg.mediafileinfo.uElapsedMSec == 0);
            REQUIRE(!started);
            started = true;
            std::cout << "Startup time: " << GETTIMESTAMP() - startupMSec << std::endl;
            break;
        case MFS_PLAYING:
            break;
        case MFS_FINISHED:
            REQUIRE(!stop);
            stop = true;
            break;
        default:
            break;
        }
    }
    REQUIRE(started);
    REQUIRE(stop);
    std::cout << "Duration time: " << GETTIMESTAMP() - durationMSec << std::endl;

    started = stop = false;
    mfp.bPaused = TRUE;
    session = TT_InitLocalPlayback(ttclient, mfi.szFileName, &mfp);
    REQUIRE(session > 0);
    durationMSec = startupMSec = GETTIMESTAMP();
    mfp.bPaused = FALSE;
    REQUIRE(TT_UpdateLocalPlayback(ttclient, session, &mfp));

    while (!stop && WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, DEFWAIT))
    {
        switch (msg.mediafileinfo.nStatus)
        {
        case MFS_PAUSED :
            break;
        case MFS_STARTED:
            REQUIRE(msg.mediafileinfo.uElapsedMSec == 0);
            REQUIRE(!started);
            started = true;
            std::cout << "Startup time: " << GETTIMESTAMP() - startupMSec << std::endl;
            break;
        case MFS_PLAYING:
            break;
        case MFS_FINISHED:
            REQUIRE(!stop);
            stop = true;
            break;
        default:
            break;
        }
    }

    REQUIRE(started);
    REQUIRE(stop);
    std::cout << "Duration time: " << GETTIMESTAMP() - durationMSec << std::endl;

}

TEST_CASE("StreamMediaToAudioBlock")
{
    auto txclient = InitTeamTalk();
    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    auto rxclient = InitTeamTalk();
    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = 2;
    mfi.audioFmt.nSampleRate = 48000;
    mfi.uDurationMSec = 10 * 1000;
    tstrncpy(mfi.szFileName, TTEXT("streamfile.wav"), TT_STRLEN);
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 500));

    REQUIRE(TT_EnableAudioBlockEvent(txclient, TT_LOCAL_USERID, STREAMTYPE_MEDIAFILE_AUDIO, TRUE));
    REQUIRE(TT_StartStreamingMediaFileToChannel(txclient, mfi.szFileName, nullptr));

    TTMessage msg;
    REQUIRE(WaitForEvent(txclient, CLIENTEVENT_USER_AUDIOBLOCK, msg));
    REQUIRE(msg.nStreamType == STREAMTYPE_MEDIAFILE_AUDIO);
    REQUIRE(msg.nSource == TT_LOCAL_USERID);
    auto *ab = TT_AcquireUserAudioBlock(txclient, STREAMTYPE_MEDIAFILE_AUDIO, TT_LOCAL_USERID);
    REQUIRE(ab);
    REQUIRE(TT_ReleaseUserAudioBlock(txclient, ab));
}

TEST_CASE("LocalPlaybackToAudioBlock")
{
    auto txclient = InitTeamTalk();
    REQUIRE(InitSound(txclient));

    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = 2;
    mfi.audioFmt.nSampleRate = 48000;
    mfi.uDurationMSec = 100 * 1000;
    tstrncpy(mfi.szFileName, TTEXT("playbackfile.wav"), TT_STRLEN);
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 500));

    MediaFilePlayback mfp = {};
    mfp.bPaused = TRUE;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
    auto sessionid = TT_InitLocalPlayback(txclient, mfi.szFileName, &mfp);
    REQUIRE(sessionid > 0);
    REQUIRE(TT_EnableAudioBlockEvent(txclient, sessionid, STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO, TRUE));

    mfp.bPaused = FALSE;
    REQUIRE(TT_UpdateLocalPlayback(txclient, sessionid, &mfp));

    TTMessage msg;
    REQUIRE(WaitForEvent(txclient, CLIENTEVENT_USER_AUDIOBLOCK, msg));
    REQUIRE(msg.nStreamType == STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO);
    REQUIRE(msg.nSource == sessionid);
    auto *ab = TT_AcquireUserAudioBlock(txclient, STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO, sessionid);
    REQUIRE(ab);
    REQUIRE(TT_ReleaseUserAudioBlock(txclient, ab));
    REQUIRE(TT_StopLocalPlayback(txclient, sessionid));

    REQUIRE(TT_EnableAudioBlockEvent(txclient, sessionid, STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO, FALSE));

    while (WaitForEvent(txclient, CLIENTEVENT_USER_AUDIOBLOCK, msg, 0))
    {
        REQUIRE(msg.nStreamType == STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO);
        REQUIRE(TT_AcquireUserAudioBlock(txclient, STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO, msg.nSource) == nullptr);
    }

    // get all playback sessions
    REQUIRE(TT_EnableAudioBlockEvent(txclient, TT_LOCAL_USERID, STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO, TRUE));

    std::set<INT32> allsessions;
    std::set<INT32> sessions;
    for (int i=0;i<10;i++)
    {
        sessionid = TT_InitLocalPlayback(txclient, mfi.szFileName, &mfp);
        REQUIRE(sessionid > 0);
        sessions.insert(sessionid);
        allsessions.insert(sessionid);
    }

    while ((!sessions.empty()) && WaitForEvent(txclient, CLIENTEVENT_USER_AUDIOBLOCK, msg))
    {
        REQUIRE(msg.nStreamType == STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO);
        ab = TT_AcquireUserAudioBlock(txclient, STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO, msg.nSource);
        REQUIRE(ab);
        REQUIRE(TT_ReleaseUserAudioBlock(txclient, ab));
        sessions.erase(msg.nSource);
    }

    while (TT_InitLocalPlayback(txclient, mfi.szFileName, &mfp) > 0)
    {
        while (WaitForEvent(txclient, CLIENTEVENT_USER_AUDIOBLOCK, msg, 0))
        {
            REQUIRE(msg.nStreamType == STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO);
            ab = TT_AcquireUserAudioBlock(txclient, STREAMTYPE_LOCALMEDIAPLAYBACK_AUDIO, msg.nSource);
            REQUIRE(ab);
            REQUIRE(TT_ReleaseUserAudioBlock(txclient, ab));
        }
    }

    REQUIRE(TT_StopLocalPlayback(txclient, *allsessions.rbegin()));
    REQUIRE(TT_StopLocalPlayback(txclient, *allsessions.begin()));

    REQUIRE(TT_InitLocalPlayback(txclient, mfi.szFileName, &mfp) > 0);
    REQUIRE(TT_InitLocalPlayback(txclient, mfi.szFileName, &mfp) > 0);
}

TEST_CASE("LocalPlaybackDisconnect")
{
    auto txclient = InitTeamTalk();
    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = 2;
    mfi.audioFmt.nSampleRate = 48000;
    mfi.uDurationMSec = 1000;
    tstrncpy(mfi.szFileName, TTEXT("playbackfile.wav"), TT_STRLEN);
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 500));

    MediaFilePlayback mfp = {};
    mfp.bPaused = FALSE;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
    auto sessionid = TT_InitLocalPlayback(txclient, mfi.szFileName, &mfp);
    REQUIRE(sessionid > 0);

    TTMessage msg;
    REQUIRE(WaitForEvent(txclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
    REQUIRE(msg.mediafileinfo.nStatus == MFS_STARTED);
    REQUIRE(WaitForEvent(txclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
    REQUIRE(msg.mediafileinfo.nStatus == MFS_PLAYING);
    REQUIRE(TT_Disconnect(txclient));

    while (WaitForEvent(txclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg) && msg.mediafileinfo.nStatus == MFS_PLAYING);
    REQUIRE(msg.mediafileinfo.nStatus == MFS_FINISHED);
}

TEST_CASE("LocalPlaybackSharedDevice")
{
    auto ttclient = InitTeamTalk();
    InitSound(ttclient, SHARED_INPUT_OUTPUT);

    MediaFileInfo mfi = {};;
    tstrncpy(mfi.szFileName, TTEXT("hest.wav"), TT_STRLEN);;
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nSampleRate = 48000;
    mfi.audioFmt.nChannels = 2;
    mfi.uDurationMSec = 1000;
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 600));

    // Call TT_InitLocalPlayback for file 1, PAUSE=FALSE
    MediaFilePlayback mfp = {};
    mfp.bPaused = 0;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;

    int sessionid = TT_InitLocalPlayback(ttclient, mfi.szFileName, &mfp);
    REQUIRE(sessionid > 0);

    TTMessage msg;
    while (WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, DEFWAIT) &&
           msg.mediafileinfo.nStatus != MFS_FINISHED);

    // Call TT_InitLocalPlayback for file 1, PAUSE=TRUE (session = X)
    mfp.bPaused = 1;
    sessionid = TT_InitLocalPlayback(ttclient, mfi.szFileName, &mfp);

    // Call TT_InitLocalPlayback for file 2, PAUSE=FALSE
    mfp.bPaused = 0;
    int sessionid2 = TT_InitLocalPlayback(ttclient, mfi.szFileName, &mfp);
    REQUIRE(sessionid2 > 0);
    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, DEFWAIT));
    REQUIRE(sessionid2 == msg.nSource);
    REQUIRE(MFS_STARTED == msg.mediafileinfo.nStatus);
    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, DEFWAIT));
    REQUIRE(MFS_PLAYING == msg.mediafileinfo.nStatus);
    while (WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, DEFWAIT) &&
           msg.mediafileinfo.nStatus != MFS_FINISHED) {
        REQUIRE(sessionid2 == msg.nSource);
    }

    // Call TT_InitLocalPlayback for file 2, PAUSE=TRUE
    mfp.bPaused = 1;
    sessionid2 = TT_InitLocalPlayback(ttclient, mfi.szFileName, &mfp);

    // Call TT_UpdateLocalPlayback for session X => Crash
    mfp.bPaused = 0;
    REQUIRE(TT_UpdateLocalPlayback(ttclient, sessionid, &mfp));
    while (WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, DEFWAIT)) {
        if (msg.nSource == sessionid && msg.mediafileinfo.nStatus == MFS_FINISHED)
            break;
    }
}

TEST_CASE("LocalPlaybackOnOffSound")
{
    auto ttclient = InitTeamTalk();
    InitSound(ttclient);

    // Call TT_InitLocalPlayback for file 1, PAUSE=FALSE
    MediaFilePlayback mfp = {};
    mfp.bPaused = 0;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
    int i = 1;
    while ((i--) != 0)
    {
        int const onid = TT_InitLocalPlayback(ttclient, TTEXT("testdata/Opus/on.ogg"), &mfp);
        REQUIRE(onid > 0);
        WaitForEvent(ttclient, CLIENTEVENT_NONE, 1000);
        int const offid = TT_InitLocalPlayback(ttclient, TTEXT("testdata/Opus/off.ogg"), &mfp);
        REQUIRE(offid > 0);
        WaitForEvent(ttclient, CLIENTEVENT_NONE, 1000);
    }
}

TEST_CASE("LocalPlaybackOnOffPause")
{
    auto ttclient = InitTeamTalk();
    InitSound(ttclient);

    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("TTClient")));
    REQUIRE(JoinRoot(ttclient));

    TTMessage msg;
    MediaFilePlayback mfp = {};
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;

    // cache both sounds for initial playback
    mfp.bPaused = 1;
    int onid = TT_InitLocalPlayback(ttclient, TTEXT("testdata/Opus/on.ogg"), &mfp);
    REQUIRE(onid > 0);

    int offid = TT_InitLocalPlayback(ttclient, TTEXT("testdata/Opus/off.ogg"), &mfp);
    REQUIRE(offid > 0);

    int i = 20;
    while ((i--) != 0)
    {
        // Play cached on.ogg
        mfp.bPaused = 0;
        REQUIRE(TT_UpdateLocalPlayback(ttclient, onid, &mfp));

        while (WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg) && msg.mediafileinfo.nStatus != MFS_FINISHED);
        REQUIRE(msg.nSource == onid);

        // cache on.ogg for next playback
        mfp.bPaused = 1;
        onid = TT_InitLocalPlayback(ttclient, TTEXT("testdata/Opus/on.ogg"), &mfp);
        REQUIRE(onid > 0);

        WaitForEvent(ttclient, CLIENTEVENT_NONE, msg, 1000);

        // Play cached off.ogg
        mfp.bPaused = 0;
        REQUIRE(TT_UpdateLocalPlayback(ttclient, offid, &mfp));

        while (WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg) && msg.mediafileinfo.nStatus != MFS_FINISHED);
        REQUIRE(msg.nSource == offid);

        // cache off.ogg for next playback
        mfp.bPaused = 1;
        offid = TT_InitLocalPlayback(ttclient, TTEXT("testdata/Opus/off.ogg"), &mfp);
        REQUIRE(offid > 0);

        WaitForEvent(ttclient, CLIENTEVENT_NONE, msg, 1000);
    }
}

TEST_CASE("FirstVoiceStreamPacket")
{
    auto txclient = InitTeamTalk();
    auto rxclient = InitTeamTalk();

    REQUIRE(InitSound(txclient));
    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("TxClient")));
    REQUIRE(JoinRoot(txclient));

    REQUIRE(InitSound(rxclient));
    REQUIRE(Connect(rxclient));
    REQUIRE(Login(rxclient, TTEXT("RxClient")));
    REQUIRE(JoinRoot(rxclient));

    auto firstvoicepacket = [&](TTMessage msg)
    {
        return msg.nClientEvent == CLIENTEVENT_USER_FIRSTVOICESTREAMPACKET &&
               msg.user.nUserID == TT_GetMyUserID(txclient);
    };

    auto voicestart = [&](TTMessage msg)
    {
        return msg.nClientEvent == CLIENTEVENT_USER_STATECHANGE &&
               msg.user.nUserID == TT_GetMyUserID(txclient) &&
               (msg.user.uUserState & USERSTATE_VOICE) == USERSTATE_VOICE;
    };

    //Set fixed Jitter buffer config
    uint32_t const fixeddelay = 240;
    JitterConfig jitterconf = {};
    jitterconf.nFixedDelayMSec = fixeddelay;
    jitterconf.bUseAdativeDejitter = 0;
    jitterconf.nMaxAdaptiveDelayMSec = 10000;
    jitterconf.nActiveAdaptiveDelayMSec = 800;

    TT_SetUserJitterControl(rxclient, TT_GetMyUserID(txclient), STREAMTYPE_VOICE, &jitterconf);

    /************************************************/
    /*  Part one - fixed jitter buffer              */
    /************************************************/

    //start voice
    REQUIRE(TT_EnableVoiceTransmission(txclient, true));

    //Wait for first packet notification
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_FIRSTVOICESTREAMPACKET, firstvoicepacket));
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE, voicestart));

    //Close voice and wait for it to end
    REQUIRE(TT_EnableVoiceTransmission(txclient, false));
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE));

    /************************************************/
    /* Part Two - fixed jitter buffer but set active adaptive control */
    /************************************************/

    //Set fixed + adaptive Jitter buffer config but don't allow adaptive jitter control
    uint32_t const adaptivedelay = 760;
    jitterconf.nActiveAdaptiveDelayMSec = adaptivedelay;

    TT_SetUserJitterControl(rxclient, TT_GetMyUserID(txclient), STREAMTYPE_VOICE, &jitterconf);

    //start voice
    REQUIRE(TT_EnableVoiceTransmission(txclient, true));
    //Wait for first packet notification
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_FIRSTVOICESTREAMPACKET, firstvoicepacket));
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE, voicestart));

    //Close voice and wait for it to end
    REQUIRE(TT_EnableVoiceTransmission(txclient, false));
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE));

    /************************************************/
    /* Part Three - Allow adaptive jitter buffer    */
    /************************************************/

    //Set fixed + adaptive Jitter buffer config but don't allow adaptive jitter control
    jitterconf.bUseAdativeDejitter = 1;

    TT_SetUserJitterControl(rxclient, TT_GetMyUserID(txclient), STREAMTYPE_VOICE, &jitterconf);

    //start voice
    REQUIRE(TT_EnableVoiceTransmission(txclient, true));
    //Wait for first packet notification
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_FIRSTVOICESTREAMPACKET, firstvoicepacket));
    REQUIRE(WaitForEvent(rxclient, CLIENTEVENT_USER_STATECHANGE, voicestart));
}

TEST_CASE("SeeFilesAfterMove")
{
    auto admin = InitTeamTalk();
    REQUIRE(Connect(admin));
    REQUIRE(Login(admin, TTEXT("admin"), USER_ADMIN_USERNAME, USER_ADMIN_PASSWORD));
    REQUIRE(JoinRoot(admin));

    auto ttclient = InitTeamTalk();
    REQUIRE(Connect(ttclient));
    REQUIRE(Login(ttclient, TTEXT("guest")));
    REQUIRE(JoinRoot(ttclient));

    AudioCodec codec;
    codec.nCodec = NO_CODEC;
    auto chan = MakeChannel(admin, TTEXT("SeeFilesAfterMove"), TT_GetRootChannelID(admin), codec);
    chan.nMaxUsers = 100;
    chan.nDiskQuota = 1024*1024;
    REQUIRE(WaitForCmdSuccess(admin, TT_DoMakeChannel(admin, &chan)));

    int const chanid = TT_GetChannelIDFromPath(admin, TTEXT("SeeFilesAfterMove"));
    REQUIRE(chanid > 0);

    std::array<TTCHAR, TT_STRLEN> filename{};
    tstrsncpy(filename.data(), TTEXT("testdata/Opus/giana.ogg"), filename.size());

    REQUIRE(WaitForCmdSuccess(admin, TT_DoSendFile(admin, chanid, filename.data())));

    REQUIRE(WaitForEvent(admin, CLIENTEVENT_CMD_FILE_NEW));

    REQUIRE(WaitForCmdSuccess(admin, TT_DoMoveUser(admin, TT_GetMyUserID(ttclient), chanid)));

    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_CMD_FILE_NEW));
}

TEST_CASE("SeekPrecision")
{
    std::array<TTCHAR, TT_STRLEN> filename{};
    tstrsncpy(filename.data(), TTEXT("testdata/Opus/giana.ogg"), filename.size());

    auto ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient));

    MediaFilePlayback mfp = {};
    mfp.bPaused = FALSE;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;

    auto session = TT_InitLocalPlayback(ttclient, filename.data(), &mfp);
    REQUIRE(session > 0);

    TTMessage msg;
    bool stop = false;
    while (!stop)
    {
        REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
        switch (msg.mediafileinfo.nStatus)
        {
        case MFS_PLAYING :
            // std::cout << "Playing at " << msg.mediafileinfo.uElapsedMSec << std::endl;
            if (msg.mediafileinfo.uElapsedMSec >= 2440)
            {
                mfp.bPaused = TRUE;
                REQUIRE(TT_UpdateLocalPlayback(ttclient, session, &mfp));
            }
            break;
        case MFS_PAUSED :
            mfp.bPaused = FALSE;
            mfp.uOffsetMSec = 988;
            REQUIRE(TT_UpdateLocalPlayback(ttclient, session, &mfp));
            stop = true;
            // std::cout << "Paused at " << msg.mediafileinfo.uElapsedMSec << std::endl;
            break;
        default :
            break;
        }
    }

    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
    REQUIRE(msg.mediafileinfo.nStatus == MFS_STARTED);
    REQUIRE(std::abs(int32_t(msg.mediafileinfo.uElapsedMSec - mfp.uOffsetMSec)) <= 120);
    // std::cout << "Started at " << msg.mediafileinfo.uElapsedMSec << std::endl;
    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
    REQUIRE(msg.mediafileinfo.nStatus == MFS_PLAYING);
    REQUIRE(std::abs(int32_t(msg.mediafileinfo.uElapsedMSec - mfp.uOffsetMSec)) <= 240);
    // std::cout << "Playing at " << msg.mediafileinfo.uElapsedMSec << std::endl;
    REQUIRE(WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg));
    REQUIRE(msg.mediafileinfo.nStatus == MFS_PLAYING);
    REQUIRE(std::abs(int32_t(msg.mediafileinfo.uElapsedMSec - mfp.uOffsetMSec)) <= 360);
    // std::cout << "Playing at " << msg.mediafileinfo.uElapsedMSec << std::endl;
}

TEST_CASE( "TextMessageStrLength" )
{
    auto client = InitTeamTalk();

    REQUIRE(Connect(client));
    REQUIRE(Login(client, TTEXT("TxClient")));

    TextMessage txtmsg = {};
    txtmsg.nMsgType = MSGTYPE_USER;
    txtmsg.nToUserID = TT_GetMyUserID(client);

    for (size_t i=0;i<TT_STRLEN-1;++i)
        txtmsg.szMessage[i] = static_cast<TTCHAR>('A') + (i % 10);
    REQUIRE(TT_DoTextMessage(client, &txtmsg) >= 0);
    TTMessage msg;
    REQUIRE(WaitForEvent(client, CLIENTEVENT_CMD_USER_TEXTMSG, msg));
    REQUIRE(ACE_OS::strlen(msg.textmessage.szMessage) == TT_STRLEN-1);
    for (size_t i=0;i<TT_STRLEN;++i)
        REQUIRE(txtmsg.szMessage[i] == msg.textmessage.szMessage[i]);

    // text max string length for non-UTF-8
    tstring str = txtmsg.szMessage;
    REQUIRE(TT_DoChangeNickname(client, str.c_str()) > 0);
    REQUIRE(WaitForEvent(client, CLIENTEVENT_CMD_USER_UPDATE, msg));
    REQUIRE(tstring(msg.user.szNickname) == str);

    // text exceeded max string for non-UTF-8
    for (size_t i=0;i<TT_STRLEN-1;++i)
        str += static_cast<TTCHAR>('A') + (i % 10);
    REQUIRE(TT_DoChangeNickname(client, str.c_str()) > 0);
    REQUIRE(WaitForEvent(client, CLIENTEVENT_CMD_USER_UPDATE, msg));
    str = str.substr(0, TT_STRLEN-1);
    REQUIRE(tstring(msg.user.szNickname) == str);

    // ensure UTF-8 string is cut correctly
    str = txtmsg.szMessage;
    str = str.substr(0, str.length() - 1);
    size_t const orgsize = str.length();
    str += TTEXT("🔥");
    REQUIRE(TT_DoChangeNickname(client, str.c_str()) > 0);
    REQUIRE(WaitForEvent(client, CLIENTEVENT_CMD_USER_UPDATE, msg));
    str = str.substr(0, orgsize);
    REQUIRE(tstring(msg.user.szNickname) == str);
}

TEST_CASE( "User account local time check" )
{
    auto client = InitTeamTalk();

    REQUIRE(Connect(client));
    REQUIRE(Login(client, TTEXT("Admin"), USER_ADMIN_USERNAME, USER_ADMIN_PASSWORD));

    REQUIRE(TT_DoListUserAccounts(client, 0, 100) > 0);

    while (true) {
        TTMessage msg;
        REQUIRE(WaitForEvent(client, CLIENTEVENT_CMD_USERACCOUNT, msg));
        UserAccount account = msg.useraccount;
        if (tstring(account.szUsername) == TTEXT("guest")) {
            REQUIRE(account.szLastModified == tstring(TTEXT("2021/08/17 18:39")));
            break;
        }
    }
}

TEST_CASE( "Ban local time check" )
{
    auto client = InitTeamTalk();

    REQUIRE(Connect(client));
    REQUIRE(Login(client, TTEXT("Admin"), USER_ADMIN_USERNAME, USER_ADMIN_PASSWORD));

    REQUIRE(TT_DoListBans(client, 0, 0, 100) > 0);

    while (true) {
        TTMessage msg;
        REQUIRE(WaitForEvent(client, CLIENTEVENT_CMD_BANNEDUSER, msg));
        BannedUser ban = msg.banneduser;
        if (tstring(ban.szNickname) == TTEXT("Vader")) {
            REQUIRE(ban.szBanTime == tstring(TTEXT("2026/04/28 19:31")));
            break;
        }
    }
}

#if defined(ENABLE_OPUSTOOLS) && defined(ENABLE_OPUS)

TEST_CASE("TTPlayOpusOgg")
{
    constexpr auto IN_SAMPLERATE = 48000;
    constexpr auto IN_CHANNELS = 2;
    constexpr auto IN_FRAMESIZE = static_cast<int>(IN_SAMPLERATE * .01);

    MediaFileInfo mfi = {};
    mfi.audioFmt.nAudioFmt = AFF_WAVE_FORMAT;
    mfi.audioFmt.nChannels = IN_CHANNELS;
    mfi.audioFmt.nSampleRate = IN_SAMPLERATE;
    mfi.uDurationMSec = 5 * 1000;
    tstrncpy(mfi.szFileName, TTEXT("TTPlayOpusOgg.wav"), TT_STRLEN);

    std::array<TTCHAR, TT_STRLEN> szFilename{};
    tstrsncpy(szFilename.data(), TTEXT("TTPlayOpusOgg.ogg"), szFilename.size());
    CreateOpusFile(mfi, szFilename.data(), IN_FRAMESIZE);

    TTInstPtr ttclient = InitTeamTalk();
    REQUIRE(InitSound(ttclient));

    MediaFilePlayback mfp = {};
    mfp.audioPreprocessor.nPreprocessor = NO_AUDIOPREPROCESSOR;
    mfp.bPaused = FALSE;
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;

    bool stop = false;
    bool started = false;
    bool paused = false;
    TTMessage msg;
    INT32 session = 0;
    uint32_t durationMSec = 0;

    // test duration of OpusFileStreamer playback
    session = TT_InitLocalPlayback(ttclient, szFilename.data(), &mfp);
    REQUIRE(session > 0);

    while (!stop && WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, DEFWAIT))
    {
        switch(msg.mediafileinfo.nStatus)
        {
        case MFS_STARTED :
            REQUIRE(msg.mediafileinfo.uElapsedMSec == 0);
            REQUIRE(!started);
            started = true;
            break;
        case MFS_PLAYING :
            break;
        case MFS_FINISHED :
            REQUIRE(!stop);
            stop = true;
            break;
        default :
            break;
        }
    }
    REQUIRE(started);
    REQUIRE(stop);

    // test seek-feature of OpusFileStreamer playback
    mfp.uOffsetMSec = mfi.uDurationMSec / 2;
    session = TT_InitLocalPlayback(ttclient, szFilename.data(), &mfp);
    REQUIRE(session > 0);
    durationMSec = GETTIMESTAMP();
    stop = false;
    started = false;
    while (!stop && WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, DEFWAIT))
    {
        switch(msg.mediafileinfo.nStatus)
        {
        case MFS_STARTED :
            REQUIRE(std::abs(int(msg.mediafileinfo.uElapsedMSec - mfp.uOffsetMSec)) <= PCM16_SAMPLES_DURATION(IN_FRAMESIZE, IN_SAMPLERATE));
            REQUIRE(!started);
            started = true;
            break;
        case MFS_PLAYING :
            break;
        case MFS_FINISHED :
            REQUIRE(!stop);
            stop = true;
            break;
        default :
            break;
        }
    }
    REQUIRE(started);
    REQUIRE(stop);
    durationMSec = GETTIMESTAMP() - durationMSec;
    // precision reduced due to GitHub CI being slow
    REQUIRE(int(durationMSec) < int(mfi.uDurationMSec));

    // test pause-feature of OpusFileStreamer playback
    mfp.uOffsetMSec = TT_MEDIAPLAYBACK_OFFSET_IGNORE;
    session = TT_InitLocalPlayback(ttclient, szFilename.data(), &mfp);
    REQUIRE(session > 0);
    stop = false;
    started = false;
    paused = false;
    durationMSec = GETTIMESTAMP();
    constexpr int PAUSE_DURATION_MSEC = 1000;
    while (!stop && WaitForEvent(ttclient, CLIENTEVENT_LOCAL_MEDIAFILE, msg, DEFWAIT))
    {
        switch(msg.mediafileinfo.nStatus)
        {
        case MFS_STARTED :
            REQUIRE(!started);
            started = true;
            break;
        case MFS_PLAYING :
            if (!paused && msg.mediafileinfo.uElapsedMSec >= mfi.uDurationMSec / 2)
            {
                mfp.bPaused = TRUE;
                REQUIRE(TT_UpdateLocalPlayback(ttclient, session, &mfp));
            }
            break;
        case MFS_PAUSED :
            REQUIRE(!paused);
            paused = true;
            WaitForEvent(ttclient, CLIENTEVENT_NONE, msg, PAUSE_DURATION_MSEC);
            mfp.bPaused = FALSE;
            REQUIRE(TT_UpdateLocalPlayback(ttclient, session, &mfp));
            started = false;
            break;
        case MFS_FINISHED :
            REQUIRE(!stop);
            stop = true;
            break;
        default :
            break;
        }
    }
    REQUIRE(started);
    REQUIRE(stop);
    REQUIRE(paused);
    durationMSec = GETTIMESTAMP() - durationMSec;
    // precision reduced due to GitHub CI being slow
    constexpr int DURATION_TOLERANCE_MSEC = 500;
    REQUIRE(int(durationMSec) >= int(mfi.uDurationMSec + PAUSE_DURATION_MSEC - PAUSE_DURATION_MSEC));
}

TEST_CASE("TTPlayFFmpegOpus")
{
    std::array<TTCHAR, TT_STRLEN> filename{};
    tstrsncpy(filename.data(), TTEXT("testdata/Opus/giana.ogg"), filename.size());
    OpusDecFile odf;
    REQUIRE(odf.Open(filename.data()));

    WavePCMFile wavfile;
    REQUIRE(wavfile.NewFile(TTEXT("giana.wav"), odf.GetSampleRate(), odf.GetChannels()));
    std::vector<short> buf(static_cast<size_t>(odf.GetSampleRate()) * odf.GetChannels());
    int samples = 0;
    int framesize = 0;
    while ((samples = odf.Decode(buf.data(), odf.GetSampleRate())) > 0)
    {
        wavfile.AppendSamples(buf.data(), samples);
        REQUIRE((framesize == 0 || framesize == samples)); // assume same framesize
        framesize = samples;
    }
    wavfile.Close();

    MediaFileInfo mfi;
    REQUIRE(TT_GetMediaFileInfo(TTEXT("giana.wav"), &mfi));
    REQUIRE(std::abs(int(mfi.uDurationMSec - odf.GetDurationMSec())) < PCM16_SAMPLES_DURATION(framesize, odf.GetSampleRate()));
    REQUIRE(TT_GetMediaFileInfo(filename.data(), &mfi));
    REQUIRE(mfi.uDurationMSec == odf.GetDurationMSec());
}

#endif /* ENABLE_OPUSTOOLS/ENABLE_OPUS */

TEST_CASE("SSLBlocking_BUG")
{
    if (!TEAMTALK_KNOWN_BUGS)
        return;

    ACE_SOCK_Acceptor acceptor(ACE_INET_Addr(static_cast<u_short>(0), "127.0.0.1"));
    ACE_INET_Addr bindd;
    REQUIRE(acceptor.get_local_addr(bindd) == 0);
    u_short port = bindd.get_port_number();

    TTInstPtr ttclient(TT_InitTeamTalkPoll());
    auto threadfunc = [&]
    {
        Connect(ttclient, TTEXT("127.0.0.1"), port, 10333, TRUE);
    };

    std::thread tr(threadfunc);
    tr.detach();

    WaitForEvent(ttclient, CLIENTEVENT_NONE, 1000);
    TT_Disconnect(ttclient);
    TT_CloseTeamTalk(ttclient);
}

#if defined(WIN32)
TEST_CASE("WindowsSendDesktopWindowFromHWND")
{
    auto txclient = InitTeamTalk();
    REQUIRE(txclient);

    REQUIRE(TT_SendDesktopWindowFromHWND(txclient, nullptr, BMP_NONE, DESKTOPPROTOCOL_ZLIB_1) == -1);

    REQUIRE(Connect(txclient));
    REQUIRE(Login(txclient, TTEXT("DesktopTx")));
    REQUIRE(JoinRoot(txclient));

    HWND desktop_wnd = TT_Windows_GetDesktopHWND();
    REQUIRE(desktop_wnd != nullptr);
    REQUIRE(TT_SendDesktopWindowFromHWND(txclient, desktop_wnd, BMP_NONE, DESKTOPPROTOCOL_ZLIB_1) > 0);
    REQUIRE(TT_CloseDesktopWindow(txclient));

    // Also verify a window positioned at negative virtual-screen coordinates
    // (as on a secondary monitor placed to the left of or above primary)
    HWND test_wnd = ::CreateWindowExW(0, L"STATIC", L"TeamTalkSecondaryMonitorTest",
                                      WS_POPUP, -40, 20, 120, 80,
                                      nullptr, nullptr, nullptr, nullptr);
    REQUIRE(test_wnd != nullptr);
    ShareWindow sw = {};
    REQUIRE(TT_Windows_GetWindow(test_wnd, &sw));
    REQUIRE(sw.nWndX == -40);
    REQUIRE(sw.nWndY == 20);
    REQUIRE(sw.nWidth == 120);
    REQUIRE(sw.nHeight == 80);
    REQUIRE(TT_SendDesktopWindowFromHWND(txclient, test_wnd, BMP_NONE, DESKTOPPROTOCOL_ZLIB_1) > 0);
    REQUIRE(TT_CloseDesktopWindow(txclient));
    REQUIRE(::DestroyWindow(test_wnd) != FALSE);
}
#endif

// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
