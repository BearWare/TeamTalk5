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
import UIKit

struct MainTabView: View {
    @ObservedObject var model: MainTabModel
    let close: () -> Void
    @State private var saveAlertName = String(localized: "New Server", comment: "Dialog message")

    var body: some View {
        TabView {
            ChannelsTabView(mainModel: model, model: model.channelListModel, close: close)
                .tabItem {
                    Label("Channels", image: "channels")
                }
                .tag(0)

            NavigationStack {
                TextMessageView(model: model.channelChatModel)
            }
            .tabItem {
                Label("Messages", image: "messages")
            }
            .tag(1)

            NavigationStack {
                ChannelFilesView(model: model.channelFilesModel)
            }
            .tabItem {
                Label("Files", systemImage: "folder")
            }
            .tag(2)

            NavigationStack {
                MediaStreamView(model: model.mediaStreamModel)
            }
            .tabItem {
                Label("Media", systemImage: "play.circle")
            }
            .tag(3)

            NavigationStack {
                PreferencesView(model: model.preferencesModel)
            }
            .tabItem {
                Label("Preferences", image: "setup")
            }
            .tag(4)
        }
        .environmentObject(model.interceptionModel)
        .safeAreaInset(edge: .top, spacing: 0) {
            InterceptionBanner(model: model.interceptionModel)
        }
        .accessibilityAction(.magicTap) {
            model.channelListModel.txBtnAccessibilityAction()
        }
        .onAppear {
            model.setup()
            model.onVisibleAppear()
        }
        .onReceive(NotificationCenter.default.publisher(for: .iTeamTalkRemoteControl)) { notification in
            model.remoteControl(notification.object as? UIEvent)
        }
        .alert("Error",
               isPresented: Binding(
                get: { model.alertMessage != nil },
                set: { if !$0 { model.alertMessage = nil } }
               )) {
            Button("OK", role: .cancel) {}
        } message: {
            Text(model.alertMessage ?? "")
        }
        .alert("Connect to Server",
            isPresented: Binding(
                get: { model.fatalAlertMessage != nil },
                set: { if !$0 { model.fatalAlertMessage = nil } }
            )
        ) {
            Button("OK", role: .cancel) {
                close()
            }
        } message: {
            Text(model.fatalAlertMessage ?? "")
        }
        .alert("Save Server",
            isPresented: $model.showSaveAlert
        ) {
            TextField("New Server",
                text: $saveAlertName
            )
            Button("No", role: .cancel) {
                model.skipSaveAndDisconnect()
            }
            Button("Yes") {
                model.saveAndDisconnect(name: saveAlertName)
            }
            .disabled(saveAlertName.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
        } message: {
            Text("Save server to server list?")
        }
    }
}

// MARK: - Channels tab

private struct ChannelsTabView: View {
    @ObservedObject var mainModel: MainTabModel
    @ObservedObject var model: ChannelListModel
    let close: () -> Void
    @State private var action: ServerAction?
    @State private var banChannelID: Int32 = 0

    private enum ServerAction: String, Identifiable {
        case accounts, broadcast, status, server, serverBans, channelBans

        var id: String { rawValue }
    }

    var body: some View {
        NavigationStack(path: $model.navigationPath) {
            ChannelListContainerView(model: model)
                .navigationDestination(for: ChannelListDestination.self) { destination in
                    channelDestinationView(destination)
                }
                .toolbar {
                    ToolbarItem(placement: .navigationBarLeading) {
                        Button("Disconnect") {
                            mainModel.disconnectTapped(dismiss: close)
                        }
                    }
                    ToolbarItem(placement: .navigationBarTrailing) {
                        actions
                    }
                    ToolbarItem(placement: .navigationBarTrailing) {
                        Button {
                            model.showNewChannel()
                        } label: {
                            Image(systemName: "plus")
                                .accessibilityLabel("Create new channel")
                        }
                        .disabled(!model.authorized || !TeamTalkClient.shared.canCreateChannel(parentID: model.curchannel.nChannelID))
                    }
                }
                .sheet(item: $model.channelDetailModel) { detailModel in
                    ChannelDetailSheetView(model: detailModel)
                        .presentationDragIndicator(.visible)
                }
                .sheet(item: $action) { item in
                    actionView(item)
                }
                .onChange(of: model.authorized) { authorized in
                    if !authorized { action = nil }
                }
        }
        .modifier(UserCommandAlerts(model: model))
    }

    private var actions: some View {
        Menu {
            Button { action = .status } label: {
                Label("Nickname and Status", systemImage: "person.crop.circle")
            }
            Button { model.navigationPath.append(.onlineUsers) } label: {
                Label("Online Users", systemImage: "person.2")
            }
            if model.hasRight(USERRIGHT_TEXTMESSAGE_BROADCAST) {
                Button { action = .broadcast } label: {
                    Label("Broadcast message", systemImage: "megaphone")
                }
            }
            if model.mychannel.nChannelID > 0 {
                Button { model.leaveChannel() } label: {
                    Label("Leave Channel", systemImage: "rectangle.portrait.and.arrow.right")
                }
            }
            Section {
                Button { action = .server } label: {
                    Label("Server Properties", systemImage: "server.rack")
                }
                if TeamTalkClient.shared.isAdministrator {
                    Button { action = .accounts } label: {
                        Label("User Accounts", systemImage: "person.text.rectangle")
                    }
                }
                if model.hasRight(USERRIGHT_BAN_USERS) {
                    Button { action = .serverBans } label: {
                        Label("Server Bans", systemImage: "person.crop.circle.badge.xmark")
                    }
                }
                if model.curchannel.nChannelID > 0 &&
                    (model.hasRight(USERRIGHT_BAN_USERS) || TeamTalkClient.shared.isChannelOperator(channelID: model.curchannel.nChannelID)) {
                    Button {
                        banChannelID = model.curchannel.nChannelID
                        action = .channelBans
                    } label: {
                        Label("Channel Bans", systemImage: "person.crop.circle.badge.minus")
                    }
                }
            }
        } label: {
            Label("Actions", systemImage: "ellipsis.circle")
        }
        .disabled(!model.authorized)
    }

    @ViewBuilder
    private func actionView(_ item: ServerAction) -> some View {
        switch item {
        case .accounts:
            UserAccountsView(channels: model.channels, encrypted: mainModel.server.encrypted)
        case .server:
            ServerPropertiesView()
        case .broadcast:
            BroadcastMessageView()
        case .status:
            UserStatusView(model: model)
        case .serverBans:
            BannedUsersView(channelID: 0)
        case .channelBans:
            BannedUsersView(channelID: banChannelID)
        }
    }

    @ViewBuilder
    private func channelDestinationView(_ destination: ChannelListDestination) -> some View {
        switch destination {
        case .onlineUsers:
            OnlineUsersView(model: model)

        case .userDetail(let m):
            UserDetailView(model: m, channels: model)

        case .textMessage(let m):
            TextMessageView(model: m)
        }
    }
}

// MARK: - Channel detail sheet

private struct ChannelDetailSheetView: View {
    @ObservedObject var model: ChannelDetailModel

    var body: some View {
        NavigationStack {
            ChannelDetailView(model: model, setupCodec: {
                model.audioCodecModel = model.makeAudioCodecModel()
            })
            .navigationDestination(isPresented: Binding(
                get: { model.audioCodecModel != nil },
                set: { if !$0 { model.audioCodecModel = nil } }
            )) {
                if let codecModel = model.audioCodecModel {
                    AudioCodecView(model: codecModel, performAction: { action in
                        model.applyCodecAction(action, codecModel: codecModel)
                    })
                }
            }
        }
    }
}
