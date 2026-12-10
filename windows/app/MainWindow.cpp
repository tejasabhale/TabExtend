#include "app/MainWindow.h"

#include <commctrl.h>
#include <iomanip>
#include <sstream>

namespace tabextend {

namespace {
constexpr int IDC_BTN_CONNECT     = 1001;
constexpr int IDC_BTN_VDD_CREATE  = 1002;
constexpr int IDC_BTN_VDD_REMOVE  = 1003;
constexpr int IDC_BTN_WIN_DISPLAY = 1004;
constexpr int IDC_CMB_MODE        = 1005;
constexpr int IDC_CMB_PRESET      = 1006;
constexpr int IDC_CHK_HW_ENC      = 1007;
constexpr int IDC_CHK_EXT_MODE    = 1008;
constexpr int IDC_EDT_WIFI_IP     = 1009;
constexpr UINT_PTR IDT_REFRESH    = 1;

std::wstring toWide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(len - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], len);
    return w;
}
} // namespace

MainWindow::MainWindow(StreamController& controller) : controller_(controller) {}

bool MainWindow::create(HINSTANCE hInstance, int nCmdShow) {
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWindow::WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"TabExtendMainWindow";

    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        0, L"TabExtendMainWindow", L"TabExtend — Android Extended Display",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 540, 470,
        nullptr, nullptr, hInstance, this);

    if (!hwnd_) return false;
    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);
    return true;
}

int MainWindow::runMessageLoop() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handleMessage(msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT MainWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE:
            createControls();
            SetTimer(hwnd_, IDT_REFRESH, 500, nullptr);
            refreshDashboard();
            return 0;
        case WM_TIMER:
            if (wParam == IDT_REFRESH) refreshDashboard();
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDC_BTN_CONNECT) {
                if (controller_.getStatus().streaming) {
                    controller_.stopStreaming();
                } else {
                    applyUiToSettings();
                    controller_.startStreaming();
                }
                refreshDashboard();
            } else if (id == IDC_BTN_VDD_CREATE) {
                applyUiToSettings();
                if (!controller_.createVirtualDisplay()) {
                    MessageBoxW(hwnd_, L"TabExtend Virtual Display Driver is not installed or running.\nSee docs/driver-installation.md.", L"Virtual Display", MB_ICONWARNING);
                }
            } else if (id == IDC_BTN_VDD_REMOVE) {
                controller_.removeVirtualDisplay();
            } else if (id == IDC_BTN_WIN_DISPLAY) {
                controller_.openDisplaySettings();
            }
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd_, IDT_REFRESH);
            controller_.stopStreaming();
            controller_.saveSettings("tabextend.ini");
            if (font_) DeleteObject(font_);
            if (titleFont_) DeleteObject(titleFont_);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

void MainWindow::createControls() {
    font_ = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    titleFont_ = CreateFontW(22, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    auto makeLabel = [&](const wchar_t* text, int x, int y, int w, int h, HFONT f) {
        HWND hw = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, x, y, w, h, hwnd_, nullptr, nullptr, nullptr);
        SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
        return hw;
    };

    makeLabel(L"TabExtend — Extended Display Host", 18, 14, 480, 28, titleFont_);
    lblUsb_    = makeLabel(L"Tablet: Checking...", 18, 50, 490, 20, font_);
    lblStream_ = makeLabel(L"Status: Idle", 18, 72, 490, 20, font_);
    lblVdd_    = makeLabel(L"Virtual Display: Checking...", 18, 94, 490, 20, font_);

    makeLabel(L"Transport:", 18, 130, 80, 22, font_);
    cmbMode_ = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                             105, 127, 150, 100, hwnd_, reinterpret_cast<HMENU>(IDC_CMB_MODE), nullptr, nullptr);
    SendMessageW(cmbMode_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    SendMessageW(cmbMode_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"USB (ADB)"));
    SendMessageW(cmbMode_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Wi-Fi (TCP)"));
    SendMessageW(cmbMode_, CB_SETCURSEL, static_cast<WPARAM>(controller_.settings().connectionMode), 0);

    makeLabel(L"Wi-Fi IP:", 270, 130, 65, 22, font_);
    edtWifiIp_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", toWide(controller_.settings().wifiHostIp).c_str(),
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 340, 127, 160, 24, hwnd_, reinterpret_cast<HMENU>(IDC_EDT_WIFI_IP), nullptr, nullptr);
    SendMessageW(edtWifiIp_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

    makeLabel(L"Quality:", 18, 165, 80, 22, font_);
    cmbPreset_ = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                               105, 162, 220, 120, hwnd_, reinterpret_cast<HMENU>(IDC_CMB_PRESET), nullptr, nullptr);
    SendMessageW(cmbPreset_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    SendMessageW(cmbPreset_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Low (640x360 @ 24fps)"));
    SendMessageW(cmbPreset_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Balanced (800x480 @ 30fps)"));
    SendMessageW(cmbPreset_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"High (1024x600 @ 30fps)"));
    SendMessageW(cmbPreset_, CB_SETCURSEL, static_cast<WPARAM>(controller_.settings().preset), 0);

    chkHwEnc_ = CreateWindowW(L"BUTTON", L"Prefer Hardware H.264 Encoder", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                              18, 198, 250, 22, hwnd_, reinterpret_cast<HMENU>(IDC_CHK_HW_ENC), nullptr, nullptr);
    SendMessageW(chkHwEnc_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    SendMessageW(chkHwEnc_, BM_SETCHECK, controller_.settings().preferHardwareEncoder ? BST_CHECKED : BST_UNCHECKED, 0);

    chkExtMode_ = CreateWindowW(L"BUTTON", L"Extended Virtual Display Mode (uncheck = Primary Test Mode)",
                                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                18, 224, 460, 22, hwnd_, reinterpret_cast<HMENU>(IDC_CHK_EXT_MODE), nullptr, nullptr);
    SendMessageW(chkExtMode_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    SendMessageW(chkExtMode_, BM_SETCHECK, controller_.settings().extendedDisplayMode ? BST_CHECKED : BST_UNCHECKED, 0);

    auto makeBtn = [&](const wchar_t* text, int id, int x, int y, int w, int h) {
        HWND b = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                               x, y, w, h, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
        SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        return b;
    };

    btnConnect_    = makeBtn(L"Connect & Stream", IDC_BTN_CONNECT, 18, 260, 150, 32);
    btnVddCreate_  = makeBtn(L"Create Virtual Display", IDC_BTN_VDD_CREATE, 178, 260, 160, 32);
    btnVddRemove_  = makeBtn(L"Remove Virtual", IDC_BTN_VDD_REMOVE, 348, 260, 152, 32);
    btnWinDisplay_ = makeBtn(L"Open Windows Display Settings", IDC_BTN_WIN_DISPLAY, 18, 300, 230, 28);

    lblStats_ = makeLabel(L"Performance: Idle", 18, 342, 490, 80, font_);
}

void MainWindow::applyUiToSettings() {
    auto& s = controller_.settings();
    s.connectionMode = static_cast<ConnectionMode>(SendMessageW(cmbMode_, CB_GETCURSEL, 0, 0));
    int presetIdx = static_cast<int>(SendMessageW(cmbPreset_, CB_GETCURSEL, 0, 0));
    SettingsManager::applyPreset(s, static_cast<QualityPreset>(presetIdx));
    s.preferHardwareEncoder = (SendMessageW(chkHwEnc_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    s.extendedDisplayMode = (SendMessageW(chkExtMode_, BM_GETCHECK, 0, 0) == BST_CHECKED);

    wchar_t ipBuf[64]{};
    GetWindowTextW(edtWifiIp_, ipBuf, 64);
    int len = WideCharToMultiByte(CP_UTF8, 0, ipBuf, -1, nullptr, 0, nullptr, nullptr);
    std::string ip(len > 0 ? len - 1 : 0, '\0');
    if (len > 0) WideCharToMultiByte(CP_UTF8, 0, ipBuf, -1, &ip[0], len, nullptr, nullptr);
    s.wifiHostIp = ip;
}

void MainWindow::refreshDashboard() {
    auto st = controller_.getStatus();
    SetWindowTextW(lblUsb_, toWide("Tablet: " + st.usbDeviceLabel + (st.adbAvailable ? " (ADB OK)" : " (ADB Missing)")).c_str());
    SetWindowTextW(lblStream_, toWide("Status: " + st.streamStateText + " | Encoder: " + st.encoderName).c_str());

    std::string vddText = "Virtual Display Driver: ";
    if (!st.virtualDriverInstalled) vddText += "Not installed";
    else vddText += st.virtualMonitorActive ? "Active (Monitor attached)" : "Installed (Monitor detached)";
    SetWindowTextW(lblVdd_, toWide(vddText).c_str());

    SetWindowTextW(btnConnect_, st.streaming ? L"Disconnect" : L"Connect & Stream");

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1)
        << "FPS: " << st.perf.fps
        << " | Bitrate: " << std::setprecision(2) << st.perf.bitrateMbps << " Mbps"
        << " | RTT: " << std::setprecision(1) << st.perf.rttMs << " ms\n"
        << "Capture: " << st.perf.captureMs << " ms"
        << " | Encode: " << st.perf.encodeMs << " ms"
        << " | Send: " << st.perf.sendMs << " ms\n"
        << "Dropped: " << st.perf.droppedFrames
        << " | Reconnects: " << st.perf.reconnectCount;
    SetWindowTextW(lblStats_, toWide(oss.str()).c_str());
}

} // namespace tabextend
