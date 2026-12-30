import SwiftUI
import TeamTalkKit

struct BroadcastMessageView: View {
    @StateObject private var model = BroadcastMessageModel()
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            Form {
                Section("Send to everyone on the server") {
                    TextEditor(text: $model.text)
                        .frame(minHeight: 140)
                        .accessibilityLabel("Message")
                        .disabled(!model.pending.isEmpty)
                }
                if !model.pending.isEmpty { ProgressView() }
            }
            .navigationTitle("Broadcast message")
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel", role: .cancel) { dismiss() }
                        .disabled(!model.pending.isEmpty)
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Send", action: model.send)
                        .disabled(!model.canSend)
                }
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
        .interactiveDismissDisabled(!model.pending.isEmpty)
        .onAppear { TeamTalkClient.shared.addObserver(model) }
        .onDisappear { TeamTalkClient.shared.removeObserver(model) }
        .onChange(of: model.sent) { if $0 { dismiss() } }
    }
}

struct UserStatusView: View {
    @ObservedObject var model: ChannelListModel
    @Environment(\.dismiss) private var dismiss
    @State private var nickname = ""
    @State private var message = ""
    @State private var mode: Int32 = 0

    var body: some View {
        NavigationStack {
            Form {
                formTextField("Nickname", text: $nickname)
                    .disabled(TeamTalkClient.shared.myUserRights & USERRIGHT_LOCKED_NICKNAME.rawValue != 0)
                Section("Status") {
                    Picker("Status", selection: $mode) {
                        Text("Available").tag(Int32(0))
                        Text("Away").tag(Int32(1))
                        Text("Question").tag(Int32(2))
                        if mode > 2 { Text(String(mode)).tag(mode) }
                    }
                    TextField("Status message", text: $message, axis: .vertical)
                }
                .disabled(TeamTalkClient.shared.myUserRights & USERRIGHT_LOCKED_STATUS.rawValue != 0)
            }
            .navigationTitle("Nickname and Status")
            .onAppear {
                let client = TeamTalkClient.shared
                client.withUser(id: client.myUserID) { user in
                    nickname = TeamTalkString.user(.nickname, from: user)
                    mode = user.nStatusMode & Int32(StatusMode.STATUSMODE_MODE.rawValue)
                    message = TeamTalkString.user(.statusMessage, from: user)
                }
            }
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel", role: .cancel) { dismiss() }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Save") {
                        model.updateStatus(nickname: nickname, mode: mode, message: message)
                        dismiss()
                    }
                    .disabled(message.utf8.count >= TT_STRLEN || nickname.utf8.count >= TT_STRLEN)
                }
            }
        }
    }
}

struct BannedUsersView: View {
    let channelID: Int32
    @StateObject private var model = BannedUsersModel()
    @Environment(\.dismiss) private var dismiss
    @State private var selectedBan: TeamTalkBan?
    @State private var search = ""

    private var filteredBans: [TeamTalkBan] {
        model.bans.filter { ban in
            search.isEmpty || description(ban).localizedCaseInsensitiveContains(search)
        }
    }

    private func description(_ ban: TeamTalkBan) -> String {
        [ban.nickname, ban.username, ban.address].filter { !$0.isEmpty }.joined(separator: " · ")
    }

    var body: some View {
        NavigationStack {
            List {
                if model.busy {
                    ProgressView()
                } else if model.bans.isEmpty {
                    Text("No bans")
                }
                ForEach(filteredBans) { ban in
                    VStack(alignment: .leading) {
                        Text(description(ban))
                        Text([ban.owner, ban.date].filter { !$0.isEmpty }.joined(separator: " · "))
                            .foregroundStyle(.secondary)
                            .font(.footnote)
                        Button("Unban", role: .destructive) { selectedBan = ban }
                            .buttonStyle(.borderless)
                            .disabled(model.busy)
                    }
                }
            }
            .navigationTitle(channelID == 0 ? Text("Server Bans") : Text("Channel Bans"))
            .searchable(text: $search)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Done") { dismiss() }
                }
                ToolbarItem(placement: .primaryAction) {
                    Button { model.refresh(channelID: channelID) } label: {
                        Label("Refresh", systemImage: "arrow.clockwise")
                    }
                    .disabled(model.busy)
                }
            }
            .alert("Unban", isPresented: Binding(
                get: { selectedBan != nil },
                set: { if !$0 { selectedBan = nil } }
            ), presenting: selectedBan) { ban in
                Button("Unban", role: .destructive) { model.remove(ban) }
                Button("Cancel", role: .cancel) {}
            } message: { ban in
                Text(description(ban))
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
        .onAppear {
            TeamTalkClient.shared.addObserver(model)
            model.refresh(channelID: channelID)
        }
        .onDisappear { TeamTalkClient.shared.removeObserver(model) }
    }
}
