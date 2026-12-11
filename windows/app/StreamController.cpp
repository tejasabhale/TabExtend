#include "app/StreamController.h"
#include "diagnostics/Logger.h"

#include <chrono>

namespace tabextend {

StreamController::StreamController() {
    adb_.locateAdb();
    tcp_.setHelloCallback([this](const RemoteDeviceInfo& info) {
        std::lock_guard<std::mutex> lock(statusMutex_);
        remoteDeviceName_ = info.deviceName + " (" + std::to_string(info.width) + "x" + std::to_string(info.height) + ")";
    });
    tcp_.setDisconnectedCallback([this](const std::string& reason) {
        std::lock_guard<std::mutex> lock(statusMutex_);
        streamStateText_ = "Disconnected: " + reason;
        perf_.incrementReconnect();
    });
}

StreamController::~StreamController() {
    stopStreaming();
}

void StreamController::loadSettings(const std::string& iniPath) {
    settings_ = SettingsManager::load(iniPath);
}

void StreamController::saveSettings(const std::string& iniPath) {
    SettingsManager::save(iniPath, settings_);
}

uint64_t StreamController::nowUs() const {
    auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}

bool StreamController::startStreaming() {
    if (running_.load()) return true;

    std::string targetHost = settings_.wifiHostIp;
    if (settings_.connectionMode == ConnectionMode::UsbAdb) {
        if (!adb_.isAdbAvailable() && !adb_.locateAdb()) {
            std::lock_guard<std::mutex> lock(statusMutex_);
            streamStateText_ = "ADB not found";
            return false;
        }
        auto devs = adb_.listDevices();
        const AdbDevice* ready = nullptr;
        for (const auto& d : devs) {
            if (d.state == AdbDeviceState::Ready) {
                ready = &d;
                break;
            }
        }
        if (!ready) {
            std::lock_guard<std::mutex> lock(statusMutex_);
            streamStateText_ = devs.empty() ? "No USB device detected" : "Device unauthorized/offline";
            return false;
        }
        activeSerial_ = ready->serial;
        if (!adb_.setupPortForward(activeSerial_, settings_.port, settings_.port)) {
            std::lock_guard<std::mutex> lock(statusMutex_);
            streamStateText_ = "ADB port forward failed";
            return false;
        }
        targetHost = "127.0.0.1";
    }

    if (!tcp_.connectToHost(targetHost, settings_.port)) {
        std::lock_guard<std::mutex> lock(statusMutex_);
        streamStateText_ = "TCP connect failed (" + targetHost + ")";
        return false;
    }

    // Select display output (virtual monitor if ExtendedDisplayMode, else primary)
    auto outputs = DxgiCapturer::enumerateOutputs();
    UINT adapterIdx = 0, outputIdx = 0;
    bool found = false;
    if (settings_.extendedDisplayMode) {
        for (const auto& o : outputs) {
            if (o.isVirtualTabExtend) {
                adapterIdx = o.adapterIndex;
                outputIdx = o.outputIndex;
                found = true;
                break;
            }
        }
        if (!found) {
            tcp_.disconnect();
            std::lock_guard<std::mutex> lock(statusMutex_);
            streamStateText_ = "Virtual display not active. Create virtual display or use Test Mode.";
            return false;
        }
    } else {
        for (const auto& o : outputs) {
            if (o.isPrimary) {
                adapterIdx = o.adapterIndex;
                outputIdx = o.outputIndex;
                found = true;
                break;
            }
        }
    }

    if (!capturer_.initialize(adapterIdx, outputIdx, settings_.width, settings_.height)) {
        tcp_.disconnect();
        std::lock_guard<std::mutex> lock(statusMutex_);
        streamStateText_ = "DXGI capture init failed";
        return false;
    }

    if (!encoder_.initialize(settings_.width, settings_.height, settings_.fps,
                             settings_.bitrateBps, settings_.preferHardwareEncoder)) {
        capturer_.shutdown();
        tcp_.disconnect();
        std::lock_guard<std::mutex> lock(statusMutex_);
        streamStateText_ = "Media Foundation H.264 encoder init failed";
        return false;
    }

    protocol::VideoConfigPayload vcfg;
    vcfg.width = static_cast<uint16_t>(settings_.width);
    vcfg.height = static_cast<uint16_t>(settings_.height);
    vcfg.fps = static_cast<uint16_t>(settings_.fps);
    vcfg.codec = protocol::Codec::H264_ANNEX_B;
    vcfg.profile = 66;
    vcfg.bitrateBps = settings_.bitrateBps;
    vcfg.rotation = static_cast<uint16_t>(settings_.rotation);
    vcfg.csd = encoder_.getCodecConfigData();
    tcp_.sendVideoConfig(vcfg);
    encoder_.requestKeyframe();

    {
        std::lock_guard<std::mutex> lock(statusMutex_);
        streamStateText_ = settings_.extendedDisplayMode ? "Streaming (Extended Display)" : "Streaming (Primary Test Mode)";
    }

    running_.store(true);
    streamThread_ = std::thread(&StreamController::streamLoop, this);
    return true;
}

void StreamController::stopStreaming() {
    running_.store(false);
    if (streamThread_.joinable()) {
        streamThread_.join();
    }
    encoder_.shutdown();
    capturer_.shutdown();
    tcp_.disconnect();
    if (!activeSerial_.empty()) {
        adb_.removePortForward(activeSerial_, settings_.port);
        activeSerial_.clear();
    }
    std::lock_guard<std::mutex> lock(statusMutex_);
    streamStateText_ = "Idle";
}

void StreamController::streamLoop() {
    std::vector<uint8_t> nv12;
    std::vector<uint8_t> annexB;
    const auto frameInterval = std::chrono::microseconds(1000000 / (settings_.fps > 0 ? settings_.fps : 30));
    auto lastPing = std::chrono::steady_clock::now();

    while (running_.load()) {
        auto frameStart = std::chrono::steady_clock::now();
        if (!tcp_.isConnected()) {
            break;
        }

        if (frameStart - lastPing >= std::chrono::seconds(2)) {
            tcp_.sendPing();
            lastPing = frameStart;
        }

        uint64_t tCap0 = nowUs();
        bool timedOut = false;
        if (!capturer_.captureFrameNV12(nv12, 16, timedOut)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        uint64_t tCap1 = nowUs();
        perf_.recordCaptureUs(tCap1 - tCap0);

        if (!nv12.empty()) {
            uint64_t tEnc0 = nowUs();
            bool isKey = false;
            if (encoder_.encodeFrameNV12(nv12.data(), nv12.size(), tEnc0, annexB, isKey)) {
                uint64_t tEnc1 = nowUs();
                perf_.recordEncodeUs(tEnc1 - tEnc0);
                tcp_.enqueueVideoFrame(std::move(annexB), tEnc0, isKey);
            }
        }

        auto elapsed = std::chrono::steady_clock::now() - frameStart;
        if (elapsed < frameInterval) {
            std::this_thread::sleep_for(frameInterval - elapsed);
        }
    }
    running_.store(false);
}

bool StreamController::createVirtualDisplay() {
    return vdd_.requestVirtualMonitorArrival(settings_.width, settings_.height, 60);
}

bool StreamController::removeVirtualDisplay() {
    return vdd_.requestVirtualMonitorRemoval();
}

void StreamController::openDisplaySettings() {
    vdd_.openWindowsDisplaySettings();
}

ControllerStatus StreamController::getStatus() {
    ControllerStatus st;
    st.adbAvailable = adb_.isAdbAvailable();
    st.streaming = running_.load();
    st.perf = perf_.snapshot();

    auto vddSt = vdd_.queryStatus();
    st.virtualDriverInstalled = vddSt.driverInstalled;
    st.virtualMonitorActive = vddSt.monitorActive;

    std::wstring wEnc = encoder_.activeEncoderName();
    if (!wEnc.empty()) {
        int len = WideCharToMultiByte(CP_UTF8, 0, wEnc.c_str(), -1, nullptr, 0, nullptr, nullptr);
        st.encoderName.resize(len > 0 ? len - 1 : 0);
        if (len > 0) WideCharToMultiByte(CP_UTF8, 0, wEnc.c_str(), -1, &st.encoderName[0], len, nullptr, nullptr);
        st.encoderHardware = encoder_.isHardware();
    }

    if (st.adbAvailable) {
        auto devs = adb_.listDevices();
        for (const auto& d : devs) {
            if (d.state == AdbDeviceState::Ready) {
                st.usbDeviceReady = true;
                st.usbDeviceLabel = d.model.empty() ? d.serial : (d.model + " [" + d.serial + "]");
                break;
            } else if (d.state == AdbDeviceState::Unauthorized) {
                st.usbDeviceLabel = "Unauthorized (" + d.serial + ")";
            }
        }
    }

    std::lock_guard<std::mutex> lock(statusMutex_);
    st.streamStateText = streamStateText_;
    if (!remoteDeviceName_.empty() && remoteDeviceName_ != "None") {
        st.usbDeviceLabel = remoteDeviceName_;
    }
    return st;
}

} // namespace tabextend
