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
import AVFoundation
import TeamTalkKit

/// Microphone gain from preferences, applied through the TeamTalk audio
/// preprocessor since an active preprocessor overrides the input gain level
func applyMicrophoneGain() {
    var ap = TeamTalkAudioPreprocessor.makeTeamTalkPreprocessor()
    let defaults = UserDefaults.standard
    if defaults.object(forKey: PREF_MICROPHONE_GAIN) != nil {
        ap.ttpreprocessor.nGainLevel = INT32(refVolume(Double(defaults.integer(forKey: PREF_MICROPHONE_GAIN))))
    }
    _ = TeamTalkClient.shared.setSoundInputPreprocess(&ap)
}

func refVolume(_ percent: Double) -> Int {
    //82.832*EXP(0.0508*x) - 50
    if percent == 0 {
        return 0
    }
    
    let d = 82.832 * exp(0.0508 * percent) - 50
    return Int(d)
}

func refVolumeToPercent(_ volume: Int) -> Int {
    if(volume == 0) {
        return 0
    }
    
    let d = (Double(volume) + 50.0) / 82.832
    let d1 = (log(d) / 0.0508) + 0.5
    return Int(d1)
}

enum Sounds : Int {
    case tx_ON = 1,
         tx_OFF = 2,
         chan_MSG = 3,
         broadcast_MSG = 4,
         user_MSG = 5,
         srv_LOST = 6,
         joined_CHAN = 7,
         left_CHAN = 8,
         voxtriggered_ON = 9,
         voxtriggered_OFF = 10,
         transmit_ON = 11,
         transmit_OFF = 12,
         logged_IN = 13,
         logged_OUT = 14
}

var player : AVAudioPlayer?

func getSoundFile(_ s: Sounds) -> String? {
    
    let settings = UserDefaults.standard
    
    switch s {
    case .tx_ON:
        if settings.object(forKey: PREF_SNDEVENT_VOICETX) == nil ||
           settings.bool(forKey: PREF_SNDEVENT_VOICETX) {
            return "on"
        }
    case .tx_OFF:
        if settings.object(forKey: PREF_SNDEVENT_VOICETX) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_VOICETX) {
                return "off"
        }
    case .chan_MSG:
        if settings.object(forKey: PREF_SNDEVENT_CHANMSG) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_CHANMSG) {
                return "channel_message"
        }
    case .user_MSG:
        if settings.object(forKey: PREF_SNDEVENT_USERMSG) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_USERMSG) {
                return "user_message"
        }
    case .broadcast_MSG:
        if settings.object(forKey: PREF_SNDEVENT_BCASTMSG) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_BCASTMSG) {
            return "broadcast_message"
        }
    case .srv_LOST:
        if settings.object(forKey: PREF_SNDEVENT_SERVERLOST) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_SERVERLOST) {
                return "serverlost"
        }
    case .joined_CHAN:
        if settings.object(forKey: PREF_SNDEVENT_JOINEDCHAN) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_JOINEDCHAN) {
                return "newuser"
        }
    case .left_CHAN:
        if settings.object(forKey: PREF_SNDEVENT_LEFTCHAN) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_LEFTCHAN) {
                return "removeuser"
        }
    case .voxtriggered_ON :
        if settings.object(forKey: PREF_SNDEVENT_VOXTRIGGER) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_VOXTRIGGER) {
            return "voiceact_on"
        }
    case .voxtriggered_OFF :
        if settings.object(forKey: PREF_SNDEVENT_VOXTRIGGER) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_VOXTRIGGER) {
            return "voiceact_off"
        }
    case .transmit_ON :
        if settings.object(forKey: PREF_SNDEVENT_TRANSMITREADY) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_TRANSMITREADY) {
            return "txqueue_start"
        }
    case .transmit_OFF :
        if settings.object(forKey: PREF_SNDEVENT_TRANSMITREADY) == nil ||
            settings.bool(forKey: PREF_SNDEVENT_TRANSMITREADY) {
            return "txqueue_stop"
        }
    case .logged_IN :
        if settings.object(forKey: PREF_SNDEVENT_LOGGEDIN) != nil &&
            settings.bool(forKey: PREF_SNDEVENT_LOGGEDIN) {
            return "logged_on"
        }
    case .logged_OUT :
        if settings.object(forKey: PREF_SNDEVENT_LOGGEDOUT) != nil &&
            settings.bool(forKey: PREF_SNDEVENT_LOGGEDOUT) {
            return "logged_off"
        }
    }

    return nil
}

func getAudioPortDataSource(descr: AVAudioSessionPortDescription) -> NSNumber? {
    let defaults = UserDefaults.standard
    let prefname = PREF_SNDINPUT_PORT + "_" + descr.uid
    if let id = defaults.object(forKey: prefname) as? NSNumber {
        return id
    }
    return nil
}

func setAudioPortDataSource(descr: AVAudioSessionPortDescription, dsrc: AVAudioSessionDataSourceDescription) {
    let defaults = UserDefaults.standard
    let prefname = PREF_SNDINPUT_PORT + "_" + descr.uid
    defaults.set(dsrc.dataSourceID, forKey: prefname)
}

func removeAudioPortDataSource(descr: AVAudioSessionPortDescription) {
    let defaults = UserDefaults.standard
    let prefname = PREF_SNDINPUT_PORT + "_" + descr.uid
    defaults.removeObject(forKey: prefname)
}

func closeSoundDevices() {
    TeamTalkClient.shared.closeSoundDevices()
}

enum SoundDeviceRefresh {
    case idle, interrupted, activate, restart

    func updating(with notification: Notification) -> Self {
        let info = notification.userInfo
        switch notification.name {
        case AVAudioSession.routeChangeNotification:
            guard self == .idle, let raw = info?[AVAudioSessionRouteChangeReasonKey] as? UInt,
                  let reason = AVAudioSession.RouteChangeReason(rawValue: raw) else { return self }
            switch reason {
            case .oldDeviceUnavailable, .newDeviceAvailable, .routeConfigurationChange,
                 .wakeFromSleep, .noSuitableRouteForCategory:
                return .activate
            default:
                return self
            }
        case AVAudioSession.interruptionNotification:
            guard let raw = info?[AVAudioSessionInterruptionTypeKey] as? UInt,
                  let type = AVAudioSession.InterruptionType(rawValue: raw) else { return self }
            if type == .began {
                if #available(iOS 17.0, *),
                   let reason = info?[AVAudioSessionInterruptionReasonKey] as? UInt,
                   reason == AVAudioSession.InterruptionReason.routeDisconnected.rawValue {
                    return self == .interrupted ? self : .restart
                }
                return .interrupted
            }
            let options = AVAudioSession.InterruptionOptions(rawValue: info?[AVAudioSessionInterruptionOptionKey] as? UInt ?? 0)
            return options.contains(.shouldResume) ? .restart : .idle
        case AVAudioSession.mediaServicesWereResetNotification:
            return self == .interrupted ? self : .restart
        default:
            return self
        }
    }
}

private var sharingAppAudio = false

func setSharingAppAudio(_ enabled: Bool) throws {
    guard enabled != sharingAppAudio else { return }
    sharingAppAudio = enabled
    let session = AVAudioSession.sharedInstance()
    var options = session.categoryOptions
    if enabled || !UserDefaults.standard.bool(forKey: PREF_HEADSET_TXTOGGLE) {
        options.insert(.mixWithOthers)
    } else {
        options.remove(.mixWithOthers)
    }
    if session.categoryOptions != options {
        try session.setCategory(.playAndRecord, mode: session.mode, options: options)
    }
}

@discardableResult
func setupSoundDevices(restart: Bool = true) -> Bool {
    let session = AVAudioSession.sharedInstance()
    let defaults = UserDefaults.standard
    let preprocess = defaults.bool(forKey: PREF_VOICEPROCESSINGIO)
    do {
        if restart {
            var options: AVAudioSession.CategoryOptions
            if defaults.bool(forKey: PREF_SPEAKER_OUTPUT) {
                options = [.defaultToSpeaker]
            } else {
                options = [.allowAirPlay, .allowBluetoothA2DP]
                if !defaults.bool(forKey: PREF_BLUETOOTH_A2DP) {
                    #if compiler(>=6.2)
                    options.insert(.allowBluetoothHFP)
                    if #available(iOS 26.0, *), !preprocess {
                        options.insert(.bluetoothHighQualityRecording)
                    }
                    #else
                    options.insert(.allowBluetooth)
                    #endif
                }
            }
            if !defaults.bool(forKey: PREF_HEADSET_TXTOGGLE) || sharingAppAudio {
                options.insert(.mixWithOthers)
            }
            try session.setCategory(.playAndRecord, mode: preprocess ? .voiceChat : .default, options: options)
            if #available(iOS 17.0, *) {
                try? session.setPrefersInterruptionOnRouteDisconnect(false)
            }
        }
        try session.setActive(true)
    } catch {
        print("Failed to activate audio session: \(error)")
        return false
    }

    guard !session.currentRoute.outputs.isEmpty else { return false }
    if restart {
        closeSoundDevices()
    }

    let client = TeamTalkClient.shared
    let sndid = preprocess ? TeamTalkSoundDeviceID.voiceProcessingIO : TeamTalkSoundDeviceID.remoteIO
    let flags = client.flags
    let inputReady = flags.contains(.soundInputReady) || client.initSoundInputDevice(id: sndid)
    let outputReady = flags.rawValue & CLIENT_SNDOUTPUT_READY.rawValue != 0 || client.initSoundOutputDevice(id: sndid)

    for input in session.availableInputs ?? [] {
        guard let id = getAudioPortDataSource(descr: input),
              let source = input.dataSources?.first(where: { $0.dataSourceID == id }) else { continue }
        if !preprocess, source.supportedPolarPatterns?.contains(.stereo) == true,
           source.preferredPolarPattern != .stereo {
            try? source.setPreferredPolarPattern(.stereo)
        }
        if input.preferredDataSource?.dataSourceID != id {
            try? input.setPreferredDataSource(source)
        }
    }
    return inputReady && outputReady
}

func playSound(_ s: Sounds) {
    
    let filename = getSoundFile(s)
    
    if filename == nil {
        return
    }
    
    if let resPath = Bundle.main.path(forResource: filename, ofType: "mp3") {
        
        let url = URL(fileURLWithPath: resPath)
        
        do {
            player = try AVAudioPlayer(contentsOf: url)
            player!.prepareToPlay()
            player!.play()
        }
        catch {
            print("Failed to play")
        }
    }
}
