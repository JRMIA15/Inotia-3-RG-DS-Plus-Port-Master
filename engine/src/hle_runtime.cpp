#include "hle_runtime.hpp"
#include "hle_native_accel.hpp"

#include <zlib.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace inotia3 {

namespace {

constexpr int32_t TOUCH_ACTION_DOWN = static_cast<int32_t>(-2147483644);
constexpr int32_t TOUCH_ACTION_DRAG = static_cast<int32_t>(-2147483643);
constexpr int32_t TOUCH_ACTION_UP   = static_cast<int32_t>(-2147483642);

bool readFileBytes(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) return false;
    auto sz = ifs.tellg();
    if (sz <= 0) return false;
    ifs.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(sz));
    return static_cast<bool>(ifs.read(reinterpret_cast<char*>(out.data()), sz));
}

struct CombinedResolver : public ElfImportsResolver {
    LibcHle& libc;
    Gles1Hle& gles;
    CombinedResolver(LibcHle& l, Gles1Hle& g) : libc(l), gles(g) {}
    std::optional<uint32_t> resolveData(const std::string& name) override {
        return libc.resolveData(name);
    }
    std::optional<TrapHandler> resolveFunction(const std::string& name) override {
        if (auto f = libc.resolveFunction(name)) return f;
        return gles.resolveFunction(name);
    }
};

} // namespace

bool Inotia3HleRuntime::init(const HleRuntimeConfig& config, std::string* err) {
    if (!readFileBytes(config.hleDir + "/libgame.so", libgameBytes)) {
        if (err) *err = "Failed to read " + config.hleDir + "/libgame.so";
        return false;
    }
    if (!readFileBytes(config.hleDir + "/game_assets.bin", assetsBin)) {
        if (err) *err = "Failed to read " + config.hleDir + "/game_assets.bin";
        return false;
    }
    if (!loadHleManifestJson(config.hleDir + "/game_assets.json", manifest)) {
        if (err) *err = "Failed to parse " + config.hleDir + "/game_assets.json";
        return false;
    }

    cpu = std::make_unique<ArmCpu>(GUEST_MEM_SIZE);

    LibcOptions libcOpts;
    libcOpts.assetsBin = &assetsBin;
    libcOpts.assetManifest = &manifest.files;
    libcOpts.packageName = config.jniOptions.packageName;
    libcOpts.saveDir = config.saveDir;
    libcOpts.onLog = config.onLog;
    libc = std::make_unique<LibcHle>(*cpu, libcOpts);

    gles = std::make_unique<Gles1Hle>(*cpu, config.width, config.height);

    JniOptions jOpts = config.jniOptions;
    jOpts.xmlStrings = &manifest.xmlStrings;
    if (!jOpts.onLog) jOpts.onLog = config.onLog;
    jOpts.onSetTimer = [this](int timerId, int64_t fireTimeMs, int32_t intervalMs) {
        if (timerId == 0) return;
        TimerSlot* slot = nullptr;
        for (auto& t : timers_) {
            if (t.active && t.timerId == timerId) { slot = &t; break; }
        }
        if (!slot) {
            for (auto& t : timers_) {
                if (!t.active) { slot = &t; break; }
            }
        }
        if (slot) {
            slot->active = true;
            slot->timerId = timerId;
            slot->fireTimeMs = static_cast<double>(fireTimeMs);
            slot->intervalMs = static_cast<double>(std::max<int32_t>(0, intervalMs));
            slot->lossTimeMs = 0.0;
        }
    };
    jOpts.onKillTimer = [this](int timerId) {
        for (auto& t : timers_) {
            if (t.active && t.timerId == timerId) {
                t = TimerSlot{};
            }
        }
    };
    jOpts.onActiveUserStart = [this](uint32_t agreeCb, uint32_t activeCb) {
        pendingUserAgreeCb_ = agreeCb;
        pendingActiveUserCb_ = activeCb;
    };
    jni = std::make_unique<JniHle>(*cpu, *libc, *gles, jOpts);

    CombinedResolver resolver(*libc, *gles);
    elf = loadElf32Arm(*cpu, libgameBytes, resolver);
    installNativeAccelerators(*cpu, elf);

    GameHookOptions hOpts = config.hookOptions;
    if (!hOpts.onDiabloTargetReached) {
        hOpts.onDiabloTargetReached = [this]() {
            hooks->triggerAttack();
        };
    }
    hooks = std::make_unique<Inotia3GameHooks>(*cpu, *libc, elf, hOpts);

    auto exp = [&](const char* name) -> uint32_t {
        auto it = elf.exportsByName.find(name);
        if (it == elf.exportsByName.end()) {
            throw std::runtime_error(std::string("Required ELF export missing: ") + name);
        }
        return it->second;
    };
    auto optExp = [&](const char* name) -> uint32_t {
        auto it = elf.exportsByName.find(name);
        return (it != elf.exportsByName.end()) ? it->second : 0u;
    };

    entries.jniOnLoad = exp("JNI_OnLoad");
    entries.nativePreInit = exp("Java_com_com2us_wrapper_WrapperRenderer_nativePreInit");
    entries.nativeInit = exp("Java_com_com2us_wrapper_WrapperRenderer_nativeInit");
    entries.nativeRender = exp("Java_com_com2us_wrapper_WrapperRenderer_nativeRender");
    entries.nativeReDraw = optExp("Java_com_com2us_wrapper_WrapperRenderer_nativeReDraw");
    entries.nativeEvent = exp("Java_com_com2us_wrapper_WrapperRenderer_nativeEvent");
    entries.nativePause = optExp("Java_com_com2us_wrapper_WrapperRenderer_nativePause");
    entries.nativeResume = optExp("Java_com_com2us_wrapper_WrapperRenderer_nativeResume");
    entries.nativeResumeClet = optExp("Java_com_com2us_wrapper_WrapperRenderer_nativeResumeClet");
    entries.nativeDone = optExp("Java_com_com2us_wrapper_WrapperRenderer_nativeDone");
    entries.activeUserAgree = optExp("Java_com_com2us_module_activeuser_ActiveUser_jniUserAgreeNotifier");

    return true;
}

void Inotia3HleRuntime::boot(int width, int height) {
    if (bootCompleted_) return;
    for (uint32_t ctor : elf.initArray) {
        cpu->callFunction(ctor);
    }
    cpu->callFunction(entries.jniOnLoad, {jni->javaVmPtr, 0u});

    auto callOpt = [&](const char* name, const std::vector<uint32_t>& args) {
        auto it = elf.exportsByName.find(name);
        if (it != elf.exportsByName.end()) cpu->callFunction(it->second, args);
    };
    callOpt("Java_com_com2us_module_activeuser_ActiveUser_jniInitialize",
            {jni->envPtr, jni->activeUserRef, jni->userAgreeMgrRef});
    callOpt("Java_com_com2us_module_mercury_Mercury_nativeMercuryInitialize",
            {jni->envPtr, jni->mercuryRef, jni->userAgreeMgrRef});
    callOpt("Java_com_com2us_module_offerwall_Offerwall_nativeOfferwallInitialize",
            {jni->envPtr, jni->offerwallRef, jni->userAgreeMgrRef});
    callOpt("Java_com_com2us_module_inapp_InApp_jniInAppInitialize",
            {jni->envPtr, jni->inAppRef, 0u, 0u});

    cpu->callFunction(entries.nativePreInit,
                      {jni->envPtr, jni->rendererClassRef, jni->preInitParamArrRef,
                       static_cast<uint32_t>(width), static_cast<uint32_t>(height)});

    cpu->callFunction(entries.nativeInit,
                      {jni->envPtr, jni->rendererClassRef, jni->sysTimeArrRef,
                       jni->appUpTimeArrRef, jni->pixelArrRef, jni->gyroArrRef, jni->activityRef});

    if (pendingUserAgreeCb_ && entries.activeUserAgree) {
        cpu->callFunction(entries.activeUserAgree,
                          {jni->envPtr, jni->activeUserRef, pendingUserAgreeCb_, 0u});
        pendingUserAgreeCb_ = 0u;
    }
    if (pendingActiveUserCb_) {
        callOpt("Java_com_com2us_module_activeuser_ActiveUser_jniActiveUserNotifier",
                {jni->envPtr, jni->activeUserRef, pendingActiveUserCb_, 0u});
        pendingActiveUserCb_ = 0u;
    }

    bootCompleted_ = true;
}

void Inotia3HleRuntime::queueTouchEvent(const char* action, int x, int y, int pointerId, int touchCount) {
    int32_t code = TOUCH_ACTION_UP;
    if (std::strcmp(action, "down") == 0) code = TOUCH_ACTION_DOWN;
    else if (std::strcmp(action, "move") == 0) code = TOUCH_ACTION_DRAG;

    int cx = std::clamp(x, 0, gles->width - 1);
    int cy = std::clamp(y, 0, gles->height - 1);
    uint32_t param1 = static_cast<uint32_t>(pointerId + 1);
    uint32_t param2 = (static_cast<uint32_t>(cx & 0xffff) << 16) | static_cast<uint32_t>(cy & 0xffff);
    queuedEvents_.push_back(QueuedEvent{code, param1, param2, std::max(1, touchCount)});
}

void Inotia3HleRuntime::queueKeyEvent(bool pressed, int32_t androidKeyCode) {
    queuedEvents_.push_back(QueuedEvent{
        pressed ? 2 : 3,
        static_cast<uint32_t>(androidKeyCode),
        0xffffffffu,
        -1
    });
}

SafeBackResult Inotia3HleRuntime::triggerSafeBack() {
    return hooks->triggerSafeBack([this]() {
        queueKeyEvent(true, keycode::BACK);
        queueKeyEvent(false, keycode::BACK);
    });
}

bool Inotia3HleRuntime::tickFrame(double dtMs) {
    if (!bootCompleted_) return false;

    virtualTimeAccum_ += dtMs;
    double stepWhole = std::floor(virtualTimeAccum_);
    if (stepWhole >= 1.0) {
        libc->virtualNowMs += stepWhole;
        virtualTimeAccum_ -= stepWhole;
    }
    jni->updateSystemClock();

    if (!queuedEvents_.empty()) {
        std::vector<QueuedEvent> batch = std::move(queuedEvents_);
        queuedEvents_.clear();
        for (const auto& ev : batch) {
            cpu->callFunction(entries.nativeEvent, {
                jni->envPtr,
                jni->rendererClassRef,
                static_cast<uint32_t>(ev.action),
                ev.param1,
                ev.param2,
                static_cast<uint32_t>(ev.count)
            });
        }
    }

    bool firedAny = false;
    for (auto& t : timers_) {
        if (!t.active || t.timerId == 0) continue;
        for (int rep = 0; rep < 2; ++rep) {
            if (!t.active || t.timerId == 0) break;
            double losstime = libc->virtualNowMs - t.fireTimeMs + t.lossTimeMs;
            if (losstime < 0.0) break;

            t.fireTimeMs = 0.0;
            int32_t firedId = t.timerId;
            firedAny = true;
            cpu->callFunction(entries.nativeRender, {
                jni->envPtr,
                jni->rendererClassRef,
                static_cast<uint32_t>(firedId)
            });
            if (t.fireTimeMs == 0.0) {
                t = TimerSlot{};
                break;
            }
            if (t.intervalMs <= 0.0) break;
            t.lossTimeMs = std::fmod(losstime, t.intervalMs);
            jni->updateSystemClock();
        }
    }

    frameCount++;
    return firedAny;
}

double Inotia3HleRuntime::msUntilNextTimer() const {
    if (!bootCompleted_ || !libc) return 16.0;
    double minRem = 16.0;
    bool found = false;
    for (const auto& t : timers_) {
        if (!t.active || t.timerId == 0 || t.fireTimeMs <= 0.0) continue;
        double rem = (t.fireTimeMs - t.lossTimeMs) - libc->virtualNowMs;
        if (rem < 0.0) rem = 0.0;
        if (!found || rem < minRem) {
            minRem = rem;
            found = true;
        }
    }
    return found ? minRem : 16.0;
}

void Inotia3HleRuntime::pause() {
    if (entries.nativePause) {
        cpu->callFunction(entries.nativePause, {jni->envPtr, jni->rendererClassRef});
    }
}

void Inotia3HleRuntime::resume() {
    if (entries.nativeResume) {
        cpu->callFunction(entries.nativeResume, {jni->envPtr, jni->rendererClassRef});
    }
}

bool Inotia3HleRuntime::saveStateToFile(const std::string& path) const {
    if (!bootCompleted_) return false;
    std::error_code ec;
    auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);

    std::vector<uint8_t> raw;
    raw.reserve(4 * 1024 * 1024);
    auto appendPod = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        raw.insert(raw.end(), b, b + n);
    };

    appendPod(&libc->virtualNowMs, sizeof(double));
    appendPod(cpu->r.data(), 16 * sizeof(uint32_t));
    appendPod(&cpu->cpsr, sizeof(uint32_t));
    appendPod(&cpu->cycles, sizeof(uint64_t));

    // Sparse 4KB page encoding skips untouched zero regions of the 64MB guest RAM
    constexpr uint32_t kPageSize = 4096u;
    const uint32_t memSz = static_cast<uint32_t>(cpu->mem.size());
    const uint32_t pageCount = memSz / kPageSize;
    std::vector<uint8_t> bitmap((pageCount + 7u) / 8u, 0u);
    std::vector<uint32_t> nonZeroPages;
    nonZeroPages.reserve(2048);
    for (uint32_t pg = 0; pg < pageCount; ++pg) {
        const uint64_t* q = reinterpret_cast<const uint64_t*>(cpu->mem.data() + pg * kPageSize);
        bool any = false;
        for (size_t k = 0; k < kPageSize / sizeof(uint64_t); ++k) {
            if (q[k] != 0ULL) {
                any = true;
                break;
            }
        }
        if (any) {
            bitmap[pg >> 3] |= static_cast<uint8_t>(1u << (pg & 7u));
            nonZeroPages.push_back(pg);
        }
    }
    uint32_t nonZeroCount = static_cast<uint32_t>(nonZeroPages.size());
    appendPod(&memSz, 4);
    appendPod(&pageCount, 4);
    appendPod(&nonZeroCount, 4);
    if (!bitmap.empty()) appendPod(bitmap.data(), bitmap.size());
    for (uint32_t pg : nonZeroPages) {
        appendPod(cpu->mem.data() + pg * kPageSize, kPageSize);
    }

    appendPod(timers_.data(), timers_.size() * sizeof(TimerSlot));

    auto appendVec = [&](const std::vector<uint8_t>& v) {
        uint32_t sz = static_cast<uint32_t>(v.size());
        appendPod(&sz, 4);
        if (sz > 0) appendPod(v.data(), sz);
    };
    appendVec(libc->serializeVfs());
    appendVec(libc->serializeHeap());
    appendVec(gles->serializeState());
    appendVec(jni->serializeAudioState());
    appendVec(libc->serializeRuntimeState());
    appendVec(jni->serializeState());

    uLongf compBound = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> comp(compBound);
    if (compress2(comp.data(), &compBound, raw.data(), static_cast<uLong>(raw.size()), Z_BEST_SPEED) != Z_OK) {
        return false;
    }

    std::filesystem::path dst(path);
    std::filesystem::path tmp(path + ".tmp");
    bool wroteTmp = false;
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (ofs) {
            constexpr uint32_t kMagic = 0x49335353u; // "I3SS"
            constexpr uint32_t kVer = 4u;
            uint32_t rawSize = static_cast<uint32_t>(raw.size());
            uint32_t compSize = static_cast<uint32_t>(compBound);
            ofs.write(reinterpret_cast<const char*>(&kMagic), 4);
            ofs.write(reinterpret_cast<const char*>(&kVer), 4);
            ofs.write(reinterpret_cast<const char*>(&rawSize), 4);
            ofs.write(reinterpret_cast<const char*>(&compSize), 4);
            ofs.write(reinterpret_cast<const char*>(comp.data()), compSize);
            ofs.flush();
            wroteTmp = static_cast<bool>(ofs);
        }
    }
    if (!wroteTmp) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    std::filesystem::rename(tmp, dst, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

bool Inotia3HleRuntime::loadStateFromFile(const std::string& path) {
    if (!bootCompleted_) return false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;

    uint32_t magic = 0, ver = 0;
    ifs.read(reinterpret_cast<char*>(&magic), 4);
    ifs.read(reinterpret_cast<char*>(&ver), 4);
    if (!ifs || magic != 0x49335353u || (ver != 3u && ver != 4u)) return false;

    uint32_t rawSize = 0, compSize = 0;
    ifs.read(reinterpret_cast<char*>(&rawSize), 4);
    ifs.read(reinterpret_cast<char*>(&compSize), 4);
    if (!ifs || rawSize == 0 || rawSize > 160u * 1024u * 1024u || compSize == 0 || compSize > 96u * 1024u * 1024u) {
        return false;
    }
    std::vector<uint8_t> comp(compSize);
    ifs.read(reinterpret_cast<char*>(comp.data()), compSize);
    if (!ifs) return false;

    std::vector<uint8_t> raw(rawSize);
    uLongf dstLen = rawSize;
    if (uncompress(raw.data(), &dstLen, comp.data(), compSize) != Z_OK || dstLen != rawSize) {
        return false;
    }

    size_t pos = 0;
    auto pullPod = [&](void* dst, size_t n) -> bool {
        if (pos + n > raw.size()) return false;
        std::memcpy(dst, raw.data() + pos, n);
        pos += n;
        return true;
    };

    double vNow = 0.0;
    std::array<uint32_t, 16> regs{};
    uint32_t cpsrVal = 0;
    uint64_t cyc = 0;
    uint32_t memSz = 0, pageCount = 0, nonZeroCount = 0;
    if (!pullPod(&vNow, sizeof(double)) || !pullPod(regs.data(), 16 * sizeof(uint32_t)) ||
        !pullPod(&cpsrVal, sizeof(uint32_t)) || !pullPod(&cyc, sizeof(uint64_t)) ||
        !pullPod(&memSz, 4) || !pullPod(&pageCount, 4) || !pullPod(&nonZeroCount, 4)) {
        return false;
    }
    constexpr uint32_t kPageSize = 4096u;
    if (memSz != cpu->mem.size() || pageCount != memSz / kPageSize || nonZeroCount > pageCount) {
        return false;
    }
    size_t bmSize = (pageCount + 7u) / 8u;
    if (pos + bmSize > raw.size()) return false;
    const uint8_t* bitmap = raw.data() + pos;
    pos += bmSize;

    std::vector<uint8_t> memCopy(memSz, 0u);
    uint32_t readPages = 0;
    for (uint32_t pg = 0; pg < pageCount; ++pg) {
        if ((bitmap[pg >> 3] & (1u << (pg & 7u))) != 0u) {
            if (!pullPod(memCopy.data() + pg * kPageSize, kPageSize)) return false;
            readPages++;
        }
    }
    if (readPages != nonZeroCount) return false;

    std::array<TimerSlot, 32> loadedTimers{};
    if (!pullPod(loadedTimers.data(), loadedTimers.size() * sizeof(TimerSlot))) return false;

    auto pullVec = [&](std::vector<uint8_t>& out, uint32_t maxBytes) -> bool {
        uint32_t sz = 0;
        if (!pullPod(&sz, 4) || sz > maxBytes || pos + sz > raw.size()) return false;
        out.assign(raw.data() + pos, raw.data() + pos + sz);
        pos += sz;
        return true;
    };

    std::vector<uint8_t> vfsBytes, heapBytes, glesBytes, audioBytes, libcRtBytes, jniStateBytes;
    if (!pullVec(vfsBytes, 32u * 1024u * 1024u) ||
        !pullVec(heapBytes, 16u * 1024u * 1024u) ||
        !pullVec(glesBytes, 64u * 1024u * 1024u) ||
        !pullVec(audioBytes, 4u * 1024u * 1024u)) {
        return false;
    }
    if (ver >= 4u) {
        if (!pullVec(libcRtBytes, 4u * 1024u * 1024u) ||
            !pullVec(jniStateBytes, 16u * 1024u * 1024u)) {
            return false;
        }
    }
    if (heapBytes.empty() || glesBytes.empty()) return false;

    if (!libc->deserializeHeap(heapBytes.data(), heapBytes.size())) return false;
    if (!gles->deserializeState(glesBytes.data(), glesBytes.size())) return false;
    if (!libcRtBytes.empty() && !libc->deserializeRuntimeState(libcRtBytes.data(), libcRtBytes.size())) {
        return false;
    }
    if (!jniStateBytes.empty() && !jni->deserializeState(jniStateBytes.data(), jniStateBytes.size())) {
        return false;
    }

    libc->virtualNowMs = vNow;
    cpu->r = regs;
    cpu->cpsr = cpsrVal;
    cpu->cycles = cyc;
    cpu->mem = std::move(memCopy);
    timers_ = loadedTimers;
    if (!vfsBytes.empty()) libc->deserializeVfs(vfsBytes.data(), vfsBytes.size());
    if (!audioBytes.empty()) jni->deserializeAudioState(audioBytes.data(), audioBytes.size());
    queuedEvents_.clear();
    virtualTimeAccum_ = 0.0;
    if (hooks) {
        hooks->diabloMovement.resetState();
        hooks->syncSkillEquipLayoutAfterLoad();
    }
    jni->updateSystemClock();
    return true;
}

} // namespace inotia3
