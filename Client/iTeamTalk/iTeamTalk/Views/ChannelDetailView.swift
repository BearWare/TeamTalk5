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

struct ChannelDetailView: View {
    @ObservedObject var model: ChannelDetailModel
    @Environment(\.dismiss) private var dismiss
    @State private var confirmDelete = false
    @State private var confirmSave = false

    let setupCodec: () -> Void

    var body: some View {
        let editable = model.canEdit
        Form {
            Section("Channel Properties") {
                if editable && model.canRename {
                    formTextField("Name", text: $model.nameText)
                } else if !model.nameText.isEmpty {
                    LabeledContent("Name", value: model.nameText)
                }
                if editable {
                    formTextField("Topic", text: $model.topicText)
                    passwords
                } else {
                    LabeledContent("Topic", value: model.topicText)
                    if model.passwordProtected { Text("Password protected") }
                }
                if editable && model.canEditCodec {
                    Button(action: setupCodec) {
                        LabeledContent("Audio Codec", value: model.codecDescription)
                    }
                    .buttonStyle(.plain)
                } else {
                    LabeledContent("Audio Codec", value: model.codecDescription)
                }
                if model.isExistingChannel {
                    if model.canModify {
                        formTextField("Maximum users", text: $model.maxUsersText, keyboardType: .numberPad)
                        formTextField("File quota (bytes)", text: $model.diskQuotaText, keyboardType: .numberPad)
                    } else {
                        LabeledContent("Maximum users", value: model.maxUsersText)
                        LabeledContent("File quota (bytes)", value: model.diskQuotaText)
                    }
                }
            }
            Section {
                Toggle("Permanent Channel", isOn: $model.isPermanent)
                    .disabled(!model.canModify || model.isRoot)
                Toggle("No Interruptions", isOn: $model.hasNoInterruptions)
                Toggle("No Voice Activation", isOn: $model.hasNoVoiceActivation)
                Toggle("No Audio Recording", isOn: $model.hasNoAudioRecording)
                Toggle("Hidden Channel", isOn: $model.isHidden)
                    .disabled(!model.canModify || model.isExistingChannel)
                Toggle("Only operators receive all transmissions", isOn: $model.operatorReceiveOnly)
                Toggle("Classroom", isOn: $model.isClassroom)
            }
            .disabled(!editable)

            if model.isClassroom {
                Section("Allow everyone to transmit") {
                    stream("Voice", STREAMTYPE_VOICE)
                    stream("Video", STREAMTYPE_VIDEOCAPTURE)
                    stream("Desktop", STREAMTYPE_DESKTOP)
                    stream("Media files", STREAMTYPE_MEDIAFILE)
                    stream("Channel Messages", STREAMTYPE_CHANNELMSG)
                }
                .disabled(!editable)
            }

            if model.canJoin || model.canDelete {
                Section("Commands") {
                    if model.canJoin {
                        Button(action: model.joinChannelPressed) {
                            Text("Join Channel")
                                .frame(maxWidth: .infinity, alignment: .center)
                        }
                    }
                    if model.canDelete {
                        Button(role: .destructive) {
                            confirmDelete = true
                        } label: {
                            Text("Delete Channel")
                                .frame(maxWidth: .infinity, alignment: .center)
                        }
                        .confirmationDialog("Delete Channel?", isPresented: $confirmDelete,
                                            titleVisibility: .visible) {
                            Button("Delete Channel", role: .destructive, action: model.deleteChannel)
                        } message: {
                            Text(model.originalName + "\n" + String(localized: "Users will be removed and all subchannels will be deleted."))
                        }
                    }
                }
            }
        }
        .disabled(model.busy)
        .interactiveDismissDisabled(model.busy)
        .navigationTitle(model.navigationTitle)
        .toolbar {
            ToolbarItem(placement: .cancellationAction) {
                Button("Cancel", role: .cancel) {
                    dismiss()
                }
                .disabled(model.busy)
            }
            ToolbarItem(placement: .confirmationAction) {
                if model.busy {
                    ProgressView()
                } else if editable {
                    Button("Save") {
                        if model.saveWarning.isEmpty { model.createOrUpdate() }
                        else { confirmSave = true }
                    }
                }
            }
        }
        .alert("Save channel changes?", isPresented: $confirmSave) {
            Button("Cancel", role: .cancel) {}
            Button("Save", action: model.createOrUpdate)
        } message: {
            Text(model.saveWarning)
        }
        .alert("Enter Password", isPresented: $model.showingJoinAlert) {
            SecureField("Password", text: $model.joinPassword)
            Button("Join") { model.joinWithPassword() }
            Button("Cancel", role: .cancel) { model.joinPassword = "" }
        } message: {
            Text("Password")
        }
        .alert("Error", isPresented: Binding(
            get: { model.errorMessage != nil },
            set: { if !$0 { model.errorMessage = nil } }
        )) {
            Button("OK", role: .cancel) { }
        } message: {
            Text(model.errorMessage ?? "")
        }
        .onChange(of: model.shouldDismiss) { newValue in
            if newValue { dismiss() }
        }
    }

    @ViewBuilder
    private var passwords: some View {
        if model.isExistingChannel {
            if model.passwordProtected { Text("Password protected") }
            Toggle("Change Password", isOn: $model.changePassword)
        }
        if !model.isExistingChannel || model.changePassword {
            SecureField("Password", text: $model.passwordText)
                .textContentType(.newPassword)
        }
        if model.isExistingChannel {
            Toggle("Change Operator Password", isOn: $model.changeOperatorPassword)
        }
        if !model.isExistingChannel || model.changeOperatorPassword {
            SecureField("Operator Password", text: $model.operatorPasswordText)
                .textContentType(.newPassword)
        }
    }

    private func stream(_ title: LocalizedStringKey, _ type: StreamType) -> some View {
        Toggle(title, isOn: Binding(
            get: { model.classroomStreams & type.rawValue != 0 },
            set: { enabled in
                if enabled { model.classroomStreams |= type.rawValue }
                else { model.classroomStreams &= ~type.rawValue }
            }
        ))
    }
}
