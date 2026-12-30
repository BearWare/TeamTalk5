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

import Foundation
import Security

enum WebLogin {
    private static var tokenQuery: [String: Any] {
        [kSecClass as String: kSecClassGenericPassword,
         kSecAttrService as String: "dk.bearware.teamtalk.weblogin",
         kSecAttrAccount as String: PREF_GENERAL_BEARWARE_TOKEN]
    }

    static func storeToken(_ token: String) -> Bool {
        let attributes: [String: Any] = [
            kSecValueData as String: Data(token.utf8),
            kSecAttrAccessible as String: kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly
        ]
        let query = tokenQuery
        var status = SecItemUpdate(query as CFDictionary, attributes as CFDictionary)
        if status == errSecItemNotFound {
            let item = query.merging(attributes) { _, value in value }
            status = SecItemAdd(item as CFDictionary, nil)
        }
        guard status == errSecSuccess else { return false }
        UserDefaults.standard.removeObject(forKey: PREF_GENERAL_BEARWARE_TOKEN)
        return true
    }

    static func token() -> String? {
        if let legacy = UserDefaults.standard.string(forKey: PREF_GENERAL_BEARWARE_TOKEN) {
            _ = storeToken(legacy)
            return legacy
        }
        var query = tokenQuery
        query[kSecReturnData as String] = true
        var result: CFTypeRef?
        guard SecItemCopyMatching(query as CFDictionary, &result) == errSecSuccess,
              let data = result as? Data else { return nil }
        return String(data: data, encoding: .utf8)
    }

    static func reset() {
        SecItemDelete(tokenQuery as CFDictionary)
        UserDefaults.standard.removeObject(forKey: PREF_GENERAL_BEARWARE_TOKEN)
        UserDefaults.standard.removeObject(forKey: PREF_GENERAL_BEARWARE_ID)
    }

    static func authenticate(_ urlString: String) async -> WebLoginParser? {
        guard let url = URL(string: urlString) else { return nil }
        let session = URLSession(configuration: .ephemeral)
        defer { session.finishTasksAndInvalidate() }
        guard let (data, response) = try? await session.data(from: url),
              let http = response as? HTTPURLResponse,
              (200...299).contains(http.statusCode) else { return nil }
        let parser = XMLParser(data: data)
        let login = WebLoginParser()
        parser.delegate = login
        guard parser.parse(), !login.username.isEmpty, !login.token.isEmpty else { return nil }
        return login
    }
}

class WebLoginParser: NSObject, XMLParserDelegate {

    var elementStack = [String]()

    var username = "", nickname = "", token = ""

    func parser(_ parser: XMLParser, didStartElement elementName: String,
                namespaceURI: String?, qualifiedName qName: String?,
                attributes attributeDict: [String: String]) {
        elementStack.append(elementName)
    }

    func parser(_ parser: XMLParser, foundCharacters string: String) {
        let path = getXMLPath(elementStack: elementStack)
        switch path {
        case "/teamtalk/bearware/username":
            username += string
        case "/teamtalk/bearware/nickname":
            nickname += string
        case "/teamtalk/bearware/token":
            token += string
        default:
            break
        }
    }

    func parser(_ parser: XMLParser, didEndElement elementName: String,
                namespaceURI: String?, qualifiedName qName: String?) {
        elementStack.removeLast()
    }
}
