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

// MARK: - Container view

struct ChannelListContainerView: View {
    @ObservedObject var model: ChannelListModel
    @State private var isPressingTalkButton = false

    var body: some View {
        VStack(spacing: 0) {
            ChannelListView(model: model)
            Text("Talk")
                .frame(maxWidth: .infinity)
                .frame(height: 50)
                .background(model.isTransmitting ? Color.red : Color.green)
                .foregroundStyle(.white)
                .fontWeight(.semibold)
                .contentShape(Rectangle())
            .simultaneousGesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { _ in
                        guard !isPressingTalkButton else { return }
                        isPressingTalkButton = true
                        model.txBtnDown()
                    }
                    .onEnded { _ in
                        guard isPressingTalkButton else { return }
                        isPressingTalkButton = false
                        model.txBtnUp()
                    }
            )
            .accessibilityLabel("Push to Talk")
            .accessibilityHint(model.pttHint)
            .accessibilityValue(model.isTransmitting
                ? Text("Active")
                : Text("Inactive"))
            .accessibilityAddTraits(.isButton)
            .accessibilityAction(.magicTap) {
                model.txBtnAccessibilityAction()
            }
        }
        .navigationTitle(model.navigationTitle)
        .alert("Enter Password", isPresented: $model.showingJoinPasswordAlert) {
            SecureField("Password", text: $model.joinPassword)
            Button("Join") { model.confirmJoinWithPassword() }
            Button("Cancel", role: .cancel) { }
        } message: {
            Text("Password")
        }
    }
}

struct UserCommandAlerts: ViewModifier {
    @ObservedObject var model: ChannelListModel

    func body(content: Content) -> some View {
        content.alert("Actions", isPresented: Binding(
            get: { model.pendingUserCommand != nil },
            set: { if !$0 { model.pendingUserCommand = nil } }
        ), presenting: model.pendingUserCommand) { command in
            Button(command.title, role: command.action == .makeOperator ? nil : .destructive) {
                model.perform(command)
            }
            Button("Cancel", role: .cancel) {}
        } message: { command in
            Text(command.name)
        }
        .alert("Error", isPresented: Binding(
            get: { model.errorMessage != nil },
            set: { if !$0 { model.errorMessage = nil } }
        )) {
            Button("OK", role: .cancel) { }
        } message: {
            Text(model.errorMessage ?? "")
        }
    }
}

// MARK: - List view

struct ChannelListView: View {
    @ObservedObject var model: ChannelListModel

    var body: some View {
        List(model.rows) { row in
            switch row {
            case .join:
                Button(action: model.joinCurrentChannel) {
                    Text("Join this channel")
                        .frame(maxWidth: .infinity, alignment: .center)
                }

            case .user(let user):
                let details = model.userDetails(user)
                let isMoveSelected = model.isMoveUserSelected(userid: user.nUserID)
                HStack(spacing: 10) {
                    Image(details.iconName)
                        .resizable()
                        .frame(width: 36, height: 36)
                        .accessibilityLabel(details.iconAccessibilityLabel)

                    VStack(alignment: .leading, spacing: 2) {
                        Text(details.title)
                            .font(.body)
                            .lineLimit(1)
                        if let subtitle = details.subtitle {
                            Text(subtitle)
                                .font(.footnote)
                                .foregroundStyle(.secondary)
                                .lineLimit(2)
                        }
                    }

                    Spacer(minLength: 12)

                    if isMoveSelected {
                        Image(systemName: "checkmark.circle.fill")
                            .foregroundStyle(.green)
                    }

                    Button {
                        model.showTextMessages(userid: user.nUserID)
                    } label: {
                        Image(details.messageIconName)
                            .resizable()
                            .frame(width: 24, height: 24)
                    }
                    .buttonStyle(.borderless)
                    .accessibilityLabel("Text Messaging")
                }
                .accessibilityElement(children: .combine)
                .contentShape(Rectangle())
                .onTapGesture {
                    model.selectRow(.user(user))
                }
                .accessibilityAction(named: "Show user details") {
                    model.selectRow(.user(user))
                }
                .accessibilityAction(named: "Message this user") {
                    model.showTextMessages(userid: user.nUserID)
                }
                .accessibilityAction(named: "Mute") {
                    model.muteUser(userid: user.nUserID)
                }
                .contextMenu {
                    userActions(user)
                }
                .accessibilityActions {
                    userActions(user)
                }

            case .channel(let channel):
                let details = model.channelDetails(channel)
                HStack(spacing: 10) {
                    Image(details.iconName)
                        .resizable()
                        .frame(width: 36, height: 36)
                        .accessibilityLabel(details.iconAccessibilityLabel)

                    VStack(alignment: .leading, spacing: 2) {
                        Text(limitText(details.title))
                            .font(.body)
                            .foregroundStyle(details.isParent ? .secondary : .primary)
                            .lineLimit(1)
                        if let subtitle = details.subtitle {
                            Text(subtitle)
                                .font(.footnote)
                                .foregroundStyle(.secondary)
                                .lineLimit(2)
                        }
                    }

                    Spacer(minLength: 12)

                    Button(details.actionTitle) {
                        model.showChannelDetail(channelID: channel.nChannelID)
                    }
                    .buttonStyle(.borderless)
                }
                // Otherwise VoiceOver reads the Edit/View button and double-tap activates it
                .accessibilityElement(children: .ignore)
                .accessibilityLabel(channelAccessibilityLabel(details))
                .accessibilityHint(model.moveDestinationAccessibilityHint())
                .contentShape(Rectangle())
                .onTapGesture {
                    model.selectRow(.channel(channel))
                }
                .accessibilityAction {
                    model.selectRow(.channel(channel))
                }
                .accessibilityAction(named: details.propertiesActionTitle) {
                    model.showChannelDetail(channelID: channel.nChannelID)
                }
                .accessibilityAction(named: "Move users here") {
                    model.moveIntoChannel(channelID: channel.nChannelID)
                }
                .accessibilityAction(named: "Join channel") {
                    model.joinChannelFromAccessibility(channelID: channel.nChannelID)
                }
                .contextMenu {
                    if channel.nChannelID != model.mychannel.nChannelID {
                        Button("Join channel") { model.joinNewChannel(channel) }
                    }
                    if !model.moveusers.isEmpty && model.hasRight(USERRIGHT_MOVE_USERS) {
                        Button("Move users here") { model.moveIntoChannel(channelID: channel.nChannelID) }
                    }
                }
            }
        }
    }

    @ViewBuilder
    private func userActions(_ user: User) -> some View {
        if model.hasRight(USERRIGHT_MOVE_USERS) {
            Button(model.moveUserActionTitle(userid: user.nUserID)) { model.moveUser(userid: user.nUserID) }
        }
        let commands = model.userCommands(user.nUserID)
        ForEach(commands.indices, id: \.self) { index in
            let command = commands[index]
            Button(command.title) { model.pendingUserCommand = command }
        }
    }

    private func channelAccessibilityLabel(_ details: ChannelDisplayDetails) -> String {
        var parts = [details.iconAccessibilityLabel, limitText(details.title)]
        if let subtitle = details.subtitle, !subtitle.isEmpty {
            parts.append(subtitle)
        }
        return parts.joined(separator: ", ")
    }
}

struct OnlineUsersView: View {
    @ObservedObject var model: ChannelListModel
    @State private var search = ""

    private var users: [User] {
        model.users.values.filter {
            search.isEmpty || getDisplayName($0).localizedCaseInsensitiveContains(search) ||
                TeamTalkString.user(.username, from: $0).localizedCaseInsensitiveContains(search)
        }.sorted { getDisplayName($0).localizedStandardCompare(getDisplayName($1)) == .orderedAscending }
    }

    var body: some View {
        List(users, id: \.nUserID) { user in
            HStack {
                Button { model.showUserDetail(userid: user.nUserID) } label: {
                    VStack(alignment: .leading) {
                        Text(getDisplayName(user))
                        if let path = TeamTalkClient.shared.channelPath(id: user.nChannelID) {
                            Text(path).font(.footnote).foregroundStyle(.secondary)
                        }
                    }
                }
                Spacer()
                Button { model.showTextMessages(userid: user.nUserID) } label: {
                    Label("Message this user", systemImage: "message").labelStyle(.iconOnly)
                }
            }
            .buttonStyle(.borderless)
        }
        .searchable(text: $search)
        .navigationTitle("Online Users")
    }
}

// MARK: - Detail structs

struct ChannelUserDetails {
    let title: String
    let subtitle: String?
    let iconName: String
    let iconAccessibilityLabel: String
    let messageIconName: String
}

struct ChannelDisplayDetails {
    let title: String
    let subtitle: String?
    let iconName: String
    let iconAccessibilityLabel: String
    let actionTitle: String
    let propertiesActionTitle: String
    let isParent: Bool
}
