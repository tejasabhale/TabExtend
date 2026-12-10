#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace tabextend {

struct PerfSnapshot {
    double captureMs = 0.0;
    double encodeMs = 0.0;
    double sendMs = 0.0;
    double rttMs = 0.0;
    double fps = 0.0;
    double bitrateMbps = 0.0;
    uint64_t droppedFrames = 0;
    uint64_t reconnectCount = 0;
};

class PerfMonitor {
public:
    void recordCaptureUs(uint64_t us) { lastCaptureUs_.store(us, std::memory_order_relaxed); }
    void recordEncodeUs(uint64_t us)  { lastEncodeUs_.store(us, std::memory_order_relaxed); }
    void recordSendUs(uint64_t us)    { lastSendUs_.store(us, std::memory_order_relaxed); }
    void recordRttUs(uint64_t us)     { lastRttUs_.store(us, std::memory_order_relaxed); }
    void incrementDropped()           { droppedFrames_.fetch_add(1, std::memory_order_relaxed); }
    void incrementReconnect()         { reconnectCount_.fetch_add(1, std::memory_order_relaxed); }

    void recordSentFrame(size_t bytes) {
        windowFrames_.fetch_add(1, std::memory_order_relaxed);
        windowBytes_.fetch_add(bytes, std::memory_order_relaxed);

        auto now = std::chrono::steady_clock::now();
        auto prev = lastWindowNs_.load(std::memory_order_relaxed);
        auto nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count();
        if (prev == 0) {
            lastWindowNs_.store(nowNs, std::memory_order_relaxed);
            return;
        }
        double elapsedSec = static_cast<double>(nowNs - prev) / 1e9;
        if (elapsedSec >= 1.0) {
            uint64_t frames = windowFrames_.exchange(0, std::memory_order_relaxed);
            uint64_t b = windowBytes_.exchange(0, std::memory_order_relaxed);
            lastWindowNs_.store(nowNs, std::memory_order_relaxed);
            fpsX10_.store(static_cast<uint64_t>((frames / elapsedSec) * 10.0), std::memory_order_relaxed);
            kbps_.store(static_cast<uint64_t>((b * 8.0) / (elapsedSec * 1000.0)), std::memory_order_relaxed);
        }
    }

    PerfSnapshot snapshot() const {
        PerfSnapshot s;
        s.captureMs = lastCaptureUs_.load(std::memory_order_relaxed) / 1000.0;
        s.encodeMs  = lastEncodeUs_.load(std::memory_order_relaxed) / 1000.0;
        s.sendMs    = lastSendUs_.load(std::memory_order_relaxed) / 1000.0;
        s.rttMs     = lastRttUs_.load(std::memory_order_relaxed) / 1000.0;
        s.fps       = fpsX10_.load(std::memory_order_relaxed) / 10.0;
        s.bitrateMbps = kbps_.load(std::memory_order_relaxed) / 1000.0;
        s.droppedFrames = droppedFrames_.load(std::memory_order_relaxed);
        s.reconnectCount = reconnectCount_.load(std::memory_order_relaxed);
        return s;
    }

private:
    std::atomic<uint64_t> lastCaptureUs_{0};
    std::atomic<uint64_t> lastEncodeUs_{0};
    std::atomic<uint64_t> lastSendUs_{0};
    std::atomic<uint64_t> lastRttUs_{0};
    std::atomic<uint64_t> droppedFrames_{0};
    std::atomic<uint64_t> reconnectCount_{0};
    std::atomic<uint64_t> windowFrames_{0};
    std::atomic<uint64_t> windowBytes_{0};
    std::atomic<int64_t>  lastWindowNs_{0};
    std::atomic<uint64_t> fpsX10_{0};
    std::atomic<uint64_t> kbps_{0};
};

} // namespace tabextend
