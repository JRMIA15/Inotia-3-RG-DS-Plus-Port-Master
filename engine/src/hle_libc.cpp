#include "hle_libc.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>

namespace inotia3 {

namespace {

std::string toLowerCopy(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

bool endsWithInsensitive(const std::string& s, const std::string& suffix) {
    if (s.size() < suffix.size()) return false;
    return toLowerCopy(s.substr(s.size() - suffix.size())) == toLowerCopy(suffix);
}

bool isQuickStateFile(const std::string& name) {
    std::string low = toLowerCopy(name);
    if (low == "controls.cfg") return true;
    if (low.rfind("state", 0) == 0 && low.size() == 10 && low.substr(6) == ".sav") {
        return std::isdigit(static_cast<unsigned char>(low[5])) != 0;
    }
    return false;
}

bool isPersistentSaveFile(const std::string& name) {
    std::string low = toLowerCopy(name);
    if (low.empty() || isQuickStateFile(low)) return false;
    if (endsWithInsensitive(low, ".sav")) return true;
    if (low.rfind("save", 0) == 0 &&
        (endsWithInsensitive(low, ".dat") || endsWithInsensitive(low, ".dat.bak") || endsWithInsensitive(low, ".dat.del"))) {
        return true;
    }
    return low == "appinfo.dat" || low == "init.dat" || low == "environment.inf" ||
           low == "review.dat" || low == "langtype.dat";
}

std::string hexStr(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%x", v);
    return std::string(buf);
}

} // namespace

LibcHle::LibcHle(ArmCpu& cpu, const LibcOptions& opts)
    : userDir(opts.userDir),
      packageName(opts.packageName),
      apkPath(opts.apkPath),
      saveDir(opts.saveDir),
      cpu_(cpu),
      assetsBin_(opts.assetsBin),
      assetManifest_(opts.assetManifest),
      onSaveFileWrite_(opts.onSaveFileWrite),
      onLog_(opts.onLog) {
    {
        std::string u = userDir;
        std::replace(u.begin(), u.end(), '\\', '/');
        if (u.empty()) u = "/data/data/com.com2us.inotia3/";
        if (u.back() != '/') u.push_back('/');
        userDir = u;
        saveVfsDir_ = packageName.empty() ? userDir : (userDir + packageName + "/");
    }
    auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    virtualNowMs = static_cast<double>(nowMs);

    blocks_.push_back(HeapBlock{kHeapStart, kHeapLimit - kHeapStart, false});

    stackChkGuardAddr = mallocGuest(4);
    cpu_.writeU32(stackChkGuardAddr, 0x595a4b3cu);

    errnoAddr = mallocGuest(4);
    cpu_.writeU32(errnoAddr, 0u);

    sFAddr = mallocGuest(84u * 3u);
    streams_[sFAddr] = {sFAddr, 0, false, false};
    streams_[sFAddr + 84u] = {sFAddr + 84u, 1, false, false};
    streams_[sFAddr + 168u] = {sFAddr + 168u, 2, false, false};

    pageSizeAddr = mallocGuest(4);
    cpu_.writeU32(pageSizeAddr, 4096u);

    inetBufAddr_ = mallocGuest(64);
    statTmpAddr_ = mallocGuest(128);

    loadSavesFromDisk();
    registerAllSymbols();
}

void LibcHle::loadSavesFromDisk() {
    if (saveDir.empty()) return;
    std::error_code ec;
    if (!std::filesystem::exists(saveDir, ec)) {
        std::filesystem::create_directories(saveDir, ec);
        return;
    }
    for (const auto& entry : std::filesystem::directory_iterator(saveDir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string name = entry.path().filename().string();
        if (!isPersistentSaveFile(name)) continue;
        std::ifstream ifs(entry.path(), std::ios::binary | std::ios::ate);
        if (!ifs) continue;
        auto sz = ifs.tellg();
        if (sz < 0) continue;
        ifs.seekg(0, std::ios::beg);
        std::vector<uint8_t> data(static_cast<size_t>(sz));
        if (sz > 0) ifs.read(reinterpret_cast<char*>(data.data()), sz);
        vfiles[normalizePath(name)] = std::move(data);
    }
    // Rescue any native save previously moved to save*.dat.del by HubSave_MoveFile before the fix
    for (int slot = 0; slot < 3; ++slot) {
        std::string saveName = "save" + std::to_string(slot) + ".dat";
        std::string normSave = normalizePath(saveName);
        if (vfiles.count(normSave) == 0) {
            std::string normDel = normalizePath(saveName + ".del");
            auto dit = vfiles.find(normDel);
            if (dit != vfiles.end() && !dit->second.empty()) {
                std::vector<uint8_t> rescued = dit->second;
                persistVfile(normSave, rescued);
            }
        }
    }
}

void LibcHle::persistVfile(const std::string& normPath, const std::vector<uint8_t>& data) {
    vfiles[normPath] = data;
    size_t slash = normPath.find_last_of('/');
    std::string base = slash == std::string::npos ? normPath : normPath.substr(slash + 1);
    if (!saveDir.empty() && !base.empty() && isPersistentSaveFile(base)) {
        std::error_code ec;
        std::filesystem::create_directories(saveDir, ec);
        std::filesystem::path dst = std::filesystem::path(saveDir) / base;
        std::filesystem::path tmp = dst;
        tmp += ".tmp";
        bool wroteTmp = false;
        {
            std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
            if (ofs) {
                if (!data.empty()) {
                    ofs.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
                }
                ofs.flush();
                wroteTmp = static_cast<bool>(ofs);
            }
        }
        if (wroteTmp) {
            std::filesystem::rename(tmp, dst, ec);
            if (ec) {
                std::filesystem::remove(tmp, ec);
                wroteTmp = false;
            }
        }
        if (!wroteTmp) {
            std::ofstream ofs(dst, std::ios::binary | std::ios::trunc);
            if (ofs) {
                if (!data.empty()) {
                    ofs.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
                }
                ofs.flush();
            }
        }
    }
    if (onSaveFileWrite_) {
        onSaveFileWrite_(base, data);
    }
}

void LibcHle::removeFromDisk(const std::string& normPath) {
    if (saveDir.empty()) return;
    size_t slash = normPath.find_last_of('/');
    std::string base = slash == std::string::npos ? normPath : normPath.substr(slash + 1);
    if (base.empty() || !isPersistentSaveFile(base)) return;
    std::error_code ec;
    std::filesystem::remove(std::filesystem::path(saveDir) / base, ec);
}

std::string LibcHle::normalizePath(const std::string& p) const {
    std::string s;
    s.reserve(p.size());
    bool prevSlash = false;
    for (char ch : p) {
        char c = (ch == '\\') ? '/' : ch;
        if (c == '/') {
            if (!prevSlash) s.push_back('/');
            prevSlash = true;
        } else {
            s.push_back(c);
            prevSlash = false;
        }
    }
    if (s.rfind("./", 0) == 0) s = s.substr(2);
    const std::string& normUserDir = userDir;
    const std::string& normSaveDir = saveVfsDir_.empty() ? userDir : saveVfsDir_;
    if (s.empty() || s[0] != '/') {
        return normSaveDir + s;
    }
    if (!packageName.empty() && s.rfind(normUserDir, 0) == 0) {
        std::string rest = s.substr(normUserDir.size());
        if (!rest.empty() && rest != packageName &&
            rest.rfind(packageName + "/", 0) != 0 &&
            rest.find('/') == std::string::npos) {
            return normSaveDir + rest;
        }
    }
    return s;
}

std::string LibcHle::stripJpgAndDir(const std::string& p) const {
    size_t pos = p.find_last_of("/\\");
    std::string base = (pos == std::string::npos) ? p : p.substr(pos + 1);
    if (endsWithInsensitive(base, ".jpg")) {
        base.resize(base.size() - 4);
    }
    return base;
}

void LibcHle::setErrno(int err) {
    cpu_.writeU32(errnoAddr, static_cast<uint32_t>(err));
}

uint32_t LibcHle::mallocGuest(uint32_t rawSize) {
    uint32_t maxHeap = kHeapLimit - kHeapStart;
    if (rawSize > maxHeap) {
        throw std::runtime_error("HLE guest out of heap memory lr=" + hexStr(cpu_.r[14]));
    }
    uint32_t size = std::max(8u, (rawSize + 7u) & ~7u);
    for (size_t i = 0; i < blocks_.size(); ++i) {
        HeapBlock& b = blocks_[i];
        if (!b.used && b.size >= size) {
            uint32_t addr = b.addr;
            uint32_t allocatedSize = b.size;
            if (b.size - size >= 16u) {
                HeapBlock rest{b.addr + size, b.size - size, false};
                b.size = size;
                b.used = true;
                allocatedSize = size;
                blocks_.insert(blocks_.begin() + static_cast<ptrdiff_t>(i + 1), rest);
            } else {
                b.used = true;
            }
            allocSizes_[addr] = allocatedSize;
            return addr;
        }
    }
    throw std::runtime_error("HLE guest out of heap memory (exhausted) lr=" + hexStr(cpu_.r[14]));
}

void LibcHle::freeGuest(uint32_t addr) {
    if (addr == 0) return;
    auto it = allocSizes_.find(addr);
    if (it == allocSizes_.end()) return;
    allocSizes_.erase(it);

    // Binary search since blocks_ is always sorted by addr
    auto bit = std::lower_bound(blocks_.begin(), blocks_.end(), addr,
        [](const HeapBlock& b, uint32_t a) { return b.addr < a; });
    if (bit == blocks_.end() || bit->addr != addr) return;
    bit->used = false;
    size_t idx = static_cast<size_t>(bit - blocks_.begin());
    if (idx + 1 < blocks_.size() && !blocks_[idx + 1].used) {
        blocks_[idx].size += blocks_[idx + 1].size;
        blocks_.erase(blocks_.begin() + static_cast<ptrdiff_t>(idx + 1));
    }
    if (idx > 0 && !blocks_[idx - 1].used) {
        blocks_[idx - 1].size += blocks_[idx].size;
        blocks_.erase(blocks_.begin() + static_cast<ptrdiff_t>(idx));
    }
}

uint32_t LibcHle::reallocGuest(uint32_t addr, uint32_t newSize) {
    if (addr == 0) return mallocGuest(newSize);
    if (newSize == 0) {
        freeGuest(addr);
        return 0u;
    }
    auto it = allocSizes_.find(addr);
    if (it == allocSizes_.end()) return mallocGuest(newSize);
    uint32_t oldSize = it->second;
    if (oldSize >= newSize) return addr;
    uint32_t next = mallocGuest(newSize);
    uint32_t copyLen = std::min(oldSize, newSize);
    if (copyLen > 0) {
        std::memcpy(&cpu_.mem[next], &cpu_.mem[addr], copyLen);
    }
    freeGuest(addr);
    return next;
}

uint32_t LibcHle::allocString(const std::string& s) {
    uint32_t ptr = mallocGuest(static_cast<uint32_t>(s.size() + 1));
    if (!s.empty()) std::memcpy(&cpu_.mem[ptr], s.data(), s.size());
    cpu_.mem[ptr + s.size()] = 0;
    return ptr;
}

int LibcHle::openAssetOrVfs(const std::string& rawPath, int flags) {
    std::string norm = normalizePath(rawPath);
    if (rawPath == apkPath || norm == apkPath) {
        int fd = nextFd_++;
        uint32_t len = assetsBin_ ? static_cast<uint32_t>(assetsBin_->size()) : 0u;
        fds_[fd] = OpenFd{fd, true, apkPath, 0u, len, 0u, false, false};
        return fd;
    }

    bool oTrunc = (flags & 0x200) != 0;
    bool oCreat = (flags & 0x40) != 0;
    bool writable = (flags & 0x3) != 0;

    auto vit = vfiles.find(norm);
    if (vit == vfiles.end() && oCreat) {
        vfiles[norm] = {};
        vit = vfiles.find(norm);
    } else if (vit != vfiles.end() && oTrunc && writable) {
        vit->second.clear();
    }

    if (vit == vfiles.end()) {
        std::string baseName = stripJpgAndDir(rawPath);
        if (assetManifest_ && assetsBin_) {
            auto ait = assetManifest_->find(baseName);
            if (ait != assetManifest_->end() && !ait->second.isAudio) {
                int fd = nextFd_++;
                fds_[fd] = OpenFd{fd, true, norm, ait->second.offset, ait->second.length, 0u, false, false};
                return fd;
            }
        }
        setErrno(2); // ENOENT
        return -1;
    }

    int fd = nextFd_++;
    uint32_t pos = ((flags & 0x400) != 0) ? static_cast<uint32_t>(vit->second.size()) : 0u;
    bool dirty = oCreat || (oTrunc && writable);
    fds_[fd] = OpenFd{fd, false, norm, 0u, 0u, pos, writable, dirty};
    return fd;
}

std::optional<LibcHle::AssetSlice> LibcHle::openAssetSlice(const std::string& assetName) {
    if (!assetManifest_ || !assetsBin_) return std::nullopt;
    std::string clean = stripJpgAndDir(assetName);
    auto it = assetManifest_->find(clean);
    if (it == assetManifest_->end()) return std::nullopt;
    int fd = nextFd_++;
    uint32_t len = static_cast<uint32_t>(assetsBin_->size());
    fds_[fd] = OpenFd{fd, true, apkPath, 0u, len, 0u, false, false};
    return AssetSlice{fd, it->second.offset, it->second.length};
}

int LibcHle::closeFd(int fd) {
    auto it = fds_.find(fd);
    if (it == fds_.end()) return -1;
    if (!it->second.isApk && it->second.writable && it->second.dirty) {
        it->second.dirty = false;
        auto vit = vfiles.find(it->second.path);
        if (vit != vfiles.end()) {
            persistVfile(it->second.path, vit->second);
        }
    }
    fds_.erase(it);
    return 0;
}

bool LibcHle::backupVfsFile(const std::string& name, const std::string& suffix, bool removeOriginal) {
    std::string normPath = normalizePath(name);
    auto vit = vfiles.find(normPath);
    if (vit == vfiles.end() || vit->second.empty()) return false;
    std::vector<uint8_t> backup = vit->second;
    std::string backupPath = normPath + suffix;
    persistVfile(backupPath, backup);
    if (removeOriginal) {
        vfiles.erase(normPath);
        removeFromDisk(normPath);
    }
    return true;
}

int32_t LibcHle::writeFd(int fd, const uint8_t* src, size_t len) {
    if (fd == 1 || fd == 2) {
        if (onLog_ && src && len > 0) {
            onLog_(std::string(reinterpret_cast<const char*>(src), len));
        }
        return static_cast<int32_t>(len);
    }
    auto it = fds_.find(fd);
    if (it == fds_.end() || !it->second.writable || it->second.isApk) {
        setErrno(9); // EBADF
        return -1;
    }
    std::vector<uint8_t>& buf = vfiles[it->second.path];
    size_t endPos = static_cast<size_t>(it->second.pos) + len;
    if (endPos > buf.size()) buf.resize(endPos, 0);
    if (len > 0 && src) {
        std::memcpy(&buf[it->second.pos], src, len);
    }
    it->second.pos = static_cast<uint32_t>(endPos);
    it->second.dirty = true;
    return static_cast<int32_t>(len);
}

int32_t LibcHle::readFd(int fd, uint32_t dstAddr, uint32_t count) {
    auto it = fds_.find(fd);
    if (it == fds_.end()) {
        setErrno(9);
        return -1;
    }
    const uint8_t* base = nullptr;
    uint32_t length = 0;
    if (it->second.isApk) {
        if (!assetsBin_ || it->second.apkOffset >= assetsBin_->size()) return 0;
        base = assetsBin_->data() + it->second.apkOffset;
        length = std::min<uint32_t>(it->second.apkLength,
                                      static_cast<uint32_t>(assetsBin_->size()) - it->second.apkOffset);
    } else {
        auto vit = vfiles.find(it->second.path);
        if (vit == vfiles.end()) return 0;
        base = vit->second.data();
        length = static_cast<uint32_t>(vit->second.size());
    }

    uint32_t avail = it->second.pos < length ? (length - it->second.pos) : 0u;
    uint32_t n = std::min(count, avail);
    if (n > 0) {
        cpu_.writeBytes(dstAddr, base + it->second.pos, n);
        it->second.pos += n;
    }
    return static_cast<int32_t>(n);
}

int32_t LibcHle::lseekFd(int fd, int32_t offset, int whence) {
    auto it = fds_.find(fd);
    if (it == fds_.end()) {
        setErrno(9);
        return -1;
    }
    uint32_t length = 0;
    if (it->second.isApk) {
        length = it->second.apkLength;
    } else {
        auto vit = vfiles.find(it->second.path);
        length = (vit != vfiles.end()) ? static_cast<uint32_t>(vit->second.size()) : 0u;
    }
    int64_t nextPos = it->second.pos;
    if (whence == 0) nextPos = offset;
    else if (whence == 1) nextPos = static_cast<int64_t>(it->second.pos) + offset;
    else if (whence == 2) nextPos = static_cast<int64_t>(length) + offset;
    if (nextPos < 0) nextPos = 0;
    it->second.pos = static_cast<uint32_t>(nextPos);
    return static_cast<int32_t>(it->second.pos);
}

std::optional<uint32_t> LibcHle::resolveData(const std::string& name) const {
    auto it = dataMap_.find(name);
    if (it != dataMap_.end()) return it->second;
    return std::nullopt;
}

std::optional<TrapHandler> LibcHle::resolveFunction(const std::string& name) const {
    auto it = fnMap_.find(name);
    if (it != fnMap_.end()) return it->second;
    return std::nullopt;
}

std::vector<uint8_t> LibcHle::serializeVfs() const {
    std::vector<uint8_t> out;
    auto pushU32 = [&](uint32_t v) {
        uint8_t b[4];
        std::memcpy(b, &v, 4);
        out.insert(out.end(), b, b + 4);
    };
    pushU32(static_cast<uint32_t>(vfiles.size()));
    for (const auto& kv : vfiles) {
        pushU32(static_cast<uint32_t>(kv.first.size()));
        out.insert(out.end(), kv.first.begin(), kv.first.end());
        pushU32(static_cast<uint32_t>(kv.second.size()));
        out.insert(out.end(), kv.second.begin(), kv.second.end());
    }
    return out;
}

bool LibcHle::deserializeVfs(const uint8_t* data, size_t len) {
    if (!data || len < 4) return false;
    size_t pos = 0;
    auto readU32 = [&](uint32_t& v) -> bool {
        if (pos + 4 > len) return false;
        std::memcpy(&v, data + pos, 4);
        pos += 4;
        return true;
    };
    uint32_t count = 0;
    if (!readU32(count) || count > 4096u) return false;
    std::unordered_map<std::string, std::vector<uint8_t>> loaded;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t klen = 0, vlen = 0;
        if (!readU32(klen) || pos + klen > len) return false;
        std::string key(reinterpret_cast<const char*>(data + pos), klen);
        pos += klen;
        if (!readU32(vlen) || pos + vlen > len) return false;
        std::vector<uint8_t> val(data + pos, data + pos + vlen);
        pos += vlen;
        loaded[normalizePath(key)] = std::move(val);
    }
    vfiles = std::move(loaded);
    for (const auto& kv : vfiles) {
        persistVfile(kv.first, kv.second);
    }
    return true;
}

std::vector<uint8_t> LibcHle::serializeHeap() const {
    std::vector<uint8_t> out;
    auto pushU32 = [&](uint32_t v) {
        uint8_t b[4];
        std::memcpy(b, &v, 4);
        out.insert(out.end(), b, b + 4);
    };
    auto pushU64 = [&](uint64_t v) {
        uint8_t b[8];
        std::memcpy(b, &v, 8);
        out.insert(out.end(), b, b + 8);
    };

    pushU32(static_cast<uint32_t>(blocks_.size()));
    for (const auto& blk : blocks_) {
        pushU32(blk.addr);
        pushU32(blk.size);
        out.push_back(blk.used ? 1u : 0u);
    }
    pushU64(randSeed_);
    pushU32(strtokSavedPtr_);
    pushU32(nextTlsKey_);
    pushU32(static_cast<uint32_t>(tlsSlots_.size()));
    for (const auto& kv : tlsSlots_) {
        pushU32(kv.first);
        pushU32(kv.second);
    }
    return out;
}

bool LibcHle::deserializeHeap(const uint8_t* data, size_t len) {
    if (!data || len < 4) return false;
    size_t pos = 0;
    auto readU32 = [&](uint32_t& v) -> bool {
        if (pos + 4 > len) return false;
        std::memcpy(&v, data + pos, 4);
        pos += 4;
        return true;
    };
    auto readU64 = [&](uint64_t& v) -> bool {
        if (pos + 8 > len) return false;
        std::memcpy(&v, data + pos, 8);
        pos += 8;
        return true;
    };

    uint32_t blockCount = 0;
    if (!readU32(blockCount) || blockCount == 0 || blockCount > 262144u) return false;
    if (pos + static_cast<size_t>(blockCount) * 9u + 16u > len) return false;

    std::vector<HeapBlock> loadedBlocks;
    loadedBlocks.reserve(blockCount);
    std::unordered_map<uint32_t, uint32_t> loadedSizes;
    for (uint32_t i = 0; i < blockCount; ++i) {
        HeapBlock blk;
        if (!readU32(blk.addr) || !readU32(blk.size) || pos >= len) return false;
        blk.used = (data[pos++] != 0u);
        if (blk.used) {
            loadedSizes[blk.addr] = blk.size;
        }
        loadedBlocks.push_back(blk);
    }

    uint64_t seed = 0;
    uint32_t strtokPtr = 0, nextTls = 1, tlsCount = 0;
    if (!readU64(seed) || !readU32(strtokPtr) || !readU32(nextTls) || !readU32(tlsCount)) return false;
    if (tlsCount > 65536u || pos + static_cast<size_t>(tlsCount) * 8u > len) return false;

    std::unordered_map<uint32_t, uint32_t> loadedTls;
    loadedTls.reserve(tlsCount);
    for (uint32_t i = 0; i < tlsCount; ++i) {
        uint32_t k = 0, v = 0;
        if (!readU32(k) || !readU32(v)) return false;
        loadedTls[k] = v;
    }

    blocks_ = std::move(loadedBlocks);
    allocSizes_ = std::move(loadedSizes);
    randSeed_ = seed;
    strtokSavedPtr_ = strtokPtr;
    nextTlsKey_ = nextTls;
    tlsSlots_ = std::move(loadedTls);
    return true;
}

std::vector<uint8_t> LibcHle::serializeRuntimeState() const {
    std::vector<uint8_t> out;
    auto pushPod = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    };
    auto pushStr = [&](const std::string& s) {
        uint32_t n = static_cast<uint32_t>(s.size());
        pushPod(&n, 4);
        if (n > 0) pushPod(s.data(), n);
    };

    int32_t nextFdVal = nextFd_;
    uint32_t fdCnt = static_cast<uint32_t>(fds_.size());
    pushPod(&nextFdVal, 4);
    pushPod(&fdCnt, 4);
    for (const auto& kv : fds_) {
        const OpenFd& fd = kv.second;
        int32_t fdId = fd.fd;
        uint8_t flags = static_cast<uint8_t>((fd.isApk ? 1u : 0u) |
                                             (fd.writable ? 2u : 0u) |
                                             (fd.dirty ? 4u : 0u));
        pushPod(&fdId, 4);
        pushPod(&flags, 1);
        pushStr(fd.path);
        pushPod(&fd.apkOffset, 4);
        pushPod(&fd.apkLength, 4);
        pushPod(&fd.pos, 4);
    }

    uint32_t streamCnt = static_cast<uint32_t>(streams_.size());
    pushPod(&streamCnt, 4);
    for (const auto& kv : streams_) {
        const OpenFileStream& st = kv.second;
        int32_t fdVal = st.fd;
        uint8_t stFlags = static_cast<uint8_t>((st.eof ? 1u : 0u) | (st.error ? 2u : 0u));
        pushPod(&st.ptr, 4);
        pushPod(&fdVal, 4);
        pushPod(&stFlags, 1);
    }

    pushPod(&nextTid_, 4);
    return out;
}

bool LibcHle::deserializeRuntimeState(const uint8_t* data, size_t len) {
    if (!data || len < 8) return false;
    size_t pos = 0;
    auto pullPod = [&](void* dst, size_t n) -> bool {
        if (pos + n > len) return false;
        std::memcpy(dst, data + pos, n);
        pos += n;
        return true;
    };
    auto pullStr = [&](std::string& s) -> bool {
        uint32_t n = 0;
        if (!pullPod(&n, 4) || n > 4096u || pos + n > len) return false;
        s.assign(reinterpret_cast<const char*>(data + pos), n);
        pos += n;
        return true;
    };

    int32_t nextFdVal = 10;
    uint32_t fdCnt = 0;
    if (!pullPod(&nextFdVal, 4) || !pullPod(&fdCnt, 4) || fdCnt > 4096u) return false;
    std::unordered_map<int, OpenFd> loadedFds;
    for (uint32_t i = 0; i < fdCnt; ++i) {
        OpenFd fd;
        int32_t fdId = -1;
        uint8_t flags = 0;
        if (!pullPod(&fdId, 4) || !pullPod(&flags, 1) || !pullStr(fd.path) ||
            !pullPod(&fd.apkOffset, 4) || !pullPod(&fd.apkLength, 4) || !pullPod(&fd.pos, 4)) {
            return false;
        }
        fd.fd = fdId;
        fd.isApk = (flags & 1u) != 0;
        fd.writable = (flags & 2u) != 0;
        fd.dirty = (flags & 4u) != 0;
        loadedFds[fdId] = std::move(fd);
    }

    uint32_t streamCnt = 0;
    if (!pullPod(&streamCnt, 4) || streamCnt > 4096u) return false;
    std::unordered_map<uint32_t, OpenFileStream> loadedStreams;
    for (uint32_t i = 0; i < streamCnt; ++i) {
        OpenFileStream st;
        int32_t fdVal = -1;
        uint8_t stFlags = 0;
        if (!pullPod(&st.ptr, 4) || !pullPod(&fdVal, 4) || !pullPod(&stFlags, 1)) return false;
        st.fd = fdVal;
        st.eof = (stFlags & 1u) != 0;
        st.error = (stFlags & 2u) != 0;
        loadedStreams[st.ptr] = st;
    }

    uint32_t tidVal = nextTid_;
    if (pos + 4 <= len) {
        pullPod(&tidVal, 4);
    }

    nextFd_ = std::max(10, nextFdVal);
    fds_ = std::move(loadedFds);
    streams_ = std::move(loadedStreams);
    nextTid_ = std::max(100u, tidVal);
    dirs_.clear();
    return true;
}

void LibcHle::writeDoubleRet(ArmCpu& c, double val) {
    uint64_t bits = 0;
    std::memcpy(&bits, &val, 8);
    c.r[0] = static_cast<uint32_t>(bits & 0xffffffffULL);
    c.r[1] = static_cast<uint32_t>((bits >> 32) & 0xffffffffULL);
}

double LibcHle::readDoubleArg(ArmCpu& c, int loReg) const {
    uint64_t bits = static_cast<uint64_t>(c.r[static_cast<size_t>(loReg)]) |
                    (static_cast<uint64_t>(c.r[static_cast<size_t>(loReg + 1)]) << 32);
    double d = 0.0;
    std::memcpy(&d, &bits, 8);
    return d;
}

std::string LibcHle::formatPrintf(uint32_t fmtAddr,
                                  const std::function<uint32_t(bool)>& nextArg,
                                  const std::function<uint64_t()>& read64) {
    std::string fmt = cpu_.readCString(fmtAddr);
    std::string out;
    size_t i = 0;
    while (i < fmt.size()) {
        if (fmt[i] != '%') {
            out.push_back(fmt[i++]);
            continue;
        }
        i++;
        if (i < fmt.size() && fmt[i] == '%') {
            out.push_back('%');
            i++;
            continue;
        }

        bool leftAlign = false, plusSign = false, spaceSign = false, altForm = false, zeroPad = false;
        while (i < fmt.size()) {
            char ch = fmt[i];
            if (ch == '-') leftAlign = true;
            else if (ch == '+') plusSign = true;
            else if (ch == ' ') spaceSign = true;
            else if (ch == '#') altForm = true;
            else if (ch == '0') zeroPad = true;
            else break;
            i++;
        }

        int width = 0;
        if (i < fmt.size() && fmt[i] == '*') {
            width = static_cast<int32_t>(nextArg(false));
            if (width < 0) {
                leftAlign = true;
                width = -width;
            }
            i++;
        } else {
            while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') {
                width = width * 10 + (fmt[i] - '0');
                i++;
            }
        }

        int precision = -1;
        if (i < fmt.size() && fmt[i] == '.') {
            i++;
            if (i < fmt.size() && fmt[i] == '*') {
                precision = static_cast<int32_t>(nextArg(false));
                i++;
            } else {
                precision = 0;
                while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') {
                    precision = precision * 10 + (fmt[i] - '0');
                    i++;
                }
            }
        }

        bool isLongLong = false;
        while (i < fmt.size() && (fmt[i] == 'l' || fmt[i] == 'h' || fmt[i] == 'z')) {
            if (fmt[i] == 'l' && i + 1 < fmt.size() && fmt[i + 1] == 'l') {
                isLongLong = true;
                i += 2;
            } else {
                i++;
            }
        }

        char spec = (i < fmt.size()) ? fmt[i++] : '\0';
        std::string piece;

        switch (spec) {
            case 'd':
            case 'i': {
                int64_t val = isLongLong ? static_cast<int64_t>(read64())
                                         : static_cast<int64_t>(static_cast<int32_t>(nextArg(false)));
                bool neg = val < 0;
                uint64_t absVal = neg ? static_cast<uint64_t>(-val) : static_cast<uint64_t>(val);
                std::string digits = (precision == 0 && absVal == 0) ? "" : std::to_string(absVal);
                while (precision > 0 && static_cast<int>(digits.size()) < precision) digits.insert(digits.begin(), '0');
                std::string sign = neg ? "-" : (plusSign ? "+" : (spaceSign ? " " : ""));
                if (zeroPad && !leftAlign && precision < 0) {
                    while (static_cast<int>(sign.size() + digits.size()) < width) digits.insert(digits.begin(), '0');
                }
                piece = sign + digits;
                break;
            }
            case 'u':
            case 'x':
            case 'X':
            case 'o':
            case 'p': {
                uint64_t val = isLongLong ? read64() : static_cast<uint64_t>(nextArg(false));
                char buf[32];
                std::string digits;
                if (precision == 0 && val == 0) {
                    digits = "";
                } else {
                    if (spec == 'u') std::snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(val));
                    else if (spec == 'o') std::snprintf(buf, sizeof(buf), "%llo", static_cast<unsigned long long>(val));
                    else if (spec == 'X') std::snprintf(buf, sizeof(buf), "%llX", static_cast<unsigned long long>(val));
                    else std::snprintf(buf, sizeof(buf), "%llx", static_cast<unsigned long long>(val));
                    digits = buf;
                }
                while (precision > 0 && static_cast<int>(digits.size()) < precision) digits.insert(digits.begin(), '0');
                std::string prefix;
                if (spec == 'p') prefix = "0x";
                else if (altForm && val != 0) {
                    if (spec == 'o') prefix = "0";
                    else if (spec == 'X') prefix = "0X";
                    else if (spec == 'x') prefix = "0x";
                }
                if (zeroPad && !leftAlign && precision < 0) {
                    while (static_cast<int>(prefix.size() + digits.size()) < width) digits.insert(digits.begin(), '0');
                }
                piece = prefix + digits;
                break;
            }
            case 'c': {
                piece.push_back(static_cast<char>(nextArg(false) & 0xffu));
                break;
            }
            case 's': {
                uint32_t ptr = nextArg(false);
                std::string s = (ptr == 0) ? "(null)" : cpu_.readCString(ptr);
                if (precision >= 0 && static_cast<int>(s.size()) > precision) {
                    s.resize(static_cast<size_t>(precision));
                }
                piece = std::move(s);
                break;
            }
            case 'f':
            case 'F':
            case 'e':
            case 'E':
            case 'g':
            case 'G': {
                uint64_t bits = read64();
                double num = 0.0;
                std::memcpy(&num, &bits, 8);
                int prec = precision >= 0 ? precision : 6;
                char fbuf[128];
                char fmtSpec[16];
                std::snprintf(fmtSpec, sizeof(fmtSpec), "%%.%d%c", prec, spec);
                std::snprintf(fbuf, sizeof(fbuf), fmtSpec, num);
                piece = fbuf;
                break;
            }
            default:
                if (spec != '\0') piece.push_back(spec);
                break;
        }

        if (static_cast<int>(piece.size()) < width) {
            char padChar = (zeroPad && !leftAlign && spec != 's' && spec != 'c') ? '0' : ' ';
            std::string pad(static_cast<size_t>(width) - piece.size(), padChar);
            piece = leftAlign ? (piece + pad) : (pad + piece);
        }
        out += piece;
    }
    return out;
}

void LibcHle::registerAllSymbols() {
    dataMap_["__stack_chk_guard"] = stackChkGuardAddr;
    dataMap_["__sF"] = sFAddr;
    dataMap_["__page_size"] = pageSizeAddr;

    auto reg = [&](const std::string& name, TrapHandler fn) {
        fnMap_[name] = std::move(fn);
    };

    auto makeVariadicReader = [](ArmCpu& c, int fixedArgCount) {
        int regIdx = fixedArgCount;
        uint32_t stackOff = 0;
        uint32_t sp = c.r[13];
        auto nextArg = [&, regIdx, stackOff, sp](bool align8) mutable -> uint32_t {
            if (align8 && regIdx <= 3 && (regIdx & 1) == 1) regIdx++;
            if (regIdx <= 3) return c.r[static_cast<size_t>(regIdx++)];
            if (align8 && (stackOff & 7u) != 0) stackOff += 4u;
            uint32_t val = c.readU32(sp + stackOff);
            stackOff += 4u;
            return val;
        };
        (void)regIdx;
        (void)stackOff;
        return nextArg;
    };
    (void)makeVariadicReader;

    reg("__errno", [this](ArmCpu& c) { c.r[0] = errnoAddr; });
    reg("__cxa_atexit", [this](ArmCpu& c) {
        atexitHandlers_.push_back({c.r[0], c.r[1], c.r[2]});
        c.r[0] = 0;
    });
    reg("__aeabi_atexit", [this](ArmCpu& c) {
        atexitHandlers_.push_back({c.r[1], c.r[0], c.r[2]});
        c.r[0] = 0;
    });
    reg("__cxa_finalize", [](ArmCpu& c) { c.r[0] = 0; });
    reg("__stack_chk_fail", [](ArmCpu& c) {
        throw std::runtime_error("Stack smashing detected (__stack_chk_fail) lr=" + hexStr(c.r[14]));
    });
    reg("__assert2", [](ArmCpu& c) {
        std::string file = c.readCString(c.r[0]);
        int line = static_cast<int32_t>(c.r[1]);
        std::string msg = c.readCString(c.r[3]);
        throw std::runtime_error("Guest assert failed at " + file + ":" + std::to_string(line) + ": " + msg);
    });
    reg("abort", [](ArmCpu& c) {
        throw std::runtime_error("Guest abort() called from lr=" + hexStr(c.r[14]));
    });
    reg("raise", [](ArmCpu& c) { c.r[0] = 0; });
    reg("__gnu_Unwind_Find_exidx", [](ArmCpu& c) { c.r[0] = 0; });
    reg("dlopen", [](ArmCpu& c) { c.r[0] = 0xdead0001u; });
    reg("dlsym", [](ArmCpu& c) { c.r[0] = 0; });
    reg("dlclose", [](ArmCpu& c) { c.r[0] = 0; });

    reg("setjmp", [](ArmCpu& c) {
        uint32_t env = c.r[0];
        for (int i = 4; i <= 14; ++i) {
            c.writeU32(env + static_cast<uint32_t>((i - 4) * 4), c.r[static_cast<size_t>(i)]);
        }
        c.writeU32(env + 44u, c.cpsr);
        c.writeU32(env + 48u, static_cast<uint32_t>(c.currentCallDepth()));
        c.r[0] = 0;
    });
    reg("longjmp", [](ArmCpu& c) {
        uint32_t env = c.r[0];
        int32_t val = static_cast<int32_t>(c.r[1]);
        if (val == 0) val = 1;
        int targetDepth = static_cast<int>(c.readU32(env + 48u));
        throw LongjmpSignal(env, val, targetDepth);
    });

    reg("malloc", [this](ArmCpu& c) { c.r[0] = mallocGuest(c.r[0]); });
    reg("free", [this](ArmCpu& c) { freeGuest(c.r[0]); c.r[0] = 0; });
    reg("realloc", [this](ArmCpu& c) { c.r[0] = reallocGuest(c.r[0], c.r[1]); });
    reg("calloc", [this](ArmCpu& c) {
        uint32_t total = c.r[0] * c.r[1];
        uint32_t ptr = mallocGuest(total);
        if (ptr != 0 && total > 0 && static_cast<uint64_t>(ptr) + total <= c.mem.size()) {
            std::memset(&c.mem[ptr], 0, total);
        }
        c.r[0] = ptr;
    });
    reg("mmap", [this](ArmCpu& c) {
        uint32_t len = c.r[1] ? c.r[1] : 4096u;
        int32_t fd = c.readS32(c.r[13]);
        uint32_t off = c.readU32(c.r[13] + 4u);
        uint32_t ptr = mallocGuest(len);
        if (fd >= 0) {
            auto it = fds_.find(fd);
            if (it != fds_.end()) {
                if (it->second.isApk && assetsBin_ && off < assetsBin_->size()) {
                    size_t avail = std::min<size_t>(len, assetsBin_->size() - off);
                    c.writeBytes(ptr, assetsBin_->data() + off, avail);
                } else if (!it->second.isApk) {
                    auto vit = vfiles.find(it->second.path);
                    if (vit != vfiles.end() && off < vit->second.size()) {
                        size_t avail = std::min<size_t>(len, vit->second.size() - off);
                        c.writeBytes(ptr, vit->second.data() + off, avail);
                    }
                }
            }
        }
        c.r[0] = ptr;
    });
    reg("munmap", [this](ArmCpu& c) { freeGuest(c.r[0]); c.r[0] = 0; });

    reg("memset", [](ArmCpu& c) {
        uint32_t dst = c.r[0];
        uint8_t val = static_cast<uint8_t>(c.r[1] & 0xffu);
        uint32_t len = c.r[2];
        if (len > 0 && static_cast<uint64_t>(dst) + len <= c.mem.size()) {
            std::memset(&c.mem[dst], val, len);
        }
    });
    reg("memcpy", [](ArmCpu& c) {
        uint32_t dst = c.r[0], src = c.r[1], len = c.r[2];
        if (len > 0 && static_cast<uint64_t>(dst) + len <= c.mem.size() &&
            static_cast<uint64_t>(src) + len <= c.mem.size()) {
            std::memmove(&c.mem[dst], &c.mem[src], len);
        }
    });
    reg("memmove", [](ArmCpu& c) {
        uint32_t dst = c.r[0], src = c.r[1], len = c.r[2];
        if (len > 0 && static_cast<uint64_t>(dst) + len <= c.mem.size() &&
            static_cast<uint64_t>(src) + len <= c.mem.size()) {
            std::memmove(&c.mem[dst], &c.mem[src], len);
        }
    });
    reg("memcmp", [](ArmCpu& c) {
        uint32_t a = c.r[0], b = c.r[1], len = c.r[2];
        int32_t diff = 0;
        if (len > 0 && static_cast<uint64_t>(a) + len <= c.mem.size() &&
            static_cast<uint64_t>(b) + len <= c.mem.size()) {
            diff = std::memcmp(&c.mem[a], &c.mem[b], len);
        }
        c.r[0] = static_cast<uint32_t>(diff);
    });
    reg("strlen", [](ArmCpu& c) {
        uint32_t p = c.r[0];
        if (p == 0 || p >= c.mem.size()) { c.r[0] = 0; return; }
        uint32_t start = p;
        while (p < c.mem.size() && c.mem[p] != 0) p++;
        c.r[0] = p - start;
    });
    reg("strcpy", [](ArmCpu& c) {
        uint32_t dst = c.r[0], s = c.r[1], d = dst;
        while (s < c.mem.size() && d < c.mem.size() && c.mem[s] != 0) c.mem[d++] = c.mem[s++];
        if (d < c.mem.size()) c.mem[d] = 0;
        c.r[0] = dst;
    });
    reg("strncpy", [](ArmCpu& c) {
        uint32_t dst = c.r[0], src = c.r[1], n = c.r[2];
        uint32_t i = 0;
        while (i < n && src + i < c.mem.size() && dst + i < c.mem.size() && c.mem[src + i] != 0) {
            c.mem[dst + i] = c.mem[src + i];
            i++;
        }
        while (i < n && dst + i < c.mem.size()) c.mem[dst + i++] = 0;
        c.r[0] = dst;
    });
    reg("strcat", [](ArmCpu& c) {
        uint32_t dst = c.r[0], d = dst, s = c.r[1];
        while (d < c.mem.size() && c.mem[d] != 0) d++;
        while (s < c.mem.size() && d < c.mem.size() && c.mem[s] != 0) c.mem[d++] = c.mem[s++];
        if (d < c.mem.size()) c.mem[d] = 0;
        c.r[0] = dst;
    });
    reg("strncat", [](ArmCpu& c) {
        uint32_t dst = c.r[0], d = dst, s = c.r[1], n = c.r[2];
        while (d < c.mem.size() && c.mem[d] != 0) d++;
        uint32_t i = 0;
        while (i < n && s < c.mem.size() && d < c.mem.size() && c.mem[s] != 0) {
            c.mem[d++] = c.mem[s++];
            i++;
        }
        if (d < c.mem.size()) c.mem[d] = 0;
        c.r[0] = dst;
    });
    reg("strcmp", [](ArmCpu& c) {
        uint32_t a = c.r[0], b = c.r[1];
        while (a < c.mem.size() && b < c.mem.size()) {
            int ca = c.mem[a++];
            int cb = c.mem[b++];
            if (ca != cb) { c.r[0] = static_cast<uint32_t>(ca - cb); return; }
            if (ca == 0) { c.r[0] = 0; return; }
        }
        c.r[0] = 0;
    });
    reg("strncmp", [](ArmCpu& c) {
        uint32_t a = c.r[0], b = c.r[1], n = c.r[2];
        for (uint32_t i = 0; i < n && a + i < c.mem.size() && b + i < c.mem.size(); ++i) {
            int ca = c.mem[a + i];
            int cb = c.mem[b + i];
            if (ca != cb) { c.r[0] = static_cast<uint32_t>(ca - cb); return; }
            if (ca == 0) { c.r[0] = 0; return; }
        }
        c.r[0] = 0;
    });
    reg("strchr", [](ArmCpu& c) {
        uint32_t p = c.r[0];
        uint8_t target = static_cast<uint8_t>(c.r[1] & 0xffu);
        while (p < c.mem.size()) {
            uint8_t ch = c.mem[p];
            if (ch == target) { c.r[0] = p; return; }
            if (ch == 0) break;
            p++;
        }
        c.r[0] = 0;
    });
    reg("strrchr", [](ArmCpu& c) {
        uint32_t p = c.r[0];
        uint8_t target = static_cast<uint8_t>(c.r[1] & 0xffu);
        uint32_t last = 0;
        while (p < c.mem.size()) {
            uint8_t ch = c.mem[p];
            if (ch == target) last = p;
            if (ch == 0) break;
            p++;
        }
        c.r[0] = last;
    });
    reg("strstr", [](ArmCpu& c) {
        std::string hay = c.readCString(c.r[0]);
        std::string needle = c.readCString(c.r[1]);
        if (needle.empty()) return;
        size_t idx = hay.find(needle);
        c.r[0] = (idx == std::string::npos) ? 0u : (c.r[0] + static_cast<uint32_t>(idx));
    });
    reg("strtok", [this](ArmCpu& c) {
        uint32_t str = c.r[0];
        std::string delim = c.readCString(c.r[1]);
        if (str == 0) str = strtokSavedPtr_;
        if (str == 0 || str >= c.mem.size()) { c.r[0] = 0; return; }
        auto isDelim = [&](uint8_t b) {
            return delim.find(static_cast<char>(b)) != std::string::npos;
        };
        while (str < c.mem.size() && c.mem[str] != 0 && isDelim(c.mem[str])) str++;
        if (str >= c.mem.size() || c.mem[str] == 0) {
            strtokSavedPtr_ = 0;
            c.r[0] = 0;
            return;
        }
        uint32_t start = str;
        while (str < c.mem.size() && c.mem[str] != 0 && !isDelim(c.mem[str])) str++;
        if (str < c.mem.size() && c.mem[str] != 0) {
            c.mem[str] = 0;
            strtokSavedPtr_ = str + 1;
        } else {
            strtokSavedPtr_ = 0;
        }
        c.r[0] = start;
    });
    reg("strdup", [this](ArmCpu& c) { c.r[0] = allocString(c.readCString(c.r[0])); });
    reg("strerror", [this](ArmCpu& c) {
        c.r[0] = allocString("errno " + std::to_string(static_cast<int32_t>(c.r[0])));
    });

    reg("atoi", [](ArmCpu& c) {
        std::string s = c.readCString(c.r[0]);
        c.r[0] = static_cast<uint32_t>(static_cast<int32_t>(std::atoi(s.c_str())));
    });
    reg("atoll", [](ArmCpu& c) {
        std::string s = c.readCString(c.r[0]);
        long long v = std::atoll(s.c_str());
        uint64_t u = static_cast<uint64_t>(v);
        c.r[0] = static_cast<uint32_t>(u & 0xffffffffULL);
        c.r[1] = static_cast<uint32_t>((u >> 32) & 0xffffffffULL);
    });
    reg("strtoll", [](ArmCpu& c) {
        std::string s = c.readCString(c.r[0]);
        int base = static_cast<int>(c.r[2]);
        char* endPtr = nullptr;
        long long v = std::strtoll(s.c_str(), &endPtr, base);
        if (c.r[1] != 0) {
            uint32_t consumed = endPtr ? static_cast<uint32_t>(endPtr - s.c_str()) : 0u;
            c.writeU32(c.r[1], c.r[0] + consumed);
        }
        uint64_t u = static_cast<uint64_t>(v);
        c.r[0] = static_cast<uint32_t>(u & 0xffffffffULL);
        c.r[1] = static_cast<uint32_t>((u >> 32) & 0xffffffffULL);
    });
    reg("strtod", [this](ArmCpu& c) {
        std::string s = c.readCString(c.r[0]);
        char* endPtr = nullptr;
        double v = std::strtod(s.c_str(), &endPtr);
        if (c.r[1] != 0) {
            uint32_t consumed = endPtr ? static_cast<uint32_t>(endPtr - s.c_str()) : 0u;
            c.writeU32(c.r[1], c.r[0] + consumed);
        }
        writeDoubleRet(c, v);
    });

    auto formatFromVarArgs = [this](ArmCpu& c, uint32_t fmtAddr, int fixedArgCount) -> std::string {
        int regIdx = fixedArgCount;
        uint32_t stackOff = 0;
        uint32_t sp = c.r[13];
        std::function<uint32_t(bool)> nextArg = [&](bool align8) -> uint32_t {
            if (align8 && regIdx <= 3 && (regIdx & 1) == 1) regIdx++;
            if (regIdx <= 3) return c.r[static_cast<size_t>(regIdx++)];
            if (align8 && (stackOff & 7u) != 0) stackOff += 4u;
            uint32_t val = c.readU32(sp + stackOff);
            stackOff += 4u;
            return val;
        };
        std::function<uint64_t()> read64 = [&]() -> uint64_t {
            uint64_t lo = nextArg(true);
            uint64_t hi = nextArg(false);
            return (hi << 32) | lo;
        };
        return formatPrintf(fmtAddr, nextArg, read64);
    };

    auto formatFromVaList = [this](ArmCpu& c, uint32_t fmtAddr, uint32_t apInit) -> std::string {
        uint32_t ap = apInit;
        std::function<uint32_t(bool)> nextArg = [&](bool align8) -> uint32_t {
            if (align8 && (ap & 7u) != 0) ap += 4u;
            uint32_t val = c.readU32(ap);
            ap += 4u;
            return val;
        };
        std::function<uint64_t()> read64 = [&]() -> uint64_t {
            uint64_t lo = nextArg(true);
            uint64_t hi = nextArg(false);
            return (hi << 32) | lo;
        };
        return formatPrintf(fmtAddr, nextArg, read64);
    };

    reg("sprintf", [formatFromVarArgs](ArmCpu& c) {
        std::string str = formatFromVarArgs(c, c.r[1], 2);
        c.r[0] = static_cast<uint32_t>(c.writeCString(c.r[0], str));
    });
    reg("snprintf", [formatFromVarArgs](ArmCpu& c) {
        uint32_t maxLen = c.r[1];
        std::string str = formatFromVarArgs(c, c.r[2], 3);
        if (maxLen > 0 && c.r[0] != 0) {
            c.writeCString(c.r[0], str, maxLen);
        }
        c.r[0] = static_cast<uint32_t>(str.size());
    });
    reg("vsprintf", [formatFromVaList](ArmCpu& c) {
        std::string str = formatFromVaList(c, c.r[1], c.r[2]);
        c.r[0] = static_cast<uint32_t>(c.writeCString(c.r[0], str));
    });
    reg("vsnprintf", [formatFromVaList](ArmCpu& c) {
        uint32_t maxLen = c.r[1];
        std::string str = formatFromVaList(c, c.r[2], c.r[3]);
        if (maxLen > 0 && c.r[0] != 0) {
            c.writeCString(c.r[0], str, maxLen);
        }
        c.r[0] = static_cast<uint32_t>(str.size());
    });
    reg("fprintf", [this, formatFromVarArgs](ArmCpu& c) {
        std::string str = formatFromVarArgs(c, c.r[1], 2);
        auto it = streams_.find(c.r[0]);
        if (it != streams_.end()) {
            writeFd(it->second.fd, reinterpret_cast<const uint8_t*>(str.data()), str.size());
        }
        c.r[0] = static_cast<uint32_t>(str.size());
    });

    reg("fopen", [this](ArmCpu& c) {
        std::string filePath = c.readCString(c.r[0]);
        std::string mode = c.readCString(c.r[1]);
        int flags = 0;
        if (mode.find('w') != std::string::npos) flags = 0x242;
        else if (mode.find('a') != std::string::npos) flags = 0x442;
        else if (mode.find('+') != std::string::npos) flags = 0x002;
        int fd = openAssetOrVfs(filePath, flags);
        if (fd < 0) { c.r[0] = 0; return; }
        uint32_t ptr = mallocGuest(84);
        std::memset(&c.mem[ptr], 0, 84);
        streams_[ptr] = OpenFileStream{ptr, fd, false, false};
        c.r[0] = ptr;
    });
    reg("fclose", [this](ArmCpu& c) {
        auto it = streams_.find(c.r[0]);
        if (it == streams_.end()) { c.r[0] = static_cast<uint32_t>(-1); return; }
        int fd = it->second.fd;
        uint32_t ptr = it->second.ptr;
        streams_.erase(it);
        closeFd(fd);
        freeGuest(ptr);
        c.r[0] = 0;
    });
    reg("fread", [this](ArmCpu& c) {
        uint32_t dst = c.r[0], size = c.r[1], nmemb = c.r[2];
        auto it = streams_.find(c.r[3]);
        if (it == streams_.end() || size == 0 || nmemb == 0) { c.r[0] = 0; return; }
        uint32_t total = size * nmemb;
        int32_t n = readFd(it->second.fd, dst, total);
        if (n < static_cast<int32_t>(total)) {
            it->second.eof = true;
            c.writeU16(it->second.ptr + 12u, c.readU16(it->second.ptr + 12u) | 0x20u);
        }
        c.r[0] = static_cast<uint32_t>(std::max(0, n)) / size;
    });
    reg("fwrite", [this](ArmCpu& c) {
        uint32_t src = c.r[0], size = c.r[1], nmemb = c.r[2];
        auto it = streams_.find(c.r[3]);
        if (it == streams_.end() || size == 0 || nmemb == 0) { c.r[0] = 0; return; }
        uint32_t total = size * nmemb;
        int32_t n = (src + total <= c.mem.size()) ? writeFd(it->second.fd, &c.mem[src], total) : 0;
        c.r[0] = static_cast<uint32_t>(std::max(0, n)) / size;
    });
    reg("fgetc", [this](ArmCpu& c) {
        auto it = streams_.find(c.r[0]);
        if (it == streams_.end()) { c.r[0] = static_cast<uint32_t>(-1); return; }
        uint8_t byte = 0;
        auto fit = fds_.find(it->second.fd);
        if (fit == fds_.end()) { c.r[0] = static_cast<uint32_t>(-1); return; }
        uint32_t length = fit->second.isApk ? fit->second.apkLength
                                            : static_cast<uint32_t>(vfiles[fit->second.path].size());
        if (fit->second.pos >= length) {
            it->second.eof = true;
            c.writeU16(it->second.ptr + 12u, c.readU16(it->second.ptr + 12u) | 0x20u);
            c.r[0] = static_cast<uint32_t>(-1);
            return;
        }
        if (fit->second.isApk) {
            byte = (*assetsBin_)[fit->second.apkOffset + fit->second.pos++];
        } else {
            byte = vfiles[fit->second.path][fit->second.pos++];
        }
        c.r[0] = byte;
    });
    reg("fgets", [this](ArmCpu& c) {
        uint32_t dst = c.r[0];
        int32_t maxChars = static_cast<int32_t>(c.r[1]);
        auto it = streams_.find(c.r[2]);
        if (it == streams_.end() || maxChars <= 0) { c.r[0] = 0; return; }
        auto fit = fds_.find(it->second.fd);
        if (fit == fds_.end()) { c.r[0] = 0; return; }
        const std::vector<uint8_t>* vecPtr = fit->second.isApk ? assetsBin_ : &vfiles[fit->second.path];
        uint32_t baseOff = fit->second.isApk ? fit->second.apkOffset : 0u;
        uint32_t length = fit->second.isApk ? fit->second.apkLength : static_cast<uint32_t>(vecPtr->size());
        if (fit->second.pos >= length) {
            it->second.eof = true;
            c.writeU16(it->second.ptr + 12u, c.readU16(it->second.ptr + 12u) | 0x20u);
            c.r[0] = 0;
            return;
        }
        int32_t written = 0;
        while (written < maxChars - 1 && fit->second.pos < length) {
            uint8_t b = (*vecPtr)[baseOff + fit->second.pos++];
            c.writeU8(dst + static_cast<uint32_t>(written++), b);
            if (b == 10u) break;
        }
        c.writeU8(dst + static_cast<uint32_t>(written), 0);
        c.r[0] = written > 0 ? dst : 0u;
    });
    reg("feof", [this](ArmCpu& c) {
        auto it = streams_.find(c.r[0]);
        c.r[0] = (it != streams_.end() && it->second.eof) ? 1u : 0u;
    });

    reg("open", [this](ArmCpu& c) {
        std::string p = c.readCString(c.r[0]);
        c.r[0] = static_cast<uint32_t>(openAssetOrVfs(p, static_cast<int>(c.r[1])));
    });
    reg("close", [this](ArmCpu& c) { c.r[0] = static_cast<uint32_t>(closeFd(static_cast<int>(c.r[0]))); });
    reg("dup", [this](ArmCpu& c) {
        auto it = fds_.find(static_cast<int>(c.r[0]));
        if (it == fds_.end()) { c.r[0] = static_cast<uint32_t>(-1); return; }
        int fd = nextFd_++;
        OpenFd copy = it->second;
        copy.fd = fd;
        fds_[fd] = std::move(copy);
        c.r[0] = static_cast<uint32_t>(fd);
    });
    reg("read", [this](ArmCpu& c) {
        c.r[0] = static_cast<uint32_t>(readFd(static_cast<int>(c.r[0]), c.r[1], c.r[2]));
    });
    reg("write", [this](ArmCpu& c) {
        uint32_t src = c.r[1], len = c.r[2];
        int32_t n = (src + len <= c.mem.size()) ? writeFd(static_cast<int>(c.r[0]), &c.mem[src], len) : -1;
        c.r[0] = static_cast<uint32_t>(n);
    });
    reg("lseek", [this](ArmCpu& c) {
        c.r[0] = static_cast<uint32_t>(lseekFd(static_cast<int>(c.r[0]), static_cast<int32_t>(c.r[1]), static_cast<int>(c.r[2])));
    });
    reg("fsync", [this](ArmCpu& c) {
        auto it = fds_.find(static_cast<int>(c.r[0]));
        if (it != fds_.end() && !it->second.isApk && it->second.writable && it->second.dirty) {
            it->second.dirty = false;
            persistVfile(it->second.path, vfiles[it->second.path]);
        }
        c.r[0] = 0;
    });
    reg("fcntl", [](ArmCpu& c) { c.r[0] = 0; });

    auto fillStat = [this](uint32_t bufPtr, uint32_t size, bool isDir) {
        if (bufPtr + 104u <= cpu_.mem.size()) std::memset(&cpu_.mem[bufPtr], 0, 104);
        cpu_.writeU32(bufPtr + 16u, isDir ? 0040755u : 0100644u);
        cpu_.writeU32(bufPtr + 44u, size);
        cpu_.writeU64(bufPtr + 48u, static_cast<uint64_t>(size));
    };
    reg("fstat", [this, fillStat](ArmCpu& c) {
        auto it = fds_.find(static_cast<int>(c.r[0]));
        if (it == fds_.end()) { setErrno(9); c.r[0] = static_cast<uint32_t>(-1); return; }
        uint32_t len = it->second.isApk ? it->second.apkLength
                                        : static_cast<uint32_t>(vfiles[it->second.path].size());
        fillStat(c.r[1], len, false);
        c.r[0] = 0;
    });
    auto doStat = [this, fillStat](ArmCpu& c) {
        std::string norm = normalizePath(c.readCString(c.r[0]));
        uint32_t bufPtr = c.r[1];
        if (norm == apkPath) {
            fillStat(bufPtr, assetsBin_ ? static_cast<uint32_t>(assetsBin_->size()) : 0u, false);
            c.r[0] = 0;
            return;
        }
        std::string userNoSlash = userDir;
        while (userNoSlash.size() > 1 && userNoSlash.back() == '/') userNoSlash.pop_back();
        std::string saveNoSlash = saveVfsDir_;
        while (saveNoSlash.size() > 1 && saveNoSlash.back() == '/') saveNoSlash.pop_back();
        if (norm == userDir || norm == userNoSlash || norm == saveVfsDir_ || norm == saveNoSlash ||
            norm == "/" || norm == "/data") {
            fillStat(bufPtr, 4096u, true);
            c.r[0] = 0;
            return;
        }
        auto vit = vfiles.find(norm);
        if (vit != vfiles.end()) {
            fillStat(bufPtr, static_cast<uint32_t>(vit->second.size()), false);
            c.r[0] = 0;
            return;
        }
        setErrno(2);
        c.r[0] = static_cast<uint32_t>(-1);
    };
    reg("stat", doStat);
    reg("lstat", doStat);
    reg("statfs", [](ArmCpu& c) {
        uint32_t buf = c.r[1];
        if (buf + 64u <= c.mem.size()) std::memset(&c.mem[buf], 0, 64);
        c.writeU32(buf + 4u, 4096u);
        c.writeU32(buf + 8u, 262144u);
        c.writeU32(buf + 12u, 131072u);
        c.writeU32(buf + 16u, 131072u);
        c.r[0] = 0;
    });
    reg("mkdir", [](ArmCpu& c) { c.r[0] = 0; });
    auto doRemove = [this](ArmCpu& c) {
        std::string norm = normalizePath(c.readCString(c.r[0]));
        auto er = vfiles.erase(norm);
        removeFromDisk(norm);
        c.r[0] = er ? 0u : static_cast<uint32_t>(-1);
    };
    reg("remove", doRemove);
    reg("unlink", doRemove);
    reg("rename", [this](ArmCpu& c) {
        std::string oldP = normalizePath(c.readCString(c.r[0]));
        std::string newP = normalizePath(c.readCString(c.r[1]));
        auto it = vfiles.find(oldP);
        if (it == vfiles.end()) { setErrno(2); c.r[0] = static_cast<uint32_t>(-1); return; }
        std::vector<uint8_t> data = std::move(it->second);
        vfiles.erase(it);
        removeFromDisk(oldP);
        persistVfile(newP, data);
        c.r[0] = 0;
    });
    reg("opendir", [this](ArmCpu& c) {
        std::string dir = normalizePath(c.readCString(c.r[0]));
        std::string prefix = (!dir.empty() && dir.back() == '/') ? dir : (dir + "/");
        std::set<std::string> names{".", ".."};
        for (const auto& kv : vfiles) {
            if (kv.first.rfind(prefix, 0) == 0) {
                std::string rest = kv.first.substr(prefix.size());
                size_t sl = rest.find('/');
                if (sl != std::string::npos) rest = rest.substr(0, sl);
                if (!rest.empty()) names.insert(rest);
            }
        }
        uint32_t ptr = mallocGuest(32);
        uint32_t direntPtr = mallocGuest(280);
        dirs_[ptr] = OpenDirHandle{ptr, direntPtr, std::vector<std::string>(names.begin(), names.end()), 0};
        c.r[0] = ptr;
    });
    reg("readdir", [this](ArmCpu& c) {
        auto it = dirs_.find(c.r[0]);
        if (it == dirs_.end() || it->second.index >= it->second.entries.size()) {
            c.r[0] = 0;
            return;
        }
        const std::string& name = it->second.entries[it->second.index++];
        uint32_t dp = it->second.direntPtr;
        if (dp + 280u <= c.mem.size()) std::memset(&c.mem[dp], 0, 280);
        c.writeU32(dp + 16u, 280u);
        c.writeU8(dp + 18u, (name == "." || name == "..") ? 4u : 8u);
        c.writeCString(dp + 19u, name, 256);
        c.r[0] = dp;
    });
    reg("closedir", [this](ArmCpu& c) {
        auto it = dirs_.find(c.r[0]);
        if (it != dirs_.end()) {
            freeGuest(it->second.direntPtr);
            freeGuest(it->second.ptr);
            dirs_.erase(it);
        }
        c.r[0] = 0;
    });

    reg("sin", [this](ArmCpu& c) { writeDoubleRet(c, std::sin(readDoubleArg(c, 0))); });
    reg("cos", [this](ArmCpu& c) { writeDoubleRet(c, std::cos(readDoubleArg(c, 0))); });
    reg("pow", [this](ArmCpu& c) { writeDoubleRet(c, std::pow(readDoubleArg(c, 0), readDoubleArg(c, 2))); });
    reg("__isinf", [this](ArmCpu& c) { c.r[0] = std::isinf(readDoubleArg(c, 0)) ? 1u : 0u; });

    reg("srand48", [this](ArmCpu& c) {
        randSeed_ = (static_cast<uint64_t>(c.r[0]) << 16) | 0x330eULL;
        c.r[0] = 0;
    });
    reg("lrand48", [this](ArmCpu& c) {
        randSeed_ = (randSeed_ * 0x5deece66dULL + 0xbULL) & ((1ULL << 48) - 1ULL);
        c.r[0] = static_cast<uint32_t>((randSeed_ >> 17) & 0x7fffffffULL);
    });
    reg("qsort", [this](ArmCpu& c) {
        uint32_t base = c.r[0], nmemb = c.r[1], size = c.r[2], compar = c.r[3];
        if (nmemb <= 1u || size == 0 || compar == 0) { c.r[0] = 0; return; }
        uint32_t tmpA = mallocGuest(size);
        uint32_t tmpB = mallocGuest(size);
        std::vector<std::vector<uint8_t>> items(nmemb);
        for (uint32_t i = 0; i < nmemb; ++i) {
            items[i] = c.readBytesVec(base + i * size, size);
        }
        std::sort(items.begin(), items.end(), [&](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
            c.writeBytes(tmpA, a.data(), size);
            c.writeBytes(tmpB, b.data(), size);
            return c.callFunction(compar, {tmpA, tmpB}) < 0;
        });
        for (uint32_t i = 0; i < nmemb; ++i) {
            c.writeBytes(base + i * size, items[i].data(), size);
        }
        freeGuest(tmpA);
        freeGuest(tmpB);
        c.r[0] = 0;
    });
    reg("time", [this](ArmCpu& c) {
        uint32_t secs = static_cast<uint32_t>(std::floor(virtualNowMs / 1000.0));
        if (c.r[0] != 0) c.writeU32(c.r[0], secs);
        c.r[0] = secs;
    });
    reg("gettimeofday", [this](ArmCpu& c) {
        uint32_t secs = static_cast<uint32_t>(std::floor(virtualNowMs / 1000.0));
        uint32_t usecs = static_cast<uint32_t>(std::floor(std::fmod(virtualNowMs, 1000.0)) * 1000.0);
        if (c.r[0] != 0) {
            c.writeU32(c.r[0], secs);
            c.writeU32(c.r[0] + 4u, usecs);
        }
        c.r[0] = 0;
    });
    reg("sleep", [](ArmCpu& c) { c.r[0] = 0; });
    reg("usleep", [](ArmCpu& c) { c.r[0] = 0; });
    reg("nanosleep", [](ArmCpu& c) { c.r[0] = 0; });
    reg("getpid", [](ArmCpu& c) { c.r[0] = 1001u; });
    reg("kill", [](ArmCpu& c) { c.r[0] = 0; });
    reg("system", [this](ArmCpu& c) {
        std::string cmd = c.readCString(c.r[0]);
        size_t gt = cmd.find('>');
        if (gt != std::string::npos) {
            std::string outPath = cmd.substr(gt + 1);
            size_t first = outPath.find_first_not_of(" \t");
            if (first != std::string::npos) {
                outPath = outPath.substr(first);
                const std::string fakePs = "USER PID PPID VSIZE RSS WCHAN PC NAME\nu0_a1 1001 1 65536 32768 0 0 S com.com2us.inotia3\n";
                vfiles[normalizePath(outPath)] = std::vector<uint8_t>(fakePs.begin(), fakePs.end());
            }
        }
        c.r[0] = 0;
    });
    reg("__android_log_write", [this](ArmCpu& c) {
        if (onLog_) {
            onLog_("[" + c.readCString(c.r[1]) + "] " + c.readCString(c.r[2]));
        }
        c.r[0] = 0;
    });

    reg("pthread_mutex_init", [](ArmCpu& c) { if (c.r[0]) c.writeU32(c.r[0], 0); c.r[0] = 0; });
    reg("pthread_mutex_destroy", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_mutex_lock", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_mutex_trylock", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_mutex_unlock", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_mutexattr_init", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_mutexattr_settype", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_mutexattr_destroy", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_cond_init", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_cond_destroy", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_cond_signal", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_cond_wait", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_cond_timedwait", [](ArmCpu& c) { c.r[0] = 110u; });
    reg("pthread_key_create", [this](ArmCpu& c) {
        uint32_t key = nextTlsKey_++;
        if (c.r[0]) c.writeU32(c.r[0], key);
        c.r[0] = 0;
    });
    reg("pthread_key_delete", [this](ArmCpu& c) { tlsSlots_.erase(c.r[0]); c.r[0] = 0; });
    reg("pthread_getspecific", [this](ArmCpu& c) {
        auto it = tlsSlots_.find(c.r[0]);
        c.r[0] = (it != tlsSlots_.end()) ? it->second : 0u;
    });
    reg("pthread_setspecific", [this](ArmCpu& c) { tlsSlots_[c.r[0]] = c.r[1]; c.r[0] = 0; });
    reg("pthread_self", [](ArmCpu& c) { c.r[0] = 1u; });
    reg("pthread_equal", [](ArmCpu& c) { c.r[0] = (c.r[0] == c.r[1]) ? 1u : 0u; });
    reg("pthread_create", [this](ArmCpu& c) {
        uint32_t tid = nextTid_++;
        if (c.r[0]) c.writeU32(c.r[0], tid);
        c.r[0] = 0;
    });
    reg("pthread_detach", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_join", [](ArmCpu& c) { c.r[0] = 0; });
    reg("pthread_exit", [](ArmCpu& c) { c.r[0] = 0; });

    reg("inet_ntoa", [this](ArmCpu& c) {
        c.writeCString(inetBufAddr_, "127.0.0.1");
        c.r[0] = inetBufAddr_;
    });
    reg("inet_addr", [](ArmCpu& c) { c.r[0] = 0x0100007fu; });
    reg("getaddrinfo", [](ArmCpu& c) { c.r[0] = static_cast<uint32_t>(-2); });
    reg("freeaddrinfo", [](ArmCpu& c) { c.r[0] = 0; });
    reg("socket", [this](ArmCpu& c) { setErrno(101); c.r[0] = static_cast<uint32_t>(-1); });
    reg("connect", [this](ArmCpu& c) { setErrno(101); c.r[0] = static_cast<uint32_t>(-1); });
    reg("select", [](ArmCpu& c) { c.r[0] = 0; });
    reg("getsockopt", [](ArmCpu& c) { c.r[0] = static_cast<uint32_t>(-1); });
    reg("send", [](ArmCpu& c) { c.r[0] = static_cast<uint32_t>(-1); });
    reg("recvfrom", [](ArmCpu& c) { c.r[0] = static_cast<uint32_t>(-1); });
}

} // namespace inotia3
