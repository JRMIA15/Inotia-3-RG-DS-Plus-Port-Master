#include "asset_formats.hpp"
#include "audio_manager.hpp"
#include "bitmap_text.hpp"
#include "dual_screen.hpp"
#include "game_database.hpp"
#include "hle_runtime.hpp"
#include "hud_bottom.hpp"
#include "input_rgds.hpp"
#include "party_system.hpp"
#include "tile_renderer.hpp"
#include "ui_assets.hpp"

#include <SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

std::string resolveDir(int argc, char** argv, int argIdx, const char* envName, const char* fallback) {
    if (argc > argIdx && argv[argIdx] && argv[argIdx][0] != '\0') return argv[argIdx];
    const char* envVal = std::getenv(envName);
    if (envVal && envVal[0] != '\0') return envVal;
    return fallback;
}

inotia3::ButtonSkillBindings loadBindings(const std::string& path) {
    inotia3::ButtonSkillBindings b;
    std::ifstream ifs(path);
    std::string line;
    while (std::getline(ifs, line)) {
        if (line.rfind("X=", 0) == 0) b.slotForX = std::clamp(std::atoi(line.c_str() + 2), 0, 5);
        else if (line.rfind("Y=", 0) == 0) b.slotForY = std::clamp(std::atoi(line.c_str() + 2), 0, 5);
        else if (line.rfind("L1=", 0) == 0) b.slotForR2 = std::clamp(std::atoi(line.c_str() + 3), 0, 5);
        else if (line.rfind("R2=", 0) == 0) b.slotForR2 = std::clamp(std::atoi(line.c_str() + 3), 0, 5);
    }
    return b;
}

void saveBindings(const std::string& path, const inotia3::ButtonSkillBindings& b) {
    std::error_code ec;
    auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    std::ofstream ofs(path, std::ios::trunc);
    if (ofs) {
        ofs << "X=" << b.slotForX << "\nY=" << b.slotForY << "\nL1=" << b.slotForR2 << "\n";
    }
}

class MenuCursorHelper {
public:
    bool sync(bool active, const std::vector<inotia3::UiControlWidget>& widgets, uint64_t screenKey = 0) {
        bool changed = (active != active_);
        bool screenChanged = (screenKey != lastScreenKey_);
        active_ = active;
        lastScreenKey_ = screenKey;
        widgets_ = widgets;
        if (!active_) {
            currentIndex_ = -1;
            engaged_ = false;
            hasCur_ = false;
            return changed;
        }
        if (screenChanged) {
            currentIndex_ = -1;
            hasCur_ = false;
            changed = true;
        }
        bool foundCur = false;
        for (const auto& w : widgets_) {
            if (w.index == currentIndex_ && w.clickable) { foundCur = true; break; }
        }
        if (!foundCur) {
            currentIndex_ = -1;
            for (const auto& w : widgets_) {
                if (w.clickable) { currentIndex_ = w.index; break; }
            }
            changed = true;
        }
        return changed;
    }

    static bool isFullscreenWidget(const inotia3::UiControlWidget& w) {
        return w.width >= 300 && w.height >= 180;
    }

    bool isFocusedFullscreen() const {
        if (!active_ || currentIndex_ < 0) return false;
        for (const auto& w : widgets_) {
            if (w.index == currentIndex_ && w.clickable) {
                return isFullscreenWidget(w);
            }
        }
        return false;
    }

    void suppressForTouch() { engaged_ = false; hasCur_ = false; }

    void engageDefault() {
        if (!active_ || engaged_ || currentIndex_ < 0) return;
        engaged_ = true;
    }

    void updateAnim(float dt) {
        if (!active_ || !engaged_ || currentIndex_ < 0) return;
        if (isFocusedFullscreen()) {
            hasCur_ = false;
            return;
        }
        for (const auto& w : widgets_) {
            if (w.index == currentIndex_ && w.clickable) {
                float tw = static_cast<float>(w.width > 0 ? w.width : 40);
                float th = static_cast<float>(w.height > 0 ? w.height : 40);
                float tx = static_cast<float>(w.centerX);
                float ty = static_cast<float>(w.centerY);
                if (!hasCur_) {
                    curX_ = tx; curY_ = ty; curW_ = tw; curH_ = th;
                    hasCur_ = true;
                } else {
                    float t = 1.0f - std::exp(-22.0f * std::clamp(dt, 0.001f, 0.05f));
                    curX_ += (tx - curX_) * t;
                    curY_ += (ty - curY_) * t;
                    curW_ += (tw - curW_) * t;
                    curH_ += (th - curH_) * t;
                }
                return;
            }
        }
    }

    bool isAnimating() const {
        if (!active_ || !engaged_ || !hasCur_ || currentIndex_ < 0) return false;
        for (const auto& w : widgets_) {
            if (w.index == currentIndex_ && w.clickable) {
                float tw = static_cast<float>(w.width > 0 ? w.width : 40);
                float th = static_cast<float>(w.height > 0 ? w.height : 40);
                return std::abs(w.centerX - curX_) > 0.5f || std::abs(w.centerY - curY_) > 0.5f ||
                       std::abs(tw - curW_) > 0.5f || std::abs(th - curH_) > 0.5f;
            }
        }
        return false;
    }

    bool move(int dx, int dy) {
        if (!active_ || widgets_.empty() || (dx == 0 && dy == 0)) return false;
        engaged_ = true;
        const inotia3::UiControlWidget* cur = nullptr;
        for (const auto& w : widgets_) {
            if (w.index == currentIndex_ && w.clickable) { cur = &w; break; }
        }
        if (!cur) {
            for (const auto& w : widgets_) {
                if (w.clickable) { currentIndex_ = w.index; return true; }
            }
            return false;
        }

        int bestIdx = -1;
        double bestScore = std::numeric_limits<double>::infinity();
        for (const auto& cand : widgets_) {
            if (cand.index == currentIndex_ || !cand.clickable) continue;
            double cdx = static_cast<double>(cand.centerX - cur->centerX);
            double cdy = static_cast<double>(cand.centerY - cur->centerY);
            double primary = 0.0, secondary = 0.0;
            if (std::abs(dy) >= std::abs(dx)) {
                if (dy < 0) { if (cdy >= 0) continue; primary = -cdy; secondary = cdx; }
                else        { if (cdy <= 0) continue; primary = cdy;  secondary = cdx; }
            } else {
                if (dx < 0) { if (cdx >= 0) continue; primary = -cdx; secondary = cdy; }
                else        { if (cdx <= 0) continue; primary = cdx;  secondary = cdy; }
            }
            double score = primary + std::abs(secondary) * 2.0;
            if (score < bestScore) {
                bestScore = score;
                bestIdx = cand.index;
            }
        }
        if (bestIdx >= 0) currentIndex_ = bestIdx;
        return true;
    }

    bool focusedCenter(int& outX, int& outY) const {
        if (!active_) return false;
        for (const auto& w : widgets_) {
            if (w.index == currentIndex_ && w.clickable) {
                outX = w.centerX;
                outY = w.centerY;
                return true;
            }
        }
        return false;
    }

    int focusedNpcTaskRow() const {
        if (!active_) return -1;
        for (const auto& w : widgets_) {
            if (w.index == currentIndex_ && w.clickable) {
                return w.npcTaskRow;
            }
        }
        return -1;
    }

    bool isVisible() const { return active_ && engaged_ && currentIndex_ >= 0 && !isFocusedFullscreen(); }

    bool getFocusOverlay(float& outCx, float& outCy, float& outBw, float& outBh) const {
        if (!isVisible()) return false;
        if (hasCur_) {
            outCx = curX_; outCy = curY_; outBw = curW_; outBh = curH_;
            return true;
        }
        for (const auto& w : widgets_) {
            if (w.index == currentIndex_ && w.clickable) {
                outCx = static_cast<float>(w.centerX);
                outCy = static_cast<float>(w.centerY);
                outBw = static_cast<float>(w.width > 0 ? w.width : 40);
                outBh = static_cast<float>(w.height > 0 ? w.height : 40);
                return true;
            }
        }
        return false;
    }

    void renderFocusBox(SDL_Renderer* ren, uint32_t nowMs) const {
        (void)nowMs;
        if (!ren || !active_ || !engaged_ || currentIndex_ < 0 || isFocusedFullscreen()) return;
        float cx = 0.0f, cy = 0.0f, bw = 40.0f, bh = 40.0f;
        bool found = false;
        if (hasCur_) {
            cx = curX_; cy = curY_; bw = curW_; bh = curH_; found = true;
        } else {
            for (const auto& w : widgets_) {
                if (w.index == currentIndex_ && w.clickable) {
                    cx = static_cast<float>(w.centerX);
                    cy = static_cast<float>(w.centerY);
                    bw = static_cast<float>(w.width > 0 ? w.width : 40);
                    bh = static_cast<float>(w.height > 0 ? w.height : 40);
                    found = true;
                    break;
                }
            }
        }
        if (!found) return;

        int rx = static_cast<int>(std::lround(cx - bw * 0.5f)) - 2;
        int ry = static_cast<int>(std::lround(cy - bh * 0.5f)) - 2;
        int rw = static_cast<int>(std::lround(bw)) + 4;
        int rh = static_cast<int>(std::lround(bh)) + 4;
        int arm = std::min(8, std::min(rw, rh) / 3);
        if (arm < 3) arm = 3;

        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

        // 1px dark contrast outline around corner L-brackets (#120D0A) — zero translucent fill wash
        SDL_SetRenderDrawColor(ren, 18, 13, 10, 225);
        SDL_Rect o1{rx - 1, ry - 1, arm + 2, 3}; SDL_RenderFillRect(ren, &o1);
        SDL_Rect o2{rx - 1, ry - 1, 3, arm + 2}; SDL_RenderFillRect(ren, &o2);
        SDL_Rect o3{rx + rw - arm - 1, ry - 1, arm + 2, 3}; SDL_RenderFillRect(ren, &o3);
        SDL_Rect o4{rx + rw - 2, ry - 1, 3, arm + 2}; SDL_RenderFillRect(ren, &o4);
        SDL_Rect o5{rx - 1, ry + rh - 2, arm + 2, 3}; SDL_RenderFillRect(ren, &o5);
        SDL_Rect o6{rx - 1, ry + rh - arm - 1, 3, arm + 2}; SDL_RenderFillRect(ren, &o6);
        SDL_Rect o7{rx + rw - arm - 1, ry + rh - 2, arm + 2, 3}; SDL_RenderFillRect(ren, &o7);
        SDL_Rect o8{rx + rw - 2, ry + rh - arm - 1, 3, arm + 2}; SDL_RenderFillRect(ren, &o8);

        // Crisp Carnia burnished gold L-brackets (#D6A23E) + bright corner studs (#FFE488)
        SDL_SetRenderDrawColor(ren, 214, 162, 62, 255);
        SDL_Rect b1{rx, ry, arm, 2}; SDL_RenderFillRect(ren, &b1);
        SDL_Rect b2{rx, ry, 2, arm}; SDL_RenderFillRect(ren, &b2);
        SDL_Rect b3{rx + rw - arm, ry, arm, 2}; SDL_RenderFillRect(ren, &b3);
        SDL_Rect b4{rx + rw - 2, ry, 2, arm}; SDL_RenderFillRect(ren, &b4);
        SDL_Rect b5{rx, ry + rh - 2, arm, 2}; SDL_RenderFillRect(ren, &b5);
        SDL_Rect b6{rx, ry + rh - arm, 2, arm}; SDL_RenderFillRect(ren, &b6);
        SDL_Rect b7{rx + rw - arm, ry + rh - 2, arm, 2}; SDL_RenderFillRect(ren, &b7);
        SDL_Rect b8{rx + rw - 2, ry + rh - arm, 2, arm}; SDL_RenderFillRect(ren, &b8);

        SDL_SetRenderDrawColor(ren, 255, 228, 136, 255);
        SDL_Rect s1{rx, ry, 2, 2}; SDL_RenderFillRect(ren, &s1);
        SDL_Rect s2{rx + rw - 2, ry, 2, 2}; SDL_RenderFillRect(ren, &s2);
        SDL_Rect s3{rx, ry + rh - 2, 2, 2}; SDL_RenderFillRect(ren, &s3);
        SDL_Rect s4{rx + rw - 2, ry + rh - 2, 2, 2}; SDL_RenderFillRect(ren, &s4);

        // Pixel-art JRPG pointer arrow on the side of the focused control
        const int py = ry + rh / 2;
        if (rx >= 9) {
            const int px = rx - 6;
            SDL_SetRenderDrawColor(ren, 18, 13, 10, 235);
            SDL_Rect ab{px - 1, py - 4, 2, 9}; SDL_RenderFillRect(ren, &ab);
            SDL_Rect am{px + 1, py - 3, 2, 7}; SDL_RenderFillRect(ren, &am);
            SDL_Rect at{px + 3, py - 1, 2, 3}; SDL_RenderFillRect(ren, &at);
            SDL_SetRenderDrawColor(ren, 255, 228, 136, 255);
            SDL_Rect fb{px, py - 3, 1, 7}; SDL_RenderFillRect(ren, &fb);
            SDL_Rect fm{px + 1, py - 2, 1, 5}; SDL_RenderFillRect(ren, &fm);
            SDL_Rect ft{px + 2, py - 1, 1, 3}; SDL_RenderFillRect(ren, &ft);
            SDL_Rect fp{px + 3, py, 1, 1}; SDL_RenderFillRect(ren, &fp);
        } else if (rx + rw <= 470) {
            const int px = rx + rw + 5;
            SDL_SetRenderDrawColor(ren, 18, 13, 10, 235);
            SDL_Rect ab{px - 1, py - 4, 2, 9}; SDL_RenderFillRect(ren, &ab);
            SDL_Rect am{px - 3, py - 3, 2, 7}; SDL_RenderFillRect(ren, &am);
            SDL_Rect at{px - 5, py - 1, 2, 3}; SDL_RenderFillRect(ren, &at);
            SDL_SetRenderDrawColor(ren, 255, 228, 136, 255);
            SDL_Rect fb{px, py - 3, 1, 7}; SDL_RenderFillRect(ren, &fb);
            SDL_Rect fm{px - 1, py - 2, 1, 5}; SDL_RenderFillRect(ren, &fm);
            SDL_Rect ft{px - 2, py - 1, 1, 3}; SDL_RenderFillRect(ren, &ft);
            SDL_Rect fp{px - 3, py, 1, 1}; SDL_RenderFillRect(ren, &fp);
        }
    }

private:
    bool active_ = false;
    bool engaged_ = false;
    bool hasCur_ = false;
    uint64_t lastScreenKey_ = 0;
    float curX_ = 0.0f, curY_ = 0.0f, curW_ = 40.0f, curH_ = 40.0f;
    int currentIndex_ = -1;
    std::vector<inotia3::UiControlWidget> widgets_;
};

std::string saveSlotPath(const std::string& saveDir, int slot) {
    return (std::filesystem::path(saveDir) / ("state" + std::to_string(std::clamp(slot, 0, 3)) + ".sav")).string();
}

static volatile std::sig_atomic_t g_sigQuit = 0;

void handleQuitSignal(int) {
    g_sigQuit = 1;
}

void refreshSaveSlots(const std::string& saveDir, std::array<bool, 4>& out) {
    std::error_code ec;
    for (int i = 0; i < 4; ++i) {
        out[static_cast<size_t>(i)] = std::filesystem::exists(saveSlotPath(saveDir, i), ec);
    }
}

uint64_t computeBottomHudHash(const inotia3::LivePartyState& p,
                              const inotia3::GameUiSnapshot& ui,
                              const inotia3::ButtonSkillBindings& b,
                              inotia3::BottomScreenMode mode,
                              int ffSpeed,
                              int activeSaveSlot,
                              const std::array<bool, 4>& slotExists,
                              const std::string& toast,
                              bool bindMode,
                              int bindTarget,
                              int selSkill,
                              bool inPauseMenu,
                              bool screensSwapped,
                              int pressedId,
                              int delConfirmSlot,
                              bool critBlinkOn,
                              int minimapScale) {
    uint64_t h = 14695981039346656037ULL;
    auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ULL; };
    mix(static_cast<uint64_t>(mode));
    mix(static_cast<uint64_t>(ffSpeed));
    mix(static_cast<uint64_t>(activeSaveSlot));
    mix(static_cast<uint64_t>(ui.gameState));
    mix(static_cast<uint64_t>(ui.popupActive));
    mix(static_cast<uint64_t>(ui.inSkillEquip));
    mix(static_cast<uint64_t>(inPauseMenu));
    mix(static_cast<uint64_t>(screensSwapped));
    mix(static_cast<uint64_t>(bindMode));
    mix(static_cast<uint64_t>(bindTarget));
    mix(static_cast<uint64_t>(selSkill));
    mix(static_cast<uint64_t>(pressedId));
    mix(static_cast<uint64_t>(delConfirmSlot));
    mix(critBlinkOn ? 1ULL : 0ULL);
    mix(static_cast<uint64_t>(b.slotForX | (b.slotForY << 4) | (b.slotForR2 << 8)));
    for (bool ex : slotExists) mix(ex ? 1ULL : 0ULL);
    for (unsigned char c : toast) mix(c);

    if (mode == inotia3::BottomScreenMode::CommandDeck) {
        mix(static_cast<uint64_t>(p.partySize));
        mix(static_cast<uint64_t>(p.activeIndex));
        mix(static_cast<uint64_t>(p.mapId));
        mix(static_cast<uint64_t>((p.camX * minimapScale) / 16));
        mix(static_cast<uint64_t>((p.camY * minimapScale) / 16));
        mix(static_cast<uint64_t>(p.shortcutPage));
        for (const auto& m : p.members) {
            mix(m.present ? 1ULL : 0ULL);
            if (!m.present) continue;
            mix(static_cast<uint64_t>(m.hp));
            mix(static_cast<uint64_t>(m.maxHp));
            mix(static_cast<uint64_t>(m.mp));
            mix(static_cast<uint64_t>(m.maxMp));
            mix(static_cast<uint64_t>(m.level));
            mix(static_cast<uint64_t>(m.exp));
            mix(static_cast<uint64_t>(m.nextExp));
            mix(static_cast<uint64_t>(m.expPercent));
            mix(static_cast<uint64_t>(m.worldX / 16));
            mix(static_cast<uint64_t>(m.worldY / 16));
        }
        for (const auto& sl : p.slots) {
            mix(static_cast<uint64_t>(sl.occupied) | (static_cast<uint64_t>(sl.kind) << 1) |
                (static_cast<uint64_t>(sl.itemOrActId) << 4) |
                (static_cast<uint64_t>(sl.lowMp ? 1 : 0) << 20) |
                (static_cast<uint64_t>(sl.disabled ? 1 : 0) << 21) |
                (static_cast<uint64_t>(static_cast<int>(sl.cooldownRemainingSec * 10.0f)) << 22));
            mix(static_cast<uint64_t>(sl.itemCount + 1));
        }
    } else if (mode == inotia3::BottomScreenMode::MenuDeck && inPauseMenu) {
        mix(static_cast<uint64_t>(p.menuCharIndex));
        mix(static_cast<uint64_t>(p.shortcutPage));
        for (const auto& sl : p.slots) {
            mix(static_cast<uint64_t>(sl.occupied) | (static_cast<uint64_t>(sl.kind) << 1) |
                (static_cast<uint64_t>(sl.itemOrActId) << 4));
            mix(static_cast<uint64_t>(sl.itemCount + 1));
        }
        for (const auto& ls : p.learnedSkills) {
            mix(static_cast<uint64_t>(ls.learned) | (static_cast<uint64_t>(ls.actId) << 1) |
                (static_cast<uint64_t>(ls.level) << 17));
        }
    }
    return h;
}

} // namespace

int main(int argc, char** argv) {
    using namespace inotia3;
    std::signal(SIGTERM, handleQuitSignal);
    std::signal(SIGINT, handleQuitSignal);

    const std::string resDir = resolveDir(argc, argv, 1, "INOTIA3_RES_DIR", "./game_res");
    const std::string hleDir = resolveDir(argc, argv, 2, "INOTIA3_HLE_DIR", "./hle");
    const std::string saveDir = resolveDir(argc, argv, 3, "INOTIA3_SAVE_DIR", "./saves");

    DualScreen screen;
    if (!screen.init("Inotia 3: Children of Carnia - RG DS Plus")) {
        std::cerr << "SDL initialization failed: " << SDL_GetError() << "\n";
        return 1;
    }

    AudioManager audio;
    audio.init(resDir);

    GameDatabase db;
    if (!db.load(resDir)) {
        std::cerr << "Warning: failed to load game.dat.jpg from " << resDir << "\n";
    }

    TileRenderer tileRenderer;

    Inotia3HleRuntime hle;
    HleRuntimeConfig cfg;
    cfg.hleDir = hleDir;
    cfg.saveDir = saveDir;
    cfg.width = DualScreen::kGameW;
    cfg.height = DualScreen::kGameH;
    cfg.hookOptions.nativeLayoutPreset = NativeLayoutPreset::RgdsClean;
    cfg.hookOptions.nativeHudVisibility = NativeHudVisibility::HideAll;
    cfg.hookOptions.targetLogicFps = 0; // Native ~66ms (~15 FPS) 1x timer speed; user controls 1x/2x/3x FF!
    cfg.jniOptions.onSoundCreate = [&](int id, const std::string& nm, bool st) { audio.onSoundCreate(id, nm, st); };
    cfg.jniOptions.onSoundPlay = [&](int id, int rep) { audio.onSoundPlay(id, rep); };
    cfg.jniOptions.onSoundPause = [&](int id) { audio.onSoundPause(id); };
    cfg.jniOptions.onSoundResume = [&](int id) { audio.onSoundResume(id); };
    cfg.jniOptions.onSoundStop = [&](int id) { audio.onSoundStop(id); };
    cfg.jniOptions.onSoundDestroy = [&](int id) { audio.onSoundDestroy(id); };
    cfg.jniOptions.onSoundVolume = [&](int v) { audio.onSoundVolume(v); };
    cfg.jniOptions.onSoundSetVolume = [&](int id, int v) { audio.onSoundSetVolume(id, v); };
    cfg.jniOptions.onSoundStreamVolume = [&](int v, bool st) { audio.onSoundStreamVolume(v, st); };
    cfg.jniOptions.onSoundStopAll = [&](bool st) { audio.onSoundStopAll(st); };
    cfg.onLog = [](const std::string& msg) { std::cout << msg << "\n"; };

    std::string err;
    if (!hle.init(cfg, &err)) {
        std::cerr << "HLE init failed: " << err << "\n";
        tileRenderer.shutdown();
        audio.shutdown();
        screen.shutdown();
        return 1;
    }

    SDL_Texture* gameTexTop = nullptr;
    if (!screen.isDrmDual()) {
        gameTexTop = SDL_CreateTexture(
            screen.topRenderer(), SDL_PIXELFORMAT_RGBA32,
            SDL_TEXTUREACCESS_STREAMING, DualScreen::kGameW, DualScreen::kGameH);
        if (!gameTexTop) {
            std::cerr << "SDL_CreateTexture failed: " << SDL_GetError() << "\n";
            tileRenderer.shutdown();
            audio.shutdown();
            screen.shutdown();
            return 1;
        }
    }

    PartySystem party;
    party.init(resDir, db);

    UiAssets uiAssets;
    uiAssets.init(resDir, screen.bottomRenderer());

    HudBottom hudBottom;
    InputRgds input;
    input.init(screen.isDrmDual());
    MenuCursorHelper menuCursor;

    const std::string controlsCfgPath = (std::filesystem::path(saveDir) / "controls.cfg").string();
    ButtonSkillBindings bindings = loadBindings(controlsCfgPath);
    int activeSaveSlot = 0;
    std::array<bool, 4> slotExists{};
    refreshSaveSlots(saveDir, slotExists);

    InputState state;
    uint32_t lastTicks = SDL_GetTicks();
    uint32_t backlightGuardAccumMs = 0u;
    bool wasInPauseMenu = false;
    bool prevPopupActive = false;
    bool screensSwapped = false;
    bool swappedTouching = false;
    int lastSwapGx = 240, lastSwapGy = 160;
    int pauseTabIdx = 0;
    int cutsceneStableFrames = 0;
    int ffSpeed = 1; // 1 = native 1x, 2 = 2x, 3 = 3x
    BottomScreenMode prevBottomMode = BottomScreenMode::MenuDeck;
    int prevFfSpeed = 1;
    int prevActiveSaveSlot = 0;
    uint8_t prevMenuCharIndex = 0;
    uint8_t prevPartySize = 0;
    float menuNavCooldownMs = 0.0f;
    std::string statusToast;
    float statusToastTimer = 0.0f;
    float deckRefreshAccumMs = 0.0f;
    GameUiSnapshot uiSnap;
    uint64_t prevBotHudHash = 0;
    uint64_t prevTopHudHash = 0;
    bool firstFrame = true;
    int exitCode = 0;

    try {
        hle.boot(DualScreen::kGameW, DualScreen::kGameH);
        party.syncFromRuntime(hle, db);

        while (!state.quitRequested && !g_sigQuit) {
            uint32_t now = SDL_GetTicks();
            uint32_t rawDtMs = now - lastTicks;
            float dt = std::clamp(static_cast<float>(rawDtMs) / 1000.0f, 0.001f, 0.10f);
            lastTicks = now;

            if (rawDtMs >= 1500u) {
                screen.ensureBacklightsAwake(true);
                audio.recoverAfterWake();
                firstFrame = true;
            } else {
                backlightGuardAccumMs += rawDtMs;
                if (backlightGuardAccumMs >= 4000u) {
                    backlightGuardAccumMs = 0u;
                    screen.ensureBacklightsAwake(false);
                }
            }

            bool toastChanged = false;
            if (statusToastTimer > 0.0f) {
                statusToastTimer = std::max(0.0f, statusToastTimer - dt);
                if (statusToastTimer <= 0.0f) {
                    statusToast.clear();
                    toastChanged = true;
                }
            }
            if (menuNavCooldownMs > 0.0f) menuNavCooldownMs = std::max(0.0f, menuNavCooldownMs - dt * 1000.0f);
            deckRefreshAccumMs += dt * 1000.0f;

            input.poll(screen, state);

            const bool discreteInput = (state.btnAPressed || state.btnBPressed ||
                                          state.btnXPressed || state.btnYPressed ||
                                          state.btnL1JustPressed || state.btnR1Pressed ||
                                          state.btnL2Pressed || state.btnR2Pressed ||
                                          state.btnStartPressed || state.btnSelectPressed ||
                                          state.touchJustPressed || state.touchJustReleased);
            const bool inputActive = (state.moveX != 0 || state.moveY != 0 ||
                                      discreteInput || state.touchDown);

            static constexpr int kPauseTabX[6] = {61, 132, 203, 275, 347, 418};
            static constexpr int kPauseTabY = 283;

            const bool inPauseMenu = (uiSnap.state == 7) &&
                                     ((uiSnap.gameState >= 3 && uiSnap.gameState <= 12) || uiSnap.inSkillEquip);
            const bool wantCutscene = (uiSnap.state == 7) && !inPauseMenu &&
                                      !uiSnap.inGameplayField && !uiSnap.isIfreeEvent && !uiSnap.popupActive;
            if (wantCutscene) {
                cutsceneStableFrames = std::min(10, cutsceneStableFrames + 1);
            } else {
                cutsceneStableFrames = 0;
            }

            BottomScreenMode bottomMode = BottomScreenMode::CommandDeck;
            if (uiSnap.state != 7) {
                bottomMode = BottomScreenMode::MenuDeck;
            } else if (inPauseMenu) {
                bottomMode = BottomScreenMode::MenuDeck;
            } else if (cutsceneStableFrames >= 4) {
                bottomMode = BottomScreenMode::CutsceneDeck;
            }

            bool pauseTransition = (inPauseMenu != wasInPauseMenu);
            wasInPauseMenu = inPauseMenu;
            if (pauseTransition && inPauseMenu && uiSnap.gameState >= 3 && uiSnap.gameState <= 8) {
                pauseTabIdx = uiSnap.gameState - 3;
            }
            bool popupChanged = (bottomMode == BottomScreenMode::MenuDeck && uiSnap.popupActive != prevPopupActive);
            prevPopupActive = uiSnap.popupActive;

            bool hudStateChanged = (bottomMode != prevBottomMode) || (ffSpeed != prevFfSpeed) ||
                                   (activeSaveSlot != prevActiveSaveSlot) || toastChanged || popupChanged || firstFrame;
            prevBottomMode = bottomMode;
            prevFfSpeed = ffSpeed;
            prevActiveSaveSlot = activeSaveSlot;

            bool needTopOverlayRedraw = false;

            if (state.btnR2Pressed) {
                screensSwapped = !screensSwapped;
                screen.setSwapped(screensSwapped);
                if (swappedTouching) {
                    hle.queueTouchEvent("up", lastSwapGx, lastSwapGy);
                    swappedTouching = false;
                }
                statusToast = screensSwapped ? "Swapped: Touch Game Below (R2)" : "Screens Restored";
                statusToastTimer = 2.0f;
                hudStateChanged = true;
                needTopOverlayRedraw = true;
                firstFrame = true;
            }

            auto triggerConfirm = [&]() {
                if (uiSnap.menuCursorActive && !menuCursor.isFocusedFullscreen()) {
                    int taskRow = menuCursor.focusedNpcTaskRow();
                    if (taskRow >= 0) {
                        hle.hooks->selectNpcTaskAndConfirm(taskRow);
                        return;
                    }
                    int fx = 240, fy = 160;
                    if (menuCursor.focusedCenter(fx, fy)) {
                        hle.queueTouchEvent("down", fx, fy);
                        hle.queueTouchEvent("up", fx, fy);
                        return;
                    }
                }
                if (uiSnap.inDialogEvent) {
                    if (!hle.hooks->triggerEventAdvance()) {
                        hle.queueTouchEvent("down", 240, 220);
                        hle.queueTouchEvent("up", 240, 220);
                    }
                    return;
                }
                if (uiSnap.popupActive) {
                    if (!hle.hooks->triggerPopupConfirm()) {
                        hle.queueKeyEvent(true, keycode::DPAD_CENTER);
                        hle.queueKeyEvent(false, keycode::DPAD_CENTER);
                    }
                    return;
                }
                if (inPauseMenu) {
                    if (!hle.hooks->triggerGameStateKey(4)) {
                        hle.queueKeyEvent(true, keycode::DPAD_CENTER);
                        hle.queueKeyEvent(false, keycode::DPAD_CENTER);
                    }
                    return;
                }
                hle.queueTouchEvent("down", 240, 220);
                hle.queueTouchEvent("up", 240, 220);
            };

            // 1. Controller & Keyboard Inputs
            {
                if (uiSnap.inGameplayField) {
                    hle.hooks->diabloMovement.setHeldDirection(state.moveX, state.moveY, state.analogX, state.analogY);

                    if (state.btnAPressed) hle.hooks->triggerAttack();
                    if (state.btnBPressed) hle.triggerSafeBack();
                    if (state.btnXPressed) { hle.hooks->triggerShortcutSlot(bindings.slotForX); hudStateChanged = true; }
                    if (state.btnYPressed) { hle.hooks->triggerShortcutSlot(bindings.slotForY); hudStateChanged = true; }
                    if (state.btnL1JustPressed) { hle.hooks->triggerShortcutSlot(bindings.slotForR2); hudStateChanged = true; }
                    if (state.btnR1Pressed) {
                        if (state.btnSelect) {
                            ffSpeed = (ffSpeed % 3) + 1;
                            statusToast = "Speed: " + std::to_string(ffSpeed) + "x";
                            statusToastTimer = 1.5f;
                        } else {
                            hle.toggleShortcutPage();
                        }
                        hudStateChanged = true;
                    }
                    if (state.btnL2Pressed) { hle.hooks->cyclePartyMember(); hudStateChanged = true; }
                    if (state.btnStartPressed && !state.btnSelect) hle.hooks->triggerMenu();
                } else {
                    hle.hooks->diabloMovement.clearHeldDirection();
                    const uint64_t cursorScreenKey =
                        (static_cast<uint64_t>(static_cast<uint16_t>(uiSnap.state)) << 48) |
                        (static_cast<uint64_t>(static_cast<uint16_t>(uiSnap.gameState)) << 32) |
                        (static_cast<uint64_t>(static_cast<uint16_t>(uiSnap.uiViewState)) << 20) |
                        (static_cast<uint64_t>(uiSnap.cursorSubState) << 2) |
                        (uiSnap.popupActive ? 1ULL : 0ULL) |
                        (uiSnap.inSkillEquip ? 2ULL : 0ULL);
                    if (menuCursor.sync(uiSnap.menuCursorActive, uiSnap.widgets, cursorScreenKey)) {
                        needTopOverlayRedraw = true;
                    }
                    if (uiSnap.menuCursorActive && !menuCursor.isFocusedFullscreen()) {
                        menuCursor.engageDefault();
                    }
                    if (state.moveX == 0 && state.moveY == 0) {
                        menuNavCooldownMs = 0.0f;
                    }

                    if (uiSnap.menuCursorActive) {
                        if ((state.moveX != 0 || state.moveY != 0) && menuNavCooldownMs <= 0.0f) {
                            menuCursor.move(state.moveX, state.moveY);
                            int newTaskRow = menuCursor.focusedNpcTaskRow();
                            if (newTaskRow >= 0) {
                                hle.hooks->setNpcTaskIndex(newTaskRow);
                            }
                            menuNavCooldownMs = 135.0f;
                            needTopOverlayRedraw = true;
                        }
                    } else if (uiSnap.popupActive) {
                        if (state.moveX != 0 && menuNavCooldownMs <= 0.0f) {
                            if (!hle.hooks->triggerPopupNav(state.moveX)) {
                                int32_t kc = state.moveX < 0 ? keycode::DPAD_LEFT : keycode::DPAD_RIGHT;
                                hle.queueKeyEvent(true, kc);
                                hle.queueKeyEvent(false, kc);
                            }
                            menuNavCooldownMs = 135.0f;
                        }
                    } else {
                        if (state.moveY < 0 && menuNavCooldownMs <= 0.0f) {
                            if (!inPauseMenu || !hle.hooks->triggerGameStateKey(0)) {
                                hle.queueKeyEvent(true, keycode::DPAD_UP);
                                hle.queueKeyEvent(false, keycode::DPAD_UP);
                            }
                            menuNavCooldownMs = 135.0f;
                        } else if (state.moveY > 0 && menuNavCooldownMs <= 0.0f) {
                            if (!inPauseMenu || !hle.hooks->triggerGameStateKey(1)) {
                                hle.queueKeyEvent(true, keycode::DPAD_DOWN);
                                hle.queueKeyEvent(false, keycode::DPAD_DOWN);
                            }
                            menuNavCooldownMs = 135.0f;
                        } else if (state.moveX < 0 && menuNavCooldownMs <= 0.0f) {
                            if (!inPauseMenu || !hle.hooks->triggerGameStateKey(2)) {
                                hle.queueKeyEvent(true, keycode::DPAD_LEFT);
                                hle.queueKeyEvent(false, keycode::DPAD_LEFT);
                            }
                            menuNavCooldownMs = 135.0f;
                        } else if (state.moveX > 0 && menuNavCooldownMs <= 0.0f) {
                            if (!inPauseMenu || !hle.hooks->triggerGameStateKey(3)) {
                                hle.queueKeyEvent(true, keycode::DPAD_RIGHT);
                                hle.queueKeyEvent(false, keycode::DPAD_RIGHT);
                            }
                            menuNavCooldownMs = 135.0f;
                        }
                    }
                    if (inPauseMenu && !uiSnap.popupActive && (state.btnL1JustPressed || (state.btnR1Pressed && !state.btnSelect))) {
                        int delta = state.btnL1JustPressed ? -1 : 1;
                        pauseTabIdx = (pauseTabIdx + delta + 6) % 6;
                        hle.queueTouchEvent("down", kPauseTabX[pauseTabIdx], kPauseTabY);
                        hle.queueTouchEvent("up", kPauseTabX[pauseTabIdx], kPauseTabY);
                        hudStateChanged = true;
                        needTopOverlayRedraw = true;
                    }
                    if (state.btnAPressed) {
                        triggerConfirm();
                    }
                    if (state.btnBPressed) {
                        hle.triggerSafeBack();
                    }
                    if (state.btnR1Pressed && state.btnSelect) {
                        ffSpeed = (ffSpeed % 3) + 1;
                        statusToast = "Speed: " + std::to_string(ffSpeed) + "x";
                        statusToastTimer = 1.5f;
                        hudStateChanged = true;
                    }
                    if (state.btnStartPressed && !state.btnSelect) {
                        if (inPauseMenu) {
                            hle.triggerSafeBack();
                        }
                        // Note: During cutscenes, START does NOT skip — only the dedicated Skip button on the 2nd screen skips.
                    }
                }
                menuCursor.updateAnim(dt);
                if (menuCursor.isAnimating()) {
                    needTopOverlayRedraw = true;
                }
            }

            // 2. Bottom Touchscreen Handler (or direct game touch when screensSwapped)
            if (screensSwapped) {
                if (state.touchJustPressed) {
                    int gx = 0, gy = 0;
                    screen.mapBottomTouchToGame(state.touchX, state.touchY, gx, gy);
                    menuCursor.suppressForTouch();
                    hle.queueTouchEvent("down", gx, gy);
                    lastSwapGx = gx;
                    lastSwapGy = gy;
                    if (!state.touchDown || state.touchJustReleased) {
                        hle.queueTouchEvent("up", gx, gy);
                        swappedTouching = false;
                    } else {
                        swappedTouching = true;
                    }
                    needTopOverlayRedraw = true;
                } else if (state.touchDown) {
                    int gx = 0, gy = 0;
                    screen.mapBottomTouchToGame(state.touchX, state.touchY, gx, gy);
                    if (!swappedTouching) {
                        hle.queueTouchEvent("down", gx, gy);
                        lastSwapGx = gx;
                        lastSwapGy = gy;
                        swappedTouching = true;
                        needTopOverlayRedraw = true;
                    } else if (std::abs(gx - lastSwapGx) >= 2 || std::abs(gy - lastSwapGy) >= 2) {
                        hle.queueTouchEvent("move", gx, gy);
                        lastSwapGx = gx;
                        lastSwapGy = gy;
                    }
                } else if (swappedTouching) {
                    hle.queueTouchEvent("up", lastSwapGx, lastSwapGy);
                    swappedTouching = false;
                    needTopOverlayRedraw = true;
                }
            } else {
                bool prevBindMode = hudBottom.isBindMode();
                int prevBindTgt = hudBottom.bindTarget();
                int prevSelSkill = hudBottom.selectedSkillIdx();
                BottomHudAction hudAct = hudBottom.handleTouch(state, party.currentMap(), bottomMode,
                                                               uiSnap.inGameplayField, inPauseMenu,
                                                               activeSaveSlot, slotExists, &party.state());
                if (hudBottom.isBindMode() != prevBindMode || hudBottom.bindTarget() != prevBindTgt ||
                    hudBottom.selectedSkillIdx() != prevSelSkill) {
                    hudStateChanged = true;
                }
                if (hudAct.selectMenuTab >= 0 && hudAct.selectMenuTab < 6) {
                    pauseTabIdx = hudAct.selectMenuTab;
                    hle.queueTouchEvent("down", kPauseTabX[pauseTabIdx], kPauseTabY);
                    hle.queueTouchEvent("up", kPauseTabX[pauseTabIdx], kPauseTabY);
                    hudStateChanged = true;
                    needTopOverlayRedraw = true;
                }
                if (hudAct.assignSkillSlot >= 0 && hudAct.selectedLearnedSkill >= 0 &&
                    hudAct.selectedLearnedSkill < 8) {
                    const auto& ls = party.state().learnedSkills[static_cast<size_t>(hudAct.selectedLearnedSkill)];
                    if (ls.learned && hle.hooks->assignShortcutSkill(hudAct.assignSkillSlot, ls.actId)) {
                        party.syncFromRuntime(hle, db, true);
                        statusToast = "Assigned " + ls.name + " -> S" + std::to_string(hudAct.assignSkillSlot + 1);
                        statusToastTimer = 2.0f;
                    }
                    hudStateChanged = true;
                }
                if (hudAct.skipCutscene) {
                    menuCursor.suppressForTouch();
                    hle.queueTouchEvent("down", 449, 17);
                    hle.queueTouchEvent("up", 449, 17);
                    statusToast = "Skip";
                    statusToastTimer = 1.2f;
                    hudStateChanged = true;
                    needTopOverlayRedraw = true;
                }
                if (hudAct.advanceDialog) {
                    menuCursor.suppressForTouch();
                    triggerConfirm();
                    needTopOverlayRedraw = true;
                }
                if (hudAct.toggleFastForward) {
                    ffSpeed = (ffSpeed % 3) + 1;
                    statusToast = "Speed: " + std::to_string(ffSpeed) + "x";
                    statusToastTimer = 1.5f;
                    hudStateChanged = true;
                }
                if (hudAct.openMenu) {
                    if (uiSnap.inGameplayField) hle.hooks->triggerMenu();
                    else hle.triggerSafeBack();
                    hudStateChanged = true;
                }
                if (hudAct.openFullMap) {
                    hle.hooks->triggerFullMap();
                    hudStateChanged = true;
                }
                if (hudAct.safeBack) {
                    hle.triggerSafeBack();
                    hudStateChanged = true;
                }
                if (hudAct.togglePage) {
                    hle.toggleShortcutPage();
                    hudStateChanged = true;
                }
                if (hudAct.switchPartyIndex >= 0) {
                    hle.hooks->switchPartyMember(hudAct.switchPartyIndex);
                    hudStateChanged = true;
                }
                if (hudAct.castSlotIndex >= 0) {
                    hle.hooks->triggerShortcutSlot(hudAct.castSlotIndex);
                    hudStateChanged = true;
                }
                if (hudAct.assignBindTarget >= 0 && hudAct.assignBindSlot >= 0) {
                    if (hudAct.assignBindTarget == 0) bindings.slotForX = hudAct.assignBindSlot;
                    else if (hudAct.assignBindTarget == 1) bindings.slotForY = hudAct.assignBindSlot;
                    else bindings.slotForR2 = hudAct.assignBindSlot;
                    saveBindings(controlsCfgPath, bindings);
                    static const char* kBtnTag[3] = {"X", "Y", "L1"};
                    statusToast = std::string("Bound ") + kBtnTag[hudAct.assignBindTarget] +
                                  " -> Slot " + std::to_string(hudAct.assignBindSlot + 1);
                    statusToastTimer = 2.0f;
                    hudStateChanged = true;
                }
                if (hudAct.minimapMove && uiSnap.inGameplayField) {
                    hle.hooks->diabloMovement.issueWorldMove(hudAct.minimapWorldX, hudAct.minimapWorldY);
                    hudStateChanged = true;
                }
                if (hudAct.selectSaveSlot >= 0 && hudAct.selectSaveSlot < 4) {
                    activeSaveSlot = hudAct.selectSaveSlot;
                    statusToast = "Slot " + std::to_string(activeSaveSlot + 1) +
                                  (slotExists[static_cast<size_t>(activeSaveSlot)] ? " Selected" : " (Empty)");
                    statusToastTimer = 1.4f;
                    hudStateChanged = true;
                }
                if (hudAct.quickSave) {
                    std::string p = saveSlotPath(saveDir, activeSaveSlot);
                    bool ok = hle.saveStateToFile(p);
                    if (ok) refreshSaveSlots(saveDir, slotExists);
                    statusToast = ok ? ("Saved Slot " + std::to_string(activeSaveSlot + 1)) : "Save Failed";
                    statusToastTimer = 2.0f;
                    hudStateChanged = true;
                }
                if (hudAct.quickLoad) {
                    std::string p = saveSlotPath(saveDir, activeSaveSlot);
                    bool loaded = hle.loadStateFromFile(p);
                    if (loaded) {
                        party.resetTracking();
                        party.syncFromRuntime(hle, db);
                    }
                    statusToast = loaded ? ("Loaded Slot " + std::to_string(activeSaveSlot + 1))
                                         : ("Slot " + std::to_string(activeSaveSlot + 1) + " Empty");
                    statusToastTimer = 2.0f;
                    hudStateChanged = true;
                    needTopOverlayRedraw = true;
                }
                if (hudAct.deleteArmed) {
                    statusToast = "Tap Del again to delete Slot " + std::to_string(activeSaveSlot + 1);
                    statusToastTimer = 3.0f;
                    hudStateChanged = true;
                }
                if (hudAct.deleteSave) {
                    std::string p = saveSlotPath(saveDir, activeSaveSlot);
                    std::error_code ec;
                    if (std::filesystem::exists(p, ec)) {
                        bool removed = std::filesystem::remove(p, ec);
                        refreshSaveSlots(saveDir, slotExists);
                        statusToast = removed ? ("Deleted Slot " + std::to_string(activeSaveSlot + 1))
                                              : "Delete Failed";
                    } else {
                        statusToast = "Slot " + std::to_string(activeSaveSlot + 1) + " Empty";
                    }
                    statusToastTimer = 2.0f;
                    hudStateChanged = true;
                }
            }

            // 3. Advance libgame.so ARM engine scaled by Fast-Forward (1x/2x/3x)
            double speedMult = static_cast<double>(ffSpeed);
            double stepMs = static_cast<double>(dt) * 1000.0 * speedMult;
            bool fired = hle.tickFrame(stepMs);

            if (firstFrame || fired || discreteInput || (!uiSnap.inGameplayField && inputActive) || deckRefreshAccumMs >= 150.0f) {
                uiSnap = hle.readGameUiSnapshot();
            }
            if (uiSnap.menuCharIndex != prevMenuCharIndex || uiSnap.partySize != prevPartySize) {
                if (uiSnap.menuCharIndex != prevMenuCharIndex) {
                    hudBottom.clearSelectedSkill();
                }
                prevMenuCharIndex = uiSnap.menuCharIndex;
                prevPartySize = uiSnap.partySize;
                hudStateChanged = true;
            }

            bool anyCooldownActive = false;
            for (const auto& sl : party.state().slots) {
                if (sl.occupied && sl.cooldownRatio > 0.0f) {
                    anyCooldownActive = true;
                    break;
                }
            }
            const float deckIntervalMs = anyCooldownActive ? 100.0f : 200.0f;

            bool topDirty = firstFrame || pauseTransition || needTopOverlayRedraw || fired;
            bool botDirty = firstFrame || pauseTransition || hudStateChanged ||
                            (bottomMode == BottomScreenMode::CommandDeck && deckRefreshAccumMs >= deckIntervalMs) ||
                            (inPauseMenu && fired && deckRefreshAccumMs >= 150.0f);

            if (botDirty || firstFrame || pauseTransition) {
                party.syncFromRuntime(hle, db, inPauseMenu && (pauseTransition || discreteInput || hudStateChanged));
            }
            if (hudBottom.tickVisualState(now, party.state())) {
                hudStateChanged = true;
                botDirty = true;
            }
            if (botDirty && (bottomMode == BottomScreenMode::CommandDeck || inPauseMenu)) {
                deckRefreshAccumMs = 0.0f;
            }

            if (botDirty) {
                const auto& curMap = party.currentMap();
                int mmScale = 1;
                if (curMap.width > 0 && curMap.height > 0) {
                    mmScale = std::clamp(std::min(452 / static_cast<int>(curMap.width),
                                                  288 / static_cast<int>(curMap.height)), 1, 8);
                }
                uint64_t curBotHash = computeBottomHudHash(
                    party.state(), uiSnap, bindings, bottomMode, ffSpeed, activeSaveSlot, slotExists,
                    statusToast, hudBottom.isBindMode(), hudBottom.bindTarget(),
                    hudBottom.selectedSkillIdx(), inPauseMenu, screensSwapped,
                    hudBottom.pressedId(), hudBottom.deleteConfirmSlot(), hudBottom.critBlinkOn(),
                    mmScale);
                if (!firstFrame && !pauseTransition && !hudStateChanged && curBotHash == prevBotHudHash) {
                    botDirty = false;
                } else {
                    prevBotHudHash = curBotHash;
                }
            }

            TopHudOverlay topHud{};
            if (uiSnap.inGameplayField && party.state().partySize > 0) {
                const auto& leader = party.state().members[static_cast<size_t>(party.state().activeIndex)];
                if (leader.present) {
                    topHud.active = true;
                    topHud.level = leader.level;
                    topHud.exp = leader.exp;
                    topHud.nextExp = leader.nextExp;
                    topHud.expPercent = leader.expPercent;
                    topHud.name = leader.name;
                }
            }
            {
                uint64_t th = topHud.active
                    ? (14695981039346656037ULL ^
                       (static_cast<uint64_t>(topHud.level) << 40) ^
                       (static_cast<uint64_t>(topHud.exp) << 8) ^
                       static_cast<uint64_t>(topHud.expPercent))
                    : 1ULL;
                if (th != prevTopHudHash) {
                    prevTopHudHash = th;
                    topDirty = true;
                }
            }

            // === RENDER DUAL SCREENS ===
            if (screen.isDrmDual()) {
                screen.beginFrame(false, botDirty);

                const uint8_t* directTopPtr = topDirty ? hle.gles->framebuffer.data() : nullptr;
                TopCursorOverlay cursorOv{};
                if (topDirty && !uiSnap.inGameplayField) {
                    cursorOv.active = menuCursor.getFocusOverlay(cursorOv.cx, cursorOv.cy, cursorOv.bw, cursorOv.bh);
                }

                if (botDirty) {
                    hudBottom.render(screen.bottomRenderer(), tileRenderer, party.currentMap(),
                                     party.state(), uiSnap, bindings,
                                     bottomMode, ffSpeed, true, statusToast, &uiAssets,
                                     activeSaveSlot, slotExists, uiSnap.inSkillEquip, inPauseMenu, screensSwapped);
                }

                screen.present(topDirty, botDirty, directTopPtr,
                               cursorOv.active ? &cursorOv : nullptr, &topHud);
            } else {
                SDL_UpdateTexture(gameTexTop, nullptr, hle.gles->framebuffer.data(), DualScreen::kGameW * 4);
                screen.beginFrame(true, true);

                SDL_Renderer* top = screen.topRenderer();
                SDL_RenderSetLogicalSize(top, DualScreen::kGameW, DualScreen::kGameH * 2);
                SDL_Rect vp{0, screensSwapped ? DualScreen::kGameH : 0, DualScreen::kGameW, DualScreen::kGameH};
                SDL_RenderSetViewport(top, &vp);
                SDL_RenderCopy(top, gameTexTop, nullptr, nullptr);
                if (topHud.active) {
                    SDL_Rect strip{0, DualScreen::kGameH - 13, DualScreen::kGameW, 13};
                    SDL_SetRenderDrawColor(top, 26, 20, 15, 255);
                    SDL_RenderFillRect(top, &strip);
                    SDL_SetRenderDrawColor(top, 158, 132, 96, 255);
                    SDL_RenderDrawLine(top, 0, strip.y, DualScreen::kGameW - 1, strip.y);
                    char lvBuf[20];
                    std::snprintf(lvBuf, sizeof(lvBuf), "LV.%d", std::max(1, topHud.level));
                    BitmapText::drawShadowed(top, 6, strip.y + 3, 1, lvBuf, 255, 228, 136);
                    char expBuf[24];
                    if (topHud.nextExp == 0u && topHud.level > 0) std::snprintf(expBuf, sizeof(expBuf), "EXP MAX");
                    else std::snprintf(expBuf, sizeof(expBuf), "EXP %d%%", std::clamp(topHud.expPercent, 0, 100));
                    int ew = BitmapText::measureWidth(expBuf, 1);
                    BitmapText::drawShadowed(top, DualScreen::kGameW - 6 - ew, strip.y + 3, 1, expBuf, 245, 236, 216);
                    int bx = 6 + BitmapText::measureWidth(lvBuf, 1) + 8;
                    int bw = (DualScreen::kGameW - 6 - ew - 8) - bx;
                    if (bw >= 40) {
                        SDL_Rect bg{bx, strip.y + 3, bw, 7};
                        SDL_SetRenderDrawColor(top, 18, 13, 10, 255);
                        SDL_RenderFillRect(top, &bg);
                        int fw = (topHud.nextExp > 0u)
                            ? static_cast<int>((static_cast<uint64_t>(topHud.exp) * static_cast<uint64_t>(bw - 2)) / topHud.nextExp)
                            : ((topHud.expPercent >= 100) ? (bw - 2) : 0);
                        fw = std::clamp(fw, 0, bw - 2);
                        if (fw > 0) {
                            SDL_Rect fl{bx + 1, strip.y + 4, fw, 5};
                            SDL_SetRenderDrawColor(top, 217, 155, 38, 255);
                            SDL_RenderFillRect(top, &fl);
                        }
                        SDL_SetRenderDrawColor(top, 158, 132, 96, 255);
                        SDL_RenderDrawRect(top, &bg);
                    }
                }
                if (!uiSnap.inGameplayField) {
                    menuCursor.renderFocusBox(top, now);
                }

                SDL_Renderer* bot = screen.bottomRenderer();
                SDL_RenderSetViewport(bot, nullptr);
                SDL_RenderSetLogicalSize(bot, DualScreen::kScreenW, DualScreen::kScreenH * 2);
                hudBottom.render(bot, tileRenderer, party.currentMap(), party.state(),
                                 uiSnap, bindings, bottomMode, ffSpeed, screensSwapped, statusToast,
                                 &uiAssets, activeSaveSlot, slotExists, uiSnap.inSkillEquip, inPauseMenu, screensSwapped);
                SDL_RenderSetLogicalSize(top, DualScreen::kGameW, DualScreen::kGameH * 2);

                screen.present(true, true, nullptr);
            }

            firstFrame = false;
            uint32_t frameMs = SDL_GetTicks() - now;
            if (!topDirty && !botDirty) {
                double nextTimerMs = hle.msUntilNextTimer() / static_cast<double>(ffSpeed);
                uint32_t targetMs = std::clamp<uint32_t>(static_cast<uint32_t>(nextTimerMs), 4u, 14u);
                if (frameMs < targetMs) SDL_Delay(targetMs - frameMs);
            } else if (!screen.vsyncEnabled() || menuCursor.isAnimating()) {
                if (frameMs < 16u) SDL_Delay(16u - frameMs);
            } else if (frameMs < 4u) {
                SDL_Delay(1u);
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "[HLE FATAL] " << e.what() << "\n";
        exitCode = 1;
    }

    if (gameTexTop) SDL_DestroyTexture(gameTexTop);
    hudBottom.shutdown();
    uiAssets.shutdown();
    tileRenderer.shutdown();
    audio.shutdown();
    input.shutdown();
    screen.shutdown();
    return exitCode;
}
