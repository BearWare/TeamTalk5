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

#include "CatchUtil.h"

#if defined(ENABLE_OPUSTOOLS) && defined(ENABLE_OPUS)

#include "codec/WaveFile.h"

#if defined(ENABLE_OPUS)
#include "avstream/OpusFileStreamer.h"
#include "codec/OpusDecoder.h"
#endif

#include <catch2/catch_test_macros.hpp>

void CreateOpusFile(const MediaFileInfo& mfi, const tstring& oggfilename, const int FRAMESIZE)
{
    REQUIRE(TT_DBG_WriteAudioFileTone(&mfi, 500));

    WavePCMFile wavfile;
    REQUIRE(wavfile.OpenFile(mfi.szFileName, true));

    OpusEncFile opusenc;
    REQUIRE(opusenc.Open(oggfilename, mfi.audioFmt.nChannels, mfi.audioFmt.nSampleRate, FRAMESIZE, OPUS_APPLICATION_AUDIO));

    std::vector<short> buf(static_cast<size_t>(mfi.audioFmt.nChannels) * FRAMESIZE);
    int samples = 0;
    while ((samples = wavfile.ReadSamples(buf.data(), FRAMESIZE)) > 0)
    {
        REQUIRE(opusenc.Encode(buf.data(), FRAMESIZE, samples != FRAMESIZE) >= 0);
    }
    opusenc.Close();
    wavfile.Close();
}

#endif
