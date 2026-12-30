import Foundation
import CoreGraphics

#if compiler(>=6.3) && canImport(ScreenCaptureKit) && !targetEnvironment(macCatalyst)
import AVFoundation
import CoreImage
import ImageIO
import ScreenCaptureKit
#endif

final class ScreenCaptureModel {
    static var isSupported: Bool {
        #if compiler(>=6.3) && canImport(ScreenCaptureKit) && !targetEnvironment(macCatalyst)
        if #available(iOS 27.0, *) {
            return SCContentSharingPicker.shared.isAvailable
        }
        #endif
        return false
    }

    private var stopCapture: (() -> Void)?

    deinit {
        if let stopCapture {
            DispatchQueue.main.async { stopCapture() }
        }
    }

    func start(sampleRate: Int32, channels: Int32,
               video: @escaping (Data, Int, Int) -> Void, audio: ((Data) -> Void)?,
               started: @escaping () -> Void, stopped: @escaping (String?) -> Void) {
        guard Thread.isMainThread else {
            DispatchQueue.main.async { [weak self] in
                self?.start(sampleRate: sampleRate, channels: channels, video: video, audio: audio,
                            started: started, stopped: stopped)
            }
            return
        }
        guard stopCapture == nil else { return }
        #if compiler(>=6.3) && canImport(ScreenCaptureKit) && !targetEnvironment(macCatalyst)
        if #available(iOS 27.0, *), Self.isSupported {
            var format: AVAudioFormat?
            if audio != nil {
                guard sampleRate > 0, channels == 1 || channels == 2,
                      let output = AVAudioFormat(commonFormat: .pcmFormatInt16, sampleRate: Double(sampleRate),
                                                 channels: AVAudioChannelCount(channels), interleaved: true) else {
                    stopped(String(localized: "Could not convert the shared audio."))
                    return
                }
                format = output
            }
            let session = ScreenCaptureSession(format: format, video: video, audio: audio, started: started) {
                [weak self] message in
                self?.stopCapture = nil
                stopped(message)
            }
            stopCapture = { session.finish(nil) }
            session.present()
            return
        }
        #endif
        stopped(String(localized: "Screen capture is unavailable on this device."))
    }

    func stop() {
        guard Thread.isMainThread else {
            DispatchQueue.main.async { [weak self] in self?.stop() }
            return
        }
        stopCapture?()
    }

    static func outputSize(for size: CGSize) -> CGSize {
        guard size.width.isFinite, size.height.isFinite, size.width > 0, size.height > 0 else { return .zero }
        let longSide = max(size.width, size.height)
        let shortSide = min(size.width, size.height)
        let scale = min(1, 1280 / longSide, 720 / shortSide)
        return CGSize(width: floor(size.width * scale / 2) * 2,
                      height: floor(size.height * scale / 2) * 2)
    }
}

#if compiler(>=6.3) && canImport(ScreenCaptureKit) && !targetEnvironment(macCatalyst)
@available(iOS 27.0, *)
private final class ScreenCaptureSession: NSObject, SCContentSharingPickerObserver, SCStreamDelegate, SCStreamOutput {
    private let picker = SCContentSharingPicker.shared
    private var stream: SCStream?
    private var running = false
    private var finished = false
    private let started: () -> Void
    private let stopped: (String?) -> Void

    private let video: (Data, Int, Int) -> Void
    private var initialFrame: (Data, Int, Int)?
    private let videoQueue = DispatchQueue(label: "dk.bearware.iTeamTalk.screen")
    private let videoSlots = DispatchSemaphore(value: 1)
    private lazy var context = CIContext(options: [.useSoftwareRenderer: true, .cacheIntermediates: false])
    private let colorSpace = CGColorSpaceCreateDeviceRGB()

    private let audio: ((Data) -> Void)?
    private let audioQueue = DispatchQueue(label: "dk.bearware.iTeamTalk.screen.audio", qos: .userInitiated)
    private let audioSlots = DispatchSemaphore(value: 8)
    private let audioFormat: AVAudioFormat?
    private var converter: AVAudioConverter?

    init(format: AVAudioFormat?, video: @escaping (Data, Int, Int) -> Void, audio: ((Data) -> Void)?,
         started: @escaping () -> Void, stopped: @escaping (String?) -> Void) {
        audioFormat = format
        self.video = video
        self.audio = audio
        self.started = started
        self.stopped = stopped
        super.init()
    }

    func present() {
        var configuration = SCContentSharingPickerConfiguration()
        configuration.showsMicrophoneControl = false
        configuration.showsCameraControl = false
        picker.defaultConfiguration = configuration
        picker.add(self)
        picker.isActive = true
        picker.present()
    }

    func finish(_ message: String?) {
        guard !finished else { return }
        finished = true
        running = false
        initialFrame = nil
        picker.remove(self)
        picker.isActive = false
        stream?.stopCapture(completionHandler: nil)
        stream = nil
        stopped(message)
    }

    func contentSharingPicker(_ picker: SCContentSharingPicker, didCancelFor stream: SCStream?) {
        DispatchQueue.main.async { [weak self] in
            if self?.stream == nil { self?.finish(nil) }
        }
    }

    func contentSharingPickerStartDidFailWithError(_ error: Error) {
        DispatchQueue.main.async { [weak self] in self?.finish(error.localizedDescription) }
    }

    func contentSharingPicker(_ picker: SCContentSharingPicker, didUpdateWith filter: SCContentFilter,
                              for stream: SCStream?) {
        DispatchQueue.main.async { [weak self] in
            guard let self, !self.finished else { return }
            if let stream, stream === self.stream {
                stream.updateContentFilter(filter) { [weak self] error in
                    if let error {
                        DispatchQueue.main.async { self?.finish(error.localizedDescription) }
                    }
                }
            } else if stream == nil && self.stream == nil {
                self.capture(filter)
            }
        }
    }

    private func capture(_ filter: SCContentFilter) {
        let config = SCStreamConfiguration()
        let scale = CGFloat(filter.pointPixelScale)
        let size = ScreenCaptureModel.outputSize(for: CGSize(width: filter.contentRect.width * scale,
                                                             height: filter.contentRect.height * scale))
        if size.width > 0 && size.height > 0 {
            config.width = Int(size.width)
            config.height = Int(size.height)
        }
        config.pixelFormat = kCVPixelFormatType_32BGRA
        config.minimumFrameInterval = CMTime(value: 1, timescale: 5)
        config.queueDepth = 3
        config.capturesAudio = audioFormat != nil
        config.excludesCurrentProcessAudio = true
        if let audioFormat {
            config.sampleRate = 48000
            config.channelCount = Int(audioFormat.channelCount)
        }
        let capture = SCStream(filter: filter, configuration: config, delegate: self)
        do {
            try capture.addStreamOutput(self, type: .screen, sampleHandlerQueue: videoQueue)
            if audioFormat != nil {
                try capture.addStreamOutput(self, type: .audio, sampleHandlerQueue: audioQueue)
            }
        } catch {
            finish(error.localizedDescription)
            return
        }
        stream = capture
        capture.startCapture { [weak self] error in
            DispatchQueue.main.async {
                guard let self, self.stream === capture else {
                    if error == nil { capture.stopCapture(completionHandler: nil) }
                    return
                }
                if let error {
                    self.finish(error.localizedDescription)
                } else {
                    self.running = true
                    self.started()
                    if let frame = self.initialFrame {
                        self.initialFrame = nil
                        self.video(frame.0, frame.1, frame.2)
                    }
                }
            }
        }
    }

    func stream(_ stream: SCStream, didStopWithError error: Error) {
        DispatchQueue.main.async { [weak self] in
            guard let self, self.stream === stream else { return }
            self.stream = nil
            let cancelled = (error as? SCStreamError)?.code == .userStopped
            self.finish(cancelled ? nil : error.localizedDescription)
        }
    }

    func stream(_ stream: SCStream, didOutputSampleBuffer sampleBuffer: CMSampleBuffer, of type: SCStreamOutputType) {
        guard sampleBuffer.isValid, CMSampleBufferDataIsReady(sampleBuffer) else { return }
        switch type {
        case .screen:
            autoreleasepool { processVideo(sampleBuffer) }
        case .audio:
            autoreleasepool { processAudio(sampleBuffer) }
        default:
            break
        }
    }

    private func processVideo(_ sample: CMSampleBuffer) {
        guard let buffer = sample.imageBuffer else { return }
        let attachments = CMSampleBufferGetSampleAttachmentsArray(sample, createIfNecessary: false)
            as? [[SCStreamFrameInfo: Any]]
        let frame = attachments?.first
        if let rawStatus = frame?[.status] as? Int, let status = SCFrameStatus(rawValue: rawStatus),
           status != .complete && status != .started { return }
        var image = CIImage(cvPixelBuffer: buffer)
        if let orientation = frame?[.videoOrientation] as? NSNumber,
           let value = CGImagePropertyOrientation(rawValue: orientation.uint32Value) {
            image = image.oriented(value)
        }
        let extent = image.extent
        let size = ScreenCaptureModel.outputSize(for: extent.size)
        guard size.width > 0, size.height > 0, videoSlots.wait(timeout: .now()) == .success else { return }
        image = image.transformed(by: CGAffineTransform(translationX: -extent.minX, y: -extent.minY))
            .transformed(by: CGAffineTransform(scaleX: size.width / extent.width, y: size.height / extent.height))
        let width = Int(size.width)
        let height = Int(size.height)
        let rowBytes = width * 4
        var pixels = Data(count: height * rowBytes)
        pixels.withUnsafeMutableBytes { bytes in
            guard let base = bytes.baseAddress else { return }
            context.render(image, toBitmap: base, rowBytes: rowBytes, bounds: CGRect(origin: .zero, size: size),
                           format: .BGRA8, colorSpace: colorSpace)
        }
        DispatchQueue.main.async { [weak self, videoSlots, pixels] in
            defer { videoSlots.signal() }
            guard let self, !self.finished else { return }
            if self.running {
                self.video(pixels, width, height)
            } else {
                self.initialFrame = (pixels, width, height)
            }
        }
    }

    private func processAudio(_ sample: CMSampleBuffer) {
        guard let format = audioFormat, sample.numSamples > 0,
              audioSlots.wait(timeout: .now()) == .success else { return }
        do {
            let data = try convertedAudio(sample, to: format)
            DispatchQueue.main.async { [weak self, audioSlots] in
                defer { audioSlots.signal() }
                guard let self, self.running, !data.isEmpty else { return }
                self.audio?(data)
            }
        } catch {
            DispatchQueue.main.async { [weak self, audioSlots] in
                audioSlots.signal()
                self?.finish(String(localized: "Could not convert the shared audio."))
            }
        }
    }

    private func convertedAudio(_ sample: CMSampleBuffer, to outputFormat: AVAudioFormat) throws -> Data {
        enum ConversionError: Error { case invalidAudio }
        let failure = ConversionError.invalidAudio
        guard let description = sample.formatDescription,
              let stream = CMAudioFormatDescriptionGetStreamBasicDescription(description),
              stream.pointee.mFormatID == kAudioFormatLinearPCM,
              let format = AVAudioFormat(streamDescription: stream), format.sampleRate > 0,
              let count = AVAudioFrameCount(exactly: sample.numSamples),
              let input = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: count) else { throw failure }
        input.frameLength = count
        try sample.copyPCMData(fromRange: 0..<sample.numSamples, into: input.mutableAudioBufferList)
        if converter?.inputFormat != format {
            converter = AVAudioConverter(from: format, to: outputFormat)
        }
        let frames = ceil(Double(count) * outputFormat.sampleRate / format.sampleRate) + 64
        guard let converter, let capacity = AVAudioFrameCount(exactly: frames),
              let output = AVAudioPCMBuffer(pcmFormat: outputFormat, frameCapacity: capacity) else { throw failure }
        var provided = false
        let status = converter.convert(to: output, error: nil) { _, inputStatus in
            if provided {
                inputStatus.pointee = .noDataNow
                return nil
            }
            provided = true
            inputStatus.pointee = .haveData
            return input
        }
        guard status != .error else { throw failure }
        guard output.frameLength > 0 else { return Data() }
        let bytes = output.audioBufferList.pointee.mBuffers
        guard let data = bytes.mData else { throw failure }
        return Data(bytes: data, count: Int(bytes.mDataByteSize))
    }
}
#endif
