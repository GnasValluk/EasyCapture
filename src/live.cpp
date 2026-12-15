#include "live.h"

#include "flv.h"
#include "rtmp.h"

#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <wmcodecdsp.h>

namespace ec {

namespace {

// The AAC encoder MFT has no SDK CLSID constant (wmcodecdsp.h only declares
// the AACMFTEncoder class), so the well-known GUID is spelled out here.
const CLSID kClsidAacEncoder = {0x93AF0C51,
                                0x2275,
                                0x45d2,
                                {0xA3, 0x5B, 0xF2, 0xBA, 0x21, 0xCA, 0xED, 0x00}};

struct EncodedFrame {
    std::vector<uint8_t> data;
    LONGLONG ts100ns = 0;
};

void SetColorAttributes(IMFMediaType* type, bool bt709) {
    type->SetUINT32(MF_MT_YUV_MATRIX, bt709 ? MFVideoTransferMatrix_BT709
                                            : MFVideoTransferMatrix_BT601);
    type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    type->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
    type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
}

// Pulls every available output sample out of a synchronous MFT. Media
// Foundation encoders own their output buffers in some builds and ask the
// caller to supply them in others, so both cases are handled here.
HRESULT CollectOutput(IMFTransform* mft, MFT_OUTPUT_STREAM_INFO* info,
                      std::vector<EncodedFrame>* out) {
    for (int guard = 0; guard < 32; ++guard) {
        const bool provides = (info->dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) != 0;
        IMFSample* sample = nullptr;
        if (!provides) {
            HRESULT hr = MFCreateSample(&sample);
            if (FAILED(hr)) return hr;
            ComPtr<IMFMediaBuffer> buffer;
            const DWORD bytes = info->cbSize ? info->cbSize : (4u << 20);
            hr = MFCreateMemoryBuffer(bytes, &buffer);
            if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer.Get());
            if (FAILED(hr)) {
                sample->Release();
                return hr;
            }
        }

        MFT_OUTPUT_DATA_BUFFER data{};
        data.dwStreamID = 0;
        data.pSample = sample;
        DWORD status = 0;
        HRESULT hr = mft->ProcessOutput(0, 1, &data, &status);

        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) {
            if (data.pEvents) data.pEvents->Release();
            if (sample) sample->Release();
            return S_OK;
        }
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
            ComPtr<IMFMediaType> type;
            if (SUCCEEDED(mft->GetOutputAvailableType(0, 0, &type)) && type)
                mft->SetOutputType(0, type.Get(), 0);
            mft->GetOutputStreamInfo(0, info);
            if (data.pEvents) data.pEvents->Release();
            if (sample) sample->Release();
            continue;
        }
        if (FAILED(hr)) {
            if (data.pEvents) data.pEvents->Release();
            if (sample) sample->Release();
            return hr;
        }

        IMFSample* produced = data.pSample;
        if (produced) {
            ComPtr<IMFMediaBuffer> contiguous;
            if (SUCCEEDED(produced->ConvertToContiguousBuffer(&contiguous)) && contiguous) {
                BYTE* bytes = nullptr;
                DWORD length = 0;
                if (SUCCEEDED(contiguous->Lock(&bytes, nullptr, &length)) && bytes &&
                    length > 0) {
                    EncodedFrame frame;
                    frame.data.assign(bytes, bytes + length);
                    LONGLONG ts = 0;
                    produced->GetSampleTime(&ts);
                    frame.ts100ns = ts;
                    out->push_back(std::move(frame));
                    contiguous->Unlock();
                }
            }
            produced->Release();
        }
        if (data.pEvents) data.pEvents->Release();
        if (sample && sample != produced) sample->Release();
    }
    return S_OK;
}

// Media Foundation H.264 encoder (NV12 in, Annex-B/length-prefixed out).
class AvcEncoder {
public:
    ~AvcEncoder() = default;

    HRESULT Configure(UINT width, UINT height, UINT fps, UINT bitrate, bool bt709) {
        width_ = width;
        height_ = height;
        fps_ = fps;

        HRESULT hr = CoCreateInstance(CLSID_CMSH264EncoderMFT, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&mft_));
        if (FAILED(hr)) {
            LogLine(L"CLSID_CMSH264EncoderMFT unavailable: %ls", HResultToString(hr).c_str());
            return hr;
        }

        // The encoder is registered as an async MFT; this unlock lets it be
        // driven with ProcessInput/ProcessOutput from our own thread.
        ComPtr<IMFAttributes> attributes;
        if (SUCCEEDED(mft_->GetAttributes(&attributes)) && attributes)
            attributes->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK, TRUE);

        // The built-in H.264 MFT uses B-frames by default, which reorders the
        // output and breaks FLV (composition time is always 0 for live). Turn
        // them off before the media types are negotiated: the property is only
        // honoured when set prior to SetOutputType.
        ComPtr<ICodecAPI> codec;
        if (SUCCEEDED(mft_.As(&codec)) && codec) {
            VARIANT value{};
            value.vt = VT_UI4;
            value.ulVal = 0;
            HRESULT hrB = codec->SetValue(&CODECAPI_AVEncMPVDefaultBPictureCount, &value);
            if (FAILED(hrB))
                LogLine(L"H.264: unable to disable B-frames: %ls", HResultToString(hrB).c_str());
        }

        const UINT level = (width * height > 1920 * 1080 + 1920 * 1080 / 2)
                               ? eAVEncH264VLevel5_1
                               : eAVEncH264VLevel4_2;
        struct Attempt {
            bool high;
            bool useLevel;
            bool color;
            bool outputFirst;
        };
        const Attempt attempts[] = {
            {true, true, true, true},   {true, true, false, true},
            {true, false, false, true}, {false, false, false, true},
            {true, true, false, false}, {false, false, false, false},
        };
        for (const Attempt& attempt : attempts) {
            hr = ApplyTypes(attempt.high, attempt.useLevel, attempt.color, attempt.outputFirst,
                            level, bitrate, bt709);
            if (SUCCEEDED(hr)) break;
            LogLine(L"H.264 type attempt (high=%d level=%d color=%d outFirst=%d) failed: %ls",
                    attempt.high ? 1 : 0, attempt.useLevel ? 1 : 0, attempt.color ? 1 : 0,
                    attempt.outputFirst ? 1 : 0, HResultToString(hr).c_str());
        }
        if (FAILED(hr)) {
            mft_.Reset();
            return hr;
        }

        mft_->GetOutputStreamInfo(0, &outputInfo_);
        ReadSequenceHeader();
        mft_->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
        mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
        LogLine(L"H.264 encoder ready: %ux%u @ %u fps, %u bps (sequence header %zu bytes)",
                width_, height_, fps_, bitrate, sequenceHeader_.size());
        return S_OK;
    }

    HRESULT Encode(const BYTE* nv12, LONGLONG ts100ns, LONGLONG duration100ns,
                   std::vector<EncodedFrame>* out) {
        if (!mft_ || !nv12) return E_UNEXPECTED;
        const UINT yBytes = width_ * height_;
        const UINT total = yBytes + yBytes / 2;

        ComPtr<IMFMediaBuffer> buffer;
        RETURN_IF_FAILED(MFCreateMemoryBuffer(total, &buffer));
        BYTE* dst = nullptr;
        RETURN_IF_FAILED(buffer->Lock(&dst, nullptr, nullptr));
        memcpy(dst, nv12, total);
        buffer->Unlock();
        RETURN_IF_FAILED(buffer->SetCurrentLength(total));

        ComPtr<IMFSample> sample;
        RETURN_IF_FAILED(MFCreateSample(&sample));
        RETURN_IF_FAILED(sample->AddBuffer(buffer.Get()));
        RETURN_IF_FAILED(sample->SetSampleTime(ts100ns));
        if (duration100ns > 0) sample->SetSampleDuration(duration100ns);

        HRESULT hr = mft_->ProcessInput(0, sample.Get(), 0);
        if (hr == MF_E_NOTACCEPTING) {
            RETURN_IF_FAILED(CollectOutput(mft_.Get(), &outputInfo_, out));
            hr = mft_->ProcessInput(0, sample.Get(), 0);
        }
        RETURN_IF_FAILED(hr);
        return CollectOutput(mft_.Get(), &outputInfo_, out);
    }

    HRESULT Drain(std::vector<EncodedFrame>* out) {
        if (!mft_) return S_OK;
        mft_->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
        return CollectOutput(mft_.Get(), &outputInfo_, out);
    }

    // Flushing resets the encoder, so the next frame is an IDR. Used after a
    // reconnect: the server needs a keyframe before it can show anything.
    void ForceKeyframe() {
        if (!mft_) return;
        mft_->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
        mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    }

    const std::vector<uint8_t>& SequenceHeader() const { return sequenceHeader_; }

private:
    HRESULT ApplyTypes(bool high, bool useLevel, bool color, bool outputFirst, UINT level,
                       UINT bitrate, bool bt709) {
        ComPtr<IMFMediaType> outputType;
        RETURN_IF_FAILED(MFCreateMediaType(&outputType));
        RETURN_IF_FAILED(outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
        RETURN_IF_FAILED(outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AVG_BITRATE, bitrate));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
        RETURN_IF_FAILED(outputType->SetUINT32(
            MF_MT_MPEG2_PROFILE, high ? eAVEncH264VProfile_High : eAVEncH264VProfile_Main));
        if (useLevel) outputType->SetUINT32(MF_MT_MPEG2_LEVEL, level);
        // Two seconds between keyframes keeps a new viewer waiting at most that
        // long and gives the reconnect logic a recent IDR to resend.
        outputType->SetUINT32(MF_MT_MAX_KEYFRAME_SPACING, fps_ * 2);
        RETURN_IF_FAILED(
            MFSetAttributeSize(outputType.Get(), MF_MT_FRAME_SIZE, width_, height_));
        RETURN_IF_FAILED(MFSetAttributeRatio(outputType.Get(), MF_MT_FRAME_RATE, fps_, 1));
        RETURN_IF_FAILED(MFSetAttributeRatio(outputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
        if (color) SetColorAttributes(outputType.Get(), bt709);

        ComPtr<IMFMediaType> inputType;
        RETURN_IF_FAILED(MFCreateMediaType(&inputType));
        RETURN_IF_FAILED(inputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
        RETURN_IF_FAILED(inputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12));
        RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
        RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE));
        RETURN_IF_FAILED(MFSetAttributeSize(inputType.Get(), MF_MT_FRAME_SIZE, width_, height_));
        RETURN_IF_FAILED(MFSetAttributeRatio(inputType.Get(), MF_MT_FRAME_RATE, fps_, 1));
        RETURN_IF_FAILED(MFSetAttributeRatio(inputType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
        if (color) {
            SetColorAttributes(inputType.Get(), bt709);
            inputType->SetUINT32(MF_MT_VIDEO_CHROMA_SITING, MFVideoChromaSubsampling_MPEG2);
        }

        if (outputFirst) {
            RETURN_IF_FAILED(mft_->SetOutputType(0, outputType.Get(), 0));
            RETURN_IF_FAILED(mft_->SetInputType(0, inputType.Get(), 0));
        } else {
            RETURN_IF_FAILED(mft_->SetInputType(0, inputType.Get(), 0));
            RETURN_IF_FAILED(mft_->SetOutputType(0, outputType.Get(), 0));
        }
        return S_OK;
    }

    void ReadSequenceHeader() {
        ComPtr<IMFMediaType> type;
        if (FAILED(mft_->GetOutputCurrentType(0, &type)) || !type) return;
        UINT32 size = 0;
        if (FAILED(type->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &size)) || size == 0) return;
        sequenceHeader_.resize(size);
        if (SUCCEEDED(type->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER, sequenceHeader_.data(), size,
                                    &size)))
            sequenceHeader_.resize(size);
        else
            sequenceHeader_.clear();
    }

    ComPtr<IMFTransform> mft_;
    MFT_OUTPUT_STREAM_INFO outputInfo_{};
    std::vector<uint8_t> sequenceHeader_;
    UINT width_ = 0;
    UINT height_ = 0;
    UINT fps_ = 0;
};

// Media Foundation AAC-LC encoder (16-bit PCM in, raw AAC frames out).
class AacEncoder {
public:
    HRESULT Configure(UINT sampleRate, UINT channels, UINT bitrate) {
        sampleRate_ = sampleRate;
        channels_ = channels;
        const UINT32 frameSamples = 1024;

        HRESULT hr = CoCreateInstance(kClsidAacEncoder, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&mft_));
        if (FAILED(hr)) {
            LogLine(L"AAC encoder MFT unavailable: %ls", HResultToString(hr).c_str());
            return hr;
        }
        ComPtr<IMFAttributes> attributes;
        if (SUCCEEDED(mft_->GetAttributes(&attributes)) && attributes)
            attributes->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK, TRUE);

        ComPtr<IMFMediaType> outputType;
        RETURN_IF_FAILED(MFCreateMediaType(&outputType));
        RETURN_IF_FAILED(outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
        RETURN_IF_FAILED(outputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, sampleRate));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bitrate / 8));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0));
        RETURN_IF_FAILED(outputType->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29));

        ComPtr<IMFMediaType> inputType;
        RETURN_IF_FAILED(MFCreateMediaType(&inputType));
        RETURN_IF_FAILED(inputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
        RETURN_IF_FAILED(inputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM));
        RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
        RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, sampleRate));
        RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels));
        RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, channels * 2));
        RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,
                                              sampleRate * channels * 2));
        RETURN_IF_FAILED(inputType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE));

        hr = mft_->SetOutputType(0, outputType.Get(), 0);
        if (SUCCEEDED(hr)) hr = mft_->SetInputType(0, inputType.Get(), 0);
        if (FAILED(hr)) {
            hr = mft_->SetInputType(0, inputType.Get(), 0);
            if (SUCCEEDED(hr)) hr = mft_->SetOutputType(0, outputType.Get(), 0);
        }
        if (FAILED(hr)) {
            LogLine(L"AAC encoder types rejected: %ls", HResultToString(hr).c_str());
            mft_.Reset();
            return hr;
        }

        mft_->GetOutputStreamInfo(0, &outputInfo_);
        ReadAudioSpecificConfig();
        mft_->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
        mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
        LogLine(L"AAC encoder ready: %u Hz, %u ch, %u bps, ASC %zu bytes", sampleRate, channels,
                bitrate, asc_.size());
        (void)frameSamples;
        return S_OK;
    }

    HRESULT Encode(const BYTE* pcm, UINT32 frames, LONGLONG ts100ns,
                   std::vector<EncodedFrame>* out) {
        if (!mft_ || !pcm || frames == 0) return S_OK;
        const size_t incoming = (size_t)frames * channels_;
        if (pending_.empty()) pendingTs_ = ts100ns;
        pending_.insert(pending_.end(), reinterpret_cast<const int16_t*>(pcm),
                        reinterpret_cast<const int16_t*>(pcm) + incoming);

        const size_t frameSamples = 1024 * channels_;
        size_t offset = 0;
        HRESULT hr = S_OK;
        while (pending_.size() - offset >= frameSamples) {
            hr = Submit(pending_.data() + offset, pendingTs_, out);
            if (FAILED(hr)) break;
            offset += frameSamples;
            pendingTs_ += 1024LL * 10000000LL / sampleRate_;
        }
        if (offset > 0) pending_.erase(pending_.begin(), pending_.begin() + offset);
        return hr;
    }

    HRESULT Drain(std::vector<EncodedFrame>* out) {
        if (!mft_) return S_OK;
        // The encoder only emits whole 1024-sample frames; pad the tail with
        // silence so the last audio block is not lost.
        const size_t frameSamples = 1024 * channels_;
        HRESULT hr = S_OK;
        if (!pending_.empty()) {
            pending_.resize(frameSamples, 0);
            hr = Submit(pending_.data(), pendingTs_, out);
            pending_.clear();
        }
        mft_->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
        HRESULT drain = CollectOutput(mft_.Get(), &outputInfo_, out);
        return FAILED(hr) ? hr : drain;
    }

    const std::vector<uint8_t>& AudioSpecificConfig() const { return asc_; }

private:
    HRESULT Submit(const int16_t* samples, LONGLONG ts100ns, std::vector<EncodedFrame>* out) {
        const UINT32 frames = 1024;
        const DWORD bytes = frames * channels_ * 2;
        ComPtr<IMFMediaBuffer> buffer;
        RETURN_IF_FAILED(MFCreateMemoryBuffer(bytes, &buffer));
        BYTE* dst = nullptr;
        RETURN_IF_FAILED(buffer->Lock(&dst, nullptr, nullptr));
        memcpy(dst, samples, bytes);
        buffer->Unlock();
        RETURN_IF_FAILED(buffer->SetCurrentLength(bytes));

        ComPtr<IMFSample> sample;
        RETURN_IF_FAILED(MFCreateSample(&sample));
        RETURN_IF_FAILED(sample->AddBuffer(buffer.Get()));
        RETURN_IF_FAILED(sample->SetSampleTime(ts100ns));
        RETURN_IF_FAILED(sample->SetSampleDuration((LONGLONG)frames * 10000000LL / sampleRate_));

        HRESULT hr = mft_->ProcessInput(0, sample.Get(), 0);
        if (hr == MF_E_NOTACCEPTING) {
            RETURN_IF_FAILED(CollectOutput(mft_.Get(), &outputInfo_, out));
            hr = mft_->ProcessInput(0, sample.Get(), 0);
        }
        RETURN_IF_FAILED(hr);
        return CollectOutput(mft_.Get(), &outputInfo_, out);
    }

    void ReadAudioSpecificConfig() {
        ComPtr<IMFMediaType> type;
        if (SUCCEEDED(mft_->GetOutputCurrentType(0, &type)) && type) {
            UINT32 size = 0;
            if (SUCCEEDED(type->GetBlobSize(MF_MT_USER_DATA, &size)) && size > 12) {
                std::vector<BYTE> blob(size);
                if (SUCCEEDED(type->GetBlob(MF_MT_USER_DATA, blob.data(), size, &size))) {
                    blob.resize(size);
                    // HEAACWAVEINFO is 12 bytes, then the AudioSpecificConfig.
                    asc_.assign(blob.begin() + 12, blob.end());
                }
            }
        }
        if (asc_.empty()) {
            // AAC-LC, 48 kHz (index 3), stereo (2): a valid fallback.
            asc_ = {0x11, 0x90};
            LogLine(L"AAC: no AudioSpecificConfig from encoder, using AAC-LC 48k stereo");
        }
    }

    ComPtr<IMFTransform> mft_;
    MFT_OUTPUT_STREAM_INFO outputInfo_{};
    std::vector<uint8_t> asc_;
    std::vector<int16_t> pending_;
    LONGLONG pendingTs_ = 0;
    UINT sampleRate_ = 48000;
    UINT channels_ = 2;
};

} // namespace

struct LiveStreamer::Impl {
    EncoderConfig config;
    std::wstring url;
    std::wstring key;
    bool reconnect = true;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;

    AvcEncoder avc;
    AacEncoder aac;
    FlvMuxer flv;
    RtmpClient rtmp;

    struct VideoFrame {
        std::vector<uint8_t> nv12;
        LONGLONG ts100ns = 0;
    };
    struct AudioBlock {
        std::vector<int16_t> pcm;
        LONGLONG ts100ns = 0;
    };

    std::mutex queueMutex;
    std::condition_variable queueCv;
    std::deque<VideoFrame> videoQueue;
    std::deque<AudioBlock> audioQueue;
    bool stop = false;
    std::thread thread;

    std::mutex stagingMutex;
    ComPtr<ID3D11Texture2D> staging;
    UINT stagingWidth = 0;
    UINT stagingHeight = 0;

    std::vector<uint8_t> sps;
    std::vector<uint8_t> pps;
    bool headerSent = false;
    bool audioReady = false;
    LONGLONG audioEndTs = 0;

    std::atomic<uint64_t> videoFrames{0};
    std::atomic<uint64_t> audioFrames{0};
    std::atomic<uint64_t> dropped{0};
    std::atomic<uint64_t> videoBytes{0};
    std::atomic<uint64_t> audioBytes{0};
    std::atomic<uint32_t> videoKbps{0};
    std::atomic<uint32_t> audioKbps{0};
    std::atomic<uint32_t> reconnects{0};
    std::atomic<bool> failed{false};
    mutable std::mutex errorMutex;
    std::wstring error;

    static constexpr size_t kMaxVideoFrames = 6;
    static constexpr size_t kMaxAudioBlocks = 50;

    void SetError(const std::wstring& text) {
        std::lock_guard<std::mutex> lock(errorMutex);
        error = text;
    }
    std::wstring GetError() const {
        std::lock_guard<std::mutex> lock(errorMutex);
        return error;
    }

    HRESULT Start();
    void Run();
    void EncodeVideo(VideoFrame& frame);
    void EncodeAudio(AudioBlock& block);
    void SendVideo(EncodedFrame& frame);
    void SendAudio(EncodedFrame& frame);
    bool EnsureHeader();
    void UpdateStats();
    bool TryReconnect();
};

HRESULT LiveStreamer::Impl::Start() {
    const UINT64 started = GetTickCount64();
    HRESULT hr = avc.Configure(config.width, config.height, config.fps, config.bitrate,
                               config.bt709);
    if (FAILED(hr)) {
        SetError(L"Không khởi tạo được bộ mã hoá H.264 của Windows.\n" + HResultToString(hr));
        return hr;
    }
    if (config.audio) {
        hr = aac.Configure(config.sampleRate, config.channels, config.audioBitrate);
        if (FAILED(hr)) {
            // Video-only is still a valid live stream; keep going.
            config.audio = false;
            SetError(L"Không khởi tạo được bộ mã hoá AAC. Stream sẽ không có tiếng.");
        } else {
            audioReady = true;
        }
    }

    hr = rtmp.Publish(url, key);
    if (FAILED(hr)) {
        std::wstring text = rtmp.LastErrorText();
        if (text.empty()) text = L"Không kết nối được tới máy chủ RTMP.";
        SetError(text);
        return hr;
    }

    flv.SetSink([this](uint8_t type, uint32_t timestampMs, const uint8_t* data, size_t size) {
        return rtmp.WriteMessage(type, rtmp.StreamId(), timestampMs, data, size);
    });

    thread = std::thread([this] { Run(); });
    LogLine(L"Live stream ready in %llu ms (%ux%u @ %u fps, %u bps, audio=%d)",
            (unsigned long long)(GetTickCount64() - started), config.width, config.height,
            config.fps, config.bitrate, config.audio ? 1 : 0);
    return S_OK;
}

bool LiveStreamer::Impl::EnsureHeader() {
    if (headerSent) return true;
    if (sps.empty() || pps.empty()) {
        // Fall back to the parameter sets the encoder exposed on its output
        // media type, which is where MF puts them for the MP4 sink too.
        std::vector<std::vector<uint8_t>> nals;
        if (SplitAvcAccessUnit(avc.SequenceHeader(), &nals)) {
            for (auto& nal : nals) {
                if (nal.empty()) continue;
                const uint8_t type = nal[0] & 0x1F;
                if (type == 7) sps = nal;
                if (type == 8) pps = nal;
            }
        }
    }
    if (sps.empty() || pps.empty()) {
        SetError(L"Bộ mã hoá H.264 không cung cấp SPS/PPS nên không thể phát trực tiếp.");
        failed = true;
        return false;
    }

    flv.WriteMetadata(config.width, config.height, config.fps, config.bitrate / 1000,
                      config.audio ? config.audioBitrate / 1000 : 0);
    flv.WriteVideoConfig(sps, pps);
    if (audioReady && !aac.AudioSpecificConfig().empty())
        flv.WriteAudioConfig(aac.AudioSpecificConfig());
    headerSent = true;
    LogLine(L"Live: FLV sequence headers sent (SPS %zu, PPS %zu bytes)", sps.size(),
            pps.size());
    return true;
}

void LiveStreamer::Impl::SendVideo(EncodedFrame& frame) {
    std::vector<std::vector<uint8_t>> nals;
    if (!SplitAvcAccessUnit(frame.data, &nals)) {
        LogLine(L"Live: could not split an H.264 access unit (%zu bytes)", frame.data.size());
        return;
    }

    std::vector<std::vector<uint8_t>> media;
    std::vector<uint8_t> newSps;
    std::vector<uint8_t> newPps;
    bool keyframe = false;
    for (auto& nal : nals) {
        if (nal.empty()) continue;
        const uint8_t type = nal[0] & 0x1F;
        if (type == 7) {
            newSps = nal;
            continue;
        }
        if (type == 8) {
            newPps = nal;
            continue;
        }
        if (type == 9) continue;  // access unit delimiter
        if (type == 5) keyframe = true;
        media.push_back(std::move(nal));
    }
    if (!newSps.empty()) sps = std::move(newSps);
    if (!newPps.empty()) pps = std::move(newPps);

    if (!EnsureHeader()) return;
    if (media.empty()) return;  // parameter-set-only output

    const uint32_t tsMs = (uint32_t)std::max<LONGLONG>(0, frame.ts100ns / 10000);
    if (flv.WriteVideoFrame(media, keyframe, tsMs)) {
        videoFrames++;
        for (const auto& nal : media) videoBytes += nal.size() + 4;
    }
}

void LiveStreamer::Impl::SendAudio(EncodedFrame& frame) {
    if (!audioReady || !headerSent || frame.data.empty()) return;
    // MF asks for raw AAC, but some builds still prefix ADTS; strip it so the
    // FLV payload is exactly one raw access unit.
    const uint8_t* data = frame.data.data();
    size_t size = frame.data.size();
    if (size > 7 && data[0] == 0xFF && (data[1] & 0xF0) == 0xF0) {
        data += 7;
        size -= 7;
    }
    const uint32_t tsMs = (uint32_t)std::max<LONGLONG>(0, frame.ts100ns / 10000);
    if (flv.WriteAudioFrame(data, size, tsMs)) {
        audioFrames++;
        audioBytes += size;
    }
}

void LiveStreamer::Impl::EncodeVideo(VideoFrame& frame) {
    std::vector<EncodedFrame> outputs;
    const LONGLONG duration = 10000000LL / std::max<UINT>(1, config.fps);
    HRESULT hr = avc.Encode(frame.nv12.data(), frame.ts100ns, duration, &outputs);
    if (FAILED(hr)) {
        LogLine(L"Live: H.264 encode failed: %ls", HResultToString(hr).c_str());
        SetError(L"Bộ mã hoá H.264 gặp lỗi.\n" + HResultToString(hr));
        failed = true;
        return;
    }
    for (auto& output : outputs) SendVideo(output);
}

void LiveStreamer::Impl::EncodeAudio(AudioBlock& block) {
    std::vector<EncodedFrame> outputs;
    HRESULT hr = aac.Encode(reinterpret_cast<const BYTE*>(block.pcm.data()),
                            (UINT32)(block.pcm.size() / std::max<UINT>(1, config.channels)),
                            block.ts100ns, &outputs);
    if (FAILED(hr)) {
        LogLine(L"Live: AAC encode failed: %ls", HResultToString(hr).c_str());
        audioReady = false;
        return;
    }
    for (auto& output : outputs) SendAudio(output);
}

void LiveStreamer::Impl::UpdateStats() {
    static thread_local uint64_t lastTick = 0;
    static thread_local uint64_t lastVideo = 0;
    static thread_local uint64_t lastAudio = 0;
    const uint64_t now = GetTickCount64();
    if (lastTick == 0) {
        lastTick = now;
        lastVideo = videoBytes.load();
        lastAudio = audioBytes.load();
        return;
    }
    const uint64_t elapsed = now - lastTick;
    if (elapsed < 1000) return;
    const uint64_t video = videoBytes.load();
    const uint64_t audio = audioBytes.load();
    videoKbps = (uint32_t)((video - lastVideo) * 8 / elapsed);
    audioKbps = (uint32_t)((audio - lastAudio) * 8 / elapsed);
    lastVideo = video;
    lastAudio = audio;
    lastTick = now;
}

bool LiveStreamer::Impl::TryReconnect() {
    if (failed.load() || stop) return false;
    if (!rtmp.IsPublishing() || rtmp.IsAlive()) return true;

    const std::wstring reason = rtmp.LastErrorText();
    LogLine(L"Live: connection lost (%ls), reconnecting...", reason.c_str());
    SetError(reason);
    if (!reconnect) {
        failed = true;
        return false;
    }

    for (int attempt = 1; attempt <= 20 && !stop; ++attempt) {
        for (int tick = 0; tick < 20 && !stop; ++tick) Sleep(100);
        if (stop) return false;
        HRESULT hr = rtmp.Publish(url, key);
        if (SUCCEEDED(hr)) {
            reconnects++;
            headerSent = false;
            avc.ForceKeyframe();
            SetError(L"");
            LogLine(L"Live: reconnected (attempt %d)", attempt);
            return true;
        }
        LogLine(L"Live: reconnect attempt %d failed: %ls", attempt,
                rtmp.LastErrorText().c_str());
    }
    if (!stop) {
        SetError(L"Mất kết nối tới máy chủ và không thể kết nối lại.");
        failed = true;
    }
    return false;
}

void LiveStreamer::Impl::Run() {
    std::vector<EncodedFrame> drained;
    while (true) {
        VideoFrame video;
        bool haveVideo = false;
        std::vector<AudioBlock> audio;
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            queueCv.wait_for(lock, std::chrono::milliseconds(10), [&] {
                return stop || !videoQueue.empty() || !audioQueue.empty();
            });
            if (!videoQueue.empty()) {
                video = std::move(videoQueue.front());
                videoQueue.pop_front();
                haveVideo = true;
            }
            while (!audioQueue.empty() && audio.size() < 4) {
                audio.push_back(std::move(audioQueue.front()));
                audioQueue.pop_front();
            }
            if (stop && !haveVideo && audio.empty()) break;
        }

        if (haveVideo) EncodeVideo(video);
        for (auto& block : audio) EncodeAudio(block);

        if (failed.load()) break;
        TryReconnect();
        UpdateStats();
    }

    // Drain whatever the encoders still hold so the tail of the stream plays.
    drained.clear();
    if (avc.Drain(&drained) == S_OK)
        for (auto& frame : drained) SendVideo(frame);
    drained.clear();
    if (audioReady && aac.Drain(&drained) == S_OK)
        for (auto& frame : drained) SendAudio(frame);
    LogLine(L"Live: encoder drained");
}

LiveStreamer::LiveStreamer() = default;
LiveStreamer::~LiveStreamer() { Close(); }

HRESULT LiveStreamer::Open(ID3D11Device* device, ID3D11DeviceContext* context,
                           const EncoderConfig& config, const std::wstring& url,
                           const std::wstring& key, bool reconnect) {
    Close();
    if (!device || !context) return E_INVALIDARG;

    impl_ = std::make_unique<Impl>();
    Impl& impl = *impl_;
    impl.device = device;
    impl.context = context;
    impl.config = config;
    impl.url = url;
    impl.key = key;
    impl.reconnect = reconnect;

    HRESULT hr = impl.Start();
    if (FAILED(hr)) {
        {
            std::lock_guard<std::mutex> lock(errorMutex_);
            openError_ = impl.GetError();
            if (openError_.empty()) openError_ = L"Không kết nối được tới máy chủ RTMP.";
        }
        if (impl.thread.joinable()) {
            {
                std::lock_guard<std::mutex> lock(impl.queueMutex);
                impl.stop = true;
            }
            impl.queueCv.notify_all();
            impl.thread.join();
        }
        impl.rtmp.Stop();
        impl_ = nullptr;
        return hr;
    }
    {
        std::lock_guard<std::mutex> lock(errorMutex_);
        openError_.clear();
    }
    return S_OK;
}

void LiveStreamer::WriteVideo(ID3D11Texture2D* texture, LONGLONG timestamp100ns) {
    if (!impl_ || !texture) return;
    Impl& impl = *impl_;

    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    if (desc.Format != DXGI_FORMAT_NV12) return;

    {
        std::lock_guard<std::mutex> lock(impl.queueMutex);
        if (impl.stop || impl.videoQueue.size() >= Impl::kMaxVideoFrames) {
            impl.dropped++;
            return;
        }
    }

    std::lock_guard<std::mutex> stagingLock(impl.stagingMutex);
    if (!impl.staging || impl.stagingWidth != desc.Width || impl.stagingHeight != desc.Height) {
        D3D11_TEXTURE2D_DESC staging = desc;
        staging.Usage = D3D11_USAGE_STAGING;
        staging.BindFlags = 0;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        staging.MiscFlags = 0;
        impl.staging.Reset();
        if (FAILED(impl.device->CreateTexture2D(&staging, nullptr, &impl.staging)))
            return;
        impl.stagingWidth = desc.Width;
        impl.stagingHeight = desc.Height;
    }

    impl.context->CopyResource(impl.staging.Get(), texture);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(impl.context->Map(impl.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
        return;

    Impl::VideoFrame frame;
    const UINT width = desc.Width;
    const UINT height = desc.Height;
    const UINT yBytes = width * height;
    frame.nv12.resize(yBytes + yBytes / 2);
    const BYTE* src = static_cast<const BYTE*>(mapped.pData);
    for (UINT y = 0; y < height; ++y)
        memcpy(frame.nv12.data() + (size_t)y * width, src + (size_t)y * mapped.RowPitch, width);
    const BYTE* srcUV = src + (size_t)height * mapped.RowPitch;
    BYTE* dstUV = frame.nv12.data() + yBytes;
    for (UINT y = 0; y < height / 2; ++y)
        memcpy(dstUV + (size_t)y * width, srcUV + (size_t)y * mapped.RowPitch, width);
    impl.context->Unmap(impl.staging.Get(), 0);

    frame.ts100ns = timestamp100ns;
    {
        std::lock_guard<std::mutex> lock(impl.queueMutex);
        if (impl.stop || impl.videoQueue.size() >= Impl::kMaxVideoFrames) {
            impl.dropped++;
            return;
        }
        impl.videoQueue.push_back(std::move(frame));
    }
    impl.queueCv.notify_one();
}

void LiveStreamer::WriteAudio(const BYTE* pcm, UINT32 frames, LONGLONG timestamp100ns) {
    if (!impl_ || !pcm || frames == 0) return;
    Impl& impl = *impl_;
    Impl::AudioBlock block;
    block.pcm.resize((size_t)frames * 2);
    memcpy(block.pcm.data(), pcm, block.pcm.size() * sizeof(int16_t));
    block.ts100ns = timestamp100ns;
    {
        std::lock_guard<std::mutex> lock(impl.queueMutex);
        if (impl.stop || impl.audioQueue.size() >= Impl::kMaxAudioBlocks) {
            impl.dropped++;
            return;
        }
        impl.audioQueue.push_back(std::move(block));
    }
    impl.queueCv.notify_one();
}

void LiveStreamer::Close() {
    if (!impl_) return;
    Impl& impl = *impl_;
    {
        std::lock_guard<std::mutex> lock(impl.queueMutex);
        impl.stop = true;
    }
    impl.queueCv.notify_all();
    if (impl.thread.joinable()) impl.thread.join();
    impl.rtmp.Stop();
    impl.flv.Reset();

    LogLine(L"Live stopped: %llu video, %llu audio, %llu dropped, %u reconnects, %ls",
            (unsigned long long)impl.videoFrames.load(),
            (unsigned long long)impl.audioFrames.load(),
            (unsigned long long)impl.dropped.load(), impl.reconnects.load(),
            impl.GetError().c_str());
    impl_ = nullptr;
}

bool LiveStreamer::IsOpen() const { return impl_ != nullptr; }

bool LiveStreamer::Failed() const { return impl_ && impl_->failed.load(); }

std::wstring LiveStreamer::LastError() const {
    if (impl_) {
        const std::wstring text = impl_->GetError();
        if (!text.empty()) return text;
    }
    std::lock_guard<std::mutex> lock(errorMutex_);
    return openError_;
}

LiveInfo LiveStreamer::Info() const {
    LiveInfo info;
    if (!impl_) return info;
    const Impl& impl = *impl_;
    info.bytes = impl.rtmp.BytesSent();
    info.videoFrames = impl.videoFrames.load();
    info.audioFrames = impl.audioFrames.load();
    info.dropped = impl.dropped.load();
    info.videoKbps = impl.videoKbps.load();
    info.audioKbps = impl.audioKbps.load();
    info.reconnects = impl.reconnects.load();
    info.publishing = impl.rtmp.IsPublishing();
    info.error = impl.GetError();
    return info;
}

} // namespace ec
