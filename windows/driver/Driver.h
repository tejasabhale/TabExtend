#pragma once

#include <windows.h>
#include <bugcodes.h>
#include <wudfwdm.h>
#include <wdf.h>
#include <iddcx.h>
#include <dxgi1_5.h>
#include <d3d11_2.h>
#include <wrl.h>
#include <atomic>
#include <thread>

namespace tabextend::driver {

struct MonitorMode {
    DWORD width;
    DWORD height;
    DWORD refreshRate;
};

class VirtualMonitorContext {
public:
    explicit VirtualMonitorContext(IDDCX_MONITOR monitor);
    ~VirtualMonitorContext();

    void assignSwapChain(IDDCX_SWAPCHAIN swapChain, LUID renderAdapter, HANDLE newFrameEvent);
    void unassignSwapChain();

private:
    void swapChainLoop();

    IDDCX_MONITOR monitor_ = nullptr;
    IDDCX_SWAPCHAIN swapChain_ = nullptr;
    HANDLE newFrameEvent_ = nullptr;
    HANDLE terminateEvent_ = nullptr;
    std::thread worker_;
    std::atomic<bool> running_{false};
    Microsoft::WRL::ComPtr<ID3D11Device> d3dDevice_;
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice_;
};

class AdapterContext {
public:
    explicit AdapterContext(WDFDEVICE device);
    ~AdapterContext();

    void initAdapter();
    void finishInit(IDDCX_ADAPTER adapter);
    NTSTATUS createAndArriveMonitor(DWORD width, DWORD height, DWORD refreshHz);
    NTSTATUS departMonitor();

private:
    void controlPipeLoop();

    WDFDEVICE wdfDevice_ = nullptr;
    IDDCX_ADAPTER adapter_ = nullptr;
    IDDCX_MONITOR monitor_ = nullptr;
    VirtualMonitorContext* monitorCtx_ = nullptr;
    std::thread pipeThread_;
    std::atomic<bool> pipeRunning_{false};
};

} // namespace tabextend::driver
