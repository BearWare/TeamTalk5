import SwiftUI
import TeamTalkKit

struct UserAccountDraft {
    let original: TeamTalkUserAccount?
    var account: TeamTalkUserAccount
    var changePassword = false
    var password = ""
    var userData: String
    var audioLimit: String
    var commandLimit: String
    var commandInterval: String

    init(_ original: TeamTalkUserAccount? = nil) {
        self.original = original
        var account = original ?? TeamTalkUserAccount(from: UserAccount())
        if original == nil {
            account.userType = USERTYPE_DEFAULT.rawValue
            account.rights = [
                USERRIGHT_MULTI_LOGIN, USERRIGHT_VIEW_ALL_USERS, USERRIGHT_CREATE_TEMPORARY_CHANNEL,
                USERRIGHT_UPLOAD_FILES, USERRIGHT_DOWNLOAD_FILES, USERRIGHT_TRANSMIT_VOICE,
                USERRIGHT_TRANSMIT_VIDEOCAPTURE, USERRIGHT_TRANSMIT_DESKTOP,
                USERRIGHT_TRANSMIT_DESKTOPINPUT, USERRIGHT_TRANSMIT_MEDIAFILE,
                USERRIGHT_TEXTMESSAGE_USER, USERRIGHT_TEXTMESSAGE_CHANNEL
            ].reduce(UInt32(0)) { $0 | $1.rawValue }
        }
        self.account = account
        userData = String(account.userData)
        audioLimit = String(account.audioCodecBpsLimit)
        commandLimit = String(account.commandLimit)
        commandInterval = String(account.commandIntervalMSec)
    }

    var username: String {
        original?.username ?? account.username.trimmingCharacters(in: .whitespacesAndNewlines)
    }

    var isWebLogin: Bool { AppInfo.isBearWareWebLogin(username) }

    var updatesPassword: Bool {
        !isWebLogin && (original == nil || changePassword)
    }

    var needsConfirmation: Bool {
        (original == nil && username.isEmpty) || (updatesPassword && password.isEmpty) ||
            (original?.userType != account.userType &&
             (account.userType == USERTYPE_ADMIN.rawValue || original?.userType == USERTYPE_ADMIN.rawValue))
    }

    func validatedAccount() -> TeamTalkUserAccount? {
        guard let data = Int32(userData), let audio = Int32(audioLimit), audio >= 0,
              let limit = Int32(commandLimit), let interval = Int32(commandInterval),
              (limit == 0 && interval == 0) || (limit > 0 && interval > 0) else { return nil }
        var result = account
        result.username = username
        if updatesPassword { result.password = password }
        result.userData = data
        result.audioCodecBpsLimit = audio
        result.commandLimit = limit
        result.commandIntervalMSec = interval
        return result
    }
}

final class UserAccountsModel: ObservableObject, TeamTalkMessageObserver {
    private enum Command {
        case list, update
    }

    @Published private(set) var accounts = [TeamTalkUserAccount]()
    @Published private(set) var ready = false
    @Published private(set) var shouldDismiss = false
    @Published private var pending: Command?
    @Published var errorMessage: String?
    @Published var editing = false
    @Published var draft = UserAccountDraft()
    var busy: Bool { pending != nil }

    private let client = TeamTalkClient.shared
    private let pageSize: Int32 = 256
    private var received = [String: TeamTalkUserAccount]()
    private var pageCount: Int32 = 0
    private var commandID: Int32 = 0
    private var collecting = false
    private var listChanged = false

    func start() {
        client.addObserver(self)
    }

    func stop() {
        client.removeObserver(self)
        accounts.removeAll()
        received.removeAll()
        draft = UserAccountDraft()
        ready = false
        pending = nil
        collecting = false
        commandID = 0
    }

    func refresh() {
        guard !busy else { return }
        ready = false
        accounts.removeAll()
        received.removeAll()
        listChanged = false
        loadPage()
    }

    private func loadPage() {
        collecting = false
        pageCount = 0
        begin(.list, client.listUserAccounts(index: Int32(received.count), count: pageSize))
    }

    func edit(_ account: TeamTalkUserAccount? = nil) {
        guard ready, !busy else { return }
        draft = UserAccountDraft(account)
        editing = true
    }

    func save() {
        guard canSubmit() else { return }
        guard let account = draft.validatedAccount() else {
            errorMessage = String(localized: "Check the numeric fields. Set both command limits to zero to disable them.")
            return
        }
        guard var sdkAccount = account.sdkAccount else {
            errorMessage = String(localized: "Account text fields must be shorter than 512 UTF-8 bytes and contain no null characters.")
            return
        }
        begin(.update, client.saveUserAccount(&sdkAccount))
    }

    func delete() {
        guard let account = draft.original, canSubmit() else { return }
        begin(.update, client.deleteUserAccount(username: account.username))
    }

    private func canSubmit() -> Bool {
        guard editing, ready, !busy else { return false }
        guard accounts.first(where: { $0.username == draft.username }) == draft.original else {
            errorMessage = draft.original == nil
                ? String(localized: "This username already exists.")
                : String(localized: "This account has changed. Reopen it before making changes.")
            return false
        }
        return true
    }

    private func begin(_ command: Command, _ id: Int32) {
        guard id > 0 else {
            fail(String(localized: "Could not send the account command."))
            return
        }
        commandID = id
        pending = command
    }

    private func fail(_ message: String) {
        commandID = 0
        pending = nil
        collecting = false
        received.removeAll()
        errorMessage = message
    }

    private func commandSucceeded() {
        commandID = 0
        let command = pending
        pending = nil
        if command == .list {
            collecting = false
            if listChanged {
                fail(String(localized: "The account list changed while loading. Refresh and try again."))
                return
            }
            if pageCount == pageSize {
                loadPage()
                return
            }
            accounts = Array(received.values)
            sortAccounts()
            received.removeAll()
            ready = true
        } else {
            editing = false
            refresh()
        }
    }

    private func sortAccounts() {
        accounts.sort { $0.username.localizedStandardCompare($1.username) == .orderedAscending }
    }

    func handleTeamTalkMessage(_ message: TTMessage) {
        switch message.nClientEvent {
        case CLIENTEVENT_CMD_PROCESSING where commandID == message.nSource:
            collecting = pending == .list && TeamTalkMessagePayload.isActive(message)

        case CLIENTEVENT_CMD_USERACCOUNT where collecting:
            let account = TeamTalkUserAccount(from: TeamTalkMessagePayload.userAccount(from: message))
            if received.updateValue(account, forKey: account.username) != nil { listChanged = true }
            pageCount += 1

        case CLIENTEVENT_CMD_USERACCOUNT_NEW, CLIENTEVENT_CMD_USERACCOUNT_REMOVE:
            if pending == .list && !received.isEmpty {
                listChanged = true
            } else if ready {
                let account = TeamTalkUserAccount(from: TeamTalkMessagePayload.userAccount(from: message))
                accounts.removeAll { $0.username == account.username }
                if message.nClientEvent == CLIENTEVENT_CMD_USERACCOUNT_NEW {
                    accounts.append(account)
                    sortAccounts()
                }
            }

        case CLIENTEVENT_CMD_SUCCESS where busy && commandID == message.nSource:
            commandSucceeded()

        case CLIENTEVENT_CMD_ERROR where busy && commandID == message.nSource:
            fail(TeamTalkString.clientError(TeamTalkMessagePayload.clientError(from: message)))

        case CLIENTEVENT_CON_LOST, CLIENTEVENT_CMD_MYSELF_LOGGEDOUT, CLIENTEVENT_CMD_MYSELF_KICKED:
            if message.nClientEvent == CLIENTEVENT_CMD_MYSELF_KICKED && message.nSource != 0 { return }
            shouldDismiss = true
            stop()

        default:
            break
        }
    }
}
