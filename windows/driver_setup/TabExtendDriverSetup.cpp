#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <devguid.h>
#include <newdev.h>
#include <setupapi.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::wstring toLower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}

bool isWindows10OrNewerX64() {
    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    if (si.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_AMD64) {
        std::wcerr << L"[ERROR] 64-bit (x64) Windows is required.\n";
        return false;
    }

    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return false;
    auto rtlGetVersion = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
    if (!rtlGetVersion) return false;

    RTL_OSVERSIONINFOW rovi{};
    rovi.dwOSVersionInfoSize = sizeof(rovi);
    if (rtlGetVersion(&rovi) != 0) return false;

    if (rovi.dwMajorVersion < 10 || (rovi.dwMajorVersion == 10 && rovi.dwBuildNumber < 17763)) {
        std::wcerr << L"[ERROR] Windows 10 build 17763+ (IddCx 1.4+) is required. Detected: "
                   << rovi.dwMajorVersion << L"." << rovi.dwMinorVersion << L"." << rovi.dwBuildNumber << L"\n";
        return false;
    }
    return true;
}

bool verifyFileAuthenticode(const fs::path& filePath) {
    WINTRUST_FILE_INFO fileData{};
    fileData.cbStruct = sizeof(WINTRUST_FILE_INFO);
    fileData.pcwszFilePath = filePath.c_str();

    GUID policyGuid = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_DATA winTrustData{};
    winTrustData.cbStruct = sizeof(WINTRUST_DATA);
    winTrustData.dwUIChoice = WTD_UI_NONE;
    winTrustData.fdwRevocationChecks = WTD_REVOKE_NONE;
    winTrustData.dwUnionChoice = WTD_CHOICE_FILE;
    winTrustData.dwStateAction = WTD_STATEACTION_VERIFY;
    winTrustData.pFile = &fileData;

    LONG status = WinVerifyTrust(nullptr, &policyGuid, &winTrustData);
    winTrustData.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &policyGuid, &winTrustData);

    if (status != ERROR_SUCCESS) {
        std::wcerr << L"[ERROR] Production signature verification failed for " << filePath.wstring()
                   << L" (WinVerifyTrust=0x" << std::hex << static_cast<uint32_t>(status) << std::dec << L").\n";
        return false;
    }
    return true;
}

bool verifyDriverPackage(const fs::path& infPath) {
    if (!fs::exists(infPath)) {
        std::wcerr << L"[ERROR] Driver INF not found: " << infPath.wstring() << L"\n";
        return false;
    }
    fs::path dir = infPath.parent_path();
    fs::path dllPath = dir / L"TabExtendIdd.dll";
    fs::path catPath = dir / L"TabExtendIdd.cat";

    if (!fs::exists(dllPath) || !fs::exists(catPath)) {
        std::wcerr << L"[ERROR] Incomplete driver package in " << dir.wstring()
                   << L" (requires TabExtendIdd.dll, TabExtendIdd.inf, and TabExtendIdd.cat).\n";
        return false;
    }

    if (!verifyFileAuthenticode(catPath) || !verifyFileAuthenticode(dllPath)) {
        std::wcerr << L"[ERROR] Driver package does not have a valid trusted production digital signature.\n"
                   << L"TabExtend refuses to install unsigned or untrusted test-signed drivers in production.\n";
        return false;
    }
    return true;
}

void detachActiveVirtualMonitor() {
    HANDLE pipe = CreateFileW(L"\\\\.\\pipe\\TabExtendIddControl", GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe != INVALID_HANDLE_VALUE) {
        struct Cmd { uint32_t op; int32_t w; int32_t h; int32_t hz; } cmd{2, 0, 0, 0};
        DWORD written = 0;
        WriteFile(pipe, &cmd, sizeof(cmd), &written, nullptr);
        CloseHandle(pipe);
        Sleep(400);
    }
}

bool runTool(const std::wstring& cmdLine, std::wstring& outText, DWORD& exitCode) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rPipe = nullptr, wPipe = nullptr;
    if (!CreatePipe(&rPipe, &wPipe, &sa, 0)) return false;
    SetHandleInformation(rPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wPipe;
    si.hStdError = wPipe;

    std::wstring mutableCmd = cmdLine;
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, &mutableCmd[0], nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wPipe);
    if (!ok) {
        CloseHandle(rPipe);
        return false;
    }

    std::string raw;
    char buf[2048];
    DWORD n = 0;
    while (ReadFile(rPipe, buf, sizeof(buf), &n, nullptr) && n > 0) {
        raw.append(buf, n);
    }
    CloseHandle(rPipe);

    WaitForSingleObject(pi.hProcess, 60000);
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    int wlen = MultiByteToWideChar(CP_UTF8, 0, raw.c_str(), -1, nullptr, 0);
    outText.assign(wlen > 0 ? wlen - 1 : 0, L'\0');
    if (wlen > 0) MultiByteToWideChar(CP_UTF8, 0, raw.c_str(), -1, &outText[0], wlen);
    return true;
}

bool hasRootTabExtendDevice() {
    HDEVINFO devs = SetupDiGetClassDevsW(&GUID_DEVCLASS_DISPLAY, nullptr, nullptr, DIGCF_ALLCLASSES);
    if (devs == INVALID_HANDLE_VALUE) return false;

    SP_DEVINFO_DATA did{};
    did.cbSize = sizeof(did);
    bool found = false;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(devs, i, &did); ++i) {
        wchar_t hwIds[1024]{};
        if (SetupDiGetDeviceRegistryPropertyW(devs, &did, SPDRP_HARDWAREID, nullptr,
                                              reinterpret_cast<PBYTE>(hwIds), sizeof(hwIds), nullptr)) {
            for (const wchar_t* p = hwIds; *p; p += wcslen(p) + 1) {
                if (toLower(p) == L"root\\tabextendidd") {
                    found = true;
                    break;
                }
            }
        }
        if (found) break;
    }
    SetupDiDestroyDeviceInfoList(devs);
    return found;
}

bool createRootTabExtendDevice() {
    if (hasRootTabExtendDevice()) return true;

    HDEVINFO devs = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_DISPLAY, nullptr);
    if (devs == INVALID_HANDLE_VALUE) return false;

    SP_DEVINFO_DATA did{};
    did.cbSize = sizeof(did);
    if (!SetupDiCreateDeviceInfoW(devs, L"Display", &GUID_DEVCLASS_DISPLAY, L"TabExtend Virtual Display Adapter",
                                  nullptr, DICD_GENERATE_ID, &did)) {
        SetupDiDestroyDeviceInfoList(devs);
        return false;
    }

    const wchar_t hwId[] = L"Root\\TabExtendIdd\0";
    if (!SetupDiSetDeviceRegistryPropertyW(devs, &did, SPDRP_HARDWAREID,
                                           reinterpret_cast<const BYTE*>(hwId), sizeof(hwId))) {
        SetupDiDestroyDeviceInfoList(devs);
        return false;
    }

    if (!SetupDiCallClassInstaller(DIF_REGISTERDEVICE, devs, &did)) {
        SetupDiDestroyDeviceInfoList(devs);
        return false;
    }

    SetupDiDestroyDeviceInfoList(devs);
    return true;
}

int installDriver(const fs::path& infPath) {
    if (!isWindows10OrNewerX64()) return 1;
    if (!verifyDriverPackage(infPath)) return 2;

    detachActiveVirtualMonitor();

    std::wstring out;
    DWORD code = 1;
    std::wstring cmd = L"pnputil.exe /add-driver \"" + infPath.wstring() + L"\" /install";
    if (!runTool(cmd, out, code)) {
        std::wcerr << L"[ERROR] Failed to launch pnputil.exe.\n";
        return 3;
    }
    std::wcout << out << L"\n";
    if (code != 0 && code != ERROR_SUCCESS_REBOOT_REQUIRED && code != 259) {
        std::wcerr << L"[ERROR] pnputil /add-driver failed with exit code " << code << L".\n";
        return static_cast<int>(code);
    }

    if (!createRootTabExtendDevice()) {
        std::wcerr << L"[ERROR] Failed to register Root\\TabExtendIdd virtual device node (err=" << GetLastError() << L").\n";
        return 4;
    }

    BOOL rebootRequired = FALSE;
    if (!UpdateDriverForPlugAndPlayDevicesW(nullptr, L"Root\\TabExtendIdd", infPath.c_str(), INSTALLFLAG_FORCE, &rebootRequired)) {
        DWORD err = GetLastError();
        std::wcerr << L"[ERROR] UpdateDriverForPlugAndPlayDevicesW failed (0x" << std::hex << err << std::dec << L").\n";
        return 5;
    }

    std::wcout << L"[OK] TabExtend virtual display driver installed successfully"
               << (rebootRequired ? L" (reboot recommended)." : L".") << L"\n";
    return 0;
}

int uninstallDriver() {
    detachActiveVirtualMonitor();

    // 1. Remove only Root\TabExtendIdd devices
    HDEVINFO devs = SetupDiGetClassDevsW(&GUID_DEVCLASS_DISPLAY, nullptr, nullptr, DIGCF_ALLCLASSES);
    if (devs != INVALID_HANDLE_VALUE) {
        SP_DEVINFO_DATA did{};
        did.cbSize = sizeof(did);
        for (DWORD i = 0; SetupDiEnumDeviceInfo(devs, i, &did); ++i) {
            wchar_t hwIds[1024]{};
            if (SetupDiGetDeviceRegistryPropertyW(devs, &did, SPDRP_HARDWAREID, nullptr,
                                                  reinterpret_cast<PBYTE>(hwIds), sizeof(hwIds), nullptr)) {
                for (const wchar_t* p = hwIds; *p; p += wcslen(p) + 1) {
                    if (toLower(p) == L"root\\tabextendidd") {
                        SetupDiCallClassInstaller(DIF_REMOVE, devs, &did);
                        break;
                    }
                }
            }
        }
        SetupDiDestroyDeviceInfoList(devs);
    }

    // 2. Enumerate driver store packages and remove ONLY OEM INFs matching TabExtendIdd.inf + Provider TabExtend
    std::wstring enumOut;
    DWORD code = 0;
    if (runTool(L"pnputil.exe /enum-drivers", enumOut, code) && code == 0) {
        std::wistringstream iss(enumOut);
        std::wstring line;
        std::wstring curPub;
        std::wstring curOrig;
        std::wstring curProv;
        auto flushBlock = [&]() {
            if (!curPub.empty() && toLower(curOrig) == L"tabextendidd.inf" && toLower(curProv) == L"tabextend") {
                std::wstring delOut;
                DWORD delCode = 0;
                runTool(L"pnputil.exe /delete-driver " + curPub + L" /uninstall /force", delOut, delCode);
                std::wcout << delOut << L"\n";
            }
            curPub.clear(); curOrig.clear(); curProv.clear();
        };

        while (std::getline(iss, line)) {
            if (line.find_first_not_of(L" \t\r\n") == std::wstring::npos) {
                flushBlock();
                continue;
            }
            auto colon = line.find(L':');
            if (colon == std::wstring::npos) continue;
            std::wstring key = toLower(line.substr(0, colon));
            std::wstring val = line.substr(colon + 1);
            auto start = val.find_first_not_of(L" \t\r\n");
            auto end = val.find_last_not_of(L" \t\r\n");
            val = (start == std::wstring::npos) ? L"" : val.substr(start, end - start + 1);

            if (key.find(L"published name") != std::wstring::npos) curPub = val;
            else if (key.find(L"original name") != std::wstring::npos) curOrig = val;
            else if (key.find(L"provider name") != std::wstring::npos) curProv = val;
        }
        flushBlock();
    }

    std::wcout << L"[OK] TabExtend virtual display driver cleanup completed.\n";
    return 0;
}

} // namespace

int wmain(int argc, wchar_t* argv[]) {
    if (argc < 2) {
        std::wcerr << L"Usage:\n"
                   << L"  TabExtendDriverSetup.exe --verify <path\\TabExtendIdd.inf>\n"
                   << L"  TabExtendDriverSetup.exe --install <path\\TabExtendIdd.inf>\n"
                   << L"  TabExtendDriverSetup.exe --uninstall\n";
        return 1;
    }

    std::wstring mode = argv[1];
    if (mode == L"--verify" && argc >= 3) {
        if (!isWindows10OrNewerX64()) return 1;
        return verifyDriverPackage(argv[2]) ? 0 : 2;
    }
    if (mode == L"--install" && argc >= 3) {
        return installDriver(argv[2]);
    }
    if (mode == L"--uninstall") {
        return uninstallDriver();
    }
    std::wcerr << L"[ERROR] Invalid arguments.\n";
    return 1;
}
