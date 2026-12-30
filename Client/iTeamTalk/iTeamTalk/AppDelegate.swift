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

import UIKit
import TeamTalkKit

class AppDelegate: UIResponder, UIApplicationDelegate {

    func application(_ application: UIApplication, didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?) -> Bool {
        TeamTalkClient.shared.start(licenseName: REGISTRATION_NAME, licenseKey: REGISTRATION_KEY)

        if let settings = Bundle.main.url(forResource: "Settings", withExtension: "bundle"),
           let data = try? Data(contentsOf: settings.appendingPathComponent("Root.plist")),
           let root = try? PropertyListSerialization.propertyList(from: data, format: nil) as? [String: Any],
           let preferences = root["PreferenceSpecifiers"] as? [[String: Any]] {
            var defaults = [String: Any]()
            for preference in preferences {
                if let key = preference["Key"] as? String, let value = preference["DefaultValue"] {
                    defaults[key] = value
                }
            }
            UserDefaults.standard.register(defaults: defaults)
        }

        TeamTalkClient.touchLinkerSymbolsForTests()
        
        return true
    }

    func applicationWillTerminate(_ application: UIApplication) {
        // Called when the application is about to terminate. Save data if appropriate. See also applicationDidEnterBackground:.
        TeamTalkClient.shared.close()
    }

    // Forward remote control events (headset buttons) via NotificationCenter
    // so that non-UIKit code can respond to them.
    override func remoteControlReceived(with event: UIEvent?) {
        NotificationCenter.default.post(name: .iTeamTalkRemoteControl, object: event)
    }
}
