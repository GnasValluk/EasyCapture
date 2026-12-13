#include "wgc.h"

namespace ec {

using namespace winrt::Windows::Graphics;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;

bool WindowCapture::IsSupported() {
    try {
        return GraphicsCaptureSession::IsSupported();
    } catch (...) {
        return false;
    }
}

SIZE WindowCapture::ContentSize() const {
    SIZE size{};
    if (item_) {
        auto s = item_.Size();
        size.cx = s.Width;
        size.cy = s.Height;
    }
    return size;
}

void WindowCapture::SetBorderRequired(bool required) {
    borderRequired_ = required;
    if (session_ && !borderApplied_) {
        try {
            if (auto session3 = session_.try_as<IGraphicsCaptureSession3>()) {
                session3.IsBorderRequired(required);
                borderApplied_ = true;
            }
        } catch (...) {
        }
    }
}

HRESULT WindowCapture::Prepare(D3DContext& d3d, const CaptureTarget& target, bool includeCursor,
                               FrameCallback onFrame, std::function<void()> onClosed) {
    Stop();

    if (!GraphicsCaptureSession::IsSupported()) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    if (!target.hwnd && !target.monitor) return E_INVALIDARG;

    onFrame_ = std::move(onFrame);
    onClosed_ = std::move(onClosed);
    rtDevice_ = d3d.RtDevice();

    try {
        auto interop =
            winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        GraphicsCaptureItem item{nullptr};
        HRESULT hr = E_FAIL;
        if (target.hwnd) {
            hr = interop->CreateForWindow(target.hwnd, winrt::guid_of<GraphicsCaptureItem>(),
                                          winrt::put_abi(item));
        } else {
            hr = interop->CreateForMonitor(target.monitor, winrt::guid_of<GraphicsCaptureItem>(),
                                           winrt::put_abi(item));
        }
        if (FAILED(hr)) {
            LogLine(L"CreateForWindow/CreateForMonitor failed: %ls", HResultToString(hr).c_str());
            return hr;
        }
        item_ = item;

        auto size = item_.Size();
        if (size.Width <= 0 || size.Height <= 0) return E_INVALIDARG;

        prepared_ = true;
        includeCursor_ = includeCursor;
        return S_OK;
    } catch (winrt::hresult_error const& e) {
        LogLine(L"WindowCapture::Prepare failed: %ls", e.message().c_str());
        Stop();
        return e.code();
    } catch (...) {
        Stop();
        return E_FAIL;
    }
}

HRESULT WindowCapture::Begin() {
    if (!prepared_ || !item_ || !rtDevice_) return E_UNEXPECTED;

    try {
        auto size = item_.Size();
        framePool_ = Direct3D11CaptureFramePool::CreateFreeThreaded(
            rtDevice_, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
        poolWidth_ = size.Width;
        poolHeight_ = size.Height;

        frameToken_ = framePool_.FrameArrived({this, &WindowCapture::OnFrameArrived});
        closedToken_ = item_.Closed({this, &WindowCapture::OnClosed});

        session_ = framePool_.CreateCaptureSession(item_);

        session_.IsCursorCaptureEnabled(includeCursor_);
        try {
            if (auto session6 = session_.try_as<IGraphicsCaptureSession6>()) {
                session6.IncludeSecondaryWindows(true);
            }
        } catch (...) {
        }
        try {
            if (auto session3 = session_.try_as<IGraphicsCaptureSession3>()) {
                session3.IsBorderRequired(borderRequired_);
                borderApplied_ = true;
            }
        } catch (...) {
        }

        running_ = true;
        session_.StartCapture();
        return S_OK;
    } catch (winrt::hresult_error const& e) {
        LogLine(L"WindowCapture::Begin failed: %ls", e.message().c_str());
        Stop();
        return e.code();
    } catch (...) {
        Stop();
        return E_FAIL;
    }
}

void WindowCapture::Stop() {
    running_ = false;

    // Wait for any in-flight frame callback to finish before tearing down.
    {
        std::lock_guard<std::mutex> lock(frameMutex_);
    }

    try {
        if (framePool_) {
            if (frameToken_) framePool_.FrameArrived(frameToken_);
            frameToken_ = {};
        }
        if (item_) {
            if (closedToken_) item_.Closed(closedToken_);
            closedToken_ = {};
        }
        if (session_) {
            session_.Close();
        }
        if (framePool_) framePool_.Close();
    } catch (...) {
    }

    session_ = nullptr;
    framePool_ = nullptr;
    item_ = nullptr;
    rtDevice_ = nullptr;
    onFrame_ = nullptr;
    onClosed_ = nullptr;
    prepared_ = false;
    borderApplied_ = false;
}

void WindowCapture::OnFrameArrived(Direct3D11CaptureFramePool const& sender,
                                   winrt::Windows::Foundation::IInspectable const&) {
    if (!running_) return;
    std::lock_guard<std::mutex> lock(frameMutex_);
    if (!running_) return;

    Direct3D11CaptureFrame frame{nullptr};
    try {
        frame = sender.TryGetNextFrame();
        if (!frame) return;

        auto surface = frame.Surface();
        ComPtr<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess> access;
        winrt::check_hresult(winrt::get_unknown(surface)->QueryInterface(
            IID_PPV_ARGS(access.GetAddressOf())));

        ComPtr<ID3D11Texture2D> texture;
        winrt::check_hresult(access->GetInterface(IID_PPV_ARGS(texture.GetAddressOf())));

        auto contentSize = frame.ContentSize();
        if (contentSize.Width <= 0 || contentSize.Height <= 0) return;

        LONGLONG timestamp = (LONGLONG)frame.SystemRelativeTime().count();
        if (onFrame_)
            onFrame_(texture.Get(), (UINT)contentSize.Width, (UINT)contentSize.Height, timestamp);
        texture.Reset();

        if (contentSize.Width != poolWidth_ || contentSize.Height != poolHeight_) {
            poolWidth_ = contentSize.Width;
            poolHeight_ = contentSize.Height;
            try {
                sender.Recreate(rtDevice_, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2,
                                contentSize);
            } catch (winrt::hresult_error const& e) {
                LogLine(L"FramePool::Recreate failed: %ls", e.message().c_str());
            } catch (...) {
            }
        }
    } catch (winrt::hresult_error const& e) {
        LogLine(L"Frame processing failed: %ls", e.message().c_str());
    } catch (...) {
        LogLine(L"Frame processing failed with unknown error");
    }

    if (frame) frame.Close();
}

void WindowCapture::OnClosed(GraphicsCaptureItem const&,
                             winrt::Windows::Foundation::IInspectable const&) {
    if (!running_) return;
    running_ = false;
    LogLine(L"Capture item closed (target window closed?)");
    if (onClosed_) onClosed_();
}

} // namespace ec
