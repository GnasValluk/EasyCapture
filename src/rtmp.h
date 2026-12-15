#pragma once

#include "common.h"

#include <cstdint>
#include <deque>
#include <string>

namespace ec {

// Minimal RTMP 1.0 publisher (plain TCP, simple handshake).
//
// It only implements what a live stream needs: connect, releaseStream,
// FCPublish, createStream and publish, plus the keep-alive side of the
// protocol (chunk size, window acknowledgement, ping response). Everything
// runs on two background threads so neither the compositor nor the audio
// thread ever waits on the network.
class RtmpClient {
public:
    RtmpClient() = default;
    ~RtmpClient();
    RtmpClient(const RtmpClient&) = delete;
    RtmpClient& operator=(const RtmpClient&) = delete;

    // url: rtmp://host[:port]/app  (the stream key is not part of the URL)
    // key: stream name / stream key.
    HRESULT Publish(const std::wstring& url, const std::wstring& key);
    void Stop();

    bool IsPublishing() const { return publishing_.load(); }
    // False once the connection failed after publishing started.
    bool IsAlive() const { return alive_.load(); }
    uint64_t BytesSent() const { return bytesSent_.load(); }
    uint64_t MessagesSent() const { return messagesSent_.load(); }
    // Copies the last error under the lock so a caller on another thread never
    // reads a string a network thread is rewriting.
    std::wstring LastErrorText() const {
        std::lock_guard<std::mutex> lock(errorMutex_);
        return lastError_;
    }
    // Message stream id returned by createStream; media messages use it.
    uint32_t StreamId() const;
    // Sends one RTMP message. `timestampMs` is a media timestamp; streamId is
    // the id returned by createStream for media, 0 for control/commands.
    bool WriteMessage(uint8_t type, uint32_t streamId, uint32_t timestampMs, const void* data,
                      size_t size);

private:
    enum class State { Idle, Connecting, Connected, Publishing, Failed, Stopped };

    HRESULT ConnectSocket(const std::wstring& host, uint16_t port);
    HRESULT Handshake();
    bool QueueChunked(uint8_t type, uint32_t streamId, uint32_t timestampMs, const void* data,
                      size_t size);
    bool QueueRaw(std::vector<uint8_t>&& bytes);
    void SenderLoop();
    void ReaderLoop();
    void ParseIncoming();
    void DispatchMessage(uint8_t type, uint32_t streamId, const uint8_t* data, size_t size);

    void SendConnect();
    void SendCreateStream(uint32_t transactionId);
    void SendPublish();
    void SetState(State state, const std::wstring& error = L"");
    bool WaitForState(State wanted, int timeoutMs);
    bool WaitForStreamId(int timeoutMs);

    std::wstring lastError_;
    std::wstring host_;
    uint16_t port_ = 1935;
    std::string app_;
    std::string key_;
    std::string tcUrl_;

    uintptr_t sock_ = (uintptr_t)-1;  // SOCKET, kept as an integer to avoid <winsock2.h> here
    bool wsaStarted_ = false;
    std::thread sender_;
    std::thread reader_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> alive_{false};
    std::atomic<bool> publishing_{false};
    std::atomic<uint64_t> bytesSent_{0};
    std::atomic<uint64_t> messagesSent_{0};

    // Outgoing queue: a slow uplink must never stall the encoder. The producer
    // waits only when the backlog grows past a few seconds of video.
    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::deque<std::vector<uint8_t>> queue_;
    size_t queuedBytes_ = 0;
    bool senderStop_ = false;
    size_t chunkSizeOut_ = 128;

    // Connection state.
    mutable std::mutex stateMutex_;
    std::condition_variable stateCv_;
    // Guards writer/reader threads writing the error text at the same time.
    mutable std::mutex errorMutex_;
    State state_ = State::Idle;
    std::wstring stateError_;
    uint32_t streamId_ = 0;
    uint32_t chunkSizeIn_ = 128;
    uint32_t ackWindow_ = 0;
    uint64_t bytesIn_ = 0;
    uint64_t ackedBytes_ = 0;

    // Inbound chunk parser. One entry per chunk stream id.
    struct InChunk {
        uint32_t timestamp = 0;
        uint32_t delta = 0;
        uint32_t length = 0;
        uint8_t type = 0;
        uint32_t streamId = 0;
        bool hasExtended = false;
        std::vector<uint8_t> payload;
        bool active = false;
    };
    std::vector<InChunk> inChunks_;
    std::vector<uint8_t> inBuffer_;
};

bool RtmpWriteFileTest(const std::wstring& path);  // reserved for diagnostics

} // namespace ec
