#include "mfwriter.h"

#include <codecapi.h>

namespace ec {

MediaWriter::~MediaWriter() {
    Close();
}

HRESULT MediaWriter::Open(ID3D11Device* device, const std::wstring& path,
                          const EncoderConfig& config) {
    Close();
    config_ = config;
    path_ = path;
    device_ = device;

    ComPtr<IMFAttributes> attributes;
    RETURN_IF_FAILED(MFCreateAttributes(&attributes, 4));
    RETURN_IF_FAILED(attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE));

    UINT resetToken = 0;
    RETURN_IF_FAILED(MFCreateDXGIDeviceManager(&resetToken, &deviceManager_));
    RETURN_IF_FAILED(deviceManager_->ResetDevice(device, resetToken));
    RETURN_IF_FAILED(attributes->SetUnknown(MF_SINK_WRITER_D3D_MANAGER, deviceManager_.Get()));

    HRESULT hr = MFCreateSinkWriterFromURL(path.c_str(), nullptr, attributes.Get(), &writer_);
    if (FAILED(hr)) {
        LogLine(L"MFCreateSinkWriterFromURL failed: %ls (path=%ls)",
                HResultToString(hr).c_str(), path.c_str());
        Close();
        return hr;
    }

    hr = AddVideoStream();
    if (FAILED(hr)) {
        LogLine(L"AddVideoStream failed: %ls", HResultToString(hr).c_str());
        Close();
        return hr;
    }
    if (config_.audio) {
        hr = AddAudioStream();
        if (FAILED(hr)) {
            LogLine(L"AddAudioStream failed: %ls", HResultToString(hr).c_str());
            Close();
            return hr;
        }
    }

    hr = writer_->BeginWriting();
    if (FAILED(hr)) {
        LogLine(L"BeginWriting failed: %ls", HResultToString(hr).c_str());
        Close();
        return hr;
    }
    begun_ = true;
    return S_OK;
}

namespace {
// Describe the studio-range YCbCr stream so the encoder writes a matching VUI
// instead of letting the player guess (its default guess is often wrong).
void SetColorAttributes(IMFMediaType* type, bool bt709) {
    type->SetUINT32(MF_MT_YUV_MATRIX, bt709 ? MFVideoTransferMatrix_BT709
                                            : MFVideoTransferMatrix_BT601);
    type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    type->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
    type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
}
} // namespace

HRESULT MediaWriter::AddVideoStream() {
    auto addStream = [&](UINT32 profile, bool signalColor) -> HRESULT {
        ComPtr<IMFMediaType> outputType;
        RETURN_IF_FAILED(MFCreateMediaType(&outputType));
        RETURN_IF_FAILED(outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
        RETURN_IF_FAILED(outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AVG_BITRATE, config_.bitrate));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_MPEG2_PROFILE, profile));
        RETURN_IF_FAILED(MFSetAttributeSize(outputType.Get(), MF_MT_FRAME_SIZE, config_.width,
                                            config_.height));
        RETURN_IF_FAILED(
            MFSetAttributeRatio(outputType.Get(), MF_MT_FRAME_RATE, config_.fps, 1));
        RETURN_IF_FAILED(
            MFSetAttributeRatio(outputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
        if (signalColor) SetColorAttributes(outputType.Get(), config_.bt709);
        return writer_->AddStream(outputType.Get(), &videoStream_);
    };

    // Prefer High profile with explicit color signalling, then relax one thing
    // at a time for encoders that reject the extra attributes.
    HRESULT hr = addStream(eAVEncH264VProfile_High, true);
    if (FAILED(hr)) {
        LogLine(L"AddStream(video, high+color) failed: %ls", HResultToString(hr).c_str());
        hr = addStream(eAVEncH264VProfile_High, false);
    }
    if (FAILED(hr)) {
        LogLine(L"AddStream(video, high) failed: %ls", HResultToString(hr).c_str());
        hr = addStream(eAVEncH264VProfile_Main, true);
    }
    if (FAILED(hr)) {
        LogLine(L"AddStream(video, main+color) failed: %ls", HResultToString(hr).c_str());
        hr = addStream(eAVEncH264VProfile_Main, false);
    }
    RETURN_IF_FAILED(hr);

    ComPtr<IMFMediaType> inputType;
    RETURN_IF_FAILED(MFCreateMediaType(&inputType));
    RETURN_IF_FAILED(inputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    RETURN_IF_FAILED(inputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12));
    RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE));
    RETURN_IF_FAILED(MFSetAttributeSize(inputType.Get(), MF_MT_FRAME_SIZE, config_.width,
                                        config_.height));
    RETURN_IF_FAILED(MFSetAttributeRatio(inputType.Get(), MF_MT_FRAME_RATE, config_.fps, 1));
    RETURN_IF_FAILED(MFSetAttributeRatio(inputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
    SetColorAttributes(inputType.Get(), config_.bt709);
    inputType->SetUINT32(MF_MT_VIDEO_CHROMA_SITING, MFVideoChromaSubsampling_MPEG2);

    hr = writer_->SetInputMediaType(videoStream_, inputType.Get(), nullptr);
    if (FAILED(hr)) {
        LogLine(L"SetInputMediaType(video) failed: %ls (retrying without color info)",
                HResultToString(hr).c_str());
        inputType->DeleteItem(MF_MT_YUV_MATRIX);
        inputType->DeleteItem(MF_MT_VIDEO_NOMINAL_RANGE);
        inputType->DeleteItem(MF_MT_VIDEO_PRIMARIES);
        inputType->DeleteItem(MF_MT_TRANSFER_FUNCTION);
        inputType->DeleteItem(MF_MT_VIDEO_CHROMA_SITING);
        hr = writer_->SetInputMediaType(videoStream_, inputType.Get(), nullptr);
        if (FAILED(hr))
            LogLine(L"SetInputMediaType(video, no color) failed: %ls",
                    HResultToString(hr).c_str());
    }
    return hr;
}

HRESULT MediaWriter::AddAudioStream() {
    ComPtr<IMFMediaType> outputType;
    RETURN_IF_FAILED(MFCreateMediaType(&outputType));
    RETURN_IF_FAILED(outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
    RETURN_IF_FAILED(outputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC));
    RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
    RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, config_.sampleRate));
    RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, config_.channels));
    RETURN_IF_FAILED(
        outputType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, config_.audioBitrate / 8));
    RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0));
    RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29));

    RETURN_IF_FAILED(writer_->AddStream(outputType.Get(), &audioStream_));

    ComPtr<IMFMediaType> inputType;
    RETURN_IF_FAILED(MFCreateMediaType(&inputType));
    RETURN_IF_FAILED(inputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
    RETURN_IF_FAILED(inputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM));
    RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
    RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, config_.sampleRate));
    RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, config_.channels));
    RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT,
                                          config_.channels * 2));
    RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,
                                          config_.sampleRate * config_.channels * 2));
    RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE));

    HRESULT hr = writer_->SetInputMediaType(audioStream_, inputType.Get(), nullptr);
    if (FAILED(hr)) LogLine(L"SetInputMediaType(audio) failed: %ls", HResultToString(hr).c_str());
    return hr;
}

HRESULT MediaWriter::WriteVideo(ID3D11DeviceContext* context, ID3D11Texture2D* texture,
                                LONGLONG timestamp100ns, LONGLONG duration100ns) {
    if (!context || !texture) return E_INVALIDARG;

    UINT width = 0;
    UINT height = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!writer_ || !begun_) return E_UNEXPECTED;
        width = config_.width;
        height = config_.height;
    }

    D3D11_TEXTURE2D_DESC td{};
    texture->GetDesc(&td);
    if (td.Width != width || td.Height != height || td.Format != DXGI_FORMAT_NV12)
        return E_INVALIDARG;

    if (!staging_) {
        D3D11_TEXTURE2D_DESC sd = td;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.BindFlags = 0;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        sd.MiscFlags = 0;
        RETURN_IF_FAILED(device_->CreateTexture2D(&sd, nullptr, &staging_));
    }

    // The readback and the copy into the MF buffer happen without the writer
    // lock, so the audio thread can keep feeding samples while the GPU texture
    // is being mapped (that lock is only held for the actual WriteSample).
    context->CopyResource(staging_.Get(), texture);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    HRESULT hr = context->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) return hr;

    const UINT yBytes = width * height;
    const UINT uvBytes = yBytes / 2;
    const UINT totalBytes = yBytes + uvBytes;

    ComPtr<IMFMediaBuffer> buffer;
    hr = MFCreateMemoryBuffer(totalBytes, &buffer);
    if (FAILED(hr)) {
        context->Unmap(staging_.Get(), 0);
        return hr;
    }

    BYTE* dst = nullptr;
    hr = buffer->Lock(&dst, nullptr, nullptr);
    if (FAILED(hr)) {
        context->Unmap(staging_.Get(), 0);
        return hr;
    }

    const BYTE* src = static_cast<const BYTE*>(mapped.pData);
    const UINT rowPitch = mapped.RowPitch;
    for (UINT y = 0; y < height; ++y)
        memcpy(dst + (size_t)y * width, src + (size_t)y * rowPitch, width);
    const BYTE* srcUV = src + (size_t)height * rowPitch;
    BYTE* dstUV = dst + yBytes;
    for (UINT y = 0; y < height / 2; ++y)
        memcpy(dstUV + (size_t)y * width, srcUV + (size_t)y * rowPitch, width);

    context->Unmap(staging_.Get(), 0);

    buffer->Unlock();
    RETURN_IF_FAILED(buffer->SetCurrentLength(totalBytes));

    ComPtr<IMFSample> sample;
    RETURN_IF_FAILED(MFCreateSample(&sample));
    RETURN_IF_FAILED(sample->AddBuffer(buffer.Get()));
    RETURN_IF_FAILED(sample->SetSampleTime(timestamp100ns));
    if (duration100ns > 0) RETURN_IF_FAILED(sample->SetSampleDuration(duration100ns));

    std::lock_guard<std::mutex> lock(mutex_);
    if (!writer_ || !begun_) return E_UNEXPECTED;
    HRESULT hrWrite = writer_->WriteSample(videoStream_, sample.Get());
    if (FAILED(hrWrite)) {
        static std::atomic<int> failures{0};
        if (failures.fetch_add(1) < 2) {
            LogLine(L"WriteSample(video) failed: %ls (ts=%lld)", HResultToString(hrWrite).c_str(),
                    timestamp100ns);
        }
    }
    return hrWrite;
}

HRESULT MediaWriter::WriteAudio(const BYTE* pcm, UINT32 frames, LONGLONG timestamp100ns) {
    if (!pcm || frames == 0) return S_OK;

    const UINT32 blockAlign = config_.channels * 2;
    const DWORD bytes = frames * blockAlign;

    std::lock_guard<std::mutex> lock(mutex_);
    if (!writer_ || !begun_) return E_UNEXPECTED;

    ComPtr<IMFMediaBuffer> buffer;
    RETURN_IF_FAILED(MFCreateMemoryBuffer(bytes, &buffer));

    BYTE* dst = nullptr;
    RETURN_IF_FAILED(buffer->Lock(&dst, nullptr, nullptr));
    memcpy(dst, pcm, bytes);
    RETURN_IF_FAILED(buffer->Unlock());
    RETURN_IF_FAILED(buffer->SetCurrentLength(bytes));

    ComPtr<IMFSample> sample;
    RETURN_IF_FAILED(MFCreateSample(&sample));
    RETURN_IF_FAILED(sample->AddBuffer(buffer.Get()));
    RETURN_IF_FAILED(sample->SetSampleTime(timestamp100ns));
    RETURN_IF_FAILED(sample->SetSampleDuration((LONGLONG)frames * 10000000LL /
                                               (LONGLONG)config_.sampleRate));
    return writer_->WriteSample(audioStream_, sample.Get());
}

HRESULT MediaWriter::Close() {
    std::lock_guard<std::mutex> lock(mutex_);
    HRESULT hrFinalize = S_OK;
    if (writer_ && begun_) {
        LogLine(L"Finalizing %ls (%llu bytes)...", path_.c_str(),
                (unsigned long long)FileSize(path_));
        UINT64 started = GetTickCount64();
        hrFinalize = writer_->Finalize();
        UINT64 took = GetTickCount64() - started;
        if (FAILED(hrFinalize)) {
            LogLine(L"Finalize failed after %llu ms: %ls", (unsigned long long)took,
                    HResultToString(hrFinalize).c_str());
        } else {
            LogLine(L"Finalize completed in %llu ms (%llu bytes)", (unsigned long long)took,
                    (unsigned long long)FileSize(path_));
        }
    }
    begun_ = false;
    writer_.Reset();
    deviceManager_.Reset();
    staging_.Reset();
    device_.Reset();
    videoStream_ = 0;
    audioStream_ = 0;
    return hrFinalize;
}

} // namespace ec
