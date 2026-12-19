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
import android.content.Intent;
import android.os.Bundle;
import android.text.TextUtils;
import android.util.Log;
import android.util.SparseArray;
import android.view.LayoutInflater;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import android.widget.ListView;
import android.widget.TextView;
import android.widget.Toast;

import androidx.annotation.NonNull;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.view.ViewCompat;

import java.util.ArrayList;
import java.util.List;

import dk.bearware.BanType;
import dk.bearware.BannedUser;
import dk.bearware.ClientErrorMsg;
import dk.bearware.TeamTalkBase;
import dk.bearware.UserAccount;
import dk.bearware.UserRight;
import dk.bearware.backend.TeamTalkConnection;
import dk.bearware.backend.TeamTalkConnectionListener;
import dk.bearware.backend.TeamTalkService;
import dk.bearware.events.ClientEventListener;

public class BannedUsersActivity extends AppCompatActivity implements
        ClientEventListener.OnCmdErrorListener,
        ClientEventListener.OnCmdSuccessListener,
        ClientEventListener.OnCmdProcessingListener,
        ClientEventListener.OnCmdBannedUserListener,
        TeamTalkConnectionListener {

    private static final String TAG = "BannedUsersActivity";

    private TeamTalkConnection mConnection;
    private BannedUserAdapter adapter;
    private TextView statusView;
    private TextView emptyView;
    private final ArrayList<BannedUser> bans = new ArrayList<>();
    private final ArrayList<BannedUser> listedBans = new ArrayList<>();

    private int listCmdId = 0;
    // command ID of doUnBanUserEx -> the ban it removes
    private final SparseArray<BannedUser> unbanCmds = new SparseArray<>();

    TeamTalkService getService() {
        return mConnection.getService();
    }

    TeamTalkBase getClient() {
        return getService().getTTInstance();
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        mConnection = new TeamTalkConnection(this);
        setContentView(R.layout.activity_banned_users);
        EdgeToEdgeHelper.enableEdgeToEdge(this);

        statusView = findViewById(R.id.bannedusers_status);
        emptyView = findViewById(R.id.bannedusers_empty);

        ListView bansList = findViewById(R.id.bannedusers_list);
        adapter = new BannedUserAdapter(this, bans);
        bansList.setAdapter(adapter);
        bansList.setOnItemClickListener((parent, view, position, id) ->
                confirmUnban(bans.get(position)));
        bansList.setOnItemLongClickListener((parent, view, position, id) -> {
            confirmUnban(bans.get(position));
            return true;
        });

        Intent intent = new Intent(this, TeamTalkService.class);
        if (!bindService(intent, mConnection, Context.BIND_AUTO_CREATE)) {
            Log.e(TAG, "Failed to bind to TeamTalk service");
        }
    }

    @Override
    protected void onDestroy() {
        if (mConnection.isBound()) {
            getService().getEventHandler().unregisterListener(this);
            unbindService(mConnection);
        }
        super.onDestroy();
    }

    @Override
    public boolean onCreateOptionsMenu(Menu menu) {
        getMenuInflater().inflate(R.menu.banned_users, menu);
        return true;
    }

    @Override
    public boolean onOptionsItemSelected(MenuItem item) {
        if (item.getItemId() == R.id.action_refresh_bans) {
            if (mConnection.isBound())
                refreshBans();
            return true;
        }
        return super.onOptionsItemSelected(item);
    }

    @Override
    public void onServiceConnected(TeamTalkService service) {
        UserAccount myuseraccount = new UserAccount();
        service.getTTInstance().getMyUserAccount(myuseraccount);
        if ((myuseraccount.uUserRights & UserRight.USERRIGHT_BAN_USERS) == UserRight.USERRIGHT_NONE) {
            Toast.makeText(this, R.string.err_not_authorized, Toast.LENGTH_LONG).show();
            finish();
            return;
        }

        service.getEventHandler().registerOnCmdError(this, true);
        service.getEventHandler().registerOnCmdSuccess(this, true);
        service.getEventHandler().registerOnCmdProcessing(this, true);
        service.getEventHandler().registerOnCmdBannedUser(this, true);

        refreshBans();
    }

    @Override
    public void onServiceDisconnected(TeamTalkService service) {
        service.getEventHandler().unregisterListener(this);
    }

    // Update the status line. It is a polite live region so TalkBack
    // announces the change.
    private void announce(String message) {
        statusView.setText(message);
    }

    private void refreshBans() {
        listedBans.clear();
        // channel ID 0 lists the server's bans
        listCmdId = getClient().doListBans(0, 0, 1000000);
        if (listCmdId > 0) {
            announce(getString(R.string.bannedusers_loading));
        } else {
            listCmdId = 0;
            announce(getString(R.string.err_bannedusers_list));
        }
    }

    private void notifyBansChanged() {
        adapter.notifyDataSetChanged();
        emptyView.setVisibility(bans.isEmpty() ? View.VISIBLE : View.GONE);
    }

    // the nickname, or the username or IP address if the ban has no nickname
    private static String getBanName(BannedUser ban) {
        if (!ban.szNickname.isEmpty())
            return ban.szNickname;
        if (!ban.szUsername.isEmpty())
            return ban.szUsername;
        return ban.szIPAddress;
    }

    private String getBanTypeName(BannedUser ban) {
        List<String> types = new ArrayList<>();
        if ((ban.uBanTypes & BanType.BANTYPE_USERNAME) != BanType.BANTYPE_NONE)
            types.add(getString(R.string.ban_type_username));
        if ((ban.uBanTypes & BanType.BANTYPE_IPADDR) != BanType.BANTYPE_NONE)
            types.add(getString(R.string.ban_type_ipaddr));
        if ((ban.uBanTypes & BanType.BANTYPE_CHANNEL) != BanType.BANTYPE_NONE)
            types.add(getString(R.string.ban_type_channel));
        return TextUtils.join(", ", types);
    }

    private String getBanDescription(BannedUser ban) {
        StringBuilder sb = new StringBuilder(getBanName(ban));
        if (!ban.szUsername.isEmpty())
            sb.append(", ").append(getString(R.string.online_user_info_username)).append(": ").append(ban.szUsername);
        if (!ban.szIPAddress.isEmpty())
            sb.append(", ").append(getString(R.string.bannedusers_info_ip)).append(": ").append(ban.szIPAddress);
        String banType = getBanTypeName(ban);
        if (!banType.isEmpty())
            sb.append(", ").append(getString(R.string.bannedusers_info_bantype)).append(": ").append(banType);
        if (!ban.szChannelPath.isEmpty())
            sb.append(", ").append(getString(R.string.online_user_info_channel)).append(": ").append(ban.szChannelPath);
        if (!ban.szBanTime.isEmpty())
            sb.append(", ").append(getString(R.string.bannedusers_info_bantime)).append(": ").append(ban.szBanTime);
        if (!ban.szOwner.isEmpty())
            sb.append(", ").append(getString(R.string.bannedusers_info_owner)).append(": ").append(ban.szOwner);
        return sb.toString();
    }

    private void confirmUnban(BannedUser ban) {
        AlertDialog.Builder alert = new AlertDialog.Builder(this);
        alert.setTitle(R.string.action_unban);
        alert.setMessage(getString(R.string.unban_confirmation, getBanName(ban)));
        alert.setPositiveButton(android.R.string.yes, (dialog, which) -> {
            int cmdid = getClient().doUnBanUserEx(ban);
            if (cmdid > 0) {
                unbanCmds.put(cmdid, ban);
                announce(getString(R.string.unbanning_user, getBanName(ban)));
            } else {
                announce(getString(R.string.err_unban_user, getBanName(ban)));
            }
        });
        alert.setNegativeButton(android.R.string.no, null);
        alert.show();
    }

    @Override
    public void onCmdError(int cmdId, ClientErrorMsg errmsg) {
        // TeamTalkService already shows the server's error message
        BannedUser ban = unbanCmds.get(cmdId);
        if (ban != null) {
            unbanCmds.remove(cmdId);
            announce(getString(R.string.err_unban_user, getBanName(ban)));
        } else if (cmdId == listCmdId) {
            listCmdId = 0;
            listedBans.clear();
            announce(getString(R.string.err_bannedusers_list));
        }
    }

    @Override
    public void onCmdSuccess(int cmdId) {
        BannedUser ban = unbanCmds.get(cmdId);
        if (ban != null) {
            unbanCmds.remove(cmdId);
            bans.remove(ban);
            notifyBansChanged();
            announce(getString(R.string.user_unbanned, getBanName(ban)));
        }
    }

    @Override
    public void onCmdProcessing(int cmdId, boolean complete) {
        if (complete && cmdId == listCmdId) {
            listCmdId = 0;
            bans.clear();
            bans.addAll(listedBans);
            listedBans.clear();
            notifyBansChanged();
            announce(getString(R.string.bannedusers_loaded, bans.size()));
        }
    }

    @Override
    public void onCmdBannedUser(BannedUser banneduser) {
        if (listCmdId != 0)
            listedBans.add(banneduser);
    }

    private class BannedUserAdapter extends ArrayAdapter<BannedUser> {
        private final LayoutInflater inflater;

        public BannedUserAdapter(Context context, List<BannedUser> bans) {
            super(context, android.R.layout.simple_list_item_1, bans);
            inflater = LayoutInflater.from(context);
        }

        @NonNull
        @Override
        public View getView(int position, View convertView, @NonNull ViewGroup parent) {
            if (convertView == null) {
                convertView = inflater.inflate(android.R.layout.simple_list_item_1, parent, false);
            }

            TextView textView = convertView.findViewById(android.R.id.text1);
            BannedUser ban = getItem(position);
            if (ban != null) {
                textView.setText(getBanDescription(ban));

                // expose unban in TalkBack's actions menu, replacing the
                // action of the ban this recycled row showed before
                Object oldAction = convertView.getTag(R.id.bannedusers_list);
                if (oldAction instanceof Integer && (Integer) oldAction != View.NO_ID)
                    ViewCompat.removeAccessibilityAction(convertView, (Integer) oldAction);
                int unbanAction = ViewCompat.addAccessibilityAction(convertView,
                        getString(R.string.action_unban), (v, args) -> {
                            confirmUnban(ban);
                            return true;
                        });
                convertView.setTag(R.id.bannedusers_list, unbanAction);
            }

            return convertView;
        }
    }
}
