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
import android.util.SparseArray;
import android.widget.Toast;

import java.util.ArrayList;
import java.util.List;

import dk.bearware.BanType;
import dk.bearware.ClientErrorMsg;
import dk.bearware.TeamTalkBase;
import dk.bearware.User;
import dk.bearware.backend.TeamTalkService;
import dk.bearware.events.ClientEventListener;

/**
 * Kick and ban users from a channel or from the server, with a
 * confirmation dialog, a choice of ban type (IP address or username,
 * like the Qt client) and a spoken result.
 */
public class KickBanHelper implements
        ClientEventListener.OnCmdSuccessListener,
        ClientEventListener.OnCmdErrorListener {

    private final Context context;
    private TeamTalkService service;

    // command ID -> message shown (and read by TalkBack) on success or failure
    private final SparseArray<String> successMessages = new SparseArray<>();
    private final SparseArray<String> errorMessages = new SparseArray<>();

    public KickBanHelper(Context context) {
        this.context = context;
    }

    public void setTeamTalkService(TeamTalkService service) {
        if (this.service != null)
            this.service.getEventHandler().unregisterListener(this);
        this.service = service;
        successMessages.clear();
        errorMessages.clear();
        if (service != null) {
            service.getEventHandler().registerOnCmdSuccess(this, true);
            service.getEventHandler().registerOnCmdError(this, true);
        }
    }

    private TeamTalkBase getClient() {
        return service.getTTInstance();
    }

    /** Kick user from channel 'channelId', or from the server if 'channelId' is 0. */
    public void confirmKick(User user, int channelId) {
        AlertDialog.Builder alert = new AlertDialog.Builder(context);
        alert.setTitle(channelId == 0 ? R.string.action_kicksrv : R.string.action_kickchan);
        alert.setMessage(context.getString(R.string.kick_confirmation, user.szNickname));
        alert.setPositiveButton(android.R.string.yes, (dialog, which) -> kick(user, channelId));
        alert.setNegativeButton(android.R.string.no, null);
        alert.show();
    }

    /** Ban and kick user from channel 'channelId', or from the server if 'channelId' is 0. */
    public void confirmBan(User user, int channelId) {
        List<String> choices = new ArrayList<>();
        List<Integer> banTypes = new ArrayList<>();
        choices.add(user.szIPAddress.isEmpty() ? context.getString(R.string.ban_type_ipaddr) :
                    context.getString(R.string.ban_type_ipaddr_value, user.szIPAddress));
        banTypes.add(BanType.BANTYPE_IPADDR);
        // anonymous users have no username to ban
        if (!user.szUsername.isEmpty()) {
            choices.add(context.getString(R.string.ban_type_username_value, user.szUsername));
            banTypes.add(BanType.BANTYPE_USERNAME);
        }

        final int[] selected = {0};
        AlertDialog.Builder alert = new AlertDialog.Builder(context);
        alert.setTitle(context.getString(channelId == 0 ? R.string.ban_server_title : R.string.ban_channel_title,
                                         user.szNickname));
        alert.setSingleChoiceItems(choices.toArray(new String[0]), selected[0],
                                   (dialog, which) -> selected[0] = which);
        alert.setPositiveButton(R.string.action_ban, (dialog, which) -> ban(user, channelId, banTypes.get(selected[0])));
        alert.setNegativeButton(android.R.string.cancel, null);
        alert.show();
    }

    private void kick(User user, int channelId) {
        int cmdid = getClient().doKickUser(user.nUserID, channelId);
        track(cmdid,
              context.getString(channelId == 0 ? R.string.kicked_from_server : R.string.kicked_from_channel, user.szNickname),
              context.getString(R.string.err_kick_user, user.szNickname));
    }

    private void ban(User user, int channelId, int banType) {
        if (channelId != 0)
            banType |= BanType.BANTYPE_CHANNEL;
        // ban first since the user will otherwise have disappeared
        int cmdid = getClient().doBanUserEx(user.nUserID, banType);
        track(cmdid,
              context.getString(channelId == 0 ? R.string.banned_from_server : R.string.banned_from_channel, user.szNickname),
              context.getString(R.string.err_ban_user, user.szNickname));
        if (cmdid > 0)
            getClient().doKickUser(user.nUserID, channelId);
    }

    private void track(int cmdid, String success, String error) {
        if (cmdid > 0) {
            successMessages.put(cmdid, success);
            errorMessages.put(cmdid, error);
        } else {
            announce(error);
        }
    }

    // Toasts are read aloud by TalkBack
    private void announce(String message) {
        Toast.makeText(context, message, Toast.LENGTH_LONG).show();
    }

    @Override
    public void onCmdSuccess(int cmdId) {
        String message = successMessages.get(cmdId);
        if (message != null) {
            successMessages.remove(cmdId);
            errorMessages.remove(cmdId);
            announce(message);
        }
    }

    @Override
    public void onCmdError(int cmdId, ClientErrorMsg errmsg) {
        // TeamTalkService already shows the server's error message
        String message = errorMessages.get(cmdId);
        if (message != null) {
            successMessages.remove(cmdId);
            errorMessages.remove(cmdId);
            announce(message);
        }
    }
}
