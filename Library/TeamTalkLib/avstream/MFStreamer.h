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
#if !defined(MFSTREAMER_H)
#define MFSTREAMER_H

#include "MediaStreamer.h"

#include <atlbase.h>
#include <mfapi.h>

#include <cstdint>

bool GetMFMediaFileProp(const tstring& filename, MediaFileProp& fileprop);

class MFStreamer : public MediaFileStreamer
{
public:
    MFStreamer(const tstring &filename, const MediaStreamOutput &out_prop);
    ~MFStreamer() override;

protected:
    void Run() override;
private:
    int QueueAudioSample(CComPtr<IMFSample>& pSample, int64_t sampletime);
    int QueueVideoSample(CComPtr<IMFSample>& pSample, int64_t sampletime);
};
#endif
