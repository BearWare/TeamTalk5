import Foundation
import TeamTalkC

public extension TeamTalkClient {
    var canUpdateServer: Bool {
        isAuthorized && (isAdministrator || (myUserRights & USERRIGHT_UPDATE_SERVERPROPERTIES.rawValue) != 0)
    }

    func serverProperties() -> ServerProperties? {
        var properties = ServerProperties()
        guard TT_GetServerProperties(instance, &properties) != 0 else { return nil }
        return properties
    }

    func updateServer(_ properties: inout ServerProperties) -> Int32 {
        guard canUpdateServer else { return -1 }
        return TT_DoUpdateServer(instance, &properties)
    }

    func saveServerConfiguration() -> Int32 {
        guard isAdministrator else { return -1 }
        return TT_DoSaveConfig(instance)
    }

    func queryServerStatistics() -> Int32 {
        guard isAdministrator else { return -1 }
        return TT_DoQueryServerStats(instance)
    }
}

public extension TeamTalkMessagePayload {
    static func serverStatistics(from message: TTMessage) -> ServerStatistics {
        message.serverstatistics
    }
}

public extension TeamTalkString {
    static func serverVersion(from properties: ServerProperties) -> String {
        decode(properties.szServerVersion)
    }

    static func serverProtocolVersion(from properties: ServerProperties) -> String {
        decode(properties.szServerProtocolVersion)
    }

    static func messageOfTheDay(from properties: ServerProperties, raw: Bool) -> String {
        raw ? decode(properties.szMOTDRaw) : decode(properties.szMOTD)
    }

    static func setServerText(name: String, messageOfTheDay: String, on properties: inout ServerProperties) -> Bool {
        var updated = properties
        guard encode(name, into: &updated.szServerName),
              encode(messageOfTheDay, into: &updated.szMOTDRaw) else { return false }
        properties = updated
        return true
    }
}
