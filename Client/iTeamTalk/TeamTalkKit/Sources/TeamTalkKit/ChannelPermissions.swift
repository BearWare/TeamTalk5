import Foundation
import TeamTalkC

public enum TeamTalkChannelPermissions {
    public static let everyone = Int32(TT_CLASSROOM_FREEFORALL)

    public static func streams(for userID: Int32, in channel: Channel) -> UInt32 {
        withUnsafeBytes(of: channel.transmitUsers) { buffer in
            let entries = buffer.bindMemory(to: Int32.self)
            for index in stride(from: 0, to: entries.count, by: 2) {
                if entries[index] == 0 { break }
                if entries[index] == userID { return UInt32(bitPattern: entries[index + 1]) }
            }
            return 0
        }
    }

    public static func allows(_ stream: UInt32, for userID: Int32, in channel: Channel) -> Bool {
        let individual = streams(for: userID, in: channel)
        if channel.uChannelType & CHANNEL_CLASSROOM.rawValue != 0 {
            return (individual | streams(for: everyone, in: channel)) & stream != 0
        }
        return individual & stream == 0
    }

    public static func hasIndividualRules(in channel: Channel) -> Bool {
        withUnsafeBytes(of: channel.transmitUsers) { buffer in
            let entries = buffer.bindMemory(to: Int32.self)
            for index in stride(from: 0, to: entries.count, by: 2) {
                if entries[index] == 0 { break }
                if entries[index] != everyone { return true }
            }
            return false
        }
    }

    public static func setStreams(_ streams: UInt32, for userID: Int32, in channel: inout Channel) -> Bool {
        guard userID > 0 && userID <= TT_USERID_MAX else { return false }
        return withUnsafeMutableBytes(of: &channel.transmitUsers) { buffer in
            let entries = buffer.bindMemory(to: Int32.self)
            for index in stride(from: 0, to: entries.count, by: 2) {
                guard entries[index] == userID || entries[index] == 0 else { continue }
                if streams != 0 {
                    entries[index] = userID
                    entries[index + 1] = Int32(bitPattern: streams)
                } else if entries[index] == userID {
                    for i in index..<(entries.count - 2) {
                        entries[i] = entries[i + 2]
                    }
                    entries[entries.count - 2] = 0
                    entries[entries.count - 1] = 0
                }
                return true
            }
            return streams == 0
        }
    }
}

public extension TeamTalkClient {
    var canModifyChannels: Bool {
        isAuthorized && (isAdministrator || (myUserRights & USERRIGHT_MODIFY_CHANNELS.rawValue) != 0)
    }

    func canCreateChannel(parentID: Int32) -> Bool {
        guard isAuthorized else { return false }
        let parent = parentID == 0 ? rootChannelID : parentID
        guard parent > 0, canModifyChannels ||
                ((myUserRights & USERRIGHT_CREATE_TEMPORARY_CHANNEL.rawValue) != 0 &&
                 (parent == rootChannelID || parent == myChannelID)) else { return false }
        return withChannel(id: parent) {
            $0.nChannelID == parent && ($0.uChannelType & CHANNEL_HIDDEN.rawValue) == 0
        }
    }

    func canEditChannel(id: Int32) -> Bool {
        guard isAuthorized, id > 0 else { return false }
        if canModifyChannels || isChannelOperator(channelID: id) { return true }
        var account = UserAccount()
        guard TT_GetMyUserAccount(instance, &account) != 0 else { return false }
        return withUnsafeBytes(of: account.autoOperatorChannels) { $0.bindMemory(to: Int32.self).contains(id) }
    }

    func isChannelEmpty(id: Int32) -> Bool {
        var count: Int32 = 0
        return TT_GetChannelUsers(instance, id, nil, &count) != 0 && count == 0
    }
}
