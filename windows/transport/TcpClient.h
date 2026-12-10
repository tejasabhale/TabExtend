#pragma once

#include "message-format.h"
#include "diagnostics/PerfMonitor.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace tabextend {

struct RemoteDeviceInfo {
    std::string deviceName;
    uint16_t width = 800;
    uint16_t height = 480;
    uint16_t dpi = 160;
    uint32_t capabilities = 0;
};

class TcpClient {
public:
    using DisconnectedCallback = std::function<void(const std::string& reason)>;
    using HelloCallback = std::function<void(const RemoteDeviceInfo& info)>;

    explicit TcpClient(PerfMonitor& perf);
    ~TcpClient();

    bool connectToHost(const std::string& host, uint16_t port, int timeoutMs = 3000);
    void disconnect();
    bool isConnected() const { return connected_.load(); }

    bool sendHello();
    bool sendVideoConfig(const protocol::VideoConfigPayload& cfg);
    bool enqueueVideoFrame(std::vector<uint8_t>&& annexBData, uint64_t timestampUs, bool isKeyframe);
    bool sendPing();

    void setDisconnectedCallback(DisconnectedCallback cb) { onDisconnected_ = std::move(cb); }
    void setHelloCallback(HelloCallback cb) { onHello_ = std::move(cb); }

private:
    struct QueuedFrame {
        std::vector<uint8_t> data;
        uint64_t timestampUs = 0;
        bool isKeyframe = false;
    };

    bool sendRawPacket(protocol::MessageType type, uint16_t flags, uint64_t timestampUs,
                       const uint8_t* payload, uint32_t length);
    bool writeAll(const uint8_t* data, size_t len);
    bool readAll(uint8_t* data, size_t len);

    void writerLoop();
    void readerLoop();

    PerfMonitor& perf_;
    uintptr_t socket_ = ~uintptr_t(0); // INVALID_SOCKET
    std::atomic<bool> connected_{false};
    std::atomic<bool> running_{false};
    std::atomic<uint32_t> sequence_{0};

    std::mutex sendMutex_;
    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::deque<QueuedFrame> frameQueue_;
    static constexpr size_t MAX_QUEUE_FRAMES = 2;

    std::thread writerThread_;
    std::thread readerThread_;

    DisconnectedCallback onDisconnected_;
    HelloCallback onHello_;
};

} // namespace tabextend
