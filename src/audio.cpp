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

HRESULT LoopbackAudio::Initialize(IAudioClient* client, DataFn onData, TickFn onTick) {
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

    DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                  AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;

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

    HRESULT hrInit = Initialize(client.Get(), std::move(onData), std::move(onTick));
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
    return Initialize(client.Get(), std::move(onData), std::move(onTick));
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

} // namespace ec
