#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace inotia3 {

struct MapFeature {
    uint8_t x = 0;
    uint8_t y = 0;
    uint8_t layerOrFlags = 0;
    uint8_t featureId = 0;
};

struct MapSparseTile {
    uint8_t x = 0;
    uint8_t y = 0;
    uint8_t attr = 0;
    uint8_t tileId = 0;
};

struct MapSparseLayer {
    uint8_t tag = 0;
    std::vector<MapSparseTile> tiles;
};

struct MapPortal {
    uint8_t x = 0;
    uint8_t y = 0;
    uint8_t destMapId = 0;
    uint8_t destX = 0;
    uint8_t destY = 0;
    uint8_t flagsOrDir = 0;
};

struct MapData {
    uint16_t flags = 0;
    uint8_t width = 0;
    uint8_t height = 0;
    std::vector<uint16_t> baseLayer; // width * height, big/flag-encoded tile word
    std::array<uint16_t, 5> meta{};
    uint16_t totalLayers = 0;
    std::vector<MapFeature> features;
    std::vector<MapSparseLayer> sparseLayers;
    std::vector<MapPortal> portals;

    bool parse(const std::vector<uint8_t>& data);
    bool isBlocked(int x, int y) const;
    uint16_t baseTileWord(int x, int y) const;
};

struct MemoryText {
    std::vector<std::string> strings;
    bool parse(const std::vector<uint8_t>& data);
    const std::string& get(size_t index) const;
};

struct GameTable {
    uint32_t rowCount = 0;
    uint16_t rowSize = 0;
    std::vector<uint8_t> data; // rowCount * rowSize bytes
};

struct GameDat {
    std::vector<GameTable> tables;
    bool parse(const std::vector<uint8_t>& data);
};

/// Read raw bytes from disk and decode Com2uS LZMA1 container if compressed.
bool loadAssetFile(const std::string& path, std::vector<uint8_t>& out, std::string* err = nullptr);

} // namespace inotia3
