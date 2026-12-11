#include "connection/AdbManager.h"
#include "diagnostics/Logger.h"

#include <windows.h>
#include <sstream>
#include <filesystem>

namespace tabextend {

bool AdbManager::locateAdb() {
    // 0. Check bundled adb.exe next to TabExtend.exe or under <exe_dir>\tools\adb.exe
    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
        std::filesystem::path exeDir = std::filesystem::path(exePath).parent_path();
        for (const auto& rel : {std::filesystem::path("adb.exe"), std::filesystem::path("tools") / "adb.exe"}) {
            std::filesystem::path bundled = exeDir / rel;
            if (std::filesystem::exists(bundled)) {
                adbPath_ = bundled.u8string();
                TE_LOG_INFO("ADB", "Found bundled adb.exe: " + adbPath_);
                return true;
            }
        }
    }

    // 1. Check PATH via SearchPathW
    wchar_t buf[MAX_PATH]{};
    if (SearchPathW(nullptr, L"adb.exe", nullptr, MAX_PATH, buf, nullptr) > 0) {
        int len = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
        std::string s(len - 1, '\0');
        WideCharToMultiByte(CP_UTF8, 0, buf, -1, &s[0], len, nullptr, nullptr);
        adbPath_ = s;
        TE_LOG_INFO("ADB", "Found adb.exe in PATH: " + adbPath_);
        return true;
    }

    // 2. Check %LOCALAPPDATA%\Android\Sdk\platform-tools\adb.exe
    wchar_t localApp[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, MAX_PATH) > 0) {
        std::filesystem::path candidate = std::filesystem::path(localApp) / "Android" / "Sdk" / "platform-tools" / "adb.exe";
        if (std::filesystem::exists(candidate)) {
            adbPath_ = candidate.u8string();
            TE_LOG_INFO("ADB", "Found adb.exe in Android SDK: " + adbPath_);
            return true;
        }
    }

    TE_LOG_WARN("ADB", "adb.exe not found in PATH or Android SDK.");
    adbPath_.clear();
    return false;
}

bool AdbManager::runAdb(const std::string& args, std::string& output, int& exitCode) const {
    if (adbPath_.empty()) return false;

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return false;
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    std::string cmd = "\"" + adbPath_ + "\" " + args;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, cmd.c_str(), -1, nullptr, 0);
    std::wstring wcmd(wlen, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, cmd.c_str(), -1, &wcmd[0], wlen);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;

    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, &wcmd[0], nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(writePipe);

    if (!ok) {
        CloseHandle(readPipe);
        return false;
    }

    output.clear();
    char buffer[2048];
    DWORD bytesRead = 0;
    while (ReadFile(readPipe, buffer, sizeof(buffer), &bytesRead, nullptr) && bytesRead > 0) {
        output.append(buffer, bytesRead);
    }
    CloseHandle(readPipe);

    WaitForSingleObject(pi.hProcess, 5000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    exitCode = static_cast<int>(code);

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return true;
}

std::vector<AdbDevice> AdbManager::listDevices() {
    std::vector<AdbDevice> devices;
    std::string out;
    int code = 0;
    if (!runAdb("devices -l", out, code) || code != 0) {
        return devices;
    }

    std::istringstream iss(out);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.find("List of devices") != std::string::npos) continue;
        std::istringstream ls(line);
        std::string serial, stateStr;
        if (!(ls >> serial >> stateStr)) continue;

        AdbDevice dev;
        dev.serial = serial;
        if (stateStr == "device") dev.state = AdbDeviceState::Ready;
        else if (stateStr == "unauthorized") dev.state = AdbDeviceState::Unauthorized;
        else if (stateStr == "offline") dev.state = AdbDeviceState::Offline;
        else dev.state = AdbDeviceState::Unknown;

        auto pos = line.find("model:");
        if (pos != std::string::npos) {
            auto end = line.find(' ', pos);
            dev.model = line.substr(pos + 6, end == std::string::npos ? std::string::npos : end - (pos + 6));
        }
        devices.push_back(dev);
    }
    return devices;
}

bool AdbManager::setupPortForward(const std::string& serial, uint16_t localPort, uint16_t remotePort) {
    std::ostringstream oss;
    if (!serial.empty()) oss << "-s " << serial << " ";
    oss << "forward tcp:" << localPort << " tcp:" << remotePort;

    std::string out;
    int code = 0;
    if (!runAdb(oss.str(), out, code) || code != 0) {
        TE_LOG_ERROR("ADB", "adb forward failed: " + out);
        return false;
    }
    return verifyPortForward(serial, localPort);
}

bool AdbManager::verifyPortForward(const std::string& serial, uint16_t localPort) {
    std::ostringstream oss;
    if (!serial.empty()) oss << "-s " << serial << " ";
    oss << "forward --list";

    std::string out;
    int code = 0;
    if (!runAdb(oss.str(), out, code) || code != 0) return false;

    std::string target = "tcp:" + std::to_string(localPort);
    return out.find(target) != std::string::npos;
}

void AdbManager::removePortForward(const std::string& serial, uint16_t localPort) {
    std::ostringstream oss;
    if (!serial.empty()) oss << "-s " << serial << " ";
    oss << "forward --remove tcp:" << localPort;

    std::string out;
    int code = 0;
    runAdb(oss.str(), out, code);
}

} // namespace tabextend
