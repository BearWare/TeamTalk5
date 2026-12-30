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

import SwiftUI
import TeamTalkKit

final class ChannelDetailModel: ObservableObject {
    private let client = TeamTalkClient.shared
    private let channel: Channel
    private var editedCodec: AudioCodec?
    let isExistingChannel: Bool

    @Published private var cmdid: INT32 = 0

    @Published var nameText: String
    @Published var changePassword = false
    @Published var changeOperatorPassword = false
    @Published var passwordText = ""
    @Published var operatorPasswordText = ""
    @Published var maxUsersText: String
    @Published var diskQuotaText: String
    @Published var topicText: String
    @Published var isPermanent: Bool
    @Published var isClassroom: Bool
    @Published var classroomStreams: UInt32
    @Published var operatorReceiveOnly: Bool
    @Published var hasNoInterruptions: Bool
    @Published var hasNoVoiceActivation: Bool
    @Published var hasNoAudioRecording: Bool
    @Published var isHidden: Bool
    @Published var codecDescription: String
    @Published var errorMessage: String?
    @Published var shouldDismiss = false
    @Published var showingJoinAlert = false
    @Published var joinPassword = ""
    @Published var audioCodecModel: AudioCodecModel?

    init(channel: Channel) {
        var channel = channel
        if channel.nChannelID == 0 {
            channel.audiocodec = newAudioCodec(DEFAULT_AUDIOCODEC)
        }
        self.channel = channel
        isExistingChannel = channel.nChannelID != 0
        nameText = TeamTalkString.channel(.name, from: channel)
        topicText = TeamTalkString.channel(.topic, from: channel)
        maxUsersText = String(channel.nMaxUsers)
        diskQuotaText = String(channel.nDiskQuota)
        isPermanent = (channel.uChannelType & CHANNEL_PERMANENT.rawValue) != 0
        isClassroom = (channel.uChannelType & CHANNEL_CLASSROOM.rawValue) != 0
        classroomStreams = TeamTalkChannelPermissions.streams(for: TeamTalkChannelPermissions.everyone, in: channel)
        operatorReceiveOnly = (channel.uChannelType & CHANNEL_OPERATOR_RECVONLY.rawValue) != 0
        hasNoInterruptions = (channel.uChannelType & CHANNEL_SOLO_TRANSMIT.rawValue) != 0
        hasNoVoiceActivation = (channel.uChannelType & CHANNEL_NO_VOICEACTIVATION.rawValue) != 0
        hasNoAudioRecording = (channel.uChannelType & CHANNEL_NO_RECORDING.rawValue) != 0
        isHidden = (channel.uChannelType & CHANNEL_HIDDEN.rawValue) != 0
        codecDescription = Self.codecDescription(for: channel.audiocodec)
    }

    var busy: Bool { cmdid > 0 }
    var isRoot: Bool { isExistingChannel && channel.nParentID == 0 }
    var originalName: String { TeamTalkString.channel(.name, from: channel) }
    var passwordProtected: Bool { channel.bPassword != 0 }
    var canModify: Bool { client.canModifyChannels }
    var canDelete: Bool { isExistingChannel && !isRoot && canModify }
    var canJoin: Bool { isExistingChannel && client.isAuthorized && client.myChannelID != channel.nChannelID }
    var canRename: Bool { !isRoot && (canModify || channel.uChannelType & CHANNEL_PERMANENT.rawValue == 0) }
    var canEdit: Bool {
        isExistingChannel ? client.canEditChannel(id: channel.nChannelID)
                          : client.canCreateChannel(parentID: channel.nParentID)
    }

    var canEditCodec: Bool {
        !isExistingChannel || (canModify && client.isChannelEmpty(id: channel.nChannelID))
    }

    var saveWarning: String {
        var warnings = [String]()
        if (changePassword && passwordText.isEmpty) || (changeOperatorPassword && operatorPasswordText.isEmpty) {
            warnings.append(String(localized: "Leaving a changed password empty removes it."))
        }
        if isClassroom != (channel.uChannelType & CHANNEL_CLASSROOM.rawValue != 0) &&
            TeamTalkChannelPermissions.hasIndividualRules(in: channel) {
            warnings.append(String(localized: "Changing classroom mode reverses individual transmission rules."))
        }
        return warnings.joined(separator: "\n")
    }

    var navigationTitle: String {
        if !nameText.isEmpty {
            return nameText
        }
        if isExistingChannel {
            return String(localized: "Channel Detail", comment: "View Title")
        }
        return String(localized: "Create Channel", comment: "View Title")
    }

    func refreshCodecDescription(_ codec: AudioCodec) {
        codecDescription = Self.codecDescription(for: codec)
    }

    func createOrUpdate() {
        guard !busy, canEdit else { return }
        let current = isExistingChannel ? client.withChannel(id: channel.nChannelID) { $0 } : channel
        guard var updated = editedChannel(from: current, canModify: canModify) else { return }
        if editedCodec != nil && !canEditCodec {
            errorMessage = String(localized: "The audio codec can only be changed in an empty channel.")
            return
        }
        begin(isExistingChannel ? client.update(channel: &updated) : client.join(channel: &updated))
    }

    func joinChannelPressed() {
        guard canJoin, !busy else { return }
        if passwordProtected {
            joinPassword = ""
            showingJoinAlert = true
        } else {
            begin(client.joinChannel(id: channel.nChannelID))
        }
    }

    func joinWithPassword() {
        guard canJoin, !busy else { return }
        begin(client.joinChannel(id: channel.nChannelID, password: joinPassword))
        joinPassword = ""
    }

    func deleteChannel() {
        guard canDelete, !busy else { return }
        let current = client.withChannel(id: channel.nChannelID) { $0 }
        guard matchesOriginal(current) else { return }
        begin(client.removeChannel(id: channel.nChannelID))
    }

    private func begin(_ id: Int32) {
        guard id > 0 else {
            errorMessage = String(localized: "Could not send the channel command.")
            return
        }
        cmdid = id
    }

    func makeAudioCodecModel() -> AudioCodecModel {
        var opuscodec = newOpusCodec()
        var speexcodec = newSpeexCodec()
        var speexvbrcodec = newSpeexVBRCodec()
        var activeCodec = editedCodec ?? channel.audiocodec

        switch activeCodec.nCodec {
        case SPEEX_CODEC:
            speexcodec = TeamTalkAudioCodec.speexCodec(from: activeCodec)
        case SPEEX_VBR_CODEC:
            speexvbrcodec = TeamTalkAudioCodec.speexVBRCodec(from: activeCodec)
        case OPUS_CODEC:
            opuscodec = TeamTalkAudioCodec.opusCodec(from: activeCodec)
        case NO_CODEC:
            if channel.nChannelID == 0 && editedCodec == nil {
                activeCodec.nCodec = OPUS_CODEC
            }
        default:
            activeCodec.nCodec = NO_CODEC
        }

        return AudioCodecModel(
            activeCodec: activeCodec.nCodec,
            opuscodec: opuscodec,
            speexcodec: speexcodec,
            speexvbrcodec: speexvbrcodec
        )
    }

    func applyCodecAction(_ action: AudioCodecAction, codecModel: AudioCodecModel) {
        var codec = channel.audiocodec
        switch action {
        case .useNoAudio:
            codec.nCodec = NO_CODEC
        case .useOPUS:
            var opuscodec = newOpusCodec()
            codecModel.saveOPUSCodec(to: &opuscodec)
            TeamTalkAudioCodec.setOpusCodec(opuscodec, on: &codec)
        case .useSpeex:
            var speexcodec = newSpeexCodec()
            codecModel.saveSpeexCodec(to: &speexcodec)
            TeamTalkAudioCodec.setSpeexCodec(speexcodec, on: &codec)
        case .useSpeexVBR:
            var speexvbrcodec = newSpeexVBRCodec()
            codecModel.saveSpeexVBRCodec(to: &speexvbrcodec)
            TeamTalkAudioCodec.setSpeexVBRCodec(speexvbrcodec, on: &codec)
        }
        editedCodec = codec
        refreshCodecDescription(codec)
    }

    private func matchesOriginal(_ current: Channel) -> Bool {
        let fields: [TeamTalkChannelStringProperty] = [.name, .topic, .password, .operatorPassword]
        guard current.nChannelID == channel.nChannelID, current.nParentID == channel.nParentID,
              current.uChannelType == channel.uChannelType, current.bPassword == channel.bPassword,
              current.nMaxUsers == channel.nMaxUsers, current.nDiskQuota == channel.nDiskQuota,
              fields.allSatisfy({ TeamTalkString.channel($0, from: current) == TeamTalkString.channel($0, from: channel) }),
              sameBytes(current.transmitUsers, channel.transmitUsers),
              editedCodec == nil || sameBytes(current.audiocodec, channel.audiocodec) else {
            errorMessage = String(localized: "The channel has changed. Reopen it before making changes.")
            return false
        }
        return true
    }

    private func sameBytes<T>(_ lhs: T, _ rhs: T) -> Bool {
        withUnsafeBytes(of: lhs) { left in
            withUnsafeBytes(of: rhs) { right in left.elementsEqual(right) }
        }
    }

    func editedChannel(from current: Channel, canModify: Bool) -> Channel? {
        guard !isExistingChannel || matchesOriginal(current) else { return nil }
        var updated = current
        let canRename = !isRoot && (canModify || channel.uChannelType & CHANNEL_PERMANENT.rawValue == 0)
        let name = nameText.trimmingCharacters(in: .whitespacesAndNewlines)
        if canRename && (name.isEmpty || name.contains("/")) {
            errorMessage = String(localized: "Enter a channel name without slashes.")
            return nil
        }
        var fields = [name, topicText]
        if !isExistingChannel || changePassword { fields.append(passwordText) }
        if !isExistingChannel || changeOperatorPassword { fields.append(operatorPasswordText) }
        guard fields.allSatisfy({
            $0.utf8.count < TT_STRLEN && !$0.utf8.contains(0)
        }) else {
            errorMessage = String(localized: "Channel text fields must be shorter than 512 UTF-8 bytes and contain no null characters.")
            return nil
        }
        if canRename && nameText != originalName {
            TeamTalkString.setChannel(.name, on: &updated, to: name)
        }
        TeamTalkString.setChannel(.topic, on: &updated, to: topicText)
        if !isExistingChannel || changePassword {
            TeamTalkString.setChannel(.password, on: &updated, to: passwordText)
        } else if passwordProtected && TeamTalkString.channel(.password, from: current).isEmpty {
            errorMessage = String(localized: "The existing channel password is unavailable. Set a password before saving.")
            return nil
        }
        if !isExistingChannel || changeOperatorPassword {
            TeamTalkString.setChannel(.operatorPassword, on: &updated, to: operatorPasswordText)
        }
        if isExistingChannel && canModify {
            guard let capacity = Int32(maxUsersText), capacity >= 0,
                  let quota = Int64(diskQuotaText), quota >= 0 else {
                errorMessage = String(localized: "Enter nonnegative whole numbers for channel capacity and file quota.")
                return nil
            }
            updated.nMaxUsers = capacity
            updated.nDiskQuota = quota
        }
        if !isExistingChannel || canModify, let editedCodec {
            updated.audiocodec = editedCodec
        }
        if canModify && !isRoot {
            updateChannelType(&updated, flag: CHANNEL_PERMANENT.rawValue, enabled: isPermanent)
            if !isExistingChannel {
                updateChannelType(&updated, flag: CHANNEL_HIDDEN.rawValue, enabled: isHidden)
            }
        }
        updateChannelType(&updated, flag: CHANNEL_SOLO_TRANSMIT.rawValue, enabled: hasNoInterruptions)
        updateChannelType(&updated, flag: CHANNEL_NO_VOICEACTIVATION.rawValue, enabled: hasNoVoiceActivation)
        updateChannelType(&updated, flag: CHANNEL_NO_RECORDING.rawValue, enabled: hasNoAudioRecording)
        updateChannelType(&updated, flag: CHANNEL_OPERATOR_RECVONLY.rawValue, enabled: operatorReceiveOnly)
        updateChannelType(&updated, flag: CHANNEL_CLASSROOM.rawValue, enabled: isClassroom)
        if isClassroom && !TeamTalkChannelPermissions.setStreams(classroomStreams,
                                                                 for: TeamTalkChannelPermissions.everyone,
                                                                 in: &updated) {
            errorMessage = String(localized: "The channel transmission list is full.")
            return nil
        }
        return updated
    }

    private func updateChannelType(_ channel: inout Channel, flag: UInt32, enabled: Bool) {
        if enabled {
            channel.uChannelType |= flag
        } else {
            channel.uChannelType &= ~flag
        }
    }

    static func codecDescription(for codec: AudioCodec) -> String {
        switch codec.nCodec {
        case OPUS_CODEC:
            let opus = TeamTalkAudioCodec.opusCodec(from: codec)
            let chans = opus.nChannels > 1 ? String(localized: "Stereo", comment: "create channel") : String(localized: "Mono", comment: "create channel")
            return "OPUS \(opus.nSampleRate / 1000) kHz \(opus.nBitRate / 1000) kbit/s " + chans
        case SPEEX_CODEC:
            let speex = TeamTalkAudioCodec.speexCodec(from: codec)
            return "Speex " + bandmodeString(speex.nBandmode)
        case SPEEX_VBR_CODEC:
            let speexvbr = TeamTalkAudioCodec.speexVBRCodec(from: codec)
            return "Speex VBR " + bandmodeString(speexvbr.nBandmode)
        case NO_CODEC:
            fallthrough
        default:
            return String(localized: "No Audio", comment: "create channel")
        }
    }

    private static func bandmodeString(_ bandmode: INT32) -> String {
        switch bandmode {
        case 2:
            return String(localized: "32 KHz", comment: "create channel")
        case 1:
            return String(localized: "16 KHz", comment: "create channel")
        default:
            return String(localized: "8 KHz", comment: "create channel")
        }
    }
}

extension ChannelDetailModel: Identifiable {
    var id: ObjectIdentifier { ObjectIdentifier(self) }
}

extension ChannelDetailModel: TeamTalkEvent {
    func handleTTMessage(_ m: TTMessage) {
        switch m.nClientEvent {
        case CLIENTEVENT_CMD_SUCCESS where busy && m.nSource == cmdid:
            cmdid = 0
            shouldDismiss = true
        case CLIENTEVENT_CMD_ERROR where busy && m.nSource == cmdid:
            cmdid = 0
            errorMessage = TeamTalkString.clientError(TeamTalkMessagePayload.clientError(from: m))
        case CLIENTEVENT_CMD_CHANNEL_REMOVE:
            let id = TeamTalkMessagePayload.channel(from: m).nChannelID
            if id == (isExistingChannel ? channel.nChannelID : channel.nParentID) { shouldDismiss = true }
        case CLIENTEVENT_CMD_CHANNEL_UPDATE, CLIENTEVENT_CMD_USER_JOINED, CLIENTEVENT_CMD_USER_LEFT:
            objectWillChange.send()
        case CLIENTEVENT_CON_LOST, CLIENTEVENT_CMD_MYSELF_LOGGEDOUT, CLIENTEVENT_CMD_MYSELF_KICKED:
            if m.nClientEvent == CLIENTEVENT_CMD_MYSELF_KICKED && m.nSource != 0 { return }
            shouldDismiss = true
        default:
            break
        }
    }
}
