#pragma once

#include "hle_arm_cpu.hpp"
#include "hle_elf_loader.hpp"
#include "hle_game_hooks.hpp"
#include "hle_gles1.hpp"
#include "hle_jni.hpp"
#include "hle_libc.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace inotia3 {

namespace keycode {
constexpr int32_t BACK = 4;
constexpr int32_t DPAD_UP = 19;
constexpr int32_t DPAD_DOWN = 20;
constexpr int32_t DPAD_LEFT = 21;
constexpr int32_t DPAD_RIGHT = 22;
constexpr int32_t DPAD_CENTER = 23;
constexpr int32_t SPACE = 62;
constexpr int32_t ENTER = 66;
constexpr int32_t MENU = 82;
} // namespace keycode

struct HleRuntimeConfig {
    std::string hleDir;
    std::string saveDir;
    int width = 480;
    int height = 320;
    GameHookOptions hookOptions{};
    JniOptions jniOptions{};
    std::function<void(const std::string&)> onLog;
};

struct JniEntryPoints {
    uint32_t jniOnLoad = 0;
    uint32_t nativePreInit = 0;
    uint32_t nativeInit = 0;
    uint32_t nativeRender = 0;
    uint32_t nativeReDraw = 0;
    uint32_t nativeEvent = 0;
    uint32_t nativePause = 0;
    uint32_t nativeResume = 0;
    uint32_t nativeResumeClet = 0;
    uint32_t nativeDone = 0;
    uint32_t activeUserAgree = 0;
};

class Inotia3HleRuntime {
public:
    std::vector<uint8_t> libgameBytes;
    std::vector<uint8_t> assetsBin;
    HleManifest manifest;

    std::unique_ptr<ArmCpu> cpu;
    std::unique_ptr<LibcHle> libc;
    std::unique_ptr<Gles1Hle> gles;
    std::unique_ptr<JniHle> jni;
    LoadedElf elf;
    std::unique_ptr<Inotia3GameHooks> hooks;
    JniEntryPoints entries;
    uint64_t frameCount = 0;

    bool init(const HleRuntimeConfig& config, std::string* err = nullptr);
    void boot(int width = 480, int height = 320);

    void queueTouchEvent(const char* action, int x, int y, int pointerId = 0, int touchCount = 1);
    void queueKeyEvent(bool pressed, int32_t androidKeyCode);

    bool tickFrame(double dtMs = 33.333);
    double msUntilNextTimer() const;
    void pause();
    void resume();

    GameUiSnapshot readGameUiSnapshot() const { return hooks->readGameUiSnapshot(); }
    SafeBackResult triggerSafeBack();
    int toggleShortcutPage() { return hooks->toggleShortcutPage(); }

    bool saveStateToFile(const std::string& path) const;
    bool loadStateFromFile(const std::string& path);

private:
    struct TimerSlot {
        bool active = false;
        int32_t timerId = 0;
        double fireTimeMs = 0.0;
        double intervalMs = 0.0;
        double lossTimeMs = 0.0;
    };
    struct QueuedEvent {
        int32_t action = 0;
        uint32_t param1 = 0;
        uint32_t param2 = 0;
        int32_t count = 1;
    };

    std::array<TimerSlot, 32> timers_{};
    std::vector<QueuedEvent> queuedEvents_;
    bool bootCompleted_ = false;
    uint32_t pendingUserAgreeCb_ = 0;
    uint32_t pendingActiveUserCb_ = 0;
    double virtualTimeAccum_ = 0.0;
};

} // namespace inotia3
