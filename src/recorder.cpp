#include "recorder.h"

namespace ec {

namespace {
std::wstring ParentDirectory(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? std::wstring() : path.substr(0, pos);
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

    notifyWnd_ = notifyWnd;
    settings_ = settings;
    outputPath_ = settings.outputPath;
    lastError_.clear();
    targetClosed_ = false;
    failed_ = false;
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

    if (outputPath_.empty()) {
        lastError_ = L"Chưa có đường dẫn lưu file.";
        return E_INVALIDARG;
    }
    std::wstring dir = ParentDirectory(outputPath_);
    if (!dir.empty()) EnsureDirectory(dir);

    firstFrameEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!firstFrameEvent_) {
        lastError_ = L"Không tạo được sự kiện đồng bộ.";
        return E_OUTOFMEMORY;
    }

    HRESULT hr = d3d_.Initialize();
    if (FAILED(hr)) {
        lastError_ = L"Không khởi tạo được Direct3D 11.\n" + HResultToString(hr);
        Stop();
        return hr;
    }

    CaptureTarget target;
    target.hwnd = settings_.captureWindow ? settings_.hwnd : nullptr;
    target.monitor = settings_.captureWindow ? nullptr : settings_.monitor;

    hr = capture_.Prepare(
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
        Stop();
        DeleteFileW(outputPath_.c_str());
        return hr;
    }

    SIZE size = capture_.ContentSize();
    if (size.cx < 32 || size.cy < 32) {
        lastError_ = L"Vùng quay quá nhỏ (dưới 32×32).";
        Stop();
        DeleteFileW(outputPath_.c_str());
        return E_INVALIDARG;
    }

    outputWidth_ = (UINT)size.cx & ~1u;
    outputHeight_ = (UINT)size.cy & ~1u;
    if (outputWidth_ < 32 || outputHeight_ < 32) {
        lastError_ = L"Vùng quay quá nhỏ.";
        Stop();
        DeleteFileW(outputPath_.c_str());
        return E_INVALIDARG;
    }

    hr = composer_.Initialize(d3d_.Device(), d3d_.Context(), outputWidth_, outputHeight_,
                              settings_.fps);
    if (FAILED(hr)) {
        lastError_ = L"Không khởi tạo được bộ xử lý hình ảnh (video processor).\n" +
                     HResultToString(hr);
        Stop();
        DeleteFileW(outputPath_.c_str());
        return hr;
    }

    bitrate_ = ComputeBitrate(outputWidth_, outputHeight_, settings_.fps, settings_.quality);

    EncoderConfig config{};
    config.width = outputWidth_;
    config.height = outputHeight_;
    config.fps = settings_.fps;
    config.bitrate = bitrate_;
    config.audio = settings_.audioEnabled;
    config.sampleRate = kAudioSampleRate;
    config.channels = kAudioChannels;
    config.audioBitrate = 192000;

    hr = writer_.Open(d3d_.Device(), outputPath_, config);
    if (FAILED(hr)) {
        lastError_ = L"Không tạo được file video (encoder H.264).\n" + HResultToString(hr);
        if (!EnsureDirectory(ParentDirectory(outputPath_))) {
            lastError_ +=
                L"\nKhông ghi được vào thư mục:\n" + ParentDirectory(outputPath_) +
                L"\nHãy chọn thư mục khác (ví dụ trong Documents). Nếu Windows Defender "
                L"“Controlled folder access” đang bật, hãy cho phép EasyCapture.";
        }
        Stop();
        DeleteFileW(outputPath_.c_str());
        return hr;
    }

    hr = capture_.Begin();
    if (FAILED(hr)) {
        lastError_ = L"Không bắt đầu được quá trình quay.\n" + HResultToString(hr);
        Stop();
        DeleteFileW(outputPath_.c_str());
        return hr;
    }

    // Wait for the first frame so the video and audio timelines share a base.
    DWORD wait = WaitForSingleObject(firstFrameEvent_, 2500);
    if (wait != WAIT_OBJECT_0 || baseTs_.load() == 0) {
        lastError_ =
            L"Không nhận được hình ảnh từ nguồn quay.\n"
            L"Hãy chắc chắn cửa sổ không bị thu nhỏ và đang hiển thị nội dung, rồi thử lại.";
        Stop();
        DeleteFileW(outputPath_.c_str());
        return E_FAIL;
    }

    if (settings_.audioEnabled) {
        DWORD pid = settings_.processId;
        if (pid == 0 && settings_.captureWindow && settings_.hwnd) {
            GetWindowThreadProcessId(settings_.hwnd, &pid);
        }

        LoopbackAudio::DataFn onData = [this](const BYTE* data, UINT32 frames, LONGLONG) {
            OnAudio(data, frames);
        };
        LoopbackAudio::TickFn onTick = [this](LONGLONG now) { OnAudioTick(now); };

        if (settings_.systemAudio) {
            hr = audio_.StartSystem(onData, onTick);
        } else {
            if (pid == 0) {
                lastError_ = L"Không xác định được tiến trình để thu âm thanh.";
                Stop();
                DeleteFileW(outputPath_.c_str());
                return E_FAIL;
            }
            hr = audio_.StartProcess(pid, true, onData, onTick);
        }

        if (FAILED(hr)) {
            if (!settings_.systemAudio && hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED)) {
                lastError_ =
                    L"Windows này không hỗ trợ thu âm thanh riêng của ứng dụng.\n"
                    L"Cần Windows 11 (hoặc Windows 10 build 20348 trở lên).\n"
                    L"Bạn có thể chọn “Âm thanh hệ thống” hoặc “Không có âm thanh”.";
            } else {
                lastError_ = (settings_.systemAudio
                                  ? L"Không thu được âm thanh hệ thống.\n"
                                  : L"Không thu được âm thanh của ứng dụng.\n") +
                             HResultToString(hr);
            }
            Stop();
            DeleteFileW(outputPath_.c_str());
            return hr;
        }

        // Align the first audio sample with the first video frame. Audio data
        // that arrives while this pre-roll is written is skipped (a few ms).
        LONGLONG base = baseTs_.load();
        audioWallBase_ = base;
        LONGLONG elapsed = Now100ns() - base;
        if (elapsed < 0) elapsed = 0;
        WriteSilence((UINT64)elapsed * kAudioSampleRate / 10000000ULL);
        audioActive_ = true;
    }

    startTick_ = GetTickCount64();
    recording_ = true;
    LogLine(L"Recording started: %ux%u @ %u fps, %u bps, audio=%s, path=%ls",
            outputWidth_.load(), outputHeight_.load(), settings_.fps, bitrate_.load(),
            !settings_.audioEnabled ? L"none" : (settings_.systemAudio ? L"system" : L"app"),
            outputPath_.c_str());
    return S_OK;
}

void Recorder::Stop() {
    UINT64 elapsedMs = ElapsedMs();
    LONGLONG stopTs = Now100ns();
    LONGLONG pausedNs = Paused100ns();
    recording_ = false;
    paused_ = false;
    audioActive_ = false;
    audio_.Stop();
    capture_.Stop();

    // A static screen produces no new captured frames. Repeat the last frame at
    // stop time so the video covers the whole recording instead of ending early.
    if (baseTs_.load() != 0 && framesWritten_.load() > 0 && !failed_.load()) {
        UINT fps = settings_.fps ? settings_.fps : 60;
        LONGLONG interval = 10000000LL / (LONGLONG)fps;
        LONGLONG end = stopTs - baseTs_.load() - pausedNs;
        LONGLONG last = lastWrittenTs_.load();
        if (end > last + interval / 2) {
            HRESULT hr = writer_.WriteVideo(d3d_.Context(), composer_.LastCanvas(), end, interval);
            if (FAILED(hr)) {
                LogLine(L"Final frame write failed: %ls", HResultToString(hr).c_str());
            } else {
                framesWritten_++;
            }
        }
    }
    baseTs_.store(0);

    writer_.Close();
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
}

void Recorder::Pause() {
    if (!recording_.load()) return;
    // Set the start stamp before flipping `paused_` so a concurrent ElapsedMs()
    // never sees "paused with no start time".
    if (pauseStartMs_.exchange(GetTickCount64()) != 0) return;
    paused_.store(true);
    LogLine(L"Recording paused");
}

void Recorder::Resume() {
    UINT64 start = pauseStartMs_.exchange(0);
    if (start == 0) return;
    UINT64 now = GetTickCount64();
    UINT64 delta = now > start ? now - start : 0;
    pausedTotalMs_.fetch_add(delta);
    // The audio clock is aligned to the wall clock, so shift its base by the
    // paused duration. Otherwise the next tick would insert a long silence.
    audioWallBase_.fetch_add((LONGLONG)delta * 10000LL);
    paused_.store(false);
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

void Recorder::OnFrame(ID3D11Texture2D* texture, UINT width, UINT height, LONGLONG timestamp100ns) {
    if (failed_.load() || paused_.load() || !writer_.IsOpen()) return;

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

LONGLONG Recorder::AudioTimestamp() const {
    return (LONGLONG)(audioFrames_.load() * 10000000ULL / kAudioSampleRate);
}

void Recorder::WriteSilence(UINT64 frames) {
    if (frames == 0 || failed_.load()) return;
    static const BYTE zeros[kAudioSampleRate * 4] = {};
    const UINT64 chunkMax = kAudioSampleRate / 4; // 250 ms
    while (frames > 0) {
        UINT32 chunk = (UINT32)std::min<UINT64>(frames, chunkMax);
        HRESULT hr = writer_.WriteAudio(zeros, chunk, AudioTimestamp());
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

void Recorder::OnAudio(const BYTE* data, UINT32 frames) {
    if (!audioActive_.load() || paused_.load() || failed_.load() || frames == 0) return;
    if (data) {
        HRESULT hr = writer_.WriteAudio(data, frames, AudioTimestamp());
        if (FAILED(hr)) {
            LogLine(L"WriteAudio failed: %ls", HResultToString(hr).c_str());
            failed_ = true;
            lastError_ = L"Lỗi khi ghi âm thanh.\n" + HResultToString(hr);
            Notify(WM_EC_CAPTURE_ERROR);
            return;
        }
        audioFrames_ += frames;
    } else {
        WriteSilence(frames);
    }
}

void Recorder::OnAudioTick(LONGLONG now100ns) {
    if (!audioActive_.load() || paused_.load() || failed_.load()) return;
    LONGLONG base = audioWallBase_.load();
    if (base == 0) return;

    LONGLONG elapsed = now100ns - base;
    if (elapsed <= 0) return;

    UINT64 expected = (UINT64)(elapsed * (LONGLONG)kAudioSampleRate / 10000000LL);
    UINT64 written = audioFrames_.load();
    const UINT64 threshold = kAudioSampleRate / 4;  // 250 ms
    const UINT64 margin = kAudioSampleRate / 10;    // 100 ms
    if (expected > written + threshold) WriteSilence(expected - written - margin);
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
    return FileSize(outputPath_);
}

} // namespace ec
