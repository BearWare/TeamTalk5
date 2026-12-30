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

import SwiftUI
import TeamTalkKit

final class MediaStreamModel: ObservableObject, TeamTalkEvent {
    @Published private(set) var fileName = ""
    @Published private(set) var duration: UInt32 = 0
    @Published private(set) var elapsed: UInt32 = 0
    @Published private(set) var isStreaming = false
    @Published private(set) var isPaused = false
    @Published private(set) var isSharingScreen = false
    @Published private(set) var isStartingScreen = false
    @Published var includeAppAudio = false
    @Published var alertMessage: String?

    private let client = TeamTalkClient.shared
    private let capture = ScreenCaptureModel()
    private var captureID: UUID?
    private var captureAudio = false
    private var pendingFrame: (Data, Int, Int)?
    private var channelID: Int32 = 0
    private var fileURL: URL?
    @Published private var importID: UUID?

    var isPreparing: Bool { importID != nil }
    var canStream: Bool { client.canStreamMediaAudio }
    var inChannel: Bool { client.myChannelID > 0 }
    var canShareScreen: Bool { client.canShareDesktop }
    var screenActive: Bool { captureID != nil }
    var channelAudio: String {
        client.withChannel(id: client.myChannelID) {
            ChannelDetailModel.codecDescription(for: $0.audiocodec)
        }
    }

    func shareScreen() {
        guard !isStreaming, !isPreparing, !screenActive, canShareScreen, ScreenCaptureModel.isSupported else { return }
        let channel = client.myChannelID
        let format = includeAppAudio ? client.mediaAudioInputFormat : nil
        guard !includeAppAudio || (canStream && format != nil) else {
            alertMessage = String(localized: "Media streaming is not allowed in this channel.")
            return
        }
        stop()
        let id = UUID()
        captureID = id
        captureAudio = format != nil
        channelID = channel
        isStartingScreen = true
        var audio: ((Data) -> Void)?
        if let format {
            audio = { [weak self] data in
                guard let self, self.captureID == id, self.isSharingScreen else { return }
                guard channel == self.client.myChannelID else {
                    self.stop()
                    return
                }
                if !self.client.insertMediaAudio(data, format: format) {
                    self.stop()
                    self.alertMessage = String(localized: "Could not transmit app audio.")
                }
            }
        }
        capture.start(sampleRate: format?.nSampleRate ?? 0, channels: format?.nChannels ?? 0,
                      video: { [weak self] pixels, width, height in
            guard let self, self.captureID == id, self.isSharingScreen else { return }
            self.pendingFrame = (pixels, width, height)
            self.sendPendingFrame()
        }, audio: audio, started: { [weak self] in
            guard let self, self.captureID == id else { return }
            guard self.canContinueSharing else {
                self.stop()
                return
            }
            if self.captureAudio {
                do {
                    try setSharingAppAudio(true)
                } catch {
                    self.stop()
                    self.alertMessage = error.localizedDescription
                    return
                }
            }
            self.isStartingScreen = false
            self.isSharingScreen = true
        }, stopped: { [weak self] error in
            guard let self, self.captureID == id else { return }
            self.stop()
            self.alertMessage = error
        })
    }

    private var canContinueSharing: Bool {
        channelID == client.myChannelID && canShareScreen && (!captureAudio || canStream)
    }

    private func sendPendingFrame() {
        guard let (pixels, width, height) = pendingFrame, !client.sendingDesktop else { return }
        pendingFrame = nil
        guard canContinueSharing else {
            stop()
            return
        }
        if !client.sendDesktop(pixels, width: width, height: height) {
            stop()
            alertMessage = String(localized: "Could not transmit the screen.")
        }
    }

    func chooseFile(_ url: URL) {
        guard !isStreaming, !screenActive, canStream else { return }
        stop()

        let id = UUID()
        importID = id
        channelID = client.myChannelID
        let destination = FileManager.default.temporaryDirectory
            .appendingPathComponent(id.uuidString)
            .appendingPathExtension(url.pathExtension)

        Task { @MainActor [weak self] in
            let result = await Task.detached(priority: .userInitiated) { () throws -> UInt32? in
                try copyImportedFile(from: url, to: destination)
                guard let info = TeamTalkClient.mediaFileInfo(path: destination.path),
                      info.audioFmt.nSampleRate > 0, info.uDurationMSec > 0 else { return nil }
                return info.uDurationMSec
            }.result

            guard let self, self.importID == id else {
                try? FileManager.default.removeItem(at: destination)
                return
            }
            self.importID = nil
            self.fileURL = destination
            guard self.channelID == self.client.myChannelID, self.canStream else {
                self.stop()
                return
            }
            switch result {
            case .success(let duration?):
                self.fileName = url.lastPathComponent
                self.duration = duration
            case .success(nil):
                self.stop()
                self.alertMessage = String(localized: "The file has no supported audio track.")
            case .failure(let error):
                self.stop()
                self.alertMessage = error.localizedDescription
            }
        }
    }

    func start() {
        guard !isStreaming, let fileURL else { return }
        guard channelID == client.myChannelID, client.streamMediaAudio(path: fileURL.path) else {
            alertMessage = String(localized: "Failed to stream media file.")
            return
        }
        isStreaming = true
    }

    func togglePause() {
        guard isStreaming else { return }
        if client.updateMediaStream(paused: !isPaused) {
            isPaused.toggle()
        } else {
            alertMessage = String(localized: "Failed to update media stream.")
        }
    }

    func seek(to offset: UInt32) {
        guard isStreaming, duration > 0 else { return }
        let position = min(offset, duration - 1)
        if client.updateMediaStream(paused: isPaused, offsetMSec: position) {
            elapsed = position
        } else {
            alertMessage = String(localized: "Failed to update media stream.")
        }
    }

    func stop() {
        if screenActive {
            captureID = nil
            pendingFrame = nil
            capture.stop()
            if captureAudio {
                client.stopMediaAudioInput()
                try? setSharingAppAudio(false)
            }
            if isSharingScreen { client.closeDesktop() }
            captureAudio = false
            isStartingScreen = false
            isSharingScreen = false
        }
        if isStreaming { client.stopMediaStream() }
        if let fileURL { try? FileManager.default.removeItem(at: fileURL) }
        fileURL = nil
        importID = nil
        channelID = 0
        isStreaming = false
        isPaused = false
        fileName = ""
        duration = 0
        elapsed = 0
        alertMessage = nil
    }

    func handleTTMessage(_ m: TTMessage) {
        switch m.nClientEvent {
        case CLIENTEVENT_DESKTOPWINDOW_TRANSFER:
            sendPendingFrame()
        case CLIENTEVENT_STREAM_MEDIAFILE:
            guard isStreaming, let fileURL,
                  let info = TeamTalkMessagePayload.mediaFileInfo(from: m, path: fileURL.path) else { return }
            switch info.nStatus {
            case MFS_STARTED, MFS_PAUSED, MFS_PLAYING:
                elapsed = min(info.uElapsedMSec, duration)
                isPaused = info.nStatus == MFS_PAUSED
            case MFS_ERROR:
                stop()
                alertMessage = String(localized: "Failed to stream media file.")
            case MFS_FINISHED, MFS_ABORTED, MFS_CLOSED:
                stop()
            default:
                break
            }
        case CLIENTEVENT_CMD_CHANNEL_UPDATE, CLIENTEVENT_CMD_USER_JOINED, CLIENTEVENT_CMD_USER_LEFT,
             CLIENTEVENT_CMD_MYSELF_LOGGEDIN:
            let left = m.nClientEvent == CLIENTEVENT_CMD_USER_LEFT &&
                TeamTalkMessagePayload.user(from: m).nUserID == client.myUserID
            if channelID != 0 && (left || channelID != client.myChannelID || !(screenActive ? canContinueSharing : canStream)) {
                stop()
            }
            if !canStream { includeAppAudio = false }
            objectWillChange.send()
        case CLIENTEVENT_CON_LOST, CLIENTEVENT_CMD_MYSELF_LOGGEDOUT, CLIENTEVENT_CMD_MYSELF_KICKED:
            stop()
        default:
            break
        }
    }
}
