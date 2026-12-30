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

final class UserDetailModel: ObservableObject {

    struct SubscriptionRow: Identifiable {
        let title: String
        let type: Subscription

        var id: Subscription.RawValue {
            type.rawValue
        }
    }

    let userid: INT32
    let displayName: String
    let subscriptionRows: [SubscriptionRow]

    let clientName: String
    @Published var usernameText: String
    @Published var voiceVolume: Double
    @Published var mediaVolume: Double
    @Published var isVoiceMuted: Bool
    @Published var isMediaMuted: Bool
    @Published private var subscriptions: Subscriptions
    @Published private var pending = [UInt32: (commandID: Int32, enabled: Bool)]()
    @Published var errorMessage: String?
    private let changeSubscription: (Int32, UInt32, Bool) -> Int32

    init(user: User, changeSubscription: @escaping (Int32, UInt32, Bool) -> Int32 = { userID, mask, enabled in
        let client = TeamTalkClient.shared
        return enabled ? client.subscribe(userID: userID, subscriptions: mask)
                       : client.unsubscribe(userID: userID, subscriptions: mask)
    }) {
        userid = user.nUserID
        self.changeSubscription = changeSubscription
        displayName = getDisplayName(user)
        clientName = TeamTalkString.user(.clientName, from: user)
        usernameText = TeamTalkString.user(.username, from: user)
        voiceVolume = Double(refVolumeToPercent(Int(user.nVolumeVoice)))
        mediaVolume = Double(refVolumeToPercent(Int(user.nVolumeMediaFile)))
        isVoiceMuted = (user.uUserState & USERSTATE_MUTE_VOICE.rawValue) != 0
        isMediaMuted = (user.uUserState & USERSTATE_MUTE_MEDIAFILE.rawValue) != 0
        subscriptions = user.uLocalSubscriptions
        subscriptionRows = [
            SubscriptionRow(title: String(localized: "User Messages", comment: "user detail"), type: SUBSCRIBE_USER_MSG),
            SubscriptionRow(title: String(localized: "Channel Messages", comment: "user detail"), type: SUBSCRIBE_CHANNEL_MSG),
            SubscriptionRow(title: String(localized: "Broadcast Messages", comment: "user detail"), type: SUBSCRIBE_BROADCAST_MSG),
            SubscriptionRow(title: String(localized: "Voice", comment: "user detail"), type: SUBSCRIBE_VOICE),
            SubscriptionRow(title: String(localized: "WebCam", comment: "user detail"), type: SUBSCRIBE_VIDEOCAPTURE),
            SubscriptionRow(title: String(localized: "Media File", comment: "user detail"), type: SUBSCRIBE_MEDIAFILE),
            SubscriptionRow(title: String(localized: "Desktop", comment: "user detail"), type: SUBSCRIBE_DESKTOP)
        ]
    }

    func isSubscribed(to subscription: Subscription) -> Bool {
        pending[subscription.rawValue]?.enabled ?? (subscriptions & subscription.rawValue != 0)
    }

    func isPending(_ subscription: Subscription) -> Bool {
        pending[subscription.rawValue] != nil
    }

    var isScreenSharingMuted: Bool {
        !isSubscribed(to: SUBSCRIBE_DESKTOP)
    }

    func muteScreenSharing(_ muted: Bool) {
        setSubscription(SUBSCRIBE_DESKTOP, enabled: !muted)
    }

    func voiceVolumeChanged(_ value: Double) {
        voiceVolume = value
        TeamTalkClient.shared.setUserVolume(userID: userid, stream: STREAMTYPE_VOICE, volume: INT32(refVolume(value)))
        TeamTalkClient.shared.pump(CLIENTEVENT_USER_STATECHANGE, source: userid)
    }

    func mediaVolumeChanged(_ value: Double) {
        mediaVolume = value
        TeamTalkClient.shared.setUserVolume(userID: userid, stream: STREAMTYPE_MEDIAFILE_AUDIO, volume: INT32(refVolume(value)))
        TeamTalkClient.shared.pump(CLIENTEVENT_USER_STATECHANGE, source: userid)
    }

    func muteVoice(_ muted: Bool) {
        isVoiceMuted = muted
        TeamTalkClient.shared.setUserMute(userID: userid, stream: STREAMTYPE_VOICE, muted: muted)
        TeamTalkClient.shared.pump(CLIENTEVENT_USER_STATECHANGE, source: userid)
    }

    func muteMediaStream(_ muted: Bool) {
        isMediaMuted = muted
        TeamTalkClient.shared.setUserMute(userID: userid, stream: STREAMTYPE_MEDIAFILE_AUDIO, muted: muted)
        TeamTalkClient.shared.pump(CLIENTEVENT_USER_STATECHANGE, source: userid)
    }

    func setSubscription(_ subscription: Subscription, enabled: Bool) {
        guard !isPending(subscription), isSubscribed(to: subscription) != enabled else { return }
        let commandID = changeSubscription(userid, subscription.rawValue, enabled)
        guard commandID > 0 else {
            errorMessage = String(localized: "Could not send command.")
            return
        }
        pending[subscription.rawValue] = (commandID, enabled)
    }
}

extension UserDetailModel: TeamTalkEvent {
    func handleTTMessage(_ m: TTMessage) {
        switch m.nClientEvent {
        case CLIENTEVENT_CMD_USER_UPDATE, CLIENTEVENT_CMD_USER_JOINED:
            let user = TeamTalkMessagePayload.user(from: m)
            if user.nUserID == userid { subscriptions = user.uLocalSubscriptions }
        case CLIENTEVENT_CMD_SUCCESS, CLIENTEVENT_CMD_ERROR:
            guard let request = pending.first(where: { $0.value.commandID == m.nSource }) else { return }
            pending.removeValue(forKey: request.key)
            if m.nClientEvent == CLIENTEVENT_CMD_ERROR {
                let message = localizedClientError(m)
                errorMessage = message.isEmpty ? String(localized: "Could not send command.") : message
            }
        default:
            break
        }
    }
}
