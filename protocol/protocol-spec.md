# TabExtend Binary Streaming Protocol (v1)

## Transport
- Primary transport: TCP over ADB port forwarding (`adb forward tcp:27183 tcp:27183`).
- Secondary transport: Direct TCP over Wi-Fi LAN (`<tablet-ip>:27183`).
- Socket options: `TCP_NODELAY = 1` (disable Nagle's algorithm) on both endpoints.
- Byte order: **Big-Endian** (network byte order) for all multi-byte integers.

## Packet Framing
Every message starts with a fixed **24-byte header** followed by `payloadLength` bytes.
TCP is a byte stream; receivers must loop until all 24 header bytes and all `payloadLength` payload bytes are read.

| Offset | Size | Type | Field | Description |
|---|---|---|---|---|
| 0 | 2 | uint16 | `magic` | Must be `0x5445` (`"TE"`) |
| 2 | 1 | uint8 | `version` | Protocol version (`1`) |
| 3 | 1 | uint8 | `type` | Message type (`1..8`) |
| 4 | 2 | uint16 | `flags` | Message flags (e.g. `0x0001` = keyframe, `0x0002` = codec config) |
| 6 | 2 | uint16 | `reserved` | Reserved (`0`) |
| 8 | 4 | uint32 | `sequence` | Monotonic packet sequence number |
| 12 | 8 | uint64 | `timestampUs` | Sender monotonic timestamp in microseconds |
| 20 | 4 | uint32 | `payloadLength` | Payload size in bytes (max `8,388,608` bytes / 8 MiB) |

## Message Types

| ID | Name | Direction | Payload |
|---|---|---|---|
| 1 | `HELLO` | Either | `role(1B)`, `caps(4B)`, `width(2B)`, `height(2B)`, `dpi(2B)`, `maxFps(1B)`, `res(1B)`, `nameLen(2B)`, `name(UTF-8)` |
| 2 | `HELLO_ACK` | Either | `accepted(1B)`, `version(1B)`, `caps(4B)`, `prefW(2B)`, `prefH(2B)`, `prefFps(1B)`, `res(1B)` |
| 3 | `VIDEO_CONFIG` | Host -> Client | `width(2B)`, `height(2B)`, `fps(2B)`, `codec(1B)`, `profile(1B)`, `bitrate(4B)`, `rotation(2B)`, `csdLen(2B)`, `res(4B)`, `csd(Annex-B)` |
| 4 | `VIDEO_FRAME` | Host -> Client | Raw H.264 Annex-B access unit (`0x00000001` start codes) |
| 5 | `PING` | Either | `sendTimestampUs(8B)` |
| 6 | `PONG` | Either | `echoTimestampUs(8B)`, `recvTimestampUs(8B)` |
| 7 | `DISCONNECT` | Either | `reasonCode(4B)` |
| 8 | `ERROR` | Either | `errorCode(4B)`, `message(UTF-8)` |

## Latency & Queueing Rules
1. `VIDEO_FRAME` packets must never be buffered indefinitely. If the send queue or decode queue exceeds 2 frames, drop older non-keyframe/pending frames or request an IDR keyframe.
2. Clock offset between Windows and Android is measured via `PING`/`PONG` RTT (`rtt = now - echoTimestampUs`, `oneWayEst = rtt / 2`). Never subtract unsynchronized wall clocks directly.
