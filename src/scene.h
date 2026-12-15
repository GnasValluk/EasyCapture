#pragma once

#include "common.h"
#include "d3d.h"
#include "wgc.h"

#include <d3d11.h>

namespace ec {

// A layer rectangle is normalized to the output canvas: (0,0) is the top-left
// corner and (1,1) the bottom-right one, so a scene keeps its layout when the
// recording resolution changes.
struct NormRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 1.0f;
    float h = 1.0f;
};

// Chroma key presets: 0 = off, 1 = green, 2 = magenta, 3 = blue.
enum class KeyColor {
    None = 0,
    Green = 1,
    Magenta = 2,
    Blue = 3,
};

struct SceneLayer {
    HWND hwnd = nullptr;
    DWORD pid = 0;
    std::wstring process;
    std::wstring title;
    NormRect rect{0.66f, 0.50f, 0.30f, 0.46f};
    float aspect = 16.0f / 9.0f;  // source width / height, keeps the editor honest
    float opacity = 1.0f;
    int key = 0;
    float tolerance = 0.30f;
    bool audio = true;
};

struct SceneConfig {
    bool monitorBackground = true;
    int monitorIndex = 0;
    HWND hwndBackground = nullptr;
    std::wstring backgroundName;
    std::vector<SceneLayer> layers;

    bool HasBackground() const {
        return monitorBackground || (hwndBackground && IsWindow(hwndBackground));
    }
};

// GPU compositor: draws a background and alpha-blended layers (position, scale,
// opacity, chroma key) into a fixed BGRA canvas with a tiny shader. The canvas
// keeps the output format the rest of the pipeline expects (NV12 conversion is
// done by FrameComposer).
class SceneComposer {
public:
    HRESULT Initialize(ID3D11Device* device, ID3D11DeviceContext* context, UINT outWidth,
                       UINT outHeight);
    void Reset();

    ID3D11Texture2D* Texture() const { return canvas_.Get(); }
    UINT OutputWidth() const { return outWidth_; }
    UINT OutputHeight() const { return outHeight_; }

    // Clears the canvas to opaque black.
    void Clear();

    // Draws `source` inside `rect` (normalized), preserving its aspect ratio.
    // `opacity` is 0..1 and `key`/`tolerance` select the chroma key.
    void DrawLayer(ID3D11Texture2D* source, const NormRect& rect, float opacity, int key,
                   float tolerance);

private:
    struct Params {
        float dest[4];
        float opacity;
        float keyMode;
        float tolerance;
        float softness;
        float keyColor[4];
    };

    ID3D11Device* device_ = nullptr;
    ID3D11DeviceContext* context_ = nullptr;
    UINT outWidth_ = 0;
    UINT outHeight_ = 0;

    ComPtr<ID3D11Texture2D> canvas_;
    ComPtr<ID3D11RenderTargetView> canvasView_;
    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> ps_;
    ComPtr<ID3D11Buffer> params_;
    ComPtr<ID3D11SamplerState> sampler_;
    ComPtr<ID3D11BlendState> blend_;
    ComPtr<ID3D11RasterizerState> raster_;
};

// Captures a set of Windows (plus an optional monitor background), composes
// them at a steady cadence on a worker thread and handes each frame to a sink.
// The sink runs on the compositor thread, so it may block for a few
// milliseconds (encode, readback) without stalling the capture callbacks.
class ScenePipeline {
public:
    using FrameSink = std::function<void(SceneComposer& composer, LONGLONG timestamp100ns)>;

    ScenePipeline() = default;
    ~ScenePipeline();

    ScenePipeline(const ScenePipeline&) = delete;
    ScenePipeline& operator=(const ScenePipeline&) = delete;

    // Creates the capture sessions and waits (briefly) for the first frame of
    // the background. `maxWidth` scales the canvas down for the live preview;
    // 0 keeps the native background resolution.
    HRESULT Prepare(D3DContext& d3d, const SceneConfig& config, UINT maxWidth);
    HRESULT Begin(UINT fps, FrameSink sink);
    void Stop();

    // Live layout updates (move/resize/opacity/key/audio flags). The capture
    // set itself cannot change while the pipeline runs.
    void UpdateConfig(const SceneConfig& config);

    bool IsRunning() const { return running_.load(); }
    bool BackgroundClosed() const { return backgroundClosed_.load(); }
    bool BackgroundMissing() const { return backgroundMissing_; }
    bool PreviewMode() const { return copyToCpu_; }

    UINT OutputWidth() const { return outWidth_; }
    UINT OutputHeight() const { return outHeight_; }
    UINT SourceWidth() const { return sourceWidth_; }
    UINT SourceHeight() const { return sourceHeight_; }
    LONGLONG LastFrame100ns() const { return lastFrame_.load(); }

    // Copies the most recent composed frame into `bytes` (BGRA, top-down).
    // Only meaningful when the pipeline was prepared with a maxWidth (preview).
    bool Readback(std::vector<BYTE>* bytes, UINT* width, UINT* height);

private:
    struct Source {
        CaptureTarget target;
        HWND hwnd = nullptr;
        bool monitor = false;
        std::unique_ptr<WindowCapture> capture;
        std::mutex mutex;
        ComPtr<ID3D11Texture2D> frames[2];
        int latest = -1;
        UINT width = 0;
        UINT height = 0;
        std::atomic<uint64_t> sequence{0};
        std::atomic<bool> closed{false};
        std::atomic<LONGLONG> lastTimestamp{0};
        UINT copyFps = 0;
        uint64_t lastCopyMs = 0;
    };

    struct SourceSpec {
        bool monitor = false;
        HMONITOR monitorHandle = nullptr;
        HWND hwnd = nullptr;
        bool background = false;
    };

    void ComposeAndDeliver(LONGLONG now100ns);
    void Pump();
    size_t FindSource(const SceneConfig& config, const SceneLayer& layer) const;
    void OnSourceFrame(Source* source, ID3D11Texture2D* texture, UINT width, UINT height,
                       LONGLONG timestamp);

    D3DContext* d3d_ = nullptr;
    SceneComposer composer_;
    std::vector<std::unique_ptr<Source>> sources_;
    std::vector<SourceSpec> specs_;
    size_t backgroundSource_ = (size_t)-1;

    mutable std::mutex configMutex_;
    SceneConfig config_;

    UINT outWidth_ = 0;
    UINT outHeight_ = 0;
    UINT sourceWidth_ = 0;
    UINT sourceHeight_ = 0;
    UINT fps_ = 60;

    FrameSink sink_;
    std::thread pump_;
    HANDLE stopEvent_ = nullptr;
    HANDLE timer_ = nullptr;
    std::atomic<bool> running_{false};
    std::atomic<bool> prepared_{false};
    std::atomic<bool> backgroundClosed_{false};
    std::atomic<LONGLONG> lastFrame_{0};
    bool backgroundMissing_ = false;

    // Serializes every immediate-context call: capture callbacks copy textures
    // while the pump composes and converts. D3D11 requires the application to
    // guard a context shared by several threads.
    std::mutex contextMutex_;

    ComPtr<ID3D11Texture2D> readback_;
    std::mutex readbackMutex_;
    std::vector<BYTE> readbackBytes_;
    UINT readbackWidth_ = 0;
    UINT readbackHeight_ = 0;
    bool copyToCpu_ = false;
};

} // namespace ec
