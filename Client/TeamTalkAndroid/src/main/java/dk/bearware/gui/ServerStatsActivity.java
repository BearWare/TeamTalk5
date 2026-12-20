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

import android.content.Context;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.format.Formatter;
import android.util.Log;
import android.view.MenuItem;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.TextView;
import android.widget.Toast;

import androidx.appcompat.app.AppCompatActivity;

import java.util.Locale;

import dk.bearware.ClientErrorMsg;
import dk.bearware.ServerStatistics;
import dk.bearware.TeamTalkBase;
import dk.bearware.UserAccount;
import dk.bearware.UserType;
import dk.bearware.backend.TeamTalkConnection;
import dk.bearware.backend.TeamTalkConnectionListener;
import dk.bearware.backend.TeamTalkService;
import dk.bearware.events.ClientEventListener;

/**
 * Server statistics, like the Qt client's ServerStatisticsDlg. Only
 * administrators can query the statistics.
 */
public class ServerStatsActivity extends AppCompatActivity implements
        ClientEventListener.OnCmdErrorListener,
        ClientEventListener.OnCmdServerStatisticsListener,
        TeamTalkConnectionListener {

    private static final String TAG = "ServerStatsActivity";
    private static final long REFRESH_INTERVAL_MSEC = 5000;

    private TeamTalkConnection mConnection;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private ServerStatistics lastStats;
    private int queryCmdId;
    private boolean firstUpdate = true;
    private TextView statusView;
    private CheckBox autoRefresh;

    private final Runnable refreshTimer = this::queryStats;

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
        setContentView(R.layout.activity_server_stats);
        EdgeToEdgeHelper.enableEdgeToEdge(this);
        if (getSupportActionBar() != null)
            getSupportActionBar().setDisplayHomeAsUpEnabled(true);

        statusView = findViewById(R.id.srvstats_status);
        autoRefresh = findViewById(R.id.srvstats_autorefresh);
        autoRefresh.setOnCheckedChangeListener((buttonView, isChecked) -> {
            handler.removeCallbacks(refreshTimer);
            if (isChecked && mConnection.isBound())
                queryStats();
        });
        Button refresh = findViewById(R.id.srvstats_refresh_btn);
        refresh.setOnClickListener(v -> {
            firstUpdate = true;
            queryStats();
        });

        Intent intent = new Intent(this, TeamTalkService.class);
        if (!bindService(intent, mConnection, Context.BIND_AUTO_CREATE)) {
            Log.e(TAG, "Failed to bind to TeamTalk service");
        }
    }

    @Override
    protected void onDestroy() {
        handler.removeCallbacks(refreshTimer);
        if (mConnection.isBound()) {
            getService().getEventHandler().unregisterListener(this);
            unbindService(mConnection);
        }
        super.onDestroy();
    }

    @Override
    public boolean onOptionsItemSelected(MenuItem item) {
        if (item.getItemId() == android.R.id.home) {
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
        service.getEventHandler().registerOnCmdServerStatistics(this, true);
        queryStats();
    }

    @Override
    public void onServiceDisconnected(TeamTalkService service) {
        service.getEventHandler().unregisterListener(this);
    }

    private void queryStats() {
        handler.removeCallbacks(refreshTimer);
        queryCmdId = getClient().doQueryServerStats();
        if (queryCmdId <= 0) {
            queryCmdId = 0;
            statusView.setText(R.string.err_srvstats_query);
        } else if (firstUpdate) {
            statusView.setText(R.string.srvstats_loading);
        }
    }

    private String rxtx(int labelId, long rx, long tx) {
        return getString(labelId) + ": " + getString(R.string.srvstats_rxtx,
                Formatter.formatFileSize(this, rx), Formatter.formatFileSize(this, tx));
    }

    private void setText(int id, String text) {
        TextView view = findViewById(id);
        view.setText(text);
    }

    @Override
    public void onCmdServerStatistics(ServerStatistics stats) {
        long seconds = stats.nUptimeMSec / 1000;
        setText(R.id.srvstats_uptime, getString(R.string.srvstats_uptime,
                seconds / 3600, (seconds / 60) % 60, seconds % 60));
        setText(R.id.srvstats_total, rxtx(R.string.srvstats_total, stats.nTotalBytesRX, stats.nTotalBytesTX));
        setText(R.id.srvstats_voice, rxtx(R.string.srvstats_voice, stats.nVoiceBytesRX, stats.nVoiceBytesTX));
        setText(R.id.srvstats_video, rxtx(R.string.srvstats_video, stats.nVideoCaptureBytesRX, stats.nVideoCaptureBytesTX));
        setText(R.id.srvstats_mediafile, rxtx(R.string.srvstats_mediafile, stats.nMediaFileBytesRX, stats.nMediaFileBytesTX));
        setText(R.id.srvstats_desktop, rxtx(R.string.srvstats_desktop, stats.nDesktopBytesRX, stats.nDesktopBytesTX));

        TextView throughput = findViewById(R.id.srvstats_throughput);
        long diff = lastStats != null ? stats.nUptimeMSec - lastStats.nUptimeMSec : 0;
        if (diff > 0) {
            // bytes per msec is KBytes per second
            double rx = (stats.nTotalBytesRX - lastStats.nTotalBytesRX) / (double) diff;
            double tx = (stats.nTotalBytesTX - lastStats.nTotalBytesTX) / (double) diff;
            throughput.setText(getString(R.string.srvstats_throughput,
                    String.format(Locale.getDefault(), "%.1f", rx),
                    String.format(Locale.getDefault(), "%.1f", tx)));
        } else {
            throughput.setText(R.string.srvstats_throughput_unknown);
        }
        lastStats = stats;

        // only speak the first update, so automatic refresh stays quiet
        if (firstUpdate) {
            firstUpdate = false;
            statusView.setText(R.string.srvstats_updated);
        }

        if (autoRefresh.isChecked())
            handler.postDelayed(refreshTimer, REFRESH_INTERVAL_MSEC);
    }

    @Override
    public void onCmdError(int cmdId, ClientErrorMsg errmsg) {
        if (cmdId == queryCmdId) {
            queryCmdId = 0;
            statusView.setText(R.string.err_srvstats_query);
        }
    }
}
