#pragma once

#include <string>

namespace tabextend {

struct VirtualDisplayStatus {
    bool driverInstalled = false;
    bool monitorActive = false;
    std::wstring adapterDeviceName;
};

class VirtualDisplayManager {
public:
    VirtualDisplayStatus queryStatus() const;
    bool openWindowsDisplaySettings() const;

    // Sends arrival/removal control signal via named event or device interface
    // when the TabExtend IddCx driver is installed.
    bool requestVirtualMonitorArrival(int width, int height, int refreshHz) const;
    bool requestVirtualMonitorRemoval() const;
};

} // namespace tabextend
