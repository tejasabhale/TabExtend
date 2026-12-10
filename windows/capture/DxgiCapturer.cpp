#include "capture/DxgiCapturer.h"
#include "diagnostics/Logger.h"

#include <algorithm>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace tabextend {

DxgiCapturer::~DxgiCapturer() {
    shutdown();
}

std::vector<DisplayOutputInfo> DxgiCapturer::enumerateOutputs() {
    std::vector<DisplayOutputInfo> list;
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(factory.GetAddressOf())))) {
        return list;
    }

    for (UINT a = 0;; ++a) {
        ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(a, &adapter) == DXGI_ERROR_NOT_FOUND) break;

        for (UINT o = 0;; ++o) {
            ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(o, &output) == DXGI_ERROR_NOT_FOUND) break;

            DXGI_OUTPUT_DESC desc{};
            if (SUCCEEDED(output->GetDesc(&desc)) && desc.AttachedToDesktop) {
                DisplayOutputInfo info;
                info.adapterIndex = a;
                info.outputIndex = o;
                info.deviceName = desc.DeviceName;
                info.width = desc.DesktopCoordinates.right - desc.DesktopCoordinates.left;
                info.height = desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top;
                info.isPrimary = (desc.DesktopCoordinates.left == 0 && desc.DesktopCoordinates.top == 0);

                // Check adapter/monitor string for TabExtend virtual display
                DISPLAY_DEVICEW dd{};
                dd.cb = sizeof(dd);
                if (EnumDisplayDevicesW(desc.DeviceName, 0, &dd, 0)) {
                    std::wstring monStr(dd.DeviceString);
                    if (monStr.find(L"TabExtend") != std::wstring::npos) {
                        info.isVirtualTabExtend = true;
                    }
                }
                list.push_back(info);
            }
        }
    }
    return list;
}

bool DxgiCapturer::initialize(UINT adapterIndex, UINT outputIndex, int targetWidth, int targetHeight) {
    shutdown();
    targetWidth_ = (targetWidth + 1) & ~1;
    targetHeight_ = (targetHeight + 1) & ~1;

    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(factory.GetAddressOf())))) {
        return false;
    }

    ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(factory->EnumAdapters1(adapterIndex, &adapter))) {
        TE_LOG_ERROR("DXGI", "Adapter index not found");
        return false;
    }

    D3D_FEATURE_LEVEL flOut{};
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    HRESULT hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags,
                                   nullptr, 0, D3D11_SDK_VERSION, &device_, &flOut, &context_);
    if (FAILED(hr)) {
        // Retry without VIDEO_SUPPORT if driver lacks it
        hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                               nullptr, 0, D3D11_SDK_VERSION, &device_, &flOut, &context_);
        if (FAILED(hr)) {
            TE_LOG_ERROR("DXGI", "D3D11CreateDevice failed");
            return false;
        }
    }

    ComPtr<IDXGIOutput> output;
    if (FAILED(adapter->EnumOutputs(outputIndex, &output))) {
        TE_LOG_ERROR("DXGI", "Output index not found");
        return false;
    }

    DXGI_OUTPUT_DESC outDesc{};
    output->GetDesc(&outDesc);
    srcWidth_ = outDesc.DesktopCoordinates.right - outDesc.DesktopCoordinates.left;
    srcHeight_ = outDesc.DesktopCoordinates.bottom - outDesc.DesktopCoordinates.top;

    ComPtr<IDXGIOutput1> output1;
    if (FAILED(output.As(&output1))) return false;

    hr = output1->DuplicateOutput(device_.Get(), &duplication_);
    if (FAILED(hr)) {
        TE_LOG_ERROR("DXGI", "DuplicateOutput failed (hr=" + std::to_string(hr) + ")");
        return false;
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width = targetWidth_;
    td.Height = targetHeight_;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &scaledBgraTex_))) return false;

    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &stagingTex_))) return false;

    initVideoProcessor(srcWidth_, srcHeight_, targetWidth_, targetHeight_);
    TE_LOG_INFO("DXGI", "Initialized capture " + std::to_string(srcWidth_) + "x" + std::to_string(srcHeight_) +
                        " -> " + std::to_string(targetWidth_) + "x" + std::to_string(targetHeight_));
    return true;
}

bool DxgiCapturer::initVideoProcessor(int srcW, int srcH, int dstW, int dstH) {
    if (FAILED(device_.As(&videoDevice_)) || FAILED(context_.As(&videoContext_))) {
        return false;
    }
    D3D11_VIDEO_PROCESSOR_CONTENT_DESC contentDesc{};
    contentDesc.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    contentDesc.InputWidth = srcW;
    contentDesc.InputHeight = srcH;
    contentDesc.OutputWidth = dstW;
    contentDesc.OutputHeight = dstH;
    contentDesc.Usage = D3D11_VIDEO_USAGE_OPTIMAL_SPEED;

    if (FAILED(videoDevice_->CreateVideoProcessorEnumerator(&contentDesc, &vpEnum_))) return false;
    if (FAILED(videoDevice_->CreateVideoProcessor(vpEnum_.Get(), 0, &videoProcessor_))) return false;

    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ovd{};
    ovd.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
    if (FAILED(videoDevice_->CreateVideoProcessorOutputView(scaledBgraTex_.Get(), vpEnum_.Get(), &ovd, &vpOutputView_))) {
        return false;
    }
    return true;
}

void DxgiCapturer::shutdown() {
    vpOutputView_.Reset();
    videoProcessor_.Reset();
    vpEnum_.Reset();
    videoContext_.Reset();
    videoDevice_.Reset();
    stagingTex_.Reset();
    scaledBgraTex_.Reset();
    duplication_.Reset();
    context_.Reset();
    device_.Reset();
    hasLastFrame_ = false;
}

bool DxgiCapturer::captureFrameNV12(std::vector<uint8_t>& outNv12, int timeoutMs, bool& outTimedOut) {
    outTimedOut = false;
    if (!duplication_) return false;

    DXGI_OUTDUPL_FRAME_INFO frameInfo{};
    ComPtr<IDXGIResource> desktopRes;
    HRESULT hr = duplication_->AcquireNextFrame(static_cast<UINT>(timeoutMs), &frameInfo, &desktopRes);
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
        outTimedOut = true;
        return hasLastFrame_;
    }
    if (FAILED(hr)) {
        return false;
    }

    ComPtr<ID3D11Texture2D> desktopTex;
    hr = desktopRes.As(&desktopTex);
    if (SUCCEEDED(hr) && desktopTex) {
        if (videoProcessor_ && vpOutputView_) {
            D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC ivd{};
            ivd.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
            ComPtr<ID3D11VideoProcessorInputView> iv;
            if (SUCCEEDED(videoDevice_->CreateVideoProcessorInputView(desktopTex.Get(), vpEnum_.Get(), &ivd, &iv))) {
                // Preserve aspect ratio with letterboxing if source != target aspect
                float srcAsp = static_cast<float>(srcWidth_) / static_cast<float>(srcHeight_);
                float dstAsp = static_cast<float>(targetWidth_) / static_cast<float>(targetHeight_);
                RECT dstRect{0, 0, targetWidth_, targetHeight_};
                if (srcAsp > dstAsp) {
                    int h = static_cast<int>(targetWidth_ / srcAsp);
                    dstRect.top = (targetHeight_ - h) / 2;
                    dstRect.bottom = dstRect.top + h;
                } else if (srcAsp < dstAsp) {
                    int w = static_cast<int>(targetHeight_ * srcAsp);
                    dstRect.left = (targetWidth_ - w) / 2;
                    dstRect.right = dstRect.left + w;
                }
                videoContext_->VideoProcessorSetStreamDestRect(videoProcessor_.Get(), 0, TRUE, &dstRect);
                videoContext_->VideoProcessorSetOutputTargetRect(videoProcessor_.Get(), TRUE, &dstRect);

                D3D11_VIDEO_PROCESSOR_STREAM stream{};
                stream.Enable = TRUE;
                stream.pInputSurface = iv.Get();
                videoContext_->VideoProcessorBlt(videoProcessor_.Get(), vpOutputView_.Get(), 0, 1, &stream);
                context_->CopyResource(stagingTex_.Get(), scaledBgraTex_.Get());
            }
        } else {
            D3D11_BOX box{0, 0, 0, static_cast<UINT>((std::min)(srcWidth_, targetWidth_)),
                          static_cast<UINT>((std::min)(srcHeight_, targetHeight_)), 1};
            context_->CopySubresourceRegion(stagingTex_.Get(), 0, 0, 0, 0, desktopTex.Get(), 0, &box);
        }
        hasLastFrame_ = true;
    }

    duplication_->ReleaseFrame();

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context_->Map(stagingTex_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return false;
    }

    outNv12.resize(static_cast<size_t>(targetWidth_) * targetHeight_ * 3 / 2);
    bgraToNv12(static_cast<const uint8_t*>(mapped.pData), mapped.RowPitch, targetWidth_, targetHeight_, outNv12.data());
    context_->Unmap(stagingTex_.Get(), 0);
    return true;
}

void DxgiCapturer::bgraToNv12(const uint8_t* bgra, int srcPitch, int w, int h, uint8_t* nv12) {
    uint8_t* yPlane = nv12;
    uint8_t* uvPlane = nv12 + static_cast<size_t>(w) * h;

    for (int y = 0; y < h; ++y) {
        const uint8_t* row = bgra + static_cast<size_t>(y) * srcPitch;
        uint8_t* yDst = yPlane + static_cast<size_t>(y) * w;
        for (int x = 0; x < w; ++x) {
            int b = row[x * 4 + 0];
            int g = row[x * 4 + 1];
            int r = row[x * 4 + 2];
            int yVal = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16;
            yDst[x] = static_cast<uint8_t>(std::clamp(yVal, 0, 255));
        }
        if ((y & 1) == 0) {
            uint8_t* uvDst = uvPlane + static_cast<size_t>(y / 2) * w;
            for (int x = 0; x < w; x += 2) {
                int b = row[x * 4 + 0];
                int g = row[x * 4 + 1];
                int r = row[x * 4 + 2];
                int uVal = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
                int vVal = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
                uvDst[x + 0] = static_cast<uint8_t>(std::clamp(uVal, 0, 255));
                uvDst[x + 1] = static_cast<uint8_t>(std::clamp(vVal, 0, 255));
            }
        }
    }
}

} // namespace tabextend
