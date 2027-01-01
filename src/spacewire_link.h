#pragma once

#include <cstdint>
#include <string>
#include <vector>

class MockStarAPI;

// SpaceWire RMAP CRC-8 (ECSS-E-ST-50-52C): g(x) = x^8 + x^2 + x + 1,
// initial value 0, bytes processed least-significant bit first.
uint8_t rmapCrc8(const uint8_t* data, size_t length);
uint8_t rmapCrc8(const std::vector<uint8_t>& data);

// Header layout (little-endian multi-byte fields):
//   logical address : 1 byte
//   frame id        : 2 bytes
//   sequence number : 2 bytes
//   total count     : 2 bytes
//   payload length  : 2 bytes
// followed by payload bytes and a CRC-8 trailer over header + payload.
struct SpaceWireHeader {
    uint8_t logicalAddress = 0;
    uint16_t frameId = 0;
    uint16_t sequence = 0;
    uint16_t totalCount = 0;
    uint16_t payloadLength = 0;
};

struct SpaceWirePacket {
    SpaceWireHeader header;
    std::vector<uint8_t> payload;
    uint8_t crc = 0;

    std::vector<uint8_t> serialize() const;
    // Returns false if the buffer is truncated or the CRC does not match.
    static bool parse(const std::vector<uint8_t>& bytes, SpaceWirePacket& out, bool checkCrc = true);
};

struct LinkConfig {
    double ber = 0.0;            // bit error rate in [0, 1]
    double dropRate = 0.0;       // packet drop probability in [0, 1]
    double reorderRate = 0.0;    // probability of swapping a packet later in the batch
    uint32_t seed = 1;
    double linkMbps = 200.0;     // link rate used for transfer-time estimate
    bool arqEnabled = true;
    int maxRetries = 8;          // selective ARQ retry rounds after the first send
    size_t payloadSize = 256;    // bytes of frame data per packet
    uint8_t logicalAddress = 0xFE;
};

struct LinkStats {
    uint64_t packetsSent = 0;
    uint64_t packetsCorrupted = 0;
    uint64_t packetsDropped = 0;
    uint64_t packetsRetransmitted = 0;
    uint64_t packetsReceivedGood = 0;
    uint64_t bytesTransmitted = 0;
    uint64_t payloadBytesDelivered = 0;
    uint64_t lostPixels = 0;
    uint64_t totalPixels = 0;
    double goodputMbps = 0.0;
    double goodputRatio = 0.0;
    double transferTimeSec = 0.0;
    bool frameComplete = false;
};

struct LinkResult {
    std::vector<uint8_t> frameBytes;   // recovered little-endian uint16 pixels; missing bytes are 0
    std::vector<uint8_t> pixelValid;   // 1 if both bytes of the pixel were recovered
    LinkStats stats;
    uint16_t frameId = 0;
    size_t width = 0;
    size_t height = 0;
};

// Split a little-endian ToF frame into SpaceWire-style packets.
std::vector<SpaceWirePacket> packetizeFrame(const std::vector<uint8_t>& frameBytes,
                                            uint16_t frameId,
                                            const LinkConfig& config);

// Rebuild a frame from CRC-checked packets. payloadPresent marks recovered payload bytes.
// payloadSize is the stride used when the frame was packetized.
bool reassembleFrame(const std::vector<SpaceWirePacket>& packets,
                     size_t frameByteCount,
                     size_t payloadSize,
                     std::vector<uint8_t>& frameBytes,
                     std::vector<uint8_t>& payloadPresent);

// Send frameBytes over a seeded lossy link, optionally through MockStarAPI.
// When api/channelId are provided, surviving packets are queued with transmitPacket
// and drained with receiveQueuedPacket.
LinkResult transferFrame(const std::vector<uint8_t>& frameBytes,
                         size_t width,
                         size_t height,
                         uint16_t frameId,
                         const LinkConfig& config,
                         MockStarAPI* api = nullptr,
                         int channelId = -1);

std::string formatLinkStatsTable(const LinkConfig& config, const LinkStats& stats);
