#pragma once

#include "common.h"
#include "d3d.h"

#include <d3d11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

namespace ec {

struct CaptureTarget {
    HWND hwnd = nullptr;
    HMONITOR monitor = nullptr;
};

using FrameCallback =
    std::function<void(ID3D11Texture2D* texture, UINT width, UINT height, LONGLONG timestamp100ns)>;

class WindowCapture {
public:
    static bool IsSupported();

    // Creates the capture item (so the surface size is known) without starting
    // frame delivery yet.
    HRESULT Prepare(D3DContext& d3d, const CaptureTarget& target, bool includeCursor,
                    FrameCallback onFrame, std::function<void()> onClosed);

    // Starts delivering frames. Call Prepare() first.
    HRESULT Begin();

    void Stop();
    bool IsRunning() const { return running_; }
    SIZE ContentSize() const;

    // Suppress the yellow capture border (Windows 11 22H2+), if supported.
    void SetBorderRequired(bool required);

private:
    void OnFrameArrived(winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool const& sender,
                        winrt::Windows::Foundation::IInspectable const& args);
    void OnClosed(winrt::Windows::Graphics::Capture::GraphicsCaptureItem const& sender,
                  winrt::Windows::Foundation::IInspectable const& args);

    winrt::Windows::Graphics::Capture::GraphicsCaptureItem item_{nullptr};
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool framePool_{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session_{nullptr};
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice rtDevice_{nullptr};

    winrt::event_token frameToken_{};
    winrt::event_token closedToken_{};

    int32_t poolWidth_ = 0;
    int32_t poolHeight_ = 0;

    FrameCallback onFrame_;
    std::function<void()> onClosed_;

    std::mutex frameMutex_;
    std::atomic<bool> running_{false};
    bool prepared_ = false;
    bool includeCursor_ = true;
    bool borderRequired_ = false;
    bool borderApplied_ = false;
};

} // namespace ec
