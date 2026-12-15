#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace inotia3 {

/// Self-contained LZMA1 decoder for Com2uS asset containers (no external liblzma needed).
class Com2usLzma {
public:
    /// Decode raw LZMA1 bitstream given 5-byte LZMA properties and exact uncompressed size.
    static bool decodeRaw(const uint8_t* stream, size_t streamLen,
                          const uint8_t props[5], uint32_t outSize,
                          std::vector<uint8_t>& out, std::string* err = nullptr);

    /// Decode a top-level `game_res/*.dat.jpg` or `*.pngi.jpg` buffer (handles all Com2uS variants).
    static bool decodeAssetContainer(const std::vector<uint8_t>& raw,
                                     std::vector<uint8_t>& out,
                                     std::string* err = nullptr);
};

} // namespace inotia3
