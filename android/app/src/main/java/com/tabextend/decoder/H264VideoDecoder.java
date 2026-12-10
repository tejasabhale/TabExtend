package com.tabextend.decoder;

import android.media.MediaCodec;
import android.media.MediaFormat;
import android.os.Build;
import android.util.Log;
import android.view.Surface;

import com.tabextend.ui.PerformanceStats;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.concurrent.LinkedBlockingDeque;
import java.util.concurrent.TimeUnit;

/**
 * Low-latency H.264 MediaCodec decoder compatible with Android API 16+.
 * Uses Surface output directly to avoid CPU pixel copies.
 */
public final class H264VideoDecoder {
    private static final String TAG = "TabExtendDecoder";
    private static final int MAX_PENDING_FRAMES = 3;

    public interface Callback {
        void onDecoderReady(String codecName, boolean isHardware);
        void onDecoderError(String message);
        void onVideoSizeChanged(int width, int height);
    }

    private static final class EncodedFrame {
        final byte[] data;
        final long timestampUs;
        final boolean isKeyframe;

        EncodedFrame(byte[] data, long timestampUs, boolean isKeyframe) {
            this.data = data;
            this.timestampUs = timestampUs;
            this.isKeyframe = isKeyframe;
        }
    }

    private final PerformanceStats stats;
    private final Callback callback;
    private final LinkedBlockingDeque<EncodedFrame> frameQueue = new LinkedBlockingDeque<EncodedFrame>(MAX_PENDING_FRAMES);

    private MediaCodec codec;
    private volatile boolean running = false;
    private Thread decodeThread;
    private Surface surface;
    private int width;
    private int height;

    public H264VideoDecoder(PerformanceStats stats, Callback callback) {
        this.stats = stats;
        this.callback = callback;
    }

    public synchronized boolean configure(Surface targetSurface, int width, int height, byte[] csd) {
        release();
        this.surface = targetSurface;
        this.width = width;
        this.height = height;

        if (targetSurface == null || !targetSurface.isValid()) {
            if (callback != null) callback.onDecoderError("Render surface is not valid");
            return false;
        }

        DecoderCapabilities.DecoderInfo selected = DecoderCapabilities.selectBestAvcDecoder();
        if (selected == null) {
            if (callback != null) callback.onDecoderError("No H.264 (video/avc) MediaCodec decoder found on this device.");
            return false;
        }

        try {
            codec = MediaCodec.createByCodecName(selected.name);
            MediaFormat format = MediaFormat.createVideoFormat(DecoderCapabilities.MIME_AVC, width, height);
            if (csd != null && csd.length > 0) {
                format.setByteBuffer("csd-0", ByteBuffer.wrap(csd));
            }
            if (Build.VERSION.SDK_INT >= 30) {
                format.setInteger("low-latency", 1);
            }

            codec.configure(format, targetSurface, null, 0);
            codec.start();

            running = true;
            decodeThread = new Thread(new Runnable() {
                @Override
                public void run() {
                    decodeLoop();
                }
            }, "TabExtend-Decode");
            decodeThread.start();

            stats.setDecoderInfo(selected.name, selected.isHardware);
            if (callback != null) {
                callback.onDecoderReady(selected.name, selected.isHardware);
                callback.onVideoSizeChanged(width, height);
            }
            return true;
        } catch (Exception e) {
            Log.e(TAG, "Failed to start MediaCodec " + selected.name, e);
            release();
            if (callback != null) {
                callback.onDecoderError("MediaCodec init failed (" + selected.name + "): " + e.getMessage());
            }
            return false;
        }
    }

    public void enqueueFrame(byte[] annexBData, long timestampUs, boolean isKeyframe) {
        if (!running || annexBData == null || annexBData.length == 0) return;

        // Bounded low-latency queue: drop oldest non-keyframe if full.
        if (frameQueue.remainingCapacity() == 0) {
            EncodedFrame dropped = frameQueue.pollFirst();
            if (dropped != null) {
                stats.incrementDroppedFrames();
            }
        }
        frameQueue.offerLast(new EncodedFrame(annexBData, timestampUs, isKeyframe));
    }

    @SuppressWarnings("deprecation")
    private void decodeLoop() {
        ByteBuffer[] inputBuffers = codec.getInputBuffers();
        MediaCodec.BufferInfo bufferInfo = new MediaCodec.BufferInfo();

        while (running) {
            try {
                EncodedFrame frame = frameQueue.pollFirst(20, TimeUnit.MILLISECONDS);
                if (frame != null) {
                    int inIndex = codec.dequeueInputBuffer(10000);
                    if (inIndex >= 0) {
                        ByteBuffer dst = inputBuffers[inIndex];
                        dst.clear();
                        if (frame.data.length <= dst.capacity()) {
                            dst.put(frame.data);
                            codec.queueInputBuffer(inIndex, 0, frame.data.length, frame.timestampUs, 0);
                        } else {
                            codec.queueInputBuffer(inIndex, 0, 0, 0, 0);
                            stats.incrementDroppedFrames();
                        }
                    } else {
                        // Input buffer busy: drop frame to preserve low latency.
                        stats.incrementDroppedFrames();
                    }
                }

                // Drain all ready output buffers, rendering immediately.
                while (running) {
                    int outIndex = codec.dequeueOutputBuffer(bufferInfo, 0);
                    if (outIndex >= 0) {
                        long tStart = System.nanoTime();
                        codec.releaseOutputBuffer(outIndex, true);
                        long renderNs = System.nanoTime() - tStart;
                        stats.recordRenderedFrame(renderNs / 1000L);
                    } else if (outIndex == MediaCodec.INFO_OUTPUT_BUFFERS_CHANGED) {
                        codec.getOutputBuffers();
                    } else if (outIndex == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                        MediaFormat newFmt = codec.getOutputFormat();
                        int w = newFmt.getInteger(MediaFormat.KEY_WIDTH);
                        int h = newFmt.getInteger(MediaFormat.KEY_HEIGHT);
                        if (callback != null) callback.onVideoSizeChanged(w, h);
                    } else {
                        break;
                    }
                }
            } catch (IllegalStateException ise) {
                if (running) {
                    Log.e(TAG, "MediaCodec illegal state", ise);
                    if (callback != null) callback.onDecoderError("Decoder error: " + ise.getMessage());
                }
                break;
            } catch (InterruptedException ie) {
                break;
            }
        }
    }

    public synchronized void release() {
        running = false;
        if (decodeThread != null) {
            decodeThread.interrupt();
            try {
                decodeThread.join(500);
            } catch (InterruptedException ignored) {}
            decodeThread = null;
        }
        frameQueue.clear();
        if (codec != null) {
            try {
                codec.stop();
            } catch (Exception ignored) {}
            try {
                codec.release();
            } catch (Exception ignored) {}
            codec = null;
        }
    }
}
