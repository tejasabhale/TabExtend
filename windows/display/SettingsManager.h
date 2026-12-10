#pragma once

#include <cstdint>
#include <string>

namespace tabextend {

enum class ConnectionMode {
    UsbAdb = 0,
    Wifi = 1
};

enum class QualityPreset {
    Low = 0,      // 640x360 @ 24 fps, 1.2 Mbps
    Balanced = 1, // 800x480 @ 30 fps, 2.5 Mbps
    High = 2,     // 1024x600 @ 30 fps, 4.0 Mbps
    Custom = 3
};

struct AppSettings {
    ConnectionMode connectionMode = ConnectionMode::UsbAdb;
    std::string wifiHostIp = "192.168.1.100";
    uint16_t port = 27183;
    QualityPreset preset = QualityPreset::Balanced;
    int width = 800;
    int height = 480;
    int fps = 30;
    uint32_t bitrateBps = 2500000;
    int rotation = 0;
    bool preferHardwareEncoder = true;
    bool extendedDisplayMode = false; // false = primary display test mode, true = virtual display
};

class SettingsManager {
public:
    static void applyPreset(AppSettings& s, QualityPreset preset);
    static AppSettings load(const std::string& iniPath);
    static void save(const std::string& iniPath, const AppSettings& s);
};

} // namespace tabextend
