#include "encoder/MfH264Encoder.h"
#include "diagnostics/Logger.h"

#include <codecapi.h>
#include <mferror.h>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace tabextend {

MfH264Encoder::~MfH264Encoder() {
    shutdown();
}

std::vector<EncoderInfo> MfH264Encoder::enumerateH264Encoders() {
    std::vector<EncoderInfo> list;
    bool mfInit = SUCCEEDED(MFStartup(MF_VERSION));

    MFT_REGISTER_TYPE_INFO outType{MFMediaType_Video, MFVideoFormat_H264};
    IMFActivate** activates = nullptr;
    UINT32 count = 0;
    UINT32 flags = MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER;

    if (SUCCEEDED(MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, flags, nullptr, &outType, &activates, &count))) {
        for (UINT32 i = 0; i < count; ++i) {
            WCHAR* friendly = nullptr;
            UINT32 len = 0;
            EncoderInfo info;
            if (SUCCEEDED(activates[i]->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &friendly, &len))) {
                info.name = friendly;
                CoTaskMemFree(friendly);
            }
            UINT32 mftFlags = 0;
            if (SUCCEEDED(activates[i]->GetUINT32(MF_TRANSFORM_FLAGS_Attribute, &mftFlags))) {
                info.isHardware = (mftFlags & MFT_ENUM_FLAG_HARDWARE) != 0;
            }
            list.push_back(info);
            activates[i]->Release();
        }
        CoTaskMemFree(activates);
    }
    if (mfInit) MFShutdown();
    return list;
}

bool MfH264Encoder::initialize(int width, int height, int fps, uint32_t bitrateBps, bool preferHardware) {
    shutdown();
    if (FAILED(MFStartup(MF_VERSION))) return false;
    mfStarted_ = true;
    width_ = width;
    height_ = height;
    fps_ = fps;

    MFT_REGISTER_TYPE_INFO outType{MFMediaType_Video, MFVideoFormat_H264};
    IMFActivate** activates = nullptr;
    UINT32 count = 0;
    UINT32 flags = (preferHardware ? MFT_ENUM_FLAG_HARDWARE : 0)
                 | MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER;

    HRESULT hr = MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, flags, nullptr, &outType, &activates, &count);
    if (FAILED(hr) || count == 0) {
        TE_LOG_ERROR("MF", "No H.264 Media Foundation encoder found");
        shutdown();
        return false;
    }

    // Try each enumerated MFT until one configures cleanly
    for (UINT32 i = 0; i < count; ++i) {
        ComPtr<IMFTransform> candidate;
        if (SUCCEEDED(activates[i]->ActivateObject(IID_PPV_ARGS(&candidate)))) {
            UINT32 mftFlags = 0;
            activates[i]->GetUINT32(MF_TRANSFORM_FLAGS_Attribute, &mftFlags);
            bool hw = (mftFlags & MFT_ENUM_FLAG_HARDWARE) != 0;
            if (!preferHardware && hw) {
                candidate.Reset();
                activates[i]->ShutdownObject();
                continue;
            }

            WCHAR* friendly = nullptr;
            UINT32 len = 0;
            std::wstring name = L"H264 MFT";
            if (SUCCEEDED(activates[i]->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &friendly, &len))) {
                name = friendly;
                CoTaskMemFree(friendly);
            }

            // Unlock async MFT if required
            ComPtr<IMFAttributes> attrs;
            if (SUCCEEDED(candidate->GetAttributes(&attrs))) {
                UINT32 isAsync = 0;
                if (SUCCEEDED(attrs->GetUINT32(MF_TRANSFORM_ASYNC, &isAsync)) && isAsync) {
                    attrs->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK, TRUE);
                }
            }

            mft_ = candidate;
            if (configureTypes(width, height, fps, bitrateBps)) {
                isHardware_ = hw;
                activeName_ = name;
                mft_.As(&codecApi_);
                if (codecApi_) {
                    VARIANT v{};
                    v.vt = VT_BOOL;
                    v.boolVal = VARIANT_TRUE;
                    codecApi_->SetValue(&CODECAPI_AVLowLatencyMode, &v);

                    VARIANT gop{};
                    gop.vt = VT_UI4;
                    gop.ulVal = static_cast<ULONG>(fps);
                    codecApi_->SetValue(&CODECAPI_AVEncMPVGOPSize, &gop);
                }
                mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
                mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
                TE_LOG_INFO("MF", std::string("Initialized H.264 encoder (hw=") + (hw ? "1)" : "0)"));
                break;
            }
            mft_.Reset();
            candidate.Reset();
            activates[i]->ShutdownObject();
        }
    }

    for (UINT32 i = 0; i < count; ++i) activates[i]->Release();
    CoTaskMemFree(activates);

    if (!mft_) {
        shutdown();
        return false;
    }
    return true;
}

bool MfH264Encoder::configureTypes(int width, int height, int fps, uint32_t bitrateBps) {
    DWORD inCount = 0, outCount = 0;
    if (FAILED(mft_->GetStreamCount(&inCount, &outCount))) return false;
    mft_->GetStreamIDs(1, &inputStreamId_, 1, &outputStreamId_);

    ComPtr<IMFMediaType> outType;
    if (FAILED(MFCreateMediaType(&outType))) return false;
    outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    outType->SetUINT32(MF_MT_AVG_BITRATE, bitrateBps);
    outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    outType->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Base);
    MFSetAttributeSize(outType.Get(), MF_MT_FRAME_SIZE, width, height);
    MFSetAttributeRatio(outType.Get(), MF_MT_FRAME_RATE, fps, 1);
    MFSetAttributeRatio(outType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

    if (FAILED(mft_->SetOutputType(outputStreamId_, outType.Get(), 0))) return false;

    ComPtr<IMFMediaType> inType;
    if (FAILED(MFCreateMediaType(&inType))) return false;
    inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(inType.Get(), MF_MT_FRAME_SIZE, width, height);
    MFSetAttributeRatio(inType.Get(), MF_MT_FRAME_RATE, fps, 1);
    MFSetAttributeRatio(inType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

    return SUCCEEDED(mft_->SetInputType(inputStreamId_, inType.Get(), 0));
}

void MfH264Encoder::requestKeyframe() {
    if (codecApi_) {
        VARIANT v{};
        v.vt = VT_UI4;
        v.ulVal = 1;
        codecApi_->SetValue(&CODECAPI_AVEncVideoForceKeyFrame, &v);
    }
}

std::vector<uint8_t> MfH264Encoder::getCodecConfigData() const {
    std::vector<uint8_t> csd;
    if (!mft_) return csd;
    ComPtr<IMFMediaType> curType;
    if (SUCCEEDED(mft_->GetOutputCurrentType(outputStreamId_, &curType)) && curType) {
        UINT32 blobLen = 0;
        if (SUCCEEDED(curType->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &blobLen)) && blobLen > 0) {
            csd.resize(blobLen);
            if (FAILED(curType->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER, csd.data(), blobLen, &blobLen))) {
                csd.clear();
            } else {
                csd.resize(blobLen);
            }
        }
    }
    return csd;
}

bool MfH264Encoder::encodeFrameNV12(const uint8_t* nv12Data, size_t dataSize, uint64_t timestampUs,
                                    std::vector<uint8_t>& outAnnexB, bool& outIsKeyframe) {
    outAnnexB.clear();
    outIsKeyframe = false;
    if (!mft_) return false;

    ComPtr<IMFMediaBuffer> inBuf;
    if (FAILED(MFCreateMemoryBuffer(static_cast<DWORD>(dataSize), &inBuf))) return false;

    BYTE* dst = nullptr;
    if (SUCCEEDED(inBuf->Lock(&dst, nullptr, nullptr))) {
        std::memcpy(dst, nv12Data, dataSize);
        inBuf->Unlock();
        inBuf->SetCurrentLength(static_cast<DWORD>(dataSize));
    }

    ComPtr<IMFSample> inSample;
    if (FAILED(MFCreateSample(&inSample))) return false;
    inSample->AddBuffer(inBuf.Get());
    inSample->SetSampleTime(static_cast<LONGLONG>(timestampUs * 10)); // 100ns units
    inSample->SetSampleDuration(10000000LL / fps_);

    HRESULT hr = mft_->ProcessInput(inputStreamId_, inSample.Get(), 0);
    if (FAILED(hr)) return false;

    MFT_OUTPUT_STREAM_INFO osi{};
    mft_->GetOutputStreamInfo(outputStreamId_, &osi);

    while (true) {
        MFT_OUTPUT_DATA_BUFFER odb{};
        odb.dwStreamID = outputStreamId_;
        ComPtr<IMFSample> outSample;
        if (!(osi.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES)) {
            if (FAILED(MFCreateSample(&outSample))) break;
            ComPtr<IMFMediaBuffer> obuf;
            if (FAILED(MFCreateMemoryBuffer(osi.cbSize > 0 ? osi.cbSize : 1024 * 1024, &obuf))) break;
            outSample->AddBuffer(obuf.Get());
            odb.pSample = outSample.Get();
        }

        DWORD status = 0;
        hr = mft_->ProcessOutput(0, 1, &odb, &status);
        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) {
            break;
        }
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
            ComPtr<IMFMediaType> newOut;
            if (SUCCEEDED(mft_->GetOutputAvailableType(outputStreamId_, 0, &newOut))) {
                mft_->SetOutputType(outputStreamId_, newOut.Get(), 0);
            }
            continue;
        }
        if (FAILED(hr) || !odb.pSample) break;

        ComPtr<IMFMediaBuffer> contiguous;
        if (SUCCEEDED(odb.pSample->ConvertToContiguousBuffer(&contiguous))) {
            BYTE* ptr = nullptr;
            DWORD len = 0;
            if (SUCCEEDED(contiguous->Lock(&ptr, nullptr, &len)) && len > 0) {
                size_t prev = outAnnexB.size();
                outAnnexB.resize(prev + len);
                std::memcpy(outAnnexB.data() + prev, ptr, len);
                if (containsIdrNal(ptr, len)) outIsKeyframe = true;
                contiguous->Unlock();
            }
        }
        if (osi.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) {
            odb.pSample->Release();
        }
    }

    return !outAnnexB.empty();
}

bool MfH264Encoder::containsIdrNal(const uint8_t* data, size_t len) {
    for (size_t i = 0; i + 4 < len; ++i) {
        if (data[i] == 0 && data[i + 1] == 0) {
            size_t scLen = 0;
            if (data[i + 2] == 1) scLen = 3;
            else if (data[i + 2] == 0 && data[i + 3] == 1) scLen = 4;
            if (scLen > 0 && i + scLen < len) {
                uint8_t nalType = data[i + scLen] & 0x1F;
                if (nalType == 5) return true; // IDR slice
            }
        }
    }
    return false;
}

void MfH264Encoder::shutdown() {
    if (mft_) {
        mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
        mft_->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
        mft_.Reset();
    }
    codecApi_.Reset();
    if (mfStarted_) {
        MFShutdown();
        mfStarted_ = false;
    }
}

} // namespace tabextend
