# TabExtend Troubleshooting

## 1. `ADB not found` or `No USB device detected`
- Run `.\TabExtend\scripts\check-environment.ps1` and `.\TabExtend\scripts\detect-device.ps1`.
- Ensure **USB Debugging** is enabled on the Android 4.1.2 tablet under **Settings -> Developer options**.
- Accept the **Allow USB debugging** RSA prompt on the tablet screen.
- Use a data-capable USB cable (not charge-only).

## 2. `No H.264 (video/avc) MediaCodec decoder found`
- Some very old Android 4.1.2 tablets lack a hardware `OMX.*` H.264 decoder or only expose `OMX.google.h264.decoder`.
- TabExtend automatically falls back to `OMX.google.h264.decoder` if no hardware decoder is present.
- If `OMX.google.h264.decoder` is used, select the **Low (640x360 @ 24fps)** preset to keep CPU decoding smooth.

## 3. High Latency or Stuttering
- Prefer **USB (ADB)** over Wi-Fi.
- Ensure **Prefer Hardware H.264 Encoder** is checked on Windows.
- Lower the preset from **High** to **Balanced** or **Low** if Encode time > 15 ms or Dropped frames increase.

## 4. Virtual Display Not Appearing in Windows
- Confirm `TabExtend Virtual Display Adapter` is healthy in Device Manager (no yellow exclamation mark).
- Click **Create Virtual Display** in TabExtend, then click **Open Windows Display Settings** and choose **Extend these displays**.
