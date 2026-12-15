#include "hle_elf_loader.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace inotia3 {

namespace {

inline uint16_t readU16LE(const uint8_t* p) {
    uint16_t v = 0;
    std::memcpy(&v, p, 2);
    return v;
}

inline uint32_t readU32LE(const uint8_t* p) {
    uint32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}

std::string readCStringBytes(const uint8_t* bytes, size_t len, uint32_t offset) {
    if (!bytes || offset >= len) return {};
    size_t end = offset;
    while (end < len && bytes[end] != 0) {
        end++;
    }
    return std::string(reinterpret_cast<const char*>(bytes + offset), end - offset);
}

} // namespace

LoadedElf loadElf32Arm(ArmCpu& cpu,
                       const std::vector<uint8_t>& elfBytes,
                       ElfImportsResolver& resolver,
                       uint32_t base) {
    if (elfBytes.size() < 52 ||
        elfBytes[0] != 0x7fu || elfBytes[1] != 0x45u ||
        elfBytes[2] != 0x4cu || elfBytes[3] != 0x46u) {
        throw std::runtime_error("Invalid ELF magic");
    }

    const uint8_t* raw = elfBytes.data();
    const size_t rawLen = elfBytes.size();
    uint16_t eMachine = readU16LE(raw + 18);
    if (eMachine != 40u) {
        throw std::runtime_error("Unsupported ELF machine (expected ARM=40)");
    }

    uint32_t ePhoff = readU32LE(raw + 28);
    uint32_t eShoff = readU32LE(raw + 32);
    uint16_t ePhentsize = readU16LE(raw + 42);
    uint16_t ePhnum = readU16LE(raw + 44);
    uint16_t eShentsize = readU16LE(raw + 46);
    uint16_t eShnum = readU16LE(raw + 48);
    uint16_t eShstrndx = readU16LE(raw + 50);

    LoadedElf out;
    out.base = base;

    // Map PT_LOAD segments into guest RAM
    for (uint16_t i = 0; i < ePhnum; ++i) {
        size_t off = static_cast<size_t>(ePhoff) + static_cast<size_t>(i) * ePhentsize;
        if (off + 32 > rawLen) break;
        uint32_t pType = readU32LE(raw + off);
        if (pType != 1u) continue;
        uint32_t pOffset = readU32LE(raw + off + 4);
        uint32_t pVaddr = readU32LE(raw + off + 8);
        uint32_t pFilesz = readU32LE(raw + off + 16);
        uint32_t pMemsz = readU32LE(raw + off + 20);

        out.minVaddr = std::min(out.minVaddr, pVaddr);
        out.maxVaddr = std::max(out.maxVaddr, pVaddr + pMemsz);

        uint32_t dstAddr = base + pVaddr;
        if (static_cast<uint64_t>(dstAddr) + pMemsz >= cpu.mem.size()) {
            throw std::runtime_error("ELF segment exceeds guest memory");
        }
        std::fill(cpu.mem.begin() + dstAddr, cpu.mem.begin() + dstAddr + pMemsz, 0);
        if (pFilesz > 0 && static_cast<uint64_t>(pOffset) + pFilesz <= rawLen) {
            std::memcpy(&cpu.mem[dstAddr], raw + pOffset, pFilesz);
        }
    }

    // Section headers
    uint32_t shstrOffset = 0, shstrSize = 0;
    if (eShstrndx < eShnum) {
        size_t shstrOff = static_cast<size_t>(eShoff) + static_cast<size_t>(eShstrndx) * eShentsize;
        if (shstrOff + 24 <= rawLen) {
            shstrOffset = readU32LE(raw + shstrOff + 16);
            shstrSize = readU32LE(raw + shstrOff + 20);
        }
    }
    const uint8_t* shstrBytes = (static_cast<uint64_t>(shstrOffset) + shstrSize <= rawLen) ? raw + shstrOffset : nullptr;

    uint32_t dynsymOff = 0, dynsymSize = 0;
    uint32_t dynstrOff = 0, dynstrSize = 0;
    struct RelSec { uint32_t offset; uint32_t size; };
    std::vector<RelSec> relSections;
    uint32_t initArrayVaddr = 0, initArraySize = 0;
    uint32_t finiArrayVaddr = 0, finiArraySize = 0;

    for (uint16_t i = 0; i < eShnum; ++i) {
        size_t off = static_cast<size_t>(eShoff) + static_cast<size_t>(i) * eShentsize;
        if (off + 24 > rawLen) break;
        uint32_t shNameIdx = readU32LE(raw + off);
        uint32_t shType = readU32LE(raw + off + 4);
        uint32_t shAddr = readU32LE(raw + off + 12);
        uint32_t shOffset = readU32LE(raw + off + 16);
        uint32_t shSize = readU32LE(raw + off + 20);
        std::string name = shstrBytes ? readCStringBytes(shstrBytes, shstrSize, shNameIdx) : std::string();

        if (shType == 11u || name == ".dynsym") {
            dynsymOff = shOffset;
            dynsymSize = shSize;
        } else if (name == ".dynstr") {
            dynstrOff = shOffset;
            dynstrSize = shSize;
        } else if (shType == 9u && (name == ".rel.dyn" || name == ".rel.plt")) {
            relSections.push_back({shOffset, shSize});
        } else if (shType == 14u || name == ".init_array") {
            initArrayVaddr = shAddr;
            initArraySize = shSize;
        } else if (shType == 15u || name == ".fini_array") {
            finiArrayVaddr = shAddr;
            finiArraySize = shSize;
        }
    }

    const uint8_t* dynstrBytes = (static_cast<uint64_t>(dynstrOff) + dynstrSize <= rawLen) ? raw + dynstrOff : nullptr;
    uint32_t symCount = dynsymSize / 16u;
    std::vector<ElfSymbol> symList;
    symList.reserve(symCount);

    for (uint32_t i = 0; i < symCount; ++i) {
        size_t off = static_cast<size_t>(dynsymOff) + static_cast<size_t>(i) * 16u;
        if (off + 16 > rawLen) break;
        uint32_t stName = readU32LE(raw + off);
        uint32_t stValue = readU32LE(raw + off + 4);
        uint32_t stSize = readU32LE(raw + off + 8);
        uint8_t stInfo = raw[off + 12];
        uint16_t stShndx = readU16LE(raw + off + 14);
        std::string name = dynstrBytes ? readCStringBytes(dynstrBytes, dynstrSize, stName) : std::string();

        ElfSymbol sym{name, stValue, stSize, stInfo, stShndx};
        symList.push_back(sym);
        if (!name.empty()) {
            out.symbols[name] = sym;
            if (stShndx != 0 && stValue != 0) {
                out.exportsByName[name] = base + stValue;
            }
        }
    }

    std::unordered_map<uint32_t, uint32_t> extTrapMap;
    uint32_t nextTrapAddr = GUEST_TRAP_BASE;

    auto resolveSymAddr = [&](uint32_t symIdx) -> uint32_t {
        if (symIdx >= symList.size()) return 0u;
        const ElfSymbol& sym = symList[symIdx];
        if (sym.shndx != 0) {
            return base + sym.value;
        }
        auto cached = extTrapMap.find(symIdx);
        if (cached != extTrapMap.end()) return cached->second;

        if (auto dataAddr = resolver.resolveData(sym.name)) {
            extTrapMap[symIdx] = *dataAddr;
            return *dataAddr;
        }

        uint32_t trapAddr = nextTrapAddr;
        nextTrapAddr += 4u;
        if (auto fnHandler = resolver.resolveFunction(sym.name)) {
            cpu.registerTrap(trapAddr, sym.name, *fnHandler);
        } else {
            out.unresolvedSymbols.push_back(sym.name);
            cpu.registerTrap(trapAddr, "stub:" + sym.name, [](ArmCpu& c) {
                c.r[0] = 0;
            });
        }
        extTrapMap[symIdx] = trapAddr;
        return trapAddr;
    };

    for (const auto& sec : relSections) {
        uint32_t count = sec.size / 8u;
        for (uint32_t i = 0; i < count; ++i) {
            size_t off = static_cast<size_t>(sec.offset) + static_cast<size_t>(i) * 8u;
            if (off + 8 > rawLen) break;
            uint32_t rOffset = readU32LE(raw + off);
            uint32_t rInfo = readU32LE(raw + off + 4);
            uint32_t rType = rInfo & 0xffu;
            uint32_t rSym = rInfo >> 8;
            uint32_t target = base + rOffset;

            if (rType == 23u) {
                uint32_t addend = cpu.readU32(target);
                cpu.writeU32(target, base + addend);
                out.relocCount++;
            } else if (rType == 2u) {
                uint32_t addend = cpu.readU32(target);
                uint32_t symVal = resolveSymAddr(rSym);
                cpu.writeU32(target, symVal + addend);
                out.relocCount++;
            } else if (rType == 21u || rType == 22u) {
                uint32_t symVal = resolveSymAddr(rSym);
                cpu.writeU32(target, symVal);
                out.relocCount++;
            } else if (rType != 0u) {
                throw std::runtime_error("Unsupported ELF relocation type");
            }
        }
    }

    if (initArrayVaddr != 0 && initArraySize > 0) {
        uint32_t arrAddr = base + initArrayVaddr;
        uint32_t n = initArraySize / 4u;
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t fnPtr = cpu.readU32(arrAddr + i * 4u);
            if (fnPtr != 0 && fnPtr != 0xffffffffu) {
                out.initArray.push_back(fnPtr);
            }
        }
    }

    if (finiArrayVaddr != 0 && finiArraySize > 0) {
        uint32_t arrAddr = base + finiArrayVaddr;
        uint32_t n = finiArraySize / 4u;
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t fnPtr = cpu.readU32(arrAddr + i * 4u);
            if (fnPtr != 0 && fnPtr != 0xffffffffu) {
                out.finiArray.push_back(fnPtr);
            }
        }
    }

    return out;
}

} // namespace inotia3
