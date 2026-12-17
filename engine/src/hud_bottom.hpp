#pragma once

#include "hle_game_hooks.hpp"
#include "input_rgds.hpp"
#include "party_system.hpp"
#include "tile_renderer.hpp"
#include "ui_assets.hpp"

#include <SDL.h>
#include <array>
#include <cstdint>
#include <string>

namespace inotia3 {

enum class BottomScreenMode {
    CommandDeck,
    CutsceneDeck,
    MenuDeck,
};

struct BottomHudAction {
    int switchPartyIndex = -1;
    int castSlotIndex = -1;
    int assignBindTarget = -1; // 0=X, 1=Y, 2=R2
    int assignBindSlot = -1;   // 0..5
    int selectMenuTab = -1;    // 0=Status, 1=Equip, 2=Skill, 3=Party, 4=Quest, 5=System
    int assignSkillSlot = -1;  // 0..5 direct skill bind target
    int selectedLearnedSkill = -1; // 0..7 index into LivePartyState::learnedSkills
    bool openFullMap = false;
    bool openMenu = false;
    bool safeBack = false;
    bool togglePage = false;
    bool toggleFastForward = false;
    bool quickSave = false;
    bool quickLoad = false;
    bool deleteSave = false;
    bool deleteArmed = false;
    int selectSaveSlot = -1; // 0..3 for Slot 1..4
    bool skipCutscene = false;
    bool advanceDialog = false;

    // Live Tactical Command Deck minimap click-to-move in world coordinates
    bool minimapMove = false;
    int minimapWorldX = 0;
    int minimapWorldY = 0;
};

/// 1024x768 Bottom Touchscreen: Command Deck, Cutscene Deck, and Pause/Menu Deck (zero mirroring).
class HudBottom {
public:
    ~HudBottom() { shutdown(); }
    void shutdown();

    BottomHudAction handleTouch(const InputState& input, const MapData& map,
                                BottomScreenMode mode, bool inGameplayField = true,
                                bool inPauseMenu = false,
                                int activeSaveSlot = 0,
                                const std::array<bool, 4>& slotExists = {},
                                const LivePartyState* party = nullptr);

    /// Updates transient pressed flash and critical HP blink phase; returns true when redraw needed.
    bool tickVisualState(uint32_t nowMs, const LivePartyState& party);

    void render(SDL_Renderer* ren,
                TileRenderer& tileRenderer, const MapData& map,
                const LivePartyState& party, const GameUiSnapshot& uiSnap,
                const ButtonSkillBindings& bindings,
                BottomScreenMode mode, int ffSpeed, bool dualWindow,
                const std::string& statusToast, const UiAssets* uiAssets = nullptr,
                int activeSaveSlot = 0,
                const std::array<bool, 4>& slotExists = {},
                bool isSkillEquip = false,
                bool inPauseMenu = false,
                bool screensSwapped = false) const;

    bool isBindMode() const { return bindMode_; }
    int bindTarget() const { return bindTarget_; }
    int selectedSkillIdx() const { return selectedSkillIdx_; }
    int pressedId() const { return pressedId_; }
    int deleteConfirmSlot() const { return deleteConfirmSlot_; }
    bool critBlinkOn() const { return critBlinkOn_; }
    void clearSelectedSkill() { selectedSkillIdx_ = -1; }

private:
    bool bindMode_ = false;
    int bindTarget_ = 0; // 0=X, 1=Y, 2=R2
    int selectedSkillIdx_ = -1;
    int deleteConfirmSlot_ = -1;
    uint32_t deleteConfirmUntilMs_ = 0;
    int pressedId_ = -1;
    uint32_t pressedUntilMs_ = 0;
    bool critBlinkOn_ = false;
    mutable SDL_Texture* bgCacheTex_ = nullptr;
    mutable SDL_Renderer* bgCacheRen_ = nullptr;
    mutable bool bgCacheReady_ = false;

    void renderStaticChrome(SDL_Renderer* ren, int oy) const;
    bool ensureStaticChromeCache(SDL_Renderer* ren) const;
};

} // namespace inotia3
