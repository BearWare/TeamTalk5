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

#include "AndroidVideoCapture.h"

#include "mystd/MyStd.h"

#include <camera/NdkCameraCaptureSession.h>
#include <camera/NdkCameraDevice.h>
#include <camera/NdkCameraError.h>
#include <camera/NdkCameraManager.h>
#include <camera/NdkCameraMetadata.h>
#include <camera/NdkCameraMetadataTags.h>
#include <camera/NdkCaptureRequest.h>
#include <media/NdkImage.h>
#include <media/NdkImageReader.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace vidcap;

namespace {

    constexpr int MIN_CAPTURE_WIDTH = 160;
    constexpr int MIN_CAPTURE_HEIGHT = 120;
    constexpr int MAX_CAPTURE_WIDTH = 1920;
    constexpr int MAX_CAPTURE_HEIGHT = 1080;
    constexpr int DEFAULT_CAPTURE_FPS = 15;
    constexpr int MAX_ADVERTISED_FORMATS = 512;
    constexpr int32_t IMAGE_READER_MAX_IMAGES = 4;

    struct Size2D
    {
        int width = 0;
        int height = 0;
    };

    struct CameraProps
    {
        int lensFacing = ACAMERA_LENS_FACING_BACK;
        int sensorOrientation = 0;
        bool backwardCompatible = true;
        bool supportsContinuousVideoAf = false;
        std::vector<Size2D> yuvSizes;
        std::vector<std::pair<int32_t, int32_t>> fpsRanges;
    };

    int NormalizeRotation(int deg)
    {
        int normalized = deg % 360;
        if (normalized < 0)
            normalized += 360;
        if (normalized == 90 || normalized == 180 || normalized == 270)
            return normalized;
        return 0;
    }

    bool QueryCameraProps(ACameraManager* mgr, const char* cameraId, CameraProps& out)
    {
        if (mgr == nullptr || cameraId == nullptr)
            return false;

        ACameraMetadata* chars = nullptr;
        if (ACameraManager_getCameraCharacteristics(mgr, cameraId, &chars) != ACAMERA_OK || chars == nullptr)
            return false;

        ACameraMetadata_const_entry entry{};

        if (ACameraMetadata_getConstEntry(chars, ACAMERA_REQUEST_AVAILABLE_CAPABILITIES, &entry) == ACAMERA_OK)
        {
            out.backwardCompatible = false;
            for (uint32_t i = 0; i < entry.count; ++i)
            {
                if (entry.data.u8[i] == ACAMERA_REQUEST_AVAILABLE_CAPABILITIES_BACKWARD_COMPATIBLE)
                {
                    out.backwardCompatible = true;
                    break;
                }
            }
        }

        if (ACameraMetadata_getConstEntry(chars, ACAMERA_LENS_FACING, &entry) == ACAMERA_OK && entry.count > 0)
        {
            out.lensFacing = entry.data.u8[0];
        }

        if (ACameraMetadata_getConstEntry(chars, ACAMERA_SENSOR_ORIENTATION, &entry) == ACAMERA_OK && entry.count > 0)
        {
            out.sensorOrientation = NormalizeRotation(entry.data.i32[0]);
        }

        if (ACameraMetadata_getConstEntry(chars, ACAMERA_CONTROL_AF_AVAILABLE_MODES, &entry) == ACAMERA_OK)
        {
            for (uint32_t i = 0; i < entry.count; ++i)
            {
                if (entry.data.u8[i] == ACAMERA_CONTROL_AF_MODE_CONTINUOUS_VIDEO)
                {
                    out.supportsContinuousVideoAf = true;
                    break;
                }
            }
        }

        if (ACameraMetadata_getConstEntry(chars, ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, &entry) == ACAMERA_OK)
        {
            std::set<std::pair<int, int>> seen;
            for (uint32_t i = 0; i + 3 < entry.count; i += 4)
            {
                int32_t const format = entry.data.i32[i];
                int32_t const width = entry.data.i32[i + 1];
                int32_t const height = entry.data.i32[i + 2];
                int32_t const input = entry.data.i32[i + 3];

                if (format != AIMAGE_FORMAT_YUV_420_888 ||
                    input != ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT)
                {
                    continue;
                }
                if ((width % 2) != 0 || (height % 2) != 0 ||
                    width < MIN_CAPTURE_WIDTH || height < MIN_CAPTURE_HEIGHT ||
                    width > MAX_CAPTURE_WIDTH || height > MAX_CAPTURE_HEIGHT)
                {
                    continue;
                }
                if (seen.emplace(width, height).second)
                {
                    out.yuvSizes.push_back({width, height});
                }
            }
        }

        std::sort(out.yuvSizes.begin(), out.yuvSizes.end(),
                  [](const Size2D& a, const Size2D& b) {
                      int64_t const areaA = static_cast<int64_t>(a.width) * a.height;
                      int64_t const areaB = static_cast<int64_t>(b.width) * b.height;
                      if (areaA != areaB)
                          return areaA < areaB;
                      return a.width < b.width;
                  });

        if (ACameraMetadata_getConstEntry(chars, ACAMERA_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, &entry) == ACAMERA_OK)
        {
            for (uint32_t i = 0; i + 1 < entry.count; i += 2)
            {
                int32_t const low = entry.data.i32[i];
                int32_t const high = entry.data.i32[i + 1];
                if (low > 0 && high >= low)
                    out.fpsRanges.emplace_back(low, high);
            }
        }

        ACameraMetadata_free(chars);
        return true;
    }

    bool PickFpsRange(const std::vector<std::pair<int32_t, int32_t>>& ranges,
                      int targetFps,
                      int32_t outRange[2])
    {
        if (ranges.empty())
            return false;

        // Prefer a dynamic FPS range covering targetFps so auto-exposure can
        // lengthen exposure time in low light instead of producing dark frames.
        bool hasDynamic = false;
        std::pair<int32_t, int32_t> bestDynamic{0, 0};
        bool hasAny = false;
        std::pair<int32_t, int32_t> bestAny{0, std::numeric_limits<int32_t>::max()};

        int32_t const maxCap = std::max(30, targetFps);
        for (const auto& r : ranges)
        {
            if (r.first <= targetFps && r.second >= targetFps && r.second <= maxCap)
            {
                if (r.first < r.second)
                {
                    if (!hasDynamic || r.second > bestDynamic.second)
                    {
                        bestDynamic = r;
                        hasDynamic = true;
                    }
                }
                else if (!hasAny || r.second < bestAny.second)
                {
                    bestAny = r;
                    hasAny = true;
                }
            }
        }

        if (hasDynamic)
        {
            outRange[0] = bestDynamic.first;
            outRange[1] = bestDynamic.second;
            return true;
        }
        if (hasAny)
        {
            outRange[0] = bestAny.first;
            outRange[1] = bestAny.second;
            return true;
        }
        return false;
    }

    Size2D PickCaptureSize(const std::vector<Size2D>& sizes, int targetW, int targetH)
    {
        if (sizes.empty())
            return {targetW, targetH};

        for (const auto& s : sizes)
        {
            if (s.width == targetW && s.height == targetH)
                return s;
        }

        Size2D best = sizes.front();
        int bestScore = std::numeric_limits<int>::max();
        for (const auto& s : sizes)
        {
            int penalty = (s.width < targetW || s.height < targetH) ? 10000 : 0;
            if ((s.width % 16) != 0 || (s.height % 16) != 0)
                penalty += 200;
            int const score = penalty + std::abs(s.width - targetW) + std::abs(s.height - targetH);
            if (score < bestScore)
            {
                bestScore = score;
                best = s;
            }
        }
        return best;
    }

    bool RotatePlane(const uint8_t* src,
                     int srcLen,
                     int srcW,
                     int srcH,
                     int32_t rowStride,
                     int32_t pixelStride,
                     uint8_t* dst,
                     int dstW,
                     int dstH,
                     int rotationDegrees)
    {
        if (src == nullptr || dst == nullptr ||
            srcLen <= 0 || srcW <= 0 || srcH <= 0 ||
            dstW <= 0 || dstH <= 0 ||
            rowStride <= 0 || pixelStride <= 0)
        {
            return false;
        }

        int64_t const maxOffset = static_cast<int64_t>(srcH - 1) * rowStride +
                                  static_cast<int64_t>(srcW - 1) * pixelStride;
        if (maxOffset >= srcLen)
            return false;

        int const rotW = (rotationDegrees == 90 || rotationDegrees == 270) ? srcH : srcW;
        int const rotH = (rotationDegrees == 90 || rotationDegrees == 270) ? srcW : srcH;

        if (rotW == dstW && rotH == dstH)
        {
            if (rotationDegrees == 0)
            {
                for (int y = 0; y < srcH; ++y)
                {
                    const uint8_t* srcRow = src + static_cast<size_t>(y) * rowStride;
                    uint8_t* dstRow = dst + static_cast<size_t>(y) * dstW;
                    if (pixelStride == 1)
                    {
                        std::memcpy(dstRow, srcRow, static_cast<size_t>(srcW));
                    }
                    else
                    {
                        for (int x = 0; x < srcW; ++x)
                            dstRow[x] = srcRow[x * pixelStride];
                    }
                }
            }
            else if (rotationDegrees == 90)
            {
                for (int y = 0; y < srcH; ++y)
                {
                    const uint8_t* srcRow = src + static_cast<size_t>(y) * rowStride;
                    int const dx = srcH - 1 - y;
                    for (int x = 0; x < srcW; ++x)
                        dst[static_cast<size_t>(x) * dstW + dx] = srcRow[x * pixelStride];
                }
            }
            else if (rotationDegrees == 180)
            {
                for (int y = 0; y < srcH; ++y)
                {
                    const uint8_t* srcRow = src + static_cast<size_t>(y) * rowStride;
                    uint8_t* dstRow = dst + static_cast<size_t>(srcH - 1 - y) * dstW;
                    for (int x = 0; x < srcW; ++x)
                        dstRow[srcW - 1 - x] = srcRow[x * pixelStride];
                }
            }
            else
            {
                // 270 degrees clockwise
                for (int y = 0; y < srcH; ++y)
                {
                    const uint8_t* srcRow = src + static_cast<size_t>(y) * rowStride;
                    for (int x = 0; x < srcW; ++x)
                    {
                        int const dy = srcW - 1 - x;
                        dst[static_cast<size_t>(dy) * dstW + y] = srcRow[x * pixelStride];
                    }
                }
            }
            return true;
        }

        // Fallback nearest-neighbor scaling when requested dimensions differ
        // from the closest supported hardware YUV_420_888 stream size.
        for (int dy = 0; dy < dstH; ++dy)
        {
            int const ry = (dy * rotH) / dstH;
            uint8_t* dstRow = dst + static_cast<size_t>(dy) * dstW;
            for (int dx = 0; dx < dstW; ++dx)
            {
                int const rx = (dx * rotW) / dstW;
                int sx = rx;
                int sy = ry;
                if (rotationDegrees == 90)
                {
                    sx = ry;
                    sy = srcH - 1 - rx;
                }
                else if (rotationDegrees == 180)
                {
                    sx = srcW - 1 - rx;
                    sy = srcH - 1 - ry;
                }
                else if (rotationDegrees == 270)
                {
                    sx = srcW - 1 - ry;
                    sy = rx;
                }
                dstRow[dx] = src[static_cast<size_t>(sy) * rowStride +
                                 static_cast<size_t>(sx) * pixelStride];
            }
        }
        return true;
    }

    inline uint8_t ClampByte(int v)
    {
        if (v > 255)
            return 255;
        if (v < 0)
            return 0;
        return static_cast<uint8_t>(v);
    }

    void I420ToRGB32(const uint8_t* i420, int width, int height, uint8_t* outbuf)
    {
        int const ySize = width * height;
        int const chromaW = width / 2;
        int const chromaH = height / 2;
        const uint8_t* yPlane = i420;
        const uint8_t* uPlane = i420 + ySize;
        const uint8_t* vPlane = uPlane + (chromaW * chromaH);

        for (int row = 0; row < height; ++row)
        {
            const uint8_t* yRow = yPlane + static_cast<size_t>(row) * width;
            const uint8_t* uRow = uPlane + static_cast<size_t>(row / 2) * chromaW;
            const uint8_t* vRow = vPlane + static_cast<size_t>(row / 2) * chromaW;
            uint8_t* dst = outbuf + static_cast<size_t>(row) * width * 4;

            for (int col = 0; col < width; col += 2)
            {
                int const u = uRow[col / 2];
                int const v = vRow[col / 2];
                int const pr = (-56992 + (v * 409)) >> 8;
                int const pg = (34784 - (u * 100) - (v * 208)) >> 8;
                int const pb = (-70688 + (u * 516)) >> 8;

                int const y0 = (298 * yRow[col]) >> 8;
                dst[0] = ClampByte(y0 + pb);
                dst[1] = ClampByte(y0 + pg);
                dst[2] = ClampByte(y0 + pr);
                dst[3] = 255;

                int const y1 = (298 * yRow[col + 1]) >> 8;
                dst[4] = ClampByte(y1 + pb);
                dst[5] = ClampByte(y1 + pg);
                dst[6] = ClampByte(y1 + pr);
                dst[7] = 255;

                dst += 8;
            }
        }
    }

} // namespace

namespace vidcap {

    struct AndroidCaptureSession
    {
        std::string cameraId;
        media::VideoFormat format;
        int captureWidth = 0;
        int captureHeight = 0;
        int rotationDegrees = 0;
        bool supportsContinuousVideoAf = false;
        bool hasFpsRange = false;
        int32_t fpsRange[2] = {DEFAULT_CAPTURE_FPS, DEFAULT_CAPTURE_FPS};
        int64_t minFrameIntervalNs = 1000000000LL / DEFAULT_CAPTURE_FPS;
        std::chrono::steady_clock::time_point lastFrameTime{};

        std::atomic<bool> running{false};
        std::mutex callbackMutex;
        VideoCapture::VideoCaptureCallback i420Callback;
        VideoCapture::VideoCaptureCallback rgb32Callback;

        std::vector<uint8_t> i420Buf;
        std::vector<uint8_t> rgb32Buf;

        ACameraManager* cameraManager = nullptr;
        ACameraDevice* cameraDevice = nullptr;
        ACameraCaptureSession* captureSession = nullptr;
        ACaptureRequest* captureRequest = nullptr;
        ACameraOutputTarget* outputTarget = nullptr;
        ACaptureSessionOutput* sessionOutput = nullptr;
        ACaptureSessionOutputContainer* outputContainer = nullptr;
        AImageReader* imageReader = nullptr;

        ~AndroidCaptureSession()
        {
            Shutdown();
        }

        void Shutdown()
        {
            running.store(false, std::memory_order_release);
            {
                std::lock_guard<std::mutex> lock(callbackMutex);
                i420Callback = {};
                rgb32Callback = {};
            }

            if (imageReader != nullptr)
                AImageReader_setImageListener(imageReader, nullptr);

            if (captureSession != nullptr)
            {
                ACameraCaptureSession_stopRepeating(captureSession);
                ACameraCaptureSession_close(captureSession);
                captureSession = nullptr;
            }

            if (cameraDevice != nullptr)
            {
                ACameraDevice_close(cameraDevice);
                cameraDevice = nullptr;
            }

            if (captureRequest != nullptr && outputTarget != nullptr)
                ACaptureRequest_removeTarget(captureRequest, outputTarget);

            if (outputTarget != nullptr)
            {
                ACameraOutputTarget_free(outputTarget);
                outputTarget = nullptr;
            }

            if (captureRequest != nullptr)
            {
                ACaptureRequest_free(captureRequest);
                captureRequest = nullptr;
            }

            if (outputContainer != nullptr && sessionOutput != nullptr)
                ACaptureSessionOutputContainer_remove(outputContainer, sessionOutput);

            if (sessionOutput != nullptr)
            {
                ACaptureSessionOutput_free(sessionOutput);
                sessionOutput = nullptr;
            }

            if (outputContainer != nullptr)
            {
                ACaptureSessionOutputContainer_free(outputContainer);
                outputContainer = nullptr;
            }

            if (imageReader != nullptr)
            {
                AImageReader_delete(imageReader);
                imageReader = nullptr;
            }

            if (cameraManager != nullptr)
            {
                ACameraManager_delete(cameraManager);
                cameraManager = nullptr;
            }
        }

        static void OnDeviceDisconnected(void* context, ACameraDevice* /*device*/)
        {
            auto* self = static_cast<AndroidCaptureSession*>(context);
            if (self != nullptr)
            {
                MYTRACE(TTEXT("Android Camera2 device disconnected: %s\n"), self->cameraId.c_str());
                self->running.store(false, std::memory_order_release);
            }
        }

        static void OnDeviceError(void* context, ACameraDevice* /*device*/, int error)
        {
            static_cast<void>(error);
            auto* self = static_cast<AndroidCaptureSession*>(context);
            if (self != nullptr)
            {
                MYTRACE(TTEXT("Android Camera2 device error %d on %s\n"), error, self->cameraId.c_str());
                self->running.store(false, std::memory_order_release);
            }
        }

        static void OnSessionClosed(void* context, ACameraCaptureSession* /*session*/)
        {
            auto* self = static_cast<AndroidCaptureSession*>(context);
            if (self != nullptr)
                self->running.store(false, std::memory_order_release);
        }

        static void OnSessionReady(void* /*context*/, ACameraCaptureSession* /*session*/)
        {
        }

        static void OnSessionActive(void* /*context*/, ACameraCaptureSession* /*session*/)
        {
        }

        static void OnImageAvailable(void* context, AImageReader* reader)
        {
            auto* self = static_cast<AndroidCaptureSession*>(context);
            if (self == nullptr || reader == nullptr)
                return;

            AImage* image = nullptr;
            if (AImageReader_acquireLatestImage(reader, &image) != AMEDIA_OK || image == nullptr)
                return;

            struct ImageGuard
            {
                AImage* img = nullptr;
                ~ImageGuard()
                {
                    if (img != nullptr)
                        AImage_delete(img);
                }
            } guard{image};

            if (!self->running.load(std::memory_order_acquire))
                return;

            auto const now = std::chrono::steady_clock::now();
            if (self->lastFrameTime.time_since_epoch().count() != 0)
            {
                auto const elapsedNs =
                    std::chrono::duration_cast<std::chrono::nanoseconds>(now - self->lastFrameTime).count();
                if (elapsedNs < self->minFrameIntervalNs)
                    return;
            }
            self->lastFrameTime = now;

            VideoCapture::VideoCaptureCallback i420Cb;
            VideoCapture::VideoCaptureCallback rgb32Cb;
            {
                std::lock_guard<std::mutex> lock(self->callbackMutex);
                i420Cb = self->i420Callback;
                rgb32Cb = self->rgb32Callback;
            }
            if (!i420Cb && !rgb32Cb)
                return;

            int32_t srcW = 0;
            int32_t srcH = 0;
            int32_t numPlanes = 0;
            if (AImage_getWidth(image, &srcW) != AMEDIA_OK ||
                AImage_getHeight(image, &srcH) != AMEDIA_OK ||
                AImage_getNumberOfPlanes(image, &numPlanes) != AMEDIA_OK ||
                numPlanes < 3 || srcW <= 0 || srcH <= 0)
            {
                return;
            }

            uint8_t* planeData[3] = {nullptr, nullptr, nullptr};
            int planeLen[3] = {0, 0, 0};
            int32_t rowStride[3] = {0, 0, 0};
            int32_t pixelStride[3] = {0, 0, 0};

            for (int p = 0; p < 3; ++p)
            {
                if (AImage_getPlaneData(image, p, &planeData[p], &planeLen[p]) != AMEDIA_OK ||
                    AImage_getPlaneRowStride(image, p, &rowStride[p]) != AMEDIA_OK ||
                    AImage_getPlanePixelStride(image, p, &pixelStride[p]) != AMEDIA_OK)
                {
                    return;
                }
            }

            int const outW = self->format.width;
            int const outH = self->format.height;
            size_t const ySize = static_cast<size_t>(outW) * outH;
            size_t const uvSize = static_cast<size_t>(outW / 2) * (outH / 2);
            if (self->i420Buf.size() < ySize + uvSize * 2)
                return;

            bool const okY = RotatePlane(planeData[0], planeLen[0], srcW, srcH,
                                         rowStride[0], pixelStride[0],
                                         self->i420Buf.data(), outW, outH,
                                         self->rotationDegrees);
            bool const okU = RotatePlane(planeData[1], planeLen[1], srcW / 2, srcH / 2,
                                         rowStride[1], pixelStride[1],
                                         self->i420Buf.data() + ySize, outW / 2, outH / 2,
                                         self->rotationDegrees);
            bool const okV = RotatePlane(planeData[2], planeLen[2], srcW / 2, srcH / 2,
                                         rowStride[2], pixelStride[2],
                                         self->i420Buf.data() + ySize + uvSize, outW / 2, outH / 2,
                                         self->rotationDegrees);

            // Release the camera image buffer back to the HAL before invoking callbacks.
            AImage_delete(guard.img);
            guard.img = nullptr;

            if (!okY || !okU || !okV)
                return;

            if (i420Cb && self->running.load(std::memory_order_acquire))
            {
                media::VideoFrame frm(reinterpret_cast<char*>(self->i420Buf.data()),
                                      static_cast<int>(self->i420Buf.size()),
                                      outW, outH, media::FOURCC_I420, false);
                i420Cb(frm, {});
            }

            if (rgb32Cb && self->running.load(std::memory_order_acquire))
            {
                size_t const rgbSize = RGB32_BYTES(static_cast<size_t>(outW), static_cast<size_t>(outH));
                if (self->rgb32Buf.size() == rgbSize)
                {
                    I420ToRGB32(self->i420Buf.data(), outW, outH, self->rgb32Buf.data());
                    media::VideoFrame frm(reinterpret_cast<char*>(self->rgb32Buf.data()),
                                          static_cast<int>(rgbSize),
                                          outW, outH, media::FOURCC_RGB32, false);
                    rgb32Cb(frm, {});
                }
            }
        }
    };

} // namespace vidcap

AndroidVideoCapture::AndroidVideoCapture() = default;

AndroidVideoCapture::~AndroidVideoCapture()
{
    StopVideoCapture();
}

vidcap_devices_t AndroidVideoCapture::GetDevices()
{
    vidcap_devices_t devs;

    ACameraManager* mgr = ACameraManager_create();
    if (mgr == nullptr)
        return devs;

    ACameraIdList* idList = nullptr;
    if (ACameraManager_getCameraIdList(mgr, &idList) != ACAMERA_OK || idList == nullptr)
    {
        ACameraManager_delete(mgr);
        return devs;
    }

    int frontCount = 0;
    int backCount = 0;
    int externalCount = 0;

    for (int i = 0; i < idList->numCameras; ++i)
    {
        const char* camId = idList->cameraIds[i];
        if (camId == nullptr)
            continue;

        CameraProps props;
        if (!QueryCameraProps(mgr, camId, props) || !props.backwardCompatible || props.yuvSizes.empty())
            continue;

        VidCapDevice dev;
        dev.api = TTEXT("Android Camera2");
        dev.deviceid = camId;

        if (props.lensFacing == ACAMERA_LENS_FACING_FRONT)
        {
            ++frontCount;
            dev.devicename = (frontCount == 1)
                ? TTEXT("Front Camera")
                : (TTEXT("Front Camera #") + std::to_string(frontCount));
        }
        else if (props.lensFacing == ACAMERA_LENS_FACING_BACK)
        {
            ++backCount;
            dev.devicename = (backCount == 1)
                ? TTEXT("Back Camera")
                : (TTEXT("Back Camera #") + std::to_string(backCount));
        }
        else
        {
            ++externalCount;
            dev.devicename = (externalCount == 1)
                ? TTEXT("External Camera")
                : (TTEXT("External Camera #") + std::to_string(externalCount));
        }

        std::set<std::tuple<int, int, int>> added;
        auto addFormat = [&](int w, int h, int fps) {
            if (static_cast<int>(dev.vidcapformats.size()) >= MAX_ADVERTISED_FORMATS)
                return;
            if (added.emplace(w, h, fps).second)
            {
                dev.vidcapformats.emplace_back(w, h, fps, 1, media::FOURCC_I420);
            }
        };

        bool const portraitSensor = (props.sensorOrientation == 90 || props.sensorOrientation == 270);
        for (const auto& s : props.yuvSizes)
        {
            if (portraitSensor)
            {
                addFormat(s.height, s.width, 15);
                addFormat(s.height, s.width, 30);
            }
            addFormat(s.width, s.height, 15);
            addFormat(s.width, s.height, 30);
        }

        if (!dev.vidcapformats.empty())
            devs.push_back(std::move(dev));
    }

    ACameraManager_deleteCameraIdList(idList);
    ACameraManager_delete(mgr);
    return devs;
}

bool AndroidVideoCapture::InitVideoCapture(const tstring& deviceid,
                                           const media::VideoFormat& vidfmt)
{
    if (deviceid.empty() || !vidfmt.IsValid())
        return false;

    if ((vidfmt.width % 2) != 0 || (vidfmt.height % 2) != 0)
        return false;

    if (vidfmt.fourcc != media::FOURCC_I420 && vidfmt.fourcc != media::FOURCC_RGB32)
        return false;

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_session)
        return false;

    ACameraManager* mgr = ACameraManager_create();
    if (mgr == nullptr)
        return false;

    CameraProps props;
    bool const ok = QueryCameraProps(mgr, deviceid.c_str(), props);
    ACameraManager_delete(mgr);
    if (!ok || !props.backwardCompatible || props.yuvSizes.empty())
        return false;

    int rotation = 0;
    int targetSensorW = vidfmt.width;
    int targetSensorH = vidfmt.height;

    if (props.sensorOrientation == 90 || props.sensorOrientation == 270)
    {
        if (vidfmt.height > vidfmt.width)
        {
            rotation = props.sensorOrientation;
            targetSensorW = vidfmt.height;
            targetSensorH = vidfmt.width;
        }
        else
        {
            rotation = 0;
            targetSensorW = vidfmt.width;
            targetSensorH = vidfmt.height;
        }
    }
    else
    {
        rotation = props.sensorOrientation;
    }

    Size2D const captureSize = PickCaptureSize(props.yuvSizes, targetSensorW, targetSensorH);

    int targetFps = DEFAULT_CAPTURE_FPS;
    if (vidfmt.fps_denominator > 0 && vidfmt.fps_numerator > 0)
    {
        targetFps = std::clamp(vidfmt.fps_numerator / vidfmt.fps_denominator, 1, 60);
    }

    auto session = std::make_unique<AndroidCaptureSession>();
    session->cameraId = deviceid;
    session->format = vidfmt;
    session->captureWidth = captureSize.width;
    session->captureHeight = captureSize.height;
    session->rotationDegrees = rotation;
    session->supportsContinuousVideoAf = props.supportsContinuousVideoAf;
    session->hasFpsRange = PickFpsRange(props.fpsRanges, targetFps, session->fpsRange);
    session->minFrameIntervalNs = 1000000000LL / targetFps;

    size_t const ySize = static_cast<size_t>(vidfmt.width) * vidfmt.height;
    size_t const uvSize = static_cast<size_t>(vidfmt.width / 2) * (vidfmt.height / 2);
    session->i420Buf.resize(ySize + uvSize * 2);
    session->rgb32Buf.resize(RGB32_BYTES(static_cast<size_t>(vidfmt.width),
                                         static_cast<size_t>(vidfmt.height)));

    m_session = std::move(session);
    return true;
}

bool AndroidVideoCapture::StartVideoCapture()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_session || m_session->running.load(std::memory_order_acquire))
        return false;

    auto* s = m_session.get();

    s->cameraManager = ACameraManager_create();
    if (s->cameraManager == nullptr)
        return false;

    media_status_t mstat = AImageReader_new(s->captureWidth,
                                            s->captureHeight,
                                            AIMAGE_FORMAT_YUV_420_888,
                                            IMAGE_READER_MAX_IMAGES,
                                            &s->imageReader);
    if (mstat != AMEDIA_OK || s->imageReader == nullptr)
    {
        MYTRACE(TTEXT("AImageReader_new failed (%d) for %dx%d\n"),
                static_cast<int>(mstat), s->captureWidth, s->captureHeight);
        s->Shutdown();
        return false;
    }

    AImageReader_ImageListener imgListener{};
    imgListener.context = s;
    imgListener.onImageAvailable = &AndroidCaptureSession::OnImageAvailable;
    mstat = AImageReader_setImageListener(s->imageReader, &imgListener);
    if (mstat != AMEDIA_OK)
    {
        MYTRACE(TTEXT("AImageReader_setImageListener failed (%d)\n"), static_cast<int>(mstat));
        s->Shutdown();
        return false;
    }

    ANativeWindow* window = nullptr;
    mstat = AImageReader_getWindow(s->imageReader, &window);
    if (mstat != AMEDIA_OK || window == nullptr)
    {
        MYTRACE(TTEXT("AImageReader_getWindow failed (%d)\n"), static_cast<int>(mstat));
        s->Shutdown();
        return false;
    }

    ACameraDevice_StateCallbacks devCallbacks{};
    devCallbacks.context = s;
    devCallbacks.onDisconnected = &AndroidCaptureSession::OnDeviceDisconnected;
    devCallbacks.onError = &AndroidCaptureSession::OnDeviceError;

    camera_status_t cstat = ACameraManager_openCamera(s->cameraManager,
                                                      s->cameraId.c_str(),
                                                      &devCallbacks,
                                                      &s->cameraDevice);
    if (cstat != ACAMERA_OK || s->cameraDevice == nullptr)
    {
        MYTRACE(TTEXT("ACameraManager_openCamera(%s) failed (%d)\n"),
                s->cameraId.c_str(), static_cast<int>(cstat));
        s->Shutdown();
        return false;
    }

    cstat = ACameraDevice_createCaptureRequest(s->cameraDevice, TEMPLATE_RECORD, &s->captureRequest);
    if (cstat != ACAMERA_OK || s->captureRequest == nullptr)
    {
        cstat = ACameraDevice_createCaptureRequest(s->cameraDevice, TEMPLATE_PREVIEW, &s->captureRequest);
    }
    if (cstat != ACAMERA_OK || s->captureRequest == nullptr)
    {
        MYTRACE(TTEXT("ACameraDevice_createCaptureRequest failed (%d)\n"), static_cast<int>(cstat));
        s->Shutdown();
        return false;
    }

    uint8_t const controlMode = ACAMERA_CONTROL_MODE_AUTO;
    uint8_t const aeMode = ACAMERA_CONTROL_AE_MODE_ON;
    uint8_t const awbMode = ACAMERA_CONTROL_AWB_MODE_AUTO;
    uint8_t const antibanding = ACAMERA_CONTROL_AE_ANTIBANDING_MODE_AUTO;
    ACaptureRequest_setEntry_u8(s->captureRequest, ACAMERA_CONTROL_MODE, 1, &controlMode);
    ACaptureRequest_setEntry_u8(s->captureRequest, ACAMERA_CONTROL_AE_MODE, 1, &aeMode);
    ACaptureRequest_setEntry_u8(s->captureRequest, ACAMERA_CONTROL_AWB_MODE, 1, &awbMode);
    ACaptureRequest_setEntry_u8(s->captureRequest, ACAMERA_CONTROL_AE_ANTIBANDING_MODE, 1, &antibanding);

    if (s->supportsContinuousVideoAf)
    {
        uint8_t const afMode = ACAMERA_CONTROL_AF_MODE_CONTINUOUS_VIDEO;
        ACaptureRequest_setEntry_u8(s->captureRequest, ACAMERA_CONTROL_AF_MODE, 1, &afMode);
    }

    if (s->hasFpsRange)
    {
        ACaptureRequest_setEntry_i32(s->captureRequest, ACAMERA_CONTROL_AE_TARGET_FPS_RANGE, 2, s->fpsRange);
    }

    cstat = ACameraOutputTarget_create(window, &s->outputTarget);
    if (cstat != ACAMERA_OK || s->outputTarget == nullptr)
    {
        s->Shutdown();
        return false;
    }

    cstat = ACaptureRequest_addTarget(s->captureRequest, s->outputTarget);
    if (cstat != ACAMERA_OK)
    {
        s->Shutdown();
        return false;
    }

    cstat = ACaptureSessionOutputContainer_create(&s->outputContainer);
    if (cstat != ACAMERA_OK || s->outputContainer == nullptr)
    {
        s->Shutdown();
        return false;
    }

    cstat = ACaptureSessionOutput_create(window, &s->sessionOutput);
    if (cstat != ACAMERA_OK || s->sessionOutput == nullptr)
    {
        s->Shutdown();
        return false;
    }

    cstat = ACaptureSessionOutputContainer_add(s->outputContainer, s->sessionOutput);
    if (cstat != ACAMERA_OK)
    {
        s->Shutdown();
        return false;
    }

    ACameraCaptureSession_stateCallbacks sessionCallbacks{};
    sessionCallbacks.context = s;
    sessionCallbacks.onClosed = &AndroidCaptureSession::OnSessionClosed;
    sessionCallbacks.onReady = &AndroidCaptureSession::OnSessionReady;
    sessionCallbacks.onActive = &AndroidCaptureSession::OnSessionActive;

    cstat = ACameraDevice_createCaptureSession(s->cameraDevice,
                                               s->outputContainer,
                                               &sessionCallbacks,
                                               &s->captureSession);
    if (cstat != ACAMERA_OK || s->captureSession == nullptr)
    {
        MYTRACE(TTEXT("ACameraDevice_createCaptureSession failed (%d)\n"), static_cast<int>(cstat));
        s->Shutdown();
        return false;
    }

    s->lastFrameTime = {};
    s->running.store(true, std::memory_order_release);

    cstat = ACameraCaptureSession_setRepeatingRequest(s->captureSession,
                                                      nullptr,
                                                      1,
                                                      &s->captureRequest,
                                                      nullptr);
    if (cstat != ACAMERA_OK)
    {
        MYTRACE(TTEXT("ACameraCaptureSession_setRepeatingRequest failed (%d)\n"), static_cast<int>(cstat));
        s->Shutdown();
        return false;
    }

    MYTRACE(TTEXT("Android Camera2 capture started: id=%s sensor=%dx%d out=%dx%d rot=%d\n"),
            s->cameraId.c_str(), s->captureWidth, s->captureHeight,
            s->format.width, s->format.height, s->rotationDegrees);
    return true;
}

void AndroidVideoCapture::StopVideoCapture()
{
    std::unique_ptr<AndroidCaptureSession> session;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        session = std::move(m_session);
    }
    if (session)
        session->Shutdown();
}

media::VideoFormat AndroidVideoCapture::GetVideoCaptureFormat()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_session)
        return {};
    return m_session->format;
}

bool AndroidVideoCapture::RegisterVideoFormat(VideoCaptureCallback callback,
                                              media::FourCC fcc)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_session)
        return false;

    std::lock_guard<std::mutex> cbLock(m_session->callbackMutex);
    if (fcc == media::FOURCC_I420)
    {
        m_session->i420Callback = std::move(callback);
        return true;
    }
    if (fcc == media::FOURCC_RGB32)
    {
        m_session->rgb32Callback = std::move(callback);
        return true;
    }
    return false;
}

void AndroidVideoCapture::UnregisterVideoFormat(media::FourCC fcc)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_session)
        return;

    std::lock_guard<std::mutex> cbLock(m_session->callbackMutex);
    if (fcc == media::FOURCC_I420)
    {
        m_session->i420Callback = {};
    }
    else if (fcc == media::FOURCC_RGB32)
    {
        m_session->rgb32Callback = {};
    }
    else if (fcc == media::FOURCC_NONE)
    {
        m_session->i420Callback = {};
        m_session->rgb32Callback = {};
    }
}
