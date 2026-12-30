import Foundation
import TeamTalkC

public extension TeamTalkClient {
    var canStreamMediaAudio: Bool {
        canTransmit(STREAMTYPE_MEDIAFILE.rawValue, right: USERRIGHT_TRANSMIT_MEDIAFILE_AUDIO.rawValue)
    }

    var canShareDesktop: Bool {
        canTransmit(STREAMTYPE_DESKTOP.rawValue, right: USERRIGHT_TRANSMIT_DESKTOP.rawValue)
    }

    private func canTransmit(_ stream: UInt32, right: UInt32) -> Bool {
        let id = myChannelID
        guard isAuthorized, id > 0, isAdministrator || myUserRights & right != 0 else { return false }
        let userID = myUserID
        return withChannel(id: id) { channel in
            guard channel.nChannelID == id else { return false }
            if stream == STREAMTYPE_MEDIAFILE.rawValue && channel.audiocodec.nCodec == NO_CODEC { return false }
            return TeamTalkChannelPermissions.allows(stream, for: userID, in: channel)
        }
    }

    var mediaAudioInputFormat: AudioFormat? {
        var format = AudioFormat()
        guard TT_GetMediaAudioInputFormat(instance, &format) != 0 else { return nil }
        return format
    }

    func insertMediaAudio(_ data: Data, format: AudioFormat) -> Bool {
        guard format.nChannels == 1 || format.nChannels == 2, format.nSampleRate > 0 else { return false }
        let stride = Int(format.nChannels) * MemoryLayout<Int16>.stride
        guard !data.isEmpty, data.count % stride == 0, data.count / stride <= format.nSampleRate else { return false }
        var block = AudioBlock()
        block.nSampleRate = format.nSampleRate
        block.nChannels = format.nChannels
        block.nSamples = Int32(data.count / stride)
        return data.withUnsafeBytes { bytes in
            block.lpRawAudio = UnsafeMutableRawPointer(mutating: bytes.baseAddress)
            return TT_InsertMediaAudioBlock(instance, &block) != 0
        }
    }

    func stopMediaAudioInput() {
        TT_InsertMediaAudioBlock(instance, nil)
    }

    var sendingDesktop: Bool {
        flags.rawValue & CLIENT_TX_DESKTOP.rawValue != 0
    }

    func sendDesktop(_ pixels: Data, width: Int, height: Int) -> Bool {
        guard width > 0, height > 0, width <= 4096, height <= 4096,
              ((width + 50) / 51) * ((height + 19) / 20) <= 4095,
              pixels.count == width * height * 4 else { return false }
        var window = DesktopWindow()
        window.nWidth = Int32(width)
        window.nHeight = Int32(height)
        window.nBytesPerLine = Int32(width * 4)
        window.nFrameBufferSize = Int32(pixels.count)
        window.bmpFormat = BMP_RGB32
        window.nProtocol = DESKTOPPROTOCOL_ZLIB_1
        return pixels.withUnsafeBytes { bytes in
            window.frameBuffer = UnsafeMutableRawPointer(mutating: bytes.baseAddress)
            return TT_SendDesktopWindow(instance, &window, BMP_NONE) >= 0
        }
    }

    func closeDesktop() {
        TT_CloseDesktopWindow(instance)
    }

    static func mediaFileInfo(path: String) -> MediaFileInfo? {
        var info = MediaFileInfo()
        guard path.utf8.count < TT_STRLEN, TT_GetMediaFileInfo(path, &info) != 0 else { return nil }
        return info
    }

    func streamMediaAudio(path: String) -> Bool {
        guard canStreamMediaAudio else { return false }
        var codec = VideoCodec()
        codec.nCodec = NO_CODEC
        return TT_StartStreamingMediaFileToChannel(instance, path, &codec) != 0
    }

    func updateMediaStream(paused: Bool, offsetMSec: UInt32? = nil) -> Bool {
        var playback = MediaFilePlayback()
        playback.bPaused = paused ? 1 : 0
        playback.uOffsetMSec = offsetMSec ?? UInt32(TT_MEDIAPLAYBACK_OFFSET_IGNORE)
        return TT_UpdateStreamingMediaFileToChannel(instance, &playback, nil) != 0
    }

    func stopMediaStream() {
        TT_StopStreamingMediaFileToChannel(instance)
    }
}

public extension TeamTalkMessagePayload {
    static func mediaFileInfo(from message: TTMessage, path: String) -> MediaFileInfo? {
        guard message.ttType == __MEDIAFILEINFO,
              TeamTalkString.decode(message.mediafileinfo.szFileName) == path else { return nil }
        return message.mediafileinfo
    }
}
