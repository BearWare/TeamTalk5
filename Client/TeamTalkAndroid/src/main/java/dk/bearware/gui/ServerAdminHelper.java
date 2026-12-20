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
package dk.bearware.gui;

import android.app.AlertDialog;
import android.content.Context;
import android.widget.Toast;

import dk.bearware.ClientErrorMsg;
import dk.bearware.UserAccount;
import dk.bearware.UserType;
import dk.bearware.backend.TeamTalkService;
import dk.bearware.events.ClientEventListener;

/**
 * Server administration commands started from the main menu, like the
 * Qt client's "Server > Save Configuration".
 */
class ServerAdminHelper implements
        ClientEventListener.OnCmdSuccessListener,
        ClientEventListener.OnCmdErrorListener {

    private final Context context;
    private TeamTalkService service;
    private int saveConfigCmdId;

    ServerAdminHelper(Context context) {
        this.context = context;
    }

    void setTeamTalkService(TeamTalkService service) {
        if (this.service != null)
            this.service.getEventHandler().unregisterListener(this);
        this.service = service;
        if (service != null) {
            service.getEventHandler().registerOnCmdSuccess(this, true);
            service.getEventHandler().registerOnCmdError(this, true);
        }
    }

    static boolean isAdmin(UserAccount account) {
        return (account.uUserType & UserType.USERTYPE_ADMIN) != UserType.USERTYPE_NONE;
    }

    void confirmSaveConfig() {
        new AlertDialog.Builder(context)
                .setTitle(R.string.action_save_server_config)
                .setMessage(R.string.save_server_config_confirmation)
                .setPositiveButton(android.R.string.yes, (dialog, which) -> saveConfig())
                .setNegativeButton(android.R.string.no, null)
                .show();
    }

    private void saveConfig() {
        if (service == null)
            return;
        saveConfigCmdId = service.getTTInstance().doSaveConfig();
        if (saveConfigCmdId <= 0) {
            saveConfigCmdId = 0;
            Toast.makeText(context, R.string.err_save_server_config, Toast.LENGTH_LONG).show();
        }
    }

    @Override
    public void onCmdSuccess(int cmdId) {
        if (cmdId == saveConfigCmdId) {
            saveConfigCmdId = 0;
            Toast.makeText(context, R.string.server_config_saved, Toast.LENGTH_LONG).show();
        }
    }

    @Override
    public void onCmdError(int cmdId, ClientErrorMsg errmsg) {
        // TeamTalkService already shows the server's error message
        if (cmdId == saveConfigCmdId) {
            saveConfigCmdId = 0;
            Toast.makeText(context, R.string.err_save_server_config, Toast.LENGTH_LONG).show();
        }
    }
}
