#pragma once

#include "connection/AdbManager.h"
#include "transport/TcpClient.h"
#include "capture/DxgiCapturer.h"
#include "encoder/MfH264Encoder.h"
#include "display/SettingsManager.h"
#include "display/VirtualDisplayManager.h"
#include "diagnostics/PerfMonitor.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace tabextend {

struct ControllerStatus {
    bool adbAvailable = false;
    bool usbDeviceReady = false;
    bool streaming = false;
    std::string usbDeviceLabel = "None";
    std::string streamStateText = "Idle";
    std::string encoderName = "Not initialized";
    bool encoderHardware = false;
    bool virtualDriverInstalled = false;
    bool virtualMonitorActive = false;
    PerfSnapshot perf;
};

class StreamController {
public:
    StreamController();
    ~StreamController();

    void loadSettings(const std::string& iniPath);
    void saveSettings(const std::string& iniPath);

    AppSettings& settings() { return settings_; }
    const AppSettings& settings() const { return settings_; }

    bool startStreaming();
    void stopStreaming();

    bool createVirtualDisplay();
    bool removeVirtualDisplay();
    void openDisplaySettings();

    ControllerStatus getStatus();

private:
    void streamLoop();
    uint64_t nowUs() const;

    AppSettings settings_;
    AdbManager adb_;
    PerfMonitor perf_;
    TcpClient tcp_{perf_};
    DxgiCapturer capturer_;
    MfH264Encoder encoder_;
    VirtualDisplayManager vdd_;

    std::atomic<bool> running_{false};
    std::thread streamThread_;
    std::mutex statusMutex_;
    std::string streamStateText_ = "Idle";
    std::string activeSerial_;
    std::string remoteDeviceName_ = "None";
};

} // namespace tabextend
