package com.tabextend.decoder;

import android.media.MediaCodec;
import android.media.MediaFormat;
import android.os.Build;
import android.util.Log;
import android.view.Surface;

import com.tabextend.ui.PerformanceStats;

import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.LinkedBlockingDeque;
import java.util.concurrent.TimeUnit;

/**
 * Low-latency H.264 MediaCodec decoder compatible with Android API 16+.
 * Handles Annex-B SPS/PPS extraction (csd-0 / csd-1), deferred configuration,
 * and IDR keyframe synchronization to prevent black screens on API 16 chipsets.
 */
public final class H264VideoDecoder {
    private static final String TAG = "TabExtendDecoder";
    private static final int MAX_PENDING_FRAMES = 4;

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
    private volatile boolean configured = false;
    private boolean waitingForKeyframe = true;
    private Thread decodeThread;
    private Surface surface;
    private int width;
    private int height;

    public H264VideoDecoder(PerformanceStats stats, Callback callback) {
        this.stats = stats;
        this.callback = callback;
    }

    public synchronized boolean prepare(Surface targetSurface, int width, int height, byte[] csd) {
        release();
        this.surface = targetSurface;
        this.width = width;
        this.height = height;
        this.waitingForKeyframe = true;

        if (targetSurface == null || !targetSurface.isValid()) {
            if (callback != null) callback.onDecoderError("Render surface is not valid");
            return false;
        }

        // If SPS/PPS arrived in VIDEO_CONFIG, configure MediaCodec immediately.
        // Otherwise defer until the first frame containing SPS+PPS arrives.
        byte[][] spsPps = extractSpsPps(csd);
        if (spsPps != null && spsPps[0] != null) {
            return startCodec(targetSurface, width, height, spsPps[0], spsPps[1]);
        }

        running = true;
        configured = false;
        return true;
    }

    private synchronized boolean startCodec(Surface targetSurface, int w, int h, byte[] sps, byte[] pps) {
        if (targetSurface == null || !targetSurface.isValid()) return false;

        DecoderCapabilities.DecoderInfo selected = DecoderCapabilities.selectBestAvcDecoder();
        if (selected == null) {
            if (callback != null) callback.onDecoderError("No H.264 (video/avc) MediaCodec decoder found on this device.");
            return false;
        }

        try {
            codec = MediaCodec.createByCodecName(selected.name);
            MediaFormat format = MediaFormat.createVideoFormat(DecoderCapabilities.MIME_AVC, w, h);
            if (sps != null && sps.length > 0) {
                format.setByteBuffer("csd-0", ByteBuffer.wrap(sps));
            }
            if (pps != null && pps.length > 0) {
                format.setByteBuffer("csd-1", ByteBuffer.wrap(pps));
            }
            if (Build.VERSION.SDK_INT >= 30) {
                format.setInteger("low-latency", 1);
            }

            codec.configure(format, targetSurface, null, 0);
            codec.start();

            configured = true;
            running = true;
            waitingForKeyframe = true;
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
                callback.onVideoSizeChanged(w, h);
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

        // Deferred configuration: extract SPS/PPS from first IDR access unit.
        if (!configured) {
            byte[][] spsPps = extractSpsPps(annexBData);
            if (spsPps == null || spsPps[0] == null) {
                // Wait for SPS/PPS before configuring MediaCodec.
                stats.incrementDroppedFrames();
                return;
            }
            if (!startCodec(surface, width, height, spsPps[0], spsPps[1])) {
                return;
            }
        }

        boolean hasIdr = isKeyframe || containsNalType(annexBData, 5);
        if (waitingForKeyframe && !hasIdr) {
            stats.incrementDroppedFrames();
            return;
        }

        // Bounded low-latency queue: never drop a keyframe if we can drop an older P-frame.
        if (frameQueue.remainingCapacity() == 0) {
            EncodedFrame dropped = frameQueue.pollFirst();
            if (dropped != null) {
                stats.incrementDroppedFrames();
            }
        }
        if (hasIdr) {
            waitingForKeyframe = false;
        }
        frameQueue.offerLast(new EncodedFrame(annexBData, timestampUs, hasIdr));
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
                            int flags = frame.isKeyframe ? MediaCodec.BUFFER_FLAG_SYNC_FRAME : 0;
                            if (!frame.isKeyframe && isCodecConfigOnly(frame.data)) {
                                flags = MediaCodec.BUFFER_FLAG_CODEC_CONFIG;
                            }
                            codec.queueInputBuffer(inIndex, 0, frame.data.length, frame.timestampUs, flags);
                        } else {
                            codec.queueInputBuffer(inIndex, 0, 0, 0, 0);
                            stats.incrementDroppedFrames();
                        }
                    } else {
                        stats.incrementDroppedFrames();
                    }
                }

                while (running) {
                    int outIndex = codec.dequeueOutputBuffer(bufferInfo, 0);
                    if (outIndex >= 0) {
                        long tStart = System.nanoTime();
                        boolean render = (bufferInfo.size > 0);
                        codec.releaseOutputBuffer(outIndex, render);
                        if (render) {
                            long renderNs = System.nanoTime() - tStart;
                            stats.recordRenderedFrame(renderNs / 1000L);
                        }
                    } else if (outIndex == MediaCodec.INFO_OUTPUT_BUFFERS_CHANGED) {
                        codec.getOutputBuffers();
                    } else if (outIndex == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                        MediaFormat newFmt = codec.getOutputFormat();
                        if (newFmt.containsKey(MediaFormat.KEY_WIDTH) && newFmt.containsKey(MediaFormat.KEY_HEIGHT)) {
                            int w = newFmt.getInteger(MediaFormat.KEY_WIDTH);
                            int h = newFmt.getInteger(MediaFormat.KEY_HEIGHT);
                            if (callback != null) callback.onVideoSizeChanged(w, h);
                        }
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
        configured = false;
        waitingForKeyframe = true;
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

    /**
     * Splits Annex-B byte stream into individual NAL units and returns {SPS, PPS}.
     */
    static byte[][] extractSpsPps(byte[] data) {
        if (data == null || data.length < 5) return null;
        List<byte[]> nals = splitAnnexBNals(data);
        byte[] sps = null;
        byte[] pps = null;
        for (byte[] nal : nals) {
            int hdrIdx = startCodeLen(nal, 0);
            if (hdrIdx < nal.length) {
                int nalType = nal[hdrIdx] & 0x1F;
                if (nalType == 7 && sps == null) sps = nal;
                else if (nalType == 8 && pps == null) pps = nal;
            }
        }
        if (sps == null && pps == null) return null;
        return new byte[][]{sps, pps};
    }

    private static boolean containsNalType(byte[] data, int targetType) {
        List<byte[]> nals = splitAnnexBNals(data);
        for (byte[] nal : nals) {
            int hdrIdx = startCodeLen(nal, 0);
            if (hdrIdx < nal.length && (nal[hdrIdx] & 0x1F) == targetType) {
                return true;
            }
        }
        return false;
    }

    private static boolean isCodecConfigOnly(byte[] data) {
        List<byte[]> nals = splitAnnexBNals(data);
        if (nals.isEmpty()) return false;
        for (byte[] nal : nals) {
            int hdrIdx = startCodeLen(nal, 0);
            if (hdrIdx < nal.length) {
                int t = nal[hdrIdx] & 0x1F;
                if (t != 7 && t != 8) return false;
            }
        }
        return true;
    }

    private static int startCodeLen(byte[] data, int offset) {
        if (offset + 3 < data.length && data[offset] == 0 && data[offset + 1] == 0) {
            if (data[offset + 2] == 1) return 3;
            if (offset + 4 <= data.length && data[offset + 2] == 0 && data[offset + 3] == 1) return 4;
        }
        return 0;
    }

    private static List<byte[]> splitAnnexBNals(byte[] data) {
        List<byte[]> out = new ArrayList<byte[]>();
        int n = data.length;
        int nalStart = -1;
        for (int i = 0; i <= n - 3; i++) {
            int sc = startCodeLen(data, i);
            if (sc > 0) {
                if (nalStart >= 0 && i > nalStart) {
                    ByteArrayOutputStream bos = new ByteArrayOutputStream();
                    bos.write(0); bos.write(0); bos.write(0); bos.write(1);
                    bos.write(data, nalStart, i - nalStart);
                    out.add(bos.toByteArray());
                }
                nalStart = i + sc;
                i += sc - 1;
            }
        }
        if (nalStart >= 0 && nalStart < n) {
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            bos.write(0); bos.write(0); bos.write(0); bos.write(1);
            bos.write(data, nalStart, n - nalStart);
            out.add(bos.toByteArray());
        }
        return out;
    }
}
