#pragma once

#include "common.h"
#include "mfwriter.h"

#include <d3d11.h>

namespace ec {

// Snapshot of what the live streamer is doing, for the UI and the log.
struct LiveInfo {
    UINT64 bytes = 0;
    UINT64 videoFrames = 0;
    UINT64 audioFrames = 0;
    UINT64 dropped = 0;
    UINT videoKbps = 0;
    UINT audioKbps = 0;
    UINT reconnects = 0;
    bool publishing = false;
    std::wstring error;
};

// Publishes composed NV12 frames and mixed 48 kHz stereo PCM to an RTMP server
// with no external process. The capture thread only copies the frame into a
// small queue; H.264/AAC encoding, FLV muxing and networking all run on one
// worker thread, so a slow uplink can never stall the compositor.
class LiveStreamer {
public:
    LiveStreamer();
    ~LiveStreamer();

    LiveStreamer(const LiveStreamer&) = delete;
    LiveStreamer& operator=(const LiveStreamer&) = delete;

    // Connects and starts publishing. Blocks while the handshake runs, so call
    // it from the recorder's start worker, never from the UI thread.
    HRESULT Open(ID3D11Device* device, ID3D11DeviceContext* context,
                 const EncoderConfig& config, const std::wstring& url,
                 const std::wstring& key, bool reconnect);

    void WriteVideo(ID3D11Texture2D* texture, LONGLONG timestamp100ns);
    void WriteAudio(const BYTE* pcm, UINT32 frames, LONGLONG timestamp100ns);

    // Drains the encoders and closes the connection.
    void Close();

    bool IsOpen() const;
    bool Failed() const;
    LiveInfo Info() const;
    // Error text from the last Open failure as well as the running stream.
    std::wstring LastError() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    mutable std::mutex errorMutex_;
    std::wstring openError_;
};

} // namespace ec
