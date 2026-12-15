#include "audio.h"

#include <functiondiscoverykeys_devpkey.h>

namespace ec {

namespace {

class ActivationHandler
    : public Microsoft::WRL::RuntimeClass<
          Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
          Microsoft::WRL::FtmBase, IActivateAudioInterfaceCompletionHandler> {
public:
    ActivationHandler() { done_ = CreateEventW(nullptr, FALSE, FALSE, nullptr); }
    ~ActivationHandler() {
        if (done_) CloseHandle(done_);
    }

    STDMETHOD(ActivateCompleted)(IActivateAudioInterfaceAsyncOperation* operation) override {
        ComPtr<IUnknown> punk;
        HRESULT hrActivate = E_FAIL;
        HRESULT hr = operation->GetActivateResult(&hrActivate, &punk);
        if (SUCCEEDED(hr)) hr = hrActivate;
        if (SUCCEEDED(hr) && punk) hr = punk.As(&client_);
        result_ = hr;
        if (done_) SetEvent(done_);
        return S_OK;
    }

    HANDLE DoneEvent() const { return done_; }
    HRESULT Result() const { return result_; }
    ComPtr<IAudioClient> Client() const { return client_; }

private:
    HANDLE done_ = nullptr;
    HRESULT result_ = E_PENDING;
    ComPtr<IAudioClient> client_;
};

bool GetOsBuildNumber(DWORD* build) {
    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return false;
    auto fn = (RtlGetVersionFn)GetProcAddress(ntdll, "RtlGetVersion");
    if (!fn) return false;
    RTL_OSVERSIONINFOW vi{};
    vi.dwOSVersionInfoSize = sizeof(vi);
    if (fn(&vi) != 0) return false;
    if (build) *build = vi.dwBuildNumber;
    return true;
}

} // namespace

bool LoopbackAudio::IsProcessLoopbackSupported() {
    DWORD build = 0;
    return GetOsBuildNumber(&build) && build >= 20348;
}

LoopbackAudio::~LoopbackAudio() {
    Stop();
}

HRESULT LoopbackAudio::Initialize(IAudioClient* client, bool loopback, DataFn onData,
                                  TickFn onTick) {
    client_ = client;
    onData_ = std::move(onData);
    onTick_ = std::move(onTick);

    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = (WORD)kAudioChannels;
    format.nSamplesPerSec = kAudioSampleRate;
    format.wBitsPerSample = (WORD)kAudioBitsPerSample;
    format.nBlockAlign = (WORD)(kAudioChannels * kAudioBitsPerSample / 8);
    format.nAvgBytesPerSec = kAudioSampleRate * format.nBlockAlign;
    format.cbSize = 0;

    DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                  AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    if (loopback) flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;

    HRESULT hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &format, nullptr);
    if (FAILED(hr)) {
        LogLine(L"IAudioClient::Initialize failed: %ls", HResultToString(hr).c_str());
        return hr;
    }

    hr = client_->GetService(IID_PPV_ARGS(&captureClient_));
    if (FAILED(hr)) return hr;

    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    sampleEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!stopEvent_ || !sampleEvent_) return E_OUTOFMEMORY;

    hr = client_->SetEventHandle(sampleEvent_);
    if (FAILED(hr)) return hr;

    hr = client_->Start();
    if (FAILED(hr)) {
        LogLine(L"IAudioClient::Start failed: %ls", HResultToString(hr).c_str());
        return hr;
    }

    running_ = true;
    thread_ = std::thread([this] { ThreadProc(); });
    return S_OK;
}

HRESULT LoopbackAudio::StartProcess(DWORD processId, bool includeChildren, DataFn onData,
                                    TickFn onTick) {
    Stop();

    if (!IsProcessLoopbackSupported())
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    if (processId == 0) return E_INVALIDARG;

    AUDIOCLIENT_ACTIVATION_PARAMS params{};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.ProcessLoopbackMode =
        includeChildren ? PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE
                        : PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
    params.ProcessLoopbackParams.TargetProcessId = processId;

    PROPVARIANT pv{};
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof(params);
    pv.blob.pBlobData = reinterpret_cast<BYTE*>(&params);

    auto handler = Microsoft::WRL::Make<ActivationHandler>();
    if (!handler) return E_OUTOFMEMORY;

    ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
    HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
                                             __uuidof(IAudioClient), &pv, handler.Get(),
                                             &operation);
    if (FAILED(hr)) {
        LogLine(L"ActivateAudioInterfaceAsync failed: %ls", HResultToString(hr).c_str());
        return hr;
    }

    DWORD wait = WaitForSingleObject(handler->DoneEvent(), 5000);
    if (wait != WAIT_OBJECT_0) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);

    hr = handler->Result();
    if (FAILED(hr)) {
        LogLine(L"Process loopback activation failed: %ls", HResultToString(hr).c_str());
        return hr;
    }

    ComPtr<IAudioClient> client = handler->Client();
    if (!client) return E_FAIL;

    HRESULT hrInit = Initialize(client.Get(), true, std::move(onData), std::move(onTick));
    if (SUCCEEDED(hrInit))
        LogLine(L"Process loopback capture started (pid=%lu, include children=%d)", processId,
                includeChildren ? 1 : 0);
    return hrInit;
}

HRESULT LoopbackAudio::StartSystem(DataFn onData, TickFn onTick) {
    Stop();

    ComPtr<IMMDeviceEnumerator> enumerator;
    RETURN_IF_FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      IID_PPV_ARGS(&enumerator)));

    ComPtr<IMMDevice> device;
    RETURN_IF_FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device));

    ComPtr<IUnknown> punk;
    RETURN_IF_FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &punk));

    {
        ComPtr<IPropertyStore> props;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
            PROPVARIANT name{};
            PropVariantInit(&name);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &name)) &&
                name.vt == VT_LPWSTR) {
                LogLine(L"System loopback capture started on: %ls", name.pwszVal);
            }
            PropVariantClear(&name);
        }
    }

    ComPtr<IAudioClient> client;
    RETURN_IF_FAILED(punk.As(&client));
    return Initialize(client.Get(), true, std::move(onData), std::move(onTick));
}

HRESULT LoopbackAudio::StartMicrophone(DataFn onData, TickFn onTick) {
    Stop();

    ComPtr<IMMDeviceEnumerator> enumerator;
    RETURN_IF_FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      IID_PPV_ARGS(&enumerator)));

    ComPtr<IMMDevice> device;
    RETURN_IF_FAILED(enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device));

    ComPtr<IUnknown> punk;
    RETURN_IF_FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &punk));

    {
        ComPtr<IPropertyStore> props;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
            PROPVARIANT name{};
            PropVariantInit(&name);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &name)) &&
                name.vt == VT_LPWSTR) {
                LogLine(L"Microphone capture started on: %ls", name.pwszVal);
            }
            PropVariantClear(&name);
        }
    }

    ComPtr<IAudioClient> client;
    RETURN_IF_FAILED(punk.As(&client));
    return Initialize(client.Get(), false, std::move(onData), std::move(onTick));
}

void LoopbackAudio::ThreadProc() {
    UINT32 frames = 0;
    BYTE* data = nullptr;
    DWORD flags = 0;
    UINT64 devicePosition = 0;
    UINT64 qpc = 0;

    while (running_) {
        HANDLE handles[2] = {stopEvent_, sampleEvent_};
        DWORD wait = WaitForMultipleObjects(2, handles, FALSE, 100);
        if (wait == WAIT_OBJECT_0) break;

        if (wait == WAIT_OBJECT_0 + 1) {
            for (;;) {
                frames = 0;
                if (FAILED(captureClient_->GetNextPacketSize(&frames)) || frames == 0) break;

                if (FAILED(captureClient_->GetBuffer(&data, &frames, &flags, &devicePosition,
                                                     &qpc))) {
                    break;
                }

                if (onData_) {
                    LONGLONG ts = qpc ? (LONGLONG)qpc : Now100ns();
                    if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                        onData_(nullptr, frames, ts);
                    } else {
                        onData_(data, frames, ts);
                    }
                }
                captureClient_->ReleaseBuffer(frames);
            }
        }

        if (onTick_) onTick_(Now100ns());
    }

    running_ = false;
}

void LoopbackAudio::Stop() {
    running_ = false;
    if (stopEvent_) SetEvent(stopEvent_);
    if (thread_.joinable()) thread_.join();

    if (client_) {
        client_->Stop();
        client_.Reset();
    }
    captureClient_.Reset();

    if (stopEvent_) {
        CloseHandle(stopEvent_);
        stopEvent_ = nullptr;
    }
    if (sampleEvent_) {
        CloseHandle(sampleEvent_);
        sampleEvent_ = nullptr;
    }
    onData_ = nullptr;
    onTick_ = nullptr;
}

// ---------------------------------------------------------------------------
// AudioMixer
// ---------------------------------------------------------------------------

namespace {
constexpr size_t kMixRingFrames = kAudioSampleRate;             // 1 s capacity
constexpr size_t kMixMaxBacklogFrames = kAudioSampleRate * 2 / 5; // trim above 400 ms
constexpr UINT32 kMixPeriodFrames = kAudioSampleRate / 100;     // 10 ms
} // namespace

AudioMixer::~AudioMixer() { Stop(); }

void AudioMixer::PushPcm(Channel& channel, const int16_t* samples, size_t count) {
    if (!samples || count == 0) return;
    std::lock_guard<std::mutex> lock(channel.mutex);
    const size_t capacity = channel.ring.size();
    if (capacity == 0) return;
    if (count >= capacity) {
        samples += count - capacity;
        count = capacity;
        channel.head = 0;
        channel.count = 0;
    }

    size_t freeSamples = capacity - channel.count;
    if (count > freeSamples) {
        size_t drop = count - freeSamples;
        channel.head = (channel.head + drop) % capacity;
        channel.count -= drop;
    }
    size_t tail = (channel.head + channel.count) % capacity;
    size_t first = std::min(count, capacity - tail);
    memcpy(&channel.ring[tail], samples, first * sizeof(int16_t));
    if (count > first) memcpy(&channel.ring[0], samples + first, (count - first) * sizeof(int16_t));
    channel.count += count;

    const size_t maxSamples = kMixMaxBacklogFrames * 2;
    if (channel.count > maxSamples) {
        size_t drop = channel.count - maxSamples;
        channel.head = (channel.head + drop) % capacity;
        channel.count -= drop;
    }
}

size_t AudioMixer::PopPcm(Channel& channel, int16_t* samples, size_t count) {
    std::lock_guard<std::mutex> lock(channel.mutex);
    const size_t capacity = channel.ring.size();
    if (capacity == 0 || channel.count == 0) return 0;
    size_t take = std::min(count, channel.count);
    size_t first = std::min(take, capacity - channel.head);
    memcpy(samples, &channel.ring[channel.head], first * sizeof(int16_t));
    if (take > first) memcpy(samples + first, &channel.ring[0], (take - first) * sizeof(int16_t));
    channel.head = (channel.head + take) % capacity;
    channel.count -= take;
    return take;
}

void AudioMixer::FlushChannels() {
    for (auto& channel : channels_) {
        std::lock_guard<std::mutex> lock(channel->mutex);
        channel->head = 0;
        channel->count = 0;
    }
}

void AudioMixer::Flush() { flush_ = true; }

HRESULT AudioMixer::Start(const std::vector<Source>& sources, WriteFn write) {
    Stop();
    if (sources.empty()) return S_FALSE;

    write_ = std::move(write);
    HRESULT lastError = E_FAIL;

    std::vector<DWORD> seenPids;
    bool micAdded = false;
    for (const auto& source : sources) {
        if (source.mic) {
            if (micAdded) continue;
            micAdded = true;
        } else if (!source.system) {
            if (source.pid == 0) continue;
            bool duplicate = false;
            for (DWORD pid : seenPids) {
                if (pid == source.pid) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) continue;
            seenPids.push_back(source.pid);
        }

        auto channel = std::make_unique<Channel>();
        channel->ring.assign(kMixRingFrames * 2, 0);
        channel->capture = std::make_unique<LoopbackAudio>();
        Channel* raw = channel.get();

        auto push = [this, raw](const BYTE* data, UINT32 frames, LONGLONG) {
            if (!data || frames == 0) return;
            PushPcm(*raw, reinterpret_cast<const int16_t*>(data), (size_t)frames * 2);
        };
        LoopbackAudio::TickFn onTick = nullptr;

        HRESULT hr;
        if (source.mic)
            hr = channel->capture->StartMicrophone(push, onTick);
        else if (source.system)
            hr = channel->capture->StartSystem(push, onTick);
        else
            hr = channel->capture->StartProcess(source.pid, true, push, onTick);
        if (FAILED(hr)) {
            LogLine(L"Audio source failed (%s pid=%lu): %ls",
                    source.mic ? L"mic" : source.system ? L"system" : L"app",
                    (unsigned long)source.pid, HResultToString(hr).c_str());
            lastError = hr;
            continue;
        }
        channels_.push_back(std::move(channel));
    }

    if (channels_.empty()) {
        write_ = nullptr;
        return lastError;
    }

    StartThread();
    LogLine(L"Audio mixer started with %zu source(s)", channels_.size());
    return channels_.size() < sources.size() ? S_FALSE : S_OK;
}

void AudioMixer::StartThread() {
    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent_) return;
    timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /* high resolution */,
                                    TIMER_ALL_ACCESS);
    if (!timer_) timer_ = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    running_ = true;
    thread_ = std::thread([this] { Pump(); });
}

void AudioMixer::Stop() {
    running_ = false;
    if (stopEvent_) SetEvent(stopEvent_);
    if (thread_.joinable()) thread_.join();
    if (stopEvent_) {
        CloseHandle(stopEvent_);
        stopEvent_ = nullptr;
    }
    if (timer_) {
        CloseHandle(timer_);
        timer_ = nullptr;
    }
    for (auto& channel : channels_) {
        if (channel->capture) channel->capture->Stop();
    }
    channels_.clear();
    write_ = nullptr;
    paused_ = false;
    flush_ = false;
}

void AudioMixer::Pause() { paused_ = true; }
void AudioMixer::Resume() {
    paused_ = false;
    flush_ = true;
}

void AudioMixer::Pump() {
    std::vector<int16_t> mixed;
    std::vector<int16_t> scratch;
    std::vector<int32_t> accumulator;
    LONGLONG base = Now100ns();
    UINT64 written = 0;

    while (running_.load()) {
        if (paused_.load()) {
            base = Now100ns();
            written = 0;
            FlushChannels();
            WaitForSingleObject(stopEvent_, 10);
            continue;
        }

        if (flush_.exchange(false)) {
            FlushChannels();
            base = Now100ns();
            written = 0;
        }

        // Wake at the end of each 10 ms slot and write one full block. Waiting
        // only for the "due" frame of the samples already written made the loop
        // wake thousands of times per second with 1-2 frame chunks, which floods
        // the sink writer with tiny samples (high CPU and long stalls while the
        // multiplexer drains them).
        LONGLONG now = Now100ns();
        LONGLONG due =
            base + (LONGLONG)((written + kMixPeriodFrames) * 10000000ULL / kAudioSampleRate);
        if (due > now) {
            LONGLONG wait = due - now;
            LARGE_INTEGER li{};
            li.QuadPart = -wait;
            SetWaitableTimer(timer_, &li, 0, nullptr, nullptr, FALSE);
            HANDLE handles[2] = {stopEvent_, timer_};
            if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) break;
            now = Now100ns();
        }

        LONGLONG elapsed = now - base;
        if (elapsed <= 0) continue;
        UINT64 target = (UINT64)(elapsed * (LONGLONG)kAudioSampleRate / 10000000LL);
        if (target <= written) continue;
        UINT64 need = target - written;
        if (need > kAudioSampleRate / 5) { // never burst more than 200 ms at once
            need = kAudioSampleRate / 5;
            base = now - (LONGLONG)(written * 10000000ULL / kAudioSampleRate);
        }

        accumulator.assign((size_t)need * 2, 0);
        scratch.resize((size_t)need * 2);
        for (auto& channel : channels_) {
            size_t got = PopPcm(*channel, scratch.data(), (size_t)need * 2);
            for (size_t i = 0; i < got; ++i) accumulator[i] += scratch[i];
        }

        mixed.resize((size_t)need * 2);
        for (size_t i = 0; i < accumulator.size(); ++i) {
            int32_t value = accumulator[i];
            value = std::clamp(value, -32768, 32767);
            mixed[i] = (int16_t)value;
        }

        if (write_) write_(reinterpret_cast<const BYTE*>(mixed.data()), (UINT32)need);
        written += need;
    }
    running_ = false;
}

} // namespace ec
