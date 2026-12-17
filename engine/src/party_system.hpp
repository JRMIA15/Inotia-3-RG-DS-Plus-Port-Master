#pragma once

#include "asset_formats.hpp"
#include "game_database.hpp"
#include "hle_runtime.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace inotia3 {

struct ButtonSkillBindings {
    int slotForX = 0;
    int slotForY = 1;
    int slotForR2 = 5;
};

struct LearnedSkillInfo {
    bool learned = false;
    uint16_t actId = 0;
    int16_t iconAtlasIdx = -1;
    uint8_t level = 0;
    std::string name;
};

struct LiveShortcutSlot {
    bool occupied = false;
    uint8_t kind = 0; // 0=empty, 1=skill, 2=item/potion
    uint16_t itemOrActId = 0;
    int16_t iconAtlasIdx = -1; // kind==1 -> Skill sheet idx (0..95); kind==2 -> Item sheet idx (0..449)
    int itemCount = -1;        // -1 for empty/skill, 0..9999 for item
    std::string label;
    float cooldownRatio = 0.0f;        // 0.0 = ready, 1.0 = just cast
    float cooldownRemainingSec = 0.0f; // remaining seconds
    bool lowMp = false;                // SHORTCUT_GetState == 1
    bool disabled = false;             // SHORTCUT_GetState == 3
    uint8_t colorR = 72;
    uint8_t colorG = 94;
    uint8_t colorB = 135;
};

struct LivePartyMember {
    bool present = false;
    bool active = false;
    uint32_t ptr = 0;
    std::string name;
    int hp = 0;
    int maxHp = 1;
    int mp = 0;
    int maxMp = 1;
    int level = 0;
    uint32_t exp = 0;
    uint32_t nextExp = 0;
    int expPercent = 0;
    int portraitIdx = 0;
    int worldX = 0;
    int worldY = 0;
};

struct LivePartyState {
    int partySize = 0;
    int activeIndex = 0;
    int menuCharIndex = 0;
    std::string menuCharName;
    int mapId = -1;
    std::string mapName;
    int camX = 0;
    int camY = 0;
    uint8_t shortcutPage = 0; // 0 (Page A) or 6 (Page B)
    std::array<LivePartyMember, 3> members{};
    std::array<LiveShortcutSlot, 6> slots{};
    std::array<LearnedSkillInfo, 8> learnedSkills{};
};

/// Reads live party, HP/MP, active shortcuts, and current map state straight from libgame.so memory.
class PartySystem {
public:
    void init(const std::string& resDir, const GameDatabase& db);
    void resetTracking();
    void syncFromRuntime(const Inotia3HleRuntime& rt, const GameDatabase& db, bool forceRefreshSkills = false);

    const LivePartyState& state() const { return state_; }
    const MapData& currentMap() const { return currentMap_; }
    bool hasLoadedMap() const { return currentMapId_ >= 0 && currentMap_.width > 0; }

private:
    std::string resDir_;
    LivePartyState state_{};
    int currentMapId_ = -1;
    MapData currentMap_{};
    std::array<uint32_t, 3> cachedPtr_{0, 0, 0};
    std::array<std::string, 3> cachedName_{};
    std::array<int, 3> cachedPortrait_{0, 1, 2};
    std::array<bool, 3> nameQueried_{false, false, false};
    std::array<int, 3> cachedMaxHp_{0, 0, 0};
    std::array<int, 3> cachedMaxMp_{0, 0, 0};
    std::array<int, 3> cachedLevel_{0, 0, 0};
    uint32_t attrRefreshCounter_ = 0;
    std::unordered_map<uint16_t, std::string> skillNamesByActId_;
    struct CachedCoolTime {
        uint32_t coolEnd = 0;
        int32_t total = 0;
    };
    std::unordered_map<uint64_t, CachedCoolTime> cachedActionCoolTime_;
    uint32_t lastSkillQueryPtr_ = 0;

    struct CachedSyms {
        const ArmCpu* cpuKey = nullptr;
        uint32_t PARTY_nSize = 0;
        uint32_t PARTY_nMenuIndex = 0;
        uint32_t PARTY_pChar = 0;
        uint32_t PLAYER_pActivePlayer = 0;
        uint32_t STATE_nState = 0;
        uint32_t GAMESTATE_nState = 0;
        uint32_t MAP_nID = 0;
        uint32_t MAP_nFocusX = 0;
        uint32_t MAP_nFocusY = 0;
        uint32_t PLAYER_ShortcutBar = 0;
        uint32_t PLAYER_nShortcutIndex = 0;
        uint32_t CHAR_GetAttr = 0;
        uint32_t CHAR_GetName = 0;
        uint32_t CHAR_GetNextExperience = 0;
        uint32_t g_nGlobalCoolTimeCount = 0;
        uint32_t SHORTCUT_GetState = 0;
        uint32_t CHAR_GetActionCoolTime = 0;
        uint32_t CHECKTIME_nPotionTick = 0;
        uint32_t CHECKTIME_nBuffItemTick = 0;
        uint32_t CHECKTIME_nSiegeItemTick = 0;
        uint32_t CHECKTIME_nFreeWillTick = 0;
        uint32_t CHAR_FindAction = 0;
    };
    mutable CachedSyms syms_{};
};

} // namespace inotia3
