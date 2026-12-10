package com.tabextend.transport;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * Binary streaming protocol definitions synchronized with protocol/message-format.h.
 */
public final class Protocol {
    public static final int MAGIC = 0x5445; // "TE"
    public static final byte VERSION = 1;
    public static final int DEFAULT_PORT = 27183;
    public static final int HEADER_SIZE = 24;
    public static final int MAX_PAYLOAD_SIZE = 8 * 1024 * 1024; // 8 MiB

    public static final byte MSG_HELLO        = 1;
    public static final byte MSG_HELLO_ACK    = 2;
    public static final byte MSG_VIDEO_CONFIG = 3;
    public static final byte MSG_VIDEO_FRAME  = 4;
    public static final byte MSG_PING         = 5;
    public static final byte MSG_PONG         = 6;
    public static final byte MSG_DISCONNECT   = 7;
    public static final byte MSG_ERROR        = 8;

    public static final int FLAG_NONE         = 0x0000;
    public static final int FLAG_KEYFRAME     = 0x0001;
    public static final int FLAG_CODEC_CONFIG = 0x0002;

    public static final int CAP_H264_HW_DECODE = 0x00000001;
    public static final int CAP_H264_SW_DECODE = 0x00000002;
    public static final int CAP_LOW_LATENCY    = 0x00000004;

    public static final byte ROLE_WINDOWS_HOST     = 1;
    public static final byte ROLE_ANDROID_RECEIVER = 2;

    public static final byte CODEC_H264_ANNEX_B = 1;

    private Protocol() {}

    public static final class Header {
        public int magic;
        public byte version;
        public byte type;
        public int flags;
        public int reserved;
        public long sequence;
        public long timestampUs;
        public int payloadLength;
    }

    public static final class VideoConfig {
        public int width;
        public int height;
        public int fps;
        public byte codec;
        public byte profile;
        public long bitrateBps;
        public int rotation;
        public byte[] csd;
    }

    public static void encodeHeader(byte type, int flags, long sequence, long timestampUs, int payloadLength, byte[] out) {
        ByteBuffer bb = ByteBuffer.wrap(out, 0, HEADER_SIZE).order(ByteOrder.BIG_ENDIAN);
        bb.putShort((short) MAGIC);
        bb.put(VERSION);
        bb.put(type);
        bb.putShort((short) flags);
        bb.putShort((short) 0);
        bb.putInt((int) (sequence & 0xFFFFFFFFL));
        bb.putLong(timestampUs);
        bb.putInt(payloadLength);
    }

    public static boolean decodeHeader(byte[] in, Header out) {
        if (in == null || in.length < HEADER_SIZE) return false;
        ByteBuffer bb = ByteBuffer.wrap(in, 0, HEADER_SIZE).order(ByteOrder.BIG_ENDIAN);
        out.magic = bb.getShort() & 0xFFFF;
        if (out.magic != MAGIC) return false;
        out.version = bb.get();
        if (out.version != VERSION) return false;
        out.type = bb.get();
        out.flags = bb.getShort() & 0xFFFF;
        out.reserved = bb.getShort() & 0xFFFF;
        out.sequence = bb.getInt() & 0xFFFFFFFFL;
        out.timestampUs = bb.getLong();
        out.payloadLength = bb.getInt();
        return out.payloadLength >= 0 && out.payloadLength <= MAX_PAYLOAD_SIZE;
    }

    public static byte[] encodeHello(int caps, int width, int height, int dpi, int maxFps, String deviceName) {
        byte[] nameBytes;
        try {
            nameBytes = deviceName != null ? deviceName.getBytes("UTF-8") : new byte[0];
        } catch (Exception e) {
            nameBytes = new byte[0];
        }
        int nameLen = Math.min(nameBytes.length, 256);
        ByteBuffer bb = ByteBuffer.allocate(15 + nameLen).order(ByteOrder.BIG_ENDIAN);
        bb.put(ROLE_ANDROID_RECEIVER);
        bb.putInt(caps);
        bb.putShort((short) width);
        bb.putShort((short) height);
        bb.putShort((short) dpi);
        bb.put((byte) (maxFps & 0xFF));
        bb.put((byte) 0);
        bb.putShort((short) nameLen);
        if (nameLen > 0) {
            bb.put(nameBytes, 0, nameLen);
        }
        return bb.array();
    }

    public static VideoConfig decodeVideoConfig(byte[] data) {
        if (data == null || data.length < 20) return null;
        ByteBuffer bb = ByteBuffer.wrap(data).order(ByteOrder.BIG_ENDIAN);
        VideoConfig cfg = new VideoConfig();
        cfg.width = bb.getShort() & 0xFFFF;
        cfg.height = bb.getShort() & 0xFFFF;
        cfg.fps = bb.getShort() & 0xFFFF;
        cfg.codec = bb.get();
        cfg.profile = bb.get();
        cfg.bitrateBps = bb.getInt() & 0xFFFFFFFFL;
        cfg.rotation = bb.getShort() & 0xFFFF;
        int csdLen = bb.getShort() & 0xFFFF;
        bb.getInt(); // reserved
        if (csdLen > 0 && data.length >= 20 + csdLen) {
            cfg.csd = new byte[csdLen];
            bb.get(cfg.csd, 0, csdLen);
        }
        return cfg;
    }
}
