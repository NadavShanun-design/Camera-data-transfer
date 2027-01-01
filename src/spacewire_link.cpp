#include "spacewire_link.h"
#include "mock_star_api.h"

#include <algorithm>
#include <iomanip>
#include <random>
#include <sstream>
#include <unordered_map>

namespace {

constexpr size_t kHeaderSize = 9;
constexpr size_t kCrcSize = 1;

void appendU16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

uint16_t readU16(const std::vector<uint8_t>& bytes, size_t offset) {
    return static_cast<uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
}

std::vector<uint8_t> headerBytes(const SpaceWireHeader& header) {
    std::vector<uint8_t> bytes;
    bytes.reserve(kHeaderSize);
    bytes.push_back(header.logicalAddress);
    appendU16(bytes, header.frameId);
    appendU16(bytes, header.sequence);
    appendU16(bytes, header.totalCount);
    appendU16(bytes, header.payloadLength);
    return bytes;
}

uint8_t crcOverHeaderAndPayload(const SpaceWireHeader& header, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> covered = headerBytes(header);
    covered.insert(covered.end(), payload.begin(), payload.end());
    return rmapCrc8(covered);
}

void applyBitErrors(std::vector<uint8_t>& bytes, double ber, std::mt19937& rng) {
    if (ber <= 0.0 || bytes.empty()) {
        return;
    }
    std::bernoulli_distribution flip(std::min(1.0, ber));
    for (uint8_t& byte : bytes) {
        for (int bit = 0; bit < 8; ++bit) {
            if (flip(rng)) {
                byte = static_cast<uint8_t>(byte ^ (1u << bit));
            }
        }
    }
}

void reorderPackets(std::vector<std::vector<uint8_t>>& packets, double reorderRate, std::mt19937& rng) {
    if (reorderRate <= 0.0 || packets.size() < 2) {
        return;
    }
    std::bernoulli_distribution maybeSwap(std::min(1.0, reorderRate));
    for (size_t i = 0; i + 1 < packets.size(); ++i) {
        if (!maybeSwap(rng)) {
            continue;
        }
        std::uniform_int_distribution<size_t> pick(i, packets.size() - 1);
        size_t j = pick(rng);
        if (j != i) {
            std::swap(packets[i], packets[j]);
        }
    }
}

std::vector<std::vector<uint8_t>> sendThroughLink(
    const std::vector<std::vector<uint8_t>>& outgoing,
    const LinkConfig& config,
    std::mt19937& rng,
    LinkStats& stats,
    MockStarAPI* api,
    int channelId) {
    std::bernoulli_distribution drop(std::min(1.0, std::max(0.0, config.dropRate)));
    std::vector<std::vector<uint8_t>> arrived;
    arrived.reserve(outgoing.size());

    for (const auto& packet : outgoing) {
        stats.packetsSent += 1;
        stats.bytesTransmitted += packet.size();

        std::vector<uint8_t> onWire = packet;
        if (api && channelId >= 0) {
            api->transmitPacket(channelId, onWire);
            onWire = api->receiveQueuedPacket(channelId);
        }

        if (config.dropRate > 0.0 && drop(rng)) {
            stats.packetsDropped += 1;
            continue;
        }

        applyBitErrors(onWire, config.ber, rng);
        arrived.push_back(std::move(onWire));
    }

    reorderPackets(arrived, config.reorderRate, rng);
    return arrived;
}

}  // namespace

uint8_t rmapCrc8(const uint8_t* data, size_t length) {
    // Lookup table from ECSS-E-ST-50-52C Annex A.
    static const uint8_t kRmapCrcTable[256] = {
        0x00, 0x91, 0xe3, 0x72, 0x07, 0x96, 0xe4, 0x75,
        0x0e, 0x9f, 0xed, 0x7c, 0x09, 0x98, 0xea, 0x7b,
        0x1c, 0x8d, 0xff, 0x6e, 0x1b, 0x8a, 0xf8, 0x69,
        0x12, 0x83, 0xf1, 0x60, 0x15, 0x84, 0xf6, 0x67,
        0x38, 0xa9, 0xdb, 0x4a, 0x3f, 0xae, 0xdc, 0x4d,
        0x36, 0xa7, 0xd5, 0x44, 0x31, 0xa0, 0xd2, 0x43,
        0x24, 0xb5, 0xc7, 0x56, 0x23, 0xb2, 0xc0, 0x51,
        0x2a, 0xbb, 0xc9, 0x58, 0x2d, 0xbc, 0xce, 0x5f,
        0x70, 0xe1, 0x93, 0x02, 0x77, 0xe6, 0x94, 0x05,
        0x7e, 0xef, 0x9d, 0x0c, 0x79, 0xe8, 0x9a, 0x0b,
        0x6c, 0xfd, 0x8f, 0x1e, 0x6b, 0xfa, 0x88, 0x19,
        0x62, 0xf3, 0x81, 0x10, 0x65, 0xf4, 0x86, 0x17,
        0x48, 0xd9, 0xab, 0x3a, 0x4f, 0xde, 0xac, 0x3d,
        0x46, 0xd7, 0xa5, 0x34, 0x41, 0xd0, 0xa2, 0x33,
        0x54, 0xc5, 0xb7, 0x26, 0x53, 0xc2, 0xb0, 0x21,
        0x5a, 0xcb, 0xb9, 0x28, 0x5d, 0xcc, 0xbe, 0x2f,
        0xe0, 0x71, 0x03, 0x92, 0xe7, 0x76, 0x04, 0x95,
        0xee, 0x7f, 0x0d, 0x9c, 0xe9, 0x78, 0x0a, 0x9b,
        0xfc, 0x6d, 0x1f, 0x8e, 0xfb, 0x6a, 0x18, 0x89,
        0xf2, 0x63, 0x11, 0x80, 0xf5, 0x64, 0x16, 0x87,
        0xd8, 0x49, 0x3b, 0xaa, 0xdf, 0x4e, 0x3c, 0xad,
        0xd6, 0x47, 0x35, 0xa4, 0xd1, 0x40, 0x32, 0xa3,
        0xc4, 0x55, 0x27, 0xb6, 0xc3, 0x52, 0x20, 0xb1,
        0xca, 0x5b, 0x29, 0xb8, 0xcd, 0x5c, 0x2e, 0xbf,
        0x90, 0x01, 0x73, 0xe2, 0x97, 0x06, 0x74, 0xe5,
        0x9e, 0x0f, 0x7d, 0xec, 0x99, 0x08, 0x7a, 0xeb,
        0x8c, 0x1d, 0x6f, 0xfe, 0x8b, 0x1a, 0x68, 0xf9,
        0x82, 0x13, 0x61, 0xf0, 0x85, 0x14, 0x66, 0xf7,
        0xa8, 0x39, 0x4b, 0xda, 0xaf, 0x3e, 0x4c, 0xdd,
        0xa6, 0x37, 0x45, 0xd4, 0xa1, 0x30, 0x42, 0xd3,
        0xb4, 0x25, 0x57, 0xc6, 0xb3, 0x22, 0x50, 0xc1,
        0xba, 0x2b, 0x59, 0xc8, 0xbd, 0x2c, 0x5e, 0xcf
    };
    uint8_t crc = 0;
    for (size_t i = 0; i < length; ++i) {
        crc = kRmapCrcTable[crc ^ data[i]];
    }
    return crc;
}

uint8_t rmapCrc8(const std::vector<uint8_t>& data) {
    return rmapCrc8(data.data(), data.size());
}

std::vector<uint8_t> SpaceWirePacket::serialize() const {
    std::vector<uint8_t> bytes = headerBytes(header);
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    bytes.push_back(crc);
    return bytes;
}

bool SpaceWirePacket::parse(const std::vector<uint8_t>& bytes, SpaceWirePacket& out, bool checkCrc) {
    if (bytes.size() < kHeaderSize + kCrcSize) {
        return false;
    }
    out.header.logicalAddress = bytes[0];
    out.header.frameId = readU16(bytes, 1);
    out.header.sequence = readU16(bytes, 3);
    out.header.totalCount = readU16(bytes, 5);
    out.header.payloadLength = readU16(bytes, 7);
    const size_t expected = kHeaderSize + out.header.payloadLength + kCrcSize;
    if (bytes.size() != expected) {
        return false;
    }
    out.payload.assign(bytes.begin() + static_cast<std::ptrdiff_t>(kHeaderSize),
                       bytes.begin() + static_cast<std::ptrdiff_t>(kHeaderSize + out.header.payloadLength));
    out.crc = bytes.back();
    if (checkCrc && crcOverHeaderAndPayload(out.header, out.payload) != out.crc) {
        return false;
    }
    return true;
}

std::vector<SpaceWirePacket> packetizeFrame(const std::vector<uint8_t>& frameBytes,
                                            uint16_t frameId,
                                            const LinkConfig& config) {
    const size_t payloadSize = std::max<size_t>(1, config.payloadSize);
    const size_t totalCount = frameBytes.empty() ? 0 : (frameBytes.size() + payloadSize - 1) / payloadSize;
    std::vector<SpaceWirePacket> packets;
    packets.reserve(totalCount);
    for (size_t seq = 0; seq < totalCount; ++seq) {
        const size_t offset = seq * payloadSize;
        const size_t length = std::min(payloadSize, frameBytes.size() - offset);
        SpaceWirePacket packet;
        packet.header.logicalAddress = config.logicalAddress;
        packet.header.frameId = frameId;
        packet.header.sequence = static_cast<uint16_t>(seq);
        packet.header.totalCount = static_cast<uint16_t>(totalCount);
        packet.header.payloadLength = static_cast<uint16_t>(length);
        packet.payload.assign(frameBytes.begin() + static_cast<std::ptrdiff_t>(offset),
                              frameBytes.begin() + static_cast<std::ptrdiff_t>(offset + length));
        packet.crc = crcOverHeaderAndPayload(packet.header, packet.payload);
        packets.push_back(std::move(packet));
    }
    return packets;
}

bool reassembleFrame(const std::vector<SpaceWirePacket>& packets,
                     size_t frameByteCount,
                     size_t payloadSize,
                     std::vector<uint8_t>& frameBytes,
                     std::vector<uint8_t>& payloadPresent) {
    frameBytes.assign(frameByteCount, 0);
    payloadPresent.assign(frameByteCount, 0);
    const size_t stride = std::max<size_t>(1, payloadSize);
    for (const auto& packet : packets) {
        if (packet.header.sequence >= packet.header.totalCount) {
            continue;
        }
        const size_t offset = static_cast<size_t>(packet.header.sequence) * stride;
        if (offset >= frameByteCount) {
            continue;
        }
        const size_t copyLen = std::min(packet.payload.size(), frameByteCount - offset);
        for (size_t i = 0; i < copyLen; ++i) {
            frameBytes[offset + i] = packet.payload[i];
            payloadPresent[offset + i] = 1;
        }
    }
    if (frameByteCount == 0) {
        return true;
    }
    return std::all_of(payloadPresent.begin(), payloadPresent.end(), [](uint8_t v) { return v != 0; });
}

LinkResult transferFrame(const std::vector<uint8_t>& frameBytes,
                         size_t width,
                         size_t height,
                         uint16_t frameId,
                         const LinkConfig& config,
                         MockStarAPI* api,
                         int channelId) {
    LinkResult result;
    result.width = width;
    result.height = height;
    result.frameId = frameId;
    result.stats.totalPixels = width * height;

    const auto packets = packetizeFrame(frameBytes, frameId, config);
    std::unordered_map<uint16_t, SpaceWirePacket> accepted;
    std::vector<uint16_t> needed;
    needed.reserve(packets.size());
    for (const auto& packet : packets) {
        needed.push_back(packet.header.sequence);
    }

    std::mt19937 rng(config.seed);
    const int maxRounds = config.arqEnabled ? (1 + std::max(0, config.maxRetries)) : 1;

    for (int round = 0; round < maxRounds && !needed.empty(); ++round) {
        std::vector<std::vector<uint8_t>> outgoing;
        outgoing.reserve(needed.size());
        for (uint16_t seq : needed) {
            outgoing.push_back(packets[seq].serialize());
        }
        if (round > 0) {
            result.stats.packetsRetransmitted += outgoing.size();
        }

        auto arrived = sendThroughLink(outgoing, config, rng, result.stats, api, channelId);
        for (const auto& raw : arrived) {
            SpaceWirePacket parsed;
            if (!SpaceWirePacket::parse(raw, parsed, true)) {
                result.stats.packetsCorrupted += 1;
                continue;
            }
            if (parsed.header.frameId != frameId) {
                result.stats.packetsCorrupted += 1;
                continue;
            }
            if (parsed.header.sequence >= packets.size()) {
                result.stats.packetsCorrupted += 1;
                continue;
            }
            if (accepted.find(parsed.header.sequence) == accepted.end()) {
                accepted.emplace(parsed.header.sequence, std::move(parsed));
                result.stats.packetsReceivedGood += 1;
            }
        }

        needed.clear();
        for (const auto& packet : packets) {
            if (accepted.find(packet.header.sequence) == accepted.end()) {
                needed.push_back(packet.header.sequence);
            }
        }
        if (!config.arqEnabled) {
            break;
        }
    }

    std::vector<SpaceWirePacket> goodPackets;
    goodPackets.reserve(accepted.size());
    for (const auto& packet : packets) {
        auto it = accepted.find(packet.header.sequence);
        if (it != accepted.end()) {
            goodPackets.push_back(it->second);
        }
    }

    std::vector<uint8_t> payloadPresent;
    reassembleFrame(goodPackets, frameBytes.size(), config.payloadSize, result.frameBytes, payloadPresent);

    result.pixelValid.assign(width * height, 0);
    result.stats.lostPixels = 0;
    result.stats.payloadBytesDelivered = 0;
    for (size_t i = 0; i < payloadPresent.size(); ++i) {
        if (payloadPresent[i]) {
            result.stats.payloadBytesDelivered += 1;
        }
    }
    for (size_t p = 0; p < result.pixelValid.size(); ++p) {
        const size_t b0 = p * 2;
        const size_t b1 = b0 + 1;
        const bool ok = b1 < payloadPresent.size() && payloadPresent[b0] && payloadPresent[b1];
        result.pixelValid[p] = ok ? 1 : 0;
        if (!ok) {
            result.stats.lostPixels += 1;
        }
    }
    result.stats.frameComplete = (result.stats.lostPixels == 0 && result.stats.payloadBytesDelivered == frameBytes.size());

    const double linkBps = std::max(1.0, config.linkMbps) * 1e6;
    result.stats.transferTimeSec = (static_cast<double>(result.stats.bytesTransmitted) * 8.0) / linkBps;
    if (result.stats.transferTimeSec > 0.0) {
        result.stats.goodputMbps =
            (static_cast<double>(result.stats.payloadBytesDelivered) * 8.0) / result.stats.transferTimeSec / 1e6;
    }
    if (result.stats.bytesTransmitted > 0) {
        result.stats.goodputRatio =
            static_cast<double>(result.stats.payloadBytesDelivered) / static_cast<double>(result.stats.bytesTransmitted);
    }
    return result;
}

std::string formatLinkStatsTable(const LinkConfig& config, const LinkStats& stats) {
    std::ostringstream out;
    out << std::fixed;
    out << "=== SpaceWire Link Lab stats ===\n";
    out << std::left << std::setw(24) << "BER" << config.ber << "\n";
    out << std::left << std::setw(24) << "Drop rate" << config.dropRate << "\n";
    out << std::left << std::setw(24) << "Reorder rate" << config.reorderRate << "\n";
    out << std::left << std::setw(24) << "Seed" << config.seed << "\n";
    out << std::left << std::setw(24) << "Link rate (Mbit/s)" << std::setprecision(3) << config.linkMbps << "\n";
    out << std::left << std::setw(24) << "ARQ" << (config.arqEnabled ? "on" : "off") << "\n";
    out << std::left << std::setw(24) << "Max retries" << config.maxRetries << "\n";
    out << "--------------------------------\n";
    out << std::left << std::setw(24) << "Packets sent" << stats.packetsSent << "\n";
    out << std::left << std::setw(24) << "Packets corrupted" << stats.packetsCorrupted << "\n";
    out << std::left << std::setw(24) << "Packets dropped" << stats.packetsDropped << "\n";
    out << std::left << std::setw(24) << "Packets retransmitted" << stats.packetsRetransmitted << "\n";
    out << std::left << std::setw(24) << "Packets received good" << stats.packetsReceivedGood << "\n";
    out << std::left << std::setw(24) << "Bytes transmitted" << stats.bytesTransmitted << "\n";
    out << std::left << std::setw(24) << "Payload delivered" << stats.payloadBytesDelivered << "\n";
    out << std::left << std::setw(24) << "Lost pixels" << stats.lostPixels << " / " << stats.totalPixels << "\n";
    out << std::left << std::setw(24) << "Goodput (Mbit/s)" << std::setprecision(3) << stats.goodputMbps << "\n";
    out << std::left << std::setw(24) << "Goodput ratio" << std::setprecision(3) << stats.goodputRatio << "\n";
    out << std::left << std::setw(24) << "Transfer time (ms)" << std::setprecision(3) << (stats.transferTimeSec * 1000.0) << "\n";
    out << std::left << std::setw(24) << "Frame complete" << (stats.frameComplete ? "yes" : "no") << "\n";
    return out.str();
}
