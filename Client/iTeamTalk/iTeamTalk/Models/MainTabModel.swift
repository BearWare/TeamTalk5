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

import AVFoundation
import OSLog
import SwiftUI
import TeamTalkKit
import UIKit

final class MainTabModel: ObservableObject, TeamTalkEvent {

    let channelListModel: ChannelListModel
    let channelChatModel: TextMessageModel
    let preferencesModel: PreferencesModel
    let channelFilesModel = ChannelFilesModel()
    let mediaStreamModel = MediaStreamModel()
    let interceptionModel: InterceptionModel

    let server: Server
    private var initialChannel: String
    private var loginTask: Task<Void, Never>?
    var cmdid: INT32 = 0

    @Published var alertMessage: String?
    @Published var fatalAlertMessage: String?   // dismisses the view when OK tapped
    @Published var showSaveAlert = false

    private var pendingDismiss: (() -> Void)?
    private var polltimer: Timer?
    private var reconnecttimer: Timer?
    private var soundRefresh: SoundDeviceRefresh = .idle
    private var soundRefreshTask: Task<Void, Never>?
    private var didSetup = false

    init(server: Server) {
        self.server = server
        initialChannel = server.channel
        channelListModel = ChannelListModel()
        channelChatModel = TextMessageModel(
            userid: 0,
            title: String(localized: "Messages", comment: "tab")
        )
        preferencesModel = PreferencesModel()
        interceptionModel = InterceptionModel(chat: channelChatModel)
        channelListModel.openTextMessages(channelChatModel)
    }

    func setup() {
        guard !didSetup else { return }
        didSetup = true

        addToTTMessages(self)
        addToTTMessages(channelListModel)
        addToTTMessages(channelChatModel)
        addToTTMessages(preferencesModel)
        addToTTMessages(channelFilesModel)
        addToTTMessages(mediaStreamModel)
        addToTTMessages(interceptionModel)

        if !setupSoundDevices() {
            scheduleSoundRefresh(.restart)
        }

        let defaults = UserDefaults.standard
        if defaults.object(forKey: PREF_MASTER_VOLUME) != nil {
            let vol = defaults.integer(forKey: PREF_MASTER_VOLUME)
            TeamTalkClient.shared.setSoundOutputVolume(INT32(refVolume(Double(vol))))
        }
        if defaults.object(forKey: PREF_VOICEACTIVATION) != nil {
            let voiceact = defaults.integer(forKey: PREF_VOICEACTIVATION)
            if voiceact != VOICEACT_DISABLED {
                TeamTalkClient.shared.enableVoiceActivation(true)
                TeamTalkClient.shared.setVoiceActivationLevel(INT32(voiceact))
            }
        }
        applyMicrophoneGain()

        polltimer = Timer.scheduledTimer(
            timeInterval: 0.1,
            target: self,
            selector: #selector(timerEvent),
            userInfo: nil,
            repeats: true
        )

        let center = NotificationCenter.default
        center.addObserver(
            self, selector: #selector(proximityChanged(_:)),
            name: UIDevice.proximityStateDidChangeNotification,
            object: UIDevice.current
        )
        for name in [AVAudioSession.routeChangeNotification, AVAudioSession.interruptionNotification,
                     AVAudioSession.mediaServicesWereResetNotification] {
            center.addObserver(self, selector: #selector(audioSessionChanged(_:)), name: name, object: nil)
        }

        connectToServer()
    }

    func teardown() {
        guard didSetup else { return }
        didSetup = false
        loginTask?.cancel()
        soundRefreshTask?.cancel()
        soundRefresh = .idle
        polltimer?.invalidate()
        reconnecttimer?.invalidate()
        NotificationCenter.default.removeObserver(self)
        channelFilesModel.reset()
        mediaStreamModel.stop()
        interceptionModel.reset()
        removeAllTTMessageHandlers()
        TeamTalkClient.shared.disconnect()
        closeSoundDevices()
        runTeamTalkEventHandler()
        unreadmessages.removeAll()
        UIDevice.current.isProximityMonitoringEnabled = false
        UIApplication.shared.endReceivingRemoteControlEvents()
    }

    func onVisibleAppear() {
        let defaults = UserDefaults.standard
        if defaults.object(forKey: PREF_DISPLAY_PROXIMITY) != nil &&
            defaults.bool(forKey: PREF_DISPLAY_PROXIMITY) {
            UIDevice.current.isProximityMonitoringEnabled = true
        }
        if defaults.object(forKey: PREF_HEADSET_TXTOGGLE) != nil &&
            defaults.bool(forKey: PREF_HEADSET_TXTOGGLE) {
            UIApplication.shared.beginReceivingRemoteControlEvents()
        }
    }

    func remoteControl(_ event: UIEvent?) {
        guard let rc = event?.subtype else { return }
        switch rc {
        case .remoteControlPause, .remoteControlTogglePlayPause:
            channelListModel.enableVoiceTx(false)
        case .remoteControlPreviousTrack, .remoteControlNextTrack:
            channelListModel.enableVoiceTx(true)
        default:
            break
        }
    }

    func disconnectTapped(dismiss: @escaping () -> Void) {
        if server.servertype == .LOCAL && !loadLocalServers().contains(where: server.matchesConnection) {
            pendingDismiss = { dismiss() }
            showSaveAlert = true
        } else {
            dismiss()
        }
    }

    func saveAndDisconnect(name: String) {
        var servers = loadLocalServers()
        server.name = name
        servers.append(server)
        saveLocalServers(servers)
        pendingDismiss?()
        pendingDismiss = nil
    }

    func skipSaveAndDisconnect() {
        pendingDismiss?()
        pendingDismiss = nil
    }

    func startReconnectTimer() {
        loginTask?.cancel()
        reconnecttimer?.invalidate()
        guard didSetup, fatalAlertMessage == nil else { return }
        reconnecttimer = Timer.scheduledTimer(
            timeInterval: 5.0,
            target: self,
            selector: #selector(connectToServer),
            userInfo: nil,
            repeats: false
        )
    }

    @objc func connectToServer() {
        guard didSetup, server.hasValidAddress else {
            fatalAlertMessage = String(localized: "Invalid server address or port.")
            return
        }
        if !setupEncryption(server: server) {
            fatalAlertMessage = String(localized: "Failed to setup encryption", comment: "connect to a server")
        } else if !TeamTalkClient.shared.connect(
            toHost: server.ipaddr,
            tcpPort: INT32(server.tcpport),
            udpPort: INT32(server.udpport),
            encrypted: server.encrypted
        ) {
            TeamTalkClient.shared.disconnect()
            startReconnectTimer()
        }
    }

    @objc private func timerEvent() {
        runTeamTalkEventHandler()
    }

    @objc private func proximityChanged(_ notification: Notification) {}

    @objc private func audioSessionChanged(_ notification: Notification) {
        DispatchQueue.main.async { [weak self] in
            guard let self, self.didSetup else { return }
            self.scheduleSoundRefresh(self.soundRefresh.updating(with: notification))
        }
    }

    private func scheduleSoundRefresh(_ refresh: SoundDeviceRefresh) {
        guard refresh != soundRefresh else { return }
        soundRefresh = refresh
        soundRefreshTask?.cancel()
        guard refresh == .activate || refresh == .restart else { return }
        soundRefreshTask = Task { @MainActor [weak self] in
            for delay in [200, 500, 1000] {
                do {
                    try await Task.sleep(nanoseconds: UInt64(delay) * 1_000_000)
                } catch {
                    return
                }
                guard let self, self.didSetup, !Task.isCancelled else { return }
                if setupSoundDevices(restart: refresh == .restart) {
                    break
                }
            }
            self?.soundRefresh = .idle
        }
    }

    func handleTTMessage(_ m: TTMessage) {
        switch m.nClientEvent {

        case CLIENTEVENT_CON_SUCCESS:
            os_log("Connected to \(self.server.ipaddr)")

            if AppInfo.isBearWareWebLogin(server.username) {
                loginWithBearWare()
            } else {
                login(username: server.username, password: server.password)
            }

        case CLIENTEVENT_CON_FAILED:
            TeamTalkClient.shared.disconnect()
            startReconnectTimer()
            os_log("Connect to \(self.server.ipaddr) failed")

        case CLIENTEVENT_CON_LOST:
            os_log("Connection to \(self.server.ipaddr) lost")
            TeamTalkClient.shared.disconnect()
            guard fatalAlertMessage == nil else { return }
            playSound(.srv_LOST)
            if UserDefaults.standard.object(forKey: PREF_TTSEVENT_CONLOST) == nil ||
                UserDefaults.standard.bool(forKey: PREF_TTSEVENT_CONLOST) {
                newUtterance(String(localized: "Connection lost", comment: "tts event"))
            }
            startReconnectTimer()

        case CLIENTEVENT_VOICE_ACTIVATION:
            playSound(TeamTalkMessagePayload.isActive(m) ? .voxtriggered_ON : .voxtriggered_OFF)

        case CLIENTEVENT_CMD_PROCESSING:
            if !TeamTalkMessagePayload.isActive(m) {
                commandComplete(m.nSource)
            }

        case CLIENTEVENT_CMD_MYSELF_LOGGEDIN:
            let account = TeamTalkMessagePayload.userAccount(from: m)
            let initchan = TeamTalkString.userAccount(.initialChannel, from: account)
            if !initchan.isEmpty {
                initialChannel = initchan
            }

        case CLIENTEVENT_CMD_MYSELF_KICKED:
            let msg: String
            if TeamTalkMessagePayload.hasUserPayload(m) {
                let kicker = getDisplayName(TeamTalkMessagePayload.user(from: m))
                msg = m.nSource == 0
                    ? String(format: String(localized: "You have been kicked from server by %@", comment: "Dialog"), kicker)
                    : String(format: String(localized: "You have been kicked from channel by %@", comment: "Dialog"), kicker)
            } else {
                msg = m.nSource == 0
                    ? String(localized: "You have been kicked from server", comment: "Dialog")
                    : String(localized: "You have been kicked from channel", comment: "Dialog")
            }
            if m.nSource == 0 {
                playSound(.srv_LOST)
                fatalAlertMessage = msg
            } else {
                alertMessage = msg
            }

        case CLIENTEVENT_CMD_ERROR:
            if cmdid > 0 && m.nSource == cmdid {
                fatalAlertMessage = localizedClientError(m)
                reconnecttimer?.invalidate()
                TeamTalkClient.shared.disconnect()
            }

        case CLIENTEVENT_CMD_USER_LOGGEDIN:
            let subs = getDefaultSubscriptions()
            let user = TeamTalkMessagePayload.user(from: m)
            if TeamTalkClient.shared.myUserID != user.nUserID, userCache[userCacheID(user: user)] == nil {
                updateSubscriptions(user: user, subscriptions: subs)
            }
            syncFromUserCache(user: user)

        case CLIENTEVENT_CMD_USER_LOGGEDOUT:
            syncToUserCache(user: TeamTalkMessagePayload.user(from: m))

        case CLIENTEVENT_CMD_USER_JOINED:
            let user = TeamTalkMessagePayload.user(from: m)
            let defaults = UserDefaults.standard
            if let mfvol = defaults.object(forKey: PREF_MEDIAFILE_VOLUME) as? Double {
                let vol = refVolume(100.0 * mfvol)
                TeamTalkClient.shared.setUserVolume(
                    userID: user.nUserID, stream: STREAMTYPE_MEDIAFILE_AUDIO, volume: INT32(vol)
                )
                TeamTalkClient.shared.pump(CLIENTEVENT_USER_STATECHANGE, source: user.nUserID)
            }
            if (TeamTalkClient.shared.myUserRights & USERRIGHT_VIEW_ALL_USERS.rawValue) != USERRIGHT_VIEW_ALL_USERS.rawValue {
                syncFromUserCache(user: user)
            }

        case CLIENTEVENT_CMD_USER_LEFT:
            if (TeamTalkClient.shared.myUserRights & USERRIGHT_VIEW_ALL_USERS.rawValue) != USERRIGHT_VIEW_ALL_USERS.rawValue {
                syncToUserCache(user: TeamTalkMessagePayload.user(from: m))
            }

        case CLIENTEVENT_CMD_USER_TEXTMSG:
            let message = TeamTalkMessagePayload.textMessage(from: m)
            guard message.bMore == FALSE else { return }
            switch message.nMsgType {
            case MSGTYPE_CHANNEL:   playSound(.chan_MSG)
            case MSGTYPE_USER:      playSound(.user_MSG)
            case MSGTYPE_BROADCAST: playSound(.broadcast_MSG)
            default: break
            }

        default:
            break
        }
    }

    private func commandComplete(_ active_cmdid: INT32) {
        let cmd = channelListModel.activeCommands[active_cmdid]
        guard let cmd else { return }

        switch cmd {
        case .loginCmd:
            if !initialChannel.isEmpty {
                var tokens = initialChannel.components(separatedBy: "/").filter { !$0.isEmpty }
                let chanid = TeamTalkClient.shared.channelID(fromPath: initialChannel)
                if chanid > 0 {
                    channelListModel.rejoinchannel.nChannelID = chanid
                    TeamTalkString.setChannel(.password, on: &channelListModel.rejoinchannel, to: server.chanpasswd)
                } else if tokens.count > 0 {
                    let channame = tokens.removeLast()
                    let chanpath = "/" + tokens.joined(separator: "/")
                    let parentid = TeamTalkClient.shared.channelID(fromPath: chanpath)
                    if parentid > 0 {
                        channelListModel.rejoinchannel.nParentID = parentid
                        TeamTalkString.setChannel(.name, on: &channelListModel.rejoinchannel, to: channame)
                        TeamTalkString.setChannel(.password, on: &channelListModel.rejoinchannel, to: server.chanpasswd)
                        channelListModel.rejoinchannel.audiocodec = newAudioCodec(DEFAULT_AUDIOCODEC)
                    }
                }
                initialChannel.removeAll()
            }
            let settings = UserDefaults.standard
            let gender = genderStatusMode(settings.integer(forKey: PREF_GENERAL_GENDER))
            if gender != .STATUSMODE_AVAILABLE {
                TeamTalkClient.shared.changeStatus(mode: INT32(gender.rawValue))
            }
        default:
            break
        }
    }

    private func loginWithBearWare() {
        guard let username = UserDefaults.standard.string(forKey: PREF_GENERAL_BEARWARE_ID),
              !username.isEmpty, let token = WebLogin.token(), !token.isEmpty else {
            webLoginFailed()
            return
        }
        let accessToken = TeamTalkClient.shared.withServerProperties {
            TeamTalkString.serverProperties(.accessToken, from: $0)
        }
        let url = AppInfo.getBearWareServerTokenURL(username: username, token: token, accesstoken: accessToken)
        loginTask?.cancel()
        loginTask = Task { @MainActor [weak self] in
            let result = await WebLogin.authenticate(url)
            guard let self, !Task.isCancelled, self.didSetup, TeamTalkClient.shared.isConnected else { return }
            guard let result else {
                self.webLoginFailed()
                return
            }
            self.login(username: result.username, password: AppInfo.WEBLOGIN_BEARWARE_PASSWDPREFIX + result.token)
        }
    }

    private func webLoginFailed() {
        TeamTalkClient.shared.disconnect()
        fatalAlertMessage = String(localized: "BearWare.dk Web Login failed to authenticate. Check BearWare.dk Web Login in Preferences", comment: "weblogin event")
    }

    private func login(username: String, password: String) {
        let nickname = server.nickname.isEmpty
            ? (UserDefaults.standard.string(forKey: PREF_GENERAL_NICKNAME) ?? "")
            : server.nickname
        cmdid = TeamTalkClient.shared.login(
            nickname: nickname,
            username: username,
            password: password,
            clientName: AppInfo.getAppName()
        )
        guard cmdid > 0 else {
            fatalAlertMessage = String(localized: "Unable to log in.")
            return
        }
        channelListModel.activeCommands[cmdid] = .loginCmd
        reconnecttimer?.invalidate()
    }
}
