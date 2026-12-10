#include "display/SettingsManager.h"

#include <windows.h>

namespace tabextend {

void SettingsManager::applyPreset(AppSettings& s, QualityPreset preset) {
    s.preset = preset;
    switch (preset) {
        case QualityPreset::Low:
            s.width = 640;
            s.height = 360;
            s.fps = 24;
            s.bitrateBps = 1200000;
            break;
        case QualityPreset::Balanced:
            s.width = 800;
            s.height = 480;
            s.fps = 30;
            s.bitrateBps = 2500000;
            break;
        case QualityPreset::High:
            s.width = 1024;
            s.height = 600;
            s.fps = 30;
            s.bitrateBps = 4000000;
            break;
        case QualityPreset::Custom:
            break;
    }
}

AppSettings SettingsManager::load(const std::string& iniPath) {
    AppSettings s;
    s.connectionMode = static_cast<ConnectionMode>(GetPrivateProfileIntA("Connection", "Mode", 0, iniPath.c_str()));
    char ipBuf[64]{};
    GetPrivateProfileStringA("Connection", "WifiIp", "192.168.1.100", ipBuf, sizeof(ipBuf), iniPath.c_str());
    s.wifiHostIp = ipBuf;
    s.port = static_cast<uint16_t>(GetPrivateProfileIntA("Connection", "Port", 27183, iniPath.c_str()));

    s.preset = static_cast<QualityPreset>(GetPrivateProfileIntA("Display", "Preset", 1, iniPath.c_str()));
    s.width = GetPrivateProfileIntA("Display", "Width", 800, iniPath.c_str());
    s.height = GetPrivateProfileIntA("Display", "Height", 480, iniPath.c_str());
    s.fps = GetPrivateProfileIntA("Display", "Fps", 30, iniPath.c_str());
    s.bitrateBps = static_cast<uint32_t>(GetPrivateProfileIntA("Display", "BitrateBps", 2500000, iniPath.c_str()));
    s.rotation = GetPrivateProfileIntA("Display", "Rotation", 0, iniPath.c_str());
    s.preferHardwareEncoder = GetPrivateProfileIntA("Performance", "PreferHwEncoder", 1, iniPath.c_str()) != 0;
    s.extendedDisplayMode = GetPrivateProfileIntA("Display", "ExtendedMode", 0, iniPath.c_str()) != 0;
    return s;
}

void SettingsManager::save(const std::string& iniPath, const AppSettings& s) {
    WritePrivateProfileStringA("Connection", "Mode", std::to_string(static_cast<int>(s.connectionMode)).c_str(), iniPath.c_str());
    WritePrivateProfileStringA("Connection", "WifiIp", s.wifiHostIp.c_str(), iniPath.c_str());
    WritePrivateProfileStringA("Connection", "Port", std::to_string(s.port).c_str(), iniPath.c_str());

    WritePrivateProfileStringA("Display", "Preset", std::to_string(static_cast<int>(s.preset)).c_str(), iniPath.c_str());
    WritePrivateProfileStringA("Display", "Width", std::to_string(s.width).c_str(), iniPath.c_str());
    WritePrivateProfileStringA("Display", "Height", std::to_string(s.height).c_str(), iniPath.c_str());
    WritePrivateProfileStringA("Display", "Fps", std::to_string(s.fps).c_str(), iniPath.c_str());
    WritePrivateProfileStringA("Display", "BitrateBps", std::to_string(s.bitrateBps).c_str(), iniPath.c_str());
    WritePrivateProfileStringA("Display", "Rotation", std::to_string(s.rotation).c_str(), iniPath.c_str());
    WritePrivateProfileStringA("Performance", "PreferHwEncoder", s.preferHardwareEncoder ? "1" : "0", iniPath.c_str());
    WritePrivateProfileStringA("Display", "ExtendedMode", s.extendedDisplayMode ? "1" : "0", iniPath.c_str());
}

} // namespace tabextend
