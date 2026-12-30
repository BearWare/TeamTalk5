import SwiftUI
import TeamTalkKit

struct UserAccountsView: View {
    let channels: [Int32: Channel]
    let encrypted: Bool
    @Environment(\.dismiss) private var dismiss
    @StateObject private var model = UserAccountsModel()
    @State private var search = ""
    @State private var showWarning = false
    @State private var started = false

    private var filteredAccounts: [TeamTalkUserAccount] {
        model.accounts.filter {
            search.isEmpty || $0.username.localizedCaseInsensitiveContains(search) ||
                $0.note.localizedCaseInsensitiveContains(search)
        }
    }

    var body: some View {
        NavigationStack {
            List {
                if model.busy {
                    ProgressView("Loading accounts")
                } else if model.ready && model.accounts.isEmpty {
                    Text("No user accounts")
                }
                ForEach(filteredAccounts) { account in
                    Button {
                        model.edit(account)
                    } label: {
                        LabeledContent {
                            if account.userType & USERTYPE_ADMIN.rawValue != 0 {
                                Text("Administrator")
                            } else if account.userType == USERTYPE_NONE.rawValue {
                                Text("Disabled")
                            } else {
                                Text("User")
                            }
                        } label: {
                            if account.username.isEmpty {
                                Text("Anonymous User")
                            } else {
                                Text(account.username)
                            }
                        }
                    }
                    .disabled(!model.ready)
                }
            }
            .searchable(text: $search)
            .navigationTitle("User Accounts")
            .navigationDestination(isPresented: $model.editing) {
                UserAccountDetailView(model: model, channels: channels)
            }
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Done") { dismiss() }
                }
                ToolbarItemGroup(placement: .navigationBarTrailing) {
                    Button(action: model.refresh) {
                        Label("Refresh", systemImage: "arrow.clockwise")
                    }
                    .disabled(!started || model.busy)
                    Button { model.edit() } label: {
                        Label("New User Account", systemImage: "plus")
                    }
                    .disabled(!model.ready || model.busy)
                }
            }
        }
        .interactiveDismissDisabled(model.editing && model.busy)
        .onAppear {
            guard TeamTalkClient.shared.isAdministrator else {
                dismiss()
                return
            }
            model.start()
            if encrypted {
                start()
            } else {
                showWarning = true
            }
        }
        .onDisappear { model.stop() }
        .onChange(of: model.shouldDismiss) { if $0 { dismiss() } }
        .onChange(of: model.editing) { if !$0 { model.draft = UserAccountDraft() } }
        .alert("Unencrypted connection", isPresented: $showWarning) {
            Button("Cancel", role: .cancel) { dismiss() }
            Button("Continue", action: start)
        } message: {
            Text("The server will send account passwords without encryption. Continue?")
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

    private func start() {
        started = true
        model.refresh()
    }
}

private struct UserAccountDetailView: View {
    @ObservedObject var model: UserAccountsModel
    let channels: [Int32: Channel]
    @State private var confirmDelete = false
    @State private var confirmSave = false
    @State private var paths = [Int32: String]()

    var body: some View {
        Form {
            accountSection
            if model.draft.account.userType & USERTYPE_ADMIN.rawValue == 0 {
                rightsSections
                operatorSection
            }
            Section {
                formTextField("Audio bitrate (bps)", text: $model.draft.audioLimit, keyboardType: .numberPad)
                formTextField("Command limit", text: $model.draft.commandLimit, keyboardType: .numberPad)
                formTextField("Interval (ms)", text: $model.draft.commandInterval, keyboardType: .numberPad)
            } header: {
                Text("Limits")
            } footer: {
                Text("Use zero for no limit. Set the command limit and interval together.")
            }
            if let original = model.draft.original {
                Section {
                    if !original.lastLogin.isEmpty {
                        LabeledContent("Last login", value: original.lastLogin)
                    }
                    if !original.lastModified.isEmpty {
                        LabeledContent("Last modified", value: original.lastModified)
                    }
                    Button("Delete User Account", role: .destructive) { confirmDelete = true }
                        .confirmationDialog("Delete User Account?", isPresented: $confirmDelete,
                                            titleVisibility: .visible) {
                            Button("Delete", role: .destructive, action: model.delete)
                        } message: {
                            Text(original.username.isEmpty ? String(localized: "Anonymous User") : original.username)
                        }
                }
            }
        }
        .disabled(model.busy)
        .navigationTitle(model.draft.original == nil ? Text("New User Account") : Text("Edit User Account"))
        .navigationBarBackButtonHidden(model.busy)
        .toolbar {
            ToolbarItem(placement: .confirmationAction) {
                if model.busy {
                    ProgressView()
                } else {
                    Button("Save") {
                        if model.draft.needsConfirmation { confirmSave = true }
                        else { model.save() }
                    }
                }
            }
        }
        .alert("Save User Account?", isPresented: $confirmSave) {
            Button("Cancel", role: .cancel) {}
            Button("Save", action: model.save)
        } message: {
            Text(confirmationMessage)
        }
        .onAppear {
            var available = [Int32: String]()
            for channel in channels.values where channel.uChannelType & CHANNEL_PERMANENT.rawValue != 0 {
                available[channel.nChannelID] = TeamTalkClient.shared.channelPath(id: channel.nChannelID)
            }
            paths = available
        }
    }

    private var confirmationMessage: String {
        let draft = model.draft
        var messages = [String]()
        if draft.username.isEmpty { messages.append(String(localized: "This account allows anonymous login.")) }
        if draft.updatesPassword && draft.password.isEmpty {
            messages.append(String(localized: "This account will have no password."))
        }
        if draft.account.userType == USERTYPE_ADMIN.rawValue {
            messages.append(String(localized: "This account will have full administrator rights."))
        } else if draft.original?.userType == USERTYPE_ADMIN.rawValue {
            messages.append(String(localized: "This account will lose administrator rights."))
        }
        return messages.joined(separator: "\n")
    }

    private var accountSection: some View {
        Section("User Account") {
            formTextField("Username", text: $model.draft.account.username, disabled: model.draft.original != nil)
            if model.draft.isWebLogin {
                Text("BearWare.dk Web Login")
                if model.draft.username == AppInfo.WEBLOGIN_BEARWARE_USERNAME {
                    Text("These rights apply to all BearWare.dk users without a separate account.")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
            } else {
                if model.draft.original != nil {
                    Toggle("Change Password", isOn: $model.draft.changePassword)
                }
                if model.draft.updatesPassword {
                    SecureField("Password", text: $model.draft.password)
                        .textContentType(.newPassword)
                }
            }
            Picker("User Type", selection: $model.draft.account.userType) {
                Text("User").tag(USERTYPE_DEFAULT.rawValue)
                Text("Administrator").tag(USERTYPE_ADMIN.rawValue)
                Text("Disabled").tag(USERTYPE_NONE.rawValue)
            }
            formTextField("Note", text: $model.draft.account.note)
            formTextField("User Data", text: $model.draft.userData, keyboardType: .numbersAndPunctuation)
            formTextField("Initial Channel", text: $model.draft.account.initialChannel)
            if !paths.isEmpty {
                Menu("Choose Channel") {
                    ForEach(paths.values.sorted(), id: \.self) { path in
                        Button(path) { model.draft.account.initialChannel = path }
                    }
                }
            }
        }
    }

    private var operatorSection: some View {
        let ids = Set(paths.keys).union(model.draft.account.operatorChannels)
        return Section {
            DisclosureGroup("Automatic Channel Operator") {
                ForEach(ids.sorted { (paths[$0] ?? "") < (paths[$1] ?? "") }, id: \.self) { id in
                    Toggle(paths[id] ?? "#\(id)", isOn: Binding(
                        get: { model.draft.account.operatorChannels.contains(id) },
                        set: { enabled in
                            if enabled { model.draft.account.operatorChannels.insert(id) }
                            else { model.draft.account.operatorChannels.remove(id) }
                        }
                    ))
                    .disabled(!model.draft.account.operatorChannels.contains(id) &&
                              model.draft.account.operatorChannels.count >= TT_CHANNELS_OPERATOR_MAX)
                }
            }
        }
    }

    @ViewBuilder
    private var rightsSections: some View {
        Section("User Rights") {
            right(USERRIGHT_MULTI_LOGIN, "Allow multiple logins")
            right(USERRIGHT_VIEW_ALL_USERS, "View all users")
            right(USERRIGHT_VIEW_HIDDEN_CHANNELS, "View hidden channels")
            right(USERRIGHT_CREATE_TEMPORARY_CHANNEL, "Create temporary channels")
            right(USERRIGHT_UPLOAD_FILES, "Upload files")
            right(USERRIGHT_DOWNLOAD_FILES, "Download files")
            right(USERRIGHT_LOCKED_NICKNAME, "Lock nickname")
            right(USERRIGHT_LOCKED_STATUS, "Lock status")
        }
        Section("Communication") {
            right(USERRIGHT_TEXTMESSAGE_USER, "Send private messages")
            right(USERRIGHT_TEXTMESSAGE_CHANNEL, "Send channel messages")
            right(USERRIGHT_TEXTMESSAGE_BROADCAST, "Send broadcast messages")
            right(USERRIGHT_TRANSMIT_VOICE, "Transmit voice")
            right(USERRIGHT_RECORD_VOICE, "Record voice")
            right(USERRIGHT_TRANSMIT_VIDEOCAPTURE, "Transmit video")
            right(USERRIGHT_TRANSMIT_MEDIAFILE_AUDIO, "Stream audio files")
            right(USERRIGHT_TRANSMIT_MEDIAFILE_VIDEO, "Stream video files")
            right(USERRIGHT_TRANSMIT_DESKTOP, "Share desktop")
            right(USERRIGHT_TRANSMIT_DESKTOPINPUT, "Control shared desktops")
        }
        Section("Administration") {
            right(USERRIGHT_MODIFY_CHANNELS, "Modify channels")
            right(USERRIGHT_OPERATOR_ENABLE, "Assign channel operators")
            right(USERRIGHT_KICK_USERS, "Kick users")
            right(USERRIGHT_BAN_USERS, "Ban users")
            right(USERRIGHT_MOVE_USERS, "Move users")
            right(USERRIGHT_UPDATE_SERVERPROPERTIES, "Update server properties")
        }
    }

    private func right(_ right: UserRight, _ title: LocalizedStringKey) -> some View {
        Toggle(title, isOn: Binding(
            get: { model.draft.account.rights & right.rawValue != 0 },
            set: { enabled in
                if enabled { model.draft.account.rights |= right.rawValue }
                else { model.draft.account.rights &= ~right.rawValue }
            }
        ))
    }
}
