# TabExtend Setup Guide

## 1. Prerequisites
- **Windows 10 22H2 (build 19045)** x64:
  - Visual Studio 2022 with **Desktop development with C++** and **CMake**
  - **Windows 10 SDK (10.0.19041.0)**
  - **Windows Driver Kit (WDK)** (only required to build the IddCx 1.5 virtual display driver)
- **Android Build**:
  - JDK 17+ (or JDK 8+)
  - Android SDK `platforms;android-33` and `build-tools;33.0.2`
  - Android SDK `platform-tools` (`adb.exe`)
- **Android Tablet**:
  - Android 4.1.2 (API 16) or newer
  - **Developer Options -> USB Debugging** enabled

## 2. Check Environment
```powershell
.\TabExtend\scripts\check-environment.ps1
```

## 3. Build Android APK
```powershell
.\TabExtend\scripts\build-android.ps1 -Configuration debug
```
Install on connected tablet:
```powershell
adb install -r .\TabExtend\android\app\build\outputs\apk\debug\app-debug.apk
```

## 4. Build Windows Host
```powershell
.\TabExtend\scripts\build-windows.ps1 -Configuration Release
```

## 5. Run (Primary Display Test Mode -> Extended Display Mode)
1. Launch **TabExtend** on the Android tablet (it will show `Waiting for USB / Wi-Fi connection…`).
2. Connect the tablet via USB and verify detection:
   ```powershell
   .\TabExtend\scripts\detect-device.ps1
   ```
3. Launch `TabExtend.exe` on Windows.
4. Click **Connect & Stream** in Primary Test Mode first to verify video decoding and FPS/RTT.
5. After installing the virtual display driver (see `docs/driver-installation.md`), click **Create Virtual Display**, enable **Extended Virtual Display Mode**, open Windows Display Settings, and select **Extend these displays**.
