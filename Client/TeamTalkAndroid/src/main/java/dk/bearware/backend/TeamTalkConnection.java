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

package dk.bearware.backend;

import dk.bearware.TeamTalkBase;
import android.content.ComponentName;
import android.content.ServiceConnection;
import android.os.IBinder;
import android.os.Looper;
import android.util.Log;

public class TeamTalkConnection implements ServiceConnection {
    
    public String TAG = "bearware";
    
    TeamTalkConnectionListener ttlistener;
    TeamTalkService ttservice;
    // TeamTalkService initialized by onServiceConnected()
    Object waitService = new Object(); // sync object for 'ttservice'

    public TeamTalkConnection(TeamTalkConnectionListener listener) {
        ttlistener = listener;
    }
    
    @Override
    public void onServiceConnected(ComponentName className, IBinder service) {
        // We've bound to LocalService, cast the IBinder and get LocalService instance
        TeamTalkService.LocalBinder binder = (TeamTalkService.LocalBinder) service;

        synchronized (waitService) {
            ttservice = binder.getService();
            bound = true;
            waitService.notifyAll();
        }

        String s = "TeamTalk instance 0x" +
                Integer.toHexString(ttservice.getTTInstance().hashCode() & 0xFFFFFFFF) +
                " running v. " + TeamTalkBase.getVersion() + " connected";
        Log.i(TAG, s);

        ttlistener.onServiceConnected(ttservice);
    }

    @Override
    public void onServiceDisconnected(ComponentName arg0) {
        TeamTalkService disconnectedService;
        synchronized (waitService) {
            disconnectedService = ttservice;
            ttservice = null;
            bound = false;
        }

        if (disconnectedService != null) {
            ttlistener.onServiceDisconnected(disconnectedService);

            String s = "TeamTalk instance 0x" +
                Integer.toHexString(disconnectedService.getTTInstance().hashCode() & 0xFFFFFFFF) +
                " disconnected";
            Log.i(TAG, s);
        }
    }

    public TeamTalkService getService() {
        synchronized (waitService) {
            if (ttservice == null) {
                if (Looper.myLooper() == Looper.getMainLooper()) {
                    Log.w(TAG, "getService() called on main thread while service is not connected");
                    return null;
                }
                try {
                    waitService.wait();
                } catch (InterruptedException e) {
                    throw new RuntimeException(e);
                }
            }
            return ttservice;
        }
    }

    public TeamTalkBase getClient() {
        TeamTalkService service = getService();
        return (service != null) ? service.getTTInstance() : null;
    }

    volatile boolean bound = false;
    public void setBound(boolean bound) {
        synchronized (waitService) {
            this.bound = bound;
            if (!bound) {
                ttservice = null;
            }
        }
    }
    public boolean isBound() {
        synchronized (waitService) {
            return bound && (ttservice != null);
        }
    }
}
