#pragma once

#include "common.h"

#include <d3d11.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

namespace ec {

struct EncoderConfig {
    UINT width = 1920;
    UINT height = 1080;
    UINT fps = 60;
    UINT bitrate = 12000000;
    bool bt709 = true;
    bool audio = true;
    UINT sampleRate = kAudioSampleRate;
    UINT channels = kAudioChannels;
    UINT audioBitrate = 192000;
};

class MediaWriter {
public:
    MediaWriter() = default;
    ~MediaWriter();

    MediaWriter(const MediaWriter&) = delete;
    MediaWriter& operator=(const MediaWriter&) = delete;

    HRESULT Open(ID3D11Device* device, const std::wstring& path, const EncoderConfig& config);
    // Reads back an NV12 texture (GPU -> staging) and submits it as a memory-buffer sample.
    HRESULT WriteVideo(ID3D11DeviceContext* context, ID3D11Texture2D* texture,
                       LONGLONG timestamp100ns, LONGLONG duration100ns);
    HRESULT WriteAudio(const BYTE* pcm, UINT32 frames, LONGLONG timestamp100ns);

    HRESULT Close(); // Finalize if needed and release everything.
    bool IsOpen() const { return writer_ != nullptr; }
    const std::wstring& Path() const { return path_; }

private:
    HRESULT AddVideoStream();
    HRESULT AddAudioStream();

    ComPtr<IMFSinkWriter> writer_;
    ComPtr<IMFDXGIDeviceManager> deviceManager_;
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11Texture2D> staging_;
    DWORD videoStream_ = 0;
    DWORD audioStream_ = 0;
    EncoderConfig config_{};
    std::wstring path_;
    std::mutex mutex_;
    bool begun_ = false;
};

} // namespace ec
