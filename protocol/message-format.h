#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace tabextend {
namespace protocol {

constexpr uint16_t PROTOCOL_MAGIC = 0x5445; // "TE"
constexpr uint8_t  PROTOCOL_VERSION = 1;
constexpr uint16_t DEFAULT_PORT = 27183;
constexpr size_t   HEADER_SIZE = 24;
constexpr uint32_t MAX_PAYLOAD_SIZE = 8u * 1024u * 1024u; // 8 MiB

enum class MessageType : uint8_t {
    HELLO        = 1,
    HELLO_ACK    = 2,
    VIDEO_CONFIG = 3,
    VIDEO_FRAME  = 4,
    PING         = 5,
    PONG         = 6,
    DISCONNECT   = 7,
    ERROR_MSG    = 8
};

namespace Flags {
    constexpr uint16_t NONE         = 0x0000;
    constexpr uint16_t KEYFRAME     = 0x0001;
    constexpr uint16_t CODEC_CONFIG = 0x0002;
}

namespace Capabilities {
    constexpr uint32_t H264_HW_DECODE = 0x00000001u;
    constexpr uint32_t H264_SW_DECODE = 0x00000002u;
    constexpr uint32_t LOW_LATENCY    = 0x00000004u;
}

namespace Role {
    constexpr uint8_t WINDOWS_HOST     = 1;
    constexpr uint8_t ANDROID_RECEIVER = 2;
}

namespace Codec {
    constexpr uint8_t H264_ANNEX_B = 1;
}

struct PacketHeader {
    uint16_t magic = PROTOCOL_MAGIC;
    uint8_t  version = PROTOCOL_VERSION;
    uint8_t  type = 0;
    uint16_t flags = 0;
    uint16_t reserved = 0;
    uint32_t sequence = 0;
    uint64_t timestampUs = 0;
    uint32_t payloadLength = 0;
};

struct HelloPayload {
    uint8_t  role = Role::WINDOWS_HOST;
    uint32_t capabilities = 0;
    uint16_t screenWidth = 0;
    uint16_t screenHeight = 0;
    uint16_t densityDpi = 0;
    uint8_t  maxFps = 30;
    uint8_t  reserved = 0;
    std::string deviceName;
};

struct HelloAckPayload {
    uint8_t  accepted = 1;
    uint8_t  negotiatedVersion = PROTOCOL_VERSION;
    uint32_t serverCaps = 0;
    uint16_t preferredWidth = 800;
    uint16_t preferredHeight = 480;
    uint8_t  preferredFps = 30;
    uint8_t  reserved = 0;
};

struct VideoConfigPayload {
    uint16_t width = 800;
    uint16_t height = 480;
    uint16_t fps = 30;
    uint8_t  codec = Codec::H264_ANNEX_B;
    uint8_t  profile = 66; // Baseline
    uint32_t bitrateBps = 2500000;
    uint16_t rotation = 0;
    uint32_t reserved = 0;
    std::vector<uint8_t> csd; // Optional SPS/PPS Annex-B
};

inline void writeU16BE(uint8_t* dst, uint16_t v) {
    dst[0] = static_cast<uint8_t>((v >> 8) & 0xFF);
    dst[1] = static_cast<uint8_t>(v & 0xFF);
}

inline void writeU32BE(uint8_t* dst, uint32_t v) {
    dst[0] = static_cast<uint8_t>((v >> 24) & 0xFF);
    dst[1] = static_cast<uint8_t>((v >> 16) & 0xFF);
    dst[2] = static_cast<uint8_t>((v >> 8) & 0xFF);
    dst[3] = static_cast<uint8_t>(v & 0xFF);
}

inline void writeU64BE(uint8_t* dst, uint64_t v) {
    dst[0] = static_cast<uint8_t>((v >> 56) & 0xFF);
    dst[1] = static_cast<uint8_t>((v >> 48) & 0xFF);
    dst[2] = static_cast<uint8_t>((v >> 40) & 0xFF);
    dst[3] = static_cast<uint8_t>((v >> 32) & 0xFF);
    dst[4] = static_cast<uint8_t>((v >> 24) & 0xFF);
    dst[5] = static_cast<uint8_t>((v >> 16) & 0xFF);
    dst[6] = static_cast<uint8_t>((v >> 8) & 0xFF);
    dst[7] = static_cast<uint8_t>(v & 0xFF);
}

inline uint16_t readU16BE(const uint8_t* src) {
    return (static_cast<uint16_t>(src[0]) << 8) | static_cast<uint16_t>(src[1]);
}

inline uint32_t readU32BE(const uint8_t* src) {
    return (static_cast<uint32_t>(src[0]) << 24) |
           (static_cast<uint32_t>(src[1]) << 16) |
           (static_cast<uint32_t>(src[2]) << 8)  |
            static_cast<uint32_t>(src[3]);
}

inline uint64_t readU64BE(const uint8_t* src) {
    return (static_cast<uint64_t>(src[0]) << 56) |
           (static_cast<uint64_t>(src[1]) << 48) |
           (static_cast<uint64_t>(src[2]) << 40) |
           (static_cast<uint64_t>(src[3]) << 32) |
           (static_cast<uint64_t>(src[4]) << 24) |
           (static_cast<uint64_t>(src[5]) << 16) |
           (static_cast<uint64_t>(src[6]) << 8)  |
            static_cast<uint64_t>(src[7]);
}

inline void encodeHeader(const PacketHeader& hdr, uint8_t out[HEADER_SIZE]) {
    writeU16BE(out + 0, hdr.magic);
    out[2] = hdr.version;
    out[3] = hdr.type;
    writeU16BE(out + 4, hdr.flags);
    writeU16BE(out + 6, hdr.reserved);
    writeU32BE(out + 8, hdr.sequence);
    writeU64BE(out + 12, hdr.timestampUs);
    writeU32BE(out + 20, hdr.payloadLength);
}

inline bool decodeHeader(const uint8_t in[HEADER_SIZE], PacketHeader& hdr) {
    hdr.magic = readU16BE(in + 0);
    if (hdr.magic != PROTOCOL_MAGIC) return false;
    hdr.version = in[2];
    if (hdr.version != PROTOCOL_VERSION) return false;
    hdr.type = in[3];
    hdr.flags = readU16BE(in + 4);
    hdr.reserved = readU16BE(in + 6);
    hdr.sequence = readU32BE(in + 8);
    hdr.timestampUs = readU64BE(in + 12);
    hdr.payloadLength = readU32BE(in + 20);
    if (hdr.payloadLength > MAX_PAYLOAD_SIZE) return false;
    return true;
}

inline std::vector<uint8_t> encodeHello(const HelloPayload& p) {
    uint16_t nameLen = static_cast<uint16_t>(p.deviceName.size() > 256 ? 256 : p.deviceName.size());
    std::vector<uint8_t> buf(15 + nameLen);
    buf[0] = p.role;
    writeU32BE(&buf[1], p.capabilities);
    writeU16BE(&buf[5], p.screenWidth);
    writeU16BE(&buf[7], p.screenHeight);
    writeU16BE(&buf[9], p.densityDpi);
    buf[11] = p.maxFps;
    buf[12] = p.reserved;
    writeU16BE(&buf[13], nameLen);
    if (nameLen > 0) {
        std::memcpy(&buf[15], p.deviceName.data(), nameLen);
    }
    return buf;
}

inline bool decodeHello(const uint8_t* data, size_t len, HelloPayload& p) {
    if (len < 15) return false;
    p.role = data[0];
    p.capabilities = readU32BE(data + 1);
    p.screenWidth = readU16BE(data + 5);
    p.screenHeight = readU16BE(data + 7);
    p.densityDpi = readU16BE(data + 9);
    p.maxFps = data[11];
    p.reserved = data[12];
    uint16_t nameLen = readU16BE(data + 13);
    if (len < static_cast<size_t>(15) + nameLen) return false;
    p.deviceName.assign(reinterpret_cast<const char*>(data + 15), nameLen);
    return true;
}

inline std::vector<uint8_t> encodeVideoConfig(const VideoConfigPayload& cfg) {
    uint16_t csdLen = static_cast<uint16_t>(cfg.csd.size() > 65535 ? 65535 : cfg.csd.size());
    std::vector<uint8_t> buf(20 + csdLen);
    writeU16BE(&buf[0], cfg.width);
    writeU16BE(&buf[2], cfg.height);
    writeU16BE(&buf[4], cfg.fps);
    buf[6] = cfg.codec;
    buf[7] = cfg.profile;
    writeU32BE(&buf[8], cfg.bitrateBps);
    writeU16BE(&buf[12], cfg.rotation);
    writeU16BE(&buf[14], csdLen);
    writeU32BE(&buf[16], cfg.reserved);
    if (csdLen > 0) {
        std::memcpy(&buf[20], cfg.csd.data(), csdLen);
    }
    return buf;
}

} // namespace protocol
} // namespace tabextend
