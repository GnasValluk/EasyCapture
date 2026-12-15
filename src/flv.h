#pragma once

#include "common.h"

namespace ec {

// Splits one H.264 access unit into NAL units. Accepts both Annex-B
// (00 00 01 / 00 00 00 01 start codes) and length-prefixed (AVCC) input, which
// is what Media Foundation encoders are known to emit depending on build.
bool SplitAvcAccessUnit(const std::vector<uint8_t>& data,
                        std::vector<std::vector<uint8_t>>* nals);

// AVCDecoderConfigurationRecord (ISO/IEC 14496-15) used as the FLV video
// sequence header. Takes the first SPS/PPS pair emitted by the encoder.
std::vector<uint8_t> BuildAvcSequenceHeader(const std::vector<uint8_t>& sps,
                                            const std::vector<uint8_t>& pps);

// Minimal FLV 1.0 muxer for RTMP publishing: header, onMetaData, AVC/AAC
// sequence headers and media tags. No file I/O and no buffering beyond one tag.
class FlvMuxer {
public:
    // type: 8 = audio, 9 = video, 18 = script; data is the RTMP message body
    // (the FLV tag payload without tag header or previous-tag-size, which is
    // what RTMP carries). Returns false when the sink itself failed: that is
    // the only reason to stop a live stream.
    using SinkFn = std::function<bool(uint8_t type, uint32_t timestampMs, const uint8_t* data,
                                      size_t size)>;

    void SetSink(SinkFn sink) { sink_ = std::move(sink); }
    void Reset() { sink_ = nullptr; }

    bool WriteMetadata(UINT width, UINT height, UINT fps, UINT videoKbps, UINT audioKbps);
    bool WriteVideoConfig(const std::vector<uint8_t>& sps, const std::vector<uint8_t>& pps);
    bool WriteVideoFrame(const std::vector<std::vector<uint8_t>>& nals, bool keyframe,
                         uint32_t timestampMs);
    bool WriteAudioConfig(const std::vector<uint8_t>& asc);
    bool WriteAudioFrame(const uint8_t* data, size_t size, uint32_t timestampMs);

private:
    bool WriteTag(uint8_t type, uint32_t timestampMs, const std::vector<uint8_t>& payload);

    SinkFn sink_;
};

} // namespace ec
