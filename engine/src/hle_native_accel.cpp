#include "hle_native_accel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace inotia3 {

namespace {

uint32_t crc32Bytes(uint32_t crc, const uint8_t* data, size_t len) {
    static const std::array<uint32_t, 256> kTable = []() {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256u; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
            }
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = crc ^ 0xffffffffu;
    for (size_t i = 0; i < len; ++i) {
        c = kTable[(c ^ data[i]) & 0xffu] ^ (c >> 8);
    }
    return c ^ 0xffffffffu;
}

uint32_t adler32Bytes(uint32_t adler, const uint8_t* data, size_t len) {
    constexpr uint32_t BASE = 65521u;
    constexpr size_t NMAX = 5552u;
    uint32_t sum2 = (adler >> 16) & 0xffffu;
    uint32_t s1 = adler & 0xffffu;
    size_t pos = 0;
    size_t rem = len;
    while (rem >= NMAX) {
        for (size_t k = 0; k < NMAX; ++k) {
            s1 += data[pos++];
            sum2 += s1;
        }
        s1 %= BASE;
        sum2 %= BASE;
        rem -= NMAX;
    }
    while (rem > 0) {
        s1 += data[pos++];
        sum2 += s1;
        rem--;
    }
    s1 %= BASE;
    sum2 %= BASE;
    return (sum2 << 16) | s1;
}

void pngUnfilterRow(uint8_t* mem, uint32_t rowPtr, uint32_t prevPtr,
                    uint32_t rowbytes, uint32_t bpp, uint8_t filter) {
    if (filter == 0 || rowbytes == 0) return;
    if (filter == 1u) {
        for (uint32_t i = bpp; i < rowbytes; ++i) {
            mem[rowPtr + i] = static_cast<uint8_t>(mem[rowPtr + i] + mem[rowPtr + i - bpp]);
        }
    } else if (filter == 2u) {
        for (uint32_t i = 0; i < rowbytes; ++i) {
            mem[rowPtr + i] = static_cast<uint8_t>(mem[rowPtr + i] + mem[prevPtr + i]);
        }
    } else if (filter == 3u) {
        for (uint32_t i = 0; i < bpp && i < rowbytes; ++i) {
            mem[rowPtr + i] = static_cast<uint8_t>(mem[rowPtr + i] + (mem[prevPtr + i] >> 1));
        }
        for (uint32_t i = bpp; i < rowbytes; ++i) {
            mem[rowPtr + i] = static_cast<uint8_t>(mem[rowPtr + i] + ((mem[rowPtr + i - bpp] + mem[prevPtr + i]) >> 1));
        }
    } else if (filter == 4u) {
        for (uint32_t i = 0; i < bpp && i < rowbytes; ++i) {
            mem[rowPtr + i] = static_cast<uint8_t>(mem[rowPtr + i] + mem[prevPtr + i]);
        }
        for (uint32_t i = bpp; i < rowbytes; ++i) {
            int a = mem[rowPtr + i - bpp];
            int b = mem[prevPtr + i];
            int c = mem[prevPtr + i - bpp];
            int p = b - c;
            int pc = a - c;
            int pa = p < 0 ? -p : p;
            int pb = pc < 0 ? -pc : pc;
            int pcc = p + pc;
            int pcAbs = pcc < 0 ? -pcc : pcc;
            int pr = (pa <= pb && pa <= pcAbs) ? a : ((pb <= pcAbs) ? b : c);
            mem[rowPtr + i] = static_cast<uint8_t>(mem[rowPtr + i] + pr);
        }
    }
}

struct LzmaRes {
    uint32_t inProcessed = 0;
    uint32_t outProcessed = 0;
    int32_t result = 0;
};

LzmaRes lzmaDecodeRawGuest(uint32_t lc, uint32_t lp, uint32_t pb,
                           const uint8_t* src, uint32_t srcLen,
                           uint8_t* dst, uint32_t dstLen) {
    constexpr uint32_t kTopValue = 1u << 24;
    constexpr uint32_t kNumBitModelTotalBits = 11u;
    constexpr uint32_t kBitModelTotal = 1u << kNumBitModelTotalBits;
    constexpr uint32_t kNumMoveBits = 5u;
    constexpr uint32_t kNumPosBitsMax = 4u;
    constexpr uint32_t kNumPosStatesMax = 1u << kNumPosBitsMax;
    constexpr uint32_t kLenNumLowBits = 3u;
    constexpr uint32_t kLenNumLowSymbols = 1u << kLenNumLowBits;
    constexpr uint32_t kLenNumMidBits = 3u;
    constexpr uint32_t kLenNumMidSymbols = 1u << kLenNumMidBits;
    constexpr uint32_t kLenNumHighBits = 8u;
    constexpr uint32_t kLenNumHighSymbols = 1u << kLenNumHighBits;

    constexpr uint32_t LenChoice = 0u;
    constexpr uint32_t LenChoice2 = 1u;
    constexpr uint32_t LenLow = 2u;
    constexpr uint32_t LenMid = LenLow + (kNumPosStatesMax << kLenNumLowBits);
    constexpr uint32_t LenHigh = LenMid + (kNumPosStatesMax << kLenNumMidBits);

    constexpr uint32_t kNumStates = 12u;
    constexpr uint32_t kNumLenToPosStates = 4u;
    constexpr uint32_t kStartPosModelIndex = 4u;
    constexpr uint32_t kEndPosModelIndex = 14u;
    constexpr uint32_t kNumFullDistances = 1u << (kEndPosModelIndex >> 1);
    constexpr uint32_t kNumAlignBits = 4u;
    constexpr uint32_t kAlignTableSize = 1u << kNumAlignBits;
    constexpr uint32_t kMatchMinLen = 2u;

    constexpr uint32_t IsMatch = 0u;
    constexpr uint32_t IsRep = IsMatch + (kNumStates << kNumPosBitsMax);
    constexpr uint32_t IsRepG0 = IsRep + kNumStates;
    constexpr uint32_t IsRepG1 = IsRepG0 + kNumStates;
    constexpr uint32_t IsRepG2 = IsRepG1 + kNumStates;
    constexpr uint32_t IsRep0Long = IsRepG2 + kNumStates;
    constexpr uint32_t PosSlot = IsRep0Long + (kNumStates << kNumPosBitsMax);
    constexpr uint32_t SpecPos = PosSlot + (kNumLenToPosStates << 6);
    constexpr uint32_t Align = SpecPos + kNumFullDistances - kEndPosModelIndex;
    constexpr uint32_t LenCoder = Align + kAlignTableSize;
    constexpr uint32_t RepLenCoder = LenCoder + LenHigh + kLenNumHighSymbols;
    constexpr uint32_t Literal = RepLenCoder + LenHigh + kLenNumHighSymbols;
    constexpr uint32_t LZMA_LIT_SIZE = 768u;

    static std::vector<uint16_t> p(1846u + (768u << 3));
    uint32_t numProbs = Literal + (LZMA_LIT_SIZE << (lc + lp));
    if (p.size() < numProbs) p.resize(numProbs);
    std::fill(p.begin(), p.begin() + numProbs, static_cast<uint16_t>(kBitModelTotal >> 1));

    uint32_t si = 0;
    uint32_t range = 0xffffffffu;
    uint32_t code = 0;
    for (int i = 0; i < 5; ++i) {
        code = (code << 8) | (si < srcLen ? src[si++] : 0u);
    }

    uint32_t nowPos = 0, state = 0, rep0 = 1, rep1 = 1, rep2 = 1, rep3 = 1, len = 0;
    uint32_t posStateMask = (1u << pb) - 1u;
    uint32_t literalPosMask = (1u << lp) - 1u;
    uint32_t lcShift = 8u - lc;

    auto rcBit = [&](uint32_t idx) -> uint32_t {
        uint32_t prob = p[idx];
        uint32_t bound = (range >> kNumBitModelTotalBits) * prob;
        uint32_t bit = 0;
        if (code < bound) {
            range = bound;
            p[idx] = static_cast<uint16_t>(prob + ((kBitModelTotal - prob) >> kNumMoveBits));
            bit = 0;
        } else {
            range -= bound;
            code -= bound;
            p[idx] = static_cast<uint16_t>(prob - (prob >> kNumMoveBits));
            bit = 1;
        }
        if (range < kTopValue) {
            range <<= 8;
            code = (code << 8) | (si < srcLen ? src[si++] : 0u);
        }
        return bit;
    };

    auto rcBitTree = [&](uint32_t base, uint32_t numBits) -> uint32_t {
        uint32_t m = 1;
        for (uint32_t i = 0; i < numBits; ++i) m = (m << 1) | rcBit(base + m);
        return m - (1u << numBits);
    };

    auto decodeLen = [&](uint32_t coderBase, uint32_t posState) -> uint32_t {
        if (rcBit(coderBase + LenChoice) == 0u) {
            return rcBitTree(coderBase + LenLow + (posState << kLenNumLowBits), kLenNumLowBits);
        }
        if (rcBit(coderBase + LenChoice2) == 0u) {
            return kLenNumLowSymbols + rcBitTree(coderBase + LenMid + (posState << kLenNumMidBits), kLenNumMidBits);
        }
        return kLenNumLowSymbols + kLenNumMidSymbols + rcBitTree(coderBase + LenHigh, kLenNumHighBits);
    };

    auto decodeLiteral = [&](uint8_t prevByte) -> uint8_t {
        uint32_t litBase = Literal + LZMA_LIT_SIZE * (((nowPos & literalPosMask) << lc) + (prevByte >> lcShift));
        uint32_t symbol = 1u;
        if (state >= 7u) {
            uint32_t matchByte = (nowPos >= rep0) ? dst[nowPos - rep0] : 0u;
            do {
                uint32_t matchBit = (matchByte >> 7) & 1u;
                matchByte = (matchByte << 1) & 0xffu;
                uint32_t bit = rcBit(litBase + ((1u + matchBit) << 8) + symbol);
                symbol = (symbol << 1) | bit;
                if (matchBit != bit) break;
            } while (symbol < 0x100u);
        }
        while (symbol < 0x100u) symbol = (symbol << 1) | rcBit(litBase + symbol);
        return static_cast<uint8_t>(symbol & 0xffu);
    };

    uint8_t previousByte = 0;
    if (dstLen > 0) {
        if (rcBit(IsMatch + (state << kNumPosBitsMax)) != 0u) return {si, 0u, 1};
        state = 0;
        previousByte = decodeLiteral(0);
        dst[0] = previousByte;
        nowPos = 1;
    }

    while (nowPos < dstLen) {
        uint32_t posState = nowPos & posStateMask;
        if (rcBit(IsMatch + (state << kNumPosBitsMax) + posState) == 0u) {
            previousByte = decodeLiteral(previousByte);
            dst[nowPos++] = previousByte;
            state = (state < 4u) ? 0u : (state < 10u ? state - 3u : state - 6u);
            continue;
        }
        if (rcBit(IsRep + state) == 1u) {
            if (rcBit(IsRepG0 + state) == 0u) {
                if (rcBit(IsRep0Long + (state << kNumPosBitsMax) + posState) == 0u) {
                    if (nowPos == 0u) return {si, nowPos, 1};
                    state = state < 7u ? 9u : 11u;
                    previousByte = dst[nowPos - rep0];
                    dst[nowPos++] = previousByte;
                    continue;
                }
            } else {
                uint32_t distance = 0;
                if (rcBit(IsRepG1 + state) == 0u) {
                    distance = rep1;
                } else {
                    if (rcBit(IsRepG2 + state) == 0u) distance = rep2;
                    else { distance = rep3; rep3 = rep2; }
                    rep2 = rep1;
                }
                rep1 = rep0;
                rep0 = distance;
            }
            len = decodeLen(RepLenCoder, posState) + kMatchMinLen;
            state = state < 7u ? 8u : 11u;
        } else {
            rep3 = rep2; rep2 = rep1; rep1 = rep0;
            len = decodeLen(LenCoder, posState) + kMatchMinLen;
            state = state < 7u ? 7u : 10u;
            uint32_t lenToPosState = (len - kMatchMinLen < kNumLenToPosStates) ? (len - kMatchMinLen) : (kNumLenToPosStates - 1u);
            uint32_t posSlot = rcBitTree(PosSlot + (lenToPosState << 6), 6u);
            if (posSlot >= kStartPosModelIndex) {
                uint32_t numDirectBits = (posSlot >> 1) - 1u;
                if (posSlot < kEndPosModelIndex) {
                    rep0 = (2u | (posSlot & 1u)) << numDirectBits;
                    uint32_t base = SpecPos + rep0 - posSlot - 1u;
                    uint32_t m = 1u, bitPow = 1u;
                    for (uint32_t i = 0; i < numDirectBits; ++i) {
                        uint32_t bit = rcBit(base + m);
                        m = (m << 1) | bit;
                        if (bit) rep0 |= bitPow;
                        bitPow <<= 1;
                    }
                } else {
                    rep0 = 2u | (posSlot & 1u);
                    uint32_t numDirect = numDirectBits - kNumAlignBits;
                    while (numDirect > 0u) {
                        range >>= 1;
                        if (code >= range) {
                            code -= range;
                            rep0 = (rep0 << 1) | 1u;
                        } else {
                            rep0 <<= 1;
                        }
                        if (range < kTopValue) {
                            range <<= 8;
                            code = (code << 8) | (si < srcLen ? src[si++] : 0u);
                        }
                        numDirect--;
                    }
                    rep0 <<= kNumAlignBits;
                    uint32_t m = 1u, bitPow = 1u;
                    for (uint32_t i = 0; i < kNumAlignBits; ++i) {
                        uint32_t bit = rcBit(Align + m);
                        m = (m << 1) | bit;
                        if (bit) rep0 |= bitPow;
                        bitPow <<= 1;
                    }
                }
            } else {
                rep0 = posSlot;
            }
            rep0++;
            if (rep0 == 0u) break;
        }
        if (rep0 > nowPos) return {si, nowPos, 1};
        uint32_t copyCount = std::min(len, dstLen - nowPos);
        uint32_t srcPos = nowPos - rep0;
        for (uint32_t k = 0; k < copyCount; ++k) {
            previousByte = dst[srcPos++];
            dst[nowPos++] = previousByte;
        }
    }
    return {si, nowPos, 0};
}

inline uint32_t grpFilterAlpha(int32_t a, int32_t b, uint32_t alphaVal) {
    return static_cast<uint32_t>((a * static_cast<int32_t>(255u - alphaVal) + b * static_cast<int32_t>(alphaVal)) >> 8);
}

inline uint32_t grpGetPixelFromRgb565(uint32_t r, uint32_t g, uint32_t b,
                                      uint32_t rMask, uint32_t gMask, uint32_t bMask) {
    return ((r << 8) & rMask) | ((g << 3) & gMask) | ((b >> 3) & bMask);
}

inline uint32_t grpApplySepia565(uint32_t px, uint32_t rMask, uint32_t gMask, uint32_t bMask) {
    uint32_t r = (px >> 8) & 0xf8u;
    uint32_t g = (px >> 3) & 0xfcu;
    uint32_t b = (px << 3) & 0xffu;
    uint32_t gray = (r * 0x4du + g * 0x97u + b * 0x1cu) >> 8;
    uint32_t s = (gray * 0xe6u) >> 8;
    uint32_t sr = s > 255u ? 255u : s;
    uint32_t sg = (gray * 0xdcu) >> 8;
    return ((sr << 8) & rMask) | ((sg << 3) & gMask) | ((s >> 3) & bMask);
}

} // namespace

std::vector<std::string> installNativeAccelerators(ArmCpu& cpu, const LoadedElf& elf) {
    std::vector<std::string> installed;
    auto findSym = [&](const std::string& name) -> uint32_t {
        auto it = elf.exportsByName.find(name);
        return it != elf.exportsByName.end() ? it->second : 0u;
    };
    auto hook = [&](const std::string& sym, TrapHandler handler) {
        uint32_t addr = findSym(sym);
        if (addr) {
            cpu.registerTrap(addr, "ACCEL:" + sym, std::move(handler));
            installed.push_back(sym);
        }
    };
    auto hookAlias = [&](const std::string& sym1, const std::string& sym2, const TrapHandler& handler) {
        uint32_t a1 = findSym(sym1);
        uint32_t a2 = findSym(sym2);
        if (a1) {
            cpu.registerTrap(a1, "ACCEL:" + sym1, handler);
            installed.push_back(sym1);
        }
        if (a2 && (a2 & ~1u) != (a1 & ~1u)) {
            cpu.registerTrap(a2, "ACCEL:" + sym2, handler);
            installed.push_back(sym2);
        }
    };

    hook("adler32", [](ArmCpu& c) {
        uint32_t adler = c.r[0], buf = c.r[1], len = c.r[2];
        if (buf == 0 || static_cast<uint64_t>(buf) + len > c.mem.size()) c.r[0] = 1u;
        else c.r[0] = adler32Bytes(adler, &c.mem[buf], len);
    });
    hook("crc32", [](ArmCpu& c) {
        uint32_t crc = c.r[0], buf = c.r[1], len = c.r[2];
        if (buf == 0 || static_cast<uint64_t>(buf) + len > c.mem.size()) c.r[0] = 0u;
        else c.r[0] = crc32Bytes(crc, &c.mem[buf], len);
    });
    hook("png_read_filter_row", [](ArmCpu& c) {
        uint32_t rowInfo = c.r[1], rowPtr = c.r[2], prevPtr = c.r[3];
        uint8_t filter = static_cast<uint8_t>(c.readU32(c.r[13]) & 0xffu);
        uint32_t rowbytes = c.readU32(rowInfo + 4u);
        uint32_t pixelDepth = c.readU8(rowInfo + 11u);
        uint32_t bpp = (pixelDepth + 7u) >> 3;
        pngUnfilterRow(c.mem.data(), rowPtr, prevPtr, rowbytes, bpp, filter);
        c.r[0] = 0;
    });
    hook("LzmaDecode", [](ArmCpu& c) {
        uint32_t vsPtr = c.r[0], inPtr = c.r[1], inSize = c.r[2], inProcessedPtr = c.r[3];
        uint32_t sp = c.r[13];
        uint32_t outPtr = c.readU32(sp);
        uint32_t outSize = c.readU32(sp + 4u);
        uint32_t outProcessedPtr = c.readU32(sp + 8u);
        uint32_t lc = c.readU32(vsPtr), lp = c.readU32(vsPtr + 4u), pb = c.readU32(vsPtr + 8u);
        uint32_t availIn = inPtr < c.mem.size() ? std::min<uint32_t>(inSize, static_cast<uint32_t>(c.mem.size() - inPtr)) : 0u;
        uint32_t availOut = outPtr < c.mem.size() ? std::min<uint32_t>(outSize, static_cast<uint32_t>(c.mem.size() - outPtr)) : 0u;
        LzmaRes res = lzmaDecodeRawGuest(lc, lp, pb, &c.mem[inPtr], availIn, &c.mem[outPtr], availOut);
        if (inProcessedPtr) c.writeU32(inProcessedPtr, res.inProcessed);
        if (outProcessedPtr) c.writeU32(outProcessedPtr, res.outProcessed);
        c.r[0] = static_cast<uint32_t>(res.result);
    });

    auto iDivFn = [](ArmCpu& c) {
        int32_t a = static_cast<int32_t>(c.r[0]);
        int32_t b = static_cast<int32_t>(c.r[1]);
        if (b == 0) c.r[0] = 0u;
        else if (a == INT32_MIN && b == -1) c.r[0] = 0x80000000u;
        else c.r[0] = static_cast<uint32_t>(a / b);
    };
    auto uDivFn = [](ArmCpu& c) {
        uint32_t a = c.r[0], b = c.r[1];
        c.r[0] = (b == 0u) ? 0u : (a / b);
    };
    hookAlias("__divsi3", "__aeabi_idiv", iDivFn);
    hookAlias("__udivsi3", "__aeabi_uidiv", uDivFn);
    hook("__aeabi_idivmod", [](ArmCpu& c) {
        int32_t a = static_cast<int32_t>(c.r[0]);
        int32_t b = static_cast<int32_t>(c.r[1]);
        if (b == 0) {
            c.r[0] = 0u;
            c.r[1] = 0u;
        } else if (a == INT32_MIN && b == -1) {
            c.r[0] = 0x80000000u;
            c.r[1] = 0u;
        } else {
            c.r[0] = static_cast<uint32_t>(a / b);
            c.r[1] = static_cast<uint32_t>(a % b);
        }
    });
    hook("__aeabi_uidivmod", [](ArmCpu& c) {
        uint32_t a = c.r[0], b = c.r[1];
        if (b == 0u) {
            c.r[0] = 0u;
            c.r[1] = 0u;
        } else {
            c.r[0] = a / b;
            c.r[1] = a % b;
        }
    });
    hook("__aeabi_lmul", [](ArmCpu& c) {
        uint64_t a = static_cast<uint64_t>(c.r[0]) | (static_cast<uint64_t>(c.r[1]) << 32);
        uint64_t b = static_cast<uint64_t>(c.r[2]) | (static_cast<uint64_t>(c.r[3]) << 32);
        uint64_t res = a * b;
        c.r[0] = static_cast<uint32_t>(res & 0xffffffffu);
        c.r[1] = static_cast<uint32_t>(res >> 32);
    });
    hook("__aeabi_ldivmod", [](ArmCpu& c) {
        int64_t a = static_cast<int64_t>(static_cast<uint64_t>(c.r[0]) | (static_cast<uint64_t>(c.r[1]) << 32));
        int64_t b = static_cast<int64_t>(static_cast<uint64_t>(c.r[2]) | (static_cast<uint64_t>(c.r[3]) << 32));
        uint64_t q = 0, rem = 0;
        if (b != 0) {
            if (a == INT64_MIN && b == -1) { q = static_cast<uint64_t>(INT64_MIN); rem = 0; }
            else { q = static_cast<uint64_t>(a / b); rem = static_cast<uint64_t>(a % b); }
        }
        c.r[0] = static_cast<uint32_t>(q & 0xffffffffu);
        c.r[1] = static_cast<uint32_t>(q >> 32);
        c.r[2] = static_cast<uint32_t>(rem & 0xffffffffu);
        c.r[3] = static_cast<uint32_t>(rem >> 32);
    });
    hook("__aeabi_uldivmod", [](ArmCpu& c) {
        uint64_t a = static_cast<uint64_t>(c.r[0]) | (static_cast<uint64_t>(c.r[1]) << 32);
        uint64_t b = static_cast<uint64_t>(c.r[2]) | (static_cast<uint64_t>(c.r[3]) << 32);
        uint64_t q = (b == 0u) ? 0u : (a / b);
        uint64_t rem = (b == 0u) ? 0u : (a % b);
        c.r[0] = static_cast<uint32_t>(q & 0xffffffffu);
        c.r[1] = static_cast<uint32_t>(q >> 32);
        c.r[2] = static_cast<uint32_t>(rem & 0xffffffffu);
        c.r[3] = static_cast<uint32_t>(rem >> 32);
    });

    auto u32ToF32 = [](uint32_t u) -> float {
        float f = 0.0f;
        std::memcpy(&f, &u, 4);
        return f;
    };
    auto f32ToU32 = [](float f) -> uint32_t {
        uint32_t u = 0;
        std::memcpy(&u, &f, 4);
        return u;
    };
    auto u32PairToF64 = [](uint32_t lo, uint32_t hi) -> double {
        uint64_t u = static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32);
        double d = 0.0;
        std::memcpy(&d, &u, 8);
        return d;
    };
    auto f64ToU32Pair = [](double d, ArmCpu& c) {
        uint64_t u = 0;
        std::memcpy(&u, &d, 8);
        c.r[0] = static_cast<uint32_t>(u & 0xffffffffu);
        c.r[1] = static_cast<uint32_t>(u >> 32);
    };

    hookAlias("__aeabi_fadd", "__addsf3", [=](ArmCpu& c) { c.r[0] = f32ToU32(u32ToF32(c.r[0]) + u32ToF32(c.r[1])); });
    hookAlias("__aeabi_fsub", "__subsf3", [=](ArmCpu& c) { c.r[0] = f32ToU32(u32ToF32(c.r[0]) - u32ToF32(c.r[1])); });
    hook("__aeabi_frsub", [=](ArmCpu& c) { c.r[0] = f32ToU32(u32ToF32(c.r[1]) - u32ToF32(c.r[0])); });
    hookAlias("__aeabi_fmul", "__mulsf3", [=](ArmCpu& c) { c.r[0] = f32ToU32(u32ToF32(c.r[0]) * u32ToF32(c.r[1])); });
    hookAlias("__aeabi_fdiv", "__divsf3", [=](ArmCpu& c) { c.r[0] = f32ToU32(u32ToF32(c.r[0]) / u32ToF32(c.r[1])); });
    hookAlias("__aeabi_i2f", "__floatsisf", [=](ArmCpu& c) { c.r[0] = f32ToU32(static_cast<float>(static_cast<int32_t>(c.r[0]))); });
    hookAlias("__aeabi_ui2f", "__floatunsisf", [=](ArmCpu& c) { c.r[0] = f32ToU32(static_cast<float>(c.r[0])); });
    hookAlias("__aeabi_f2iz", "__fixsfsi", [=](ArmCpu& c) { c.r[0] = static_cast<uint32_t>(static_cast<int32_t>(u32ToF32(c.r[0]))); });
    hook("__aeabi_f2uiz", [=](ArmCpu& c) {
        float f = u32ToF32(c.r[0]);
        c.r[0] = f <= 0.0f ? 0u : static_cast<uint32_t>(f);
    });
    hookAlias("__aeabi_f2d", "__extendsfdf2", [=](ArmCpu& c) { f64ToU32Pair(static_cast<double>(u32ToF32(c.r[0])), c); });
    hook("__aeabi_l2f", [=](ArmCpu& c) {
        int64_t v = static_cast<int64_t>(static_cast<uint64_t>(c.r[0]) | (static_cast<uint64_t>(c.r[1]) << 32));
        c.r[0] = f32ToU32(static_cast<float>(v));
    });
    hook("__aeabi_ul2f", [=](ArmCpu& c) {
        uint64_t v = static_cast<uint64_t>(c.r[0]) | (static_cast<uint64_t>(c.r[1]) << 32);
        c.r[0] = f32ToU32(static_cast<float>(v));
    });
    hook("__aeabi_fcmpeq", [=](ArmCpu& c) { c.r[0] = (u32ToF32(c.r[0]) == u32ToF32(c.r[1])) ? 1u : 0u; });
    hook("__aeabi_fcmplt", [=](ArmCpu& c) { c.r[0] = (u32ToF32(c.r[0]) < u32ToF32(c.r[1])) ? 1u : 0u; });
    hook("__aeabi_fcmple", [=](ArmCpu& c) { c.r[0] = (u32ToF32(c.r[0]) <= u32ToF32(c.r[1])) ? 1u : 0u; });
    hook("__aeabi_fcmpge", [=](ArmCpu& c) { c.r[0] = (u32ToF32(c.r[0]) >= u32ToF32(c.r[1])) ? 1u : 0u; });
    hook("__aeabi_fcmpgt", [=](ArmCpu& c) { c.r[0] = (u32ToF32(c.r[0]) > u32ToF32(c.r[1])) ? 1u : 0u; });
    hook("__aeabi_fcmpun", [=](ArmCpu& c) {
        c.r[0] = (std::isnan(u32ToF32(c.r[0])) || std::isnan(u32ToF32(c.r[1]))) ? 1u : 0u;
    });

    hookAlias("__aeabi_dadd", "__adddf3", [=](ArmCpu& c) { f64ToU32Pair(u32PairToF64(c.r[0], c.r[1]) + u32PairToF64(c.r[2], c.r[3]), c); });
    hookAlias("__aeabi_dsub", "__subdf3", [=](ArmCpu& c) { f64ToU32Pair(u32PairToF64(c.r[0], c.r[1]) - u32PairToF64(c.r[2], c.r[3]), c); });
    hook("__aeabi_drsub", [=](ArmCpu& c) { f64ToU32Pair(u32PairToF64(c.r[2], c.r[3]) - u32PairToF64(c.r[0], c.r[1]), c); });
    hookAlias("__aeabi_dmul", "__muldf3", [=](ArmCpu& c) { f64ToU32Pair(u32PairToF64(c.r[0], c.r[1]) * u32PairToF64(c.r[2], c.r[3]), c); });
    hookAlias("__aeabi_ddiv", "__divdf3", [=](ArmCpu& c) { f64ToU32Pair(u32PairToF64(c.r[0], c.r[1]) / u32PairToF64(c.r[2], c.r[3]), c); });
    hookAlias("__aeabi_i2d", "__floatsidf", [=](ArmCpu& c) { f64ToU32Pair(static_cast<double>(static_cast<int32_t>(c.r[0])), c); });
    hookAlias("__aeabi_ui2d", "__floatunsidf", [=](ArmCpu& c) { f64ToU32Pair(static_cast<double>(c.r[0]), c); });
    hookAlias("__aeabi_d2iz", "__fixdfsi", [=](ArmCpu& c) { c.r[0] = static_cast<uint32_t>(static_cast<int32_t>(u32PairToF64(c.r[0], c.r[1]))); });
    hookAlias("__aeabi_d2uiz", "__fixunsdfsi", [=](ArmCpu& c) {
        double d = u32PairToF64(c.r[0], c.r[1]);
        c.r[0] = d <= 0.0 ? 0u : static_cast<uint32_t>(d);
    });
    hookAlias("__aeabi_d2f", "__truncdfsf2", [=](ArmCpu& c) { c.r[0] = f32ToU32(static_cast<float>(u32PairToF64(c.r[0], c.r[1]))); });
    hook("__aeabi_l2d", [=](ArmCpu& c) {
        int64_t v = static_cast<int64_t>(static_cast<uint64_t>(c.r[0]) | (static_cast<uint64_t>(c.r[1]) << 32));
        f64ToU32Pair(static_cast<double>(v), c);
    });
    hook("__aeabi_ul2d", [=](ArmCpu& c) {
        uint64_t v = static_cast<uint64_t>(c.r[0]) | (static_cast<uint64_t>(c.r[1]) << 32);
        f64ToU32Pair(static_cast<double>(v), c);
    });
    hook("__aeabi_dcmpeq", [=](ArmCpu& c) { c.r[0] = (u32PairToF64(c.r[0], c.r[1]) == u32PairToF64(c.r[2], c.r[3])) ? 1u : 0u; });
    hook("__aeabi_dcmplt", [=](ArmCpu& c) { c.r[0] = (u32PairToF64(c.r[0], c.r[1]) < u32PairToF64(c.r[2], c.r[3])) ? 1u : 0u; });
    hook("__aeabi_dcmple", [=](ArmCpu& c) { c.r[0] = (u32PairToF64(c.r[0], c.r[1]) <= u32PairToF64(c.r[2], c.r[3])) ? 1u : 0u; });
    hook("__aeabi_dcmpge", [=](ArmCpu& c) { c.r[0] = (u32PairToF64(c.r[0], c.r[1]) >= u32PairToF64(c.r[2], c.r[3])) ? 1u : 0u; });
    hook("__aeabi_dcmpgt", [=](ArmCpu& c) { c.r[0] = (u32PairToF64(c.r[0], c.r[1]) > u32PairToF64(c.r[2], c.r[3])) ? 1u : 0u; });
    hook("__aeabi_dcmpun", [=](ArmCpu& c) {
        c.r[0] = (std::isnan(u32PairToF64(c.r[0], c.r[1])) || std::isnan(u32PairToF64(c.r[2], c.r[3]))) ? 1u : 0u;
    });

    uint32_t alphaIdxAddr = findSym("GRP_nAlphaIndex");
    uint32_t pAlphaAddr = findSym("GRP_pAlpha");
    uint32_t rMaskAddr = findSym("GRP_nRedMask");
    uint32_t gMaskAddr = findSym("GRP_nGreenMask");
    uint32_t bMaskAddr = findSym("GRP_nBlueMask");
    uint32_t nBppAddr = findSym("GRP_nBPP");
    uint32_t procGetRgbAddr = findSym("GRP_procGetRGBFromPixel");
    uint32_t procGetPxAddr = findSym("GRP_procGetPixelFromRGB");
    uint32_t getRgb565Addr = findSym("GRP_GetRGBFromPixel_565");
    uint32_t getPx565Addr = findSym("GRP_GetPixelFromRGB_565");
    uint32_t sepiaAddr = findSym("GRP_ApplySepia");
    uint32_t filterAlphaAddr = findSym("GRP_FilterAlpha");

    if (alphaIdxAddr && pAlphaAddr && filterAlphaAddr) {
        hook("GRP_FilterAlpha", [alphaIdxAddr, pAlphaAddr](ArmCpu& c) {
            uint8_t idx = c.readU8(alphaIdxAddr);
            uint16_t alphaVal = c.readU16(pAlphaAddr + static_cast<uint32_t>(idx) * 2u);
            c.r[0] = grpFilterAlpha(static_cast<int32_t>(c.r[0]), static_cast<int32_t>(c.r[1]), alphaVal);
        });
    }
    if (getRgb565Addr) {
        hook("GRP_GetRGBFromPixel_565", [](ArmCpu& c) {
            uint32_t px = c.r[0];
            c.writeU32(c.r[1], (px >> 8) & 0xf8u);
            c.writeU32(c.r[2], (px >> 3) & 0xfcu);
            c.writeU32(c.r[3], (px << 3) & 0xffu);
        });
    }
    if (rMaskAddr && gMaskAddr && bMaskAddr && getPx565Addr) {
        hook("GRP_GetPixelFromRGB_565", [rMaskAddr, gMaskAddr, bMaskAddr](ArmCpu& c) {
            c.r[0] = grpGetPixelFromRgb565(c.r[0], c.r[1], c.r[2],
                                           c.readU32(rMaskAddr), c.readU32(gMaskAddr), c.readU32(bMaskAddr));
        });
    }
    if (sepiaAddr && rMaskAddr && gMaskAddr && bMaskAddr && procGetRgbAddr && procGetPxAddr && getRgb565Addr && getPx565Addr) {
        hook("GRP_ApplySepia", [=](ArmCpu& c) {
            uint32_t curRgb = c.readU32(procGetRgbAddr) & ~1u;
            uint32_t curPx = c.readU32(procGetPxAddr) & ~1u;
            if (curRgb == (getRgb565Addr & ~1u) && curPx == (getPx565Addr & ~1u)) {
                c.r[0] = grpApplySepia565(c.r[0], c.readU32(rMaskAddr), c.readU32(gMaskAddr), c.readU32(bMaskAddr));
                return;
            }
            c.r[0] = static_cast<uint32_t>(c.callOriginal(sepiaAddr, {c.r[0], c.r[1], c.r[2], c.r[3]}));
        });
        uint32_t toneAddr = findSym("GRP_ApplyOneColorTone");
        if (toneAddr && nBppAddr) {
            hook("GRP_ApplyOneColorTone", [=](ArmCpu& c) {
                uint32_t dst = c.r[0], src = c.r[1];
                int32_t count = static_cast<int32_t>(c.r[2]);
                uint32_t cb = c.r[3];
                if (c.readU32(nBppAddr) == 2u && count >= 0 && (cb & ~1u) == (sepiaAddr & ~1u) &&
                    (c.readU32(procGetRgbAddr) & ~1u) == (getRgb565Addr & ~1u) &&
                    (c.readU32(procGetPxAddr) & ~1u) == (getPx565Addr & ~1u)) {
                    uint32_t rMask = c.readU32(rMaskAddr), gMask = c.readU32(gMaskAddr), bMask = c.readU32(bMaskAddr);
                    for (int32_t i = 0; i < count; ++i) {
                        uint16_t px = c.readU16(src + static_cast<uint32_t>(i * 2));
                        c.writeU16(dst + static_cast<uint32_t>(i * 2), grpApplySepia565(px, rMask, gMask, bMask));
                    }
                    return;
                }
                c.callOriginal(toneAddr, {dst, src, static_cast<uint32_t>(count), cb});
            });
        }
    }

    uint32_t makeFilterAddr = findSym("GRP_MakeFilter");
    uint32_t bChangedAddr = findSym("GRP_bFilterChanged");
    uint32_t nFilterCountAddr = findSym("GRP_nFilterCount");
    uint32_t pDefinedFilterAddr = findSym("GRP_pDefinedFilter");
    uint32_t pFilterTypeAddr = findSym("GRP_pFilterType");
    uint32_t pFilterAddr = findSym("GRP_pFilter");
    uint32_t fpFilterAddr = findSym("GRP_fpFilter");

    if (makeFilterAddr && bChangedAddr && nFilterCountAddr && alphaIdxAddr &&
        pDefinedFilterAddr && pFilterTypeAddr && pFilterAddr && fpFilterAddr && pAlphaAddr && filterAlphaAddr) {
        uint32_t filterAlphaCode = filterAlphaAddr & ~1u;
        hook("GRP_MakeFilter", [=](ArmCpu& c) {
            if (c.readU8(bChangedAddr) == 0u) return;
            uint8_t count = c.readU8(nFilterCountAddr);
            if (count == 0u) return;
            uint8_t type0 = c.readU8(pFilterTypeAddr);
            uint32_t defPtr0 = c.readU32(pDefinedFilterAddr + static_cast<uint32_t>(type0) * 4u);
            uint32_t fp0 = c.readU32(fpFilterAddr + static_cast<uint32_t>(type0) * 4u) & ~1u;
            if (defPtr0 == 0u && fp0 != filterAlphaCode) { c.callOriginal(makeFilterAddr); return; }
            for (uint8_t k = 1u; k < count; ++k) {
                uint8_t tk = c.readU8(pFilterTypeAddr + k);
                if ((c.readU32(fpFilterAddr + static_cast<uint32_t>(tk) * 4u) & ~1u) != filterAlphaCode) {
                    c.callOriginal(makeFilterAddr);
                    return;
                }
            }
            if (defPtr0 != 0u) {
                std::memmove(&c.mem[pFilterAddr], &c.mem[defPtr0], 1024u);
            } else {
                uint16_t alpha0 = c.readU16(pAlphaAddr);
                uint32_t w0 = 255u - alpha0;
                for (uint32_t j = 0; j < 32u; ++j) {
                    uint32_t j3 = (j << 3) * w0;
                    uint32_t row = pFilterAddr + j * 32u;
                    for (uint32_t i = 0; i < 32u; ++i) {
                        c.mem[row + i] = static_cast<uint8_t>(((j3 + (i << 3) * alpha0) >> 8) & 0xffu);
                    }
                }
            }
            for (uint8_t k = 1u; k < count; ++k) {
                uint16_t alphak = c.readU16(pAlphaAddr + static_cast<uint32_t>(k) * 2u);
                uint32_t wk = 255u - alphak;
                for (uint32_t j = 0; j < 32u; ++j) {
                    uint32_t j3 = (j << 3) * wk;
                    uint32_t row = pFilterAddr + j * 32u;
                    for (uint32_t i = 0; i < 32u; ++i) {
                        uint32_t addr = row + i;
                        c.mem[addr] = static_cast<uint8_t>(((j3 + static_cast<uint32_t>(c.mem[addr]) * alphak) >> 8) & 0xffu);
                    }
                }
            }
            c.writeU8(alphaIdxAddr, count);
        });
    }

    uint32_t dispBXAddr = findSym("GRP_nDisplayBX");
    uint32_t dispBYAddr = findSym("GRP_nDisplayBY");
    uint32_t dispEYAddr = findSym("GRP_nDisplayEY");
    uint32_t clipBXAddr = findSym("GRP_nClipBX");
    uint32_t clipBYAddr = findSym("GRP_nClipBY");
    uint32_t clipEXAddr = findSym("GRP_nClipEX");
    uint32_t clipEYAddr = findSym("GRP_nClipEY");
    uint32_t nBplAddr = findSym("GRP_nBPL");
    uint32_t nColorAddr = findSym("GRP_nColor");
    uint32_t mainFbAddr = findSym("GRP_MainFrameBuffer");
    uint32_t getFbPtrAddr = findSym("CS_GRP_GET_FRAME_BUFFER_POINTER");
    uint32_t drawVLineAddr = findSym("GRP_DrawVLine");

    auto canBlend565 = [=](ArmCpu& c) -> bool {
        if (!procGetRgbAddr || !procGetPxAddr || !getRgb565Addr || !getPx565Addr || !makeFilterAddr || !pFilterAddr) return false;
        return (c.readU32(procGetRgbAddr) & ~1u) == (getRgb565Addr & ~1u) &&
               (c.readU32(procGetPxAddr) & ~1u) == (getPx565Addr & ~1u);
    };

    if (drawVLineAddr && dispBXAddr && dispBYAddr && dispEYAddr && clipBXAddr && clipBYAddr &&
        clipEXAddr && clipEYAddr && nBppAddr && nBplAddr && nColorAddr && mainFbAddr && getFbPtrAddr && nFilterCountAddr) {
        hook("GRP_DrawVLine", [=](ArmCpu& c) {
            int32_t arg0 = static_cast<int32_t>(c.r[0]);
            int32_t arg1 = static_cast<int32_t>(c.r[1]);
            int32_t arg2 = static_cast<int32_t>(c.r[2]);
            int32_t x = arg0 + c.readS32(dispBXAddr);
            if (x < c.readS32(clipBXAddr) || x > c.readS32(clipEXAddr)) return;

            int32_t dispBY = c.readS32(dispBYAddr);
            int32_t y1 = arg1 + dispBY, y2 = arg2 + dispBY;
            if (y1 > y2) std::swap(y1, y2);
            int32_t clipBY = c.readS32(clipBYAddr), clipEY = c.readS32(clipEYAddr), dispEY = c.readS32(dispEYAddr);
            int32_t startY = std::max({dispBY, y1, clipBY});
            int32_t endY = std::min({dispEY, y2, clipEY});
            if (startY > clipEY || endY < clipBY) return;

            if (c.readU32(nBppAddr) != 2u) { c.callOriginal(drawVLineAddr, {c.r[0], c.r[1], c.r[2]}); return; }
            uint8_t filterCount = c.readU8(nFilterCountAddr);
            if (filterCount != 0u && (!rMaskAddr || !gMaskAddr || !bMaskAddr || !canBlend565(c))) {
                c.callOriginal(drawVLineAddr, {c.r[0], c.r[1], c.r[2]});
                return;
            }
            uint32_t fbPtr = static_cast<uint32_t>(c.callFunction(getFbPtrAddr, {c.readU32(mainFbAddr)}));
            if (fbPtr == 0u || (fbPtr & 1u) != 0u) {
                c.callOriginal(drawVLineAddr, {c.r[0], c.r[1], c.r[2]});
                return;
            }
            int32_t stridePx = c.readS32(nBplAddr) >> 1;
            uint16_t color = c.readU16(nColorAddr);

            if (filterCount == 0u) {
                for (int32_t y = startY; y <= endY; ++y) {
                    c.writeU16(fbPtr + static_cast<uint32_t>((y * stridePx + x) * 2), color);
                }
                return;
            }

            c.callFunction(makeFilterAddr);
            uint32_t sr5 = (color >> 11) & 0x1fu, sg5 = (color >> 6) & 0x1fu, sb5 = color & 0x1fu;
            uint32_t rMask = c.readU32(rMaskAddr), gMask = c.readU32(gMaskAddr), bMask = c.readU32(bMaskAddr);
            for (int32_t y = startY; y <= endY; ++y) {
                uint32_t pxAddr = fbPtr + static_cast<uint32_t>((y * stridePx + x) * 2);
                uint16_t dst = c.readU16(pxAddr);
                uint32_t outR = c.mem[pFilterAddr + (((dst >> 11) & 0x1fu) << 5) + sr5];
                uint32_t outG = c.mem[pFilterAddr + (((dst >> 6) & 0x1fu) << 5) + sg5];
                uint32_t outB = c.mem[pFilterAddr + ((dst & 0x1fu) << 5) + sb5];
                c.writeU16(pxAddr, grpGetPixelFromRgb565(outR, outG, outB, rMask, gMask, bMask));
            }
        });
    }

    uint32_t colorToneCountAddr = findSym("GRP_nColorToneCount");
    uint32_t extraPaletteAddr = findSym("GRP_pExtraPalette");
    uint32_t applyColorToneAddr = findSym("GRP_ApplyColorTone");
    uint32_t sprDrawAddr = findSym("SPR_Draw");
    uint32_t sprDrawFlipAddr = findSym("SPR_DrawFlip");

    auto drawSprite2Bpp = [=](ArmCpu& c, uint32_t origAddr, const std::vector<uint32_t>& args, bool flipH, bool flipV) {
        uint32_t spritePtr = args[0];
        if (spritePtr == 0u) return;

        int32_t w = static_cast<int32_t>(c.readU16(spritePtr));
        int32_t h = static_cast<int32_t>(c.readU16(spritePtr + 2u));
        int32_t ax = static_cast<int32_t>(c.readS16(spritePtr + 4u));
        int32_t ay = static_cast<int32_t>(c.readS16(spritePtr + 6u));
        int32_t baseX = c.readS32(dispBXAddr) + static_cast<int32_t>(args[1]);
        int32_t baseY = c.readS32(dispBYAddr) + static_cast<int32_t>(args[2]);

        int32_t dx0 = flipH ? (baseX + ax - w + 1) : (baseX - ax);
        int32_t dy0 = flipV ? (baseY + ay - h + 1) : (baseY - ay);
        int32_t dx1 = dx0 + w - 1;
        int32_t dy1 = dy0 + h - 1;

        int32_t sx0 = 0, sx1 = w - 1, sy0 = 0, sy1 = h - 1;
        int32_t clipBX = c.readS32(clipBXAddr), clipBY = c.readS32(clipBYAddr);
        int32_t clipEX = c.readS32(clipEXAddr), clipEY = c.readS32(clipEYAddr);

        if (dx0 < clipBX) { if (flipH) sx1 += dx0 - clipBX; else sx0 = clipBX - dx0; dx0 = clipBX; }
        if (dy0 < clipBY) { if (flipV) sy1 += dy0 - clipBY; else sy0 = clipBY - dy0; dy0 = clipBY; }
        if (dx1 > clipEX) { if (flipH) sx0 = dx1 - clipEX; else sx1 += clipEX - dx1; dx1 = clipEX; }
        if (dy1 > clipEY) { if (flipV) sy0 = dy1 - clipEY; else sy1 += clipEY - dy1; dy1 = clipEY; }

        if (sx1 < sx0 || sy1 < sy0) return;
        int32_t drawW = dx1 - dx0 + 1, drawH = dy1 - dy0 + 1;
        if (drawW <= 0 || drawH <= 0) return;

        if (c.readU32(nBppAddr) != 2u) { c.callOriginal(origAddr, args); return; }
        uint8_t filterCount = c.readU8(nFilterCountAddr);
        if (filterCount != 0u && (!rMaskAddr || !gMaskAddr || !bMaskAddr || !canBlend565(c))) {
            c.callOriginal(origAddr, args);
            return;
        }

        uint32_t palCount = c.readU8(spritePtr + 9u);
        if (palCount == 0u) palCount = 256u;
        uint32_t mask = 255u, bpp = 8u;
        if (palCount <= 2u) { mask = 1u; bpp = 1u; }
        else if (palCount <= 4u) { mask = 3u; bpp = 2u; }
        else if (palCount <= 16u) { mask = 15u; bpp = 4u; }

        int32_t rowBits = ((w * static_cast<int32_t>(bpp)) + 7) & ~7;
        uint32_t dataPtr = c.readU32(spritePtr + 0x14u);
        uint32_t transIdx = c.readU8(spritePtr + 0xau);
        uint32_t palPtr = c.readU32(spritePtr + 0xcu);

        if (c.readU8(colorToneCountAddr) != 0u) {
            c.callFunction(applyColorToneAddr, {extraPaletteAddr, palPtr, palCount});
            palPtr = extraPaletteAddr;
        }

        uint32_t fbPtr = static_cast<uint32_t>(c.callFunction(getFbPtrAddr, {c.readU32(mainFbAddr)}));
        if (fbPtr == 0u || (fbPtr & 1u) != 0u || (palPtr & 1u) != 0u) {
            c.callOriginal(origAddr, args);
            return;
        }

        int32_t rowBitStep = flipV ? -rowBits : rowBits;
        int32_t startRow = flipV ? sy1 : sy0;
        int32_t startCol = flipH ? sx1 : sx0;
        int32_t bitShiftStep = flipH ? -static_cast<int32_t>(bpp) : static_cast<int32_t>(bpp);
        int32_t byteStep = flipH ? -1 : 1;
        int32_t bitPos = startRow * rowBits + startCol * static_cast<int32_t>(bpp);
        int32_t stridePx = c.readS32(nBplAddr) >> 1;

        if (filterCount == 0u) {
            for (int32_t row = 0; row < drawH; ++row) {
                uint32_t bytePtr = dataPtr + static_cast<uint32_t>(bitPos >> 3);
                int32_t bitShift = 8 - (bitPos & 7) - static_cast<int32_t>(bpp);
                uint32_t dstRowAddr = fbPtr + static_cast<uint32_t>(((dy0 + row) * stridePx + dx0) * 2);
                for (int32_t col = 0; col < drawW; ++col) {
                    uint32_t pxIdx = (c.mem[bytePtr] >> bitShift) & mask;
                    if (pxIdx != transIdx) {
                        uint16_t color = c.readU16(palPtr + pxIdx * 2u);
                        c.writeU16(dstRowAddr + static_cast<uint32_t>(col * 2), color);
                    }
                    bitShift -= bitShiftStep;
                    if (bitShift < 0) { bitShift += 8; bytePtr = static_cast<uint32_t>(static_cast<int32_t>(bytePtr) + byteStep); }
                    else if (bitShift > 7) { bitShift -= 8; bytePtr = static_cast<uint32_t>(static_cast<int32_t>(bytePtr) + byteStep); }
                }
                bitPos += rowBitStep;
            }
            return;
        }

        c.callFunction(makeFilterAddr);
        uint32_t rMask = c.readU32(rMaskAddr), gMask = c.readU32(gMaskAddr), bMask = c.readU32(bMaskAddr);
        for (int32_t row = 0; row < drawH; ++row) {
            uint32_t bytePtr = dataPtr + static_cast<uint32_t>(bitPos >> 3);
            int32_t bitShift = 8 - (bitPos & 7) - static_cast<int32_t>(bpp);
            uint32_t dstRowAddr = fbPtr + static_cast<uint32_t>(((dy0 + row) * stridePx + dx0) * 2);
            for (int32_t col = 0; col < drawW; ++col) {
                uint32_t pxIdx = (c.mem[bytePtr] >> bitShift) & mask;
                if (pxIdx != transIdx) {
                    uint16_t src = c.readU16(palPtr + pxIdx * 2u);
                    uint32_t pxAddr = dstRowAddr + static_cast<uint32_t>(col * 2);
                    uint16_t dst = c.readU16(pxAddr);
                    uint32_t outR = c.mem[pFilterAddr + (((dst >> 11) & 0x1fu) << 5) + ((src >> 11) & 0x1fu)];
                    uint32_t outG = c.mem[pFilterAddr + (((dst >> 6) & 0x1fu) << 5) + ((src >> 6) & 0x1fu)];
                    uint32_t outB = c.mem[pFilterAddr + ((dst & 0x1fu) << 5) + (src & 0x1fu)];
                    c.writeU16(pxAddr, grpGetPixelFromRgb565(outR, outG, outB, rMask, gMask, bMask));
                }
                bitShift -= bitShiftStep;
                if (bitShift < 0) { bitShift += 8; bytePtr = static_cast<uint32_t>(static_cast<int32_t>(bytePtr) + byteStep); }
                else if (bitShift > 7) { bitShift -= 8; bytePtr = static_cast<uint32_t>(static_cast<int32_t>(bytePtr) + byteStep); }
            }
            bitPos += rowBitStep;
        }
    };

    if (sprDrawAddr && dispBXAddr && dispBYAddr && clipBXAddr && clipBYAddr && clipEXAddr && clipEYAddr &&
        nBppAddr && nBplAddr && mainFbAddr && getFbPtrAddr && nFilterCountAddr &&
        colorToneCountAddr && extraPaletteAddr && applyColorToneAddr) {
        hook("SPR_Draw", [=](ArmCpu& c) {
            drawSprite2Bpp(c, sprDrawAddr, {c.r[0], c.r[1], c.r[2]}, false, false);
        });
        if (sprDrawFlipAddr) {
            hook("SPR_DrawFlip", [=](ArmCpu& c) {
                uint32_t flag = c.r[3];
                drawSprite2Bpp(c, sprDrawFlipAddr, {c.r[0], c.r[1], c.r[2], flag},
                               (flag & 1u) != 0u, ((flag >> 1) & 1u) != 0u);
            });
        }
    }

    return installed;
}

} // namespace inotia3
