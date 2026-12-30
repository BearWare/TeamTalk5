import AVFoundation
import Foundation
import XCTest
@testable import iTeamTalk
import TeamTalkKit

final class ClientFeatureTests: XCTestCase {
    func testScreenSizeLimitsBothOrientations() {
        XCTAssertEqual(ScreenCaptureModel.outputSize(for: .zero), .zero)
        XCTAssertEqual(ScreenCaptureModel.outputSize(for: CGSize(width: 1920, height: 1080)),
                       CGSize(width: 1280, height: 720))
        XCTAssertEqual(ScreenCaptureModel.outputSize(for: CGSize(width: 1080, height: 1920)),
                       CGSize(width: 720, height: 1280))
        XCTAssertEqual(ScreenCaptureModel.outputSize(for: CGSize(width: 641, height: 481)),
                       CGSize(width: 640, height: 480))
    }

    func testScreenAndAudioPermissionsAreIndependent() {
        var channel = Channel()
        let desktop = STREAMTYPE_DESKTOP.rawValue
        let media = STREAMTYPE_MEDIAFILE.rawValue
        XCTAssertTrue(TeamTalkChannelPermissions.setStreams(desktop, for: 8, in: &channel))
        XCTAssertFalse(TeamTalkChannelPermissions.allows(desktop, for: 8, in: channel))
        XCTAssertTrue(TeamTalkChannelPermissions.allows(media, for: 8, in: channel))
        channel.uChannelType = CHANNEL_CLASSROOM.rawValue
        XCTAssertTrue(TeamTalkChannelPermissions.allows(desktop, for: 8, in: channel))
        XCTAssertFalse(TeamTalkChannelPermissions.allows(media, for: 8, in: channel))
        XCTAssertTrue(TeamTalkChannelPermissions.setStreams(media, for: TeamTalkChannelPermissions.everyone, in: &channel))
        XCTAssertTrue(TeamTalkChannelPermissions.allows(media, for: 8, in: channel))
        XCTAssertTrue(TeamTalkChannelPermissions.allows(media, for: 9, in: channel))
        XCTAssertFalse(TeamTalkChannelPermissions.allows(desktop, for: 9, in: channel))
    }

    func testTransfersRejectInvalidFilenames() {
        let longName = String(repeating: "é", count: Int(TT_STRLEN) / 2)
        for name in ["", ".", "..", "../file", "/file", "dir\\file", "file\nname", "a\0b", longName] {
            XCTAssertThrowsError(try ChannelFilesModel.Transfer(filename: name, download: true))
        }
    }

    func testTransfersWithSameNameHaveIndependentTemporaryFiles() throws {
        let name = "résumé.txt"
        let upload = try ChannelFilesModel.Transfer(filename: name, download: false)
        defer { upload.removeTemporaryFile() }
        let download = try ChannelFilesModel.Transfer(filename: name, download: true)
        defer { download.removeTemporaryFile() }

        XCTAssertEqual(upload.url.lastPathComponent, name)
        XCTAssertEqual(download.url.lastPathComponent, name)
        XCTAssertNotEqual(upload.id, download.id)
        try Data([1]).write(to: upload.url)
        try copyImportedFile(from: upload.url, to: download.url)
        upload.removeTemporaryFile()
        XCTAssertFalse(FileManager.default.fileExists(atPath: upload.url.deletingLastPathComponent().path))
        XCTAssertEqual(try Data(contentsOf: download.url), Data([1]))
    }

    func testFileTransferEventPreservesPathAndSize() {
        let path = "/tmp/résumé.txt"
        var transfer = FileTransfer()
        transfer.nTransferID = 3
        transfer.nFileSize = 1 << 33
        withUnsafeMutableBytes(of: &transfer.szLocalFilePath) { $0.copyBytes(from: path.utf8) }
        var message = TTMessage()
        message.nClientEvent = CLIENTEVENT_FILETRANSFER
        message.ttType = __FILETRANSFER
        message.filetransfer = transfer

        let result = TeamTalkMessagePayload.fileTransfer(from: message)
        XCTAssertEqual(TeamTalkString.localFilePath(result), path)
        XCTAssertEqual(result.nTransferID, 3)
        XCTAssertEqual(result.nFileSize, 1 << 33)
    }

    func testConnectionLossInvalidatesPendingFileSelection() {
        let model = ChannelFilesModel()
        let session = model.session
        var message = TTMessage()
        message.nClientEvent = CLIENTEVENT_CON_LOST
        model.handleTTMessage(message)
        XCTAssertNotEqual(model.session, session)
        model.upload(URL(fileURLWithPath: "/tmp/example.txt"), session: session)
        XCTAssertTrue(model.transfers.isEmpty)
    }

    func testMediaProgressRequiresMatchingFileAndPayloadType() throws {
        let path = "/tmp/épisode.m4a"
        var info = MediaFileInfo()
        info.nStatus = MFS_PLAYING
        info.uElapsedMSec = 3500
        withUnsafeMutableBytes(of: &info.szFileName) { $0.copyBytes(from: path.utf8) }
        var message = TTMessage()
        message.nClientEvent = CLIENTEVENT_STREAM_MEDIAFILE
        message.ttType = __MEDIAFILEINFO
        message.mediafileinfo = info

        let result = try XCTUnwrap(TeamTalkMessagePayload.mediaFileInfo(from: message, path: path))
        XCTAssertEqual(result.uElapsedMSec, 3500)
        XCTAssertNil(TeamTalkMessagePayload.mediaFileInfo(from: message, path: "/tmp/other.m4a"))
        message.ttType = __FILETRANSFER
        XCTAssertNil(TeamTalkMessagePayload.mediaFileInfo(from: message, path: path))
    }

    func testMediaFileInfoReadsMonoWAVAndRejectsEmptyFile() throws {
        let url = FileManager.default.temporaryDirectory
            .appendingPathComponent(UUID().uuidString)
            .appendingPathExtension("wav")
        defer { try? FileManager.default.removeItem(at: url) }

        try autoreleasepool {
            let format = try XCTUnwrap(AVAudioFormat(commonFormat: .pcmFormatInt16, sampleRate: 16000,
                                                     channels: 1, interleaved: true))
            let file = try AVAudioFile(forWriting: url, settings: format.settings)
            let audio = try XCTUnwrap(AVAudioPCMBuffer(pcmFormat: file.processingFormat, frameCapacity: 16000))
            audio.frameLength = audio.frameCapacity
            let samples = try XCTUnwrap(audio.floatChannelData)
            samples[0].initialize(repeating: 0, count: Int(audio.frameLength))
            try file.write(from: audio)
        }

        let info = try XCTUnwrap(TeamTalkClient.mediaFileInfo(path: url.path))
        XCTAssertEqual(info.audioFmt.nSampleRate, 16000)
        XCTAssertEqual(info.audioFmt.nChannels, 1)
        XCTAssertEqual(info.uDurationMSec, 1000)
        try Data().write(to: url)
        XCTAssertNil(TeamTalkClient.mediaFileInfo(path: url.path))
    }

    func testStoppedStreamIgnoresLateEvents() {
        let model = MediaStreamModel()
        model.stop()
        var message = TTMessage()
        message.nClientEvent = CLIENTEVENT_STREAM_MEDIAFILE
        message.ttType = __MEDIAFILEINFO
        message.mediafileinfo.nStatus = MFS_ERROR
        model.handleTTMessage(message)
        XCTAssertFalse(model.isStreaming)
        XCTAssertNil(model.alertMessage)
    }

    func testUserAccountRoundTrip() throws {
        var account = TeamTalkUserAccount(from: UserAccount())
        account.username = "élise"
        account.password = "example"
        account.userType = USERTYPE_DEFAULT.rawValue
        account.rights = USERRIGHT_UPLOAD_FILES.rawValue | USERRIGHT_TRANSMIT_MEDIAFILE_AUDIO.rawValue
        account.userData = -42
        account.note = "Café"
        account.initialChannel = "/réunion"
        account.operatorChannels = Set(1...Int32(TT_CHANNELS_OPERATOR_MAX))
        account.audioCodecBpsLimit = 64000
        account.commandLimit = 4
        account.commandIntervalMSec = 2000

        let native = try XCTUnwrap(account.sdkAccount)
        XCTAssertEqual(TeamTalkUserAccount(from: native), account)
        account.operatorChannels.insert(Int32(TT_CHANNELS_OPERATOR_MAX) + 1)
        XCTAssertNil(account.sdkAccount)
        account.operatorChannels = [0]
        XCTAssertNil(account.sdkAccount)
    }

    func testUserAccountStringLimitsUseUTF8Bytes() throws {
        var account = TeamTalkUserAccount(from: UserAccount())
        account.note = String(repeating: "a", count: Int(TT_STRLEN) - 3) + "é"
        let native = try XCTUnwrap(account.sdkAccount)
        XCTAssertEqual(TeamTalkUserAccount(from: native).note, account.note)
        account.note += "x"
        XCTAssertNil(account.sdkAccount)
        account.note = ""
        account.username = "a\0b"
        XCTAssertNil(account.sdkAccount)
    }

    func testEditingKeepsUsernameAndPasswordUntilExplicitPasswordChange() throws {
        var original = TeamTalkUserAccount(from: UserAccount())
        original.username = "user"
        original.password = "original"
        original.userType = USERTYPE_DEFAULT.rawValue
        var draft = UserAccountDraft(original)
        draft.account.username = "changed"
        draft.password = "replacement"
        let edited = try XCTUnwrap(draft.validatedAccount())
        XCTAssertEqual(edited.username, original.username)
        XCTAssertEqual(edited.password, original.password)
        draft.changePassword = true
        XCTAssertEqual(draft.validatedAccount()?.password, draft.password)
        XCTAssertFalse(draft.needsConfirmation)
        draft.password = ""
        XCTAssertTrue(draft.needsConfirmation)
        draft.changePassword = false
        draft.account.userType = USERTYPE_ADMIN.rawValue
        XCTAssertTrue(draft.needsConfirmation)
    }

    func testWebLoginAccountDoesNotSetLocalPassword() throws {
        var draft = UserAccountDraft()
        draft.account.username = " user@bearware.dk "
        draft.password = "ignored"
        let account = try XCTUnwrap(draft.validatedAccount())
        XCTAssertEqual(account.username, "user@bearware.dk")
        XCTAssertTrue(account.password.isEmpty)
        XCTAssertFalse(draft.updatesPassword)
    }

    func testAccountLimitsRejectIncompleteOrOutOfRangeValues() {
        var draft = UserAccountDraft()
        XCTAssertNotNil(draft.validatedAccount())
        draft.commandLimit = "2"
        XCTAssertNil(draft.validatedAccount())
        draft.commandInterval = "500"
        XCTAssertEqual(draft.validatedAccount()?.commandIntervalMSec, 500)
        draft.audioLimit = "-1"
        XCTAssertNil(draft.validatedAccount())
        draft.audioLimit = "0"
        draft.userData = "2147483648"
        XCTAssertNil(draft.validatedAccount())
    }
}

extension ClientFeatureTests {
    func testServerPropertiesPreserveRawMessageAndUneditedSettings() {
        var properties = ServerProperties()
        properties.nTcpPort = 12345
        properties.nUdpPort = 23456
        properties.uServerLogEvents = 0x1234
        properties.nUserTimeout = 30
        properties.nMaxUsers = 12
        properties.nMaxVoiceTxPerSecond = 12345
        properties.nMaxMediaFileTxPerSecond = 23456
        properties.nLoginDelayMSec = 350
        properties.bAutoSave = 1
        XCTAssertTrue(TeamTalkString.setServerText(name: "Équipe", messageOfTheDay: "%users% en ligne",
                                                  on: &properties))
        withUnsafeMutableBytes(of: &properties.szMOTD) { $0.copyBytes(from: "3 en ligne".utf8) }
        var draft = ServerPropertiesDraft(properties)
        XCTAssertEqual(draft.name, "Équipe")
        XCTAssertEqual(draft.messageOfTheDay, "%users% en ligne")
        XCTAssertEqual(TeamTalkString.messageOfTheDay(from: properties, raw: false), "3 en ligne")

        draft.maxUsers = "24"
        XCTAssertTrue(draft.applyLimits(to: &properties))
        XCTAssertEqual(properties.nMaxUsers, 24)
        XCTAssertEqual(properties.nTcpPort, 12345)
        XCTAssertEqual(properties.nUdpPort, 23456)
        XCTAssertEqual(properties.uServerLogEvents, 0x1234)
        XCTAssertEqual(properties.nMaxVoiceTxPerSecond, 12345)
        XCTAssertEqual(properties.nMaxMediaFileTxPerSecond, 23456)
        XCTAssertEqual(properties.nLoginDelayMSec, 350)
        XCTAssertEqual(ServerPropertiesDraft(properties), draft)
    }

    func testInvalidServerLimitsDoNotPartiallyUpdateProperties() {
        var properties = ServerProperties()
        properties.nUserTimeout = 30
        properties.nMaxUsers = 12
        var draft = ServerPropertiesDraft(properties)
        draft.maxUsers = "24"
        for invalid in ["", "-1", "2.5", "2147483648"] {
            draft.totalLimit = invalid
            XCTAssertFalse(draft.applyLimits(to: &properties))
            XCTAssertEqual(properties.nMaxUsers, 12)
        }
        draft.totalLimit = "0"
        draft.timeout = "0"
        XCTAssertFalse(draft.applyLimits(to: &properties))
        XCTAssertEqual(properties.nUserTimeout, 30)
    }

    func testInvalidServerTextDoesNotReplaceCurrentValues() {
        var properties = ServerProperties()
        XCTAssertTrue(TeamTalkString.setServerText(name: "Server", messageOfTheDay: "Welcome", on: &properties))
        let oversized = String(repeating: "é", count: Int(TT_STRLEN) / 2)
        for invalid in [oversized, "a\0b"] {
            XCTAssertFalse(TeamTalkString.setServerText(name: "Changed", messageOfTheDay: invalid, on: &properties))
            XCTAssertEqual(TeamTalkString.serverProperties(.name, from: properties), "Server")
            XCTAssertEqual(TeamTalkString.messageOfTheDay(from: properties, raw: true), "Welcome")
        }
    }

    func testConcurrentServerChangesKeepLocalEdits() {
        let model = ServerPropertiesModel()
        model.draft.name = "Draft"
        var message = TTMessage()
        message.nClientEvent = CLIENTEVENT_CMD_SERVER_UPDATE
        message.ttType = __SERVERPROPERTIES
        message.serverproperties.nMaxUsers = 36
        model.handleTeamTalkMessage(message)
        XCTAssertTrue(model.conflict)
        XCTAssertEqual(model.draft.name, "Draft")
        message.nClientEvent = CLIENTEVENT_CON_LOST
        model.handleTeamTalkMessage(message)
        XCTAssertTrue(model.shouldDismiss)
    }
}

extension ClientFeatureTests {
    func testClassroomPermissionsPreserveIndividualRules() {
        var channel = Channel()
        let everyone = TeamTalkChannelPermissions.everyone
        let broadcast = STREAMTYPE_VOICE.rawValue | STREAMTYPE_MEDIAFILE.rawValue | STREAMTYPE_CHANNELMSG.rawValue
        XCTAssertTrue(TeamTalkChannelPermissions.setStreams(broadcast, for: everyone, in: &channel))
        XCTAssertFalse(TeamTalkChannelPermissions.hasIndividualRules(in: channel))
        XCTAssertTrue(TeamTalkChannelPermissions.setStreams(STREAMTYPE_DESKTOP.rawValue, for: 42, in: &channel))
        XCTAssertTrue(TeamTalkChannelPermissions.hasIndividualRules(in: channel))
        XCTAssertEqual(TeamTalkChannelPermissions.streams(for: everyone, in: channel), broadcast)
        XCTAssertTrue(TeamTalkChannelPermissions.setStreams(0, for: everyone, in: &channel))
        XCTAssertEqual(TeamTalkChannelPermissions.streams(for: everyone, in: channel), 0)
        XCTAssertEqual(TeamTalkChannelPermissions.streams(for: 42, in: channel), STREAMTYPE_DESKTOP.rawValue)
    }

    func testFullTransmissionListDoesNotOverwriteExistingUsers() {
        var channel = Channel()
        let everyone = TeamTalkChannelPermissions.everyone
        let count = Int32(TT_TRANSMITUSERS_MAX)
        let voice = STREAMTYPE_VOICE.rawValue
        for id in 1...count {
            XCTAssertTrue(TeamTalkChannelPermissions.setStreams(voice, for: id, in: &channel))
        }
        XCTAssertFalse(TeamTalkChannelPermissions.setStreams(voice, for: everyone, in: &channel))
        XCTAssertEqual(TeamTalkChannelPermissions.streams(for: count, in: channel), voice)
        XCTAssertTrue(TeamTalkChannelPermissions.setStreams(0, for: 1, in: &channel))
        XCTAssertTrue(TeamTalkChannelPermissions.setStreams(voice, for: everyone, in: &channel))
        XCTAssertEqual(TeamTalkChannelPermissions.streams(for: count, in: channel), voice)
    }

    func testChannelOperatorEditsPreserveRestrictedSettingsAndPasswords() throws {
        var channel = Channel()
        channel.nChannelID = 2
        channel.nParentID = 1
        channel.uChannelType = CHANNEL_PERMANENT.rawValue | CHANNEL_HIDDEN.rawValue
        channel.nDiskQuota = (1 << 33) + 77
        channel.nMaxUsers = 24
        channel.bPassword = 1
        TeamTalkString.setChannel(.name, on: &channel, to: "Original")
        TeamTalkString.setChannel(.password, on: &channel, to: "join")
        TeamTalkString.setChannel(.operatorPassword, on: &channel, to: "operator")

        let model = ChannelDetailModel(channel: channel)
        XCTAssertTrue(model.passwordText.isEmpty)
        XCTAssertTrue(model.operatorPasswordText.isEmpty)
        model.nameText = "Ignored"
        model.isPermanent = false
        model.isHidden = false
        model.maxUsersText = "500"
        model.diskQuotaText = "0"
        model.isClassroom = true
        model.classroomStreams = STREAMTYPE_VIDEOCAPTURE.rawValue
        let edited = try XCTUnwrap(model.editedChannel(from: channel, canModify: false))
        XCTAssertEqual(TeamTalkString.channel(.name, from: edited), "Original")
        XCTAssertEqual(TeamTalkString.channel(.password, from: edited), "join")
        XCTAssertEqual(TeamTalkString.channel(.operatorPassword, from: edited), "operator")
        XCTAssertEqual(edited.nMaxUsers, 24)
        XCTAssertEqual(edited.nDiskQuota, channel.nDiskQuota)
        XCTAssertEqual(edited.uChannelType, channel.uChannelType | CHANNEL_CLASSROOM.rawValue)
        XCTAssertEqual(TeamTalkChannelPermissions.streams(for: TeamTalkChannelPermissions.everyone, in: edited),
                       STREAMTYPE_VIDEOCAPTURE.rawValue)
    }

    func testChannelUpdateValidatesQuotaPasswordsAndConcurrentChanges() throws {
        var channel = Channel()
        channel.nChannelID = 2
        channel.nParentID = 1
        TeamTalkString.setChannel(.name, on: &channel, to: "Room")
        let model = ChannelDetailModel(channel: channel)
        model.changeOperatorPassword = true
        model.operatorPasswordText = "new"
        model.maxUsersText = "42"
        model.diskQuotaText = "8589934593"
        let edited = try XCTUnwrap(model.editedChannel(from: channel, canModify: true))
        XCTAssertEqual(edited.nDiskQuota, 8589934593)
        XCTAssertEqual(edited.nMaxUsers, 42)
        XCTAssertEqual(TeamTalkString.channel(.operatorPassword, from: edited), "new")
        XCTAssertNil(model.editedChannel(from: edited, canModify: true))
        model.diskQuotaText = "-1"
        XCTAssertNil(model.editedChannel(from: channel, canModify: true))
        model.diskQuotaText = "1024"
        model.operatorPasswordText = String(repeating: "é", count: Int(TT_STRLEN) / 2)
        XCTAssertNil(model.editedChannel(from: channel, canModify: true))
    }
}

extension ClientFeatureTests {
    func testScreenMuteChangesOnlyTheLocalDesktopSubscription() {
        var user = User()
        user.nUserID = 42
        user.uLocalSubscriptions = SUBSCRIBE_DESKTOP.rawValue | SUBSCRIBE_VOICE.rawValue |
            SUBSCRIBE_MEDIAFILE.rawValue | SUBSCRIBE_DESKTOPINPUT.rawValue | SUBSCRIBE_INTERCEPT_DESKTOP.rawValue
        user.uUserState = USERSTATE_MUTE_MEDIAFILE.rawValue
        var requests = [(userID: Int32, mask: UInt32, enabled: Bool)]()
        let model = UserDetailModel(user: user) { userID, mask, enabled in
            requests.append((userID, mask, enabled))
            return Int32(requests.count)
        }

        XCTAssertFalse(model.isScreenSharingMuted)
        model.muteScreenSharing(false)
        XCTAssertTrue(requests.isEmpty)
        model.muteScreenSharing(true)
        model.setSubscription(SUBSCRIBE_DESKTOP, enabled: true)
        XCTAssertEqual(requests.count, 1)
        XCTAssertEqual(requests.first?.userID, user.nUserID)
        XCTAssertEqual(requests.first?.mask, SUBSCRIBE_DESKTOP.rawValue)
        XCTAssertEqual(requests.first?.enabled, false)
        XCTAssertTrue(model.isPending(SUBSCRIBE_DESKTOP))
        XCTAssertFalse(model.isSubscribed(to: SUBSCRIBE_DESKTOP))
        XCTAssertTrue(model.isScreenSharingMuted)

        var update = TTMessage()
        update.nClientEvent = CLIENTEVENT_CMD_USER_UPDATE
        update.ttType = __USER
        user.uLocalSubscriptions &= ~SUBSCRIBE_DESKTOP.rawValue
        update.user = user
        model.handleTTMessage(update)
        var result = TTMessage()
        result.nClientEvent = CLIENTEVENT_CMD_SUCCESS
        result.nSource = 1
        model.handleTTMessage(result)
        XCTAssertFalse(model.isPending(SUBSCRIBE_DESKTOP))
        XCTAssertTrue(model.isScreenSharingMuted)
        XCTAssertTrue(model.isSubscribed(to: SUBSCRIBE_VOICE))
        XCTAssertTrue(model.isSubscribed(to: SUBSCRIBE_MEDIAFILE))
        XCTAssertTrue(model.isSubscribed(to: SUBSCRIBE_DESKTOPINPUT))
        XCTAssertTrue(model.isSubscribed(to: SUBSCRIBE_INTERCEPT_DESKTOP))
        XCTAssertFalse(model.isVoiceMuted)
        XCTAssertTrue(model.isMediaMuted)

        model.muteScreenSharing(false)
        XCTAssertEqual(requests.count, 2)
        XCTAssertEqual(requests.last?.mask, SUBSCRIBE_DESKTOP.rawValue)
        XCTAssertEqual(requests.last?.enabled, true)
        result.nClientEvent = CLIENTEVENT_CMD_ERROR
        result.ttType = __CLIENTERRORMSG
        model.handleTTMessage(result)
        XCTAssertTrue(model.isPending(SUBSCRIBE_DESKTOP))
        XCTAssertNil(model.errorMessage)
        result.nSource = 2
        model.handleTTMessage(result)
        XCTAssertFalse(model.isPending(SUBSCRIBE_DESKTOP))
        XCTAssertTrue(model.isScreenSharingMuted)
        XCTAssertNotNil(model.errorMessage)
    }

    func testScreenMuteFollowsLocalSubscriptionUpdatesForSelectedUser() {
        var user = User()
        user.nUserID = 42
        user.uPeerSubscriptions = SUBSCRIBE_DESKTOP.rawValue
        let model = UserDetailModel(user: user) { _, _, _ in -1 }
        XCTAssertTrue(model.isScreenSharingMuted)
        model.muteScreenSharing(true)
        XCTAssertNil(model.errorMessage)
        model.muteScreenSharing(false)
        XCTAssertNotNil(model.errorMessage)
        XCTAssertTrue(model.isScreenSharingMuted)

        var update = TTMessage()
        update.nClientEvent = CLIENTEVENT_CMD_USER_UPDATE
        update.ttType = __USER
        update.user.nUserID = 41
        update.user.uLocalSubscriptions = SUBSCRIBE_DESKTOP.rawValue
        model.handleTTMessage(update)
        XCTAssertTrue(model.isScreenSharingMuted)
        update.user.nUserID = user.nUserID
        model.handleTTMessage(update)
        XCTAssertFalse(model.isScreenSharingMuted)
        update.nClientEvent = CLIENTEVENT_CMD_USER_JOINED
        update.user.uLocalSubscriptions = 0
        model.handleTTMessage(update)
        XCTAssertTrue(model.isScreenSharingMuted)
    }
}
