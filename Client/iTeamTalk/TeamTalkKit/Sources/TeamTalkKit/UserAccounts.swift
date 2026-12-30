import Foundation
import TeamTalkC

public struct TeamTalkUserAccount: Identifiable, Equatable {
    public var id: String { username }
    public var username: String
    public var password: String
    public var userType: UInt32
    public var rights: UInt32
    public var userData: Int32
    public var note: String
    public var initialChannel: String
    public var operatorChannels: Set<Int32>
    public var audioCodecBpsLimit: Int32
    public var commandLimit: Int32
    public var commandIntervalMSec: Int32
    public let lastModified: String
    public let lastLogin: String

    public init(from account: UserAccount) {
        username = TeamTalkString.decode(account.szUsername)
        password = TeamTalkString.decode(account.szPassword)
        userType = account.uUserType
        rights = account.uUserRights
        userData = account.nUserData
        note = TeamTalkString.decode(account.szNote)
        initialChannel = TeamTalkString.userAccount(.initialChannel, from: account)
        operatorChannels = withUnsafeBytes(of: account.autoOperatorChannels) {
            Set($0.bindMemory(to: Int32.self).filter { $0 > 0 })
        }
        audioCodecBpsLimit = account.nAudioCodecBpsLimit
        commandLimit = account.abusePrevent.nCommandsLimit
        commandIntervalMSec = account.abusePrevent.nCommandsIntervalMSec
        lastModified = TeamTalkString.decode(account.szLastModified)
        lastLogin = TeamTalkString.decode(account.szLastLoginTime)
    }

    public var sdkAccount: UserAccount? {
        var account = UserAccount()
        guard operatorChannels.count <= TT_CHANNELS_OPERATOR_MAX,
              operatorChannels.allSatisfy({ $0 > 0 }),
              TeamTalkString.encode(username, into: &account.szUsername),
              TeamTalkString.encode(password, into: &account.szPassword),
              TeamTalkString.encode(note, into: &account.szNote),
              TeamTalkString.encode(initialChannel, into: &account.szInitChannel) else { return nil }

        account.uUserType = userType
        account.uUserRights = rights
        account.nUserData = userData
        withUnsafeMutableBytes(of: &account.autoOperatorChannels) { buffer in
            let ids = buffer.bindMemory(to: Int32.self)
            for (index, id) in operatorChannels.sorted().enumerated() {
                ids[index] = id
            }
        }
        account.nAudioCodecBpsLimit = audioCodecBpsLimit
        account.abusePrevent.nCommandsLimit = commandLimit
        account.abusePrevent.nCommandsIntervalMSec = commandIntervalMSec
        return account
    }
}

public extension TeamTalkClient {
    var isAdministrator: Bool {
        isAuthorized && (TT_GetMyUserType(instance) & USERTYPE_ADMIN.rawValue) != 0
    }

    func channelPath(id: Int32) -> String? {
        var path = [CChar](repeating: 0, count: Int(TT_STRLEN))
        guard TT_GetChannelPath(instance, id, &path) != 0 else { return nil }
        return String(cString: path)
    }

    func listUserAccounts(index: Int32, count: Int32) -> Int32 {
        guard isAdministrator else { return -1 }
        return TT_DoListUserAccounts(instance, index, count)
    }

    func saveUserAccount(_ account: inout UserAccount) -> Int32 {
        guard isAdministrator else { return -1 }
        return TT_DoNewUserAccount(instance, &account)
    }

    func deleteUserAccount(username: String) -> Int32 {
        guard isAdministrator else { return -1 }
        return TT_DoDeleteUserAccount(instance, username)
    }
}
