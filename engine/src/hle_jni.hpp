#pragma once

#include "hle_arm_cpu.hpp"
#include "hle_gles1.hpp"
#include "hle_libc.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace inotia3 {

using XmlStringsMap = std::unordered_map<std::string, std::unordered_map<std::string, std::vector<std::string>>>;

struct HleManifest {
    uint32_t version = 1;
    uint32_t binSize = 0;
    uint32_t totalFiles = 0;
    uint32_t audioFiles = 0;
    std::unordered_map<std::string, AssetEntry> files;
    XmlStringsMap xmlStrings;
};

bool loadHleManifestJson(const std::string& jsonPath, HleManifest& out);

struct JniOptions {
    std::string language = "en";
    std::string userDir;
    std::string apkPath;
    std::string packageName = "com.com2us.inotia3.normal.freefull.google.global.android.common";
    const XmlStringsMap* xmlStrings = nullptr;

    std::function<void(int id, const std::string& name, bool isStreaming)> onSoundCreate;
    std::function<void(int id, int repeat)> onSoundPlay;
    std::function<void(int id)> onSoundPause;
    std::function<void(int id)> onSoundResume;
    std::function<void(int id)> onSoundStop;
    std::function<void(int id)> onSoundDestroy;
    std::function<void(int vol)> onSoundVolume;
    std::function<void(int id, int vol)> onSoundSetVolume;
    std::function<void(int vol, bool isStreaming)> onSoundStreamVolume;
    std::function<void(bool isStreaming)> onSoundStopAll;

    std::function<void(int timerId, int64_t fireTimeMs, int32_t intervalMs)> onSetTimer;
    std::function<void(int timerId)> onKillTimer;
    std::function<void(uint32_t userAgreeCbPtr, uint32_t activeUserCbPtr)> onActiveUserStart;
    std::function<void()> onFlush;
    std::function<void()> onExit;
    std::function<void(const std::string&)> onLog;
};

class JniHle {
public:
    std::string language;
    std::string userDir;
    std::string apkPath;
    std::string packageName;
    XmlStringsMap xmlStrings;
    JniOptions opts;

    uint32_t envPtr = 0;
    uint32_t javaVmPtr = 0;

    uint32_t preInitParamArrRef = 0;
    uint32_t sysTimeArrRef = 0;
    uint32_t appUpTimeArrRef = 0;
    uint32_t pixelArrRef = 0;
    uint32_t gyroArrRef = 0;
    uint32_t activityRef = 0;
    uint32_t rendererClassRef = 0;
    uint32_t soundMgrRef = 0;
    uint32_t activeUserRef = 0;
    uint32_t userAgreeMgrRef = 0;
    uint32_t mercuryRef = 0;
    uint32_t offerwallRef = 0;
    uint32_t inAppRef = 0;

    double virtualStartMs = 0.0;
    uint32_t userAgreeCbPtr = 0;
    uint32_t activeUserCbPtr = 0;

    JniHle(ArmCpu& cpu, LibcHle& libc, Gles1Hle& gles, const JniOptions& opts = {});

    void updateSystemClock();
    uint32_t allocString(const std::string& val, bool global = false);
    uint32_t allocInstance(const std::string& className, bool global = false);
    uint32_t allocArray(char elemType, uint32_t length, bool global = false);
    uint32_t allocByteArray(const uint8_t* bytes, size_t len);
    uint32_t allocByteArray(const std::string& s) {
        return allocByteArray(reinterpret_cast<const uint8_t*>(s.data()), s.size());
    }
    int measureLineWidth(const std::string& text, int fontSize) const;
    std::vector<uint8_t> serializeAudioState() const;
    bool deserializeAudioState(const uint8_t* data, size_t size);
    std::vector<uint8_t> serializeState() const;
    bool deserializeState(const uint8_t* data, size_t size);

private:
    struct JClassObj { std::string name; };
    struct JStringObj { std::string value; };
    struct JFdObj { int fd = -1; };
    struct JInstanceObj {
        std::string className;
        std::unordered_map<std::string, uint32_t> intFields;
    };
    struct JArrayObj {
        char elemType = 'B';
        uint32_t length = 0;
        uint32_t guestPtr = 0;
        uint32_t elemSize = 1;
    };
    using JObject = std::variant<JClassObj, JStringObj, JFdObj, JInstanceObj, JArrayObj>;

    struct MethodDef {
        uint32_t id = 0;
        std::string className;
        std::string name;
        std::string sig;
        bool isStatic = false;
    };

    struct FieldDef {
        uint32_t id = 0;
        std::string className;
        std::string name;
        std::string sig;
        bool isStatic = false;
    };

    struct SoundSlot {
        std::string name;
        bool isStreaming = false;
        int state = -1;
        int volume = 100;
    };

    ArmCpu& cpu_;
    LibcHle& libc_;
    Gles1Hle& gles_;

    uint32_t jniVtablePtr_ = 0;
    uint32_t vmVtablePtr_ = 0;

    std::unordered_map<uint32_t, JObject> objects_;
    uint32_t nextObjRef_ = 0x1000u;
    std::unordered_set<uint32_t> globalRefs_;
    std::vector<std::vector<uint32_t>> localFrames_;

    std::unordered_map<std::string, uint32_t> classCache_;
    std::unordered_map<uint32_t, MethodDef> methods_;
    uint32_t nextMethodId_ = 0x50000u;
    std::unordered_map<std::string, uint32_t> methodLookup_;

    std::unordered_map<uint32_t, FieldDef> fields_;
    uint32_t nextFieldId_ = 0x70000u;
    std::unordered_map<std::string, uint32_t> fieldLookup_;

    int nextSoundId_ = 1;
    std::unordered_map<int, SoundSlot> soundIds_;
    int curBgmId_ = -1;
    int curEftId_ = -1;
    int volBgm_ = 100;
    int volEft_ = 100;

    uint64_t lastRet64_ = 0;

    void trackLocal(uint32_t ref, bool global);
    uint32_t findOrCreateClass(const std::string& rawName);
    void registerJniTrap(int slot, const std::string& name, TrapHandler handler);
    void registerVmTrap(int slot, const std::string& name, TrapHandler handler);
    void installVmVtable();
    void installJniVtable();

    uint32_t getMethodId(uint32_t classRef, const std::string& name, const std::string& sig, bool isStatic);
    uint32_t getFieldId(uint32_t classRef, const std::string& name, const std::string& sig, bool isStatic);

    std::vector<int64_t> readJniArgs(ArmCpu& c, int style, const std::vector<std::string>& paramTypes);
    std::string getStringValue(uint32_t ref) const;
    std::string getByteArrayText(uint32_t ref) const;

    struct TextLayout {
        std::vector<std::string> lines;
        int width = 0;
        int height = 0;
        int lineHeight = 14;
    };
    TextLayout layoutTextInRect(const std::string& text, int fontSize, int rectWidth, int isBreak) const;
    void drawGlyphLine(uint32_t dst, int strideW, int maxH, const std::string& text,
                       int startX, int baseY, int scale);
    std::pair<int, int> renderSingleText(const std::string& text, int fontSize);
    std::pair<int, int> renderTextInRect(const std::string& text, int fontSize, int align, int rectW, int isBreak);

    void findCurSound(bool isStreaming);
    uint32_t invokeJavaMethod(uint32_t mid, uint32_t targetRef, const std::vector<int64_t>& args);
};

} // namespace inotia3
