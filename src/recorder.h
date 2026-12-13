#pragma once

#include "audio.h"
#include "common.h"
#include "d3d.h"
#include "mfwriter.h"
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
    UINT fps = 60;
    Quality quality = Quality::High;
    std::wstring outputPath;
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

    bool IsRecording() const { return recording_; }
    bool IsPaused() const { return paused_; }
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
    void OnFrame(ID3D11Texture2D* texture, UINT width, UINT height, LONGLONG timestamp100ns);
    void OnAudio(const BYTE* data, UINT32 frames);
    void OnAudioTick(LONGLONG now100ns);
    void WriteSilence(UINT64 frames);
    LONGLONG AudioTimestamp() const;
    LONGLONG Paused100ns() const;
    void Fail(const std::wstring& message);
    void Notify(UINT message);

    D3DContext d3d_;
    FrameComposer composer_;
    WindowCapture capture_;
    LoopbackAudio audio_;
    MediaWriter writer_;

    RecordSettings settings_{};
    HWND notifyWnd_ = nullptr;
    std::wstring outputPath_;
    std::wstring lastError_;

    HANDLE firstFrameEvent_ = nullptr;

    std::atomic<bool> recording_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> audioActive_{false};
    std::atomic<bool> targetClosed_{false};
    std::atomic<bool> failed_{false};
    std::atomic<LONGLONG> baseTs_{0};
    std::atomic<LONGLONG> lastWrittenTs_{0};
    std::atomic<UINT64> framesWritten_{0};
    std::atomic<UINT64> framesDropped_{0};
    std::atomic<UINT64> audioFrames_{0};
    std::atomic<UINT64> startTick_{0};
    std::atomic<UINT64> lastDurationMs_{0};
    std::atomic<UINT64> pausedTotalMs_{0};
    std::atomic<UINT64> pauseStartMs_{0};
    std::atomic<LONGLONG> audioWallBase_{0};
    std::atomic<UINT> outputWidth_{0};
    std::atomic<UINT> outputHeight_{0};
    std::atomic<UINT> bitrate_{0};
};

} // namespace ec
