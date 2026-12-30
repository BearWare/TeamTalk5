import Foundation
import TeamTalkC

public enum TeamTalkUserStringProperty {
    case nickname
    case username
    case statusMessage
    case ipAddress
    case clientName

    var cValue: TTKitUserStringProperty {
        switch self {
        case .nickname:
            return TTKitUserStringNickname
        case .username:
            return TTKitUserStringUsername
        case .statusMessage:
            return TTKitUserStringStatusMessage
        case .ipAddress:
            return TTKitUserStringIPAddress
        case .clientName:
            return TTKitUserStringClientName
        }
    }
}

public enum TeamTalkChannelStringProperty {
    case name
    case password
    case topic
    case operatorPassword

    var cValue: TTKitChannelStringProperty {
        switch self {
        case .name:
            return TTKitChannelStringName
        case .password:
            return TTKitChannelStringPassword
        case .topic:
            return TTKitChannelStringTopic
        case .operatorPassword:
            return TTKitChannelStringOperatorPassword
        }
    }
}

public enum TeamTalkServerStringProperty {
    case name
    case accessToken

    var cValue: TTKitServerStringProperty {
        switch self {
        case .name:
            return TTKitServerStringName
        case .accessToken:
            return TTKitServerStringAccessToken
        }
    }
}

public enum TeamTalkUserAccountStringProperty {
    case initialChannel

    var cValue: TTKitUserAccountStringProperty {
        switch self {
        case .initialChannel:
            return TTKitUserAccountStringInitialChannel
        }
    }
}

public enum TeamTalkEncryptionStringProperty {
    case caFile
    case certificateFile
    case privateKeyFile

    var cValue: TTKitEncryptionStringProperty {
        switch self {
        case .caFile:
            return TTKitEncryptionCAFile
        case .certificateFile:
            return TTKitEncryptionCertificateFile
        case .privateKeyFile:
            return TTKitEncryptionPrivateKeyFile
        }
    }
}

public enum TeamTalkMessagePayload {
    public static func channel(from message: TTMessage) -> Channel {
        var message = message
        return TTKitMessageChannel(&message)
    }

    public static func user(from message: TTMessage) -> User {
        var message = message
        return TTKitMessageUser(&message)
    }

    public static func serverProperties(from message: TTMessage) -> ServerProperties {
        var message = message
        return TTKitMessageServerProperties(&message)
    }

    public static func userAccount(from message: TTMessage) -> UserAccount {
        var message = message
        return TTKitMessageUserAccount(&message)
    }

    public static func clientError(from message: TTMessage) -> ClientErrorMsg {
        var message = message
        return TTKitMessageClientError(&message)
    }

    public static func textMessage(from message: TTMessage) -> TextMessage {
        var message = message
        return TTKitMessageTextMessage(&message)
    }

    public static func isActive(_ message: TTMessage) -> Bool {
        var message = message
        return TTKitMessageActiveFlag(&message) != 0
    }

    public static func hasUserPayload(_ message: TTMessage) -> Bool {
        message.ttType == __USER
    }
}

public enum TeamTalkString {
    static func decode<T>(_ value: T) -> String {
        withUnsafeBytes(of: value) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
    }

    @discardableResult
    static func encode<T>(_ string: String, into value: inout T) -> Bool {
        let bytes = string.utf8
        guard bytes.count < MemoryLayout<T>.size, !bytes.contains(0) else { return false }
        withUnsafeMutableBytes(of: &value) { buffer in
            buffer.initializeMemory(as: UInt8.self, repeating: 0)
            buffer.copyBytes(from: bytes)
        }
        return true
    }

    public static func user(_ property: TeamTalkUserStringProperty, from user: User) -> String {
        var user = user
        return String(cString: TTKitGetUserString(property.cValue, &user))
    }

    public static func channel(_ property: TeamTalkChannelStringProperty, from channel: Channel) -> String {
        var channel = channel
        return String(cString: TTKitGetChannelString(property.cValue, &channel))
    }

    public static func textMessage(_ message: TextMessage) -> String {
        var message = message
        return String(cString: TTKitGetTextMessageString(&message))
    }

    public static func serverProperties(_ property: TeamTalkServerStringProperty, from serverProperties: ServerProperties) -> String {
        var serverProperties = serverProperties
        return String(cString: TTKitGetServerPropertiesString(property.cValue, &serverProperties))
    }

    public static func clientError(_ clientError: ClientErrorMsg) -> String {
        var clientError = clientError
        return String(cString: TTKitGetClientErrorMessageString(&clientError))
    }

    public static func userAccount(_ property: TeamTalkUserAccountStringProperty, from userAccount: UserAccount) -> String {
        var userAccount = userAccount
        return String(cString: TTKitGetUserAccountString(property.cValue, &userAccount))
    }

    public static func setChannel(_ property: TeamTalkChannelStringProperty, on channel: inout Channel, to string: String) {
        TTKitSetChannelString(property.cValue, &channel, string)
    }

    public static func setTextMessage(_ message: inout TextMessage, to string: String) {
        TTKitSetTextMessageString(&message, string)
    }

    public static func setEncryption(_ property: TeamTalkEncryptionStringProperty, on encryption: inout EncryptionContext, to string: String) {
        TTKitSetEncryptionString(property.cValue, &encryption, string)
    }
}

public struct TeamTalkBan: Identifiable {
    public let id = UUID()
    public let entry: BannedUser
    public let username: String
    public let nickname: String
    public let address: String
    public let owner: String
    public let date: String

    public init(_ ban: BannedUser) {
        entry = ban
        username = TeamTalkString.decode(ban.szUsername)
        nickname = TeamTalkString.decode(ban.szNickname)
        address = TeamTalkString.decode(ban.szIPAddress)
        owner = TeamTalkString.decode(ban.szOwner)
        date = TeamTalkString.decode(ban.szBanTime)
    }
}

public enum TeamTalkTextMessageFactory {
    public static func messageText(_ content: String) -> String {
        func needsEscape(_ scalar: Unicode.Scalar) -> Bool {
            switch scalar.value {
            case 0...8, 11, 12, 14...31, 127: return true
            default: return false
            }
        }

        guard content.unicodeScalars.contains(where: needsEscape) else { return content }
        var result = ""
        for scalar in content.unicodeScalars {
            if needsEscape(scalar) {
                result += String(format: "\\u%04x", scalar.value)
            } else {
                result.unicodeScalars.append(scalar)
            }
        }
        return result
    }

    public static func messages(from message: TextMessage, content: String) -> [TextMessage] {
        var result = [TextMessage]()
        var newMessage = message

        var part = ""
        for scalar in messageText(content).unicodeScalars {
            if part.utf8.count + scalar.utf8.count >= Int(TT_STRLEN) {
                TeamTalkString.setTextMessage(&newMessage, to: part)
                newMessage.bMore = 1
                result.append(newMessage)
                part.removeAll(keepingCapacity: true)
            }
            part.unicodeScalars.append(scalar)
        }
        TeamTalkString.setTextMessage(&newMessage, to: part)
        newMessage.bMore = 0
        result.append(newMessage)
        return result
    }
}
