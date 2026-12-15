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

    // Captures the default microphone. The shared-mode client converts the
    // device format to 48 kHz stereo 16-bit, so the mixer sees one format.
    HRESULT StartMicrophone(DataFn onData, TickFn onTick);

    void Stop();
    bool IsRunning() const { return running_; }

private:
    HRESULT Initialize(IAudioClient* client, bool loopback, DataFn onData, TickFn onTick);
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

// Mixes one or more loopback sources (system audio and/or app audio) into a
// single PCM stream paced by the wall clock, so the video and audio timelines
// stay aligned even when a source goes silent or stalls.
class AudioMixer {
public:
    struct Source {
        bool system = false;
        DWORD pid = 0;
        // Captures the default microphone instead of a playback loopback.
        bool mic = false;
    };
    // Called on the mixer thread with interleaved 16-bit stereo at 48 kHz.
    using WriteFn = std::function<void(const BYTE* pcm, UINT32 frames)>;

    AudioMixer() = default;
    ~AudioMixer();

    AudioMixer(const AudioMixer&) = delete;
    AudioMixer& operator=(const AudioMixer&) = delete;

    // Starts every source that can be opened. Returns S_FALSE when some
    // sources failed but at least one is running, and the failure HRESULT when
    // none could be started.
    HRESULT Start(const std::vector<Source>& sources, WriteFn write);
    void Stop();
    void Pause();
    void Resume();
    void Flush();

    bool IsRunning() const { return running_.load(); }
    size_t ChannelCount() const { return channels_.size(); }

private:
    struct Channel {
        std::unique_ptr<LoopbackAudio> capture;
        std::mutex mutex;
        std::vector<int16_t> ring;
        size_t head = 0;
        size_t count = 0;
    };

    void Pump();
    void PushPcm(Channel& channel, const int16_t* samples, size_t count);
    size_t PopPcm(Channel& channel, int16_t* samples, size_t count);
    void FlushChannels();
    void StartThread();

    std::vector<std::unique_ptr<Channel>> channels_;
    WriteFn write_;
    std::thread thread_;
    HANDLE stopEvent_ = nullptr;
    HANDLE timer_ = nullptr;
    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> flush_{false};
};

} // namespace ec
