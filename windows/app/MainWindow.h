#pragma once

#include "app/StreamController.h"
#include <windows.h>

namespace tabextend {

class MainWindow {
public:
    explicit MainWindow(StreamController& controller);
    bool create(HINSTANCE hInstance, int nCmdShow);
    int runMessageLoop();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void createControls();
    void refreshDashboard();
    void applyUiToSettings();

    StreamController& controller_;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HFONT titleFont_ = nullptr;

    HWND lblUsb_ = nullptr;
    HWND lblStream_ = nullptr;
    HWND lblVdd_ = nullptr;
    HWND lblStats_ = nullptr;
    HWND btnConnect_ = nullptr;
    HWND btnVddCreate_ = nullptr;
    HWND btnVddRemove_ = nullptr;
    HWND btnWinDisplay_ = nullptr;
    HWND cmbMode_ = nullptr;
    HWND cmbPreset_ = nullptr;
    HWND chkHwEnc_ = nullptr;
    HWND chkExtMode_ = nullptr;
    HWND edtWifiIp_ = nullptr;
};

} // namespace tabextend
