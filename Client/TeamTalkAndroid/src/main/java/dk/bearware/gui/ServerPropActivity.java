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
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.TextView;
import android.widget.Toast;

import androidx.appcompat.app.AppCompatActivity;

import dk.bearware.ClientErrorMsg;
import dk.bearware.ServerLogEvent;
import dk.bearware.ServerProperties;
import dk.bearware.TeamTalkBase;
import dk.bearware.UserAccount;
import dk.bearware.UserRight;
import dk.bearware.UserType;
import dk.bearware.backend.TeamTalkConnection;
import dk.bearware.backend.TeamTalkConnectionListener;
import dk.bearware.backend.TeamTalkService;
import dk.bearware.events.ClientEventListener;

/**
 * Server properties, like the Qt client's ServerPropertiesDlg. Everything
 * can be edited with USERRIGHT_UPDATE_SERVERPROPERTIES.
 */
public class ServerPropActivity extends AppCompatActivity implements
        ClientEventListener.OnCmdErrorListener,
        ClientEventListener.OnCmdSuccessListener,
        TeamTalkConnectionListener {

    private static final String TAG = "ServerPropActivity";

    // events shown in the server log dialog, same order as the Qt client
    private static final int[] LOG_EVENTS = {
            ServerLogEvent.SERVERLOGEVENT_USER_CONNECTED,
            ServerLogEvent.SERVERLOGEVENT_USER_DISCONNECTED,
            ServerLogEvent.SERVERLOGEVENT_USER_LOGGEDIN,
            ServerLogEvent.SERVERLOGEVENT_USER_LOGGEDOUT,
            ServerLogEvent.SERVERLOGEVENT_USER_LOGINFAILED,
            ServerLogEvent.SERVERLOGEVENT_USER_TIMEDOUT,
            ServerLogEvent.SERVERLOGEVENT_USER_KICKED,
            ServerLogEvent.SERVERLOGEVENT_USER_BANNED,
            ServerLogEvent.SERVERLOGEVENT_USER_UNBANNED,
            ServerLogEvent.SERVERLOGEVENT_USER_UPDATED,
            ServerLogEvent.SERVERLOGEVENT_USER_JOINEDCHANNEL,
            ServerLogEvent.SERVERLOGEVENT_USER_LEFTCHANNEL,
            ServerLogEvent.SERVERLOGEVENT_USER_MOVED,
            ServerLogEvent.SERVERLOGEVENT_USER_TEXTMESSAGE_PRIVATE,
            ServerLogEvent.SERVERLOGEVENT_USER_TEXTMESSAGE_CUSTOM,
            ServerLogEvent.SERVERLOGEVENT_USER_TEXTMESSAGE_CHANNEL,
            ServerLogEvent.SERVERLOGEVENT_USER_TEXTMESSAGE_BROADCAST,
            ServerLogEvent.SERVERLOGEVENT_CHANNEL_CREATED,
            ServerLogEvent.SERVERLOGEVENT_CHANNEL_UPDATED,
            ServerLogEvent.SERVERLOGEVENT_CHANNEL_REMOVED,
            ServerLogEvent.SERVERLOGEVENT_FILE_UPLOADED,
            ServerLogEvent.SERVERLOGEVENT_FILE_DOWNLOADED,
            ServerLogEvent.SERVERLOGEVENT_FILE_DELETED,
            ServerLogEvent.SERVERLOGEVENT_SERVER_UPDATED,
            ServerLogEvent.SERVERLOGEVENT_SERVER_SAVECONFIG,
    };
    private static final int[] LOG_EVENT_NAMES = {
            R.string.srvlog_user_connected,
            R.string.srvlog_user_disconnected,
            R.string.srvlog_user_loggedin,
            R.string.srvlog_user_loggedout,
            R.string.srvlog_user_loginfailed,
            R.string.srvlog_user_timedout,
            R.string.srvlog_user_kicked,
            R.string.srvlog_user_banned,
            R.string.srvlog_user_unbanned,
            R.string.srvlog_user_updated,
            R.string.srvlog_user_joinedchannel,
            R.string.srvlog_user_leftchannel,
            R.string.srvlog_user_moved,
            R.string.srvlog_textmessage_private,
            R.string.srvlog_textmessage_custom,
            R.string.srvlog_textmessage_channel,
            R.string.srvlog_textmessage_broadcast,
            R.string.srvlog_channel_created,
            R.string.srvlog_channel_updated,
            R.string.srvlog_channel_removed,
            R.string.srvlog_file_uploaded,
            R.string.srvlog_file_downloaded,
            R.string.srvlog_file_deleted,
            R.string.srvlog_server_updated,
            R.string.srvlog_server_saveconfig,
    };

    // variables the server replaces in the message of the day
    private static final String[] MOTD_VARIABLES = {
            "%users%", "%admins%", "%uptime%", "%voicerx%", "%voicetx%", "%lastuser%"
    };
    private static final int[] MOTD_VARIABLE_NAMES = {
            R.string.motd_var_users,
            R.string.motd_var_admins,
            R.string.motd_var_uptime,
            R.string.motd_var_voicerx,
            R.string.motd_var_voicetx,
            R.string.motd_var_lastuser,
    };

    private TeamTalkConnection mConnection;
    private final ServerProperties srvprop = new ServerProperties();
    private int logEvents;
    private boolean editable;
    private int updateCmdId;
    private TextView statusView;

    TeamTalkService getService() {
        return mConnection.getService();
    }

    TeamTalkBase getClient() {
        return getService().getTTInstance();
    }

    static boolean canViewServerProperties(UserAccount account) {
        return (account.uUserType & UserType.USERTYPE_ADMIN) != UserType.USERTYPE_NONE ||
                (account.uUserRights & UserRight.USERRIGHT_UPDATE_SERVERPROPERTIES) != UserRight.USERRIGHT_NONE;
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        mConnection = new TeamTalkConnection(this);
        setContentView(R.layout.activity_server_prop);
        EdgeToEdgeHelper.enableEdgeToEdge(this);
        if (getSupportActionBar() != null)
            getSupportActionBar().setDisplayHomeAsUpEnabled(true);

        statusView = findViewById(R.id.srvprop_status);

        Button varButton = findViewById(R.id.srvprop_motd_variable_btn);
        varButton.setOnClickListener(v -> showMotdVariables());
        Button logButton = findViewById(R.id.srvprop_logevents_btn);
        logButton.setOnClickListener(v -> showLogEvents());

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
        getMenuInflater().inflate(R.menu.server_prop, menu);
        return true;
    }

    @Override
    public boolean onPrepareOptionsMenu(Menu menu) {
        menu.findItem(R.id.action_save_srvprop).setVisible(editable).setEnabled(editable);
        return super.onPrepareOptionsMenu(menu);
    }

    @Override
    public boolean onOptionsItemSelected(MenuItem item) {
        int id = item.getItemId();
        if (id == R.id.action_save_srvprop) {
            saveServerProperties();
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
        if (!canViewServerProperties(myuseraccount)) {
            Toast.makeText(this, R.string.err_not_authorized, Toast.LENGTH_LONG).show();
            finish();
            return;
        }
        editable = true;
        service.getEventHandler().registerOnCmdError(this, true);
        service.getEventHandler().registerOnCmdSuccess(this, true);

        service.getTTInstance().getServerProperties(srvprop);
        logEvents = srvprop.uServerLogEvents;
        showServerProperties();
        invalidateOptionsMenu();
    }

    @Override
    public void onServiceDisconnected(TeamTalkService service) {
        service.getEventHandler().unregisterListener(this);
    }

    private void announce(String message) {
        statusView.setText(message);
    }

    private void setNumber(int id, int value) {
        EditText edit = findViewById(id);
        edit.setText(String.valueOf(value));
    }

    private void showServerProperties() {
        TextView version = findViewById(R.id.srvprop_version);
        version.setText(getString(R.string.srvprop_version, srvprop.szServerVersion, srvprop.szServerProtocolVersion));

        EditText name = findViewById(R.id.srvprop_name);
        name.setText(srvprop.szServerName);
        EditText motd = findViewById(R.id.srvprop_motd);
        // the raw text keeps the variables, e.g. %users%
        motd.setText(srvprop.szMOTDRaw);
        setNumber(R.id.srvprop_maxusers, srvprop.nMaxUsers);
        setNumber(R.id.srvprop_usertimeout, srvprop.nUserTimeout);
        CheckBox autosave = findViewById(R.id.srvprop_autosave);
        autosave.setChecked(srvprop.bAutoSave);
        setNumber(R.id.srvprop_maxloginattempts, srvprop.nMaxLoginAttempts);
        setNumber(R.id.srvprop_maxiplogins, srvprop.nMaxLoginsPerIPAddress);
        setNumber(R.id.srvprop_logindelay, srvprop.nLoginDelayMSec);
        // shown in KBytes/sec like the Qt client
        setNumber(R.id.srvprop_voicetx, srvprop.nMaxVoiceTxPerSecond / 1024);
        setNumber(R.id.srvprop_videotx, srvprop.nMaxVideoCaptureTxPerSecond / 1024);
        setNumber(R.id.srvprop_mediafiletx, srvprop.nMaxMediaFileTxPerSecond / 1024);
        setNumber(R.id.srvprop_desktoptx, srvprop.nMaxDesktopTxPerSecond / 1024);
        setNumber(R.id.srvprop_totaltx, srvprop.nMaxTotalTxPerSecond / 1024);
        setNumber(R.id.srvprop_tcpport, srvprop.nTcpPort);
        setNumber(R.id.srvprop_udpport, srvprop.nUdpPort);
        updateLogEventsButton();
        setTitle(getString(R.string.srvprop_title, srvprop.szServerName));
    }

    private void updateLogEventsButton() {
        int count = 0;
        for (int event : LOG_EVENTS) {
            if ((logEvents & event) != 0)
                count++;
        }
        Button logButton = findViewById(R.id.srvprop_logevents_btn);
        logButton.setText(getString(R.string.srvprop_logevents_count, count, LOG_EVENTS.length));
    }

    private void showMotdVariables() {
        String[] names = new String[MOTD_VARIABLES.length];
        for (int i = 0; i < names.length; i++)
            names[i] = getString(MOTD_VARIABLE_NAMES[i]) + " (" + MOTD_VARIABLES[i] + ")";
        new AlertDialog.Builder(this)
                .setTitle(R.string.srvprop_motd_insert_variable)
                .setItems(names, (dialog, which) -> {
                    EditText motd = findViewById(R.id.srvprop_motd);
                    int start = Math.max(motd.getSelectionStart(), 0);
                    int end = Math.max(motd.getSelectionEnd(), 0);
                    motd.getText().replace(Math.min(start, end), Math.max(start, end), MOTD_VARIABLES[which]);
                    motd.requestFocus();
                    motd.announceForAccessibility(getString(R.string.srvprop_motd_variable_inserted, getString(MOTD_VARIABLE_NAMES[which])));
                })
                .setNegativeButton(android.R.string.cancel, null)
                .show();
    }

    private void showLogEvents() {
        String[] names = new String[LOG_EVENTS.length];
        boolean[] checked = new boolean[LOG_EVENTS.length];
        for (int i = 0; i < LOG_EVENTS.length; i++) {
            names[i] = getString(LOG_EVENT_NAMES[i]);
            checked[i] = (logEvents & LOG_EVENTS[i]) != 0;
        }
        new AlertDialog.Builder(this)
                .setTitle(R.string.srvprop_logevents)
                .setMultiChoiceItems(names, checked, (dialog, which, isChecked) -> checked[which] = isChecked)
                .setPositiveButton(android.R.string.ok, (dialog, which) -> {
                    // only touch the events listed here, keep unknown bits
                    for (int i = 0; i < LOG_EVENTS.length; i++) {
                        if (checked[i])
                            logEvents |= LOG_EVENTS[i];
                        else
                            logEvents &= ~LOG_EVENTS[i];
                    }
                    updateLogEventsButton();
                })
                .setNegativeButton(android.R.string.cancel, null)
                .show();
    }

    // Returns null and announces the error if the field isn't a valid number.
    private Integer readNumber(int id, int labelId) {
        EditText edit = findViewById(id);
        try {
            int value = Integer.parseInt(edit.getText().toString().trim());
            if (value >= 0)
                return value;
        } catch (NumberFormatException ignored) {
        }
        String err = getString(R.string.err_srvprop_number, getString(labelId));
        edit.setError(err);
        edit.requestFocus();
        announce(err);
        return null;
    }

    private void saveServerProperties() {
        Integer maxusers = readNumber(R.id.srvprop_maxusers, R.string.srvprop_maxusers);
        if (maxusers == null) return;
        Integer usertimeout = readNumber(R.id.srvprop_usertimeout, R.string.srvprop_usertimeout);
        if (usertimeout == null) return;
        Integer maxloginattempts = readNumber(R.id.srvprop_maxloginattempts, R.string.srvprop_maxloginattempts);
        if (maxloginattempts == null) return;
        Integer maxiplogins = readNumber(R.id.srvprop_maxiplogins, R.string.srvprop_maxiplogins);
        if (maxiplogins == null) return;
        Integer logindelay = readNumber(R.id.srvprop_logindelay, R.string.srvprop_logindelay);
        if (logindelay == null) return;
        Integer voicetx = readNumber(R.id.srvprop_voicetx, R.string.srvprop_voicetx);
        if (voicetx == null) return;
        Integer videotx = readNumber(R.id.srvprop_videotx, R.string.srvprop_videotx);
        if (videotx == null) return;
        Integer mediafiletx = readNumber(R.id.srvprop_mediafiletx, R.string.srvprop_mediafiletx);
        if (mediafiletx == null) return;
        Integer desktoptx = readNumber(R.id.srvprop_desktoptx, R.string.srvprop_desktoptx);
        if (desktoptx == null) return;
        Integer totaltx = readNumber(R.id.srvprop_totaltx, R.string.srvprop_totaltx);
        if (totaltx == null) return;
        Integer tcpport = readNumber(R.id.srvprop_tcpport, R.string.srvprop_tcpport);
        if (tcpport == null) return;
        Integer udpport = readNumber(R.id.srvprop_udpport, R.string.srvprop_udpport);
        if (udpport == null) return;

        EditText name = findViewById(R.id.srvprop_name);
        EditText motd = findViewById(R.id.srvprop_motd);
        CheckBox autosave = findViewById(R.id.srvprop_autosave);

        srvprop.szServerName = name.getText().toString();
        srvprop.szMOTDRaw = motd.getText().toString();
        srvprop.nMaxUsers = maxusers;
        srvprop.nUserTimeout = usertimeout;
        srvprop.bAutoSave = autosave.isChecked();
        srvprop.nMaxLoginAttempts = maxloginattempts;
        srvprop.nMaxLoginsPerIPAddress = maxiplogins;
        srvprop.nLoginDelayMSec = logindelay;
        srvprop.nMaxVoiceTxPerSecond = voicetx * 1024;
        srvprop.nMaxVideoCaptureTxPerSecond = videotx * 1024;
        srvprop.nMaxMediaFileTxPerSecond = mediafiletx * 1024;
        srvprop.nMaxDesktopTxPerSecond = desktoptx * 1024;
        srvprop.nMaxTotalTxPerSecond = totaltx * 1024;
        srvprop.nTcpPort = tcpport;
        srvprop.nUdpPort = udpport;
        srvprop.uServerLogEvents = logEvents;

        updateCmdId = getClient().doUpdateServer(srvprop);
        if (updateCmdId > 0) {
            announce(getString(R.string.srvprop_saving));
        } else {
            updateCmdId = 0;
            announce(getString(R.string.err_srvprop_update));
        }
    }

    @Override
    public void onCmdError(int cmdId, ClientErrorMsg errmsg) {
        // TeamTalkService already shows the server's error message
        if (cmdId == updateCmdId) {
            updateCmdId = 0;
            announce(getString(R.string.err_srvprop_update));
        }
    }

    @Override
    public void onCmdSuccess(int cmdId) {
        if (cmdId == updateCmdId) {
            updateCmdId = 0;
            Toast.makeText(this, R.string.srvprop_saved, Toast.LENGTH_LONG).show();
            finish();
        }
    }
}
