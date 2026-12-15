#pragma once

#include "hle_arm_cpu.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace inotia3 {

struct ElfSymbol {
    std::string name;
    uint32_t value = 0;
    uint32_t size = 0;
    uint8_t info = 0;
    uint16_t shndx = 0;
};

struct LoadedElf {
    uint32_t base = GUEST_BASE_ADDR;
    uint32_t minVaddr = 0xffffffffu;
    uint32_t maxVaddr = 0;
    std::unordered_map<std::string, ElfSymbol> symbols;
    std::unordered_map<std::string, uint32_t> exportsByName;
    std::vector<uint32_t> initArray;
    std::vector<uint32_t> finiArray;
    std::vector<std::string> unresolvedSymbols;
    uint32_t relocCount = 0;
};

struct ElfImportsResolver {
    virtual ~ElfImportsResolver() = default;
    virtual std::optional<uint32_t> resolveData(const std::string& name) = 0;
    virtual std::optional<TrapHandler> resolveFunction(const std::string& name) = 0;
};

LoadedElf loadElf32Arm(ArmCpu& cpu,
                       const std::vector<uint8_t>& elfBytes,
                       ElfImportsResolver& resolver,
                       uint32_t base = GUEST_BASE_ADDR);

} // namespace inotia3
