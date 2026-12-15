#include "scene.h"

#include "winlist.h"

#include <d3dcompiler.h>
#include <timeapi.h>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace ec {

namespace {

const char kShaderSource[] = R"(
cbuffer Params : register(b0) {
    float4 dest;
    float4 layer;   // x = opacity, y = key mode, z = tolerance, w = softness
    float4 keyColor;
};

struct VSOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

Texture2D sourceTexture : register(t0);
SamplerState sourceSampler : register(s0);

VSOut VSMain(uint id : SV_VertexID) {
    float2 p = float2(id & 1, id >> 1);
    VSOut o;
    o.pos = float4(dest.xy + p * dest.zw, 0.0, 1.0);
    o.uv = p;
    return o;
}

float4 PSMain(VSOut input) : SV_Target {
    float4 c = sourceTexture.Sample(sourceSampler, input.uv);

    // Windows Graphics Capture does not give reliable alpha (it is often zero
    // for windows and monitors alike), so the compositor never trusts it:
    // a layer is opaque unless chroma key removes its background.
    float alpha = layer.x;

    int mode = (int)layer.y;
    if (mode == 1) {
        float d = c.g - max(c.r, c.b);
        alpha *= saturate((d - layer.z) / layer.w);
    } else if (mode == 2) {
        float d = min(c.r, c.b) - c.g;
        alpha *= saturate((d - layer.z) / layer.w);
    } else if (mode == 3) {
        float d = c.b - max(c.r, c.g);
        alpha *= saturate((d - layer.z) / layer.w);
    }

    // Premultiplied output: the blend state uses ONE / INV_SRC_ALPHA.
    return float4(c.rgb * alpha, alpha);
}
)";

const float kKeySoftness = 0.14f;

} // namespace

// ---------------------------------------------------------------------------
// SceneComposer
// ---------------------------------------------------------------------------

HRESULT SceneComposer::Initialize(ID3D11Device* device, ID3D11DeviceContext* context,
                                  UINT outWidth, UINT outHeight) {
    Reset();
    if (!device || !context) return E_INVALIDARG;
    device_ = device;
    context_ = context;
    outWidth_ = outWidth & ~1u;
    outHeight_ = outHeight & ~1u;
    if (outWidth_ < 16 || outHeight_ < 16) return E_INVALIDARG;

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    ComPtr<ID3DBlob> errors;
    UINT flags = D3DCOMPILE_OPTIMIZATION_LEVEL3;
    HRESULT hr = D3DCompile(kShaderSource, sizeof(kShaderSource) - 1, "scene", nullptr, nullptr,
                            "VSMain", "vs_5_0", flags, 0, &vsBlob, &errors);
    if (FAILED(hr)) {
        LogLine(L"Scene shader (VS) compile failed: %ls", HResultToString(hr).c_str());
        if (errors) LogLine(L"%hs", (const char*)errors->GetBufferPointer());
        return hr;
    }
    errors.Reset();
    hr = D3DCompile(kShaderSource, sizeof(kShaderSource) - 1, "scene", nullptr, nullptr, "PSMain",
                    "ps_5_0", flags, 0, &psBlob, &errors);
    if (FAILED(hr)) {
        if (errors) LogLine(L"%hs", (const char*)errors->GetBufferPointer());
        return hr;
    }

    RETURN_IF_FAILED(device_->CreateVertexShader(vsBlob->GetBufferPointer(),
                                                 vsBlob->GetBufferSize(), nullptr, &vs_));
    RETURN_IF_FAILED(device_->CreatePixelShader(psBlob->GetBufferPointer(),
                                                psBlob->GetBufferSize(), nullptr, &ps_));

    D3D11_TEXTURE2D_DESC td{};
    td.Width = outWidth_;
    td.Height = outHeight_;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    RETURN_IF_FAILED(device_->CreateTexture2D(&td, nullptr, &canvas_));
    RETURN_IF_FAILED(device_->CreateRenderTargetView(canvas_.Get(), nullptr, &canvasView_));

    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof(Params);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    RETURN_IF_FAILED(device_->CreateBuffer(&bd, nullptr, &params_));

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    RETURN_IF_FAILED(device_->CreateSamplerState(&sd, &sampler_));

    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0].BlendEnable = TRUE;
    blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    RETURN_IF_FAILED(device_->CreateBlendState(&blend, &blend_));

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    RETURN_IF_FAILED(device_->CreateRasterizerState(&rd, &raster_));

    return S_OK;
}

void SceneComposer::Reset() {
    raster_.Reset();
    blend_.Reset();
    sampler_.Reset();
    params_.Reset();
    ps_.Reset();
    vs_.Reset();
    canvasView_.Reset();
    canvas_.Reset();
    device_ = nullptr;
    context_ = nullptr;
    outWidth_ = outHeight_ = 0;
}

void SceneComposer::Clear() {
    if (!context_ || !canvasView_) return;
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    context_->ClearRenderTargetView(canvasView_.Get(), black);
    context_->OMSetRenderTargets(1, canvasView_.GetAddressOf(), nullptr);
    D3D11_VIEWPORT vp{};
    vp.Width = (float)outWidth_;
    vp.Height = (float)outHeight_;
    vp.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &vp);
    context_->IASetInputLayout(nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context_->VSSetShader(vs_.Get(), nullptr, 0);
    context_->PSSetShader(ps_.Get(), nullptr, 0);
    context_->PSSetSamplers(0, 1, sampler_.GetAddressOf());
    context_->OMSetBlendState(blend_.Get(), nullptr, 0xFFFFFFFF);
    context_->RSSetState(raster_.Get());
    // The vertex shader reads the destination rectangle from the same cbuffer,
    // so it has to be bound for both stages (binding it only to the pixel stage
    // left `dest` at zero and collapsed every quad into nothing).
    ID3D11Buffer* cb = params_.Get();
    context_->VSSetConstantBuffers(0, 1, &cb);
    context_->PSSetConstantBuffers(0, 1, &cb);
}

void SceneComposer::DrawLayer(ID3D11Texture2D* source, const NormRect& rect, float opacity,
                              int key, float tolerance) {
    if (!source || !context_ || !params_) return;
    if (rect.w <= 0.0f || rect.h <= 0.0f || opacity <= 0.001f) return;

    D3D11_TEXTURE2D_DESC desc{};
    source->GetDesc(&desc);
    if (desc.Width == 0 || desc.Height == 0) return;

    float boxLeft = rect.x * (float)outWidth_;
    float boxTop = rect.y * (float)outHeight_;
    float boxWidth = rect.w * (float)outWidth_;
    float boxHeight = rect.h * (float)outHeight_;
    if (boxWidth < 2.0f || boxHeight < 2.0f) return;

    // Keep the source aspect ratio inside the box (no distortion).
    float scale = std::min(boxWidth / (float)desc.Width, boxHeight / (float)desc.Height);
    float drawWidth = std::max(2.0f, std::floor((float)desc.Width * scale + 0.5f));
    float drawHeight = std::max(2.0f, std::floor((float)desc.Height * scale + 0.5f));
    float left = std::floor(boxLeft + (boxWidth - drawWidth) * 0.5f + 0.5f);
    float top = std::floor(boxTop + (boxHeight - drawHeight) * 0.5f + 0.5f);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context_->Map(params_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        return;
    auto* p = static_cast<Params*>(mapped.pData);
    p->dest[0] = (left / (float)outWidth_) * 2.0f - 1.0f;
    p->dest[1] = 1.0f - (top / (float)outHeight_) * 2.0f;
    p->dest[2] = (drawWidth / (float)outWidth_) * 2.0f;
    p->dest[3] = -(drawHeight / (float)outHeight_) * 2.0f;
    p->opacity = std::clamp(opacity, 0.0f, 1.0f);
    p->keyMode = (float)key;
    p->tolerance = std::clamp(tolerance, 0.0f, 0.9f);
    p->softness = kKeySoftness;
    p->keyColor[0] = 0.0f;
    p->keyColor[1] = 1.0f;
    p->keyColor[2] = 0.0f;
    p->keyColor[3] = 1.0f;
    context_->Unmap(params_.Get(), 0);

    ComPtr<ID3D11ShaderResourceView> view;
    D3D11_SHADER_RESOURCE_VIEW_DESC svd{};
    svd.Format = desc.Format;
    svd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    svd.Texture2D.MipLevels = 1;
    if (FAILED(device_->CreateShaderResourceView(source, &svd, &view))) return;

    context_->PSSetShaderResources(0, 1, view.GetAddressOf());
    context_->Draw(4, 0);
    ID3D11ShaderResourceView* nullView = nullptr;
    context_->PSSetShaderResources(0, 1, &nullView);
}

// ---------------------------------------------------------------------------
// ScenePipeline
// ---------------------------------------------------------------------------

ScenePipeline::~ScenePipeline() { Stop(); }

void ScenePipeline::OnSourceFrame(Source* source, ID3D11Texture2D* texture, UINT width,
                                  UINT height, LONGLONG timestamp) {
    if (!source || !texture || width == 0 || height == 0) return;
    if (!prepared_.load() && !running_.load()) return;

    if (source->copyFps > 0) {
        uint64_t now = GetTickCount64();
        if (now - source->lastCopyMs < 1000u / source->copyFps) return;
        source->lastCopyMs = now;
    }

    std::lock_guard<std::mutex> contextLock(contextMutex_);
    std::lock_guard<std::mutex> lock(source->mutex);
    if (!prepared_.load() && !running_.load()) return;

    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    if (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM) desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;
    desc.MipLevels = 1;
    desc.ArraySize = 1;

    int write = (source->latest + 1) & 1;
    ComPtr<ID3D11Texture2D>& target = source->frames[write];
    bool recreate = !target;
    if (!recreate) {
        D3D11_TEXTURE2D_DESC existing{};
        target->GetDesc(&existing);
        recreate = existing.Width != desc.Width || existing.Height != desc.Height;
    }
    if (recreate) {
        target.Reset();
        if (FAILED(d3d_->Device()->CreateTexture2D(&desc, nullptr, &target))) return;
    }

    d3d_->Context()->CopyResource(target.Get(), texture);
    source->latest = write;
    source->width = width;
    source->height = height;
    source->lastTimestamp.store(timestamp);
    if (source->sequence.fetch_add(1) == 0) {
        LogLine(L"Scene source first frame: %s %ux%u", source->monitor ? L"monitor" : L"window",
                width, height);
    }
}

size_t ScenePipeline::FindSource(const SceneConfig& config, const SceneLayer& layer) const {
    (void)config;
    if (!layer.hwnd) return (size_t)-1;
    for (size_t i = 0; i < sources_.size(); ++i) {
        if (!sources_[i]->monitor && sources_[i]->hwnd == layer.hwnd) return i;
    }
    return (size_t)-1;
}

HRESULT ScenePipeline::Prepare(D3DContext& d3d, const SceneConfig& config, UINT maxWidth) {
    Stop();
    d3d_ = &d3d;
    copyToCpu_ = maxWidth > 0;
    {
        std::lock_guard<std::mutex> lock(configMutex_);
        config_ = config;
    }

    if (config.monitorBackground) {
        auto monitors = EnumerateMonitors();
        int index = std::clamp(config.monitorIndex, 0, (int)monitors.size() - 1);
        if (monitors.empty()) return E_INVALIDARG;
        SourceSpec spec;
        spec.monitor = true;
        spec.monitorHandle = monitors[index].monitor;
        spec.background = true;
        specs_.push_back(spec);
    } else {
        if (!config.hwndBackground || !IsWindow(config.hwndBackground)) return E_INVALIDARG;
        SourceSpec spec;
        spec.hwnd = config.hwndBackground;
        spec.background = true;
        specs_.push_back(spec);
    }

    for (const auto& layer : config.layers) {
        if (!layer.hwnd || !IsWindow(layer.hwnd)) continue;
        if (layer.hwnd == config.hwndBackground) continue;
        bool exists = false;
        for (const auto& spec : specs_) {
            if (!spec.monitor && spec.hwnd == layer.hwnd) {
                exists = true;
                break;
            }
        }
        if (exists) continue;
        SourceSpec spec;
        spec.hwnd = layer.hwnd;
        specs_.push_back(spec);
    }

    backgroundSource_ = 0;
    if (specs_.empty()) return E_INVALIDARG;

    HANDLE firstFrame = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!firstFrame) return E_OUTOFMEMORY;

    HRESULT result = S_OK;
    sources_.reserve(specs_.size());
    for (size_t i = 0; i < specs_.size(); ++i) {
        const SourceSpec& spec = specs_[i];
        auto source = std::make_unique<Source>();
        source->capture = std::make_unique<WindowCapture>();
        source->target.hwnd = spec.monitor ? nullptr : spec.hwnd;
        source->target.monitor = spec.monitor ? spec.monitorHandle : nullptr;
        source->hwnd = spec.hwnd;
        source->monitor = spec.monitor;
        source->copyFps = copyToCpu_ ? 24 : 0;
        Source* raw = source.get();
        bool isBackground = spec.background;

        HRESULT hr = source->capture->Prepare(
            d3d, source->target, isBackground,
            [this, raw, isBackground, firstFrame](ID3D11Texture2D* texture, UINT width,
                                                 UINT height, LONGLONG timestamp) {
                OnSourceFrame(raw, texture, width, height, timestamp);
                if (isBackground) SetEvent(firstFrame);
            },
            [this, raw, isBackground] {
                raw->closed = true;
                if (isBackground) {
                    backgroundClosed_ = true;
                    LogLine(L"Scene background closed");
                } else {
                    LogLine(L"Scene layer closed (hwnd=%p)", (void*)raw->target.hwnd);
                }
            });

        if (FAILED(hr)) {
            if (isBackground) {
                LogLine(L"Scene background capture failed: %ls", HResultToString(hr).c_str());
                result = hr;
                break;
            }
            // A layer that cannot be captured is skipped, the scene still works.
            LogLine(L"Scene layer capture failed (hwnd=%p): %ls", (void*)spec.hwnd,
                    HResultToString(hr).c_str());
            continue;
        }
        sources_.push_back(std::move(source));
    }

    if (SUCCEEDED(result)) {
        prepared_ = true;
        for (size_t i = 0; i < sources_.size(); ++i) {
            HRESULT hr = sources_[i]->capture->Begin();
            if (FAILED(hr)) {
                LogLine(L"Scene capture begin failed: %ls", HResultToString(hr).c_str());
                if (i == backgroundSource_) {
                    result = hr;
                    break;
                }
                sources_[i]->closed = true;
            }
        }
    }

    if (SUCCEEDED(result)) {
        DWORD wait = WaitForSingleObject(firstFrame, 2500);
        if (wait != WAIT_OBJECT_0) {
            LogLine(L"Scene: no background frame arrived in time");
            result = E_FAIL;
        }
    }
    CloseHandle(firstFrame);

    if (FAILED(result)) {
        Stop();
        return result;
    }

    Source* background = sources_[backgroundSource_].get();
    {
        std::lock_guard<std::mutex> lock(background->mutex);
        sourceWidth_ = background->width;
        sourceHeight_ = background->height;
    }
    if (sourceWidth_ < 16 || sourceHeight_ < 16) {
        LogLine(L"Scene background is too small (%ux%u)", sourceWidth_, sourceHeight_);
        Stop();
        return E_FAIL;
    }

    UINT outW = sourceWidth_;
    UINT outH = sourceHeight_;
    if (maxWidth > 0 && outW > maxWidth) {
        double scale = (double)maxWidth / (double)outW;
        outW = (UINT)std::max(16.0, std::floor(outW * scale + 0.5));
        outH = (UINT)std::max(16.0, std::floor(outH * scale + 0.5));
    }
    outWidth_ = outW & ~1u;
    outHeight_ = outH & ~1u;
    return S_OK;
}

HRESULT ScenePipeline::Begin(UINT fps, FrameSink sink) {
    if (!prepared_ || sources_.empty()) return E_UNEXPECTED;
    if (running_.load()) return S_FALSE;

    fps_ = fps ? fps : 60;
    sink_ = std::move(sink);

    HRESULT hr = composer_.Initialize(d3d_->Device(), d3d_->Context(), outWidth_, outHeight_);
    if (FAILED(hr)) return hr;

    if (!readback_ && copyToCpu_) {
        D3D11_TEXTURE2D_DESC td{};
        td.Width = outWidth_;
        td.Height = outHeight_;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_STAGING;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        hr = d3d_->Device()->CreateTexture2D(&td, nullptr, &readback_);
        if (FAILED(hr)) return hr;
    }

    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent_) return E_OUTOFMEMORY;
    timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                    TIMER_ALL_ACCESS);
    if (!timer_) {
        LogLine(L"High-resolution timer unavailable, falling back to the default one");
        timer_ = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        timeBeginPeriod(1);
    }

    running_ = true;
    pump_ = std::thread([this] { Pump(); });
    LogLine(L"Scene pipeline started: %ux%u @ %u fps, %zu source(s), preview=%d", outWidth_,
            outHeight_, fps_, sources_.size(), copyToCpu_ ? 1 : 0);
    return S_OK;
}

void ScenePipeline::Stop() {
    bool wasRunning = running_.exchange(false);
    if (stopEvent_) SetEvent(stopEvent_);
    if (pump_.joinable()) pump_.join();
    if (wasRunning) LogLine(L"Scene pipeline stopped");

    for (auto& source : sources_) {
        if (source->capture) source->capture->Stop();
    }
    sources_.clear();
    specs_.clear();
    backgroundSource_ = (size_t)-1;
    sink_ = nullptr;
    {
        std::lock_guard<std::mutex> lock(readbackMutex_);
        readbackBytes_.clear();
        readbackWidth_ = readbackHeight_ = 0;
    }
    readback_.Reset();
    composer_.Reset();
    if (stopEvent_) {
        CloseHandle(stopEvent_);
        stopEvent_ = nullptr;
    }
    if (timer_) {
        CloseHandle(timer_);
        timer_ = nullptr;
    }
    prepared_ = false;
    backgroundClosed_ = false;
    backgroundMissing_ = false;
    lastFrame_ = 0;
    outWidth_ = outHeight_ = 0;
    sourceWidth_ = sourceHeight_ = 0;
}

void ScenePipeline::UpdateConfig(const SceneConfig& config) {
    std::lock_guard<std::mutex> lock(configMutex_);
    config_ = config;
}

void ScenePipeline::ComposeAndDeliver(LONGLONG now100ns) {
    SceneConfig config;
    {
        std::lock_guard<std::mutex> lock(configMutex_);
        config = config_;
    }

    {
        std::lock_guard<std::mutex> contextLock(contextMutex_);
        std::vector<std::unique_lock<std::mutex>> locks;
        locks.reserve(sources_.size());
        for (auto& source : sources_) locks.emplace_back(source->mutex);

        composer_.Clear();
        if (backgroundSource_ < sources_.size()) {
            Source* background = sources_[backgroundSource_].get();
            if (background->latest >= 0 && !background->closed) {
                composer_.DrawLayer(background->frames[background->latest].Get(),
                                    NormRect{0.0f, 0.0f, 1.0f, 1.0f}, 1.0f, 0, 0.0f);
            }
        }
        for (const auto& layer : config.layers) {
            size_t index = FindSource(config, layer);
            if (index == (size_t)-1) continue;
            Source* source = sources_[index].get();
            if (source->latest < 0 || source->closed) continue;
            composer_.DrawLayer(source->frames[source->latest].Get(), layer.rect, layer.opacity,
                                layer.key, layer.tolerance);
        }
    }

    lastFrame_.store(now100ns);
    if (sink_) sink_(composer_, now100ns);
}

void ScenePipeline::Pump() {
    const LONGLONG period = 10000000LL / (LONGLONG)std::max<UINT>(fps_, 1);
    LONGLONG next = Now100ns();

    while (running_.load()) {
        LONGLONG now = Now100ns();
        LONGLONG wait = next - now;
        if (wait > 0) {
            LARGE_INTEGER due{};
            due.QuadPart = -wait;
            SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE);
            HANDLE handles[2] = {stopEvent_, timer_};
            DWORD result = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
            if (result != WAIT_OBJECT_0 + 1) break;
        }

        now = Now100ns();
        if (now - next > 5000000) next = now; // resynchronize after a long stall
        ComposeAndDeliver(now);

        next += period;
        if (next < now) next = now + period;
    }
    running_ = false;
}

bool ScenePipeline::Readback(std::vector<BYTE>* bytes, UINT* width, UINT* height) {
    if (!bytes || !copyToCpu_ || !readback_) return false;
    bool ok = false;
    {
        std::lock_guard<std::mutex> contextLock(contextMutex_);
        if (!composer_.Texture()) return false;
        d3d_->Context()->CopyResource(readback_.Get(), composer_.Texture());
        std::lock_guard<std::mutex> lock(readbackMutex_);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(d3d_->Context()->Map(readback_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
            size_t stride = (size_t)outWidth_ * 4;
            readbackBytes_.resize(stride * outHeight_);
            for (UINT y = 0; y < outHeight_; ++y) {
                memcpy(readbackBytes_.data() + y * stride,
                       (const BYTE*)mapped.pData + (size_t)y * mapped.RowPitch, stride);
            }
            d3d_->Context()->Unmap(readback_.Get(), 0);
            readbackWidth_ = outWidth_;
            readbackHeight_ = outHeight_;
            ok = true;
        }
    }
    if (ok) {
        std::lock_guard<std::mutex> lock(readbackMutex_);
        bytes->swap(readbackBytes_);
        readbackBytes_.clear();
        if (width) *width = readbackWidth_;
        if (height) *height = readbackHeight_;
    }
    return ok;
}

} // namespace ec
