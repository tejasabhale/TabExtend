package com.tabextend.receiver;

import android.app.Activity;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.TextView;

import com.tabextend.decoder.DecoderCapabilities;
import com.tabextend.decoder.H264VideoDecoder;
import com.tabextend.transport.Protocol;
import com.tabextend.transport.TcpReceiverServer;
import com.tabextend.ui.PerformanceStats;

import java.util.List;
import java.util.Locale;

/**
 * TabExtend Android Receiver Activity (API 16+ compatible, pure Java).
 */
public class MainActivity extends Activity implements SurfaceHolder.Callback, TcpReceiverServer.Listener, H264VideoDecoder.Callback {

    public enum ReceiverState {
        WAITING,
        CONNECTED,
        RECEIVING,
        RECONNECTING,
        ERROR
    }

    private SurfaceView surfaceView;
    private LinearLayout statusPanel;
    private TextView tvState;
    private TextView tvDetails;
    private TextView tvHud;

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final PerformanceStats stats = new PerformanceStats();
    private H264VideoDecoder decoder;
    private TcpReceiverServer server;

    private volatile ReceiverState state = ReceiverState.WAITING;
    private volatile boolean surfaceReady = false;
    private Protocol.VideoConfig pendingConfig = null;
    private boolean hudVisible = false;
    private int streamWidth = 0;
    private int streamHeight = 0;

    private final Runnable hudUpdater = new Runnable() {
        @Override
        public void run() {
            if (hudVisible && state == ReceiverState.RECEIVING) {
                String text = String.format(Locale.US,
                        "%dx%d | %.1f fps | %.2f Mbps | drop %d | %s (%s)",
                        streamWidth, streamHeight,
                        stats.getCurrentFps(),
                        stats.getCurrentBitrateMbps(),
                        stats.getDroppedFrames(),
                        stats.getDecoderName(),
                        stats.isDecoderHardware() ? "HW" : "SW");
                tvHud.setText(text);
            }
            mainHandler.postDelayed(this, 500);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        getWindow().setFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN,
                WindowManager.LayoutParams.FLAG_FULLSCREEN);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        setContentView(R.layout.activity_main);
        applyFullscreenUiFlags();

        surfaceView = (SurfaceView) findViewById(R.id.video_surface);
        statusPanel = (LinearLayout) findViewById(R.id.status_panel);
        tvState = (TextView) findViewById(R.id.tv_state);
        tvDetails = (TextView) findViewById(R.id.tv_details);
        tvHud = (TextView) findViewById(R.id.tv_hud);

        surfaceView.getHolder().addCallback(this);
        findViewById(R.id.root_container).setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                hudVisible = !hudVisible;
                tvHud.setVisibility(hudVisible && state == ReceiverState.RECEIVING ? View.VISIBLE : View.GONE);
            }
        });

        decoder = new H264VideoDecoder(stats, this);

        DisplayMetrics dm = new DisplayMetrics();
        getWindowManager().getDefaultDisplay().getMetrics(dm);

        List<DecoderCapabilities.DecoderInfo> decoders = DecoderCapabilities.findAvcDecoders();
        int caps = Protocol.CAP_LOW_LATENCY;
        for (DecoderCapabilities.DecoderInfo info : decoders) {
            if (info.isHardware) caps |= Protocol.CAP_H264_HW_DECODE;
            else caps |= Protocol.CAP_H264_SW_DECODE;
        }

        if (decoders.isEmpty()) {
            updateState(ReceiverState.ERROR, getString(R.string.state_error),
                    "No H.264 (video/avc) MediaCodec decoder found on this Android device.");
            return;
        }

        DecoderCapabilities.DecoderInfo best = decoders.get(0);
        stats.setDecoderInfo(best.name, best.isHardware);

        server = new TcpReceiverServer(
                Protocol.DEFAULT_PORT,
                dm.widthPixels,
                dm.heightPixels,
                dm.densityDpi,
                caps,
                stats,
                this
        );
        server.start();
        mainHandler.post(hudUpdater);
    }

    private void applyFullscreenUiFlags() {
        if (Build.VERSION.SDK_INT >= 19) {
            getWindow().getDecorView().setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                            | View.SYSTEM_UI_FLAG_FULLSCREEN
                            | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        } else {
            getWindow().getDecorView().setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_LOW_PROFILE | View.SYSTEM_UI_FLAG_FULLSCREEN);
        }
    }

    @Override
    protected void onDestroy() {
        mainHandler.removeCallbacks(hudUpdater);
        if (server != null) server.stop();
        if (decoder != null) decoder.release();
        super.onDestroy();
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        surfaceReady = true;
        if (pendingConfig != null && decoder != null) {
            boolean ok = decoder.prepare(holder.getSurface(),
                    pendingConfig.width, pendingConfig.height, pendingConfig.csd);
            if (ok) {
                updateState(ReceiverState.RECEIVING, getString(R.string.state_receiving), "");
            }
        }
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {}

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        surfaceReady = false;
        if (decoder != null) decoder.release();
    }

    @Override
    public void onWaiting(final int port) {
        mainHandler.post(new Runnable() {
            @Override
            public void run() {
                ReceiverState next = (state == ReceiverState.CONNECTED || state == ReceiverState.RECEIVING)
                        ? ReceiverState.RECONNECTING : ReceiverState.WAITING;
                updateState(next,
                        next == ReceiverState.RECONNECTING ? getString(R.string.state_reconnecting) : getString(R.string.state_waiting),
                        "Listening on port " + port + " | Decoder: " + stats.getDecoderName());
            }
        });
    }

    @Override
    public void onConnected(final String remoteAddress) {
        mainHandler.post(new Runnable() {
            @Override
            public void run() {
                updateState(ReceiverState.CONNECTED, getString(R.string.state_connected),
                        "Host: " + remoteAddress);
            }
        });
    }

    @Override
    public void onVideoConfig(final Protocol.VideoConfig config) {
        mainHandler.post(new Runnable() {
            @Override
            public void run() {
                pendingConfig = config;
                streamWidth = config.width;
                streamHeight = config.height;
                fitSurfaceAspectRatio(config.width, config.height);
                if (surfaceReady) {
                    boolean ok = decoder.prepare(surfaceView.getHolder().getSurface(),
                            config.width, config.height, config.csd);
                    if (ok) {
                        updateState(ReceiverState.RECEIVING, getString(R.string.state_receiving), "");
                    }
                }
            }
        });
    }

    @Override
    public void onVideoFrame(byte[] data, long timestampUs, boolean isKeyframe) {
        if (decoder != null) {
            decoder.enqueueFrame(data, timestampUs, isKeyframe);
        }
    }

    @Override
    public void onDisconnected(final String reason) {
        mainHandler.post(new Runnable() {
            @Override
            public void run() {
                pendingConfig = null;
                if (decoder != null) decoder.release();
                updateState(ReceiverState.RECONNECTING, getString(R.string.state_reconnecting), reason);
            }
        });
    }

    @Override
    public void onError(final String message) {
        mainHandler.post(new Runnable() {
            @Override
            public void run() {
                updateState(ReceiverState.ERROR, getString(R.string.state_error), message);
            }
        });
    }

    @Override
    public void onDecoderReady(String codecName, boolean isHardware) {}

    @Override
    public void onDecoderError(final String message) {
        onError(message);
    }

    @Override
    public void onVideoSizeChanged(final int width, final int height) {
        mainHandler.post(new Runnable() {
            @Override
            public void run() {
                streamWidth = width;
                streamHeight = height;
                fitSurfaceAspectRatio(width, height);
            }
        });
    }

    private void fitSurfaceAspectRatio(int videoW, int videoH) {
        if (videoW <= 0 || videoH <= 0) return;
        View parent = (View) surfaceView.getParent();
        int viewW = parent.getWidth();
        int viewH = parent.getHeight();
        if (viewW <= 0 || viewH <= 0) return;

        float videoAspect = (float) videoW / (float) videoH;
        float viewAspect = (float) viewW / (float) viewH;

        ViewGroup.LayoutParams lp = surfaceView.getLayoutParams();
        if (videoAspect > viewAspect) {
            lp.width = viewW;
            lp.height = Math.round(viewW / videoAspect);
        } else {
            lp.height = viewH;
            lp.width = Math.round(viewH * videoAspect);
        }
        surfaceView.setLayoutParams(lp);
    }

    private void updateState(ReceiverState newState, String title, String details) {
        this.state = newState;
        tvState.setText(title);
        tvDetails.setText(details);
        if (newState == ReceiverState.RECEIVING) {
            statusPanel.setVisibility(View.GONE);
            tvHud.setVisibility(hudVisible ? View.VISIBLE : View.GONE);
        } else {
            statusPanel.setVisibility(View.VISIBLE);
            tvHud.setVisibility(View.GONE);
        }
    }
}
