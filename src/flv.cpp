#include "flv.h"

namespace ec {

namespace {

constexpr uint8_t kTagAudio = 8;
constexpr uint8_t kTagVideo = 9;
constexpr uint8_t kTagScript = 18;

void PutBe16(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)v);
}

void PutBe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((uint8_t)(v >> 24));
    out.push_back((uint8_t)(v >> 16));
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)v);
}

void AmfString(std::vector<uint8_t>& out, const char* text) {
    const size_t len = strlen(text);
    out.push_back(0x02);
    PutBe16(out, (uint32_t)len);
    out.insert(out.end(), text, text + len);
}

// Object property names in AMF0 have no type marker.
void AmfKey(std::vector<uint8_t>& out, const char* text) {
    const size_t len = strlen(text);
    PutBe16(out, (uint32_t)len);
    out.insert(out.end(), text, text + len);
}

void AmfNumber(std::vector<uint8_t>& out, double value) {
    uint64_t bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    out.push_back(0x00);
    for (int i = 7; i >= 0; --i) out.push_back((uint8_t)(bits >> (i * 8)));
}

void AmfBool(std::vector<uint8_t>& out, bool value) {
    out.push_back(0x01);
    out.push_back(value ? 1 : 0);
}

void AmfObjectEnd(std::vector<uint8_t>& out) {
    out.push_back(0x00);
    out.push_back(0x00);
    out.push_back(0x09);
}

// Splits Annex-B data. Returns the number of NAL units found.
size_t SplitAnnexB(const uint8_t* data, size_t size, std::vector<std::vector<uint8_t>>* nals) {
    size_t pos = 0;
    size_t start = (size_t)-1;
    while (pos + 2 < size) {
        bool sc3 = data[pos] == 0 && data[pos + 1] == 0 && data[pos + 2] == 1;
        if (sc3) {
            if (start != (size_t)-1) {
                size_t end = pos;
                while (end > start && data[end - 1] == 0) --end;
                if (end > start) nals->emplace_back(data + start, data + end);
            }
            pos += 3;
            start = pos;
            continue;
        }
        ++pos;
    }
    if (start != (size_t)-1 && start < size) {
        size_t end = size;
        while (end > start && data[end - 1] == 0) --end;
        if (end > start) nals->emplace_back(data + start, data + end);
    }
    return nals->size();
}

} // namespace

bool SplitAvcAccessUnit(const std::vector<uint8_t>& data,
                        std::vector<std::vector<uint8_t>>* nals) {
    if (!nals) return false;
    nals->clear();
    if (data.size() < 4) return false;

    const bool annexB = (data[0] == 0 && data[1] == 0 && data[2] == 1) ||
                        (data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == 1);
    if (annexB) {
        SplitAnnexB(data.data(), data.size(), nals);
        return !nals->empty();
    }

    // Length-prefixed. Trust the 4-byte lengths only while they stay inside the
    // buffer; anything else is likely Annex-B with an odd leading byte.
    size_t pos = 0;
    while (pos + 4 <= data.size()) {
        uint32_t len = ((uint32_t)data[pos] << 24) | ((uint32_t)data[pos + 1] << 16) |
                       ((uint32_t)data[pos + 2] << 8) | data[pos + 3];
        pos += 4;
        if (len == 0 || pos + len > data.size()) {
            nals->clear();
            return false;
        }
        nals->emplace_back(data.begin() + pos, data.begin() + pos + len);
        pos += len;
    }
    return !nals->empty();
}

std::vector<uint8_t> BuildAvcSequenceHeader(const std::vector<uint8_t>& sps,
                                            const std::vector<uint8_t>& pps) {
    std::vector<uint8_t> out;
    if (sps.size() < 4 || pps.empty()) return out;
    out.push_back(1);              // configurationVersion
    out.push_back(sps[1]);         // AVCProfileIndication
    out.push_back(sps[2]);         // profile_compatibility
    out.push_back(sps[3]);         // AVCLevelIndication
    out.push_back(0xFF);           // 6 bits reserved + lengthSizeMinusOne = 3
    out.push_back(0xE1);           // 3 bits reserved + numOfSPS = 1
    PutBe16(out, (uint32_t)sps.size());
    out.insert(out.end(), sps.begin(), sps.end());
    out.push_back(1);              // numOfPPS
    PutBe16(out, (uint32_t)pps.size());
    out.insert(out.end(), pps.begin(), pps.end());
    // High profiles carry a trailing profile-specific block; the encoders that
    // need it accept its absence, and adding it with guessed values breaks
    // hardware decoders, so the short form is the safe one.
    return out;
}

bool FlvMuxer::WriteMetadata(UINT width, UINT height, UINT fps, UINT videoKbps,
                             UINT audioKbps) {
    std::vector<uint8_t> body;
    AmfString(body, "onMetaData");
    body.push_back(0x08);  // ECMA array
    PutBe32(body, 10);
    AmfKey(body, "width");
    AmfNumber(body, (double)width);
    AmfKey(body, "height");
    AmfNumber(body, (double)height);
    AmfKey(body, "framerate");
    AmfNumber(body, (double)fps);
    AmfKey(body, "videocodecid");
    AmfNumber(body, 7.0);
    AmfKey(body, "videodatarate");
    AmfNumber(body, (double)videoKbps);
    AmfKey(body, "audiocodecid");
    AmfNumber(body, 10.0);
    AmfKey(body, "audiodatarate");
    AmfNumber(body, (double)audioKbps);
    AmfKey(body, "audiosamplerate");
    AmfNumber(body, 48000.0);
    AmfKey(body, "stereo");
    AmfBool(body, true);
    AmfKey(body, "encoder");
    AmfString(body, "EasyCapture");
    AmfObjectEnd(body);
    return WriteTag(kTagScript, 0, body);
}

bool FlvMuxer::WriteVideoConfig(const std::vector<uint8_t>& sps,
                                const std::vector<uint8_t>& pps) {
    std::vector<uint8_t> config = BuildAvcSequenceHeader(sps, pps);
    if (config.empty()) return false;
    std::vector<uint8_t> payload;
    payload.reserve(config.size() + 5);
    payload.push_back(0x17);  // keyframe + AVC
    payload.push_back(0x00);  // AVCPacketType = sequence header
    payload.push_back(0);
    payload.push_back(0);
    payload.push_back(0);
    payload.insert(payload.end(), config.begin(), config.end());
    return WriteTag(kTagVideo, 0, payload);
}

bool FlvMuxer::WriteVideoFrame(const std::vector<std::vector<uint8_t>>& nals, bool keyframe,
                               uint32_t timestampMs) {
    if (nals.empty()) return false;
    std::vector<uint8_t> payload;
    size_t total = 5;
    for (const auto& nal : nals) total += 4 + nal.size();
    payload.reserve(total);
    payload.push_back(keyframe ? 0x17 : 0x27);  // frame type + AVC
    payload.push_back(0x01);                    // AVCPacketType = NALU
    payload.push_back(0);                       // composition time (no B-frames)
    payload.push_back(0);
    payload.push_back(0);
    for (const auto& nal : nals) {
        PutBe32(payload, (uint32_t)nal.size());
        payload.insert(payload.end(), nal.begin(), nal.end());
    }
    return WriteTag(kTagVideo, timestampMs, payload);
}

bool FlvMuxer::WriteAudioConfig(const std::vector<uint8_t>& asc) {
    if (asc.empty()) return false;
    std::vector<uint8_t> payload;
    payload.reserve(asc.size() + 2);
    payload.push_back(0xAF);  // AAC, 44 kHz, 16-bit, stereo
    payload.push_back(0x00);  // AACPacketType = sequence header
    payload.insert(payload.end(), asc.begin(), asc.end());
    return WriteTag(kTagAudio, 0, payload);
}

bool FlvMuxer::WriteAudioFrame(const uint8_t* data, size_t size, uint32_t timestampMs) {
    if (!data || size == 0) return false;
    std::vector<uint8_t> payload;
    payload.reserve(size + 2);
    payload.push_back(0xAF);
    payload.push_back(0x01);  // AACPacketType = raw
    payload.insert(payload.end(), data, data + size);
    return WriteTag(kTagAudio, timestampMs, payload);
}

bool FlvMuxer::WriteTag(uint8_t type, uint32_t timestampMs, const std::vector<uint8_t>& payload) {
    if (!sink_) return false;
    if (payload.size() + 11 > 0xFFFFFF) return false;
    return sink_(type, timestampMs, payload.data(), payload.size());
}

} // namespace ec
