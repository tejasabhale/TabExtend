#include "Driver.h"
#include <mutex>
#include <unordered_map>

using namespace tabextend::driver;

namespace {

constexpr MonitorMode kSupportedModes[] = {
    { 640,  360,  60 },
    { 800,  480,  60 },
    { 1024, 600,  60 },
    { 1280, 720,  60 },
    { 1280, 800,  60 },
    { 1920, 1080, 60 }
};

// Minimal valid 128-byte EDID for TabExtend Virtual Display
constexpr BYTE kDefaultEdid[128] = {
    0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
    0x52, 0x62, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x01, 0x20, 0x01, 0x04, 0xA5, 0x16, 0x0E, 0x78,
    0x02, 0xEE, 0x95, 0xA3, 0x54, 0x4C, 0x99, 0x26,
    0x0F, 0x50, 0x54, 0x00, 0x00, 0x00, 0x01, 0x01,
    0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
    0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x66, 0x21,
    0x50, 0xB0, 0x51, 0x00, 0x1B, 0x30, 0x40, 0x70,
    0x36, 0x00, 0xDA, 0x8C, 0x00, 0x00, 0x00, 0x1E,
    0x00, 0x00, 0x00, 0xFD, 0x00, 0x18, 0x4B, 0x1E,
    0x51, 0x11, 0x00, 0x0A, 0x20, 0x20, 0x20, 0x20,
    0x20, 0x20, 0x00, 0x00, 0x00, 0xFC, 0x00, 0x54,
    0x61, 0x62, 0x45, 0x78, 0x74, 0x65, 0x6E, 0x64,
    0x0A, 0x20, 0x20, 0x20, 0x00, 0x00, 0x00, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8F
};

std::mutex g_adapterMapMutex;
std::unordered_map<IDDCX_ADAPTER, AdapterContext*> g_adapterMap;

void fillDisplayInfoMode(DISPLAYCONFIG_VIDEO_SIGNAL_INFO& mode, DWORD w, DWORD h, DWORD hz) {
    mode.pixelRate = static_cast<UINT64>(w) * h * hz;
    mode.hSyncFreq.Numerator = hz * h;
    mode.hSyncFreq.Denominator = 1;
    mode.vSyncFreq.Numerator = hz;
    mode.vSyncFreq.Denominator = 1;
    mode.activeSize.cx = w;
    mode.activeSize.cy = h;
    mode.totalSize.cx = w;
    mode.totalSize.cy = h;
    mode.videoStandard = 255; // D3DKMDT_VSS_OTHER
    mode.scanLineOrdering = DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE;
}

} // namespace

struct WdfAdapterWrapper { AdapterContext* ctx; };
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(WdfAdapterWrapper, GetAdapterWrapper)

struct WdfMonitorWrapper { VirtualMonitorContext* ctx; };
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(WdfMonitorWrapper, GetMonitorWrapper)

// --- IddCx Callbacks (IddCx 1.4 baseline, compatible with Windows 10 19045) ---

EVT_WDF_DRIVER_DEVICE_ADD TabExtendDeviceAdd;
EVT_WDF_DEVICE_D0_ENTRY TabExtendDeviceD0Entry;
EVT_WDF_OBJECT_CONTEXT_CLEANUP TabExtendDeviceCleanup;
EVT_IDD_CX_ADAPTER_INIT_FINISHED TabExtendAdapterInitFinished;
EVT_IDD_CX_ADAPTER_COMMIT_MODES TabExtendAdapterCommitModes;
EVT_IDD_CX_PARSE_MONITOR_DESCRIPTION TabExtendParseMonitorDescription;
EVT_IDD_CX_MONITOR_GET_DEFAULT_DESCRIPTION_MODES TabExtendMonitorGetDefaultModes;
EVT_IDD_CX_MONITOR_QUERY_TARGET_MODES TabExtendMonitorQueryTargetModes;
EVT_IDD_CX_MONITOR_ASSIGN_SWAPCHAIN TabExtendMonitorAssignSwapChain;
EVT_IDD_CX_MONITOR_UNASSIGN_SWAPCHAIN TabExtendMonitorUnassignSwapChain;

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driverObject, PUNICODE_STRING registryPath) {
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, TabExtendDeviceAdd);
    return WdfDriverCreate(driverObject, registryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}

NTSTATUS TabExtendDeviceAdd(WDFDRIVER, PWDFDEVICE_INIT deviceInit) {
    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDeviceD0Entry = TabExtendDeviceD0Entry;
    WdfDeviceInitSetPnpPowerEventCallbacks(deviceInit, &pnpCallbacks);

    IDD_CX_CLIENT_CONFIG iddConfig;
    IDD_CX_CLIENT_CONFIG_INIT(&iddConfig);
    iddConfig.EvtIddCxAdapterInitFinished = TabExtendAdapterInitFinished;
    iddConfig.EvtIddCxAdapterCommitModes = TabExtendAdapterCommitModes;
    iddConfig.EvtIddCxParseMonitorDescription = TabExtendParseMonitorDescription;
    iddConfig.EvtIddCxMonitorGetDefaultDescriptionModes = TabExtendMonitorGetDefaultModes;
    iddConfig.EvtIddCxMonitorQueryTargetModes = TabExtendMonitorQueryTargetModes;
    iddConfig.EvtIddCxMonitorAssignSwapChain = TabExtendMonitorAssignSwapChain;
    iddConfig.EvtIddCxMonitorUnassignSwapChain = TabExtendMonitorUnassignSwapChain;

    NTSTATUS status = IddCxDeviceInitConfig(deviceInit, &iddConfig);
    if (!NT_SUCCESS(status)) return status;

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, WdfAdapterWrapper);
    attrs.EvtCleanupCallback = TabExtendDeviceCleanup;

    WDFDEVICE device = nullptr;
    status = WdfDeviceCreate(&deviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;

    status = IddCxDeviceInitialize(device);
    if (!NT_SUCCESS(status)) return status;

    GetAdapterWrapper(device)->ctx = new AdapterContext(device);
    return STATUS_SUCCESS;
}

void TabExtendDeviceCleanup(WDFOBJECT object) {
    auto* wrapper = GetAdapterWrapper(static_cast<WDFDEVICE>(object));
    if (wrapper && wrapper->ctx) {
        delete wrapper->ctx;
        wrapper->ctx = nullptr;
    }
}

NTSTATUS TabExtendDeviceD0Entry(WDFDEVICE device, WDF_POWER_DEVICE_STATE) {
    GetAdapterWrapper(device)->ctx->initAdapter();
    return STATUS_SUCCESS;
}

NTSTATUS TabExtendAdapterInitFinished(IDDCX_ADAPTER adapter, const IDARG_IN_ADAPTER_INIT_FINISHED* args) {
    if (!NT_SUCCESS(args->AdapterInitStatus)) return STATUS_SUCCESS;
    AdapterContext* ctx = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_adapterMapMutex);
        auto it = g_adapterMap.find(adapter);
        if (it != g_adapterMap.end()) {
            ctx = it->second;
        }
    }
    if (ctx) {
        ctx->finishInit(adapter);
    }
    return STATUS_SUCCESS;
}

NTSTATUS TabExtendAdapterCommitModes(IDDCX_ADAPTER, const IDARG_IN_COMMITMODES*) {
    return STATUS_SUCCESS;
}

NTSTATUS TabExtendParseMonitorDescription(const IDARG_IN_PARSEMONITORDESCRIPTION* inArgs,
                                          IDARG_OUT_PARSEMONITORDESCRIPTION* outArgs) {
    outArgs->MonitorModeBufferOutputCount = ARRAYSIZE(kSupportedModes);
    if (inArgs->MonitorModeBufferInputCount < ARRAYSIZE(kSupportedModes)) {
        return (inArgs->MonitorModeBufferInputCount == 0) ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
    }
    for (UINT i = 0; i < ARRAYSIZE(kSupportedModes); ++i) {
        inArgs->pMonitorModes[i].Size = sizeof(IDDCX_MONITOR_MODE);
        inArgs->pMonitorModes[i].Origin = IDDCX_MONITOR_MODE_ORIGIN_MONITORDESCRIPTION;
        fillDisplayInfoMode(inArgs->pMonitorModes[i].MonitorVideoSignalInfo,
                            kSupportedModes[i].width, kSupportedModes[i].height, kSupportedModes[i].refreshRate);
    }
    outArgs->PreferredMonitorModeIdx = 1; // 800x480
    return STATUS_SUCCESS;
}

NTSTATUS TabExtendMonitorGetDefaultModes(IDDCX_MONITOR,
                                         const IDARG_IN_GETDEFAULTDESCRIPTIONMODES* inArgs,
                                         IDARG_OUT_GETDEFAULTDESCRIPTIONMODES* outArgs) {
    outArgs->DefaultMonitorModeBufferOutputCount = ARRAYSIZE(kSupportedModes);
    if (inArgs->DefaultMonitorModeBufferInputCount < ARRAYSIZE(kSupportedModes)) {
        return (inArgs->DefaultMonitorModeBufferInputCount == 0) ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
    }
    for (UINT i = 0; i < ARRAYSIZE(kSupportedModes); ++i) {
        inArgs->pDefaultMonitorModes[i].Size = sizeof(IDDCX_MONITOR_MODE);
        inArgs->pDefaultMonitorModes[i].Origin = IDDCX_MONITOR_MODE_ORIGIN_DRIVER;
        fillDisplayInfoMode(inArgs->pDefaultMonitorModes[i].MonitorVideoSignalInfo,
                            kSupportedModes[i].width, kSupportedModes[i].height, kSupportedModes[i].refreshRate);
    }
    outArgs->PreferredMonitorModeIdx = 1;
    return STATUS_SUCCESS;
}

NTSTATUS TabExtendMonitorQueryTargetModes(IDDCX_MONITOR,
                                          const IDARG_IN_QUERYTARGETMODES* inArgs,
                                          IDARG_OUT_QUERYTARGETMODES* outArgs) {
    outArgs->TargetModeBufferOutputCount = ARRAYSIZE(kSupportedModes);
    if (inArgs->TargetModeBufferInputCount < ARRAYSIZE(kSupportedModes)) {
        return (inArgs->TargetModeBufferInputCount == 0) ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
    }
    for (UINT i = 0; i < ARRAYSIZE(kSupportedModes); ++i) {
        inArgs->pTargetModes[i].Size = sizeof(IDDCX_TARGET_MODE);
        fillDisplayInfoMode(inArgs->pTargetModes[i].TargetVideoSignalInfo.targetVideoSignalInfo,
                            kSupportedModes[i].width, kSupportedModes[i].height, kSupportedModes[i].refreshRate);
    }
    return STATUS_SUCCESS;
}

NTSTATUS TabExtendMonitorAssignSwapChain(IDDCX_MONITOR monitor, const IDARG_IN_SETSWAPCHAIN* args) {
    GetMonitorWrapper(monitor)->ctx->assignSwapChain(args->hSwapChain, args->RenderAdapterLuid, args->hNextSurfaceAvailable);
    return STATUS_SUCCESS;
}

NTSTATUS TabExtendMonitorUnassignSwapChain(IDDCX_MONITOR monitor) {
    GetMonitorWrapper(monitor)->ctx->unassignSwapChain();
    return STATUS_SUCCESS;
}

// --- VirtualMonitorContext ---

VirtualMonitorContext::VirtualMonitorContext(IDDCX_MONITOR monitor) : monitor_(monitor) {
    terminateEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

VirtualMonitorContext::~VirtualMonitorContext() {
    unassignSwapChain();
    if (terminateEvent_) CloseHandle(terminateEvent_);
}

void VirtualMonitorContext::assignSwapChain(IDDCX_SWAPCHAIN swapChain, LUID renderAdapter, HANDLE newFrameEvent) {
    unassignSwapChain();
    swapChain_ = swapChain;
    newFrameEvent_ = newFrameEvent;
    ResetEvent(terminateEvent_);

    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
            DXGI_ADAPTER_DESC1 desc{};
            adapter->GetDesc1(&desc);
            if (desc.AdapterLuid.LowPart == renderAdapter.LowPart && desc.AdapterLuid.HighPart == renderAdapter.HighPart) {
                D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                  nullptr, 0, D3D11_SDK_VERSION, &d3dDevice_, nullptr, nullptr);
                if (d3dDevice_) d3dDevice_.As(&dxgiDevice_);
                break;
            }
            adapter.Reset();
        }
    }

    if (dxgiDevice_) {
        IDARG_IN_SWAPCHAINSETDEVICE setDev{};
        setDev.pDevice = dxgiDevice_.Get();
        IddCxSwapChainSetDevice(swapChain_, &setDev);
    }

    running_.store(true);
    worker_ = std::thread(&VirtualMonitorContext::swapChainLoop, this);
}

void VirtualMonitorContext::unassignSwapChain() {
    running_.store(false);
    if (terminateEvent_) SetEvent(terminateEvent_);
    if (worker_.joinable()) worker_.join();
    swapChain_ = nullptr;
    dxgiDevice_.Reset();
    d3dDevice_.Reset();
}

void VirtualMonitorContext::swapChainLoop() {
    HANDLE waits[2] = { newFrameEvent_, terminateEvent_ };
    while (running_.load()) {
        DWORD res = WaitForMultipleObjects(2, waits, FALSE, 100);
        if (res == WAIT_OBJECT_0 + 1) break;
        if (res != WAIT_OBJECT_0) continue;

        IDARG_OUT_RELEASEANDACQUIREBUFFER buf{};
        HRESULT hr = IddCxSwapChainReleaseAndAcquireBuffer(swapChain_, &buf);
        if (hr == E_PENDING) {
            continue;
        }
        if (SUCCEEDED(hr)) {
            IddCxSwapChainFinishedProcessingFrame(swapChain_);
        }
    }
}

// --- AdapterContext ---

AdapterContext::AdapterContext(WDFDEVICE device) : wdfDevice_(device) {}

AdapterContext::~AdapterContext() {
    pipeRunning_.store(false);
    if (pipeThread_.joinable()) pipeThread_.join();
    departMonitor();
    if (adapter_) {
        std::lock_guard<std::mutex> lock(g_adapterMapMutex);
        g_adapterMap.erase(adapter_);
    }
}

void AdapterContext::initAdapter() {
    if (adapter_) return;
    IDDCX_ADAPTER_CAPS caps{};
    caps.Size = sizeof(caps);
    caps.MaxMonitorsSupported = 1;
    caps.EndPointDiagnostics.Size = sizeof(caps.EndPointDiagnostics);
    caps.EndPointDiagnostics.GammaSupport = IDDCX_FEATURE_IMPLEMENTATION_NONE;
    caps.EndPointDiagnostics.TransmissionType = IDDCX_TRANSMISSION_TYPE_WIRED_OTHER;
    caps.EndPointDiagnostics.pEndPointFriendlyName = L"TabExtend Virtual Display";
    caps.EndPointDiagnostics.pEndPointManufacturerName = L"TabExtend";
    caps.EndPointDiagnostics.pEndPointModelName = L"TabExtend-VDD";

    IDARG_IN_ADAPTER_INIT init{};
    init.WdfDevice = wdfDevice_;
    init.pCaps = &caps;

    IDARG_OUT_ADAPTER_INIT out{};
    if (NT_SUCCESS(IddCxAdapterInitAsync(&init, &out)) && out.AdapterObject) {
        std::lock_guard<std::mutex> lock(g_adapterMapMutex);
        g_adapterMap[out.AdapterObject] = this;
        adapter_ = out.AdapterObject;
    }
}

void AdapterContext::finishInit(IDDCX_ADAPTER adapter) {
    adapter_ = adapter;
    if (!pipeRunning_.load()) {
        pipeRunning_.store(true);
        pipeThread_ = std::thread(&AdapterContext::controlPipeLoop, this);
    }
}

NTSTATUS AdapterContext::createAndArriveMonitor(DWORD, DWORD, DWORD) {
    if (monitor_ || !adapter_) return STATUS_SUCCESS;

    IDDCX_MONITOR_INFO info{};
    info.Size = sizeof(info);
    info.MonitorType = DISPLAYCONFIG_OUTPUT_TECHNOLOGY_OTHER;
    info.ConnectorIndex = 0;
    info.MonitorDescription.Size = sizeof(info.MonitorDescription);
    info.MonitorDescription.Type = IDDCX_MONITOR_DESCRIPTION_TYPE_EDID;
    info.MonitorDescription.DataSize = sizeof(kDefaultEdid);
    info.MonitorDescription.pData = const_cast<BYTE*>(kDefaultEdid);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, WdfMonitorWrapper);

    IDARG_IN_MONITORCREATE mc{};
    mc.ObjectAttributes = &attrs;
    mc.pMonitorInfo = &info;

    IDARG_OUT_MONITORCREATE out{};
    NTSTATUS status = IddCxMonitorCreate(adapter_, &mc, &out);
    if (!NT_SUCCESS(status)) return status;

    monitor_ = out.MonitorObject;
    monitorCtx_ = new VirtualMonitorContext(monitor_);
    GetMonitorWrapper(monitor_)->ctx = monitorCtx_;

    IDARG_OUT_MONITORARRIVAL arrivalOut{};
    return IddCxMonitorArrival(monitor_, &arrivalOut);
}

NTSTATUS AdapterContext::departMonitor() {
    if (!monitor_) return STATUS_SUCCESS;
    NTSTATUS st = IddCxMonitorDeparture(monitor_);
    delete monitorCtx_;
    monitorCtx_ = nullptr;
    monitor_ = nullptr;
    return st;
}

void AdapterContext::controlPipeLoop() {
    while (pipeRunning_.load()) {
        HANDLE pipe = CreateNamedPipeW(
            L"\\\\.\\pipe\\TabExtendIddControl",
            PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
            1, 0, 64, 1000, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            Sleep(500);
            continue;
        }
        OVERLAPPED ov{};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        BOOL connected = ConnectNamedPipe(pipe, &ov);
        if (!connected && GetLastError() == ERROR_IO_PENDING) {
            while (pipeRunning_.load()) {
                DWORD wait = WaitForSingleObject(ov.hEvent, 200);
                if (wait == WAIT_OBJECT_0) {
                    connected = TRUE;
                    break;
                }
            }
        } else if (!connected && GetLastError() == ERROR_PIPE_CONNECTED) {
            connected = TRUE;
        }

        if (connected && pipeRunning_.load()) {
            struct Cmd { uint32_t op; int32_t w; int32_t h; int32_t hz; } cmd{};
            DWORD read = 0;
            if (ReadFile(pipe, &cmd, sizeof(cmd), &read, &ov) ||
                (GetLastError() == ERROR_IO_PENDING && GetOverlappedResult(pipe, &ov, &read, TRUE))) {
                if (read == sizeof(cmd)) {
                    if (cmd.op == 1) createAndArriveMonitor(cmd.w, cmd.h, cmd.hz);
                    else if (cmd.op == 2) departMonitor();
                }
            }
        }
        if (ov.hEvent) CloseHandle(ov.hEvent);
        CloseHandle(pipe);
    }
}
