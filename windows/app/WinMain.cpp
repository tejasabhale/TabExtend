#include "app/MainWindow.h"
#include "app/StreamController.h"
#include "diagnostics/Logger.h"

#include <windows.h>

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    tabextend::Logger::instance().init("tabextend.log");
    TE_LOG_INFO("App", "TabExtend starting up");

    tabextend::StreamController controller;
    controller.loadSettings("tabextend.ini");

    tabextend::MainWindow window(controller);
    if (!window.create(hInstance, nCmdShow)) {
        CoUninitialize();
        return 1;
    }

    int code = window.runMessageLoop();
    CoUninitialize();
    return code;
}
