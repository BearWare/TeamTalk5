/*
 * Copyright (c) 2005-2026, BearWare.dk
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

#if !defined(ANDROIDVIDEOCAPTURE_H)
#define ANDROIDVIDEOCAPTURE_H

#include "VideoCapture.h"

#include <memory>
#include <mutex>

namespace vidcap {

    struct AndroidCaptureSession;

    class AndroidVideoCapture : public VideoCapture
    {
    public:
        AndroidVideoCapture();
        ~AndroidVideoCapture() override;

        vidcap_devices_t GetDevices() override;

        bool InitVideoCapture(const tstring& deviceid,
                              const media::VideoFormat& vidfmt) override;

        bool StartVideoCapture() override;

        void StopVideoCapture() override;

        media::VideoFormat GetVideoCaptureFormat() override;

        bool RegisterVideoFormat(VideoCaptureCallback callback,
                                 media::FourCC fcc) override;
        void UnregisterVideoFormat(media::FourCC fcc) override;

    private:
        std::mutex m_mutex;
        std::unique_ptr<AndroidCaptureSession> m_session;
    };

} // namespace vidcap

#endif /* ANDROIDVIDEOCAPTURE_H */
