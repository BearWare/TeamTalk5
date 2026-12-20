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
import android.util.Log;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.RadioGroup;
import android.widget.Spinner;
import android.widget.TextView;
import android.widget.Toast;

import androidx.appcompat.app.AppCompatActivity;

import com.google.gson.Gson;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

import dk.bearware.Channel;
import dk.bearware.ChannelType;
import dk.bearware.ClientErrorMsg;
import dk.bearware.Constants;
import dk.bearware.TeamTalkBase;
import dk.bearware.UserAccount;
import dk.bearware.UserRight;
import dk.bearware.UserType;
import dk.bearware.backend.TeamTalkConnection;
import dk.bearware.backend.TeamTalkConnectionListener;
import dk.bearware.backend.TeamTalkService;
import dk.bearware.events.ClientEventListener;

/**
 * Edit an existing user account, like the Qt client's UserAccountDlg in
 * "update" mode: user type, user rights, note, initial channel, channels
 * with automatic operator status, audio bitrate limit and command flood
 * protection. Like the Qt client the account is saved by deleting it and
 * creating it again with the new settings.
 */
public class EditUserAccountActivity extends AppCompatActivity implements
        ClientEventListener.OnCmdErrorListener,
        ClientEventListener.OnCmdSuccessListener,
        TeamTalkConnectionListener {

    private static final String TAG = "EditUserAccountActivity";

    public static final String EXTRA_ACCOUNT = "useraccount";

    // same order and texts as the Qt client's user rights list
    private static final int[] RIGHTS = {
            UserRight.USERRIGHT_MULTI_LOGIN,
            UserRight.USERRIGHT_LOCKED_NICKNAME,
            UserRight.USERRIGHT_VIEW_ALL_USERS,
            UserRight.USERRIGHT_VIEW_HIDDEN_CHANNELS,
            UserRight.USERRIGHT_MODIFY_CHANNELS,
            UserRight.USERRIGHT_CREATE_TEMPORARY_CHANNEL,
            UserRight.USERRIGHT_UPDATE_SERVERPROPERTIES,
            UserRight.USERRIGHT_KICK_USERS,
            UserRight.USERRIGHT_BAN_USERS,
            UserRight.USERRIGHT_MOVE_USERS,
            UserRight.USERRIGHT_OPERATOR_ENABLE,
            UserRight.USERRIGHT_UPLOAD_FILES,
            UserRight.USERRIGHT_DOWNLOAD_FILES,
            UserRight.USERRIGHT_RECORD_VOICE,
            UserRight.USERRIGHT_TRANSMIT_VOICE,
            UserRight.USERRIGHT_TRANSMIT_VIDEOCAPTURE,
            UserRight.USERRIGHT_TRANSMIT_DESKTOP,
            UserRight.USERRIGHT_TRANSMIT_DESKTOPINPUT,
            UserRight.USERRIGHT_TRANSMIT_MEDIAFILE_AUDIO,
            UserRight.USERRIGHT_TRANSMIT_MEDIAFILE_VIDEO,
            UserRight.USERRIGHT_TEXTMESSAGE_USER,
            UserRight.USERRIGHT_TEXTMESSAGE_CHANNEL,
            UserRight.USERRIGHT_TEXTMESSAGE_BROADCAST,
    };
    private static final int[] RIGHT_NAMES = {
            R.string.userright_multi_login,
            R.string.userright_change_nickname,
            R.string.userright_view_all_users,
            R.string.userright_view_hidden_channels,
            R.string.userright_modify_channels,
            R.string.userright_temporary_channels,
            R.string.userright_server_properties,
            R.string.userright_kick_users,
            R.string.userright_ban_users,
            R.string.userright_move_users,
            R.string.userright_operator_enable,
            R.string.userright_upload_files,
            R.string.userright_download_files,
            R.string.userright_record_voice,
            R.string.userright_transmit_voice,
            R.string.userright_transmit_video,
            R.string.userright_transmit_desktop,
            R.string.userright_desktop_input,
            R.string.userright_mediafile_audio,
            R.string.userright_mediafile_video,
            R.string.userright_textmessage_user,
            R.string.userright_textmessage_channel,
            R.string.userright_textmessage_broadcast,
    };

    // command flood protection presets from the Qt client: {commands, interval msec}
    private static final int[][] FLOOD_PRESETS = {
            {0, 0}, {10, 10000}, {10, 60000}, {60, 60000}
    };
    private static final int FLOOD_CUSTOM = FLOOD_PRESETS.length;

    private TeamTalkConnection mConnection;
    private UserAccount account;
    private final CheckBox[] rightBoxes = new CheckBox[RIGHTS.length];
    private final List<String> channelPaths = new ArrayList<>();
    private final Set<Integer> opChannels = new LinkedHashSet<>();
    private TextView statusView;
    private int deleteCmdId, newCmdId;
    private UserAccount savedAccount;

    TeamTalkService getService() {
        return mConnection.getService();
    }

    TeamTalkBase getClient() {
        return getService().getTTInstance();
    }

    // user rights given to accounts which are changed from administrator
    // to default user, same as USERRIGHT_DEFAULT in the Qt client
    static final int USERRIGHT_DEFAULT = UserRight.USERRIGHT_MULTI_LOGIN |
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

    static Intent putAccount(Intent intent, UserAccount account) {
        return intent.putExtra(EXTRA_ACCOUNT, new Gson().toJson(account));
    }

    static UserAccount getAccount(Intent intent) {
        if (intent == null || !intent.hasExtra(EXTRA_ACCOUNT))
            return null;
        return new Gson().fromJson(intent.getStringExtra(EXTRA_ACCOUNT), UserAccount.class);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        account = getAccount(getIntent());
        if (account == null) {
            finish();
            return;
        }
        mConnection = new TeamTalkConnection(this);
        setContentView(R.layout.activity_edit_user_account);
        EdgeToEdgeHelper.enableEdgeToEdge(this);
        if (getSupportActionBar() != null)
            getSupportActionBar().setDisplayHomeAsUpEnabled(true);
        setTitle(getString(R.string.title_edit_useraccount, account.szUsername));

        statusView = findViewById(R.id.editaccount_status);

        LinearLayout rightsLayout = findViewById(R.id.editaccount_rights);
        for (int i = 0; i < RIGHTS.length; i++) {
            CheckBox box = new CheckBox(this);
            box.setText(RIGHT_NAMES[i]);
            rightsLayout.addView(box, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
            rightBoxes[i] = box;
        }

        Spinner flood = findViewById(R.id.editaccount_flood);
        ArrayAdapter<String> floodAdapter = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item,
                new String[] {
                        getString(R.string.useraccount_flood_disabled),
                        getString(R.string.useraccount_flood_10_per_10sec),
                        getString(R.string.useraccount_flood_10_per_minute),
                        getString(R.string.useraccount_flood_60_per_minute),
                        getString(R.string.useraccount_flood_custom)});
        floodAdapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        flood.setAdapter(floodAdapter);
        flood.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> parent, View view, int position, long id) {
                findViewById(R.id.editaccount_flood_custom).setVisibility(position == FLOOD_CUSTOM ? View.VISIBLE : View.GONE);
            }

            @Override
            public void onNothingSelected(AdapterView<?> parent) {
            }
        });

        RadioGroup usertype = findViewById(R.id.editaccount_usertype);
        usertype.setOnCheckedChangeListener((group, checkedId) -> updateRightsVisibility(true));

        Button opButton = findViewById(R.id.editaccount_opchannels_btn);
        opButton.setOnClickListener(v -> showOpChannels());

        Intent intent = new Intent(this, TeamTalkService.class);
        if (!bindService(intent, mConnection, Context.BIND_AUTO_CREATE)) {
            Log.e(TAG, "Failed to bind to TeamTalk service");
        }
    }

    @Override
    protected void onDestroy() {
        if (mConnection != null && mConnection.isBound()) {
            getService().getEventHandler().unregisterListener(this);
            unbindService(mConnection);
        }
        super.onDestroy();
    }

    @Override
    public boolean onCreateOptionsMenu(Menu menu) {
        getMenuInflater().inflate(R.menu.edit_user_account, menu);
        return true;
    }

    @Override
    public boolean onOptionsItemSelected(MenuItem item) {
        int id = item.getItemId();
        if (id == R.id.action_save_useraccount) {
            confirmAndSave();
            return true;
        } else if (id == android.R.id.home) {
            finish();
            return true;
        }
        return super.onOptionsItemSelected(item);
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
        showAccount();
    }

    @Override
    public void onServiceDisconnected(TeamTalkService service) {
        service.getEventHandler().unregisterListener(this);
    }

    private void announce(String message) {
        statusView.setText(message);
    }

    private int getSelectedUserType() {
        RadioGroup usertype = findViewById(R.id.editaccount_usertype);
        int checked = usertype.getCheckedRadioButtonId();
        if (checked == R.id.editaccount_type_admin)
            return UserType.USERTYPE_ADMIN;
        if (checked == R.id.editaccount_type_disabled)
            return UserType.USERTYPE_NONE;
        return UserType.USERTYPE_DEFAULT;
    }

    // Administrators have all rights, so the rights are only shown for
    // other user types, like the Qt client's "User Rights" tab.
    private void updateRightsVisibility(boolean typeChanged) {
        boolean admin = getSelectedUserType() == UserType.USERTYPE_ADMIN;
        int visibility = admin ? View.GONE : View.VISIBLE;
        findViewById(R.id.editaccount_rights_heading).setVisibility(visibility);
        findViewById(R.id.editaccount_rights).setVisibility(visibility);
        if (typeChanged && !admin && getCheckedRights() == UserRight.USERRIGHT_NONE)
            setCheckedRights(USERRIGHT_DEFAULT);
    }

    private int getCheckedRights() {
        int rights = UserRight.USERRIGHT_NONE;
        for (int i = 0; i < RIGHTS.length; i++) {
            boolean checked = rightBoxes[i].isChecked();
            // "Change nickname" is shown inverted, like the Qt client
            if (RIGHTS[i] == UserRight.USERRIGHT_LOCKED_NICKNAME)
                checked = !checked;
            if (checked)
                rights |= RIGHTS[i];
        }
        return rights;
    }

    private void setCheckedRights(int rights) {
        for (int i = 0; i < RIGHTS.length; i++) {
            boolean checked = (rights & RIGHTS[i]) != 0;
            if (RIGHTS[i] == UserRight.USERRIGHT_LOCKED_NICKNAME)
                checked = !checked;
            rightBoxes[i].setChecked(checked);
        }
    }

    private void showAccount() {
        TextView username = findViewById(R.id.editaccount_username);
        username.setText(getString(R.string.useraccount_username_value, account.szUsername));
        TextView lastEdit = findViewById(R.id.editaccount_lastedit);
        lastEdit.setText(getString(R.string.useraccount_lastedit, valueOrUnknown(account.szLastModified)));
        TextView lastLogin = findViewById(R.id.editaccount_lastlogin);
        lastLogin.setText(getString(R.string.useraccount_lastlogin, valueOrUnknown(account.szLastLoginTime)));

        EditText password = findViewById(R.id.editaccount_password);
        password.setText(account.szPassword);

        RadioGroup usertype = findViewById(R.id.editaccount_usertype);
        if ((account.uUserType & UserType.USERTYPE_ADMIN) != 0)
            usertype.check(R.id.editaccount_type_admin);
        else if ((account.uUserType & UserType.USERTYPE_DEFAULT) != 0)
            usertype.check(R.id.editaccount_type_default);
        else
            usertype.check(R.id.editaccount_type_disabled);
        setCheckedRights(account.uUserRights);
        updateRightsVisibility(false);

        EditText note = findViewById(R.id.editaccount_note);
        note.setText(account.szNote);

        // initial channel: permanent channels, plus the account's current
        // value if it isn't one of them
        channelPaths.clear();
        for (Channel chan : getService().getChannels().values()) {
            if (chan.nParentID != 0 && (chan.uChannelType & ChannelType.CHANNEL_PERMANENT) != 0) {
                String path = getClient().getChannelPath(chan.nChannelID);
                if (path != null && !path.isEmpty())
                    channelPaths.add(path);
            }
        }
        if (!account.szInitChannel.isEmpty() && !channelPaths.contains(account.szInitChannel))
            channelPaths.add(account.szInitChannel);
        Collections.sort(channelPaths, String.CASE_INSENSITIVE_ORDER);
        channelPaths.add(0, getString(R.string.useraccount_initchannel_none));
        Spinner initchannel = findViewById(R.id.editaccount_initchannel);
        ArrayAdapter<String> channelAdapter = new ArrayAdapter<>(this,
                android.R.layout.simple_spinner_item, channelPaths);
        channelAdapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        initchannel.setAdapter(channelAdapter);
        initchannel.setSelection(account.szInitChannel.isEmpty() ? 0 : channelPaths.indexOf(account.szInitChannel));

        opChannels.clear();
        for (int chanid : account.autoOperatorChannels) {
            if (chanid > 0)
                opChannels.add(chanid);
        }
        updateOpChannelsButton();

        EditText audiobps = findViewById(R.id.editaccount_audiobps);
        audiobps.setText(String.valueOf(account.nAudioCodecBpsLimit / 1000));

        int cmds = account.abusePrevent.nCommandsLimit;
        int interval = account.abusePrevent.nCommandsIntervalMSec;
        int floodIndex = FLOOD_CUSTOM;
        for (int i = 0; i < FLOOD_PRESETS.length; i++) {
            if (FLOOD_PRESETS[i][0] == cmds && (cmds == 0 || FLOOD_PRESETS[i][1] == interval))
                floodIndex = i;
        }
        Spinner flood = findViewById(R.id.editaccount_flood);
        flood.setSelection(floodIndex);
        EditText floodCmds = findViewById(R.id.editaccount_flood_cmds);
        floodCmds.setText(String.valueOf(cmds));
        EditText floodInterval = findViewById(R.id.editaccount_flood_interval);
        floodInterval.setText(String.valueOf(interval / 1000));
        findViewById(R.id.editaccount_flood_custom).setVisibility(floodIndex == FLOOD_CUSTOM ? View.VISIBLE : View.GONE);
    }

    private String valueOrUnknown(String value) {
        return value == null || value.isEmpty() ? getString(R.string.useraccount_unknown) : value;
    }

    private String getChannelPath(int chanid) {
        String path = getClient().getChannelPath(chanid);
        return path == null || path.isEmpty() ? getString(R.string.useraccount_unknown_channel, chanid) : path;
    }

    private void updateOpChannelsButton() {
        Button opButton = findViewById(R.id.editaccount_opchannels_btn);
        if (opChannels.isEmpty()) {
            opButton.setText(R.string.useraccount_opchannels_none);
            return;
        }
        List<String> paths = new ArrayList<>();
        for (int chanid : opChannels)
            paths.add(getChannelPath(chanid));
        opButton.setText(getString(R.string.useraccount_opchannels_list, opChannels.size(), String.join(", ", paths)));
    }

    private void showOpChannels() {
        List<Integer> ids = new ArrayList<>();
        for (Channel chan : getService().getChannels().values()) {
            if (chan.nParentID != 0)
                ids.add(chan.nChannelID);
        }
        // keep channels which aren't visible to us, so they aren't lost
        for (int chanid : opChannels) {
            if (!ids.contains(chanid))
                ids.add(chanid);
        }
        ids.sort(Comparator.comparing(id -> getChannelPath(id).toLowerCase(Locale.ROOT)));
        if (ids.isEmpty()) {
            Toast.makeText(this, R.string.useraccount_no_channels, Toast.LENGTH_LONG).show();
            return;
        }
        String[] names = new String[ids.size()];
        boolean[] checked = new boolean[ids.size()];
        for (int i = 0; i < names.length; i++) {
            names[i] = getChannelPath(ids.get(i));
            checked[i] = opChannels.contains(ids.get(i));
        }
        new AlertDialog.Builder(this)
                .setTitle(R.string.useraccount_opchannels)
                .setMultiChoiceItems(names, checked, (dialog, which, isChecked) -> {
                    if (isChecked) {
                        int count = 0;
                        for (boolean c : checked)
                            if (c) count++;
                        if (count >= Constants.TT_CHANNELS_OPERATOR_MAX) {
                            ((AlertDialog) dialog).getListView().setItemChecked(which, false);
                            Toast.makeText(this, getString(R.string.err_useraccount_opchannels_max,
                                    Constants.TT_CHANNELS_OPERATOR_MAX), Toast.LENGTH_LONG).show();
                            return;
                        }
                    }
                    checked[which] = isChecked;
                })
                .setPositiveButton(android.R.string.ok, (dialog, which) -> {
                    opChannels.clear();
                    for (int i = 0; i < checked.length; i++) {
                        if (checked[i])
                            opChannels.add(ids.get(i));
                    }
                    updateOpChannelsButton();
                })
                .setNegativeButton(android.R.string.cancel, null)
                .show();
    }

    private Integer readNumber(int id, int labelId) {
        EditText edit = findViewById(id);
        try {
            int value = Integer.parseInt(edit.getText().toString().trim());
            if (value >= 0)
                return value;
        } catch (NumberFormatException ignored) {
        }
        String err = getString(R.string.err_useraccount_number, getString(labelId));
        edit.setError(err);
        edit.requestFocus();
        announce(err);
        return null;
    }

    // Build the new account from the form. Returns null on invalid input.
    private UserAccount readAccount() {
        Integer audiokbps = readNumber(R.id.editaccount_audiobps, R.string.useraccount_audiobps);
        if (audiokbps == null)
            return null;

        UserAccount ua = new UserAccount();
        ua.szUsername = account.szUsername;
        EditText password = findViewById(R.id.editaccount_password);
        ua.szPassword = password.getText().toString();
        ua.uUserType = getSelectedUserType();
        ua.uUserRights = ua.uUserType == UserType.USERTYPE_ADMIN ? UserRight.USERRIGHT_NONE : getCheckedRights();
        ua.nUserData = account.nUserData;
        EditText note = findViewById(R.id.editaccount_note);
        ua.szNote = note.getText().toString().trim();
        Spinner initchannel = findViewById(R.id.editaccount_initchannel);
        int chanpos = initchannel.getSelectedItemPosition();
        ua.szInitChannel = chanpos > 0 ? channelPaths.get(chanpos) : "";
        int i = 0;
        for (int chanid : opChannels) {
            if (i < ua.autoOperatorChannels.length)
                ua.autoOperatorChannels[i++] = chanid;
        }
        ua.nAudioCodecBpsLimit = audiokbps * 1000;

        Spinner flood = findViewById(R.id.editaccount_flood);
        int floodIndex = flood.getSelectedItemPosition();
        if (floodIndex == FLOOD_CUSTOM) {
            Integer cmds = readNumber(R.id.editaccount_flood_cmds, R.string.useraccount_flood_commands);
            if (cmds == null)
                return null;
            Integer interval = readNumber(R.id.editaccount_flood_interval, R.string.useraccount_flood_interval);
            if (interval == null)
                return null;
            ua.abusePrevent.nCommandsLimit = cmds;
            ua.abusePrevent.nCommandsIntervalMSec = cmds > 0 ? interval * 1000 : 0;
        } else {
            ua.abusePrevent.nCommandsLimit = FLOOD_PRESETS[floodIndex][0];
            ua.abusePrevent.nCommandsIntervalMSec = FLOOD_PRESETS[floodIndex][1];
        }
        return ua;
    }

    private void confirmAndSave() {
        UserAccount ua = readAccount();
        if (ua == null)
            return;

        UserAccount myuseraccount = new UserAccount();
        getClient().getMyUserAccount(myuseraccount);
        boolean ownAccount = myuseraccount.szUsername.equals(ua.szUsername);
        boolean losesAdmin = (account.uUserType & UserType.USERTYPE_ADMIN) != 0 &&
                ua.uUserType != UserType.USERTYPE_ADMIN;

        List<String> warnings = new ArrayList<>();
        if (ua.szPassword.isEmpty())
            warnings.add(getString(R.string.useraccount_warn_no_password, ua.szUsername));
        if (ownAccount && losesAdmin)
            warnings.add(getString(R.string.useraccount_warn_own_admin));
        if (warnings.isEmpty()) {
            save(ua);
            return;
        }
        new AlertDialog.Builder(this)
                .setTitle(getString(R.string.title_edit_useraccount, ua.szUsername))
                .setMessage(String.join("\n\n", warnings))
                .setPositiveButton(R.string.action_save, (dialog, which) -> save(ua))
                .setNegativeButton(android.R.string.cancel, null)
                .show();
    }

    private void save(UserAccount ua) {
        // the Qt client updates an account by deleting it and creating it again
        deleteCmdId = getClient().doDeleteUserAccount(ua.szUsername);
        newCmdId = deleteCmdId > 0 ? getClient().doNewUserAccount(ua) : 0;
        if (newCmdId > 0) {
            savedAccount = ua;
            announce(getString(R.string.useraccount_saving, ua.szUsername));
        } else {
            deleteCmdId = newCmdId = 0;
            announce(getString(R.string.err_useraccount_cmd));
        }
    }

    @Override
    public void onCmdError(int cmdId, ClientErrorMsg errmsg) {
        // TeamTalkService already shows the server's error message
        if (cmdId == deleteCmdId) {
            deleteCmdId = 0;
        } else if (cmdId == newCmdId) {
            newCmdId = 0;
            announce(getString(R.string.err_useraccount_save, savedAccount.szUsername));
        }
    }

    @Override
    public void onCmdSuccess(int cmdId) {
        if (cmdId == deleteCmdId) {
            deleteCmdId = 0;
        } else if (cmdId == newCmdId) {
            newCmdId = 0;
            // keep the dates the server showed in the list
            savedAccount.szLastModified = account.szLastModified;
            savedAccount.szLastLoginTime = account.szLastLoginTime;
            Toast.makeText(this, getString(R.string.useraccount_saved, savedAccount.szUsername),
                    Toast.LENGTH_LONG).show();
            setResult(RESULT_OK, putAccount(new Intent(), savedAccount));
            finish();
        }
    }
}
