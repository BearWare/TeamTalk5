import SwiftUI
import TeamTalkKit

struct ServerPropertiesView: View {
    @Environment(\.dismiss) private var dismiss
    @StateObject private var model = ServerPropertiesModel()
    @State private var confirmSave = false
    @State private var confirmDiscard = false

    var body: some View {
        NavigationStack {
            Form {
                if model.conflict {
                    Section {
                        Text("Server properties changed. Reload to discard your edits and view the current settings.")
                        Button("Reload", action: model.reload)
                    }
                }
                Section("Server Properties") {
                    if model.canUpdate {
                        formTextField("Name", text: $model.draft.name)
                        Toggle("Automatically save changes", isOn: $model.draft.autoSave)
                    } else {
                        LabeledContent("Name", value: model.draft.name)
                    }
                    LabeledContent("Server version", value: model.version)
                    LabeledContent("Protocol version", value: model.protocolVersion)
                }
                Section("Message of the Day") {
                    if model.canUpdate {
                        TextField("Message of the Day", text: $model.draft.messageOfTheDay, axis: .vertical)
                            .lineLimit(2...10)
                            .autocorrectionDisabled()
                        Menu("Insert variable") {
                            ForEach(["%users%", "%admins%", "%uptime%", "%voicetx%", "%voicerx%", "%lastuser%"],
                                    id: \.self) { variable in
                                Button(variable) { model.draft.messageOfTheDay += variable }
                            }
                        }
                    }
                    if !model.canUpdate || model.messageOfTheDay != model.draft.messageOfTheDay {
                        Text(model.messageOfTheDay)
                            .textSelection(.enabled)
                    }
                }
                limits
                if model.isAdministrator {
                    Section {
                        Button("Save Server Configuration") { confirmSave = true }
                            .disabled(model.busy || model.changed || model.conflict)
                            .confirmationDialog("Save the current server configuration?", isPresented: $confirmSave,
                                                titleVisibility: .visible) {
                                Button("Save", action: model.saveConfiguration)
                            }
                    }
                    statistics
                }
            }
            .disabled(model.submitting)
            .navigationTitle("Server Properties")
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Done") {
                        if model.changed { confirmDiscard = true }
                        else { dismiss() }
                    }
                    .disabled(model.submitting)
                }
                if model.canUpdate {
                    ToolbarItem(placement: .confirmationAction) {
                        Button("Apply", action: model.update)
                            .disabled(model.busy || !model.changed || model.conflict)
                    }
                }
            }
        }
        .interactiveDismissDisabled(model.changed || model.submitting)
        .onAppear { model.start() }
        .onDisappear { model.stop() }
        .onChange(of: model.shouldDismiss) { if $0 { dismiss() } }
        .alert("Discard changes?", isPresented: $confirmDiscard) {
            Button("Discard", role: .destructive) { dismiss() }
            Button("Cancel", role: .cancel) {}
        }
        .alert("Server configuration saved", isPresented: $model.configurationSaved) {
            Button("OK", role: .cancel) {}
        }
        .alert("Error", isPresented: Binding(
            get: { model.errorMessage != nil },
            set: { if !$0 { model.errorMessage = nil } }
        )) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(model.errorMessage ?? "")
        }
    }

    @ViewBuilder
    private var limits: some View {
        Section("Limits") {
            number("Maximum users", text: $model.draft.maxUsers)
            number("User timeout (s)", text: $model.draft.timeout)
            if model.canUpdate {
                number("Maximum failed logins", text: $model.draft.loginAttempts)
            }
            number("Maximum logins per IP address", text: $model.draft.loginsPerIP)
            number("Login delay (ms)", text: $model.draft.loginDelay)
        }
        Section {
            number("Voice", text: $model.draft.voiceLimit)
            number("Video", text: $model.draft.videoLimit)
            number("Media files", text: $model.draft.mediaLimit)
            number("Desktop", text: $model.draft.desktopLimit)
            number("Total", text: $model.draft.totalLimit)
        } header: {
            Text("Bandwidth limits (bytes/s)")
        } footer: {
            Text("Use zero for unlimited bandwidth.")
        }
    }

    @ViewBuilder
    private func number(_ title: LocalizedStringKey, text: Binding<String>) -> some View {
        if model.canUpdate {
            formTextField(title, text: text, keyboardType: .numberPad)
        } else {
            LabeledContent(title, value: text.wrappedValue)
        }
    }

    @ViewBuilder
    private var statistics: some View {
        Section("Server Statistics") {
            if let stats = model.statistics {
                LabeledContent("Uptime", value: uptime(stats.nUptimeMSec))
                LabeledContent("Users served", value: String(stats.nUsersServed))
                LabeledContent("Peak users", value: String(stats.nUsersPeak))
            }
            Button("Refresh statistics", action: model.refreshStatistics)
                .disabled(model.busy)
        }
        if let stats = model.statistics {
            Section("Received / Sent") {
                traffic("Voice", stats.nVoiceBytesRX, stats.nVoiceBytesTX)
                traffic("Video", stats.nVideoCaptureBytesRX, stats.nVideoCaptureBytesTX)
                traffic("Media files", stats.nMediaFileBytesRX, stats.nMediaFileBytesTX)
                traffic("Desktop", stats.nDesktopBytesRX, stats.nDesktopBytesTX)
                traffic("Files", stats.nFilesRx, stats.nFilesTx)
                traffic("Total", stats.nTotalBytesRX, stats.nTotalBytesTX)
            }
        }
    }

    private func traffic(_ title: LocalizedStringKey, _ received: Int64, _ sent: Int64) -> some View {
        let rx = ByteCountFormatter.string(fromByteCount: received, countStyle: .binary)
        let tx = ByteCountFormatter.string(fromByteCount: sent, countStyle: .binary)
        return LabeledContent(title, value: "\(rx) / \(tx)")
    }

    private func uptime(_ milliseconds: Int64) -> String {
        let formatter = DateComponentsFormatter()
        formatter.allowedUnits = [.day, .hour, .minute, .second]
        formatter.unitsStyle = .abbreviated
        return formatter.string(from: Double(milliseconds) / 1000) ?? ""
    }
}
