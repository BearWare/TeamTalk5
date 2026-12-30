import SwiftUI
import TeamTalkKit

final class InterceptionModel: ObservableObject, TeamTalkEvent {
    struct Stream: Identifiable {
        let id: UInt32
        let title: String
    }

    private static let streams = [
        Stream(id: SUBSCRIBE_INTERCEPT_USER_MSG.rawValue, title: String(localized: "Private messages")),
        Stream(id: SUBSCRIBE_INTERCEPT_CHANNEL_MSG.rawValue, title: String(localized: "Channel Messages")),
        Stream(id: SUBSCRIBE_INTERCEPT_CUSTOM_MSG.rawValue, title: String(localized: "Custom messages")),
        Stream(id: SUBSCRIBE_INTERCEPT_VOICE.rawValue, title: String(localized: "Voice")),
        Stream(id: SUBSCRIBE_INTERCEPT_VIDEOCAPTURE.rawValue, title: String(localized: "WebCam")),
        Stream(id: SUBSCRIBE_INTERCEPT_DESKTOP.rawValue, title: String(localized: "Desktop")),
        Stream(id: SUBSCRIBE_INTERCEPT_MEDIAFILE.rawValue, title: String(localized: "Media streams"))
    ]
    private static let mask = streams.reduce(UInt32(0)) { $0 | $1.id }

    @Published var notice: String?
    @Published private var subscriptions = [Int32: UInt32]()
    private let chat: TextMessageModel
    private let announce: (String) -> Void
    private var myUserID: Int32 = 0
    private var viewAllUsers = false

    init(chat: TextMessageModel, announce: @escaping (String) -> Void = announceForAccessibility) {
        self.chat = chat
        self.announce = announce
    }

    func activeStreams(for userID: Int32) -> [Stream]? {
        guard let active = subscriptions[userID] else { return nil }
        return Self.streams.filter { active & $0.id != 0 }
    }

    private func reportChanges(_ user: User, previous: UInt32, current: UInt32) {
        let displayName = getDisplayName(user)
        let name = displayName.isEmpty ? "#\(user.nUserID)" : displayName
        var changes = [String]()
        for enabled in [true, false] {
            let changed = enabled ? current & ~previous : previous & ~current
            guard changed != 0 else { continue }
            let streams = Self.streams.filter { changed & $0.id != 0 }.map(\.title)
            let format = enabled
                ? String(localized: "%@ enabled interception (%@).")
                : String(localized: "%@ disabled interception (%@).")
            changes.append(String(format: format, name, ListFormatter.localizedString(byJoining: streams)))
        }
        let message = changes.joined(separator: " ")
        chat.appendEventMessage(MyTextMessage(logmsg: message))
        notice = message
        announce(message)
    }

    func reset() {
        notice = nil
        subscriptions.removeAll()
        myUserID = 0
        viewAllUsers = false
    }

    func handleTTMessage(_ m: TTMessage) {
        switch m.nClientEvent {
        case CLIENTEVENT_CMD_MYSELF_LOGGEDIN:
            reset()
            myUserID = m.nSource
            let account = TeamTalkMessagePayload.userAccount(from: m)
            viewAllUsers = account.uUserRights & USERRIGHT_VIEW_ALL_USERS.rawValue != 0 ||
                account.uUserType & USERTYPE_ADMIN.rawValue != 0

        case CLIENTEVENT_CMD_USER_LOGGEDIN, CLIENTEVENT_CMD_USER_JOINED, CLIENTEVENT_CMD_USER_UPDATE:
            guard myUserID > 0, TeamTalkMessagePayload.hasUserPayload(m) else { return }
            let user = TeamTalkMessagePayload.user(from: m)
            guard user.nUserID > 0, user.nUserID != myUserID else { return }
            let current = user.uPeerSubscriptions & Self.mask
            let previous = subscriptions[user.nUserID]
            guard current != previous else { return }
            subscriptions[user.nUserID] = current
            if m.nClientEvent == CLIENTEVENT_CMD_USER_UPDATE, let previous {
                reportChanges(user, previous: previous, current: current)
            }

        case CLIENTEVENT_CMD_USER_LOGGEDOUT, CLIENTEVENT_CMD_USER_LEFT:
            if m.nClientEvent == CLIENTEVENT_CMD_USER_LEFT && viewAllUsers { return }
            let id = TeamTalkMessagePayload.user(from: m).nUserID
            if id == myUserID {
                subscriptions.removeAll()
            } else {
                subscriptions.removeValue(forKey: id)
            }

        case CLIENTEVENT_CMD_MYSELF_KICKED:
            if m.nSource == 0 { reset() }
        case CLIENTEVENT_CON_LOST, CLIENTEVENT_CMD_MYSELF_LOGGEDOUT:
            reset()
        default:
            break
        }
    }
}
