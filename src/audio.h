#pragma once

#include "common.h"

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <audioclientactivationparams.h>

namespace ec {

class LoopbackAudio {
public:
    // data == nullptr means a silent packet of `frames` frames.
    using DataFn = std::function<void(const BYTE* data, UINT32 frames, LONGLONG qpc100ns)>;
    using TickFn = std::function<void(LONGLONG qpc100ns)>;

    LoopbackAudio() = default;
    ~LoopbackAudio();

    LoopbackAudio(const LoopbackAudio&) = delete;
    LoopbackAudio& operator=(const LoopbackAudio&) = delete;

    static bool IsProcessLoopbackSupported();

    // Captures the audio of `processId` and all of its child processes.
    HRESULT StartProcess(DWORD processId, bool includeChildren, DataFn onData, TickFn onTick);

    // Captures the audio of the default playback device (system audio).
    HRESULT StartSystem(DataFn onData, TickFn onTick);

    void Stop();
    bool IsRunning() const { return running_; }

private:
    HRESULT Initialize(IAudioClient* client, DataFn onData, TickFn onTick);
    void ThreadProc();

    ComPtr<IAudioClient> client_;
    ComPtr<IAudioCaptureClient> captureClient_;
    HANDLE stopEvent_ = nullptr;
    HANDLE sampleEvent_ = nullptr;
    std::thread thread_;
    std::atomic<bool> running_{false};
    DataFn onData_;
    TickFn onTick_;
};

} // namespace ec
