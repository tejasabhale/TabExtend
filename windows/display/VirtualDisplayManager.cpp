#include "display/VirtualDisplayManager.h"
#include "capture/DxgiCapturer.h"
#include "diagnostics/Logger.h"

#include <windows.h>
#include <shellapi.h>

namespace tabextend {

namespace {
constexpr const wchar_t* kControlPipeName = L"\\\\.\\pipe\\TabExtendIddControl";
}

VirtualDisplayStatus VirtualDisplayManager::queryStatus() const {
    VirtualDisplayStatus st;
    auto outputs = DxgiCapturer::enumerateOutputs();
    for (const auto& o : outputs) {
        if (o.isVirtualTabExtend) {
            st.driverInstalled = true;
            st.monitorActive = true;
            st.adapterDeviceName = o.deviceName;
            return st;
        }
    }

    // Also check if display adapter exists even if monitor is detached
    DISPLAY_DEVICEW dd{};
    dd.cb = sizeof(dd);
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); ++i) {
        if (std::wstring(dd.DeviceString).find(L"TabExtend") != std::wstring::npos) {
            st.driverInstalled = true;
            st.adapterDeviceName = dd.DeviceName;
            break;
        }
    }
    return st;
}

bool VirtualDisplayManager::openWindowsDisplaySettings() const {
    HINSTANCE res = ShellExecuteW(nullptr, L"open", L"ms-settings:display", nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(res) > 32;
}

bool VirtualDisplayManager::requestVirtualMonitorArrival(int width, int height, int refreshHz) const {
    HANDLE pipe = CreateFileW(kControlPipeName, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        TE_LOG_WARN("VDD", "TabExtend IddCx driver control pipe not available (driver not installed/running).");
        return false;
    }
    struct Cmd {
        uint32_t op; // 1 = arrive, 2 = depart
        int32_t width;
        int32_t height;
        int32_t refreshHz;
    } cmd{1, width, height, refreshHz};
    DWORD written = 0;
    BOOL ok = WriteFile(pipe, &cmd, sizeof(cmd), &written, nullptr);
    CloseHandle(pipe);
    return ok && written == sizeof(cmd);
}

bool VirtualDisplayManager::requestVirtualMonitorRemoval() const {
    HANDLE pipe = CreateFileW(kControlPipeName, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        return false;
    }
    struct Cmd {
        uint32_t op;
        int32_t width;
        int32_t height;
        int32_t refreshHz;
    } cmd{2, 0, 0, 0};
    DWORD written = 0;
    BOOL ok = WriteFile(pipe, &cmd, sizeof(cmd), &written, nullptr);
    CloseHandle(pipe);
    return ok && written == sizeof(cmd);
}

} // namespace tabextend
