#include "hle_gles1.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace inotia3 {

namespace {

constexpr uint32_t GL_MODELVIEW = 0x1700u;
constexpr uint32_t GL_PROJECTION = 0x1701u;
constexpr uint32_t GL_TEXTURE = 0x1702u;

constexpr uint32_t GL_TEXTURE_2D = 0x0de1u;
constexpr uint32_t GL_BLEND = 0x0be2u;
constexpr uint32_t GL_ALPHA_TEST = 0x0bc0u;
constexpr uint32_t GL_SCISSOR_TEST = 0x0c11u;

constexpr uint32_t GL_VERTEX_ARRAY = 0x8074u;
constexpr uint32_t GL_COLOR_ARRAY = 0x8076u;
constexpr uint32_t GL_TEXTURE_COORD_ARRAY = 0x8078u;

constexpr uint32_t GL_BYTE = 0x1400u;
constexpr uint32_t GL_UNSIGNED_BYTE = 0x1401u;
constexpr uint32_t GL_SHORT = 0x1402u;
constexpr uint32_t GL_UNSIGNED_SHORT = 0x1403u;
constexpr uint32_t GL_FLOAT = 0x1406u;
constexpr uint32_t GL_FIXED = 0x140cu;

constexpr uint32_t GL_UNSIGNED_SHORT_5_6_5 = 0x8363u;
constexpr uint32_t GL_UNSIGNED_SHORT_4_4_4_4 = 0x8033u;
constexpr uint32_t GL_UNSIGNED_SHORT_5_5_5_1 = 0x8034u;

constexpr uint32_t GL_ALPHA = 0x1906u;
constexpr uint32_t GL_RGB = 0x1907u;
constexpr uint32_t GL_RGBA = 0x1908u;
constexpr uint32_t GL_LUMINANCE = 0x1909u;
constexpr uint32_t GL_LUMINANCE_ALPHA = 0x190au;

constexpr uint32_t GL_TRIANGLES = 0x0004u;
constexpr uint32_t GL_TRIANGLE_STRIP = 0x0005u;
constexpr uint32_t GL_TRIANGLE_FAN = 0x0006u;

inline std::array<float, 16> mat4Identity() {
    std::array<float, 16> m{};
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    return m;
}

inline std::array<float, 16> mat4Multiply(const std::array<float, 16>& a, const std::array<float, 16>& b) {
    std::array<float, 16> out{};
    for (int col = 0; col < 4; ++col) {
        float b0 = b[col * 4];
        float b1 = b[col * 4 + 1];
        float b2 = b[col * 4 + 2];
        float b3 = b[col * 4 + 3];
        out[col * 4] = a[0] * b0 + a[4] * b1 + a[8] * b2 + a[12] * b3;
        out[col * 4 + 1] = a[1] * b0 + a[5] * b1 + a[9] * b2 + a[13] * b3;
        out[col * 4 + 2] = a[2] * b0 + a[6] * b1 + a[10] * b2 + a[14] * b3;
        out[col * 4 + 3] = a[3] * b0 + a[7] * b1 + a[11] * b2 + a[15] * b3;
    }
    return out;
}

inline float fixedToFloat(uint32_t x) {
    return static_cast<float>(static_cast<int32_t>(x)) / 65536.0f;
}

inline float bitsToFloat(uint32_t u) {
    float f = 0.0f;
    std::memcpy(&f, &u, 4);
    return f;
}

inline uint32_t bytesPerPixel(uint32_t fmt, uint32_t type) {
    if (type != GL_UNSIGNED_BYTE) return 2u;
    if (fmt == GL_RGBA) return 4u;
    if (fmt == GL_RGB) return 3u;
    if (fmt == GL_LUMINANCE_ALPHA) return 2u;
    return 1u;
}

inline bool isSupportedBlendFactor(uint32_t factor) {
    return factor == 0u || factor == 1u || (factor >= 0x0300u && factor <= 0x0307u);
}

inline void evalBlendFactor(uint32_t factor,
                            float sr, float sg, float sb, float sa,
                            float dr, float dg, float db, float da,
                            float& outR, float& outG, float& outB, float& outA) {
    switch (factor) {
        case 0u:      outR = 0.0f; outG = 0.0f; outB = 0.0f; outA = 0.0f; break;
        case 1u:      outR = 1.0f; outG = 1.0f; outB = 1.0f; outA = 1.0f; break;
        case 0x0300u: outR = sr; outG = sg; outB = sb; outA = sa; break;
        case 0x0301u: outR = 1.0f - sr; outG = 1.0f - sg; outB = 1.0f - sb; outA = 1.0f - sa; break;
        case 0x0302u: outR = sa; outG = sa; outB = sa; outA = sa; break;
        case 0x0303u: outR = 1.0f - sa; outG = 1.0f - sa; outB = 1.0f - sa; outA = 1.0f - sa; break;
        case 0x0304u: outR = da; outG = da; outB = da; outA = da; break;
        case 0x0305u: outR = 1.0f - da; outG = 1.0f - da; outB = 1.0f - da; outA = 1.0f - da; break;
        case 0x0306u: outR = dr; outG = dg; outB = db; outA = da; break;
        case 0x0307u: outR = 1.0f - dr; outG = 1.0f - dg; outB = 1.0f - db; outA = 1.0f - da; break;
        default:      outR = 1.0f; outG = 1.0f; outB = 1.0f; outA = 1.0f; break;
    }
}

} // namespace

void decodePixelsToRgba(const uint8_t* src,
                        size_t srcLen,
                        int width,
                        int height,
                        uint32_t format,
                        uint32_t type,
                        std::vector<uint8_t>& out) {
    size_t count = static_cast<size_t>(std::max(0, width)) * static_cast<size_t>(std::max(0, height));
    size_t needed = count * 4u;
    out.resize(needed);
    if (count == 0) return;
    if (!src) {
        std::memset(out.data(), 0, needed);
        return;
    }
    auto zeroTailBytes = [&](size_t writtenBytes) {
        if (writtenBytes < needed) {
            std::memset(out.data() + writtenBytes, 0, needed - writtenBytes);
        }
    };

    if (type == GL_UNSIGNED_BYTE) {
        if (format == GL_RGBA) {
            size_t n = std::min(needed, srcLen);
            std::memcpy(out.data(), src, n);
            zeroTailBytes(n);
            return;
        }
        if (format == GL_RGB) {
            size_t lim = std::min(count, srcLen / 3u);
            for (size_t i = 0; i < lim; ++i) {
                out[i * 4] = src[i * 3];
                out[i * 4 + 1] = src[i * 3 + 1];
                out[i * 4 + 2] = src[i * 3 + 2];
                out[i * 4 + 3] = 255u;
            }
            zeroTailBytes(lim * 4u);
            return;
        }
        if (format == GL_ALPHA) {
            size_t lim = std::min(count, srcLen);
            for (size_t i = 0; i < lim; ++i) {
                out[i * 4] = 255u;
                out[i * 4 + 1] = 255u;
                out[i * 4 + 2] = 255u;
                out[i * 4 + 3] = src[i];
            }
            zeroTailBytes(lim * 4u);
            return;
        }
        if (format == GL_LUMINANCE) {
            size_t lim = std::min(count, srcLen);
            for (size_t i = 0; i < lim; ++i) {
                uint8_t l = src[i];
                out[i * 4] = l;
                out[i * 4 + 1] = l;
                out[i * 4 + 2] = l;
                out[i * 4 + 3] = 255u;
            }
            zeroTailBytes(lim * 4u);
            return;
        }
        if (format == GL_LUMINANCE_ALPHA) {
            size_t lim = std::min(count, srcLen / 2u);
            for (size_t i = 0; i < lim; ++i) {
                uint8_t l = src[i * 2];
                out[i * 4] = l;
                out[i * 4 + 1] = l;
                out[i * 4 + 2] = l;
                out[i * 4 + 3] = src[i * 2 + 1];
            }
            zeroTailBytes(lim * 4u);
            return;
        }
    }

    if (type == GL_UNSIGNED_SHORT_5_6_5) {
        static const std::array<uint32_t, 65536> kRgb565Lut = []() {
            std::array<uint32_t, 65536> t{};
            for (uint32_t p = 0; p < 65536u; ++p) {
                uint32_t r = (p >> 11) & 0x1fu;
                uint32_t g = (p >> 5) & 0x3fu;
                uint32_t b = p & 0x1fu;
                uint32_t r8 = (r << 3) | (r >> 2);
                uint32_t g8 = (g << 2) | (g >> 4);
                uint32_t b8 = (b << 3) | (b >> 2);
                t[p] = (255u << 24) | (b8 << 16) | (g8 << 8) | r8;
            }
            return t;
        }();
        size_t lim = std::min(count, srcLen / 2u);
        for (size_t i = 0, j = 0; i < lim; ++i, j += 2) {
            uint16_t p = static_cast<uint16_t>(src[j]) | (static_cast<uint16_t>(src[j + 1]) << 8);
            std::memcpy(&out[i * 4], &kRgb565Lut[p], 4);
        }
        zeroTailBytes(lim * 4u);
        return;
    }

    if (type == GL_UNSIGNED_SHORT_4_4_4_4) {
        size_t lim = std::min(count, srcLen / 2u);
        for (size_t i = 0, j = 0; i < lim; ++i, j += 2) {
            uint16_t p = static_cast<uint16_t>(src[j]) | (static_cast<uint16_t>(src[j + 1]) << 8);
            out[i * 4] = static_cast<uint8_t>(((p >> 12) & 0xfu) * 17u);
            out[i * 4 + 1] = static_cast<uint8_t>(((p >> 8) & 0xfu) * 17u);
            out[i * 4 + 2] = static_cast<uint8_t>(((p >> 4) & 0xfu) * 17u);
            out[i * 4 + 3] = static_cast<uint8_t>((p & 0xfu) * 17u);
        }
        zeroTailBytes(lim * 4u);
        return;
    }

    if (type == GL_UNSIGNED_SHORT_5_5_5_1) {
        size_t lim = std::min(count, srcLen / 2u);
        for (size_t i = 0, j = 0; i < lim; ++i, j += 2) {
            uint16_t p = static_cast<uint16_t>(src[j]) | (static_cast<uint16_t>(src[j + 1]) << 8);
            uint32_t r = (p >> 11) & 0x1fu;
            uint32_t g = (p >> 6) & 0x1fu;
            uint32_t b = (p >> 1) & 0x1fu;
            out[i * 4] = static_cast<uint8_t>((r << 3) | (r >> 2));
            out[i * 4 + 1] = static_cast<uint8_t>((g << 3) | (g >> 2));
            out[i * 4 + 2] = static_cast<uint8_t>((b << 3) | (b >> 2));
            out[i * 4 + 3] = (p & 1u) ? 255u : 0u;
        }
        zeroTailBytes(lim * 4u);
        return;
    }
    zeroTailBytes(0u);
}

Gles1Hle::Gles1Hle(ArmCpu& cpu, int w, int h)
    : width(w),
      height(h),
      framebuffer(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0),
      cpu_(cpu),
      viewport_{0, 0, w, h},
      scissorBox_{0, 0, w, h},
      modelviewStack_{mat4Identity()},
      projectionStack_{mat4Identity()},
      textureStack_{mat4Identity()},
      cachedMvp_(mat4Identity()),
      mvpDirty_(true) {
    registerAllSymbols();
}

void Gles1Hle::resizeFramebuffer(int w, int h) {
    if (w == width && h == height) return;
    width = w;
    height = h;
    framebuffer.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0);
    viewport_ = {0, 0, w, h};
    scissorBox_ = {0, 0, w, h};
}

std::optional<TrapHandler> Gles1Hle::resolveFunction(const std::string& name) const {
    auto it = fnMap_.find(name);
    if (it != fnMap_.end()) return it->second;
    return std::nullopt;
}

std::vector<uint8_t> Gles1Hle::serializeState() const {
    std::vector<uint8_t> out;
    auto pushBytes = [&](const void* src, size_t n) {
        const auto* p = reinterpret_cast<const uint8_t*>(src);
        out.insert(out.end(), p, p + n);
    };
    auto pushU32 = [&](uint32_t v) { pushBytes(&v, 4); };
    auto pushS32 = [&](int32_t v) { pushBytes(&v, 4); };
    auto pushF32 = [&](float v) { pushBytes(&v, 4); };
    auto pushU8 = [&](bool v) { out.push_back(v ? 1u : 0u); };
    auto pushMatStack = [&](const std::vector<Mat4>& st) {
        pushU32(static_cast<uint32_t>(st.size()));
        for (const auto& m : st) pushBytes(m.data(), 16 * sizeof(float));
    };
    auto pushVA = [&](const VertexArrayState& va) {
        pushS32(va.size);
        pushU32(va.type);
        pushS32(va.stride);
        pushU32(va.ptr);
        pushU8(va.enabled);
    };

    pushS32(width);
    pushS32(height);
    pushU32(static_cast<uint32_t>(framebuffer.size()));
    if (!framebuffer.empty()) pushBytes(framebuffer.data(), framebuffer.size());

    pushU32(nextTexId_);
    pushU32(boundTexId_);
    pushU32(activeClientTex_);
    pushBytes(clearColor_.data(), 4 * sizeof(float));
    pushBytes(color_.data(), 4 * sizeof(float));
    pushBytes(viewport_.data(), 4 * sizeof(int));
    pushBytes(scissorBox_.data(), 4 * sizeof(int));

    pushU8(texture2DEnabled_);
    pushU8(blendEnabled_);
    pushU32(blendSrc_);
    pushU32(blendDst_);
    pushU8(alphaTestEnabled_);
    pushU32(alphaFunc_);
    pushF32(alphaRef_);
    pushU8(scissorEnabled_);
    pushU32(texEnvMode_);
    pushU32(matrixMode_);

    pushMatStack(modelviewStack_);
    pushMatStack(projectionStack_);
    pushMatStack(textureStack_);

    pushVA(vertexArray_);
    pushVA(texCoordArray_);
    pushVA(colorArray_);

    pushU32(static_cast<uint32_t>(textures.size()));
    for (const auto& kv : textures) {
        const GlesTexture& tex = kv.second;
        pushU32(tex.id);
        pushS32(tex.width);
        pushS32(tex.height);
        pushU32(tex.minFilter);
        pushU32(tex.magFilter);
        pushU32(tex.wrapS);
        pushU32(tex.wrapT);
        pushU32(static_cast<uint32_t>(tex.rgba.size()));
        if (!tex.rgba.empty()) pushBytes(tex.rgba.data(), tex.rgba.size());
    }
    return out;
}

bool Gles1Hle::deserializeState(const uint8_t* data, size_t len) {
    if (!data || len < 16) return false;
    size_t pos = 0;
    auto readBytes = [&](void* dst, size_t n) -> bool {
        if (pos + n > len) return false;
        std::memcpy(dst, data + pos, n);
        pos += n;
        return true;
    };
    auto readU32 = [&](uint32_t& v) -> bool { return readBytes(&v, 4); };
    auto readS32 = [&](int32_t& v) -> bool { return readBytes(&v, 4); };
    auto readF32 = [&](float& v) -> bool { return readBytes(&v, 4); };
    auto readU8 = [&](bool& v) -> bool {
        if (pos >= len) return false;
        v = (data[pos++] != 0u);
        return true;
    };
    auto readMatStack = [&](std::vector<Mat4>& out) -> bool {
        uint32_t cnt = 0;
        if (!readU32(cnt) || cnt == 0 || cnt > 64u) return false;
        if (pos + static_cast<size_t>(cnt) * 64u > len) return false;
        out.resize(cnt);
        for (uint32_t i = 0; i < cnt; ++i) {
            if (!readBytes(out[i].data(), 16 * sizeof(float))) return false;
        }
        return true;
    };
    auto readVA = [&](VertexArrayState& va) -> bool {
        return readS32(va.size) && readU32(va.type) && readS32(va.stride) &&
               readU32(va.ptr) && readU8(va.enabled);
    };

    int32_t w = 0, h = 0;
    uint32_t fbSz = 0;
    if (!readS32(w) || !readS32(h) || !readU32(fbSz)) return false;
    if (w < 1 || w > 2048 || h < 1 || h > 2048) return false;
    if (fbSz != static_cast<uint32_t>(w) * static_cast<uint32_t>(h) * 4u) return false;
    std::vector<uint8_t> fb(fbSz);
    if (!readBytes(fb.data(), fbSz)) return false;

    uint32_t nextTex = 1, boundTex = 0, clientTex = 0x84c0u;
    if (!readU32(nextTex) || !readU32(boundTex) || !readU32(clientTex)) return false;

    std::array<float, 4> cc{}, col{};
    std::array<int, 4> vp{}, sb{};
    if (!readBytes(cc.data(), 16) || !readBytes(col.data(), 16) ||
        !readBytes(vp.data(), 16) || !readBytes(sb.data(), 16)) return false;

    bool tex2d = false, blend = false, alphaTest = false, scissor = false;
    uint32_t bSrc = 1u, bDst = 0u, aFunc = 0x0207u, texEnv = 0x2100u, matMode = 0x1700u;
    float aRef = 0.0f;
    if (!readU8(tex2d) || !readU8(blend) || !readU32(bSrc) || !readU32(bDst) ||
        !readU8(alphaTest) || !readU32(aFunc) || !readF32(aRef) || !readU8(scissor) ||
        !readU32(texEnv) || !readU32(matMode)) return false;

    std::vector<Mat4> mv, proj, texM;
    if (!readMatStack(mv) || !readMatStack(proj) || !readMatStack(texM)) return false;

    VertexArrayState va{}, tc{}, ca{};
    if (!readVA(va) || !readVA(tc) || !readVA(ca)) return false;

    uint32_t texCount = 0;
    if (!readU32(texCount) || texCount > 4096u) return false;
    std::unordered_map<uint32_t, GlesTexture> loadedTex;
    loadedTex.reserve(texCount);
    for (uint32_t i = 0; i < texCount; ++i) {
        GlesTexture t;
        uint32_t rgbaSz = 0;
        if (!readU32(t.id) || !readS32(t.width) || !readS32(t.height) ||
            !readU32(t.minFilter) || !readU32(t.magFilter) ||
            !readU32(t.wrapS) || !readU32(t.wrapT) || !readU32(rgbaSz)) return false;
        if (rgbaSz > 16u * 1024u * 1024u || pos + rgbaSz > len) return false;
        t.rgba.resize(rgbaSz);
        if (rgbaSz > 0 && !readBytes(t.rgba.data(), rgbaSz)) return false;
        t.dirty = true;
        loadedTex[t.id] = std::move(t);
    }

    width = w;
    height = h;
    framebuffer = std::move(fb);
    nextTexId_ = nextTex;
    boundTexId_ = boundTex;
    activeClientTex_ = clientTex;
    clearColor_ = cc;
    color_ = col;
    viewport_ = vp;
    scissorBox_ = sb;
    texture2DEnabled_ = tex2d;
    blendEnabled_ = blend;
    blendSrc_ = bSrc;
    blendDst_ = bDst;
    alphaTestEnabled_ = alphaTest;
    alphaFunc_ = aFunc;
    alphaRef_ = aRef;
    scissorEnabled_ = scissor;
    texEnvMode_ = texEnv;
    matrixMode_ = matMode;
    modelviewStack_ = std::move(mv);
    projectionStack_ = std::move(proj);
    textureStack_ = std::move(texM);
    vertexArray_ = va;
    texCoordArray_ = tc;
    colorArray_ = ca;
    textures = std::move(loadedTex);
    mvpDirty_ = true;
    auto bit = textures.find(boundTexId_);
    boundTexPtr_ = (bit != textures.end()) ? &bit->second : nullptr;
    return true;
}

std::vector<Gles1Hle::Mat4>& Gles1Hle::currentStack() {
    if (matrixMode_ == GL_PROJECTION) return projectionStack_;
    if (matrixMode_ == GL_TEXTURE) return textureStack_;
    return modelviewStack_;
}

void Gles1Hle::mulCurrent(const Mat4& m) {
    auto& st = currentStack();
    st.back() = mat4Multiply(st.back(), m);
    if (matrixMode_ != GL_TEXTURE) mvpDirty_ = true;
}

std::array<float, 4> Gles1Hle::readVertexComponent(uint32_t ptr, int stride, int index,
                                                     int size, uint32_t type, bool normalizeInt) const {
    int typeBytes = (type == GL_BYTE || type == GL_UNSIGNED_BYTE) ? 1
                    : (type == GL_SHORT || type == GL_UNSIGNED_SHORT) ? 2 : 4;
    int step = stride > 0 ? stride : size * typeBytes;
    uint32_t base = ptr + static_cast<uint32_t>(index * step);
    std::array<float, 4> out{0.0f, 0.0f, 0.0f, 1.0f};
    for (int i = 0; i < size && i < 4; ++i) {
        uint32_t a = base + static_cast<uint32_t>(i * typeBytes);
        if (type == GL_FLOAT) out[static_cast<size_t>(i)] = cpu_.readF32(a);
        else if (type == GL_FIXED) out[static_cast<size_t>(i)] = static_cast<float>(cpu_.readS32(a)) / 65536.0f;
        else if (type == GL_SHORT) {
            float s = static_cast<float>(cpu_.readS16(a));
            out[static_cast<size_t>(i)] = normalizeInt ? (s / 32767.0f) : s;
        } else if (type == GL_UNSIGNED_SHORT) {
            float s = static_cast<float>(cpu_.readU16(a));
            out[static_cast<size_t>(i)] = normalizeInt ? (s / 65535.0f) : s;
        } else if (type == GL_BYTE) {
            float s = static_cast<float>(cpu_.readS8(a));
            out[static_cast<size_t>(i)] = normalizeInt ? (s / 127.0f) : s;
        } else if (type == GL_UNSIGNED_BYTE) {
            float s = static_cast<float>(cpu_.readU8(a));
            out[static_cast<size_t>(i)] = normalizeInt ? (s / 255.0f) : s;
        }
    }
    return out;
}

void Gles1Hle::softwareDraw(uint32_t mode, int first, int count, const uint16_t* indices) {
    if (mvpDirty_) {
        cachedMvp_ = mat4Multiply(projectionStack_.back(), modelviewStack_.back());
        mvpDirty_ = false;
    }
    const Mat4& mvp = cachedMvp_;
    const Mat4& texMat = textureStack_.back();
    const GlesTexture* tex = nullptr;
    if (texture2DEnabled_ && boundTexPtr_ && boundTexPtr_->width > 0 && boundTexPtr_->height > 0) {
        tex = boundTexPtr_;
    }

    struct Vert {
        float sx, sy, u, v, r, g, b, a;
    };

    auto getV = [&](int idx) -> Vert {
        int vi = indices ? static_cast<int>(indices[idx]) : (first + idx);
        std::array<float, 4> pos{0.0f, 0.0f, 0.0f, 1.0f};
        if (vertexArray_.enabled) {
            pos = readVertexComponent(vertexArray_.ptr, vertexArray_.stride, vi, vertexArray_.size, vertexArray_.type, false);
        }
        float cx = mvp[0] * pos[0] + mvp[4] * pos[1] + mvp[8] * pos[2] + mvp[12] * pos[3];
        float cy = mvp[1] * pos[0] + mvp[5] * pos[1] + mvp[9] * pos[2] + mvp[13] * pos[3];
        float cw = mvp[3] * pos[0] + mvp[7] * pos[1] + mvp[11] * pos[2] + mvp[15] * pos[3];
        float invW = std::abs(cw) > 1e-6f ? (1.0f / cw) : 1.0f;
        float ndcX = cx * invW;
        float ndcY = cy * invW;
        float sx = static_cast<float>(viewport_[0]) + (ndcX * 0.5f + 0.5f) * static_cast<float>(viewport_[2]);
        float sy = static_cast<float>(height) - (static_cast<float>(viewport_[1]) + (ndcY * 0.5f + 0.5f) * static_cast<float>(viewport_[3]));

        std::array<float, 4> rawUv{0.0f, 0.0f, 0.0f, 1.0f};
        if (texCoordArray_.enabled) {
            rawUv = readVertexComponent(texCoordArray_.ptr, texCoordArray_.stride, vi, texCoordArray_.size, texCoordArray_.type, false);
        }
        float u = texMat[0] * rawUv[0] + texMat[4] * rawUv[1] + texMat[12];
        float v = texMat[1] * rawUv[0] + texMat[5] * rawUv[1] + texMat[13];

        std::array<float, 4> col = color_;
        if (colorArray_.enabled) {
            col = readVertexComponent(colorArray_.ptr, colorArray_.stride, vi, colorArray_.size, colorArray_.type, true);
        }
        return Vert{sx, sy, u, v, col[0], col[1], col[2], col[3]};
    };

    int minX = 0, minY = 0, maxX = width - 1, maxY = height - 1;
    if (scissorEnabled_) {
        int sx = scissorBox_[0], sy = scissorBox_[1], sw = scissorBox_[2], sh = scissorBox_[3];
        minX = std::max(0, sx);
        maxX = std::min(width - 1, sx + sw - 1);
        int topY = height - (sy + sh);
        minY = std::max(0, topY);
        maxY = std::min(height - 1, topY + sh - 1);
    }

    auto div255 = [](uint32_t x) -> uint32_t {
        uint32_t t = x + 128u;
        return (t + (t >> 8)) >> 8;
    };

    const bool isMultiplyBlend = (blendSrc_ == 0x0306u && blendDst_ == 0u) ||
                                 (blendSrc_ == 0u && blendDst_ == 0x0300u);
    const bool blendSupported = !blendEnabled_ || isMultiplyBlend ||
        ((blendSrc_ == 0x0302u || blendSrc_ == 1u) && (blendDst_ == 1u || blendDst_ == 0x0303u || blendDst_ == 0u));
    const bool alphaSupported = !alphaTestEnabled_ || (alphaFunc_ == 0x0204u);

    auto tryRasterizeQuadFast = [&](int baseIdx, int qCount) -> bool {
        if (!blendSupported || !alphaSupported) return false;
        Vert vbuf[6];
        for (int i = 0; i < qCount; ++i) vbuf[i] = getV(baseIdx + i);

        float minXf = vbuf[0].sx, maxXf = vbuf[0].sx;
        float minYf = vbuf[0].sy, maxYf = vbuf[0].sy;
        for (int i = 1; i < qCount; ++i) {
            minXf = std::min(minXf, vbuf[i].sx);
            maxXf = std::max(maxXf, vbuf[i].sx);
            minYf = std::min(minYf, vbuf[i].sy);
            maxYf = std::max(maxYf, vbuf[i].sy);
        }

        if ((maxXf - minXf) < 0.5f || (maxYf - minYf) < 0.5f) return false;

        const float r0 = vbuf[0].r, g0 = vbuf[0].g, b0 = vbuf[0].b, a0 = vbuf[0].a;
        float uL = 0.0f, uR = 0.0f, vT = 0.0f, vB = 0.0f;
        bool hasL = false, hasR = false, hasT = false, hasB = false;

        for (int i = 0; i < qCount; ++i) {
            const Vert& vt = vbuf[i];
            const bool atL = std::abs(vt.sx - minXf) < 0.05f;
            const bool atR = std::abs(vt.sx - maxXf) < 0.05f;
            const bool atT = std::abs(vt.sy - minYf) < 0.05f;
            const bool atB = std::abs(vt.sy - maxYf) < 0.05f;
            if ((!atL && !atR) || (!atT && !atB)) return false;
            if (std::abs(vt.r - r0) > 1e-3f || std::abs(vt.g - g0) > 1e-3f ||
                std::abs(vt.b - b0) > 1e-3f || std::abs(vt.a - a0) > 1e-3f) {
                return false;
            }
            if (tex) {
                if (atL) { if (!hasL) { uL = vt.u; hasL = true; } else if (std::abs(vt.u - uL) > 1e-4f) return false; }
                if (atR) { if (!hasR) { uR = vt.u; hasR = true; } else if (std::abs(vt.u - uR) > 1e-4f) return false; }
                if (atT) { if (!hasT) { vT = vt.v; hasT = true; } else if (std::abs(vt.v - vT) > 1e-4f) return false; }
                if (atB) { if (!hasB) { vB = vt.v; hasB = true; } else if (std::abs(vt.v - vB) > 1e-4f) return false; }
            }
        }

        if (minX > maxX || minY > maxY) {
            totalTriangles += 2;
            return true;
        }
        int x0 = std::max(minX, static_cast<int>(std::ceil(minXf - 0.5001f)));
        int x1 = std::min(maxX, static_cast<int>(std::floor(maxXf - 0.4999f)));
        int y0 = std::max(minY, static_cast<int>(std::ceil(minYf - 0.5001f)));
        int y1 = std::min(maxY, static_cast<int>(std::floor(maxYf - 0.4999f)));
        totalTriangles += 2;
        if (x0 > x1 || y0 > y1) return true;

        const uint32_t modR = static_cast<uint32_t>(std::clamp(r0, 0.0f, 1.0f) * 255.0f + 0.5f);
        const uint32_t modG = static_cast<uint32_t>(std::clamp(g0, 0.0f, 1.0f) * 255.0f + 0.5f);
        const uint32_t modB = static_cast<uint32_t>(std::clamp(b0, 0.0f, 1.0f) * 255.0f + 0.5f);
        const uint32_t modA = static_cast<uint32_t>(std::clamp(a0, 0.0f, 1.0f) * 255.0f + 0.5f);
        const bool replaceEnv = (texEnvMode_ == 0x1e01u);
        const int alphaRefInt = static_cast<int>(std::clamp(alphaRef_, 0.0f, 1.0f) * 255.0f);
        const int rowW = x1 - x0 + 1;

        if (!tex) {
            if (alphaTestEnabled_ && !(static_cast<int>(modA) > alphaRefInt)) return true;
            for (int py = y0; py <= y1; ++py) {
                uint8_t* dst = &framebuffer[static_cast<size_t>(py * width + x0) * 4u];
                if (!blendEnabled_ || (blendSrc_ == 1u && blendDst_ == 0u)) {
                    const uint32_t pxVal = (modA << 24) | (modB << 16) | (modG << 8) | modR;
                    for (int k = 0; k < rowW; ++k) {
                        std::memcpy(dst + static_cast<size_t>(k) * 4u, &pxVal, 4);
                    }
                } else if (isMultiplyBlend) {
                    for (int k = 0; k < rowW; ++k) {
                        size_t o = static_cast<size_t>(k) * 4u;
                        dst[o]     = static_cast<uint8_t>(div255(modR * dst[o]));
                        dst[o + 1] = static_cast<uint8_t>(div255(modG * dst[o + 1]));
                        dst[o + 2] = static_cast<uint8_t>(div255(modB * dst[o + 2]));
                        dst[o + 3] = static_cast<uint8_t>(div255(modA * dst[o + 3]));
                    }
                } else {
                    const uint32_t srcW = (blendSrc_ == 0x0302u) ? modA : 255u;
                    const uint32_t dstW = (blendDst_ == 1u) ? 255u : (blendDst_ == 0x0303u ? (255u - modA) : 0u);
                    const uint32_t srW = modR * srcW;
                    const uint32_t sgW = modG * srcW;
                    const uint32_t sbW = modB * srcW;
                    const uint32_t invA = 255u - modA;
                    for (int k = 0; k < rowW; ++k) {
                        size_t o = static_cast<size_t>(k) * 4u;
                        uint32_t dr = dst[o], dg = dst[o + 1], db = dst[o + 2], da = dst[o + 3];
                        dst[o]     = static_cast<uint8_t>(std::min(255u, div255(srW + dr * dstW)));
                        dst[o + 1] = static_cast<uint8_t>(std::min(255u, div255(sgW + dg * dstW)));
                        dst[o + 2] = static_cast<uint8_t>(std::min(255u, div255(sbW + db * dstW)));
                        dst[o + 3] = static_cast<uint8_t>(std::min(255u, modA + div255(da * invA)));
                    }
                }
            }
            return true;
        }

        const int tw = tex->width;
        const int th = tex->height;
        const bool clampS = (tex->wrapS == 0x812fu);
        const bool clampT = (tex->wrapT == 0x812fu);
        const bool potW = (tw & (tw - 1)) == 0;
        const bool potH = (th & (th - 1)) == 0;
        const int maskW = tw - 1;
        const int maskH = th - 1;

        const double invDx = 1.0 / static_cast<double>(maxXf - minXf);
        const double invDy = 1.0 / static_cast<double>(maxYf - minYf);
        const double duPerPx = static_cast<double>(uR - uL) * tw * invDx;
        const double dvPerPy = static_cast<double>(vB - vT) * th * invDy;
        const int64_t duFp = static_cast<int64_t>(std::llround(duPerPx * 65536.0));
        const int64_t dvFp = static_cast<int64_t>(std::llround(dvPerPy * 65536.0));
        const int64_t uStartFp = static_cast<int64_t>(std::llround(
            (static_cast<double>(uL) * tw + (static_cast<double>(x0) + 0.5 - minXf) * duPerPx) * 65536.0));
        const int64_t vStartFp = static_cast<int64_t>(std::llround(
            (static_cast<double>(vT) * th + (static_cast<double>(y0) + 0.5 - minYf) * dvPerPy) * 65536.0));

        const bool whiteMod = replaceEnv || (modR == 255u && modG == 255u && modB == 255u && modA == 255u);
        const uint8_t* texRgba = tex->rgba.data();

        // Case A: Direct row memcpy when 1:1 non-blended copy
        if (!blendEnabled_ && !alphaTestEnabled_ && whiteMod && duFp == 65536) {
            int tx0 = static_cast<int>(uStartFp >> 16);
            if (tx0 >= 0 && tx0 + rowW <= tw) {
                int64_t vFp = vStartFp;
                const size_t rowBytes = static_cast<size_t>(rowW) * 4u;
                for (int py = y0; py <= y1; ++py, vFp += dvFp) {
                    int ty = static_cast<int>(vFp >> 16);
                    if (clampT) {
                        if (ty < 0) ty = 0; else if (ty >= th) ty = th - 1;
                    } else if (potH) {
                        ty &= maskH;
                    } else {
                        ty %= th; if (ty < 0) ty += th;
                    }
                    std::memcpy(&framebuffer[static_cast<size_t>(py * width + x0) * 4u],
                                texRgba + (static_cast<size_t>(ty) * static_cast<size_t>(tw) + static_cast<size_t>(tx0)) * 4u,
                                rowBytes);
                }
                return true;
            }
        }

        // Case B: Branch-free 1:1 standard alpha-blended sprite scanline fast path (normal + H-flipped)
        int64_t vFp = vStartFp;
        const int tx0Fixed = static_cast<int>(uStartFp >> 16);
        const bool oneToOnePositive = (duFp == 65536 && tx0Fixed >= 0 && tx0Fixed + rowW <= tw);
        const bool oneToOneFlipped = (duFp == -65536 && tx0Fixed < tw && tx0Fixed - (rowW - 1) >= 0);

        if ((oneToOnePositive || oneToOneFlipped) && whiteMod && !alphaTestEnabled_ && blendEnabled_ &&
            blendSrc_ == 0x0302u && blendDst_ == 0x0303u) {
            const int spStep = oneToOnePositive ? 4 : -4;
            for (int py = y0; py <= y1; ++py, vFp += dvFp) {
                int ty = static_cast<int>(vFp >> 16);
                if (clampT) {
                    if (ty < 0) ty = 0; else if (ty >= th) ty = th - 1;
                } else if (potH) {
                    ty &= maskH;
                } else {
                    ty %= th; if (ty < 0) ty += th;
                }
                const uint8_t* sp = texRgba + (static_cast<size_t>(ty) * static_cast<size_t>(tw) + static_cast<size_t>(tx0Fixed)) * 4u;
                uint8_t* dp = &framebuffer[static_cast<size_t>(py * width + x0) * 4u];
                for (int k = 0; k < rowW; ++k, sp += spStep, dp += 4) {
                    uint32_t sa = sp[3];
                    if (sa == 0u) continue;
                    if (sa == 255u) {
                        dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = 255u;
                    } else {
                        uint32_t inv = 255u - sa;
                        dp[0] = static_cast<uint8_t>(div255(sp[0] * sa + dp[0] * inv));
                        dp[1] = static_cast<uint8_t>(div255(sp[1] * sa + dp[1] * inv));
                        dp[2] = static_cast<uint8_t>(div255(sp[2] * sa + dp[2] * inv));
                        dp[3] = static_cast<uint8_t>(sa + div255(dp[3] * inv));
                    }
                }
            }
            return true;
        }

        // Case C: General fixed-point scanline quad renderer

        for (int py = y0; py <= y1; ++py, vFp += dvFp) {
            int ty = static_cast<int>(vFp >> 16);
            if (clampT) {
                if (ty < 0) ty = 0; else if (ty >= th) ty = th - 1;
            } else if (potH) {
                ty &= maskH;
            } else {
                ty %= th; if (ty < 0) ty += th;
            }
            const uint8_t* srcRow = texRgba + static_cast<size_t>(ty) * static_cast<size_t>(tw) * 4u;
            uint8_t* dst = &framebuffer[static_cast<size_t>(py * width + x0) * 4u];
            int64_t uFp = uStartFp;

            for (int k = 0; k < rowW; ++k, uFp += duFp) {
                int tx = 0;
                if (oneToOnePositive) {
                    tx = tx0Fixed + k;
                } else {
                    tx = static_cast<int>(uFp >> 16);
                    if (clampS) {
                        if (tx < 0) tx = 0; else if (tx >= tw) tx = tw - 1;
                    } else if (potW) {
                        tx &= maskW;
                    } else {
                        tx %= tw; if (tx < 0) tx += tw;
                    }
                }

                const uint8_t* sp = srcRow + static_cast<size_t>(tx) * 4u;
                uint32_t sr = sp[0], sg = sp[1], sb = sp[2], sa = sp[3];
                if (!whiteMod) {
                    sr = div255(sr * modR);
                    sg = div255(sg * modG);
                    sb = div255(sb * modB);
                    sa = div255(sa * modA);
                }
                if (alphaTestEnabled_ && !(static_cast<int>(sa) > alphaRefInt)) continue;

                uint8_t* dp = dst + static_cast<size_t>(k) * 4u;
                if (!blendEnabled_) {
                    dp[0] = static_cast<uint8_t>(sr);
                    dp[1] = static_cast<uint8_t>(sg);
                    dp[2] = static_cast<uint8_t>(sb);
                    dp[3] = static_cast<uint8_t>(sa);
                } else if (isMultiplyBlend) {
                    dp[0] = static_cast<uint8_t>(div255(sr * dp[0]));
                    dp[1] = static_cast<uint8_t>(div255(sg * dp[1]));
                    dp[2] = static_cast<uint8_t>(div255(sb * dp[2]));
                    dp[3] = static_cast<uint8_t>(div255(sa * dp[3]));
                } else if (blendSrc_ == 0x0302u && blendDst_ == 0x0303u) {
                    if (sa == 0u) continue;
                    if (sa == 255u) {
                        dp[0] = static_cast<uint8_t>(sr);
                        dp[1] = static_cast<uint8_t>(sg);
                        dp[2] = static_cast<uint8_t>(sb);
                        dp[3] = 255u;
                    } else {
                        uint32_t inv = 255u - sa;
                        dp[0] = static_cast<uint8_t>(div255(sr * sa + dp[0] * inv));
                        dp[1] = static_cast<uint8_t>(div255(sg * sa + dp[1] * inv));
                        dp[2] = static_cast<uint8_t>(div255(sb * sa + dp[2] * inv));
                        dp[3] = static_cast<uint8_t>(sa + div255(dp[3] * inv));
                    }
                } else {
                    uint32_t srcW = (blendSrc_ == 0x0302u) ? sa : 255u;
                    uint32_t dstW = (blendDst_ == 1u) ? 255u : (blendDst_ == 0x0303u ? (255u - sa) : 0u);
                    uint32_t inv = 255u - sa;
                    dp[0] = static_cast<uint8_t>(std::min(255u, div255(sr * srcW + dp[0] * dstW)));
                    dp[1] = static_cast<uint8_t>(std::min(255u, div255(sg * srcW + dp[1] * dstW)));
                    dp[2] = static_cast<uint8_t>(std::min(255u, div255(sb * srcW + dp[2] * dstW)));
                    dp[3] = static_cast<uint8_t>(std::min(255u, sa + div255(dp[3] * inv)));
                }
            }
        }
        return true;
    };

    auto rasterizeTriangle = [&](int i0, int i1, int i2) {
        totalTriangles++;
        Vert v0 = getV(i0);
        Vert v1 = getV(i1);
        Vert v2 = getV(i2);

        int x0 = std::max(minX, static_cast<int>(std::floor(std::min({v0.sx, v1.sx, v2.sx}))));
        int x1 = std::min(maxX, static_cast<int>(std::ceil(std::max({v0.sx, v1.sx, v2.sx}))));
        int y0 = std::max(minY, static_cast<int>(std::floor(std::min({v0.sy, v1.sy, v2.sy}))));
        int y1 = std::min(maxY, static_cast<int>(std::ceil(std::max({v0.sy, v1.sy, v2.sy}))));

        float area = (v1.sx - v0.sx) * (v2.sy - v0.sy) - (v2.sx - v0.sx) * (v1.sy - v0.sy);
        if (std::abs(area) < 1e-4f) return;
        float invArea = 1.0f / area;

        for (int py = y0; py <= y1; ++py) {
            float cy = static_cast<float>(py) + 0.5f;
            for (int px = x0; px <= x1; ++px) {
                float cx = static_cast<float>(px) + 0.5f;
                float w0 = ((v1.sx - cx) * (v2.sy - cy) - (v2.sx - cx) * (v1.sy - cy)) * invArea;
                float w1 = ((v2.sx - cx) * (v0.sy - cy) - (v0.sx - cx) * (v2.sy - cy)) * invArea;
                float w2 = 1.0f - w0 - w1;
                if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;

                float sr = w0 * v0.r + w1 * v1.r + w2 * v2.r;
                float sg = w0 * v0.g + w1 * v1.g + w2 * v2.g;
                float sb = w0 * v0.b + w1 * v1.b + w2 * v2.b;
                float sa = w0 * v0.a + w1 * v1.a + w2 * v2.a;

                if (tex) {
                    float tu = w0 * v0.u + w1 * v1.u + w2 * v2.u;
                    float tv = w0 * v0.v + w1 * v1.v + w2 * v2.v;
                    if (tex->wrapS == 0x812fu) {
                        tu = std::clamp(tu, 0.0f, 0.99999f);
                    } else {
                        tu = tu - std::floor(tu);
                    }
                    if (tex->wrapT == 0x812fu) {
                        tv = std::clamp(tv, 0.0f, 0.99999f);
                    } else {
                        tv = tv - std::floor(tv);
                    }
                    int tx = std::min(tex->width - 1, std::max(0, static_cast<int>(tu * tex->width)));
                    int ty = std::min(tex->height - 1, std::max(0, static_cast<int>(tv * tex->height)));
                    size_t toff = static_cast<size_t>(ty * tex->width + tx) * 4u;
                    float tr = tex->rgba[toff] / 255.0f;
                    float tg = tex->rgba[toff + 1] / 255.0f;
                    float tb = tex->rgba[toff + 2] / 255.0f;
                    float ta = tex->rgba[toff + 3] / 255.0f;
                    if (texEnvMode_ == 0x1e01u) {
                        sr = tr; sg = tg; sb = tb; sa = ta;
                    } else {
                        sr *= tr; sg *= tg; sb *= tb; sa *= ta;
                    }
                }

                if (alphaTestEnabled_ && alphaFunc_ == 0x0204u && !(sa > alphaRef_)) {
                    continue;
                }

                size_t off = static_cast<size_t>(py * width + px) * 4u;
                if (blendEnabled_) {
                    float dr = framebuffer[off] / 255.0f;
                    float dg = framebuffer[off + 1] / 255.0f;
                    float db = framebuffer[off + 2] / 255.0f;
                    float da = framebuffer[off + 3] / 255.0f;
                    if (isSupportedBlendFactor(blendSrc_) && isSupportedBlendFactor(blendDst_)) {
                        float sfR, sfG, sfB, sfA, dfR, dfG, dfB, dfA;
                        evalBlendFactor(blendSrc_, sr, sg, sb, sa, dr, dg, db, da, sfR, sfG, sfB, sfA);
                        evalBlendFactor(blendDst_, sr, sg, sb, sa, dr, dg, db, da, dfR, dfG, dfB, dfA);
                        framebuffer[off]     = static_cast<uint8_t>(std::clamp(sr * sfR + dr * dfR, 0.0f, 1.0f) * 255.0f);
                        framebuffer[off + 1] = static_cast<uint8_t>(std::clamp(sg * sfG + dg * dfG, 0.0f, 1.0f) * 255.0f);
                        framebuffer[off + 2] = static_cast<uint8_t>(std::clamp(sb * sfB + db * dfB, 0.0f, 1.0f) * 255.0f);
                        framebuffer[off + 3] = static_cast<uint8_t>(std::clamp(sa * sfA + da * dfA, 0.0f, 1.0f) * 255.0f);
                    } else {
                        float dstW = (blendDst_ == 1u) ? 1.0f : (blendDst_ == 0x0303u ? (1.0f - sa) : 0.0f);
                        float srcW = (blendSrc_ == 0x0302u) ? sa : 1.0f;
                        framebuffer[off] = static_cast<uint8_t>(std::min(1.0f, std::max(0.0f, sr * srcW + dr * dstW)) * 255.0f);
                        framebuffer[off + 1] = static_cast<uint8_t>(std::min(1.0f, std::max(0.0f, sg * srcW + dg * dstW)) * 255.0f);
                        framebuffer[off + 2] = static_cast<uint8_t>(std::min(1.0f, std::max(0.0f, sb * srcW + db * dstW)) * 255.0f);
                        framebuffer[off + 3] = static_cast<uint8_t>(std::min(1.0f, std::max(0.0f, sa + da * (1.0f - sa))) * 255.0f);
                    }
                } else {
                    framebuffer[off] = static_cast<uint8_t>(std::clamp(sr, 0.0f, 1.0f) * 255.0f);
                    framebuffer[off + 1] = static_cast<uint8_t>(std::clamp(sg, 0.0f, 1.0f) * 255.0f);
                    framebuffer[off + 2] = static_cast<uint8_t>(std::clamp(sb, 0.0f, 1.0f) * 255.0f);
                    framebuffer[off + 3] = static_cast<uint8_t>(std::clamp(sa, 0.0f, 1.0f) * 255.0f);
                }
            }
        }
    };

    if (mode == GL_TRIANGLES) {
        if (blendSupported && alphaSupported && count >= 6 && (count % 6) == 0) {
            for (int i = 0; i < count; i += 6) {
                if (!tryRasterizeQuadFast(i, 6)) {
                    rasterizeTriangle(i, i + 1, i + 2);
                    rasterizeTriangle(i + 3, i + 4, i + 5);
                }
            }
        } else {
            for (int i = 0; i + 2 < count; i += 3) rasterizeTriangle(i, i + 1, i + 2);
        }
    } else if (mode == GL_TRIANGLE_STRIP) {
        if (count == 4 && tryRasterizeQuadFast(0, 4)) return;
        for (int i = 0; i + 2 < count; ++i) {
            if ((i & 1) == 0) rasterizeTriangle(i, i + 1, i + 2);
            else rasterizeTriangle(i + 1, i, i + 2);
        }
    } else if (mode == GL_TRIANGLE_FAN) {
        if (count == 4 && tryRasterizeQuadFast(0, 4)) return;
        for (int i = 1; i + 1 < count; ++i) rasterizeTriangle(0, i, i + 1);
    }
}

void Gles1Hle::registerAllSymbols() {
    auto reg = [&](const std::string& name, TrapHandler fn) {
        fnMap_[name] = std::move(fn);
    };

    reg("glGetError", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glFinish", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glActiveTexture", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glClientActiveTexture", [this](ArmCpu& c) { activeClientTex_ = c.r[0]; c.r[0] = 0; });
    reg("glDepthMask", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glStencilMask", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glShadeModel", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glLineWidthx", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glPointSizex", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glLightxv", [](ArmCpu& c) { c.r[0] = 0; });

    reg("glEnable", [this](ArmCpu& c) {
        uint32_t cap = c.r[0];
        if (cap == GL_TEXTURE_2D) texture2DEnabled_ = true;
        else if (cap == GL_BLEND) blendEnabled_ = true;
        else if (cap == GL_ALPHA_TEST) alphaTestEnabled_ = true;
        else if (cap == GL_SCISSOR_TEST) scissorEnabled_ = true;
        c.r[0] = 0;
    });
    reg("glDisable", [this](ArmCpu& c) {
        uint32_t cap = c.r[0];
        if (cap == GL_TEXTURE_2D) texture2DEnabled_ = false;
        else if (cap == GL_BLEND) blendEnabled_ = false;
        else if (cap == GL_ALPHA_TEST) alphaTestEnabled_ = false;
        else if (cap == GL_SCISSOR_TEST) scissorEnabled_ = false;
        c.r[0] = 0;
    });
    reg("glIsEnabled", [this](ArmCpu& c) {
        uint32_t cap = c.r[0];
        if (cap == GL_TEXTURE_2D) c.r[0] = texture2DEnabled_ ? 1u : 0u;
        else if (cap == GL_BLEND) c.r[0] = blendEnabled_ ? 1u : 0u;
        else if (cap == GL_ALPHA_TEST) c.r[0] = alphaTestEnabled_ ? 1u : 0u;
        else if (cap == GL_SCISSOR_TEST) c.r[0] = scissorEnabled_ ? 1u : 0u;
        else c.r[0] = 0;
    });

    reg("glEnableClientState", [this](ArmCpu& c) {
        uint32_t arr = c.r[0];
        if (arr == GL_VERTEX_ARRAY) vertexArray_.enabled = true;
        else if (arr == GL_TEXTURE_COORD_ARRAY && activeClientTex_ == 0x84c0u) texCoordArray_.enabled = true;
        else if (arr == GL_COLOR_ARRAY) colorArray_.enabled = true;
        c.r[0] = 0;
    });
    reg("glDisableClientState", [this](ArmCpu& c) {
        uint32_t arr = c.r[0];
        if (arr == GL_VERTEX_ARRAY) vertexArray_.enabled = false;
        else if (arr == GL_TEXTURE_COORD_ARRAY && activeClientTex_ == 0x84c0u) texCoordArray_.enabled = false;
        else if (arr == GL_COLOR_ARRAY) colorArray_.enabled = false;
        c.r[0] = 0;
    });
    reg("glVertexPointer", [this](ArmCpu& c) {
        vertexArray_.size = static_cast<int32_t>(c.r[0]);
        vertexArray_.type = c.r[1];
        vertexArray_.stride = static_cast<int32_t>(c.r[2]);
        vertexArray_.ptr = c.r[3];
        c.r[0] = 0;
    });
    reg("glTexCoordPointer", [this](ArmCpu& c) {
        if (activeClientTex_ == 0x84c0u) {
            texCoordArray_.size = static_cast<int32_t>(c.r[0]);
            texCoordArray_.type = c.r[1];
            texCoordArray_.stride = static_cast<int32_t>(c.r[2]);
            texCoordArray_.ptr = c.r[3];
        }
        c.r[0] = 0;
    });
    reg("glColorPointer", [this](ArmCpu& c) {
        colorArray_.size = static_cast<int32_t>(c.r[0]);
        colorArray_.type = c.r[1];
        colorArray_.stride = static_cast<int32_t>(c.r[2]);
        colorArray_.ptr = c.r[3];
        c.r[0] = 0;
    });
    reg("glNormalPointer", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glGetPointerv", [this](ArmCpu& c) {
        if (c.r[1]) c.writeU32(c.r[1], vertexArray_.ptr);
        c.r[0] = 0;
    });
    reg("glGetIntegerv", [this](ArmCpu& c) {
        uint32_t pname = c.r[0], out = c.r[1];
        if (out) {
            if (pname == 0x0d33u) c.writeU32(out, 2048u);
            else if (pname == 0x0ba2u) {
                for (int i = 0; i < 4; ++i) c.writeU32(out + static_cast<uint32_t>(i * 4), static_cast<uint32_t>(viewport_[static_cast<size_t>(i)]));
            } else {
                c.writeU32(out, 0);
            }
        }
        c.r[0] = 0;
    });
    reg("glGetFixedv", [](ArmCpu& c) { if (c.r[1]) c.writeU32(c.r[1], 0); c.r[0] = 0; });

    reg("glBlendFunc", [this](ArmCpu& c) { blendSrc_ = c.r[0]; blendDst_ = c.r[1]; c.r[0] = 0; });
    reg("glAlphaFunc", [this](ArmCpu& c) { alphaFunc_ = c.r[0]; alphaRef_ = bitsToFloat(c.r[1]); c.r[0] = 0; });
    reg("glColor4x", [this](ArmCpu& c) {
        for (int i = 0; i < 4; ++i) color_[static_cast<size_t>(i)] = fixedToFloat(c.r[static_cast<size_t>(i)]);
        c.r[0] = 0;
    });
    reg("glClearColor", [this](ArmCpu& c) {
        for (int i = 0; i < 4; ++i) clearColor_[static_cast<size_t>(i)] = bitsToFloat(c.r[static_cast<size_t>(i)]);
        c.r[0] = 0;
    });
    reg("glClearColorx", [this](ArmCpu& c) {
        for (int i = 0; i < 4; ++i) clearColor_[static_cast<size_t>(i)] = fixedToFloat(c.r[static_cast<size_t>(i)]);
        c.r[0] = 0;
    });
    reg("glClear", [this](ArmCpu& c) {
        if ((c.r[0] & 0x4000u) != 0) {
            uint8_t rB = static_cast<uint8_t>(std::clamp(clearColor_[0], 0.0f, 1.0f) * 255.0f);
            uint8_t gB = static_cast<uint8_t>(std::clamp(clearColor_[1], 0.0f, 1.0f) * 255.0f);
            uint8_t bB = static_cast<uint8_t>(std::clamp(clearColor_[2], 0.0f, 1.0f) * 255.0f);
            uint8_t aB = static_cast<uint8_t>(std::clamp(clearColor_[3], 0.0f, 1.0f) * 255.0f);
            uint32_t px = (static_cast<uint32_t>(aB) << 24) |
                          (static_cast<uint32_t>(bB) << 16) |
                          (static_cast<uint32_t>(gB) << 8) |
                          static_cast<uint32_t>(rB);
            std::fill_n(reinterpret_cast<uint32_t*>(framebuffer.data()), framebuffer.size() / 4u, px);
        }
        c.r[0] = 0;
    });
    reg("glViewport", [this](ArmCpu& c) {
        viewport_ = {static_cast<int32_t>(c.r[0]), static_cast<int32_t>(c.r[1]),
                     static_cast<int32_t>(c.r[2]), static_cast<int32_t>(c.r[3])};
        c.r[0] = 0;
    });
    reg("glScissor", [this](ArmCpu& c) {
        scissorBox_ = {static_cast<int32_t>(c.r[0]), static_cast<int32_t>(c.r[1]),
                       static_cast<int32_t>(c.r[2]), static_cast<int32_t>(c.r[3])};
        c.r[0] = 0;
    });

    reg("glMatrixMode", [this](ArmCpu& c) { matrixMode_ = c.r[0]; c.r[0] = 0; });
    reg("glLoadIdentity", [this](ArmCpu& c) { currentStack().back() = mat4Identity(); if (matrixMode_ != GL_TEXTURE) mvpDirty_ = true; c.r[0] = 0; });
    reg("glPushMatrix", [this](ArmCpu& c) { auto& st = currentStack(); st.push_back(st.back()); c.r[0] = 0; });
    reg("glPopMatrix", [this](ArmCpu& c) { auto& st = currentStack(); if (st.size() > 1) st.pop_back(); if (matrixMode_ != GL_TEXTURE) mvpDirty_ = true; c.r[0] = 0; });
    reg("glLoadMatrixf", [this](ArmCpu& c) {
        Mat4 m{};
        for (int i = 0; i < 16; ++i) m[static_cast<size_t>(i)] = cpu_.readF32(c.r[0] + static_cast<uint32_t>(i * 4));
        currentStack().back() = m;
        if (matrixMode_ != GL_TEXTURE) mvpDirty_ = true;
        c.r[0] = 0;
    });
    reg("glLoadMatrixx", [this](ArmCpu& c) {
        Mat4 m{};
        for (int i = 0; i < 16; ++i) m[static_cast<size_t>(i)] = fixedToFloat(c.readU32(c.r[0] + static_cast<uint32_t>(i * 4)));
        currentStack().back() = m;
        if (matrixMode_ != GL_TEXTURE) mvpDirty_ = true;
        c.r[0] = 0;
    });
    reg("glMultMatrixx", [this](ArmCpu& c) {
        Mat4 m{};
        for (int i = 0; i < 16; ++i) m[static_cast<size_t>(i)] = fixedToFloat(c.readU32(c.r[0] + static_cast<uint32_t>(i * 4)));
        mulCurrent(m);
        c.r[0] = 0;
    });
    reg("glOrthox", [this](ArmCpu& c) {
        float l = fixedToFloat(c.r[0]), r = fixedToFloat(c.r[1]);
        float b = fixedToFloat(c.r[2]), t = fixedToFloat(c.r[3]);
        float n = fixedToFloat(c.readU32(c.r[13])), f = fixedToFloat(c.readU32(c.r[13] + 4u));
        float rl = (r - l != 0.0f) ? (r - l) : 1.0f;
        float tb = (t - b != 0.0f) ? (t - b) : 1.0f;
        float fn = (f - n != 0.0f) ? (f - n) : 1.0f;
        Mat4 m{};
        m[0] = 2.0f / rl; m[5] = 2.0f / tb; m[10] = -2.0f / fn;
        m[12] = -(r + l) / rl; m[13] = -(t + b) / tb; m[14] = -(f + n) / fn; m[15] = 1.0f;
        mulCurrent(m);
        c.r[0] = 0;
    });
    reg("glFrustumx", [this](ArmCpu& c) {
        float l = fixedToFloat(c.r[0]), r = fixedToFloat(c.r[1]);
        float b = fixedToFloat(c.r[2]), t = fixedToFloat(c.r[3]);
        float n = fixedToFloat(c.readU32(c.r[13])), f = fixedToFloat(c.readU32(c.r[13] + 4u));
        float rl = (r - l != 0.0f) ? (r - l) : 1.0f;
        float tb = (t - b != 0.0f) ? (t - b) : 1.0f;
        float fn = (f - n != 0.0f) ? (f - n) : 1.0f;
        Mat4 m{};
        m[0] = (2.0f * n) / rl; m[5] = (2.0f * n) / tb;
        m[8] = (r + l) / rl; m[9] = (t + b) / tb;
        m[10] = -(f + n) / fn; m[11] = -1.0f; m[14] = (-2.0f * f * n) / fn;
        mulCurrent(m);
        c.r[0] = 0;
    });
    reg("glTranslatex", [this](ArmCpu& c) {
        Mat4 m = mat4Identity();
        m[12] = fixedToFloat(c.r[0]); m[13] = fixedToFloat(c.r[1]); m[14] = fixedToFloat(c.r[2]);
        mulCurrent(m);
        c.r[0] = 0;
    });
    reg("glScalex", [this](ArmCpu& c) {
        Mat4 m = mat4Identity();
        m[0] = fixedToFloat(c.r[0]); m[5] = fixedToFloat(c.r[1]); m[10] = fixedToFloat(c.r[2]);
        mulCurrent(m);
        c.r[0] = 0;
    });
    reg("glRotatex", [this](ArmCpu& c) {
        float deg = fixedToFloat(c.r[0]);
        float x = fixedToFloat(c.r[1]), y = fixedToFloat(c.r[2]), z = fixedToFloat(c.r[3]);
        float len = std::sqrt(x * x + y * y + z * z);
        if (len == 0.0f) len = 1.0f;
        x /= len; y /= len; z /= len;
        float rad = deg * 3.14159265358979323846f / 180.0f;
        float cs = std::cos(rad), sn = std::sin(rad), ic = 1.0f - cs;
        Mat4 m = mat4Identity();
        m[0] = x * x * ic + cs; m[1] = y * x * ic + z * sn; m[2] = x * z * ic - y * sn;
        m[4] = x * y * ic - z * sn; m[5] = y * y * ic + cs; m[6] = y * z * ic + x * sn;
        m[8] = x * z * ic + y * sn; m[9] = y * z * ic - x * sn; m[10] = z * z * ic + cs;
        mulCurrent(m);
        c.r[0] = 0;
    });

    reg("glGenTextures", [this](ArmCpu& c) {
        int n = static_cast<int32_t>(c.r[0]);
        uint32_t ptr = c.r[1];
        for (int i = 0; i < n; ++i) {
            uint32_t id = nextTexId_++;
            GlesTexture tex;
            tex.id = id;
            textures[id] = std::move(tex);
            c.writeU32(ptr + static_cast<uint32_t>(i * 4), id);
        }
        c.r[0] = 0;
    });
    reg("glDeleteTextures", [this](ArmCpu& c) {
        int n = static_cast<int32_t>(c.r[0]);
        uint32_t ptr = c.r[1];
        for (int i = 0; i < n; ++i) {
            uint32_t id = c.readU32(ptr + static_cast<uint32_t>(i * 4));
            if (id == boundTexId_) boundTexPtr_ = nullptr;
            textures.erase(id);
        }
        c.r[0] = 0;
    });
    reg("glBindTexture", [this](ArmCpu& c) {
        boundTexId_ = c.r[1];
        auto it = textures.find(boundTexId_);
        boundTexPtr_ = (it != textures.end()) ? &it->second : nullptr;
        c.r[0] = 0;
    });
    auto setTexParam = [this](uint32_t pname, uint32_t param) {
        auto it = textures.find(boundTexId_);
        if (it == textures.end()) return;
        if (pname == 0x2801u) it->second.minFilter = param;
        else if (pname == 0x2800u) it->second.magFilter = param;
        else if (pname == 0x2802u) it->second.wrapS = param;
        else if (pname == 0x2803u) it->second.wrapT = param;
    };
    reg("glTexParameteri", [setTexParam](ArmCpu& c) { setTexParam(c.r[1], c.r[2]); c.r[0] = 0; });
    reg("glTexParameterf", [setTexParam](ArmCpu& c) {
        setTexParam(c.r[1], static_cast<uint32_t>(std::lround(bitsToFloat(c.r[2]))));
        c.r[0] = 0;
    });
    reg("glTexParameterx", [setTexParam](ArmCpu& c) { setTexParam(c.r[1], c.r[2]); c.r[0] = 0; });

    reg("glTexImage2D", [this](ArmCpu& c) {
        int level = static_cast<int32_t>(c.r[1]);
        int w = static_cast<int32_t>(c.r[3]);
        int h = c.readS32(c.r[13]);
        uint32_t format = c.readU32(c.r[13] + 8u);
        uint32_t type = c.readU32(c.r[13] + 12u);
        uint32_t pixelsPtr = c.readU32(c.r[13] + 16u);
        if (level != 0 || w <= 0 || h <= 0) { c.r[0] = 0; return; }
        auto it = textures.find(boundTexId_);
        if (it != textures.end()) {
            it->second.width = w;
            it->second.height = h;
            if (pixelsPtr != 0 && pixelsPtr < c.mem.size()) {
                uint32_t bpp = bytesPerPixel(format, type);
                size_t needed = static_cast<size_t>(w) * static_cast<size_t>(h) * bpp;
                size_t avail = std::min(needed, c.mem.size() - pixelsPtr);
                decodePixelsToRgba(&c.mem[pixelsPtr], avail, w, h, format, type, it->second.rgba);
            } else {
                it->second.rgba.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0);
            }
            it->second.dirty = true;
        }
        c.r[0] = 0;
    });

    reg("glTexSubImage2D", [this](ArmCpu& c) {
        int level = static_cast<int32_t>(c.r[1]);
        int xoff = static_cast<int32_t>(c.r[2]);
        int yoff = static_cast<int32_t>(c.r[3]);
        int w = c.readS32(c.r[13]);
        int h = c.readS32(c.r[13] + 4u);
        uint32_t format = c.readU32(c.r[13] + 8u);
        uint32_t type = c.readU32(c.r[13] + 12u);
        uint32_t pixelsPtr = c.readU32(c.r[13] + 16u);
        if (level != 0 || w <= 0 || h <= 0 || pixelsPtr == 0 || pixelsPtr >= c.mem.size()) { c.r[0] = 0; return; }
        auto it = textures.find(boundTexId_);
        if (it != textures.end() && it->second.width > 0 && it->second.height > 0) {
            uint32_t bpp = bytesPerPixel(format, type);
            size_t needed = static_cast<size_t>(w) * static_cast<size_t>(h) * bpp;
            size_t avail = std::min(needed, c.mem.size() - pixelsPtr);
            if (xoff == 0 && yoff == 0 && w == it->second.width && h == it->second.height) {
                decodePixelsToRgba(&c.mem[pixelsPtr], avail, w, h, format, type, it->second.rgba);
            } else {
                decodePixelsToRgba(&c.mem[pixelsPtr], avail, w, h, format, type, texSubScratch_);
                for (int row = 0; row < h; ++row) {
                    int dy = yoff + row;
                    if (dy < 0 || dy >= it->second.height) continue;
                    int copyCols = std::min(w, it->second.width - std::max(0, xoff));
                    if (copyCols > 0 && xoff >= 0) {
                        std::memcpy(&it->second.rgba[static_cast<size_t>(dy * it->second.width + xoff) * 4u],
                                    &texSubScratch_[static_cast<size_t>(row * w) * 4u],
                                    static_cast<size_t>(copyCols) * 4u);
                    }
                }
            }
            it->second.dirty = true;
        }
        c.r[0] = 0;
    });

    reg("glCopyTexImage2D", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glCopyTexSubImage2D", [this](ArmCpu& c) {
        int level = static_cast<int32_t>(c.r[1]);
        int xoff = static_cast<int32_t>(c.r[2]);
        int yoff = static_cast<int32_t>(c.r[3]);
        int fbX = c.readS32(c.r[13]);
        int fbY = c.readS32(c.r[13] + 4u);
        int w = c.readS32(c.r[13] + 8u);
        int h = c.readS32(c.r[13] + 12u);
        auto it = textures.find(boundTexId_);
        if (level == 0 && it != textures.end() && w > 0 && h > 0) {
            GlesTexture& tex = it->second;
            for (int row = 0; row < h; ++row) {
                int dy = yoff + row;
                int sy = height - 1 - (fbY + row);
                if (dy < 0 || dy >= tex.height || sy < 0 || sy >= height) continue;
                for (int col = 0; col < w; ++col) {
                    int dx = xoff + col;
                    int sx = fbX + col;
                    if (dx < 0 || dx >= tex.width || sx < 0 || sx >= width) continue;
                    size_t sOff = static_cast<size_t>(sy * width + sx) * 4u;
                    size_t dOff = static_cast<size_t>(dy * tex.width + dx) * 4u;
                    std::memcpy(&tex.rgba[dOff], &framebuffer[sOff], 4u);
                }
            }
            tex.dirty = true;
        }
        c.r[0] = 0;
    });
    reg("glCompressedTexImage2D", [](ArmCpu& c) { c.r[0] = 0; });
    reg("glTexEnvx", [this](ArmCpu& c) { if (c.r[0] == 0x2300u && c.r[1] == 0x2200u) texEnvMode_ = c.r[2]; c.r[0] = 0; });
    reg("glTexEnvf", [this](ArmCpu& c) {
        if (c.r[0] == 0x2300u && c.r[1] == 0x2200u) texEnvMode_ = static_cast<uint32_t>(std::lround(bitsToFloat(c.r[2])));
        c.r[0] = 0;
    });
    reg("glTexEnvxv", [](ArmCpu& c) { c.r[0] = 0; });

    reg("glDrawArrays", [this](ArmCpu& c) {
        uint32_t mode = c.r[0];
        int first = static_cast<int32_t>(c.r[1]);
        int count = static_cast<int32_t>(c.r[2]);
        if (count > 0) {
            drawCalls++;
            softwareDraw(mode, first, count, nullptr);
        }
        c.r[0] = 0;
    });

    reg("glDrawElements", [this](ArmCpu& c) {
        uint32_t mode = c.r[0];
        int count = static_cast<int32_t>(c.r[1]);
        uint32_t type = c.r[2];
        uint32_t ptr = c.r[3];
        if (count > 0 && ptr != 0) {
            drawCalls++;
            indexScratch_.resize(static_cast<size_t>(count));
            if (type == GL_UNSIGNED_BYTE) {
                for (int i = 0; i < count; ++i) indexScratch_[static_cast<size_t>(i)] = c.readU8(ptr + static_cast<uint32_t>(i));
            } else {
                for (int i = 0; i < count; ++i) indexScratch_[static_cast<size_t>(i)] = c.readU16(ptr + static_cast<uint32_t>(i * 2));
            }
            softwareDraw(mode, 0, count, indexScratch_.data());
        }
        c.r[0] = 0;
    });
}

} // namespace inotia3
