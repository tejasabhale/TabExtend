package com.tabextend.decoder;

import android.media.MediaCodecInfo;
import android.media.MediaCodecList;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Runtime H.264 decoder detection compatible with Android API 16 (4.1.2).
 */
public final class DecoderCapabilities {
    public static final String MIME_AVC = "video/avc";

    public static final class DecoderInfo {
        public final String name;
        public final boolean isHardware;

        public DecoderInfo(String name, boolean isHardware) {
            this.name = name;
            this.isHardware = isHardware;
        }
    }

    private DecoderCapabilities() {}

    @SuppressWarnings("deprecation")
    public static List<DecoderInfo> findAvcDecoders() {
        List<DecoderInfo> hwList = new ArrayList<DecoderInfo>();
        List<DecoderInfo> swList = new ArrayList<DecoderInfo>();

        int count = MediaCodecList.getCodecCount();
        for (int i = 0; i < count; i++) {
            MediaCodecInfo info = MediaCodecList.getCodecInfoAt(i);
            if (info.isEncoder()) continue;

            String[] types = info.getSupportedTypes();
            boolean supportsAvc = false;
            for (String t : types) {
                if (MIME_AVC.equalsIgnoreCase(t)) {
                    supportsAvc = true;
                    break;
                }
            }
            if (!supportsAvc) continue;

            String name = info.getName();
            boolean isHw = !isSoftwareCodecName(name);
            if (isHw) {
                hwList.add(new DecoderInfo(name, true));
            } else {
                swList.add(new DecoderInfo(name, false));
            }
        }

        List<DecoderInfo> ordered = new ArrayList<DecoderInfo>(hwList.size() + swList.size());
        ordered.addAll(hwList);
        ordered.addAll(swList);
        return ordered;
    }

    public static DecoderInfo selectBestAvcDecoder() {
        List<DecoderInfo> list = findAvcDecoders();
        return list.isEmpty() ? null : list.get(0);
    }

    private static boolean isSoftwareCodecName(String name) {
        if (name == null) return true;
        String lower = name.toLowerCase(Locale.US);
        return lower.startsWith("omx.google.")
                || lower.startsWith("c2.android.")
                || lower.contains(".sw.")
                || lower.contains("software")
                || lower.startsWith("omx.ffmpeg.");
    }
}
