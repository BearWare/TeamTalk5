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

import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaFormat;
import android.media.MediaMuxer;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.MediaStore;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

import dk.bearware.AudioFileFormat;
import dk.bearware.TeamTalkBase;

/**
 * Records the audio of a channel to a file. The TeamTalk library writes a
 * WAV file, which is then encoded to M4A (AAC) or OGG (Opus) with Android's
 * own encoders, so no extra libraries are needed. The finished file is put
 * in Music/TeamTalk.
 */
public class ConversationRecorder {

    public static final int FORMAT_WAV = 0, FORMAT_M4A = 1, FORMAT_OGG = 2;

    public interface Listener {
        /** Called on the main thread. location is null when saving failed. */
        void onRecordingSaved(String location);
    }

    private static final String TAG = "bearware";
    private final Context context;
    private TeamTalkBase ttclient;
    private File wavFile;
    private String baseName;
    private int format;
    private int channelId;

    public ConversationRecorder(Context context) {
        this.context = context.getApplicationContext();
    }

    public static boolean isFormatSupported(int format) {
        return format != FORMAT_OGG || Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q;
    }

    public boolean isRecording() {
        return wavFile != null;
    }

    public boolean start(TeamTalkBase ttclient, int channelId, String channelName, int format) {
        if (isRecording() || !isFormatSupported(format))
            return false;
        File dir = context.getExternalFilesDir(Environment.DIRECTORY_MUSIC);
        if (dir == null)
            dir = context.getFilesDir();
        if (!dir.exists() && !dir.mkdirs())
            return false;
        String chan = (channelName == null || channelName.isEmpty()) ? "root" : channelName.replaceAll("[\\\\/:*?\"<>|]", "_");
        String time = new SimpleDateFormat("yyyy-MM-dd HH-mm-ss", Locale.ROOT).format(new Date());
        baseName = "TeamTalk " + chan + " " + time;
        File wav = new File(dir, baseName + ".wav");
        if (!ttclient.startRecordingMuxedAudioFile(channelId, wav.getAbsolutePath(), AudioFileFormat.AFF_WAVE_FORMAT))
            return false;
        this.ttclient = ttclient;
        this.channelId = channelId;
        this.format = format;
        this.wavFile = wav;
        return true;
    }

    /** Stop recording, then encode and save the file in the background. */
    public void stop(Listener listener) {
        if (!isRecording())
            return;
        ttclient.stopRecordingMuxedAudioFile(channelId);
        final File wav = wavFile;
        final String name = baseName;
        final int fmt = format;
        wavFile = null;
        Handler main = new Handler(Looper.getMainLooper());
        new Thread(() -> {
            String location = null;
            try {
                File out = wav;
                String mime = "audio/wav";
                if (fmt == FORMAT_M4A) {
                    out = new File(wav.getParentFile(), name + ".m4a");
                    encode(wav, out, MediaFormat.MIMETYPE_AUDIO_AAC, MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4);
                    mime = "audio/mp4";
                }
                else if (fmt == FORMAT_OGG && Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                    out = new File(wav.getParentFile(), name + ".ogg");
                    encode(wav, out, MediaFormat.MIMETYPE_AUDIO_OPUS, MediaMuxer.OutputFormat.MUXER_OUTPUT_OGG);
                    mime = "audio/ogg";
                }
                if (out != wav && !wav.delete())
                    Log.w(TAG, "Could not delete " + wav);
                location = publish(out, mime);
            }
            catch (IOException | RuntimeException e) {
                Log.e(TAG, "Saving recording failed", e);
            }
            final String result = location;
            main.post(() -> listener.onRecordingSaved(result));
        }, "TT recording").start();
    }

    /** Copy the file to Music/TeamTalk. Returns where the user finds it. */
    private String publish(File file, String mime) throws IOException {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q)
            return file.getAbsolutePath();
        ContentResolver resolver = context.getContentResolver();
        ContentValues values = new ContentValues();
        values.put(MediaStore.MediaColumns.DISPLAY_NAME, file.getName());
        values.put(MediaStore.MediaColumns.MIME_TYPE, mime);
        values.put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_MUSIC + "/TeamTalk");
        values.put(MediaStore.MediaColumns.IS_PENDING, 1);
        Uri uri = resolver.insert(MediaStore.Audio.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY), values);
        if (uri == null)
            return file.getAbsolutePath();
        try (InputStream in = new FileInputStream(file); OutputStream os = resolver.openOutputStream(uri)) {
            if (os == null)
                throw new IOException("No output stream");
            byte[] buf = new byte[64 * 1024];
            int n;
            while ((n = in.read(buf)) > 0)
                os.write(buf, 0, n);
        }
        values.clear();
        values.put(MediaStore.MediaColumns.IS_PENDING, 0);
        resolver.update(uri, values, null, null);
        if (!file.delete())
            Log.w(TAG, "Could not delete " + file);
        return Environment.DIRECTORY_MUSIC + "/TeamTalk/" + file.getName();
    }

    /** Encode a 16 bit PCM WAV file with one of Android's audio encoders. */
    private static void encode(File wav, File out, String mime, int muxerFormat) throws IOException {
        try (RandomAccessFile in = new RandomAccessFile(wav, "r")) {
            // find the fmt and data chunks
            in.seek(12);
            int sampleRate = 0, channels = 0;
            long dataStart = -1, dataSize = 0;
            byte[] hdr = new byte[8];
            while (in.getFilePointer() + 8 <= in.length()) {
                in.readFully(hdr);
                ByteBuffer bb = ByteBuffer.wrap(hdr).order(ByteOrder.LITTLE_ENDIAN);
                String id = new String(hdr, 0, 4, "US-ASCII");
                long size = bb.getInt(4) & 0xffffffffL;
                if (id.equals("fmt ")) {
                    byte[] fmt = new byte[(int) size];
                    in.readFully(fmt);
                    ByteBuffer f = ByteBuffer.wrap(fmt).order(ByteOrder.LITTLE_ENDIAN);
                    channels = f.getShort(2);
                    sampleRate = f.getInt(4);
                }
                else if (id.equals("data")) {
                    dataStart = in.getFilePointer();
                    dataSize = Math.min(size, in.length() - dataStart);
                    break;
                }
                else {
                    in.seek(in.getFilePointer() + size + (size & 1));
                }
            }
            if (dataStart < 0 || sampleRate <= 0 || channels <= 0)
                throw new IOException("Not a PCM WAV file");

            MediaFormat format = MediaFormat.createAudioFormat(mime, sampleRate, channels);
            format.setInteger(MediaFormat.KEY_BIT_RATE, mime.equals(MediaFormat.MIMETYPE_AUDIO_AAC) ? 128000 : 64000);
            if (mime.equals(MediaFormat.MIMETYPE_AUDIO_AAC))
                format.setInteger(MediaFormat.KEY_AAC_PROFILE, MediaCodecInfo.CodecProfileLevel.AACObjectLC);
            format.setInteger(MediaFormat.KEY_MAX_INPUT_SIZE, 16384);

            MediaCodec codec = MediaCodec.createEncoderByType(mime);
            MediaMuxer muxer = new MediaMuxer(out.getAbsolutePath(), muxerFormat);
            try {
                codec.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
                codec.start();
                in.seek(dataStart);
                long remaining = dataSize, written = 0;
                int bytesPerFrame = 2 * channels;
                boolean inputDone = false, muxing = false;
                int track = -1;
                MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
                byte[] chunk = new byte[4096 * bytesPerFrame];
                while (true) {
                    if (!inputDone) {
                        int idx = codec.dequeueInputBuffer(10000);
                        if (idx >= 0) {
                            ByteBuffer buf = codec.getInputBuffer(idx);
                            int max = Math.min(buf.capacity(), chunk.length);
                            max -= max % bytesPerFrame;
                            int n = (int) Math.min(max, remaining);
                            if (n > 0)
                                in.readFully(chunk, 0, n);
                            long pts = written / bytesPerFrame * 1000000L / sampleRate;
                            if (n <= 0) {
                                codec.queueInputBuffer(idx, 0, 0, pts, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                                inputDone = true;
                            }
                            else {
                                buf.clear();
                                buf.put(chunk, 0, n);
                                codec.queueInputBuffer(idx, 0, n, pts, 0);
                                remaining -= n;
                                written += n;
                            }
                        }
                    }
                    int out_idx = codec.dequeueOutputBuffer(info, 10000);
                    if (out_idx == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                        track = muxer.addTrack(codec.getOutputFormat());
                        muxer.start();
                        muxing = true;
                    }
                    else if (out_idx >= 0) {
                        ByteBuffer outBuf = codec.getOutputBuffer(out_idx);
                        if ((info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) == 0 && info.size > 0 && muxing) {
                            outBuf.position(info.offset);
                            outBuf.limit(info.offset + info.size);
                            muxer.writeSampleData(track, outBuf, info);
                        }
                        codec.releaseOutputBuffer(out_idx, false);
                        if ((info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0)
                            break;
                    }
                }
                if (muxing)
                    muxer.stop();
            }
            finally {
                codec.release();
                muxer.release();
            }
        }
    }
}
