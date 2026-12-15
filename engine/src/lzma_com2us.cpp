#include "lzma_com2us.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace inotia3 {

namespace {

constexpr uint32_t kNumBitModelTotalBits = 11;
constexpr uint32_t kBitModelTotal = 1u << kNumBitModelTotalBits; // 2048
constexpr uint32_t kNumMoveBits = 5;
constexpr uint32_t kTopValue = 1u << 24;

constexpr uint32_t kNumPosBitsMax = 4;
constexpr uint32_t kNumStates = 12;
constexpr uint32_t kNumLenToPosStates = 4;
constexpr uint32_t kNumAlignBits = 4;
constexpr uint32_t kStartPosModelIndex = 4;
constexpr uint32_t kEndPosModelIndex = 14;
constexpr uint32_t kNumFullDistances = 1u << (kEndPosModelIndex >> 1); // 128
constexpr uint32_t kMatchMinLen = 2;

inline uint32_t readU32LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline uint32_t getLenToPosState(uint32_t len) {
    uint32_t l = len - kMatchMinLen;
    return l < kNumLenToPosStates ? l : kNumLenToPosStates - 1;
}

class RangeDecoder {
public:
    RangeDecoder(const uint8_t* data, size_t len)
        : data_(data), len_(len), pos_(0), range_(0xFFFFFFFFu), code_(0) {
        if (pos_ < len_) {
            pos_++; // Skip initial 0x00 byte of LZMA stream
        }
        for (int i = 0; i < 4; ++i) {
            code_ = (code_ << 8) | nextByte();
        }
    }

    inline uint8_t nextByte() {
        return pos_ < len_ ? data_[pos_++] : 0;
    }

    inline void normalize() {
        if (range_ < kTopValue) {
            range_ <<= 8;
            code_ = (code_ << 8) | nextByte();
        }
    }

    inline uint32_t decodeBit(uint16_t* probs, uint32_t idx) {
        uint32_t prob = probs[idx];
        uint32_t bound = (range_ >> kNumBitModelTotalBits) * prob;
        uint32_t bit;
        if (code_ < bound) {
            range_ = bound;
            probs[idx] = static_cast<uint16_t>(prob + ((kBitModelTotal - prob) >> kNumMoveBits));
            bit = 0;
        } else {
            range_ -= bound;
            code_ -= bound;
            probs[idx] = static_cast<uint16_t>(prob - (prob >> kNumMoveBits));
            bit = 1;
        }
        normalize();
        return bit;
    }

    inline uint32_t decodeDirectBits(uint32_t numBits) {
        uint32_t res = 0;
        for (uint32_t i = numBits; i > 0; --i) {
            range_ >>= 1;
            uint32_t t = (code_ - range_) >> 31;
            code_ -= range_ & (t - 1);
            res = (res << 1) | (1u - t);
            normalize();
        }
        return res;
    }

    inline uint32_t decodeBitTree(uint16_t* probs, uint32_t offset, uint32_t numBits) {
        uint32_t m = 1;
        for (uint32_t i = 0; i < numBits; ++i) {
            m = (m << 1) | decodeBit(probs, offset + m);
        }
        return m - (1u << numBits);
    }

    inline uint32_t decodeReverseBitTree(uint16_t* probs, uint32_t offset, uint32_t numBits) {
        uint32_t m = 1;
        uint32_t symbol = 0;
        for (uint32_t i = 0; i < numBits; ++i) {
            uint32_t bit = decodeBit(probs, offset + m);
            m = (m << 1) | bit;
            symbol |= (bit << i);
        }
        return symbol;
    }

private:
    const uint8_t* data_;
    size_t len_;
    size_t pos_;
    uint32_t range_;
    uint32_t code_;
};

struct LenDecoder {
    std::array<uint16_t, 2> choice;
    std::array<uint16_t, 16 << 3> low;
    std::array<uint16_t, 16 << 3> mid;
    std::array<uint16_t, 256> high;

    LenDecoder() {
        choice.fill(kBitModelTotal >> 1);
        low.fill(kBitModelTotal >> 1);
        mid.fill(kBitModelTotal >> 1);
        high.fill(kBitModelTotal >> 1);
    }

    uint32_t decode(RangeDecoder& rc, uint32_t posState) {
        if (rc.decodeBit(choice.data(), 0) == 0) {
            return rc.decodeBitTree(low.data(), posState << 3, 3);
        }
        if (rc.decodeBit(choice.data(), 1) == 0) {
            return 8u + rc.decodeBitTree(mid.data(), posState << 3, 3);
        }
        return 16u + rc.decodeBitTree(high.data(), 0, 8);
    }
};

} // namespace

bool Com2usLzma::decodeRaw(const uint8_t* stream, size_t streamLen,
                           const uint8_t props[5], uint32_t outSize,
                           std::vector<uint8_t>& out, std::string* err) {
    if (!stream || streamLen < 5) {
        if (err) *err = "LZMA stream too short";
        return false;
    }

    const uint8_t prop0 = props[0];
    if (prop0 >= 9 * 5 * 5) {
        if (err) *err = "Invalid LZMA property byte";
        return false;
    }

    constexpr uint32_t kMaxUncompressedSize = 64u * 1024u * 1024u;
    if (outSize > kMaxUncompressedSize) {
        if (err) *err = "LZMA uncompressed size exceeds 64 MB safety limit";
        return false;
    }

    const uint32_t lc = prop0 % 9;
    const uint32_t rem = prop0 / 9;
    const uint32_t lp = rem % 5;
    const uint32_t pb = rem / 5;
    const uint32_t posStateMask = (1u << pb) - 1u;
    const uint32_t literalPosMask = (1u << lp) - 1u;

    RangeDecoder rc(stream, streamLen);
    out.assign(outSize, 0);

    std::array<uint16_t, kNumStates << kNumPosBitsMax> isMatch;
    std::array<uint16_t, kNumStates> isRep;
    std::array<uint16_t, kNumStates> isRepG0;
    std::array<uint16_t, kNumStates> isRepG1;
    std::array<uint16_t, kNumStates> isRepG2;
    std::array<uint16_t, kNumStates << kNumPosBitsMax> isRep0Long;
    std::array<std::array<uint16_t, 64>, kNumLenToPosStates> posSlotDecoder;
    std::array<uint16_t, 1 + kNumFullDistances - kEndPosModelIndex> posDecoders;
    std::array<uint16_t, 1 << kNumAlignBits> posAlignDecoder;

    constexpr uint16_t kInitProb = kBitModelTotal >> 1;
    isMatch.fill(kInitProb);
    isRep.fill(kInitProb);
    isRepG0.fill(kInitProb);
    isRepG1.fill(kInitProb);
    isRepG2.fill(kInitProb);
    isRep0Long.fill(kInitProb);
    for (auto& arr : posSlotDecoder) arr.fill(kInitProb);
    posDecoders.fill(kInitProb);
    posAlignDecoder.fill(kInitProb);

    LenDecoder lenDecoder;
    LenDecoder repLenDecoder;
    std::vector<uint16_t> litProbs(static_cast<size_t>(0x300) << (lc + lp), kInitProb);

    uint32_t state = 0;
    uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;
    uint32_t outPos = 0;

    while (outPos < outSize) {
        const uint32_t posState = outPos & posStateMask;
        const uint32_t statePosIdx = (state << kNumPosBitsMax) + posState;

        if (rc.decodeBit(isMatch.data(), statePosIdx) == 0) {
            const uint8_t prevByte = outPos > 0 ? out[outPos - 1] : 0;
            const size_t litBase =
                (static_cast<size_t>((outPos & literalPosMask) << lc) + (prevByte >> (8 - lc))) * 0x300u;

            uint32_t symbol = 1;
            if (state >= 7) {
                uint32_t matchByte = outPos > rep0 ? out[outPos - rep0 - 1] : 0;
                do {
                    uint32_t matchBit = (matchByte >> 7) & 1u;
                    matchByte = (matchByte << 1) & 0xFFu;
                    uint32_t bit = rc.decodeBit(litProbs.data(),
                                                static_cast<uint32_t>(litBase + ((1u + matchBit) << 8) + symbol));
                    symbol = (symbol << 1) | bit;
                    if (matchBit != bit) break;
                } while (symbol < 0x100u);
            }
            while (symbol < 0x100u) {
                symbol = (symbol << 1) | rc.decodeBit(litProbs.data(), static_cast<uint32_t>(litBase + symbol));
            }
            out[outPos++] = static_cast<uint8_t>(symbol & 0xFFu);
            if (state < 4) state = 0;
            else if (state < 10) state -= 3;
            else state -= 6;
        } else {
            uint32_t len = 0;
            if (rc.decodeBit(isRep.data(), state) == 1) {
                if (rc.decodeBit(isRepG0.data(), state) == 0) {
                    if (rc.decodeBit(isRep0Long.data(), statePosIdx) == 0) {
                        state = state < 7 ? 9 : 11;
                        out[outPos] = outPos > rep0 ? out[outPos - rep0 - 1] : 0;
                        outPos++;
                        continue;
                    }
                } else {
                    uint32_t dist;
                    if (rc.decodeBit(isRepG1.data(), state) == 0) {
                        dist = rep1;
                    } else {
                        if (rc.decodeBit(isRepG2.data(), state) == 0) {
                            dist = rep2;
                        } else {
                            dist = rep3;
                            rep3 = rep2;
                        }
                        rep2 = rep1;
                    }
                    rep1 = rep0;
                    rep0 = dist;
                }
                len = repLenDecoder.decode(rc, posState) + kMatchMinLen;
                state = state < 7 ? 8 : 11;
            } else {
                rep3 = rep2;
                rep2 = rep1;
                rep1 = rep0;
                len = lenDecoder.decode(rc, posState) + kMatchMinLen;
                state = state < 7 ? 7 : 10;
                const uint32_t posSlot = rc.decodeBitTree(posSlotDecoder[getLenToPosState(len)].data(), 0, 6);
                if (posSlot >= kStartPosModelIndex) {
                    const uint32_t numDirectBits = (posSlot >> 1) - 1;
                    uint32_t dist = (2u | (posSlot & 1u)) << numDirectBits;
                    if (posSlot < kEndPosModelIndex) {
                        dist += rc.decodeReverseBitTree(posDecoders.data(), dist - posSlot, numDirectBits);
                    } else {
                        dist += rc.decodeDirectBits(numDirectBits - kNumAlignBits) << kNumAlignBits;
                        dist += rc.decodeReverseBitTree(posAlignDecoder.data(), 0, kNumAlignBits);
                    }
                    rep0 = dist;
                } else {
                    rep0 = posSlot;
                }
                if (rep0 == 0xFFFFFFFFu) {
                    break;
                }
            }

            const uint32_t dist = rep0 + 1;
            if (dist > outPos) {
                if (err) *err = "Invalid LZMA back-reference";
                return false;
            }
            for (uint32_t i = 0; i < len && outPos < outSize; ++i) {
                out[outPos] = out[outPos - dist];
                outPos++;
            }
        }
    }

    if (outPos < outSize) {
        out.resize(outPos);
    }
    return true;
}

bool Com2usLzma::decodeAssetContainer(const std::vector<uint8_t>& raw,
                                      std::vector<uint8_t>& out,
                                      std::string* err) {
    if (raw.empty()) {
        if (err) *err = "Empty input buffer";
        return false;
    }

    // Variant A: Standard Com2uS LZMA1 container
    if (raw.size() >= 15 && raw[0] == 0x01 && raw[1] == 0x00 && raw[2] == 0x5D) {
        uint32_t outSize = readU32LE(&raw[7]);
        return decodeRaw(&raw[15], raw.size() - 15, &raw[2], outSize, out, err);
    }

    // Variant B: map.dat.jpg 8-byte prefixed LZMA1 container
    if (raw.size() >= 23 && raw[8] == 0x01 && raw[9] == 0x00 && raw[10] == 0x5D) {
        uint32_t outSize = readU32LE(&raw[15]);
        return decodeRaw(&raw[23], raw.size() - 23, &raw[10], outSize, out, err);
    }

    // Variant C1: Uncompressed flag 0x00 (e.g., portrait7.pngi.jpg)
    if (raw[0] == 0x00 && raw.size() > 1) {
        out.assign(raw.begin() + 1, raw.end());
        return true;
    }

    // Variant C2: Raw unwrapped asset (e.g., i_imgfont.dat.jpg)
    out = raw;
    return true;
}

} // namespace inotia3
