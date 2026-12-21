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

package dk.bearware.backend;

import android.Manifest;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioPlaybackCaptureConfiguration;
import android.media.AudioRecord;
import android.media.projection.MediaProjection;
import android.util.Log;

import androidx.annotation.RequiresApi;
import androidx.annotation.RequiresPermission;

import dk.bearware.AudioBlock;
import dk.bearware.TeamTalkBase;

/**
 * Sends the sound the phone plays (music, videos, games) to the channel
 * instead of the microphone. Android asks the user for consent before the
 * MediaProjection this needs is given, and apps can opt out of being
 * captured. Requires Android 10.
 */
@RequiresApi(29)
public class PhoneAudioSharer {

    private static final String TAG = "bearware";
    private static final int SAMPLE_RATE = 48000, CHANNELS = 1, FRAME_SAMPLES = 960; // 20 msec
    private static final int STREAM_ID = 1;

    private AudioRecord record;
    private Thread thread;
    private volatile boolean running = false;

    public boolean isRunning() {
        return running;
    }

    @RequiresPermission(Manifest.permission.RECORD_AUDIO)
    public boolean start(MediaProjection projection, TeamTalkBase ttclient) {
        if (running)
            return true;
        AudioPlaybackCaptureConfiguration config = new AudioPlaybackCaptureConfiguration.Builder(projection)
                .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
                .addMatchingUsage(AudioAttributes.USAGE_GAME)
                .addMatchingUsage(AudioAttributes.USAGE_UNKNOWN)
                .build();
        AudioFormat format = new AudioFormat.Builder()
                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .setSampleRate(SAMPLE_RATE)
                .setChannelMask(AudioFormat.CHANNEL_IN_MONO)
                .build();
        int minBuf = AudioRecord.getMinBufferSize(SAMPLE_RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT);
        try {
            record = new AudioRecord.Builder()
                    .setAudioFormat(format)
                    .setBufferSizeInBytes(Math.max(minBuf, FRAME_SAMPLES * 2 * 4))
                    .setAudioPlaybackCaptureConfig(config)
                    .build();
            record.startRecording();
        }
        catch (RuntimeException e) {
            Log.e(TAG, "Unable to capture phone audio", e);
            if (record != null)
                record.release();
            record = null;
            return false;
        }
        running = true;
        thread = new Thread(() -> {
            byte[] pcm = new byte[FRAME_SAMPLES * 2 * CHANNELS];
            while (running) {
                int got = 0;
                while (running && got < pcm.length) {
                    int n = record.read(pcm, got, pcm.length - got);
                    if (n < 0) {
                        running = false;
                        break;
                    }
                    got += n;
                }
                if (!running)
                    break;
                AudioBlock block = new AudioBlock();
                block.nStreamID = STREAM_ID;
                block.nSampleRate = SAMPLE_RATE;
                block.nChannels = CHANNELS;
                block.nSamples = FRAME_SAMPLES;
                block.lpRawAudio = pcm.clone();
                // the library's queue may be full, then wait a little
                while (running && !ttclient.insertAudioBlock(block)) {
                    try {
                        Thread.sleep(5);
                    }
                    catch (InterruptedException e) {
                        return;
                    }
                }
            }
        }, "TT phone audio");
        thread.start();
        return true;
    }

    public void stop(TeamTalkBase ttclient) {
        running = false;
        if (thread != null) {
            try {
                thread.join(500);
            }
            catch (InterruptedException ignored) {
            }
            thread = null;
        }
        if (record != null) {
            try {
                record.stop();
            }
            catch (IllegalStateException ignored) {
            }
            record.release();
            record = null;
        }
        // an empty block ends the audio input session, so the microphone can be used again
        AudioBlock end = new AudioBlock();
        end.lpRawAudio = new byte[0];
        ttclient.insertAudioBlock(end);
    }
}
