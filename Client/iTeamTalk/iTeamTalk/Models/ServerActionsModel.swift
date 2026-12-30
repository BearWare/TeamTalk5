import SwiftUI
import TeamTalkKit

final class BroadcastMessageModel: ObservableObject, TeamTalkMessageObserver {
    @Published var text = ""
    @Published private(set) var pending = Set<Int32>()
    @Published private(set) var sent = false
    @Published var errorMessage: String?

    var canSend: Bool {
        pending.isEmpty && !text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty &&
            !text.utf8.contains(0)
    }

    func send() {
        let client = TeamTalkClient.shared
        guard canSend, client.isAuthorized,
              client.isAdministrator || client.myUserRights & USERRIGHT_TEXTMESSAGE_BROADCAST.rawValue != 0 else {
            errorMessage = String(localized: "Could not send message.")
            return
        }

        var message = TextMessage()
        message.nMsgType = MSGTYPE_BROADCAST
        message.nFromUserID = client.myUserID
        for var part in TeamTalkTextMessageFactory.messages(from: message, content: text) {
            let id = client.sendTextMessage(&part)
            guard id > 0 else {
                pending.removeAll()
                errorMessage = String(localized: "Could not send message.")
                return
            }
            pending.insert(id)
        }
    }

    func handleTeamTalkMessage(_ message: TTMessage) {
        guard pending.contains(message.nSource) else { return }
        switch message.nClientEvent {
        case CLIENTEVENT_CMD_SUCCESS:
            pending.remove(message.nSource)
            sent = pending.isEmpty
        case CLIENTEVENT_CMD_ERROR:
            pending.removeAll()
            errorMessage = TeamTalkString.clientError(TeamTalkMessagePayload.clientError(from: message))
        default:
            break
        }
    }
}

final class BannedUsersModel: ObservableObject, TeamTalkMessageObserver {
    @Published private(set) var bans = [TeamTalkBan]()
    @Published private var commandID: Int32 = 0
    @Published var errorMessage: String?

    private var channelID: Int32 = 0
    private var collecting = false
    private var removing = false
    private let pageSize: Int32 = 256
    private var page = [TeamTalkBan]()

    var busy: Bool { commandID > 0 }

    func refresh(channelID: Int32) {
        guard !busy else { return }
        self.channelID = channelID
        bans.removeAll()
        loadPage()
    }

    private func loadPage() {
        page.removeAll()
        removing = false
        begin(TeamTalkClient.shared.listBans(channelID: channelID, index: Int32(bans.count), count: pageSize))
    }

    func remove(_ ban: TeamTalkBan) {
        guard !busy, bans.contains(where: { $0.id == ban.id }) else { return }
        removing = true
        var entry = ban.entry
        begin(TeamTalkClient.shared.removeBan(&entry))
    }

    private func begin(_ id: Int32) {
        collecting = false
        commandID = id
        if id <= 0 {
            errorMessage = String(localized: "Could not send command.")
        }
    }

    func handleTeamTalkMessage(_ message: TTMessage) {
        guard busy else { return }
        if message.nClientEvent == CLIENTEVENT_CMD_BANNEDUSER && collecting {
            page.append(TeamTalkBan(message.banneduser))
            return
        }
        guard message.nSource == commandID else { return }
        switch message.nClientEvent {
        case CLIENTEVENT_CMD_PROCESSING:
            collecting = !removing && TeamTalkMessagePayload.isActive(message)
        case CLIENTEVENT_CMD_SUCCESS:
            commandID = 0
            if removing {
                refresh(channelID: channelID)
            } else {
                bans.append(contentsOf: page)
                if page.count == pageSize { loadPage() }
            }
        case CLIENTEVENT_CMD_ERROR:
            commandID = 0
            errorMessage = TeamTalkString.clientError(TeamTalkMessagePayload.clientError(from: message))
        default:
            break
        }
    }
}
