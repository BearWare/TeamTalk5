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

struct UserDetailView: View {
    @ObservedObject var model: UserDetailModel
    @ObservedObject var channels: ChannelListModel

    var body: some View {
        Form {
            Section("General") {
                VStack(alignment: .leading) {
                Text("Username")
                    Text(model.usernameText)
                }
                .accessibilityElement(children: .combine)
                .accessibilityLabel("Username")
                .accessibilityValue(model.usernameText)
                VStack(alignment: .leading) {
                    Text("User ID")
                    Text(String(model.userid))
                }
                .accessibilityLabel("User ID")
                .accessibilityValue(String(model.userid))
                .accessibilityElement(children: .combine)
                LabeledContent("Client", value: model.clientName)
            }

            Section("Volume Controls") {
                VStack(alignment: .leading, spacing: 8) {
                    HStack(spacing: 12) {
                        Text("Voice Volume")
                        Spacer(minLength: 16)
                        Text("\(Int(model.voiceVolume.rounded()))")
                            .font(.body.monospacedDigit())
                            .foregroundStyle(.secondary)
                    }
                    Slider(value: Binding(get: { model.voiceVolume }, set: { model.voiceVolumeChanged($0) }),
                           in: 0...100, step: 1)
                }
                Toggle("Mute Voice", isOn: Binding(
                    get: { model.isVoiceMuted },
                    set: { model.muteVoice($0) }
                ))
                VStack(alignment: .leading, spacing: 8) {
                    HStack(spacing: 12) {
                        Text("Media File Volume")
                        Spacer(minLength: 16)
                        Text("\(Int(model.mediaVolume.rounded()))")
                            .font(.body.monospacedDigit())
                            .foregroundStyle(.secondary)
                    }
                    Slider(value: Binding(get: { model.mediaVolume }, set: { model.mediaVolumeChanged($0) }),
                           in: 0...100, step: 1)
                }
                Toggle("Mute Media and Screen Audio", isOn: Binding(
                    get: { model.isMediaMuted },
                    set: { model.muteMediaStream($0) }
                ))
                screenSharingToggle
            }

            InterceptionView(userID: model.userid)

            Section("Subscriptions") {
                ForEach(model.subscriptionRows) { row in
                    Toggle(row.title, isOn: Binding(
                        get: { model.isSubscribed(to: row.type) },
                        set: { model.setSubscription(row.type, enabled: $0) }
                    ))
                    .disabled(model.isPending(row.type))
                }
            }

            let commands = channels.userCommands(model.userid)
            if !commands.isEmpty {
                Section("Actions") {
                    ForEach(commands.indices, id: \.self) { index in
                        let command = commands[index]
                        Button(command.title, role: command.action == .makeOperator ? nil : .destructive) {
                            channels.pendingUserCommand = command
                        }
                    }
                }
            }
        }
        .navigationTitle(model.displayName)
        .alert("Error", isPresented: Binding(
            get: { model.errorMessage != nil },
            set: { if !$0 { model.errorMessage = nil } }
        )) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(model.errorMessage ?? "")
        }
    }

    private var screenSharingToggle: some View {
        let intercepting = model.isSubscribed(to: SUBSCRIBE_INTERCEPT_DESKTOP)
        let hint = intercepting || model.isScreenSharingMuted ? "" :
            String(localized: "Stop receiving this user's shared screen. Voice and media audio are unaffected.")
        return Toggle(isOn: Binding(
            get: { model.isScreenSharingMuted },
            set: { model.muteScreenSharing($0) }
        )) {
            if intercepting {
                VStack(alignment: .leading) {
                    Text("Mute Screen Sharing in Channel")
                    Text("Screen interception stays active.")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
            } else {
                Text("Mute Screen Sharing")
            }
        }
        .disabled(model.isPending(SUBSCRIBE_DESKTOP))
        .accessibilityHint(hint)
    }
}
