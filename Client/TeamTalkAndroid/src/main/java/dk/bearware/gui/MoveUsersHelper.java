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
import java.util.Comparator;
import java.util.List;
import java.util.Locale;

import dk.bearware.Channel;
import dk.bearware.ClientErrorMsg;
import dk.bearware.User;
import dk.bearware.UserAccount;
import dk.bearware.UserRight;
import dk.bearware.backend.TeamTalkService;
import dk.bearware.events.ClientEventListener;

/**
 * Move users between channels by picking the destination from a list,
 * like the Qt client's "Move Users" dialog (MoveUsersDlg). The result of
 * each move is shown as a Toast, which TalkBack reads aloud.
 */
class MoveUsersHelper implements
        ClientEventListener.OnCmdSuccessListener,
        ClientEventListener.OnCmdErrorListener {

    private final Context context;
    private TeamTalkService service;
    // command ID -> text to show when the move completes
    private final SparseArray<String[]> moveCmds = new SparseArray<>();

    MoveUsersHelper(Context context) {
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

    static boolean hasMoveRight(UserAccount account) {
        return (account.uUserRights & UserRight.USERRIGHT_MOVE_USERS) != UserRight.USERRIGHT_NONE;
    }

    private String getChannelName(Channel channel) {
        String path = service.getTTInstance().getChannelPath(channel.nChannelID);
        if (channel.nParentID == 0)
            return context.getString(R.string.move_root_channel, path == null ? "/" : path);
        return path == null || path.isEmpty() ? channel.szName : path;
    }

    private List<Channel> getSortedChannels(int excludeChannelId) {
        List<Channel> channels = new ArrayList<>();
        for (Channel chan : service.getChannels().values()) {
            if (chan.nChannelID != excludeChannelId)
                channels.add(chan);
        }
        channels.sort(Comparator.comparing(c -> getChannelName(c).toLowerCase(Locale.ROOT)));
        return channels;
    }

    /** Ask for the channel to move one user to. */
    void chooseChannel(User user) {
        if (service == null)
            return;
        List<Channel> channels = getSortedChannels(user.nChannelID);
        if (channels.isEmpty()) {
            Toast.makeText(context, R.string.move_no_channels, Toast.LENGTH_LONG).show();
            return;
        }
        String[] names = new String[channels.size()];
        for (int i = 0; i < names.length; i++)
            names[i] = getChannelName(channels.get(i));
        new AlertDialog.Builder(context)
                .setTitle(context.getString(R.string.move_user_title, user.szNickname))
                .setItems(names, (dialog, which) -> moveUser(user, channels.get(which)))
                .setNegativeButton(android.R.string.cancel, null)
                .show();
    }

    /** Ask which users to move into a channel. */
    void chooseUsers(Channel channel) {
        if (service == null)
            return;
        List<User> users = new ArrayList<>();
        for (User user : service.getUsers().values()) {
            if (user.nChannelID != channel.nChannelID)
                users.add(user);
        }
        if (users.isEmpty()) {
            Toast.makeText(context, R.string.move_no_users, Toast.LENGTH_LONG).show();
            return;
        }
        users.sort(Comparator.comparing(u -> u.szNickname.toLowerCase(Locale.ROOT)));
        String[] names = new String[users.size()];
        boolean[] checked = new boolean[users.size()];
        for (int i = 0; i < names.length; i++) {
            User user = users.get(i);
            Channel current = service.getChannels().get(user.nChannelID);
            names[i] = current == null ?
                    context.getString(R.string.move_user_item_nochannel, user.szNickname) :
                    context.getString(R.string.move_user_item, user.szNickname, getChannelName(current));
        }
        new AlertDialog.Builder(context)
                .setTitle(context.getString(R.string.move_users_here_title, getChannelName(channel)))
                .setMultiChoiceItems(names, checked, (dialog, which, isChecked) -> checked[which] = isChecked)
                .setPositiveButton(R.string.button_move, (dialog, which) -> {
                    int count = 0;
                    for (int i = 0; i < checked.length; i++) {
                        if (checked[i]) {
                            moveUser(users.get(i), channel);
                            count++;
                        }
                    }
                    if (count == 0)
                        Toast.makeText(context, R.string.move_no_users_selected, Toast.LENGTH_LONG).show();
                })
                .setNegativeButton(android.R.string.cancel, null)
                .show();
    }

    /** Move users picked with "Select For Move" and announce each result. */
    void moveUsers(List<Integer> userIds, Channel channel) {
        if (service == null)
            return;
        for (Integer userId : userIds) {
            User user = service.getUsers().get(userId);
            if (user != null) {
                moveUser(user, channel);
            } else {
                service.getTTInstance().doMoveUser(userId, channel.nChannelID);
            }
        }
    }

    /** Move one user straight to a channel, e.g. my own channel or the root channel. */
    void moveUserTo(User user, Channel channel) {
        if (service != null && channel != null)
            moveUser(user, channel);
    }

    /** The root channel of the server. */
    Channel getRootChannel() {
        if (service == null)
            return null;
        for (Channel chan : service.getChannels().values()) {
            if (chan.nParentID == 0)
                return chan;
        }
        return null;
    }

    private List<User> getUsersIn(Channel channel) {
        List<User> users = new ArrayList<>();
        for (User user : service.getUsers().values()) {
            if (user.nChannelID == channel.nChannelID)
                users.add(user);
        }
        return users;
    }

    /** Ask for a channel and move everyone in a channel there. */
    void chooseChannelForAll(Channel from) {
        if (service == null)
            return;
        if (getUsersIn(from).isEmpty()) {
            Toast.makeText(context, R.string.move_channel_empty, Toast.LENGTH_LONG).show();
            return;
        }
        List<Channel> channels = getSortedChannels(from.nChannelID);
        if (channels.isEmpty()) {
            Toast.makeText(context, R.string.move_no_channels, Toast.LENGTH_LONG).show();
            return;
        }
        String[] names = new String[channels.size()];
        for (int i = 0; i < names.length; i++)
            names[i] = getChannelName(channels.get(i));
        new AlertDialog.Builder(context)
                .setTitle(context.getString(R.string.move_all_title, getChannelName(from)))
                .setItems(names, (dialog, which) -> moveAll(from, channels.get(which)))
                .setNegativeButton(android.R.string.cancel, null)
                .show();
    }

    /** Move everyone in one channel to another channel. */
    void moveAll(Channel from, Channel to) {
        if (service == null || to == null)
            return;
        List<User> users = getUsersIn(from);
        if (users.isEmpty()) {
            Toast.makeText(context, R.string.move_channel_empty, Toast.LENGTH_LONG).show();
            return;
        }
        for (User user : users)
            moveUser(user, to);
    }

    private void moveUser(User user, Channel channel) {
        String channelName = getChannelName(channel);
        int cmdid = service.getTTInstance().doMoveUser(user.nUserID, channel.nChannelID);
        if (cmdid > 0) {
            moveCmds.put(cmdid, new String[] {user.szNickname, channelName});
        } else {
            Toast.makeText(context, context.getString(R.string.err_move_user, user.szNickname),
                    Toast.LENGTH_LONG).show();
        }
    }

    @Override
    public void onCmdSuccess(int cmdId) {
        String[] move = moveCmds.get(cmdId);
        if (move != null) {
            moveCmds.remove(cmdId);
            Toast.makeText(context, context.getString(R.string.user_moved, move[0], move[1]),
                    Toast.LENGTH_SHORT).show();
        }
    }

    @Override
    public void onCmdError(int cmdId, ClientErrorMsg errmsg) {
        // TeamTalkService already shows the server's error message
        String[] move = moveCmds.get(cmdId);
        if (move != null) {
            moveCmds.remove(cmdId);
            Toast.makeText(context, context.getString(R.string.err_move_user, move[0]),
                    Toast.LENGTH_LONG).show();
        }
    }
}
