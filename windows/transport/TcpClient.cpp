#include "transport/TcpClient.h"
#include "diagnostics/Logger.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <chrono>

namespace tabextend {

namespace {
uint64_t nowMonotonicUs() {
    auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}
} // namespace

TcpClient::TcpClient(PerfMonitor& perf) : perf_(perf) {
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
}

TcpClient::~TcpClient() {
    disconnect();
    WSACleanup();
}

bool TcpClient::connectToHost(const std::string& host, uint16_t port, int timeoutMs) {
    disconnect();

    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        TE_LOG_ERROR("TCP", "socket() failed");
        return false;
    }

    BOOL nodelay = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
    int sndBuf = 256 * 1024;
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&sndBuf), sizeof(sndBuf));
    DWORD tv = static_cast<DWORD>(timeoutMs);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        closesocket(s);
        TE_LOG_ERROR("TCP", "Invalid IPv4 address: " + host);
        return false;
    }

    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        closesocket(s);
        return false;
    }

    // Restore blocking mode for reader (with 2s timeout so stop() wakes cleanly)
    DWORD rcvTimeout = 2000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rcvTimeout), sizeof(rcvTimeout));

    socket_ = static_cast<uintptr_t>(s);
    connected_.store(true);
    running_.store(true);

    writerThread_ = std::thread(&TcpClient::writerLoop, this);
    readerThread_ = std::thread(&TcpClient::readerLoop, this);

    TE_LOG_INFO("TCP", "Connected to " + host + ":" + std::to_string(port));
    return sendHello();
}

void TcpClient::disconnect() {
    bool wasRunning = running_.exchange(false);
    if (connected_.exchange(false)) {
        sendRawPacket(protocol::MessageType::DISCONNECT, protocol::Flags::NONE, nowMonotonicUs(), nullptr, 0);
    }

    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        frameQueue_.clear();
    }
    queueCv_.notify_all();

    SOCKET s = static_cast<SOCKET>(socket_);
    if (s != INVALID_SOCKET) {
        shutdown(s, SD_BOTH);
        closesocket(s);
        socket_ = static_cast<uintptr_t>(INVALID_SOCKET);
    }

    if (wasRunning) {
        if (writerThread_.joinable() && std::this_thread::get_id() != writerThread_.get_id()) {
            writerThread_.join();
        }
        if (readerThread_.joinable() && std::this_thread::get_id() != readerThread_.get_id()) {
            readerThread_.join();
        }
    }
}

bool TcpClient::sendHello() {
    protocol::HelloPayload hello;
    hello.role = protocol::Role::WINDOWS_HOST;
    hello.capabilities = protocol::Capabilities::LOW_LATENCY;
    hello.deviceName = "TabExtend-Windows";
    auto payload = protocol::encodeHello(hello);
    return sendRawPacket(protocol::MessageType::HELLO, protocol::Flags::NONE, nowMonotonicUs(),
                         payload.data(), static_cast<uint32_t>(payload.size()));
}

bool TcpClient::sendVideoConfig(const protocol::VideoConfigPayload& cfg) {
    auto payload = protocol::encodeVideoConfig(cfg);
    return sendRawPacket(protocol::MessageType::VIDEO_CONFIG, protocol::Flags::NONE, nowMonotonicUs(),
                         payload.data(), static_cast<uint32_t>(payload.size()));
}

bool TcpClient::enqueueVideoFrame(std::vector<uint8_t>&& annexBData, uint64_t timestampUs, bool isKeyframe) {
    if (!connected_.load()) return false;
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (frameQueue_.size() >= MAX_QUEUE_FRAMES) {
            // Drop oldest non-keyframe (or oldest frame) to avoid latency buildup.
            frameQueue_.pop_front();
            perf_.incrementDropped();
        }
        frameQueue_.push_back(QueuedFrame{std::move(annexBData), timestampUs, isKeyframe});
    }
    queueCv_.notify_one();
    return true;
}

bool TcpClient::sendPing() {
    uint8_t payload[8];
    protocol::writeU64BE(payload, nowMonotonicUs());
    return sendRawPacket(protocol::MessageType::PING, protocol::Flags::NONE, nowMonotonicUs(), payload, 8);
}

bool TcpClient::sendRawPacket(protocol::MessageType type, uint16_t flags, uint64_t timestampUs,
                              const uint8_t* payload, uint32_t length) {
    if (socket_ == static_cast<uintptr_t>(INVALID_SOCKET)) return false;

    protocol::PacketHeader hdr;
    hdr.type = static_cast<uint8_t>(type);
    hdr.flags = flags;
    hdr.sequence = ++sequence_;
    hdr.timestampUs = timestampUs;
    hdr.payloadLength = length;

    uint8_t hdrBytes[protocol::HEADER_SIZE];
    protocol::encodeHeader(hdr, hdrBytes);

    std::lock_guard<std::mutex> lock(sendMutex_);
    if (!writeAll(hdrBytes, protocol::HEADER_SIZE)) return false;
    if (length > 0 && payload != nullptr) {
        if (!writeAll(payload, length)) return false;
    }
    return true;
}

bool TcpClient::writeAll(const uint8_t* data, size_t len) {
    SOCKET s = static_cast<SOCKET>(socket_);
    size_t sent = 0;
    while (sent < len) {
        int n = ::send(s, reinterpret_cast<const char*>(data + sent), static_cast<int>(len - sent), 0);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

bool TcpClient::readAll(uint8_t* data, size_t len) {
    SOCKET s = static_cast<SOCKET>(socket_);
    size_t got = 0;
    while (got < len && running_.load()) {
        int n = ::recv(s, reinterpret_cast<char*>(data + got), static_cast<int>(len - got), 0);
        if (n > 0) {
            got += static_cast<size_t>(n);
        } else if (n == 0) {
            return false;
        } else {
            int err = WSAGetLastError();
            if (err == WSAETIMEDOUT) continue;
            return false;
        }
    }
    return got == len;
}

void TcpClient::writerLoop() {
    while (running_.load()) {
        QueuedFrame frame;
        {
            std::unique_lock<std::mutex> lock(queueMutex_);
            queueCv_.wait(lock, [this] { return !running_.load() || !frameQueue_.empty(); });
            if (!running_.load()) break;
            frame = std::move(frameQueue_.front());
            frameQueue_.pop_front();
        }

        uint64_t t0 = nowMonotonicUs();
        uint16_t flags = frame.isKeyframe ? protocol::Flags::KEYFRAME : protocol::Flags::NONE;
        if (!sendRawPacket(protocol::MessageType::VIDEO_FRAME, flags, frame.timestampUs,
                           frame.data.data(), static_cast<uint32_t>(frame.data.size()))) {
            connected_.store(false);
            if (onDisconnected_) onDisconnected_("Socket write failed");
            break;
        }
        uint64_t t1 = nowMonotonicUs();
        perf_.recordSendUs(t1 - t0);
        perf_.recordSentFrame(protocol::HEADER_SIZE + frame.data.size());
    }
}

void TcpClient::readerLoop() {
    uint8_t hdrBytes[protocol::HEADER_SIZE];
    protocol::PacketHeader hdr{};

    while (running_.load()) {
        if (!readAll(hdrBytes, protocol::HEADER_SIZE)) {
            if (running_.load()) {
                connected_.store(false);
                if (onDisconnected_) onDisconnected_("Connection closed by peer");
            }
            break;
        }
        if (!protocol::decodeHeader(hdrBytes, hdr)) {
            connected_.store(false);
            if (onDisconnected_) onDisconnected_("Corrupted packet header");
            break;
        }

        std::vector<uint8_t> payload(hdr.payloadLength);
        if (hdr.payloadLength > 0 && !readAll(payload.data(), hdr.payloadLength)) {
            if (running_.load()) {
                connected_.store(false);
                if (onDisconnected_) onDisconnected_("Incomplete payload read");
            }
            break;
        }

        auto msgType = static_cast<protocol::MessageType>(hdr.type);
        if (msgType == protocol::MessageType::HELLO) {
            protocol::HelloPayload hp;
            if (protocol::decodeHello(payload.data(), payload.size(), hp) && onHello_) {
                RemoteDeviceInfo info;
                info.deviceName = hp.deviceName;
                info.width = hp.screenWidth;
                info.height = hp.screenHeight;
                info.dpi = hp.densityDpi;
                info.capabilities = hp.capabilities;
                onHello_(info);
            }
        } else if (msgType == protocol::MessageType::PONG && payload.size() >= 16) {
            uint64_t echoUs = protocol::readU64BE(payload.data());
            uint64_t nowUs = nowMonotonicUs();
            if (nowUs >= echoUs) {
                perf_.recordRttUs(nowUs - echoUs);
            }
        } else if (msgType == protocol::MessageType::DISCONNECT) {
            connected_.store(false);
            if (onDisconnected_) onDisconnected_("Receiver disconnected");
            break;
        }
    }
}

} // namespace tabextend
