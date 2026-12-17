#include "party_system.hpp"

#include <algorithm>
#include <cctype>

namespace inotia3 {

namespace {

bool isAsciiPrintableName(const std::string& s) {
    if (s.empty()) return false;
    bool hasAlnum = false;
    for (unsigned char c : s) {
        if (c < 0x20u || c >= 0x7fu) return false;
        if (std::isalnum(c)) hasAlnum = true;
    }
    return hasAlnum && s.find("???") == std::string::npos;
}

} // namespace

void PartySystem::init(const std::string& resDir, const GameDatabase& db) {
    resDir_ = resDir;
    resetTracking();
    skillNamesByActId_.clear();

    for (uint8_t cls = 0; cls < 6; ++cls) {
        for (const auto& sk : db.activeSkillsForClass(cls)) {
            if (!sk.name.empty()) {
                skillNamesByActId_[sk.actId] = sk.name;
            }
        }
    }
}

void PartySystem::resetTracking() {
    currentMapId_ = -1;
    currentMap_ = MapData{};
    cachedPtr_ = {0, 0, 0};
    cachedName_ = {};
    cachedPortrait_ = {0, 1, 2};
    nameQueried_ = {false, false, false};
    cachedMaxHp_ = {0, 0, 0};
    cachedMaxMp_ = {0, 0, 0};
    cachedLevel_ = {0, 0, 0};
    attrRefreshCounter_ = 0;
    cachedActionCoolTime_.clear();
    lastSkillQueryPtr_ = 0;
    state_.learnedSkills = {};
}

void PartySystem::syncFromRuntime(const Inotia3HleRuntime& rt, const GameDatabase& db, bool forceRefreshSkills) {
    const ArmCpu& cpu = *rt.cpu;
    const auto& hooks = *rt.hooks;

    if (syms_.cpuKey != rt.cpu.get()) {
        syms_.cpuKey = rt.cpu.get();
        syms_.PARTY_nSize = hooks.sym("PARTY_nSize");
        syms_.PARTY_nMenuIndex = hooks.sym("PARTY_nMenuIndex");
        syms_.PARTY_pChar = hooks.sym("PARTY_pChar");
        syms_.PLAYER_pActivePlayer = hooks.sym("PLAYER_pActivePlayer");
        syms_.STATE_nState = hooks.sym("STATE_nState");
        syms_.GAMESTATE_nState = hooks.sym("GAMESTATE_nState");
        syms_.MAP_nID = hooks.sym("MAP_nID");
        syms_.MAP_nFocusX = hooks.sym("MAP_nFocusX");
        syms_.MAP_nFocusY = hooks.sym("MAP_nFocusY");
        syms_.PLAYER_ShortcutBar = hooks.sym("PLAYER_ShortcutBar");
        syms_.PLAYER_nShortcutIndex = hooks.sym("PLAYER_nShortcutIndex");
        syms_.CHAR_GetAttr = hooks.sym("CHAR_GetAttr");
        syms_.CHAR_GetName = hooks.sym("CHAR_GetName");
        syms_.CHAR_GetNextExperience = hooks.sym("CHAR_GetNextExperience");
        syms_.g_nGlobalCoolTimeCount = hooks.sym("g_nGlobalCoolTimeCount");
        syms_.SHORTCUT_GetState = hooks.sym("SHORTCUT_GetState");
        syms_.CHAR_GetActionCoolTime = hooks.sym("CHAR_GetActionCoolTime");
        syms_.CHECKTIME_nPotionTick = hooks.sym("CHECKTIME_nPotionTick");
        syms_.CHECKTIME_nBuffItemTick = hooks.sym("CHECKTIME_nBuffItemTick");
        syms_.CHECKTIME_nSiegeItemTick = hooks.sym("CHECKTIME_nSiegeItemTick");
        syms_.CHECKTIME_nFreeWillTick = hooks.sym("CHECKTIME_nFreeWillTick");
        syms_.CHAR_FindAction = hooks.sym("CHAR_FindAction");
    }

    uint32_t symSize = syms_.PARTY_nSize;
    uint32_t symChars = syms_.PARTY_pChar;
    uint32_t symActive = syms_.PLAYER_pActivePlayer;
    uint32_t symMapId = syms_.MAP_nID;
    uint32_t symFocusX = syms_.MAP_nFocusX;
    uint32_t symFocusY = syms_.MAP_nFocusY;
    uint32_t symBar = syms_.PLAYER_ShortcutBar;
    uint32_t symIdx = syms_.PLAYER_nShortcutIndex;

    int rawSize = symSize ? static_cast<int>(cpu.readU8(symSize)) : 0;
    state_.partySize = std::clamp(rawSize, 0, 3);
    uint32_t activePtr = symActive ? cpu.readU32(symActive) : 0u;
    state_.activeIndex = 0;

    static const char* kDefaultRoleName[3] = {"Hero", "Merc 2", "Merc 3"};
    if (forceRefreshSkills) {
        cachedActionCoolTime_.clear();
    }
    const bool refreshAttrsNow = forceRefreshSkills || ((attrRefreshCounter_++ & 15u) == 0u);
    for (int i = 0; i < 3; ++i) {
        const size_t si = static_cast<size_t>(i);
        LivePartyMember& m = state_.members[si];
        uint32_t pChar = symChars ? cpu.readU32(symChars + static_cast<uint32_t>(i * 4)) : 0u;
        if (i == 0 && pChar == 0u) pChar = activePtr;
        m.present = (pChar != 0u) && (i < std::max(1, state_.partySize) || pChar == activePtr);
        m.ptr = pChar;
        m.active = (pChar != 0u && pChar == activePtr);
        if (m.active) state_.activeIndex = i;

        if (!m.present) {
            cachedPtr_[si] = 0u;
            cachedName_[si].clear();
            cachedPortrait_[si] = i;
            nameQueried_[si] = false;
            cachedMaxHp_[si] = 0;
            cachedMaxMp_[si] = 0;
            cachedLevel_[si] = 0;
            m.name = kDefaultRoleName[i];
            m.hp = 0; m.maxHp = 1; m.mp = 0; m.maxMp = 1;
            m.level = 0; m.exp = 0; m.nextExp = 0; m.expPercent = 0;
            m.portraitIdx = i;
            m.worldX = 0; m.worldY = 0;
            continue;
        }

        m.worldX = cpu.readS16(pChar + 2u);
        m.worldY = cpu.readS16(pChar + 4u);

        if (pChar != cachedPtr_[si]) {
            cachedPtr_[si] = pChar;
            cachedName_[si].clear();
            cachedPortrait_[si] = i;
            nameQueried_[si] = false;
            cachedMaxHp_[si] = 0;
            cachedMaxMp_[si] = 0;
            cachedLevel_[si] = 0;
        }

        // Verified from CHAR_SetLevel / CHAR_GetExperience / CHAR_GetNextExperience:
        // level = *(uint8_t*)(pChar + 0x0c), exp = *(uint32_t*)(pChar + 0x218), nextExp = *(uint32_t*)(pChar + 0x21c).
        int curLv = static_cast<int>(cpu.readU8(pChar + 0x0cu));
        bool levelChanged = (curLv != cachedLevel_[si]);
        m.level = curLv;
        uint32_t curExp = cpu.readU32(pChar + 0x218u);
        uint32_t rawNextExp = cpu.readU32(pChar + 0x21cu);
        if (rawNextExp == 0u && curLv > 0 && syms_.CHAR_GetNextExperience != 0u) {
            int32_t calc = rt.cpu->callFunction(syms_.CHAR_GetNextExperience, {pChar});
            if (calc > 0) rawNextExp = static_cast<uint32_t>(calc);
        }
        m.exp = curExp;
        m.nextExp = rawNextExp;
        if (rawNextExp > 0u) {
            m.expPercent = std::clamp(static_cast<int>((static_cast<uint64_t>(curExp) * 100ULL) / rawNextExp), 0, 100);
        } else {
            m.expPercent = (curLv > 0 && curExp > 0u) ? 100 : 0;
        }

        // Verified from PARTY_AddHPMP @ 0x0990ac:
        // current HP = *(int*)(pChar + 0x17c), current MP = *(int*)(pChar + 0x180),
        // max HP = CHAR_GetAttr(pChar, 0x15), max MP = CHAR_GetAttr(pChar, 0x16).
        int curHp = std::max(0, cpu.readS32(pChar + 0x17cu));
        int curMp = std::max(0, cpu.readS32(pChar + 0x180u));
        uint32_t symGetAttr = syms_.CHAR_GetAttr;
        if (refreshAttrsNow || levelChanged || cachedMaxHp_[si] <= 0 || cachedMaxMp_[si] <= 0) {
            int rawMaxHp = (symGetAttr && pChar) ? rt.cpu->callFunction(symGetAttr, {pChar, 0x15u}) : 0;
            int rawMaxMp = (symGetAttr && pChar) ? rt.cpu->callFunction(symGetAttr, {pChar, 0x16u}) : 0;
            if (rawMaxHp > 0) cachedMaxHp_[si] = rawMaxHp;
            if (rawMaxMp > 0) cachedMaxMp_[si] = rawMaxMp;
        }
        cachedLevel_[si] = curLv;
        m.maxHp = (cachedMaxHp_[si] > 0) ? std::max(cachedMaxHp_[si], curHp) : std::max(1, curHp);
        m.maxMp = (cachedMaxMp_[si] > 0) ? std::max(cachedMaxMp_[si], curMp) : std::max(1, curMp);
        m.hp = std::clamp(curHp, 0, m.maxHp);
        m.mp = std::clamp(curMp, 0, m.maxMp);

        if (!nameQueried_[si]) {
            nameQueried_[si] = true;
            uint32_t getNameFn = syms_.CHAR_GetName;
            if (getNameFn && pChar) {
                uint32_t namePtr = static_cast<uint32_t>(rt.cpu->callFunction(getNameFn, {pChar}));
                if (namePtr) {
                    std::string cand = cpu.readCString(namePtr, 32);
                    if (isAsciiPrintableName(cand)) cachedName_[si] = std::move(cand);
                }
            }
            cachedPortrait_[si] = i;
        }
        m.name = cachedName_[si].empty() ? kDefaultRoleName[i] : cachedName_[si];
        m.portraitIdx = cachedPortrait_[si];
    }

    int16_t st = syms_.STATE_nState ? cpu.readS16(syms_.STATE_nState) : 0;
    int32_t gs = syms_.GAMESTATE_nState ? cpu.readS32(syms_.GAMESTATE_nState) : 0;
    bool inPauseMenu = (st == 7) && ((gs >= 3 && gs <= 12) || hooks.isInSkillEquipMode());
    int rawMenuIdx = syms_.PARTY_nMenuIndex ? static_cast<int>(cpu.readU8(syms_.PARTY_nMenuIndex)) : state_.activeIndex;
    int maxIdx = std::max(0, state_.partySize - 1);
    int menuIdx = inPauseMenu ? std::clamp(rawMenuIdx, 0, maxIdx) : state_.activeIndex;
    uint32_t skillCharPtr = state_.members[static_cast<size_t>(menuIdx)].ptr;
    if (!skillCharPtr) skillCharPtr = activePtr;
    state_.menuCharIndex = menuIdx;
    state_.menuCharName = state_.members[static_cast<size_t>(menuIdx)].name;

    int mapId = symMapId ? cpu.readS32(symMapId) : -1;
    state_.mapId = mapId;
    if (mapId >= 0) {
        const MapInfo& mi = db.mapInfo(static_cast<uint16_t>(mapId));
        state_.mapName = mi.name.empty() ? ("Map " + std::to_string(mapId)) : mi.name;
        if (mapId != currentMapId_) {
            currentMapId_ = mapId;
            std::vector<uint8_t> mbuf;
            if (!resDir_.empty() &&
                loadAssetFile(resDir_ + "/m" + std::to_string(mapId) + ".dat.jpg", mbuf)) {
                currentMap_.parse(mbuf);
            } else {
                currentMap_ = MapData{};
            }
        }
    } else {
        state_.mapName.clear();
    }

    int focusX = symFocusX ? cpu.readS32(symFocusX) : 240;
    int focusY = symFocusY ? cpu.readS32(symFocusY) : 160;
    state_.camX = std::max(0, focusX - 240);
    state_.camY = std::max(0, focusY - 160);

    uint32_t symCoolTick = syms_.g_nGlobalCoolTimeCount;
    uint32_t symShortcutState = syms_.SHORTCUT_GetState;
    uint32_t symGetCoolTime = syms_.CHAR_GetActionCoolTime;
    uint32_t symPotionTick = syms_.CHECKTIME_nPotionTick;
    uint32_t symBuffTick = syms_.CHECKTIME_nBuffItemTick;
    uint32_t symSiegeTick = syms_.CHECKTIME_nSiegeItemTick;
    uint32_t symFreeWillTick = syms_.CHECKTIME_nFreeWillTick;
    uint32_t curTick = symCoolTick ? cpu.readU32(symCoolTick) : 0u;

    state_.shortcutPage = symIdx ? cpu.readU8(symIdx) : 0u;
    static constexpr uint8_t kPalette[6][3] = {
        {225, 92, 72}, {235, 165, 62}, {86, 178, 240},
        {160, 110, 238}, {88, 210, 148}, {245, 206, 72},
    };
    for (int i = 0; i < 6; ++i) {
        LiveShortcutSlot& s = state_.slots[static_cast<size_t>(i)];
        s.colorR = kPalette[i][0];
        s.colorG = kPalette[i][1];
        s.colorB = kPalette[i][2];
        s.cooldownRatio = 0.0f;
        s.cooldownRemainingSec = 0.0f;
        s.lowMp = false;
        s.disabled = false;
        s.itemCount = -1;
        if (!symBar) {
            s.occupied = false;
            s.kind = 0;
            s.itemOrActId = 0;
            s.iconAtlasIdx = -1;
            s.label = "Empty";
            continue;
        }
        uint32_t entryIdx = (static_cast<uint32_t>(state_.shortcutPage) + static_cast<uint32_t>(i)) % 12u;
        uint32_t addr = symBar + entryIdx * 12u;
        uint8_t kind = cpu.readU8(addr);
        uint16_t rawId = cpu.readU16(addr + 4u);
        uint16_t rawIcon = cpu.readU16(addr + 6u);
        s.kind = kind;
        s.itemOrActId = rawId;
        s.iconAtlasIdx = -1;
        s.occupied = (kind == 1u || kind == 2u);
        if (!s.occupied) {
            s.label = "Empty";
        } else {
            int32_t st = (skillCharPtr != 0u && symShortcutState != 0u)
                             ? rt.cpu->callFunction(symShortcutState, {skillCharPtr, addr})
                             : 0;
            s.lowMp = (st == 1);
            s.disabled = (st == 3);

            if (kind == 1u) {
                // Verified in PLAYER_PutShortcut / UI_SHORTCUT_Draw: kind==1 is SKILL, +6 is skillicon index (0..95)
                auto sit = skillNamesByActId_.find(rawId);
                if (sit != skillNamesByActId_.end()) {
                    s.label = sit->second;
                } else {
                    const std::string& anm = db.actName(rawId);
                    s.label = anm.empty() ? ("Skill #" + std::to_string(rawId)) : anm;
                }
                s.iconAtlasIdx = (rawIcon < 96u) ? static_cast<int16_t>(rawIcon)
                                                 : static_cast<int16_t>(db.skillAtlasIndexForAct(rawId));
                uint32_t pAction = cpu.readU32(addr + 8u);
                if (pAction != 0u) {
                    uint32_t coolEnd = cpu.readU32(pAction + 8u);
                    if (coolEnd > curTick) {
                        uint32_t rem = coolEnd - curTick;
                        uint64_t ctKey = (static_cast<uint64_t>(skillCharPtr) << 32) | static_cast<uint64_t>(pAction);
                        int32_t total = 0;
                        auto ctit = cachedActionCoolTime_.find(ctKey);
                        if (ctit != cachedActionCoolTime_.end() && ctit->second.coolEnd == coolEnd) {
                            total = ctit->second.total;
                        } else if (symGetCoolTime && skillCharPtr) {
                            total = rt.cpu->callFunction(symGetCoolTime, {skillCharPtr, pAction});
                            if (total > 0) cachedActionCoolTime_[ctKey] = CachedCoolTime{coolEnd, total};
                        }
                        if (total <= 0) total = static_cast<int32_t>(rem);
                        s.cooldownRatio = std::clamp(static_cast<float>(rem) / static_cast<float>(total), 0.0f, 1.0f);
                        s.cooldownRemainingSec = static_cast<float>(rem) * 0.066f;
                    }
                }
            } else {
                // Verified in PLAYER_PutShortcut / UI_SHORTCUT_Draw: kind==2 is ITEM, +6 is item sheet index (0..449), +8 is item count
                s.itemCount = std::clamp(cpu.readS32(addr + 8u), 0, 9999);
                const std::string& nm = db.itemName(rawId);
                s.label = nm.empty() ? ("Item #" + std::to_string(rawId)) : nm;
                s.iconAtlasIdx = (rawIcon < 450u) ? static_cast<int16_t>(rawIcon)
                                                  : static_cast<int16_t>(db.itemIconId(rawId));
                s.colorR = 92; s.colorG = 212; s.colorB = 132;
                if (st == 2) {
                    uint32_t coolEnd = 0u;
                    uint32_t totalTicks = 0u;
                    if (rawId == 0x036fu) {
                        coolEnd = symFreeWillTick ? cpu.readU32(symFreeWillTick) : 0u;
                        totalTicks = 450u;
                    } else if (rawId == 0x036eu) {
                        coolEnd = symSiegeTick ? cpu.readU32(symSiegeTick) : 0u;
                        totalTicks = 450u;
                    } else {
                        uint32_t potEnd = symPotionTick ? cpu.readU32(symPotionTick) : 0u;
                        uint32_t bufEnd = symBuffTick ? cpu.readU32(symBuffTick) : 0u;
                        if (potEnd > curTick) {
                            coolEnd = potEnd;
                            totalTicks = 180u;
                        } else if (bufEnd > curTick) {
                            coolEnd = bufEnd;
                            totalTicks = 15u;
                        }
                    }
                    if (coolEnd > curTick && totalTicks > 0u) {
                        uint32_t rem = coolEnd - curTick;
                        s.cooldownRatio = std::clamp(static_cast<float>(rem) / static_cast<float>(totalTicks), 0.0f, 1.0f);
                        s.cooldownRemainingSec = static_cast<float>(rem) * 0.066f;
                    }
                }
            }
        }
    }

    uint32_t symFindAction = syms_.CHAR_FindAction;
    if (skillCharPtr != 0u && symFindAction != 0u && (forceRefreshSkills || skillCharPtr != lastSkillQueryPtr_)) {
        lastSkillQueryPtr_ = skillCharPtr;
        state_.learnedSkills = {};
        int outIdx = 0;
        for (uint8_t cls = 0; cls < 6 && outIdx < 8; ++cls) {
            for (const auto& sk : db.activeSkillsForClass(cls)) {
                if (outIdx >= 8) break;
                uint32_t pActObj = static_cast<uint32_t>(
                    rt.cpu->callFunction(symFindAction, {skillCharPtr, static_cast<uint32_t>(sk.actId)}));
                if (pActObj != 0u) {
                    uint8_t lv = cpu.readU8(pActObj + 2u);
                    if (lv == 0u) continue;
                    LearnedSkillInfo& ls = state_.learnedSkills[static_cast<size_t>(outIdx++)];
                    ls.learned = true;
                    ls.actId = sk.actId;
                    ls.iconAtlasIdx = static_cast<int16_t>(db.skillAtlasIndexForAct(sk.actId));
                    ls.level = lv;
                    ls.name = sk.name.empty() ? ("Skill #" + std::to_string(sk.actId)) : sk.name;
                }
            }
        }
    } else if (skillCharPtr == 0u) {
        lastSkillQueryPtr_ = 0u;
        state_.learnedSkills = {};
    }
}

} // namespace inotia3
