#include "ui_assets.hpp"

#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace inotia3 {

namespace {

uint32_t readU32BE(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

uint8_t paethPredictor(int a, int b, int c) {
    int p = a + b - c;
    int pa = std::abs(p - a);
    int pb = std::abs(p - b);
    int pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return static_cast<uint8_t>(a);
    if (pb <= pc) return static_cast<uint8_t>(b);
    return static_cast<uint8_t>(c);
}

std::string resolveCaseInsensitive(const std::string& dir, const char* filename) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path exact = fs::path(dir) / filename;
    if (fs::exists(exact, ec)) return exact.string();

    std::string target = filename;
    std::transform(target.begin(), target.end(), target.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const auto& entry : fs::directory_iterator(fs::path(dir), ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string name = entry.path().filename().string();
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (name == target) return entry.path().string();
    }
    return exact.string();
}

bool decodePngRgba(const std::string& path, int& outW, int& outH, std::vector<uint8_t>& outRgba) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) return false;
    std::streamsize sz = ifs.tellg();
    if (sz < 32) return false;
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> file(static_cast<size_t>(sz));
    if (!ifs.read(reinterpret_cast<char*>(file.data()), sz)) return false;

    static constexpr uint8_t kSig[8] = {0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au};
    if (std::memcmp(file.data(), kSig, 8) != 0) return false;

    uint32_t w = 0, h = 0;
    uint8_t bitDepth = 0, colorType = 0;
    bool gotIhdr = false;
    std::vector<uint8_t> compressed;

    size_t off = 8;
    while (off + 12 <= file.size()) {
        uint32_t len = readU32BE(&file[off]);
        const uint8_t* tag = &file[off + 4];
        size_t dataOff = off + 8;
        if (dataOff + len + 4 > file.size()) break;

        if (std::memcmp(tag, "IHDR", 4) == 0 && len >= 13) {
            w = readU32BE(&file[dataOff]);
            h = readU32BE(&file[dataOff + 4]);
            bitDepth = file[dataOff + 8];
            colorType = file[dataOff + 9];
            gotIhdr = true;
        } else if (std::memcmp(tag, "IDAT", 4) == 0 && len > 0) {
            compressed.insert(compressed.end(), file.begin() + dataOff, file.begin() + dataOff + len);
        } else if (std::memcmp(tag, "IEND", 4) == 0) {
            break;
        }
        off = dataOff + len + 4;
    }

    if (!gotIhdr || w == 0 || h == 0 || w > 4096 || h > 4096 || bitDepth != 8) return false;
    if (colorType != 6 && colorType != 2) return false;
    if (compressed.empty()) return false;

    const size_t bpp = (colorType == 6) ? 4u : 3u;
    const size_t stride = static_cast<size_t>(w) * bpp;
    const size_t rawExpected = static_cast<size_t>(h) * (stride + 1u);
    std::vector<uint8_t> raw(rawExpected);

    z_stream zs{};
    zs.next_in = compressed.data();
    zs.avail_in = static_cast<uInt>(compressed.size());
    zs.next_out = raw.data();
    zs.avail_out = static_cast<uInt>(raw.size());

    if (inflateInit(&zs) != Z_OK) return false;
    int zrc = inflate(&zs, Z_FINISH);
    size_t decodedBytes = zs.total_out;
    inflateEnd(&zs);
    if ((zrc != Z_STREAM_END && zrc != Z_OK) || decodedBytes < rawExpected) {
        return false;
    }

    std::vector<uint8_t> recon(static_cast<size_t>(h) * stride, 0);
    for (uint32_t y = 0; y < h; ++y) {
        uint8_t filter = raw[static_cast<size_t>(y) * (stride + 1u)];
        const uint8_t* srcRow = &raw[static_cast<size_t>(y) * (stride + 1u) + 1u];
        uint8_t* dstRow = &recon[static_cast<size_t>(y) * stride];
        const uint8_t* prevRow = (y > 0) ? &recon[static_cast<size_t>(y - 1u) * stride] : nullptr;

        for (size_t x = 0; x < stride; ++x) {
            uint8_t val = srcRow[x];
            uint8_t a = (x >= bpp) ? dstRow[x - bpp] : 0u;
            uint8_t b = prevRow ? prevRow[x] : 0u;
            uint8_t c = (prevRow && x >= bpp) ? prevRow[x - bpp] : 0u;
            switch (filter) {
                case 0: break;
                case 1: val = static_cast<uint8_t>(val + a); break;
                case 2: val = static_cast<uint8_t>(val + b); break;
                case 3: val = static_cast<uint8_t>(val + ((static_cast<int>(a) + static_cast<int>(b)) >> 1)); break;
                case 4: val = static_cast<uint8_t>(val + paethPredictor(a, b, c)); break;
                default: return false;
            }
            dstRow[x] = val;
        }
    }

    outW = static_cast<int>(w);
    outH = static_cast<int>(h);
    if (colorType == 6) {
        outRgba = std::move(recon);
    } else {
        outRgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
        for (size_t i = 0, n = static_cast<size_t>(w) * static_cast<size_t>(h); i < n; ++i) {
            outRgba[i * 4u + 0u] = recon[i * 3u + 0u];
            outRgba[i * 4u + 1u] = recon[i * 3u + 1u];
            outRgba[i * 4u + 2u] = recon[i * 3u + 2u];
            outRgba[i * 4u + 3u] = 255u;
        }
    }
    return true;
}

SDL_Texture* createTexFromRgba(SDL_Renderer* ren, int w, int h, const std::vector<uint8_t>& rgba) {
    if (!ren || w <= 0 || h <= 0 || rgba.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) {
        return nullptr;
    }
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!tex) return nullptr;
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_UpdateTexture(tex, nullptr, rgba.data(), w * 4);
    return tex;
}

struct DecodedSheet {
    int w = 0;
    int h = 0;
    std::vector<uint8_t> rgba;
    bool loaded = false;
};

DecodedSheet loadSheet(const std::string& resDir, const char* filename) {
    DecodedSheet s;
    std::string path = resolveCaseInsensitive(resDir, filename);
    s.loaded = decodePngRgba(path, s.w, s.h, s.rgba);
    if (!s.loaded) {
        std::cerr << "[UiAssets] Warning: could not decode " << path << "\n";
    }
    return s;
}

} // namespace

bool UiAssets::init(const std::string& resDir, SDL_Renderer* botRen) {
    shutdown();
    botRen_ = botRen;

    DecodedSheet skill = loadSheet(resDir, "skillicon.png.jpg");
    DecodedSheet item1 = loadSheet(resDir, "Item1.png.jpg");
    DecodedSheet item2 = loadSheet(resDir, "Item2.png.jpg");

    if (botRen_) {
        if (skill.loaded) botSkill_ = createTexFromRgba(botRen_, skill.w, skill.h, skill.rgba);
        if (item1.loaded) botItem1_ = createTexFromRgba(botRen_, item1.w, item1.h, item1.rgba);
        if (item2.loaded) botItem2_ = createTexFromRgba(botRen_, item2.w, item2.h, item2.rgba);
    }

    return hasSkillIcons() || hasItemIcons();
}

void UiAssets::shutdown() {
    auto destroyTex = [](SDL_Texture*& t) {
        if (t) {
            SDL_DestroyTexture(t);
            t = nullptr;
        }
    };
    destroyTex(botSkill_);
    destroyTex(botItem1_);
    destroyTex(botItem2_);
    botRen_ = nullptr;
}

SDL_Texture* UiAssets::itemTexFor(SDL_Renderer* ren, int itemIconId) const {
    if (!ren || itemIconId < 0 || itemIconId >= 450) return nullptr;
    return (itemIconId >= 225) ? botItem2_ : botItem1_;
}

bool UiAssets::copyWithTint(SDL_Renderer* ren, SDL_Texture* tex,
                            const SDL_Rect& src, const SDL_Rect& dst, bool dimmed) {
    if (!ren || !tex || dst.w <= 0 || dst.h <= 0) return false;
    if (dimmed) {
        SDL_SetTextureColorMod(tex, 130, 120, 110);
        SDL_SetTextureAlphaMod(tex, 175);
    }
    SDL_RenderCopy(ren, tex, &src, &dst);
    if (dimmed) {
        SDL_SetTextureColorMod(tex, 255, 255, 255);
        SDL_SetTextureAlphaMod(tex, 255);
    }
    return true;
}

bool UiAssets::drawSkillIconByIndex(SDL_Renderer* ren, int iconIdx,
                                    const SDL_Rect& dst, bool dimmed) const {
    if (!ren || !botSkill_ || iconIdx < 0 || iconIdx >= 96) return false;
    int col = iconIdx & 7;
    int row = iconIdx >> 3;
    SDL_Rect src{col * 39 + 1, row * 39, 38, 38};
    return copyWithTint(ren, botSkill_, src, dst, dimmed);
}

bool UiAssets::drawItemIcon(SDL_Renderer* ren, int itemIconId,
                            const SDL_Rect& dst, bool dimmed) const {
    SDL_Texture* tex = itemTexFor(ren, itemIconId);
    if (!tex || itemIconId < 0 || itemIconId >= 450) return false;
    int local = (itemIconId >= 225) ? (itemIconId - 225) : itemIconId;
    int col = local % 15;
    int row = local / 15;
    SDL_Rect src{col * 33, row * 33, 33, 33};
    return copyWithTint(ren, tex, src, dst, dimmed);
}

bool UiAssets::drawMiniPortrait(SDL_Renderer* ren, int portraitIdx, bool activeColor,
                                const SDL_Rect& dst) const {
    if (!ren || !botSkill_) return false;
    int clamped = std::clamp(portraitIdx, 0, 19);
    int row = clamped % 10;
    int col = clamped / 10;
    int baseX = activeColor ? 323 : 405;
    SDL_Rect src{baseX + col * 41, 2 + row * 46, 40, 45};
    return copyWithTint(ren, botSkill_, src, dst, false);
}

} // namespace inotia3
