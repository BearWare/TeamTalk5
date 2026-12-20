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

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.res.Configuration;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.media.MediaPlayer;
import android.media.SoundPool;
import android.net.Uri;
import android.os.AsyncTask;
import android.os.Build;
import android.os.Bundle;
import android.os.CountDownTimer;
import android.os.PowerManager;
import android.os.PowerManager.WakeLock;
import android.os.Vibrator;
import android.provider.OpenableColumns;
import android.text.InputType;
import android.text.TextUtils;
import android.util.Log;
import android.util.SparseArray;
import android.util.SparseIntArray;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.View;
import android.view.View.OnClickListener;
import android.view.View.OnTouchListener;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.BaseAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.ExpandableListView;
import android.widget.GridLayout;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.ListView;
import android.widget.PopupMenu;
import android.widget.PopupMenu.OnMenuItemClickListener;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.RelativeLayout;
import android.widget.SeekBar;
import android.widget.TextView;
import android.widget.Toast;

import androidx.annotation.NonNull;
import androidx.annotation.OptIn;
import androidx.appcompat.app.ActionBar;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.app.NotificationCompat;
import androidx.core.view.ViewCompat;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentManager;
import androidx.fragment.app.FragmentPagerAdapter;
import androidx.fragment.app.ListFragment;
import androidx.viewpager.widget.ViewPager;
import androidx.activity.OnBackPressedCallback;

import com.google.android.material.tabs.TabLayout;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Optional;
import java.util.Vector;

import dk.bearware.Channel;
import dk.bearware.ChannelType;
import dk.bearware.ClientFlag;
import dk.bearware.ClientStatistics;
import dk.bearware.Constants;
import dk.bearware.RemoteFile;
import dk.bearware.ServerProperties;
import dk.bearware.SoundDeviceConstants;
import dk.bearware.SoundLevel;
import dk.bearware.StreamType;
import dk.bearware.Subscription;
import dk.bearware.TeamTalkBase;
import dk.bearware.TextMessage;
import dk.bearware.TextMsgType;
import dk.bearware.User;
import dk.bearware.UserAccount;
import dk.bearware.UserRight;
import dk.bearware.UserState;
import dk.bearware.UserType;
import dk.bearware.VideoCodec;
import dk.bearware.VideoFrame;
import dk.bearware.MediaFileStatus;
import dk.bearware.MediaFileInfo;
import dk.bearware.MediaFilePlayback;
import dk.bearware.MediaFilePlaybackConstants;
import dk.bearware.backend.CommunicationDeviceHelper;
import dk.bearware.backend.OnVoiceTransmissionToggleListener;
import dk.bearware.backend.TeamTalkConnection;
import dk.bearware.backend.TeamTalkConnectionListener;
import dk.bearware.backend.TeamTalkConstants;
import dk.bearware.backend.TeamTalkService;
import dk.bearware.data.FileListAdapter;
import dk.bearware.data.MediaAdapter;
import dk.bearware.data.MyTextMessage;
import dk.bearware.data.Permissions;
import dk.bearware.data.Preferences;
import dk.bearware.data.ServerEntry;
import dk.bearware.data.TTSWrapper;
import dk.bearware.data.TextMessageAdapter;
import dk.bearware.events.ClientEventListener;
import dk.bearware.utils.PrefsHelper;

public class MainActivity
extends AppCompatActivity
        implements TeamTalkConnectionListener,
        OnMenuItemClickListener,
        SensorEventListener,
        OnVoiceTransmissionToggleListener,
        TeamTalkService.OnVideoCaptureStateListener,
        ClientEventListener.OnUserVideoCaptureListener,
        ClientEventListener.OnConnectionLostListener,
        ClientEventListener.OnCmdProcessingListener,
        ClientEventListener.OnCmdMyselfLoggedInListener,
        ClientEventListener.OnCmdMyselfLoggedOutListener,
        ClientEventListener.OnCmdMyselfKickedFromChannelListener,
        ClientEventListener.OnCmdUserUpdateListener,
        ClientEventListener.OnCmdUserLeftChannelListener,
        ClientEventListener.OnCmdChannelNewListener,
        ClientEventListener.OnCmdUserTextMessageListener,
        ClientEventListener.OnCmdUserJoinedChannelListener,
        ClientEventListener.OnCmdChannelRemoveListener,
        ClientEventListener.OnCmdChannelUpdateListener,
        ClientEventListener.OnCmdUserLoggedOutListener,
        ClientEventListener.OnCmdUserLoggedInListener,
        ClientEventListener.OnCmdFileRemoveListener,
        ClientEventListener.OnUserStateChangeListener,
        ClientEventListener.OnVoiceActivationListener,
        ClientEventListener.OnCmdFileNewListener {

    SectionsPagerAdapter mSectionsPagerAdapter;

    /**
     * The {@link ViewPager} that will host the section contents.
     */
    ViewPager mViewPager;
    TabLayout mTabLayout;

    public static final String TAG = "bearware";
    private static final String MSG_NOTIFICATION_CHANNEL_ID = "TT_PM";

    public final int REQUEST_EDITCHANNEL = 1,
                     REQUEST_NEWCHANNEL = 2,
                     REQUEST_EDITUSER = 3,
                     REQUEST_SELECT_FILE = 4;

    private static final String KEY_CURRENT_CHANNEL_ID = "current_channel_id";
    private static final int LAYOUT_NORMAL = 0;
    private static final int LAYOUT_COMPACT = 1;
    private static final int LAYOUT_ULTRA_COMPACT = 2;

    CountDownTimer stats_timer = null;
    TeamTalkConnection mConnection;
    private boolean serviceBindRequested = false;
    private int savedChannelId = 0;
    private int currentLayoutMode = LAYOUT_NORMAL;
    private boolean currentScrollableTabs = false;
    private boolean currentShowStats = true;
    private int defaultIconBtnPaddingLeft, defaultIconBtnPaddingTop,
                defaultIconBtnPaddingRight, defaultIconBtnPaddingBottom;
    private ImageView.ScaleType defaultIconScaleType;
    private int defaultTabPaddingTop, defaultTabPaddingBottom;

    // The channel currently being displayed
    Channel curchannel;
    // The channel we're currently in
    Channel mychannel;

    SparseArray<CmdComplete> activecmds = new SparseArray<>();

    ChannelListAdapter channelsAdapter;
    FileListAdapter filesAdapter;
    TextMessageAdapter textmsgAdapter;
    final Map<Integer, Vector<MyTextMessage>> txtmsgMergeBuffer = new HashMap<>();
    MediaAdapter mediaAdapter;
    TTSWrapper ttsWrapper = null;
    AccessibilityAssistant accessibilityAssistant;
    AudioManager audioManager;
    boolean microphoneSelected;
    AudioDeviceCallback audioDeviceCallback;
    SoundPool audioIcons;
    NotificationManager notificationManager;
    WakeLock wakeLock, proximityWakeLock;
    boolean restarting;
    SensorManager mSensorManager;
    Sensor mSensor;
    boolean isProximitySensorRegistered = false;
    Map<Integer, User> users = new HashMap<>();

    static final String MESSAGE_NOTIFICATION_TAG = "incoming_message";

    final int SOUND_VOICETXON = 1,
              SOUND_VOICETXOFF = 2,
              SOUND_USERMSG = 3,
              SOUND_CHANMSG = 4,
              SOUND_BCASTMSG = 5,
              SOUND_SERVERLOST = 6,
              SOUND_FILESUPDATE = 7,
              SOUND_VOXENABLE = 8,
              SOUND_VOXDISABLE = 9,
              SOUND_VOXON = 10,
              SOUND_VOXOFF = 11,
              SOUND_TXREADY = 12,
              SOUND_TXSTOP = 13,
              SOUND_USERJOIN = 14,
              SOUND_USERLEFT = 15,
              SOUND_USERLOGGEDIN = 16,
              SOUND_USERLOGGEDOFF = 17,
              SOUND_INTERCEPTON = 18,
              SOUND_INTERCEPTOFF = 19,
              SOUND_TYPING = 20,
              SOUND_CHANMSGSENT = 21;
    
    SparseIntArray sounds = new SparseIntArray();

    private Context ctx;
    private PrefsHelper prefs;
    private Bitmap localPreviewBitmap;
    private Dialog fullscreenDialog;
    private boolean fullscreenSelfMode;
    private boolean fullscreenFillScreen;
    private ImageView fullscreenVideoImage;
    private ImageView fullscreenPipPreviewView;
    private Button fullscreenScaleBtn;
    private Button fullscreenToggleVideoBtn;
    private Button fullscreenSwitchCameraBtn;

    public ChannelListAdapter getChannelsAdapter() {
        return channelsAdapter;
    }
    
    public FileListAdapter getFilesAdapter() {
        return filesAdapter;
    }

    public TextMessageAdapter getTextMessagesAdapter() {
        return textmsgAdapter;
    }
    
    public MediaAdapter getMediaAdapter() {
        return mediaAdapter;
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        ctx = getApplicationContext();
        prefs = new PrefsHelper(ctx);

        mConnection = new TeamTalkConnection(this);
        setContentView(R.layout.activity_main);
        EdgeToEdgeHelper.enableEdgeToEdge(this);

        String serverName = getIntent().getStringExtra(ServerEntry.KEY_SERVERNAME);
        if ((serverName != null) && !serverName.isEmpty())
            setTitle(serverName);
        ActionBar ab = getSupportActionBar();
        if (ab != null)
            ab.setDisplayHomeAsUpEnabled(true);

        mSensorManager = (SensorManager) getSystemService(SENSOR_SERVICE);
        mSensor = mSensorManager.getDefaultSensor(Sensor.TYPE_PROXIMITY);
        restarting = (savedInstanceState != null);
        if (savedInstanceState != null) {
            savedChannelId = savedInstanceState.getInt(KEY_CURRENT_CHANNEL_ID, 0);
        }
        accessibilityAssistant = new AccessibilityAssistant(this);
        audioManager = (AudioManager) getSystemService(Context.AUDIO_SERVICE);
        if (CommunicationDeviceHelper.isSupported()) {
            // select the microphone again when it is plugged in, or fall back when it is removed
            audioDeviceCallback = new AudioDeviceCallback() {
                @Override
                public void onAudioDevicesAdded(AudioDeviceInfo[] addedDevices) {
                    if (mConnection.isBound())
                        adjustSoundSystem();
                }

                @Override
                public void onAudioDevicesRemoved(AudioDeviceInfo[] removedDevices) {
                    if (mConnection.isBound())
                        adjustSoundSystem();
                }
            };
            audioManager.registerAudioDeviceCallback(audioDeviceCallback, null);
        }
        notificationManager = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        wakeLock = ((PowerManager)getSystemService(Context.POWER_SERVICE)).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, TAG + ":TeamTalk5");
        proximityWakeLock = ((PowerManager)getSystemService(Context.POWER_SERVICE)).newWakeLock(PowerManager.PROXIMITY_SCREEN_OFF_WAKE_LOCK, TAG + ":TeamTalk5");
        wakeLock.setReferenceCounted(false);
        proximityWakeLock.setReferenceCounted(false);

        channelsAdapter = new ChannelListAdapter(this.getBaseContext());
        filesAdapter = new FileListAdapter(this, this, accessibilityAssistant);
        textmsgAdapter = new TextMessageAdapter(this, accessibilityAssistant);
        mediaAdapter = new MediaAdapter(this.getBaseContext());
        mediaAdapter.setOnMediaFullscreenListener(new MediaAdapter.OnMediaFullscreenListener() {
            @Override
            public void onRequestFullscreen(int sessionId, String displayName) {
                openRemoteVideoFullscreen(sessionId, displayName);
            }

            @Override
            public void onFullscreenSessionEnded() {
                if (fullscreenDialog != null && fullscreenDialog.isShowing() && !fullscreenSelfMode) {
                    announceVideoStatus(R.string.video_stream_ended);
                    closeFullscreenVideo();
                }
            }
        });
        
        // Create the adapter that will return a fragment for each of the five
        // primary sections of the app.
        mSectionsPagerAdapter = new SectionsPagerAdapter(getSupportFragmentManager());
        mTabLayout = findViewById(R.id.tab_layout);

        // Set up the ViewPager with the sections adapter.
        mViewPager = findViewById(R.id.pager);
        mViewPager.setAdapter(mSectionsPagerAdapter);
        mViewPager.addOnPageChangeListener(mSectionsPagerAdapter);
        mTabLayout.setupWithViewPager(mViewPager);

        setupButtons();

        ImageButton speakerBtn = findViewById(R.id.speakerBtn);
        defaultIconBtnPaddingLeft = speakerBtn.getPaddingLeft();
        defaultIconBtnPaddingTop = speakerBtn.getPaddingTop();
        defaultIconBtnPaddingRight = speakerBtn.getPaddingRight();
        defaultIconBtnPaddingBottom = speakerBtn.getPaddingBottom();
        defaultIconScaleType = speakerBtn.getScaleType();
        defaultTabPaddingTop = mTabLayout.getPaddingTop();
        defaultTabPaddingBottom = mTabLayout.getPaddingBottom();

        View mainRoot = findViewById(R.id.main_root_layout);
        mainRoot.addOnLayoutChangeListener((v, left, top, right, bottom,
                                            oldLeft, oldTop, oldRight, oldBottom) -> {
            int widthPx = right - left;
            int heightPx = bottom - top;
            if (widthPx > 0 && heightPx > 0 &&
                (widthPx != (oldRight - oldLeft) || heightPx != (oldBottom - oldTop))) {
                v.post(() -> updateLayoutFromRoot(v));
            }
        });

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            final MediaPlayer mMediaPlayer = MediaPlayer.create(ctx, R.raw.silence);
            if (mMediaPlayer != null) {
                mMediaPlayer.setOnCompletionListener(mediaPlayer -> mMediaPlayer.release());
                mMediaPlayer.start();
            }
        }
        getOnBackPressedDispatcher().addCallback(this, new OnBackPressedCallback(true) {
            @Override
            public void handleOnBackPressed() {
                handleBackNavigation();
            }
        });
    }

    @Override
    protected void onSaveInstanceState(@NonNull Bundle outState) {
        super.onSaveInstanceState(outState);
        if (curchannel != null) {
            outState.putInt(KEY_CURRENT_CHANNEL_ID, curchannel.nChannelID);
        }
    }

    @Override
    public void onConfigurationChanged(@NonNull Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        ViewCompat.requestApplyInsets(getWindow().getDecorView());
        View mainRoot = findViewById(R.id.main_root_layout);
        if (mainRoot != null) {
            mainRoot.post(() -> updateLayoutFromRoot(mainRoot));
        }
    }

    @Override
    public void onMultiWindowModeChanged(boolean isInMultiWindowMode, @NonNull Configuration newConfig) {
        super.onMultiWindowModeChanged(isInMultiWindowMode, newConfig);
        ViewCompat.requestApplyInsets(getWindow().getDecorView());
        View mainRoot = findViewById(R.id.main_root_layout);
        if (mainRoot != null) {
            mainRoot.post(() -> updateLayoutFromRoot(mainRoot));
        }
    }

    private void updateLayoutFromRoot(View mainRoot) {
        if (mainRoot == null)
            return;
        int widthPx = mainRoot.getWidth();
        int heightPx = mainRoot.getHeight();
        if (widthPx <= 0 || heightPx <= 0)
            return;
        float density = getResources().getDisplayMetrics().density;
        int widthDp = Math.round(widthPx / density);
        int heightDp = Math.round(heightPx / density);
        updateLayoutForDimensions(widthDp, heightDp);
    }

    private static GridLayout.LayoutParams gridParams(int width, int height,
                                                      int row, int col,
                                                      float colWeight, int gravity) {
        GridLayout.Spec rowSpec = GridLayout.spec(row);
        GridLayout.Spec colSpec = (colWeight > 0f)
                ? GridLayout.spec(col, colWeight)
                : GridLayout.spec(col);
        GridLayout.LayoutParams lp = new GridLayout.LayoutParams(rowSpec, colSpec);
        lp.width = width;
        lp.height = height;
        lp.setGravity(gravity);
        return lp;
    }

    private void updateLayoutForDimensions(int widthDp, int heightDp) {
        if (widthDp <= 0 || heightDp <= 0)
            return;
        int mode;
        if (heightDp < 230) {
            mode = LAYOUT_ULTRA_COMPACT;
        } else if (heightDp < 430 || widthDp < 300) {
            mode = LAYOUT_COMPACT;
        } else {
            mode = LAYOUT_NORMAL;
        }
        boolean scrollableTabs = (mode == LAYOUT_ULTRA_COMPACT) || (widthDp < 360);
        boolean showStats = (mode == LAYOUT_NORMAL) ||
                            (mode == LAYOUT_COMPACT && widthDp >= 520);

        if (mode == currentLayoutMode &&
            scrollableTabs == currentScrollableTabs &&
            showStats == currentShowStats) {
            return;
        }

        currentLayoutMode = mode;
        currentScrollableTabs = scrollableTabs;
        currentShowStats = showStats;

        View statsGrid = findViewById(R.id.stats_grid);
        GridLayout audioGrid = findViewById(R.id.audio_controls_grid);
        View volText = findViewById(R.id.vollevel_text);
        View masterSeek = findViewById(R.id.master_volSeekBar);
        View micText = findViewById(R.id.miclevel_text);
        View micSeek = findViewById(R.id.mic_gainSeekBar);
        ImageButton speakerBtn = findViewById(R.id.speakerBtn);
        ImageButton voxSwitch = findViewById(R.id.voxSwitch);
        Button txBtn = findViewById(R.id.transmit_voice);

        if (statsGrid == null || audioGrid == null || speakerBtn == null || voxSwitch == null || txBtn == null)
            return;

        float density = getResources().getDisplayMetrics().density;
        int dp4 = Math.round(4 * density);

        statsGrid.setVisibility(showStats ? View.VISIBLE : View.GONE);
        mTabLayout.setTabMode(scrollableTabs ? TabLayout.MODE_SCROLLABLE : TabLayout.MODE_FIXED);
        int tabPadTop = (mode == LAYOUT_NORMAL) ? defaultTabPaddingTop : 0;
        int tabPadBottom = (mode == LAYOUT_NORMAL) ? defaultTabPaddingBottom : 0;
        mTabLayout.setPadding(mTabLayout.getPaddingLeft(), tabPadTop, mTabLayout.getPaddingRight(), tabPadBottom);

        audioGrid.setColumnCount(GridLayout.UNDEFINED);
        audioGrid.setRowCount(GridLayout.UNDEFINED);

        if (mode == LAYOUT_NORMAL) {
            RelativeLayout.LayoutParams gridLp = new RelativeLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            gridLp.addRule(RelativeLayout.CENTER_HORIZONTAL);
            gridLp.addRule(RelativeLayout.CENTER_VERTICAL);
            audioGrid.setLayoutParams(gridLp);

            volText.setVisibility(View.VISIBLE);
            masterSeek.setVisibility(View.VISIBLE);
            micText.setVisibility(View.VISIBLE);

            volText.setLayoutParams(gridParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                    0, 0, 0f, Gravity.CENTER));
            masterSeek.setLayoutParams(gridParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                    1, 0, 0f, Gravity.CENTER_HORIZONTAL));
            speakerBtn.setScaleType(defaultIconScaleType);
            speakerBtn.setAdjustViewBounds(false);
            speakerBtn.setPadding(defaultIconBtnPaddingLeft, defaultIconBtnPaddingTop,
                    defaultIconBtnPaddingRight, defaultIconBtnPaddingBottom);
            speakerBtn.setLayoutParams(gridParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                    2, 0, 0f, Gravity.CENTER));

            micText.setLayoutParams(gridParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                    3, 0, 0f, Gravity.CENTER));
            micSeek.setLayoutParams(gridParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                    4, 0, 0f, Gravity.CENTER_HORIZONTAL));
            voxSwitch.setScaleType(defaultIconScaleType);
            voxSwitch.setAdjustViewBounds(false);
            voxSwitch.setPadding(defaultIconBtnPaddingLeft, defaultIconBtnPaddingTop,
                    defaultIconBtnPaddingRight, defaultIconBtnPaddingBottom);
            voxSwitch.setLayoutParams(gridParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                    5, 0, 0f, Gravity.CENTER));

            audioGrid.setColumnCount(1);
            audioGrid.setRowCount(6);

            int txSize = Math.round(100 * density);
            RelativeLayout.LayoutParams txLp = new RelativeLayout.LayoutParams(txSize, txSize);
            txLp.addRule(RelativeLayout.ALIGN_PARENT_END);
            txLp.addRule(RelativeLayout.CENTER_VERTICAL);
            txBtn.setLayoutParams(txLp);
        } else {
            RelativeLayout.LayoutParams gridLp = new RelativeLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            gridLp.addRule(RelativeLayout.CENTER_VERTICAL);
            gridLp.addRule(RelativeLayout.START_OF, R.id.transmit_voice);
            if (showStats) {
                gridLp.addRule(RelativeLayout.END_OF, R.id.stats_grid);
            } else {
                gridLp.addRule(RelativeLayout.ALIGN_PARENT_START);
            }
            gridLp.setMarginEnd(dp4);
            audioGrid.setLayoutParams(gridLp);

            boolean showSliders = (mode == LAYOUT_COMPACT);
            volText.setVisibility(showSliders ? View.VISIBLE : View.GONE);
            masterSeek.setVisibility(showSliders ? View.VISIBLE : View.GONE);
            micText.setVisibility(showSliders ? View.VISIBLE : View.GONE);

            int iconSize = Math.round(40 * density);
            volText.setLayoutParams(gridParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                    0, 0, 1f, Gravity.CENTER_HORIZONTAL));
            masterSeek.setLayoutParams(gridParams(0, ViewGroup.LayoutParams.WRAP_CONTENT,
                    1, 0, 1f, Gravity.FILL_HORIZONTAL));
            speakerBtn.setScaleType(ImageView.ScaleType.FIT_CENTER);
            speakerBtn.setAdjustViewBounds(true);
            speakerBtn.setPadding(dp4, dp4, dp4, dp4);
            speakerBtn.setLayoutParams(gridParams(iconSize, iconSize,
                    2, 0, 1f, Gravity.CENTER_HORIZONTAL));

            micText.setLayoutParams(gridParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                    0, 1, 1f, Gravity.CENTER_HORIZONTAL));
            micSeek.setLayoutParams(gridParams(0, ViewGroup.LayoutParams.WRAP_CONTENT,
                    1, 1, 1f, Gravity.FILL_HORIZONTAL));
            voxSwitch.setScaleType(ImageView.ScaleType.FIT_CENTER);
            voxSwitch.setAdjustViewBounds(true);
            voxSwitch.setPadding(dp4, dp4, dp4, dp4);
            voxSwitch.setLayoutParams(gridParams(iconSize, iconSize,
                    2, 1, 1f, Gravity.CENTER_HORIZONTAL));

            audioGrid.setColumnCount(2);
            audioGrid.setRowCount(3);

            int txWidth = Math.round((mode == LAYOUT_ULTRA_COMPACT ? 64 : 68) * density);
            int txHeight = Math.round((mode == LAYOUT_ULTRA_COMPACT ? 40 : 56) * density);
            RelativeLayout.LayoutParams txLp = new RelativeLayout.LayoutParams(txWidth, txHeight);
            txLp.addRule(RelativeLayout.ALIGN_PARENT_END);
            txLp.addRule(RelativeLayout.CENTER_VERTICAL);
            txBtn.setLayoutParams(txLp);
        }

        if (mode == LAYOUT_ULTRA_COMPACT) {
            micSeek.setVisibility(View.GONE);
        } else if (isServiceBound()) {
            adjustVoiceGain();
        } else {
            micSeek.setVisibility(View.VISIBLE);
        }
    }

    @Override
    public boolean onCreateOptionsMenu(Menu menu) {
        // Inflate the menu; this adds items to the action bar if it is present.
        getMenuInflater().inflate(R.menu.main, menu);
        return true;
    }

    @Override
    public boolean onPrepareOptionsMenu(Menu menu) {
        if (!isServiceBound()) {
            return false;
        }
        UserAccount myuseraccount = new UserAccount();
        getClient().getMyUserAccount(myuseraccount);
        MediaFileInfo mfi = getService().currentMediaFileInfo;
        int flags = getClient().getFlags();
        boolean isPaused = (mfi.nStatus == MediaFileStatus.MFS_PAUSED);
        boolean isStreaming = (flags & ClientFlag.CLIENT_STREAM_AUDIO) == ClientFlag.CLIENT_STREAM_AUDIO || (flags & ClientFlag.CLIENT_STREAM_VIDEO) == ClientFlag.CLIENT_STREAM_VIDEO;
        boolean uploadRight = (myuseraccount.uUserRights & UserRight.USERRIGHT_UPLOAD_FILES) != UserRight.USERRIGHT_NONE;
        boolean broadcastRight = (myuseraccount.uUserRights & UserRight.USERRIGHT_TEXTMESSAGE_BROADCAST) != UserRight.USERRIGHT_NONE;
        boolean isEditable = curchannel != null;
        boolean isJoinable = curchannel != null && getClient().getMyChannelID() != curchannel.nChannelID && curchannel.nMaxUsers > 0;
        boolean isLeaveable = getClient().getMyChannelID() > 0;
        boolean isMyChannel = curchannel != null && getClient().getMyChannelID() == curchannel.nChannelID;
        boolean isVideoTx = getService().isVideoTransmissionEnabled();
        boolean canVideoTx = isLeaveable && ((myuseraccount.uUserRights & UserRight.USERRIGHT_TRANSMIT_VIDEOCAPTURE) != UserRight.USERRIGHT_NONE);
        menu.findItem(R.id.action_toggle_video).setEnabled(canVideoTx || isVideoTx).setVisible(canVideoTx || isVideoTx);
        menu.findItem(R.id.action_toggle_video).setTitle(isVideoTx ? R.string.action_stop_video : R.string.action_start_video);
        boolean canSwitchCam = isVideoTx && getService().hasMultipleCameras();
        menu.findItem(R.id.action_switch_camera).setEnabled(canSwitchCam).setVisible(canSwitchCam);
        menu.findItem(R.id.action_pause).setEnabled(isStreaming).setVisible(isStreaming);
        menu.findItem(R.id.action_pause).setTitle(isPaused ? R.string.action_resume : R.string.action_pause);
        menu.findItem(R.id.action_edit).setEnabled(isEditable).setVisible(isEditable);
        menu.findItem(R.id.action_join).setEnabled(isJoinable).setVisible(isJoinable);
        menu.findItem(R.id.action_leave).setEnabled(isLeaveable).setVisible(isLeaveable);
        menu.findItem(R.id.action_upload).setEnabled(uploadRight).setVisible(uploadRight);
        menu.findItem(R.id.action_broadcast).setEnabled(broadcastRight).setVisible(broadcastRight);
        menu.findItem(R.id.action_stream).setEnabled(isMyChannel).setVisible(isMyChannel);
        menu.findItem(R.id.action_stream).setTitle(isStreaming ? R.string.action_stop : R.string.action_stream);
        return super.onPrepareOptionsMenu(menu);
    }

    @Override
    public boolean onOptionsItemSelected(MenuItem item) {
        AlertDialog.Builder alert = new AlertDialog.Builder(this);
        int itemId = item.getItemId();
        if (itemId == R.id.action_settings) {
            Intent intent = new Intent(MainActivity.this, PreferencesActivity.class);
            startActivity(intent);
            return true;
        } else if (itemId == android.R.id.home) {
            handleBackNavigation();
            return true;
        } else if (!isServiceBound()) {
            return true;
        }
        if (itemId == R.id.action_join) {
            if (curchannel != null)
                joinChannel(curchannel);
        } else if (itemId == R.id.action_leave) {
            leaveChannel();
        } else if (itemId == R.id.action_upload) {
            if ((Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) ?
                requestMediaPermissions() :
                Permissions.READ_EXTERNAL_STORAGE.request(this)) {
                fileSelectionStart();
            }
        } else if (itemId == R.id.action_broadcast) {
            alert.setTitle(R.string.action_broadcast);
            alert.setMessage(R.string.text_broadcast_message);
            final EditText input = new EditText(this);
            input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE);
            alert.setPositiveButton(android.R.string.yes, (dialog, whichButton) -> getClient().doTextMessage(new TextMessage() {{ nMsgType = TextMsgType.MSGTYPE_BROADCAST; szMessage = input.getText().toString(); }}));
            alert.setNegativeButton(android.R.string.no, null);
            alert.setView(input);
            alert.show();
        } else if (itemId == R.id.action_stream) {
            int flags = getClient().getFlags();
            if ((flags & ClientFlag.CLIENT_STREAM_AUDIO) == ClientFlag.CLIENT_STREAM_AUDIO || (flags & ClientFlag.CLIENT_STREAM_VIDEO) == ClientFlag.CLIENT_STREAM_VIDEO) {
                getClient().stopStreamingMediaFileToChannel();
            } else {
                Intent intent = new Intent(MainActivity.this, StreamMediaActivity.class);
                startActivity(intent);
            }
        } else if (itemId == R.id.action_pause) {
            MediaFileInfo mfi = getService().currentMediaFileInfo;
            MediaFilePlayback pb = new MediaFilePlayback();
            VideoCodec vc = new VideoCodec();
            pb.uOffsetMSec = MediaFilePlaybackConstants.TT_MEDIAPLAYBACK_OFFSET_IGNORE;
            pb.bPaused = (mfi.nStatus == MediaFileStatus.MFS_PLAYING);
            getClient().updateStreamingMediaFileToChannel(pb, vc);
        } else if (itemId == R.id.action_edit) {
            if (curchannel != null)
                editChannelProperties(curchannel);
        } else if (itemId == R.id.action_toggle_video) {
            toggleVideoTransmission();
        } else if (itemId == R.id.action_switch_camera) {
            switchCameraTransmission();
        } else if (itemId == R.id.action_newchannel) {
            Intent intent = new Intent(MainActivity.this, ChannelPropActivity.class);

            int parent_chan_id = getClient().getRootChannelID();
            if(curchannel != null)
                parent_chan_id = curchannel.nChannelID;
            intent = intent.putExtra(ChannelPropActivity.EXTRA_PARENTID, parent_chan_id);

            startActivityForResult(intent, REQUEST_NEWCHANNEL);
        } else if (itemId == R.id.action_statusnick) {
            showChangeNicknameStatusDialog();
        } else if (itemId == R.id.action_online_users) {
            Intent intent = new Intent(MainActivity.this, OnlineUsersActivity.class);
            startActivity(intent);
        } else {
            return super.onOptionsItemSelected(item);
        }
        return true;
    }

    private void handleBackNavigation() {
        // 1. Switch to the channels tab if not already
        if (mViewPager.getCurrentItem() != SectionsPagerAdapter.CHANNELS_PAGE) {
            mViewPager.setCurrentItem(SectionsPagerAdapter.CHANNELS_PAGE);
        } 
        
        // 2. Navigate upward safely
        else if (curchannel != null && isServiceBound()) {
            setCurrentChannel(getService().getChannels().get(curchannel.nParentID));
            channelsAdapter.notifyDataSetChanged();
        } 
        
        // 3. Check for active file transfers
        else if (filesAdapter.getActiveTransfersCount() > 0) {
            AlertDialog.Builder alert = new AlertDialog.Builder(this);
            alert.setMessage(R.string.disconnect_alert);
            alert.setPositiveButton(android.R.string.ok, (dialog, whichButton) -> {
                filesAdapter.cancelAllTransfers();
                finish();
            });
            alert.setNegativeButton(android.R.string.cancel, null);
            alert.show();
        } 
        
        // 4. Otherwise, exit
        else {
            finish();
        }
    }

    private void showChangeNicknameStatusDialog() {
        if (!isServiceBound())
            return;
        User myself = getService().getUsers().get(getClient().getMyUserID());
        ServerEntry serverEntry = getService().getServerEntry();
        if (myself == null || serverEntry == null) {
            Toast.makeText(this, R.string.text_con_cmderr, Toast.LENGTH_SHORT).show();
            return;
        }

        final int[] modeValues = {
                TeamTalkConstants.STATUSMODE_AVAILABLE,
                TeamTalkConstants.STATUSMODE_AWAY,
                TeamTalkConstants.STATUSMODE_QUESTION
        };

        int currentMode = myself.nStatusMode & TeamTalkConstants.STATUSMODE_MODE;

        View layout = getLayoutInflater().inflate(R.layout.dialog_change_nickname_status, null);
        EditText nicknameInput = layout.findViewById(R.id.nickname_input);
        EditText statusMessageInput = layout.findViewById(R.id.status_message_input);
        RadioGroup modeGroup = layout.findViewById(R.id.mode_group);

        nicknameInput.setText(serverEntry.nickname);
        nicknameInput.setSelection(nicknameInput.getText().length());
        statusMessageInput.setText(serverEntry.statusmsg);
        statusMessageInput.setSelection(statusMessageInput.getText().length());

        for (int i = 0; i < modeValues.length; i++) {
            if (modeValues[i] == currentMode) {
                modeGroup.check(
                        ((RadioButton) modeGroup.getChildAt(i)).getId());
                break;
            }
        }

        AlertDialog.Builder alert = new AlertDialog.Builder(this);
        alert.setTitle(R.string.action_statusnick);
        alert.setView(layout);
        alert.setPositiveButton(android.R.string.ok, (dialog, which) -> {
            int selectedIndex = modeGroup.indexOfChild(
                    modeGroup.findViewById(modeGroup.getCheckedRadioButtonId()));

            applyNicknameStatusChange(
                    nicknameInput.getText().toString(),
                    modeValues[selectedIndex],
                    statusMessageInput.getText().toString());
        });

        alert.setNegativeButton(android.R.string.cancel, null);
        final AlertDialog dialog = alert.create();
        dialog.show();
        statusMessageInput.setOnEditorActionListener((v, actionId, event) -> {
            if (actionId == EditorInfo.IME_ACTION_DONE || actionId == EditorInfo.IME_NULL) {
                dialog.getButton(DialogInterface.BUTTON_POSITIVE).performClick();
                return true;
            }
            return false;
        });
    }

    private void applyNicknameStatusChange(String nickname, int mode, String statusMessage) {
        if (!isServiceBound())
            return;
        User myself = getService().getUsers().get(getClient().getMyUserID());
        ServerEntry serverEntry = getService().getServerEntry();
        if (myself == null || serverEntry == null)
            return;

        serverEntry.nickname = nickname;
        serverEntry.statusmsg = statusMessage;
        getService().setServerEntry(serverEntry);

        if (TextUtils.isEmpty(nickname)) {
            nickname = prefs.get(Preferences.PREF_GENERAL_NICKNAME, "");
        }

        if (TextUtils.isEmpty(statusMessage)) {
            statusMessage = prefs.get(Preferences.PREF_GENERAL_STATUSMSG, "");
        }

        int statusMode = (myself.nStatusMode & ~TeamTalkConstants.STATUSMODE_MODE) | mode;

        getClient().doChangeNickname(nickname);
        getClient().doChangeStatus(statusMode, statusMessage);
    }

    @Override
    protected void onStart() {
        super.onStart();
        if (ttsWrapper == null)
            ttsWrapper = new TTSWrapper(this, prefs.get("pref_speech_engine", TTSWrapper.defaultEngineName));

        if (!mConnection.isBound()) {
            // Bind to LocalService
            Intent intent = new Intent(ctx, TeamTalkService.class);
            Log.d(TAG, "Binding TeamTalk service");
            serviceBindRequested = bindService(intent, mConnection, Context.BIND_AUTO_CREATE);
            if (!serviceBindRequested)
                Log.e(TAG, "Failed to bind to TeamTalk service");
        }
        else if (isServiceBound()) {
            adjustSoundSystem();
            if (prefs.get(Preferences.PREF_SOUNDSYSTEM_BLUETOOTH_HEADSET, false)) {
                if (Permissions.BLUETOOTH.request(this))
                    getService().watchBluetoothHeadset();
            }
            else getService().unwatchBluetoothHeadset();

            int mastervol = prefs.get(Preferences.PREF_SOUNDSYSTEM_MASTERVOLUME, SoundLevel.SOUND_VOLUME_DEFAULT);
            int gain = prefs.get(Preferences.PREF_SOUNDSYSTEM_MICROPHONEGAIN, SoundLevel.SOUND_GAIN_DEFAULT);
            int voxlevel = prefs.get(Preferences.PREF_SOUNDSYSTEM_VOICEACTIVATION_LEVEL, 5);
            boolean voxState = getService().isVoiceActivationEnabled();
            boolean txState = getService().isVoiceTransmitting();

            // only set volume and gain if tt-instance hasn't already been configured
            if (getClient().getSoundOutputVolume() != mastervol)
                getClient().setSoundOutputVolume(mastervol);
            if (getClient().getSoundInputGainLevel() != gain)
                getClient().setSoundInputGainLevel(gain);
            if (getClient().getVoiceActivationLevel() != voxlevel)
                getClient().setVoiceActivationLevel(voxlevel);

            adjustMuteButton(findViewById(R.id.speakerBtn));
            adjustVoxState(voxState, voxState ? voxlevel : gain);
            adjustTxState(txState);

            final SeekBar masterSeekBar = findViewById(R.id.master_volSeekBar);
            final SeekBar micSeekBar = findViewById(R.id.mic_gainSeekBar);
            masterSeekBar.setProgress(Utils.refVolumeToPercent(getClient().getSoundOutputVolume()));
            if (getService().isVoiceActivationEnabled()) {
                micSeekBar.setProgress(getClient().getVoiceActivationLevel());
            } else {
                micSeekBar.setProgress(Utils.refVolumeToPercent(getClient().getSoundInputGainLevel()));
            }
            TextView volLevel = findViewById(R.id.vollevel_text);
            volLevel.setText(Utils.refVolumeToPercent(mastervol) + "%");
            volLevel.setContentDescription(getString(R.string.speaker_volume_description, volLevel.getText()));
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        boolean proximitySensor = prefs.get("proximity_sensor_checkbox", false);
        if (proximitySensor) {
            mSensorManager.registerListener(this, mSensor, SensorManager.SENSOR_DELAY_NORMAL);
            isProximitySensorRegistered = true;
        }

        if (audioIcons != null)
            audioIcons.release();
        sounds.clear();

        audioIcons = new SoundPool(1, AudioManager.STREAM_MUSIC, 0);

        if (prefs.get("server_lost_audio_icon", true)) {
            sounds.put(SOUND_SERVERLOST, audioIcons.load(ctx, R.raw.serverlost, 1));
        }
        if (prefs.get("rx_tx_audio_icon", true)) {
            sounds.put(SOUND_VOICETXON, audioIcons.load(ctx, R.raw.on, 1));
            sounds.put(SOUND_VOICETXOFF, audioIcons.load(ctx, R.raw.off, 1));
        }
        if (prefs.get("private_message_audio_icon", true)) {
            sounds.put(SOUND_USERMSG, audioIcons.load(ctx, R.raw.user_message, 1));
        }
        if (prefs.get("channel_message_audio_icon", true)) {
            sounds.put(SOUND_CHANMSG, audioIcons.load(ctx, R.raw.channel_message, 1));
        }
        if (prefs.get("channel_message_sent_audio_icon", true)) {
            sounds.put(SOUND_CHANMSGSENT, audioIcons.load(ctx, R.raw.channel_message_sent, 1));
        }
        if (prefs.get("broadcast_message_audio_icon", true)) {
            sounds.put(SOUND_BCASTMSG, audioIcons.load(ctx, R.raw.broadcast_message, 1));
        }
        if (prefs.get("files_updated_audio_icon", true)) {
            sounds.put(SOUND_FILESUPDATE, audioIcons.load(ctx, R.raw.fileupdate, 1));
        }
        if (prefs.get("voiceact_audio_icon", true)) {
            sounds.put(SOUND_VOXENABLE, audioIcons.load(ctx, R.raw.voiceact_enable, 1));
            sounds.put(SOUND_VOXDISABLE, audioIcons.load(ctx, R.raw.voiceact_disable, 1));
        }
        if (prefs.get("voiceact_triggered_icon", true)) {
            sounds.put(SOUND_VOXON, audioIcons.load(ctx, R.raw.voiceact_on, 1));
            sounds.put(SOUND_VOXOFF, audioIcons.load(ctx, R.raw.voiceact_off, 1));
        }
        if (prefs.get("typing_icon", true)) {
            sounds.put(SOUND_TYPING, audioIcons.load(ctx, R.raw.typing, 1));
        }
        if (prefs.get("intercept_audio_icon", true)) {
            sounds.put(SOUND_INTERCEPTON, audioIcons.load(ctx, R.raw.intercept, 1));
            sounds.put(SOUND_INTERCEPTOFF, audioIcons.load(ctx, R.raw.interceptend, 1));
        }
        if (prefs.get("transmitready_icon", true)) {
            sounds.put(SOUND_TXREADY, audioIcons.load(ctx, R.raw.txqueue_start, 1));
            sounds.put(SOUND_TXSTOP, audioIcons.load(ctx, R.raw.txqueue_stop, 1));
        }
        if (prefs.get("userjoin_icon", true)) {
            sounds.put(SOUND_USERJOIN, audioIcons.load(ctx, R.raw.user_join, 1));
        }
        if (prefs.get("userleft_icon", true)) {
            sounds.put(SOUND_USERLEFT, audioIcons.load(ctx, R.raw.user_left, 1));
        }
        if (prefs.get("userloggedin_icon", true)) {
            sounds.put(SOUND_USERLOGGEDIN, audioIcons.load(ctx, R.raw.logged_on, 1));
        }
        if (prefs.get("userloggedoff_icon", true)) {
            sounds.put(SOUND_USERLOGGEDOFF, audioIcons.load(ctx, R.raw.logged_off, 1));
        }

        getTextMessagesAdapter().showLogMessages(prefs.get("show_log_messages", true));

        getWindow().getDecorView().setKeepScreenOn(prefs.get("keep_screen_on_checkbox", false));

        createStatusTimer();
        ttsWrapper.useAnnouncements = prefs.get("pref_use_announcements", false);
        ttsWrapper.setAccessibilityStream(prefs.get("pref_a11y_volume", false));
        ttsWrapper.switchEngine(prefs.get("pref_speech_engine", TTSWrapper.defaultEngineName));
    }

    @Override
    protected void onPause() {
        super.onPause();
        if (stats_timer != null) {
            stats_timer.cancel();
            stats_timer = null;
        }
    }

    @Override
    protected void onStop() {
        super.onStop();
        // Cleanup resources
        if (isFinishing()) {
            if (audioIcons != null) {
                audioIcons.release();
                audioIcons = null;
            }
            if (ttsWrapper != null) {
                ttsWrapper.shutdown();
                ttsWrapper = null;
            }

            audioManager.setMode(AudioManager.MODE_NORMAL);

            // Unbind from the service
            if (mConnection.isBound()) {
                Log.d(TAG, "Unbinding TeamTalk service");
                getService().disablePhoneCallReaction();
                getService().unwatchBluetoothHeadset();
                getService().resetState();

                onServiceDisconnected(getService());
                unbindService(mConnection);
                mConnection.setBound(false);
                serviceBindRequested = false;
            }
            notificationManager.cancelAll();
            mViewPager.removeOnPageChangeListener(mSectionsPagerAdapter);
        }
    }

    @Override
    protected void onDestroy() {
        closeFullscreenVideo();
        if (stats_timer != null) {
            stats_timer.cancel();
            stats_timer = null;
        }
        if (audioIcons != null) {
            audioIcons.release();
            audioIcons = null;
        }
        if (ttsWrapper != null) {
            ttsWrapper.shutdown();
            ttsWrapper = null;
        }
        if (mViewPager != null && mSectionsPagerAdapter != null) {
            mViewPager.removeOnPageChangeListener(mSectionsPagerAdapter);
        }
        super.onDestroy();

        if (audioDeviceCallback != null)
            audioManager.unregisterAudioDeviceCallback(audioDeviceCallback);

        if (isProximitySensorRegistered) {
            mSensorManager.unregisterListener(this);
            isProximitySensorRegistered = false;
        }
        // Unbind from the service
        if (mConnection.isBound()) {
            Log.d(TAG, "Unbinding TeamTalk service");
            // no double unregister on ttservice (see onStop())
            onServiceDisconnected(getService());
            unbindService(mConnection);
            mConnection.setBound(false);
            serviceBindRequested = false;
        } else if (serviceBindRequested) {
            try {
                unbindService(mConnection);
            } catch (IllegalArgumentException ignored) {
            }
            serviceBindRequested = false;
        }

        Log.d(TAG, "Activity destroyed " + this.hashCode());
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if ((requestCode == REQUEST_SELECT_FILE) && (resultCode == RESULT_OK)) {
            Uri uri = data.getData();
            String path = AbsolutePathHelper.getRealPath(this.getBaseContext(), uri);
            if (path != null) {
                File localFile = new File(path);
                if (localFile.canRead()) {
                    startFileUpload(path);
                } else {
                    new FileCopyingTask().execute(uri);
                }
            } else {
                new FileCopyingTask().execute(uri);
            }
        } else {
            super.onActivityResult(requestCode, resultCode, data);
        }
    }

    private boolean startFileUpload(String path) {
        if (!isServiceBound() || curchannel == null) {
            return false;
        }
        String remoteName = filesAdapter.getRemoteName(path);
        if (remoteName != null) {
            Toast.makeText(this, getString(R.string.remote_file_exists, remoteName), Toast.LENGTH_LONG).show();
        } else if (getClient().doSendFile(curchannel.nChannelID, path) <= 0) {
            Toast.makeText(this, getString(R.string.upload_failed, path), Toast.LENGTH_LONG).show();
        } else {
            Toast.makeText(this, R.string.upload_started, Toast.LENGTH_SHORT).show();
            return true;
        }
        return false;
    }


    private class FileCopyingTask extends AsyncTask<Uri, Void, String> {

        @Override
        protected String doInBackground(Uri... uris) {
            Uri uri = uris[0];
            Cursor cursor = getContentResolver().query(uri, null, null, null, null);
            int columnIndex = ((cursor != null) && cursor.moveToFirst()) ? cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME) : -1;
            if (columnIndex >= 0) {
                File transitFile = new File(getCacheDir(), cursor.getString(columnIndex));
                cursor.close();
                try {
                    if (((!transitFile.exists()) || transitFile.delete()) && transitFile.createNewFile()) {
                        transitFile.deleteOnExit();
                    } else {
                        return null;
                    }
                } catch (Exception ex) {
                    return null;
                }
                try (InputStream src = getContentResolver().openInputStream(uri);
                     FileOutputStream dest = new FileOutputStream(transitFile)) {
                    byte[] buffer = new byte[1024];
                    int read;
                    while ((read = src.read(buffer)) > 0) {
                        dest.write(buffer, 0, read);
                    }
                } catch (Exception ex) {
                    return null;
                }
                return transitFile.getPath();
            } else if (cursor != null) {
                cursor.close();
            }
            return null;
        }

        @Override
        protected void onPostExecute(String path) {
            if ((path != null) && !startFileUpload(path)) {
                File transitFile = new File(path);
                transitFile.delete();
            }
        }

    }


    public void onAccuracyChanged(Sensor sensor, int accuracy) {
    }

    public void onSensorChanged(SensorEvent event) {
        boolean proximitySensor = prefs.get("proximity_sensor_checkbox", false);
        if (proximitySensor && (mConnection != null) && mConnection.isBound() && !getService().isInPhoneCall()) {
            if (event.values[0] == 0) {
                proximityWakeLock.acquire();
                audioManager.setMode(AudioManager.MODE_IN_COMMUNICATION);
                audioManager.setSpeakerphoneOn(false);
                getService().enableVoiceTransmission(true);
            } else {
                proximityWakeLock.release();
                adjustSoundSystem();
                if (getService().isVoiceTransmissionEnabled())
                    getService().enableVoiceTransmission(false);
            }
        }
    }

    ChannelsSectionFragment channelsFragment;
    ChatSectionFragment chatFragment;
    VidcapSectionFragment vidcapFragment;
    MediaSectionFragment mediaFragment;
    FilesSectionFragment filesFragment;

    public class SectionsPagerAdapter extends FragmentPagerAdapter implements ViewPager.OnPageChangeListener {

        public static final int CHANNELS_PAGE   = 0,
                                CHAT_PAGE       = 1,
                                MEDIA_PAGE      = 2,
                                FILES_PAGE      = 3,

                                PAGE_COUNT      = 4;

        public SectionsPagerAdapter(FragmentManager fm) {
            super(fm, BEHAVIOR_RESUME_ONLY_CURRENT_FRAGMENT);
        }

        @Override @NonNull
        public Fragment getItem(int position) {

            // getItem is called to instantiate the fragment for the given page.

            switch(position) {
                default :
                case CHANNELS_PAGE : {
                    channelsFragment = new ChannelsSectionFragment();
                    return channelsFragment;
                }
                case CHAT_PAGE : {
                    chatFragment = new ChatSectionFragment();
                    return chatFragment;
                }
                case MEDIA_PAGE : {
                    mediaFragment = new MediaSectionFragment();
                    return mediaFragment;
                }
                case FILES_PAGE : {
                    filesFragment = new FilesSectionFragment();
                    return filesFragment;
                }
            }
        }

        @Override
        public int getCount() {
            return PAGE_COUNT;
        }

        @Override
        public CharSequence getPageTitle(int position) {
            Locale l = Locale.getDefault();
            switch(position) {
                case CHANNELS_PAGE :
                    return getString(R.string.title_section_channels).toUpperCase(l);
                case CHAT_PAGE :
                    return getString(R.string.title_section_chat).toUpperCase(l);
                case MEDIA_PAGE :
                    return getString(R.string.title_section_media).toUpperCase(l);
                case FILES_PAGE :
                    return getString(R.string.title_section_files).toUpperCase(l);
            }
            return null;
        }

        @Override
        public void onPageScrolled(int position, float positionOffset, int positionOffsetPixels) {
        }

        @Override
        public void onPageSelected(int position) {
            InputMethodManager imm = (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
            View v = getCurrentFocus();
            if (v != null)
                imm.hideSoftInputFromWindow(v.getWindowToken(), 0);
            accessibilityAssistant.setVisiblePage(position);
        }

        @Override
        public void onPageScrollStateChanged(int state) {
        }
    }


    private void fileSelectionStart() {
        Intent intent = new Intent(Intent.ACTION_GET_CONTENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        Intent i = Intent.createChooser(intent, "File");
        startActivityForResult(i, REQUEST_SELECT_FILE);
    }

    private boolean requestMediaPermissions() {
        Permissions.READ_MEDIA_IMAGES.request(this, true);
        Permissions.READ_MEDIA_VIDEO.request(this, true);
        Permissions.READ_MEDIA_AUDIO.request(this, true);
        return areMediaPermissionsComplete();
    }

    private boolean areMediaPermissionsComplete() {
        return !(Permissions.READ_MEDIA_IMAGES.isPending() ||
                 Permissions.READ_MEDIA_VIDEO.isPending() ||
                 Permissions.READ_MEDIA_AUDIO.isPending());
    }

    private void editChannelProperties(Channel channel) {
        Intent intent = new Intent(this, ChannelPropActivity.class);
        startActivityForResult(intent.putExtra(ChannelPropActivity.EXTRA_CHANNELID, channel.nChannelID), REQUEST_EDITCHANNEL);
    }

    private void leaveChannel() {
        if (!isServiceBound())
            return;
        getClient().doLeaveChannel();
        accessibilityAssistant.lockEvents();
        channelsAdapter.notifyDataSetChanged();
        accessibilityAssistant.unlockEvents();
    }

    private void joinChannelUnsafe(Channel channel, String passwd) {
        if (!isServiceBound())
            return;
        int cmdid = getClient().doJoinChannelByID(channel.nChannelID, passwd);
        if(cmdid>0) {
            activecmds.put(cmdid, CmdComplete.CMD_COMPLETE_JOIN);
            channel.szPassword = passwd;
            getService().setJoinChannel(channel);
        }
        else {
            Toast.makeText(this, R.string.text_con_cmderr, Toast.LENGTH_LONG).show();
        }
    }

    private void joinChannel(final Channel channel, final String passwd) {
        if (filesAdapter.getActiveTransfersCount() > 0) {
            AlertDialog.Builder alert = new AlertDialog.Builder(this);
            alert.setMessage(R.string.channel_change_alert);
            alert.setPositiveButton(android.R.string.ok, (dialog, whichButton) -> {
                filesAdapter.cancelAllTransfers();
                joinChannelUnsafe(channel, passwd);
            });
            alert.setNegativeButton(android.R.string.cancel, null);
            alert.show();
        }

        else {
            joinChannelUnsafe(channel, passwd);
        }
    }

    private void joinChannel(final Channel channel) {
        if(channel.bPassword) {
            AlertDialog.Builder alert = new AlertDialog.Builder(this);
            alert.setTitle(R.string.pref_title_join_channel);
            alert.setMessage(R.string.channel_password_prompt);
            final EditText input = new EditText(this);
            input.setInputType(InputType.TYPE_TEXT_VARIATION_PASSWORD|InputType.TYPE_CLASS_TEXT);
            input.setImeOptions(EditorInfo.IME_ACTION_DONE);
            input.setText(channel.szPassword);
            input.requestFocus();
            alert.setView(input);
            alert.setPositiveButton(android.R.string.ok, (dialog, whichButton) -> {
                InputMethodManager im = (InputMethodManager)getSystemService(Context.INPUT_METHOD_SERVICE);
                im.hideSoftInputFromWindow(input.getWindowToken(), 0);
                joinChannel(channel, input.getText().toString());
            });
            alert.setNegativeButton(android.R.string.cancel, (dialog, whichButton) -> {
                InputMethodManager im = (InputMethodManager)getSystemService(Context.INPUT_METHOD_SERVICE);
                im.hideSoftInputFromWindow(input.getWindowToken(), 0);
            });
            final AlertDialog dialog = alert.create();
            dialog.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE);
            dialog.show();
            input.setOnEditorActionListener((v, actionId, event) -> {
                if (actionId == EditorInfo.IME_ACTION_DONE || actionId == EditorInfo.IME_NULL) {
                    dialog.getButton(DialogInterface.BUTTON_POSITIVE).performClick();
                    return true;
                }
                return false;
            });
        }
        else {
            joinChannel(channel, "");
        }
    }

    // the channel currently being displayed
    private void setCurrentChannel(Channel channel) {
        curchannel = channel;
        ActionBar ab = getSupportActionBar();
        if (ab != null)
            ab.setSubtitle((channel != null) ? channel.szName : null);
        invalidateOptionsMenu();
    }

    // the channel we're currently in
    private void setMyChannel(Channel channel) {
        mychannel = channel;

        adjustVoiceGain();
    }

    private void subscriptionChange(User user) {
        User olduser = this.users.get(user.nUserID);

        // text-to-speech on subscription changes
        if (olduser != null && this.ttsWrapper != null) {
            Utils.ttsSubscriptionChanged(getBaseContext(), olduser, user).ifPresent((text -> ttsWrapper.speak(text)));
        }

        // play sound if intercept subscription is toggled
        if (olduser != null && (this.sounds.get(SOUND_INTERCEPTON) != 0 && this.sounds.get(SOUND_INTERCEPTOFF) != 0)) {
            Utils.subscriptionChanged(olduser, user, Subscription.SUBSCRIBE_INTERCEPT_USER_MSG).ifPresent(isOn -> audioIcons.play((isOn ? sounds.get(SOUND_INTERCEPTON) : sounds.get(SOUND_INTERCEPTOFF)), 1.0f, 1.0f, 0, 0, 1.0f));
            Utils.subscriptionChanged(olduser, user, Subscription.SUBSCRIBE_INTERCEPT_CHANNEL_MSG).ifPresent(isOn -> audioIcons.play((isOn ? sounds.get(SOUND_INTERCEPTON) : sounds.get(SOUND_INTERCEPTOFF)), 1.0f, 1.0f, 0, 0, 1.0f));
            Utils.subscriptionChanged(olduser, user, Subscription.SUBSCRIBE_INTERCEPT_VOICE).ifPresent(isOn -> audioIcons.play((isOn ? sounds.get(SOUND_INTERCEPTON) : sounds.get(SOUND_INTERCEPTOFF)), 1.0f, 1.0f, 0, 0, 1.0f));
            Utils.subscriptionChanged(olduser, user, Subscription.SUBSCRIBE_INTERCEPT_VIDEOCAPTURE).ifPresent(isOn -> audioIcons.play((isOn ? sounds.get(SOUND_INTERCEPTON) : sounds.get(SOUND_INTERCEPTOFF)), 1.0f, 1.0f, 0, 0, 1.0f));
            Utils.subscriptionChanged(olduser, user, Subscription.SUBSCRIBE_INTERCEPT_DESKTOP).ifPresent(isOn -> audioIcons.play((isOn ? sounds.get(SOUND_INTERCEPTON) : sounds.get(SOUND_INTERCEPTOFF)), 1.0f, 1.0f, 0, 0, 1.0f));
            Utils.subscriptionChanged(olduser, user, Subscription.SUBSCRIBE_INTERCEPT_MEDIAFILE).ifPresent(isOn -> audioIcons.play((isOn ? sounds.get(SOUND_INTERCEPTON) : sounds.get(SOUND_INTERCEPTOFF)), 1.0f, 1.0f, 0, 0, 1.0f));
        }
    }

    private boolean isVisibleChannel(int chanid) {
        if (!isServiceBound())
            return false;
        if (curchannel != null) {
            if (curchannel.nParentID == chanid)
                return true;
            Channel channel = getService().getChannels().get(chanid);
            if (channel != null)
                return curchannel.nChannelID == channel.nParentID;
        }
        else {
            return chanid == getClient().getRootChannelID();
        }
        return false;
    }

    public static class ChannelsSectionFragment extends Fragment {
        MainActivity mainActivity;

        public ChannelsSectionFragment() {
        }

        @Override
        public void onAttach(@NonNull Activity activity) {
            mainActivity = (MainActivity) activity;
            super.onAttach(activity);
        }

        @Override
        public View onCreateView(LayoutInflater inflater, ViewGroup container, Bundle savedInstanceState) {
            View rootView = inflater.inflate(R.layout.fragment_main_channels, container, false);
            mainActivity.accessibilityAssistant.registerPage(rootView, SectionsPagerAdapter.CHANNELS_PAGE);

            ListView channelsList = rootView.findViewById(R.id.listChannels);
            channelsList.setAdapter(mainActivity.getChannelsAdapter());

            return rootView;
        }
    }
    
    public static class ChatSectionFragment extends Fragment {
        MainActivity mainActivity;
        
private EditText newmsg;
        public ChatSectionFragment() {
        }
        
        @Override
        public void onAttach(@NonNull Activity activity) {
            mainActivity = (MainActivity) activity;
            super.onAttach(activity);
        }

        @Override
        public View onCreateView(LayoutInflater inflater, ViewGroup container, Bundle savedInstanceState) {
            View rootView = inflater.inflate(R.layout.fragment_main_chat, container, false);
            mainActivity.accessibilityAssistant.registerPage(rootView, SectionsPagerAdapter.CHAT_PAGE);
            newmsg = rootView.findViewById(R.id.channel_im_edittext);
            newmsg.setOnEditorActionListener((v, actionId, event) -> {
                if (actionId == EditorInfo.IME_ACTION_SEND || actionId == EditorInfo.IME_NULL) {
                    sendMsgToChannel();
                    return true;
                }
                return false;
            });
            ListView chatlog = rootView.findViewById(R.id.channel_im_listview);
            chatlog.setTranscriptMode(ListView.TRANSCRIPT_MODE_NORMAL);
            chatlog.setAdapter(mainActivity.getTextMessagesAdapter());

            Button sendBtn = rootView.findViewById(R.id.channel_im_sendbtn);
            sendBtn.setOnClickListener(arg0 -> sendMsgToChannel());
            return rootView;
        }

        private void sendMsgToChannel() {
            if (mainActivity == null || !mainActivity.isServiceBound())
                return;
            String text = newmsg.getText().toString();
            if (text.isEmpty())
                return;

            MyTextMessage textmsg = new MyTextMessage();
            textmsg.nMsgType = TextMsgType.MSGTYPE_CHANNEL;
            textmsg.nChannelID = mainActivity.getClient().getMyChannelID();
            textmsg.szMessage = text;

            int cmdid = 0;
            for (MyTextMessage m : textmsg.split()) {
                cmdid = mainActivity.getClient().doTextMessage(m);
            }

            if (cmdid > 0) {
                mainActivity.activecmds.put(cmdid, CmdComplete.CMD_COMPLETE_TEXTMSG);
                newmsg.setText("");
            }
            else {
                Toast.makeText(mainActivity, getResources().getString(R.string.text_con_cmderr),
                Toast.LENGTH_LONG).show();
            }
        }

    }

    public static class VidcapSectionFragment extends Fragment {
        MainActivity mainActivity;

        public VidcapSectionFragment() {
        }

        @Override
        public void onAttach(@NonNull Activity activity) {
            mainActivity = (MainActivity) activity;
            super.onAttach(activity);
        }

        @Override
        public View onCreateView(LayoutInflater inflater, ViewGroup container, Bundle savedInstanceState) {
            return inflater.inflate(R.layout.fragment_main_vidcap, container, false);
        }
    }

    public static class MediaSectionFragment extends Fragment {
        MainActivity mainActivity;
        private Button toggleVideoBtn;
        private Button switchCameraBtn;
        private View localCameraContainer;
        private ImageView localCameraPreview;

        public MediaSectionFragment() {
        }

        @Override
        public void onAttach(@NonNull Activity activity) {
            mainActivity = (MainActivity) activity;
            super.onAttach(activity);
        }

        @Override
        public View onCreateView(LayoutInflater inflater, ViewGroup container,
                                 Bundle savedInstanceState) {
            View rootView = inflater.inflate(R.layout.fragment_main_media, container, false);
            mainActivity.mediaFragment = this;
            mainActivity.accessibilityAssistant.registerPage(rootView, SectionsPagerAdapter.MEDIA_PAGE);

            toggleVideoBtn = rootView.findViewById(R.id.toggle_video_btn);
            switchCameraBtn = rootView.findViewById(R.id.switch_camera_btn);
            localCameraContainer = rootView.findViewById(R.id.local_camera_container);
            localCameraPreview = rootView.findViewById(R.id.local_camera_preview);
            Button fullscreenBtn = rootView.findViewById(R.id.local_camera_fullscreen_btn);

            toggleVideoBtn.setOnClickListener(v -> mainActivity.toggleVideoTransmission());
            switchCameraBtn.setOnClickListener(v -> mainActivity.switchCameraTransmission());
            localCameraPreview.setOnClickListener(v -> mainActivity.openSelfVideoFullscreen());
            fullscreenBtn.setOnClickListener(v -> mainActivity.openSelfVideoFullscreen());

            ExpandableListView mediaview = rootView.findViewById(R.id.media_elist_view);
            mediaview.setAdapter(mainActivity.getMediaAdapter());

            mainActivity.refreshVideoUi();
            return rootView;
        }

        @Override
        public void onDestroyView() {
            if (mainActivity != null && mainActivity.mediaFragment == this) {
                mainActivity.mediaFragment = null;
            }
            toggleVideoBtn = null;
            switchCameraBtn = null;
            localCameraContainer = null;
            localCameraPreview = null;
            super.onDestroyView();
        }

        void updateVideoControls(boolean active, boolean hasMultipleCameras) {
            if (toggleVideoBtn != null) {
                int labelRes = active ? R.string.action_stop_video : R.string.action_start_video;
                toggleVideoBtn.setText(labelRes);
                toggleVideoBtn.setContentDescription(getString(labelRes));
            }
            if (switchCameraBtn != null) {
                switchCameraBtn.setVisibility((active && hasMultipleCameras) ? View.VISIBLE : View.GONE);
            }
            if (localCameraContainer != null) {
                localCameraContainer.setVisibility(active ? View.VISIBLE : View.GONE);
            }
            if (localCameraPreview != null) {
                if (active && mainActivity != null && mainActivity.localPreviewBitmap != null) {
                    localCameraPreview.setImageBitmap(mainActivity.localPreviewBitmap);
                } else if (!active) {
                    localCameraPreview.setImageDrawable(null);
                }
            }
        }

        void setLocalPreviewBitmap(Bitmap bmp) {
            if (localCameraPreview != null) {
                localCameraPreview.setImageBitmap(bmp);
                localCameraPreview.invalidate();
            }
        }
    }

    public static class FilesSectionFragment extends ListFragment {

        @Override
        public void onViewCreated(@NonNull View view, Bundle savedInstanceState) {
            MainActivity mainActivity = (MainActivity) getActivity();
            mainActivity.accessibilityAssistant.registerPage(view, SectionsPagerAdapter.FILES_PAGE);
            setListAdapter(mainActivity.getFilesAdapter());
            super.onViewCreated(view, savedInstanceState);
        }
    }

    class ChannelListAdapter extends BaseAdapter {

        private static final int PARENT_CHANNEL_VIEW_TYPE = 0,
            CHANNEL_VIEW_TYPE = 1,
            USER_VIEW_TYPE = 2,
            INFO_VIEW_TYPE = 3,

            VIEW_TYPE_COUNT = 4;

        private final LayoutInflater inflater;

        Vector<Channel> subchannels = new Vector<>();
        Vector<Channel> stickychannels = new Vector<>();
        Vector<User> currentusers = new Vector<>();

        ChannelListAdapter(Context context) {
            inflater = LayoutInflater.from(context);
        }

        @Override
        public void notifyDataSetChanged() {
            subchannels.clear();
            stickychannels.clear();
            currentusers.clear();

            if (!isServiceBound()) {
                super.notifyDataSetChanged();
                return;
            }

            int chanid;
            if(curchannel != null) {
                chanid = curchannel.nChannelID;

                subchannels = Utils.getSubChannels(chanid, getService().getChannels());
                stickychannels = Utils.getStickyChannels(chanid, getService().getChannels());
                currentusers = Utils.getUsers(chanid, getService().getUsers());
            }
            else {
                chanid = getClient().getRootChannelID();
                Channel root = getService().getChannels().get(chanid);
                if(root != null)
                    subchannels.add(root);
            }

            Collections.sort(subchannels, (c1, c2) -> c1.szName.compareToIgnoreCase(c2.szName));

            Collections.sort(stickychannels, (c1, c2) -> c1.szName.compareToIgnoreCase(c2.szName));

            Collections.sort(currentusers, (u1, u2) -> {
                if (prefs.get("movetalk_checkbox", true)) {
                    if (((u1.uUserState & UserState.USERSTATE_VOICE) != 0) &&
                        ((u2.uUserState & UserState.USERSTATE_VOICE) == 0))
                        return -1;
                    else if (((u1.uUserState & UserState.USERSTATE_VOICE) == 0) &&
                             ((u2.uUserState & UserState.USERSTATE_VOICE) != 0))
                        return 1;
                }

                String name1 = Utils.getDisplayName(getBaseContext(), u1);
                String name2 = Utils.getDisplayName(getBaseContext(), u2);
                return name1.compareToIgnoreCase(name2);
            });

            super.notifyDataSetChanged();
        }

        @Override
        public int getCount() {
            int count = currentusers.size() + subchannels.size() + stickychannels.size();
            if ((curchannel != null) && (curchannel.nParentID > 0)) {
                count++; // include parent channel shortcut
            }
            return count;
        }

        @Override
        public Object getItem(int position) {

            if (position < stickychannels.size()) {
                return stickychannels.get(position);
            }

            // sticky channels are first so subtract these
            position -= stickychannels.size();

            if (position < currentusers.size()) {
                return currentusers.get(position);
            }

            // users are first so subtract these
            position -= currentusers.size();

            if ((curchannel != null) && (curchannel.nParentID > 0)) {
                if(position == 0) {
                    Channel parent = isServiceBound() ? getService().getChannels().get(curchannel.nParentID) : null;

                    if(parent != null)
                        return parent;
                    return new Channel();
                }

                position--; // subtract parent channel shortcut
            }
            return subchannels.get(position);
        }

        @Override
        public long getItemId(int position) {
            return position;
        }

        @Override
        public int getItemViewType(int position) {

            if (position < stickychannels.size())
                return INFO_VIEW_TYPE;

            // sticky channels are first so subtract these
            position -= stickychannels.size();

            if (position < currentusers.size())
                return USER_VIEW_TYPE;

            // users are first so subtract these
            position -= currentusers.size();

            if ((curchannel != null) && (curchannel.nParentID > 0)) {
                if (position == 0) {
                    return PARENT_CHANNEL_VIEW_TYPE;
                }

                position--; // subtract parent channel shortcut
            }

            return CHANNEL_VIEW_TYPE;
        }

        @Override
        public int getViewTypeCount() {
            return VIEW_TYPE_COUNT;
        }

        @Override
        public View getView(int position, View convertView, ViewGroup parent) {

            Object item = getItem(position);

            if(item instanceof Channel channel) {

                switch (getItemViewType(position)) {
                    case PARENT_CHANNEL_VIEW_TYPE :
                        // show parent channel shortcut
                        if (convertView == null ||
                                convertView.findViewById(R.id.parentname) == null)
                            convertView = inflater.inflate(R.layout.item_channel_back, parent, false);

                        TextView parenttopic = convertView.findViewById(R.id.chantopic);
                        TextView parentpopulation = convertView.findViewById(R.id.population);

                        parenttopic.setText(channel.szTopic);

                        int parentusers = isServiceBound() ? Utils.getUsers(channel.nChannelID, getService().getUsers()).size() : 0;
                        parentpopulation.setText((parentusers > 0) ? String.format(Locale.ROOT, "(%d)", parentusers) : "");

                        break;

                    case CHANNEL_VIEW_TYPE :
                        if (convertView == null ||
                                convertView.findViewById(R.id.channelname) == null)
                            convertView = inflater.inflate(R.layout.item_channel, parent, false);

                        ImageView chanicon = convertView.findViewById(R.id.channelicon);
                        TextView name = convertView.findViewById(R.id.channelname);
                        TextView topic = convertView.findViewById(R.id.chantopic);
                        Button join = convertView.findViewById(R.id.join_btn);
                        int icon_resource = R.drawable.channel_orange;
                        if(channel.bPassword) {
                            icon_resource = R.drawable.channel_pink;
                            chanicon.setContentDescription(getString(R.string.text_passwdprot));
                            chanicon.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
                        }
                        else {
                            chanicon.setContentDescription(null);
                            chanicon.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
                        }
                        chanicon.setImageResource(icon_resource);

                        if(channel.nParentID == 0) {
                            // show server name as channel name for root channel
                            ServerProperties srvprop = new ServerProperties();
                            if (isServiceBound())
                                getClient().getServerProperties(srvprop);
                            name.setText(srvprop.szServerName);
                        }
                        else {
                            name.setText(channel.szName);
                        }
                        topic.setText(channel.szTopic);

                        OnClickListener listener = v -> {
                            if (v.getId() == R.id.join_btn) {
                                joinChannel(channel);
                            }
                        };
                        join.setOnClickListener(listener);
                        join.setAccessibilityDelegate(accessibilityAssistant);
                        join.setEnabled(!isServiceBound() || channel.nChannelID != getClient().getMyChannelID());

                        if (channel.nMaxUsers > 0) {
                            int population = isServiceBound() ? Utils.getUsers(channel.nChannelID, getService().getUsers()).size() : 0;
                            ((TextView)convertView.findViewById(R.id.population)).setText((population > 0) ? String.format(Locale.ROOT, "(%d)", population) : "");
                        }

                        break;

                    case INFO_VIEW_TYPE :
                        if (convertView == null ||
                                convertView.findViewById(R.id.titletext) == null)
                            convertView = inflater.inflate(R.layout.item_info, parent, false);
                        TextView title = convertView.findViewById(R.id.titletext);
                        TextView details = convertView.findViewById(R.id.infodetails);
                        title.setText(channel.szName);
                        details.setText(channel.szTopic);
                        break;
                }
            }
            else if(item instanceof User user) {
                if (convertView == null ||
                    convertView.findViewById(R.id.nickname) == null)
                    convertView = inflater.inflate(R.layout.item_user, parent, false);
                ImageView usericon = convertView.findViewById(R.id.usericon);
                TextView nickname = convertView.findViewById(R.id.nickname);
                TextView status = convertView.findViewById(R.id.status);
                String name = Utils.getDisplayName(getBaseContext(), user);
                nickname.setText(name);
                status.setText(user.szStatusMsg);
                
                boolean selected = userIDS.contains(user.nUserID);
                boolean isOperator = isServiceBound() && getClient().isChannelOperator(user.nUserID, user.nChannelID);
                boolean isAdmin = (user.uUserType & UserType.USERTYPE_ADMIN) != 0;
                boolean talking = (user.uUserState & UserState.USERSTATE_VOICE) != 0;
                boolean female = (user.nStatusMode & TeamTalkConstants.STATUSMODE_FEMALE) != 0;
                boolean neutral = (user.nStatusMode & TeamTalkConstants.STATUSMODE_NEUTRAL) != 0;
                boolean isAway =  (user.nStatusMode & TeamTalkConstants.STATUSMODE_AWAY) != 0;
                boolean isStreaming = (user.nStatusMode & TeamTalkConstants.STATUSMODE_STREAM_MEDIAFILE) != 0;
                int icon_resource;
                
                if(isServiceBound() && user.nUserID == getClient().getMyUserID()) {
                    talking = getService().isVoiceTransmitting();
                }

                String move = selected ? getString(R.string.user_state_selected) : "";
                String speaking = talking ? getString(R.string.user_state_now_speaking, name) : name;
                String gender = female ? getString(R.string.user_state_female) : neutral ? getString(R.string.user_state_neutral) : getString(R.string.user_state_male);
                String op = isOperator ? getString(R.string.user_state_operator) : "";
                String admin = isAdmin ? getString(R.string.user_state_admin) : "";
                String away = isAway ? getString(R.string.user_state_away) : "";
                String streaming = isStreaming ? getString(R.string.user_state_streaming) : "";
                nickname.setContentDescription(move + " " + speaking + " " + gender + " " + op + " " + admin);

                if (talking) {
                    if (female) {
                        icon_resource = R.drawable.woman_green;
                    } else if (neutral) {
                        icon_resource = R.drawable.neutral_green;
                    } else {
                        icon_resource = R.drawable.man_green;
                    }
                } else {
                    if (female) {
                        icon_resource = isAway ? R.drawable.woman_orange : R.drawable.woman_blue;
                    } else if (neutral) {
                        icon_resource = isAway ? R.drawable.neutral_orange : R.drawable.neutral_blue;
                    } else {
                        icon_resource = isAway ? R.drawable.man_orange : R.drawable.man_blue;
                    }
                }

                status.setContentDescription(away + " " + streaming + " " + user.szStatusMsg);

                usericon.setImageResource(icon_resource);
                usericon.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
                
                Button sndmsg = convertView.findViewById(R.id.msg_btn);
                OnClickListener listener = v -> {
                    if (v.getId() == R.id.msg_btn) {
                        Intent intent = new Intent(MainActivity.this, TextMessageActivity.class);
                        startActivity(intent.putExtra(TextMessageActivity.EXTRA_USERID, user.nUserID));
                    }
                };
                sndmsg.setOnClickListener(listener);
                sndmsg.setAccessibilityDelegate(accessibilityAssistant);
            }
            final Object rowItem = item;
            convertView.setOnClickListener(view -> onChannelItemClick(rowItem));
            convertView.setOnLongClickListener(view -> onChannelItemLongClick(rowItem, view));

            convertView.setAccessibilityDelegate(accessibilityAssistant);
            return convertView;
        }
    }
    
    void createStatusTimer() {
        
        final TextView connection = findViewById(R.id.connectionstat_textview);
        final TextView ping = findViewById(R.id.pingstat_textview);
        final TextView total = findViewById(R.id.totalstat_textview);
        final int defcolor = connection.getTextColors().getDefaultColor();
        
        if(stats_timer == null) {
            stats_timer = new CountDownTimer(10000, 1000) {
                
                ClientStatistics prev_stats;
                
                public void onTick(long millisUntilFinished) {
                
                    if (accessibilityAssistant.isUiUpdateDiscouraged() || !isServiceBound())
                        return;
                    filesAdapter.performPendingUpdate();

                    String con = getString(R.string.stat_offline);
                    int con_color = Color.RED;
                    int flags = getClient().getFlags();
                    if ((flags & ClientFlag.CLIENT_CONNECTING) == ClientFlag.CLIENT_CONNECTING) {
                        con = getString(R.string.stat_connecting);
                    }
                    else if ((flags & ClientFlag.CLIENT_AUTHORIZED) == ClientFlag.CLIENT_CLOSED) {
                        // indicate 'offline' if not authorized
                        con = getString(R.string.stat_unauthorized);
                    }
                    else if ((flags & ClientFlag.CLIENT_AUTHORIZED) == ClientFlag.CLIENT_AUTHORIZED) {
                        con = getString(R.string.stat_online);
                        con_color = Color.GREEN;
                    }
                    else if((flags & ClientFlag.CLIENT_CONNECTING) == ClientFlag.CLIENT_CONNECTING) {
                        con = getString(R.string.stat_connecting);
                    }
                    
                    connection.setText(getString(R.string.label_connection) + " " + con);
                    connection.setTextColor(con_color);

                    ClientStatistics stats = new ClientStatistics();
                    if(!getClient().getClientStatistics(stats))
                        return;
                    
                    if(prev_stats == null)
                        prev_stats = stats;
                    
                    long totalrx = stats.nUdpBytesRecv - prev_stats.nUdpBytesRecv;
                    long totaltx = stats.nUdpBytesSent - prev_stats.nUdpBytesSent;

                    String str;
                    if(stats.nUdpPingTimeMs >= 0) {
                        str = String.format(Locale.ROOT, "%1$d", stats.nUdpPingTimeMs);
                        ping.setText(getString(R.string.label_ping) + " " + str);
                        
                        if(stats.nUdpPingTimeMs > 250) {
                            ping.setTextColor(Color.RED);
                        }
                        else {
                            ping.setTextColor(defcolor);
                        }
                    }

                    str = String.format(Locale.ROOT, "%1$d/%2$d KB", totalrx/ 1024, totaltx / 1024);
                    total.setText(getString(R.string.label_rxtx) + " " + str);
                    
                    prev_stats = stats;
                }

                public void onFinish() {
                    start();
                }
            }.start();
        }

    }

    private void onChannelItemClick(Object item) {
        if(item instanceof User user) {
            Intent intent = new Intent(this, UserPropActivity.class);
            // TODO: check 'curchannel' for null
            startActivityForResult(intent.putExtra(UserPropActivity.EXTRA_USERID, user.nUserID),
                                   REQUEST_EDITUSER);
        }
        else if(item instanceof Channel channel) {
            setCurrentChannel((channel.nChannelID > 0) ? channel : null);
            channelsAdapter.notifyDataSetChanged();
        }
    }

    Channel selectedChannel;
    User selectedUser;
    List<Integer> userIDS = new ArrayList<>();

    private boolean onChannelItemLongClick(Object item, View v) {
        if (!isServiceBound())
            return false;
        UserAccount myuseraccount = new UserAccount();
        getClient().getMyUserAccount(myuseraccount);

        User everyone = new User();
        everyone.nUserID = Constants.TT_CLASSROOM_FREEFORALL;

        boolean banRight = (myuseraccount.uUserRights & UserRight.USERRIGHT_BAN_USERS) != UserRight.USERRIGHT_NONE;
        boolean moveRight = (myuseraccount.uUserRights & UserRight.USERRIGHT_MOVE_USERS) != UserRight.USERRIGHT_NONE;
        boolean kickRight = (myuseraccount.uUserRights & UserRight.USERRIGHT_KICK_USERS) != UserRight.USERRIGHT_NONE;
        boolean modifyRight = (myuseraccount.uUserRights & UserRight.USERRIGHT_MODIFY_CHANNELS) != UserRight.USERRIGHT_NONE;
        int myuserid = getClient().getMyUserID();

        if (item instanceof User) {
            selectedUser = (User) item;
            // operator of a channel can also kick users
            boolean operatorRight = getClient().isChannelOperator(myuserid, selectedUser.nChannelID);
            PopupMenu userActions = new PopupMenu(this, v);
            userActions.setOnMenuItemClickListener(this);
            userActions.inflate(R.menu.user_actions);
            userActions.getMenu().findItem(R.id.action_kickchan).setEnabled(kickRight || operatorRight).setVisible(kickRight || operatorRight);
            userActions.getMenu().findItem(R.id.action_kicksrv).setEnabled(kickRight).setVisible(kickRight);
            userActions.getMenu().findItem(R.id.action_banchan).setEnabled(banRight || operatorRight).setVisible(banRight || operatorRight);
            userActions.getMenu().findItem(R.id.action_bansrv).setEnabled(banRight).setVisible(banRight);
            userActions.getMenu().findItem(R.id.action_makeop).setTitle(getClient().isChannelOperator(selectedUser.nUserID , selectedUser.nChannelID) ? R.string.action_revoke_operator : R.string.action_make_operator);
            userActions.getMenu().findItem(R.id.action_select).setTitle(userIDS.contains(selectedUser.nUserID) ? R.string.action_deselect : R.string.action_select);
            userActions.getMenu().findItem(R.id.action_select).setEnabled(moveRight).setVisible(moveRight);
            userActions.show();
            return true;
        }
        if (item instanceof Channel) {
            selectedChannel = (Channel) item;
            boolean operatorRight = getClient().isChannelOperator(myuserid, selectedChannel.nChannelID);
            boolean isClassroom = (selectedChannel.uChannelType & ChannelType.CHANNEL_CLASSROOM) != 0;
            PopupMenu channelActions = new PopupMenu(this, v);
            channelActions.setOnMenuItemClickListener(this);
            channelActions.inflate(R.menu.channel_actions);
            channelActions.getMenu().findItem(R.id.action_edit).setEnabled(modifyRight || operatorRight).setVisible(modifyRight || operatorRight);
            channelActions.getMenu().findItem(R.id.action_move).setEnabled(moveRight && !userIDS.isEmpty()).setVisible(moveRight && !userIDS.isEmpty());
            channelActions.getMenu().findItem(R.id.action_remove).setEnabled(modifyRight).setVisible(modifyRight);
            channelActions.getMenu().findItem(R.id.action_allowvoice).setEnabled(isClassroom && (modifyRight || operatorRight)).setVisible(isClassroom && (modifyRight || operatorRight));
            channelActions.getMenu().findItem(R.id.action_allowvoice).setTitle(Utils.isTransmitAllowed(everyone, selectedChannel, StreamType.STREAMTYPE_VOICE) ? R.string.action_disallowvoice : R.string.action_allowvoice);
            channelActions.getMenu().findItem(R.id.action_allowvideo).setEnabled(isClassroom && (modifyRight || operatorRight)).setVisible(isClassroom && (modifyRight || operatorRight));
            channelActions.getMenu().findItem(R.id.action_allowvideo).setTitle(Utils.isTransmitAllowed(everyone, selectedChannel, StreamType.STREAMTYPE_VIDEOCAPTURE) ? R.string.action_disallowvideo : R.string.action_allowvideo);
            channelActions.getMenu().findItem(R.id.action_allowdesktop).setEnabled(isClassroom && (modifyRight || operatorRight)).setVisible(isClassroom && (modifyRight || operatorRight));
            channelActions.getMenu().findItem(R.id.action_allowdesktop).setTitle(Utils.isTransmitAllowed(everyone, selectedChannel, StreamType.STREAMTYPE_DESKTOP) ? R.string.action_disallowdesktop : R.string.action_allowdesktop);
            channelActions.getMenu().findItem(R.id.action_allowmedia).setEnabled(isClassroom && (modifyRight || operatorRight)).setVisible(isClassroom && (modifyRight || operatorRight));
            channelActions.getMenu().findItem(R.id.action_allowmedia).setTitle(Utils.isTransmitAllowed(everyone, selectedChannel, StreamType.STREAMTYPE_MEDIAFILE) ? R.string.action_disallowmedia : R.string.action_allowmedia);
            channelActions.getMenu().findItem(R.id.action_allowchanmsg).setEnabled(isClassroom && (modifyRight || operatorRight)).setVisible(isClassroom && (modifyRight || operatorRight));
            channelActions.getMenu().findItem(R.id.action_allowchanmsg).setTitle(Utils.isTransmitAllowed(everyone, selectedChannel, StreamType.STREAMTYPE_CHANNELMSG) ? R.string.action_disallowchanmsg : R.string.action_allowchanmsg);
            channelActions.show();
            return true;
        }
        return false;
    }

    @Override
    public boolean onMenuItemClick(MenuItem item) {
        if (!isServiceBound())
            return false;
        AlertDialog.Builder alert = new AlertDialog.Builder(this);

        UserAccount myuseraccount = new UserAccount();
        getClient().getMyUserAccount(myuseraccount);

        User everyone = new User();
        everyone.nUserID = Constants.TT_CLASSROOM_FREEFORALL;

        int itemId = item.getItemId();
        if (itemId == R.id.action_banchan) {
            alert.setMessage(getString(R.string.ban_confirmation, selectedUser.szNickname));
            alert.setPositiveButton(android.R.string.yes, (dialog, whichButton) -> {
                getClient().doBanUser(selectedUser.nUserID, selectedUser.nChannelID);
                getClient().doKickUser(selectedUser.nUserID, selectedUser.nChannelID);
            });
            alert.setNegativeButton(android.R.string.no, null);
            alert.show();
        } else if (itemId == R.id.action_bansrv) {
            alert.setMessage(getString(R.string.ban_confirmation, selectedUser.szNickname));
            alert.setPositiveButton(android.R.string.yes, (dialog, whichButton) -> {
                getClient().doBanUser(selectedUser.nUserID, 0);
                getClient().doKickUser(selectedUser.nUserID, 0);
            });
            alert.setNegativeButton(android.R.string.no, null);
            alert.show();
        } else if (itemId == R.id.action_edit) {
            editChannelProperties(selectedChannel);
        } else if (itemId == R.id.action_edituser) {
            Intent intent = new Intent(this, UserPropActivity.class);
            startActivityForResult(intent.putExtra(UserPropActivity.EXTRA_USERID, selectedUser.nUserID),
                                   REQUEST_EDITUSER);
        } else if (itemId == R.id.action_message) {
            Intent intent = new Intent(MainActivity.this, TextMessageActivity.class);
            startActivity(intent.putExtra(TextMessageActivity.EXTRA_USERID, selectedUser.nUserID));
        } else if (itemId == R.id.action_kickchan) {
            alert.setMessage(getString(R.string.kick_confirmation, selectedUser.szNickname));
            alert.setPositiveButton(android.R.string.yes, (dialog, whichButton) -> getClient().doKickUser(selectedUser.nUserID, selectedUser.nChannelID));
            alert.setNegativeButton(android.R.string.no, null);
            alert.show();
        } else if (itemId == R.id.action_kicksrv) {
            alert.setMessage(getString(R.string.kick_confirmation, selectedUser.szNickname));
            alert.setPositiveButton(android.R.string.yes, (dialog, whichButton) -> getClient().doKickUser(selectedUser.nUserID, 0));
            alert.setNegativeButton(android.R.string.no, null);
            alert.show();
        } else if (itemId == R.id.action_makeop) {
            if ((myuseraccount.uUserRights & UserRight.USERRIGHT_OPERATOR_ENABLE) != UserRight.USERRIGHT_NONE) {
                getClient().doChannelOp(selectedUser.nUserID, selectedUser.nChannelID, !getClient().isChannelOperator(selectedUser.nUserID, selectedUser.nChannelID));
            } else {
                alert.setTitle(getClient().isChannelOperator(selectedUser.nUserID, selectedUser.nChannelID) ? R.string.action_revoke_operator : R.string.action_make_operator);
                alert.setMessage(R.string.text_operator_password);
                final EditText input = new EditText(this);
                input.setInputType(InputType.TYPE_TEXT_VARIATION_PASSWORD | InputType.TYPE_CLASS_TEXT);
                alert.setPositiveButton(android.R.string.yes, ((dialog, whichButton) -> getClient().doChannelOpEx(selectedUser.nUserID, selectedUser.nChannelID, input.getText().toString(), !getClient().isChannelOperator(selectedUser.nUserID, selectedUser.nChannelID))));
                alert.setNegativeButton(android.R.string.no, null);
                alert.setView(input);
                DialogHelper.showWithImeSubmit(alert, input);
            }
        } else if (itemId == R.id.action_move) {
            for (Integer userID : userIDS) {
                getClient().doMoveUser(userID, selectedChannel.nChannelID);
            }
            userIDS.clear();
        } else if (itemId == R.id.action_select) {
            if (userIDS.contains(selectedUser.nUserID)) {
                userIDS.remove((Integer) selectedUser.nUserID);
            } else {
                userIDS.add(selectedUser.nUserID);
            }
            accessibilityAssistant.lockEvents();
            channelsAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();
        } else if (itemId == R.id.action_allowvoice) {
            boolean allowed = Utils.isTransmitAllowed(everyone, selectedChannel, StreamType.STREAMTYPE_VOICE);
            Utils.toggleTransmitUsers(everyone, selectedChannel, StreamType.STREAMTYPE_VOICE, !allowed);
            getClient().doUpdateChannel(selectedChannel);
        } else if (itemId == R.id.action_allowvideo) {
            boolean allowed = Utils.isTransmitAllowed(everyone, selectedChannel, StreamType.STREAMTYPE_VIDEOCAPTURE);
            Utils.toggleTransmitUsers(everyone, selectedChannel, StreamType.STREAMTYPE_VIDEOCAPTURE, !allowed);
            getClient().doUpdateChannel(selectedChannel);
        } else if (itemId == R.id.action_allowdesktop) {
            boolean allowed = Utils.isTransmitAllowed(everyone, selectedChannel, StreamType.STREAMTYPE_DESKTOP);
            Utils.toggleTransmitUsers(everyone, selectedChannel, StreamType.STREAMTYPE_DESKTOP, !allowed);
            getClient().doUpdateChannel(selectedChannel);
        } else if (itemId == R.id.action_allowmedia) {
            boolean allowed = Utils.isTransmitAllowed(everyone, selectedChannel, StreamType.STREAMTYPE_MEDIAFILE);
            Utils.toggleTransmitUsers(everyone, selectedChannel, StreamType.STREAMTYPE_MEDIAFILE, !allowed);
            getClient().doUpdateChannel(selectedChannel);
        } else if (itemId == R.id.action_allowchanmsg) {
            boolean allowed = Utils.isTransmitAllowed(everyone, selectedChannel, StreamType.STREAMTYPE_CHANNELMSG);
            Utils.toggleTransmitUsers(everyone, selectedChannel, StreamType.STREAMTYPE_CHANNELMSG, !allowed);
            getClient().doUpdateChannel(selectedChannel);
        } else if (itemId == R.id.action_remove) {
            alert.setMessage(getString(R.string.channel_remove_confirmation, selectedChannel.szName));
            alert.setPositiveButton(android.R.string.yes, (dialog, whichButton) -> {
                if (getClient().doRemoveChannel(selectedChannel.nChannelID) <= 0)
                    Toast.makeText(MainActivity.this,
                                   getString(R.string.err_channel_remove,
                                             selectedChannel.szName),
                                   Toast.LENGTH_LONG).show();
            });
            alert.setNegativeButton(android.R.string.no, null);
            alert.show();
        } else {
            return false;
        }
        return true;
    }

    @SuppressWarnings("deprecation")
    private void adjustSoundSystem() {
        if (!isServiceBound() || audioManager.isBluetoothA2dpOn())
            return;
        boolean voiceProcessing = prefs.get(Preferences.PREF_SOUNDSYSTEM_VOICEPROCESSING, false);
        audioManager.setMode(voiceProcessing ?
                AudioManager.MODE_IN_COMMUNICATION : AudioManager.MODE_NORMAL);
        boolean speakerphone = prefs.get(Preferences.PREF_SOUNDSYSTEM_SPEAKERPHONE, false);
        if (voiceProcessing && selectMicrophone(speakerphone)) {
            getService().setMicrophoneSelected(true);
            return;
        }
        if (microphoneSelected && CommunicationDeviceHelper.isSupported()) {
            CommunicationDeviceHelper.clear(audioManager);
            microphoneSelected = false;
        }
        getService().setMicrophoneSelected(false);
        if (voiceProcessing)
            audioManager.setSpeakerphoneOn(speakerphone && !audioManager.isWiredHeadsetOn());
    }

    private boolean selectMicrophone(boolean speakerphone) {
        String mic = prefs.get(Preferences.PREF_SOUNDSYSTEM_MICROPHONE, "");
        if (!CommunicationDeviceHelper.isSupported() || mic.isEmpty())
            return false;
        microphoneSelected = CommunicationDeviceHelper.apply(audioManager, mic, speakerphone);
        return microphoneSelected;
    }

    private void adjustMuteButton(ImageButton btn) {
        if (getService().getCurrentMuteState()) {
            btn.setImageResource(R.drawable.mute_blue);
            btn.setContentDescription(getString(R.string.speaker_unmute));
        }
        else {
            btn.setImageResource(R.drawable.speaker_blue);
            btn.setContentDescription(getString(R.string.speaker_mute));
        }
    }

    private void adjustVoxState(boolean voiceActivationEnabled, int level) {
        ImageButton voxSwitch = findViewById(R.id.voxSwitch);
        TextView micLevel = findViewById(R.id.miclevel_text);

        if (voiceActivationEnabled) {
            micLevel.setText(level + "%");
            micLevel.setContentDescription(getString(R.string.vox_level_description, micLevel.getText()));
            voxSwitch.setImageResource(R.drawable.microphone);
            voxSwitch.setContentDescription(getString(R.string.voice_activation_off));
            ((SeekBar) findViewById(R.id.mic_gainSeekBar)).setProgress(getClient().getVoiceActivationLevel());
            findViewById(R.id.mic_gainSeekBar).setContentDescription(getString(R.string.voxlevel));
        }
        else {
            micLevel.setText(Utils.refVolumeToPercent(level) + "%");
            micLevel.setContentDescription(getString(R.string.mic_gain_description, micLevel.getText()));
            voxSwitch.setImageResource(R.drawable.mic_green);
            voxSwitch.setContentDescription(getString(R.string.voice_activation_on));
            ((SeekBar) findViewById(R.id.mic_gainSeekBar)).setProgress(Utils.refVolumeToPercent(getClient().getSoundInputGainLevel()));
            findViewById(R.id.mic_gainSeekBar).setContentDescription(getString(R.string.micgain));
        }
    }

    private void adjustTxState(boolean txEnabled) {
        accessibilityAssistant.lockEvents();

        findViewById(R.id.transmit_voice).setBackgroundColor(txEnabled ? Color.GREEN : Color.RED);
        findViewById(R.id.transmit_voice).setContentDescription(txEnabled ? getString(R.string.tx_on) : getString(R.string.tx_off));

        if ((curchannel != null) && (getClient().getMyChannelID() == curchannel.nChannelID))
            channelsAdapter.notifyDataSetChanged();

        accessibilityAssistant.unlockEvents();
    }

    private void adjustVoiceGain() {
        if (!isServiceBound())
            return;

        // if channel has audio configuration enabled then we should switch to AGC

        boolean showMicSeekBar = (currentLayoutMode != LAYOUT_ULTRA_COMPACT) &&
                (mychannel == null || !mychannel.audiocfg.bEnableAGC || getService().isVoiceActivationEnabled());

        findViewById(R.id.mic_gainSeekBar).setVisibility(showMicSeekBar ? View.VISIBLE : View.GONE);
    }

    private interface OnButtonInteractionListener extends OnTouchListener, OnClickListener {
    }

    private void setupButtons() {

        final Button tx_btn = findViewById(R.id.transmit_voice);
        tx_btn.setAccessibilityDelegate(accessibilityAssistant);

        OnButtonInteractionListener txButtonListener = new OnButtonInteractionListener() {

            boolean tx_state = false;
            long tx_down_start = 0;

            @Override
            public boolean onTouch(View v, MotionEvent event) {
                if (!isServiceBound())
                    return true;
                boolean tx = event.getAction() != MotionEvent.ACTION_UP;

                if(tx != tx_state) {

                    if(!tx) {
                        if(System.currentTimeMillis() - tx_down_start < 800) {
                            tx = true;
                            tx_down_start = 0;
                        }
                        else {
                            tx_down_start = System.currentTimeMillis();
                        }

                        //Log.i(TAG, "TX is now: " + tx + " diff " + (System.currentTimeMillis() - tx_down_start));
                    }

                    if (getService().isVoiceActivationEnabled())
                        getService().enableVoiceActivation(false);
                    getService().enableVoiceTransmission(tx);
                }
                tx_state = tx;
                return true;
            }

            @Override
            public void onClick(View v) {
                if (!isServiceBound())
                    return;
                if(System.currentTimeMillis() - tx_down_start < 800) {
                    tx_state = true;
                    tx_down_start = 0;
                }
                else {
                    tx_state = false;
                    tx_down_start = System.currentTimeMillis();
                }
                if (getService().isVoiceActivationEnabled())
                    getService().enableVoiceActivation(false);
                getService().enableVoiceTransmission(tx_state);
            }
        };

        tx_btn.setOnTouchListener(txButtonListener);
        
        final SeekBar masterSeekBar = findViewById(R.id.master_volSeekBar);
        final SeekBar micSeekBar = findViewById(R.id.mic_gainSeekBar);
        final TextView micLevel = findViewById(R.id.miclevel_text);
        final TextView volLevel = findViewById(R.id.vollevel_text);
        masterSeekBar.setMax(100);
        micSeekBar.setMax(100);

        SeekBar.OnSeekBarChangeListener volListener = new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                if (!fromUser || !isServiceBound())
                    return;
                if (seekBar == masterSeekBar) {
                    if (getService().isMute()) {
                        getService().setMute(false);
                        ImageButton speakerBtn = findViewById(R.id.speakerBtn);
                        adjustMuteButton(speakerBtn);
                    }
                    int outputVolume = Utils.refVolume(progress);
                    getClient().setSoundOutputVolume(outputVolume);
                    prefs.put(Preferences.PREF_SOUNDSYSTEM_MASTERVOLUME, outputVolume);
                    volLevel.setText(progress + "%");
                    volLevel.setContentDescription(getString(R.string.speaker_volume_description, volLevel.getText()));
            }     else if (seekBar == micSeekBar) {
                    if (getService().isVoiceActivationEnabled()) {
                        int voxLevel = progress;
                        getClient().setVoiceActivationLevel(voxLevel);
                        prefs.put(Preferences.PREF_SOUNDSYSTEM_VOICEACTIVATION_LEVEL, voxLevel);
                        micLevel.setText(progress + "%");
                        micLevel.setContentDescription(getString(R.string.vox_level_description, micLevel.getText()));
                    } else {
                        int inputGain = Utils.refGain(progress);
                        getClient().setSoundInputGainLevel(inputGain);
                        prefs.put(Preferences.PREF_SOUNDSYSTEM_MICROPHONEGAIN, inputGain);
                        micLevel.setText(progress + "%");
                        micLevel.setContentDescription(getString(R.string.mic_gain_description, micLevel.getText()));
                    }
                }
        }

            @Override
            public void onStartTrackingTouch(SeekBar seekBar) {
            }

            @Override
            public void onStopTrackingTouch(SeekBar seekBar) {
            }
        };

        masterSeekBar.setOnSeekBarChangeListener(volListener);
        micSeekBar.setOnSeekBarChangeListener(volListener);

        // The touch listener consumes the event, so performClick() only runs for an
        // accessibility click. Attaching here covers a service started after onCreate().
        tx_btn.setOnClickListener(txButtonListener);

        ImageButton speakerBtn = findViewById(R.id.speakerBtn);
        speakerBtn.setOnClickListener(v -> {
            if ((mConnection != null) && mConnection.isBound()) {
                getService().setMute(!getService().isMute());
                adjustMuteButton((ImageButton) v);

                int level = getService().isMute() ?
                    0 :
                    Utils.refVolumeToPercent(getClient().getSoundOutputVolume());
                volLevel.setText(level + "%");
                volLevel.setContentDescription(getString(R.string.speaker_volume_description, volLevel.getText()));
            }
        });

        ImageButton voxSwitch = findViewById(R.id.voxSwitch);
        voxSwitch.setOnClickListener(v -> {
            if ((mConnection != null) && mConnection.isBound()) {
                if (getService().isVoiceTransmissionEnabled())
                    getService().enableVoiceTransmission(false);
                getService().enableVoiceActivation(!getService().isVoiceActivationEnabled());

                adjustVoiceGain();
            }
        });
    }

    private void initializeTeamTalkService(TeamTalkService service) {

        this.users = new HashMap<>(service.getUsers());

        int mychanid = getClient().getMyChannelID();
        Channel displayChannel = (savedChannelId > 0) ? service.getChannels().get(savedChannelId) : null;
        if (displayChannel != null) {
            setCurrentChannel(displayChannel);
        } else if (mychanid > 0) {
            setCurrentChannel(service.getChannels().get(mychanid));
        } else {
            invalidateOptionsMenu();
        }
        savedChannelId = 0;

        setMyChannel(service.getChannels().get(mychanid));

        mSectionsPagerAdapter.onPageSelected(mViewPager.getCurrentItem());

        channelsAdapter.notifyDataSetChanged();

        textmsgAdapter.setTextMessages(service.getChatLogTextMsgs());
        textmsgAdapter.setMyUserID(getClient().getMyUserID());
        textmsgAdapter.notifyDataSetChanged();

        mediaAdapter.setTeamTalkService(service);
        mediaAdapter.notifyDataSetChanged();

        filesAdapter.setTeamTalkService(service);
        filesAdapter.update(mychanid);

        int outsndid = SoundDeviceConstants.TT_SOUNDDEVICE_ID_OPENSLES_DEFAULT;
        // outsndid |= SoundDeviceConstants.TT_SOUNDDEVICE_ID_SHARED_FLAG;

        int flags = getClient().getFlags();
        if (((flags & ClientFlag.CLIENT_SNDOUTPUT_READY) == 0) &&
                !getClient().initSoundOutputDevice(outsndid))
            Toast.makeText(this, R.string.err_init_sound_output, Toast.LENGTH_LONG).show();

        if (!restarting) {
            service.setMute(false);
            service.enableVoiceTransmission(false);
            service.enableVoiceActivation(false);
            if (Permissions.READ_PHONE_STATE.request(this))
                service.enablePhoneCallReaction();
        }

        service.getEventHandler().registerOnConnectionLostListener(this, true);
        service.getEventHandler().registerOnCmdProcessing(this, true);
        service.getEventHandler().registerOnCmdMyselfLoggedIn(this, true);
        service.getEventHandler().registerOnCmdMyselfLoggedOut(this, true);
        service.getEventHandler().registerOnCmdMyselfKickedFromChannel(this, true);
        service.getEventHandler().registerOnCmdUserLoggedIn(this, true);
        service.getEventHandler().registerOnCmdUserLoggedOut(this, true);
        service.getEventHandler().registerOnCmdUserUpdate(this, true);
        service.getEventHandler().registerOnCmdUserJoinedChannel(this, true);
        service.getEventHandler().registerOnCmdUserLeftChannel(this, true);
        service.getEventHandler().registerOnCmdUserTextMessage(this, true);
        service.getEventHandler().registerOnCmdChannelNew(this, true);
        service.getEventHandler().registerOnCmdChannelUpdate(this, true);
        service.getEventHandler().registerOnCmdChannelRemove(this, true);
        service.getEventHandler().registerOnCmdFileNew(this, true);
        service.getEventHandler().registerOnCmdFileRemove(this, true);
        service.getEventHandler().registerOnUserStateChange(this, true);
        service.getEventHandler().registerOnUserVideoCapture(this, true);
        service.getEventHandler().registerOnVoiceActivation(this, true);

        service.setOnVoiceTransmissionToggleListener(this);
        service.setOnVideoCaptureStateListener(this);
        refreshVideoUi();

        adjustSoundSystem();

        if (prefs.get(Preferences.PREF_SOUNDSYSTEM_BLUETOOTH_HEADSET, false)
                && Permissions.BLUETOOTH.request(this))
            service.watchBluetoothHeadset();

        if (Permissions.WAKE_LOCK.request(this))
            wakeLock.acquire();

        int mastervol = prefs.get(Preferences.PREF_SOUNDSYSTEM_MASTERVOLUME, SoundLevel.SOUND_VOLUME_DEFAULT);
        int gain = prefs.get(Preferences.PREF_SOUNDSYSTEM_MICROPHONEGAIN, SoundLevel.SOUND_GAIN_DEFAULT);
        int voxlevel = prefs.get(Preferences.PREF_SOUNDSYSTEM_VOICEACTIVATION_LEVEL, 5);
        boolean voxState = service.isVoiceActivationEnabled();
        boolean txState = service.isVoiceTransmitting();

        // only set volume and gain if tt-instance hasn't already been configured
        if (getClient().getSoundOutputVolume() != mastervol)
            getClient().setSoundOutputVolume(mastervol);
        if (getClient().getSoundInputGainLevel() != gain)
            getClient().setSoundInputGainLevel(gain);
        if (getClient().getVoiceActivationLevel() != voxlevel)
            getClient().setVoiceActivationLevel(voxlevel);

        adjustMuteButton(findViewById(R.id.speakerBtn));
        adjustVoxState(voxState, voxState ? voxlevel : getClient().getSoundInputGainLevel());
        adjustTxState(txState);

        final SeekBar masterSeekBar = findViewById(R.id.master_volSeekBar);
        final SeekBar micSeekBar = findViewById(R.id.mic_gainSeekBar);
        masterSeekBar.setProgress(Utils.refVolumeToPercent(getClient().getSoundOutputVolume()));
        if (service.isVoiceActivationEnabled()) {
            micSeekBar.setProgress(getClient().getVoiceActivationLevel());
        } else {
            micSeekBar.setProgress(Utils.refVolumeToPercent(getClient().getSoundInputGainLevel()));
        }
        TextView volLevel = findViewById(R.id.vollevel_text);
        volLevel.setText(Utils.refVolumeToPercent(mastervol) + "%");
        volLevel.setContentDescription(getString(R.string.speaker_volume_description, volLevel.getText()));
    }

    private void closeTeamTalkService(TeamTalkService service) {
        if (wakeLock.isHeld())
            wakeLock.release();
        service.setOnVoiceTransmissionToggleListener(null);
        service.setOnVideoCaptureStateListener(null);
        closeFullscreenVideo();

        service.getEventHandler().unregisterListener(this);

        filesAdapter.setTeamTalkService(null);
        mediaAdapter.clearTeamTalkService(service);
    }

    @Override
    public void onServiceConnected(TeamTalkService service) {
        initializeTeamTalkService(service);
    }

    @Override
    public void onServiceDisconnected(TeamTalkService service) {
        closeTeamTalkService(service);
    }

    boolean isServiceBound() {
        return (mConnection != null) && mConnection.isBound() && (mConnection.getClient() != null);
    }

    TeamTalkService getService() {
        return mConnection.getService();
    }

    TeamTalkBase getClient() {
        return (mConnection != null) ? mConnection.getClient() : null;
    }

    @Override
    public void onRequestPermissionsResult(int requestCode,
                                           @NonNull String[] permissions, @NonNull int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        Permissions granted = Permissions.onRequestResult(this, requestCode, grantResults);
        if (granted == null) {
            granted = Permissions.fromRequestCode(requestCode);
            if ((granted != Permissions.READ_MEDIA_IMAGES) &&
                (granted != Permissions.READ_MEDIA_VIDEO) &&
                (granted != Permissions.READ_MEDIA_AUDIO))
                return;
        }
        switch (granted) {
            case READ_EXTERNAL_STORAGE:
            case READ_MEDIA_IMAGES:
            case READ_MEDIA_VIDEO:
            case READ_MEDIA_AUDIO:
                if ((Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) || areMediaPermissionsComplete())
                    fileSelectionStart();
                break;
            case WAKE_LOCK:
                wakeLock.acquire();
                break;
            case READ_PHONE_STATE:
                if ((mConnection != null) && mConnection.isBound())
                    getService().enablePhoneCallReaction();
                break;
            case BLUETOOTH:
                if ((mConnection != null) && mConnection.isBound())
                    getService().watchBluetoothHeadset();
                break;
            case CAMERA:
                if ((mConnection != null) && mConnection.isBound())
                    startVideoCaptureInternal(getService().isUsingFrontCamera());
                break;
            default:
                break;
        }
    }

    @Override
    public void onCmdProcessing(int cmdId, boolean complete) {
        if(complete) {
            activecmds.remove(cmdId);
        }
    }

    @Override
    public void onCmdMyselfLoggedIn(int my_userid, UserAccount useraccount) {
        textmsgAdapter.setMyUserID(my_userid);
    }

    @Override
    public void onCmdMyselfLoggedOut() {
        accessibilityAssistant.lockEvents();
        channelsAdapter.notifyDataSetChanged();
        accessibilityAssistant.unlockEvents();
    }

    @Override
    public void onCmdMyselfKickedFromChannel() {
        accessibilityAssistant.lockEvents();
        channelsAdapter.notifyDataSetChanged();
        accessibilityAssistant.unlockEvents();
    }

    @Override
    public void onCmdMyselfKickedFromChannel(User kicker) {
        accessibilityAssistant.lockEvents();
        channelsAdapter.notifyDataSetChanged();
        accessibilityAssistant.unlockEvents();
    }

    @Override
    public void onCmdUserLoggedIn(User user) {
        users.put(user.nUserID, user);

        accessibilityAssistant.lockEvents();
        textmsgAdapter.notifyDataSetChanged();
        accessibilityAssistant.unlockEvents();

        if (sounds.get(SOUND_USERLOGGEDIN) != 0)
            audioIcons.play(sounds.get(SOUND_USERLOGGEDIN), 1.0f, 1.0f, 0, 0, 1.0f);
        if (ttsWrapper != null && prefs.get("server_login_checkbox", false)) {
            String name = Utils.getDisplayName(getBaseContext(), user);
            ttsWrapper.speak(getResources().getString(R.string.text_tts_loggedin, name));
        }
    }

    @Override
    public void onCmdUserLoggedOut(User user) {
        users.remove(user.nUserID);

        accessibilityAssistant.lockEvents();
        textmsgAdapter.notifyDataSetChanged();
        accessibilityAssistant.unlockEvents();

        if (sounds.get(SOUND_USERLOGGEDOFF) != 0)
            audioIcons.play(sounds.get(SOUND_USERLOGGEDOFF), 1.0f, 1.0f, 0, 0, 1.0f);
        if (ttsWrapper != null && prefs.get("server_logout_checkbox", false)) {
            String name = Utils.getDisplayName(getBaseContext(), user);
            ttsWrapper.speak(getResources().getString(R.string.text_tts_loggedout, name));
        }
    }

    @Override
    public void onCmdUserUpdate(User user) {
        if(curchannel != null && curchannel.nChannelID == user.nChannelID) {
            accessibilityAssistant.lockEvents();
            channelsAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();
        }

        subscriptionChange(user);

        users.put(user.nUserID, user);
        accessibilityAssistant.lockEvents();
        textmsgAdapter.notifyDataSetChanged();
        accessibilityAssistant.unlockEvents();
    }

    @Override
    public void onCmdUserJoinedChannel(User user) {

        users.put(user.nUserID, user);
        
        if(user.nUserID == getClient().getMyUserID()) {
            //myself joined channel
            Channel chan = getService().getChannels().get(user.nChannelID);
            setCurrentChannel(chan);
            filesAdapter.update(curchannel);

            setMyChannel(chan);

            //update the displayed channel to the one we're currently in
            accessibilityAssistant.lockEvents();
            channelsAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();
        }
        else if(curchannel != null && curchannel.nChannelID == user.nChannelID) {
            //other user joined current channel
        }
        
        if(mychannel != null && mychannel.nChannelID == user.nChannelID) {
            //event took place in current channel
            
            if(user.nUserID != getClient().getMyUserID()) {
                accessibilityAssistant.lockEvents();
                textmsgAdapter.notifyDataSetChanged();
                channelsAdapter.notifyDataSetChanged();
                if (getClient().getMyChannelID() == user.nChannelID) {
                    if (sounds.get(SOUND_USERJOIN) != 0)
                        audioIcons.play(sounds.get(SOUND_USERJOIN), 1.0f, 1.0f, 0, 0, 1.0f);
                    if (ttsWrapper != null && prefs.get("channel_join_checkbox", false)) {
                        String name = Utils.getDisplayName(getBaseContext(), user);
                        ttsWrapper.speak(getResources().getString(R.string.text_tts_joined_chan, name));
                    }
                }
                accessibilityAssistant.unlockEvents();
            }
            else {
                textmsgAdapter.notifyDataSetChanged();
                channelsAdapter.notifyDataSetChanged();
            }
        }
        else if (user.nUserID != getClient().getMyUserID() && ttsWrapper != null && prefs.get("all_channel_join_checkbox", false)) {
            String name = Utils.getDisplayName(getBaseContext(), user);
            Channel targetChan = getService().getChannels().get(user.nChannelID);
            String chanName = (targetChan.nParentID == 0) ? getString(R.string.text_root_chan) : targetChan.szName;
            ttsWrapper.speak(getString(R.string.text_tts_user_joined_other_channel, name, chanName));
        }
        else if (isVisibleChannel(user.nChannelID)) {
            accessibilityAssistant.lockEvents();
            channelsAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();
        }
    }

    @Override
    public void onCmdUserLeftChannel(int channelid, User user) {

        users.put(user.nUserID, user);
        
        if(user.nUserID == getClient().getMyUserID()) {
            //myself left current channel
            
            textmsgAdapter.notifyDataSetChanged();

            setCurrentChannel(null);
            setMyChannel(null);
        }
        else if(curchannel != null && channelid == curchannel.nChannelID){
            //other user left current channel
            
            accessibilityAssistant.lockEvents();
            textmsgAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();
        }
        
        if(mychannel != null && mychannel.nChannelID == channelid) {
            //event took place in current channel
            
            accessibilityAssistant.lockEvents();
            textmsgAdapter.notifyDataSetChanged();
            channelsAdapter.notifyDataSetChanged();
            if (getClient().getMyChannelID() == channelid) {
                    if (sounds.get(SOUND_USERLEFT) != 0)
                        audioIcons.play(sounds.get(SOUND_USERLEFT), 1.0f, 1.0f, 0, 0, 1.0f);
                if (ttsWrapper != null && prefs.get("channel_leave_checkbox", false)) {
                    String name = Utils.getDisplayName(getBaseContext(), user);
                    ttsWrapper.speak(getResources().getString(R.string.text_tts_left_chan, name));
                }
            }
            accessibilityAssistant.unlockEvents();
        }
        else if (user.nUserID != getClient().getMyUserID() && ttsWrapper != null && prefs.get("all_channel_leave_checkbox", false)) {
            String name = Utils.getDisplayName(getBaseContext(), user);
            Channel targetChan = getService().getChannels().get(channelid);
            String chanName = (targetChan.nParentID == 0) ? getString(R.string.text_root_chan) : targetChan.szName;
            ttsWrapper.speak(getString(R.string.text_tts_user_left_other_channel, name, chanName));
        }
        else if (isVisibleChannel(channelid)) {
            accessibilityAssistant.lockEvents();
            channelsAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();
        }
    }

    @Override
    public void onCmdUserTextMessage(TextMessage textmessage) {
        User sender;
        String name;
        MyTextMessage completemsg = MyTextMessage.mergeMessage(txtmsgMergeBuffer, new MyTextMessage(textmessage, ""));
        switch (textmessage.nMsgType) {
        case TextMsgType.MSGTYPE_CHANNEL :

            accessibilityAssistant.lockEvents();
            textmsgAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();

            if (completemsg == null)
                break;

            if (textmessage.nFromUserID != getService().getTTInstance().getMyUserID()) {
                if (sounds.get(SOUND_CHANMSG) != 0)
                    audioIcons.play(sounds.get(SOUND_CHANMSG), 1.0f, 1.0f, 0, 0, 1.0f);
                if (ttsWrapper != null && prefs.get("channel_message_checkbox", false)) {
                    sender = Utils.getUserForDisplay(getService().getUsers(), textmessage.nFromUserID);
                    name = Utils.getDisplayName(getBaseContext(), sender);
                    ttsWrapper.speak(getString(R.string.text_tts_channel_message, name, completemsg.szMessage));
                }
            }
            else if (textmessage.nFromUserID == getService().getTTInstance().getMyUserID()) {
                if (sounds.get(SOUND_CHANMSGSENT) != 0)
                    audioIcons.play(sounds.get(SOUND_CHANMSGSENT), 1.0f, 1.0f, 0, 0, 1.0f);
                if (ttsWrapper != null && prefs.get("channel_message_sent_checkbox", false)) {
                    ttsWrapper.speak(getString(R.string.text_tts_channel_message_sent, completemsg.szMessage));
                }
            }
            Log.d(TAG, "Channel message in " + this.hashCode());
            break;
        case TextMsgType.MSGTYPE_BROADCAST :
            accessibilityAssistant.lockEvents();
            textmsgAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();

            if (completemsg == null)
                break;

            if (sounds.get(SOUND_BCASTMSG) != 0)
                audioIcons.play(sounds.get(SOUND_BCASTMSG), 1.0f, 1.0f, 0, 0, 1.0f);
            if (ttsWrapper != null && prefs.get("broadcast_message_checkbox", false)) {
                sender = Utils.getUserForDisplay(getService().getUsers(), textmessage.nFromUserID);
                name = Utils.getDisplayName(getBaseContext(), sender);
                ttsWrapper.speak(getString(R.string.text_tts_broadcast_message, name, completemsg.szMessage));
            }
            Log.d(TAG, "Broadcast message in " + this.hashCode());
            break;
        case TextMsgType.MSGTYPE_USER :
            if (completemsg == null)
                break;

            if (sounds.get(SOUND_USERMSG) != 0)
                audioIcons.play(sounds.get(SOUND_USERMSG), 1.0f, 1.0f, 0, 0, 1.0f);
            
            sender = Utils.getUserForDisplay(getService().getUsers(), textmessage.nFromUserID);
            name = Utils.getDisplayName(getBaseContext(), sender);
            if (ttsWrapper != null && prefs.get("private_message_checkbox", false))
                ttsWrapper.speak(getString(R.string.text_tts_private_message, name, completemsg.szMessage));
            Intent action = new Intent(this, TextMessageActivity.class);
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                NotificationChannel mChannel = new NotificationChannel(MSG_NOTIFICATION_CHANNEL_ID, getString(R.string.notification_channel_messages), NotificationManager.IMPORTANCE_HIGH);
                mChannel.enableVibration(false);
                mChannel.setVibrationPattern(null);
                mChannel.enableLights(false);
                mChannel.setSound(null, null);
                notificationManager.createNotificationChannel(mChannel);
            }
            Notification notification = new NotificationCompat.Builder(this, MSG_NOTIFICATION_CHANNEL_ID)
                .setSmallIcon(R.drawable.message)
                .setContentTitle(getString(R.string.private_message_notification, name))
                .setContentText(getString(R.string.private_message_notification_hint))
                .setContentIntent(PendingIntent.getActivity(this, textmessage.nFromUserID, action.putExtra(TextMessageActivity.EXTRA_USERID, textmessage.nFromUserID), PendingIntent.FLAG_IMMUTABLE))
                .setAutoCancel(true)
                .build();
            notificationManager.notify(MESSAGE_NOTIFICATION_TAG, textmessage.nFromUserID, notification);
            break;
        case TextMsgType.MSGTYPE_CUSTOM:
            if (textmessage.szMessage.startsWith("typing\r\n")) {
                boolean isTyping = textmessage.szMessage.endsWith("1");
                if (isTyping) {
                    if (sounds.get(SOUND_TYPING) != 0)
                        audioIcons.play(sounds.get(SOUND_TYPING), 1.0f, 1.0f, 0, 0, 1.0f);

                    if (ttsWrapper != null && prefs.get("typing_checkbox", false)) {
                        sender = Utils.getUserForDisplay(getService().getUsers(), textmessage.nFromUserID);
                        name = Utils.getDisplayName(getBaseContext(), sender);
                        ttsWrapper.speak(getString(R.string.text_tts_user_typing, name));
                    }
                }
            }
            break;
        }
    }

    @Override
    public void onCmdChannelNew(Channel channel) {
        if (curchannel != null && curchannel.nChannelID == channel.nParentID) {
            accessibilityAssistant.lockEvents();
            channelsAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();
        }
    }

    @Override
    public void onCmdChannelUpdate(Channel channel) {
        if (curchannel != null && curchannel.nChannelID == channel.nParentID) {
            accessibilityAssistant.lockEvents();
            channelsAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();
        }

        if(mychannel != null && mychannel.nChannelID == channel.nChannelID) {

            if (ttsWrapper != null) {
                Utils.ttsTransmitUsersToggled(getBaseContext(), mychannel, channel, getService().getUsers()).ifPresent(text -> ttsWrapper.speak(text));
            }

            int myuserid = getClient().getMyUserID();

            if(channel.transmitUsersQueue[0] == myuserid && mychannel.transmitUsersQueue[0] != myuserid) {
                if(sounds.get(SOUND_TXREADY) != 0) {
                    audioIcons.play(sounds.get(SOUND_TXREADY), 1.0f, 1.0f, 0, 0, 1.0f);
                }
            }
            if(mychannel.transmitUsersQueue[0] == myuserid && channel.transmitUsersQueue[0] != myuserid) {
                if(sounds.get(SOUND_TXSTOP) != 0) {
                    audioIcons.play(sounds.get(SOUND_TXSTOP), 1.0f, 1.0f, 0, 0, 1.0f);
                }
            }

            setMyChannel(channel);
        }
        accessibilityAssistant.lockEvents();
        textmsgAdapter.notifyDataSetChanged();
        accessibilityAssistant.unlockEvents();
    }

    @Override
    public void onCmdChannelRemove(Channel channel) {
        if (curchannel != null && curchannel.nChannelID == channel.nParentID) {
            accessibilityAssistant.lockEvents();
            channelsAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();
        }
    }

    @Override
    public void onCmdFileNew(RemoteFile remotefile) {
        filesAdapter.update();
        
        if(activecmds.size() == 0 && getClient().getMyChannelID() == remotefile.nChannelID) {
            if(sounds.get(SOUND_FILESUPDATE) != 0) {
                audioIcons.play(sounds.get(SOUND_FILESUPDATE), 1.0f, 1.0f, 0, 0, 1.0f);
            }
        }
    }

    @Override
    public void onCmdFileRemove(RemoteFile remotefile) {
        filesAdapter.update();
        
        if(activecmds.size() == 0 && getClient().getMyChannelID() == remotefile.nChannelID) {
            if(sounds.get(SOUND_FILESUPDATE) != 0) {
                audioIcons.play(sounds.get(SOUND_FILESUPDATE), 1.0f, 1.0f, 0, 0, 1.0f);
            }
        }
    }

    @Override
    public void onConnectionLost() {
        if(sounds.get(SOUND_SERVERLOST) != 0) {
            audioIcons.play(sounds.get(SOUND_SERVERLOST), 1.0f, 1.0f, 0, 0, 1.0f);
        }
    }

    @Override
    public void onUserStateChange(User user) {
        users.put(user.nUserID, user);
        
        if (curchannel != null && user.nChannelID == curchannel.nChannelID) {
            accessibilityAssistant.lockEvents();
            channelsAdapter.notifyDataSetChanged();
            accessibilityAssistant.unlockEvents();
        }
        
    }

    @Override
    public void onVoiceTransmissionToggle(boolean voiceTransmissionEnabled, boolean isSuspended) {
        adjustTxState(voiceTransmissionEnabled);

        if (!isSuspended) {
            boolean ptt_vibrate = prefs.get("vibrate_checkbox", true) &&
                Permissions.VIBRATE.request(this);
            if (voiceTransmissionEnabled) {
                accessibilityAssistant.shutUp();
                if (sounds.get(SOUND_VOICETXON) != 0) {
                    audioIcons.play(sounds.get(SOUND_VOICETXON), 1.0f, 1.0f, 0, 0, 1.0f);
                }
                if (ptt_vibrate) {
                    Vibrator vibrat = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
                    vibrat.vibrate(50);
                }
            } else {
                if (sounds.get(SOUND_VOICETXOFF) != 0) {
                    audioIcons.play(sounds.get(SOUND_VOICETXOFF), 1.0f, 1.0f, 0, 0, 1.0f);
                }
                if (ptt_vibrate) {
                    Vibrator vibrat = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
                    long[] pattern = { 0, 20, 80, 20 };
                    vibrat.vibrate(pattern, -1);
                }
            }
        }
    }

    @Override
    public void onVoiceActivationToggle(boolean voiceActivationEnabled, boolean isSuspended) {
        adjustVoxState(voiceActivationEnabled, voiceActivationEnabled ? getClient().getVoiceActivationLevel() : getClient().getSoundInputGainLevel());
        if (voiceActivationEnabled) {
            if (sounds.get(SOUND_VOXENABLE) != 0) {
                audioIcons.play(sounds.get(SOUND_VOXENABLE), 1.0f, 1.0f, 0, 0, 1.0f);
            }
        } else {
            if (sounds.get(SOUND_VOXDISABLE) != 0) {
                audioIcons.play(sounds.get(SOUND_VOXDISABLE), 1.0f, 1.0f, 0, 0, 1.0f);
            }
        }
    }

    @Override
    public void onVoiceActivation(boolean bVoiceActive) {
        adjustTxState(bVoiceActive);

        int sound = sounds.get(bVoiceActive ? SOUND_VOXON : SOUND_VOXOFF);
        if (sound != 0)
            audioIcons.play(sound, 1.0f, 1.0f, 0, 0, 1.0f);
    }

    private void announceVideoStatus(int stringResId) {
        String msg = getString(stringResId);
        Toast.makeText(this, msg, Toast.LENGTH_SHORT).show();
        if (ttsWrapper != null) {
            ttsWrapper.speak(msg);
        }
    }

    void openRemoteVideoFullscreen(int sessionId, String displayName) {
        showFullscreenVideoDialog(false, sessionId, displayName);
    }

    void openSelfVideoFullscreen() {
        if (mConnection == null || !mConnection.isBound() || !getService().isVideoTransmissionEnabled()) {
            return;
        }
        showFullscreenVideoDialog(true, 0, getString(R.string.fullscreen_self_title));
    }

    private void showFullscreenVideoDialog(boolean selfMode, int sessionId, String title) {
        closeFullscreenVideo();

        Dialog dialog = new Dialog(this, android.R.style.Theme_Black_NoTitleBar_Fullscreen);
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        dialog.setContentView(R.layout.dialog_fullscreen_video);
        Window win = dialog.getWindow();
        if (win != null) {
            win.setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
            win.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        }

        fullscreenDialog = dialog;
        fullscreenSelfMode = selfMode;
        fullscreenFillScreen = false;
        fullscreenVideoImage = dialog.findViewById(R.id.fullscreen_video_image);
        fullscreenPipPreviewView = dialog.findViewById(R.id.fullscreen_pip_preview);
        fullscreenScaleBtn = dialog.findViewById(R.id.fullscreen_scale_btn);
        fullscreenToggleVideoBtn = dialog.findViewById(R.id.fullscreen_toggle_video_btn);
        fullscreenSwitchCameraBtn = dialog.findViewById(R.id.fullscreen_switch_camera_btn);

        TextView titleView = dialog.findViewById(R.id.fullscreen_video_title);
        titleView.setText(title);

        Button exitBtn = dialog.findViewById(R.id.fullscreen_exit_btn);
        exitBtn.setOnClickListener(v -> closeFullscreenVideo());

        fullscreenScaleBtn.setOnClickListener(v -> {
            fullscreenFillScreen = !fullscreenFillScreen;
            applyFullscreenScaleMode();
        });
        fullscreenToggleVideoBtn.setOnClickListener(v -> toggleVideoTransmission());
        fullscreenSwitchCameraBtn.setOnClickListener(v -> switchCameraTransmission());

        if (selfMode) {
            if (localPreviewBitmap != null) {
                fullscreenVideoImage.setImageBitmap(localPreviewBitmap);
            }
            fullscreenPipPreviewView.setVisibility(View.GONE);
        } else {
            mediaAdapter.attachFullscreenView(sessionId, fullscreenVideoImage);
        }

        applyFullscreenScaleMode();
        updateFullscreenDialogControls();

        dialog.setOnDismissListener(d -> {
            mediaAdapter.detachFullscreenView();
            fullscreenDialog = null;
            fullscreenVideoImage = null;
            fullscreenPipPreviewView = null;
            fullscreenScaleBtn = null;
            fullscreenToggleVideoBtn = null;
            fullscreenSwitchCameraBtn = null;
        });

        dialog.show();
    }

    private void applyFullscreenScaleMode() {
        if (fullscreenVideoImage != null) {
            fullscreenVideoImage.setScaleType(fullscreenFillScreen
                    ? ImageView.ScaleType.CENTER_CROP
                    : ImageView.ScaleType.FIT_CENTER);
        }
        if (fullscreenScaleBtn != null) {
            int labelRes = fullscreenFillScreen
                    ? R.string.action_video_fit_screen
                    : R.string.action_video_fill_screen;
            fullscreenScaleBtn.setText(labelRes);
            fullscreenScaleBtn.setContentDescription(getString(labelRes));
        }
    }

    private void updateFullscreenDialogControls() {
        if (fullscreenDialog == null || !fullscreenDialog.isShowing()) {
            return;
        }
        boolean active = (mConnection != null) && mConnection.isBound() && getService().isVideoTransmissionEnabled();
        boolean multi = (mConnection != null) && mConnection.isBound() && getService().hasMultipleCameras();
        if (fullscreenSelfMode && !active) {
            closeFullscreenVideo();
            return;
        }
        if (fullscreenToggleVideoBtn != null) {
            int res = active ? R.string.action_stop_video : R.string.action_start_video;
            fullscreenToggleVideoBtn.setText(res);
            fullscreenToggleVideoBtn.setContentDescription(getString(res));
        }
        if (fullscreenSwitchCameraBtn != null) {
            fullscreenSwitchCameraBtn.setVisibility((active && multi) ? View.VISIBLE : View.GONE);
        }
        if (fullscreenPipPreviewView != null && !fullscreenSelfMode) {
            fullscreenPipPreviewView.setVisibility(active ? View.VISIBLE : View.GONE);
            if (active && localPreviewBitmap != null) {
                fullscreenPipPreviewView.setImageBitmap(localPreviewBitmap);
            } else if (!active) {
                fullscreenPipPreviewView.setImageDrawable(null);
            }
        }
    }

    void closeFullscreenVideo() {
        if (fullscreenDialog != null) {
            Dialog d = fullscreenDialog;
            fullscreenDialog = null;
            if (d.isShowing()) {
                d.dismiss();
            }
        }
    }

    void toggleVideoTransmission() {
        if ((mConnection == null) || !mConnection.isBound()) {
            return;
        }
        if (getService().isVideoTransmissionEnabled()) {
            getService().stopVideoCapture();
            localPreviewBitmap = null;
            if (sounds.get(SOUND_VOICETXOFF) != 0) {
                audioIcons.play(sounds.get(SOUND_VOICETXOFF), 1.0f, 1.0f, 0, 0, 1.0f);
            }
            announceVideoStatus(R.string.video_stopped);
            refreshVideoUi();
            return;
        }
        if (getClient().getMyChannelID() <= 0) {
            announceVideoStatus(R.string.err_video_not_in_channel);
            return;
        }
        if (Permissions.CAMERA.request(this)) {
            startVideoCaptureInternal(getService().isUsingFrontCamera());
        }
    }

    private void startVideoCaptureInternal(boolean frontCamera) {
        if ((mConnection == null) || !mConnection.isBound()) {
            return;
        }
        if (getService().startVideoCapture(frontCamera)) {
            if (sounds.get(SOUND_VOICETXON) != 0) {
                audioIcons.play(sounds.get(SOUND_VOICETXON), 1.0f, 1.0f, 0, 0, 1.0f);
            }
            announceVideoStatus(getService().isUsingFrontCamera()
                    ? R.string.video_started_front
                    : R.string.video_started_back);
        } else {
            announceVideoStatus(R.string.err_start_video);
        }
        refreshVideoUi();
    }

    void switchCameraTransmission() {
        if ((mConnection == null) || !mConnection.isBound() || !getService().isVideoTransmissionEnabled()) {
            return;
        }
        if (getService().switchCamera()) {
            announceVideoStatus(getService().isUsingFrontCamera()
                    ? R.string.video_started_front
                    : R.string.video_started_back);
        } else {
            announceVideoStatus(R.string.err_start_video);
        }
        refreshVideoUi();
    }

    void refreshVideoUi() {
        invalidateOptionsMenu();
        boolean active = (mConnection != null) && mConnection.isBound() && getService().isVideoTransmissionEnabled();
        if (!active) {
            localPreviewBitmap = null;
        }
        if (mediaFragment != null && mediaFragment.isAdded()) {
            boolean multi = (mConnection != null) && mConnection.isBound() && getService().hasMultipleCameras();
            mediaFragment.updateVideoControls(active, multi);
        }
        updateFullscreenDialogControls();
    }

    @Override
    public void onVideoCaptureStateChanged(boolean active, boolean frontCamera) {
        refreshVideoUi();
    }

    @Override
    public void onUserVideoCapture(int nUserID, int nStreamID) {
        if (nUserID != 0 || mConnection == null || !mConnection.isBound()) {
            return;
        }
        VideoFrame frame = null;
        VideoFrame next;
        while ((next = getClient().acquireUserVideoCaptureFrame(0)) != null) {
            frame = next;
        }
        if (frame == null || frame.frameBuffer == null || frame.nWidth <= 0 || frame.nHeight <= 0
                || frame.frameBuffer.length < frame.nWidth * frame.nHeight * 4) {
            return;
        }
        MediaAdapter.convertBgraToRgba(frame.frameBuffer);
        if (localPreviewBitmap == null
                || localPreviewBitmap.getWidth() != frame.nWidth
                || localPreviewBitmap.getHeight() != frame.nHeight) {
            localPreviewBitmap = Bitmap.createBitmap(frame.nWidth, frame.nHeight, Bitmap.Config.ARGB_8888);
        }
        localPreviewBitmap.copyPixelsFromBuffer(ByteBuffer.wrap(frame.frameBuffer));

        if (mediaFragment != null && mediaFragment.isAdded()) {
            mediaFragment.setLocalPreviewBitmap(localPreviewBitmap);
        }
        if (fullscreenDialog != null && fullscreenDialog.isShowing()) {
            if (fullscreenSelfMode && fullscreenVideoImage != null) {
                fullscreenVideoImage.setImageBitmap(localPreviewBitmap);
                fullscreenVideoImage.invalidate();
            } else if (!fullscreenSelfMode && fullscreenPipPreviewView != null
                    && fullscreenPipPreviewView.getVisibility() == View.VISIBLE) {
                fullscreenPipPreviewView.setImageBitmap(localPreviewBitmap);
                fullscreenPipPreviewView.invalidate();
            }
        }
    }
}
