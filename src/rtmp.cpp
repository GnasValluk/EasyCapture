#include <winsock2.h>
#include <ws2tcpip.h>

#include "rtmp.h"

#include <cstring>
#include <map>

namespace ec {

namespace {

constexpr uint32_t kCsidControl = 2;
constexpr uint32_t kCsidCommand = 3;
constexpr uint32_t kCsidAudio = 4;
constexpr uint32_t kCsidVideo = 6;
constexpr size_t kMaxQueuedBytes = 8u * 1024u * 1024u;
constexpr size_t kOutChunkSize = 4096;

std::string ToUtf8(const std::wstring& text) {
    if (text.empty()) return {};
    int need = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0,
                                  nullptr, nullptr);
    if (need <= 0) return {};
    std::string out((size_t)need, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), out.data(), need, nullptr,
                        nullptr);
    return out;
}

std::wstring FromUtf8(const std::string& text) {
    if (text.empty()) return {};
    int need = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0);
    if (need <= 0) return {};
    std::wstring out((size_t)need, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), out.data(), need);
    return out;
}

void PutBe16(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)v);
}

void PutBe24(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((uint8_t)(v >> 16));
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)v);
}

void PutBe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((uint8_t)(v >> 24));
    out.push_back((uint8_t)(v >> 16));
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)v);
}

void PutFloat64(std::vector<uint8_t>& out, double value) {
    uint64_t bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    for (int i = 7; i >= 0; --i) out.push_back((uint8_t)(bits >> (i * 8)));
}

void AmfString(std::vector<uint8_t>& out, const std::string& text) {
    out.push_back(0x02);
    PutBe16(out, (uint32_t)text.size());
    out.insert(out.end(), text.begin(), text.end());
}

// Object property names are length-prefixed strings without the 0x02 marker.
void AmfKey(std::vector<uint8_t>& out, const char* key) {
    const size_t len = strlen(key);
    PutBe16(out, (uint32_t)len);
    out.insert(out.end(), key, key + len);
}

void AmfNumber(std::vector<uint8_t>& out, double value) {
    out.push_back(0x00);
    PutFloat64(out, value);
}

void AmfBool(std::vector<uint8_t>& out, bool value) {
    out.push_back(0x01);
    out.push_back(value ? 1 : 0);
}

void AmfNull(std::vector<uint8_t>& out) { out.push_back(0x05); }

void AmfObjectStart(std::vector<uint8_t>& out) { out.push_back(0x03); }

void AmfEcmaArrayStart(std::vector<uint8_t>& out, uint32_t count) {
    out.push_back(0x08);
    PutBe32(out, count);
}

void AmfObjectEnd(std::vector<uint8_t>& out) {
    out.push_back(0x00);
    out.push_back(0x00);
    out.push_back(0x09);
}

struct AmfValue {
    enum class Type { Number, Bool, String, Object, Null, Other } type = Type::Null;
    double number = 0.0;
    bool boolean = false;
    std::string text;
    std::map<std::string, AmfValue> props;
};

class AmfReader {
public:
    AmfReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    bool Read(AmfValue& value, int depth = 0) {
        if (depth > 8 || pos_ >= size_) return false;
        uint8_t marker = data_[pos_++];
        switch (marker) {
        case 0x00: {
            if (pos_ + 8 > size_) return false;
            uint64_t bits = 0;
            for (int i = 0; i < 8; ++i) bits = (bits << 8) | data_[pos_++];
            double number = 0.0;
            memcpy(&number, &bits, sizeof(number));
            value.type = AmfValue::Type::Number;
            value.number = number;
            return true;
        }
        case 0x01:
            if (pos_ >= size_) return false;
            value.type = AmfValue::Type::Bool;
            value.boolean = data_[pos_++] != 0;
            return true;
        case 0x02: {
            std::string text;
            if (!ReadShortString(&text)) return false;
            value.type = AmfValue::Type::String;
            value.text = std::move(text);
            return true;
        }
        case 0x0C: {
            if (pos_ + 4 > size_) return false;
            uint32_t len = ((uint32_t)data_[pos_] << 24) | ((uint32_t)data_[pos_ + 1] << 16) |
                           ((uint32_t)data_[pos_ + 2] << 8) | data_[pos_ + 3];
            pos_ += 4;
            if (pos_ + len > size_) return false;
            value.type = AmfValue::Type::String;
            value.text.assign((const char*)data_ + pos_, len);
            pos_ += len;
            return true;
        }
        case 0x03:
        case 0x08: {
            uint32_t count = 0;
            if (marker == 0x08) {
                if (pos_ + 4 > size_) return false;
                count = ((uint32_t)data_[pos_] << 24) | ((uint32_t)data_[pos_ + 1] << 16) |
                        ((uint32_t)data_[pos_ + 2] << 8) | data_[pos_ + 3];
                pos_ += 4;
            }
            (void)count;
            value.type = AmfValue::Type::Object;
            for (int i = 0; i < 512; ++i) {
                if (pos_ + 2 > size_) return false;
                uint16_t len =
                    (uint16_t)(((uint16_t)data_[pos_] << 8) | (uint16_t)data_[pos_ + 1]);
                pos_ += 2;
                if (len == 0) {
                    if (pos_ >= size_) return false;
                    uint8_t end = data_[pos_++];
                    if (end == 0x09) return true;
                    return false;
                }
                if (pos_ + len > size_) return false;
                std::string key((const char*)data_ + pos_, len);
                pos_ += len;
                AmfValue child;
                if (!Read(child, depth + 1)) return false;
                value.props[key] = std::move(child);
            }
            return false;
        }
        case 0x0A: {
            if (pos_ + 4 > size_) return false;
            uint32_t count = ((uint32_t)data_[pos_] << 24) | ((uint32_t)data_[pos_ + 1] << 16) |
                             ((uint32_t)data_[pos_ + 2] << 8) | data_[pos_ + 3];
            pos_ += 4;
            value.type = AmfValue::Type::Object;
            for (uint32_t i = 0; i < count && i < 512; ++i) {
                AmfValue child;
                if (!Read(child, depth + 1)) return false;
                value.props[std::to_string(i)] = std::move(child);
            }
            return true;
        }
        case 0x05:
        case 0x06:
            value.type = AmfValue::Type::Null;
            return true;
        case 0x07:
            if (pos_ + 2 > size_) return false;
            pos_ += 2;
            value.type = AmfValue::Type::Other;
            return true;
        case 0x0B:
            if (pos_ + 10 > size_) return false;
            pos_ += 10;
            value.type = AmfValue::Type::Other;
            return true;
        case 0x10: {
            std::string name;
            if (!ReadShortString(&name)) return false;
            return Read(value, depth + 1);
        }
        default:
            value.type = AmfValue::Type::Other;
            return false;
        }
    }

private:
    bool ReadShortString(std::string* text) {
        if (pos_ + 2 > size_) return false;
        uint16_t len = (uint16_t)(((uint16_t)data_[pos_] << 8) | (uint16_t)data_[pos_ + 1]);
        pos_ += 2;
        if (pos_ + len > size_) return false;
        text->assign((const char*)data_ + pos_, len);
        pos_ += len;
        return true;
    }

    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    size_t pos_ = 0;
};

std::wstring SocketErrorText(int code) {
    wchar_t* buffer = nullptr;
    DWORD len = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                   FORMAT_MESSAGE_IGNORE_INSERTS,
                               nullptr, (DWORD)code, 0, (LPWSTR)&buffer, 0, nullptr);
    std::wstring text;
    if (len && buffer) {
        text.assign(buffer, len);
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' '))
            text.pop_back();
    }
    LocalFree(buffer);
    if (text.empty()) text = L"Mã lỗi " + std::to_wstring(code);
    return text;
}

bool ResolveUrl(const std::wstring& url, std::wstring* host, uint16_t* port, std::string* app,
                std::string* tcUrl, std::wstring* error) {
    std::wstring text = url;
    while (!text.empty() && (text.back() == L' ' || text.back() == L'\n' || text.back() == L'\r'))
        text.pop_back();
    const std::wstring prefix = L"rtmp://";
    if (text.size() <= prefix.size() ||
        _wcsnicmp(text.c_str(), prefix.c_str(), prefix.size()) != 0) {
        *error = L"Địa chỉ RTMP phải bắt đầu bằng rtmp://";
        return false;
    }
    std::wstring rest = text.substr(prefix.size());
    size_t slash = rest.find(L'/');
    std::wstring authority = slash == std::wstring::npos ? rest : rest.substr(0, slash);
    std::wstring path = slash == std::wstring::npos ? L"" : rest.substr(slash + 1);
    if (authority.empty()) {
        *error = L"Địa chỉ RTMP thiếu tên máy chủ.";
        return false;
    }
    size_t colon = authority.find(L':');
    *host = colon == std::wstring::npos ? authority : authority.substr(0, colon);
    *port = 1935;
    if (colon != std::wstring::npos) {
        int value = _wtoi(authority.substr(colon + 1).c_str());
        if (value > 0 && value < 65536) *port = (uint16_t)value;
    }
    if (host->empty()) {
        *error = L"Địa chỉ RTMP thiếu tên máy chủ.";
        return false;
    }
    std::string appUtf8 = ToUtf8(path);
    // Strip a trailing slash and query string; YouTube uses app "live2".
    size_t q = appUtf8.find('?');
    if (q != std::string::npos) appUtf8 = appUtf8.substr(0, q);
    while (!appUtf8.empty() && appUtf8.back() == '/') appUtf8.pop_back();
    if (appUtf8.empty()) appUtf8 = "live";
    *app = appUtf8;
    *tcUrl = "rtmp://" + ToUtf8(*host) + (port && *port != 1935 ? ":" + std::to_string(*port) : "") +
             "/" + *app;
    return true;
}

} // namespace

RtmpClient::~RtmpClient() { Stop(); }

bool RtmpClient::WaitForState(State wanted, int timeoutMs) {
    std::unique_lock<std::mutex> lock(stateMutex_);
    return stateCv_.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] {
        return state_ == wanted || state_ == State::Failed || stop_.load();
    }) &&
           state_ == wanted;
}

bool RtmpClient::WaitForStreamId(int timeoutMs) {
    std::unique_lock<std::mutex> lock(stateMutex_);
    return stateCv_.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                             [&] { return streamId_ != 0 || state_ == State::Failed || stop_.load(); }) &&
           streamId_ != 0;
}

void RtmpClient::SetState(State state, const std::wstring& error) {
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        state_ = state;
        if (!error.empty()) stateError_ = error;
        publishing_ = state == State::Publishing;
        alive_ = state != State::Failed && state != State::Stopped;
    }
    if (!error.empty()) lastError_ = error;
    stateCv_.notify_all();
}

HRESULT RtmpClient::ConnectSocket(const std::wstring& host, uint16_t port) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* result = nullptr;
    std::string service = std::to_string(port);
    int rc = getaddrinfo(ToUtf8(host).c_str(), service.c_str(), &hints, &result);
    if (rc != 0) {
        lastError_ = L"Không phân giải được tên máy chủ “" + host + L"”.\n" +
                     SocketErrorText(rc);
        SetState(State::Failed, lastError_);
        return E_FAIL;
    }

    HRESULT hr = E_FAIL;
    std::wstring lastError;
    for (addrinfo* entry = result; entry; entry = entry->ai_next) {
        SOCKET socketHandle = socket(entry->ai_family, entry->ai_socktype, entry->ai_protocol);
        if (socketHandle == INVALID_SOCKET) {
            lastError = SocketErrorText(WSAGetLastError());
            continue;
        }
        u_long nonBlocking = 1;
        ioctlsocket(socketHandle, FIONBIO, &nonBlocking);
        rc = connect(socketHandle, entry->ai_addr, (int)entry->ai_addrlen);
        if (rc == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS) {
                lastError = SocketErrorText(err);
                closesocket(socketHandle);
                continue;
            }
            fd_set writeSet;
            FD_ZERO(&writeSet);
            FD_SET(socketHandle, &writeSet);
            timeval timeout{8, 0};
            rc = select(0, nullptr, &writeSet, nullptr, &timeout);
            if (rc <= 0) {
                lastError = L"Hết thời gian kết nối tới máy chủ.";
                closesocket(socketHandle);
                continue;
            }
            int soError = 0;
            int size = sizeof(soError);
            getsockopt(socketHandle, SOL_SOCKET, SO_ERROR, (char*)&soError, &size);
            if (soError != 0) {
                lastError = SocketErrorText(soError);
                closesocket(socketHandle);
                continue;
            }
        }
        nonBlocking = 0;
        ioctlsocket(socketHandle, FIONBIO, &nonBlocking);
        int sendBuffer = 512 * 1024;
        setsockopt(socketHandle, SOL_SOCKET, SO_SNDBUF, (const char*)&sendBuffer, sizeof(sendBuffer));
        BOOL nodelay = TRUE;
        setsockopt(socketHandle, IPPROTO_TCP, TCP_NODELAY, (const char*)&nodelay, sizeof(nodelay));
        sock_ = (uintptr_t)socketHandle;
        hr = S_OK;
        break;
    }
    freeaddrinfo(result);
    if (FAILED(hr)) {
        if (lastError.empty()) lastError = L"Không kết nối được tới máy chủ RTMP.";
        lastError_ = lastError;
        SetState(State::Failed, lastError_);
    }
    return hr;
}

namespace {

bool RecvAll(SOCKET sock, void* buffer, size_t size, int timeoutMs, int* errorOut) {
    auto* data = static_cast<uint8_t*>(buffer);
    size_t received = 0;
    while (received < size) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(sock, &readSet);
        timeval timeout{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
        int rc = select(0, &readSet, nullptr, nullptr, &timeout);
        if (rc <= 0) {
            if (errorOut) *errorOut = rc == 0 ? WSAETIMEDOUT : WSAGetLastError();
            return false;
        }
        int got = recv(sock, (char*)data + received, (int)(size - received), 0);
        if (got <= 0) {
            if (errorOut) *errorOut = got == 0 ? WSAECONNRESET : WSAGetLastError();
            return false;
        }
        received += (size_t)got;
    }
    return true;
}

bool SendAll(SOCKET sock, const void* buffer, size_t size) {
    const uint8_t* data = static_cast<const uint8_t*>(buffer);
    size_t sent = 0;
    while (sent < size) {
        int rc = send(sock, (const char*)data + sent, (int)(size - sent), 0);
        if (rc <= 0) return false;
        sent += (size_t)rc;
    }
    return true;
}

} // namespace

HRESULT RtmpClient::Handshake() {
    SOCKET sock = (SOCKET)sock_;
    std::vector<uint8_t> c0c1(1 + 1536);
    c0c1[0] = 0x03;
    c0c1[1] = 0;
    c0c1[2] = 0;
    c0c1[3] = 0;
    c0c1[4] = 0;
    for (size_t i = 8; i < c0c1.size(); ++i) c0c1[i] = (uint8_t)(rand() & 0xFF);
    if (!SendAll(sock, c0c1.data(), c0c1.size())) {
        lastError_ = L"Không gửi được bắt tay RTMP.";
        SetState(State::Failed, lastError_);
        return E_FAIL;
    }

    std::vector<uint8_t> s0s1s2(1 + 1536 + 1536);
    int err = 0;
    if (!RecvAll(sock, s0s1s2.data(), s0s1s2.size(), 8000, &err)) {
        lastError_ = L"Máy chủ RTMP không phản hồi bắt tay.\n" + SocketErrorText(err);
        SetState(State::Failed, lastError_);
        return E_FAIL;
    }
    if (s0s1s2[0] != 0x03) {
        lastError_ = L"Máy chủ RTMP trả về phiên bản không hỗ trợ.";
        SetState(State::Failed, lastError_);
        return E_FAIL;
    }
    // Simple handshake: C2 echoes S1.
    if (!SendAll(sock, s0s1s2.data() + 1, 1536)) {
        lastError_ = L"Không gửi được C2 cho máy chủ RTMP.";
        SetState(State::Failed, lastError_);
        return E_FAIL;
    }
    return S_OK;
}

bool RtmpClient::QueueRaw(std::vector<uint8_t>&& bytes) {
    if (bytes.empty() || stop_.load()) return false;
    std::unique_lock<std::mutex> lock(queueMutex_);
    queueCv_.wait_for(lock, std::chrono::seconds(5), [&] {
        return queuedBytes_ < kMaxQueuedBytes || stop_.load() || senderStop_;
    });
    if (stop_.load() || senderStop_) return false;
    queuedBytes_ += bytes.size();
    queue_.push_back(std::move(bytes));
    lock.unlock();
    queueCv_.notify_all();
    return true;
}

bool RtmpClient::QueueChunked(uint8_t type, uint32_t streamId, uint32_t timestampMs,
                              const void* data, size_t size) {
    const uint8_t* payload = static_cast<const uint8_t*>(data);
    std::vector<uint8_t> out;
    out.reserve(size + 32);
    const uint32_t csid = type == 8 ? kCsidAudio
                          : type == 9 ? kCsidVideo
                          : type == 20 ? kCsidCommand
                                       : kCsidControl;
    const uint32_t ts = timestampMs & 0xFFFFFF;
    const bool extended = ts == 0xFFFFFF;

    if (csid < 64) {
        out.push_back((uint8_t)csid);
    } else {
        out.push_back(0);
        out.push_back((uint8_t)(csid - 64));
    }
    PutBe24(out, ts);
    PutBe24(out, (uint32_t)size);
    out.push_back(type);
    // Message stream id is little-endian.
    out.push_back((uint8_t)streamId);
    out.push_back((uint8_t)(streamId >> 8));
    out.push_back((uint8_t)(streamId >> 16));
    out.push_back((uint8_t)(streamId >> 24));
    if (extended) PutBe32(out, timestampMs);

    size_t offset = 0;
    bool first = true;
    while (offset < size || (first && size == 0)) {
        if (!first) {
            // Continuation chunk header (type 3).
            if (csid < 64) {
                out.push_back((uint8_t)(0x03 << 6 | csid));
            } else {
                out.push_back(0x03 << 6);
                out.push_back((uint8_t)(csid - 64));
            }
            if (extended) PutBe32(out, timestampMs);
        }
        size_t chunk = std::min(chunkSizeOut_, size - offset);
        if (chunk > 0) {
            out.insert(out.end(), payload + offset, payload + offset + chunk);
            offset += chunk;
        }
        first = false;
        if (size == 0) break;
    }
    messagesSent_++;
    return QueueRaw(std::move(out));
}

bool RtmpClient::WriteMessage(uint8_t type, uint32_t streamId, uint32_t timestampMs,
                              const void* data, size_t size) {
    if (!alive_.load() || stop_.load()) return false;
    if (!QueueChunked(type, streamId, timestampMs, data, size)) return false;
    bytesSent_ += size;
    return true;
}

void RtmpClient::SenderLoop() {
    SOCKET sock = (SOCKET)sock_;
    std::vector<uint8_t> bytes;
    while (true) {
        {
            std::unique_lock<std::mutex> lock(queueMutex_);
            queueCv_.wait(lock, [&] {
                return !queue_.empty() || senderStop_ || stop_.load();
            });
            if (queue_.empty()) {
                if (senderStop_ || stop_.load()) break;
                continue;
            }
            bytes = std::move(queue_.front());
            queue_.pop_front();
            queuedBytes_ -= std::min(queuedBytes_, bytes.size());
        }
        queueCv_.notify_all();
        if (!SendAll(sock, bytes.data(), bytes.size())) {
            if (!stop_.load()) {
                int err = WSAGetLastError();
                std::wstring text =
                    L"Mất kết nối khi đang phát trực tiếp.\n" + SocketErrorText(err);
                {
                    std::lock_guard<std::mutex> lock(errorMutex_);
                    lastError_ = text;
                }
                SetState(State::Failed, text);
            }
            break;
        }
    }
}

void RtmpClient::ReaderLoop() {
    SOCKET sock = (SOCKET)sock_;
    std::vector<uint8_t> buffer(16384);
    while (!stop_.load()) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(sock, &readSet);
        timeval timeout{0, 200000};
        int rc = select(0, &readSet, nullptr, nullptr, &timeout);
        if (rc < 0) break;
        if (rc == 0) continue;
        int got = recv(sock, (char*)buffer.data(), (int)buffer.size(), 0);
        if (got <= 0) {
            if (!stop_.load()) {
                int err = got == 0 ? WSAECONNRESET : WSAGetLastError();
                std::wstring text =
                    L"Máy chủ RTMP đã đóng kết nối.\n" + SocketErrorText(err);
                {
                    std::lock_guard<std::mutex> lock(errorMutex_);
                    lastError_ = text;
                }
                SetState(State::Failed, text);
            }
            break;
        }
        bytesIn_ += (uint64_t)got;
        inBuffer_.insert(inBuffer_.end(), buffer.begin(), buffer.begin() + got);
        ParseIncoming();
        if (ackWindow_ > 0 && bytesIn_ - ackedBytes_ >= (uint64_t)ackWindow_ / 2) {
            uint8_t ack[4] = {(uint8_t)(bytesIn_ >> 24), (uint8_t)(bytesIn_ >> 16),
                              (uint8_t)(bytesIn_ >> 8), (uint8_t)bytesIn_};
            QueueChunked(3, 0, 0, ack, sizeof(ack));
            ackedBytes_ = bytesIn_;
        }
    }
}

void RtmpClient::ParseIncoming() {
    size_t pos = 0;
    const size_t size = inBuffer_.size();

    auto be24 = [&](size_t at) {
        return ((uint32_t)inBuffer_[at] << 16) | ((uint32_t)inBuffer_[at + 1] << 8) |
               (uint32_t)inBuffer_[at + 2];
    };
    auto be32 = [&](size_t at) {
        return ((uint32_t)inBuffer_[at] << 24) | ((uint32_t)inBuffer_[at + 1] << 16) |
               ((uint32_t)inBuffer_[at + 2] << 8) | (uint32_t)inBuffer_[at + 3];
    };
    auto le32 = [&](size_t at) {
        return (uint32_t)inBuffer_[at] | ((uint32_t)inBuffer_[at + 1] << 8) |
               ((uint32_t)inBuffer_[at + 2] << 16) | ((uint32_t)inBuffer_[at + 3] << 24);
    };

    while (pos < size) {
        const size_t start = pos;
        const uint8_t b0 = inBuffer_[pos++];
        const uint32_t fmt = b0 >> 6;
        uint32_t csid = b0 & 0x3F;
        if (csid == 0) {
            if (pos + 1 > size) {
                pos = start;
                break;
            }
            csid = 64 + inBuffer_[pos++];
        } else if (csid == 1) {
            if (pos + 2 > size) {
                pos = start;
                break;
            }
            csid = 64 + (uint32_t)inBuffer_[pos] + (uint32_t)inBuffer_[pos + 1] * 256;
            pos += 2;
        }

        if (csid >= inChunks_.size()) inChunks_.resize(csid + 1);
        InChunk& chunk = inChunks_[csid];

        // Everything is parsed into locals first and only committed once the
        // whole chunk body is in the buffer. An incomplete chunk rewinds to
        // `start`; committing early made the re-parse add the timestamp delta
        // twice and slowly corrupted the clock.
        uint32_t ts = chunk.timestamp;
        uint32_t delta = chunk.delta;
        uint32_t length = chunk.length;
        uint8_t type = chunk.type;
        uint32_t streamId = chunk.streamId;
        bool extended = chunk.hasExtended;
        bool begins = false;

        if (fmt <= 2) {
            begins = true;
            if (fmt == 0) {
                if (pos + 11 > size) {
                    pos = start;
                    break;
                }
                uint32_t rawTs = be24(pos);
                length = be24(pos + 3);
                type = inBuffer_[pos + 6];
                streamId = le32(pos + 7);
                pos += 11;
                extended = rawTs == 0xFFFFFF;
                if (extended) {
                    if (pos + 4 > size) {
                        pos = start;
                        break;
                    }
                    rawTs = be32(pos);
                    pos += 4;
                }
                ts = rawTs;
                delta = 0;
            } else if (fmt == 1) {
                if (pos + 7 > size) {
                    pos = start;
                    break;
                }
                uint32_t rawDelta = be24(pos);
                length = be24(pos + 3);
                type = inBuffer_[pos + 6];
                pos += 7;
                extended = rawDelta == 0xFFFFFF;
                if (extended) {
                    if (pos + 4 > size) {
                        pos = start;
                        break;
                    }
                    rawDelta = be32(pos);
                    pos += 4;
                }
                delta = rawDelta;
                ts = chunk.timestamp + delta;
            } else {
                if (pos + 3 > size) {
                    pos = start;
                    break;
                }
                uint32_t rawDelta = be24(pos);
                pos += 3;
                extended = rawDelta == 0xFFFFFF;
                if (extended) {
                    if (pos + 4 > size) {
                        pos = start;
                        break;
                    }
                    rawDelta = be32(pos);
                    pos += 4;
                }
                delta = rawDelta;
                ts = chunk.timestamp + delta;
            }
        } else {
            // Type 3: continuation of the current message, or a new message
            // that reuses the previous header and advances by its delta.
            if (extended) {
                if (pos + 4 > size) {
                    pos = start;
                    break;
                }
                pos += 4;
            }
            if (!chunk.active) {
                begins = true;
                ts = chunk.timestamp + chunk.delta;
            }
        }

        const size_t have = begins ? 0 : chunk.payload.size();
        if (have > length) {
            chunk.payload.clear();
            chunk.active = false;
            continue;
        }
        const size_t want = std::min<size_t>(chunkSizeIn_, length - have);
        if (pos + want > size) {
            pos = start;
            break;
        }

        if (begins) {
            chunk.payload.clear();
            chunk.active = true;
            chunk.timestamp = ts;
            chunk.delta = delta;
            chunk.length = length;
            chunk.type = type;
            chunk.streamId = streamId;
            chunk.hasExtended = extended;
        }

        if (want > 0) {
            chunk.payload.insert(chunk.payload.end(), inBuffer_.begin() + pos,
                                 inBuffer_.begin() + pos + want);
            pos += want;
        }
        if (chunk.payload.size() >= chunk.length) {
            DispatchMessage(chunk.type, chunk.streamId, chunk.payload.data(),
                            chunk.payload.size());
            chunk.payload.clear();
            chunk.active = false;
        }
    }

    if (pos > 0) inBuffer_.erase(inBuffer_.begin(), inBuffer_.begin() + pos);
}

void RtmpClient::DispatchMessage(uint8_t type, uint32_t streamId, const uint8_t* data,
                                 size_t size) {
    switch (type) {
    case 1: {  // Set Chunk Size
        if (size >= 4) {
            chunkSizeIn_ = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
                           ((uint32_t)data[2] << 8) | data[3];
            chunkSizeIn_ &= 0x7FFFFFFF;
            if (chunkSizeIn_ == 0) chunkSizeIn_ = 128;
        }
        break;
    }
    case 3:  // Acknowledgement
        break;
    case 4: {  // User control
        if (size >= 6) {
            uint16_t event = (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
            if (event == 6) {  // PingRequest -> PingResponse
                uint8_t pong[6] = {0, 7, data[2], data[3], data[4], data[5]};
                QueueChunked(4, 0, 0, pong, sizeof(pong));
            }
        }
        break;
    }
    case 5: {  // Window acknowledgement size
        if (size >= 4) {
            ackWindow_ = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
                         ((uint32_t)data[2] << 8) | data[3];
        }
        break;
    }
    case 6: {  // Set peer bandwidth
        if (size >= 4) {
            uint32_t window = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
                              ((uint32_t)data[2] << 8) | data[3];
            uint8_t ack[4] = {(uint8_t)(window >> 24), (uint8_t)(window >> 16),
                              (uint8_t)(window >> 8), (uint8_t)window};
            ackWindow_ = window;
            QueueChunked(5, 0, 0, ack, sizeof(ack));
        }
        break;
    }
    case 20: {  // AMF0 command
        AmfReader reader(data, size);
        AmfValue first;
        if (!reader.Read(first) || first.type != AmfValue::Type::String) break;
        std::string command = first.text;
        std::vector<AmfValue> values;
        for (int i = 0; i < 8; ++i) {
            AmfValue value;
            if (!reader.Read(value)) break;
            values.push_back(std::move(value));
        }

        if (command == "_result") {
            State current;
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                current = state_;
            }
            const double txn = !values.empty() && values[0].type == AmfValue::Type::Number
                                   ? values[0].number
                                   : -1.0;
            if (current == State::Connecting) {
                SetState(State::Connected);
            } else if (txn == 4.0 && values.size() >= 3 &&
                       values[2].type == AmfValue::Type::Number && values[2].number > 0 &&
                       values[2].number < 1000000) {
                // Only createStream's reply carries the media stream id; the
                // releaseStream/FCPublish replies also arrive as _result and
                // their transaction ids must not be mistaken for one.
                std::lock_guard<std::mutex> lock(stateMutex_);
                streamId_ = (uint32_t)values[2].number;
                stateCv_.notify_all();
            }
        } else if (command == "onStatus") {
            for (const auto& value : values) {
                if (value.type != AmfValue::Type::Object) continue;
                auto codeIt = value.props.find("code");
                auto descIt = value.props.find("description");
                std::string code =
                    codeIt != value.props.end() ? codeIt->second.text : std::string();
                std::wstring description = descIt != value.props.end()
                                               ? FromUtf8(descIt->second.text)
                                               : std::wstring();
                if (code == "NetStream.Publish.Start") {
                    LogLine(L"RTMP: publish started (stream %u)", streamId_);
                    SetState(State::Publishing);
                } else if (code.rfind("NetStream.Publish.", 0) == 0 ||
                           code.rfind("NetConnection.Connect.", 0) == 0) {
                    if (code.find("Failed") != std::string::npos ||
                        code.find("Rejected") != std::string::npos ||
                        code.find("BadName") != std::string::npos ||
                        code.find("Closed") != std::string::npos) {
                        std::wstring error = L"Máy chủ từ chối phát trực tiếp (" +
                                             FromUtf8(code) + L").";
                        if (!description.empty()) error += L"\n" + description;
                        if (code.find("BadName") != std::string::npos)
                            error += L"\nHãy kiểm tra lại stream key.";
                        SetState(State::Failed, error);
                    }
                }
            }
        }
        break;
    }
    default:
        break;
    }
}

void RtmpClient::SendConnect() {
    std::vector<uint8_t> body;
    AmfString(body, "connect");
    AmfNumber(body, 1.0);
    AmfObjectStart(body);
    AmfKey(body, "app");
    AmfString(body, app_);
    AmfKey(body, "type");
    AmfString(body, "nonprivate");
    AmfKey(body, "flashVer");
    AmfString(body, "FMLE/3.0 (compatible; EasyCapture)");
    AmfKey(body, "tcUrl");
    AmfString(body, tcUrl_);
    AmfKey(body, "fpad");
    AmfBool(body, false);
    AmfKey(body, "capabilities");
    AmfNumber(body, 15.0);
    AmfKey(body, "audioCodecs");
    AmfNumber(body, 3575.0);
    AmfKey(body, "videoCodecs");
    AmfNumber(body, 252.0);
    AmfKey(body, "videoFunction");
    AmfNumber(body, 1.0);
    AmfKey(body, "objectEncoding");
    AmfNumber(body, 0.0);
    AmfObjectEnd(body);
    QueueChunked(20, 0, 0, body.data(), body.size());
}

void RtmpClient::SendCreateStream(uint32_t transactionId) {
    std::vector<uint8_t> body;
    AmfString(body, "createStream");
    AmfNumber(body, (double)transactionId);
    AmfNull(body);
    QueueChunked(20, 0, 0, body.data(), body.size());
}

void RtmpClient::SendPublish() {
    std::vector<uint8_t> body;
    AmfString(body, "publish");
    AmfNumber(body, 0.0);
    AmfNull(body);
    AmfString(body, key_);
    AmfString(body, "live");
    QueueChunked(20, streamId_, 0, body.data(), body.size());
}

uint32_t RtmpClient::StreamId() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return streamId_;
}

HRESULT RtmpClient::Publish(const std::wstring& url, const std::wstring& key) {
    Stop();
    stop_ = false;
    senderStop_ = false;
    queuedBytes_ = 0;
    chunkSizeOut_ = 128;
    chunkSizeIn_ = 128;
    ackWindow_ = 0;
    bytesIn_ = 0;
    ackedBytes_ = 0;
    bytesSent_ = 0;
    messagesSent_ = 0;
    streamId_ = 0;
    inChunks_.clear();
    inBuffer_.clear();
    lastError_.clear();
    publishing_ = false;
    alive_ = false;

    std::wstring host;
    uint16_t port = 1935;
    std::string app;
    std::string tcUrl;
    if (!ResolveUrl(url, &host, &port, &app, &tcUrl, &lastError_)) {
        SetState(State::Failed, lastError_);
        return E_INVALIDARG;
    }
    key_ = ToUtf8(key);
    if (key_.empty()) {
        lastError_ = L"Chưa nhập stream key.";
        SetState(State::Failed, lastError_);
        return E_INVALIDARG;
    }
    host_ = host;
    port_ = port;
    app_ = app;
    tcUrl_ = tcUrl;

    SetState(State::Connecting);
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        lastError_ = L"Không khởi tạo được Winsock.";
        SetState(State::Failed, lastError_);
        return E_FAIL;
    }
    wsaStarted_ = true;

    HRESULT hr = ConnectSocket(host, port);
    if (FAILED(hr)) return hr;
    hr = Handshake();
    if (FAILED(hr)) return hr;

    sender_ = std::thread([this] { SenderLoop(); });
    reader_ = std::thread([this] { ReaderLoop(); });

    // Announce a 4 KB chunk size so media messages have little header overhead.
    {
        std::vector<uint8_t> setChunk = {0, 0, 0x10, 0x00};
        QueueChunked(1, 0, 0, setChunk.data(), setChunk.size());
        chunkSizeOut_ = kOutChunkSize;
    }

    SendConnect();
    if (!WaitForState(State::Connected, 10000)) {
        std::wstring error;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            error = stateError_;
        }
        Stop();
        lastError_ = error.empty() ? L"Máy chủ RTMP không phản hồi yêu cầu kết nối." : error;
        SetState(State::Failed, lastError_);
        return E_FAIL;
    }

    std::vector<uint8_t> release;
    AmfString(release, "releaseStream");
    AmfNumber(release, 2.0);
    AmfNull(release);
    AmfString(release, key_);
    QueueChunked(20, 0, 0, release.data(), release.size());

    std::vector<uint8_t> fcPublish;
    AmfString(fcPublish, "FCPublish");
    AmfNumber(fcPublish, 3.0);
    AmfNull(fcPublish);
    AmfString(fcPublish, key_);
    QueueChunked(20, 0, 0, fcPublish.data(), fcPublish.size());

    SendCreateStream(4);
    if (!WaitForStreamId(10000)) {
        std::wstring error;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            error = stateError_;
        }
        Stop();
        lastError_ = error.empty() ? L"Máy chủ RTMP không tạo được luồng phát." : error;
        SetState(State::Failed, lastError_);
        return E_FAIL;
    }

    SendPublish();
    if (!WaitForState(State::Publishing, 12000)) {
        std::wstring error;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            error = stateError_;
        }
        Stop();
        lastError_ = error.empty()
                         ? L"Máy chủ không xác nhận phát trực tiếp.\nHãy kiểm tra stream key."
                         : error;
        SetState(State::Failed, lastError_);
        return E_FAIL;
    }

    LogLine(L"RTMP publishing started: %ls (app=%ls, key length=%zu)", url.c_str(),
            FromUtf8(app_).c_str(), key_.size());
    return S_OK;
}

void RtmpClient::Stop() {
    // Politely close the stream before tearing the socket down: servers like
    // ffmpeg's listen mode and Twitch handle a clean unpublish much better than
    // a dropped TCP connection.
    if (publishing_.load() && sock_ != (uintptr_t)-1 && !stop_.load()) {
        std::vector<uint8_t> body;
        AmfString(body, "FCUnpublish");
        AmfNumber(body, 0.0);
        AmfNull(body);
        AmfString(body, key_);
        QueueChunked(20, 0, 0, body.data(), body.size());
        body.clear();
        AmfString(body, "deleteStream");
        AmfNumber(body, 0.0);
        AmfNull(body);
        AmfNumber(body, (double)StreamId());
        QueueChunked(20, 0, 0, body.data(), body.size());
    }
    // Calling Stop twice must not wait on an already drained queue or touch a
    // closed socket, but a half-finished previous stop still has to join.
    const bool already = stop_.exchange(true);
    if (already && !sender_.joinable() && !reader_.joinable() &&
        sock_ == (uintptr_t)-1)
        return;
    {
        std::unique_lock<std::mutex> lock(queueMutex_);
        queueCv_.wait_for(lock, std::chrono::seconds(2),
                          [&] { return queue_.empty() || !alive_.load(); });
        senderStop_ = true;
    }
    queueCv_.notify_all();

    if (sock_ != (uintptr_t)-1) {
        shutdown((SOCKET)sock_, SD_BOTH);
        closesocket((SOCKET)sock_);
        sock_ = (uintptr_t)-1;
    }
    if (sender_.joinable()) sender_.join();
    if (reader_.joinable()) reader_.join();
    publishing_ = false;
    alive_ = false;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        if (state_ != State::Failed) state_ = State::Stopped;
    }
    if (wsaStarted_) {
        WSACleanup();
        wsaStarted_ = false;
    }
}

bool RtmpWriteFileTest(const std::wstring& path) { (void)path; return false; }

} // namespace ec
