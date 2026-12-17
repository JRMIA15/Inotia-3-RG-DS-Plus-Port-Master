#pragma once

#include "hle_arm_cpu.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace inotia3 {

struct GlesTexture {
    uint32_t id = 0;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    uint32_t minFilter = 0x2600u;
    uint32_t magFilter = 0x2600u;
    uint32_t wrapS = 0x2901u;
    uint32_t wrapT = 0x2901u;
    bool dirty = false;
};

void decodePixelsToRgba(const uint8_t* src,
                        size_t srcLen,
                        int width,
                        int height,
                        uint32_t format,
                        uint32_t type,
                        std::vector<uint8_t>& out);

class Gles1Hle {
public:
    int width = 480;
    int height = 320;
    std::vector<uint8_t> framebuffer; // width * height * 4 in RGBA8 byte order (SDL_PIXELFORMAT_RGBA32)
    std::unordered_map<uint32_t, GlesTexture> textures;
    uint64_t drawCalls = 0;
    uint64_t totalTriangles = 0;

    Gles1Hle(ArmCpu& cpu, int width = 480, int height = 320);

    void resizeFramebuffer(int w, int h);
    std::optional<TrapHandler> resolveFunction(const std::string& name) const;
    std::vector<uint8_t> serializeState() const;
    bool deserializeState(const uint8_t* data, size_t len);

private:
    struct VertexArrayState {
        int size = 3;
        uint32_t type = 0x1406u; // GL_FLOAT
        int stride = 0;
        uint32_t ptr = 0;
        bool enabled = false;
    };

    using Mat4 = std::array<float, 16>;

    ArmCpu& cpu_;

    std::array<float, 4> clearColor_{0.0f, 0.0f, 0.0f, 1.0f};
    std::array<float, 4> color_{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<int, 4> viewport_{0, 0, 480, 320};
    std::array<int, 4> scissorBox_{0, 0, 480, 320};

    bool texture2DEnabled_ = false;
    bool blendEnabled_ = false;
    uint32_t blendSrc_ = 1u;
    uint32_t blendDst_ = 0u;
    bool alphaTestEnabled_ = false;
    uint32_t alphaFunc_ = 0x0207u; // GL_ALWAYS
    float alphaRef_ = 0.0f;
    bool scissorEnabled_ = false;
    uint32_t texEnvMode_ = 0x2100u; // GL_MODULATE

    uint32_t matrixMode_ = 0x1700u; // GL_MODELVIEW
    std::vector<Mat4> modelviewStack_;
    std::vector<Mat4> projectionStack_;
    std::vector<Mat4> textureStack_;

    VertexArrayState vertexArray_{3, 0x1406u, 0, 0, false};
    VertexArrayState texCoordArray_{2, 0x1406u, 0, 0, false};
    VertexArrayState colorArray_{4, 0x1401u, 0, 0, false};

    uint32_t nextTexId_ = 1;
    uint32_t boundTexId_ = 0;
    const GlesTexture* boundTexPtr_ = nullptr;
    uint32_t activeClientTex_ = 0x84c0u; // GL_TEXTURE0
    Mat4 cachedMvp_{};
    bool mvpDirty_ = true;
    std::vector<uint16_t> indexScratch_;
    std::vector<uint8_t> texSubScratch_;
    std::unordered_map<std::string, TrapHandler> fnMap_;

    std::vector<Mat4>& currentStack();
    void mulCurrent(const Mat4& m);
    std::array<float, 4> readVertexComponent(uint32_t ptr, int stride, int index,
                                             int size, uint32_t type, bool normalizeInt) const;
    void softwareDraw(uint32_t mode, int first, int count, const uint16_t* indices);
    void registerAllSymbols();
};

} // namespace inotia3
