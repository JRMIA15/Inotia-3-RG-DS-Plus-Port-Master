#include "audio_manager.hpp"

#include <SDL.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <iostream>

namespace inotia3 {

namespace {

std::string toLowerCopy(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

std::string normalizeAudioKey(const std::string& raw) {
    size_t slash = raw.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? raw : raw.substr(slash + 1);
    std::string low = toLowerCopy(base);
    if (low.size() >= 4 && low.compare(low.size() - 4, 4, ".jpg") == 0) {
        low.resize(low.size() - 4);
    }
    return low;
}

} // namespace

AudioManager::~AudioManager() {
    shutdown();
}

bool AudioManager::openMixerWithFallback(int maxRetries) {
    auto tryOpenFreq = [&](int freq) -> bool {
#if SDL_MIXER_VERSION_ATLEAST(2, 0, 2)
        return Mix_OpenAudioDevice(
            freq, MIX_DEFAULT_FORMAT, 2, 2048, nullptr,
            SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_CHANNELS_CHANGE) == 0;
#else
        return Mix_OpenAudio(freq, MIX_DEFAULT_FORMAT, 2, 2048) == 0;
#endif
    };

    if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0) {
        SDL_InitSubSystem(SDL_INIT_AUDIO);
    }
    Mix_Init(MIX_INIT_OGG);

    bool opened = false;
    for (int attempt = 0; attempt < maxRetries; ++attempt) {
        if (tryOpenFreq(44100)) {
            opened = true;
            break;
        }
        if (attempt + 1 < maxRetries) {
            SDL_Delay(120);
        }
    }
    if (!opened) {
        opened = tryOpenFreq(48000);
    }
    if (!opened) {
        const char* drivers[] = {"pipewire", "pulseaudio", "alsa", ""};
        for (const char* drv : drivers) {
            Mix_Quit();
            if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) != 0) {
                SDL_QuitSubSystem(SDL_INIT_AUDIO);
            }
            if (drv[0] != '\0') {
                SDL_SetHint(SDL_HINT_AUDIODRIVER, drv);
            } else {
                SDL_SetHint(SDL_HINT_AUDIODRIVER, "");
            }
            if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
                Mix_Init(MIX_INIT_OGG);
                if (tryOpenFreq(48000) || tryOpenFreq(44100)) {
                    opened = true;
                    break;
                }
            }
        }
    }
    if (!opened) {
        std::cerr << "[Audio] Open failed: " << Mix_GetError() << "\n";
        Mix_Quit();
        available_ = false;
        return false;
    }

    Mix_AllocateChannels(16);
    Mix_Resume(-1);
    Mix_ResumeMusic();
    Mix_Volume(-1, toMixVol(volEft_));
    Mix_VolumeMusic(toMixVol(volBgm_));
    available_ = true;

    int freq = 0, ch = 0;
    uint16_t fmt = 0;
    Mix_QuerySpec(&freq, &fmt, &ch);
    const char* drv = SDL_GetCurrentAudioDriver();
    std::cout << "[Audio] Ready driver=" << (drv ? drv : "unknown")
              << " freq=" << freq << " ch=" << ch << "\n";
    return true;
}

void AudioManager::tryDeferredReopen() {
    if (available_ || reopenAttempts_ >= 10) return;
    uint32_t now = SDL_GetTicks();
    if (lastReopenAttemptMs_ != 0 && (now - lastReopenAttemptMs_) < 2000u) return;
    lastReopenAttemptMs_ = now;
    reopenAttempts_++;
    openMixerWithFallback(1);
}

void AudioManager::recoverAfterWake() {
    if (!available_) {
        tryDeferredReopen();
    }
    if (!available_) return;
    Mix_Resume(-1);
    Mix_ResumeMusic();
    Mix_VolumeMusic(toMixVol(volBgm_));
    if (pendingMusicSlotId_ >= 0 && !Mix_PlayingMusic()) {
        onSoundPlay(pendingMusicSlotId_, pendingMusicRepeat_);
    }
}

bool AudioManager::init(const std::string& resDir) {
    resDir_ = resDir;
    lowerFileIndex_.clear();
    reopenAttempts_ = 0;
    lastReopenAttemptMs_ = 0;
    pendingMusicSlotId_ = -1;
    pendingMusicRepeat_ = 1;
    loadErrLogCount_ = 0;
    if (!resDir_.empty()) {
        std::error_code ec;
        auto endsWith = [](const std::string& s, const char* suf) {
            size_t n = std::strlen(suf);
            return s.size() >= n && s.compare(s.size() - n, n, suf) == 0;
        };
        for (const auto& entry : std::filesystem::directory_iterator(resDir_, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            std::string low = toLowerCopy(entry.path().filename().string());
            if (endsWith(low, ".ogg.jpg") || endsWith(low, ".ogg") ||
                endsWith(low, ".wav.jpg") || endsWith(low, ".wav")) {
                lowerFileIndex_.emplace(std::move(low), entry.path().string());
            }
        }
    }

    return openMixerWithFallback(5);
}

void AudioManager::shutdown() {
    if (available_) {
        Mix_HaltMusic();
        Mix_HaltChannel(-1);
    }
    activeMusicSlotId_ = -1;
    for (auto& kv : slots_) {
        if (kv.second.music) {
            Mix_FreeMusic(kv.second.music);
            kv.second.music = nullptr;
        }
    }
    slots_.clear();
    for (auto& kv : chunkCache_) {
        if (kv.second) Mix_FreeChunk(kv.second);
    }
    chunkCache_.clear();
    chunkLru_.clear();
    lowerFileIndex_.clear();

    if (available_) {
        Mix_CloseAudio();
        Mix_Quit();
        available_ = false;
    }
}

std::string AudioManager::resolveAudioPath(const std::string& name) const {
    if (name.empty() || resDir_.empty()) return {};
    std::string low = normalizeAudioKey(name);
    if (low.empty()) return {};

    const std::string candidates[] = {
        low + ".jpg",
        low,
        low + ".ogg.jpg",
        low + ".ogg",
        low + ".wav.jpg",
        low + ".wav",
    };

    if (!lowerFileIndex_.empty()) {
        for (const auto& cand : candidates) {
            auto it = lowerFileIndex_.find(cand);
            if (it != lowerFileIndex_.end()) return it->second;
        }
    }

    std::error_code ec;
    std::filesystem::path base(resDir_);
    for (const auto& cand : candidates) {
        auto p = base / cand;
        if (std::filesystem::exists(p, ec)) return p.string();
    }
    return {};
}

int AudioManager::toMixVol(int vol0to100) const {
    int clamped = std::clamp(vol0to100, 0, 100);
    return (clamped * MIX_MAX_VOLUME) / 100;
}

void AudioManager::onSoundCreate(int id, const std::string& name, bool isStreaming) {
    auto existing = slots_.find(id);
    if (existing != slots_.end()) {
        if (available_) {
            if (!isChunkSlot(existing->second) && existing->second.music) {
                if (activeMusicSlotId_ == id) {
                    Mix_HaltMusic();
                    activeMusicSlotId_ = -1;
                }
                Mix_FreeMusic(existing->second.music);
                existing->second.music = nullptr;
            } else if (isChunkSlot(existing->second) && ownsChannel(existing->second)) {
                Mix_HaltChannel(existing->second.channel);
            }
        } else if (existing->second.music) {
            Mix_FreeMusic(existing->second.music);
            existing->second.music = nullptr;
        }
        slots_.erase(existing);
    }

    std::string cleanLow = normalizeAudioKey(name);
    Slot s;
    s.name = name;
    s.isStreaming = isStreaming;
    s.isAmbience = (cleanLow.rfind("ambience_", 0) == 0);
    s.volume = isStreaming ? volBgm_ : volEft_;
    slots_[id] = s;
}

void AudioManager::touchChunkLru(const std::string& path) {
    chunkLru_.remove(path);
    chunkLru_.push_front(path);
}

void AudioManager::evictChunkCacheIfNeeded() {
    size_t attempts = chunkLru_.size();
    while (chunkCache_.size() >= kMaxCachedChunks && !chunkLru_.empty() && attempts-- > 0) {
        const std::string victim = chunkLru_.back();
        chunkLru_.pop_back();
        auto cit = chunkCache_.find(victim);
        if (cit == chunkCache_.end()) continue;
        Mix_Chunk* chPtr = cit->second;
        bool inUse = false;
        if (available_ && chPtr) {
            for (int c = 0; c < 16; ++c) {
                if (Mix_Playing(c) && Mix_GetChunk(c) == chPtr) {
                    inUse = true;
                    break;
                }
            }
        }
        if (inUse) {
            chunkLru_.push_front(victim);
            continue;
        }
        for (auto& kv : slots_) {
            if (kv.second.chunk == chPtr) {
                kv.second.chunk = nullptr;
                kv.second.channel = -1;
            }
        }
        if (chPtr) Mix_FreeChunk(chPtr);
        chunkCache_.erase(cit);
    }
}

void AudioManager::onSoundPlay(int id, int repeat) {
    auto it = slots_.find(id);
    if (it == slots_.end()) return;
    Slot& s = it->second;
    if (!isChunkSlot(s)) {
        pendingMusicSlotId_ = id;
        pendingMusicRepeat_ = repeat;
    }
    if (!available_) {
        tryDeferredReopen();
        if (!available_) return;
    }
    std::string path = resolveAudioPath(s.name);
    if (path.empty()) return;

    if (!isChunkSlot(s)) {
        if (activeMusicSlotId_ == id && Mix_PlayingMusic()) {
            Mix_VolumeMusic(toMixVol(s.volume));
            if (Mix_PausedMusic()) Mix_ResumeMusic();
            return;
        }
        if (activeMusicSlotId_ >= 0 && activeMusicSlotId_ != id) {
            Mix_HaltMusic();
            activeMusicSlotId_ = -1;
        }
        for (auto& kv : slots_) {
            if (kv.first != id && !isChunkSlot(kv.second) && kv.second.music) {
                Mix_FreeMusic(kv.second.music);
                kv.second.music = nullptr;
            }
        }
        if (!s.music) {
            s.music = Mix_LoadMUS(path.c_str());
            if (!s.music && loadErrLogCount_ < 5) {
                loadErrLogCount_++;
                std::cerr << "[Audio] Mix_LoadMUS failed for " << path << ": " << Mix_GetError() << "\n";
            }
        }
        if (s.music) {
            Mix_VolumeMusic(toMixVol(s.volume));
            int loops = (repeat != 0) ? -1 : 1;
            if (Mix_PlayMusic(s.music, loops) == 0) {
                activeMusicSlotId_ = id;
            } else if (loadErrLogCount_ < 5) {
                loadErrLogCount_++;
                std::cerr << "[Audio] Mix_PlayMusic failed for " << path << ": " << Mix_GetError() << "\n";
            }
        }
    } else {
        if (!s.chunk) {
            auto cit = chunkCache_.find(path);
            if (cit != chunkCache_.end()) {
                s.chunk = cit->second;
                touchChunkLru(path);
            } else {
                evictChunkCacheIfNeeded();
                s.chunk = Mix_LoadWAV(path.c_str());
                if (s.chunk) {
                    Mix_VolumeChunk(s.chunk, MIX_MAX_VOLUME);
                    chunkCache_[path] = s.chunk;
                    chunkLru_.push_front(path);
                } else if (loadErrLogCount_ < 5) {
                    loadErrLogCount_++;
                    std::cerr << "[Audio] Mix_LoadWAV failed for " << path << ": " << Mix_GetError() << "\n";
                }
            }
        }
        if (s.chunk) {
            if (s.isAmbience) {
                if (ownsChannel(s) && Mix_Playing(s.channel)) {
                    Mix_Volume(s.channel, toMixVol(s.volume));
                    return;
                }
            } else if (repeat == 0) {
                uint32_t nowMs = SDL_GetTicks();
                if (s.lastPlayMs != 0u && (nowMs - s.lastPlayMs) < 35u) {
                    return;
                }
                s.lastPlayMs = nowMs;
            }
            int loops = (repeat != 0) ? -1 : 0;
            int ch = Mix_PlayChannel(-1, s.chunk, loops);
            if (ch >= 0) {
                Mix_Volume(ch, toMixVol(s.volume));
                s.channel = ch;
            }
        }
    }
}

void AudioManager::onSoundPause(int id) {
    if (!available_) return;
    auto it = slots_.find(id);
    if (it == slots_.end()) return;
    if (!isChunkSlot(it->second)) {
        if (activeMusicSlotId_ == id) Mix_PauseMusic();
    } else if (ownsChannel(it->second)) {
        Mix_Pause(it->second.channel);
    }
}

void AudioManager::onSoundResume(int id) {
    if (!available_) return;
    auto it = slots_.find(id);
    if (it == slots_.end()) return;
    if (!isChunkSlot(it->second)) {
        if (activeMusicSlotId_ == id) Mix_ResumeMusic();
    } else if (ownsChannel(it->second)) {
        Mix_Resume(it->second.channel);
    }
}

void AudioManager::onSoundStop(int id) {
    if (pendingMusicSlotId_ == id) pendingMusicSlotId_ = -1;
    if (!available_) return;
    auto it = slots_.find(id);
    if (it == slots_.end()) return;
    if (!isChunkSlot(it->second)) {
        if (activeMusicSlotId_ == id) {
            Mix_HaltMusic();
            activeMusicSlotId_ = -1;
        }
    } else if (ownsChannel(it->second)) {
        Mix_HaltChannel(it->second.channel);
        it->second.channel = -1;
    }
}

void AudioManager::onSoundDestroy(int id) {
    if (pendingMusicSlotId_ == id) pendingMusicSlotId_ = -1;
    auto it = slots_.find(id);
    if (it == slots_.end()) return;
    if (available_) {
        if (!isChunkSlot(it->second) && it->second.music) {
            if (activeMusicSlotId_ == id) {
                Mix_HaltMusic();
                activeMusicSlotId_ = -1;
            }
            Mix_FreeMusic(it->second.music);
        } else if (isChunkSlot(it->second) && ownsChannel(it->second)) {
            Mix_HaltChannel(it->second.channel);
        }
    } else if (it->second.music) {
        Mix_FreeMusic(it->second.music);
    }
    slots_.erase(it);
}

void AudioManager::onSoundVolume(int vol) {
    int clamped = std::clamp(vol, 0, 100);
    volBgm_ = clamped;
    volEft_ = clamped;
    if (!available_) return;
    Mix_VolumeMusic(toMixVol(volBgm_));
    for (auto& kv : slots_) {
        kv.second.volume = clamped;
        if (isChunkSlot(kv.second) && ownsChannel(kv.second)) {
            Mix_Volume(kv.second.channel, toMixVol(clamped));
        }
    }
}

void AudioManager::onSoundSetVolume(int id, int vol) {
    auto it = slots_.find(id);
    if (it == slots_.end()) return;
    it->second.volume = std::clamp(vol, 0, 100);
    if (!available_) return;
    if (!isChunkSlot(it->second)) {
        if (activeMusicSlotId_ == id) Mix_VolumeMusic(toMixVol(it->second.volume));
    } else if (ownsChannel(it->second)) {
        Mix_Volume(it->second.channel, toMixVol(it->second.volume));
    }
}

void AudioManager::onSoundStreamVolume(int vol, bool isStreaming) {
    int clamped = std::clamp(vol, 0, 100);
    if (isStreaming) volBgm_ = clamped;
    else volEft_ = clamped;
    for (auto& kv : slots_) {
        if (kv.second.isStreaming == isStreaming) {
            kv.second.volume = clamped;
            if (available_ && isChunkSlot(kv.second) && ownsChannel(kv.second)) {
                Mix_Volume(kv.second.channel, toMixVol(clamped));
            }
        }
    }
    if (available_ && isStreaming) {
        Mix_VolumeMusic(toMixVol(clamped));
    }
}

void AudioManager::onSoundStopAll(bool isStreaming) {
    if (isStreaming) pendingMusicSlotId_ = -1;
    if (!available_) return;
    if (isStreaming) {
        Mix_HaltMusic();
        activeMusicSlotId_ = -1;
    } else {
        Mix_HaltChannel(-1);
    }
    for (auto& kv : slots_) {
        if (kv.second.isStreaming == isStreaming && isChunkSlot(kv.second)) {
            if (ownsChannel(kv.second)) Mix_HaltChannel(kv.second.channel);
            kv.second.channel = -1;
        }
    }
}

} // namespace inotia3
