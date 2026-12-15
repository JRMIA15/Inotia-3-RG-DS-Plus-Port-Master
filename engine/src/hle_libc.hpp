#pragma once

#include "hle_arm_cpu.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace inotia3 {

struct AssetEntry {
    uint32_t offset = 0;
    uint32_t length = 0;
    bool isAudio = false;
};

struct LibcOptions {
    const std::vector<uint8_t>* assetsBin = nullptr;
    const std::unordered_map<std::string, AssetEntry>* assetManifest = nullptr;
    std::string userDir = "/data/data/com.com2us.inotia3/";
    std::string packageName = "com.com2us.inotia3.normal.freefull.google.global.android.common";
    std::string apkPath = "/app.apk";
    std::string saveDir;
    std::function<void(const std::string&, const std::vector<uint8_t>&)> onSaveFileWrite;
    std::function<void(const std::string&)> onLog;
};

class LibcHle {
public:
    std::string userDir;
    std::string packageName;
    std::string apkPath;
    std::string saveDir;
    std::string saveVfsDir_;
    double virtualNowMs = 0.0;

    uint32_t stackChkGuardAddr = 0;
    uint32_t errnoAddr = 0;
    uint32_t sFAddr = 0;
    uint32_t pageSizeAddr = 0;

    std::unordered_map<std::string, std::vector<uint8_t>> vfiles;

    LibcHle(ArmCpu& cpu, const LibcOptions& opts);

    std::string normalizePath(const std::string& p) const;
    void setErrno(int err);

    uint32_t mallocGuest(uint32_t rawSize);
    void freeGuest(uint32_t addr);
    uint32_t reallocGuest(uint32_t addr, uint32_t newSize);
    uint32_t allocString(const std::string& s);

    int openAssetOrVfs(const std::string& rawPath, int flags = 0);
    struct AssetSlice {
        int fd = -1;
        uint32_t offset = 0;
        uint32_t length = 0;
    };
    std::optional<AssetSlice> openAssetSlice(const std::string& assetName);
    int closeFd(int fd);
    int32_t writeFd(int fd, const uint8_t* src, size_t len);
    int32_t readFd(int fd, uint32_t dstAddr, uint32_t count);
    int32_t lseekFd(int fd, int32_t offset, int whence);

    bool backupVfsFile(const std::string& name, const std::string& suffix, bool removeOriginal = false);

    std::optional<uint32_t> resolveData(const std::string& name) const;
    std::optional<TrapHandler> resolveFunction(const std::string& name) const;

    // Binary VFS, Heap & FD/Stream runtime state serialization for save-state snapshots
    std::vector<uint8_t> serializeVfs() const;
    bool deserializeVfs(const uint8_t* data, size_t len);
    std::vector<uint8_t> serializeHeap() const;
    bool deserializeHeap(const uint8_t* data, size_t len);
    std::vector<uint8_t> serializeRuntimeState() const;
    bool deserializeRuntimeState(const uint8_t* data, size_t len);

private:
    struct HeapBlock {
        uint32_t addr = 0;
        uint32_t size = 0;
        bool used = false;
    };

    struct OpenFd {
        int fd = -1;
        bool isApk = false;
        std::string path;
        uint32_t apkOffset = 0;
        uint32_t apkLength = 0;
        uint32_t pos = 0;
        bool writable = false;
        bool dirty = false;
    };

    struct OpenFileStream {
        uint32_t ptr = 0;
        int fd = -1;
        bool eof = false;
        bool error = false;
    };

    struct OpenDirHandle {
        uint32_t ptr = 0;
        uint32_t direntPtr = 0;
        std::vector<std::string> entries;
        size_t index = 0;
    };

    struct AtexitEntry {
        uint32_t fn = 0;
        uint32_t arg = 0;
        uint32_t dso = 0;
    };

    static constexpr uint32_t kHeapStart = 0x01e00000u;
    static constexpr uint32_t kHeapLimit = 0x03b00000u;

    ArmCpu& cpu_;
    const std::vector<uint8_t>* assetsBin_ = nullptr;
    const std::unordered_map<std::string, AssetEntry>* assetManifest_ = nullptr;
    std::function<void(const std::string&, const std::vector<uint8_t>&)> onSaveFileWrite_;
    std::function<void(const std::string&)> onLog_;

    std::vector<HeapBlock> blocks_;
    std::unordered_map<uint32_t, uint32_t> allocSizes_; // addr -> size for fast lookup

    std::unordered_map<int, OpenFd> fds_;
    int nextFd_ = 10;
    std::unordered_map<uint32_t, OpenFileStream> streams_;
    std::unordered_map<uint32_t, OpenDirHandle> dirs_;

    std::unordered_map<uint32_t, uint32_t> tlsSlots_;
    uint32_t nextTlsKey_ = 1;
    uint32_t nextTid_ = 100;
    uint64_t randSeed_ = 0x1234abcd5678ULL;
    uint32_t strtokSavedPtr_ = 0;
    std::vector<AtexitEntry> atexitHandlers_;
    uint32_t inetBufAddr_ = 0;
    uint32_t statTmpAddr_ = 0;

    std::unordered_map<std::string, TrapHandler> fnMap_;
    std::unordered_map<std::string, uint32_t> dataMap_;

    void loadSavesFromDisk();
    void persistVfile(const std::string& normPath, const std::vector<uint8_t>& data);
    void removeFromDisk(const std::string& normPath);
    std::string stripJpgAndDir(const std::string& p) const;

    void writeDoubleRet(ArmCpu& c, double val);
    double readDoubleArg(ArmCpu& c, int loReg) const;
    std::string formatPrintf(uint32_t fmtAddr,
                             const std::function<uint32_t(bool)>& nextArg,
                             const std::function<uint64_t()>& read64);

    void registerAllSymbols();
};

} // namespace inotia3
