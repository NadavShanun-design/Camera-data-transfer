#include <iostream>
#include <fstream>
#include <vector>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include "tof_data_generator.h"
#include "color_map.h"
#include "ply_loader.h"
#include "mock_star_api.h"
#include "spacewire_link.h"

// Save a color image to PPM format (simple image format)
void savePPM(const std::string& filename, const std::vector<RGB>& pixels, size_t width, size_t height) {
    std::ofstream file(filename, std::ios::binary);
    if (!file) {
        std::cerr << "Error: Could not open file " << filename << std::endl;
        return;
    }
    file << "P6\n" << width << " " << height << "\n255\n";
    for (const auto& pixel : pixels) {
        file.write(reinterpret_cast<const char*>(&pixel), 3);
    }
    std::cout << "Saved color-mapped ToF image to " << filename << std::endl;
}

int runDemo() {
    std::cout << "=== ToF Simulator - Advanced Demo ===" << std::endl;
    std::cout << "=====================================" << std::endl;
    
    // Part 1: Generate synthetic ToF image
    std::cout << "\n1. GENERATING SYNTHETIC TOF IMAGE" << std::endl;
    std::cout << "--------------------------------" << std::endl;
    
    ToFDataGenerator tofGen(64, 64, 4); // 64x64, 4 frames
    tofGen.generateFrames();
    
    // Get the first frame data
    auto frameBytes = tofGen.getFramePacket(0, 0, 64 * 64);
    
    // Convert bytes to uint16_t vector
    std::vector<uint16_t> frame16;
    for (size_t i = 0; i + 1 < frameBytes.size(); i += 2) {
        frame16.push_back(frameBytes[i] | (frameBytes[i+1] << 8));
    }
    
    std::cout << "Generated ToF frame: " << 64 << "x" << 64 << " pixels" << std::endl;
    std::cout << "Frame data range: " << *std::min_element(frame16.begin(), frame16.end()) 
              << " to " << *std::max_element(frame16.begin(), frame16.end()) << std::endl;
    
    // Convert to color-mapped image
    std::vector<RGB> colorPixels;
    float vmin = static_cast<float>(*std::min_element(frame16.begin(), frame16.end()));
    float vmax = static_cast<float>(*std::max_element(frame16.begin(), frame16.end()));
    
    for (uint16_t value : frame16) {
        colorPixels.push_back(jetColorMap(static_cast<float>(value), vmin, vmax));
    }
    
    // Save to PPM file
    savePPM("tof_image.ppm", colorPixels, 64, 64);
    
    // Part 2: Load and analyze PLY point cloud
    std::cout << "\n2. LOADING POINT CLOUD DATA" << std::endl;
    std::cout << "---------------------------" << std::endl;
    
    PLYLoader plyLoader;
    std::string plyFile = "fragment.ply";
    
    // Get PLY file information
    PLYInfo plyInfo;
    if (plyLoader.getPLYInfo(plyFile, plyInfo)) {
        std::cout << "PLY File: " << plyFile << std::endl;
        std::cout << "Format: " << plyInfo.format << std::endl;
        std::cout << "Number of points: " << plyInfo.numPoints << std::endl;
        std::cout << "Number of faces: " << plyInfo.numFaces << std::endl;
        std::cout << "Has color data: " << (plyInfo.hasColor ? "Yes" : "No") << std::endl;
        std::cout << "Bounding box:" << std::endl;
        std::cout << "  X: [" << plyInfo.minX << ", " << plyInfo.maxX << "]" << std::endl;
        std::cout << "  Y: [" << plyInfo.minY << ", " << plyInfo.maxY << "]" << std::endl;
        std::cout << "  Z: [" << plyInfo.minZ << ", " << plyInfo.maxZ << "]" << std::endl;
        
        // Load the point cloud
        if (plyLoader.loadPLY(plyFile)) {
            const auto& points = plyLoader.getPoints();
            std::cout << "Successfully loaded " << points.size() << " points" << std::endl;
            
            // Show first few points
            std::cout << "First 5 points:" << std::endl;
            for (size_t i = 0; i < std::min(size_t(5), points.size()); ++i) {
                std::cout << "  Point " << i << ": (" << points[i].x << ", " << points[i].y << ", " << points[i].z << ")" << std::endl;
            }
        } else {
            std::cout << "Failed to load point cloud data" << std::endl;
        }
    } else {
        std::cout << "Failed to read PLY file information" << std::endl;
    }
    
    // Part 3: Summary
    std::cout << "\n3. SUMMARY" << std::endl;
    std::cout << "----------" << std::endl;
    std::cout << "✓ Generated synthetic ToF image (tof_image.ppm)" << std::endl;
    std::cout << "✓ Loaded and analyzed point cloud data" << std::endl;
    std::cout << "✓ Ready for GUI integration" << std::endl;
    
    std::cout << "\nNext steps:" << std::endl;
    std::cout << "- Install Qt for GUI development" << std::endl;
    std::cout << "- Add 3D visualization capabilities" << std::endl;
    std::cout << "- Create interactive viewer for both 2D and 3D data" << std::endl;
    
    return 0;
}

void printUsage(const char* argv0) {
    std::cerr << "Usage: " << argv0 << " [--link-sim [--ber X] [--drop X] [--reorder X]\n"
              << "                    [--seed N] [--link-mbps N] [--no-arq]]\n";
}

bool parseDoubleArg(const char* flag, int& i, int argc, char** argv, double& out) {
    if (i + 1 >= argc) {
        std::cerr << "Missing value for " << flag << std::endl;
        return false;
    }
    char* end = nullptr;
    out = std::strtod(argv[++i], &end);
    if (end == argv[i] || *end != '\0') {
        std::cerr << "Invalid value for " << flag << ": " << argv[i] << std::endl;
        return false;
    }
    return true;
}

bool parseUintArg(const char* flag, int& i, int argc, char** argv, unsigned long& out) {
    if (i + 1 >= argc) {
        std::cerr << "Missing value for " << flag << std::endl;
        return false;
    }
    char* end = nullptr;
    out = std::strtoul(argv[++i], &end, 10);
    if (end == argv[i] || *end != '\0') {
        std::cerr << "Invalid value for " << flag << ": " << argv[i] << std::endl;
        return false;
    }
    return true;
}

int runLinkSim(const LinkConfig& config) {
    std::cout << "=== ToF Simulator - SpaceWire Link Lab ===" << std::endl;
    std::cout << "==========================================" << std::endl;

    ToFDataGenerator tofGen(64, 64, 4);
    auto frameBytes = tofGen.getFramePacket(0, 0, 64 * 64);

    MockStarAPI api;
    api.setVerbose(false);
    auto devices = api.getDeviceList();
    if (devices.empty()) {
        std::cerr << "No MockStarAPI devices available" << std::endl;
        return 1;
    }
    const int deviceId = devices.front().id;
    const int channelId = api.openChannelToLocalDevice(deviceId, 0);
    if (channelId < 0) {
        std::cerr << "Failed to open MockStarAPI channel" << std::endl;
        return 1;
    }

    std::cout << "Device: " << api.getDeviceTypeAsString(deviceId) << std::endl;
    std::cout << "Channel: " << channelId << std::endl;
    std::cout << "Packetizing 64x64 ToF frame over SpaceWire-style packets..." << std::endl;

    LinkResult result = transferFrame(frameBytes, 64, 64, 0, config, &api, channelId);
    api.closeChannel(channelId);

    std::vector<uint16_t> original16;
    for (size_t i = 0; i + 1 < frameBytes.size(); i += 2) {
        original16.push_back(static_cast<uint16_t>(frameBytes[i] | (frameBytes[i + 1] << 8)));
    }
    float vmin = static_cast<float>(*std::min_element(original16.begin(), original16.end()));
    float vmax = static_cast<float>(*std::max_element(original16.begin(), original16.end()));

    std::vector<RGB> colorPixels;
    colorPixels.reserve(64 * 64);
    const RGB magenta{255, 0, 255};
    for (size_t p = 0; p < 64 * 64; ++p) {
        if (!result.pixelValid[p]) {
            colorPixels.push_back(magenta);
            continue;
        }
        const uint16_t value = static_cast<uint16_t>(
            result.frameBytes[p * 2] | (result.frameBytes[p * 2 + 1] << 8));
        colorPixels.push_back(jetColorMap(static_cast<float>(value), vmin, vmax));
    }

    savePPM("received_frame.ppm", colorPixels, 64, 64);
    std::cout << "\n" << formatLinkStatsTable(config, result.stats);
    return result.stats.frameComplete || !config.arqEnabled ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc == 1) {
        return runDemo();
    }

    bool linkSim = false;
    LinkConfig config;
    // Defaults used only when --link-sim is selected.
    config.ber = 1e-5;
    config.dropRate = 0.02;
    config.reorderRate = 0.10;
    config.seed = 1;
    config.linkMbps = 200.0;
    config.arqEnabled = true;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--link-sim") {
            linkSim = true;
        } else if (arg == "--ber") {
            if (!parseDoubleArg("--ber", i, argc, argv, config.ber)) return 1;
        } else if (arg == "--drop") {
            if (!parseDoubleArg("--drop", i, argc, argv, config.dropRate)) return 1;
        } else if (arg == "--reorder") {
            if (!parseDoubleArg("--reorder", i, argc, argv, config.reorderRate)) return 1;
        } else if (arg == "--seed") {
            unsigned long seed = 0;
            if (!parseUintArg("--seed", i, argc, argv, seed)) return 1;
            config.seed = static_cast<uint32_t>(seed);
        } else if (arg == "--link-mbps") {
            if (!parseDoubleArg("--link-mbps", i, argc, argv, config.linkMbps)) return 1;
        } else if (arg == "--no-arq") {
            config.arqEnabled = false;
        } else if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            return 0;
        } else {
            std::cerr << "Unknown argument: " << arg << std::endl;
            printUsage(argv[0]);
            return 1;
        }
    }

    if (!linkSim) {
        std::cerr << "Link options require --link-sim" << std::endl;
        printUsage(argv[0]);
        return 1;
    }
    if (config.linkMbps <= 0.0) {
        std::cerr << "--link-mbps must be positive" << std::endl;
        return 1;
    }
    return runLinkSim(config);
}
