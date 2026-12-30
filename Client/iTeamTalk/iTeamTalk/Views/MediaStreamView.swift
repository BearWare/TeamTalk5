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
import UniformTypeIdentifiers

struct MediaStreamView: View {
    @ObservedObject var model: MediaStreamModel
    @State private var choosingFile = false
    @State private var seekPosition: Double?

    var body: some View {
        Form {
            if model.inChannel {
                LabeledContent("Channel audio", value: model.channelAudio)
                screenSharing
                if !model.screenActive {
                    mediaFile
                }
            } else {
                Text("Join a channel to share media.")
            }
        }
        .navigationTitle("Media")
        .fileImporter(isPresented: $choosingFile, allowedContentTypes: [.audio, .movie]) { result in
            switch result {
            case .success(let url):
                model.chooseFile(url)
            case .failure(let error):
                model.alertMessage = error.localizedDescription
            }
        }
        .alert("Error", isPresented: Binding(
            get: { model.alertMessage != nil },
            set: { if !$0 { model.alertMessage = nil } }
        )) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(model.alertMessage ?? "")
        }
        .onChange(of: model.isStreaming) { _ in seekPosition = nil }
    }

    private var screenSharing: some View {
        Section {
            if model.isStartingScreen {
                ProgressView("Starting screen sharing…")
                Button("Cancel", role: .cancel, action: model.stop)
            } else if model.isSharingScreen {
                Label("Sharing your screen", systemImage: "rectangle.on.rectangle")
                if model.includeAppAudio {
                    Label("Sharing app audio", systemImage: "speaker.wave.2")
                }
                Button("Stop Sharing", role: .destructive, action: model.stop)
            } else if !ScreenCaptureModel.isSupported {
                Text("Screen sharing requires a compatible device with iOS 27 or later.")
            } else if !model.canShareScreen {
                Text("Screen sharing is not allowed in this channel.")
            } else {
                Toggle("Include app audio", isOn: $model.includeAppAudio)
                    .disabled(!model.canStream || model.isStreaming)
                Button("Share Screen", action: model.shareScreen)
                    .disabled(model.isPreparing || model.isStreaming)
            }
        } header: {
            Text("Screen Sharing")
        } footer: {
            if !model.screenActive && ScreenCaptureModel.isSupported && model.canShareScreen {
                Text("Your channel can see the screen you select, including visible notifications. App audio is sent separately from your microphone.")
            }
        }
    }

    @ViewBuilder
    private var mediaFile: some View {
        Section {
            if model.isPreparing {
                ProgressView("Preparing media file…")
            } else if !model.fileName.isEmpty {
                LabeledContent("File", value: model.fileName)
                LabeledContent("Duration", value: timeString(model.duration))
            }

            if !model.isStreaming && !model.isPreparing {
                Button("Choose File") { choosingFile = true }
                    .disabled(!model.canStream)
            }
        } header: {
            Text("Stream Media File")
        } footer: {
            if model.canStream {
                Text("Only the audio track is streamed to your channel.")
            } else {
                Text("Media streaming is not allowed in this channel.")
            }
        }

        if model.isStreaming {
            Section {
                let position = seekPosition ?? Double(model.elapsed)
                Slider(value: Binding(
                    get: { position },
                    set: { seekPosition = $0 }
                ), in: 0...Double(max(1, model.duration))) { editing in
                    if !editing, let offset = seekPosition {
                        model.seek(to: UInt32(offset))
                        seekPosition = nil
                    }
                }
                .accessibilityLabel("Playback position")
                .accessibilityValue(timeString(UInt32(position)))
                .accessibilityAdjustableAction { direction in
                    let step = min(10000, Double(model.duration) / 10)
                    switch direction {
                    case .increment:
                        model.seek(to: UInt32(min(Double(model.duration), position + step)))
                    case .decrement:
                        model.seek(to: UInt32(max(0, position - step)))
                    @unknown default:
                        break
                    }
                }
                LabeledContent("Elapsed", value: timeString(UInt32(position)))
                    .monospacedDigit()

                if model.isPaused {
                    Button("Resume", action: model.togglePause)
                } else {
                    Button("Pause", action: model.togglePause)
                }
                Button("Stop Streaming", role: .destructive, action: model.stop)
            }
        } else if !model.fileName.isEmpty {
            Button("Start Streaming", action: model.start)
                .disabled(!model.canStream)
        }
    }

    private func timeString(_ milliseconds: UInt32) -> String {
        let duration = Duration.milliseconds(Int64(milliseconds))
        return duration.formatted(.time(pattern: model.duration >= 3600000 ? .hourMinuteSecond : .minuteSecond))
    }
}
