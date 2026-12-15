#include "d3d.h"

#include <d3d10.h>
#include <windows.graphics.directx.direct3d11.interop.h>

namespace ec {

HRESULT D3DContext::Initialize() {
    Reset();

    ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) factory.Reset();

    ComPtr<IDXGIAdapter1> adapter;
    if (factory) {
        factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                            IID_PPV_ARGS(&adapter));
    }

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL selected{};

    HRESULT hr = D3D11CreateDevice(adapter.Get(),
                                   adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
                                   nullptr, flags, levels, _countof(levels), D3D11_SDK_VERSION,
                                   &device_, &selected, &context_);

    if (FAILED(hr) && adapter) {
        adapter.Reset();
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                               _countof(levels), D3D11_SDK_VERSION, &device_, &selected, &context_);
    }
    if (FAILED(hr)) {
        LogLine(L"D3D11CreateDevice failed: %ls", HResultToString(hr).c_str());
        return hr;
    }

    // Allow the Media Foundation encoder to use the device from its own threads.
    ComPtr<ID3D10Multithread> multithread;
    if (SUCCEEDED(device_.As(&multithread))) multithread->SetMultithreadProtected(TRUE);

    ComPtr<IDXGIDevice> dxgiDevice;
    RETURN_IF_FAILED(device_.As(&dxgiDevice));

    winrt::com_ptr<IInspectable> inspectable;
    RETURN_IF_FAILED(CreateDirect3D11DeviceFromDXGIDevice(dxgiDevice.Get(), inspectable.put()));
    rtDevice_ = inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
    return S_OK;
}

void D3DContext::Reset() {
    rtDevice_ = nullptr;
    context_.Reset();
    device_.Reset();
}

HRESULT FrameComposer::Initialize(ID3D11Device* device, ID3D11DeviceContext* context,
                                  UINT outWidth, UINT outHeight, UINT fps, bool bt709) {
    device_ = device;
    context_ = context;
    outWidth_ = outWidth & ~1u;
    outHeight_ = outHeight & ~1u;
    fps_ = fps ? fps : 60;
    bt709_ = bt709;
    if (outWidth_ < 16 || outHeight_ < 16) return E_INVALIDARG;

    RETURN_IF_FAILED(device_->QueryInterface(IID_PPV_ARGS(&videoDevice_)));
    RETURN_IF_FAILED(context_->QueryInterface(IID_PPV_ARGS(&videoContext_)));

    canvasIndex_ = 0;
    return S_OK;
}

void FrameComposer::Reset() {
    lastCanvas_.Reset();
    for (auto& canvas : canvases_) {
        canvas.view.Reset();
        canvas.texture.Reset();
    }
    processor_.Reset();
    enumerator_.Reset();
    videoContext_.Reset();
    videoDevice_.Reset();
    device_ = nullptr;
    context_ = nullptr;
    sourceWidth_ = sourceHeight_ = 0;
}

HRESULT FrameComposer::Rebuild(UINT sourceWidth, UINT sourceHeight) {
    processor_.Reset();
    enumerator_.Reset();
    lastCanvas_.Reset();

    D3D11_VIDEO_PROCESSOR_CONTENT_DESC desc{};
    desc.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    desc.InputWidth = sourceWidth;
    desc.InputHeight = sourceHeight;
    desc.OutputWidth = outWidth_;
    desc.OutputHeight = outHeight_;
    desc.Usage = D3D11_VIDEO_USAGE_OPTIMAL_SPEED;
    desc.InputFrameRate.Numerator = fps_;
    desc.InputFrameRate.Denominator = 1;
    desc.OutputFrameRate.Numerator = fps_;
    desc.OutputFrameRate.Denominator = 1;

    RETURN_IF_FAILED(videoDevice_->CreateVideoProcessorEnumerator(&desc, &enumerator_));
    RETURN_IF_FAILED(videoDevice_->CreateVideoProcessor(enumerator_.Get(), 0, &processor_));

    D3D11_TEXTURE2D_DESC td{};
    td.Width = outWidth_;
    td.Height = outHeight_;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_NV12;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;

    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ovd{};
    ovd.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
    ovd.Texture2D.MipSlice = 0;

    for (auto& canvas : canvases_) {
        canvas.view.Reset();
        canvas.texture.Reset();
        RETURN_IF_FAILED(device_->CreateTexture2D(&td, nullptr, &canvas.texture));
        RETURN_IF_FAILED(videoDevice_->CreateVideoProcessorOutputView(
            canvas.texture.Get(), enumerator_.Get(), &ovd, &canvas.view));
    }

    context_->Flush();

    // The captured texture is full-range BGRA (0-255) from Windows Graphics
    // Capture. Tell the processor that explicitly: RGB_Range 0 is full range,
    // 1 is studio range (16-235). The previous code passed 1 here, which made
    // the driver expand an already full-range image and clip highlights.
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE inputSpace{};
    inputSpace.Usage = 0;                                           // playback
    inputSpace.RGB_Range = 0;                                       // full (0-255)
    inputSpace.YCbCr_Matrix = bt709_ ? 1 : 0;                       // BT.709 / BT.601
    inputSpace.YCbCr_xvYCC = 0;                                     // conventional YCbCr
    inputSpace.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;

    // The NV12 canvas is written in studio range (16-235), which is what
    // H.264 players assume when the bitstream carries no range flag.
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE outputSpace = inputSpace;
    outputSpace.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;

    videoContext_->VideoProcessorSetOutputColorSpace(processor_.Get(), &outputSpace);
    videoContext_->VideoProcessorSetStreamColorSpace(processor_.Get(), 0, &inputSpace);
    videoContext_->VideoProcessorSetStreamFrameFormat(processor_.Get(), 0,
                                                      D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);

    // Fill the letterbox area with black.
    D3D11_VIDEO_COLOR black{};
    black.RGBA.R = 0.f;
    black.RGBA.G = 0.f;
    black.RGBA.B = 0.f;
    black.RGBA.A = 1.f;
    videoContext_->VideoProcessorSetOutputBackgroundColor(processor_.Get(), FALSE, &black);

    // Preserve aspect ratio, center, and clamp to even coordinates.
    UINT destW = outWidth_;
    UINT destH = outHeight_;
    if (sourceWidth > 0 && sourceHeight > 0) {
        double scale = std::min((double)outWidth_ / sourceWidth, (double)outHeight_ / sourceHeight);
        destW = (UINT)std::max(2.0, std::floor(sourceWidth * scale + 0.5)) & ~1u;
        destH = (UINT)std::max(2.0, std::floor(sourceHeight * scale + 0.5)) & ~1u;
        if (destW > outWidth_) destW = outWidth_;
        if (destH > outHeight_) destH = outHeight_;
    }
    RECT destRect{};
    destRect.left = (LONG)((outWidth_ - destW) / 2);
    destRect.top = (LONG)((outHeight_ - destH) / 2);
    destRect.right = destRect.left + (LONG)destW;
    destRect.bottom = destRect.top + (LONG)destH;
    videoContext_->VideoProcessorSetStreamDestRect(processor_.Get(), 0, TRUE, &destRect);

    RECT srcRect{0, 0, (LONG)sourceWidth, (LONG)sourceHeight};
    videoContext_->VideoProcessorSetStreamSourceRect(processor_.Get(), 0, TRUE, &srcRect);

    sourceWidth_ = sourceWidth;
    sourceHeight_ = sourceHeight;
    return S_OK;
}

ID3D11Texture2D* FrameComposer::Compose(ID3D11Texture2D* source, UINT sourceWidth,
                                        UINT sourceHeight) {
    if (!source || !device_ || !context_ || !videoDevice_) return nullptr;
    if (sourceWidth == 0 || sourceHeight == 0) return nullptr;

    if (sourceWidth != sourceWidth_ || sourceHeight != sourceHeight_) {
        HRESULT hr = Rebuild(sourceWidth, sourceHeight);
        if (FAILED(hr)) {
            LogLine(L"FrameComposer::Rebuild failed: %ls", HResultToString(hr).c_str());
            return nullptr;
        }
    }
    if (!processor_) return nullptr;

    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC ivd{};
    ivd.FourCC = 0;
    ivd.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
    ivd.Texture2D.MipSlice = 0;
    ivd.Texture2D.ArraySlice = 0;

    ComPtr<ID3D11VideoProcessorInputView> inputView;
    HRESULT hr = videoDevice_->CreateVideoProcessorInputView(source, enumerator_.Get(), &ivd,
                                                             &inputView);
    if (FAILED(hr)) {
        LogLine(L"CreateVideoProcessorInputView failed: %ls", HResultToString(hr).c_str());
        return nullptr;
    }

    int index = canvasIndex_;
    canvasIndex_ = (canvasIndex_ + 1) % _countof(canvases_);
    auto& canvas = canvases_[index];
    if (!canvas.texture || !canvas.view) return nullptr;

    D3D11_VIDEO_PROCESSOR_STREAM stream{};
    stream.Enable = TRUE;
    stream.pInputSurface = inputView.Get();

    hr = videoContext_->VideoProcessorBlt(processor_.Get(), canvas.view.Get(), 0, 1, &stream);
    if (FAILED(hr)) {
        LogLine(L"VideoProcessorBlt failed: %ls", HResultToString(hr).c_str());
        return nullptr;
    }
    lastCanvas_ = canvas.texture;
    return canvas.texture.Get();
}

} // namespace ec
