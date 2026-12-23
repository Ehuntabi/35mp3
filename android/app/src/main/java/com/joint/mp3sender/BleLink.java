package com.joint.mp3sender;

import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattDescriptor;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanFilter;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.content.Context;
import android.os.Handler;
import android.os.ParcelUuid;
import android.util.Log;

import java.util.Collections;
import java.util.List;
import java.util.UUID;

/** Cliente GATT central: busca el 35mp3, se conecta, activa notificaciones y
 *  envia el audio. Todo el estado se toca en el Handler del servicio. */
final class BleLink {
    private static final String TAG = "35mp3-BLE";
    static final UUID SVC = UUID.fromString("35b30000-6d70-4335-8000-35356d703335");
    static final UUID CTRL = UUID.fromString("35b30001-6d70-4335-8000-35356d703335");
    static final UUID AUDIO = UUID.fromString("35b30002-6d70-4335-8000-35356d703335");
    private static final UUID CCCD = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");

    private static final int EVT_STARTED = 0x80;
    private static final int EVT_STOPPED = 0x81;
    private static final int EVT_KEY_PLAY = 0x10;
    private static final int EVT_KEY_NEXT = 0x11;
    private static final int EVT_KEY_PREV = 0x12;
    private static final int MIN_MTU = 515; /* 512 de audio + 3 de cabecera ATT */

    interface Listener {
        void onBleReady();
        void onBleStarted(int rate);
        void onBleStopped();
        void onBleKey(int key);
        void onBleDisconnected();
        void onBleError(String message);
        void onBleAudioDone(boolean ok);
    }

    private final Context mContext;
    private final Handler mHandler;
    private final Listener mListener;
    private final BluetoothManager mBm;
    private BluetoothAdapter mAdapter;
    private BluetoothGatt mGatt;
    private BluetoothGattCharacteristic mCtrl;
    private BluetoothGattCharacteristic mAudio;
    private boolean mReady;
    private boolean mClosed;
    private int mGen;
    private int mMtu;
    private long mLastNotifMs;
    private byte[] mLastNotif;

    BleLink(Context context, Handler handler, Listener listener) {
        mContext = context.getApplicationContext();
        mHandler = handler;
        mListener = listener;
        mBm = (BluetoothManager) mContext.getSystemService(Context.BLUETOOTH_SERVICE);
    }

    void start() {
        mGen++;
        final int gen = mGen;
        mClosed = false;
        mReady = false;
        mAdapter = mBm != null ? mBm.getAdapter() : null;
        if (mAdapter == null) {
            mListener.onBleError("Este móvil no tiene Bluetooth");
            return;
        }
        if (!mAdapter.isEnabled()) {
            mListener.onBleError("Activa Bluetooth en el móvil e inténtalo de nuevo");
            return;
        }
        BluetoothLeScanner scanner = mAdapter.getBluetoothLeScanner();
        if (scanner == null) {
            mListener.onBleError("No se pudo iniciar el escaneo Bluetooth");
            return;
        }
        ScanFilter filter = new ScanFilter.Builder()
                .setServiceUuid(new ParcelUuid(SVC))
                .build();
        ScanSettings settings = new ScanSettings.Builder()
                .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
                .build();
        try {
            scanner.startScan(Collections.singletonList(filter), settings, mScanCallback);
        } catch (SecurityException e) {
            mListener.onBleError("Faltan permisos de Bluetooth");
            return;
        }
        Log.i(TAG, "buscando el 35mp3...");
        mHandler.postDelayed(() -> {
            if (gen != mGen || mClosed || mReady || mGatt != null) return;
            stopScan(scanner);
            mListener.onBleError("No encuentro el 35mp3. Comprueba que esté encendido y cerca.");
        }, 12000);
    }

    private void stopScan(BluetoothLeScanner scanner) {
        if (scanner == null) return;
        try {
            scanner.stopScan(mScanCallback);
        } catch (Exception ignored) {
        }
    }

    private final ScanCallback mScanCallback = new ScanCallback() {
        @Override
        public void onScanResult(int callbackType, ScanResult result) {
            BluetoothDevice device = result.getDevice();
            if (device == null || mGatt != null) return;
            String found = result.getScanRecord() != null
                    ? result.getScanRecord().getDeviceName() : "?";
            Log.i(TAG, "encontrado " + found);
            final int gen = mGen;
            mHandler.post(() -> {
                if (gen != mGen || mClosed || mGatt != null) return;
                BluetoothLeScanner scanner = mAdapter != null ? mAdapter.getBluetoothLeScanner() : null;
                stopScan(scanner);
                try {
                    mGatt = device.connectGatt(mContext, false, mGattCallback,
                            BluetoothDevice.TRANSPORT_LE);
                } catch (SecurityException e) {
                    mGatt = null;
                    mListener.onBleError("Faltan permisos de Bluetooth");
                    return;
                }
                if (mGatt == null) {
                    mListener.onBleError("No se pudo conectar con el 35mp3");
                    return;
                }
                Log.i(TAG, "conectando...");
                mHandler.postDelayed(() -> {
                    if (gen != mGen || mReady || mClosed) return;
                    mListener.onBleError("El 35mp3 no responde (conexión sin completar)");
                }, 12000);
            });
        }

        @Override
        public void onScanFailed(int errorCode) {
            mHandler.post(() -> {
                if (!mClosed) mListener.onBleError("Fallo del escaneo Bluetooth (" + errorCode + ")");
            });
        }
    };

    private void onNotify(byte[] value) {
        if (value == null || value.length == 0) return;
        long now = System.currentTimeMillis();
        if (mLastNotif != null && now - mLastNotifMs < 30 && mLastNotif.length == value.length) {
            boolean same = true;
            for (int i = 0; i < value.length; i++) {
                if (mLastNotif[i] != value[i]) { same = false; break; }
            }
            if (same) return; /* algunas versiones llaman a los dos callbacks */
        }
        mLastNotifMs = now;
        mLastNotif = value.clone();

        int op = value[0] & 0xFF;
        if (op == EVT_STARTED && value.length >= 5) {
            int rate = (value[1] & 0xFF) | ((value[2] & 0xFF) << 8)
                    | ((value[3] & 0xFF) << 16) | ((value[4] & 0xFF) << 24);
            mListener.onBleStarted(rate);
        } else if (op == EVT_STOPPED) {
            mListener.onBleStopped();
        } else if (op == EVT_KEY_PLAY || op == EVT_KEY_NEXT || op == EVT_KEY_PREV) {
            mListener.onBleKey(op);
        } else {
            Log.w(TAG, "notificacion desconocida: " + op);
        }
    }

    private final BluetoothGattCallback mGattCallback = new BluetoothGattCallback() {
        @Override
        public void onConnectionStateChange(BluetoothGatt gatt, int status, int newState) {
            mHandler.post(() -> {
                if (mClosed || gatt != mGatt) return;
                if (status == BluetoothGatt.GATT_SUCCESS && newState == BluetoothProfile.STATE_CONNECTED) {
                    Log.i(TAG, "conectado; descubriendo servicios");
                    if (!gatt.discoverServices()) {
                        mListener.onBleError("No se pudieron leer los servicios del 35mp3");
                    }
                } else if (newState == BluetoothProfile.STATE_DISCONNECTED
                        || status != BluetoothGatt.GATT_SUCCESS) {
                    boolean wasReady = mReady;
                    mReady = false;
                    closeGattOnly();
                    if (wasReady) {
                        mListener.onBleDisconnected();
                    } else {
                        mListener.onBleError("No se pudo conectar con el 35mp3 (" + status + ")");
                    }
                }
            });
        }

        @Override
        public void onServicesDiscovered(BluetoothGatt gatt, int status) {
            mHandler.post(() -> {
                if (mClosed || gatt != mGatt) return;
                if (status != BluetoothGatt.GATT_SUCCESS) {
                    mListener.onBleError("No se pudieron leer los servicios del 35mp3");
                    return;
                }
                BluetoothGattService svc = gatt.getService(SVC);
                if (svc == null) {
                    mListener.onBleError("El dispositivo no es un 35mp3 (falta el servicio)");
                    return;
                }
                mCtrl = svc.getCharacteristic(CTRL);
                mAudio = svc.getCharacteristic(AUDIO);
                if (mCtrl == null || mAudio == null) {
                    mListener.onBleError("El 35mp3 no expone los canales de audio");
                    return;
                }
                mMtu = 23;
                boolean asked = gatt.requestMtu(517);
                Log.i(TAG, "requestMtu(517)=" + asked);
                if (!asked) {
                    mListener.onBleError("No se pudo negociar el tamaño de paquete BLE");
                    return;
                }
                mHandler.postDelayed(() -> {
                    if (mClosed || mReady || mCtrl == null) return;
                    if (mMtu < MIN_MTU) {
                        mListener.onBleError("El enlace BLE no negoció un MTU suficiente (" + mMtu + ")");
                    }
                }, 4000);
            });
        }

        @Override
        public void onMtuChanged(BluetoothGatt gatt, int mtu, int status) {
            mHandler.post(() -> {
                if (mClosed || gatt != mGatt) return;
                mMtu = mtu;
                Log.i(TAG, "MTU=" + mtu + " status=" + status);
                if (status != BluetoothGatt.GATT_SUCCESS || mtu < MIN_MTU) {
                    mListener.onBleError("MTU insuficiente para el audio (" + mtu
                            + "; hace falta " + MIN_MTU + ")");
                    return;
                }
                configure();
            });
        }

        @Override
        public void onDescriptorWrite(BluetoothGatt gatt, BluetoothGattDescriptor descriptor, int status) {
            mHandler.post(() -> {
                if (mClosed || gatt != mGatt) return;
                if (status != BluetoothGatt.GATT_SUCCESS) {
                    mListener.onBleError("No se pudo activar la notificación del 35mp3");
                    return;
                }
                mReady = true;
                Log.i(TAG, "BLE listo");
                mListener.onBleReady();
            });
        }

        @Override
        public void onCharacteristicWrite(BluetoothGatt gatt, BluetoothGattCharacteristic ch, int status) {
            final boolean isAudio = ch != null && AUDIO.equals(ch.getUuid());
            mHandler.post(() -> {
                if (mClosed || gatt != mGatt) return;
                if (isAudio) mListener.onBleAudioDone(status == BluetoothGatt.GATT_SUCCESS);
            });
        }

        @Override
        public void onCharacteristicChanged(BluetoothGatt gatt, BluetoothGattCharacteristic ch) {
            final byte[] value = ch != null ? ch.getValue() : null;
            mHandler.post(() -> {
                if (mClosed || gatt != mGatt) return;
                onNotify(value);
            });
        }

        @Override
        public void onCharacteristicChanged(BluetoothGatt gatt, BluetoothGattCharacteristic ch,
                                            byte[] value) {
            mHandler.post(() -> {
                if (mClosed || gatt != mGatt) return;
                onNotify(value);
            });
        }
    };

    private void configure() {
        if (mGatt == null || mCtrl == null) return;
        try {
            mGatt.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH);
        } catch (Exception e) {
            Log.w(TAG, "connectionPriority: " + e);
        }
        if (!mGatt.setCharacteristicNotification(mCtrl, true)) {
            mListener.onBleError("No se pudo suscribir a las notificaciones del 35mp3");
            return;
        }
        BluetoothGattDescriptor d = mCtrl.getDescriptor(CCCD);
        if (d == null) {
            mListener.onBleError("El 35mp3 no tiene descriptor de notificaciones");
            return;
        }
        d.setValue(BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE);
        if (!mGatt.writeDescriptor(d)) {
            mListener.onBleError("No se pudo activar la notificación del 35mp3");
        }
    }

    boolean isReady() {
        return mReady;
    }

    /** Envia un paquete de audio sin respuesta. Devuelve false si el GATT
     *  estaba ocupado (hay que reintentar el mismo paquete). */
    @SuppressLint("MissingPermission")
    boolean writeAudio(byte[] data) {
        if (!mReady || mGatt == null || mAudio == null) return false;
        try {
            mAudio.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE);
            mAudio.setValue(data);
            return mGatt.writeCharacteristic(mAudio);
        } catch (SecurityException e) {
            return false;
        }
    }

    @SuppressLint("MissingPermission")
    boolean writeControl(byte[] data) {
        if (!mReady || mGatt == null || mCtrl == null) return false;
        try {
            mCtrl.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT);
            mCtrl.setValue(data);
            return mGatt.writeCharacteristic(mCtrl);
        } catch (SecurityException e) {
            return false;
        }
    }

    void sendStop() {
        if (mReady && !mClosed) {
            try {
                writeControl(new byte[]{0x02});
            } catch (Exception ignored) {
            }
        }
    }

    private void closeGattOnly() {
        if (mGatt != null) {
            try {
                mGatt.disconnect();
            } catch (Exception ignored) {
            }
            try {
                mGatt.close();
            } catch (Exception ignored) {
            }
            mGatt = null;
        }
        mCtrl = null;
        mAudio = null;
        mReady = false;
    }

    void close() {
        mClosed = true;
        mGen++;
        stopScan(mAdapter != null ? mAdapter.getBluetoothLeScanner() : null);
        closeGattOnly();
    }
}
