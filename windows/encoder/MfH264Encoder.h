#pragma once

#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <icodecapi.h>
#include <wrl/client.h>
#include <cstdint>
#include <string>
#include <vector>

namespace tabextend {

struct EncoderInfo {
    std::wstring name;
    bool isHardware = false;
};

class MfH264Encoder {
public:
    MfH264Encoder() = default;
    ~MfH264Encoder();

    static std::vector<EncoderInfo> enumerateH264Encoders();

    bool initialize(int width, int height, int fps, uint32_t bitrateBps, bool preferHardware);
    void shutdown();

    bool encodeFrameNV12(const uint8_t* nv12Data, size_t dataSize, uint64_t timestampUs,
                         std::vector<uint8_t>& outAnnexB, bool& outIsKeyframe);

    void requestKeyframe();
    std::vector<uint8_t> getCodecConfigData() const;
    std::wstring activeEncoderName() const { return activeName_; }
    bool isHardware() const { return isHardware_; }

private:
    bool configureTypes(int width, int height, int fps, uint32_t bitrateBps);
    static bool containsIdrNal(const uint8_t* data, size_t len);

    Microsoft::WRL::ComPtr<IMFTransform> mft_;
    Microsoft::WRL::ComPtr<ICodecAPI> codecApi_;
    DWORD inputStreamId_ = 0;
    DWORD outputStreamId_ = 0;
    bool mfStarted_ = false;
    bool isHardware_ = false;
    std::wstring activeName_;
    int width_ = 0;
    int height_ = 0;
    int fps_ = 30;
};

} // namespace tabextend
