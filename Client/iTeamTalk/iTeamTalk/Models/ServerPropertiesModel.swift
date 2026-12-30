import SwiftUI
import TeamTalkKit

struct ServerPropertiesDraft: Equatable {
    var name: String
    var messageOfTheDay: String
    var autoSave: Bool
    var maxUsers: String
    var timeout: String
    var loginAttempts: String
    var loginsPerIP: String
    var loginDelay: String
    var voiceLimit: String
    var videoLimit: String
    var mediaLimit: String
    var desktopLimit: String
    var totalLimit: String

    init(_ properties: ServerProperties) {
        name = TeamTalkString.serverProperties(.name, from: properties)
        messageOfTheDay = TeamTalkString.messageOfTheDay(from: properties, raw: true)
        autoSave = properties.bAutoSave != 0
        maxUsers = String(properties.nMaxUsers)
        timeout = String(properties.nUserTimeout)
        loginAttempts = String(properties.nMaxLoginAttempts)
        loginsPerIP = String(properties.nMaxLoginsPerIPAddress)
        loginDelay = String(properties.nLoginDelayMSec)
        voiceLimit = String(properties.nMaxVoiceTxPerSecond)
        videoLimit = String(properties.nMaxVideoCaptureTxPerSecond)
        mediaLimit = String(properties.nMaxMediaFileTxPerSecond)
        desktopLimit = String(properties.nMaxDesktopTxPerSecond)
        totalLimit = String(properties.nMaxTotalTxPerSecond)
    }

    func applyLimits(to properties: inout ServerProperties) -> Bool {
        guard let users = Int32(maxUsers), users >= 0,
              let timeout = Int32(timeout), timeout > 0,
              let attempts = Int32(loginAttempts), attempts >= 0,
              let logins = Int32(loginsPerIP), logins >= 0,
              let delay = Int32(loginDelay), delay >= 0,
              let voice = Int32(voiceLimit), voice >= 0,
              let video = Int32(videoLimit), video >= 0,
              let media = Int32(mediaLimit), media >= 0,
              let desktop = Int32(desktopLimit), desktop >= 0,
              let total = Int32(totalLimit), total >= 0 else { return false }
        properties.nMaxUsers = users
        properties.nUserTimeout = timeout
        properties.nMaxLoginAttempts = attempts
        properties.nMaxLoginsPerIPAddress = logins
        properties.nLoginDelayMSec = delay
        properties.nMaxVoiceTxPerSecond = voice
        properties.nMaxVideoCaptureTxPerSecond = video
        properties.nMaxMediaFileTxPerSecond = media
        properties.nMaxDesktopTxPerSecond = desktop
        properties.nMaxTotalTxPerSecond = total
        return true
    }
}

final class ServerPropertiesModel: ObservableObject, TeamTalkMessageObserver {
    private enum Command {
        case statistics, update, save
    }

    private let client = TeamTalkClient.shared
    private var commandID: Int32 = 0
    private var original = ServerPropertiesDraft(ServerProperties())
    @Published private var pending: Command?
    @Published private(set) var version = ""
    @Published private(set) var protocolVersion = ""
    @Published private(set) var messageOfTheDay = ""
    @Published private(set) var statistics: ServerStatistics?
    @Published private(set) var conflict = false
    @Published private(set) var shouldDismiss = false
    @Published var draft = ServerPropertiesDraft(ServerProperties())
    @Published var errorMessage: String?
    @Published var configurationSaved = false

    var isAdministrator: Bool { client.isAdministrator }
    var canUpdate: Bool { client.canUpdateServer && !version.isEmpty }
    var changed: Bool { original != draft }
    var busy: Bool { pending != nil }
    var submitting: Bool { pending == .save || pending == .update }

    func start() {
        client.addObserver(self)
        reload()
        if isAdministrator { refreshStatistics() }
    }

    func stop() {
        client.removeObserver(self)
    }

    func reload() {
        guard client.isAuthorized, let properties = client.serverProperties() else {
            shouldDismiss = true
            return
        }
        original = ServerPropertiesDraft(properties)
        draft = original
        conflict = false
        version = TeamTalkString.serverVersion(from: properties)
        protocolVersion = TeamTalkString.serverProtocolVersion(from: properties)
        messageOfTheDay = TeamTalkString.messageOfTheDay(from: properties, raw: false)
    }

    func refreshStatistics() {
        guard !busy, isAdministrator else { return }
        begin(.statistics, client.queryServerStatistics())
    }

    func saveConfiguration() {
        guard !busy, isAdministrator, !changed, !conflict else { return }
        begin(.save, client.saveServerConfiguration())
    }

    func update() {
        guard !busy, canUpdate, changed, !conflict else { return }
        guard var properties = client.serverProperties(), ServerPropertiesDraft(properties) == original else {
            conflict = true
            return
        }
        guard draft.applyLimits(to: &properties) else {
            errorMessage = String(localized: "Limits must be nonnegative integers. The user timeout must be at least one second.")
            return
        }
        guard TeamTalkString.setServerText(name: draft.name, messageOfTheDay: draft.messageOfTheDay,
                                          on: &properties) else {
            errorMessage = String(localized: "Server text fields must be shorter than 512 UTF-8 bytes and contain no null characters.")
            return
        }
        properties.bAutoSave = draft.autoSave ? 1 : 0
        begin(.update, client.updateServer(&properties))
    }

    private func begin(_ command: Command, _ id: Int32) {
        guard id > 0 else {
            errorMessage = String(localized: "Could not send the server command.")
            return
        }
        commandID = id
        pending = command
    }

    func handleTeamTalkMessage(_ message: TTMessage) {
        switch message.nClientEvent {
        case CLIENTEVENT_CMD_SERVERSTATISTICS where pending == .statistics:
            statistics = TeamTalkMessagePayload.serverStatistics(from: message)
        case CLIENTEVENT_CMD_SERVER_UPDATE where pending != .update:
            if changed {
                let properties = TeamTalkMessagePayload.serverProperties(from: message)
                conflict = ServerPropertiesDraft(properties) != original
            } else {
                reload()
            }
        case CLIENTEVENT_CMD_SUCCESS where busy && commandID == message.nSource:
            if pending == .save { configurationSaved = true }
            if pending == .update { reload() }
            pending = nil
        case CLIENTEVENT_CMD_ERROR where busy && commandID == message.nSource:
            if pending == .update, let properties = client.serverProperties() {
                conflict = ServerPropertiesDraft(properties) != original
            }
            pending = nil
            errorMessage = TeamTalkString.clientError(TeamTalkMessagePayload.clientError(from: message))
        case CLIENTEVENT_CON_LOST, CLIENTEVENT_CMD_MYSELF_LOGGEDOUT, CLIENTEVENT_CMD_MYSELF_KICKED:
            if message.nClientEvent == CLIENTEVENT_CMD_MYSELF_KICKED && message.nSource != 0 { return }
            shouldDismiss = true
        default:
            break
        }
    }
}
