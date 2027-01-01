#include "mock_star_api.h"
#include "spacewire_link.h"
#include "tof_data_generator.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

std::vector<uint8_t> frameBytesFromGenerator(const ToFDataGenerator& gen, size_t frameIdx) {
    return gen.getFramePacket(frameIdx, 0, gen.getWidth() * gen.getHeight());
}

void testCrc8KnownVector() {
    const uint8_t pattern[] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    const uint8_t crc = rmapCrc8(pattern, sizeof(pattern));
    assert(crc == 0xB0);

    const uint8_t emptyCrc = rmapCrc8(nullptr, 0);
    assert(emptyCrc == 0x00);

    std::cout << "PASS crc8 known vector\n";
}

void testPacketizeReassembleExact() {
    ToFDataGenerator gen(64, 64, 1);
    const auto original = frameBytesFromGenerator(gen, 0);

    LinkConfig config;
    config.payloadSize = 256;
    const auto packets = packetizeFrame(original, 0, config);
    assert(!packets.empty());

    std::vector<uint8_t> recovered;
    std::vector<uint8_t> present;
    const bool complete = reassembleFrame(packets, original.size(), config.payloadSize, recovered, present);
    assert(complete);
    assert(recovered == original);

    LinkConfig clean;
    clean.ber = 0.0;
    clean.dropRate = 0.0;
    clean.reorderRate = 0.0;
    clean.arqEnabled = true;
    clean.seed = 1;
    MockStarAPI api;
    api.setVerbose(false);
    const int channel = api.openChannelToLocalDevice(0, 0);
    assert(channel >= 0);
    const LinkResult result = transferFrame(original, 64, 64, 0, clean, &api, channel);
    api.closeChannel(channel);
    assert(result.stats.frameComplete);
    assert(result.frameBytes == original);
    assert(result.stats.packetsDropped == 0);
    assert(result.stats.packetsCorrupted == 0);

    std::cout << "PASS packetize/reassemble exact frame\n";
}

void testSameSeedSameResult() {
    ToFDataGenerator gen(64, 64, 1);
    const auto original = frameBytesFromGenerator(gen, 0);

    LinkConfig config;
    config.ber = 1e-4;
    config.dropRate = 0.08;
    config.reorderRate = 0.25;
    config.seed = 7;
    config.arqEnabled = false;
    config.linkMbps = 200.0;

    const LinkResult a = transferFrame(original, 64, 64, 0, config);
    const LinkResult b = transferFrame(original, 64, 64, 0, config);

    assert(a.frameBytes == b.frameBytes);
    assert(a.pixelValid == b.pixelValid);
    assert(a.stats.packetsSent == b.stats.packetsSent);
    assert(a.stats.packetsCorrupted == b.stats.packetsCorrupted);
    assert(a.stats.packetsDropped == b.stats.packetsDropped);
    assert(a.stats.packetsRetransmitted == b.stats.packetsRetransmitted);
    assert(a.stats.lostPixels == b.stats.lostPixels);
    assert(a.stats.payloadBytesDelivered == b.stats.payloadBytesDelivered);

    std::cout << "PASS same seed same result\n";
}

void testArqRecoversModerateBer() {
    ToFDataGenerator gen(64, 64, 1);
    const auto original = frameBytesFromGenerator(gen, 0);

    LinkConfig config;
    config.ber = 5e-5;
    config.dropRate = 0.03;
    config.reorderRate = 0.15;
    config.seed = 42;
    config.arqEnabled = true;
    config.maxRetries = 16;
    config.linkMbps = 200.0;

    MockStarAPI api;
    api.setVerbose(false);
    const int channel = api.openChannelToLocalDevice(0, 1);
    assert(channel >= 0);
    const LinkResult result = transferFrame(original, 64, 64, 0, config, &api, channel);
    api.closeChannel(channel);

    assert(result.stats.frameComplete);
    assert(result.frameBytes == original);
    assert(result.stats.lostPixels == 0);
    // Moderate impairments should have caused some repair work or at least a full send.
    assert(result.stats.packetsSent >= 32);

    std::cout << "PASS ARQ recovers moderate BER\n";
}

void testNoArqDropsCountLoss() {
    ToFDataGenerator gen(64, 64, 1);
    const auto original = frameBytesFromGenerator(gen, 0);

    LinkConfig config;
    config.ber = 0.0;
    config.dropRate = 0.30;
    config.reorderRate = 0.0;
    config.seed = 3;
    config.arqEnabled = false;
    config.maxRetries = 0;

    const LinkResult result = transferFrame(original, 64, 64, 0, config);
    assert(result.stats.packetsDropped > 0);
    assert(result.stats.lostPixels > 0);
    assert(!result.stats.frameComplete);
    assert(result.frameBytes != original);
    assert(result.stats.packetsRetransmitted == 0);
    assert(result.stats.packetsSent == 32);

    std::cout << "PASS no-ARQ drops detect and count loss\n";
}

}  // namespace

int main() {
    testCrc8KnownVector();
    testPacketizeReassembleExact();
    testSameSeedSameResult();
    testArqRecoversModerateBer();
    testNoArqDropsCountLoss();
    std::cout << "All SpaceWire Link Lab tests passed\n";
    return 0;
}
