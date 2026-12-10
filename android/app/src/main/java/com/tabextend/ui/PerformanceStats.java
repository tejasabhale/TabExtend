package com.tabextend.ui;

import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Thread-safe performance metrics collector for the Android receiver.
 */
public final class PerformanceStats {
    private volatile String decoderName = "Detecting...";
    private volatile boolean decoderHardware = false;

    private final AtomicLong totalFrames = new AtomicLong(0);
    private final AtomicLong droppedFrames = new AtomicLong(0);
    private final AtomicLong bytesReceived = new AtomicLong(0);
    private final AtomicLong lastRttUs = new AtomicLong(0);
    private final AtomicLong lastRenderUs = new AtomicLong(0);

    private long windowStartMs = System.currentTimeMillis();
    private long windowFrames = 0;
    private long windowBytes = 0;
    private volatile float currentFps = 0f;
    private volatile float currentBitrateMbps = 0f;

    public void setDecoderInfo(String name, boolean hardware) {
        this.decoderName = name;
        this.decoderHardware = hardware;
    }

    public void recordBytes(int bytes) {
        bytesReceived.addAndGet(bytes);
        windowBytes += bytes;
    }

    public void recordRenderedFrame(long renderUs) {
        totalFrames.incrementAndGet();
        lastRenderUs.set(renderUs);
        windowFrames++;
        long now = System.currentTimeMillis();
        long elapsed = now - windowStartMs;
        if (elapsed >= 1000) {
            currentFps = (windowFrames * 1000f) / elapsed;
            currentBitrateMbps = (windowBytes * 8f) / (elapsed * 1000f);
            windowFrames = 0;
            windowBytes = 0;
            windowStartMs = now;
        }
    }

    public void incrementDroppedFrames() {
        droppedFrames.incrementAndGet();
    }

    public void setLastRttUs(long rttUs) {
        lastRttUs.set(rttUs);
    }

    public String getDecoderName() { return decoderName; }
    public boolean isDecoderHardware() { return decoderHardware; }
    public float getCurrentFps() { return currentFps; }
    public float getCurrentBitrateMbps() { return currentBitrateMbps; }
    public long getDroppedFrames() { return droppedFrames.get(); }
    public long getLastRttUs() { return lastRttUs.get(); }
    public long getLastRenderUs() { return lastRenderUs.get(); }
}
