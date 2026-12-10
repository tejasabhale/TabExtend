#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace tabextend {

enum class AdbDeviceState {
    Ready,
    Unauthorized,
    Offline,
    Unknown
};

struct AdbDevice {
    std::string serial;
    AdbDeviceState state = AdbDeviceState::Unknown;
    std::string model;
};

class AdbManager {
public:
    AdbManager() = default;

    bool locateAdb();
    bool isAdbAvailable() const { return !adbPath_.empty(); }
    std::string adbPath() const { return adbPath_; }

    std::vector<AdbDevice> listDevices();
    bool setupPortForward(const std::string& serial, uint16_t localPort, uint16_t remotePort);
    bool verifyPortForward(const std::string& serial, uint16_t localPort);
    void removePortForward(const std::string& serial, uint16_t localPort);

private:
    bool runAdb(const std::string& args, std::string& output, int& exitCode) const;
    std::string adbPath_;
};

} // namespace tabextend
