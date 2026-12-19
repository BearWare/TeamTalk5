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
import android.content.ClipData;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.Log;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.ListView;
import android.widget.PopupMenu;
import android.widget.RadioGroup;
import android.widget.Spinner;
import android.widget.TextView;
import android.widget.Toast;

import androidx.annotation.NonNull;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.content.FileProvider;
import androidx.core.view.ViewCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat.AccessibilityActionCompat;

import java.io.File;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;
import java.util.Locale;
import java.util.Vector;

import dk.bearware.Channel;
import dk.bearware.ChannelType;
import dk.bearware.ClientErrorMsg;
import dk.bearware.TeamTalkBase;
import dk.bearware.UserAccount;
import dk.bearware.UserRight;
import dk.bearware.UserType;
import dk.bearware.backend.TeamTalkConnection;
import dk.bearware.backend.TeamTalkConnectionListener;
import dk.bearware.backend.TeamTalkService;
import dk.bearware.data.ServerEntry;
import dk.bearware.events.ClientEventListener;

public class UserAccountsActivity extends AppCompatActivity implements
        ClientEventListener.OnCmdErrorListener,
        ClientEventListener.OnCmdSuccessListener,
        ClientEventListener.OnCmdProcessingListener,
        ClientEventListener.OnCmdUserAccountListener,
        ClientEventListener.OnCmdUserAccountNewListener,
        ClientEventListener.OnCmdUserAccountRemoveListener,
        TeamTalkConnectionListener {

    private static final String TAG = "UserAccountsActivity";

    // same default rights as the Qt client (USERRIGHT_DEFAULT in utiltt.h)
    private static final int USERRIGHT_DEFAULT = UserRight.USERRIGHT_MULTI_LOGIN |
            UserRight.USERRIGHT_VIEW_ALL_USERS |
            UserRight.USERRIGHT_CREATE_TEMPORARY_CHANNEL |
            UserRight.USERRIGHT_UPLOAD_FILES |
            UserRight.USERRIGHT_DOWNLOAD_FILES |
            UserRight.USERRIGHT_TRANSMIT_VOICE |
            UserRight.USERRIGHT_TRANSMIT_VIDEOCAPTURE |
            UserRight.USERRIGHT_TRANSMIT_DESKTOP |
            UserRight.USERRIGHT_TRANSMIT_DESKTOPINPUT |
            UserRight.USERRIGHT_TRANSMIT_MEDIAFILE_AUDIO |
            UserRight.USERRIGHT_TRANSMIT_MEDIAFILE_VIDEO |
            UserRight.USERRIGHT_TEXTMESSAGE_USER |
            UserRight.USERRIGHT_TEXTMESSAGE_CHANNEL;

    private static final String TTFILES_DIR = "ttfiles";
    private static final int REQUEST_EDIT_ACCOUNT = 1;

    private TeamTalkConnection mConnection;
    private UserAccountAdapter adapter;
    private TextView statusView;
    private TextView emptyView;
    private final ArrayList<UserAccount> accounts = new ArrayList<>();
    private final ArrayList<UserAccount> listedAccounts = new ArrayList<>();

    private int listCmdId = 0, newCmdId = 0, deleteCmdId = 0;
    private UserAccount newAccount;
    private String deleteUsername = "";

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
        setContentView(R.layout.activity_user_accounts);
        EdgeToEdgeHelper.enableEdgeToEdge(this);

        statusView = findViewById(R.id.useraccounts_status);
        emptyView = findViewById(R.id.useraccounts_empty);

        ListView accountsList = findViewById(R.id.useraccounts_list);
        adapter = new UserAccountAdapter(this, accounts);
        accountsList.setAdapter(adapter);
        accountsList.setOnItemClickListener((parent, view, position, id) ->
                showAccountActions(view, accounts.get(position)));
        accountsList.setOnItemLongClickListener((parent, view, position, id) -> {
            showAccountActions(view, accounts.get(position));
            return true;
        });

        Button addButton = findViewById(R.id.add_useraccount_btn);
        addButton.setOnClickListener(v -> showNewAccountDialog());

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
    public void onServiceConnected(TeamTalkService service) {
        UserAccount myuseraccount = new UserAccount();
        service.getTTInstance().getMyUserAccount(myuseraccount);
        if ((myuseraccount.uUserType & UserType.USERTYPE_ADMIN) == UserType.USERTYPE_NONE) {
            Toast.makeText(this, R.string.err_not_authorized, Toast.LENGTH_LONG).show();
            finish();
            return;
        }

        service.getEventHandler().registerOnCmdError(this, true);
        service.getEventHandler().registerOnCmdSuccess(this, true);
        service.getEventHandler().registerOnCmdProcessing(this, true);
        service.getEventHandler().registerOnCmdUserAccount(this, true);
        service.getEventHandler().registerOnCmdUserAccountNew(this, true);
        service.getEventHandler().registerOnCmdUserAccountRemove(this, true);

        refreshAccounts();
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

    private void refreshAccounts() {
        listedAccounts.clear();
        listCmdId = getClient().doListUserAccounts(0, 1000000);
        if (listCmdId > 0) {
            announce(getString(R.string.useraccounts_loading));
        } else {
            listCmdId = 0;
            announce(getString(R.string.err_useraccount_list));
        }
    }

    private void sortAndNotifyDataSetChanged() {
        accounts.sort(Comparator.comparing(a -> a.szUsername.toLowerCase(Locale.ROOT)));
        adapter.notifyDataSetChanged();
        emptyView.setVisibility(accounts.isEmpty() ? View.VISIBLE : View.GONE);
    }

    private int findAccountIndex(String username) {
        for (int i = 0; i < accounts.size(); i++) {
            if (accounts.get(i).szUsername.equals(username))
                return i;
        }
        return -1;
    }

    private void updateAccount(UserAccount account) {
        int index = findAccountIndex(account.szUsername);
        if (index >= 0)
            accounts.set(index, account);
        else
            accounts.add(account);
        sortAndNotifyDataSetChanged();
    }

    private void removeAccount(String username) {
        int index = findAccountIndex(username);
        if (index >= 0) {
            accounts.remove(index);
            sortAndNotifyDataSetChanged();
        }
    }

    private String getUserTypeName(UserAccount account) {
        if ((account.uUserType & UserType.USERTYPE_ADMIN) != UserType.USERTYPE_NONE)
            return getString(R.string.useraccount_type_admin);
        if ((account.uUserType & UserType.USERTYPE_DEFAULT) != UserType.USERTYPE_NONE)
            return getString(R.string.useraccount_type_default);
        return getString(R.string.useraccount_type_disabled);
    }

    private void editAccount(UserAccount account) {
        Intent intent = new Intent(this, EditUserAccountActivity.class);
        startActivityForResult(EditUserAccountActivity.putAccount(intent, account), REQUEST_EDIT_ACCOUNT);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQUEST_EDIT_ACCOUNT && resultCode == RESULT_OK) {
            UserAccount account = EditUserAccountActivity.getAccount(data);
            if (account != null) {
                updateAccount(account);
                announce(getString(R.string.useraccount_saved, account.szUsername));
            }
        }
    }

    private String getAccountDescription(UserAccount account) {
        StringBuilder sb = new StringBuilder();
        sb.append(getString(R.string.useraccount_item_desc, account.szUsername, getUserTypeName(account)));
        if (!account.szNote.isEmpty())
            sb.append(". ").append(getString(R.string.useraccount_item_note, account.szNote));
        if (!account.szInitChannel.isEmpty())
            sb.append(". ").append(getString(R.string.useraccount_item_initchannel, account.szInitChannel));
        return sb.toString();
    }

    private void showAccountActions(View anchor, UserAccount account) {
        PopupMenu actions = new PopupMenu(this, anchor);
        actions.inflate(R.menu.useraccount_actions);
        actions.setOnMenuItemClickListener(item -> {
            int itemId = item.getItemId();
            if (itemId == R.id.action_edit_useraccount) {
                editAccount(account);
                return true;
            } else if (itemId == R.id.action_share_ttfile) {
                shareTTFile(account);
                return true;
            } else if (itemId == R.id.action_delete_useraccount) {
                confirmDeleteAccount(account);
                return true;
            }
            return false;
        });
        actions.show();
    }

    private void showNewAccountDialog() {
        View view = LayoutInflater.from(this).inflate(R.layout.dialog_new_user_account, null);
        EditText username = view.findViewById(R.id.useraccount_username);
        EditText password = view.findViewById(R.id.useraccount_password);
        RadioGroup usertype = view.findViewById(R.id.useraccount_usertype);
        EditText note = view.findViewById(R.id.useraccount_note);
        Spinner initchannel = view.findViewById(R.id.useraccount_initchannel);

        List<String> channelPaths = new ArrayList<>();
        for (Channel chan : getService().getChannels().values()) {
            // only permanent channels survive for later logins, root is joined by default
            if (chan.nParentID != 0 && (chan.uChannelType & ChannelType.CHANNEL_PERMANENT) != 0) {
                String path = getClient().getChannelPath(chan.nChannelID);
                if (path != null && !path.isEmpty())
                    channelPaths.add(path);
            }
        }
        Collections.sort(channelPaths, String.CASE_INSENSITIVE_ORDER);
        channelPaths.add(0, getString(R.string.useraccount_initchannel_none));
        ArrayAdapter<String> channelAdapter = new ArrayAdapter<>(this,
                android.R.layout.simple_spinner_item, channelPaths);
        channelAdapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        initchannel.setAdapter(channelAdapter);

        AlertDialog.Builder alert = new AlertDialog.Builder(this);
        alert.setTitle(R.string.action_add_useraccount);
        alert.setView(view);
        alert.setPositiveButton(R.string.action_create, null);
        alert.setNegativeButton(android.R.string.cancel, null);
        AlertDialog dialog = alert.create();
        dialog.show();
        username.requestFocus();

        // override click so the dialog stays open on validation errors
        dialog.getButton(DialogInterface.BUTTON_POSITIVE).setOnClickListener(v -> {
            String name = username.getText().toString().trim();
            if (name.isEmpty()) {
                String err = getString(R.string.err_useraccount_username_empty);
                username.setError(err);
                username.requestFocus();
                username.announceForAccessibility(err);
                return;
            }

            UserAccount account = new UserAccount();
            account.szUsername = name;
            account.szPassword = password.getText().toString();
            account.uUserType = usertype.getCheckedRadioButtonId() == R.id.useraccount_type_admin ?
                    UserType.USERTYPE_ADMIN : UserType.USERTYPE_DEFAULT;
            account.uUserRights = USERRIGHT_DEFAULT;
            account.szNote = note.getText().toString().trim();
            int chanpos = initchannel.getSelectedItemPosition();
            account.szInitChannel = chanpos > 0 ? channelPaths.get(chanpos) : "";

            int cmdid = getClient().doNewUserAccount(account);
            if (cmdid > 0) {
                newCmdId = cmdid;
                newAccount = account;
                announce(getString(R.string.useraccount_creating, account.szUsername));
                dialog.dismiss();
            } else {
                String err = getString(R.string.err_useraccount_cmd);
                announce(err);
                v.announceForAccessibility(err);
            }
        });
    }

    private void showAccountCreatedDialog(UserAccount account) {
        AlertDialog.Builder alert = new AlertDialog.Builder(this);
        alert.setTitle(getString(R.string.useraccount_created, account.szUsername));
        alert.setMessage(getString(R.string.useraccount_created_share, account.szUsername));
        alert.setPositiveButton(R.string.action_share, (dialog, which) -> shareTTFile(account));
        alert.setNegativeButton(android.R.string.cancel, null);
        alert.show();
    }

    private void confirmDeleteAccount(UserAccount account) {
        AlertDialog.Builder alert = new AlertDialog.Builder(this);
        alert.setTitle(R.string.action_delete_useraccount);
        alert.setMessage(getString(R.string.useraccount_delete_confirmation, account.szUsername));
        alert.setPositiveButton(android.R.string.yes, (dialog, which) -> {
            int cmdid = getClient().doDeleteUserAccount(account.szUsername);
            if (cmdid > 0) {
                deleteCmdId = cmdid;
                deleteUsername = account.szUsername;
            } else {
                announce(getString(R.string.err_useraccount_cmd));
            }
        });
        alert.setNegativeButton(android.R.string.no, null);
        alert.show();
    }

    // Write a .tt file in the same format as the server list export
    // (Utils.saveServers) and hand it to the Android share sheet.
    private void shareTTFile(UserAccount account) {
        ServerEntry server = getService().getServerEntry();
        if (server == null) {
            announce(getString(R.string.err_ttfile_create));
            return;
        }

        ServerEntry entry = new ServerEntry();
        entry.servername = server.servername.isEmpty() ? server.ipaddr : server.servername;
        entry.ipaddr = server.ipaddr;
        entry.tcpport = server.tcpport;
        entry.udpport = server.udpport;
        entry.encrypted = server.encrypted;
        entry.username = account.szUsername;
        entry.password = account.szPassword;
        entry.nickname = account.szUsername;
        entry.channel = account.szInitChannel;

        File dir = new File(getCacheDir(), TTFILES_DIR);
        if (!dir.mkdirs() && !dir.isDirectory()) {
            announce(getString(R.string.err_ttfile_create));
            return;
        }
        String filename = String.format(Locale.ROOT, "%s@%s_%d", account.szUsername, server.ipaddr, server.tcpport)
                .replaceAll("[\\\\/:*?\"<>|\\s]", "_") + ".tt";
        File ttFile = new File(dir, filename);
        if (!Utils.saveServers(new Vector<>(Collections.singletonList(entry)), ttFile.getAbsolutePath())) {
            announce(getString(R.string.err_ttfile_create));
            return;
        }

        Uri uri;
        try {
            uri = FileProvider.getUriForFile(this, getPackageName() + ".fileprovider", ttFile);
        } catch (IllegalArgumentException e) {
            Log.e(TAG, "Unable to share " + ttFile, e);
            announce(getString(R.string.err_ttfile_create));
            return;
        }

        Intent share = new Intent(Intent.ACTION_SEND);
        share.setType("application/octet-stream");
        share.putExtra(Intent.EXTRA_STREAM, uri);
        share.putExtra(Intent.EXTRA_SUBJECT, filename);
        share.setClipData(ClipData.newRawUri(filename, uri));
        share.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        String title = getString(R.string.useraccount_share_title, account.szUsername);
        announce(getString(R.string.useraccount_ttfile_ready, account.szUsername));
        startActivity(Intent.createChooser(share, title));
    }

    @Override
    public void onCmdError(int cmdId, ClientErrorMsg errmsg) {
        // TeamTalkService already shows the server's error message
        if (cmdId == newCmdId) {
            newCmdId = 0;
            announce(getString(R.string.err_useraccount_create, newAccount.szUsername));
        } else if (cmdId == deleteCmdId) {
            deleteCmdId = 0;
            announce(getString(R.string.err_useraccount_delete, deleteUsername));
        } else if (cmdId == listCmdId) {
            listCmdId = 0;
            announce(getString(R.string.err_useraccount_list));
        }
    }

    @Override
    public void onCmdSuccess(int cmdId) {
        if (cmdId == newCmdId) {
            newCmdId = 0;
            updateAccount(newAccount);
            announce(getString(R.string.useraccount_created, newAccount.szUsername));
            showAccountCreatedDialog(newAccount);
        } else if (cmdId == deleteCmdId) {
            deleteCmdId = 0;
            removeAccount(deleteUsername);
            announce(getString(R.string.useraccount_deleted, deleteUsername));
        }
    }

    @Override
    public void onCmdProcessing(int cmdId, boolean complete) {
        if (complete && cmdId == listCmdId) {
            listCmdId = 0;
            accounts.clear();
            accounts.addAll(listedAccounts);
            listedAccounts.clear();
            sortAndNotifyDataSetChanged();
            announce(getString(R.string.useraccounts_loaded, accounts.size()));
        }
    }

    @Override
    public void onCmdUserAccount(UserAccount useraccount) {
        if (listCmdId != 0)
            listedAccounts.add(useraccount);
    }

    @Override
    public void onCmdUserAccountNew(UserAccount useraccount) {
        // keep the password of an account created here, so its .tt file stays complete
        if (findAccountIndex(useraccount.szUsername) < 0)
            updateAccount(useraccount);
    }

    @Override
    public void onCmdUserAccountRemove(UserAccount useraccount) {
        removeAccount(useraccount.szUsername);
    }

    private class UserAccountAdapter extends ArrayAdapter<UserAccount> {
        private final LayoutInflater inflater;

        public UserAccountAdapter(Context context, List<UserAccount> accounts) {
            super(context, android.R.layout.simple_list_item_1, accounts);
            inflater = LayoutInflater.from(context);
        }

        @NonNull
        @Override
        public View getView(int position, View convertView, @NonNull ViewGroup parent) {
            if (convertView == null) {
                convertView = inflater.inflate(android.R.layout.simple_list_item_1, parent, false);
            }

            TextView textView = convertView.findViewById(android.R.id.text1);
            UserAccount account = getItem(position);
            if (account != null) {
                textView.setText(getAccountDescription(account));

                // expose the row's actions in TalkBack's actions menu
                View row = convertView;
                ViewCompat.replaceAccessibilityAction(row,
                        new AccessibilityActionCompat(R.id.action_edit_useraccount, null),
                        getString(R.string.action_edit_useraccount), (v, args) -> {
                            editAccount(account);
                            return true;
                        });
                ViewCompat.replaceAccessibilityAction(row,
                        new AccessibilityActionCompat(R.id.action_share_ttfile, null),
                        getString(R.string.action_share_ttfile), (v, args) -> {
                            shareTTFile(account);
                            return true;
                        });
                ViewCompat.replaceAccessibilityAction(row,
                        new AccessibilityActionCompat(R.id.action_delete_useraccount, null),
                        getString(R.string.action_delete_useraccount), (v, args) -> {
                            confirmDeleteAccount(account);
                            return true;
                        });
            }

            return convertView;
        }
    }
}
