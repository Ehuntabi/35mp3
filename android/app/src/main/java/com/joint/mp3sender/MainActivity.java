package com.joint.mp3sender;

import android.Manifest;
import android.app.Activity;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Typeface;
import android.location.LocationManager;
import android.media.projection.MediaProjectionManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;

public class MainActivity extends Activity {
    private static final int REQ_PERMS = 100;
    private static final int REQ_PROJ = 101;

    private TextView mPhase;
    private TextView mDetail;
    private TextView mStats;
    private CheckBox mMute;
    private Button mStart;
    private Button mStop;
    private boolean mBusy;
    private boolean mStarting;
    private boolean mLocalMsg;
    private String mLocalPhase = "";
    private String mLocalDetail = "";
    private final Handler mUi = new Handler(Looper.getMainLooper());

    private final Runnable mPoll = new Runnable() {
        @Override
        public void run() {
            refresh();
            mUi.postDelayed(this, 250);
        }
    };

    private int dp(int v) {
        return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v,
                getResources().getDisplayMetrics());
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(buildUi());
        refresh();
    }

    @Override
    protected void onResume() {
        super.onResume();
        mUi.post(mPoll);
    }

    @Override
    protected void onPause() {
        mUi.removeCallbacks(mPoll);
        super.onPause();
    }

    private View buildUi() {
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundResource(R.drawable.bg_screen);
        scroll.setFillViewport(true);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(22), dp(26), dp(22), dp(26));
        scroll.addView(root, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView title = new TextView(this);
        title.setText("35mp3");
        title.setTextColor(getColor(R.color.text));
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 34);
        title.setTypeface(null, Typeface.BOLD);
        root.addView(title);

        TextView sub = new TextView(this);
        sub.setText("Altavoz inalámbrico · envía el audio del móvil al reproductor");
        sub.setTextColor(getColor(R.color.accent));
        sub.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        LinearLayout.LayoutParams subLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        subLp.topMargin = dp(2);
        root.addView(sub, subLp);

        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setBackgroundResource(R.drawable.bg_card);
        card.setPadding(dp(18), dp(16), dp(18), dp(16));
        LinearLayout.LayoutParams cardLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        cardLp.topMargin = dp(18);
        root.addView(card, cardLp);

        mPhase = new TextView(this);
        mPhase.setTextColor(getColor(R.color.text));
        mPhase.setTextSize(TypedValue.COMPLEX_UNIT_SP, 21);
        mPhase.setTypeface(null, Typeface.BOLD);
        card.addView(mPhase);

        mDetail = new TextView(this);
        mDetail.setTextColor(getColor(R.color.text_soft));
        mDetail.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        LinearLayout.LayoutParams detailLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        detailLp.topMargin = dp(4);
        card.addView(mDetail, detailLp);

        mStats = new TextView(this);
        mStats.setTextColor(getColor(R.color.text_soft));
        mStats.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        LinearLayout.LayoutParams statsLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        statsLp.topMargin = dp(10);
        card.addView(mStats, statsLp);

        mMute = new CheckBox(this);
        mMute.setText("Silenciar el altavoz del móvil mientras transmito");
        mMute.setTextColor(getColor(R.color.text));
        mMute.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        mMute.setChecked(true);
        LinearLayout.LayoutParams muteLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        muteLp.topMargin = dp(16);
        root.addView(mMute, muteLp);

        LinearLayout buttons = new LinearLayout(this);
        buttons.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams btnsLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        btnsLp.topMargin = dp(12);
        root.addView(buttons, btnsLp);

        mStart = new Button(this);
        mStart.setText("Iniciar transmisión");
        mStart.setAllCaps(false);
        mStart.setTextColor(getColor(R.color.text));
        mStart.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        mStart.setTypeface(null, Typeface.BOLD);
        mStart.setBackgroundResource(R.drawable.btn_primary);
        mStart.setPadding(dp(8), 0, dp(8), 0);
        mStart.setStateListAnimator(null);
        LinearLayout.LayoutParams startLp = new LinearLayout.LayoutParams(0,
                dp(54), 1.35f);
        startLp.rightMargin = dp(10);
        buttons.addView(mStart, startLp);
        mStart.setOnClickListener(v -> onStartClicked());

        mStop = new Button(this);
        mStop.setText("Detener");
        mStop.setAllCaps(false);
        mStop.setTextColor(getColor(R.color.text));
        mStop.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        mStop.setBackgroundResource(R.drawable.btn_secondary);
        mStop.setStateListAnimator(null);
        buttons.addView(mStop, new LinearLayout.LayoutParams(0, dp(54), 1f));
        mStop.setOnClickListener(v -> onStopClicked());

        TextView how = new TextView(this);
        how.setText("CÓMO SE USA\n\n" +
                "1. Enciende el 35mp3 (el reproductor de la pantalla de 3,5\").\n" +
                "2. Pulsa «Iniciar transmisión» y acepta la captura de pantalla.\n" +
                "3. Reproduce música en Spotify, YouTube u otra app: sonará en el 35mp3.\n" +
                "4. Los botones de play, siguiente y anterior de la pantalla del 35mp3 " +
                "controlan la reproducción del móvil.\n\n" +
                "El móvil y el 35mp3 se conectan solos por Bluetooth LE. " +
                "Las apps que protegen su audio (por ejemplo, vídeo con DRM) pueden " +
                "no dejarse capturar. Si desmarcas «silenciar», el móvil también sonará.");
        how.setTextColor(getColor(R.color.text_soft));
        how.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        how.setLineSpacing(dp(2), 1f);
        LinearLayout.LayoutParams howLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        howLp.topMargin = dp(22);
        root.addView(how, howLp);

        return scroll;
    }

    private void refresh() {
        boolean running = SenderState.serviceRunning || SenderState.streaming;
        if (running) mLocalMsg = false;
        if (mStarting && (running || SenderState.error)) mStarting = false;
        String phase = mLocalMsg ? mLocalPhase : SenderState.phase;
        String detail = mLocalMsg ? mLocalDetail : SenderState.detail;
        boolean error = mLocalMsg || SenderState.error;
        mPhase.setText(phase);
        mPhase.setTextColor(getColor(error ? R.color.error : R.color.text));
        mDetail.setText(detail);
        mDetail.setVisibility(detail.isEmpty() ? View.GONE : View.VISIBLE);
        if (SenderState.streaming && !mLocalMsg) {
            mStats.setText("Audio: " + SenderState.packets + " paquetes enviados"
                    + (SenderState.dropped > 0 ? " · " + SenderState.dropped + " descartados" : ""));
            mStats.setVisibility(View.VISIBLE);
        } else {
            mStats.setVisibility(View.GONE);
        }
        boolean busy = mBusy || mStarting;
        mStart.setEnabled(!running && !busy);
        mStop.setEnabled(running);
        mMute.setEnabled(!running);
    }

    private boolean hasPerm(String p) {
        return checkSelfPermission(p) == PackageManager.PERMISSION_GRANTED;
    }

    private void onStartClicked() {
        if (SenderState.serviceRunning) return;
        mLocalMsg = false;
        mBusy = true;
        refresh();
        List<String> need = new ArrayList<>();
        if (!hasPerm(Manifest.permission.RECORD_AUDIO)) need.add(Manifest.permission.RECORD_AUDIO);
        if (Build.VERSION.SDK_INT >= 33 && !hasPerm(Manifest.permission.POST_NOTIFICATIONS)) {
            need.add(Manifest.permission.POST_NOTIFICATIONS);
        }
        if (Build.VERSION.SDK_INT >= 31) {
            if (!hasPerm(Manifest.permission.BLUETOOTH_SCAN)) {
                need.add(Manifest.permission.BLUETOOTH_SCAN);
            }
            if (!hasPerm(Manifest.permission.BLUETOOTH_CONNECT)) {
                need.add(Manifest.permission.BLUETOOTH_CONNECT);
            }
        } else if (!hasPerm(Manifest.permission.ACCESS_FINE_LOCATION)) {
            need.add(Manifest.permission.ACCESS_FINE_LOCATION);
        }
        if (!need.isEmpty()) {
            requestPermissions(need.toArray(new String[0]), REQ_PERMS);
            return;
        }
        startProjection();
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions,
                                           int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode != REQ_PERMS) return;
        boolean ok = hasPerm(Manifest.permission.RECORD_AUDIO);
        if (Build.VERSION.SDK_INT >= 31) {
            ok = ok && hasPerm(Manifest.permission.BLUETOOTH_SCAN)
                    && hasPerm(Manifest.permission.BLUETOOTH_CONNECT);
        } else {
            ok = ok && hasPerm(Manifest.permission.ACCESS_FINE_LOCATION);
        }
        if (!ok) {
            mBusy = false;
            showLocal("Faltan permisos", "Concede micrófono y Bluetooth (o ubicación en Android 10-11) para transmitir.");
            return;
        }
        startProjection();
    }

    private void startProjection() {
        BluetoothManager bm = (BluetoothManager) getSystemService(Context.BLUETOOTH_SERVICE);
        BluetoothAdapter adapter = bm != null ? bm.getAdapter() : null;
        if (adapter == null) {
            mBusy = false;
            showLocal("Sin Bluetooth", "Este móvil no tiene Bluetooth LE.");
            return;
        }
        if (!adapter.isEnabled()) {
            mBusy = false;
            showLocal("Bluetooth apagado", "Activa Bluetooth en el móvil e inténtalo de nuevo.");
            return;
        }
        if (Build.VERSION.SDK_INT < 31) {
            LocationManager lm = (LocationManager) getSystemService(Context.LOCATION_SERVICE);
            if (lm != null && !lm.isLocationEnabled()) {
                mBusy = false;
                showLocal("Ubicación apagada",
                        "En Android 10-11 activa la ubicación del sistema para escanear Bluetooth.");
                return;
            }
        }
        mBusy = true;
        refresh();
        MediaProjectionManager mpm =
                (MediaProjectionManager) getSystemService(Context.MEDIA_PROJECTION_SERVICE);
        try {
            startActivityForResult(mpm.createScreenCaptureIntent(), REQ_PROJ);
        } catch (Exception e) {
            mBusy = false;
            showLocal("No se pudo pedir la captura", e.getMessage());
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_PROJ) return;
        mBusy = false;
        if (resultCode != RESULT_OK || data == null) {
            showLocal("Captura cancelada", "Sin permiso de captura no se puede enviar el audio.");
            return;
        }
        mStarting = true;
        mUi.postDelayed(() -> {
            if (!SenderState.serviceRunning) mStarting = false;
            refresh();
        }, 2000);
        Intent svc = new Intent(this, StreamService.class)
                .setAction(StreamService.ACTION_START)
                .putExtra(StreamService.EXTRA_RESULT_CODE, resultCode)
                .putExtra(StreamService.EXTRA_DATA, data)
                .putExtra(StreamService.EXTRA_MUTE, mMute.isChecked());
        startForegroundService(svc);
        refresh();
    }

    private void onStopClicked() {
        Intent svc = new Intent(this, StreamService.class).setAction(StreamService.ACTION_STOP);
        startService(svc);
    }

    private void showLocal(String phase, String detail) {
        mLocalMsg = true;
        mLocalPhase = phase;
        mLocalDetail = detail;
        mPhase.setText(phase);
        mPhase.setTextColor(getColor(R.color.error));
        mDetail.setText(detail);
        mDetail.setVisibility(View.VISIBLE);
        mStats.setVisibility(View.GONE);
    }
}
