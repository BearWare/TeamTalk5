/*
 * Copyright (c) 2005-2026, BearWare.dk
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
import android.text.TextUtils;
import android.widget.Toast;

import java.util.ArrayList;
import java.util.List;

import dk.bearware.BanType;
import dk.bearware.BannedUser;
import dk.bearware.Channel;
import dk.bearware.ClientErrorMsg;
import dk.bearware.backend.TeamTalkService;
import dk.bearware.events.ClientEventListener;

/**
 * Lists the bans of one channel and lets an operator or administrator lift
 * them, like "Banned Users" for a channel in the desktop client.
 */
class ChannelBansHelper implements
        ClientEventListener.OnCmdBannedUserListener,
        ClientEventListener.OnCmdSuccessListener,
        ClientEventListener.OnCmdErrorListener {

    private final Context context;
    private TeamTalkService service;

    private int listCmdId = 0;
    private Channel listChannel;
    private final List<BannedUser> bans = new ArrayList<>();
    private final List<Integer> unbanCmds = new ArrayList<>();
    private int unbanOk = 0, unbanFailed = 0;

    ChannelBansHelper(Context context) {
        this.context = context;
    }

    void setTeamTalkService(TeamTalkService service) {
        if (this.service != null)
            this.service.getEventHandler().unregisterListener(this);
        this.service = service;
        if (service != null) {
            service.getEventHandler().registerOnCmdBannedUser(this, true);
            service.getEventHandler().registerOnCmdSuccess(this, true);
            service.getEventHandler().registerOnCmdError(this, true);
        }
    }

    /** Ask the server for the bans of a channel. The list is shown when it arrives. */
    void showBans(Channel channel) {
        if (service == null)
            return;
        bans.clear();
        listChannel = channel;
        listCmdId = service.getTTInstance().doListBans(channel.nChannelID, 0, 1000);
        if (listCmdId <= 0)
            Toast.makeText(context, R.string.err_list_channel_bans, Toast.LENGTH_LONG).show();
    }

    @Override
    public void onCmdBannedUser(BannedUser banneduser) {
        if (listCmdId > 0)
            bans.add(banneduser);
    }

    @Override
    public void onCmdSuccess(int cmdId) {
        if (cmdId == listCmdId) {
            listCmdId = 0;
            showList();
        }
        else if (unbanCmds.remove((Integer) cmdId)) {
            unbanOk++;
            reportUnbans();
        }
    }

    @Override
    public void onCmdError(int cmdId, ClientErrorMsg errmsg) {
        if (cmdId == listCmdId) {
            listCmdId = 0;
            Toast.makeText(context, R.string.err_list_channel_bans, Toast.LENGTH_LONG).show();
        }
        else if (unbanCmds.remove((Integer) cmdId)) {
            unbanFailed++;
            reportUnbans();
        }
    }

    private String describe(BannedUser ban) {
        List<String> parts = new ArrayList<>();
        if (!TextUtils.isEmpty(ban.szNickname))
            parts.add(ban.szNickname);
        if ((ban.uBanTypes & BanType.BANTYPE_USERNAME) != 0 && !TextUtils.isEmpty(ban.szUsername))
            parts.add(context.getString(R.string.channel_ban_username, ban.szUsername));
        if ((ban.uBanTypes & BanType.BANTYPE_IPADDR) != 0 && !TextUtils.isEmpty(ban.szIPAddress))
            parts.add(context.getString(R.string.channel_ban_ip, ban.szIPAddress));
        if (!TextUtils.isEmpty(ban.szBanTime))
            parts.add(ban.szBanTime);
        return TextUtils.join(", ", parts);
    }

    private void showList() {
        String title = context.getString(R.string.channel_bans_title, listChannel.szName.isEmpty() ? "/" : listChannel.szName);
        if (bans.isEmpty()) {
            new AlertDialog.Builder(context)
                .setTitle(title)
                .setMessage(R.string.channel_bans_none)
                .setPositiveButton(android.R.string.ok, null)
                .show();
            return;
        }
        final List<BannedUser> shown = new ArrayList<>(bans);
        String[] names = new String[shown.size()];
        boolean[] checked = new boolean[shown.size()];
        for (int i = 0; i < names.length; i++)
            names[i] = describe(shown.get(i));
        new AlertDialog.Builder(context)
            .setTitle(title)
            .setMultiChoiceItems(names, checked, (dialog, which, isChecked) -> checked[which] = isChecked)
            .setPositiveButton(R.string.action_unban_selected, (dialog, which) -> {
                unbanOk = unbanFailed = 0;
                for (int i = 0; i < checked.length; i++) {
                    if (!checked[i])
                        continue;
                    int cmdid = service.getTTInstance().doUnBanUserEx(shown.get(i));
                    if (cmdid > 0)
                        unbanCmds.add(cmdid);
                    else
                        unbanFailed++;
                }
                if (unbanCmds.isEmpty() && unbanFailed == 0)
                    Toast.makeText(context, R.string.channel_bans_none_selected, Toast.LENGTH_LONG).show();
                else
                    reportUnbans();
            })
            .setNegativeButton(android.R.string.cancel, null)
            .show();
    }

    private void reportUnbans() {
        if (!unbanCmds.isEmpty())
            return;
        if (unbanOk > 0)
            Toast.makeText(context, context.getResources().getQuantityString(R.plurals.channel_bans_lifted, unbanOk, unbanOk), Toast.LENGTH_LONG).show();
        if (unbanFailed > 0)
            Toast.makeText(context, context.getResources().getQuantityString(R.plurals.channel_bans_failed, unbanFailed, unbanFailed), Toast.LENGTH_LONG).show();
        unbanOk = unbanFailed = 0;
    }
}
