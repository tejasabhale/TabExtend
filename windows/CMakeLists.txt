cmake_minimum_required(VERSION 3.20)
project(TabExtend LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /EHsc /MP)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

add_library(tabextend_core STATIC
    diagnostics/Logger.cpp
    connection/AdbManager.cpp
    transport/TcpClient.cpp
    capture/DxgiCapturer.cpp
    encoder/MfH264Encoder.cpp
    display/VirtualDisplayManager.cpp
    display/SettingsManager.cpp
)

target_include_directories(tabextend_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../protocol
)

target_link_libraries(tabextend_core PUBLIC
    d3d11
    dxgi
    mf
    mfplat
    mfuuid
    mfreadwrite
    evr
    strmiids
    ws2_32
    dwmapi
    shlwapi
    user32
    gdi32
)

add_executable(TabExtend WIN32
    app/WinMain.cpp
    app/MainWindow.cpp
    app/StreamController.cpp
)

target_link_libraries(TabExtend PRIVATE
    tabextend_core
    comctl32
    shell32
)

add_executable(TabExtendDriverSetup
    driver_setup/TabExtendDriverSetup.cpp
)

target_link_libraries(TabExtendDriverSetup PRIVATE
    setupapi
    newdev
    wintrust
    crypt32
)
