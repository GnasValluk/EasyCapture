#pragma once

#include "common.h"

#include <d3d11.h>
#include <dxgi1_6.h>

namespace ec {

class D3DContext {
public:
    HRESULT Initialize();

    ID3D11Device* Device() const { return device_.Get(); }
    ID3D11DeviceContext* Context() const { return context_.Get(); }
    const winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice& RtDevice() const {
        return rtDevice_;
    }
    void Reset();

private:
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice rtDevice_{nullptr};
};

// Fits the incoming (possibly resizing) capture texture into a fixed-size
// output canvas using the GPU video processor. Aspect ratio is preserved and
// the remaining area is filled with black.
class FrameComposer {
public:
    HRESULT Initialize(ID3D11Device* device, ID3D11DeviceContext* context, UINT outWidth,
                       UINT outHeight, UINT fps, bool bt709);
    void Reset();

    ID3D11Texture2D* Compose(ID3D11Texture2D* source, UINT sourceWidth, UINT sourceHeight);

    // The canvas produced by the most recent successful Compose call.
    ID3D11Texture2D* LastCanvas() const { return lastCanvas_.Get(); }

    UINT OutputWidth() const { return outWidth_; }
    UINT OutputHeight() const { return outHeight_; }

private:
    HRESULT Rebuild(UINT sourceWidth, UINT sourceHeight);

    ID3D11Device* device_ = nullptr;
    ID3D11DeviceContext* context_ = nullptr;
    ComPtr<ID3D11VideoDevice> videoDevice_;
    ComPtr<ID3D11VideoContext> videoContext_;
    ComPtr<ID3D11VideoProcessorEnumerator> enumerator_;
    ComPtr<ID3D11VideoProcessor> processor_;

    struct Canvas {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11VideoProcessorOutputView> view;
    };
    Canvas canvases_[3];
    int canvasIndex_ = 0;
    ComPtr<ID3D11Texture2D> lastCanvas_;

    UINT outWidth_ = 0;
    UINT outHeight_ = 0;
    UINT fps_ = 60;
    bool bt709_ = true;
    UINT sourceWidth_ = 0;
    UINT sourceHeight_ = 0;
};

} // namespace ec
