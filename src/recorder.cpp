#include "recorder.h"

namespace ec {

namespace {
std::wstring ParentDirectory(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? std::wstring() : path.substr(0, pos);
}

// "...\name.mp4" -> "...\name.recording.mp4" (keeps the .mp4 extension so the
// Media Foundation sink writer still resolves the MP4 container).
std::wstring TempOutputPath(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash))
        return path + L".recording.mp4";
    return path.substr(0, dot) + L".recording.mp4";
}
} // namespace

Recorder::~Recorder() {
    Stop();
}

UINT Recorder::ComputeBitrate(UINT width, UINT height, UINT fps, Quality quality) {
    double bitsPerPixel = quality == Quality::High ? 0.11 : 0.065;
    double bps = (double)width * (double)height * (double)fps * bitsPerPixel;
    bps = std::clamp(bps, 3.0e6, 90.0e6);
    return (UINT)((bps + 50000.0) / 100000.0 * 100000.0);
}

HRESULT Recorder::Start(HWND notifyWnd, const RecordSettings& settings) {
    Stop();

    session_ = true;
    notifyWnd_ = notifyWnd;
    settings_ = settings;
    outputPath_ = settings.outputPath;
    tempPath_ = settings.live ? std::wstring() : TempOutputPath(outputPath_);
    lastError_.clear();
    targetClosed_ = false;
    failed_ = false;
    endNotified_ = false;
    recording_ = false;
    paused_ = false;
    audioActive_ = false;
    baseTs_ = 0;
    lastWrittenTs_ = 0;
    framesWritten_ = 0;
    framesDropped_ = 0;
    audioFrames_ = 0;
    startTick_ = 0;
    lastDurationMs_ = 0;
    pausedTotalMs_ = 0;
    pauseStartMs_ = 0;
    outputWidth_ = 0;
    outputHeight_ = 0;
    bitrate_ = 0;

    if (!settings_.live && outputPath_.empty()) {
        lastError_ = L"Chưa có đường dẫn lưu file.";
        session_ = false;
        return E_INVALIDARG;
    }
    if (!settings_.live) {
        std::wstring dir = ParentDirectory(outputPath_);
        if (!dir.empty()) EnsureDirectory(dir);
    }

    firstFrameEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!firstFrameEvent_) {
        lastError_ = L"Không tạo được sự kiện đồng bộ.";
        session_ = false;
        return E_OUTOFMEMORY;
    }

    HRESULT hr = d3d_.Initialize();
    if (FAILED(hr)) {
        lastError_ = L"Không khởi tạo được Direct3D 11.\n" + HResultToString(hr);
        Stop();
        return hr;
    }

    hr = settings_.sceneMode ? StartScene() : StartSingle();
    if (FAILED(hr)) {
        Stop();
        return hr;
    }

    if (settings_.audioEnabled) {
        hr = StartAudio();
        if (FAILED(hr)) {
            Stop();
            DiscardOutput();
            return hr;
        }
    }

    startTick_ = GetTickCount64();
    recording_ = true;
    const wchar_t* audioName =
        !settings_.audioEnabled ? L"none"
        : settings_.systemAudio ? (settings_.appAudioPids.empty() ? L"system" : L"both")
                                : L"app";
    LogLine(L"%ls started: %ux%u @ %u fps, %u bps, audio=%s%s (%zu sources), scene=%d, %ls=%ls",
            settings_.live ? L"Live stream" : L"Recording", outputWidth_.load(),
            outputHeight_.load(), settings_.fps, bitrate_.load(), audioName,
            settings_.mic ? L"+mic" : L"", (size_t)mixer_.ChannelCount(),
            settings_.sceneMode ? 1 : 0, settings_.live ? L"url" : L"path",
            settings_.live ? settings_.liveUrl.c_str() : outputPath_.c_str());
    return S_OK;
}

HRESULT Recorder::OpenSink(const EncoderConfig& config) {
    if (settings_.live) {
        HRESULT hr = live_.Open(d3d_.Device(), d3d_.Context(), config, settings_.liveUrl,
                                settings_.liveKey, settings_.liveReconnect);
        if (FAILED(hr)) {
            lastError_ = L"Không bắt đầu được phát trực tiếp.\n" + live_.LastError();
            return hr;
        }
        return S_OK;
    }

    HRESULT hr = writer_.Open(d3d_.Device(), tempPath_, config);
    if (FAILED(hr)) {
        lastError_ = L"Không tạo được file video (encoder H.264).\n" + HResultToString(hr);
        if (!EnsureDirectory(ParentDirectory(outputPath_))) {
            lastError_ +=
                L"\nKhông ghi được vào thư mục:\n" + ParentDirectory(outputPath_) +
                L"\nHãy chọn thư mục khác (ví dụ trong Documents). Nếu Windows Defender "
                L"“Controlled folder access” đang bật, hãy cho phép EasyCapture.";
        }
        return hr;
    }
    return S_OK;
}

HRESULT Recorder::StartSingle() {
    CaptureTarget target;
    target.hwnd = settings_.captureWindow ? settings_.hwnd : nullptr;
    target.monitor = settings_.captureWindow ? nullptr : settings_.monitor;

    HRESULT hr = capture_.Prepare(
        d3d_, target, true,
        [this](ID3D11Texture2D* texture, UINT width, UINT height, LONGLONG ts) {
            OnFrame(texture, width, height, ts);
        },
        [this] {
            targetClosed_ = true;
            Notify(WM_EC_CAPTURE_ENDED);
        });
    if (FAILED(hr)) {
        if (hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED)) {
            lastError_ = L"Máy này không hỗ trợ Windows Graphics Capture (cần Windows 10 1903 trở lên).";
        } else if (settings_.captureWindow && !IsWindow(settings_.hwnd)) {
            lastError_ = L"Cửa sổ đã chọn không còn tồn tại.";
        } else {
            lastError_ = L"Không mở được nguồn quay.\n" + HResultToString(hr);
        }
        return hr;
    }

    SIZE size = capture_.ContentSize();
    if (size.cx < 32 || size.cy < 32) {
        lastError_ = L"Vùng quay quá nhỏ (dưới 32×32).";
        return E_INVALIDARG;
    }

    outputWidth_ = (UINT)size.cx & ~1u;
    outputHeight_ = (UINT)size.cy & ~1u;
    if (outputWidth_ < 32 || outputHeight_ < 32) {
        lastError_ = L"Vùng quay quá nhỏ.";
        return E_INVALIDARG;
    }

    // SD uses BT.601, HD and up uses BT.709. This mirrors what players assume
    // when a file carries no explicit color information.
    const bool bt709 = outputHeight_ >= 720;

    hr = composer_.Initialize(d3d_.Device(), d3d_.Context(), outputWidth_, outputHeight_,
                              settings_.fps, bt709);
    if (FAILED(hr)) {
        lastError_ = L"Không khởi tạo được bộ xử lý hình ảnh (video processor).\n" +
                     HResultToString(hr);
        return hr;
    }

    bitrate_ = ComputeBitrate(outputWidth_, outputHeight_, settings_.fps, settings_.quality);

    EncoderConfig config{};
    config.width = outputWidth_;
    config.height = outputHeight_;
    config.fps = settings_.fps;
    config.bitrate = bitrate_;
    config.bt709 = bt709;
    config.audio = settings_.audioEnabled;
    config.sampleRate = kAudioSampleRate;
    config.channels = kAudioChannels;
    config.audioBitrate = 192000;

    hr = OpenSink(config);
    if (FAILED(hr)) return hr;

    hr = capture_.Begin();
    if (FAILED(hr)) {
        lastError_ = L"Không bắt đầu được quá trình quay.\n" + HResultToString(hr);
        return hr;
    }

    // Wait for the first frame so the video and audio timelines share a base.
    DWORD wait = WaitForSingleObject(firstFrameEvent_, 2500);
    if (wait != WAIT_OBJECT_0 || baseTs_.load() == 0) {
        lastError_ =
            L"Không nhận được hình ảnh từ nguồn quay.\n"
            L"Hãy chắc chắn cửa sổ không bị thu nhỏ và đang hiển thị nội dung, rồi thử lại.";
        return E_FAIL;
    }
    return S_OK;
}

HRESULT Recorder::StartScene() {
    if (settings_.scene.layers.size() > 8) {
        // More overlay windows than this is almost certainly a mistake and the
        // capture cost would hurt the game.
        settings_.scene.layers.resize(8);
    }

    HRESULT hr = scene_.Prepare(d3d_, settings_.scene, 0);
    if (FAILED(hr)) {
        if (hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED)) {
            lastError_ = L"Máy này không hỗ trợ Windows Graphics Capture (cần Windows 10 1903 trở lên).";
        } else if (settings_.scene.HasBackground()) {
            lastError_ = L"Không mở được cảnh quay.\nHãy kiểm tra lại nền và các cửa sổ trong cảnh."
                         L"\n" + HResultToString(hr);
        } else {
            lastError_ = L"Cảnh chưa có nền. Hãy chọn nền trong tab Cảnh.";
        }
        return hr;
    }

    outputWidth_ = scene_.OutputWidth();
    outputHeight_ = scene_.OutputHeight();
    if (outputWidth_ < 32 || outputHeight_ < 32) {
        lastError_ = L"Vùng quay quá nhỏ.";
        return E_INVALIDARG;
    }

    const bool bt709 = outputHeight_ >= 720;
    hr = composer_.Initialize(d3d_.Device(), d3d_.Context(), outputWidth_, outputHeight_,
                              settings_.fps, bt709);
    if (FAILED(hr)) {
        lastError_ = L"Không khởi tạo được bộ xử lý hình ảnh (video processor).\n" +
                     HResultToString(hr);
        return hr;
    }

    bitrate_ = ComputeBitrate(outputWidth_, outputHeight_, settings_.fps, settings_.quality);

    EncoderConfig config{};
    config.width = outputWidth_;
    config.height = outputHeight_;
    config.fps = settings_.fps;
    config.bitrate = bitrate_;
    config.bt709 = bt709;
    config.audio = settings_.audioEnabled;
    config.sampleRate = kAudioSampleRate;
    config.channels = kAudioChannels;
    config.audioBitrate = 192000;

    hr = OpenSink(config);
    if (FAILED(hr)) return hr;

    // The compositor runs on its own thread at the requested frame rate; the
    // first frame defines the shared video/audio time base.
    baseTs_ = Now100ns();
    hr = scene_.Begin(settings_.fps, [this](SceneComposer& composer, LONGLONG ts) {
        OnSceneFrame(composer, ts);
    });
    if (FAILED(hr)) {
        lastError_ = L"Không bắt đầu được quá trình quay.\n" + HResultToString(hr);
        return hr;
    }
    LogLine(L"Scene sources: %zu (background %ux%u)", settings_.scene.layers.size(),
            outputWidth_.load(), outputHeight_.load());
    return S_OK;
}

HRESULT Recorder::StartAudio() {
    std::vector<AudioMixer::Source> sources;
    if (settings_.systemAudio) sources.push_back(AudioMixer::Source{true, 0, false});
    if (settings_.mic) sources.push_back(AudioMixer::Source{false, 0, true});
    for (DWORD pid : settings_.appAudioPids) {
        sources.push_back(AudioMixer::Source{false, pid, false});
    }
    if (sources.empty()) {
        DWORD pid = settings_.processId;
        if (pid == 0 && settings_.captureWindow && settings_.hwnd)
            GetWindowThreadProcessId(settings_.hwnd, &pid);
        if (pid != 0) sources.push_back(AudioMixer::Source{false, pid, false});
    }
    if (sources.empty()) {
        lastError_ = L"Không có nguồn âm thanh nào được chọn.";
        return E_FAIL;
    }

    HRESULT hr = mixer_.Start(sources, [this](const BYTE* pcm, UINT32 frames) {
        OnMixedAudio(pcm, frames);
    });
    if (FAILED(hr)) {
        if (hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED)) {
            lastError_ =
                L"Windows này không hỗ trợ thu âm thanh riêng của ứng dụng.\n"
                L"Cần Windows 11 (hoặc Windows 10 build 20348 trở lên).\n"
                L"Bạn có thể chọn “Âm thanh hệ thống” hoặc “Không có âm thanh”.";
        } else if (hr == E_FAIL && settings_.appAudioPids.empty()) {
            lastError_ = L"Không xác định được tiến trình để thu âm thanh.";
        } else {
            lastError_ = (settings_.systemAudio ? L"Không thu được âm thanh hệ thống.\n"
                                                : L"Không thu được âm thanh của ứng dụng.\n") +
                         HResultToString(hr);
        }
        return hr;
    }

    // Hold the mixer until the pre-roll silence aligns its first sample with
    // the first video frame, otherwise the two timelines would overlap.
    mixer_.Pause();
    LONGLONG base = baseTs_.load();
    LONGLONG elapsed = Now100ns() - base;
    if (elapsed < 0) elapsed = 0;
    WriteSilence((UINT64)elapsed * kAudioSampleRate / 10000000ULL);
    audioActive_ = true;
    mixer_.Resume();
    return S_OK;
}

void Recorder::StopPipelines() {
    if (settings_.sceneMode) {
        scene_.Stop();
    } else {
        capture_.Stop();
    }
}

void Recorder::Stop() {
    if (!session_.exchange(false)) return;
    UINT64 stopStarted = GetTickCount64();
    LogLine(L"Stopping %ls (%llu frames, %llu bytes, paused %llu ms)...",
            settings_.live ? L"live stream" : L"recording",
            (unsigned long long)framesWritten_.load(),
            (unsigned long long)(settings_.live ? live_.Info().bytes : FileSize(tempPath_)),
            (unsigned long long)PausedMs());
    UINT64 elapsedMs = ElapsedMs();
    LONGLONG stopTs = Now100ns();
    LONGLONG pausedNs = Paused100ns();
    const bool hadFrames = framesWritten_.load() > 0;
    recording_ = false;
    paused_ = false;
    audioActive_ = false;

    mixer_.Stop();
    UINT64 afterAudio = GetTickCount64();
    StopPipelines();
    UINT64 afterCapture = GetTickCount64();

    // A static screen produces no new captured frames. Repeat the last frame at
    // stop time so the video covers the whole recording instead of ending early.
    if (baseTs_.load() != 0 && hadFrames && !failed_.load()) {
        UINT fps = settings_.fps ? settings_.fps : 60;
        LONGLONG interval = 10000000LL / (LONGLONG)fps;
        LONGLONG end = stopTs - baseTs_.load() - pausedNs;
        LONGLONG last = lastWrittenTs_.load();
        if (end > last + interval / 2 && composer_.LastCanvas()) {
            if (settings_.live) {
                live_.WriteVideo(composer_.LastCanvas(), end);
                framesWritten_++;
            } else {
                HRESULT hr =
                    writer_.WriteVideo(d3d_.Context(), composer_.LastCanvas(), end, interval);
                if (FAILED(hr)) {
                    LogLine(L"Final frame write failed: %ls", HResultToString(hr).c_str());
                } else {
                    framesWritten_++;
                }
            }
        }
    }
    baseTs_.store(0);

    HRESULT hrFinalize = S_OK;
    bool committed = false;
    if (settings_.live) {
        live_.Close();
    } else {
        hrFinalize = writer_.Close();
    }
    UINT64 afterFinalize = GetTickCount64();

    if (!settings_.live && !tempPath_.empty()) {
        if (hadFrames && SUCCEEDED(hrFinalize)) {
            if (MoveFileExW(tempPath_.c_str(), outputPath_.c_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                committed = true;
            } else {
                DWORD err = GetLastError();
                lastError_ = L"Không đổi được tên tệp video.\n" + HResultToString(HRESULT_FROM_WIN32(err));
                LogLine(L"MoveFileEx(%ls -> %ls) failed: err=%lu", tempPath_.c_str(),
                        outputPath_.c_str(), err);
            }
        }
        if (!committed) {
            if (hadFrames) {
                lastError_ = L"Video chưa được hoàn tất nên chưa lưu thành tệp .mp4.\n"
                             L"Phần dữ liệu còn lại nằm ở:\n" + tempPath_;
            }
            // Nothing useful to keep if the capture never produced a frame.
            if (!hadFrames) DeleteFileW(tempPath_.c_str());
        }
    }
    tempPath_.clear();

    composer_.Reset();
    d3d_.Reset();

    if (firstFrameEvent_) {
        CloseHandle(firstFrameEvent_);
        firstFrameEvent_ = nullptr;
    }
    startTick_ = 0;
    pausedTotalMs_ = 0;
    pauseStartMs_ = 0;
    lastDurationMs_ = elapsedMs;

    if (!outputPath_.empty() || settings_.live) {
        LogLine(L"%ls stopped: %llu frames, %llu dropped, audio ms=%llu, capture ms=%llu, "
                L"finalize ms=%llu, total ms=%llu, saved=%d, %ls=%ls",
                settings_.live ? L"Live stream" : L"Recording",
                (unsigned long long)framesWritten_.load(),
                (unsigned long long)framesDropped_.load(),
                (unsigned long long)(afterAudio - stopStarted),
                (unsigned long long)(afterCapture - afterAudio),
                (unsigned long long)(afterFinalize - afterCapture),
                (unsigned long long)(GetTickCount64() - stopStarted), committed ? 1 : 0,
                settings_.live ? L"url" : L"path",
                settings_.live ? settings_.liveUrl.c_str() : outputPath_.c_str());
    }
}

void Recorder::DiscardOutput() {
    if (!tempPath_.empty()) DeleteFileW(tempPath_.c_str());
    tempPath_.clear();
}

void Recorder::Pause() {
    if (!recording_.load()) return;
    // Set the start stamp before flipping `paused_` so a concurrent ElapsedMs()
    // never sees "paused with no start time".
    if (pauseStartMs_.exchange(GetTickCount64()) != 0) return;
    paused_.store(true);
    mixer_.Pause();
    LogLine(L"Recording paused");
}

void Recorder::Resume() {
    UINT64 start = pauseStartMs_.exchange(0);
    if (start == 0) return;
    UINT64 now = GetTickCount64();
    UINT64 delta = now > start ? now - start : 0;
    pausedTotalMs_.fetch_add(delta);
    // Timestamps are derived from the wall clock minus the paused time, so the
    // video and audio timelines stay contiguous across the pause.
    paused_.store(false);
    mixer_.Resume();
    LogLine(L"Recording resumed (paused %llu ms)", (unsigned long long)delta);
}

UINT64 Recorder::PausedMs() const {
    UINT64 total = pausedTotalMs_.load();
    UINT64 start = pauseStartMs_.load();
    if (start != 0) {
        UINT64 now = GetTickCount64();
        if (now > start) total += now - start;
    }
    return total;
}

LONGLONG Recorder::Paused100ns() const {
    return (LONGLONG)PausedMs() * 10000LL;
}

void Recorder::UpdateScene(const SceneConfig& scene) {
    if (!settings_.sceneMode) return;
    settings_.scene = scene;
    if (scene_.IsRunning()) scene_.UpdateConfig(scene);
}

void Recorder::OnFrame(ID3D11Texture2D* texture, UINT width, UINT height, LONGLONG timestamp100ns) {
    if (failed_.load() || paused_.load() || !SinkOpen()) return;

    LONGLONG base = baseTs_.load(std::memory_order_acquire);
    if (base == 0) {
        baseTs_.store(timestamp100ns, std::memory_order_release);
        base = timestamp100ns;
        if (firstFrameEvent_) SetEvent(firstFrameEvent_);
    }

    LONGLONG relative = timestamp100ns - base - Paused100ns();
    if (relative < 0) return;

    UINT fps = settings_.fps ? settings_.fps : 60;
    LONGLONG interval = 10000000LL / (LONGLONG)fps;
    if (framesWritten_.load() > 0) {
        LONGLONG last = lastWrittenTs_.load(std::memory_order_relaxed);
        if (relative - last < interval - interval / 7) {
            framesDropped_++;
            return;
        }
    }

    ID3D11Texture2D* canvas = composer_.Compose(texture, width, height);
    if (!canvas) {
        framesDropped_++;
        return;
    }
    WriteFrame(canvas, relative);
}

void Recorder::OnSceneFrame(SceneComposer& scene, LONGLONG timestamp100ns) {
    if (failed_.load() || !SinkOpen()) return;

    if (paused_.load()) {
        // Keep the first frame of the scene cached for the resume point.
        composer_.Compose(scene.Texture(), scene.OutputWidth(), scene.OutputHeight());
        return;
    }

    LONGLONG base = baseTs_.load(std::memory_order_acquire);
    if (base == 0) {
        baseTs_.store(timestamp100ns, std::memory_order_release);
        base = timestamp100ns;
        if (firstFrameEvent_) SetEvent(firstFrameEvent_);
    }

    LONGLONG relative = timestamp100ns - base - Paused100ns();
    if (relative < 0) return;

    ID3D11Texture2D* canvas = composer_.Compose(scene.Texture(), scene.OutputWidth(),
                                                scene.OutputHeight());
    if (!canvas) {
        framesDropped_++;
        return;
    }
    WriteFrame(canvas, relative);

    if (scene_.BackgroundClosed() && !endNotified_.exchange(true)) {
        targetClosed_ = true;
        Notify(WM_EC_CAPTURE_ENDED);
    }
}

void Recorder::WriteFrame(ID3D11Texture2D* canvas, LONGLONG relative) {
    UINT fps = settings_.fps ? settings_.fps : 60;
    LONGLONG interval = 10000000LL / (LONGLONG)fps;
    if (settings_.live) {
        if (live_.Failed()) {
            failed_ = true;
            lastError_ = live_.LastError();
            LogLine(L"Live stream failed: %ls", lastError_.c_str());
            Notify(WM_EC_CAPTURE_ERROR);
            return;
        }
        live_.WriteVideo(canvas, relative);
        lastWrittenTs_.store(relative, std::memory_order_relaxed);
        framesWritten_++;
        return;
    }
    HRESULT hr = writer_.WriteVideo(d3d_.Context(), canvas, relative, interval);
    if (FAILED(hr)) {
        LogLine(L"WriteVideo failed: %ls", HResultToString(hr).c_str());
        failed_ = true;
        lastError_ = L"Lỗi khi ghi video (có thể do hết dung lượng hoặc encoder bị dừng).\n" +
                     HResultToString(hr);
        Notify(WM_EC_CAPTURE_ERROR);
        return;
    }
    lastWrittenTs_.store(relative, std::memory_order_relaxed);
    framesWritten_++;
}

HRESULT Recorder::WriteAudioSink(const BYTE* pcm, UINT32 frames, LONGLONG timestamp) {
    if (settings_.live) {
        live_.WriteAudio(pcm, frames, timestamp);
        return S_OK;
    }
    return writer_.WriteAudio(pcm, frames, timestamp);
}

LONGLONG Recorder::AudioTimestamp() const {
    return (LONGLONG)(audioFrames_.load() * 10000000ULL / kAudioSampleRate);
}

void Recorder::WriteSilence(UINT64 frames) {
    if (frames == 0 || failed_.load()) return;
    static const BYTE zeros[kAudioSampleRate * 4] = {};
    const UINT64 chunkMax = kAudioSampleRate / 4; // 250 ms
    std::lock_guard<std::mutex> lock(audioMutex_);
    while (frames > 0) {
        UINT32 chunk = (UINT32)std::min<UINT64>(frames, chunkMax);
        HRESULT hr = WriteAudioSink(zeros, chunk, AudioTimestamp());
        if (FAILED(hr)) {
            LogLine(L"WriteSilence failed: %ls", HResultToString(hr).c_str());
            failed_ = true;
            lastError_ = L"Lỗi khi ghi âm thanh.\n" + HResultToString(hr);
            Notify(WM_EC_CAPTURE_ERROR);
            return;
        }
        audioFrames_ += chunk;
        frames -= chunk;
    }
}

void Recorder::OnMixedAudio(const BYTE* pcm, UINT32 frames) {
    if (!audioActive_.load() || paused_.load() || failed_.load() || frames == 0) return;
    std::lock_guard<std::mutex> lock(audioMutex_);
    if (!audioActive_.load() || paused_.load() || failed_.load()) return;
    HRESULT hr = WriteAudioSink(pcm, frames, AudioTimestamp());
    if (FAILED(hr)) {
        LogLine(L"WriteAudio failed: %ls", HResultToString(hr).c_str());
        failed_ = true;
        lastError_ = L"Lỗi khi ghi âm thanh.\n" + HResultToString(hr);
        Notify(WM_EC_CAPTURE_ERROR);
        return;
    }
    audioFrames_ += frames;
}

void Recorder::Notify(UINT message) {
    if (notifyWnd_) PostMessageW(notifyWnd_, message, 0, 0);
}

UINT64 Recorder::ElapsedMs() const {
    UINT64 tick = startTick_.load();
    if (!recording_.load() || tick == 0) return lastDurationMs_.load();
    UINT64 now = GetTickCount64();
    UINT64 elapsed = now > tick ? now - tick : 0;
    UINT64 paused = PausedMs();
    return elapsed > paused ? elapsed - paused : 0;
}

UINT64 Recorder::FileBytes() const {
    if (settings_.live) return live_.Info().bytes;
    return FileSize(tempPath_.empty() ? outputPath_ : tempPath_);
}

} // namespace ec
