#pragma once

#include <SDL_mixer.h>
#include <list>
#include <string>
#include <unordered_map>

namespace inotia3 {

/// SDL2_mixer audio wrapper wired to libgame.so SoundManager JNI callbacks (streaming BGM + cached SFX).
class AudioManager {
public:
    ~AudioManager();

    bool init(const std::string& resDir);
    void shutdown();
    void recoverAfterWake();

    void onSoundCreate(int id, const std::string& name, bool isStreaming);
    void onSoundPlay(int id, int repeat);
    void onSoundPause(int id);
    void onSoundResume(int id);
    void onSoundStop(int id);
    void onSoundDestroy(int id);
    void onSoundVolume(int vol);
    void onSoundSetVolume(int id, int vol);
    void onSoundStreamVolume(int vol, bool isStreaming);
    void onSoundStopAll(bool isStreaming);

    bool isAvailable() const { return available_; }

private:
    struct Slot {
        std::string name;
        bool isStreaming = false;
        bool isAmbience = false;
        int volume = 100;
        Mix_Music* music = nullptr;
        Mix_Chunk* chunk = nullptr;
        int channel = -1;
        uint32_t lastPlayMs = 0;
    };

    bool available_ = false;
    std::string resDir_;
    int volBgm_ = 100;
    int volEft_ = 100;
    int activeMusicSlotId_ = -1;
    int pendingMusicSlotId_ = -1;
    int pendingMusicRepeat_ = 1;
    uint32_t lastReopenAttemptMs_ = 0;
    int reopenAttempts_ = 0;
    int loadErrLogCount_ = 0;
    std::unordered_map<int, Slot> slots_;
    std::unordered_map<std::string, Mix_Chunk*> chunkCache_;
    std::list<std::string> chunkLru_;
    std::unordered_map<std::string, std::string> lowerFileIndex_;
    static constexpr size_t kMaxCachedChunks = 48;

    void touchChunkLru(const std::string& path);
    void evictChunkCacheIfNeeded();

    bool openMixerWithFallback(int maxRetries);
    void tryDeferredReopen();
    std::string resolveAudioPath(const std::string& name) const;
    int toMixVol(int vol0to100) const;
    static bool isChunkSlot(const Slot& s) { return !s.isStreaming || s.isAmbience; }
    static bool ownsChannel(const Slot& s) {
        return s.channel >= 0 && s.chunk && Mix_GetChunk(s.channel) == s.chunk;
    }
};

} // namespace inotia3
