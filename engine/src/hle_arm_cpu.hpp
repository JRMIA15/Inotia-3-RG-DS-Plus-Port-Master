#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace inotia3 {

constexpr uint32_t GUEST_MEM_SIZE = 0x04000000u; // 64 MB
constexpr uint32_t GUEST_BASE_ADDR = 0x01000000u;
constexpr uint32_t GUEST_TRAP_BASE = 0x03fc0000u;
constexpr uint32_t GUEST_TRAP_SIZE = 0x00010000u;
constexpr uint32_t GUEST_HALT_ADDR = 0x03fd0000u;

class ArmCpu;
using TrapHandler = std::function<void(ArmCpu&)>;

struct CpuSnapshot {
    std::vector<uint8_t> mem;
    std::array<uint32_t, 16> r{};
    uint32_t cpsr = 0x10u;
    uint64_t cycles = 0;
};

struct LongjmpSignal : public std::exception {
    uint32_t envAddr = 0;
    int32_t val = 0;
    int targetDepth = 0;

    LongjmpSignal(uint32_t env, int32_t v, int depth)
        : envAddr(env), val(v), targetDepth(depth) {}

    const char* what() const noexcept override { return "LongjmpSignal"; }
};

class ArmCpu {
public:
    std::vector<uint8_t> mem;
    std::array<uint32_t, 16> r{};
    uint32_t cpsr = 0x10u; // User mode, ARM state
    uint64_t cycles = 0;
    std::string lastTrapName;
    std::function<void(const std::string&, uint32_t)> onFault;

    explicit ArmCpu(uint32_t memSize = GUEST_MEM_SIZE);

    int currentCallDepth() const { return callDepth_; }

    bool thumb() const;
    void setThumb(bool v);

    bool flagN() const;
    bool flagZ() const;
    bool flagC() const;
    bool flagV() const;

    void setFlagsNZ(uint32_t val);
    void setFlagsNZC(uint32_t val, bool c);
    void setFlagsNZCV(uint32_t val, bool c, bool v);

    void registerTrap(uint32_t addr, const std::string& name, TrapHandler handler);

    int32_t callFunction(uint32_t addr, const std::vector<uint32_t>& args = {}, uint64_t maxCycles = 400000000ULL);
    int32_t callOriginal(uint32_t addr, const std::vector<uint32_t>& args = {}, uint64_t maxCycles = 400000000ULL);

    void step();

    // Guest memory accessors (little-endian, unaligned-safe via memcpy)
    uint8_t readU8(uint32_t addr) const;
    int8_t readS8(uint32_t addr) const;
    uint16_t readU16(uint32_t addr) const;
    int16_t readS16(uint32_t addr) const;
    uint32_t readU32(uint32_t addr) const;
    int32_t readS32(uint32_t addr) const;
    uint64_t readU64(uint32_t addr) const;
    float readF32(uint32_t addr) const;
    double readF64(uint32_t addr) const;

    void writeU8(uint32_t addr, uint32_t v);
    void writeU16(uint32_t addr, uint32_t v);
    void writeU32(uint32_t addr, uint32_t v);
    void writeU64(uint32_t addr, uint64_t v);
    void writeF32(uint32_t addr, float v);
    void writeF64(uint32_t addr, double v);

    std::string readCString(uint32_t addr, size_t maxLen = 65536) const;
    size_t writeCString(uint32_t addr, const std::string& str, size_t maxBytes = SIZE_MAX);
    void readBytes(uint32_t addr, uint8_t* dst, size_t length) const;
    std::vector<uint8_t> readBytesVec(uint32_t addr, size_t length) const;
    void writeBytes(uint32_t addr, const uint8_t* data, size_t length);

    CpuSnapshot dumpSnapshot() const;
    void restoreSnapshot(const CpuSnapshot& snap);

private:
    static constexpr uint32_t CODE_HOOK_RANGE = 0x00400000u;
    static constexpr uint32_t CODE_HOOK_LIMIT = GUEST_BASE_ADDR + CODE_HOOK_RANGE;
    static constexpr uint16_t INVALID_TRAP_IDX = 0xffffu;

    struct TrapSlot {
        uint32_t addr = 0;
        std::string name;
        TrapHandler handler;
    };

    std::deque<TrapSlot> trapSlots_;
    std::vector<uint16_t> codeTrapIdx_;
    std::vector<uint16_t> highTrapIdx_;
    std::unordered_map<uint32_t, uint16_t> fallbackTrapIdx_;
    std::vector<uint32_t> codeHookBits_;
    std::vector<uint32_t> bypassTraps_;
    const char* lastTrapNamePtr_ = nullptr;
    int callDepth_ = 0;
    bool shiftCarryOut_ = false;

    uint16_t findTrapIndex(uint32_t aligned) const;
    bool isTrapBypassed(uint32_t aligned) const;

    bool checkCond(uint32_t cond) const;
    uint32_t addWithFlags(uint32_t a, uint32_t b, uint32_t carryIn, bool updateFlags);
    uint32_t subWithFlags(uint32_t a, uint32_t b, uint32_t carryIn, bool updateFlags);
    uint32_t readRegArm(uint32_t reg, uint32_t instrAddr) const;
    uint32_t shiftValueFast(uint32_t val, uint32_t shiftType, uint32_t amount, bool byReg);
    void stepArm(uint32_t pc);
    void stepThumb(uint32_t pc);
};

} // namespace inotia3
