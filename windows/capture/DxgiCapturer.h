#pragma once

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <cstdint>
#include <string>
#include <vector>

namespace tabextend {

struct DisplayOutputInfo {
    UINT adapterIndex = 0;
    UINT outputIndex = 0;
    std::wstring deviceName;
    int width = 0;
    int height = 0;
    bool isPrimary = false;
    bool isVirtualTabExtend = false;
};

class DxgiCapturer {
public:
    DxgiCapturer() = default;
    ~DxgiCapturer();

    static std::vector<DisplayOutputInfo> enumerateOutputs();

    bool initialize(UINT adapterIndex, UINT outputIndex, int targetWidth, int targetHeight);
    void shutdown();

    // Captures the next desktop frame, scales if needed via D3D11 VideoProcessor,
    // and writes tight BGRA32 (targetWidth * targetHeight * 4) or NV12 into outNv12.
    bool captureFrameNV12(std::vector<uint8_t>& outNv12, int timeoutMs, bool& outTimedOut);

    ID3D11Device* device() const { return device_.Get(); }
    int targetWidth() const { return targetWidth_; }
    int targetHeight() const { return targetHeight_; }

private:
    bool initVideoProcessor(int srcW, int srcH, int dstW, int dstH);
    static void bgraToNv12(const uint8_t* bgra, int srcPitch, int w, int h, uint8_t* nv12);

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGIOutputDuplication> duplication_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> scaledBgraTex_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> stagingTex_;

    Microsoft::WRL::ComPtr<ID3D11VideoDevice> videoDevice_;
    Microsoft::WRL::ComPtr<ID3D11VideoContext> videoContext_;
    Microsoft::WRL::ComPtr<ID3D11VideoProcessorEnumerator> vpEnum_;
    Microsoft::WRL::ComPtr<ID3D11VideoProcessor> videoProcessor_;
    Microsoft::WRL::ComPtr<ID3D11VideoProcessorOutputView> vpOutputView_;

    int srcWidth_ = 0;
    int srcHeight_ = 0;
    int targetWidth_ = 800;
    int targetHeight_ = 480;
    bool hasLastFrame_ = false;
};

} // namespace tabextend
