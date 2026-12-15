#pragma once

#include "audio.h"
#include "common.h"
#include "d3d.h"
#include "live.h"
#include "mfwriter.h"
#include "scene.h"
#include "wgc.h"

namespace ec {

enum class Quality {
    Standard,
    High,
};

struct RecordSettings {
    bool captureWindow = true;
    HWND hwnd = nullptr;
    HMONITOR monitor = nullptr;
    DWORD processId = 0;
    bool audioEnabled = true;
    bool systemAudio = false;
    // Mixes the default microphone into the recording/stream.
    bool mic = false;
    // Explicit list of processes whose audio is mixed in. Empty keeps the
    // legacy behaviour (audio of the captured window).
    std::vector<DWORD> appAudioPids;
    UINT fps = 60;
    Quality quality = Quality::High;
    std::wstring outputPath;

    // Live streaming: when `live` is true the composed frames and mixed audio
    // go to an RTMP server instead of an MP4 file. outputPath is unused.
    bool live = false;
    bool liveReconnect = true;
    std::wstring liveUrl;
    std::wstring liveKey;

    // Custom scene: a monitor or window background plus overlay windows.
    bool sceneMode = false;
    SceneConfig scene;
};

constexpr UINT WM_EC_CAPTURE_ENDED = WM_APP + 11;
constexpr UINT WM_EC_CAPTURE_ERROR = WM_APP + 12;

class Recorder {
public:
    Recorder() = default;
    ~Recorder();

    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    HRESULT Start(HWND notifyWnd, const RecordSettings& settings);
    void Stop();
    void Pause();
    void Resume();

    // Applies live layout changes (scene mode only).
    void UpdateScene(const SceneConfig& scene);

    bool IsRecording() const { return recording_; }
    bool IsPaused() const { return paused_; }
    bool IsScene() const { return settings_.sceneMode; }
    bool IsLive() const { return settings_.live; }
    LiveInfo LiveStatus() const { return live_.Info(); }
    UINT64 PausedMs() const;
    bool TargetClosed() const { return targetClosed_; }
    const std::wstring& LastError() const { return lastError_; }
    const std::wstring& OutputPath() const { return outputPath_; }

    UINT64 ElapsedMs() const;
    UINT64 LastDurationMs() const { return lastDurationMs_; }
    UINT64 FileBytes() const;
    UINT64 FramesWritten() const { return framesWritten_; }
    UINT64 FramesDropped() const { return framesDropped_; }
    UINT OutputWidth() const { return outputWidth_; }
    UINT OutputHeight() const { return outputHeight_; }
    UINT Bitrate() const { return bitrate_; }

    static UINT ComputeBitrate(UINT width, UINT height, UINT fps, Quality quality);

private:
    HRESULT StartSingle();
    HRESULT StartScene();
    HRESULT StartAudio();
    void OnFrame(ID3D11Texture2D* texture, UINT width, UINT height, LONGLONG timestamp100ns);
    void OnSceneFrame(SceneComposer& scene, LONGLONG timestamp100ns);
    void WriteFrame(ID3D11Texture2D* canvas, LONGLONG timestamp100ns);
    void OnMixedAudio(const BYTE* pcm, UINT32 frames);
    void WriteSilence(UINT64 frames);
    HRESULT OpenSink(const EncoderConfig& config);
    bool SinkOpen() const { return settings_.live ? live_.IsOpen() : writer_.IsOpen(); }
    HRESULT WriteAudioSink(const BYTE* pcm, UINT32 frames, LONGLONG timestamp);
    LONGLONG AudioTimestamp() const;
    LONGLONG Paused100ns() const;
    void Fail(const std::wstring& message);
    void Notify(UINT message);
    void DiscardOutput();
    void StopPipelines();

    D3DContext d3d_;
    FrameComposer composer_;
    WindowCapture capture_;
    ScenePipeline scene_;
    AudioMixer mixer_;
    MediaWriter writer_;
    LiveStreamer live_;

    RecordSettings settings_{};
    HWND notifyWnd_ = nullptr;
    std::wstring outputPath_;
    // The muxer writes here and the file is renamed to outputPath_ only after
    // Finalize() succeeded, so an interrupted save never leaves a ".mp4" that
    // looks complete but cannot be played.
    std::wstring tempPath_;
    std::wstring lastError_;

    HANDLE firstFrameEvent_ = nullptr;

    std::atomic<bool> recording_{false};
    std::atomic<bool> session_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> audioActive_{false};
    std::atomic<bool> targetClosed_{false};
    std::atomic<bool> failed_{false};
    std::atomic<bool> endNotified_{false};
    std::atomic<LONGLONG> baseTs_{0};
    std::atomic<LONGLONG> lastWrittenTs_{0};
    std::atomic<UINT64> framesWritten_{0};
    std::atomic<UINT64> framesDropped_{0};
    std::atomic<UINT64> audioFrames_{0};
    std::atomic<UINT64> startTick_{0};
    std::atomic<UINT64> lastDurationMs_{0};
    std::atomic<UINT64> pausedTotalMs_{0};
    std::atomic<UINT64> pauseStartMs_{0};
    std::atomic<UINT> outputWidth_{0};
    std::atomic<UINT> outputHeight_{0};
    std::atomic<UINT> bitrate_{0};
    std::mutex audioMutex_;
};

} // namespace ec
