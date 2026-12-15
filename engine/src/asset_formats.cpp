#include "asset_formats.hpp"
#include "lzma_com2us.hpp"

#include <cstring>
#include <fstream>

namespace inotia3 {

namespace {

inline uint16_t readU16LE(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline int16_t readI16LE(const uint8_t* p) {
    return static_cast<int16_t>(readU16LE(p));
}

inline uint32_t readU24LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16);
}

inline uint32_t readU32LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

} // namespace

bool loadAssetFile(const std::string& path, std::vector<uint8_t>& out, std::string* err) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) {
        if (err) *err = "Failed to open file: " + path;
        return false;
    }
    std::streamsize sz = ifs.tellg();
    if (sz <= 0) {
        if (err) *err = "Empty file: " + path;
        return false;
    }
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> raw(static_cast<size_t>(sz));
    if (!ifs.read(reinterpret_cast<char*>(raw.data()), sz)) {
        if (err) *err = "Failed to read file: " + path;
        return false;
    }
    return Com2usLzma::decodeAssetContainer(raw, out, err);
}

bool MapData::parse(const std::vector<uint8_t>& data) {
    if (data.size() < 18) return false;
    size_t p = 0;
    flags = readU16LE(&data[p]); p += 2;
    width = data[p++];
    height = data[p++];
    const size_t cellCount = static_cast<size_t>(width) * height;
    if (p + cellCount * 2 + 14 > data.size()) return false;

    baseLayer.resize(cellCount);
    for (size_t i = 0; i < cellCount; ++i) {
        // Stored big-endian in base grid: high byte has flags (e.g. 0x80 blocking), low byte has tile idx
        baseLayer[i] = (static_cast<uint16_t>(data[p]) << 8) | data[p + 1];
        p += 2;
    }

    for (int i = 0; i < 5; ++i) {
        meta[i] = readU16LE(&data[p]);
        p += 2;
    }
    totalLayers = readU16LE(&data[p]); p += 2;
    uint16_t featCount = readU16LE(&data[p]); p += 2;

    if (p + static_cast<size_t>(featCount) * 4 > data.size()) return false;
    features.resize(featCount);
    for (uint16_t i = 0; i < featCount; ++i) {
        features[i] = {data[p], data[p + 1], data[p + 2], data[p + 3]};
        p += 4;
    }

    sparseLayers.clear();
    for (uint16_t l = 1; l < totalLayers; ++l) {
        if (p + 3 > data.size()) return false;
        MapSparseLayer layer;
        layer.tag = data[p];
        uint16_t cnt = readU16LE(&data[p + 1]);
        p += 3;
        if (p + static_cast<size_t>(cnt) * 4 > data.size()) return false;
        layer.tiles.resize(cnt);
        for (uint16_t j = 0; j < cnt; ++j) {
            layer.tiles[j] = {data[p], data[p + 1], data[p + 2], data[p + 3]};
            p += 4;
        }
        sparseLayers.push_back(std::move(layer));
    }

    if (p >= data.size()) return false;
    uint8_t portalCount = data[p++];
    if (p + static_cast<size_t>(portalCount) * 6 != data.size()) return false;
    portals.resize(portalCount);
    for (uint8_t i = 0; i < portalCount; ++i) {
        portals[i] = {data[p], data[p + 1], data[p + 2], data[p + 3], data[p + 4], data[p + 5]};
        p += 6;
    }
    return true;
}

bool MapData::isBlocked(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) return true;
    return (baseLayer[static_cast<size_t>(y) * width + x] & 0x8000u) != 0;
}

uint16_t MapData::baseTileWord(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) return 0;
    return baseLayer[static_cast<size_t>(y) * width + x];
}

bool MemoryText::parse(const std::vector<uint8_t>& data) {
    if (data.size() < 4) return false;
    uint32_t count = readU32LE(data.data());
    if (data.size() < 4 + static_cast<size_t>(count) * 3) return false;
    strings.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t start = readU24LE(&data[4 + i * 3]);
        uint32_t end = (i + 1 < count) ? readU24LE(&data[4 + (i + 1) * 3])
                                       : static_cast<uint32_t>(data.size());
        if (start > data.size() || end > data.size() || end < start) return false;
        while (end > start && data[end - 1] == 0) end--;
        strings[i].assign(reinterpret_cast<const char*>(&data[start]), end - start);
    }
    return true;
}

const std::string& MemoryText::get(size_t index) const {
    static const std::string kEmpty;
    return index < strings.size() ? strings[index] : kEmpty;
}

bool GameDat::parse(const std::vector<uint8_t>& data) {
    if (data.size() < 5) return false;
    uint32_t count = readU32LE(data.data());
    size_t base = 5 + static_cast<size_t>(count) * 3;
    if (base > data.size()) return false;

    tables.resize(count);
    uint32_t prevEnd = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t end = readU24LE(&data[5 + i * 3]);
        if (end < prevEnd || base + end > data.size()) return false;
        const uint8_t* tbl = &data[base + prevEnd];
        size_t tblLen = end - prevEnd;
        if (tblLen < 6) return false;

        GameTable& gt = tables[i];
        gt.rowCount = readU32LE(tbl);
        gt.rowSize = readU16LE(tbl + 4);
        if (6 + static_cast<size_t>(gt.rowCount) * gt.rowSize != tblLen) return false;
        gt.data.assign(tbl + 6, tbl + tblLen);
        prevEnd = end;
    }
    return true;
}

} // namespace inotia3
