#include "hle_arm_cpu.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace inotia3 {

namespace {

constexpr uint32_t FLAG_N = 0x80000000u;
constexpr uint32_t FLAG_Z = 0x40000000u;
constexpr uint32_t FLAG_C = 0x20000000u;
constexpr uint32_t FLAG_V = 0x10000000u;
constexpr uint32_t FLAG_T = 0x00000020u;

inline uint32_t clz32(uint32_t x) {
    if (x == 0) return 32u;
#if defined(__GNUC__) || defined(__clang__)
    return static_cast<uint32_t>(__builtin_clz(x));
#else
    uint32_t n = 0;
    while ((x & 0x80000000u) == 0) {
        n++;
        x <<= 1;
    }
    return n;
#endif
}

inline std::string hex32(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%x", v);
    return std::string(buf);
}

} // namespace

ArmCpu::ArmCpu(uint32_t memSize)
    : mem(memSize, 0),
      codeTrapIdx_(CODE_HOOK_RANGE >> 1, INVALID_TRAP_IDX),
      highTrapIdx_(GUEST_TRAP_SIZE >> 1, INVALID_TRAP_IDX),
      codeHookBits_(CODE_HOOK_RANGE >> 6, 0) {
    r.fill(0);
    r[13] = 0x03fb0000u; // Initial stack top (growing down)
}

bool ArmCpu::thumb() const { return (cpsr & FLAG_T) != 0; }
void ArmCpu::setThumb(bool v) {
    if (v) cpsr |= FLAG_T;
    else cpsr &= ~FLAG_T;
}

bool ArmCpu::flagN() const { return (cpsr & FLAG_N) != 0; }
bool ArmCpu::flagZ() const { return (cpsr & FLAG_Z) != 0; }
bool ArmCpu::flagC() const { return (cpsr & FLAG_C) != 0; }
bool ArmCpu::flagV() const { return (cpsr & FLAG_V) != 0; }

void ArmCpu::setFlagsNZ(uint32_t val) {
    cpsr = (cpsr & ~(FLAG_N | FLAG_Z)) | (val & 0x80000000u) | (val == 0 ? FLAG_Z : 0u);
}

void ArmCpu::setFlagsNZC(uint32_t val, bool c) {
    cpsr = (cpsr & ~(FLAG_N | FLAG_Z | FLAG_C)) |
           (val & 0x80000000u) |
           (val == 0 ? FLAG_Z : 0u) |
           (c ? FLAG_C : 0u);
}

void ArmCpu::setFlagsNZCV(uint32_t val, bool c, bool v) {
    cpsr = (cpsr & ~(FLAG_N | FLAG_Z | FLAG_C | FLAG_V)) |
           (val & 0x80000000u) |
           (val == 0 ? FLAG_Z : 0u) |
           (c ? FLAG_C : 0u) |
           (v ? FLAG_V : 0u);
}

bool ArmCpu::isTrapBypassed(uint32_t aligned) const {
    if (bypassTraps_.empty()) return false;
    for (uint32_t a : bypassTraps_) {
        if (a == aligned) return true;
    }
    return false;
}

uint16_t ArmCpu::findTrapIndex(uint32_t aligned) const {
    if (aligned >= GUEST_BASE_ADDR && aligned < CODE_HOOK_LIMIT) {
        return codeTrapIdx_[(aligned - GUEST_BASE_ADDR) >> 1];
    }
    if (aligned >= GUEST_TRAP_BASE && aligned < GUEST_TRAP_BASE + GUEST_TRAP_SIZE) {
        return highTrapIdx_[(aligned - GUEST_TRAP_BASE) >> 1];
    }
    if (!fallbackTrapIdx_.empty()) {
        auto it = fallbackTrapIdx_.find(aligned);
        if (it != fallbackTrapIdx_.end()) return it->second;
    }
    return INVALID_TRAP_IDX;
}

void ArmCpu::registerTrap(uint32_t addr, const std::string& name, TrapHandler handler) {
    uint32_t aligned = addr & ~1u;
    uint16_t existing = findTrapIndex(aligned);
    if (existing != INVALID_TRAP_IDX) {
        trapSlots_[existing].name = name;
        trapSlots_[existing].handler = std::move(handler);
    } else {
        uint16_t slotIdx = static_cast<uint16_t>(trapSlots_.size());
        trapSlots_.push_back(TrapSlot{aligned, name, std::move(handler)});
        if (aligned >= GUEST_BASE_ADDR && aligned < CODE_HOOK_LIMIT) {
            codeTrapIdx_[(aligned - GUEST_BASE_ADDR) >> 1] = slotIdx;
        } else if (aligned >= GUEST_TRAP_BASE && aligned < GUEST_TRAP_BASE + GUEST_TRAP_SIZE) {
            highTrapIdx_[(aligned - GUEST_TRAP_BASE) >> 1] = slotIdx;
        } else {
            fallbackTrapIdx_[aligned] = slotIdx;
        }
    }
    if (aligned >= GUEST_BASE_ADDR && aligned < CODE_HOOK_LIMIT) {
        uint32_t idx = (aligned - GUEST_BASE_ADDR) >> 1;
        codeHookBits_[idx >> 5] |= (1u << (idx & 31u));
    }
}

int32_t ArmCpu::callOriginal(uint32_t addr, const std::vector<uint32_t>& args, uint64_t maxCycles) {
    uint32_t entry = addr;
    uint32_t aligned = entry & ~1u;
    bypassTraps_.push_back(aligned);

    const bool inHookRange = aligned >= GUEST_BASE_ADDR && aligned < CODE_HOOK_LIMIT;
    const uint32_t bitIdx = (aligned - GUEST_BASE_ADDR) >> 1;
    const uint32_t bitWord = bitIdx >> 5;
    const uint32_t bitMask = 1u << (bitIdx & 31u);
    const bool hadBit = inHookRange && (codeHookBits_[bitWord] & bitMask) != 0;
    if (hadBit) {
        codeHookBits_[bitWord] &= ~bitMask;
    }

    struct RestoreGuard {
        ArmCpu& cpu;
        uint32_t aligned;
        bool hadBit;
        uint32_t bitWord;
        uint32_t bitMask;
        ~RestoreGuard() {
            for (auto it = cpu.bypassTraps_.rbegin(); it != cpu.bypassTraps_.rend(); ++it) {
                if (*it == aligned) {
                    cpu.bypassTraps_.erase(std::next(it).base());
                    break;
                }
            }
            if (hadBit && !cpu.isTrapBypassed(aligned)) {
                cpu.codeHookBits_[bitWord] |= bitMask;
            }
        }
    } guard{*this, aligned, hadBit, bitWord, bitMask};

    return callFunction(entry, args, maxCycles);
}

uint8_t ArmCpu::readU8(uint32_t addr) const {
    if (addr >= mem.size()) return 0;
    return mem[addr];
}

int8_t ArmCpu::readS8(uint32_t addr) const {
    return static_cast<int8_t>(readU8(addr));
}

uint16_t ArmCpu::readU16(uint32_t addr) const {
    const uint32_t sz = static_cast<uint32_t>(mem.size());
    if (sz < 2u || addr > sz - 2u) return 0;
    uint16_t v = 0;
    std::memcpy(&v, mem.data() + addr, 2);
    return v;
}

int16_t ArmCpu::readS16(uint32_t addr) const {
    return static_cast<int16_t>(readU16(addr));
}

uint32_t ArmCpu::readU32(uint32_t addr) const {
    const uint32_t sz = static_cast<uint32_t>(mem.size());
    if (sz < 4u || addr > sz - 4u) return 0;
    uint32_t v = 0;
    std::memcpy(&v, mem.data() + addr, 4);
    return v;
}

int32_t ArmCpu::readS32(uint32_t addr) const {
    return static_cast<int32_t>(readU32(addr));
}

uint64_t ArmCpu::readU64(uint32_t addr) const {
    if (static_cast<uint64_t>(addr) + 7 >= mem.size()) return 0;
    uint64_t v = 0;
    std::memcpy(&v, &mem[addr], 8);
    return v;
}

float ArmCpu::readF32(uint32_t addr) const {
    if (static_cast<uint64_t>(addr) + 3 >= mem.size()) return 0.0f;
    float v = 0.0f;
    std::memcpy(&v, &mem[addr], 4);
    return v;
}

double ArmCpu::readF64(uint32_t addr) const {
    if (static_cast<uint64_t>(addr) + 7 >= mem.size()) return 0.0;
    double v = 0.0;
    std::memcpy(&v, &mem[addr], 8);
    return v;
}

void ArmCpu::writeU8(uint32_t addr, uint32_t v) {
    if (addr >= mem.size()) return;
    mem[addr] = static_cast<uint8_t>(v & 0xffu);
}

void ArmCpu::writeU16(uint32_t addr, uint32_t v) {
    const uint32_t sz = static_cast<uint32_t>(mem.size());
    if (sz < 2u || addr > sz - 2u) return;
    uint16_t val = static_cast<uint16_t>(v & 0xffffu);
    std::memcpy(mem.data() + addr, &val, 2);
}

void ArmCpu::writeU32(uint32_t addr, uint32_t v) {
    const uint32_t sz = static_cast<uint32_t>(mem.size());
    if (sz < 4u || addr > sz - 4u) return;
    std::memcpy(mem.data() + addr, &v, 4);
}

void ArmCpu::writeU64(uint32_t addr, uint64_t v) {
    if (static_cast<uint64_t>(addr) + 7 >= mem.size()) return;
    std::memcpy(&mem[addr], &v, 8);
}

void ArmCpu::writeF32(uint32_t addr, float v) {
    if (static_cast<uint64_t>(addr) + 3 >= mem.size()) return;
    std::memcpy(&mem[addr], &v, 4);
}

void ArmCpu::writeF64(uint32_t addr, double v) {
    if (static_cast<uint64_t>(addr) + 7 >= mem.size()) return;
    std::memcpy(&mem[addr], &v, 8);
}

std::string ArmCpu::readCString(uint32_t addr, size_t maxLen) const {
    if (addr == 0 || addr >= mem.size()) return {};
    size_t limit = std::min<size_t>(mem.size() - addr, maxLen);
    size_t len = 0;
    while (len < limit && mem[addr + len] != 0) {
        len++;
    }
    return std::string(reinterpret_cast<const char*>(&mem[addr]), len);
}

size_t ArmCpu::writeCString(uint32_t addr, const std::string& str, size_t maxBytes) {
    if (addr >= mem.size()) return 0;
    size_t limit = maxBytes == SIZE_MAX ? str.size() : (maxBytes > 0 ? maxBytes - 1 : 0);
    size_t n = std::min(str.size(), limit);
    if (static_cast<uint64_t>(addr) + n < mem.size()) {
        if (n > 0) std::memcpy(&mem[addr], str.data(), n);
        mem[addr + n] = 0;
    }
    return n;
}

void ArmCpu::readBytes(uint32_t addr, uint8_t* dst, size_t length) const {
    if (!dst || addr >= mem.size() || length == 0) return;
    size_t n = std::min(length, mem.size() - addr);
    std::memcpy(dst, &mem[addr], n);
}

std::vector<uint8_t> ArmCpu::readBytesVec(uint32_t addr, size_t length) const {
    if (addr >= mem.size() || length == 0) return {};
    size_t n = std::min(length, mem.size() - addr);
    return std::vector<uint8_t>(&mem[addr], &mem[addr] + n);
}

void ArmCpu::writeBytes(uint32_t addr, const uint8_t* data, size_t length) {
    if (!data || addr >= mem.size() || length == 0) return;
    size_t n = std::min(length, mem.size() - addr);
    std::memcpy(&mem[addr], data, n);
}

CpuSnapshot ArmCpu::dumpSnapshot() const {
    return CpuSnapshot{mem, r, cpsr, cycles};
}

void ArmCpu::restoreSnapshot(const CpuSnapshot& snap) {
    if (snap.mem.size() == mem.size()) {
        mem = snap.mem;
    } else {
        size_t n = std::min(snap.mem.size(), mem.size());
        std::memcpy(mem.data(), snap.mem.data(), n);
    }
    r = snap.r;
    cpsr = snap.cpsr;
    cycles = snap.cycles;
}

int32_t ArmCpu::callFunction(uint32_t addr, const std::vector<uint32_t>& args, uint64_t maxCycles) {
    if (addr == 0) return 0;

    uint32_t alignedEntry = addr & ~1u;
    if (!isTrapBypassed(alignedEntry)) {
        uint16_t directIdx = findTrapIndex(alignedEntry);
        if (directIdx != INVALID_TRAP_IDX) {
            TrapSlot& slot = trapSlots_[directIdx];
            auto savedR = r;
            uint32_t savedCpsr = cpsr;
            if (args.size() > 4) {
                uint32_t sp = r[13] & ~7u;
                size_t stackArgCount = args.size() - 4;
                uint32_t stackBytes = static_cast<uint32_t>((stackArgCount * 4 + 7) & ~7u);
                sp -= stackBytes;
                for (size_t i = 0; i < stackArgCount; ++i) {
                    writeU32(sp + static_cast<uint32_t>(i * 4), args[4 + i]);
                }
                r[13] = sp;
            }
            for (size_t i = 0; i < 4 && i < args.size(); ++i) {
                r[i] = args[i];
            }
            lastTrapNamePtr_ = slot.name.c_str();
            slot.handler(*this);
            int32_t ret = static_cast<int32_t>(r[0]);
            r = savedR;
            cpsr = savedCpsr;
            return ret;
        }
    }

    auto savedR = r;
    uint32_t savedCpsr = cpsr;
    callDepth_++;
    int myDepth = callDepth_;

    struct DepthGuard {
        ArmCpu& cpu;
        std::array<uint32_t, 16>& savedR;
        uint32_t savedCpsr;
        ~DepthGuard() {
            cpu.callDepth_--;
            cpu.r = savedR;
            cpu.cpsr = savedCpsr;
        }
    } guard{*this, savedR, savedCpsr};

    uint32_t sp = r[13] & ~7u;
    size_t stackArgCount = args.size() > 4 ? args.size() - 4 : 0;
    if (stackArgCount > 0) {
        uint32_t stackBytes = static_cast<uint32_t>((stackArgCount * 4 + 7) & ~7u);
        sp -= stackBytes;
        for (size_t i = 0; i < stackArgCount; ++i) {
            writeU32(sp + static_cast<uint32_t>(i * 4), args[4 + i]);
        }
    }
    r[13] = sp;
    for (size_t i = 0; i < 4; ++i) {
        r[i] = i < args.size() ? args[i] : 0u;
    }
    r[14] = GUEST_HALT_ADDR;
    setThumb((addr & 1u) != 0);
    r[15] = alignedEntry;

    uint64_t startCycles = cycles;
    while (cycles - startCycles < maxCycles) {
        try {
            while (cycles - startCycles < maxCycles) {
                uint32_t pc = r[15];
                uint32_t alignedPc = pc & ~1u;
                if (alignedPc == GUEST_HALT_ADDR) {
                    return static_cast<int32_t>(r[0]);
                }

                uint16_t trapIdx = INVALID_TRAP_IDX;
                if (pc >= GUEST_TRAP_BASE) {
                    if (!isTrapBypassed(alignedPc)) {
                        trapIdx = findTrapIndex(alignedPc);
                    }
                } else if (pc >= GUEST_BASE_ADDR && pc < CODE_HOOK_LIMIT) {
                    uint32_t idx = (pc - GUEST_BASE_ADDR) >> 1;
                    if ((codeHookBits_[idx >> 5] & (1u << (idx & 31u))) != 0 && !isTrapBypassed(alignedPc)) {
                        trapIdx = codeTrapIdx_[idx];
                    }
                }

                if (trapIdx != INVALID_TRAP_IDX) {
                    TrapSlot& slot = trapSlots_[trapIdx];
                    lastTrapNamePtr_ = slot.name.c_str();
                    cycles++;
                    slot.handler(*this);
                    uint32_t lr = r[14];
                    setThumb((lr & 1u) != 0);
                    r[15] = lr & ~1u;
                    continue;
                }

                if (pc >= GUEST_TRAP_BASE && pc < GUEST_TRAP_BASE + GUEST_TRAP_SIZE) {
                    if (lastTrapNamePtr_) lastTrapName = lastTrapNamePtr_;
                    std::string msg = "Unhandled trap at " + hex32(pc);
                    if (onFault) onFault(msg, pc);
                    throw std::runtime_error(msg);
                }

                if (pc < GUEST_BASE_ADDR) {
                    if (lastTrapNamePtr_) lastTrapName = lastTrapNamePtr_;
                    std::string msg = "Null/invalid PC jump to " + hex32(pc) + " from lr=" + hex32(r[14]) +
                                      " lastTrap=" + lastTrapName;
                    if (onFault) onFault(msg, pc);
                    throw std::runtime_error(msg);
                }

                cycles++;
                if ((cpsr & FLAG_T) != 0) {
                    stepThumb(pc);
                } else {
                    stepArm(pc);
                }
            }
        } catch (const LongjmpSignal& sig) {
            if (sig.targetDepth < myDepth) {
                throw;
            }
            for (int i = 4; i <= 14; ++i) {
                r[static_cast<size_t>(i)] = readU32(sig.envAddr + static_cast<uint32_t>((i - 4) * 4));
            }
            cpsr = readU32(sig.envAddr + 44);
            r[0] = static_cast<uint32_t>(sig.val);
            uint32_t lr = r[14];
            setThumb((lr & 1u) != 0);
            r[15] = lr & ~1u;
        }
    }

    if (lastTrapNamePtr_) lastTrapName = lastTrapNamePtr_;
    throw std::runtime_error("ARM execution exceeded maxCycles at pc=" + hex32(r[15]) +
                             " (lastTrap=" + lastTrapName + ")");
}

void ArmCpu::step() {
    uint32_t pc = r[15];
    uint32_t alignedPc = pc & ~1u;
    uint16_t trapIdx = INVALID_TRAP_IDX;
    if (pc >= GUEST_TRAP_BASE) {
        if (!isTrapBypassed(alignedPc)) {
            trapIdx = findTrapIndex(alignedPc);
        }
    } else if (pc >= GUEST_BASE_ADDR && pc < CODE_HOOK_LIMIT) {
        uint32_t idx = (pc - GUEST_BASE_ADDR) >> 1;
        if ((codeHookBits_[idx >> 5] & (1u << (idx & 31u))) != 0 && !isTrapBypassed(alignedPc)) {
            trapIdx = codeTrapIdx_[idx];
        }
    }

    if (trapIdx != INVALID_TRAP_IDX) {
        TrapSlot& slot = trapSlots_[trapIdx];
        lastTrapNamePtr_ = slot.name.c_str();
        cycles++;
        slot.handler(*this);
        uint32_t lr = r[14];
        setThumb((lr & 1u) != 0);
        r[15] = lr & ~1u;
        return;
    }

    if (pc >= GUEST_TRAP_BASE && pc < GUEST_TRAP_BASE + GUEST_TRAP_SIZE) {
        if (lastTrapNamePtr_) lastTrapName = lastTrapNamePtr_;
        std::string msg = "Unhandled trap at " + hex32(pc);
        if (onFault) onFault(msg, pc);
        throw std::runtime_error(msg);
    }

    if (pc < GUEST_BASE_ADDR) {
        if (lastTrapNamePtr_) lastTrapName = lastTrapNamePtr_;
        std::string msg = "Null/invalid PC jump to " + hex32(pc) + " from lr=" + hex32(r[14]) +
                          " lastTrap=" + lastTrapName;
        if (onFault) onFault(msg, pc);
        throw std::runtime_error(msg);
    }

    cycles++;
    if ((cpsr & FLAG_T) != 0) {
        stepThumb(pc);
    } else {
        stepArm(pc);
    }
}

bool ArmCpu::checkCond(uint32_t cond) const {
    uint32_t c = cpsr;
    switch (cond) {
        case 0: return (c & FLAG_Z) != 0;
        case 1: return (c & FLAG_Z) == 0;
        case 2: return (c & FLAG_C) != 0;
        case 3: return (c & FLAG_C) == 0;
        case 4: return (c & FLAG_N) != 0;
        case 5: return (c & FLAG_N) == 0;
        case 6: return (c & FLAG_V) != 0;
        case 7: return (c & FLAG_V) == 0;
        case 8: return (c & (FLAG_C | FLAG_Z)) == FLAG_C;
        case 9: return (c & FLAG_C) == 0 || (c & FLAG_Z) != 0;
        case 10: return ((c & FLAG_N) != 0) == ((c & FLAG_V) != 0);
        case 11: return ((c & FLAG_N) != 0) != ((c & FLAG_V) != 0);
        case 12: return (c & FLAG_Z) == 0 && (((c & FLAG_N) != 0) == ((c & FLAG_V) != 0));
        case 13: return (c & FLAG_Z) != 0 || (((c & FLAG_N) != 0) != ((c & FLAG_V) != 0));
        case 14: return true;
        default: return false;
    }
}

uint32_t ArmCpu::addWithFlags(uint32_t a, uint32_t b, uint32_t carryIn, bool updateFlags) {
    uint64_t sum = static_cast<uint64_t>(a) + static_cast<uint64_t>(b) + static_cast<uint64_t>(carryIn);
    uint32_t res = static_cast<uint32_t>(sum);
    if (updateFlags) {
        bool c = sum > 0xffffffffULL;
        bool v = (((~(a ^ b) & (a ^ res)) >> 31) & 1u) != 0;
        setFlagsNZCV(res, c, v);
    }
    return res;
}

uint32_t ArmCpu::subWithFlags(uint32_t a, uint32_t b, uint32_t carryIn, bool updateFlags) {
    return addWithFlags(a, ~b, carryIn, updateFlags);
}

uint32_t ArmCpu::readRegArm(uint32_t reg, uint32_t instrAddr) const {
    if (reg == 15) return instrAddr + 8u;
    return r[reg];
}

uint32_t ArmCpu::shiftValueFast(uint32_t val, uint32_t shiftType, uint32_t amount, bool byReg) {
    bool oldC = (cpsr & FLAG_C) != 0;

    if (!byReg && amount == 0) {
        switch (shiftType) {
            case 0: // LSL #0
                shiftCarryOut_ = oldC;
                return val;
            case 1: // LSR #32
                shiftCarryOut_ = (val >> 31) != 0;
                return 0u;
            case 2: // ASR #32
                shiftCarryOut_ = (val >> 31) != 0;
                return (val & 0x80000000u) != 0 ? 0xffffffffu : 0u;
            case 3: // RRX
                shiftCarryOut_ = (val & 1u) != 0;
                return ((oldC ? 1u : 0u) << 31) | (val >> 1);
            default:
                break;
        }
    }

    uint32_t sh = amount & 0xffu;
    if (sh == 0) {
        shiftCarryOut_ = oldC;
        return val;
    }

    switch (shiftType) {
        case 0: // LSL
            if (sh < 32u) {
                shiftCarryOut_ = ((val >> (32u - sh)) & 1u) != 0;
                return val << sh;
            }
            if (sh == 32u) {
                shiftCarryOut_ = (val & 1u) != 0;
                return 0u;
            }
            shiftCarryOut_ = false;
            return 0u;
        case 1: // LSR
            if (sh < 32u) {
                shiftCarryOut_ = ((val >> (sh - 1u)) & 1u) != 0;
                return val >> sh;
            }
            if (sh == 32u) {
                shiftCarryOut_ = (val >> 31) != 0;
                return 0u;
            }
            shiftCarryOut_ = false;
            return 0u;
        case 2: // ASR
            if (sh < 32u) {
                shiftCarryOut_ = ((val >> (sh - 1u)) & 1u) != 0;
                return static_cast<uint32_t>(static_cast<int32_t>(val) >> sh);
            }
            shiftCarryOut_ = (val >> 31) != 0;
            return (val & 0x80000000u) != 0 ? 0xffffffffu : 0u;
        case 3: { // ROR
            uint32_t s = sh & 31u;
            if (s == 0) {
                shiftCarryOut_ = (val >> 31) != 0;
                return val;
            }
            shiftCarryOut_ = ((val >> (s - 1u)) & 1u) != 0;
            return (val >> s) | (val << (32u - s));
        }
        default:
            shiftCarryOut_ = oldC;
            return val;
    }
}

void ArmCpu::stepArm(uint32_t pc) {
    uint32_t instr = readU32(pc);
    uint32_t cond = (instr >> 28) & 0xfu;

    // ARMv5 BLX <label> uses cond = 0xF (unconditional)
    if (cond == 0xfu) {
        if ((instr & 0x0e000000u) == 0x0a000000u) {
            uint32_t h = (instr >> 23) & 2u;
            uint32_t off = (instr & 0x00ffffffu) << 2;
            if (off & 0x02000000u) off |= 0xfc000000u;
            r[14] = pc + 4u;
            setThumb(true);
            r[15] = pc + 8u + off + h;
            return;
        }
        r[15] = pc + 4u;
        return;
    }

    if (!checkCond(cond)) {
        r[15] = pc + 4u;
        return;
    }

    uint32_t opClass = (instr >> 25) & 0x7u;

    // 1. Branch and Branch-with-Link (101)
    if (opClass == 5u) {
        bool link = (instr & 0x01000000u) != 0;
        uint32_t off = (instr & 0x00ffffffu) << 2;
        if (off & 0x02000000u) off |= 0xfc000000u;
        if (link) {
            r[14] = pc + 4u;
        }
        r[15] = pc + 8u + off;
        return;
    }

    // 2. Block Data Transfer LDM / STM (100)
    if (opClass == 4u) {
        bool p = (instr & 0x01000000u) != 0;
        bool u = (instr & 0x00800000u) != 0;
        bool w = (instr & 0x00200000u) != 0;
        bool l = (instr & 0x00100000u) != 0;
        uint32_t rn = (instr >> 16) & 0xfu;
        uint32_t regList = instr & 0xffffu;

        uint32_t count = 0;
        for (int i = 0; i < 16; ++i) {
            if ((regList & (1u << i)) != 0) count++;
        }

        uint32_t base = r[rn];
        uint32_t addr = u ? (p ? base + 4u : base)
                          : (p ? base - count * 4u : base - count * 4u + 4u);
        uint32_t newBase = u ? base + count * 4u : base - count * 4u;
        bool pcLoaded = false;

        if (l) {
            for (int i = 0; i < 16; ++i) {
                if ((regList & (1u << i)) != 0) {
                    uint32_t val = readU32(addr);
                    addr += 4u;
                    if (i == 15) {
                        setThumb((val & 1u) != 0);
                        r[15] = val & ~1u;
                        pcLoaded = true;
                    } else {
                        r[static_cast<size_t>(i)] = val;
                    }
                }
            }
            if (w && (regList & (1u << rn)) == 0) {
                r[rn] = newBase;
            }
        } else {
            for (int i = 0; i < 16; ++i) {
                if ((regList & (1u << i)) != 0) {
                    uint32_t val = (i == 15) ? (pc + 12u) : r[static_cast<size_t>(i)];
                    writeU32(addr, val);
                    addr += 4u;
                }
            }
            if (w) {
                r[rn] = newBase;
            }
        }

        if (!pcLoaded) {
            r[15] = pc + 4u;
        }
        return;
    }

    // 3. Single Data Transfer LDR/STR/LDRB/STRB (010 / 011)
    if (opClass == 2u || opClass == 3u) {
        bool regOffset = (opClass == 3u);
        if (regOffset && (instr & 0x10u) != 0) {
            r[15] = pc + 4u;
            return;
        }
        bool p = (instr & 0x01000000u) != 0;
        bool u = (instr & 0x00800000u) != 0;
        bool b = (instr & 0x00400000u) != 0;
        bool w = (instr & 0x00200000u) != 0;
        bool l = (instr & 0x00100000u) != 0;
        uint32_t rn = (instr >> 16) & 0xfu;
        uint32_t rd = (instr >> 12) & 0xfu;

        uint32_t offset = 0;
        if (regOffset) {
            uint32_t rm = instr & 0xfu;
            uint32_t shiftType = (instr >> 5) & 3u;
            uint32_t shiftImm = (instr >> 7) & 0x1fu;
            offset = shiftValueFast(r[rm], shiftType, shiftImm, false);
        } else {
            offset = instr & 0xfffu;
        }

        uint32_t base = readRegArm(rn, pc);
        uint32_t indexed = u ? (base + offset) : (base - offset);
        uint32_t addr = p ? indexed : base;

        bool wrotePc = false;
        if (l) {
            uint32_t val = b ? static_cast<uint32_t>(readU8(addr)) : readU32(addr);
            if (rd == 15u) {
                setThumb((val & 1u) != 0);
                r[15] = val & ~1u;
                wrotePc = true;
            } else {
                r[rd] = val;
            }
        } else {
            uint32_t val = (rd == 15u) ? (pc + 12u) : r[rd];
            if (b) writeU8(addr, val);
            else writeU32(addr, val);
        }

        if ((!p || w) && (!l || rn != rd)) {
            r[rn] = indexed;
        }
        if (!wrotePc) {
            r[15] = pc + 4u;
        }
        return;
    }

    // 4. Data Processing & Misc (000 / 001)
    if (opClass == 0u || opClass == 1u) {
        if (opClass == 0u && (instr & 0x90u) == 0x90u) {
            uint32_t sub = (instr >> 4) & 0xfu;
            if (sub == 0x9u) {
                if ((instr & 0x0fb00ff0u) == 0x01000090u) {
                    // SWP / SWPB
                    bool b = (instr & 0x00400000u) != 0;
                    uint32_t rn = (instr >> 16) & 0xfu;
                    uint32_t rd = (instr >> 12) & 0xfu;
                    uint32_t rm = instr & 0xfu;
                    uint32_t addr = r[rn];
                    uint32_t tmp = b ? static_cast<uint32_t>(readU8(addr)) : readU32(addr);
                    if (b) writeU8(addr, r[rm]);
                    else writeU32(addr, r[rm]);
                    r[rd] = tmp;
                    r[15] = pc + 4u;
                    return;
                }
                bool isLong = (instr & 0x00800000u) != 0;
                bool sFlag = (instr & 0x00100000u) != 0;
                uint32_t rd = (instr >> 16) & 0xfu;
                uint32_t rn = (instr >> 12) & 0xfu;
                uint32_t rs = (instr >> 8) & 0xfu;
                uint32_t rm = instr & 0xfu;

                if (!isLong) {
                    uint32_t acc = (instr & 0x00200000u) != 0 ? r[rn] : 0u;
                    uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(r[rm]) * static_cast<int32_t>(r[rs])) + acc;
                    r[rd] = res;
                    if (sFlag) setFlagsNZ(res);
                } else {
                    bool isSigned = (instr & 0x00400000u) != 0;
                    bool isAcc = (instr & 0x00200000u) != 0;
                    uint64_t u64 = 0;
                    if (isSigned) {
                        int64_t a = static_cast<int64_t>(static_cast<int32_t>(r[rm]));
                        int64_t b = static_cast<int64_t>(static_cast<int32_t>(r[rs]));
                        int64_t prod = a * b;
                        if (isAcc) {
                            uint64_t accRaw = (static_cast<uint64_t>(r[rd]) << 32) | static_cast<uint64_t>(r[rn]);
                            prod += static_cast<int64_t>(accRaw);
                        }
                        u64 = static_cast<uint64_t>(prod);
                    } else {
                        uint64_t a = static_cast<uint64_t>(r[rm]);
                        uint64_t b = static_cast<uint64_t>(r[rs]);
                        u64 = a * b;
                        if (isAcc) {
                            u64 += (static_cast<uint64_t>(r[rd]) << 32) | static_cast<uint64_t>(r[rn]);
                        }
                    }
                    uint32_t lo = static_cast<uint32_t>(u64 & 0xffffffffULL);
                    uint32_t hi = static_cast<uint32_t>((u64 >> 32) & 0xffffffffULL);
                    r[rn] = lo;
                    r[rd] = hi;
                    if (sFlag) {
                        cpsr = (cpsr & ~(FLAG_N | FLAG_Z)) |
                               (hi & 0x80000000u) |
                               (u64 == 0ULL ? FLAG_Z : 0u);
                    }
                }
                r[15] = pc + 4u;
                return;
            }

            // Halfword / Signed / Doubleword transfer
            uint32_t sh = (instr >> 5) & 3u;
            bool p = (instr & 0x01000000u) != 0;
            bool u = (instr & 0x00800000u) != 0;
            bool iBit = (instr & 0x00400000u) != 0;
            bool w = (instr & 0x00200000u) != 0;
            bool l = (instr & 0x00100000u) != 0;
            uint32_t rn = (instr >> 16) & 0xfu;
            uint32_t rd = (instr >> 12) & 0xfu;
            uint32_t offset = iBit ? (((instr >> 4) & 0xf0u) | (instr & 0xfu)) : r[instr & 0xfu];

            uint32_t base = readRegArm(rn, pc);
            uint32_t indexed = u ? (base + offset) : (base - offset);
            uint32_t addr = p ? indexed : base;

            if (!l && sh == 1u) {
                writeU16(addr, r[rd]);
            } else if (!l && sh == 2u) {
                r[rd] = readU32(addr);
                if (rd + 1u < 16u) r[rd + 1u] = readU32(addr + 4u);
            } else if (!l && sh == 3u) {
                writeU32(addr, r[rd]);
                if (rd + 1u < 16u) writeU32(addr + 4u, r[rd + 1u]);
            } else if (l && sh == 1u) {
                r[rd] = readU16(addr);
            } else if (l && sh == 2u) {
                r[rd] = static_cast<uint32_t>(static_cast<int32_t>(readS8(addr)));
            } else if (l && sh == 3u) {
                r[rd] = static_cast<uint32_t>(static_cast<int32_t>(readS16(addr)));
            }

            bool isLoad = l || (sh == 2u);
            if ((!p || w) && (!isLoad || rn != rd)) {
                r[rn] = indexed;
            }
            r[15] = pc + 4u;
            return;
        }

        // Misc BX / BLX / CLZ / MRS / MSR
        if (opClass == 0u && (instr & 0x01900000u) == 0x01000000u) {
            uint32_t subOp = (instr >> 4) & 0xfu;
            if (subOp == 1u && (instr & 0x0ffffff0u) == 0x012fff10u) {
                uint32_t target = readRegArm(instr & 0xfu, pc);
                setThumb((target & 1u) != 0);
                r[15] = target & ~1u;
                return;
            }
            if (subOp == 3u && (instr & 0x0ffffff0u) == 0x012fff30u) {
                uint32_t target = readRegArm(instr & 0xfu, pc);
                r[14] = pc + 4u;
                setThumb((target & 1u) != 0);
                r[15] = target & ~1u;
                return;
            }
            if (subOp == 1u && (instr & 0x0fff0ff0u) == 0x016f0f10u) {
                uint32_t rd = (instr >> 12) & 0xfu;
                uint32_t rm = instr & 0xfu;
                r[rd] = clz32(r[rm]);
                r[15] = pc + 4u;
                return;
            }
            if ((instr & 0x0fbf0fffu) == 0x010f0000u) {
                uint32_t rd = (instr >> 12) & 0xfu;
                r[rd] = cpsr;
                r[15] = pc + 4u;
                return;
            }
            if ((instr & 0x0db0f000u) == 0x0120f000u) {
                uint32_t rm = instr & 0xfu;
                uint32_t fieldMask = (instr >> 16) & 0xfu;
                if (fieldMask & 8u) {
                    cpsr = (cpsr & 0x0fffffffu) | (r[rm] & 0xf0000000u);
                }
                r[15] = pc + 4u;
                return;
            }
        }

        // Standard Data Processing
        uint32_t opcode = (instr >> 21) & 0xfu;
        bool s = (instr & 0x00100000u) != 0;
        uint32_t rn = (instr >> 16) & 0xfu;
        uint32_t rd = (instr >> 12) & 0xfu;

        uint32_t op2 = 0;
        bool shiftCarry = flagC();
        if (opClass == 1u) {
            uint32_t imm = instr & 0xffu;
            uint32_t rot = ((instr >> 8) & 0xfu) * 2u;
            if (rot == 0) {
                op2 = imm;
            } else {
                op2 = (imm >> rot) | (imm << (32u - rot));
                shiftCarry = (op2 & 0x80000000u) != 0;
            }
        } else {
            uint32_t rm = instr & 0xfu;
            bool byReg = (instr & 0x10u) != 0;
            uint32_t shiftType = (instr >> 5) & 3u;
            uint32_t rmVal = (rm == 15u) ? (byReg ? (pc + 12u) : (pc + 8u)) : r[rm];
            uint32_t amount = byReg ? (r[(instr >> 8) & 0xfu] & 0xffu) : ((instr >> 7) & 0x1fu);
            op2 = shiftValueFast(rmVal, shiftType, amount, byReg);
            shiftCarry = shiftCarryOut_;
        }

        uint32_t rnVal = (rn == 15u) ? ((opClass == 0u && (instr & 0x10u) != 0) ? (pc + 12u) : (pc + 8u)) : r[rn];

        uint32_t res = 0;
        bool writeRd = true;

        switch (opcode) {
            case 0: res = rnVal & op2; if (s) setFlagsNZC(res, shiftCarry); break;
            case 1: res = rnVal ^ op2; if (s) setFlagsNZC(res, shiftCarry); break;
            case 2: res = subWithFlags(rnVal, op2, 1u, s); break;
            case 3: res = subWithFlags(op2, rnVal, 1u, s); break;
            case 4: res = addWithFlags(rnVal, op2, 0u, s); break;
            case 5: res = addWithFlags(rnVal, op2, flagC() ? 1u : 0u, s); break;
            case 6: res = subWithFlags(rnVal, op2, flagC() ? 1u : 0u, s); break;
            case 7: res = subWithFlags(op2, rnVal, flagC() ? 1u : 0u, s); break;
            case 8: writeRd = false; setFlagsNZC(rnVal & op2, shiftCarry); break;
            case 9: writeRd = false; setFlagsNZC(rnVal ^ op2, shiftCarry); break;
            case 10: writeRd = false; subWithFlags(rnVal, op2, 1u, true); break;
            case 11: writeRd = false; addWithFlags(rnVal, op2, 0u, true); break;
            case 12: res = rnVal | op2; if (s) setFlagsNZC(res, shiftCarry); break;
            case 13: res = op2; if (s) setFlagsNZC(res, shiftCarry); break;
            case 14: res = rnVal & ~op2; if (s) setFlagsNZC(res, shiftCarry); break;
            case 15: res = ~op2; if (s) setFlagsNZC(res, shiftCarry); break;
        }

        if (writeRd) {
            if (rd == 15u) {
                r[15] = res & ~3u;
                return;
            }
            r[rd] = res;
        }
        r[15] = pc + 4u;
        return;
    }

    r[15] = pc + 4u;
}

void ArmCpu::stepThumb(uint32_t pc) {
    uint16_t ins = readU16(pc);
    uint32_t top3 = ins >> 13;

    // Format 1 & 2
    if (top3 == 0u) {
        uint32_t op = (ins >> 11) & 3u;
        if (op == 3u) {
            bool isImm = (ins & 0x0400u) != 0;
            bool isSub = (ins & 0x0200u) != 0;
            uint32_t rnOrImm = (ins >> 6) & 7u;
            uint32_t rs = (ins >> 3) & 7u;
            uint32_t rd = ins & 7u;
            uint32_t rhs = isImm ? rnOrImm : r[rnOrImm];
            r[rd] = isSub ? subWithFlags(r[rs], rhs, 1u, true) : addWithFlags(r[rs], rhs, 0u, true);
        } else {
            uint32_t imm5 = (ins >> 6) & 0x1fu;
            uint32_t rs = (ins >> 3) & 7u;
            uint32_t rd = ins & 7u;
            uint32_t shifted = shiftValueFast(r[rs], op, imm5, false);
            r[rd] = shifted;
            setFlagsNZC(shifted, shiftCarryOut_);
        }
        r[15] = pc + 2u;
        return;
    }

    // Format 3
    if (top3 == 1u) {
        uint32_t op = (ins >> 11) & 3u;
        uint32_t rd = (ins >> 8) & 7u;
        uint32_t imm8 = ins & 0xffu;
        switch (op) {
            case 0: r[rd] = imm8; setFlagsNZ(imm8); break;
            case 1: subWithFlags(r[rd], imm8, 1u, true); break;
            case 2: r[rd] = addWithFlags(r[rd], imm8, 0u, true); break;
            case 3: r[rd] = subWithFlags(r[rd], imm8, 1u, true); break;
        }
        r[15] = pc + 2u;
        return;
    }

    // Formats 4, 5, 6, 7, 8
    if (top3 == 2u) {
        uint32_t sub = (ins >> 10) & 7u;
        if (sub == 0u) {
            uint32_t op = (ins >> 6) & 0xfu;
            uint32_t rs = (ins >> 3) & 7u;
            uint32_t rd = ins & 7u;
            uint32_t a = r[rd];
            uint32_t b = r[rs];
            switch (op) {
                case 0: r[rd] = a & b; setFlagsNZ(r[rd]); break;
                case 1: r[rd] = a ^ b; setFlagsNZ(r[rd]); break;
                case 2: {
                    uint32_t sh = shiftValueFast(a, 0u, b & 0xffu, true);
                    r[rd] = sh;
                    setFlagsNZC(sh, shiftCarryOut_);
                    break;
                }
                case 3: {
                    uint32_t sh = shiftValueFast(a, 1u, b & 0xffu, true);
                    r[rd] = sh;
                    setFlagsNZC(sh, shiftCarryOut_);
                    break;
                }
                case 4: {
                    uint32_t sh = shiftValueFast(a, 2u, b & 0xffu, true);
                    r[rd] = sh;
                    setFlagsNZC(sh, shiftCarryOut_);
                    break;
                }
                case 5: r[rd] = addWithFlags(a, b, flagC() ? 1u : 0u, true); break;
                case 6: r[rd] = subWithFlags(a, b, flagC() ? 1u : 0u, true); break;
                case 7: {
                    uint32_t sh = shiftValueFast(a, 3u, b & 0xffu, true);
                    r[rd] = sh;
                    setFlagsNZC(sh, shiftCarryOut_);
                    break;
                }
                case 8: setFlagsNZ(a & b); break;
                case 9: r[rd] = subWithFlags(0u, b, 1u, true); break;
                case 10: subWithFlags(a, b, 1u, true); break;
                case 11: addWithFlags(a, b, 0u, true); break;
                case 12: r[rd] = a | b; setFlagsNZ(r[rd]); break;
                case 13:
                    r[rd] = static_cast<uint32_t>(static_cast<int32_t>(a) * static_cast<int32_t>(b));
                    setFlagsNZ(r[rd]);
                    break;
                case 14: r[rd] = a & ~b; setFlagsNZ(r[rd]); break;
                case 15: r[rd] = ~b; setFlagsNZ(r[rd]); break;
            }
            r[15] = pc + 2u;
            return;
        }

        if (sub == 1u) {
            uint32_t op = (ins >> 8) & 3u;
            uint32_t h1 = (ins >> 7) & 1u;
            uint32_t h2 = (ins >> 6) & 1u;
            uint32_t rs = (h2 << 3) | ((ins >> 3) & 7u);
            uint32_t rd = (h1 << 3) | (ins & 7u);
            uint32_t rsVal = (rs == 15u) ? (pc + 4u) : r[rs];

            if (op == 3u) {
                if (h1 == 1u) {
                    r[14] = (pc + 2u) | 1u;
                }
                setThumb((rsVal & 1u) != 0);
                r[15] = rsVal & ~1u;
                return;
            }

            if (op == 0u) {
                uint32_t rdVal = (rd == 15u) ? (pc + 4u) : r[rd];
                uint32_t sum = rdVal + rsVal;
                if (rd == 15u) {
                    r[15] = sum & ~1u;
                    return;
                }
                r[rd] = sum;
            } else if (op == 1u) {
                uint32_t rdVal = (rd == 15u) ? (pc + 4u) : r[rd];
                subWithFlags(rdVal, rsVal, 1u, true);
            } else {
                if (rd == 15u) {
                    r[15] = rsVal & ~1u;
                    return;
                }
                r[rd] = rsVal;
            }
            r[15] = pc + 2u;
            return;
        }

        if ((ins & 0xf800u) == 0x4800u) {
            uint32_t rd = (ins >> 8) & 7u;
            uint32_t imm8 = ins & 0xffu;
            uint32_t addr = ((pc + 4u) & ~3u) + imm8 * 4u;
            r[rd] = readU32(addr);
            r[15] = pc + 2u;
            return;
        }

        uint32_t ro = (ins >> 6) & 7u;
        uint32_t rb = (ins >> 3) & 7u;
        uint32_t rd = ins & 7u;
        uint32_t addr = r[rb] + r[ro];
        if ((ins & 0x0200u) == 0) {
            bool l = (ins & 0x0800u) != 0;
            bool b = (ins & 0x0400u) != 0;
            if (l) {
                r[rd] = b ? static_cast<uint32_t>(readU8(addr)) : readU32(addr);
            } else if (b) {
                writeU8(addr, r[rd]);
            } else {
                writeU32(addr, r[rd]);
            }
        } else {
            uint32_t op = (ins >> 10) & 3u;
            switch (op) {
                case 0: writeU16(addr, r[rd]); break;
                case 1: r[rd] = static_cast<uint32_t>(static_cast<int32_t>(readS8(addr))); break;
                case 2: r[rd] = readU16(addr); break;
                case 3: r[rd] = static_cast<uint32_t>(static_cast<int32_t>(readS16(addr))); break;
            }
        }
        r[15] = pc + 2u;
        return;
    }

    // Format 9
    if (top3 == 3u) {
        bool b = (ins & 0x1000u) != 0;
        bool l = (ins & 0x0800u) != 0;
        uint32_t imm5 = (ins >> 6) & 0x1fu;
        uint32_t rb = (ins >> 3) & 7u;
        uint32_t rd = ins & 7u;
        uint32_t addr = r[rb] + (b ? imm5 : imm5 * 4u);
        if (l) {
            r[rd] = b ? static_cast<uint32_t>(readU8(addr)) : readU32(addr);
        } else if (b) {
            writeU8(addr, r[rd]);
        } else {
            writeU32(addr, r[rd]);
        }
        r[15] = pc + 2u;
        return;
    }

    // Format 10 & 11
    if (top3 == 4u) {
        if ((ins & 0x1000u) == 0) {
            bool l = (ins & 0x0800u) != 0;
            uint32_t imm5 = (ins >> 6) & 0x1fu;
            uint32_t rb = (ins >> 3) & 7u;
            uint32_t rd = ins & 7u;
            uint32_t addr = r[rb] + imm5 * 2u;
            if (l) r[rd] = readU16(addr);
            else writeU16(addr, r[rd]);
        } else {
            bool l = (ins & 0x0800u) != 0;
            uint32_t rd = (ins >> 8) & 7u;
            uint32_t addr = r[13] + (ins & 0xffu) * 4u;
            if (l) r[rd] = readU32(addr);
            else writeU32(addr, r[rd]);
        }
        r[15] = pc + 2u;
        return;
    }

    // Format 12, 13, 14
    if (top3 == 5u) {
        if ((ins & 0x1000u) == 0) {
            bool sp = (ins & 0x0800u) != 0;
            uint32_t rd = (ins >> 8) & 7u;
            uint32_t imm = (ins & 0xffu) * 4u;
            uint32_t base = sp ? r[13] : ((pc + 4u) & ~3u);
            r[rd] = base + imm;
        } else if ((ins & 0x0f00u) == 0x0000u) {
            bool sub = (ins & 0x0080u) != 0;
            uint32_t imm = (ins & 0x7fu) * 4u;
            r[13] = sub ? (r[13] - imm) : (r[13] + imm);
        } else if ((ins & 0x0600u) == 0x0400u) {
            bool l = (ins & 0x0800u) != 0;
            bool rBit = (ins & 0x0100u) != 0;
            uint32_t regList = ins & 0xffu;
            if (l) {
                uint32_t sp = r[13];
                for (int i = 0; i < 8; ++i) {
                    if ((regList & (1u << i)) != 0) {
                        r[static_cast<size_t>(i)] = readU32(sp);
                        sp += 4u;
                    }
                }
                if (rBit) {
                    uint32_t ret = readU32(sp);
                    r[13] = sp + 4u;
                    setThumb((ret & 1u) != 0);
                    r[15] = ret & ~1u;
                    return;
                }
                r[13] = sp;
            } else {
                uint32_t sp = r[13];
                uint32_t count = rBit ? 1u : 0u;
                for (int i = 0; i < 8; ++i) {
                    if ((regList & (1u << i)) != 0) count++;
                }
                sp -= count * 4u;
                r[13] = sp;
                for (int i = 0; i < 8; ++i) {
                    if ((regList & (1u << i)) != 0) {
                        writeU32(sp, r[static_cast<size_t>(i)]);
                        sp += 4u;
                    }
                }
                if (rBit) {
                    writeU32(sp, r[14]);
                }
            }
        }
        r[15] = pc + 2u;
        return;
    }

    // Format 15 & 16
    if (top3 == 6u) {
        if ((ins & 0x1000u) == 0) {
            bool l = (ins & 0x0800u) != 0;
            uint32_t rb = (ins >> 8) & 7u;
            uint32_t regList = ins & 0xffu;
            uint32_t addr = r[rb];
            for (int i = 0; i < 8; ++i) {
                if ((regList & (1u << i)) != 0) {
                    if (l) r[static_cast<size_t>(i)] = readU32(addr);
                    else writeU32(addr, r[static_cast<size_t>(i)]);
                    addr += 4u;
                }
            }
            if (!l || (regList & (1u << rb)) == 0) {
                r[rb] = addr;
            }
            r[15] = pc + 2u;
            return;
        }

        uint32_t cond = (ins >> 8) & 0xfu;
        if (cond == 0xfu || cond == 0xeu) {
            r[15] = pc + 2u;
            return;
        }
        if (checkCond(cond)) {
            uint32_t off = (ins & 0xffu) << 1;
            if (off & 0x100u) off |= 0xfffffe00u;
            r[15] = pc + 4u + off;
            return;
        }
        r[15] = pc + 2u;
        return;
    }

    // Format 17, 18, 19
    uint32_t h = (ins >> 11) & 3u;
    uint32_t off11 = ins & 0x7ffu;
    if (h == 0u) {
        uint32_t off = off11 << 1;
        if (off & 0x800u) off |= 0xfffff000u;
        r[15] = pc + 4u + off;
        return;
    }
    if (h == 2u) {
        uint32_t hiOff = off11 << 12;
        if (hiOff & 0x00400000u) hiOff |= 0xff800000u;
        r[14] = pc + 4u + hiOff;
        r[15] = pc + 2u;
        return;
    }
    if (h == 3u) {
        uint32_t target = r[14] + (off11 << 1);
        r[14] = (pc + 2u) | 1u;
        r[15] = target & ~1u;
        return;
    }
    // h == 1: BLX suffix
    uint32_t target = r[14] + (off11 << 1);
    r[14] = (pc + 2u) | 1u;
    setThumb(false);
    r[15] = target & ~3u;
}

} // namespace inotia3
