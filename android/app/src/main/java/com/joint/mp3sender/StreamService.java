package com.joint.mp3sender;

import android.app.Activity;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.drawable.Icon;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioPlaybackCaptureConfiguration;
import android.media.AudioRecord;
import android.media.projection.MediaProjection;
import android.media.projection.MediaProjectionManager;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.util.Log;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;

/** Servicio en primer plano que captura el audio del móvil (MediaProjection),
 *  lo codifica en ADPCM y lo envia por BLE al 35mp3. */
public class StreamService extends Service {
    private static final String TAG = "35mp3-svc";
    public static final String ACTION_START = "com.joint.mp3sender.START";
    public static final String ACTION_STOP = "com.joint.mp3sender.STOP";
    public static final String EXTRA_RESULT_CODE = "resultCode";
    public static final String EXTRA_DATA = "data";
    public static final String EXTRA_MUTE = "mute";

    private static final String CHANNEL_ID = "35mp3";
    private static final int NOTIF_ID = 3503;
    private static final int SAMPLE_RATE = 44100;
    private static final int PACKET_BYTES = 512;
    private static final int MAX_QUEUE = 24;

    private HandlerThread mThread;
    private Handler mHandler;
    private MediaProjection mProjection;
    private MediaProjection.Callback mProjectionCb;
    private AudioRecord mRecord;
    private Thread mCaptureThread;
    private volatile boolean mCaptureRun;
    private BleLink mBle;
    private boolean mMute = true;
    private int mPrevVolume = -1;
    private AudioManager mAudioManager;
    private boolean mRunning;
    private boolean mStreaming;
    private boolean mStopping;
    private int mSession;
    private int mLastStartId;
    private int mResultCode;
    private Intent mResultData;

    private final ArrayDeque<byte[]> mAudioQueue = new ArrayDeque<>();
    private boolean mWriteBusy;
    private boolean mAudioWritePending;
    private byte[] mRetryPacket;
    private int mRetryCount;
    private long mWriteSeq;
    private int mPackets;
    private int mDropped;

    @Override
    public void onCreate() {
        super.onCreate();
        mThread = new HandlerThread("35mp3-sender");
        mThread.start();
        mHandler = new Handler(mThread.getLooper());
        mAudioManager = (AudioManager) getSystemService(Context.AUDIO_SERVICE);
        createChannel();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        String action = intent != null ? intent.getAction() : null;
        if (ACTION_STOP.equals(action)) {
            mHandler.post(() -> stopAll("Transmisión detenida", false));
            return START_NOT_STICKY;
        }
        if (!ACTION_START.equals(action)) {
            if (!mRunning) stopSelf();
            return START_NOT_STICKY;
        }
        if (mRunning) return START_NOT_STICKY;

        mRunning = true;
        mStopping = false;
        mStreaming = false;
        mSession++;
        mLastStartId = startId;
        mPackets = 0;
        mDropped = 0;
        mWriteBusy = false;
        mAudioWritePending = false;
        mRetryPacket = null;
        mAudioQueue.clear();
        mResultCode = intent.getIntExtra(EXTRA_RESULT_CODE, Activity.RESULT_CANCELED);
        mResultData = intent.getParcelableExtra(EXTRA_DATA);
        mMute = intent.getBooleanExtra(EXTRA_MUTE, true);

        SenderState.reset();
        SenderState.serviceRunning = true;
        SenderState.phase = "Iniciando…";
        SenderState.detail = "Preparando la captura de audio";

        startForeground(NOTIF_ID, buildNotification("Preparando transmisión…"),
                ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);
        mHandler.post(this::startFlow);
        return START_NOT_STICKY;
    }

    private final BleLink.Listener mBleListener = new BleLink.Listener() {
        @Override public void onBleReady() {
            if (mStopping) return;
            onReady();
        }

        @Override public void onBleStarted(int rate) {
            if (mStopping) return;
            onStarted(rate);
        }

        @Override public void onBleStopped() {
            if (mStopping) return;
            stopAll("El 35mp3 ha detenido la transmisión", false);
        }

        @Override public void onBleKey(int key) {
            if (mStopping) return;
            dispatchMediaKey(key);
        }

        @Override public void onBleDisconnected() {
            if (mStopping) return;
            stopAll("Se perdió la conexión con el 35mp3", true);
        }

        @Override public void onBleError(String message) {
            if (mStopping) return;
            stopAll(message, true);
        }

        @Override public void onBleAudioDone(boolean ok) {
            if (mStopping) return;
            mWriteBusy = false;
            mAudioWritePending = false;
            if (!ok) Log.w(TAG, "escritura de audio rechazada por el GATT");
            pumpAudio();
        }
    };

    private void startFlow() {
        if (mStopping || !mRunning) return;
        if (mResultData == null || mResultCode != Activity.RESULT_OK) {
            stopAll("Captura de audio no autorizada", true);
            return;
        }
        setState("Buscando el 35mp3…", "Acerca el móvil al reproductor; se conecta solo");
        try {
            MediaProjectionManager mpm =
                    (MediaProjectionManager) getSystemService(Context.MEDIA_PROJECTION_SERVICE);
            mProjection = mpm.getMediaProjection(mResultCode, mResultData);
        } catch (Exception e) {
            stopAll("No se pudo iniciar la captura: " + e.getMessage(), true);
            return;
        }
        if (mProjection == null) {
            stopAll("No se pudo iniciar la captura de audio", true);
            return;
        }
        mProjectionCb = new MediaProjection.Callback() {
            @Override
            public void onStop() {
                if (mHandler == null) return;
                mHandler.post(() -> {
                    if (!mStopping) stopAll("Captura detenida por el sistema", true);
                });
            }
        };
        mProjection.registerCallback(mProjectionCb, mHandler);
        mBle = new BleLink(this, mHandler, mBleListener);
        mBle.start();
    }

    private AudioRecord buildRecord() {
        AudioPlaybackCaptureConfiguration cfg =
                new AudioPlaybackCaptureConfiguration.Builder(mProjection)
                        .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
                        .addMatchingUsage(AudioAttributes.USAGE_GAME)
                        .addMatchingUsage(AudioAttributes.USAGE_UNKNOWN)
                        .build();
        AudioFormat fmt = new AudioFormat.Builder()
                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .setSampleRate(SAMPLE_RATE)
                .setChannelMask(AudioFormat.CHANNEL_IN_STEREO)
                .build();
        int min = AudioRecord.getMinBufferSize(SAMPLE_RATE,
                AudioFormat.CHANNEL_IN_STEREO, AudioFormat.ENCODING_PCM_16BIT);
        int buf = Math.max(min * 4, 16384);
        return new AudioRecord.Builder()
                .setAudioFormat(fmt)
                .setBufferSizeInBytes(buf)
                .setAudioPlaybackCaptureConfig(cfg)
                .build();
    }

    private void onReady() {
        if (mStopping) return;
        if (mRecord == null) {
            try {
                mRecord = buildRecord();
            } catch (Exception e) {
                stopAll("No se pudo preparar la captura de audio: " + e.getMessage(), true);
                return;
            }
        }
        if (mRecord.getState() != AudioRecord.STATE_INITIALIZED) {
            stopAll("Este móvil no permite capturar audio interno", true);
            return;
        }
        setState("Esperando al 35mp3…", "El reproductor va a pasar a modo En directo");
        byte[] start = {0x01, 0x01,
                (byte) (SAMPLE_RATE & 0xFF), (byte) ((SAMPLE_RATE >> 8) & 0xFF),
                (byte) ((SAMPLE_RATE >> 16) & 0xFF), (byte) ((SAMPLE_RATE >> 24) & 0xFF)};
        if (!mBle.writeControl(start)) {
            stopAll("No se pudo enviar la orden de inicio al 35mp3", true);
            return;
        }
        final int session = mSession;
        mHandler.postDelayed(() -> {
            if (session == mSession && !mStopping && !mStreaming) {
                stopAll("El 35mp3 no confirma el inicio del audio", true);
            }
        }, 4000);
    }

    private void onStarted(int rate) {
        if (mStopping || mStreaming) return;
        if (rate != SAMPLE_RATE) {
            Log.w(TAG, "el 35mp3 confirma " + rate + " Hz (esperaba " + SAMPLE_RATE + ")");
        }
        if (mMute) mutePhone();
        try {
            mRecord.startRecording();
        } catch (Exception e) {
            stopAll("No se pudo iniciar la captura: " + e.getMessage(), true);
            return;
        }
        if (mRecord.getRecordingState() != AudioRecord.RECORDSTATE_RECORDING) {
            stopAll("No se pudo iniciar la captura de audio", true);
            return;
        }
        mStreaming = true;
        mCaptureRun = true;
        mCaptureThread = new Thread(this::captureLoop, "35mp3-captura");
        mCaptureThread.start();
        setState("Transmitiendo al 35mp3", "Reproduce música en cualquier app del móvil");
        SenderState.streaming = true;
    }

    private void captureLoop() {
        short[] stereo = new short[2048 * 2];
        short[] mono = new short[2048];
        AdpcmStream enc = new AdpcmStream();
        while (mCaptureRun) {
            int n;
            try {
                n = mRecord.read(stereo, 0, stereo.length);
            } catch (Exception e) {
                final String msg = e.getMessage();
                mHandler.post(() -> {
                    if (!mStopping) stopAll("Error leyendo el audio del móvil: " + msg, true);
                });
                break;
            }
            if (n < 0) {
                mHandler.post(() -> {
                    if (!mStopping) stopAll("Error leyendo el audio del móvil", true);
                });
                break;
            }
            if (n == 0) continue;
            int frames = n / 2;
            if (frames > mono.length) frames = mono.length;
            for (int i = 0; i < frames; i++) {
                int l = stereo[2 * i];
                int r = stereo[2 * i + 1];
                mono[i] = (short) ((l + r) >> 1);
            }
            List<byte[]> packets = enc.encode(mono, frames);
            for (final byte[] p : packets) {
                mHandler.post(() -> onAudioPacket(p));
            }
        }
    }

    private void onAudioPacket(byte[] p) {
        if (mStopping || !mStreaming) return;
        if (mAudioQueue.size() >= MAX_QUEUE) {
            mAudioQueue.poll();
            mDropped++;
            SenderState.dropped = mDropped;
        }
        mAudioQueue.add(p);
        pumpAudio();
    }

    private void pumpAudio() {
        if (mStopping || !mStreaming || mWriteBusy || mAudioQueue.isEmpty() || mBle == null) {
            return;
        }
        byte[] p = mAudioQueue.poll();
        mWriteBusy = true;
        mAudioWritePending = true;
        final long seq = ++mWriteSeq;
        if (!mBle.writeAudio(p)) {
            mWriteBusy = false;
            mAudioWritePending = false;
            if (++mRetryCount > 100) {
                mRetryCount = 0;
                stopAll("No se pudo enviar audio por BLE (GATT ocupado)", true);
                return;
            }
            mRetryPacket = p;
            mHandler.postDelayed(this::retryPending, 5);
            return;
        }
        mRetryCount = 0;
        mPackets++;
        SenderState.packets = mPackets;
        final int session = mSession;
        mHandler.postDelayed(() -> {
            if (session == mSession && seq == mWriteSeq && mAudioWritePending && !mStopping) {
                stopAll("El enlace BLE se ha quedado bloqueado", true);
            }
        }, 1200);
    }

    private void retryPending() {
        if (mStopping || !mStreaming || mWriteBusy || mRetryPacket == null) return;
        byte[] p = mRetryPacket;
        mRetryPacket = null;
        mAudioQueue.addFirst(p);
        pumpAudio();
    }

    private void dispatchMediaKey(int key) {
        if (mAudioManager == null) return;
        int code;
        if (key == 0x10) code = KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE;
        else if (key == 0x11) code = KeyEvent.KEYCODE_MEDIA_NEXT;
        else if (key == 0x12) code = KeyEvent.KEYCODE_MEDIA_PREVIOUS;
        else return;
        try {
            long now = SystemClock.uptimeMillis();
            mAudioManager.dispatchMediaKeyEvent(
                    new KeyEvent(now, now, KeyEvent.ACTION_DOWN, code, 0));
            mAudioManager.dispatchMediaKeyEvent(
                    new KeyEvent(now, now, KeyEvent.ACTION_UP, code, 0));
        } catch (Exception e) {
            Log.w(TAG, "dispatchMediaKeyEvent: " + e);
        }
    }

    private void mutePhone() {
        if (mAudioManager == null) return;
        try {
            mPrevVolume = mAudioManager.getStreamVolume(AudioManager.STREAM_MUSIC);
            mAudioManager.setStreamVolume(AudioManager.STREAM_MUSIC, 0, 0);
            Log.i(TAG, "volumen del movil silenciado (era " + mPrevVolume + ")");
        } catch (Exception e) {
            Log.w(TAG, "no se pudo silenciar el movil: " + e);
            mPrevVolume = -1;
        }
    }

    private void restorePhoneVolume() {
        if (mPrevVolume < 0 || mAudioManager == null) return;
        try {
            mAudioManager.setStreamVolume(AudioManager.STREAM_MUSIC, mPrevVolume, 0);
        } catch (Exception e) {
            Log.w(TAG, "no se pudo restaurar el volumen: " + e);
        }
        mPrevVolume = -1;
    }

    private void setState(String phase, String detail) {
        SenderState.phase = phase;
        SenderState.detail = detail;
        SenderState.error = false;
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm != null) {
            try {
                nm.notify(NOTIF_ID, buildNotification(phase));
            } catch (Exception ignored) {
            }
        }
    }

    private void stopAll(String detail, boolean error) {
        if (mStopping) return;
        mStopping = true;
        mStreaming = false;
        mCaptureRun = false;
        if (mRecord != null) {
            try {
                mRecord.stop();
            } catch (Exception ignored) {
            }
        }
        if (mCaptureThread != null) {
            try {
                mCaptureThread.join(300);
            } catch (InterruptedException ignored) {
            }
            mCaptureThread = null;
        }
        if (mRecord != null) {
            try {
                mRecord.release();
            } catch (Exception ignored) {
            }
            mRecord = null;
        }
        restorePhoneVolume();
        BleLink ble = mBle;
        mBle = null;
        if (ble != null) {
            ble.sendStop();
            ble.close();
        }
        mAudioQueue.clear();
        mRetryPacket = null;
        mWriteBusy = false;
        mAudioWritePending = false;
        if (mProjection != null) {
            try {
                if (mProjectionCb != null) mProjection.unregisterCallback(mProjectionCb);
                mProjection.stop();
            } catch (Exception ignored) {
            }
            mProjection = null;
            mProjectionCb = null;
        }
        SenderState.streaming = false;
        SenderState.phase = "Sin transmitir";
        SenderState.detail = detail;
        SenderState.error = error;
        SenderState.serviceRunning = false;
        mRunning = false;
        Log.i(TAG, "fin: " + detail);
        final int session = mSession;
        final int sid = mLastStartId;
        mHandler.postDelayed(() -> {
            if (session != mSession) return; /* ya hay otra transmisión */
            try {
                stopForeground(STOP_FOREGROUND_REMOVE);
            } catch (Exception ignored) {
            }
            stopSelf(sid);
        }, 250);
    }

    private void cleanup() {
        mCaptureRun = false;
        if (mRecord != null) {
            try {
                mRecord.stop();
            } catch (Exception ignored) {
            }
        }
        if (mCaptureThread != null) {
            try {
                mCaptureThread.join(300);
            } catch (InterruptedException ignored) {
            }
            mCaptureThread = null;
        }
        if (mRecord != null) {
            try {
                mRecord.release();
            } catch (Exception ignored) {
            }
            mRecord = null;
        }
        restorePhoneVolume();
        if (mBle != null) {
            try {
                mBle.close();
            } catch (Exception ignored) {
            }
            mBle = null;
        }
        if (mProjection != null) {
            try {
                if (mProjectionCb != null) mProjection.unregisterCallback(mProjectionCb);
                mProjection.stop();
            } catch (Exception ignored) {
            }
            mProjection = null;
            mProjectionCb = null;
        }
    }

    @Override
    public void onDestroy() {
        mStopping = true;
        mCaptureRun = false;
        cleanup();
        if (mRunning) {
            try {
                stopForeground(STOP_FOREGROUND_REMOVE);
            } catch (Exception ignored) {
            }
        }
        mRunning = false;
        SenderState.serviceRunning = false;
        SenderState.streaming = false;
        if (!"Sin transmitir".equals(SenderState.phase)) {
            SenderState.phase = "Sin transmitir";
            SenderState.detail = "Servicio detenido";
            SenderState.error = false;
        }
        if (mThread != null) mThread.quitSafely();
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    private void createChannel() {
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm == null) return;
        NotificationChannel ch = new NotificationChannel(CHANNEL_ID, "Transmisión de audio",
                NotificationManager.IMPORTANCE_LOW);
        ch.setDescription("Estado del altavoz inalámbrico 35mp3");
        ch.setShowBadge(false);
        nm.createNotificationChannel(ch);
    }

    private Notification buildNotification(String text) {
        Intent open = new Intent(this, MainActivity.class);
        open.setFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        PendingIntent pi = PendingIntent.getActivity(this, 0, open,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        Intent stop = new Intent(this, StreamService.class).setAction(ACTION_STOP);
        PendingIntent stopPi = PendingIntent.getService(this, 1, stop,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        Notification.Builder b = new Notification.Builder(this, CHANNEL_ID)
                .setSmallIcon(R.drawable.ic_stat_audio)
                .setContentTitle("35mp3")
                .setContentText(text)
                .setContentIntent(pi)
                .setOngoing(true)
                .setCategory(Notification.CATEGORY_SERVICE)
                .addAction(new Notification.Action.Builder(
                        Icon.createWithResource(this, R.drawable.ic_stat_audio),
                        "Detener", stopPi).build());
        return b.build();
    }

    /** Codificador de flujo: cabecera de 4 bytes + nibbles empaquetados en
     *  paquetes de 512 bytes (el primero lleva la cabecera). */
    private static final class AdpcmStream {
        private final AdpcmEncoder enc = new AdpcmEncoder();
        private final List<byte[]> out = new ArrayList<>(2);
        private boolean first = true;
        private int lowNibble = -1;
        private byte[] packet = new byte[PACKET_BYTES];
        private int len;

        List<byte[]> encode(short[] mono, int n) {
            out.clear();
            for (int i = 0; i < n; i++) {
                short s = mono[i];
                if (first) {
                    first = false;
                    enc.reset(s);
                    put((byte) (s & 0xFF));
                    put((byte) ((s >> 8) & 0xFF));
                    put((byte) 0);
                    put((byte) 0);
                } else {
                    int nib = enc.encodeSample(s);
                    if (lowNibble < 0) {
                        lowNibble = nib;
                    } else {
                        put((byte) (lowNibble | (nib << 4)));
                        lowNibble = -1;
                    }
                }
            }
            return out;
        }

        private void put(byte b) {
            if (len == PACKET_BYTES) flushPacket();
            packet[len++] = b;
        }

        private void flushPacket() {
            out.add(packet);
            packet = new byte[PACKET_BYTES];
            len = 0;
        }
    }
}
