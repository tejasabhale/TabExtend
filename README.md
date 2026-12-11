# TabExtend — Low-Latency Android Extended Display for Windows

TabExtend turns an Android 4.1.2+ (API 16+) tablet into a secondary extended monitor for Windows 10 (build 19045+) over USB (ADB port forwarding) or Wi-Fi.

## Project Structure
- `protocol/` — Shared 24-byte Big-Endian binary protocol specification and C++ header (`message-format.h`).
- `android/` — Native Java Android receiver (`minSdk 16`, `MediaCodec` + `SurfaceView`, zero AndroidX/Compose).
- `windows/` — Native C++17 Windows streaming engine (`DXGI Desktop Duplication`, `Media Foundation H.264`, `Winsock2 TCP_NODELAY`, `AdbManager`, Win32 UI) and `driver/` (UMDF 2.15 + IddCx 1.5 virtual display driver).
- `scripts/` — PowerShell environment, ADB device/port-forward, and build scripts.
- `docs/` — Architecture, setup, driver installation/rollback, and troubleshooting guides.

## Two-File Production Distribution (`TabExtendSetup.exe` + `TabExtend.apk`)
For end users, [release-package.yml](.github/workflows/release-package.yml) produces two standalone packages:
1. **`TabExtendSetup.exe`** (built from `installer/TabExtend.iss`):
   - Bundles `TabExtend.exe`, `TabExtendDriverSetup.exe`, bundled Google ADB (`adb.exe`, `AdbWinApi.dll`, `AdbWinUsbApi.dll`), and the Microsoft production-signed `TabExtendIdd` driver package.
   - Enforces administrator UAC, Windows 10 1809+/19045+ x64 check, `WinVerifyTrust` production signature validation (refusing test-signed or unsigned drivers), PnPUtil + SetupAPI `Root\TabExtendIdd` install/upgrade, and clean OEM INF uninstall.
   - **Production Signing Gate**: Requires GitHub Secret `PROD_DRIVER_PACKAGE_BASE64` (a ZIP containing Microsoft Partner Center WHQL/Attestation-signed `TabExtendIdd.dll`, `TabExtendIdd.inf`, and `TabExtendIdd.cat`). If this secret is missing, `windows-installer-release` intentionally blocks rather than publishing a test-signed driver.
2. **`TabExtend.apk`** (API 16+ pure Java, `MediaCodec` H.264 Annex-B SPS/PPS extraction + `SurfaceView`).

## Cloud Build via GitHub Actions (Development)
All three binaries (`TabExtend.exe`, Android `.apk`, and `TabExtendIdd.dll`/`.inf` driver package) are built automatically in the cloud on GitHub Actions on every push to `main` or via manual `workflow_dispatch`:

- `.github/workflows/build-windows.yml` — `windows-latest` runner, builds `TabExtend.exe` (Release x64) -> artifact `tabextend-windows-x64` (`dist/windows/`).
- `.github/workflows/build-android.yml` — `ubuntu-latest` runner, installs JDK 17, Gradle 8.5, Android SDK `platforms;android-33`, `build-tools;33.0.2`, builds `minSdk 16` APKs -> artifact `tabextend-android-apk` (`dist/android/`).
- `.github/workflows/build-driver.yml` — `windows-latest` runner, installs WDK if missing, builds `TabExtendIdd.vcxproj` (Release x64, IddCx 1.5) -> artifact `tabextend-driver-iddcx15-x64` (`dist/driver/`).

### Android Release Signing Secrets (Optional)
To produce a signed release APK in `build-android.yml` without committing keys, add these GitHub repository Secrets:
- `ANDROID_KEYSTORE_BASE64` — Base64-encoded `.keystore` / `.jks` file
- `ANDROID_KEYSTORE_PASSWORD`
- `ANDROID_KEY_ALIAS`
- `ANDROID_KEY_PASSWORD`

If these secrets are not set, `build-android.yml` still builds `app-debug.apk` and an unsigned release APK.

> **Important:** Cloud compilation only verifies that the Windows app, Android APK, and IddCx 1.5 driver compile cleanly. Actual driver installation (test-signing + `devcon`) and USB streaming must still be tested on your Windows 10 laptop and Android 4.1.2 tablet.

## Local Build Commands (Optional)
```powershell
# 1. Check installed build/runtime tools
.\TabExtend\scripts\check-environment.ps1

# 2. Build Android APK (requires Android SDK platforms/android-33 & build-tools/33.0.2)
.\TabExtend\scripts\build-android.ps1 -Configuration debug

# 3. Build Windows C++17 host (requires Visual Studio 2022 C++ & CMake)
.\TabExtend\scripts\build-windows.ps1 -Configuration Release

# 4. Detect tablet & connect USB ADB forwarding
.\TabExtend\scripts\detect-device.ps1
.\TabExtend\scripts\connect-usb.ps1
```

## Current Implementation & Verification Status
- **Implemented**:
  - Complete shared binary protocol (`protocol/protocol-spec.md`, `protocol/message-format.h`, `Protocol.java`).
  - Complete Android API 16+ Java receiver (`MainActivity`, `H264VideoDecoder`, `DecoderCapabilities`, `TcpReceiverServer`, `PerformanceStats`).
  - Complete Windows C++17 streaming engine (`DxgiCapturer`, `MfH264Encoder`, `AdbManager`, `TcpClient`, `VirtualDisplayManager`, `SettingsManager`, `PerfMonitor`, `Logger`, `StreamController`, `MainWindow`).
  - Complete UMDF 2.15 / IddCx 1.5 virtual display driver (`Driver.h`, `Driver.cpp`, `TabExtendIdd.inf`, `TabExtendIdd.vcxproj`).
  - PowerShell automation scripts and full documentation.
- **Not yet compiled/tested on this machine** (missing build tools & hardware in current environment):
  - `CMake` / `Visual Studio MSVC` / `Windows 10 SDK` / `WDK` are not installed on this machine, so `TabExtend.exe` and `TabExtendIdd.dll` have not been compiled or executed here.
  - `Android SDK platforms` / `build-tools` are not installed (`android sdk` could not reach the remote repository), so the Android APK has not been assembled here.
  - No physical Android 4.1.2 tablet is currently attached via USB (`adb devices` is empty).
