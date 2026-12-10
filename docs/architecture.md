# TabExtend Architecture

## Overview
TabExtend turns an Android 4.1.2+ (API 16+) tablet into a genuine extended display for Windows 10 (build 19045+) over USB (ADB port forwarding) or Wi-Fi.

```
Windows Virtual Monitor (IddCx 1.5 UMDF Driver)
   │  DWM composites extended desktop
   ▼
DXGI Desktop Duplication (DxgiCapturer)
   │  D3D11 VideoProcessor scaling + BGRA->NV12
   ▼
Windows Media Foundation H.264 (MfH264Encoder)
   │  Hardware MFT preferred, SW MFT fallback, CBR low-latency
   ▼
Bounded 2-Frame Queue + TCP_NODELAY (TcpClient -> 127.0.0.1:27183)
   │  USB via `adb forward tcp:27183 tcp:27183`
   ▼
Android TcpReceiverServer (Java ServerSocket)
   │  Framed 24-byte Big-Endian binary protocol
   ▼
H264VideoDecoder (MediaCodec API 16+ -> SurfaceView)
```

## Module Breakdown
- **protocol/**: Shared 24-byte Big-Endian binary protocol (`message-format.h`, `Protocol.java`).
- **windows/driver/**: UMDF 2.15 + IddCx 1.5 virtual display adapter (`TabExtendIdd.dll` + `TabExtendIdd.inf`).
- **windows/capture/**: DXGI Desktop Duplication + D3D11 VideoProcessor scaler.
- **windows/encoder/**: Media Foundation H.264 MFT encoder (HW + SW fallback).
- **windows/connection/**: ADB CLI wrapper (`adb devices -l`, `adb forward`, `adb forward --remove`).
- **windows/transport/**: Winsock2 TCP client with `TCP_NODELAY`, bounded frame queue, and `PING`/`PONG` RTT measurement.
- **windows/app/**: Native Win32 GUI (`MainWindow`), `StreamController`, and `PerfMonitor`.
- **android/**: Pure Java API 16+ receiver with `MediaCodecList` hardware/software detection and `SurfaceView` direct rendering.
