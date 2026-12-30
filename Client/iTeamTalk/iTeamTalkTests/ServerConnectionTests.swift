import AVFoundation
import Foundation
import XCTest
@testable import iTeamTalk
import TeamTalkKit

final class ServerConnectionTests: XCTestCase {
    func testBearWareConnectionMatchesSavedServer() throws {
        let server = Server()
        server.ipaddr = "host.example"
        server.username = AppInfo.WEBLOGIN_BEARWARE_USERNAME
        server.channel = "/team"
        server.chanpasswd = "channel password"

        let detail = ServerDetailModel(server: server)
        let connection = detail.connection()
        XCTAssertTrue(detail.isWebLogin)
        XCTAssertTrue(connection.matchesConnection(server))
        connection.username = "user@bearware.dk"
        connection.password = "token=session"
        XCTAssertTrue(connection.matchesConnection(server))

        let data = try NSKeyedArchiver.archivedData(withRootObject: connection, requiringSecureCoding: true)
        let saved = try XCTUnwrap(NSKeyedUnarchiver.unarchivedObject(ofClass: Server.self, from: data))
        XCTAssertEqual(saved.username, AppInfo.WEBLOGIN_BEARWARE_USERNAME)
        XCTAssertEqual(saved.password, "")
        XCTAssertEqual(saved.channel, server.channel)
        XCTAssertEqual(saved.chanpasswd, server.chanpasswd)
        XCTAssertEqual(server.username, AppInfo.WEBLOGIN_BEARWARE_USERNAME)
        XCTAssertEqual(server.password, "")
    }

    func testDisconnectDistinguishesServersAndLocalAccounts() {
        let saved = Server()
        saved.ipaddr = "Example.org"
        saved.username = "user"
        saved.password = "password"
        let connection = ServerDetailModel(server: saved).connection()
        connection.ipaddr = "example.org"
        XCTAssertTrue(saved.matchesConnection(connection))
        connection.username = "other"
        XCTAssertFalse(saved.matchesConnection(connection))
        connection.username = "user"
        connection.tcpport += 1
        XCTAssertFalse(saved.matchesConnection(connection))
        connection.tcpport = saved.tcpport
        connection.udpport += 1
        XCTAssertFalse(saved.matchesConnection(connection))
        connection.udpport = saved.udpport
        connection.encrypted.toggle()
        XCTAssertFalse(saved.matchesConnection(connection))
    }

    func testServerEditorChecksPortRangeBeforeConnecting() {
        let detail = ServerDetailModel(server: Server())
        detail.hostText = " "
        XCTAssertFalse(detail.canConnect)
        detail.hostText = "example.org"
        for port in ["0", "-1", "65536", "999999999999999999999", "abc", ""] {
            detail.tcpPortText = port
            XCTAssertFalse(detail.canConnect)
        }
        detail.tcpPortText = "65535"
        detail.udpPortText = "1"
        XCTAssertTrue(detail.canConnect)
        detail.udpPortText = "65536"
        XCTAssertFalse(detail.canConnect)
    }

    func testWebLoginQueryKeepsSpecialCharacters() throws {
        let password = "é +?#&=%"
        let url = AppInfo.getBearWareTokenURL(username: "a+b", passwd: password)
        let query = try XCTUnwrap(URLComponents(string: url)?.queryItems)
        XCTAssertFalse(url.contains("+"))
        XCTAssertEqual(query.first { $0.name == "username" }?.value, "a+b")
        XCTAssertEqual(query.first { $0.name == "password" }?.value, password)
    }

    func testXMLParserKeepsSplitValues() throws {
        let xml = """
        <teamtalk><host><address>example.org</address><name>A &amp; B</name>
        <auth><username>user</username><password>a&amp;b</password></auth>
        <join><channel><![CDATA[/café]]></channel><password>x&amp;y</password></join></host></teamtalk>
        """
        let parser = XMLParser(data: Data(xml.utf8))
        let delegate = ServerParser()
        parser.delegate = delegate
        XCTAssertTrue(parser.parse())
        let server = try XCTUnwrap(delegate.servers.first)
        XCTAssertEqual(server.name, "A & B")
        XCTAssertEqual(server.password, "a&b")
        XCTAssertEqual(server.channel, "/café")
        XCTAssertEqual(server.chanpasswd, "x&y")
    }

    func testBroadcastFragmentsRoundTripWithoutSplittingUTF8Scalars() {
        var message = TextMessage()
        message.nMsgType = MSGTYPE_BROADCAST
        message.nFromUserID = 23
        let text = "é" + String(repeating: "\u{301}", count: 1000) + String(repeating: "🎙️", count: 160)
        let parts = TeamTalkTextMessageFactory.messages(from: message, content: text)
        XCTAssertGreaterThan(parts.count, 1)
        XCTAssertTrue(parts.allSatisfy { TeamTalkString.textMessage($0).utf8.count < TT_STRLEN })
        XCTAssertTrue(parts.dropLast().allSatisfy { $0.bMore != 0 })
        XCTAssertEqual(parts.last?.bMore, 0)
        var assembler = TextMessageAssembler()
        XCTAssertEqual(parts.compactMap { assembler.append($0) }, [text])
    }

    func testStructuredTextRoundTripsAcrossFragments() {
        let json = "{\r\n\t\"title\": \"Café\", \"path\": \"C:\\\\notes\", \"lines\": \"one\\ntwo\"\r\n}"
        let content = Array(repeating: json, count: 15).joined(separator: "\n")
        for type in [MSGTYPE_USER, MSGTYPE_CHANNEL, MSGTYPE_BROADCAST] {
            var message = TextMessage()
            message.nMsgType = type
            message.nFromUserID = 17
            let parts = TeamTalkTextMessageFactory.messages(from: message, content: content)
            XCTAssertGreaterThan(parts.count, 1)
            var assembler = TextMessageAssembler()
            XCTAssertEqual(parts.compactMap { assembler.append($0) }, [content])
        }
    }

    func testControlCharactersAreSentAsTextBeforeSplitting() {
        let prefix = String(repeating: "A", count: Int(TT_STRLEN) - 3)
        let content = prefix + "\0\u{08}\u{1B}\u{7F}" + "\t\r\n" + "\\n"
        let expected = prefix + "\\u0000\\u0008\\u001b\\u007f" + "\t\r\n" + "\\n"
        let broadcast = BroadcastMessageModel()
        broadcast.text = content
        XCTAssertTrue(broadcast.canSend)
        let parts = TeamTalkTextMessageFactory.messages(from: TextMessage(), content: content)
        XCTAssertGreaterThan(parts.count, 1)
        XCTAssertTrue(parts.allSatisfy { TeamTalkString.textMessage($0).utf8.count < TT_STRLEN })
        XCTAssertEqual(parts.map { TeamTalkString.textMessage($0) }.joined(), expected)
        XCTAssertEqual(TeamTalkTextMessageFactory.messageText(expected), expected)
    }

    func testInterleavedMessagesStaySeparate() {
        var first = TextMessage()
        first.nMsgType = MSGTYPE_CHANNEL
        first.nFromUserID = 15
        first.nChannelID = 1
        first.bMore = 1
        TeamTalkString.setTextMessage(&first, to: "first")
        var assembler = TextMessageAssembler()
        XCTAssertNil(assembler.append(first))
        var second = first
        second.nChannelID = 2
        second.bMore = 0
        TeamTalkString.setTextMessage(&second, to: "second")
        XCTAssertEqual(assembler.append(second), "second")
        second.nChannelID = 1
        XCTAssertEqual(assembler.append(second), "firstsecond")
    }
}

extension ServerConnectionTests {
    private func interceptionEvent(_ event: ClientEvent, userID: Int32 = 8, peer: UInt32 = 0,
                                   local: UInt32 = 0, rights: UInt32 = 0) -> TTMessage {
        var message = TTMessage()
        message.nClientEvent = event
        if event == CLIENTEVENT_CMD_MYSELF_LOGGEDIN {
            message.nSource = 1
            message.ttType = __USERACCOUNT
            message.useraccount.uUserRights = rights
        } else {
            message.ttType = __USER
            message.user.nUserID = userID
            message.user.uPeerSubscriptions = peer
            message.user.uLocalSubscriptions = local
        }
        return message
    }

    func testInterceptionNoticesOnlyReportPeerChanges() throws {
        let chat = TextMessageModel(userid: 0, title: "")
        var announcements = [String]()
        let model = InterceptionModel(chat: chat) { announcements.append($0) }
        let types = [
            SUBSCRIBE_INTERCEPT_USER_MSG, SUBSCRIBE_INTERCEPT_CHANNEL_MSG, SUBSCRIBE_INTERCEPT_CUSTOM_MSG,
            SUBSCRIBE_INTERCEPT_VOICE, SUBSCRIBE_INTERCEPT_VIDEOCAPTURE,
            SUBSCRIBE_INTERCEPT_DESKTOP, SUBSCRIBE_INTERCEPT_MEDIAFILE
        ].map(\.rawValue)
        let all = types.reduce(UInt32(0), |)
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_MYSELF_LOGGEDIN))
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_LOGGEDIN))
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_UPDATE, userID: 1, peer: all))
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_UPDATE, peer: SUBSCRIBE_VOICE.rawValue, local: all))
        XCTAssertTrue(announcements.isEmpty)
        XCTAssertNil(chat.getLastEventMessage())
        XCTAssertNil(model.activeStreams(for: 1))

        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_UPDATE, peer: all))
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_UPDATE, peer: all))
        let active = try XCTUnwrap(model.activeStreams(for: 8))
        XCTAssertEqual(Set(active.map(\.id)), Set(types))
        XCTAssertEqual(announcements.count, 1)
        XCTAssertEqual(model.notice, announcements.first)
        XCTAssertEqual(chat.getLastEventMessage()?.message, model.notice)
        XCTAssertEqual(chat.getLastEventMessage()?.msgtype, .LOGMSG)
        for stream in active { XCTAssertTrue(model.notice?.contains(stream.title) == true) }

        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_UPDATE))
        XCTAssertEqual(model.activeStreams(for: 8)?.count, 0)
        XCTAssertEqual(announcements.count, 2)
        XCTAssertNotEqual(announcements.first, announcements.last)
        XCTAssertEqual(chat.getLastEventMessage()?.message, announcements.last)
    }

    func testInterceptionStateTracksVisibilityAndSession() {
        let chat = TextMessageModel(userid: 0, title: "")
        let model = InterceptionModel(chat: chat) { _ in }
        let voice = SUBSCRIBE_INTERCEPT_VOICE.rawValue
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_MYSELF_LOGGEDIN))
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_JOINED, peer: voice))
        XCTAssertEqual(model.activeStreams(for: 8)?.first?.id, voice)
        XCTAssertNil(model.notice)
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_LEFT))
        XCTAssertNil(model.activeStreams(for: 8))

        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_MYSELF_LOGGEDIN, rights: USERRIGHT_VIEW_ALL_USERS.rawValue))
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_LOGGEDIN, peer: voice))
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_LEFT))
        XCTAssertEqual(model.activeStreams(for: 8)?.first?.id, voice)
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_LOGGEDOUT))
        XCTAssertNil(model.activeStreams(for: 8))
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_LOGGEDIN))
        XCTAssertNil(model.notice)
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CMD_USER_UPDATE, peer: voice))
        XCTAssertNotNil(model.notice)
        model.handleTTMessage(interceptionEvent(CLIENTEVENT_CON_LOST))
        XCTAssertNil(model.notice)
        XCTAssertNil(model.activeStreams(for: 8))
    }
}

extension ServerConnectionTests {
    private func routeChange(_ reason: AVAudioSession.RouteChangeReason) -> Notification {
        Notification(name: AVAudioSession.routeChangeNotification,
                     userInfo: [AVAudioSessionRouteChangeReasonKey: reason.rawValue])
    }

    func testHeadphoneChangesKeepTheExistingSoundDevices() {
        var refresh = SoundDeviceRefresh.idle
        refresh = refresh.updating(with: routeChange(.categoryChange))
        XCTAssertEqual(refresh, .idle)
        refresh = refresh.updating(with: routeChange(.oldDeviceUnavailable))
        XCTAssertEqual(refresh, .activate)
        refresh = refresh.updating(with: routeChange(.newDeviceAvailable))
        XCTAssertEqual(refresh, .activate)
        refresh = refresh.updating(with: Notification(name: AVAudioSession.mediaServicesWereResetNotification))
        XCTAssertEqual(refresh, .restart)
        XCTAssertEqual(refresh.updating(with: routeChange(.routeConfigurationChange)), .restart)
    }

    func testHeadphoneChangesDuringAnInterruptionWaitForResume() {
        let began = Notification(name: AVAudioSession.interruptionNotification, userInfo: [
            AVAudioSessionInterruptionTypeKey: AVAudioSession.InterruptionType.began.rawValue
        ])
        let interrupted = SoundDeviceRefresh.activate.updating(with: began)
        XCTAssertEqual(interrupted, .interrupted)
        XCTAssertEqual(interrupted.updating(with: routeChange(.oldDeviceUnavailable)), .interrupted)

        var ended = Notification(name: AVAudioSession.interruptionNotification, userInfo: [
            AVAudioSessionInterruptionTypeKey: AVAudioSession.InterruptionType.ended.rawValue
        ])
        XCTAssertEqual(interrupted.updating(with: ended), .idle)
        ended.userInfo?[AVAudioSessionInterruptionOptionKey] = AVAudioSession.InterruptionOptions.shouldResume.rawValue
        XCTAssertEqual(interrupted.updating(with: ended), .restart)
    }

    @available(iOS 17.0, *)
    func testRouteDisconnectionDoesNotWaitForAnInterruptionEnd() {
        let notification = Notification(name: AVAudioSession.interruptionNotification, userInfo: [
            AVAudioSessionInterruptionTypeKey: AVAudioSession.InterruptionType.began.rawValue,
            AVAudioSessionInterruptionReasonKey: AVAudioSession.InterruptionReason.routeDisconnected.rawValue
        ])
        XCTAssertEqual(SoundDeviceRefresh.idle.updating(with: notification), .restart)
        XCTAssertEqual(SoundDeviceRefresh.interrupted.updating(with: notification), .interrupted)
    }
}
